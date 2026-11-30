/*
 * automod.c - non-invasive module tooling for C.
 *
 * Build:  cc -std=c99 -O2 -o automod automod.c
 *
 * What it does
 *   Reads plain, unmodified .c files with a fast lexer plus a tiny top-level
 *   parser and derives a module interface from them:
 *     - every non-static function DEFINED in foo.c   -> prototype
 *     - every non-static global variable in foo.c    -> extern declaration
 *     - the .c file's #include lines                 -> copied, so types
 * resolve
 *     - #if/#ifdef context around each symbol        -> preserved
 *   and writes that to <outdir>/<module>.h. Your sources are never touched.
 *
 * Commands
 *   automod hub   [-o .cmod/mod.h] files...     ONE mod.h, see "Hub mode"
 *   automod gen   [-r root] [-o outdir] files...   headers + outdir/deps.mk
 *   automod print file.c                           show the header on stdout
 *   automod link  [-r root] [-e ext] entry.c files...
 *                                               modules reachable from entry
 *
 * Hub mode
 *   Each file says what it is, then includes the generated hub:
 *       #define module net
 *       #define import (core, log)
 *       #include "mod.h"
 *   mod.h picks, via #if on token-pasted macros, the declarations of the
 *   file's own module (public + cmod:private) and of each imported module
 *   (public only), then #undefs module/import. -m/-i rename those macros.
 *
 * Optional hints (plain comments, first thing on their line; ignored by
 * every compiler):
 *   // cmod:private     module-internal: hidden from importers / classic
 * headers
 *   // cmod:pub         copy the next typedef / struct / enum / #define
 *                       verbatim into the header
 *
 * Gradual adoption: a module whose .c includes its own hand-written header
 * ("foo.c" includes "foo.h"), or that exports nothing (main.c), gets no
 * generated header, but still takes part in dependency/link analysis.
 *
 * Known limits (by design, it is a lexer, not a compiler): K&R definitions,
 * declarations produced by macros without a trailing ';', and macros or types
 * defined in the .c that appear in public signatures (use cmod:pub).
 *
 * Only ISO C99 except one mkdir() shim in MKDIR below.
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200112L
#endif
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <stdint.h>
#if defined(_WIN32)
#include <direct.h>
#include <fcntl.h>
#include <io.h>
#define MKDIR(p) _mkdir(p)
#define AUTOMOD_POPEN _popen
#define AUTOMOD_PCLOSE _pclose
#define AUTOMOD_QUOTE "\""
#else
#include <sys/stat.h>
#include <sys/types.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/wait.h>
#define MKDIR(p) mkdir((p), 0777)
#define AUTOMOD_POPEN popen
#define AUTOMOD_PCLOSE pclose
#define AUTOMOD_QUOTE "'"
#endif

/* ---------- small utilities ---------- */

/* With the server regenerating in-process (Windows), errors jump back to it. */
static jmp_buf g_fail_jb;
static int g_fail_armed = 0;

static void die(const char *m, const char *a) {
  fprintf(stderr, "automod: %s%s%s\n", m, a ? ": " : "", a ? a : "");
  if (g_fail_armed)
    longjmp(g_fail_jb, 1);
  exit(1);
}
static void *xrealloc(void *p, size_t n) {
  p = realloc(p, n ? n : 1);
  if (!p)
    die("out of memory", NULL);
  return p;
}
static char *xstrndup(const char *s, size_t n) {
  char *r = xrealloc(NULL, n + 1);
  memcpy(r, s, n);
  r[n] = 0;
  return r;
}
static char *xstrdup(const char *s) { return xstrndup(s, strlen(s)); }

#define PUSH(a, n, c, v)                                                       \
  do {                                                                         \
    if ((n) >= (c)) {                                                          \
      (c) = (c) ? (c) * 2 : 16;                                                \
      (a) = xrealloc((a), (c) * sizeof *(a));                                  \
    }                                                                          \
    (a)[(n)++] = (v);                                                          \
  } while (0)

typedef struct {
  char *p;
  size_t n, cap;
} Buf;
static void bput(Buf *b, const char *s, size_t n) {
  if (b->n + n + 1 > b->cap) {
    b->cap = (b->n + n + 1) * 2;
    b->p = xrealloc(b->p, b->cap);
  }
  memcpy(b->p + b->n, s, n);
  b->n += n;
  b->p[b->n] = 0;
}
static void bputs(Buf *b, const char *s) { bput(b, s, strlen(s)); }
static void bputc(Buf *b, char c) { bput(b, &c, 1); }

static char *slurp(const char *path, size_t *len) {
  char tmp[65536];
  size_t r;
  Buf b = {0};
  FILE *f = fopen(path, "rb");
  if (!f)
    return NULL;
  while ((r = fread(tmp, 1, sizeof tmp, f)) > 0)
    bput(&b, tmp, r);
  fclose(f);
  if (!b.p)
    bputs(&b, "");
  *len = b.n;
  return b.p;
}

static void mkdirs(const char *path) {
  char *p = xstrdup(path), *s;
  for (s = p + 1; *s; s++)
    if (*s == '/') {
      *s = 0;
      MKDIR(p);
      *s = '/';
    }
  free(p);
}

/* Rewrite only on change so make sees stable mtimes. */
static void write_if_changed(const char *path, const char *data, size_t n) {
  size_t on = 0;
  char *old = slurp(path, &on);
  FILE *f;
  if (old && on == n && !memcmp(old, data, n)) {
    free(old);
    return;
  }
  free(old);
  mkdirs(path);
  f = fopen(path, "wb");
  if (!f)
    die("cannot write", path);
  fwrite(data, 1, n, f);
  fclose(f);
}

/* ---------- paths ---------- */

static char *normpath(const char *in) {
  char *p = xstrdup(in);
  size_t L = strlen(p), nseg = 0, base,
         *st = xrealloc(NULL, (L + 1) * sizeof *st);
  char *out = xrealloc(NULL, L + 2), *w = out;
  const char *s;
#if defined(_WIN32)
  size_t k;
  for (k = 0; k < L; k++)
    if (p[k] == '\\')
      p[k] = '/';
#endif
  s = p;
  if (*s == '/') {
    *w++ = '/';
    s++;
  }
  base = (size_t)(w - out);
  while (*s) {
    const char *e = s;
    size_t len;
    while (*e && *e != '/')
      e++;
    len = (size_t)(e - s);
    if (len == 0 || (len == 1 && s[0] == '.')) {
    } else if (len == 2 && s[0] == '.' && s[1] == '.' && nseg > 0) {
      w = out + st[--nseg];
    } else {
      st[nseg++] = (size_t)(w - out);
      if ((size_t)(w - out) > base)
        *w++ = '/';
      memcpy(w, s, len);
      w += len;
    }
    s = *e ? e + 1 : e;
  }
  *w = 0;
  free(st);
  return out;
}
static char *strip_ext(const char *p) {
  const char *slash = strrchr(p, '/'), *dot = strrchr(p, '.');
  if (dot && (!slash || dot > slash + 1))
    return xstrndup(p, (size_t)(dot - p));
  return xstrdup(p);
}
static char *dirof(const char *p) {
  const char *slash = strrchr(p, '/');
  return slash ? xstrndup(p, (size_t)(slash - p)) : xstrdup("");
}
static char *join(const char *d, const char *f) {
  Buf b = {0};
  if (*d) {
    bputs(&b, d);
    bputc(&b, '/');
  }
  bputs(&b, f);
  return b.p;
}
static int stem_eq(const char *a, const char *b) {
  const char *x = strrchr(a, '/'), *y = strrchr(b, '/');
  char *sa = strip_ext(x ? x + 1 : a), *sb = strip_ext(y ? y + 1 : b);
  int eq = !strcmp(sa, sb);
  free(sa);
  free(sb);
  return eq;
}

/* ---------- lexer ---------- */

enum { T_ID = 1, T_NUM, T_STR, T_P, T_PP };
enum { F_NONE = 0, F_PUB, F_PRIV };
typedef struct {
  int kind, flag, ws;
  const char *s;
  size_t len, off;
  int line;
  const struct HSet *hs; /* preprocessor: macros this token may not expand again */
  const char *doc; /* doc comment immediately before this token, if any */
  size_t doclen;
} Tok;

static int tis(const Tok *t, const char *s) {
  size_t n = strlen(s);
  return t->kind == T_ID && t->len == n && !memcmp(t->s, s, n);
}
static int tp(const Tok *t, char c) {
  return t->kind == T_P && t->len == 1 && t->s[0] == c;
}
static int idstart(int c) { return isalpha(c) || c == '_' || c == '$'; }
static int idchar(int c) { return isalnum(c) || c == '_' || c == '$'; }

static int has(const char *s, size_t n, const char *pat) {
  size_t pl = strlen(pat), i;
  for (i = 0; i + pl <= n; i++)
    if (!memcmp(s + i, pat, pl))
      return 1;
  return 0;
}
static size_t skipq(const char *s, size_t n, size_t j) {
  char q = s[j++];
  while (j < n && s[j] != q && s[j] != '\n') {
    if (s[j] == '\\' && j + 1 < n)
      j++;
    j++;
  }
  return (j < n && s[j] == q) ? j + 1 : j;
}
static size_t skipblock(const char *s, size_t n, size_t j) { /* j after "/ *" */
  while (j + 1 < n && !(s[j] == '*' && s[j + 1] == '/'))
    j++;
  return (j + 1 < n) ? j + 2 : n;
}

/* doc comments start with two stars (or a bang), or with three slashes */
static int doc_comment_at(const char *s, size_t n, size_t i) {
  if (s[i + 1] == '*') {
    if (i + 2 >= n || (s[i + 2] != '*' && s[i + 2] != '!'))
      return 0;
    return !(s[i + 2] == '*' && i + 3 < n && s[i + 3] == '/');
  }
  if (i + 2 >= n || s[i + 2] != '/')
    return 0;
  return !(i + 3 < n && s[i + 3] == '/');
}

static Tok *lex(const char *s, size_t n, size_t *cnt) {
  Tok *v = NULL;
  size_t nv = 0, cv = 0, i = 0, j;
  int ws = 0, bol = 1, flag = F_NONE;
  size_t lpos = 0;
  int line = 1, has_doc = 0;
  const char *dstart = NULL, *dend = NULL;
  while (i < n) {
    unsigned char c = (unsigned char)s[i];
    Tok t;
    if (c == '\n') {
      bol = 1;
      ws = 1;
      i++;
      continue;
    }
    if (isspace(c)) {
      ws = 1;
      i++;
      continue;
    }
    if (c == '\\' && i + 1 < n && s[i + 1] == '\n') {
      i += 2;
      ws = 1;
      continue;
    }
    if (c == '/' && i + 1 < n && (s[i + 1] == '*' || s[i + 1] == '/')) {
      if (s[i + 1] == '*')
        j = skipblock(s, n, i + 2);
      else {
        j = i + 2;
        while (j < n && s[j] != '\n')
          j++;
      }
      if (doc_comment_at(s, n, i)) {
        if (!has_doc)
          dstart = s + i;
        has_doc = 1;
        dend = s + j;
      }
      if (bol) {
        if (has(s + i, j - i, "-- private") || has(s + i, j - i, "cmod:private"))
          flag = F_PRIV;
        else if (has(s + i, j - i, "cmod:pub"))
          flag = F_PUB;
      }
      i = j;
      ws = 1;
      continue;
    }
    t.kind = T_P;
    if (c == '#' && bol) {
      t.kind = T_PP;
      j = i;
      while (j < n && s[j] != '\n') {
        if (s[j] == '\\' && j + 1 < n && s[j + 1] == '\n')
          j += 2;
        else if (s[j] == '/' && j + 1 < n && s[j + 1] == '*')
          j = skipblock(s, n, j + 2);
        else if (s[j] == '/' && j + 1 < n && s[j + 1] == '/') {
          while (j < n && s[j] != '\n')
            j++;
        } else if (s[j] == '"' || s[j] == '\'')
          j = skipq(s, n, j);
        else
          j++;
      }
    } else if (idstart(c)) {
      t.kind = T_ID;
      j = i + 1;
      while (j < n && idchar((unsigned char)s[j]))
        j++;
      if (j < n && (s[j] == '"' || s[j] == '\'')) {
        size_t L = j - i;
        if ((L == 1 && (c == 'L' || c == 'u' || c == 'U')) ||
            (L == 2 && c == 'u' && s[i + 1] == '8')) {
          t.kind = T_STR;
          j = skipq(s, n, j);
        }
      }
    } else if (isdigit(c) ||
               (c == '.' && i + 1 < n && isdigit((unsigned char)s[i + 1]))) {
      t.kind = T_NUM;
      j = i + 1;
      while (j < n) {
        if (idchar((unsigned char)s[j]) || s[j] == '.')
          j++;
        else if ((s[j] == '+' || s[j] == '-') && strchr("eEpP", s[j - 1]))
          j++;
        else
          break;
      }
    } else if (c == '"' || c == '\'') {
      t.kind = T_STR;
      j = skipq(s, n, i);
    } else {
      j = i + 1;
      if (i + 2 < n && !memcmp(s + i, "...", 3))
        j = i + 3;
      else if (j < n && ((s[j] == '=' && strchr("=!<>+-*/%&|^", c)) ||
                         (c == '-' && s[j] == '>') ||
                         (c == s[j] && strchr("&|<>+-#", c))))
        j++;
    }
    for (; lpos < i; lpos++)
      if (s[lpos] == '\n')
        line++;
    t.line = line;
    t.hs = NULL;
    t.doc = has_doc ? dstart : NULL;
    t.doclen = has_doc ? (size_t)(dend - dstart) : 0;
    has_doc = 0;
    t.s = s + i;
    t.len = j - i;
    t.off = i;
    t.ws = ws;
    t.flag = flag;
    PUSH(v, nv, cv, t);
    flag = F_NONE;
    ws = 0;
    bol = 0;
    i = j;
  }
  *cnt = nv;
  return v;
}

/* ---------- module model ---------- */

enum { I_INC = 1, I_BODY, I_MACRO };
typedef struct {
  int kind, priv, is_type, is_td, is_agg;
  char *text, *inc;
  char *tag;  /* "struct X" / "union X" / "enum X" when this item defines it */
  char *def1; /* tag name X, if any */
  char *def2; /* typedef name, if any */
  char *name; /* declared function or variable name, if any */
  const char *ofile; /* origin file and line, for the language server */
  int oline;
} Item;
typedef struct {
  char *name;
  int quoted;
} Inc;
typedef struct {
  char *name, *text;
  int complex; /* function-pointer or array typedef: cannot be expanded */
} Alias;
typedef struct {
  char *text; /* "#define instance" argument, as written */
  int line;
} Decl;
typedef struct {
  char *path, *rel, *noext, *src;
  size_t srclen;
  Item *it;
  size_t nit, cit;
  Inc *inc;
  size_t ninc, cinc;
  char **tag;
  size_t ntag, ctag;
  Tok *tok;
  size_t ntok;
  int own_hdr;
  char *modname; /* from "#define module X" */
  char **imp;
  size_t nimp, cimp; /* from "#define import (a, b)" */
  Alias *al;
  size_t nal, cal; /* scalar typedefs expanded in --typedefs=expand */
  char *fid; /* from "#define fileid <name>" */
  char **par; /* template parameters, from "#define module vec(T)" */
  size_t npar, cpar;
  Decl *inst; /* from "#define instance vec(int)" */
  size_t ninst, cinst;
  char **decl; /* names a template declares: renamed in each instance */
  size_t ndecl, cdecl;
  int is_inst; /* generated from a template */
  char *ispec; /* for an instance: "vec(int)", to spot a name used twice */
  char *tmpl; /* for an instance: the template it comes from */
} Mod;

static const char *g_mname = "module", *g_iname = "import", *g_hub = "mod.h";

enum { TD_EXPAND, TD_C11, TD_FORBID };
static int g_typedefs = TD_EXPAND;
static int g_lsp = 0; /* set by `automod lsp`: no deps.mk or sig files, errors don't exit */

enum { CPP_LOCAL, CPP_CC };
static int g_cpp = CPP_LOCAL;
static const char *g_cppflags = "";

#define MAXC 32
typedef struct {
  Buf c[MAXC];
  int n;
} CS; /* #if chain per nesting level */

static void cs_push(CS *cs, const char *l, size_t n) {
  if (cs->n >= MAXC)
    die("conditional nesting too deep", NULL);
  memset(&cs->c[cs->n], 0, sizeof(Buf));
  bput(&cs->c[cs->n], l, n);
  bputc(&cs->c[cs->n], '\n');
  cs->n++;
}
static void cs_add(CS *cs, const char *l, size_t n) {
  if (cs->n) {
    bput(&cs->c[cs->n - 1], l, n);
    bputc(&cs->c[cs->n - 1], '\n');
  }
}
static void cs_pop(CS *cs) {
  if (cs->n)
    free(cs->c[--cs->n].p);
}
static void put_c_string(Buf *b, const char *s) {
  bputc(b, '"');
  for (; *s; s++) {
    if (*s == '"' || *s == '\\')
      bputc(b, '\\');
    bputc(b, *s);
  }
  bputc(b, '"');
}

/* line > 0 emits "#line" so the header's errors and tools point at the source */
static void add_item(Mod *m, int kind, const CS *cs, const char *s, size_t n,
                     const Tok *at) {
  Buf o = {0};
  Item it;
  int k;
  for (k = 0; k < cs->n; k++)
    bput(&o, cs->c[k].p, cs->c[k].n);
  if (at && at->line > 0) {
    /* the doc block, when present, is written right before the declaration and
     * takes its own lines; start the #line count that many lines earlier */
    char nb[32];
    int dl = 0, ln;
    if (at->doc) {
      size_t q;
      for (q = 0; q < at->doclen; q++)
        if (at->doc[q] == '\n')
          dl++;
      dl++;
    }
    ln = at->line - dl;
    snprintf(nb, sizeof nb, "#line %d ", ln < 1 ? 1 : ln);
    bputs(&o, nb);
    put_c_string(&o, m->path);
    bputc(&o, '\n');
  }
  if (at && at->doc) {
    bput(&o, at->doc, at->doclen);
    bputc(&o, '\n');
  }
  bput(&o, s, n);
  if (!n || s[n - 1] != '\n')
    bputc(&o, '\n');
  for (k = 0; k < cs->n; k++)
    bputs(&o, "#endif\n");
  it.kind = kind;
  it.priv = 0;
  it.is_type = 0;
  it.is_td = 0;
  it.is_agg = 0;
  it.tag = NULL;
  it.def1 = NULL;
  it.def2 = NULL;
  it.name = NULL;
  it.ofile = m->path;
  it.oline = at ? at->line : 0;
  it.text = o.p;
  it.inc = NULL;
  PUSH(m->it, m->nit, m->cit, it);
}

/* ---------- parser helpers ---------- */

static int is_attr(const Tok *t) {
  return tis(t, "__attribute__") || tis(t, "__declspec") ||
         tis(t, "_Alignas") || tis(t, "alignas") || tis(t, "__asm__") ||
         tis(t, "asm") || tis(t, "__asm");
}
static int has_id(const Tok *t, size_t a, size_t b, const char *w) {
  for (; a < b; a++)
    if (tis(&t[a], w))
      return 1;
  return 0;
}
/* index of the first '(' that starts a declarator, or -1 */
static long first_paren(const Tok *t, size_t a, size_t b) {
  size_t i;
  for (i = a; i < b; i++) {
    if (t[i].kind == T_PP)
      continue;
    if (tp(&t[i], '='))
      return -1;
    if (is_attr(&t[i])) {
      size_t j = i + 1;
      int d = 0;
      for (; j < b; j++) {
        if (tp(&t[j], '('))
          d++;
        else if (tp(&t[j], ')') && --d == 0)
          break;
      }
      i = j;
      continue;
    }
    if (tp(&t[i], '('))
      return (long)i;
  }
  return -1;
}
static int wordy(const Tok *t) { return t->kind == T_ID || t->kind == T_NUM; }

static void emit_toks(Buf *o, const Tok *t, size_t a, size_t b,
                      int strip_init) {
  int first = 1, depth = 0, skip = 0;
  const Tok *prev = NULL;
  size_t i;
  for (i = a; i < b; i++) {
    const Tok *k = &t[i];
    if (k->kind == T_PP)
      continue;
    if (skip) {
      if (tp(k, '(') || tp(k, '[') || tp(k, '{'))
        depth++;
      else if (tp(k, ')') || tp(k, ']') || tp(k, '}'))
        depth--;
      if (!(depth <= 0 && tp(k, ',')))
        continue;
      skip = 0;
    } else if (strip_init && tp(k, '=')) {
      skip = 1;
      depth = 0;
      continue;
    }
    if (!first && (k->ws || (wordy(prev) && wordy(k))))
      bputc(o, ' ');
    bput(o, k->s, k->len);
    first = 0;
    prev = k;
  }
}

static void collect_tags(Mod *m, const Tok *t, size_t a, size_t b) {
  size_t i, k;
  for (i = a; i + 1 < b; i++) {
    Buf o = {0};
    int dup = 0;
    if (!(tis(&t[i], "struct") || tis(&t[i], "union")) || t[i + 1].kind != T_ID)
      continue;
    bput(&o, t[i].s, t[i].len);
    bputc(&o, ' ');
    bput(&o, t[i + 1].s, t[i + 1].len);
    bputs(&o, ";\n");
    for (k = 0; k < m->ntag; k++)
      if (!strcmp(m->tag[k], o.p))
        dup = 1;
    if (dup)
      free(o.p);
    else
      PUSH(m->tag, m->ntag, m->ctag, o.p);
  }
}

/* last identifier of a declarator, before any '[' or '=' */
static char *decl_name(const Tok *t, size_t a, size_t b) {
  size_t i;
  long last = -1;
  for (i = a; i < b; i++) {
    if (tp(&t[i], '[') || tp(&t[i], '='))
      break;
    if (t[i].kind == T_ID)
      last = (long)i;
  }
  return last < 0 ? NULL : xstrndup(t[last].s, t[last].len);
}

static void finish_func(Mod *m, const CS *cs, const Tok *t, size_t a, size_t b,
                        int taint) {
  long p;
  Buf o = {0};
  if (taint)
    return;
  if (has_id(t, a, b, "static") || has_id(t, a, b, "inline") ||
      has_id(t, a, b, "__inline") || has_id(t, a, b, "__inline__"))
    return;
  p = first_paren(t, a, b);
  if (p > (long)a && tis(&t[p - 1], "main"))
    return;
  emit_toks(&o, t, a, b, 0);
  bputc(&o, ';');
  if (t[a].flag != F_PRIV)
    collect_tags(m, t, a, b);
  add_item(m, I_BODY, cs, o.p, o.n, &t[a]);
  m->it[m->nit - 1].priv = t[a].flag == F_PRIV;
  if (p > (long)a && t[p - 1].kind == T_ID)
    m->it[m->nit - 1].name = xstrndup(t[p - 1].s, t[p - 1].len);
  free(o.p);
}

static void fail_at(const Mod *m, int line, const char *msg) {
  fprintf(stderr, "automod: %s:%d: %s\n", m->path, line, msg);
  if (g_fail_armed)
    longjmp(g_fail_jb, 1);
  exit(1);
}

static void check_typedef(const Mod *m, const Tok *t, size_t a, size_t semi,
                          int is_agg) {
  if (g_typedefs == TD_FORBID)
    fail_at(m, t[a].line, "typedef not allowed (--typedefs=forbid)");
  if (g_typedefs != TD_EXPAND)
    return;
  if (is_agg)
    fail_at(m, t[a].line,
            "typedef of a struct/union/enum body: write `struct X {...};` and use X, "
            "the typedef is generated (or use --typedefs=c11)");
  if (semi - a >= 3 && (tis(&t[a + 1], "struct") || tis(&t[a + 1], "union") ||
                        tis(&t[a + 1], "enum")) &&
      t[a + 2].kind == T_ID && t[semi - 1].kind == T_ID &&
      t[semi - 1].len == t[a + 2].len &&
      !memcmp(t[semi - 1].s, t[a + 2].s, t[a + 2].len))
    fail_at(m, t[a].line, "typedef repeats the generated typedef of this struct tag");
}

/* Records `typedef <type> NAME;` so NAME can be expanded in public signatures. */
static void record_alias(Mod *m, const Tok *t, size_t a, size_t semi) {
  Alias al;
  size_t k;
  if (semi - a < 3)
    return;
  if (t[semi - 1].kind == T_ID) {
    Buf tb = {0};
    emit_toks(&tb, t, a + 1, semi - 1, 0);
    al.name = xstrndup(t[semi - 1].s, t[semi - 1].len);
    al.text = tb.p ? tb.p : xstrdup("");
    al.complex = 0;
    PUSH(m->al, m->nal, m->cal, al);
    return;
  }
  for (k = a; k + 3 < semi; k++)
    if (tp(&t[k], '(') && tp(&t[k + 1], '*') && t[k + 2].kind == T_ID &&
        tp(&t[k + 3], ')')) {
      al.name = xstrndup(t[k + 2].s, t[k + 2].len);
      al.text = xstrndup("", 0);
      al.complex = 1;
      PUSH(m->al, m->nal, m->cal, al);
      return;
    }
}

static void finish_decl(Mod *m, const CS *cs, const Tok *t, size_t a,
                        size_t semi, int taint, int has_agg) {
  size_t b = semi;
  long p;
  Buf o = {0};
  if (b == a || taint)
    return;
  if (tis(&t[a], "typedef") || has_agg) {
    /* Public by default; `// -- private` keeps it out of the header. */
    int is_td = tis(&t[a], "typedef"), is_agg = 0;
    size_t k;
    char *tag = NULL, *tagname = NULL;
    Item *it;
    for (k = a; k < semi; k++) {
      if (tp(&t[k], '{'))
        is_agg = 1;
      if (!tag && k + 2 < semi &&
          (tis(&t[k], "struct") || tis(&t[k], "union") || tis(&t[k], "enum")) &&
          t[k + 1].kind == T_ID && tp(&t[k + 2], '{')) {
        Buf tb = {0};
        bput(&tb, t[k].s, t[k].len);
        bputc(&tb, ' ');
        bput(&tb, t[k + 1].s, t[k + 1].len);
        tag = tb.p;
        tagname = xstrndup(t[k + 1].s, t[k + 1].len);
      }
    }
    if (is_td)
      check_typedef(m, t, a, semi, is_agg);
    {
      Buf tb = {0};
      emit_toks(&tb, t, a, semi + 1, 0);
      add_item(m, I_BODY, cs, tb.p, tb.n, &t[a]);
    }
    it = &m->it[m->nit - 1];
    it->priv = t[a].flag == F_PRIV;
    it->is_type = 1;
    it->is_td = is_td;
    it->is_agg = is_agg;
    it->tag = tag;
    it->def1 = tagname;
    if (is_td && semi - a >= 3 && t[semi - 1].kind == T_ID) {
      char *nm = xstrndup(t[semi - 1].s, t[semi - 1].len);
      if (!it->def1 || strcmp(nm, it->def1))
        it->def2 = nm;
      else
        free(nm);
    }
    if (t[a].flag != F_PRIV)
      collect_tags(m, t, a, b);
    if (is_td && !is_agg && g_typedefs == TD_EXPAND)
      record_alias(m, t, a, semi);
    return;
  }
  if (has_id(t, a, b, "static") || has_id(t, a, b, "extern") ||
      has_id(t, a, b, "inline"))
    return;
  if (tis(&t[a], "_Static_assert") || tis(&t[a], "static_assert"))
    return;
  if (b - a == 2 &&
      (tis(&t[a], "struct") || tis(&t[a], "union") || tis(&t[a], "enum")))
    return;
  p = first_paren(t, a, b);
  if (p >= 0 && !((size_t)p + 1 < b && tp(&t[p + 1], '*')))
    return; /* prototype */
  bputs(&o, "extern ");
  emit_toks(&o, t, a, b, 1);
  bputc(&o, ';');
  if (t[a].flag != F_PRIV)
    collect_tags(m, t, a, b);
  add_item(m, I_BODY, cs, o.p, o.n, &t[a]);
  m->it[m->nit - 1].priv = t[a].flag == F_PRIV;
  m->it[m->nit - 1].name = decl_name(t, a, b);
  free(o.p);
}

static char *trimdup(const char *s, size_t n);

/* "#define instance vec(int), vec(char *)": one declaration per template call */
static void add_instances(Mod *m, int line, const char *s, size_t n) {
  const char *p = s, *e = s + n, *a = s;
  int depth = 0;
  for (; p <= e; p++) {
    if (p == e || (*p == ',' && depth == 0)) {
      Decl d;
      d.text = trimdup(a, (size_t)(p - a));
      if (!*d.text)
        fail_at(m, line, "empty entry in #define instance");
      d.line = line;
      PUSH(m->inst, m->ninst, m->cinst, d);
      a = p + 1;
    } else if (*p == '(')
      depth++;
    else if (*p == ')')
      depth--;
  }
}

/* the index of the ')' that closes the '(' at s[0], or n if it isn't closed */
static size_t group_end(const char *s, size_t n) {
  size_t i;
  int depth = 0;
  for (i = 0; i < n; i++) {
    if (s[i] == '(')
      depth++;
    else if (s[i] == ')' && --depth == 0)
      return i;
  }
  return n;
}

/* "#define module vec(T, U)": the parameter names, from r just past the '(' */
static void parse_params(Mod *m, const Tok *k, const char *r, const char *e) {
  while (r < e && *r != ')') {
    const char *s2;
    while (r < e && (isspace((unsigned char)*r) || *r == ','))
      r++;
    s2 = r;
    while (r < e && idchar((unsigned char)*r))
      r++;
    if (r > s2)
      PUSH(m->par, m->npar, m->cpar, xstrndup(s2, (size_t)(r - s2)));
    else if (r < e && *r != ')')
      fail_at(m, k->line, "bad template parameter list");
  }
  if (r >= e)
    fail_at(m, k->line, "missing ')' in template parameter list");
  if (!m->npar)
    fail_at(m, k->line, "a template needs at least one parameter");
}

static void pp_handle(Mod *m, CS *cs, const Tok *k) {
  const char *p = k->s + 1, *e = k->s + k->len, *w;
  size_t wl;
  while (p < e && (*p == ' ' || *p == '\t'))
    p++;
  w = p;
  while (p < e && isalpha((unsigned char)*p))
    p++;
  wl = (size_t)(p - w);
#define IS(x) (wl == sizeof(x) - 1 && !memcmp(w, x, wl))
  if (IS("if") || IS("ifdef") || IS("ifndef"))
    cs_push(cs, k->s, k->len);
  else if (IS("elif") || IS("else"))
    cs_add(cs, k->s, k->len);
  else if (IS("endif"))
    cs_pop(cs);
  else if (IS("include")) {
    char open, close;
    const char *q = p;
    while (q < e && (*q == ' ' || *q == '\t'))
      q++;
    open = q < e ? *q : 0;
    close = open == '"' ? '"' : open == '<' ? '>' : 0;
    if (close) {
      const char *r = q + 1;
      Inc inc;
      while (r < e && *r != close)
        r++;
      inc.name = xstrndup(q + 1, (size_t)(r - q - 1));
      inc.quoted = open == '"';
      {
        const char *sl = strrchr(inc.name, '/'); /* the hub header itself */
        if (inc.quoted && !strcmp(sl ? sl + 1 : inc.name, g_hub)) {
          free(inc.name);
          return;
        }
      }
      if (inc.quoted && strlen(inc.name) > 2 &&
          !strcmp(inc.name + strlen(inc.name) - 2, ".h") &&
          stem_eq(inc.name, m->path))
        m->own_hdr = 1;
      PUSH(m->inc, m->ninc, m->cinc, inc);
      add_item(m, I_INC, cs, k->s, k->len, NULL);
      if (inc.quoted)
        m->it[m->nit - 1].inc = inc.name;
    }
  } else if (IS("define")) {
    const char *q = p, *ne, *r;
    size_t nl;
    while (q < e && (*q == ' ' || *q == '\t'))
      q++;
    ne = q;
    while (ne < e && idchar((unsigned char)*ne))
      ne++;
    nl = (size_t)(ne - q);
    if (nl == strlen(g_mname) && !memcmp(q, g_mname, nl)) {
      const char *s2;
      r = ne;
      while (r < e && isspace((unsigned char)*r))
        r++;
      s2 = r;
      while (r < e && idchar((unsigned char)*r))
        r++;
      if (r > s2 && !m->modname) {
        m->modname = xstrndup(s2, (size_t)(r - s2));
        while (r < e && isspace((unsigned char)*r))
          r++;
        if (r < e && *r == '(')
          parse_params(m, k, r + 1, e);
      }
    } else if (nl == strlen(g_iname) && !memcmp(q, g_iname, nl)) {
      r = ne;
      while (r < e && *r != '(')
        r++;
      if (r < e)
        r++;
      while (r < e && *r != ')') {
        const char *s2;
        while (r < e && (isspace((unsigned char)*r) || *r == ','))
          r++;
        s2 = r;
        while (r < e && idchar((unsigned char)*r))
          r++;
        if (r > s2) {
          char *nm = xstrndup(s2, (size_t)(r - s2));
          PUSH(m->imp, m->nimp, m->cimp, nm);
        } else if (r < e && *r != ')') {
          if (*r == '(')
            fail_at(m, k->line, "import takes module names: import the template by name "
                              "(vec), and declare its instances with #define instance");
          r++;
        }
      }
    } else if (nl == 8 && !memcmp(q, "instance", 8)) {
      const char *s2 = ne, *c2;
      size_t sl;
      if (m->ninst)
        fail_at(m, k->line, "one '#define instance' per file: separate instances with commas");
      while (s2 < e && isspace((unsigned char)*s2))
        s2++;
      c2 = s2;
      while (c2 < e && !(c2 + 1 < e && c2[0] == '/' && (c2[1] == '/' || c2[1] == '*')))
        c2++;
      sl = (size_t)(c2 - s2);
      while (sl && isspace((unsigned char)s2[sl - 1]))
        sl--;
      if (!sl)
        fail_at(m, k->line, "#define instance needs a template, e.g. vec(int)");
      if (sl > 1 && s2[0] == '(' && group_end(s2, sl) == sl - 1) {
        s2++;
        sl -= 2;
      }
      add_instances(m, k->line, s2, sl);
    } else if (nl == 6 && !memcmp(q, "fileid", 6)) {
      const char *s2;
      r = ne;
      while (r < e && isspace((unsigned char)*r))
        r++;
      s2 = r;
      while (r < e && idchar((unsigned char)*r))
        r++;
      if (r > s2 && !m->fid)
        m->fid = xstrndup(s2, (size_t)(r - s2));
    } else if (k->flag != F_PRIV) {
      /* public macros are part of the module's interface */
      add_item(m, I_MACRO, cs, k->s, k->len, k);
      m->it[m->nit - 1].def1 = xstrndup(q, nl);
    }
  } else if (IS("undef")) {
    /* an #undef in the file means the macro is not exported */
    const char *q = p, *ne;
    size_t j, ul;
    while (q < e && (*q == ' ' || *q == '\t'))
      q++;
    ne = q;
    while (ne < e && idchar((unsigned char)*ne))
      ne++;
    ul = (size_t)(ne - q);
    for (j = 0; j < m->nit; j++)
      if (m->it[j].kind == I_MACRO && m->it[j].def1 &&
          strlen(m->it[j].def1) == ul && !memcmp(m->it[j].def1, q, ul))
        m->it[j].priv = 1;
  }
#undef IS
}

static void parse(Mod *m) {
  enum { B_NONE, B_FUNC, B_INIT, B_AGG };
  const Tok *t = m->tok;
  size_t n = m->ntok, i, start = (size_t)-1, bopen = 0;
  int par = 0, brk = 0, brc = 0, bkind = B_NONE, taint = 0, has_agg = 0,
      seen_eq = 0;
  CS cs;
  cs.n = 0;
  for (i = 0; i < n; i++) {
    const Tok *k = &t[i];
    if (k->kind == T_PP)
      continue;
    if (brc == 0 && start == (size_t)-1) {
      start = i;
      taint = 0;
      has_agg = 0;
      seen_eq = 0;
      par = brk = 0;
    }
    if (k->kind != T_P || k->len != 1)
      continue;
    switch (k->s[0]) {
    case '(':
      par++;
      break;
    case ')':
      if (par > 0)
        par--;
      break;
    case '[':
      brk++;
      break;
    case ']':
      if (brk > 0)
        brk--;
      break;
    case '=':
      if (brc == 0)
        seen_eq = 1;
      break;
    case '{':
      if (brc == 0) {
        size_t j = i;
        const Tok *pv = NULL;
        while (j > start && t[j - 1].kind == T_PP)
          j--;
        if (j > start)
          pv = &t[j - 1];
        bkind = (seen_eq || (pv && tp(pv, '='))) ? B_INIT
                : (pv && tp(pv, ')'))            ? B_FUNC
                                                 : B_AGG;
        if (bkind == B_AGG)
          has_agg = 1;
        bopen = i;
      }
      brc++;
      break;
    case '}':
      if (brc > 0 && --brc == 0 && bkind == B_FUNC) {
        finish_func(m, &cs, t, start, bopen, taint);
        start = (size_t)-1;
        bkind = B_NONE;
      }
      break;
    case ';':
      if (brc == 0 && par == 0 && brk == 0) {
        finish_decl(m, &cs, t, start, i, taint, has_agg);
        start = (size_t)-1;
      }
      break;
    default:
      break;
    }
  }
  while (cs.n)
    cs_pop(&cs);
}

/* ---------- preprocessing ---------- */

static void bfmt(Buf *b, const char *fmt, ...);

typedef struct Macro Macro;
typedef struct HSet HSet;
struct HSet {
  const Macro *m;
  const HSet *next;
};
struct Macro {
  char *name;
  size_t nlen;
  int is_func, variadic;
  size_t nparams;
  char **params;
  Tok *body;
  size_t nbody;
  Macro *next;
};
#define MTAB 1024
typedef struct {
  Macro *tab[MTAB];
} Pp;
typedef struct {
  Tok *v;
  size_t n, c;
} TV;
#define TVPUSH(tv, x) PUSH((tv)->v, (tv)->n, (tv)->c, (x))
typedef struct {
  int parent, on, taken;
} Cond;
typedef struct {
  const Tok *in;
  size_t i, n;
  TV pb; /* pushed-back tokens, popped from the end */
} Src;

static int isp(const Tok *t, const char *p) {
  size_t n = strlen(p);
  return t->kind == T_P && t->len == n && !memcmp(t->s, p, n);
}
static int wis(const char *w, size_t wl, const char *s) {
  return wl == strlen(s) && !memcmp(w, s, wl);
}
static int name_is(const Tok *t, const char *s) {
  return t->len == strlen(s) && !memcmp(t->s, s, t->len);
}

static unsigned mhash(const char *s, size_t n) {
  unsigned h = 2166136261u;
  size_t i;
  for (i = 0; i < n; i++) {
    h ^= (unsigned char)s[i];
    h *= 16777619u;
  }
  return h % MTAB;
}
static Macro *mfind(const Pp *pp, const char *s, size_t n) {
  Macro *m;
  for (m = pp->tab[mhash(s, n)]; m; m = m->next)
    if (m->nlen == n && !memcmp(m->name, s, n))
      return m;
  return NULL;
}
static void mundef(Pp *pp, const char *s, size_t n) {
  Macro **pm = &pp->tab[mhash(s, n)];
  while (*pm) {
    if ((*pm)->nlen == n && !memcmp((*pm)->name, s, n)) {
      *pm = (*pm)->next;
      return;
    }
    pm = &(*pm)->next;
  }
}
static void mdef(Pp *pp, Macro *m) {
  unsigned h;
  mundef(pp, m->name, m->nlen);
  h = mhash(m->name, m->nlen);
  m->next = pp->tab[h];
  pp->tab[h] = m;
}

static int hs_has(const HSet *h, const Macro *m) {
  for (; h; h = h->next)
    if (h->m == m)
      return 1;
  return 0;
}
static const HSet *hs_add(const HSet *h, const Macro *m) {
  HSet *n = xrealloc(NULL, sizeof *n);
  n->m = m;
  n->next = h;
  return n;
}
static const HSet *hs_inter(const HSet *a, const HSet *b) {
  const HSet *r = NULL;
  for (; a; a = a->next)
    if (hs_has(b, a->m))
      r = hs_add(r, a->m);
  return r;
}
static const HSet *hs_union(const HSet *a, const HSet *b) {
  const HSet *r = b;
  for (; a; a = a->next)
    if (!hs_has(r, a->m))
      r = hs_add(r, a->m);
  return r;
}

static long param_index(const Macro *m, const Tok *t) {
  size_t i;
  if (t->kind != T_ID)
    return -1;
  if (m->variadic && name_is(t, "__VA_ARGS__"))
    return (long)m->nparams;
  for (i = 0; i < m->nparams; i++)
    if (strlen(m->params[i]) == t->len && !memcmp(m->params[i], t->s, t->len))
      return (long)i;
  return -1;
}

static void src_unget(Src *s, const Tok *t) { TVPUSH(&s->pb, *t); }
static int src_next(Src *s, Tok *t) {
  if (s->pb.n) {
    *t = s->pb.v[--s->pb.n];
    return 1;
  }
  if (s->i < s->n) {
    *t = s->in[s->i++];
    return 1;
  }
  return 0;
}
static void push_rep(Src *s, const TV *rep) {
  size_t k;
  for (k = rep->n; k-- > 0;)
    TVPUSH(&s->pb, rep->v[k]);
}

static Tok make_str(const char *text, size_t n, const Tok *at) {
  Tok t;
  char *buf = xrealloc(NULL, n + 1);
  memcpy(buf, text, n);
  buf[n] = '\0';
  t.kind = T_STR;
  t.flag = F_NONE;
  t.ws = 1;
  t.doc = NULL;
  t.doclen = 0;
  t.s = buf;
  t.len = n;
  t.off = at->off;
  t.line = at->line;
  t.hs = NULL;
  return t;
}
static Tok stringify(const TV *arg, const Tok *at) {
  Buf b = {0};
  size_t i, k;
  bputc(&b, '"');
  for (i = 0; i < arg->n; i++) {
    const Tok *t = &arg->v[i];
    if (i && t->ws)
      bputc(&b, ' ');
    for (k = 0; k < t->len; k++) {
      if (t->kind == T_STR && (t->s[k] == '"' || t->s[k] == '\\'))
        bputc(&b, '\\');
      bputc(&b, t->s[k]);
    }
  }
  bputc(&b, '"');
  return make_str(b.p ? b.p : "", b.n, at);
}

static void paste_into(TV *out, Tok rhs) {
  Tok last = out->v[out->n - 1];
  Buf b = {0};
  size_t cnt = 0, k;
  Tok *lx;
  out->n--;
  bput(&b, last.s, last.len);
  bput(&b, rhs.s, rhs.len);
  lx = lex(b.p, b.n, &cnt);
  for (k = 0; k < cnt; k++) {
    lx[k].off = last.off;
    lx[k].line = last.line;
    lx[k].flag = last.flag;
    lx[k].hs = hs_union(last.hs, rhs.hs);
    TVPUSH(out, lx[k]);
  }
}
static void emit_one(TV *out, Tok t, int paste, const HSet *hs) {
  t.hs = hs_union(t.hs, hs);
  if (paste && out->n)
    paste_into(out, t);
  else
    TVPUSH(out, t);
}

static void expand_all(Pp *pp, const Tok *in, size_t n, TV *out);

static void subst(Pp *pp, const Macro *m, TV *args, const Tok *at,
                  const HSet *hs, TV *out) {
  size_t ntot = m->nparams + (m->variadic ? 1 : 0), j;
  TV *ex = NULL;
  char *have = NULL;
  int paste = 0;
  if (m->is_func && ntot) {
    ex = calloc(ntot, sizeof *ex);
    have = calloc(ntot, 1);
    if (!ex || !have)
      die("out of memory", NULL);
  }
  for (j = 0; j < m->nbody; j++) {
    const Tok *b = &m->body[j];
    long p;
    if (m->is_func && isp(b, "#") && j + 1 < m->nbody &&
        (p = param_index(m, &m->body[j + 1])) >= 0) {
      emit_one(out, stringify(&args[p], at), paste, hs);
      paste = 0;
      j++;
      continue;
    }
    if (isp(b, "##")) {
      paste = 1;
      continue;
    }
    p = m->is_func ? param_index(m, b) : -1;
    if (p >= 0) {
      int raw = (j > 0 && isp(&m->body[j - 1], "##")) ||
                (j + 1 < m->nbody && isp(&m->body[j + 1], "##"));
      TV *src = &args[p];
      size_t k;
      if (!raw) {
        if (!have[p]) {
          expand_all(pp, args[p].v, args[p].n, &ex[p]);
          have[p] = 1;
        }
        src = &ex[p];
      }
      for (k = 0; k < src->n; k++)
        emit_one(out, src->v[k], paste && k == 0, hs);
      paste = 0;
      continue;
    }
    {
      Tok c = *b;
      c.off = at->off;
      c.line = at->line;
      c.flag = F_NONE;
      c.doc = NULL;
      c.doclen = 0;
      emit_one(out, c, paste, hs);
      paste = 0;
    }
  }
  free(ex);
  free(have);
}

/* Prosser-style expansion: each token carries the set of macros it came from. */
static void expand_all(Pp *pp, const Tok *in, size_t n, TV *out) {
  Src s;
  Tok t;
  memset(&s, 0, sizeof s);
  s.in = in;
  s.n = n;
  while (src_next(&s, &t)) {
    Macro *m;
    if (t.kind == T_ID && (m = mfind(pp, t.s, t.len)) != NULL &&
        !hs_has(t.hs, m)) {
      TV rep = {0};
      if (!m->is_func) {
        subst(pp, m, NULL, &t, hs_add(t.hs, m), &rep);
      } else {
        Tok nx, rp;
        size_t ntot = m->nparams + (m->variadic ? 1 : 0), idx = 0;
        TV *args;
        int depth = 0, closed = 0;
        if (!src_next(&s, &nx)) {
          TVPUSH(out, t);
          continue;
        }
        if (!isp(&nx, "(")) {
          src_unget(&s, &nx);
          TVPUSH(out, t);
          continue;
        }
        args = calloc(ntot ? ntot : 1, sizeof *args);
        if (!args)
          die("out of memory", NULL);
        while (src_next(&s, &nx)) {
          if (depth == 0 && isp(&nx, ")")) {
            rp = nx;
            closed = 1;
            break;
          }
          if (isp(&nx, "("))
            depth++;
          else if (isp(&nx, ")"))
            depth--;
          if (depth == 0 && isp(&nx, ",") && idx + 1 < ntot) {
            idx++;
            continue;
          }
          TVPUSH(&args[idx], nx);
        }
        if (!closed) {
          TVPUSH(out, t);
          continue;
        }
        subst(pp, m, args, &t, hs_add(hs_inter(t.hs, rp.hs), m), &rep);
        free(args);
      }
      if (rep.n) {
        rep.v[0].flag = t.flag;
        rep.v[0].ws = t.ws;
        rep.v[0].doc = t.doc;
        rep.v[0].doclen = t.doclen;
      }
      push_rep(&s, &rep);
      continue;
    }
    TVPUSH(out, t);
  }
}

typedef struct {
  const Tok *t;
  size_t n, i;
} Ev;
static long long ev_expr(Ev *e);

static int ev_binop(const Tok *t) {
  static const struct {
    const char *s;
    int p;
  } ops[] = {{"||", 1}, {"&&", 2}, {"|", 3},  {"^", 4},  {"&", 5},  {"==", 6},
             {"!=", 6}, {"<", 7},  {">", 7},  {"<=", 7}, {">=", 7}, {"<<", 8},
             {">>", 8}, {"+", 9},  {"-", 9},  {"*", 10}, {"/", 10}, {"%", 10}};
  size_t k;
  if (t->kind != T_P)
    return 0;
  for (k = 0; k < sizeof ops / sizeof ops[0]; k++)
    if (strlen(ops[k].s) == t->len && !memcmp(ops[k].s, t->s, t->len))
      return ops[k].p;
  return 0;
}
static long long ev_apply(const Tok *op, long long a, long long b) {
#define OPIS(x) (op->len == sizeof(x) - 1 && !memcmp(op->s, x, sizeof(x) - 1))
  if (OPIS("||")) return a || b;
  if (OPIS("&&")) return a && b;
  if (OPIS("|")) return a | b;
  if (OPIS("^")) return a ^ b;
  if (OPIS("&")) return a & b;
  if (OPIS("==")) return a == b;
  if (OPIS("!=")) return a != b;
  if (OPIS("<")) return a < b;
  if (OPIS(">")) return a > b;
  if (OPIS("<=")) return a <= b;
  if (OPIS(">=")) return a >= b;
  if (OPIS("<<")) return a << b;
  if (OPIS(">>")) return a >> b;
  if (OPIS("+")) return a + b;
  if (OPIS("-")) return a - b;
  if (OPIS("*")) return a * b;
  if (OPIS("/")) return b ? a / b : 0;
  if (OPIS("%")) return b ? a % b : 0;
#undef OPIS
  return 0;
}
static long long ev_unary(Ev *e) {
  const Tok *t;
  if (e->i >= e->n)
    return 0;
  t = &e->t[e->i++];
  if (isp(t, "+")) return ev_unary(e);
  if (isp(t, "-")) return -ev_unary(e);
  if (isp(t, "!")) return !ev_unary(e);
  if (isp(t, "~")) return ~ev_unary(e);
  if (isp(t, "(")) {
    long long v = ev_expr(e);
    if (e->i < e->n && isp(&e->t[e->i], ")"))
      e->i++;
    return v;
  }
  if (t->kind == T_NUM) {
    char buf[64];
    size_t L = t->len < 63 ? t->len : 63;
    memcpy(buf, t->s, L);
    buf[L] = '\0';
    return strtoll(buf, NULL, 0);
  }
  return 0; /* identifiers that survived expansion are 0 */
}
static long long ev_bin(Ev *e, int minp) {
  long long lhs = ev_unary(e);
  for (;;) {
    const Tok *op;
    int p;
    long long rhs;
    if (e->i >= e->n)
      break;
    op = &e->t[e->i];
    p = ev_binop(op);
    if (!p || p < minp)
      break;
    e->i++;
    rhs = ev_bin(e, p + 1);
    lhs = ev_apply(op, lhs, rhs);
  }
  return lhs;
}
static long long ev_expr(Ev *e) {
  long long c = ev_bin(e, 1), a, b;
  if (e->i < e->n && isp(&e->t[e->i], "?")) {
    e->i++;
    a = ev_expr(e);
    if (e->i < e->n && isp(&e->t[e->i], ":"))
      e->i++;
    b = ev_expr(e);
    return c ? a : b;
  }
  return c;
}

static Tok numtok(const char *v, const Tok *at) {
  Tok t;
  t.kind = T_NUM;
  t.flag = F_NONE;
  t.ws = 1;
  t.doc = NULL;
  t.doclen = 0;
  t.s = v;
  t.len = strlen(v);
  t.off = at->off;
  t.line = at->line;
  t.hs = NULL;
  return t;
}
static int eval_cond(Pp *pp, const Tok *dt, size_t dn) {
  TV in = {0}, ex = {0};
  Ev e;
  size_t i;
  for (i = 0; i < dn; i++) {
    if (dt[i].kind == T_ID && name_is(&dt[i], "defined")) {
      size_t j = i + 1;
      int paren = 0, val;
      if (j < dn && isp(&dt[j], "(")) {
        paren = 1;
        j++;
      }
      val = j < dn && dt[j].kind == T_ID && mfind(pp, dt[j].s, dt[j].len) != NULL;
      if (paren)
        j++;
      i = j;
      TVPUSH(&in, numtok(val ? "1" : "0", &dt[i < dn ? i : dn - 1]));
      continue;
    }
    TVPUSH(&in, dt[i]);
  }
  expand_all(pp, in.v, in.n, &ex);
  e.t = ex.v;
  e.n = ex.n;
  e.i = 0;
  return ev_expr(&e) != 0;
}

static void define_macro(Pp *pp, const Tok *dt, size_t dn) {
  Macro *m;
  size_t bi = 1, i;
  if (dn == 0 || dt[0].kind != T_ID)
    return;
  if (name_is(&dt[0], g_mname) || name_is(&dt[0], g_iname) || name_is(&dt[0], "fileid"))
    return;
  m = calloc(1, sizeof *m);
  if (!m)
    die("out of memory", NULL);
  m->name = xstrndup(dt[0].s, dt[0].len);
  m->nlen = dt[0].len;
  if (dn > 1 && isp(&dt[1], "(") && !dt[1].ws) {
    char **params = NULL;
    size_t np = 0, cp = 0;
    m->is_func = 1;
    bi = 2;
    while (bi < dn && !isp(&dt[bi], ")")) {
      if (isp(&dt[bi], "..."))
        m->variadic = 1;
      else if (dt[bi].kind == T_ID)
        PUSH(params, np, cp, xstrndup(dt[bi].s, dt[bi].len));
      bi++;
    }
    bi++;
    m->params = params;
    m->nparams = np;
  }
  m->nbody = bi < dn ? dn - bi : 0;
  m->body = xrealloc(NULL, (m->nbody ? m->nbody : 1) * sizeof *m->body);
  for (i = 0; i < m->nbody; i++)
    m->body[i] = dt[bi + i];
  mdef(pp, m);
}
static void define_text(Pp *pp, const char *name, const char *val) {
  Macro *m = calloc(1, sizeof *m);
  size_t cnt = 0;
  m->name = xstrndup(name, strlen(name));
  m->nlen = strlen(name);
  m->body = lex(val, strlen(val), &cnt);
  m->nbody = cnt;
  mdef(pp, m);
}

static void pp_stream(Pp *pp, const Tok *raw, size_t n, const char *dir,
                      int depth, int emit, TV *out);

static void pp_include(Pp *pp, const Tok *dt, size_t dn, const char *dir,
                       int depth) {
  char *name, *path, *slash;
  char *src;
  size_t len = 0, cnt = 0;
  Tok *toks;
  TV junk = {0};
  if (dn == 0 || dt[0].kind != T_STR || dt[0].s[0] != '"' || dt[0].len < 2 || depth > 16)
    return;
  name = xstrndup(dt[0].s + 1, dt[0].len - 2);
  slash = strrchr(name, '/');
  if (!strcmp(slash ? slash + 1 : name, g_hub))
    return;
  path = join(dir, name);
  src = slurp(path, &len);
  if (!src)
    return;
  toks = lex(src, len, &cnt);
  pp_stream(pp, toks, cnt, dirof(path), depth + 1, 0, &junk);
}

static void pp_stream(Pp *pp, const Tok *raw, size_t n, const char *dir,
                      int depth, int emit, TV *out) {
  Cond *cs = NULL;
  size_t ncs = 0, ccs = 0, i;
  TV chunk = {0};
  for (i = 0; i < n; i++) {
    const Tok *t = &raw[i];
    int on = ncs ? cs[ncs - 1].on : 1;
    if (t->kind != T_PP) {
      if (on && emit)
        TVPUSH(&chunk, *t);
      continue;
    }
    if (emit && chunk.n) {
      expand_all(pp, chunk.v, chunk.n, out);
      chunk.n = 0;
    }
    {
      const char *p = t->s + 1, *e = t->s + t->len, *w;
      size_t wl, dn = 0;
      Tok *dt;
      while (p < e && (*p == ' ' || *p == '\t'))
        p++;
      w = p;
      while (p < e && isalpha((unsigned char)*p))
        p++;
      wl = (size_t)(p - w);
      dt = lex(p, (size_t)(e - p), &dn);
      if (wis(w, wl, "if") || wis(w, wl, "ifdef") || wis(w, wl, "ifndef")) {
        Cond c;
        int v = 0;
        c.parent = on;
        if (wis(w, wl, "if")) {
          v = on ? eval_cond(pp, dt, dn) : 0;
        } else {
          v = dn && dt[0].kind == T_ID && mfind(pp, dt[0].s, dt[0].len) != NULL;
          if (wis(w, wl, "ifndef"))
            v = !v;
        }
        c.on = on && v;
        c.taken = on ? v : 1;
        PUSH(cs, ncs, ccs, c);
      } else if (wis(w, wl, "elif")) {
        if (ncs) {
          Cond *c = &cs[ncs - 1];
          if (!c->parent || c->taken) {
            c->on = 0;
          } else {
            int v = eval_cond(pp, dt, dn);
            c->on = v;
            c->taken = v;
          }
        }
      } else if (wis(w, wl, "else")) {
        if (ncs) {
          Cond *c = &cs[ncs - 1];
          c->on = c->parent && !c->taken;
          c->taken = 1;
        }
      } else if (wis(w, wl, "endif")) {
        if (ncs)
          ncs--;
      } else if (on && wis(w, wl, "define")) {
        define_macro(pp, dt, dn);
      } else if (on && wis(w, wl, "undef")) {
        if (dn && dt[0].kind == T_ID)
          mundef(pp, dt[0].s, dt[0].len);
      } else if (on && wis(w, wl, "include")) {
        pp_include(pp, dt, dn, dir, depth);
      }
    }
  }
  if (emit && chunk.n)
    expand_all(pp, chunk.v, chunk.n, out);
  free(cs);
}

/* Built-in preprocessor (default): macros, conditionals, and includes of project
 * headers for their macros only. Declarations come from the module's own file. */
static void preprocess_local(Mod *m) {
  Pp *pp = calloc(1, sizeof *pp);
  TV out = {0};
  if (!pp)
    die("out of memory", NULL);
  define_text(pp, "__STDC__", "1");
  define_text(pp, "__STDC_VERSION__", "199901L");
  pp_stream(pp, m->tok, m->ntok, dirof(m->path), 0, 1, &out);
  m->tok = out.v;
  m->ntok = out.n;
}

/* Opt-in: the system preprocessor, run once for all module files. Its line
 * markers say which file each token came from. */
static void preprocess_cc(Mod *ms, size_t n, const char *hubdir) {
  Buf cmd = {0}, ob = {0};
  char buf[4096];
  size_t k, nr, p;
  FILE *f;
  TV *tvs;
  size_t *plen;
  char **priv;
  const char ***dptr;
  size_t **dlen;
  int curm = -1, curline = 0;

  {
    const char *cc = getenv("AUTOMOD_CC");
    const char *q = AUTOMOD_QUOTE;
    bfmt(&cmd, "%s -E -x c -DAUTOMOD_SCAN -I%s%s%s %s", cc ? cc : "cc", q, hubdir, q,
         g_cppflags);
    for (k = 0; k < n; k++)
      bfmt(&cmd, " %s%s%s", q, ms[k].path, q);
  }
  f = AUTOMOD_POPEN(cmd.p, "r");
  if (!f)
    die("cannot run the system preprocessor", NULL);
  while ((nr = fread(buf, 1, sizeof buf, f)) > 0)
    bput(&ob, buf, nr);
  if (AUTOMOD_PCLOSE(f) != 0)
    die("system preprocessor failed", cmd.p);

  tvs = calloc(n ? n : 1, sizeof *tvs);
  plen = calloc(n ? n : 1, sizeof *plen);
  priv = calloc(n ? n : 1, sizeof *priv);
  dptr = calloc(n ? n : 1, sizeof *dptr);
  dlen = calloc(n ? n : 1, sizeof *dlen);
  if (!tvs || !plen || !priv || !dptr || !dlen)
    die("out of memory", NULL);
  for (k = 0; k < n; k++) {
    size_t i, maxl = 0;
    for (i = 0; i < ms[k].ntok; i++)
      if ((size_t)ms[k].tok[i].line > maxl)
        maxl = (size_t)ms[k].tok[i].line;
    plen[k] = maxl + 2;
    priv[k] = calloc(plen[k], 1);
    dptr[k] = calloc(plen[k], sizeof **dptr);
    dlen[k] = calloc(plen[k], sizeof **dlen);
    for (i = 0; i < ms[k].ntok; i++) {
      if (ms[k].tok[i].flag == F_PRIV)
        priv[k][ms[k].tok[i].line] = 1;
      if (ms[k].tok[i].doc) {
        dptr[k][ms[k].tok[i].line] = ms[k].tok[i].doc;
        dlen[k][ms[k].tok[i].line] = ms[k].tok[i].doclen;
      }
    }
  }

  for (p = 0; p < ob.n;) {
    size_t e = p;
    while (e < ob.n && ob.p[e] != '\n')
      e++;
    if (ob.p[p] == '#') {
      const char *q = ob.p + p + 1, *end = ob.p + e;
      while (q < end && *q == ' ')
        q++;
      if (q < end && isdigit((unsigned char)*q)) {
        const char *qq = strchr(q, '"'), *close;
        curline = atoi(q);
        curm = -1;
        if (qq && (close = strchr(qq + 1, '"')) != NULL) {
          char *name = xstrndup(qq + 1, (size_t)(close - qq - 1));
          for (k = 0; k < n; k++)
            if (!strcmp(ms[k].path, name))
              curm = (int)k;
        }
      }
    } else if (curm >= 0) {
      size_t cnt = 0, i;
      Tok *lx = e > p ? lex(ob.p + p, e - p, &cnt) : NULL;
      for (i = 0; i < cnt; i++) {
        Tok t = lx[i];
        t.line = curline;
        if (i == 0 && (size_t)curline < plen[curm] && priv[curm][curline])
          t.flag = F_PRIV;
        if (i == 0 && (size_t)curline < plen[curm] && dptr[curm][curline]) {
          t.doc = dptr[curm][curline];
          t.doclen = dlen[curm][curline];
        }
        TVPUSH(&tvs[curm], t);
      }
      curline++;
    }
    p = e + 1;
  }
  for (k = 0; k < n; k++) {
    ms[k].tok = tvs[k].v;
    ms[k].ntok = tvs[k].n;
  }
}

/* ---------- loading, resolution ---------- */

static void scan_directives(Mod *m) {
  CS cs;
  size_t i;
  cs.n = 0;
  for (i = 0; i < m->ntok; i++)
    if (m->tok[i].kind == T_PP)
      pp_handle(m, &cs, &m->tok[i]);
  while (cs.n)
    cs_pop(&cs);
}

/* src is owned by the module from here on. lineoff lines at the top of src are
 * not the file's own (an instance's #line directive), so they aren't counted. */
static Mod load_text_off(const char *file, char *src, size_t n, const char *root,
                         int lineoff) {
  Mod m;
  size_t rl = strlen(root), i;
  memset(&m, 0, sizeof m);
  m.path = normpath(file);
  m.src = src;
  m.srclen = n;
  m.noext = strip_ext(m.path);
  m.rel = xstrdup((rl && !strncmp(m.noext, root, rl) && m.noext[rl] == '/')
                      ? m.noext + rl + 1
                      : m.noext);
  m.tok = lex(src, n, &m.ntok);
  for (i = 0; i < m.ntok; i++)
    m.tok[i].line -= lineoff;
  scan_directives(&m);
  return m;
}

static Mod load_text(const char *file, char *src, size_t n, const char *root) {
  return load_text_off(file, src, n, root, 0);
}

static Mod load(const char *file, const char *root) {
  size_t n = 0;
  char *src = slurp(file, &n);
  if (!src)
    die("cannot read", file);
  return load_text(file, src, n, root);
}

static int find_mod(const Mod *ms, size_t n, const Mod *from, const char *inc) {
  size_t L = strlen(inc), j, k;
  char *stem, *d1, *d2, *c[3];
  int found = -1;
  if (L < 3 || strcmp(inc + L - 2, ".h"))
    return -1;
  stem = xstrndup(inc, L - 2);
  d1 = dirof(from->rel);
  d2 = dirof(from->noext);
  c[0] = normpath(stem);
  {
    char *x = join(d1, stem);
    c[1] = normpath(x);
    free(x);
  }
  {
    char *x = join(d2, stem);
    c[2] = normpath(x);
    free(x);
  }
  for (j = 0; j < n && found < 0; j++)
    for (k = 0; k < 3; k++)
      if (!strcmp(c[k], ms[j].rel) || !strcmp(c[k], ms[j].noext)) {
        found = (int)j;
        break;
      }
  for (k = 0; k < 3; k++)
    free(c[k]);
  free(stem);
  free(d1);
  free(d2);
  return found;
}

/* ---------- parametric modules ----------
 * "#define module vec(T)" makes a template. "#define instance vec(int)" asks for
 * an instance: the template's text with each parameter replaced by its argument,
 * and each name the template declares renamed (vec -> vec_int, vec_push ->
 * vec_int_push). The instance's text is written next to the header, so the build
 * compiles it like any other module. */

typedef struct {
  char *tmpl, *name; /* name is from "as NAME", or NULL */
  char **arg;
  size_t narg, carg;
} Spec;

typedef struct {
  const Mod *tmpl;
  const char *inst;
  char **arg;
} Inst;

static long name_index(char **v, size_t n, const char *s, size_t len) {
  size_t i;
  for (i = 0; i < n; i++)
    if (strlen(v[i]) == len && !memcmp(v[i], s, len))
      return (long)i;
  return -1;
}

static long find_module(const Mod *ms, size_t n, const char *name) {
  size_t i;
  for (i = 0; i < n; i++)
    if (ms[i].modname && !strcmp(ms[i].modname, name))
      return (long)i;
  return -1;
}

/* name is base, or base followed by "_": a template's names all start with its name */
static int prefixed(const char *name, const char *base) {
  size_t bl = strlen(base);
  return !strncmp(name, base, bl) && (name[bl] == '\0' || name[bl] == '_');
}

static void put_newlines(Buf *o, const char *s, size_t n) {
  size_t i;
  for (i = 0; i < n; i++)
    if (s[i] == '\n')
      bputc(o, '\n');
}

/* the word after "#kw" in a directive: "T" for "#define T int" */
static const char *pp_word(const Tok *k, const char *kw, size_t *len) {
  const char *p = k->s + 1, *e = k->s + k->len, *w;
  size_t kl = strlen(kw);
  while (p < e && (*p == ' ' || *p == '\t'))
    p++;
  if ((size_t)(e - p) < kl || memcmp(p, kw, kl) ||
      (p + kl < e && idchar((unsigned char)p[kl])))
    return NULL;
  p += kl;
  while (p < e && (*p == ' ' || *p == '\t'))
    p++;
  w = p;
  while (p < e && idchar((unsigned char)*p))
    p++;
  if (p == w)
    return NULL;
  *len = (size_t)(p - w);
  return w;
}

static void put_part(Buf *b, const char *s, size_t n, int glue) {
  if (b->n && !glue)
    bputc(b, '_');
  bput(b, s, n);
}

/* an argument as part of a name: "const char *" -> "const_char_ptr", "-1" -> "m1" */
static void name_part(Buf *b, const char *p) {
  int glue = 0;
  while (*p) {
    if (idchar((unsigned char)*p)) {
      size_t n = 0;
      while (idchar((unsigned char)p[n]))
        n++;
      put_part(b, p, n, glue);
      p += n;
      glue = 0;
    } else if (*p == '*') {
      put_part(b, "ptr", 3, glue);
      p++;
      glue = 0;
    } else if (*p == '-') {
      put_part(b, "m", 1, glue);
      p++;
      glue = 1;
    } else {
      p++;
      glue = 0;
    }
  }
}

static char *gen_dir(const char *out) {
  char *d = dirof(out);
  if (!*d) {
    free(d);
    d = xstrdup(".");
  }
  return d;
}

static char *trimdup(const char *s, size_t n) {
  while (n && isspace((unsigned char)*s)) {
    s++;
    n--;
  }
  while (n && isspace((unsigned char)s[n - 1]))
    n--;
  return xstrndup(s, n);
}

static void add_arg(const Mod *m, const Decl *d, Spec *sp, const char *s, size_t n) {
  char *t = trimdup(s, n);
  if (!*t)
    fail_at(m, d->line, "empty template argument");
  PUSH(sp->arg, sp->narg, sp->carg, t);
}

/* "vec(int)", "vec(const char *)", or "vec(int, 4) as ints" */
static void parse_spec(const Mod *m, const Decl *d, Spec *sp) {
  const char *s = d->text, *e = s + strlen(s), *p = s, *a;
  int depth = 0;
  memset(sp, 0, sizeof *sp);
  while (p < e && idchar((unsigned char)*p))
    p++;
  if (p == s)
    fail_at(m, d->line, "#define instance needs a template, e.g. vec(int)");
  sp->tmpl = xstrndup(s, (size_t)(p - s));
  while (p < e && isspace((unsigned char)*p))
    p++;
  if (p >= e || *p != '(')
    fail_at(m, d->line, "#define instance needs arguments in parentheses, e.g. vec(int)");
  a = ++p;
  for (;; p++) {
    if (p >= e)
      fail_at(m, d->line, "missing ')' in #define instance");
    if (*p == '(')
      depth++;
    else if (*p == ')') {
      if (depth == 0)
        break;
      depth--;
    } else if (*p == ',' && depth == 0) {
      add_arg(m, d, sp, a, (size_t)(p - a));
      a = p + 1;
    }
  }
  add_arg(m, d, sp, a, (size_t)(p - a));
  p++;
  while (p < e && isspace((unsigned char)*p))
    p++;
  if (p < e) {
    const char *q;
    if (e - p < 4 || memcmp(p, "as", 2) || !isspace((unsigned char)p[2]))
      fail_at(m, d->line, "expected 'as NAME' after the instance arguments");
    p += 2;
    while (p < e && isspace((unsigned char)*p))
      p++;
    q = p;
    while (p < e && idchar((unsigned char)*p))
      p++;
    if (p == q || p != e)
      fail_at(m, d->line, "expected 'as NAME' after the instance arguments");
    sp->name = xstrndup(q, (size_t)(p - q));
  }
}

/* the instance's name when there is no "as": vec(const char *) -> vec_const_char_ptr */
static char *default_name(const Mod *m, const Decl *d, const Spec *sp) {
  Buf b = {0};
  size_t i;
  bputs(&b, sp->tmpl);
  for (i = 0; i < sp->narg; i++) {
    Buf a = {0};
    name_part(&a, sp->arg[i]);
    if (!a.n)
      fail_at(m, d->line, "a template argument has no name");
    bputc(&b, '_');
    bput(&b, a.p, a.n);
    free(a.p);
  }
  return b.p;
}

static char *spec_key(const Spec *sp) {
  Buf b = {0};
  size_t i;
  bputs(&b, sp->tmpl);
  bputc(&b, '(');
  for (i = 0; i < sp->narg; i++) {
    if (i)
      bputs(&b, ", ");
    bputs(&b, sp->arg[i]);
  }
  bputc(&b, ')');
  return b.p;
}

/* a template name becomes the instance's: vec -> vec_int, vec_push -> vec_int_push */
static void put_renamed(Buf *o, const Inst *in, const char *s, size_t len) {
  size_t tl = strlen(in->tmpl->modname);
  bputs(o, in->inst);
  bput(o, s + tl, len - tl);
}

/* Writes s[0..n) with the instance's substitutions. Each token is copied with the
 * text before it, except a default line ("#define T int" for editing), which is
 * dropped and leaves only its newlines. Member names after '.' or '->' are kept. */
static void inst_text(Buf *o, const char *s, size_t n, const Inst *in) {
  size_t cnt = 0, i, pos = 0, wl;
  Tok *t = lex(s, n, &cnt);
  for (i = 0; i < cnt; i++) {
    const Tok *k = &t[i];
    size_t end = k->off + k->len;
    const char *w = NULL;
    if (k->kind == T_PP)
      w = pp_word(k, "define", &wl);
    if (w && name_index(in->tmpl->par, in->tmpl->npar, w, wl) >= 0) {
      put_newlines(o, s + pos, end - pos);
      pos = end;
      continue;
    }
    bput(o, s + pos, k->off - pos);
    pos = k->off;
    if (w && wl == strlen(g_mname) && !memcmp(w, g_mname, wl)) {
      bfmt(o, "#define %s %s", g_mname, in->inst);
      put_newlines(o, k->s, k->len);
    } else if (k->kind == T_PP) {
      bputc(o, '#');
      inst_text(o, k->s + 1, k->len - 1, in);
    } else if (k->kind == T_ID) {
      int member = i > 0 && t[i - 1].kind == T_P &&
                   ((t[i - 1].len == 1 && t[i - 1].s[0] == '.') ||
                    (t[i - 1].len == 2 && t[i - 1].s[0] == '-' && t[i - 1].s[1] == '>'));
      long p = member ? -1 : name_index(in->tmpl->par, in->tmpl->npar, k->s, k->len);
      if (p >= 0)
        bputs(o, in->arg[p]);
      else if (!member && name_index(in->tmpl->decl, in->tmpl->ndecl, k->s, k->len) >= 0)
        put_renamed(o, in, k->s, k->len);
      else
        bput(o, k->s, k->len);
    } else
      bput(o, k->s, k->len);
    pos = end;
  }
  bput(o, s + pos, n - pos);
  free(t);
}

/* An instance's source is output, not a module: its first line says so, and the
 * command line and the language server skip files that carry the marker. */
static int is_generated(const char *src, size_t n) {
  const char *pat = "automod: instance";
  size_t i, pl = strlen(pat);
  for (i = 0; i + pl <= n && src[i] != '\n'; i++)
    if (!memcmp(src + i, pat, pl))
      return 1;
  return 0;
}

/* the instance's source: #line makes its errors and debug info point at the template */
static char *instantiate(const Mod *t, const Inst *in, size_t *len) {
  Buf o = {0};
  bputs(&o, "#line 1 ");
  put_c_string(&o, t->path);
  bputs(&o, " /* automod: instance of a template, generated: do not edit */\n");
  inst_text(&o, t->src, t->srclen, in);
  *len = o.n;
  return o.p;
}

static void reject_templates(const Mod *ms, size_t n) {
  size_t i;
  for (i = 0; i < n; i++)
    if (ms[i].npar || ms[i].ninst) {
      fprintf(stderr, "automod: %s: parametric modules need 'automod hub' or 'automod lsp'\n",
              ms[i].path);
      exit(1);
    }
}

/* Turns each "#define instance" into a module, once per name, and drops the
 * templates: only their instances are compiled. */
static void expand_templates(Mod **msp, size_t *np, size_t *cp, const char *gendir,
                             const char *root) {
  size_t i, q, n0;
  for (i = 0; i < *np; i++) {
    Mod *ms = *msp, t;
    size_t j, k;
    char *copy;
    if (!ms[i].npar)
      continue;
    if (ms[i].ninst)
      fail_at(&ms[i], ms[i].inst[0].line, "a template can't declare instances");
    copy = xstrndup(ms[i].src, ms[i].srclen);
    t = load_text(ms[i].path, copy, ms[i].srclen, root);
    preprocess_local(&t);
    parse(&t);
    for (j = 0; j < t.nit; j++) {
      const char *names[3];
      names[0] = t.it[j].name;
      names[1] = t.it[j].def1;
      names[2] = t.it[j].def2;
      for (k = 0; k < 3; k++) {
        char msg[512];
        if (!names[k])
          continue;
        if (!prefixed(names[k], ms[i].modname)) {
          snprintf(msg, sizeof msg,
                   "'%s' must start with '%s': a template's names are renamed per instance",
                   names[k], ms[i].modname);
          fail_at(&ms[i], t.it[j].oline, msg);
        }
        if (name_index(ms[i].decl, ms[i].ndecl, names[k], strlen(names[k])) < 0)
          PUSH(ms[i].decl, ms[i].ndecl, ms[i].cdecl, xstrdup(names[k]));
      }
    }
  }

  n0 = *np;
  for (i = 0; i < n0; i++)
    for (q = 0; q < (*msp)[i].ninst; q++) {
      Mod *ms = *msp;
      const Decl *d = &ms[i].inst[q];
      Spec sp;
      Inst in;
      long ti, mi;
      char *name, *key, *text;
      size_t len = 0;
      char msg[512];
      parse_spec(&ms[i], d, &sp);
      ti = find_module(ms, *np, sp.tmpl);
      if (ti < 0 || !ms[ti].npar) {
        snprintf(msg, sizeof msg, "'%s' is not a template in this build", sp.tmpl);
        fail_at(&ms[i], d->line, msg);
      }
      if (sp.narg != ms[ti].npar) {
        snprintf(msg, sizeof msg, "'%s' takes %lu argument(s), not %lu", sp.tmpl,
                 (unsigned long)ms[ti].npar, (unsigned long)sp.narg);
        fail_at(&ms[i], d->line, msg);
      }
      name = sp.name ? xstrdup(sp.name) : default_name(&ms[i], d, &sp);
      key = spec_key(&sp);
      mi = find_module(ms, *np, name);
      if (mi < 0) {
        Mod im;
        in.tmpl = &ms[ti];
        in.inst = name;
        in.arg = sp.arg;
        text = instantiate(&ms[ti], &in, &len);
        im = load_text_off(ms[ti].path, text, len, root, 1);
        im.is_inst = 1;
        im.ispec = key;
        im.tmpl = xstrdup(sp.tmpl);
        im.rel = xstrdup(name);
        im.noext = join(gendir, name);
        PUSH(*msp, *np, *cp, im);
      } else if (!((*msp)[mi].is_inst && !strcmp((*msp)[mi].ispec, key))) {
        snprintf(msg, sizeof msg, "the name '%s' is already used by another module", name);
        fail_at(&ms[i], d->line, msg);
      }
    }

  /* importing a template means importing every instance of it */
  for (i = 0; i < *np; i++) {
    Mod *ms = *msp;
    char **ni = NULL;
    size_t x, j, nni = 0, cni = 0;
    if (ms[i].npar)
      continue;
    for (x = 0; x < ms[i].nimp; x++) {
      long ti = find_module(ms, *np, ms[i].imp[x]);
      if (ti >= 0 && ms[ti].npar) {
        for (j = 0; j < *np; j++)
          if (ms[j].is_inst && !strcmp(ms[j].tmpl, ms[i].imp[x]))
            PUSH(ni, nni, cni, xstrdup(ms[j].modname));
      } else
        PUSH(ni, nni, cni, xstrdup(ms[i].imp[x]));
    }
    ms[i].imp = ni;
    ms[i].nimp = nni;
    ms[i].cimp = cni;
  }

  {
    Mod *ms = *msp;
    size_t w = 0;
    for (i = 0; i < *np; i++)
      if (!ms[i].npar)
        ms[w++] = ms[i];
    *np = w;
  }
}

/* ---------- output ---------- */

/* does this module get a generated header? */
static int gen_hdr(const Mod *m) {
  size_t i;
  if (m->own_hdr)
    return 0;
  for (i = 0; i < m->nit; i++)
    if (m->it[i].kind == I_BODY && !m->it[i].priv)
      return 1;
  return 0;
}

/* Quoted includes that name another module are rewritten to "<rel>.h" so they
 * resolve via -I<outdir> / -I<root> instead of relative to the .c's own dir. */
static void put_include(const Mod *ms, size_t n, const Mod *m, const Item *it,
                        Buf *o) {
  int j = it->inc ? find_mod(ms, n, m, it->inc) : -1;
  if (j >= 0) {
    Buf q = {0};
    char *hit;
    bputc(&q, '"');
    bputs(&q, it->inc);
    bputc(&q, '"');
    hit = strstr(it->text, q.p);
    if (hit) {
      bput(o, it->text, (size_t)(hit - it->text));
      bputc(o, '"');
      bputs(o, ms[j].rel);
      bputs(o, ".h\"");
      bputs(o, hit + q.n);
      free(q.p);
      return;
    }
    free(q.p);
  }
  bputs(o, it->text);
}

static void render(const Mod *ms, size_t nm, const Mod *m, Buf *o) {
  size_t i;
  char *g = xstrdup(m->rel), *q;
  for (q = g; *q; q++)
    *q = isalnum((unsigned char)*q) ? (char)toupper((unsigned char)*q) : '_';
  bputs(o, "/* generated by automod from ");
  bputs(o, m->path);
  bputs(o, " - do not edit */\n");
  bputs(o, "#ifndef CMOD_");
  bputs(o, g);
  bputs(o, "_H\n#define CMOD_");
  bputs(o, g);
  bputs(o, "_H\n\n");
  free(g);
  for (i = 0; i < m->nit; i++)
    if (m->it[i].kind == I_INC)
      put_include(ms, nm, m, &m->it[i], o);
  bputs(o, "\n#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n");
  for (i = 0; i < m->ntag; i++)
    bputs(o, m->tag[i]);
  if (m->ntag)
    bputc(o, '\n');
  for (i = 0; i < m->nit; i++)
    if (m->it[i].kind == I_BODY && !m->it[i].priv)
      bputs(o, m->it[i].text);
  bputs(o, "\n#ifdef __cplusplus\n}\n#endif\n\n#endif\n");
}

static void emit_deps(const Mod *ms, size_t n, const char *out, Buf *o) {
  size_t i, k;
  bputs(o, "# generated by automod - do not edit\n");
  for (i = 0; i < n; i++) {
    Buf l = {0};
    char *seen = calloc(n, 1);
    if (!seen)
      die("out of memory", NULL);
    for (k = 0; k < ms[i].ninc; k++) {
      int j;
      if (!ms[i].inc[k].quoted)
        continue;
      j = find_mod(ms, n, &ms[i], ms[i].inc[k].name);
      if (j < 0 || (size_t)j == i || !gen_hdr(&ms[j]) || seen[j])
        continue;
      seen[j] = 1;
      bputc(&l, ' ');
      bputs(&l, out);
      bputc(&l, '/');
      bputs(&l, ms[j].rel);
      bputs(&l, ".h");
    }
    if (l.n) {
      bputs(o, ms[i].noext);
      bputs(o, ".o:");
      bput(o, l.p, l.n);
      bputc(o, '\n');
    }
    free(l.p);
    free(seen);
  }
}

/* ---------- hub mode: one mod.h, selected by "#define module X" ----------
 */

#define CMOD_MAXIMP 32

static void bfmt(Buf *b, const char *fmt, ...) {
  va_list ap, ap2;
  int n;
  char *t;
  va_start(ap, fmt);
  va_copy(ap2, ap);
  n = vsnprintf(NULL, 0, fmt, ap);
  va_end(ap);
  if (n < 0)
    die("format error", NULL);
  t = xrealloc(NULL, (size_t)n + 1);
  vsnprintf(t, (size_t)n + 1, fmt, ap2);
  va_end(ap2);
  bput(b, t, (size_t)n);
  free(t);
}

static int cmp_mod(const void *a, const void *b) {
  const Mod *x = a, *y = b;
  int c = strcmp(x->modname ? x->modname : "", y->modname ? y->modname : "");
  return c ? c : strcmp(x->path, y->path);
}

static int in_list(char **v, size_t n, const char *s) {
  size_t i;
  for (i = 0; i < n; i++)
    if (!strcmp(v[i], s))
      return 1;
  return 0;
}

/* quoted includes become paths relative to the hub header's location */
static char *hub_include(const Mod *m, const Item *it, const char *prefix) {
  Buf o = {0}, q = {0};
  char *hit = NULL;
  if (it->inc) {
    bputc(&q, '"');
    bputs(&q, it->inc);
    bputc(&q, '"');
    hit = strstr(it->text, q.p);
  }
  if (hit) {
    Buf x = {0};
    char *d = dirof(m->path), *np;
    bputs(&x, prefix);
    if (*d) {
      bputs(&x, d);
      bputc(&x, '/');
    }
    bputs(&x, it->inc);
    np = normpath(x.p);
    bput(&o, it->text, (size_t)(hit - it->text));
    bputc(&o, '"');
    bputs(&o, np);
    bputc(&o, '"');
    bputs(&o, hit + q.n);
    free(d);
    free(np);
    free(x.p);
  } else
    bputs(&o, it->text);
  free(q.p);
  return o.p;
}

static int is_tag_kw(const char *s, size_t n) {
  return (n == 6 && !memcmp(s, "struct", 6)) || (n == 5 && !memcmp(s, "union", 5)) ||
         (n == 4 && !memcmp(s, "enum", 4));
}

static const Alias *find_alias(const Mod *ms, size_t lo, size_t hi, const char *s,
                               size_t n) {
  size_t f, j;
  for (f = lo; f < hi; f++)
    for (j = 0; j < ms[f].nal; j++)
      if (strlen(ms[f].al[j].name) == n && !memcmp(ms[f].al[j].name, s, n))
        return &ms[f].al[j];
  return NULL;
}

/* Copy a prototype, replacing typedef names from `typedef struct TAG {...} NAME;`
 * with `struct TAG`, so it is valid before the source's own definition. */
static void append_aliased(Buf *o, const char *text, const Mod *ms, size_t lo,
                           size_t hi) {
  const char *p = text;
  int after_tag = 0;
  while (*p) {
    if (p[0] == '/' && p[1] == '*') {
      const char *st = p;
      p += 2;
      while (*p && !(p[0] == '*' && p[1] == '/'))
        p++;
      if (*p)
        p += 2;
      bput(o, st, (size_t)(p - st));
      continue;
    }
    if (p[0] == '/' && p[1] == '/') {
      const char *st = p;
      while (*p && *p != '\n')
        p++;
      bput(o, st, (size_t)(p - st));
      continue;
    }
    if (*p == '"' || *p == '\'') {
      const char *st = p;
      char q = *p++;
      while (*p && *p != q) {
        if (*p == '\\' && p[1])
          p++;
        p++;
      }
      if (*p)
        p++;
      bput(o, st, (size_t)(p - st));
      after_tag = 0;
      continue;
    }
    if (idstart((unsigned char)*p)) {
      const char *s = p;
      const Alias *al;
      size_t n;
      while (idchar((unsigned char)*p))
        p++;
      n = (size_t)(p - s);
      al = after_tag ? NULL : find_alias(ms, lo, hi, s, n);
      if (al && al->complex)
        die("public signature uses a function-pointer or array typedef; use "
            "--typedefs=c11 or wrap it in a struct",
            al->name);
      if (al)
        bputs(o, al->text);
      else
        bput(o, s, n);
      after_tag = is_tag_kw(s, n);
    } else {
      if (!isspace((unsigned char)*p))
        after_tag = 0;
      bputc(o, *p);
      p++;
    }
  }
}

static char *auto_typedef(const char *tag) {
  Buf b = {0};
  bfmt(&b, "typedef %s %s;\n", tag, strchr(tag, ' ') + 1);
  return b.p;
}

static int def_match(const char *d, const char *s, size_t n) {
  return d && strlen(d) == n && !memcmp(d, s, n);
}

/* 0: a does not mention b's names. 1: only as a pointer target. 2: by value
 * (something needs b complete). */
static int refers(const Item *a, const Item *b) {
  const char *p = a->text;
  int res = 0;
  while (*p) {
    if (idstart((unsigned char)*p)) {
      const char *s = p, *q;
      size_t n;
      while (idchar((unsigned char)*p))
        p++;
      n = (size_t)(p - s);
      if (def_match(b->def1, s, n) || def_match(b->def2, s, n)) {
        q = p;
        while (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r')
          q++;
        if (*q == '*') {
          if (!res)
            res = 1;
        } else
          res = 2;
      }
    } else
      p++;
  }
  return res;
}

static void visit_item(const Item **L, size_t nL, size_t k, int *state,
                       size_t *ord, size_t *no) {
  size_t j;
  if (state[k])
    return;
  state[k] = 1;
  for (j = 0; j < nL; j++)
    if (j != k && refers(L[k], L[j]))
      visit_item(L, nL, j, state, ord, no);
  ord[(*no)++] = k;
}

static char *mod_macro(const char *name) {
  Buf b = {0};
  const char *q;
  for (q = name; *q; q++)
    bputc(&b, isalnum((unsigned char)*q) ? (char)toupper((unsigned char)*q) : '_');
  return b.p;
}

/* Interface text of module ms[lo..hi): what importers see. Private items are
 * never emitted. Each type body is emitted in every TU of the module except the
 * one that defines it (it has #define fileid <name> before the include), and only
 * after the types it uses by value. */
static void build_module(const Mod *ms, size_t lo, size_t hi,
                         const char *prefix, Buf *pub) {
  char **seen = NULL;
  size_t ns = 0, cs = 0, f, i, k, j, no = 0, nL = 0, cL = 0;
  const Item **L = NULL;
  const Mod **LF = NULL;
  size_t nLF = 0, cLF = 0;
  int *state;
  size_t *ord;
  char *mod = mod_macro(ms[lo].modname);
  for (f = lo; f < hi; f++)
    for (i = 0; i < ms[f].nit; i++) {
      char *t;
      if (ms[f].it[i].kind != I_INC)
        continue;
      t = hub_include(&ms[f], &ms[f].it[i], prefix);
      if (in_list(seen, ns, t))
        free(t);
      else {
        bputs(pub, t);
        PUSH(seen, ns, cs, t);
      }
    }
  for (f = lo; f < hi; f++)
    for (i = 0; i < ms[f].nit; i++)
      if (ms[f].it[i].kind == I_MACRO && !ms[f].it[i].priv)
        bputs(pub, ms[f].it[i].text);
  bputs(pub, "#ifdef __cplusplus\nextern \"C\" {\n#endif\n");
  for (f = lo; f < hi; f++)
    for (k = 0; k < ms[f].ntag; k++)
      if (!in_list(seen, ns, ms[f].tag[k])) {
        bputs(pub, ms[f].tag[k]);
        PUSH(seen, ns, cs, ms[f].tag[k]);
      }
  /* Each struct/union/enum defined in the module gets a typedef of its own
   * name, so sources use `Name` without writing a typedef themselves. */
  for (f = lo; f < hi; f++)
    for (i = 0; i < ms[f].nit; i++) {
      const Item *it = &ms[f].it[i];
      char *s;
      if (it->kind != I_BODY || it->priv || !it->tag)
        continue;
      s = auto_typedef(it->tag);
      if (in_list(seen, ns, s))
        free(s);
      else {
        /* point the typedef at the type's own line, so header positions map back */
        char nb[32];
        snprintf(nb, sizeof nb, "#line %d ", it->oline);
        bputs(pub, nb);
        put_c_string(pub, it->ofile);
        bputc(pub, '\n');
        bputs(pub, s);
        PUSH(seen, ns, cs, s);
      }
    }
  for (f = lo; f < hi; f++)
    for (i = 0; i < ms[f].nit; i++) {
      const Item *it = &ms[f].it[i];
      if (it->kind == I_BODY && !it->priv && it->is_type) {
        PUSH(L, nL, cL, it);
        PUSH(LF, nLF, cLF, &ms[f]);
      }
    }
  state = calloc(nL ? nL : 1, sizeof *state);
  ord = xrealloc(NULL, (nL ? nL : 1) * sizeof *ord);
  if (!state)
    die("out of memory", NULL);
  for (k = 0; k < nL; k++)
    visit_item(L, nL, k, state, ord, &no);
  for (j = 0; j < no; j++) {
    size_t x = ord[j];
    const Item *it = L[x];
    Buf cond = {0};
    if (g_typedefs == TD_C11 && it->is_td && !it->is_agg) {
      bputs(pub, it->text);
      bfmt(pub, "#define AUTOMOD_OK_%s_%u 1\n", mod, (unsigned)x);
      free(cond.p);
      continue;
    }
    if (LF[x]->fid)
      bfmt(&cond, "!CMOD_EQ(fileid, %s)", LF[x]->fid);
    else
      bfmt(&cond, "!CMOD_EQ(%s, %s)", g_mname, ms[lo].modname);
    for (k = 0; k < nL; k++)
      if (k != x && refers(it, L[k]) == 2)
        bfmt(&cond, " && AUTOMOD_OK_%s_%u", mod, (unsigned)k);
    bfmt(pub, "#if %s\n#define AUTOMOD_OK_%s_%u 1\n", cond.p, mod, (unsigned)x);
    if (g_typedefs == TD_EXPAND && !it->is_td)
      append_aliased(pub, it->text, ms, lo, hi);
    else
      bputs(pub, it->text);
    bputs(pub, "#endif\n");
    free(cond.p);
  }
  for (f = lo; f < hi; f++) {
    int title = 0;
    for (i = 0; i < ms[f].nit; i++) {
      const Item *it = &ms[f].it[i];
      if (it->kind != I_BODY || it->priv || it->is_type)
        continue;
      if (!title) {
        bfmt(pub, "/* %s */\n", ms[f].path);
        title = 1;
      }
      append_aliased(pub, it->text, ms, lo, hi);
    }
  }
  bputs(pub, "#ifdef __cplusplus\n}\n#endif\n");
  for (k = 0; k < ns; k++)
    free(seen[k]);
  free(seen);
  free(L);
  free(LF);
  free(state);
  free(ord);
  free(mod);
}

/* Depth-first order: a module's imports are emitted before it. */
static void order_groups(const Mod *ms, const size_t *gl, const size_t *gh,
                         size_t ng, size_t g, int *state, size_t *ord, size_t *no) {
  size_t x, k, j;
  if (state[g])
    return;
  state[g] = 1;
  for (x = gl[g]; x < gh[g]; x++)
    for (k = 0; k < ms[x].nimp; k++)
      for (j = 0; j < ng; j++)
        if (j != g && !strcmp(ms[gl[j]].modname, ms[x].imp[k]))
          order_groups(ms, gl, gh, ng, j, state, ord, no);
  ord[(*no)++] = g;
}

static void write_str(const char *path, const Buf *b) {
  write_if_changed(path, b->p ? b->p : "", b->n);
}

/* 1 if no instance before i, from index from on, comes from the same template */
static int first_instance_of(const Mod *ms, size_t from, size_t i) {
  size_t j;
  for (j = from; j < i; j++)
    if (ms[j].is_inst && !strcmp(ms[j].tmpl, ms[i].tmpl))
      return 0;
  return 1;
}

static void run_hub(Mod *ms, size_t n, const char *out) {
  Buf h = {0}, d = {0}, pb = {0};
  char *dir = dirof(out), *prefix;
  size_t first, lo, hi, i, k;
  int comps = 0;
  qsort(ms, n, sizeof *ms, cmp_mod);
  for (i = 0; i < n; i++)
    for (k = i + 1; k < n; k++)
      if (ms[i].fid && ms[k].fid && !strcmp(ms[i].fid, ms[k].fid)) {
        fprintf(stderr, "automod: fileid '%s' is used by both %s and %s\n",
                ms[i].fid, ms[i].path, ms[k].path);
        exit(1);
      }
  for (first = 0; first < n && !ms[first].modname; first++)
    fprintf(stderr, "automod: warning: %s defines no '%s'; skipped\n",
            ms[first].path, g_mname);
  if (*dir) {
    const char *c;
    comps = 1;
    for (c = dir; *c; c++)
      if (*c == '/')
        comps++;
  }
  for (k = 0; k < (size_t)comps; k++)
    bputs(&pb, "../");
  prefix = pb.p ? pb.p : xstrdup("");
  if (!*dir) {
    free(dir);
    dir = xstrdup(".");
  }
  if (!g_lsp)
    for (i = 0; i < n; i++)
      if (ms[i].is_inst) {
        Buf ip = {0};
        bfmt(&ip, "%s/%s.c", dir, ms[i].modname);
        write_if_changed(ip.p, ms[i].src, ms[i].srclen);
        free(ip.p);
      }

  /* The system-preprocessor scan (--cpp=cc) defines AUTOMOD_SCAN, so the hub
   * expands to nothing and its #line directives don't reach the scan. */
  bputs(&h, "#ifndef AUTOMOD_SCAN\n");
  bputs(&h, "/* generated by automod hub - do not edit.\n"
            " * In each file:  #define module <name>   [#define import (<a>, "
            "<b>)]   #include \"");
  bputs(&h, g_hub);
  bputs(&h, "\"\n */\n"
            "#if defined(__GNUC__)\n#pragma GCC diagnostic push\n#pragma GCC "
            "diagnostic ignored \"-Wundef\"\n#endif\n");
  bfmt(&h,
       "#ifdef %s\n#ifndef %s\n#define %s ()\n#define "
       "CMOD_AUTO_IMPORT\n#endif\n",
       g_mname, g_iname, g_iname);
  bputs(&h, "#ifndef CMOD_HUB_DEFS\n#define CMOD_HUB_DEFS\n"
            "#define CMOD_EQ(a, b) CMOD_EQ_(a, b)\n"
            "#define CMOD_EQ_(a, b) CMOD_EQ__##a##_##b\n"
            "#define CMOD_STRIP(...) __VA_ARGS__\n"
            "#define CMOD_HAS(m, tup) CMOD_HAS_A(m, CMOD_STRIP tup)\n"
            "#define CMOD_HAS_A(m, rest) CMOD_HAS_B(m, rest)\n"
            "#define CMOD_HAS_B(m, ...) CMOD_N(__VA_ARGS__");
  for (k = CMOD_MAXIMP; k >= 1; k--)
    bfmt(&h, ", CMOD_O%u", (unsigned)k);
  bputs(&h, ",)(m, __VA_ARGS__)\n#define CMOD_N(");
  for (k = 1; k <= CMOD_MAXIMP; k++)
    bfmt(&h, "p%u, ", (unsigned)k);
  bputs(&h, "N, ...) N\n#define CMOD_O1(m, a) CMOD_EQ(m, a)\n");
  for (k = 2; k <= CMOD_MAXIMP; k++)
    bfmt(&h,
         "#define CMOD_O%u(m, a, ...) (CMOD_EQ(m, a) || CMOD_O%u(m, "
         "__VA_ARGS__))\n",
         (unsigned)k, (unsigned)(k - 1));
  for (lo = first; lo < n; lo = hi) {
    for (hi = lo + 1; hi < n && !strcmp(ms[hi].modname, ms[lo].modname); hi++) {
    }
    bfmt(&h, "#define CMOD_EQ__%s_%s 1\n", ms[lo].modname, ms[lo].modname);
  }
  for (i = first; i < n; i++)
    if (ms[i].fid)
      bfmt(&h, "#define CMOD_EQ__%s_%s 1\n", ms[i].fid, ms[i].fid);
  for (i = first; i < n; i++)
    if (ms[i].is_inst)
      bfmt(&h, "#define CMOD_EQ__%s_%s 1\n", ms[i].tmpl, ms[i].tmpl);
  bputs(&h, "#endif\n");
  /* A template's own file says "#define module vec(T)", and the gates below
   * compare module, so vec(T) must expand to something: vec(...) becomes vec
   * for the length of this header. */
  for (i = first; i < n; i++)
    if (ms[i].is_inst && first_instance_of(ms, first, i))
      bfmt(&h, "#define %s(...) %s\n", ms[i].tmpl, ms[i].tmpl);

  {
    size_t ng = 0, no = 0, g;
    size_t *gl = xrealloc(NULL, n * sizeof *gl), *gh = xrealloc(NULL, n * sizeof *gh),
           *ord = xrealloc(NULL, n * sizeof *ord);
    int *state = calloc(n ? n : 1, sizeof *state);
    if (!state)
      die("out of memory", NULL);
    for (lo = first; lo < n; lo = hi) {
      for (hi = lo + 1; hi < n && !strcmp(ms[hi].modname, ms[lo].modname); hi++) {
      }
      gl[ng] = lo;
      gh[ng] = hi;
      ng++;
    }
    for (g = 0; g < ng; g++)
      order_groups(ms, gl, gh, ng, g, state, ord, &no);
    for (g = 0; g < no; g++) {
      const char *M;
      Buf pub = {0}, sp = {0};
      lo = gl[ord[g]];
      hi = gh[ord[g]];
      M = ms[lo].modname;
      build_module(ms, lo, hi, prefix, &pub);
      bfmt(&h, "/* ===== module %s ===== */\n", M);
      {
        /* an instance is also imported by its template's name */
        Buf gate = {0};
        bfmt(&gate, "CMOD_HAS(%s, %s)",
             ms[lo].is_inst ? ms[lo].tmpl : M, g_iname);
        if (ms[lo].is_inst)
          bfmt(&gate, " || CMOD_HAS(%s, %s)", M, g_iname);
        bfmt(&h, "#if CMOD_EQ(%s, %s) || %s\n#ifndef CMOD_PUB_%s\n#define CMOD_PUB_%s\n",
             g_mname, M, gate.p, M, M);
        free(gate.p);
      }
      bputs(&h, pub.p);
      bputs(&h, "#endif\n#endif\n");
      bfmt(&sp, "%s/mods/%s.pub.sig", dir, M);
      if (!g_lsp)
        write_str(sp.p, &pub);
      free(sp.p);
      free(pub.p);
    }
    free(gl);
    free(gh);
    free(ord);
    free(state);
  }
  for (i = first; i < n; i++)
    if (ms[i].is_inst && first_instance_of(ms, first, i))
      bfmt(&h, "#undef %s\n", ms[i].tmpl);
  bfmt(&h,
       "#undef %s\n#undef %s\n#undef instance\n#ifdef CMOD_AUTO_IMPORT\n#undef "
       "CMOD_AUTO_IMPORT\n#endif\n"
       "#define CMOD_HUB_SEEN\n#elif !defined(CMOD_HUB_SEEN)\n"
       "#error \"automod: #define %s <name> before including %s\"\n#endif\n"
       "#if defined(__GNUC__)\n#pragma GCC diagnostic pop\n#endif\n",
       g_mname, g_iname, g_mname, g_hub);
  bputs(&h, "#endif /* AUTOMOD_SCAN */\n");
  write_str(out, &h);

  bputs(&d, "# generated by automod hub - do not edit\n");
  for (i = first; i < n; i++) {
    bfmt(&d, "%s.o: %s/mods/%s.pub.sig", ms[i].noext, dir, ms[i].modname);
    for (k = 0; k < ms[i].nimp; k++) {
      size_t j;
      int known = 0;
      if (!strcmp(ms[i].imp[k], ms[i].modname))
        continue;
      for (j = first; j < n; j++)
        if (!strcmp(ms[j].modname, ms[i].imp[k]))
          known = 1;
      if (!known) {
        fprintf(stderr, "automod: warning: %s imports unknown module '%s'\n",
                ms[i].path, ms[i].imp[k]);
        continue;
      }
      bfmt(&d, " %s/mods/%s.pub.sig", dir, ms[i].imp[k]);
    }
    bfmt(&d, " | %s\n", out);
  }
  if (!g_lsp) {
    Buf pp = {0};
    FILE *f;
    bfmt(&pp, "%s/deps.mk", dir);
    mkdirs(pp.p);
    f = fopen(pp.p, "wb");
    if (!f)
      die("cannot write", pp.p);
    fwrite(d.p, 1, d.n, f);
    fclose(f);
  }
}

/* ---------- language server (automod lsp) ----------
 * Speaks LSP over stdio. It keeps unsaved buffers, regenerates the header from
 * them, and answers textDocument/definition with source locations instead of
 * mod.h. Regeneration runs in a forked child, so its memory goes away with it. */

static void usage(void);

enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ };
typedef struct JV JV;
struct JV {
  int type, b;
  double num;
  char *str;
  char **keys;
  JV **items;
  size_t n, c;
};
typedef struct {
  const char *p, *end;
  int err;
} JP;

static JV *jv_new(int type) {
  JV *v = calloc(1, sizeof *v);
  if (!v)
    die("out of memory", NULL);
  v->type = type;
  return v;
}
static void jv_add(JV *o, char *key, JV *val) {
  if (o->n >= o->c) {
    o->c = o->c ? o->c * 2 : 8;
    o->keys = xrealloc(o->keys, o->c * sizeof *o->keys);
    o->items = xrealloc(o->items, o->c * sizeof *o->items);
  }
  o->keys[o->n] = key;
  o->items[o->n] = val;
  o->n++;
}
static void jv_free(JV *v) {
  size_t i;
  if (!v)
    return;
  free(v->str);
  for (i = 0; i < v->n; i++) {
    free(v->keys[i]);
    jv_free(v->items[i]);
  }
  free(v->keys);
  free(v->items);
  free(v);
}
static JV *jv_get(const JV *o, const char *key) {
  size_t i;
  if (!o || o->type != J_OBJ)
    return NULL;
  for (i = 0; i < o->n; i++)
    if (!strcmp(o->keys[i], key))
      return o->items[i];
  return NULL;
}
static const char *jv_strv(const JV *v) {
  return v && v->type == J_STR ? v->str : NULL;
}

static int hexval(int c) {
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;
  return -1;
}

static void jp_skip(JP *j) {
  while (j->p < j->end && isspace((unsigned char)*j->p))
    j->p++;
}
static int jp_hex4(JP *j, unsigned long *out) {
  unsigned long v = 0;
  int k;
  for (k = 0; k < 4; k++) {
    int h;
    if (j->p >= j->end)
      return 0;
    h = hexval((unsigned char)*j->p++);
    if (h < 0)
      return 0;
    v = v * 16 + (unsigned long)h;
  }
  *out = v;
  return 1;
}
static void put_utf8(Buf *b, unsigned long cp) {
  if (cp < 0x80) {
    bputc(b, (char)cp);
  } else if (cp < 0x800) {
    bputc(b, (char)(0xC0 | (cp >> 6)));
    bputc(b, (char)(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    bputc(b, (char)(0xE0 | (cp >> 12)));
    bputc(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
    bputc(b, (char)(0x80 | (cp & 0x3F)));
  } else {
    bputc(b, (char)(0xF0 | (cp >> 18)));
    bputc(b, (char)(0x80 | ((cp >> 12) & 0x3F)));
    bputc(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
    bputc(b, (char)(0x80 | (cp & 0x3F)));
  }
}
static char *jp_string(JP *j) {
  Buf b = {0};
  if (j->p >= j->end || *j->p != '"') {
    j->err = 1;
    return NULL;
  }
  j->p++;
  while (j->p < j->end && *j->p != '"') {
    unsigned char c = (unsigned char)*j->p++;
    if (c != '\\') {
      bputc(&b, (char)c);
      continue;
    }
    if (j->p >= j->end) {
      j->err = 1;
      free(b.p);
      return NULL;
    }
    c = (unsigned char)*j->p++;
    switch (c) {
    case '"': case '\\': case '/': bputc(&b, (char)c); break;
    case 'b': bputc(&b, '\b'); break;
    case 'f': bputc(&b, '\f'); break;
    case 'n': bputc(&b, '\n'); break;
    case 'r': bputc(&b, '\r'); break;
    case 't': bputc(&b, '\t'); break;
    case 'u': {
      unsigned long cp = 0, lo = 0;
      if (!jp_hex4(j, &cp)) {
        j->err = 1;
        free(b.p);
        return NULL;
      }
      if (cp >= 0xD800 && cp < 0xDC00 && j->end - j->p >= 6 && j->p[0] == '\\' &&
          j->p[1] == 'u') {
        j->p += 2;
        if (!jp_hex4(j, &lo)) {
          j->err = 1;
          free(b.p);
          return NULL;
        }
        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
      }
      put_utf8(&b, cp);
      break;
    }
    default:
      j->err = 1;
      free(b.p);
      return NULL;
    }
  }
  if (j->p >= j->end) {
    j->err = 1;
    free(b.p);
    return NULL;
  }
  j->p++;
  return b.p ? b.p : xstrdup("");
}

static JV *jp_value(JP *j, int depth) {
  JV *v;
  jp_skip(j);
  if (depth > 64 || j->p >= j->end) {
    j->err = 1;
    return NULL;
  }
  if (*j->p == '{' || *j->p == '[') {
    int obj = *j->p == '{';
    char close = obj ? '}' : ']';
    j->p++;
    v = jv_new(obj ? J_OBJ : J_ARR);
    jp_skip(j);
    if (j->p < j->end && *j->p == close) {
      j->p++;
      return v;
    }
    for (;;) {
      char *key = NULL;
      JV *val;
      jp_skip(j);
      if (obj) {
        key = jp_string(j);
        if (!key) {
          jv_free(v);
          return NULL;
        }
        jp_skip(j);
        if (j->p >= j->end || *j->p != ':') {
          free(key);
          jv_free(v);
          j->err = 1;
          return NULL;
        }
        j->p++;
      }
      val = jp_value(j, depth + 1);
      if (!val) {
        free(key);
        jv_free(v);
        return NULL;
      }
      jv_add(v, key, val);
      jp_skip(j);
      if (j->p < j->end && *j->p == ',') {
        j->p++;
        continue;
      }
      if (j->p < j->end && *j->p == close) {
        j->p++;
        return v;
      }
      jv_free(v);
      j->err = 1;
      return NULL;
    }
  }
  if (*j->p == '"') {
    char *s = jp_string(j);
    if (!s)
      return NULL;
    v = jv_new(J_STR);
    v->str = s;
    return v;
  }
  if (j->end - j->p >= 4 && !memcmp(j->p, "true", 4)) {
    j->p += 4;
    v = jv_new(J_BOOL);
    v->b = 1;
    return v;
  }
  if (j->end - j->p >= 5 && !memcmp(j->p, "false", 5)) {
    j->p += 5;
    return jv_new(J_BOOL);
  }
  if (j->end - j->p >= 4 && !memcmp(j->p, "null", 4)) {
    j->p += 4;
    return jv_new(J_NULL);
  }
  {
    const char *st = j->p;
    char buf[64];
    size_t L;
    while (j->p < j->end && *j->p && strchr("+-0123456789.eE", *j->p))
      j->p++;
    L = (size_t)(j->p - st);
    if (L == 0 || L >= sizeof buf) {
      j->err = 1;
      return NULL;
    }
    memcpy(buf, st, L);
    buf[L] = '\0';
    v = jv_new(J_NUM);
    v->num = strtod(buf, NULL);
    return v;
  }
}
static JV *jp_parse(const char *s, size_t n) {
  JP j;
  JV *v;
  j.p = s;
  j.end = s + n;
  j.err = 0;
  v = jp_value(&j, 0);
  if (j.err) {
    jv_free(v);
    return NULL;
  }
  return v;
}

static void jw_str(Buf *b, const char *s) {
  bputc(b, '"');
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') {
      bputc(b, '\\');
      bputc(b, (char)c);
    } else if (c == '\n') {
      bputs(b, "\\n");
    } else if (c == '\r') {
      bputs(b, "\\r");
    } else if (c == '\t') {
      bputs(b, "\\t");
    } else if (c < 0x20) {
      bfmt(b, "\\u%04x", (unsigned)c);
    } else {
      bputc(b, (char)c);
    }
  }
  bputc(b, '"');
}
static void jw_id(Buf *b, const JV *id) {
  if (id && id->type == J_NUM)
    bfmt(b, "%.0f", id->num);
  else if (id && id->type == J_STR)
    jw_str(b, id->str);
  else
    bputs(b, "null");
}

static void lsp_send(const char *body, size_t n) {
  fprintf(stdout, "Content-Length: %lu\r\n\r\n", (unsigned long)n);
  fwrite(body, 1, n, stdout);
  fflush(stdout);
}
static void lsp_reply(const JV *id, const char *result) {
  Buf b = {0};
  bputs(&b, "{\"jsonrpc\":\"2.0\",\"id\":");
  jw_id(&b, id);
  bputs(&b, ",\"result\":");
  bputs(&b, result);
  bputc(&b, '}');
  lsp_send(b.p, b.n);
  free(b.p);
}
static void lsp_error(const JV *id, int code, const char *msg) {
  Buf b = {0};
  bputs(&b, "{\"jsonrpc\":\"2.0\",\"id\":");
  jw_id(&b, id);
  bfmt(&b, ",\"error\":{\"code\":%d,\"message\":", code);
  jw_str(&b, msg);
  bputs(&b, "}}");
  lsp_send(b.p, b.n);
  free(b.p);
}

static int ci_prefix(const char *s, const char *pre) {
  for (; *pre; pre++, s++)
    if (tolower((unsigned char)*s) != *pre)
      return 0;
  return 1;
}
/* one message: headers, a blank line, then Content-Length bytes */
static char *lsp_recv(size_t *len) {
  char line[256];
  size_t clen = 0, k;
  int c, any = 0;
  char *body;
  for (;;) {
    k = 0;
    while ((c = getchar()) != EOF && c != '\n') {
      any = 1;
      if (k < sizeof line - 1)
        line[k++] = (char)c;
    }
    if (c == EOF && !any)
      return NULL;
    any = 0;
    if (k > 0 && line[k - 1] == '\r')
      k--;
    line[k] = '\0';
    if (k == 0)
      break;
    if (k > 15 && ci_prefix(line, "content-length:"))
      clen = (size_t)strtoul(line + 15, NULL, 10);
  }
  body = xrealloc(NULL, clen + 1);
  if (fread(body, 1, clen, stdin) != clen) {
    free(body);
    return NULL;
  }
  body[clen] = '\0';
  *len = clen;
  return body;
}

/* file:// URIs with percent-encoding */
static char *uri_to_path(const char *uri) {
  Buf b = {0};
  const char *p = uri;
  if (!strncmp(p, "file://", 7))
    p += 7;
  while (*p) {
    if (p[0] == '%' && p[1] && p[2] && hexval((unsigned char)p[1]) >= 0 &&
        hexval((unsigned char)p[2]) >= 0) {
      bputc(&b, (char)(hexval((unsigned char)p[1]) * 16 + hexval((unsigned char)p[2])));
      p += 3;
    } else {
      bputc(&b, *p++);
    }
  }
  if (!b.p)
    return xstrdup("");
  /* file:///C:/x decodes to /C:/x, which is C:/x */
  if (b.p[0] == '/' && isalpha((unsigned char)b.p[1]) && b.p[2] == ':')
    memmove(b.p, b.p + 1, strlen(b.p));
  return b.p;
}
static char *path_to_uri(const char *path) {
  Buf b = {0};
  const char *p;
  bputs(&b, "file://");
  if (isalpha((unsigned char)path[0]) && path[1] == ':')
    bputc(&b, '/');
  for (p = path; *p; p++) {
    unsigned char c = (unsigned char)*p;
    if (isalnum(c) || strchr("-._~/", c))
      bputc(&b, (char)c);
    else
      bfmt(&b, "%%%02X", (unsigned)c);
  }
  return b.p ? b.p : xstrdup("file://");
}

typedef struct {
  char *path;
  char *text;
  size_t len;
} Doc;
typedef struct {
  Doc *docs;
  size_t ndocs, cdocs;
  char *root, *out;
  char **files;
  size_t nfiles, cfiles;
  int shutdown;
  int out_given, td_given; /* set from the command line */
} Lsp;

static Doc *lsp_doc(const Lsp *L, const char *path) {
  size_t i;
  for (i = 0; i < L->ndocs; i++)
    if (!strcmp(L->docs[i].path, path))
      return &L->docs[i];
  return NULL;
}
static int has_c_suffix(const char *p) {
  size_t n = strlen(p);
  return n > 2 && !strcmp(p + n - 2, ".c");
}
static int lsp_has_file(const Lsp *L, const char *path) {
  size_t i;
  for (i = 0; i < L->nfiles; i++)
    if (!strcmp(L->files[i], path))
      return 1;
  return 0;
}
/* text of a file as the editor has it: the unsaved buffer if open, else the disk */
static char *lsp_text(const Lsp *L, const char *path, size_t *len) {
  Doc *d = lsp_doc(L, path);
  *len = 0;
  if (d) {
    *len = d->len;
    return xstrndup(d->text, d->len);
  }
  return slurp(path, len);
}
static void lsp_set_doc(Lsp *L, const char *path, const char *text, size_t len) {
  Doc *d = lsp_doc(L, path);
  if (!d) {
    if (L->ndocs >= L->cdocs) {
      L->cdocs = L->cdocs ? L->cdocs * 2 : 8;
      L->docs = xrealloc(L->docs, L->cdocs * sizeof *L->docs);
    }
    d = &L->docs[L->ndocs++];
    d->path = xstrdup(path);
    d->text = NULL;
  }
  free(d->text);
  d->text = xstrndup(text, len);
  d->len = len;
  if (has_c_suffix(path) && !lsp_has_file(L, path))
    PUSH(L->files, L->nfiles, L->cfiles, xstrdup(path));
}
static void lsp_drop_doc(Lsp *L, const char *path) {
  size_t i;
  for (i = 0; i < L->ndocs; i++)
    if (!strcmp(L->docs[i].path, path)) {
      free(L->docs[i].path);
      free(L->docs[i].text);
      L->docs[i] = L->docs[--L->ndocs];
      return;
    }
}

/* the header and its symbol table, from the unsaved buffers */
static void write_symbols(const Mod *ms, size_t n, const char *out) {
  Buf b = {0};
  size_t i, k;
  char *path = xrealloc(NULL, strlen(out) + 9);
  FILE *f;
  for (i = 0; i < n; i++)
    for (k = 0; k < ms[i].nit; k++) {
      const Item *it = &ms[i].it[k];
      if (it->priv || it->oline <= 0 || (it->kind != I_BODY && it->kind != I_MACRO))
        continue;
      if (it->def1)
        bfmt(&b, "%s\t%s\t%d\n", it->def1, it->ofile, it->oline);
      if (it->def2 && (!it->def1 || strcmp(it->def1, it->def2)))
        bfmt(&b, "%s\t%s\t%d\n", it->def2, it->ofile, it->oline);
      if (it->name)
        bfmt(&b, "%s\t%s\t%d\n", it->name, it->ofile, it->oline);
    }
  snprintf(path, strlen(out) + 9, "%s.symbols", out);
  f = fopen(path, "wb");
  if (f) {
    if (b.n)
      fwrite(b.p, 1, b.n, f);
    fclose(f);
  }
  free(path);
  free(b.p);
}

static int lsp_build(Lsp *L) {
  Mod *ms = NULL;
  size_t n = 0, c = 0, i;
  for (i = 0; i < L->nfiles; i++) {
    size_t len = 0;
    char *text = lsp_text(L, L->files[i], &len);
    Mod m;
    if (!text)
      die("cannot read", L->files[i]);
    if (is_generated(text, len)) {
      free(text);
      continue;
    }
    m = load_text(L->files[i], text, len, L->root);
    PUSH(ms, n, c, m);
  }
  {
    char *gd = gen_dir(L->out);
    expand_templates(&ms, &n, &c, gd, L->root);
    free(gd);
  }
  for (i = 0; i < n; i++)
    preprocess_local(&ms[i]);
  for (i = 0; i < n; i++)
    parse(&ms[i]);
  run_hub(ms, n, L->out);
  write_symbols(ms, n, L->out);
  return 0;
}

#if defined(_WIN32)
/* No fork here: this memory is not freed until the server exits. */
static void lsp_regenerate(Lsp *L) {
  volatile int ok = 0;
  if (setjmp(g_fail_jb) == 0) {
    g_fail_armed = 1;
    lsp_build(L);
    ok = 1;
  }
  g_fail_armed = 0;
  if (!ok)
    fprintf(stderr, "automod: header generation failed\n");
}
#else
static void lsp_regenerate(Lsp *L) {
  pid_t pid;
  int status = 0;
  pid = fork();
  if (pid < 0) {
    fprintf(stderr, "automod: fork failed\n");
    return;
  }
  if (pid == 0)
    _exit(lsp_build(L));
  if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
    fprintf(stderr, "automod: header generation failed\n");
}
#endif

/* first symbol named `name`, preferring one declared in file `from` */
static int lsp_lookup(const Lsp *L, const char *name, const char *from, char **file,
                      int *line) {
  size_t len = 0, i, ls = 0, nl = strlen(name);
  char *path = xrealloc(NULL, strlen(L->out) + 9), *text;
  int have_any = 0, have_here = 0;
  char *any_file = NULL, *here_file = NULL;
  int any_line = 0, here_line = 0;
  snprintf(path, strlen(L->out) + 9, "%s.symbols", L->out);
  text = slurp(path, &len);
  free(path);
  if (!text)
    return 0;
  for (i = 0; i <= len && !have_here; i++) {
    if (i == len || text[i] == '\n') {
      const char *a = text + ls, *e = text + i, *t1, *t2;
      t1 = (const char *)memchr(a, '\t', (size_t)(e - a));
      t2 = t1 ? (const char *)memchr(t1 + 1, '\t', (size_t)(e - t1 - 1)) : NULL;
      if (t1 && t2 && (size_t)(t1 - a) == nl && !memcmp(a, name, nl)) {
        char *f = xstrndup(t1 + 1, (size_t)(t2 - t1 - 1));
        int ln = atoi(t2 + 1);
        if (!strcmp(f, from)) {
          have_here = 1;
          here_file = f;
          here_line = ln;
        } else if (!have_any) {
          have_any = 1;
          any_file = f;
          any_line = ln;
        } else {
          free(f);
        }
      }
      ls = i + 1;
    }
  }
  free(text);
  if (have_here) {
    *file = here_file;
    *line = here_line;
    free(any_file);
    return 1;
  }
  if (have_any) {
    *file = any_file;
    *line = any_line;
    return 1;
  }
  return 0;
}

/* start and length of 0-based line `line` */
static int line_span(const char *t, size_t n, int line, const char **ls, size_t *ll) {
  size_t i, st = 0;
  int cur = 0;
  for (i = 0; i <= n; i++) {
    if (i == n || t[i] == '\n') {
      if (cur == line) {
        *ls = t + st;
        *ll = i - st;
        return 1;
      }
      cur++;
      st = i + 1;
    }
  }
  return 0;
}
static char *ident_at(const char *t, size_t n, int line, int ch) {
  const char *ls;
  size_t ll, s, e;
  if (ch < 0 || !line_span(t, n, line, &ls, &ll) || (size_t)ch > ll)
    return NULL;
  s = (size_t)ch;
  e = (size_t)ch;
  while (s > 0 && idchar((unsigned char)ls[s - 1]))
    s--;
  while (e < ll && idchar((unsigned char)ls[e]))
    e++;
  if (s == e || !idstart((unsigned char)ls[s]))
    return NULL;
  return xstrndup(ls + s, e - s);
}
static int name_col(const char *t, size_t n, int line, const char *name) {
  const char *ls;
  size_t ll, nl = strlen(name), k;
  if (!line_span(t, n, line, &ls, &ll))
    return 0;
  for (k = 0; k + nl <= ll; k++)
    if (!memcmp(ls + k, name, nl) && (k == 0 || !idchar((unsigned char)ls[k - 1])) &&
        (k + nl == ll || !idchar((unsigned char)ls[k + nl])))
      return (int)k;
  return 0;
}

static void lsp_definition(const Lsp *L, const JV *id, const JV *params) {
  const char *uri = jv_strv(jv_get(jv_get(params, "textDocument"), "uri"));
  const JV *pos = jv_get(params, "position");
  const JV *lv = jv_get(pos, "line"), *cv = jv_get(pos, "character");
  char *path, *text = NULL, *name = NULL, *tfile = NULL, *ttext;
  size_t len = 0, tlen = 0;
  int tline = 0;
  Buf r = {0};
  if (!uri || !lv || !cv || lv->type != J_NUM || cv->type != J_NUM) {
    lsp_reply(id, "null");
    return;
  }
  path = uri_to_path(uri);
  text = lsp_text(L, path, &len);
  name = text ? ident_at(text, len, (int)lv->num, (int)cv->num) : NULL;
  if (!name || !lsp_lookup(L, name, path, &tfile, &tline)) {
    lsp_reply(id, "null");
    return;
  }
  ttext = lsp_text(L, tfile, &tlen);
  {
    int col = ttext ? name_col(ttext, tlen, tline - 1, name) : 0;
    char *turi = path_to_uri(tfile);
    bputs(&r, "{\"uri\":");
    jw_str(&r, turi);
    bfmt(&r,
         ",\"range\":{\"start\":{\"line\":%d,\"character\":%d},"
         "\"end\":{\"line\":%d,\"character\":%d}}}",
         tline - 1, col, tline - 1, col + (int)strlen(name));
    lsp_reply(id, r.p);
    free(turi);
  }
  free(r.p);
  free(name);
  free(tfile);
  free(ttext);
  free(text);
  free(path);
}

#if defined(_WIN32)
static void scan_c(const char *dir, char ***files, size_t *n, size_t *c) {
  struct _finddata_t fd;
  intptr_t h;
  char *pat = join(dir, "*");
  h = _findfirst(pat, &fd);
  free(pat);
  if (h == -1)
    return;
  do {
    char *p;
    if (fd.name[0] == '.')
      continue;
    p = join(dir, fd.name);
    if (fd.attrib & _A_SUBDIR) {
      scan_c(p, files, n, c);
      free(p);
    } else if (has_c_suffix(p)) {
      PUSH(*files, *n, *c, p);
    } else {
      free(p);
    }
  } while (_findnext(h, &fd) == 0);
  _findclose(h);
}
#else
static void scan_c(const char *dir, char ***files, size_t *n, size_t *c) {
  DIR *d = opendir(dir);
  struct dirent *e;
  if (!d)
    return;
  while ((e = readdir(d)) != NULL) {
    char *p;
    struct stat st;
    if (e->d_name[0] == '.')
      continue;
    p = join(dir, e->d_name);
    if (stat(p, &st) == 0 && S_ISDIR(st.st_mode)) {
      scan_c(p, files, n, c);
      free(p);
    } else if (stat(p, &st) == 0 && S_ISREG(st.st_mode) && has_c_suffix(p)) {
      PUSH(*files, *n, *c, p);
    } else {
      free(p);
    }
  }
  closedir(d);
}
#endif

/* automod.conf: one key=value per line; # starts a comment.
 * keys: out, typedefs. Options given on the command line win over the file. */
static char *conf_trim(const char *s, size_t n) {
  size_t a = 0;
  while (a < n && isspace((unsigned char)s[a]))
    a++;
  while (n > a && isspace((unsigned char)s[n - 1]))
    n--;
  return xstrndup(s + a, n - a);
}
/* Reads automod.conf in dir. Returns its out value (malloc'd), or NULL. */
static char *load_conf(const char *dir, int out_given, int td_given) {
  char *path = join(dir, "automod.conf");
  size_t len = 0, i, ls = 0;
  char *text = slurp(path, &len), *out = NULL;
  free(path);
  if (!text)
    return NULL;
  for (i = 0; i <= len; i++) {
    if (i == len || text[i] == '\n') {
      size_t e = i;
      char *line, *eq, *key, *val;
      size_t k;
      for (k = ls; k < i; k++)
        if (text[k] == '#') {
          e = k;
          break;
        }
      line = conf_trim(text + ls, e - ls);
      ls = i + 1;
      if (!line[0]) {
        free(line);
        continue;
      }
      eq = strchr(line, '=');
      if (!eq) {
        fprintf(stderr, "automod: automod.conf: expected key=value: %s\n", line);
        free(line);
        continue;
      }
      key = conf_trim(line, (size_t)(eq - line));
      val = conf_trim(eq + 1, strlen(eq + 1));
      if (!strcmp(key, "out")) {
        if (!out_given) {
          free(out);
          out = val;
          val = NULL;
        }
      } else if (!strcmp(key, "typedefs")) {
        if (!td_given) {
          if (!strcmp(val, "expand"))
            g_typedefs = TD_EXPAND;
          else if (!strcmp(val, "c11"))
            g_typedefs = TD_C11;
          else if (!strcmp(val, "forbid"))
            g_typedefs = TD_FORBID;
          else
            fprintf(stderr, "automod: automod.conf: bad typedefs value: %s\n", val);
        }
      } else {
        fprintf(stderr, "automod: automod.conf: unknown key: %s\n", key);
      }
      free(key);
      free(val);
      free(line);
    }
  }
  free(text);
  return out;
}

static char *abs_path(const char *root, const char *rel) {
  if (rel[0] == '/' || (isalpha((unsigned char)rel[0]) && rel[1] == ':'))
    return normpath(rel);
  return normpath(join(root, rel));
}

static void lsp_dispatch(Lsp *L, const char *method, const JV *id, const JV *params) {
  if (!method) {
    if (id)
      lsp_error(id, -32600, "invalid request");
    return;
  }
  if (!strcmp(method, "initialize")) {
    const char *ru = jv_strv(jv_get(params, "rootUri"));
    const char *rp = jv_strv(jv_get(params, "rootPath"));
    size_t k;
    char *sl;
    L->root = ru ? uri_to_path(ru) : (rp ? xstrdup(rp) : xstrdup("."));
    L->root = normpath(L->root);
    {
      char *co = load_conf(L->root, L->out_given, L->td_given);
      if (co)
        L->out = co;
    }
    L->out = abs_path(L->root, L->out ? L->out : ".cmod/mod.h");
    sl = strrchr(L->out, '/');
    g_hub = sl ? sl + 1 : L->out;
    if (L->nfiles == 0)
      scan_c(L->root, &L->files, &L->nfiles, &L->cfiles);
    for (k = 0; k < L->nfiles; k++)
      L->files[k] = abs_path(L->root, L->files[k]);
    lsp_reply(id,
              "{\"capabilities\":{\"textDocumentSync\":{\"openClose\":true,\"change\":1},"
              "\"definitionProvider\":true},\"serverInfo\":{\"name\":\"automod\"}}");
    return;
  }
  if (!strcmp(method, "initialized")) {
    lsp_regenerate(L);
    return;
  }
  if (!strcmp(method, "shutdown")) {
    L->shutdown = 1;
    lsp_reply(id, "null");
    return;
  }
  if (!strcmp(method, "exit")) {
    exit(L->shutdown ? 0 : 1);
  }
  if (!strcmp(method, "textDocument/didOpen") || !strcmp(method, "textDocument/didChange")) {
    const JV *td = jv_get(params, "textDocument");
    const char *uri = jv_strv(jv_get(td, "uri")), *text = NULL;
    char *path;
    if (!strcmp(method, "textDocument/didOpen")) {
      text = jv_strv(jv_get(td, "text"));
    } else {
      const JV *ch = jv_get(params, "contentChanges");
      if (ch && ch->type == J_ARR && ch->n)
        text = jv_strv(jv_get(ch->items[ch->n - 1], "text"));
    }
    if (!uri || !text)
      return;
    path = uri_to_path(uri);
    lsp_set_doc(L, path, text, strlen(text));
    free(path);
    lsp_regenerate(L);
    return;
  }
  if (!strcmp(method, "textDocument/didClose")) {
    const char *uri = jv_strv(jv_get(jv_get(params, "textDocument"), "uri"));
    char *path;
    if (!uri)
      return;
    path = uri_to_path(uri);
    lsp_drop_doc(L, path);
    free(path);
    lsp_regenerate(L);
    return;
  }
  if (!strcmp(method, "textDocument/definition")) {
    lsp_definition(L, id, params);
    return;
  }
  if (id)
    lsp_error(id, -32601, "method not found");
}

static int lsp_main(int argc, char **argv) {
  Lsp L;
  int i;
  memset(&L, 0, sizeof L);
  g_lsp = 1;
#if defined(_WIN32)
  _setmode(_fileno(stdin), _O_BINARY);
  _setmode(_fileno(stdout), _O_BINARY);
#endif
  for (i = 2; i < argc; i++) {
    if (!strcmp(argv[i], "-o") && i + 1 < argc) {
      L.out = argv[++i];
      L.out_given = 1;
    } else if (!strncmp(argv[i], "--typedefs=", 11)) {
      L.td_given = 1;
      const char *v = argv[i] + 11;
      if (!strcmp(v, "expand"))
        g_typedefs = TD_EXPAND;
      else if (!strcmp(v, "c11"))
        g_typedefs = TD_C11;
      else if (!strcmp(v, "forbid"))
        g_typedefs = TD_FORBID;
      else
        usage();
    } else if (argv[i][0] == '-')
      usage();
    else
      PUSH(L.files, L.nfiles, L.cfiles, argv[i]);
  }
  for (;;) {
    size_t len = 0;
    char *body = lsp_recv(&len);
    JV *msg;
    if (!body)
      break;
    msg = jp_parse(body, len);
    free(body);
    if (msg && msg->type == J_OBJ)
      lsp_dispatch(&L, jv_strv(jv_get(msg, "method")), jv_get(msg, "id"),
                   jv_get(msg, "params"));
    jv_free(msg);
  }
  return L.shutdown ? 0 : 1;
}

static void print_usage(FILE *f) {
  fputs(
      "usage: automod hub   [-o .cmod/mod.h] [-m module] [-i import] [--typedefs=expand|c11|forbid]\n"
      "                     [--cpp=local|cc] [--cpp-flags=STRING] files...\n"
      "       automod gen   [-r root] [-o outdir] files...\n"
      "       automod print file.c\n"
      "       automod link  [-r root] [-e ext] entry.c files...\n"
      "       automod lsp   [-o mod.h] [files...]\n",
      f);
}

static void usage(void) {
  print_usage(stderr);
  exit(2);
}

int main(int argc, char **argv) {
  const char *cmd, *root = "", *out = NULL, *ext = NULL;
  if (argc == 2 && (!strcmp(argv[1], "help") || !strcmp(argv[1], "--help") ||
                    !strcmp(argv[1], "-h"))) {
    print_usage(stdout);
    return 0;
  }
  int i = 2, td_given = 0;
  size_t n = 0, c = 0, k;
  Mod *ms = NULL;
  char *nroot, *conf_out;
  if (argc < 2)
    usage();
  cmd = argv[1];
  if (!strcmp(cmd, "lsp"))
    return lsp_main(argc, argv);
  if (argc < 3)
    usage();
  for (; i < argc && argv[i][0] == '-' && argv[i][1];) {
    if (!strncmp(argv[i], "--cpp=", 6)) {
      const char *v = argv[i] + 6;
      if (!strcmp(v, "local"))
        g_cpp = CPP_LOCAL;
      else if (!strcmp(v, "cc"))
        g_cpp = CPP_CC;
      else
        usage();
      i++;
      continue;
    }
    if (!strncmp(argv[i], "--cpp-flags=", 12)) {
      g_cppflags = argv[i] + 12;
      i++;
      continue;
    }
    if (!strncmp(argv[i], "--typedefs=", 11)) {
      const char *v = argv[i] + 11;
      td_given = 1;
      if (!strcmp(v, "expand"))
        g_typedefs = TD_EXPAND;
      else if (!strcmp(v, "c11"))
        g_typedefs = TD_C11;
      else if (!strcmp(v, "forbid"))
        g_typedefs = TD_FORBID;
      else
        usage();
      i++;
      continue;
    }
    if (i + 1 >= argc)
      usage();
    if (argv[i][1] == 'r')
      root = argv[i + 1];
    else if (argv[i][1] == 'o')
      out = argv[i + 1];
    else if (argv[i][1] == 'e')
      ext = argv[i + 1];
    else if (argv[i][1] == 'm')
      g_mname = argv[i + 1];
    else if (argv[i][1] == 'i')
      g_iname = argv[i + 1];
    else
      usage();
    i += 2;
  }
  if (i >= argc)
    usage();
  conf_out = load_conf(".", out != NULL, td_given);
  if (!out && !strcmp(cmd, "hub"))
    out = conf_out;
  else
    free(conf_out);
  if (!strcmp(cmd, "hub")) {
    const char *sl;
    out = normpath(out ? out : ".cmod/mod.h");
    sl = strrchr(out, '/');
    g_hub = sl ? sl + 1 : out;
  } else if (!out)
    out = ".cmod";
  nroot = normpath(root);
  for (; i < argc; i++) { /* skip duplicates (entry file also in the glob) */
    char *np = normpath(argv[i]);
    int dup = 0;
    for (k = 0; k < n; k++)
      if (!strcmp(ms[k].path, np))
        dup = 1;
    free(np);
    if (!dup) {
      Mod m = load(argv[i], nroot);
      if (is_generated(m.src, m.srclen)) {
        fprintf(stderr, "automod: skipping %s: generated by automod\n", argv[i]);
        continue;
      }
      PUSH(ms, n, c, m);
    }
  }

  if (!strcmp(cmd, "hub")) {
    char *gd = gen_dir(out);
    expand_templates(&ms, &n, &c, gd, nroot);
    free(gd);
  } else
    reject_templates(ms, n);
  if (g_cpp == CPP_CC) {
    const char *hubdir = !strcmp(cmd, "hub") ? dirof(out) : "";
    /* An old header next to the sources would be read by the scan, so an empty
     * placeholder replaces it first; the real header is written after the scan. */
    if (!strcmp(cmd, "hub")) {
      FILE *hf = fopen(out, "w");
      if (hf) {
        fputs("/* placeholder until automod hub writes this file */\n", hf);
        fclose(hf);
      }
    }
    preprocess_cc(ms, n, *hubdir ? hubdir : ".");
  } else {
    for (k = 0; k < n; k++)
      preprocess_local(&ms[k]);
  }
  for (k = 0; k < n; k++)
    parse(&ms[k]);

  if (!strcmp(cmd, "print")) {
    Buf o = {0};
    render(ms, n, &ms[0], &o);
    fwrite(o.p, 1, o.n, stdout);
    if (!gen_hdr(&ms[0]))
      fprintf(stderr,
              "automod: note: gen would skip %s (own header or no exports)\n",
              ms[0].path);
  } else if (!strcmp(cmd, "hub")) {
    run_hub(ms, n, out);
  } else if (!strcmp(cmd, "gen")) {
    Buf d = {0};
    for (k = 0; k < n; k++) {
      Buf o = {0};
      char *path;
      if (!gen_hdr(&ms[k]))
        continue;
      render(ms, n, &ms[k], &o);
      {
        Buf pb = {0};
        bputs(&pb, out);
        bputc(&pb, '/');
        bputs(&pb, ms[k].rel);
        bputs(&pb, ".h");
        path = pb.p;
      }
      write_if_changed(path, o.p, o.n);
      free(path);
      free(o.p);
    }
    emit_deps(ms, n, out, &d);
    { /* always rewritten: its mtime is the "up to date" stamp for make */
      Buf pb = {0};
      FILE *f;
      bputs(&pb, out);
      bputs(&pb, "/deps.mk");
      mkdirs(pb.p);
      f = fopen(pb.p, "wb");
      if (!f)
        die("cannot write", pb.p);
      fwrite(d.p, 1, d.n, f);
      fclose(f);
    }
  } else if (!strcmp(cmd, "link")) {
    size_t *q = xrealloc(NULL, n * sizeof *q), qh = 0, qt = 0;
    char *seen = calloc(n, 1);
    if (!seen)
      die("out of memory", NULL);
    q[qt++] = 0;
    seen[0] = 1;
    while (qh < qt) {
      const Mod *m = &ms[q[qh++]];
      char *p = ext ? strip_ext(m->path) : xstrdup(m->path);
      if (qh > 1)
        fputc(' ', stdout);
      fputs(p, stdout);
      if (ext)
        fputs(ext, stdout);
      free(p);
      if (m->modname) { /* explicit module graph: same module + imported modules
                         */
        size_t j, x;
        for (j = 0; j < n; j++) {
          int want = ms[j].modname && !strcmp(ms[j].modname, m->modname);
          for (x = 0; x < m->nimp && ms[j].modname && !want; x++)
            want = !strcmp(ms[j].modname, m->imp[x]);
          if (want && !seen[j]) {
            seen[j] = 1;
            q[qt++] = j;
          }
        }
      }
      for (k = 0; k < m->ninc; k++) {
        int j;
        if (!m->inc[k].quoted)
          continue;
        j = find_mod(ms, n, m, m->inc[k].name);
        if (j >= 0 && !seen[j]) {
          seen[j] = 1;
          q[qt++] = (size_t)j;
        }
      }
    }
    fputc('\n', stdout);
  } else
    usage();
  return 0;
}
