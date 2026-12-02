/* The file-scope declarations of a preprocessed C translation unit, each with its canonical type, in the form
 * tests/types/canon.py prints: one row per declaration, tab separated:
 *
 *     basename  line  kind  name  canonical-type
 *
 * The input is `clang -E` output with its line markers, read from a file. Function bodies and initializers are
 * skipped; a declaration's type is built from its declarators, with typedefs resolved as they're declared.
 * Anything the parser doesn't understand stops it with the file and line, so a gap is never silent. */
#include <ctype.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Type Type;
typedef struct Tok Tok;
typedef struct TagDef TagDef;
typedef struct Member Member;
enum { K_BUILTIN, K_TAG, K_QUAL, K_PTR, K_ARR, K_FN, K_VEC };
enum { Q_ATOMIC = 1, Q_CONST = 2, Q_RESTRICT = 4, Q_VOLATILE = 8 };

struct Type {
  int kind;
  char *name;     /* K_BUILTIN: the canonical spelling; K_TAG: "struct X" or "struct @file:line" */
  unsigned quals; /* K_QUAL */
  Type *inner;    /* K_QUAL, K_PTR, K_ARR: the element; K_FN: the return type */
  long n;         /* K_ARR */
  int hasn;       /* K_ARR: the size is a number */
  TagDef *def;    /* K_TAG: the definition, when this spelling is the one that defines it */
  Type **params;  /* K_FN */
  char **pnames;
  Tok **ptok;     /* K_FN: each parameter's name token, or its first token when unnamed */
  int np, variadic, proto;
  char *rtxt;  /* K_FN: the return type as written (typedef names kept), or NULL */
  char **ptxt; /* K_FN: each parameter's type as written, arrays as pointers, or NULL */
  int generic; /* K_FN: a type-generic builtin (isnan, say), whose arguments take no default promotions */
  int vastart; /* K_FN: __builtin_va_start, whose second argument is not read */
};

struct Tok {
  int kind; /* TK_* */
  char *text;
  int line, file;
  int col; /* the 1-based byte column in the original source, or 0 when it can't be told (see assign_columns) */
};
enum { TK_ID = 1, TK_NUM, TK_STR, TK_PUNCT, TK_EOF };

typedef struct {
  Tok *t;
  int i, end;
} P;

static Type *typedef_find(const char *name);
static Type *local_typedef_find(const char *name, int *found);
static int proto_seen(const char *name);
static void proto_mark(const char *name);
static Type *var_find(const char *name);
static void var_add(const char *name, Type *t);
static long enum_value(const char *name, int *known);
static Member *find_member(Type *t, const char *name, long *off);
static void name_anonymous_tag(Type *t, const char *name);
static void enumerator_rows(P *sub);
static unsigned quals_of(Type *t);
static Type *apply_vector(Type *t, long bytes);
static long body_sizeof(P *p, size_t from, size_t to, int *bad);
static char **files;
static int nfiles;
static jmp_buf body_jb;
static int body_active;
static const char *body_why;
static jmp_buf try_jb;
static int trying; /* a speculative parse is running: a die returns to it rather than skipping the body */

static void die(const char *file, int line, const char *msg, const char *near) {
  if (trying)
    longjmp(try_jb, 1);
  if (body_active) {
    static char why[256];
    snprintf(why, sizeof why, "%s:%d: %s%s%s", file, line, msg, near ? " near " : "", near ? near : "");
    body_why = why;
    longjmp(body_jb, 1);
  }
  fprintf(stderr, "decls: %s:%d: %s%s%s\n", file, line, msg, near ? " near " : "", near ? near : "");
  exit(2);
}

static void *xmalloc(size_t n) {
  void *p = malloc(n ? n : 1);
  if (!p) {
    fprintf(stderr, "decls: out of memory\n");
    exit(3);
  }
  return p;
}

static char *xdup(const char *s) {
  size_t n = strlen(s) + 1;
  char *p = xmalloc(n);
  memcpy(p, s, n);
  return p;
}

static Type *mk(int kind) {
  Type *t = xmalloc(sizeof *t);
  memset(t, 0, sizeof *t);
  t->kind = kind;
  return t;
}

static char *basename_of(const char *path) {
  const char *s = strrchr(path, '/');
  return s ? (char *)s + 1 : (char *)path;
}

/* ---- tokens ---- */

static Tok *toks;
static int ntoks, captoks;

static void push_tok(int kind, const char *text, size_t len, int line, int file) {
  if (ntoks == captoks) {
    captoks = captoks ? captoks * 2 : 4096;
    toks = realloc(toks, (size_t)captoks * sizeof *toks);
    if (!toks) {
      fprintf(stderr, "decls: out of memory\n");
      exit(3);
    }
  }
  toks[ntoks].kind = kind;
  toks[ntoks].text = xmalloc(len + 1);
  memcpy(toks[ntoks].text, text, len);
  toks[ntoks].text[len] = '\0';
  toks[ntoks].line = line;
  toks[ntoks].file = file;
  toks[ntoks].col = 0;
  ntoks++;
}

static int file_index(const char *name, size_t len) {
  int i;
  char *s = xmalloc(len + 1);
  memcpy(s, name, len);
  s[len] = '\0';
  for (i = 0; i < nfiles; i++)
    if (!strcmp(files[i], s)) {
      free(s);
      return i;
    }
  files = realloc(files, (size_t)(nfiles + 1) * sizeof *files);
  files[nfiles] = s;
  return nfiles++;
}

static void tokenize(const char *src, size_t n) {
  size_t p = 0;
  int line = 0, file = 0;
  if (!nfiles)
    file_index("<input>", 7);
  while (p < n) {
    char c = src[p];
    if (c == '\n') {
      line++;
      p++;
      continue;
    }
    if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
      p++;
      continue;
    }
    if (c == '#' && (p == 0 || src[p - 1] == '\n')) {
      /* a line marker: # N "file" flags, or a directive (#pragma), which has no declarations */
      size_t q = p + 1;
      while (q < n && (src[q] == ' ' || src[q] == '\t'))
        q++;
      if (q < n && isdigit((unsigned char)src[q])) {
        int num = 0;
        while (q < n && isdigit((unsigned char)src[q]))
          num = num * 10 + (src[q++] - '0');
        while (q < n && src[q] == ' ')
          q++;
        if (q < n && src[q] == '"') {
          size_t s = ++q;
          while (q < n && src[q] != '"')
            q++;
          file = file_index(src + s, q - s);
        }
        line = num - 1; /* the next line is num */
      }
      while (p < n && src[p] != '\n')
        p++;
      continue;
    }
    if (c == '/' && p + 1 < n && src[p + 1] == '*') {
      p += 2;
      while (p + 1 < n && !(src[p] == '*' && src[p + 1] == '/')) {
        if (src[p] == '\n')
          line++;
        p++;
      }
      p += 2;
      continue;
    }
    if (c == '/' && p + 1 < n && src[p + 1] == '/') {
      while (p < n && src[p] != '\n')
        p++;
      continue;
    }
    if (isalpha((unsigned char)c) || c == '_') {
      size_t s = p;
      while (p < n && (isalnum((unsigned char)src[p]) || src[p] == '_'))
        p++;
      push_tok(TK_ID, src + s, p - s, line, file);
      continue;
    }
    if (isdigit((unsigned char)c) || (c == '.' && p + 1 < n && isdigit((unsigned char)src[p + 1]))) {
      size_t s = p;
      while (p < n) {
        char d = src[p];
        if ((d == '+' || d == '-') && p > s && strchr("eEpP", src[p - 1]))
          p++;
        else if (isalnum((unsigned char)d) || d == '.' || d == '_')
          p++;
        else
          break;
      }
      push_tok(TK_NUM, src + s, p - s, line, file);
      continue;
    }
    if (c == '"' || c == '\'') {
      size_t s = p++;
      while (p < n && src[p] != c) {
        if (src[p] == '\\')
          p++;
        if (src[p] == '\n')
          line++;
        p++;
      }
      p++;
      push_tok(TK_STR, src + s, p - s, line, file);
      continue;
    }
    if (p + 2 < n && ((c == '<' && src[p + 1] == '<' && src[p + 2] == '=') ||
                      (c == '>' && src[p + 1] == '>' && src[p + 2] == '='))) {
      push_tok(TK_PUNCT, src + p, 3, line, file);
      p += 3;
      continue;
    }
    if (p + 1 < n && strchr("+-*/%&|^", c) && src[p + 1] == '=') {
      push_tok(TK_PUNCT, src + p, 2, line, file);
      p += 2;
      continue;
    }
    if (p + 1 < n && ((c == '<' && src[p + 1] == '<') || (c == '>' && src[p + 1] == '>') ||
                      (c == '<' && src[p + 1] == '=') || (c == '>' && src[p + 1] == '=') ||
                      (c == '=' && src[p + 1] == '=') || (c == '!' && src[p + 1] == '=') ||
                      (c == '&' && src[p + 1] == '&') || (c == '|' && src[p + 1] == '|') ||
                      (c == '-' && src[p + 1] == '>') || (c == '+' && src[p + 1] == '+') ||
                      (c == '-' && src[p + 1] == '-'))) {
      push_tok(TK_PUNCT, src + p, 2, line, file);
      p += 2;
      continue;
    }
    if (c == '.' && p + 2 < n && src[p + 1] == '.' && src[p + 2] == '.') {
      push_tok(TK_PUNCT, "...", 3, line, file);
      p += 3;
      continue;
    }
    push_tok(TK_PUNCT, src + p, 1, line, file);
    p++;
  }
  push_tok(TK_EOF, "", 0, line, file);
}

static Tok eof_tok = {TK_EOF, "", 0, 0, 0};

/* Each token's column in its original line. clang -E keeps a line's indentation but not the spacing between its
 * tokens, so the columns come from the source: the preprocessed tokens of one source line, when they're exactly the
 * line's own tokens in order (no macro put anything there), take their columns from a lexing of that line. A line a
 * macro touched keeps column 0, and a comparison leaves those columns out. */
typedef struct {
  char *text;
  size_t n;
  char **lines;   /* the file split into lines, lazily */
  size_t *lens;
  int nlines;
  int loaded;
} SrcFile;
static SrcFile *srcs;
static int nsrcs;

static SrcFile *src_of(int file) {
  SrcFile *f;
  FILE *fp;
  long n;
  if (file < 0 || file >= nfiles)
    return NULL;
  if (nsrcs < nfiles) {
    srcs = realloc(srcs, (size_t)nfiles * sizeof *srcs);
    memset(srcs + nsrcs, 0, (size_t)(nfiles - nsrcs) * sizeof *srcs);
    nsrcs = nfiles;
  }
  f = &srcs[file];
  if (f->loaded)
    return f->text ? f : NULL;
  f->loaded = 1;
  fp = fopen(files[file], "rb");
  if (!fp)
    return NULL;
  fseek(fp, 0, SEEK_END);
  n = ftell(fp);
  fseek(fp, 0, SEEK_SET);
  f->text = xmalloc((size_t)n + 1);
  if (fread(f->text, 1, (size_t)n, fp) != (size_t)n) {
    fclose(fp);
    return NULL;
  }
  fclose(fp);
  f->text[n] = '\0';
  f->n = (size_t)n;
  {
    size_t i, start = 0, cap = 64;
    f->lines = xmalloc(cap * sizeof *f->lines);
    f->lens = xmalloc(cap * sizeof *f->lens);
    f->nlines = 0;
    for (i = 0; i <= f->n; i++)
      if (i == f->n || f->text[i] == '\n') {
        if (f->nlines == (int)cap) {
          cap *= 2;
          f->lines = realloc(f->lines, cap * sizeof *f->lines);
          f->lens = realloc(f->lens, cap * sizeof *f->lens);
        }
        f->lines[f->nlines] = f->text + start;
        f->lens[f->nlines] = i - start;
        f->nlines++;
        start = i + 1;
      }
  }
  return f;
}

/* The two-character punctuators tokenize() joins, and no others. */
static int pair_at(const char *s, size_t p) {
  static const char *const pairs[] = {"<<", ">>", "<=", ">=", "==", "!=", "&&", "||", "->", "++", "--",
                                      "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", NULL};
  int i;
  for (i = 0; pairs[i]; i++)
    if (s[p] == pairs[i][0] && s[p + 1] == pairs[i][1])
      return 1;
  return 0;
}

/* One token of a line, as the lexer reads it: its kind-free text and where it starts, or -1 at the end. */
static int line_token(const char *s, size_t n, size_t *pos, size_t *start, size_t *len) {
  size_t p = *pos;
  while (p < n && (s[p] == ' ' || s[p] == '\t' || s[p] == '\r'))
    p++;
  if (p >= n)
    return 0;
  *start = p;
  if (isalpha((unsigned char)s[p]) || s[p] == '_') {
    while (p < n && (isalnum((unsigned char)s[p]) || s[p] == '_'))
      p++;
  } else if (isdigit((unsigned char)s[p]) || (s[p] == '.' && p + 1 < n && isdigit((unsigned char)s[p + 1]))) {
    while (p < n && (isalnum((unsigned char)s[p]) || s[p] == '.' || s[p] == '_'))
      p++;
  } else if (s[p] == '"' || s[p] == '\'') {
    char q = s[p++];
    while (p < n && s[p] != q) {
      if (s[p] == '\\')
        p++;
      p++;
    }
    p++;
    if (p > n)
      p = n;
  } else if (p + 2 < n && s[p + 2] == '=' && ((s[p] == '<' && s[p + 1] == '<') || (s[p] == '>' && s[p + 1] == '>'))) {
    p += 3;
  } else if (p + 1 < n && pair_at(s, p)) {
    p += 2;
  } else
    p++;
  *len = p - *start;
  *pos = p;
  return 1;
}

static void assign_columns(void) {
  int i = 0;
  while (i < ntoks) {
    int j = i, k, ok = 1;
    SrcFile *f;
    size_t pos = 0, start, len;
    while (j < ntoks && toks[j].kind != TK_EOF && toks[j].file == toks[i].file && toks[j].line == toks[i].line)
      j++;
    f = src_of(toks[i].file);
    if (f && toks[i].line >= 1 && toks[i].line <= f->nlines) {
      const char *s = f->lines[toks[i].line - 1];
      size_t n = f->lens[toks[i].line - 1];
      for (k = i; k < j && ok; k++) {
        if (!line_token(s, n, &pos, &start, &len)) {
          ok = 0;
          break;
        }
        if (strlen(toks[k].text) != len || memcmp(toks[k].text, s + start, len))
          ok = 0;
      }
      if (ok) {
        pos = 0;
        for (k = i; k < j; k++) {
          line_token(s, n, &pos, &start, &len);
          toks[k].col = (int)start + 1;
        }
        if (line_token(s, n, &pos, &start, &len))
          ok = 0; /* the source line has tokens the preprocessed line doesn't */
      }
    }
    if (!ok)
      for (k = i; k < j; k++)
        toks[k].col = 0;
    i = j > i ? j : i + 1;
  }
}

static Tok *pk(P *p) {
  return p->i < p->end ? &p->t[p->i] : &eof_tok;
}

static Tok *pk_at(P *p, int k) {
  return p->i + k < p->end ? &p->t[p->i + k] : &eof_tok;
}

static int is(Tok *k, const char *s) {
  return (k->kind == TK_PUNCT || k->kind == TK_ID) && !strcmp(k->text, s);
}

static int isp(P *p, const char *s) {
  return is(pk(p), s);
}

static void adv(P *p) {
  if (p->i < p->end)
    p->i++;
}

static void expect(P *p, const char *s) {
  if (!isp(p, s))
    die(files[pk(p)->file], pk(p)->line, "expected", s);
  adv(p);
}

/* From an opening bracket, to just past its closing bracket. */
static void skip_balanced(P *p) {
  int depth = 0;
  do {
    Tok *k = pk(p);
    if (k->kind == TK_EOF)
      die(files[k->file], k->line, "unclosed bracket", NULL);
    if (k->kind == TK_PUNCT && (!strcmp(k->text, "(") || !strcmp(k->text, "[") || !strcmp(k->text, "{")))
      depth++;
    else if (k->kind == TK_PUNCT && (!strcmp(k->text, ")") || !strcmp(k->text, "]") || !strcmp(k->text, "}")))
      depth--;
    adv(p);
  } while (depth > 0);
}

/* ---- keywords ---- */

static int storage_word(const char *s) {
  static const char *const w[] = {"extern", "static", "auto", "register", "inline", "__inline", "__inline__",
                                  "_Noreturn", "__noreturn__", "_Thread_local", "__thread", "__extension__",
                                  "_Pragma", NULL};
  int i;
  for (i = 0; w[i]; i++)
    if (!strcmp(s, w[i]))
      return 1;
  return 0;
}

static unsigned qual_bit(const char *s) {
  if (!strcmp(s, "const") || !strcmp(s, "__const"))
    return Q_CONST;
  if (!strcmp(s, "volatile") || !strcmp(s, "__volatile") || !strcmp(s, "__volatile__"))
    return Q_VOLATILE;
  if (!strcmp(s, "restrict") || !strcmp(s, "__restrict") || !strcmp(s, "__restrict__"))
    return Q_RESTRICT;
  if (!strcmp(s, "_Atomic"))
    return Q_ATOMIC;
  return 0;
}

static int nullability(const char *s) {
  return !strcmp(s, "_Nonnull") || !strcmp(s, "_Nullable") || !strcmp(s, "_Null_unspecified") ||
         !strcmp(s, "__nonnull") || !strcmp(s, "__nullable");
}

static int builtin_word(const char *s) {
  static const char *const w[] = {"void", "char", "short", "int", "long", "float", "double", "signed",
                                  "unsigned", "_Bool", "_Complex", "_Imaginary", "__int128", "__float128",
                                  "__bf16", "_Float16", "__fp16", "_Decimal32", "_Decimal64", "_Decimal128", NULL};
  int i;
  if (!strcmp(s, "__signed__") || !strcmp(s, "__signed"))
    return 1;
  for (i = 0; w[i]; i++)
    if (!strcmp(s, w[i]))
      return 1;
  return 0;
}

/* the mode named by a __mode__ attribute that's been skipped, which changes a builtin's type */
static char *pending_mode;
/* packed and aligned(N), as the last attributes skipped set them; they're read by the struct or member they belong to */
static int pending_packed;
static int pending_transparent; /* a transparent_union attribute was read */
static long pending_vector; /* bytes, from __vector_size__, or 0 */
static long ev_cond_at(P *p, int *bad);
static long pending_aligned;

/* attributes and asm labels: skipped, as they don't change a type's identity, except __mode__, which
 * is recorded for the declarator it belongs to */
static int skip_attr(P *p) {
  Tok *k = pk(p);
  if (k->kind != TK_ID)
    return 0;
  if (!strcmp(k->text, "__asm__") || !strcmp(k->text, "__asm") || !strcmp(k->text, "asm")) {
    /* an assembler name for a symbol, after its declarator: __REDIRECT's, for one */
    adv(p);
    if (isp(p, "("))
      skip_balanced(p);
    return 1;
  }
  if (!strcmp(k->text, "__attribute__") || !strcmp(k->text, "__attribute")) {
    Tok *m1, *m2, *m3, *m4;
    int i, depth = 0;
    adv(p);
    if (!isp(p, "("))
      return 1;
    /* scan the attribute's text for __mode__(NAME), packed and aligned(N) */
    for (i = p->i; i + 3 < p->end; i++) {
      m1 = &p->t[i];
      if (is(m1, "("))
        depth++;
      if (is(m1, ")") && --depth == 0)
        break;
      m2 = &p->t[i + 1];
      m3 = &p->t[i + 2];
      m4 = &p->t[i + 3];
      if (m1->kind == TK_ID && (!strcmp(m1->text, "packed") || !strcmp(m1->text, "__packed__")))
        pending_packed = 1;
      if (m1->kind == TK_ID && (!strcmp(m1->text, "transparent_union") || !strcmp(m1->text, "__transparent_union__")))
        pending_transparent = 1;
      if (m1->kind == TK_ID && (!strcmp(m1->text, "__vector_size__") || !strcmp(m1->text, "vector_size")) &&
          is(m2, "(")) {
        /* the byte count is a constant expression */
        P sub;
        int j, depth = 0, bad = 0;
        for (j = i + 1; j < p->end; j++) {
          if (is(&p->t[j], "("))
            depth++;
          else if (is(&p->t[j], ")") && --depth == 0)
            break;
        }
        sub.t = p->t;
        sub.i = i + 2;
        sub.end = j;
        pending_vector = ev_cond_at(&sub, &bad);
        if (bad || sub.i != sub.end)
          pending_vector = -1;
      }
      if (m1->kind == TK_ID && (!strcmp(m1->text, "aligned") || !strcmp(m1->text, "__aligned__"))) {
        if (is(m2, "(") && m3->kind == TK_NUM && is(m4, ")"))
          pending_aligned = strtol(m3->text, NULL, 0);
        else
          pending_aligned = 16; /* aligned with no size: the largest alignment on x86-64 */
      }
      if (m1->kind == TK_ID && (!strcmp(m1->text, "__mode__") || !strcmp(m1->text, "mode")) && is(m2, "(") &&
          m3->kind == TK_ID && is(m4, ")"))
        pending_mode = m3->text;
    }
    skip_balanced(p);
    return 1;
  }
  if (!strcmp(k->text, "__attribute__") || !strcmp(k->text, "__attribute") || !strcmp(k->text, "__declspec") ||
      !strcmp(k->text, "__asm__") || !strcmp(k->text, "__asm") || !strcmp(k->text, "asm") ||
      !strcmp(k->text, "_Alignas") || !strcmp(k->text, "__alignof__")) {
    adv(p);
    if (isp(p, "("))
      skip_balanced(p);
    return 1;
  }
  return 0;
}

static int starts_type(P *p) {
  Tok *k = pk(p);
  return k->kind == TK_ID && (builtin_word(k->text) || qual_bit(k->text) || typedef_find(k->text) ||
                              !strcmp(k->text, "struct") || !strcmp(k->text, "union") ||
                              !strcmp(k->text, "enum") || !strcmp(k->text, "const"));
}

static void skip_attrs(P *p) {
  while (skip_attr(p))
    ;
}

static void skip_ext(P *p) {
  while (pk(p)->kind == TK_ID && !strcmp(pk(p)->text, "__extension__"))
    adv(p);
}

/* __extension__ before a declaration: clang's dump has no node for it. Before an expression it has one. */
static int ext_decl(P *p) {
  int k = 0;
  while (pk_at(p, k)->kind == TK_ID && !strcmp(pk_at(p, k)->text, "__extension__"))
    k++;
  if (!k)
    return 0;
  return starts_type(&(P){p->t, p->i + k, p->end}) || is(pk_at(p, k), "typedef") ||
         is(pk_at(p, k), "static") || is(pk_at(p, k), "extern");
}

/* ---- typedef and tag tables ---- */

typedef struct Entry {
  char *name;
  Type *type;
  struct Entry *next;
} Entry;
#define NBUCKET 8192
static Entry *typedefs[NBUCKET];

static unsigned hash(const char *s) {
  unsigned h = 2166136261u;
  while (*s)
    h = (h ^ (unsigned char)*s++) * 16777619u;
  return h % NBUCKET;
}

/* Functions named by a prototype so far. A definition with an empty parameter list takes the prototype of an
 * earlier declaration of its name, as C's composite type does; with none, it stays unprototyped. */
static Entry *protos[NBUCKET];

static void proto_mark(const char *name) {
  Entry *e = xmalloc(sizeof *e);
  unsigned h = hash(name);
  if (proto_seen(name))
    return;
  e->name = xdup(name);
  e->type = NULL;
  e->next = protos[h];
  protos[h] = e;
}

static int proto_seen(const char *name) {
  Entry *e;
  for (e = protos[hash(name)]; e; e = e->next)
    if (!strcmp(e->name, name))
      return 1;
  return 0;
}

/* File-scope variables and functions by name, for sizeof of a name. */
static Entry *vars[NBUCKET];

static void var_add(const char *name, Type *t) {
  Entry *e = xmalloc(sizeof *e);
  unsigned h = hash(name);
  e->name = xdup(name);
  e->type = t;
  e->next = vars[h];
  vars[h] = e;
}

static Type *var_find(const char *name) {
  Entry *e;
  for (e = vars[hash(name)]; e; e = e->next)
    if (!strcmp(e->name, name))
      return e->type;
  return NULL;
}

static Type *typedef_find(const char *name) {
  Entry *e;
  int found;
  Type *lt = local_typedef_find(name, &found);
  if (found)
    return lt;
  for (e = typedefs[hash(name)]; e; e = e->next)
    if (!strcmp(e->name, name))
      return e->type;
  return NULL;
}

static void typedef_add(const char *name, Type *t) {
  Entry *e = xmalloc(sizeof *e);
  unsigned h = hash(name);
  e->name = xdup(name);
  e->type = t;
  e->next = typedefs[h];
  typedefs[h] = e;
}

static Type *builtin_type(const char *spelling) {
  Type *t = mk(K_BUILTIN);
  t->name = xdup(spelling);
  return t;
}

static Type *fn_of(Type *ret, int np, Type **params) {
  Type *f = mk(K_FN);
  int i;
  f->inner = ret;
  f->np = np;
  f->proto = 1;
  f->params = xmalloc((size_t)np * sizeof *f->params);
  f->pnames = xmalloc((size_t)np * sizeof *f->pnames);
  f->ptok = xmalloc((size_t)np * sizeof *f->ptok);
  for (i = 0; i < np; i++) {
    f->params[i] = params[i];
    f->pnames[i] = xdup("");
    f->ptok[i] = NULL;
  }
  return f;
}

static void builtin_fns(void) {
  Type *tg = fn_of(builtin_type("int"), 0, NULL);
  int i;
  static const char *const generic[] = {
      "__builtin_isnan", "__builtin_isinf", "__builtin_isinf_sign", "__builtin_isfinite", "__builtin_isnormal",
      "__builtin_signbit", "__builtin_isgreater", "__builtin_isgreaterequal", "__builtin_isless",
      "__builtin_islessequal", "__builtin_islessgreater", "__builtin_isunordered", NULL};
  Type *cstr = mk(K_PTR), *cc = mk(K_QUAL);
  cc->quals = Q_CONST;
  cc->inner = builtin_type("char");
  cstr->inner = cc;
  var_add("__builtin_nanf", fn_of(builtin_type("float"), 1, &cstr));
  var_add("__builtin_nan", fn_of(builtin_type("double"), 1, &cstr));
  var_add("__builtin_inff", fn_of(builtin_type("float"), 0, NULL));
  var_add("__builtin_inf", fn_of(builtin_type("double"), 0, NULL));
  var_add("__builtin_huge_valf", fn_of(builtin_type("float"), 0, NULL));
  var_add("__builtin_huge_val", fn_of(builtin_type("double"), 0, NULL));
  tg->proto = 0;
  tg->generic = 1;
  for (i = 0; generic[i]; i++)
    var_add(generic[i], tg);
  {
    Type *ll[2];
    ll[0] = builtin_type("long");
    ll[1] = builtin_type("long");
    var_add("__builtin_expect", fn_of(builtin_type("long"), 2, ll));
  }
  var_add("__builtin_unreachable", fn_of(builtin_type("void"), 0, NULL));
  {
    /* the lock-freedom queries take a size and a pointer, and clang declares them with those */
    Type *cv = mk(K_QUAL), *vp = mk(K_PTR), *ps[2];
    cv->quals = Q_CONST | Q_VOLATILE;
    cv->inner = builtin_type("void");
    vp->inner = cv;
    ps[0] = builtin_type("unsigned long");
    ps[1] = vp;
    var_add("__atomic_is_lock_free", fn_of(builtin_type("_Bool"), 2, ps));
    var_add("__atomic_always_lock_free", fn_of(builtin_type("_Bool"), 2, ps));
  }
  {
    Type *cv = mk(K_QUAL), *cvp = mk(K_PTR), *pf;
    cv->quals = Q_CONST;
    cv->inner = builtin_type("void");
    cvp->inner = cv;
    pf = fn_of(builtin_type("void"), 1, &cvp);
    pf->variadic = 1;
    var_add("__builtin_prefetch", pf);
  }
  {
    static const char *const fixed[][3] = {
        {"__builtin_bswap16", "unsigned short", "unsigned short"},
        {"__builtin_bswap32", "unsigned int", "unsigned int"},
        {"__builtin_bswap64", "unsigned long", "unsigned long"},
        {"__builtin_clz", "int", "unsigned int"},
        {"__builtin_clzl", "int", "unsigned long"},
        {"__builtin_clzll", "int", "unsigned long long"},
        {"__builtin_ctz", "int", "unsigned int"},
        {"__builtin_ctzl", "int", "unsigned long"},
        {"__builtin_ctzll", "int", "unsigned long long"},
        {"__builtin_popcount", "int", "unsigned int"},
        {"__builtin_popcountl", "int", "unsigned long"},
        {"__builtin_popcountll", "int", "unsigned long long"},
        {"__builtin_parity", "int", "unsigned int"},
        {"__builtin_parityl", "int", "unsigned long"},
        {"__builtin_parityll", "int", "unsigned long long"},
        {"__builtin_assume", "void", "_Bool"},
    };
    size_t k;
    for (k = 0; k < sizeof fixed / sizeof fixed[0]; k++) {
      Type *pt = builtin_type(fixed[k][2]);
      var_add(fixed[k][0], fn_of(builtin_type(fixed[k][1]), 1, &pt));
    }
  }
  {
    Type *tag = mk(K_TAG), *vp = mk(K_PTR), *vps[2], *start, *end, *copy;
    tag->name = xdup("struct __va_list_tag");
    vp->inner = tag;
    vps[0] = vp;
    vps[1] = vp;
    start = fn_of(builtin_type("void"), 1, vps);
    start->variadic = 1;
    start->vastart = 1;
    var_add("__builtin_va_start", start);
    end = fn_of(builtin_type("void"), 1, vps);
    var_add("__builtin_va_end", end);
    copy = fn_of(builtin_type("void"), 2, vps);
    var_add("__builtin_va_copy", copy);
  }
  var_add("__builtin_trap", fn_of(builtin_type("void"), 0, NULL));
}

static void typedef_builtins(void) {
  Type *va = mk(K_ARR), *tag = mk(K_TAG);
  tag->name = xdup("struct __va_list_tag");
  va->hasn = 1;
  va->n = 1;
  va->inner = tag;
  typedef_add("__builtin_va_list", va);
  typedef_add("__int128_t", builtin_type("__int128"));
  typedef_add("__uint128_t", builtin_type("unsigned __int128"));
}

/* ---- struct, union and enum layout, for sizes and offsets. x86-64 System V: natural alignment, bitfields
 * packed into units of their type, and a packed struct's members unaligned. ---- */

struct Member {
  char *name;   /* "" for an unnamed bitfield or an anonymous struct or union */
  Type *t;
  int anon, has_width, wunknown, packed;
  long width, aligned, offset;
};

struct TagDef {
  char *key;
  int is_union, packed, known, transparent;
  long aligned, size, align;
  Member *m;
  int nm, cm;
  TagDef *next;
};

static TagDef *tagtab[NBUCKET];

static TagDef *tag_find(const char *key) {
  TagDef *d;
  for (d = tagtab[hash(key)]; d; d = d->next)
    if (!strcmp(d->key, key))
      return d;
  return NULL;
}

static void tag_add(TagDef *d) {
  unsigned h = hash(d->key);
  d->next = tagtab[h];
  tagtab[h] = d;
}

static long size_of(Type *t, int *bad);
static long align_of(Type *t, int *bad);

/* The natural size or alignment of a builtin scalar on x86-64 LP64. */
static int builtin_scalar(const char *n, long *size, long *align) {
  static const struct {
    const char *n;
    long size, align;
  } tab[] = {
      {"char", 1, 1},          {"signed char", 1, 1},   {"unsigned char", 1, 1},  {"_Bool", 1, 1},
      {"short", 2, 2},         {"unsigned short", 2, 2}, {"int", 4, 4},           {"unsigned int", 4, 4},
      {"float", 4, 4},         {"long", 8, 8},          {"unsigned long", 8, 8},  {"long long", 8, 8},
      {"unsigned long long", 8, 8}, {"double", 8, 8},   {"long double", 16, 16},  {"__int128", 16, 16},
      {"unsigned __int128", 16, 16}, {"__float128", 16, 16}, {"_Complex float", 8, 4},
      {"_Complex double", 16, 8}, {"_Complex long double", 32, 16}, {"_Complex __float128", 32, 16},
      {"_Float16", 2, 2},      {"__fp16", 2, 2},        {"__bf16", 2, 2},
      {NULL, 0, 0}};
  int i;
  for (i = 0; tab[i].n; i++)
    if (!strcmp(tab[i].n, n)) {
      *size = tab[i].size;
      *align = tab[i].align;
      return 1;
    }
  return 0;
}

static long round_up(long v, long a) {
  return a ? (v + a - 1) / a * a : v;
}

/* The members' offsets and the tag's size and alignment. A member of unknown size makes the tag unknown. */
static void layout(TagDef *d) {
  long bits = 0, maxal = 1, union_size = 0;
  int i;
  d->known = 1;
  for (i = 0; i < d->nm; i++) {
    Member *m = &d->m[i];
    long sz, al;
    int bad = 0;
    Type *t = m->t;
    if (m->wunknown) {
      d->known = 0;
      return;
    }
    if (m->has_width && m->width == 0 && !m->name[0]) {
      /* a zero-width bitfield starts the next unit */
      long unit = 8 * (t ? size_of(t, &bad) : 1);
      if (!d->is_union && unit > 0)
        bits = round_up(bits, unit);
      continue;
    }
    {
      Type *u = t;
      while (u->kind == K_QUAL)
        u = u->inner;
      if (u->kind == K_ARR && !u->hasn) {
        /* a flexible array member: no size of its own, aligned as its element */
        sz = 0;
        al = align_of(u->inner, &bad);
      } else {
        sz = size_of(t, &bad);
        al = align_of(t, &bad);
      }
    }
    if (bad) {
      d->known = 0;
      return;
    }
    if (d->packed || m->packed)
      al = 1;
    if (m->aligned > al)
      al = m->aligned;
    if (!m->has_width) {
      if (d->is_union) {
        if (sz > union_size)
          union_size = sz;
        m->offset = 0;
      } else {
        bits = round_up(bits, al * 8);
        m->offset = bits / 8;
        bits += sz * 8;
      }
      if (al > maxal)
        maxal = al;
    } else {
      long unit = sz * 8, w = m->width;
      if (d->is_union) {
        if ((w + 7) / 8 > union_size)
          union_size = (w + 7) / 8;
        m->offset = 0;
      } else {
        long start = bits;
        if (!d->packed && unit > 0 && start / unit != (start + w - 1) / unit)
          start = round_up(start, unit);
        m->offset = start / 8;
        bits = start + w;
      }
      if (m->name[0] && al > maxal && !d->packed)
        maxal = al;
    }
  }
  if (d->aligned > maxal)
    maxal = d->aligned;
  d->align = maxal;
  d->size = d->is_union ? round_up(union_size, maxal) : round_up((bits + 7) / 8, maxal);
}

/* ---- canonical spelling, as canon.py prints it ---- */

static char *builtin_name(char **w, int n) {
  int cplx = 0, unsig = 0, sig = 0, longs = 0, i, c_char = 0, c_short = 0, c_int128 = 0, c_double = 0,
      c_float = 0, c_void = 0, c_bool = 0, only_int_words = 1, nonempty = 0;
  char buf[64];
  for (i = 0; i < n; i++) {
    const char *x = w[i];
    if (!strcmp(x, "_Complex")) {
      cplx = 1;
      continue;
    }
    if (!strcmp(x, "_Imaginary"))
      return NULL;
    nonempty = 1;
    if (!strcmp(x, "unsigned"))
      unsig = 1;
    else if (!strcmp(x, "signed"))
      sig = 1;
    else if (!strcmp(x, "long"))
      longs++;
    else if (!strcmp(x, "char"))
      c_char = 1;
    else if (!strcmp(x, "short"))
      c_short = 1;
    else if (!strcmp(x, "__int128"))
      c_int128 = 1;
    else if (!strcmp(x, "double"))
      c_double = 1;
    else if (!strcmp(x, "float"))
      c_float = 1;
    else if (!strcmp(x, "void"))
      c_void = 1;
    else if (!strcmp(x, "_Bool"))
      c_bool = 1;
    if (strcmp(x, "int") && strcmp(x, "signed") && strcmp(x, "unsigned"))
      only_int_words = 0;
  }
  if (c_int128)
    snprintf(buf, sizeof buf, "%s", unsig ? "unsigned __int128" : "__int128");
  else if (c_char)
    snprintf(buf, sizeof buf, "%s", unsig ? "unsigned char" : (sig ? "signed char" : "char"));
  else if (c_short)
    snprintf(buf, sizeof buf, "%s", unsig ? "unsigned short" : "short");
  else if (c_double)
    snprintf(buf, sizeof buf, "%s", longs ? "long double" : "double");
  else if (c_float)
    snprintf(buf, sizeof buf, "float");
  else if (c_void)
    snprintf(buf, sizeof buf, "void");
  else if (c_bool)
    snprintf(buf, sizeof buf, "_Bool");
  else if (longs == 2)
    snprintf(buf, sizeof buf, "%s", unsig ? "unsigned long long" : "long long");
  else if (longs == 1)
    snprintf(buf, sizeof buf, "%s", unsig ? "unsigned long" : "long");
  else if (nonempty && only_int_words)
    snprintf(buf, sizeof buf, "%s", unsig ? "unsigned int" : "int");
  else if (!nonempty && (unsig || sig))
    snprintf(buf, sizeof buf, "%s", unsig ? "unsigned int" : "int");
  else {
    buf[0] = '\0';
    for (i = 0; i < n; i++) {
      if (!strcmp(w[i], "_Complex"))
        continue;
      if (buf[0])
        strcat(buf, " ");
      strcat(buf, w[i]);
    }
  }
  if (cplx) {
    char *s = xmalloc(strlen(buf) + 10);
    strcpy(s, "_Complex ");
    strcat(s, buf);
    return s;
  }
  return xdup(buf);
}

typedef struct {
  char *s;
  size_t n, cap;
} Buf;

static void put(Buf *b, const char *s) {
  size_t l = strlen(s);
  if (b->n + l + 1 > b->cap) {
    b->cap = (b->n + l + 1) * 2;
    b->s = realloc(b->s, b->cap);
    if (!b->s) {
      fprintf(stderr, "decls: out of memory\n");
      exit(3);
    }
  }
  memcpy(b->s + b->n, s, l);
  b->n += l;
  b->s[b->n] = '\0';
}

/* A parameter's type after C's adjustments: top-level qualifiers go, an array becomes a pointer, a function a
 * pointer to one. */
static Type *adjust(Type *t) {
  while (t->kind == K_QUAL)
    t = t->inner;
  if (t->kind == K_ARR) {
    Type *p = mk(K_PTR);
    p->inner = t->inner;
    return p;
  }
  if (t->kind == K_FN) {
    Type *p = mk(K_PTR);
    p->inner = t;
    return p;
  }
  return t;
}

/* A declaration's tokens from `from` up to `to`, as clang prints a type: the storage class and the token at `skip`
 * (a name) left out, and with `adj`, an array's dimensions turned into a pointer. A parenthesis means a type this
 * doesn't spell, so NULL. */
static char *spell_tokens(P *p, size_t from, size_t to, size_t skip, int adj) {
  static const char *const storage[] = {"static", "extern", "inline", "__inline", "__inline__", "register", "auto",
                                        NULL};
  Buf b;
  const char *prev = NULL;
  size_t i;
  int skipping = 0, depth = 0;
  memset(&b, 0, sizeof b);
  for (i = from; i < to; i++) {
    Tok *k = &p->t[i];
    const char *cur = k->text;
    int j;
    if (skipping) {
      /* an attribute or an asm name, with its parenthesized operand, is not part of the type */
      if (!strcmp(cur, "("))
        depth++;
      else if (!strcmp(cur, ")") && --depth == 0)
        skipping = 0;
      continue;
    }
    if (!strcmp(cur, "__attribute__") || !strcmp(cur, "__attribute") || !strcmp(cur, "__asm__") ||
        !strcmp(cur, "__asm") || !strcmp(cur, "asm")) {
      skipping = 1;
      depth = 0;
      continue;
    }
    if (i == skip)
      continue;
    /* clang prints the keyword a spelling stands for */
    if (!strcmp(cur, "__restrict") || !strcmp(cur, "__restrict__"))
      cur = "restrict";
    else if (!strcmp(cur, "__volatile") || !strcmp(cur, "__volatile__"))
      cur = "volatile";
    else if (!strcmp(cur, "__const"))
      cur = "const";
    for (j = 0; storage[j]; j++)
      if (!strcmp(cur, storage[j]))
        break;
    if (storage[j])
      continue;
    if (!strcmp(cur, "(")) {
      free(b.s);
      return NULL;
    }
    if (adj && !strcmp(cur, "[")) {
      if (prev && strcmp(prev, "*"))
        put(&b, " ");
      put(&b, "*");
      break;
    }
    if (prev && !(!strcmp(prev, "*") && (!strcmp(cur, "*") || !strcmp(cur, "const") ||
                                         !strcmp(cur, "volatile") || !strcmp(cur, "restrict"))))
      put(&b, " ");
    put(&b, cur);
    prev = cur;
  }
  if (!b.s)
    return xdup("");
  return b.s;
}

static Type *cur_fn; /* the function whose body is being typed, and its name */
static const char *cur_fn_name;

/* A type in C's spelling around a declarator, as clang prints a function's signature: `const char *`. */
static char *c_decl(Type *t, const char *inner) {
  char *out;
  if (t->kind == K_QUAL) {
    static const char *const names[] = {"_Atomic", "const", "restrict", "volatile"};
    static const unsigned bits[] = {Q_ATOMIC, Q_CONST, Q_RESTRICT, Q_VOLATILE};
    char *base = NULL;
    int i;
    size_t n = 0;
    for (i = 0; i < 4; i++)
      if (t->quals & bits[i])
        n += strlen(names[i]) + 1;
    base = xmalloc(n + 1);
    base[0] = 0;
    for (i = 0; i < 4; i++)
      if (t->quals & bits[i]) {
        strcat(base, names[i]);
        strcat(base, " ");
      }
    out = c_decl(t->inner, inner);
    {
      char *r = xmalloc(strlen(base) + strlen(out) + 1);
      strcpy(r, base);
      strcat(r, out);
      free(base);
      free(out);
      return r;
    }
  }
  if (t->kind == K_PTR) {
    char *d = xmalloc(strlen(inner) + 2);
    d[0] = '*';
    strcpy(d + 1, inner);
    out = c_decl(t->inner, d);
    free(d);
    return out;
  }
  {
    const char *base = t->kind == K_BUILTIN || t->kind == K_TAG ? t->name : "?";
    out = xmalloc(strlen(base) + strlen(inner) + 2);
    strcpy(out, base);
    if (inner[0]) {
      strcat(out, " ");
      strcat(out, inner);
    }
    return out;
  }
}

/* __PRETTY_FUNCTION__: the current function's signature, as clang spells it, with no parameter names. */
static char *pretty_signature(void) {
  char *ret = cur_fn->rtxt ? xdup(cur_fn->rtxt) : c_decl(cur_fn->inner, ""), *sig;
  Buf b;
  int i;
  memset(&b, 0, sizeof b);
  put(&b, ret);
  if (ret[strlen(ret) - 1] != '*')
    put(&b, " ");
  put(&b, cur_fn_name);
  put(&b, "(");
  if (cur_fn->np == 0 && cur_fn->proto)
    put(&b, "void");
  for (i = 0; i < cur_fn->np; i++) {
    char *pt = cur_fn->ptxt && cur_fn->ptxt[i] ? xdup(cur_fn->ptxt[i]) : c_decl(adjust(cur_fn->params[i]), "");
    if (i)
      put(&b, ", ");
    put(&b, pt);
    free(pt);
  }
  if (cur_fn->variadic)
    put(&b, cur_fn->np ? ", ..." : "...");
  put(&b, ")");
  sig = xdup(b.s);
  free(b.s);
  free(ret);
  return sig;
}

/* A parameter's own row keeps its qualifiers, such as restrict, and decays only an array or a function. */
static Type *decay_param(Type *t) {
  Type *inner = t;
  Type *p;
  unsigned pq;
  while (inner->kind == K_QUAL)
    inner = inner->inner;
  if (inner->kind != K_ARR && inner->kind != K_FN)
    return t;
  p = mk(K_PTR);
  p->inner = inner->kind == K_ARR ? inner->inner : inner;
  /* the qualifiers stay on the pointer: the declared ones, and those in the brackets */
  pq = quals_of(t) | (inner->kind == K_ARR ? inner->quals : 0);
  if (!pq)
    return p;
  {
    Type *out = mk(K_QUAL);
    out->quals = pq;
    out->inner = p;
    return out;
  }
}

static void canon(Buf *b, Type *t) {
  char num[32];
  switch (t->kind) {
  case K_BUILTIN:
  case K_TAG:
    put(b, t->name);
    break;
  case K_QUAL: {
    static const char *const names[] = {"_Atomic", "const", "restrict", "volatile"};
    static const unsigned bits[] = {Q_ATOMIC, Q_CONST, Q_RESTRICT, Q_VOLATILE};
    int i, first = 1;
    for (i = 0; i < 4; i++)
      if (t->quals & bits[i]) {
        if (!first)
          put(b, " ");
        put(b, names[i]);
        first = 0;
      }
    put(b, "(");
    canon(b, t->inner);
    put(b, ")");
    break;
  }
  case K_PTR:
    put(b, "ptr(");
    canon(b, t->inner);
    put(b, ")");
    break;
  case K_VEC:
    snprintf(num, sizeof num, "vector(%ld,", t->n);
    put(b, num);
    canon(b, t->inner);
    put(b, ")");
    break;
  case K_ARR:
    put(b, "arr(");
    if (t->hasn) {
      snprintf(num, sizeof num, "%ld", t->n);
      put(b, num);
    } else
      put(b, "?");
    put(b, ",");
    canon(b, t->inner);
    put(b, ")");
    break;
  case K_FN: {
    int i;
    put(b, t->proto ? "fn(" : "fnu(");
    for (i = 0; i < t->np; i++) {
      if (i)
        put(b, ",");
      canon(b, adjust(t->params[i]));
    }
    if (t->variadic)
      put(b, t->np ? ",..." : "...");
    put(b, ")->");
    canon(b, t->inner);
    break;
  }
  }
}

static char *spell(Type *t) {
  Buf b = {0};
  canon(&b, t);
  return b.s ? b.s : xdup("");
}

/* The same type as C spells it, as a type name: "const struct X *", "float (*)(int)". The hub compares and
 * writes types this way; the canonical spelling is for the comparison with clang. */
static Type *unq(Type *t);

static char *join3(const char *a, const char *sep, const char *b) {
  size_t la = strlen(a), ls = strlen(sep), lb = strlen(b);
  char *r = xmalloc(la + ls + lb + 1);
  memcpy(r, a, la);
  memcpy(r + la, sep, ls);
  memcpy(r + la + ls, b, lb + 1);
  return r;
}

static char *cdecl_of(Type *t, const char *d);

/* the parameters of fn, as a list: "int, float", or "void" for a prototype with none */
static char *cdecl_params(Type *fn) {
  char *r = xdup(fn->np || !fn->proto ? "" : "void");
  int i;
  for (i = 0; i < fn->np; i++) {
    char *s = cdecl_of(fn->params[i], ""), *n = join3(r, i ? ", " : "", s);
    free(r);
    free(s);
    r = n;
  }
  if (fn->variadic) {
    char *n = join3(r, fn->np ? ", " : "", "...");
    free(r);
    r = n;
  }
  return r;
}

static char *cdecl_of(Type *t, const char *d) {
  char *r;
  int ext = d && *d;
  switch (t->kind) {
  case K_BUILTIN:
  case K_TAG:
    return ext ? join3(t->name, " ", d) : xdup(t->name);
  case K_QUAL: {
    static const char *const names[] = {"_Atomic", "const", "restrict", "volatile"};
    static const unsigned bits[] = {Q_ATOMIC, Q_CONST, Q_RESTRICT, Q_VOLATILE};
    char q[64] = "";
    int i;
    for (i = 0; i < 4; i++)
      if (t->quals & bits[i]) {
        if (q[0])
          strcat(q, " ");
        strcat(q, names[i]);
      }
    if (unq(t->inner) == t->inner && t->inner->kind == K_PTR) {
      /* a qualified pointer: its qualifiers follow the star */
      char *nd = join3("* ", q, ext ? " " : "");
      char *all = ext ? join3(nd, "", d) : nd;
      r = cdecl_of(t->inner->inner, all);
      if (ext)
        free(all);
      free(nd);
      return r;
    }
    r = cdecl_of(t->inner, d);
    {
      char *out = join3(q, " ", r);
      free(r);
      return out;
    }
  }
  case K_PTR: {
    int wrap = unq(t->inner)->kind == K_FN || unq(t->inner)->kind == K_ARR;
    char *nd = xdup("*");
    char *x;
    if (ext) {
      x = join3(nd, "", d);
      free(nd);
      nd = x;
    }
    if (wrap) {
      x = join3("(", nd, ")");
      free(nd);
      nd = x;
    }
    r = cdecl_of(t->inner, nd);
    free(nd);
    return r;
  }
  case K_ARR: {
    char num[32], *nd, *x;
    if (t->hasn)
      snprintf(num, sizeof num, "%ld", t->n);
    else
      num[0] = 0;
    nd = join3("[", num, "]");
    if (ext) {
      x = join3(d, "", nd);
      free(nd);
      nd = x;
    }
    r = cdecl_of(t->inner, nd);
    free(nd);
    return r;
  }
  case K_FN: {
    char *ps = cdecl_params(t), *nd, *x;
    x = join3("(", ps, ")");
    free(ps);
    nd = x;
    if (ext) {
      x = join3(d, "", nd);
      free(nd);
      nd = x;
    }
    r = cdecl_of(t->inner, nd);
    free(nd);
    return r;
  }
  default:
    return xdup("?");
  }
}

static char *cspell(Type *t) {
  return cdecl_of(t, "");
}

/* ---- output ---- */

static int quiet; /* parsing the builtins' prelude: its declarations are typed, but not printed */

static int c_types; /* DECLS_C=1: the types print as C type names, for the hub */

static void row(Tok *where, const char *kind, const char *name, Type *t) {
  char *c;
  /* a declaration inside a function body is a local: its type is used, but its row is not printed */
  if (body_active || quiet)
    return;
  c = c_types ? cspell(t) : spell(t);
  printf("%s\t%d\t%d\t%s\t%s\t%s\n", basename_of(files[where->file]), where->line, where->col, kind, name, c);
  free(c);
}

/* ---- constant expressions, for array sizes: integers, sizeof of a type, the usual operators. Anything else,
 * such as an enumerator or a struct's size, is unknown, and the size prints as '?' ---- */

static Type *type_name_at(P *p);
static long size_of(Type *t, int *bad);

static int op_level(Tok *k) {
  static const char *const lv[][3] = {{"||", NULL, NULL}, {"&&", NULL, NULL}, {"|", NULL, NULL},
                                      {"^", NULL, NULL},  {"&", NULL, NULL},  {"==", "!=", NULL},
                                      {"<", ">", "<=|>="}, {"<<", ">>", NULL}, {"+", "-", NULL},
                                      {"*", "/", "%"}};
  int level, j;
  if (k->kind != TK_PUNCT)
    return -1;
  for (level = 0; level < 10; level++)
    for (j = 0; j < 3; j++) {
      const char *o = lv[level][j];
      if (!o)
        continue;
      if (!strcmp(o, "<=|>=")) {
        if (!strcmp(k->text, "<=") || !strcmp(k->text, ">="))
          return level;
        continue;
      }
      if (!strcmp(o, k->text))
        return level;
    }
  return -1;
}

static long ev_cond(P *p, int *bad);
static void soft_expect(P *p, const char *s, int *bad);

static long literal_bytes(const char *text);

static long ev_unary(P *p, int *bad) {
  Tok *k = pk(p);
  if (is(k, "-") || is(k, "+") || is(k, "~") || is(k, "!")) {
    char op = k->text[0];
    long v;
    adv(p);
    v = ev_unary(p, bad);
    return op == '-' ? -v : op == '+' ? v : op == '~' ? ~v : !v;
  }
  if (is(k, "(")) {
    long v;
    adv(p);
    if (starts_type(p)) {
      /* a cast: the value of the operand, which is what the sizes here need */
      if (!type_name_at(p))
        *bad = 1;
      soft_expect(p, ")", bad);
      return ev_unary(p, bad);
    }
    v = ev_cond(p, bad);
    soft_expect(p, ")", bad);
    return v;
  }
  if (is(k, "sizeof") && (pk_at(p, 1)->kind == TK_STR || (is(pk_at(p, 1), "(") && pk_at(p, 2)->kind == TK_STR))) {
    /* sizeof of a string literal: its bytes and the terminator */
    int paren = is(pk_at(p, 1), "(");
    long n = 0;
    adv(p);
    if (paren)
      adv(p);
    while (pk(p)->kind == TK_STR) {
      if (pk(p)->text[0] != '"')
        *bad = 1;
      n += literal_bytes(pk(p)->text);
      adv(p);
    }
    if (paren)
      soft_expect(p, ")", bad);
    return n + 1;
  }
  if (is(k, "sizeof")) {
    /* sizeof of a variable's name: its type is the file-scope declaration's */
    Tok *idt = NULL;
    int paren = 0;
    Type *vt;
    if (is(pk_at(p, 1), "(") && pk_at(p, 2)->kind == TK_ID && is(pk_at(p, 3), ")")) {
      idt = pk_at(p, 2);
      paren = 1;
    } else if (pk_at(p, 1)->kind == TK_ID)
      idt = pk_at(p, 1);
    if (idt && (vt = var_find(idt->text)) != NULL && !typedef_find(idt->text)) {
      adv(p);
      if (paren) {
        adv(p);
        adv(p);
        adv(p);
      } else
        adv(p);
      return size_of(vt, bad);
    }
  }
  if (is(k, "sizeof")) {
    Type *t;
    adv(p);
    if (!isp(p, "("))
      goto unknown;
    adv(p);
    t = type_name_at(p);
    if (!t)
      goto unknown;
    soft_expect(p, ")", bad);
    return size_of(t, bad);
  }
  if (is(k, "__builtin_offsetof") || is(k, "offsetof")) {
    Type *tt;
    long off = 0;
    adv(p);
    if (!isp(p, "("))
      goto unknown;
    adv(p);
    tt = type_name_at(p);
    if (!tt)
      goto unknown;
    soft_expect(p, ",", bad);
    for (;;) {
      Tok *mn = pk(p);
      Member *mem;
      long o = 0;
      if (mn->kind != TK_ID) {
        *bad = 1;
        break;
      }
      adv(p);
      mem = find_member(tt, mn->text, &o);
      if (!mem) {
        *bad = 1;
        break;
      }
      off += o;
      tt = mem->t;
      if (isp(p, ".")) {
        adv(p);
        continue;
      }
      break;
    }
    soft_expect(p, ")", bad);
    return off;
  }
  if (is(k, "__alignof__") || is(k, "_Alignof") || is(k, "__alignof") || is(k, "alignof")) {
    Type *tt;
    adv(p);
    if (!isp(p, "("))
      goto unknown;
    adv(p);
    tt = type_name_at(p);
    if (!tt)
      goto unknown;
    soft_expect(p, ")", bad);
    return align_of(tt, bad);
  }
  if (k->kind == TK_ID) {
    int known = 0;
    long v = enum_value(k->text, &known);
    adv(p);
    if (!known)
      *bad = 1;
    return v;
  }
  if (k->kind == TK_STR && k->text[0] == '\'') {
    /* a character constant: the one byte it stands for, with the simple escapes */
    const char *t = k->text + 1;
    long v = 0;
    adv(p);
    if (*t == '\\') {
      static const char esc[] = "ntr0\\'\"abfv";
      static const long val[] = {10, 9, 13, 0, '\\', '\'', '"', 7, 8, 12, 11};
      const char *q = strchr(esc, t[1]);
      if (!q || !t[1])
        *bad = 1;
      else
        v = val[q - esc];
    } else
      v = (unsigned char)*t;
    return v;
  }
  if (k->kind == TK_NUM) {
    char *end;
    long v = strtol(k->text, &end, 0);
    for (; *end; end++)
      if (*end != 'u' && *end != 'U' && *end != 'l' && *end != 'L')
        goto unknown;
    adv(p);
    return v;
  }
unknown:
  *bad = 1;
  if (pk(p)->kind != TK_EOF)
    adv(p);
  return 0;
}

static long ev_bin(P *p, int *bad, int level) {
  long v;
  if (level > 9)
    return ev_unary(p, bad);
  v = ev_bin(p, bad, level + 1);
  while (op_level(pk(p)) == level) {
    char *op = xdup(pk(p)->text);
    long r;
    adv(p);
    r = ev_bin(p, bad, level + 1);
    if (!strcmp(op, "||")) v = v || r;
    else if (!strcmp(op, "&&")) v = v && r;
    else if (!strcmp(op, "|")) v = v | r;
    else if (!strcmp(op, "^")) v = v ^ r;
    else if (!strcmp(op, "&")) v = v & r;
    else if (!strcmp(op, "==")) v = v == r;
    else if (!strcmp(op, "!=")) v = v != r;
    else if (!strcmp(op, "<")) v = v < r;
    else if (!strcmp(op, ">")) v = v > r;
    else if (!strcmp(op, "<=")) v = v <= r;
    else if (!strcmp(op, ">=")) v = v >= r;
    else if (!strcmp(op, "<<")) v = v << r;
    else if (!strcmp(op, ">>")) v = v >> r;
    else if (!strcmp(op, "+")) v = v + r;
    else if (!strcmp(op, "-")) v = v - r;
    else if (!strcmp(op, "*")) v = v * r;
    else if (!strcmp(op, "/") || !strcmp(op, "%")) {
      if (!r) {
        *bad = 1;
        r = 1;
      }
      v = !strcmp(op, "/") ? v / r : v % r;
    }
    free(op);
  }
  return v;
}

typedef struct {
  char *name;
  long value;
  int known;
} Enumerator;
static Enumerator *enumerators;
static int nenum, cenum;

/* The enum tags with a negative enumerator: their compatible type is int, and otherwise unsigned int. */
static char **neg_enums;
static int nneg_enums, cneg_enums;

static void enum_negative_mark(const char *tag) {
  if (nneg_enums == cneg_enums) {
    cneg_enums = cneg_enums ? cneg_enums * 2 : 16;
    neg_enums = realloc(neg_enums, (size_t)cneg_enums * sizeof *neg_enums);
  }
  neg_enums[nneg_enums++] = xdup(tag);
}

static int enum_negative(const char *tag) {
  int i;
  for (i = 0; i < nneg_enums; i++)
    if (!strcmp(neg_enums[i], tag))
      return 1;
  return 0;
}

static void enum_add(const char *name, long value, int known) {
  if (nenum == cenum) {
    cenum = cenum ? cenum * 2 : 256;
    enumerators = realloc(enumerators, (size_t)cenum * sizeof *enumerators);
  }
  enumerators[nenum].name = xdup(name);
  enumerators[nenum].value = value;
  enumerators[nenum].known = known;
  nenum++;
}

/* The value of an enumerator: the last one of that name, as a later declaration shadows an earlier one. */
static long enum_value(const char *name, int *known) {
  int i;
  for (i = nenum - 1; i >= 0; i--)
    if (!strcmp(enumerators[i].name, name)) {
      *known = enumerators[i].known;
      return enumerators[i].value;
    }
  *known = 0;
  return 0;
}

static long ev_cond_at(P *p, int *bad) {
  return ev_cond(p, bad);
}

static void soft_expect(P *p, const char *s, int *bad) {
  if (isp(p, s))
    adv(p);
  else
    *bad = 1;
}

static long ev_cond(P *p, int *bad) {
  long c = ev_bin(p, bad, 0), a, b;
  if (!isp(p, "?"))
    return c;
  adv(p);
  a = ev_cond(p, bad);
  soft_expect(p, ":", bad);
  b = ev_cond(p, bad);
  return c ? a : b;
}

static TagDef *def_of(Type *t) {
  return t->def ? t->def : tag_find(t->name);
}

/* The size of a type. A struct or union's comes from its layout; an enum is an int. Anything else unknown. */
static long size_of(Type *t, int *bad) {
  switch (t->kind) {
  case K_QUAL:
    return size_of(t->inner, bad);
  case K_PTR:
    return 8;
  case K_FN:
    break;
  case K_ARR:
    if (!t->hasn) {
      *bad = 1;
      return 0;
    }
    return t->n * size_of(t->inner, bad);
  case K_VEC:
    return t->n * size_of(t->inner, bad);
  case K_BUILTIN: {
    long sz, al;
    if (builtin_scalar(t->name, &sz, &al))
      return sz;
    break;
  }
  case K_TAG: {
    TagDef *d;
    if (!strncmp(t->name, "enum ", 5))
      return 4;
    d = def_of(t);
    if (d && d->known)
      return d->size;
    break;
  }
  default:
    break;
  }
  *bad = 1;
  return 0;
}

static long align_of(Type *t, int *bad) {
  switch (t->kind) {
  case K_QUAL:
    return align_of(t->inner, bad);
  case K_PTR:
    return 8;
  case K_ARR:
    return align_of(t->inner, bad);
  case K_VEC:
    return size_of(t, bad);
  case K_BUILTIN: {
    long sz, al;
    if (builtin_scalar(t->name, &sz, &al))
      return al;
    break;
  }
  case K_TAG: {
    TagDef *d;
    if (!strncmp(t->name, "enum ", 5))
      return 4;
    d = def_of(t);
    if (d && d->known)
      return d->align;
    break;
  }
  default:
    break;
  }
  *bad = 1;
  return 0;
}

/* The offset of member `name` in a struct or union, searching anonymous members too, and the member itself. */
static Member *find_member(Type *t, const char *name, long *off) {
  TagDef *d = def_of(t);
  int i;
  if (!d || !d->known)
    return NULL;
  for (i = 0; i < d->nm; i++) {
    Member *m = &d->m[i];
    if (!m->anon && m->name[0] && !strcmp(m->name, name)) {
      *off += m->offset;
      return m;
    }
    if (m->anon) {
      long sub = 0;
      Member *r = find_member(m->t, name, &sub);
      if (r) {
        *off += m->offset + sub;
        return r;
      }
    }
  }
  return NULL;
}

/* ---- the grammar ---- */

typedef struct {
  int td;
  unsigned quals;
  int nwords;
  char *words[32];
  Type *type;
} Spec;

static Type *parse_tag(P *p, Spec *s);
static int starts_type(P *p);
static Type *declarator(P *p, Type *base, char **name, Tok **at);
static Type *suffixes(P *p, Type *t);

static void spec(P *p, Spec *s) {
  memset(s, 0, sizeof *s);
  for (;;) {
    Tok *k = pk(p);
    if (k->kind != TK_ID) {
      if (skip_attr(p))
        continue;
      break;
    }
    if (!strcmp(k->text, "typedef")) {
      s->td = 1;
      adv(p);
    } else if (storage_word(k->text) || nullability(k->text)) {
      adv(p);
    } else if (!strcmp(k->text, "_Atomic") && is(pk_at(p, 1), "(")) {
      /* _Atomic(type) names a type, unlike the _Atomic qualifier */
      Type *inner;
      adv(p);
      adv(p);
      inner = type_name_at(p);
      if (!inner)
        die(files[k->file], k->line, "_Atomic of something that isn't a type", NULL);
      expect(p, ")");
      s->type = inner;
      s->quals |= Q_ATOMIC;
    } else if (qual_bit(k->text)) {
      s->quals |= qual_bit(k->text);
      adv(p);
    } else if (skip_attr(p)) {
      continue;
    } else if (builtin_word(k->text)) {
      if (s->nwords == 32)
        die(files[k->file], k->line, "too many type words", NULL);
      s->words[s->nwords++] = !strcmp(k->text, "__signed__") || !strcmp(k->text, "__signed") ? "signed" : k->text;
      adv(p);
    } else if (!strcmp(k->text, "struct") || !strcmp(k->text, "union") || !strcmp(k->text, "enum")) {
      if (s->type || s->nwords)
        break;
      s->type = parse_tag(p, s);
    } else if (!s->type && !s->nwords && typedef_find(k->text)) {
      s->type = typedef_find(k->text);
      adv(p);
    } else
      break;
  }
  if (!s->type) {
    if (!s->nwords && !s->quals)
      die(files[pk(p)->file], pk(p)->line, "no type specifier", pk(p)->text);
    if (!s->nwords)
      die(files[pk(p)->file], pk(p)->line, "implicit int", NULL);
    {
      char *n = builtin_name(s->words, s->nwords);
      if (!n)
        die(files[pk(p)->file], pk(p)->line, "unsupported type words", NULL);
      s->type = builtin_type(n);
    }
  }
  if (s->quals) {
    Type *q = mk(K_QUAL);
    q->quals = s->quals;
    q->inner = s->type;
    s->type = q;
  }
}

/* A struct, union or enum: its key, and for a struct or union with a body, its members as FieldDecl rows. */
static void add_member(TagDef *d, const char *name, Type *t, int anon, int has_width, int wunknown,
                       long width, long aligned) {
  Member *m;
  if (d->nm == d->cm) {
    d->cm = d->cm ? d->cm * 2 : 8;
    d->m = realloc(d->m, (size_t)d->cm * sizeof *d->m);
  }
  m = &d->m[d->nm++];
  m->name = xdup(name);
  m->t = t;
  m->anon = anon;
  m->has_width = has_width;
  m->wunknown = wunknown;
  m->width = width;
  m->aligned = aligned;
  m->packed = 0;
  m->offset = 0;
}

static Type *parse_tag(P *p, Spec *s) {
  Tok *kw = pk(p), *name = NULL;
  Type *t = mk(K_TAG);
  char key[512];
  int tpacked;
  long talign;
  TagDef *d;
  (void)s;
  adv(p);
  pending_packed = 0;
  pending_aligned = 0;
  skip_attrs(p);
  if (pk(p)->kind == TK_ID && !isp(p, "{")) {
    name = pk(p);
    adv(p);
  }
  if (name)
    snprintf(key, sizeof key, "%s %s", kw->text, name->text);
  else
    snprintf(key, sizeof key, "%s @%s:%d", kw->text, basename_of(files[kw->file]), kw->line);
  t->name = xdup(key);
  skip_attrs(p);
  tpacked = pending_packed;
  talign = pending_aligned;
  if (!isp(p, "{"))
    return t;
  if (!strcmp(kw->text, "enum")) {
    long next = 0;
    int neg = 0;
    adv(p);
    while (!isp(p, "}")) {
      Tok *en = pk(p);
      int bad = 0;
      long v = next;
      if (en->kind != TK_ID)
        die(files[en->file], en->line, "enumerator", en->text);
      adv(p);
      if (isp(p, "=")) {
        P sub;
        int depth = 0;
        adv(p);
        sub.t = p->t;
        sub.i = p->i;
        while (p->i < p->end) {
          Tok *k = pk(p);
          if (is(k, "(") || is(k, "[") || is(k, "{"))
            depth++;
          else if (is(k, ")") || is(k, "]") || is(k, "}")) {
            if (!depth)
              break;
            depth--;
          } else if (is(k, ",") && !depth)
            break;
          adv(p);
        }
        sub.end = p->i;
        {
          P whole = sub;
          v = ev_cond(&sub, &bad);
          if (sub.i != sub.end)
            bad = 1;
          if (body_active)
            enumerator_rows(&whole);
        }
      }
      enum_add(en->text, v, !bad);
      if (v < 0)
        neg = 1;
      next = v + 1;
      if (isp(p, ","))
        adv(p);
    }
    if (neg)
      enum_negative_mark(t->name);
    adv(p);
    return t;
  }
  d = xmalloc(sizeof *d);
  memset(d, 0, sizeof *d);
  d->key = xdup(t->name);
  d->is_union = !strcmp(kw->text, "union");
  adv(p);
  while (!isp(p, "}")) {
    Spec m;
    Tok *mstart;
    if (pk(p)->kind == TK_EOF)
      die(files[kw->file], kw->line, "unclosed struct", NULL);
    if (isp(p, ";")) {
      adv(p);
      continue;
    }
    mstart = pk(p);
    spec(p, &m);
    if (isp(p, ";")) {
      /* an anonymous struct or union member: clang's FieldDecl for it is implicit, so it's not listed */
      if (m.type->kind == K_TAG && strstr(m.type->name, " @"))
        add_member(d, "", m.type, 1, 0, 0, 0, 0);
      adv(p);
      continue;
    }
    for (;;) {
      char *name2 = NULL;
      Tok *at = NULL;
      Type *ty;
      int has_width = 0, wunknown = 0;
      long width = 0, aligned;
      pending_packed = 0;
      pending_aligned = 0;
      ty = declarator(p, m.type, &name2, &at);
      if (isp(p, ":")) {
        /* a bitfield: its width is a constant expression */
        P sub;
        int depth = 0, bad = 0;
        adv(p);
        sub.t = p->t;
        sub.i = p->i;
        while (p->i < p->end) {
          Tok *k = pk(p);
          if (is(k, "(") || is(k, "[") || is(k, "{"))
            depth++;
          else if (is(k, ")") || is(k, "]") || is(k, "}")) {
            if (!depth)
              break;
            depth--;
          } else if ((is(k, ",") || is(k, ";")) && !depth)
            break;
          adv(p);
        }
        sub.end = p->i;
        width = ev_cond(&sub, &bad);
        if (sub.i != sub.end)
          bad = 1;
        has_width = !bad;
        wunknown = bad;
      }
      skip_attrs(p);
      aligned = pending_aligned;
      if (!name2 && !has_width)
        die(files[kw->file], kw->line, "member without a name", NULL);
      if (name2)
        row(at, "FieldDecl", name2, ty);
      else
        /* an unnamed bit-field is a FieldDecl with no name, placed at its declaration's first token */
        row(mstart, "FieldDecl", "", ty);
      add_member(d, name2 ? name2 : "", ty, 0, has_width, wunknown, width, aligned);
      if (isp(p, ",")) {
        adv(p);
        continue;
      }
      expect(p, ";");
      break;
    }
  }
  adv(p);
  pending_packed = 0;
  pending_aligned = 0;
  pending_transparent = 0;
  skip_attrs(p);
  d->packed = tpacked || pending_packed;
  d->transparent = pending_transparent;
  d->aligned = talign > pending_aligned ? talign : pending_aligned;
  layout(d);
  tag_add(d);
  t->def = d;
  return t;
}

/* A declarator: its pointers, a nested declarator in parentheses, a name, and its suffixes. The name's token
 * is returned too, for the line clang reports. */
static Type *declarator(P *p, Type *base, char **name, Tok **at) {
  Type *t = base;
  for (;;) {
    if (skip_attr(p))
      continue;
    if (isp(p, "*")) {
      unsigned q = 0;
      Type *ptr;
      adv(p);
      for (;;) {
        Tok *k = pk(p);
        if (k->kind == TK_ID && qual_bit(k->text)) {
          q |= qual_bit(k->text);
          adv(p);
        } else if (k->kind == TK_ID && nullability(k->text)) {
          adv(p);
        } else if (skip_attr(p)) {
          continue;
        } else
          break;
      }
      ptr = mk(K_PTR);
      ptr->inner = t;
      t = ptr;
      if (q) {
        Type *qt = mk(K_QUAL);
        qt->quals = q;
        qt->inner = t;
        t = qt;
      }
      continue;
    }
    break;
  }
  if (isp(p, "(")) {
    Tok *n1 = pk_at(p, 1);
    int nested = is(n1, "*") || is(n1, "(") || is(n1, "__attribute__") || is(n1, "__extension__") ||
                 is(n1, "^") ||
                 (n1->kind == TK_ID && !builtin_word(n1->text) && !typedef_find(n1->text) &&
                  !qual_bit(n1->text) && !storage_word(n1->text) && is(pk_at(p, 2), ")"));
    if (nested) {
      P sub;
      int depth = 1, start, close;
      adv(p);
      start = p->i;
      while (depth) {
        Tok *k = pk(p);
        if (k->kind == TK_EOF)
          die(files[k->file], k->line, "unclosed declarator", NULL);
        if (is(k, "("))
          depth++;
        else if (is(k, ")"))
          depth--;
        adv(p);
      }
      close = p->i - 1;
      {
        Type *t2 = suffixes(p, t);
        sub.t = p->t;
        sub.i = start;
        sub.end = close;
        t = declarator(&sub, t2, name, at);
        if (sub.i != sub.end)
          die(files[pk(&sub)->file], pk(&sub)->line, "declarator not fully read", NULL);
      }
      return t;
    }
  }
  if (pk(p)->kind == TK_ID && !builtin_word(pk(p)->text) && !qual_bit(pk(p)->text) &&
      !storage_word(pk(p)->text) && !nullability(pk(p)->text)) {
    *name = pk(p)->text;
    *at = pk(p);
    adv(p);
  }
  return suffixes(p, t);
}

/* The array and function suffixes of a declarator, applied as C applies them: the last one binds to the base
 * first. */
static Type *suffixes(P *p, Type *t) {
  Type **items = NULL;
  int ni = 0, ci = 0, i;
  for (;;) {
    skip_attrs(p);
    if (isp(p, "[")) {
      Type *a = mk(K_ARR);
      int depth = 0, close, bad = 0;
      long v;
      P sub;
      adv(p);
      /* qualifiers in a parameter's brackets are the pointer's it decays to */
      while (is(pk(p), "static") || is(pk(p), "const") || is(pk(p), "restrict") || is(pk(p), "__restrict") ||
             is(pk(p), "volatile")) {
        if (is(pk(p), "const"))
          a->quals |= Q_CONST;
        else if (is(pk(p), "restrict") || is(pk(p), "__restrict"))
          a->quals |= Q_RESTRICT;
        else if (is(pk(p), "volatile"))
          a->quals |= Q_VOLATILE;
        adv(p);
      }
      sub.t = p->t;
      sub.i = p->i;
      for (close = p->i; close < p->end; close++) {
        Tok *k = &p->t[close];
        if (is(k, "[") || is(k, "(") || is(k, "{"))
          depth++;
        else if (is(k, "]") || is(k, ")") || is(k, "}")) {
          if (!depth)
            break;
          depth--;
        }
      }
      if (close >= p->end)
        die(files[pk(p)->file], pk(p)->line, "unclosed array", NULL);
      sub.end = close;
      if (sub.i < sub.end) {
        size_t at0 = sub.i;
        v = ev_cond(&sub, &bad);
        if (sub.i != sub.end)
          bad = 1;
        if (bad && body_active && is(&p->t[at0], "sizeof") && is(&p->t[at0 + 1], "("))
          v = body_sizeof(p, at0 + 2, close, &bad);
        if (!bad) {
          a->hasn = 1;
          a->n = v;
        }
      }
      p->i = close;
      expect(p, "]");
      if (ni == ci) {
        ci = ci ? ci * 2 : 4;
        items = realloc(items, (size_t)ci * sizeof *items);
      }
      items[ni++] = a;
    } else if (isp(p, "(")) {
      Type *f = mk(K_FN);
      adv(p);
      if (isp(p, ")")) {
        f->proto = 0;
      } else if (is(pk(p), "void") && is(pk_at(p, 1), ")")) {
        f->proto = 1;
        adv(p);
      } else {
        f->proto = 1;
        for (;;) {
          Spec ps;
          Type *pt;
          char *pname = NULL;
          Tok *pat = NULL;
          if (isp(p, "...")) {
            f->variadic = 1;
            adv(p);
            break;
          }
          size_t pfrom = p->i;
          long pvec;
          pending_vector = 0;
          spec(p, &ps);
          /* a vector attribute before a parameter's type is the type's: the base, as for a declaration */
          pvec = pending_vector;
          pending_vector = 0;
          if (pvec)
            ps.type = apply_vector(ps.type, pvec);
          pt = declarator(p, ps.type, &pname, &pat);
          f->params = realloc(f->params, (size_t)(f->np + 1) * sizeof *f->params);
          f->pnames = realloc(f->pnames, (size_t)(f->np + 1) * sizeof *f->pnames);
          f->ptok = realloc(f->ptok, (size_t)(f->np + 1) * sizeof *f->ptok);
          f->ptxt = realloc(f->ptxt, (size_t)(f->np + 1) * sizeof *f->ptxt);
          {
            /* an array typedef's decay is clang's canonical pointer, not the name written: the fallback spells it */
            int bracket = 0, j;
            Type *pu = pt;
            for (j = (int)pfrom; j < (int)p->i; j++)
              if (is(&p->t[j], "["))
                bracket = 1;
            while (pu->kind == K_QUAL)
              pu = pu->inner;
            f->ptxt[f->np] = !bracket && pu->kind == K_ARR
                                 ? NULL
                                 : spell_tokens(p, pfrom, p->i, pat ? (size_t)(pat - p->t) : (size_t)-1, 1);
          }
          f->params[f->np] = pt;
          f->pnames[f->np] = pname ? xdup(pname) : xdup("");
          /* clang places an unnamed parameter at the token that ends it: the comma or parenthesis after */
          f->ptok[f->np] = pat ? pat : pk(p);
          f->np++;
          if (isp(p, ",")) {
            adv(p);
            continue;
          }
          break;
        }
      }
      expect(p, ")");
      if (ni == ci) {
        ci = ci ? ci * 2 : 4;
        items = realloc(items, (size_t)ci * sizeof *items);
      }
      items[ni++] = f;
    } else
      break;
  }
  for (i = ni - 1; i >= 0; i--) {
    items[i]->inner = t;
    t = items[i];
  }
  free(items);
  return t;
}

static Type *type_name_at(P *p) {
  Spec s;
  Type *t;
  char *name = NULL;
  Tok *at = NULL;
  if (!starts_type(p))
    return NULL;
  spec(p, &s);
  t = declarator(p, s.type, &name, &at);
  if (name)
    return NULL;
  return t;
}

/* A scalar under __vector_size__(bytes): a vector of bytes / size lanes. */
static Type *apply_vector(Type *t, long bytes) {
  int bad = 0;
  long elem = size_of(t, &bad);
  Type *v;
  if (bad || elem <= 0 || bytes % elem) {
    v = mk(K_BUILTIN);
    v->name = xdup("?vector");
    return v;
  }
  v = mk(K_VEC);
  v->n = bytes / elem;
  v->hasn = 1;
  v->inner = t;
  return v;
}

/* A builtin's type under a __mode__: the widths of x86-64 LP64, which is what clang gives. */
static Type *apply_mode(Type *t, const char *mode) {
  const char *n;
  int uns;
  if (t->kind != K_BUILTIN)
    return t;
  n = t->name;
  uns = !strncmp(n, "unsigned ", 9);
  if (!strcmp(mode, "__word__") || !strcmp(mode, "word") || !strcmp(mode, "__DI__") || !strcmp(mode, "DI"))
    return builtin_type(uns ? "unsigned long" : "long");
  if (!strcmp(mode, "__SI__") || !strcmp(mode, "SI"))
    return builtin_type(uns ? "unsigned int" : "int");
  if (!strcmp(mode, "__HI__") || !strcmp(mode, "HI"))
    return builtin_type(uns ? "unsigned short" : "short");
  if (!strcmp(mode, "__QI__") || !strcmp(mode, "QI"))
    return builtin_type(uns ? "unsigned char" : "signed char");
  if (!strcmp(mode, "__TF__") || !strcmp(mode, "TF"))
    return builtin_type("__float128");
  if (!strcmp(mode, "__TC__") || !strcmp(mode, "TC"))
    return builtin_type("_Complex __float128");
  if (!strcmp(mode, "__DF__") || !strcmp(mode, "DF"))
    return builtin_type("double");
  return t;
}

/* The bytes a string literal's token holds, its escapes decoded, not counting the terminator. */
static long literal_bytes(const char *text) {
  long n = 0;
  const char *q = strchr(text, '"') + 1;
  for (; *q && *q != '"'; q++) {
    if (*q != '\\') {
      n++;
      continue;
    }
    q++;
    if (*q == 'x') {
      q++;
      while (isxdigit((unsigned char)*q))
        q++;
      q--;
    } else if (*q >= '0' && *q <= '7') {
      int d = 0;
      while (d < 3 && *q >= '0' && *q <= '7') {
        q++;
        d++;
      }
      q--;
    }
    n++;
  }
  return n;
}

/* An unsized char array initialized by string literals: its size is their bytes and the terminator. */
/* An unsized array initialized by a brace list: its size is the number of the list's top-level items. */
static int brace_size(P *p, Type *t) {
  int i = p->i + 1, depth = 0, items = 0, any = 0;
  if (!is(&p->t[i < p->end ? i : i - 1], "{") || i >= p->end)
    return 0;
  for (i = p->i + 2; i < p->end; i++) {
    Tok *k = &p->t[i];
    if (is(k, "(") || is(k, "[") || is(k, "{")) {
      if (!depth)
        any = 1; /* an item may begin with a bracket, as NULL does once expanded: ((void *)0) */
      depth++;
    } else if (is(k, ")") || is(k, "]") || is(k, "}")) {
      if (!depth)
        break;
      depth--;
    } else if (is(k, ",") && !depth) {
      if (any || items) {
        items++;
        any = 0;
      }
    } else if (!depth)
      any = 1;
  }
  if (any)
    items++;
  if (!items)
    return 0;
  t->hasn = 1;
  t->n = items;
  return 1;
}

static int string_size(P *p, Type *t) {
  int i = p->i + 1;
  long n = 0;
  int count = 0;
  Type *e = t->inner;
  while (e->kind == K_QUAL)
    e = e->inner;
  if (e->kind != K_BUILTIN ||
      (strcmp(e->name, "char") && strcmp(e->name, "signed char") && strcmp(e->name, "unsigned char")))
    return 0;
  while (i < p->end && p->t[i].kind == TK_STR && p->t[i].text[0] == '"') {
    n += literal_bytes(p->t[i].text);
    count++;
    i++;
  }
  if (!count || i >= p->end || !(is(&p->t[i], ",") || is(&p->t[i], ";")))
    return 0;
  t->hasn = 1;
  t->n = n + 1;
  return 1;
}

/* ---- function bodies: the statements and expressions, typed as clang types them. Each expression is a row,
 * with its place (the start of its range) and its type, after the implicit conversions clang inserts. A body
 * with a construct this doesn't handle is skipped whole, and its rows are not printed. ---- */

typedef struct {
  char *name;
  Type *t;
  int td; /* a local typedef's name */
} Local;
static Local *locals;
static int nlocals, clocals;
static int scope_mark[512], nscope;
static Type *cur_ret;
static Type *cur_switch; /* the controlling type of the switch being typed: its case labels convert to it */
static Buf body_rows;

typedef struct {
  Type *t;
  int lval;
  int nullc; /* a null pointer constant: 0, or a pointer cast of one */
  Tok *pos;
} Ex;

static void local_add(const char *name, Type *t) {
  if (nlocals == clocals) {
    clocals = clocals ? clocals * 2 : 64;
    locals = realloc(locals, (size_t)clocals * sizeof *locals);
  }
  locals[nlocals].name = xdup(name);
  locals[nlocals].t = t;
  locals[nlocals].td = 0;
  nlocals++;
}

static void local_td_add(const char *name, Type *t) {
  local_add(name, t);
  locals[nlocals - 1].td = 1;
}

static Type *local_find(const char *name) {
  int i;
  for (i = nlocals - 1; i >= 0; i--)
    if (!locals[i].td && !strcmp(locals[i].name, name))
      return locals[i].t;
  return NULL;
}

/* The typedef a name is in this scope, if one is: found says whether a local names it at all, and a variable
 * named the same shadows the typedef. */
static Type *local_typedef_find(const char *name, int *found) {
  int i;
  *found = 0;
  for (i = nlocals - 1; i >= 0; i--)
    if (!strcmp(locals[i].name, name)) {
      *found = 1;
      return locals[i].td ? locals[i].t : NULL;
    }
  return NULL;
}

static void scope_push(void) {
  scope_mark[nscope++] = nlocals;
}

static void scope_pop(void) {
  nlocals = scope_mark[--nscope];
}

static Type *unq(Type *t) {
  while (t->kind == K_QUAL)
    t = t->inner;
  return t;
}

static unsigned quals_of(Type *t) {
  unsigned q = 0;
  while (t->kind == K_QUAL) {
    q |= t->quals;
    t = t->inner;
  }
  return q;
}

static Type *add_quals(Type *t, unsigned q) {
  Type *o, *u = unq(t);
  if (!q)
    return t;
  if (u->kind == K_ARR) {
    /* an array's qualifiers are its elements': clang's const array is an array of const elements */
    Type *a = mk(K_ARR);
    *a = *u;
    a->inner = add_quals(u->inner, q);
    return a;
  }
  o = mk(K_QUAL);
  o->quals = q | quals_of(t);
  o->inner = unq(t);
  return o;
}

static int is_vec(Type *t) {
  return unq(t)->kind == K_VEC;
}

static Type *ptr_to(Type *t) {
  Type *p = mk(K_PTR);
  p->inner = t;
  return p;
}

static int is_builtin(Type *t, const char *name) {
  t = unq(t);
  return t->kind == K_BUILTIN && !strcmp(t->name, name);
}

static int is_enum(Type *t) {
  t = unq(t);
  return t->kind == K_TAG && !strncmp(t->name, "enum ", 5);
}

static int integer_name(const char *n) {
  static const char *const w[] = {"_Bool", "char", "signed char", "unsigned char", "short", "unsigned short",
                                  "int", "unsigned int", "long", "unsigned long", "long long",
                                  "unsigned long long", "__int128", "unsigned __int128", NULL};
  int i;
  for (i = 0; w[i]; i++)
    if (!strcmp(n, w[i]))
      return 1;
  return 0;
}

static int is_integer(Type *t) {
  Type *u = unq(t);
  return is_enum(t) || (u->kind == K_BUILTIN && integer_name(u->name));
}

static int is_arith(Type *t) {
  Type *u = unq(t);
  if (is_enum(t))
    return 1;
  return u->kind == K_BUILTIN && (integer_name(u->name) || !strcmp(u->name, "float") ||
                                  !strcmp(u->name, "double") || !strcmp(u->name, "long double"));
}

static Type *int_type(void) {
  return builtin_type("int");
}

/* The type an integer is promoted to: int for anything narrower, the enum's int. */
static Type *promote(Type *t) {
  Type *u = unq(t);
  if (is_enum(t))
    return builtin_type(enum_negative(u->name) ? "int" : "unsigned int");
  if (u->kind == K_BUILTIN && integer_name(u->name)) {
    const char *n = u->name;
    if (!strcmp(n, "_Bool") || !strcmp(n, "char") || !strcmp(n, "signed char") ||
        !strcmp(n, "unsigned char") || !strcmp(n, "short") || !strcmp(n, "unsigned short"))
      return int_type();
  }
  return u;
}

static int int_rank(const char *n) {
  if (!strcmp(n, "int") || !strcmp(n, "unsigned int"))
    return 1;
  if (!strcmp(n, "long") || !strcmp(n, "unsigned long"))
    return 2;
  if (!strcmp(n, "long long") || !strcmp(n, "unsigned long long"))
    return 3;
  return 4;
}

/* The usual arithmetic conversions: the common type of two arithmetic operands, each promoted first. */
static Type *common_type(Type *a, Type *b) {
  Type *pa, *pb;
  if (!is_arith(a) || !is_arith(b))
    die("<body>", 0, "a usual arithmetic conversion of a non-arithmetic operand", NULL);
  pa = promote(a);
  pb = promote(b);
  const char *na = pa->name, *nb = pb->name;
  int fa = pa->kind == K_BUILTIN && !integer_name(na), fb = pb->kind == K_BUILTIN && !integer_name(nb);
  if (!strcmp(na, "long double") || !strcmp(nb, "long double"))
    return builtin_type("long double");
  if (!strcmp(na, "double") || !strcmp(nb, "double"))
    return builtin_type("double");
  if (!strcmp(na, "float") || !strcmp(nb, "float"))
    return builtin_type("float");
  (void)fa;
  (void)fb;
  if (!strcmp(na, nb))
    return pa;
  {
    int ua = !strncmp(na, "unsigned ", 9), ub = !strncmp(nb, "unsigned ", 9);
    const char *sa = ua ? na + 9 : na, *sb = ub ? nb + 9 : nb;
    if (ua == ub)
      return int_rank(na) >= int_rank(nb) ? pa : pb;
    {
      const char *un = ua ? na : nb, *sn = ua ? sb : sa;
      Type *ut = ua ? pa : pb, *st = ua ? pb : pa;
      long us = 0, ss = 0;
      int bad = 0;
      us = size_of(ut, &bad);
      ss = size_of(st, &bad);
      if (int_rank(un) >= int_rank(sn))
        return ut;
      if (ss > us)
        return st;
      {
        char buf[64];
        snprintf(buf, sizeof buf, "unsigned %s", sn);
        return builtin_type(buf);
      }
    }
  }
}

static void brow(Tok *pos, const char *kind, const char *canon) {
  Buf *b = &body_rows;
  char line[64];
  if (!pos)
    die("<body>", 0, "an expression without a place", NULL);
  snprintf(line, sizeof line, "%s\t%d\t%d\t%s\t\t", basename_of(files[pos->file]), pos->line, pos->col, kind);
  put(b, line);
  put(b, canon);
  put(b, "\n");
}

/* One argument of a call to the function named callee: its position, and its type after the conversion to
 * the parameter. The hub matches these to the calls of a dispatch symbol, in order. */
static void call_arg_row(Tok *where, const char *callee, int idx, Type *t) {
  Buf *b = &body_rows;
  char line[256], *c;
  if (!where || quiet || !c_types) /* for the hub's types pass only: clang has no such rows */
    return;
  c = c_types ? cspell(t) : spell(t);
  snprintf(line, sizeof line, "%s\t%d\t%d\tCallArg\t%s#%d\t", basename_of(files[where->file]), where->line,
           where->col, callee, idx);
  put(b, line);
  put(b, c);
  put(b, "\n");
  free(c);
}

static Ex *emit_node(const char *kind, Tok *pos, Type *t, int lval) {
  Ex *e = xmalloc(sizeof *e);
  char *c = spell(t);
  brow(pos, kind, c);
  free(c);
  e->t = t;
  e->lval = lval;
  e->nullc = 0;
  e->pos = pos;
  return e;
}

/* An lvalue used as a value: an array decays to a pointer to its element, a function to a pointer to itself, and
 * any other lvalue is read (LValueToRValue), which takes the unqualified type. */
static Ex *rv(Ex *e) {
  Type *u = unq(e->t);
  if (e->lval && (quals_of(e->t) & Q_ATOMIC)) {
    /* an atomic lvalue is loaded at its atomic type, then leaves the atomic type */
    emit_node("ImplicitCastExpr", e->pos, e->t, 0);
    return emit_node("ImplicitCastExpr", e->pos, u, 0);
  }
  if (u->kind == K_ARR)
    return emit_node("ImplicitCastExpr", e->pos, ptr_to(u->inner), 0);
  if (u->kind == K_FN)
    return emit_node("ImplicitCastExpr", e->pos, ptr_to(u), 0);
  if (e->lval)
    return emit_node("ImplicitCastExpr", e->pos, u, 0);
  return e;
}

static Ex *convert(Ex *e, Type *to) {
  char *a, *b;
  int same;
  to = unq(to);
  a = spell(unq(e->t));
  b = spell(to);
  same = !strcmp(a, b);
  free(a);
  free(b);
  if (same)
    return e;
  return emit_node("ImplicitCastExpr", e->pos, to, 0);
}

static Ex *ex_binary(const char *op, Ex *l, Ex *r);
static Ex *int_cond(Ex *e);
static Ex *ex_assign(P *p);
static Ex *ex_cond(P *p);
static Ex *ex_expr(P *p);
static Ex *ex_unary(P *p);
static void ex_block(P *p);
static void ex_stmt(P *p);
static Type *atomic_result(const char *nm, Type *pointee);
static Ex *splat(Ex *e, Type *vt);

/* An enumerator's value, in a body: clang wraps the initializer in a ConstantExpr of its own type, converted to the
 * enumerator's int. */
static void enumerator_rows(P *sub) {
  P q = *sub;
  Ex *e = rv(ex_cond(&q));
  Ex *c = emit_node("ConstantExpr", e->pos, unq(e->t), 0);
  convert(c, int_type());
}
static int same_spelled(Type *a, Type *b);
static void init_value(Ex *e, Type *declared);
static void ex_init(P *p, Type *t);

static Type *lookup_name(const char *name, int *enumc) {
  Type *t = local_find(name);
  int known = 0;
  long v;
  *enumc = 0;
  if (t)
    return t;
  t = var_find(name);
  if (t)
    return t;
  v = enum_value(name, &known);
  (void)v;
  if (known) {
    *enumc = 1;
    return int_type();
  }
  return NULL;
}

static int is_bop(Tok *k, const char *const *ops) {
  int i;
  if (k->kind != TK_PUNCT)
    return 0;
  for (i = 0; ops[i]; i++)
    if (!strcmp(k->text, ops[i]))
      return 1;
  return 0;
}

/* The array a string literal initializes: clang types the literal as the whole array, not as its own length. */
static Type *str_target;
static Type *str_elem; /* the element type a string literal has, when it initializes an array: qualifiers too */

static Ex *string_init(P *p, Type *arr) {
  int k = 0;
  Ex *e;
  while (pk_at(p, k)->kind == TK_STR)
    k++;
  if (is(pk_at(p, k), ";") || is(pk_at(p, k), ",") || is(pk_at(p, k), "}")) {
    if (arr->hasn)
      str_target = arr;
    str_elem = arr->inner;
  }
  e = ex_assign(p);
  str_target = NULL;
  str_elem = NULL;
  return e;
}

/* Does the statement at p read as an expression statement, rather than a declaration, label, or keyword statement? */
static int expr_stmt_start(P *p) {
  static const char *const kw[] = {"if", "while", "for", "do", "switch", "return", "break", "continue", "goto",
                                   "case", "default", "_Static_assert", NULL};
  Tok *k = pk(p);
  int i;
  if (k->kind == TK_PUNCT)
    return !isp(p, "{") && !isp(p, ";");
  if (k->kind != TK_ID)
    return k->kind == TK_NUM || k->kind == TK_STR;
  for (i = 0; kw[i]; i++)
    if (!strcmp(k->text, kw[i]))
      return 0;
  if (starts_type(p) || is(k, "static") || is(k, "extern") || is(k, "typedef") || is(pk_at(p, 1), ":"))
    return 0;
  return 1;
}

/* A GNU statement expression, ({ ... }): its statements are typed in their own scope, and its value is the
 * last statement's, when that is an expression; otherwise void. */
static Type *stmt_expr(P *p) {
  Type *val = builtin_type("void");
  if (!isp(p, "{"))
    die(files[pk(p)->file], pk(p)->line, "expected { in a statement expression", NULL);
  scope_push();
  adv(p);
  while (!isp(p, "}")) {
    if (ext_decl(p))
      skip_ext(p);
    if (pk(p)->kind == TK_EOF)
      die(files[pk(p)->file], pk(p)->line, "unclosed statement expression", NULL);
    if (expr_stmt_start(p)) {
      Ex *e = rv(ex_expr(p));
      if (!isp(p, ";"))
        die(files[pk(p)->file], pk(p)->line, "expected ; after an expression", NULL);
      adv(p);
      val = unq(e->t);
    } else {
      ex_stmt(p);
      val = builtin_type("void");
    }
  }
  adv(p);
  scope_pop();
  return val;
}

enum { ARG_OTHER, ARG_VALUE, ARG_ORDER, ARG_WEAK };

/* The role of the argument at index idx of an __atomic or __c11_atomic builtin, past the pointer: a value of the
 * pointee's type, a memory order (an int), the weak flag of a compare-and-exchange (a _Bool), or another operand. */
static int atomic_role(const char *nm, int idx) {
  if (strstr(nm, "compare_exchange")) {
    int generic = !strcmp(nm, "__atomic_compare_exchange");
    int n_form = !strcmp(nm, "__atomic_compare_exchange_n");
    if (idx == 1)
      return ARG_OTHER;
    if (idx == 2)
      return generic ? ARG_OTHER : ARG_VALUE;
    if (idx == 3 && (generic || n_form))
      return ARG_WEAK;
    return ARG_ORDER;
  }
  if (!strcmp(nm, "__atomic_load") || !strcmp(nm, "__atomic_store"))
    return idx == 1 ? ARG_OTHER : ARG_ORDER;
  if (!strcmp(nm, "__atomic_exchange"))
    return idx <= 2 ? ARG_OTHER : ARG_ORDER;
  if (strstr(nm, "test_and_set") || strstr(nm, "clear") || strstr(nm, "load"))
    return ARG_ORDER;
  return idx == 1 ? ARG_VALUE : ARG_ORDER;
}

/* The type of an __atomic or __c11_atomic builtin: void for the stores and fences, _Bool for the compare-and-
 * exchanges and test-and-set, and otherwise the pointee's value type. */
static Type *atomic_result(const char *nm, Type *pointee) {
  if (strstr(nm, "store") || strstr(nm, "fence") || strstr(nm, "clear") || strstr(nm, "init") ||
      !strcmp(nm, "__atomic_load"))
    return builtin_type("void");
  if (strstr(nm, "compare_exchange") || strstr(nm, "test_and_set"))
    return builtin_type("_Bool");
  return unq(pointee);
}

static Ex *ex_primary(P *p) {
  Tok *k = pk(p);
  if (k->kind == TK_ID && !strcmp(k->text, "L") && pk_at(p, 1)->kind == TK_STR) {
    Tok *s = pk_at(p, 1);
    adv(p);
    if (s->text[0] == '\'') {
      adv(p);
      return emit_node("CharacterLiteral", k, int_type(), 0);
    }
    {
      long bytes = 0;
      Type *a;
      while (pk(p)->kind == TK_STR) {
        if (pk(p)->text[0] != '"')
          die(files[pk(p)->file], pk(p)->line, "a wide string with a prefix", NULL);
        bytes += literal_bytes(pk(p)->text);
        adv(p);
      }
      a = mk(K_ARR);
      a->hasn = 1;
      a->n = bytes + 1;
      a->inner = builtin_type("int");
      return emit_node("StringLiteral", k, a, 1);
    }
  }
  if (k->kind == TK_ID && !strcmp(k->text, "_Generic")) {
    Ex *ctl;
    Type *chosen = NULL, *dflt = NULL;
    adv(p);
    if (!isp(p, "("))
      die(files[pk(p)->file], pk(p)->line, "expected ( after _Generic", NULL);
    adv(p);
    ctl = rv(ex_assign(p));
    if (!isp(p, ","))
      die(files[pk(p)->file], pk(p)->line, "expected , in _Generic", NULL);
    adv(p);
    for (;;) {
      Ex *ae;
      if (pk(p)->kind == TK_ID && !strcmp(pk(p)->text, "default")) {
        adv(p);
        if (!isp(p, ":"))
          die(files[pk(p)->file], pk(p)->line, "expected : after default", NULL);
        adv(p);
        ae = ex_assign(p);
        dflt = unq(ae->t);
      } else {
        Spec s;
        char *name = NULL;
        Tok *at = NULL;
        Type *t;
        spec(p, &s);
        t = declarator(p, s.type, &name, &at);
        if (!isp(p, ":"))
          die(files[pk(p)->file], pk(p)->line, "expected : in _Generic", NULL);
        adv(p);
        ae = ex_assign(p);
        if (!chosen && same_spelled(ctl->t, t))
          chosen = unq(ae->t);
      }
      if (!isp(p, ","))
        break;
      adv(p);
    }
    if (!isp(p, ")"))
      die(files[pk(p)->file], pk(p)->line, "expected ) after _Generic", NULL);
    adv(p);
    if (!chosen)
      chosen = dflt;
    if (!chosen)
      die(files[k->file], k->line, "no _Generic association for this type", NULL);
    return emit_node("GenericSelectionExpr", k, chosen, 0);
  }
  if (k->kind == TK_ID && (!strncmp(k->text, "__atomic_", 9) || !strncmp(k->text, "__c11_atomic_", 13)) &&
      !strstr(k->text, "lock_free") && is(pk_at(p, 1), "(")) {
    Ex *first = NULL;
    Type *value = NULL;
    int n = 0;
    adv(p);
    adv(p);
    while (!isp(p, ")")) {
      Ex *a;
      int role;
      if (pk(p)->kind == TK_EOF)
        die(files[pk(p)->file], pk(p)->line, "unclosed atomic operation", NULL);
      if (strstr(k->text, "fence")) {
        /* a fence takes only memory orders */
        a = convert(rv(ex_assign(p)), builtin_type("int"));
        n++;
        if (isp(p, ","))
          adv(p);
        else if (!isp(p, ")"))
          die(files[pk(p)->file], pk(p)->line, "expected , or ) in an atomic operation", NULL);
        continue;
      }
      if (!n) {
        a = rv(ex_assign(p));
        if (unq(a->t)->kind != K_PTR)
          die(files[k->file], k->line, "an atomic operation on a non-pointer", k->text);
        value = unq(unq(a->t)->inner);
        if (!strcmp(k->text, "__atomic_test_and_set") || !strcmp(k->text, "__atomic_clear")) {
          /* the flag's byte: the pointer is to a volatile char */
          Type *cv = mk(K_QUAL), *vp = mk(K_PTR);
          cv->quals = Q_VOLATILE;
          cv->inner = builtin_type("char");
          vp->inner = cv;
          a = emit_node("ImplicitCastExpr", a->pos, vp, 0);
        }
        first = a;
      } else {
        role = atomic_role(k->text, n);
        if (role == ARG_VALUE || role == ARG_ORDER || role == ARG_WEAK) {
          a = rv(ex_assign(p));
          a = convert(a, role == ARG_WEAK ? builtin_type("_Bool")
                       : role == ARG_ORDER ? builtin_type("int") : value);
        } else
          rv(ex_assign(p));
      }
      n++;
      if (isp(p, ","))
        adv(p);
      else if (!isp(p, ")"))
        die(files[pk(p)->file], pk(p)->line, "expected , or ) in an atomic operation", NULL);
    }
    adv(p);
    if (strstr(k->text, "fence"))
      return emit_node("AtomicExpr", k, builtin_type("void"), 0);
    if (!first)
      die(files[k->file], k->line, "an atomic operation with no operands", k->text);
    return emit_node("AtomicExpr", k, atomic_result(k->text, unq(first->t)->inner), 0);
  }
  if (k->kind == TK_ID && !strcmp(k->text, "__builtin_shufflevector") && is(pk_at(p, 1), "(")) {
    /* two vectors, then the lane indices: each index is a constant, which clang wraps in a ConstantExpr */
    Ex *first = NULL;
    int n = 0;
    adv(p);
    adv(p);
    while (!isp(p, ")")) {
      Ex *a;
      if (pk(p)->kind == TK_EOF)
        die(files[pk(p)->file], pk(p)->line, "unclosed __builtin_shufflevector", NULL);
      a = ex_assign(p);
      if (n < 2) {
        if (!n)
          first = a;
      } else
        emit_node("ConstantExpr", a->pos, a->t, 0);
      n++;
      if (isp(p, ","))
        adv(p);
      else if (!isp(p, ")"))
        die(files[pk(p)->file], pk(p)->line, "expected , or ) in __builtin_shufflevector", NULL);
    }
    adv(p);
    if (!first || !is_vec(first->t) || n < 3)
      die(files[k->file], k->line, "__builtin_shufflevector of something that isn't a vector", NULL);
    {
      Type *v = mk(K_VEC);
      v->n = n - 2;
      v->hasn = 1;
      v->inner = unq(first->t)->inner;
      return emit_node("ShuffleVectorExpr", k, v, 0);
    }
  }
  if (k->kind == TK_ID && !strcmp(k->text, "__builtin_convertvector") && is(pk_at(p, 1), "(")) {
    /* the operand is read as it is, and the target type is the result's */
    Spec s;
    char *name = NULL;
    Tok *at = NULL;
    Type *t;
    adv(p);
    adv(p);
    ex_assign(p);
    if (!isp(p, ","))
      die(files[pk(p)->file], pk(p)->line, "expected , in __builtin_convertvector", NULL);
    adv(p);
    spec(p, &s);
    t = declarator(p, s.type, &name, &at);
    if (!isp(p, ")"))
      die(files[pk(p)->file], pk(p)->line, "expected ) after __builtin_convertvector", NULL);
    adv(p);
    return emit_node("ConvertVectorExpr", k, t, 0);
  }
  if (k->kind == TK_ID && !strcmp(k->text, "__builtin_constant_p") && is(pk_at(p, 1), "(")) {
    /* any scalar's constness: an int, with the operand read as it is */
    Type *fnt = mk(K_FN);
    fnt->inner = int_type();
    emit_node("DeclRefExpr", k, fnt, 0);
    emit_node("ImplicitCastExpr", k, ptr_to(fnt), 0);
    adv(p);
    adv(p);
    while (!isp(p, ")")) {
      if (pk(p)->kind == TK_EOF)
        die(files[pk(p)->file], pk(p)->line, "unclosed __builtin_constant_p", NULL);
      rv(ex_assign(p));
      if (isp(p, ","))
        adv(p);
      else if (!isp(p, ")"))
        die(files[pk(p)->file], pk(p)->line, "expected , or ) in __builtin_constant_p", NULL);
    }
    adv(p);
    return emit_node("CallExpr", k, int_type(), 0);
  }
  if (k->kind == TK_ID && (!strncmp(k->text, "__builtin_elementwise_", 22) || !strncmp(k->text, "__builtin_reduce_", 17) ||
                           !strcmp(k->text, "__builtin_nontemporal_store") || !strcmp(k->text, "__builtin_nontemporal_load")) &&
      is(pk_at(p, 1), "(")) {
    /* a call of a builtin clang types by its arguments: the callee has no signature, and the arguments are read */
    Type *fnt = mk(K_FN), *result = NULL;
    Ex *first = NULL;
    int n = 0;
    fnt->inner = builtin_type("void");
    emit_node("DeclRefExpr", k, fnt, 0);
    emit_node("ImplicitCastExpr", k, ptr_to(fnt), 0);
    adv(p);
    adv(p);
    while (!isp(p, ")")) {
      Ex *a;
      if (pk(p)->kind == TK_EOF)
        die(files[pk(p)->file], pk(p)->line, "unclosed builtin call", NULL);
      a = rv(ex_assign(p));
      if (!n)
        first = a;
      else if (!strncmp(k->text, "__builtin_elementwise_", 22) && is_vec(first->t)) {
        /* the lanes of a vector argument must agree; a scalar spreads over them */
        if (!is_vec(a->t))
          a = splat(a, unq(first->t));
        else if (!same_spelled(a->t, first->t))
          die(files[k->file], k->line, "a builtin with vectors of different types", NULL);
      }
      n++;
      if (isp(p, ","))
        adv(p);
      else if (!isp(p, ")"))
        die(files[pk(p)->file], pk(p)->line, "expected , or ) in a builtin call", NULL);
    }
    adv(p);
    if (!strcmp(k->text, "__builtin_nontemporal_store"))
      result = builtin_type("void");
    else if (!strcmp(k->text, "__builtin_nontemporal_load")) {
      if (!first || unq(first->t)->kind != K_PTR)
        die(files[k->file], k->line, "a nontemporal load of a non-pointer", NULL);
      result = unq(first->t)->inner;
    } else if (!strncmp(k->text, "__builtin_reduce_", 17)) {
      if (!first || !is_vec(first->t))
        die(files[k->file], k->line, "a reduction of something that isn't a vector", NULL);
      result = unq(first->t)->inner;
    } else {
      if (!first || (!is_vec(first->t) && !is_arith(first->t)))
        die(files[k->file], k->line, "an elementwise builtin of something that doesn't type", NULL);
      result = unq(first->t);
    }
    return emit_node("CallExpr", k, result, 0);
  }
  if (k->kind == TK_ID && !strcmp(k->text, "__builtin_va_arg") && is(pk_at(p, 1), "(")) {
    Spec s;
    char *name = NULL;
    Tok *at = NULL;
    Type *t;
    adv(p);
    adv(p);
    rv(ex_assign(p));
    if (!isp(p, ","))
      die(files[pk(p)->file], pk(p)->line, "expected , in va_arg", NULL);
    adv(p);
    spec(p, &s);
    t = declarator(p, s.type, &name, &at);
    if (!isp(p, ")"))
      die(files[pk(p)->file], pk(p)->line, "expected ) after va_arg", NULL);
    adv(p);
    return emit_node("VAArgExpr", k, t, 0);
  }
  if (is(k, "(") && is(pk_at(p, 1), "{")) {
    Type *t;
    adv(p);
    t = stmt_expr(p);
    if (!isp(p, ")"))
      die(files[pk(p)->file], pk(p)->line, "expected ) after a statement expression", NULL);
    adv(p);
    return emit_node("StmtExpr", k, t, 0);
  }
  if (k->kind == TK_ID && !strcmp(k->text, "__builtin_offsetof")) {
    Spec s;
    char *name = NULL;
    Tok *at = NULL;
    adv(p);
    if (!isp(p, "("))
      die(files[k->file], k->line, "expected ( after offsetof", NULL);
    adv(p);
    spec(p, &s);
    declarator(p, s.type, &name, &at);
    if (!isp(p, ","))
      die(files[pk(p)->file], pk(p)->line, "expected , in offsetof", NULL);
    adv(p);
    if (pk(p)->kind != TK_ID)
      die(files[pk(p)->file], pk(p)->line, "a member name in offsetof", NULL);
    adv(p);
    for (;;) {
      if (isp(p, ".")) {
        adv(p);
        if (pk(p)->kind != TK_ID)
          die(files[pk(p)->file], pk(p)->line, "a member name in offsetof", NULL);
        adv(p);
      } else if (isp(p, "[")) {
        Tok *n;
        adv(p);
        n = pk(p);
        if (n->kind != TK_NUM)
          die(files[n->file], n->line, "a non-constant index in offsetof", NULL);
        emit_node("IntegerLiteral", n, int_type(), 0);
        adv(p);
        if (!isp(p, "]"))
          die(files[pk(p)->file], pk(p)->line, "expected ] in offsetof", NULL);
        adv(p);
      } else
        break;
    }
    if (!isp(p, ")"))
      die(files[pk(p)->file], pk(p)->line, "expected ) after offsetof", NULL);
    adv(p);
    return emit_node("OffsetOfExpr", k, builtin_type("unsigned long"), 0);
  }
  if (k->kind == TK_ID && (!strcmp(k->text, "__func__") || !strcmp(k->text, "__PRETTY_FUNCTION__")) &&
      !local_find(k->text) && !var_find(k->text)) {
    /* a predefined name: a const char array holding the function's name, which clang types as a string too */
    Type *a = mk(K_ARR), *q = mk(K_QUAL);
    char *text = !strcmp(k->text, "__func__") ? xdup(cur_fn_name) : pretty_signature();
    q->quals = Q_CONST;
    q->inner = builtin_type("char");
    a->hasn = 1;
    a->n = (long)strlen(text) + 1;
    a->inner = q;
    free(text);
    adv(p);
    emit_node("StringLiteral", k, a, 1);
    return emit_node("PredefinedExpr", k, a, 1);
  }
  if (k->kind == TK_ID) {
    int enumc = 0;
    Type *t;
    if (starts_type(p) && !local_find(k->text) && !var_find(k->text) && !typedef_find(k->text))
      die(files[k->file], k->line, "a type in an expression", k->text);
    t = lookup_name(k->text, &enumc);
    if (!t)
      die(files[k->file], k->line, "an unknown name in a body", k->text);
    adv(p);
    return emit_node("DeclRefExpr", k, t, !enumc && unq(t)->kind != K_FN);
  }
  if (k->kind == TK_NUM) {
    const char *s = k->text;
    int is_float = 0, bin = (s[0] == '0' && (s[1] == 'b' || s[1] == 'B')),
        hex = (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) || bin;
    Type *t;
    adv(p);
    if (!hex && (strchr(s, '.') || strchr(s, 'e') || strchr(s, 'E')))
      is_float = 1;
    if (hex && (strchr(s, 'p') || strchr(s, 'P')))
      is_float = 1;
    if (is_float) {
      size_t n = strlen(s);
      if (n && (s[n - 1] == 'f' || s[n - 1] == 'F'))
        t = builtin_type("float");
      else if (n && (s[n - 1] == 'l' || s[n - 1] == 'L'))
        t = builtin_type("long double");
      else
        t = builtin_type("double");
      return emit_node("FloatingLiteral", k, t, 0);
    }
    {
      unsigned long long v;
      size_t n = strlen(s);
      int u = 0, longs = 0, octal = !hex && s[0] == '0' && n > 1;
      char *end;
      while (n && strchr("uUlL", s[n - 1])) {
        if (s[n - 1] == 'u' || s[n - 1] == 'U')
          u = 1;
        else
          longs++;
        n--;
      }
      v = bin ? strtoull(s + 2, &end, 2) : strtoull(s, &end, 0);
      if (*end && end != s + n)
        die(files[k->file], k->line, "a literal this doesn't read", s);
      (void)octal;
      {
        int fits_int = v <= 0x7fffffffULL, fits_uint = v <= 0xffffffffULL;
        int fits_long = v <= 0x7fffffffffffffffULL;
        if (!longs && !u && fits_int)
          t = builtin_type("int");
        else if (!longs && (u || hex || octal) && fits_uint)
          t = builtin_type("unsigned int");
        else if (longs < 2 && !u && fits_long)
          t = builtin_type("long");
        else if (longs < 2)
          t = builtin_type("unsigned long");
        else if (!u && fits_long)
          t = builtin_type("long long");
        else
          t = builtin_type("unsigned long long");
      }
      {
        Ex *e = emit_node("IntegerLiteral", k, t, 0);
        e->nullc = v == 0;
        return e;
      }
    }
  }
  if (k->kind == TK_STR && k->text[0] == '\'') {
    adv(p);
    return emit_node("CharacterLiteral", k, int_type(), 0);
  }
  if (k->kind == TK_STR) {
    long bytes = 0;
    Tok *first = k;
    while (pk(p)->kind == TK_STR) {
      if (pk(p)->text[0] != '"')
        die(files[pk(p)->file], pk(p)->line, "a wide string", NULL);
      bytes += literal_bytes(pk(p)->text);
      adv(p);
    }
    {
      Type *a = str_target;
      if (!a) {
        a = mk(K_ARR);
        a->hasn = 1;
        a->n = bytes + 1;
        a->inner = str_elem ? str_elem : builtin_type("char");
      }
      return emit_node("StringLiteral", first, a, 1);
    }
  }
  if (k->kind == TK_PUNCT && !strcmp(k->text, "(")) {
    Ex *e;
    adv(p);
    e = ex_expr(p);
    if (!isp(p, ")"))
      die(files[pk(p)->file], pk(p)->line, "expected )", NULL);
    adv(p);
    {
      Ex *pe = emit_node("ParenExpr", k, e->t, e->lval);
      pe->nullc = e->nullc;
      return pe;
    }
  }
  die(files[k->file], k->line, "an expression this doesn't type", k->text);
  return NULL;
}

/* The member a name reaches in t, and the anonymous members on the way to it, outermost first in chain: clang
 * shows an implicit MemberExpr for each. NULL when no member has the name. */
static Member *member_chain(Type *t, const char *name, Member **chain, int *n) {
  TagDef *d = def_of(t);
  int i;
  if (!d || !d->known)
    return NULL;
  for (i = 0; i < d->nm; i++) {
    Member *m = &d->m[i];
    if (!m->anon && m->name[0] && !strcmp(m->name, name))
      return m;
  }
  for (i = 0; i < d->nm; i++) {
    Member *m = &d->m[i];
    Member *f;
    if (!m->anon)
      continue;
    f = member_chain(unq(m->t), name, chain, n);
    if (f) {
      chain[(*n)++] = m;
      return f;
    }
  }
  return NULL;
}

/* The implicit MemberExprs for the anonymous members a member access passes through, from an object of qualifiers
 * q and lvalue-ness lval. The object the named member is read from comes back in oq and olv. */
static void anon_chain(Tok *pos, unsigned q, int lval, Member **chain, int n, unsigned *oq, int *olv) {
  int j;
  for (j = n - 1; j >= 0; j--) {
    Ex *cur = emit_node("MemberExpr", pos, add_quals(chain[j]->t, q), lval);
    q = quals_of(cur->t);
    lval = cur->lval;
  }
  *oq = q;
  *olv = lval;
}

/* An argument for a transparent union parameter: clang wraps it in the union, as a compound literal whose
 * initializer is the first member the argument fits. */
static Ex *transparent_arg(Ex *a, Type *u) {
  TagDef *d = def_of(u);
  Type *ua = unq(a->t);
  int i;
  for (i = 0; d && i < d->nm; i++) {
    Member *m = &d->m[i];
    Type *mu;
    int fits;
    if (m->anon || !m->name[0])
      continue;
    mu = unq(m->t);
    fits = same_spelled(ua, mu) ||
           (ua->kind == K_PTR && mu->kind == K_PTR && (is_builtin(ua->inner, "void") || is_builtin(mu->inner, "void")));
    if (!fits)
      continue;
    {
      Ex *lit = emit_node("CompoundLiteralExpr", a->pos, u, 0);
      emit_node("InitListExpr", a->pos, u, 0);
      if (quals_of(m->t))
        emit_node("ImplicitCastExpr", a->pos, m->t, 0);
      else
        convert(a, mu);
      return lit;
    }
  }
  die(files[a->pos->file], a->pos->line, "a transparent union argument this doesn't type", NULL);
  return NULL;
}

static Ex *ex_postfix_rest(P *p, Ex *e);

static Ex *ex_postfix(P *p) {
  return ex_postfix_rest(p, ex_primary(p));
}

/* The postfix operators that follow an operand: subscripts, calls, members, and the increments. */
static Ex *ex_postfix_rest(P *p, Ex *e) {
  for (;;) {
    Tok *k = pk(p);
    if (is(k, "[")) {
      Ex *base, *idx;
      adv(p);
      idx = ex_expr(p);
      if (!isp(p, "]"))
        die(files[pk(p)->file], pk(p)->line, "expected ]", NULL);
      adv(p);
      if (is_vec(e->t)) {
        rv(idx);
        e = emit_node("ArraySubscriptExpr", e->pos, unq(e->t)->inner, e->lval);
        continue;
      }
      base = rv(e);
      if (unq(base->t)->kind != K_PTR)
        die(files[k->file], k->line, "a subscript of something that isn't a pointer or array", NULL);
      rv(idx);
      e = emit_node("ArraySubscriptExpr", e->pos, unq(base->t)->inner, 1);
      continue;
    }
    if (is(k, "(")) {
      Ex *callee, *fnp;
      Type *fn;
      int i = 0;
      Tok *named = NULL;
      adv(p);
      callee = e;
      if (callee->pos && callee->pos->kind == TK_ID)
        named = callee->pos;
      fnp = rv(callee);
      if (unq(fnp->t)->kind != K_PTR || unq(unq(fnp->t)->inner)->kind != K_FN)
        die(files[k->file], k->line, "a call of something that isn't a function", NULL);
      fn = unq(unq(fnp->t)->inner);
      while (!isp(p, ")")) {
        Tok *at0 = pk(p);
        Ex *a = fn->vastart && i == 1 ? ex_assign(p) : rv(ex_assign(p));
        if (i < fn->np && fn->proto) {
          Type *pt = unq(fn->params[i]);
          if (pt->kind == K_ARR)
            pt = ptr_to(pt->inner);
          if (pt->kind == K_TAG && !is_enum(pt) && def_of(pt) && def_of(pt)->transparent)
            a = transparent_arg(a, pt);
          else
            a = convert(a, pt);
        } else if (fn->generic || (fn->vastart && i == 1)) {
          /* the arguments are as they are */
        } else if (is_builtin(a->t, "float"))
          a = convert(a, builtin_type("double"));
        else if (is_integer(a->t))
          a = convert(a, promote(a->t));
        if (named)
          call_arg_row(at0, named->text, i, a->t);
        i++;
        if (isp(p, ","))
          adv(p);
        else if (!isp(p, ")"))
          die(files[pk(p)->file], pk(p)->line, "expected , or ) in a call", NULL);
      }
      adv(p);
      e = emit_node("CallExpr", callee->pos, fn->inner, 0);
      continue;
    }
    if (is(k, ".") || is(k, "->")) {
      Type *st;
      Member *m;
      Member *chain[16];
      int nch = 0;
      Tok *nm;
      int arrow = is(k, "->");
      adv(p);
      nm = pk(p);
      if (nm->kind != TK_ID)
        die(files[nm->file], nm->line, "a member name", NULL);
      adv(p);
      if (arrow) {
        Ex *b = rv(e);
        unsigned oq;
        int olv;
        if (unq(b->t)->kind != K_PTR)
          die(files[k->file], k->line, "-> of a non-pointer", NULL);
        st = unq(unq(b->t)->inner);
        m = member_chain(st, nm->text, chain, &nch);
        if (!m)
          die(files[nm->file], nm->line, "no such member", nm->text);
        anon_chain(e->pos, quals_of(unq(b->t)->inner), 1, chain, nch, &oq, &olv);
        e = emit_node("MemberExpr", e->pos, add_quals(m->t, oq), olv);
      } else {
        unsigned oq;
        int olv;
        st = unq(e->t);
        m = member_chain(st, nm->text, chain, &nch);
        if (!m)
          die(files[nm->file], nm->line, "no such member", nm->text);
        if (!e->lval)
          /* a member of a struct value: the value is materialized as a temporary, which is an lvalue */
          e = emit_node("MaterializeTemporaryExpr", e->pos, e->t, 1);
        anon_chain(e->pos, quals_of(e->t), e->lval, chain, nch, &oq, &olv);
        e = emit_node("MemberExpr", e->pos, add_quals(m->t, oq), olv);
      }
      continue;
    }
    if (is(k, "++") || is(k, "--")) {
      adv(p);
      e = emit_node("UnaryOperator", e->pos, unq(e->t), 0);
      continue;
    }
    break;
  }
  return e;
}

static Ex *ex_unary(P *p) {
  Tok *k = pk(p);
  if (is(k, "&&") && pk_at(p, 1)->kind == TK_ID) {
    /* the address of a label, for a computed goto */
    adv(p);
    adv(p);
    return emit_node("AddrLabelExpr", k, ptr_to(builtin_type("void")), 0);
  }
  if (k->kind == TK_ID && !strcmp(k->text, "__extension__")) {
    Ex *e;
    adv(p);
    e = ex_unary(p);
    return emit_node("UnaryOperator", k, e->t, e->lval);
  }
  if (k->kind == TK_PUNCT) {
    if (!strcmp(k->text, "&")) {
      Ex *e;
      adv(p);
      e = ex_unary(p);
      return emit_node("UnaryOperator", k, ptr_to(e->t), 0);
    }
    if (!strcmp(k->text, "*")) {
      Ex *e;
      Type *u;
      adv(p);
      e = rv(ex_unary(p));
      u = unq(e->t);
      if (u->kind != K_PTR)
        die(files[k->file], k->line, "a dereference of a non-pointer", NULL);
      return emit_node("UnaryOperator", k, u->inner, unq(u->inner)->kind != K_FN);
    }
    if (!strcmp(k->text, "+") || !strcmp(k->text, "-") || !strcmp(k->text, "~")) {
      Ex *e;
      Type *pt;
      adv(p);
      e = rv(ex_unary(p));
      pt = promote(e->t);
      e = convert(e, pt);
      return emit_node("UnaryOperator", k, pt, 0);
    }
    if (!strcmp(k->text, "!")) {
      adv(p);
      rv(ex_unary(p));
      return emit_node("UnaryOperator", k, int_type(), 0);
    }
    if (!strcmp(k->text, "++") || !strcmp(k->text, "--")) {
      Ex *e;
      adv(p);
      e = ex_unary(p);
      return emit_node("UnaryOperator", k, unq(e->t), 0);
    }
    if (!strcmp(k->text, "(") && starts_type(&(P){p->t, p->i + 1, p->end})) {
      Type *t;
      adv(p);
      {
        Spec s;
        Type *tt;
        char *name = NULL;
        Tok *at = NULL;
        spec(p, &s);
        tt = declarator(p, s.type, &name, &at);
        if (name)
          die(files[k->file], k->line, "a name in a cast", name);
        t = tt;
      }
      if (!isp(p, ")"))
        die(files[pk(p)->file], pk(p)->line, "expected ) after a cast", NULL);
      adv(p);
      if (isp(p, "{")) {
        ex_init(p, t);
        /* a compound literal is an operand of its own: its members and subscripts follow it */
        return ex_postfix_rest(p, emit_node("CompoundLiteralExpr", k, unq(t), 1));
      }
      {
        Ex *operand = rv(ex_unary(p));
        Ex *ce = emit_node("CStyleCastExpr", k, t, 0);
        ce->nullc = operand->nullc && unq(t)->kind == K_PTR;
        return ce;
      }
    }
  }
  if (k->kind == TK_ID && !strcmp(k->text, "sizeof")) {
    adv(p);
    if (isp(p, "(") && starts_type(&(P){p->t, p->i + 1, p->end})) {
      Spec s;
      char *name = NULL;
      Tok *at = NULL;
      adv(p);
      spec(p, &s);
      (void)declarator(p, s.type, &name, &at);
      if (!isp(p, ")"))
        die(files[pk(p)->file], pk(p)->line, "expected ) after sizeof", NULL);
      adv(p);
      return emit_node("UnaryExprOrTypeTraitExpr", k, builtin_type("unsigned long"), 0);
    }
    ex_unary(p);
    return emit_node("UnaryExprOrTypeTraitExpr", k, builtin_type("unsigned long"), 0);
  }
  return ex_postfix(p);
}

/* Two pointers compare at the left side's type: the right converts to it. A null pointer constant of plain void*
 * (NULL, or (void *)0) on the left converts to the right's type instead. */
static int plain_null(Ex *e) {
  Type *pointee = unq(e->t)->inner;
  return e->nullc && pointee->kind == K_BUILTIN && is_builtin(pointee, "void");
}

static void pointer_pair(Ex **l, Ex **r) {
  if (plain_null(*l))
    *l = convert(*l, (*r)->t);
  else
    *r = convert(*r, (*l)->t);
}

/* The two arms of ?: meet at a composite pointer type: a plain null takes the other arm's type, a void pointer
 * wins over a typed one (with the qualifiers of both), and two typed pointers take their common pointee. */
static void conditional_pair(Ex **a, Ex **b) {
  Type *pa, *pb, *base, *comp;
  unsigned q;
  if (plain_null(*a)) {
    *a = convert(*a, (*b)->t);
    return;
  }
  if (plain_null(*b)) {
    *b = convert(*b, (*a)->t);
    return;
  }
  pa = unq((*a)->t)->inner;
  pb = unq((*b)->t)->inner;
  q = quals_of(pa) | quals_of(pb);
  if (is_builtin(pa, "void") || is_builtin(pb, "void")) {
    base = builtin_type("void");
  } else {
    char *x = spell(unq(pa)), *y = spell(unq(pb));
    int same = !strcmp(x, y);
    free(x);
    free(y);
    if (!same)
      die("<body>", 0, "pointers of different types in ?:", NULL);
    base = unq(pa);
  }
  comp = mk(K_PTR);
  comp->inner = add_quals(base, q);
  *a = convert(*a, comp);
  *b = convert(*b, comp);
}

/* An arithmetic operand converts to the common type as clang's usual arithmetic conversions do: a floating common
 * type takes an integer operand through its promotion, an integer common type takes it directly. */
static Ex *arith_convert(Ex *e, Type *c) {
  if (is_builtin(c, "float") || is_builtin(c, "double") || is_builtin(c, "long double"))
    e = convert(e, promote(e->t));
  return convert(e, c);
}

static Ex *int_cond(Ex *e) {
  e = rv(e);
  if (is_integer(e->t))
    e = convert(e, promote(e->t));
  return e;
}

/* A scalar operand of a vector operation converts to the lanes' type, then spreads over the lanes. */
static Ex *splat(Ex *e, Type *vt) {
  Type *el = unq(vt)->inner;
  e = convert(e, el);
  return emit_node("ImplicitCastExpr", e->pos, unq(vt), 0);
}

static int is_comparison(const char *op) {
  return !strcmp(op, "==") || !strcmp(op, "!=") || !strcmp(op, "<") || !strcmp(op, ">") || !strcmp(op, "<=") ||
         !strcmp(op, ">=");
}

/* A comparison of vectors is a vector of integers of the same lane width and count, named by the width as clang
 * names it: char, short, int, or long long. */
static Type *vector_truth(Type *vt) {
  Type *el = unq(vt)->inner, *v;
  int bad = 0;
  long size = size_of(el, &bad);
  const char *name = size == 1 ? "char" : size == 2 ? "short" : size == 4 ? "int" : "long long";
  v = mk(K_VEC);
  v->n = unq(vt)->n;
  v->hasn = 1;
  v->inner = builtin_type(name);
  return v;
}

/* A binary operation with a vector operand, both read already: the lanes are operated on one by one, and the
 * scalar side, if any, is splatted to the vector's type. */
static Ex *vector_binary(const char *op, Ex *l, Ex *r, Tok *pos) {
  Type *vt = is_vec(l->t) ? unq(l->t) : unq(r->t);
  if (!strcmp(op, "&&") || !strcmp(op, "||"))
    die(files[pos->file], pos->line, "a logical operator on a vector", NULL);
  if (!is_arith(vt->inner))
    die(files[pos->file], pos->line, "a vector of something that isn't arithmetic", NULL);
  if (is_vec(l->t) && is_vec(r->t)) {
    if (!same_spelled(l->t, r->t))
      die(files[pos->file], pos->line, "vectors of different types", NULL);
  } else if (is_vec(l->t)) {
    r = splat(r, vt);
  } else {
    l = splat(l, vt);
  }
  return emit_node("BinaryOperator", pos, is_comparison(op) ? vector_truth(vt) : vt, 0);
}

static Ex *ex_binary(const char *op, Ex *l, Ex *r) {
  Tok *pos = l->pos;
  if (!strcmp(op, "&&") || !strcmp(op, "||")) {
    l = int_cond(l);
    r = int_cond(r);
    return emit_node("BinaryOperator", pos, int_type(), 0);
  }
  if (!strcmp(op, "<<") || !strcmp(op, ">>")) {
    Type *pl, *pr;
    l = rv(l);
    r = rv(r);
    if (is_vec(l->t) || is_vec(r->t))
      return vector_binary(op, l, r, pos);
    pl = promote(l->t);
    pr = promote(r->t);
    l = convert(l, pl);
    r = convert(r, pr);
    return emit_node("BinaryOperator", pos, pl, 0);
  }
  l = rv(l);
  r = rv(r);
  if (is_vec(l->t) || is_vec(r->t))
    return vector_binary(op, l, r, pos);
  if (!strcmp(op, "+") || !strcmp(op, "-")) {
    if (unq(l->t)->kind == K_PTR && is_integer(r->t)) {
      r = convert(r, promote(r->t));
      return emit_node("BinaryOperator", pos, unq(l->t), 0);
    }
    if (unq(r->t)->kind == K_PTR && is_integer(l->t) && !strcmp(op, "+")) {
      l = convert(l, promote(l->t));
      return emit_node("BinaryOperator", pos, unq(r->t), 0);
    }
    if (unq(l->t)->kind == K_PTR && unq(r->t)->kind == K_PTR && !strcmp(op, "-"))
      return emit_node("BinaryOperator", pos, builtin_type("long"), 0);
  }
  if (unq(l->t)->kind == K_PTR || unq(r->t)->kind == K_PTR) {
    /* a comparison with a null pointer constant, or between pointers: a void pointer converts to the other side's */
    if (!strcmp(op, "==") || !strcmp(op, "!=") || !strcmp(op, "<") || !strcmp(op, ">") ||
        !strcmp(op, "<=") || !strcmp(op, ">=")) {
      if (unq(l->t)->kind == K_PTR && is_integer(r->t))
        r = convert(r, l->t);
      else if (unq(r->t)->kind == K_PTR && is_integer(l->t))
        l = convert(l, r->t);
      else
        pointer_pair(&l, &r);
      return emit_node("BinaryOperator", pos, int_type(), 0);
    }
    die("<body>", 0, "pointer arithmetic this doesn't type", op);
  }
  {
    if (!is_arith(l->t) || !is_arith(r->t))
      die(files[pos->file], pos->line, "an operator on operands that aren't arithmetic", op);
    Type *c = common_type(l->t, r->t);
    l = arith_convert(l, c);
    r = arith_convert(r, c);
    if (!strcmp(op, "==") || !strcmp(op, "!=") || !strcmp(op, "<") || !strcmp(op, ">") ||
        !strcmp(op, "<=") || !strcmp(op, ">="))
      return emit_node("BinaryOperator", pos, int_type(), 0);
    return emit_node("BinaryOperator", pos, c, 0);
  }
}

static const char *const binops[][12] = {
    {"||", NULL},
    {"&&", NULL},
    {"|", NULL},
    {"^", NULL},
    {"&", NULL},
    {"==", "!=", NULL},
    {"<", ">", "<=", ">=", NULL},
    {"<<", ">>", NULL},
    {"+", "-", NULL},
    {"*", "/", "%", NULL},
};

static Ex *ex_level(P *p, int level) {
  Ex *l;
  if (level > 9)
    return ex_unary(p);
  l = ex_level(p, level + 1);
  for (;;) {
    int i, found = 0;
    Tok *k = pk(p);
    if (k->kind != TK_PUNCT)
      break;
    for (i = 0; binops[level][i]; i++)
      if (!strcmp(k->text, binops[level][i]))
        found = 1;
    if (!found)
      break;
    adv(p);
    {
      Ex *r = ex_level(p, level + 1);
      l = ex_binary(k->text, l, r);
    }
  }
  return l;
}

static Ex *ex_cond(P *p) {
  Ex *c = ex_level(p, 0);
  if (!isp(p, "?"))
    return c;
  if (is_vec(c->t))
    die(files[c->pos->file], c->pos->line, "a vector as a ?: condition", NULL);
  adv(p);
  {
    Ex *a, *b;
    Type *t;
    a = rv(ex_assign(p));
    if (!isp(p, ":"))
      die(files[pk(p)->file], pk(p)->line, "expected : in ?:", NULL);
    adv(p);
    b = rv(ex_cond(p));
    c = int_cond(c);
    if (is_arith(a->t) && is_arith(b->t)) {
      t = common_type(a->t, b->t);
      a = arith_convert(a, t);
      b = arith_convert(b, t);
    } else if (unq(a->t)->kind == K_PTR && unq(b->t)->kind == K_PTR) {
      conditional_pair(&a, &b);
      t = unq(a->t);
    } else if (unq(a->t)->kind == K_PTR && is_integer(b->t) && b->nullc) {
      b = convert(b, a->t);
      t = unq(a->t);
    } else if (unq(b->t)->kind == K_PTR && is_integer(a->t) && a->nullc) {
      a = convert(a, b->t);
      t = unq(b->t);
    } else if (same_spelled(a->t, b->t)) {
      t = unq(a->t);
    } else
      die(files[c->pos->file], c->pos->line, "a ?: this doesn't type", NULL);
    return emit_node("ConditionalOperator", c->pos, t, 0);
  }
}

static int is_assign_op(Tok *k) {
  static const char *const ops[] = {"=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>=", NULL};
  return is_bop(k, ops);
}

/* A compound assignment: the left side stays an lvalue, and both sides convert to the operator's computation type,
 * which clang names computeLHSType. The result has the left side's type. */
static Ex *compound_assign(const char *op, Ex *l, Ex *r) {
  char base[4];
  Type *lt = unq(l->t);
  size_t n = strlen(op);
  if (is_vec(l->t)) {
    char b[4];
    memcpy(b, op, n - 1);
    b[n - 1] = 0;
    if (!is_vec(r->t))
      r = splat(r, lt);
    else if (!same_spelled(l->t, r->t))
      die("<body>", 0, "vectors of different types in a compound assignment", NULL);
    return emit_node("CompoundAssignOperator", l->pos, lt, 0);
  }
  memcpy(base, op, n - 1);
  base[n - 1] = 0;
  if (lt->kind == K_PTR) {
    if (strcmp(base, "+") && strcmp(base, "-"))
      die("<body>", 0, "a compound assignment to a pointer this doesn't type", op);
    if (!is_integer(r->t))
      die("<body>", 0, "a pointer compound assignment with a non-integer", op);
    convert(r, promote(r->t));
    return emit_node("CompoundAssignOperator", l->pos, lt, 0);
  }
  if (!strcmp(base, "<<") || !strcmp(base, ">>")) {
    Type *pr = promote(r->t);
    convert(r, pr);
    return emit_node("CompoundAssignOperator", l->pos, lt, 0);
  }
  if (!is_arith(l->t) || !is_arith(r->t))
    die("<body>", 0, "a compound assignment this doesn't type", op);
  {
    Type *c = common_type(l->t, r->t);
    arith_convert(r, c);
  }
  return emit_node("CompoundAssignOperator", l->pos, lt, 0);
}

static Ex *ex_assign(P *p) {
  Ex *l = ex_cond(p);
  Tok *k = pk(p);
  if (is_assign_op(k)) {
    Ex *r;
    adv(p);
    if (!strcmp(k->text, "=")) {
      r = rv(ex_assign(p));
      init_value(r, l->t);
      if (quals_of(l->t) & Q_ATOMIC)
        emit_node("ImplicitCastExpr", r->pos, l->t, 0);
      return emit_node("BinaryOperator", l->pos, unq(l->t), 0);
    }
    return compound_assign(k->text, l, rv(ex_assign(p)));
  }
  return l;
}

static Ex *ex_expr(P *p) {
  Ex *e = ex_assign(p);
  while (isp(p, ",")) {
    Ex *r;
    adv(p);
    r = rv(ex_assign(p));
    e = emit_node("BinaryOperator", e->pos, r->t, 0);
  }
  return e;
}

/* ---- statements ---- */

static void ex_init(P *p, Type *t);
static void init_list(P *p, Type *u, int braced);

static int same_spelled(Type *a, Type *b) {
  char *x = spell(unq(a)), *y = spell(unq(b));
  int same = !strcmp(x, y);
  free(x);
  free(y);
  return same;
}

static int is_aggregate(Type *t) {
  Type *u = unq(t);
  return u->kind == K_ARR || u->kind == K_VEC || (u->kind == K_TAG && !is_enum(u));
}

/* Whether the element at p is a value of struct type u, as opposed to the first of u's elided members. It is
 * parsed speculatively, and the parse is undone: its rows are dropped and the position restored. */
/* A value that initializes an object of type declared. A null pointer converts to a qualified pointer type with
 * the qualifiers, as clang's cast does; any other value converts to the unqualified type. */
static void init_value(Ex *e, Type *declared) {
  if (quals_of(declared) && e->nullc && unq(declared)->kind == K_PTR) {
    if (!same_spelled(e->t, declared))
      emit_node("ImplicitCastExpr", e->pos, declared, 0);
    return;
  }
  convert(e, unq(declared));
}

static int is_struct_value(P *p, Type *u) {
  size_t at = p->i, rows = body_rows.n;
  int nl = nlocals, ns = nscope, ok = 0;
  volatile int result = 0;
  int was = trying;
  trying = 1;
  if (setjmp(try_jb) == 0) {
    Ex *e = ex_assign(p);
    result = same_spelled(e->t, u);
  }
  trying = was;
  ok = result;
  p->i = at;
  body_rows.n = rows;
  nlocals = nl;
  nscope = ns;
  return ok;
}

/* One element of an initializer list: a braced list, a string for a char array, an aggregate without braces
 * (clang shows it as an InitListExpr placed at its first element), or a value converted to the element's type. */
static void elem_init(P *p, Type *el) {
  Type *u = unq(el);
  if (isp(p, "{")) {
    ex_init(p, el);
    return;
  }
  if (u->kind == K_ARR && pk(p)->kind == TK_STR) {
    string_init(p, u);
    return;
  }
  if (is_aggregate(u) && !(u->kind == K_TAG && is_struct_value(p, u))) {
    Tok *start = pk(p);
    init_list(p, u, 0);
    emit_node("InitListExpr", start, u, 0);
    return;
  }
  {
    Ex *e = rv(ex_assign(p));
    if (is_aggregate(e->t) && !same_spelled(e->t, u))
      die(files[pk(p)->file], pk(p)->line, "a struct where a scalar is expected", NULL);
    init_value(e, el);
  }
}

/* The elements of an aggregate: braced when the list has its braces, and otherwise elided, which takes only as
 * many as the aggregate holds. Designators place an element: [n] in an array, .name in a struct. */
static void init_list(P *p, Type *u, int braced) {
  if (u->kind == K_ARR || u->kind == K_VEC) {
    long idx = 0, count = 0;
    for (;;) {
      if (braced ? isp(p, "}") : (isp(p, "}") || (u->hasn && idx >= u->n)))
        break;
      if (pk(p)->kind == TK_EOF)
        die(files[pk(p)->file], pk(p)->line, "unclosed initializer", NULL);
      if (isp(p, ".") || (isp(p, "[") && !braced))
        die(files[pk(p)->file], pk(p)->line, "a designator this doesn't type", NULL);
      if (isp(p, "[")) {
        adv(p);
        {
          int bad = 0;
          idx = ev_cond(p, &bad);
          if (bad)
            die(files[pk(p)->file], pk(p)->line, "a non-constant array designator", NULL);
        }
        if (!isp(p, "]"))
          die(files[pk(p)->file], pk(p)->line, "expected ]", NULL);
        adv(p);
        if (!isp(p, "="))
          die(files[pk(p)->file], pk(p)->line, "expected = after a designator", NULL);
        adv(p);
      }
      if (u->hasn && idx >= u->n)
        die(files[pk(p)->file], pk(p)->line, "an excess initializer", NULL);
      elem_init(p, u->inner);
      idx++;
      if (idx > count)
        count = idx;
      if (!braced && u->hasn && idx >= u->n)
        break;
      if (isp(p, ","))
        adv(p);
      else if (braced) {
        if (!isp(p, "}"))
          die(files[pk(p)->file], pk(p)->line, "expected , or } in an initializer", NULL);
      } else
        break;
    }
    if (!u->hasn) {
      u->hasn = 1;
      u->n = count;
    }
    return;
  }
  {
    TagDef *d = def_of(u);
    Member **fs;
    int i, nf = 0, fi = 0;
    if (!d || !d->known)
      die(files[pk(p)->file], pk(p)->line, "an initializer for an incomplete type", NULL);
    fs = xmalloc((size_t)(d->nm ? d->nm : 1) * sizeof *fs);
    for (i = 0; i < d->nm; i++) {
      if (d->m[i].anon)
        die(files[pk(p)->file], pk(p)->line, "an initializer for an anonymous member", NULL);
      if (d->m[i].name[0])
        fs[nf++] = &d->m[i];
    }
    for (;;) {
      if (braced ? isp(p, "}") : (isp(p, "}") || fi >= nf))
        break;
      if (pk(p)->kind == TK_EOF)
        die(files[pk(p)->file], pk(p)->line, "unclosed initializer", NULL);
      if (isp(p, "[") || (isp(p, ".") && !braced))
        die(files[pk(p)->file], pk(p)->line, "a designator this doesn't type", NULL);
      if (isp(p, ".")) {
        Tok *nm;
        int j;
        adv(p);
        nm = pk(p);
        if (nm->kind != TK_ID)
          die(files[nm->file], nm->line, "a member name", NULL);
        for (j = 0; j < nf && strcmp(fs[j]->name, nm->text); j++)
          ;
        if (j == nf)
          die(files[nm->file], nm->line, "no such member", nm->text);
        fi = j;
        adv(p);
        if (!isp(p, "="))
          die(files[pk(p)->file], pk(p)->line, "expected = after a designator", NULL);
        adv(p);
      }
      if (fi >= nf)
        die(files[pk(p)->file], pk(p)->line, "an excess initializer", NULL);
      elem_init(p, fs[fi]->t);
      fi++;
      if (d->is_union) {
        if (braced) {
          if (isp(p, ","))
            adv(p);
          if (!isp(p, "}"))
            die(files[pk(p)->file], pk(p)->line, "an excess initializer", NULL);
        }
        break;
      }
      if (!braced && fi >= nf)
        break;
      if (isp(p, ","))
        adv(p);
      else if (braced) {
        if (!isp(p, "}"))
          die(files[pk(p)->file], pk(p)->line, "expected , or } in an initializer", NULL);
      } else
        break;
    }
    free(fs);
  }
}

/* A braced initializer for t: a list of an aggregate, or one value in braces for a scalar. The InitListExpr is
 * placed at its brace, once its elements are read, which is when an unsized array's size is known. */
static void ex_init(P *p, Type *t) {
  Tok *open = pk(p);
  Type *u = unq(t);
  if (!isp(p, "{"))
    die(files[open->file], open->line, "expected {", NULL);
  adv(p);
  if (is_aggregate(u))
    init_list(p, u, 1);
  else if (!isp(p, "}")) {
    elem_init(p, u);
    if (isp(p, ","))
      adv(p);
  }
  if (!isp(p, "}"))
    die(files[pk(p)->file], pk(p)->line, "an excess initializer", NULL);
  adv(p);
  emit_node("InitListExpr", open, u, 0);
}

/* The size of an operand of sizeof, in a body: the operand's type, read without its rows, since clang doesn't dump
 * the operand of a constant array's size. The operand runs from `from` to `to`, the close parenthesis. */
static long body_sizeof(P *p, size_t from, size_t to, int *bad) {
  P q;
  Ex *e;
  size_t rows = body_rows.n;
  int bad2 = 0;
  q.t = p->t;
  q.i = from;
  q.end = to;
  e = ex_expr(&q);
  body_rows.n = rows;
  if ((size_t)q.i != to - 1)
    die(files[pk(p)->file], pk(p)->line, "a sizeof this doesn't read", NULL);
  {
    long v = size_of(e->t, &bad2);
    *bad = bad2;
    return v;
  }
}

/* Whether an array's size, or an inner array's, is not a constant the analysis can read. */
static int array_size_unknown(Type *t) {
  for (;;) {
    while (t->kind == K_QUAL)
      t = t->inner;
    if (t->kind != K_ARR)
      return 0;
    if (!t->hasn)
      return 1;
    t = t->inner;
  }
}

static void ex_local_decl(P *p) {
  Spec s;
  skip_ext(p);
  spec(p, &s);
  if (isp(p, ";")) {
    adv(p);
    return;
  }
  for (;;) {
    char *name = NULL;
    Tok *at = NULL;
    Type *t;
    pending_vector = 0;
    t = declarator(p, s.type, &name, &at);
    skip_attrs(p);
    if (pending_vector) {
      /* a vector attribute after the name, as in a typedef's `__attribute__((vector_size(8)))` */
      t = apply_vector(t, pending_vector);
      pending_vector = 0;
    }
    if (!name)
      die(files[pk(p)->file], pk(p)->line, "a local without a name", NULL);
    if (!s.td && !isp(p, "=") && array_size_unknown(t))
      die(files[pk(p)->file], pk(p)->line, "a local array whose size isn't a constant", name);
    if (s.td) {
      name_anonymous_tag(t, name);
      local_td_add(name, t);
    } else {
      local_add(name, t);
      if (isp(p, "=")) {
        adv(p);
        if (isp(p, "{")) {
          ex_init(p, t);
        } else if (unq(t)->kind == K_ARR && pk(p)->kind == TK_STR) {
          Ex *e = string_init(p, unq(t));
          if (!unq(t)->hasn) {
            unq(t)->hasn = 1;
            unq(t)->n = unq(e->t)->n;
          }
        } else {
          Ex *e = rv(ex_assign(p));
          if (quals_of(t) & Q_ATOMIC) {
            convert(e, unq(t));
            emit_node("ImplicitCastExpr", e->pos, t, 0);
          } else
            init_value(e, t);
        }
      }
    }
    if (isp(p, ","))
      adv(p);
    else {
      if (!isp(p, ";"))
        die(files[pk(p)->file], pk(p)->line, "expected ; after a local", NULL);
      adv(p);
      return;
    }
  }
}

/* A memory operand is an lvalue, as is: an input with a memory-only constraint is not read. */
static int memory_constraint(const char *text) {
  const char *t = text + 1;
  while (*t == '=' || *t == '+' || *t == '&')
    t++;
  return !strcmp(t, "m\"") || !strcmp(t, "o\"") || !strcmp(t, "V\"") || !strcmp(t, "Q\"");
}

/* One list of operands, outputs or inputs, up to the colon or close paren that ends it. Outputs are lvalues as
 * they are; an input is read, unless it's a memory operand. Clang's GCCAsmStmt has these as its children. */
static void asm_operands(P *p, int inputs) {
  while (!isp(p, ":") && !isp(p, ")")) {
    Tok *c;
    if (isp(p, "[")) {
      adv(p);
      if (pk(p)->kind != TK_ID)
        die(files[pk(p)->file], pk(p)->line, "an asm operand name", NULL);
      adv(p);
      if (!isp(p, "]"))
        die(files[pk(p)->file], pk(p)->line, "expected ] after an asm operand name", NULL);
      adv(p);
    }
    c = pk(p);
    if (c->kind != TK_STR || c->text[0] != '"')
      die(files[c->file], c->line, "an asm constraint", NULL);
    adv(p);
    if (!isp(p, "("))
      die(files[pk(p)->file], pk(p)->line, "expected ( after an asm constraint", NULL);
    adv(p);
    if (inputs && !memory_constraint(c->text))
      rv(ex_assign(p));
    else
      ex_assign(p);
    if (!isp(p, ")"))
      die(files[pk(p)->file], pk(p)->line, "expected ) after an asm operand", NULL);
    adv(p);
    if (isp(p, ","))
      adv(p);
    else if (!isp(p, ":") && !isp(p, ")"))
      die(files[pk(p)->file], pk(p)->line, "expected , or : between asm operands", NULL);
  }
}

static void ex_asm(P *p) {
  adv(p);
  while (pk(p)->kind == TK_ID && (!strcmp(pk(p)->text, "volatile") || !strcmp(pk(p)->text, "__volatile") ||
                                  !strcmp(pk(p)->text, "__volatile__") || !strcmp(pk(p)->text, "goto") ||
                                  !strcmp(pk(p)->text, "inline") || !strcmp(pk(p)->text, "__inline__")))
    adv(p);
  if (!isp(p, "("))
    die(files[pk(p)->file], pk(p)->line, "expected ( after asm", NULL);
  adv(p);
  while (pk(p)->kind == TK_STR)
    adv(p);
  if (isp(p, ":")) {
    adv(p);
    asm_operands(p, 0);
    if (isp(p, ":")) {
      adv(p);
      asm_operands(p, 1);
      if (isp(p, ":")) {
        adv(p);
        while (pk(p)->kind == TK_STR || isp(p, ","))
          adv(p);
        if (isp(p, ":")) {
          adv(p);
          while (pk(p)->kind == TK_ID || isp(p, ","))
            adv(p);
        }
      }
    }
  }
  if (!isp(p, ")"))
    die(files[pk(p)->file], pk(p)->line, "expected ) after asm", NULL);
  adv(p);
  if (!isp(p, ";"))
    die(files[pk(p)->file], pk(p)->line, "expected ; after asm", NULL);
  adv(p);
}

static void ex_stmt(P *p) {
  Tok *k;
  if (ext_decl(p))
    skip_ext(p);
  k = pk(p);
  if (is(k, "{")) {
    ex_block(p);
    return;
  }
  if (is(k, ";")) {
    adv(p);
    return;
  }
  if (k->kind == TK_ID && (!strcmp(k->text, "asm") || !strcmp(k->text, "__asm") || !strcmp(k->text, "__asm__"))) {
    ex_asm(p);
    return;
  }
  if (k->kind == TK_ID && (!strcmp(k->text, "__attribute__") || !strcmp(k->text, "__attribute"))) {
    skip_attr(p);
    if (!isp(p, ";"))
      die(files[pk(p)->file], pk(p)->line, "expected ; after an attribute", NULL);
    adv(p);
    return;
  }
  if (k->kind == TK_ID && !strcmp(k->text, "_Static_assert")) {
    adv(p);
    if (!isp(p, "("))
      die(files[k->file], k->line, "expected ( after _Static_assert", NULL);
    adv(p);
    convert(rv(ex_cond(p)), builtin_type("_Bool"));
    if (!isp(p, ","))
      die(files[pk(p)->file], pk(p)->line, "expected , in _Static_assert", NULL);
    adv(p);
    /* the message is a string clang leaves untyped, so it has no row */
    if (pk(p)->kind != TK_STR)
      die(files[pk(p)->file], pk(p)->line, "a _Static_assert message that isn't a string", NULL);
    while (pk(p)->kind == TK_STR)
      adv(p);
    if (!isp(p, ")"))
      die(files[pk(p)->file], pk(p)->line, "expected ) after _Static_assert", NULL);
    adv(p);
    if (!isp(p, ";"))
      die(files[pk(p)->file], pk(p)->line, "expected ; after _Static_assert", NULL);
    adv(p);
    return;
  }
  if (k->kind == TK_ID && !strcmp(k->text, "if")) {
    Ex *c;
    adv(p);
    if (!isp(p, "("))
      die(files[k->file], k->line, "expected ( after if", NULL);
    adv(p);
    c = rv(ex_expr(p));
    (void)c;
    if (!isp(p, ")"))
      die(files[pk(p)->file], pk(p)->line, "expected ) after if", NULL);
    adv(p);
    ex_stmt(p);
    if (pk(p)->kind == TK_ID && !strcmp(pk(p)->text, "else")) {
      adv(p);
      ex_stmt(p);
    }
    return;
  }
  if (k->kind == TK_ID && (!strcmp(k->text, "while") || !strcmp(k->text, "switch"))) {
    int sw = !strcmp(k->text, "switch");
    adv(p);
    if (!isp(p, "("))
      die(files[k->file], k->line, "expected (", NULL);
    adv(p);
    if (sw) {
      Type *saved = cur_switch;
      Ex *c = int_cond(ex_expr(p));
      if (!isp(p, ")"))
        die(files[pk(p)->file], pk(p)->line, "expected )", NULL);
      adv(p);
      cur_switch = unq(c->t);
      ex_stmt(p);
      cur_switch = saved;
      return;
    }
    rv(ex_expr(p));
    if (!isp(p, ")"))
      die(files[pk(p)->file], pk(p)->line, "expected )", NULL);
    adv(p);
    ex_stmt(p);
    return;
  }
  if (k->kind == TK_ID && !strcmp(k->text, "do")) {
    adv(p);
    ex_stmt(p);
    if (!(pk(p)->kind == TK_ID && !strcmp(pk(p)->text, "while")))
      die(files[pk(p)->file], pk(p)->line, "expected while", NULL);
    adv(p);
    if (!isp(p, "("))
      die(files[pk(p)->file], pk(p)->line, "expected (", NULL);
    adv(p);
    rv(ex_expr(p));
    if (!isp(p, ")"))
      die(files[pk(p)->file], pk(p)->line, "expected )", NULL);
    adv(p);
    if (!isp(p, ";"))
      die(files[pk(p)->file], pk(p)->line, "expected ; after do", NULL);
    adv(p);
    return;
  }
  if (k->kind == TK_ID && !strcmp(k->text, "for")) {
    adv(p);
    if (!isp(p, "("))
      die(files[k->file], k->line, "expected ( after for", NULL);
    adv(p);
    scope_push();
    if (starts_type(p) || is(pk(p), "static"))
      ex_local_decl(p);
    else if (!isp(p, ";")) {
      rv(ex_expr(p));
      if (!isp(p, ";"))
        die(files[pk(p)->file], pk(p)->line, "expected ; in for", NULL);
      adv(p);
    } else
      adv(p);
    if (!isp(p, ";")) {
      rv(ex_expr(p));
    }
    if (!isp(p, ";"))
      die(files[pk(p)->file], pk(p)->line, "expected ; in for", NULL);
    adv(p);
    if (!isp(p, ")")) {
      rv(ex_expr(p));
    }
    if (!isp(p, ")"))
      die(files[pk(p)->file], pk(p)->line, "expected ) in for", NULL);
    adv(p);
    ex_stmt(p);
    scope_pop();
    return;
  }
  if (k->kind == TK_ID && (!strcmp(k->text, "case"))) {
    Ex *c;
    adv(p);
    c = rv(ex_cond(p));
    if (cur_switch)
      convert(c, cur_switch);
    if (!isp(p, ":"))
      die(files[pk(p)->file], pk(p)->line, "expected : after case", NULL);
    adv(p);
    ex_stmt(p);
    return;
  }
  if (k->kind == TK_ID && (!strcmp(k->text, "default"))) {
    adv(p);
    if (!isp(p, ":"))
      die(files[pk(p)->file], pk(p)->line, "expected : after default", NULL);
    adv(p);
    ex_stmt(p);
    return;
  }
  if (k->kind == TK_ID && !strcmp(k->text, "return")) {
    adv(p);
    if (!isp(p, ";")) {
      Ex *e = rv(ex_expr(p));
      if (unq(cur_ret)->kind != K_BUILTIN || strcmp(unq(cur_ret)->name, "void"))
        convert(e, cur_ret);
    }
    if (!isp(p, ";"))
      die(files[pk(p)->file], pk(p)->line, "expected ; after return", NULL);
    adv(p);
    return;
  }
  if (k->kind == TK_ID && (!strcmp(k->text, "break") || !strcmp(k->text, "continue"))) {
    adv(p);
    if (!isp(p, ";"))
      die(files[pk(p)->file], pk(p)->line, "expected ;", NULL);
    adv(p);
    return;
  }
  if (k->kind == TK_ID && !strcmp(k->text, "goto")) {
    adv(p);
    if (isp(p, "*")) {
      /* a computed goto: its target is a label's address, converted to const void * */
      Type *cv = mk(K_QUAL), *cp = mk(K_PTR);
      Ex *e;
      adv(p);
      e = rv(ex_expr(p));
      cv->quals = Q_CONST;
      cv->inner = builtin_type("void");
      cp->inner = cv;
      convert(e, cp);
      if (!isp(p, ";"))
        die(files[pk(p)->file], pk(p)->line, "expected ; after goto", NULL);
      adv(p);
      return;
    }
    adv(p);
    if (!isp(p, ";"))
      die(files[pk(p)->file], pk(p)->line, "expected ;", NULL);
    adv(p);
    return;
  }
  if (k->kind == TK_ID && is(pk_at(p, 1), ":") && !starts_type(p)) {
    adv(p);
    adv(p);
    ex_stmt(p);
    return;
  }
  if (starts_type(p) || is(k, "static") || is(k, "extern") || is(k, "typedef")) {
    ex_local_decl(p);
    return;
  }
  rv(ex_expr(p));
  if (!isp(p, ";"))
    die(files[pk(p)->file], pk(p)->line, "expected ; after an expression", NULL);
  adv(p);
}

static void ex_block(P *p) {
  if (!isp(p, "{"))
    die(files[pk(p)->file], pk(p)->line, "expected {", NULL);
  adv(p);
  scope_push();
  while (!isp(p, "}")) {
    if (pk(p)->kind == TK_EOF)
      die(files[pk(p)->file], pk(p)->line, "unclosed block", NULL);
    ex_stmt(p);
  }
  adv(p);
  scope_pop();
}

/* A function's body: its parameters are in scope, and its expressions are typed. A body the analysis can't
 * type is skipped whole, with its rows left out, and the skip is counted. */
static int body_gaps;

static void function_body(P *p, Type *fn, const char *name) {
  size_t start = p->i;
  int saved_nlocals = nlocals, saved_nscope = nscope, i;
  Type *saved_ret = cur_ret;
  volatile int ok = 0;
  cur_fn = fn;
  cur_fn_name = name;
  memset(&body_rows, 0, sizeof body_rows);
  scope_push();
  for (i = 0; i < fn->np; i++)
    if (fn->pnames[i][0])
      local_add(fn->pnames[i], decay_param(fn->params[i]));
  cur_ret = fn->inner;
  body_active = 1;
  body_why = NULL;
  if (setjmp(body_jb) == 0) {
    ex_block(p);
    ok = 1;
  }
  body_active = 0;
  if (ok) {
    fwrite(body_rows.s, 1, body_rows.n, stdout);
  } else {
    body_gaps++;
    if (getenv("DECLS_TRACE") && body_why)
      fprintf(stderr, "decls: skipped a body of %s: %s\n", name, body_why);
    p->i = start;
    skip_balanced(p);
  }
  free(body_rows.s);
  memset(&body_rows, 0, sizeof body_rows);
  nlocals = saved_nlocals;
  nscope = saved_nscope;
  cur_ret = saved_ret;
}

static void declaration(P *p);
static void function_body(P *p, Type *fn, const char *name);

/* clang names an anonymous struct, union or enum declared by a typedef after the typedef */
static void name_anonymous_tag(Type *t, const char *name) {
  if (t->kind == K_TAG && strstr(t->name, " @")) {
    char *n = xmalloc(strlen(name) + 8);
    strcpy(n, t->name[0] == 'u' ? "union " : (t->name[0] == 'e' ? "enum " : "struct "));
    strcat(n, name);
    if (t->name[0] == 'e' && enum_negative(t->name))
      enum_negative_mark(n);
    t->name = n;
  }
}

static void declaration(P *p) {
  Spec s;
  long vector_spec;
  char *mode_spec;
  size_t dfrom = p->i;
  pending_mode = NULL;
  pending_vector = 0;
  spec(p, &s);
  /* attributes before the type belong to every declarator */
  vector_spec = pending_vector;
  mode_spec = pending_mode;
  if (isp(p, ";")) {
    /* a tag alone declares nothing; anything else is a declaration without a name */
    if (s.type->kind != K_TAG && !s.td)
      die(files[pk(p)->file], pk(p)->line, "declaration without a name", NULL);
    adv(p);
    return;
  }
  for (;;) {
    char *name = NULL;
    Tok *at = NULL;
    Type *t;
    pending_mode = mode_spec;
    pending_vector = vector_spec;
    pending_transparent = 0;
    t = declarator(p, s.type, &name, &at);
    skip_attrs(p);
    if (pending_transparent && t->kind == K_TAG && def_of(t))
      def_of(t)->transparent = 1;
    if (pending_mode)
      t = apply_mode(t, pending_mode);
    pending_mode = NULL;
    {
      /* a vector attribute before the declaration's type is the return type's, for a function */
      long vec = vector_spec ? vector_spec : pending_vector;
      if (vec) {
        if (t->kind == K_FN)
          t->inner = apply_vector(t->inner, vec);
        else
          t = apply_vector(t, vec);
      }
    }
    pending_vector = 0;
    if (isp(p, "=") && t->kind == K_ARR && !t->hasn && !string_size(p, t))
      brace_size(p, t);
    if (!name)
      die(files[pk(p)->file], pk(p)->line, "declaration without a name", NULL);
    if (t->kind == K_FN && name && at && t->inner)
      t->rtxt = spell_tokens(p, dfrom, (size_t)(at - p->t), (size_t)-1, 0);
    if (t->kind == K_FN && name) {
      if (t->proto)
        proto_mark(name);
      else if (isp(p, "{") && proto_seen(name))
        t->proto = 1;
    }
    if (s.td) {
      name_anonymous_tag(t, name);
      row(at, "TypedefDecl", name, t);
      typedef_add(name, t);
    } else if (t->kind == K_FN) {
      int i;
      row(at, "FunctionDecl", name, t);
      var_add(name, t);
      for (i = 0; i < t->np; i++)
        row(t->ptok[i], "ParmVarDecl", t->pnames[i], decay_param(t->params[i]));
    } else {
      row(at, "VarDecl", name, t);
      var_add(name, t);
    }
    if (isp(p, "=")) {
      while (!isp(p, ",") && !isp(p, ";") && pk(p)->kind != TK_EOF) {
        if (isp(p, "(") || isp(p, "[") || isp(p, "{"))
          skip_balanced(p);
        else
          adv(p);
      }
    }
    if (isp(p, "{") && t->kind == K_FN) {
      function_body(p, t, name);
      return;
    }
    if (isp(p, ",")) {
      adv(p);
      continue;
    }
    expect(p, ";");
    return;
  }
}

#include "builtins.inc"

/* The declarations of a unit, in order: each one typed and printed, and its names kept for the bodies that follow. */
static void parse_unit(P *p) {
  while (pk(p)->kind != TK_EOF) {
    if (isp(p, ";")) {
      adv(p);
      continue;
    }
    if (isp(p, "_Static_assert") || isp(p, "static_assert")) {
      while (!isp(p, ";") && pk(p)->kind != TK_EOF)
        adv(p);
      adv(p);
      continue;
    }
    if (isp(p, "__extension__")) {
      adv(p);
      continue;
    }
    if (isp(p, "__asm__") || isp(p, "__asm") || isp(p, "asm")) {
      while (!isp(p, ";") && pk(p)->kind != TK_EOF) {
        if (isp(p, "(")) {
          skip_balanced(p);
          continue;
        }
        adv(p);
      }
      adv(p);
      continue;
    }
    declaration(p);
  }
}

/* decls_main analyzes one preprocessed file and prints its rows on stdout. The hub links this in (AUTOMOD_HUB)
 * and runs it in a child process per file; the standalone analyzer gets a main that calls it. */
int decls_main(int argc, char **argv) {
  FILE *f;
  char *src;
  c_types = getenv("DECLS_C") != NULL;
  long n;
  P p;
  if (argc != 2) {
    fprintf(stderr, "usage: decls preprocessed.i\n");
    return 1;
  }
  f = fopen(argv[1], "rb");
  if (!f) {
    perror(argv[1]);
    return 1;
  }
  fseek(f, 0, SEEK_END);
  n = ftell(f);
  fseek(f, 0, SEEK_SET);
  src = xmalloc((size_t)n + 1);
  if (fread(src, 1, (size_t)n, f) != (size_t)n) {
    fprintf(stderr, "decls: read failed\n");
    return 1;
  }
  fclose(f);
  typedef_builtins();
  builtin_fns();
  {
    /* the prototypes as one unit: tokenize ends each piece with an end-of-file token */
    size_t total = 1, at = 0;
    int i;
    char *all;
    for (i = 0; builtins_prelude[i]; i++)
      total += strlen(builtins_prelude[i]) + 1;
    all = xmalloc(total);
    for (i = 0; builtins_prelude[i]; i++) {
      size_t len = strlen(builtins_prelude[i]);
      memcpy(all + at, builtins_prelude[i], len);
      at += len;
      all[at++] = '\n';
    }
    all[at] = 0;
    tokenize(all, at);
    free(all);
  }
  p.t = toks;
  p.i = 0;
  p.end = ntoks - 1;
  quiet = 1;
  parse_unit(&p);
  quiet = 0;
  ntoks = 0;
  tokenize(src, (size_t)n);
  assign_columns();
  p.t = toks;
  p.i = 0;
  p.end = ntoks - 1;
  parse_unit(&p);
  return 0;
}

#ifndef AUTOMOD_HUB
int main(int argc, char **argv) { return decls_main(argc, argv); }
#endif
