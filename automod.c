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
 *   automod hub   [-o .cmod/module.h] files...     ONE module.h, see "Hub mode"
 *   automod gen   [-r root] [-o outdir] files...   headers + outdir/deps.mk
 *   automod print file.c                           show the header on stdout
 *   automod link  [-r root] [-e ext] entry.c files...
 *                                               modules reachable from entry
 *
 * Hub mode
 *   Each file says what it is, then includes the generated hub:
 *       #define module net
 *       #define import (core, log)
 *       #include "module.h"
 *   module.h picks, via #if on token-pasted macros, the declarations of the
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
#if defined(_WIN32)
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#include <sys/types.h>
#define MKDIR(p) mkdir((p), 0777)
#endif

/* ---------- small utilities ---------- */

static void die(const char *m, const char *a) {
  fprintf(stderr, "automod: %s%s%s\n", m, a ? ": " : "", a ? a : "");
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

static char *normpath(const char *p) {
  size_t L = strlen(p), nseg = 0, base,
         *st = xrealloc(NULL, (L + 1) * sizeof *st);
  char *out = xrealloc(NULL, L + 2), *w = out;
  const char *s = p;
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

static Tok *lex(const char *s, size_t n, size_t *cnt) {
  Tok *v = NULL;
  size_t nv = 0, cv = 0, i = 0, j;
  int ws = 0, bol = 1, flag = F_NONE;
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

enum { I_INC = 1, I_BODY };
typedef struct {
  int kind, priv, is_type, is_td, is_agg;
  char *text, *inc;
  char *tag;  /* "struct X" / "union X" / "enum X" when this item defines it */
  char *def1; /* tag name X, if any */
  char *def2; /* typedef name, if any */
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
} Mod;

static const char *g_mname = "module", *g_iname = "import", *g_hub = "module.h";

enum { TD_EXPAND, TD_C11, TD_FORBID };
static int g_typedefs = TD_EXPAND;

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
static void add_item(Mod *m, int kind, const CS *cs, const char *s, size_t n) {
  Buf o = {0};
  Item it;
  int k;
  for (k = 0; k < cs->n; k++)
    bput(&o, cs->c[k].p, cs->c[k].n);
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
  add_item(m, I_BODY, cs, o.p, o.n);
  m->it[m->nit - 1].priv = t[a].flag == F_PRIV;
  free(o.p);
}

static void fail_at(const Mod *m, size_t off, const char *msg) {
  int line = 1;
  size_t i;
  for (i = 0; i < off && m->src[i]; i++)
    if (m->src[i] == '\n')
      line++;
  fprintf(stderr, "automod: %s:%d: %s\n", m->path, line, msg);
  exit(1);
}

static void check_typedef(const Mod *m, const Tok *t, size_t a, size_t semi,
                          int is_agg) {
  if (g_typedefs == TD_FORBID)
    fail_at(m, t[a].off, "typedef not allowed (--typedefs=forbid)");
  if (g_typedefs != TD_EXPAND)
    return;
  if (is_agg)
    fail_at(m, t[a].off,
            "typedef of a struct/union/enum body: write `struct X {...};` and use X, "
            "the typedef is generated (or use --typedefs=c11)");
  if (semi - a >= 3 && (tis(&t[a + 1], "struct") || tis(&t[a + 1], "union") ||
                        tis(&t[a + 1], "enum")) &&
      t[a + 2].kind == T_ID && t[semi - 1].kind == T_ID &&
      t[semi - 1].len == t[a + 2].len &&
      !memcmp(t[semi - 1].s, t[a + 2].s, t[a + 2].len))
    fail_at(m, t[a].off, "typedef repeats the generated typedef of this struct tag");
}

/* Records `typedef <type> NAME;` so NAME can be expanded in public signatures. */
static void record_alias(Mod *m, const Tok *t, size_t a, size_t semi) {
  Alias al;
  size_t k;
  if (semi - a < 3)
    return;
  if (t[semi - 1].kind == T_ID) {
    const char *s = m->src + t[a + 1].off;
    size_t n = t[semi - 1].off - t[a + 1].off;
    while (n && isspace((unsigned char)s[n - 1]))
      n--;
    al.name = xstrndup(t[semi - 1].s, t[semi - 1].len);
    al.text = xstrndup(s, n);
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
    add_item(m, I_BODY, cs, m->src + t[a].off, t[semi].off + 1 - t[a].off);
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
  add_item(m, I_BODY, cs, o.p, o.n);
  m->it[m->nit - 1].priv = t[a].flag == F_PRIV;
  free(o.p);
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
      add_item(m, I_INC, cs, k->s, k->len);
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
      if (r > s2 && !m->modname)
        m->modname = xstrndup(s2, (size_t)(r - s2));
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
        } else if (r < e && *r != ')')
          r++;
      }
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
    } else if (k->flag == F_PRIV) {
      /* Only explicitly private defines are copied; auto-exporting public
       * defines can interfere with hub activation macros. */
      add_item(m, I_BODY, cs, k->s, k->len);
      m->it[m->nit - 1].priv = 1;
    }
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
    if (k->kind == T_PP) {
      if (brc == 0) {
        if (start != (size_t)-1)
          taint = 1;
        pp_handle(m, &cs, k);
      }
      continue;
    }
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

/* ---------- loading, resolution ---------- */

static Mod load(const char *file, const char *root) {
  Mod m;
  size_t n, rl = strlen(root);
  char *src = slurp(file, &n);
  memset(&m, 0, sizeof m);
  if (!src)
    die("cannot read", file);
  m.path = normpath(file);
  m.src = src;
  m.srclen = n;
  m.noext = strip_ext(m.path);
  m.rel = xstrdup((rl && !strncmp(m.noext, root, rl) && m.noext[rl] == '/')
                      ? m.noext + rl + 1
                      : m.noext);
  m.tok = lex(src, n, &m.ntok);
  parse(&m);
  return m;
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

/* ---------- hub mode: one module.h, selected by "#define module X" ----------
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
  bputs(&h, "#endif\n");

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
      bfmt(&h,
           "#if CMOD_EQ(%s, %s) || CMOD_HAS(%s, %s)\n#ifndef "
           "CMOD_PUB_%s\n#define CMOD_PUB_%s\n",
           g_mname, M, M, g_iname, M, M);
      bputs(&h, pub.p);
      bputs(&h, "#endif\n#endif\n");
      bfmt(&sp, "%s/mods/%s.pub.sig", dir, M);
      write_str(sp.p, &pub);
      free(sp.p);
      free(pub.p);
    }
    free(gl);
    free(gh);
    free(ord);
    free(state);
  }
  bfmt(&h,
       "#undef %s\n#undef %s\n#ifdef CMOD_AUTO_IMPORT\n#undef "
       "CMOD_AUTO_IMPORT\n#endif\n"
       "#define CMOD_HUB_SEEN\n#elif !defined(CMOD_HUB_SEEN)\n"
       "#error \"automod: #define %s <name> before including %s\"\n#endif\n"
       "#if defined(__GNUC__)\n#pragma GCC diagnostic pop\n#endif\n",
       g_mname, g_iname, g_mname, g_hub);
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
  {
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

static void usage(void) {
  fputs(
      "usage: automod hub   [-o .cmod/module.h] [-m module] [-i import] [--typedefs=expand|c11|forbid] files...\n"
      "       automod gen   [-r root] [-o outdir] files...\n"
      "       automod print file.c\n"
      "       automod link  [-r root] [-e ext] entry.c files...\n",
      stderr);
  exit(2);
}

int main(int argc, char **argv) {
  const char *cmd, *root = "", *out = NULL, *ext = NULL;
  int i = 2;
  size_t n = 0, c = 0, k;
  Mod *ms = NULL;
  char *nroot;
  if (argc < 2)
    usage();
  cmd = argv[1];
  if (!strcmp(cmd, "lsp")) {
    fprintf(stderr, "automod lsp: stub - LSP server not implemented yet\n");
    return 2;
  }
  if (argc < 3)
    usage();
  for (; i < argc && argv[i][0] == '-' && argv[i][1];) {
    if (!strncmp(argv[i], "--typedefs=", 11)) {
      const char *v = argv[i] + 11;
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
  if (!strcmp(cmd, "hub")) {
    const char *sl;
    out = normpath(out ? out : ".cmod/module.h");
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
      PUSH(ms, n, c, m);
    }
  }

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
