/*
 * automod.c - a module system for C, in one file.
 *
 * Project:  https://github.com/elias-michaias/c-automod
 * Build:    cc -std=c99 -O2 -o automod automod.c
 *
 * What it does
 *   Each .c file is a module. It names its module and the modules it imports, then
 *   includes "mod.h":
 *
 *       #define module net
 *       #define import (core, log)
 *       #include "mod.h"
 *
 *   `automod hub` reads the module files and writes one mod.h that declares what they
 *   export. A file sees its own module and the modules it imports, and nothing else.
 *   There are no prototypes and no per-module headers to keep in sync. Your sources are
 *   not changed.
 *
 * The module language
 *   #define module NAME             this file's module
 *   #define import (A, B)          modules this file uses; package(P) is a vendored package
 *   #define export (A)             imports this module passes on to its importers
 *   #define fileid ID              lets files of one module use each other's types by value
 *   // -- private                 keeps the next declaration out of mod.h
 *   // -- private begin / end     the same, for a region
 *   #define module vec, (T: type)                template; vec(int) is vec_int
 *   #define signature Ordered                    a file declaring what modules must define
 *   #define module IntOrd: Ordered               a module asserting a signature
 *   #define module Set, (O: Ordered): SetS      functor: takes a module that is Ordered
 *   #define IntSet Set(IntOrd)                   names an instance: IntSet_insert, ...
 *
 *   Parameters follow a comma: `vec, (T: type)`. That's the form an editor's preprocessor
 *   reads inside the header's gates.
 *
 * Commands
 *   automod hub  [-o out] [-m mod] [-i import] [--typedefs=expand|c11|forbid]
 *                [--cpp=local|cc] [--cpp-flags=STRING] files...
 *       Writes the header (out, default mod.h), and the build files named by build= in .automod/.
 *       A file that defines no module is skipped with a warning.
 *   automod lsp  [-o out] [files...]
 *       The language server an editor runs. It regenerates the header on every edit.
 *   automod gen  [-r root] [-o outdir] files...
 *       The older layout: one header per module, outdir/<module>.h, and outdir/deps.mk.
 *       Templates aren't supported here.
 *   automod link [-r root] [-e ext] entry.c files...
 *       Prints the object files one entry point needs: its module, and the modules it
 *       imports, transitively. -e sets the extension of the names.
 *   automod print file.c
 *       Prints the header for one file, on stdout.
 *   automod rename -o outdir PREFIX files...
 *       Writes copies of a package's files with every name it declares prefixed, and
 *       outdir/rename.map with each old and new name. The copies differ from the originals
 *       only in identifiers. A name the renamer can't place is an error, and nothing is
 *       written.
 *
 *   -r root   the project root. Module names and include paths are relative to it.
 *   -m, -i    rename the keywords `module` and `import`.
 *   -o out    where the header goes. Overrides out= in automod.conf.
 *
 * Settings
 *   automod.conf in the project folder: key=value per line, # for comments. Keys: out,
 *   typedefs, dispatch, templates, gen, fragments, unity, unity_group, unity_exclude,
 *   build, cc, cflags, and vendor.PREFIX=DIR (one line per package, a package whose renamed
 *   copies the project compiles, see doc/vendor.md). A bad value stops the run. An unknown
 *   key is reported and ignored.
 *   doc/config.md has each key's values and default.
 *
 * Reading this file. Search for the banner, "---------- name ----------":
 *   small utilities      paths                 lexer
 *   module model         parser helpers        preprocessing
 *   loading, resolution  parametric modules    output
 *   hub mode             build files          language server
 *   The parametric section holds templates, signatures, and functors.
 *
 * Limits
 *   This is a lexer with a small parser, not a C compiler. It doesn't handle K&R function
 *   definitions. A module that asserts a signature can't include mod.h: the assertion
 *   reads as a C macro call in a compiled file, and the header's gates then fail. See
 *   doc/language.md for the rest.
 *
 * Build and portability
 *   One compiler command, no dependencies beyond the C library, and no generated code.
 *   The core is C99: the lexer, the hub, the templates, and the build-file writers. Four
 *   parts use POSIX calls on Unix: the directory scan (opendir), --cpp=cc (popen), and the
 *   language server's regeneration child (fork, pipe, waitpid). Each has a Windows branch.
 *   On Windows the server regenerates in its own process.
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
#include <sys/stat.h>
#define MKDIR(p) _mkdir(p)
#define AUTOMOD_POPEN _popen
#define AUTOMOD_PCLOSE _pclose
#define AUTOMOD_QUOTE "\""
#else
#include <sys/stat.h>
#include <sys/types.h>
#include <dirent.h>
#include <fcntl.h>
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
static void automod_bail(void) {
  if (g_fail_armed)
    longjmp(g_fail_jb, 1);
  exit(1);
}

static void die(const char *m, const char *a) {
  fprintf(stderr, "automod: %s%s%s\n", m, a ? ": " : "", a ? a : "");
  if (g_fail_armed)
    longjmp(g_fail_jb, 1);
  automod_bail();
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
/* fragments=on puts each module's text in mods/<name>.h, which the header includes;
 * with fragments=off the text is in the header, and mods/<name>.pub.sig is its signature */
enum { FRAG_OFF, FRAG_ON };
static int g_fragments = FRAG_OFF;


/* build=: the build files to write, a comma-separated list of make, ninja, cmake, json */
enum { BLD_MAKE = 1, BLD_NINJA = 2, BLD_CMAKE = 4, BLD_JSON = 8, BLD_MESON = 16, BLD_JUST = 32 };
static unsigned g_build = BLD_MAKE;
static char *g_cc, *g_cflags; /* the compiler and flags of a ninja rule */

typedef struct {
  char **v;
  size_t n, c;
} Strs;

/* One object of the build: out is compiled from src, after dep (and after the header,
 * which has to exist but doesn't trigger a rebuild). unit marks a unity group. */
typedef struct {
  char *out, *src;
  char **dep;
  size_t ndep, cdep;
  int unit;
  char **member; /* a unity group's module files */
  size_t nmember, cmember;
} Edge;
typedef struct {
  Edge *v;
  size_t n, c;
} Edges;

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
  int *dd = xrealloc(NULL, (L + 1) * sizeof *dd); /* segment i is ".." */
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
    } else if (len == 2 && s[0] == '.' && s[1] == '.' && nseg > 0 && !dd[nseg - 1]) {
      w = out + st[--nseg];
    } else {
      dd[nseg] = len == 2 && s[0] == '.' && s[1] == '.';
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
  free(dd);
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
enum { F_NONE = 0, F_PRIV };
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

/* the length of the line continuation at s[i], a backslash before the line break: 2 for
 * \\ then LF, 3 for \\ then CR LF (a file with Windows line endings), 0 if there's none */
static size_t line_cont(const char *s, size_t n, size_t i) {
  if (s[i] != '\\' || i + 1 >= n)
    return 0;
  if (s[i + 1] == '\n')
    return 2;
  if (s[i + 1] == '\r' && i + 2 < n && s[i + 2] == '\n')
    return 3;
  return 0;
}

static Tok *lex(const char *s, size_t n, size_t *cnt) {
  Tok *v = NULL;
  size_t nv = 0, cv = 0, i = 0, j;
  int ws = 0, bol = 1, flag = F_NONE, region = F_NONE;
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
    if (c == '\\' && line_cont(s, n, i)) {
      i += line_cont(s, n, i);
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
        if (has(s + i, j - i, "-- private begin"))
          region = F_PRIV;
        else if (has(s + i, j - i, "-- private end"))
          region = F_NONE;
        else if (has(s + i, j - i, "-- private"))
          flag = F_PRIV;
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
        if (s[j] == '\\' && line_cont(s, n, j))
          j += line_cont(s, n, j);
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
    t.flag = flag != F_NONE ? flag : region;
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

/* the most modules one #define import can name: the header's membership test has this many slots */
#define CMOD_IMPORT_MAX 32

enum { I_INC = 1, I_BODY, I_MACRO };
/* NAME(T)(params): a template's function whose explicit type arguments are its parameters */
typedef struct {
  char *name;
  char **args;
  size_t nargs;
  size_t file; /* the module that writes the tuple, and the line */
  int line;
  char **canon; /* the C type of each parameter of the copy's function, as the analyzer types it */
  size_t ncanon, ccanon;
} XTup;
static XTup *g_xtup;
/* a manual function of a template, as the expansion reads it: the types pass probes it per owner instance */
typedef struct {
  char *tmpl, *name, *ptext; /* the template, the function, and its parameter list's text */
  char **par, **own;         /* the template's parameters, and the function's own type arguments */
  size_t npar, nown;
  int *dpos;                 /* the positions of the parameters that name the owner or an own argument */
  size_t ndpos;
} MItem;
static MItem *g_mi;
static size_t g_nmi, g_cmi;
static char **g_dnames; /* every dispatch symbol of the templates' functions: NAME_ */
static size_t g_ndn, g_cdn;


#if !defined(_WIN32)
static const char *g_tuples_path; /* the types pass's tuples, read as explicit tuples */
static char *g_tuples_out;        /* in the types pass's child: where it writes them */
static int g_infer;              /* 1 in the types pass's child, 2 while it writes the header it types from */
#endif
/* the macros a template generates for its explicit functions, with the line each is defined on,
 * for the symbol table: a template is not kept after its instances are made */
typedef struct {
  char *name, *path;
  int line;
} XSym;
static XSym *g_xsym;
static size_t g_nxsym, g_cxsym;
/* a template's own type as the editor sees it: its name with the private defaults (#define T int
 * makes vec(T) the type vec_int). The header declares it in the template's own file only. */
typedef struct {
  char *tmpl, *name;
  size_t narg; /* the template's parameters: the editor's macro takes as many */
  int tag;     /* the template declares its own type as a struct, union, or enum */
} TDef;
static TDef *g_tdef;
static size_t g_ntdef, g_ctdef;
/* a template's manual functions, for the editor's view of the template's own file: the declarator
 * option_map(U)(...) names the function, whatever the macro takes */
static TDef *g_mdef;
static size_t g_nmdef, g_cmdef;

static size_t g_nxtup, g_cxtup;

typedef struct {
  size_t soff, eoff; /* a span of the template's source */
} Span;
typedef struct {
  char *name; /* NAME */
  char **xpar; /* T */
  size_t nxpar;
  int manual;    /* the arguments are the function's own: one copy per explicit tuple */
  size_t soff, eoff; /* its text in the template's source */
  int line;          /* its line in the template's source, for the symbol table */
} XItem;
typedef struct {
  int kind, priv, is_type, is_td, is_agg;
  char *text, *inc;
  char *tag;  /* "struct X" / "union X" / "enum X" when this item defines it */
  char *def1; /* tag name X, if any */
  char *def2; /* typedef name, if any */
  char *name; /* declared function or variable name, if any */
  const char *ofile; /* origin file and line, for the language server */
  int oline;
  int macro; /* a function named by a macro call, def(name): the macro names it */
  int local; /* a macro the file #undefs: a helper, not part of the interface */
  char **xpar; /* NAME(T)(params): the explicit type arguments */
  size_t nxpar, cxpar;
  int manual;   /* the explicit arguments are the function's own, not the template's */
  int arity;    /* a template function: its parameter count */
  int *dpos;    /* a template function: the parameters whose type is the template, in order */
  size_t ndpos;
  size_t pofs, peofs; /* a template function: its parameter list's text in the template's source */
  size_t soff, eoff; /* the function's text in the template's source, from its first token to '}' */
} Item;
typedef struct {
  char *name;
  int quoted;
} Inc;
typedef struct {
  char *name, *text;
  int complex; /* function-pointer or array typedef: cannot be expanded */
} Alias;
/* a template's dispatch op: NAME_ picks the instance by the types of the arguments at dpos */
typedef struct {
  char *name; /* the template's function, NAME */
  int arity, line;
  int *dpos;
  size_t ndpos;
  int manual;  /* a function with its own type arguments: its entries are the tuples of its copies */
  size_t nown; /* its own type arguments */
} Op;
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
  char **exp; /* from "#define export (a, b)": the imports this module passes on */
  size_t nexp, cexp;
  int expline;
  char *pkg;   /* the vendored package this module is a copy of (its prefix), or NULL */
  char **pkimp, **pkexp; /* package(NAME) in an import or export list */
  size_t npkimp, cpkimp, npkexp, cpkexp;
  int pkline;
  Alias *al;
  size_t nal, cal; /* scalar typedefs expanded in --typedefs=expand */
  char *fid; /* from "#define fileid <name>" */
  char **par; /* parameters, from "#define module vec, (t: type)" */
  size_t npar, cpar;
  XItem *xit; /* the template's explicit functions, copied from its expansion */

  size_t nxit, cxit;
  char **parsig; /* per parameter: the signature it must satisfy, or NULL for a type */
  size_t nparsig, cparsig;
  char **decl; /* names a template declares: renamed in each instance */
  size_t ndecl, cdecl;
  int has_mem;     /* a module file with a template member: #define template <the module's name>, (...) */
  int mem_line;
  size_t mem_off, mem_len;
  char *mem_text;
  char *unit; /* a split module's generated source, which the build compiles in place of path */
  int is_inst; /* generated from a template */
  char *ispec; /* for an instance: "vec(int)", to spot a name used twice */
  char *tmpl; /* for an instance: the template it comes from */
  char *tmacro; /* for an instance: the template's own macro, "#define vec(T) ..." */
  int aline; /* a template: the line of its module declaration, #define module vec, (T: type) */
  Op *ops; /* a template's dispatch ops, for its functions that take its type */
  size_t nops, cops;
  char **fargs, **fsigs; /* for an instance of a functor: each argument, and its signature */
  size_t nfargs, cfargs, nfsigs, cfsigs;
  char *callpath; /* for an instance of a functor: the call that applies it */
  int callline;
  char *signame; /* a signature file: "#define signature Ordered" */
  char **sigs; /* the signatures a module asserts: "#define module foo: Ordered" */
  size_t nsigs, csigs;
  int sigline;
} Mod;
static void pkg_expand(Mod *m, const Mod *ms, size_t n);

/* vendor.PREFIX=DIR: a package whose copies, renamed with PREFIX, the project uses. */
typedef struct {
  char *dir, *prefix, *root; /* root: the folder of the automod.conf that names dir */
} Vendor;
/* vendor.PREFIX.names: the package's copies keep their internal names (modules), or rename all
 * of them (all, the default) */
typedef struct {
  char *prefix;
  int modules;
} VNames;
static VNames *g_vnames;
static size_t g_nvnames, g_cvnames;
static Vendor *g_vendor;
static size_t g_nvendor, g_cvendor;

static const char *g_mname = "module", *g_tname = "template", *g_iname = "import", *g_hub = "mod.h";

enum { TD_EXPAND, TD_C11, TD_FORBID };
static int g_typedefs = TD_EXPAND;
enum { DISP_OFF, DISP_C11, DISP_BUILTIN };
static int g_dispatch = DISP_OFF; /* dispatch= in automod.conf */
/* How instances are built, templates= in automod.conf. inline: each file that sees an
 * instance compiles its own copy, from mod.h. source: each instance is a <name>.c file,
 * compiled once like any module, and the header declares its functions. */
enum { TPL_INLINE, TPL_SOURCE };
static int g_templates = TPL_INLINE;
/* unity=on (opt-in): the module files are compiled in unity/group<k>.c, several to a
 * translation unit. unity_group sets how many (0 puts them all in one, which compiles
 * slowest in a parallel build), and unity_exclude names the modules that stay separate. */
enum { UNITY_OFF, UNITY_ON };
static int g_unity = UNITY_OFF;
static size_t g_unity_group = 16;
static char **g_unity_ex;
static size_t g_nunity_ex, g_cunity_ex;
static char *g_gen; /* gen= in automod.conf: the folder for instance sources, next to the header */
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
  it.macro = 0;
  it.local = 0;
  it.xpar = NULL;
  it.nxpar = it.cxpar = 0;
  it.manual = 0;
  it.arity = 0;
  it.dpos = NULL;
  it.ndpos = 0;
  it.pofs = it.peofs = 0;
  it.soff = it.eoff = 0;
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

static long name_index(char **v, size_t n, const char *s, size_t len);

/* A template parameter applied to a type, as the f in `f(int) name(...)`, is a type, not the
 * declaration's name: the name is the identifier after the application, and the first
 * parenthesis after it is the function's. A higher-kinded parameter f is instantiated as
 * f(int) in the body, so the declaration's name is the one after it. */
static long hkt_paren(const Mod *m, const Tok *t, size_t a, size_t b, long p) {
  size_t i;
  int d = 0;
  if (p != (long)a + 1 || a >= b || t[a].kind != T_ID ||
      name_index(m->par, m->npar, t[a].s, t[a].len) < 0)
    return p;
  for (i = (size_t)p; i < b; i++) {
    if (tp(&t[i], '('))
      d++;
    else if (tp(&t[i], ')') && --d == 0)
      return first_paren(t, i + 1, b);
  }
  return p;
}

/* A static or inline declaration isn't in the header, but a template's names must
 * still be renamed per instance: the instances share one translation unit. It is
 * kept as a private item with no text, so it is only there for its name. */
static void keep_private(Mod *m, const CS *cs, const Tok *t, size_t a, size_t b) {
  long p = first_paren(t, a, b);
  size_t j;
  int eq = 0;
  add_item(m, I_BODY, cs, "", 0, &t[a]);
  m->it[m->nit - 1].priv = 1;
  for (j = a; j < b && (p < 0 || (long)j < p); j++)
    if (tp(&t[j], '='))
      eq = 1;
  if (!eq && p > (long)a && t[p - 1].kind == T_ID && !(p + 1 < (long)b && tp(&t[p + 1], '*'))) {
    m->it[m->nit - 1].name = xstrndup(t[p - 1].s, t[p - 1].len);
    m->it[m->nit - 1].macro = (size_t)p + 3 == b && t[p + 1].kind == T_ID &&
                              !tis(&t[p + 1], "void") && tp(&t[p + 2], ')');
  } else if (p < 0 || eq)
    m->it[m->nit - 1].name = decl_name(t, a, b);
}

/* NAME(T)(params), where the first group names type parameters: the explicit type arguments.
 * p is the first '(' of the declaration. The group is a list of template parameters, and the
 * declaration has a second group. Returns the names, or NULL for any other declaration. */
typedef struct {
  char **v;
  size_t n, c;
} XParList;

/* The identifier as written in the source. A private default (#define T int) has replaced it in
 * the module's tokens, but a token keeps the offset of the name it came from. */
static size_t raw_ident(const Mod *m, const Tok *k, const char **s) {
  size_t n = 0;
  *s = m->src + k->off;
  while (k->off + n < m->srclen && idchar((unsigned char)(*s)[n]))
    n++;
  return n;
}

static XParList *explicit_group(const Mod *m, const Tok *t, size_t a, size_t b, size_t p) {
  XParList *x = NULL;
  size_t i = p + 1, close = (size_t)-1;
  /* only a template has explicit type arguments: a plain module's NAME(x)(y) is not one */
  if (!m->npar || p + 1 >= b || p == a || t[p - 1].kind != T_ID)
    return NULL;
  for (i = p + 1; i < b; i++)
    if (tp(&t[i], ')')) {
      close = i;
      break;
    } else if (t[i].kind != T_ID && !tp(&t[i], ','))
      return NULL;
  if (close == (size_t)-1 || close + 1 >= b || !tp(&t[close + 1], '('))
    return NULL;
  for (i = p + 1; i < close; i++) {
    const char *rs;
    size_t rl;
    if (tp(&t[i], ','))
      continue;
    rl = raw_ident(m, &t[i], &rs);
    if (!x) {
      x = xrealloc(NULL, sizeof *x);
      x->v = NULL;
      x->n = x->c = 0;
    }
    PUSH(x->v, x->n, x->c, xstrndup(rs, rl));
  }
  return x;
}

static void fail_at(const Mod *m, int line, const char *msg);

/* The end of a declaration's head: its first '{', or its end. */
static size_t head_end(const Tok *t, size_t a, size_t b) {
  size_t i;
  for (i = a; i < b; i++)
    if (tp(&t[i], '{'))
      return i;
  return b;
}

/* A template function's head is checked against its type list. The list names the template's
 * parameters, all of them in order, and then the function's own type arguments. A head that uses a
 * template parameter needs a list, which names every parameter the head uses, and each own argument
 * in the list must appear in the head. The list is then cut to what the expansion takes: the owner's
 * arguments come from the call, so a list with own arguments keeps just those. */
static void check_head(const Mod *m, const Tok *t, size_t a, size_t b, long p, XParList **xpp) {
  XParList *xp = *xpp;
  size_t he = head_end(t, a, b), i, close = b, nhid = 0, chid = 0, q, k;
  char **hid = NULL, *used = NULL;
  char fname[256] = "function";
  int anyp = 0, pcount = 0;
  /* a head with no declarator the hub can read, such as a trait's method that a macro declares,
   * has no parameter list to check */
  if (!m->npar || p < 0)
    return;
  if ((tis(&t[a], "struct") || tis(&t[a], "union") || tis(&t[a], "enum")) && b > a + 3 &&
      tp(&t[a + 2], '(') && tp(&t[b - 1], ')')) {
    size_t j, d = 0;
    for (j = a + 2; j < b; j++) {
      if (tp(&t[j], '('))
        d++;
      else if (tp(&t[j], ')') && --d == 0)
        break;
    }
    if (j == b - 1)
      return;
  }
  if (p > (long)a && t[p - 1].kind == T_ID)
    snprintf(fname, sizeof fname, "%.*s", (int)t[p - 1].len, t[p - 1].s);
  if (xp)
    for (close = (size_t)p; close < b && !tp(&t[close], ')'); close++)
      ;
  used = xrealloc(NULL, m->npar);
  memset(used, 0, m->npar);
  for (i = a; i < he; i++) {
    const char *rs;
    size_t rl;
    int idx;
    if (t[i].kind != T_ID || (xp && i >= (size_t)p && i <= close))
      continue;
    rl = raw_ident(m, &t[i], &rs);
    idx = name_index(m->par, m->npar, rs, rl);
    if (idx >= 0) {
      used[idx] = 1;
      anyp = 1;
    } else {
      char *id = xstrndup(rs, rl);
      PUSH(hid, nhid, chid, id);
    }
  }
  if (!xp) {
    if (anyp) {
      char msg[512], list[256] = "";
      size_t n = 0;
      for (k = 0; k < m->npar; k++)
        if (used[k]) {
          snprintf(list + n, sizeof list - n, "%s%s", n ? ", " : "", m->par[k]);
          n = strlen(list);
        }
      snprintf(msg, sizeof msg,
               "'%s' uses the template's parameter in its head but has no type list: "
               "declare it as %s(%s)(...)",
               fname, fname, list);
      fail_at(m, t[a].line, msg);
    }
    goto done;
  }
  for (q = 0; q < xp->n; q++)
    if (name_index(m->par, m->npar, xp->v[q], strlen(xp->v[q])) >= 0)
      pcount++;
  if (pcount) {
    int ordered = xp->n >= m->npar;
    for (k = 0; ordered && k < m->npar; k++)
      ordered = !strcmp(xp->v[k], m->par[k]);
    if (!ordered) {
      char msg[512];
      snprintf(msg, sizeof msg,
               "'%s' names the template's parameters in its type list, all of them in order, "
               "before its own",
               fname);
      fail_at(m, t[a].line, msg);
    }
  }
  for (k = 0; k < m->npar; k++) {
    int listed = 0;
    for (q = 0; q < xp->n; q++)
      if (!strcmp(xp->v[q], m->par[k]))
        listed = 1;
    if (used[k] && !listed) {
      char msg[512];
      snprintf(msg, sizeof msg, "'%s' uses %s in its head, but its type list doesn't name it", fname,
               m->par[k]);
      fail_at(m, t[a].line, msg);
    }
  }
  for (q = 0; q < xp->n; q++) {
    int inhead = 0;
    if (name_index(m->par, m->npar, xp->v[q], strlen(xp->v[q])) >= 0)
      continue;
    for (k = 0; k < nhid; k++)
      if (!strcmp(hid[k], xp->v[q]))
        inhead = 1;
    if (!inhead) {
      char msg[512];
      snprintf(msg, sizeof msg, "'%s' lists %s in its type list, but its head doesn't use it", fname,
               xp->v[q]);
      fail_at(m, t[a].line, msg);
    }
  }
  if (pcount && xp->n > m->npar) {
    for (k = 0; k < m->npar; k++)
      free(xp->v[k]);
    memmove(xp->v, xp->v + m->npar, (xp->n - m->npar) * sizeof *xp->v);
    xp->n -= m->npar;
  }
done:
  for (k = 0; k < nhid; k++)
    free(hid[k]);
  free(hid);
  free(used);
}

/* The declarator's own NAME(ids)(: the group of type names is the explicit list, and a return
 * type such as option(U) before it doesn't name the function. Returns the group's '(', or -1. */
static long xparen(const Mod *m, const Tok *t, size_t a, size_t b) {
  size_t i;
  if (!m->npar)
    return -1;
  for (i = a + 1; i + 1 < b; i++) {
    size_t c;
    int ok = 1;
    if (t[i].kind != T_ID || !tp(&t[i + 1], '('))
      continue;
    for (c = i + 2; c < b && !tp(&t[c], ')'); c++)
      if (t[c].kind != T_ID && !tp(&t[c], ',')) {
        ok = 0;
        break;
      }
    if (ok && c + 1 < b && tp(&t[c + 1], '('))
      return (long)(i + 1);
  }
  return -1;
}

/* A return type that is a call, as option(int) in `option(int) name(int x) {`: the name is the
 * identifier before the parameter list, which is the group just before the body. Returns that
 * group's '(' when a name precedes it, or -1. */
static long last_paren(const Tok *t, size_t a, size_t b) {
  size_t i, depth = 0;
  if (b <= a + 1 || !tp(&t[b - 1], ')'))
    return -1;
  for (i = b; i-- > a;) {
    if (tp(&t[i], ')'))
      depth++;
    else if (tp(&t[i], '(') && --depth == 0)
      return i > a && t[i - 1].kind == T_ID ? (long)i : -1;
  }
  return -1;
}

/* whether name is one of the function's own type arguments (not a template parameter) */
static int own_name(const Mod *m, const Item *it, const char *name, size_t len) {
  size_t q;
  if (name_index(m->par, m->npar, name, len) >= 0)
    return 0;
  for (q = 0; q < it->nxpar; q++)
    if (strlen(it->xpar[q]) == len && !memcmp(it->xpar[q], name, len))
      return 1;
  return 0;
}

/* The arity of a template function's head, and the positions of its parameters whose type names the
 * template (struct vec(T) * or by value): the ones its instances are dispatched by. The parameter
 * list is the group that ends the head, after an explicit list NAME(T). */
static void head_dispatch(const Mod *m, const Tok *t, size_t a, size_t b, Item *it) {
  size_t i, depth = 0, cur = 0, tl = strlen(m->modname), n = 0, c = 0;
  int *dp = NULL;
  long open = -1;
  int hit = 0;
  if (b <= a + 1 || !tp(&t[b - 1], ')'))
    return;
  for (i = b; i-- > a;) {
    if (tp(&t[i], ')'))
      depth++;
    else if (tp(&t[i], '(') && --depth == 0) {
      open = (long)i;
      break;
    }
  }
  if (open < 0 || (size_t)open + 1 >= b - 1 ||
      ((size_t)open + 2 == b - 1 && tis(&t[open + 1], "void"))) {
    it->arity = 0;
    return;
  }
  it->pofs = t[open + 1].off;
  it->peofs = t[b - 2].off + t[b - 2].len;
  depth = 0;
  for (i = (size_t)open + 1; i < b - 1; i++) {
    if (t[i].kind == T_PP)
      continue;
    if (tp(&t[i], '('))
      depth++;
    else if (tp(&t[i], ')'))
      depth--;
    else if (depth == 0 && tp(&t[i], ',')) {
      if (hit)
        PUSH(dp, n, c, (int)cur);
      cur++;
      hit = 0;
      continue;
    }
    if (t[i].kind == T_ID) {
      const char *rs;
      size_t rl = raw_ident(m, &t[i], &rs);
      if ((rl == tl && !memcmp(rs, m->modname, tl)) || (it->manual && own_name(m, it, rs, rl)))
        hit = 1;
    }
  }
  if (hit)
    PUSH(dp, n, c, (int)cur);
  it->arity = (int)cur + 1;
  it->dpos = dp;
  it->ndpos = n;
}

static void finish_func(Mod *m, const CS *cs, const Tok *t, size_t a, size_t b,
                        int taint, size_t end) {
  long p;
  XParList *xp = NULL;
  Buf o = {0};
  if (taint)
    return;
  if (has_id(t, a, b, "static") || has_id(t, a, b, "inline") ||
      has_id(t, a, b, "__inline") || has_id(t, a, b, "__inline__")) {
    keep_private(m, cs, t, a, b);
    return;
  }
  p = xparen(m, t, a, b);
  if (p < 0) {
    long fp = first_paren(t, a, b);
    /* NAME(...) before the function's own name, as a return type, is not the parameter list */
    if (fp > (long)a && (size_t)fp + 1 < b && t[fp - 1].kind == T_ID) {
      size_t c = (size_t)fp, depth = 0;
      for (; c < b; c++) {
        if (tp(&t[c], '('))
          depth++;
        else if (tp(&t[c], ')') && --depth == 0)
          break;
      }
      if (c + 1 < b && t[c + 1].kind == T_ID)
        fp = last_paren(t, a, b);
    }
    p = fp >= 0 ? hkt_paren(m, t, a, b, fp) : fp;
  }
  if (p > (long)a && tis(&t[p - 1], "main"))
    return;
  xp = p > (long)a ? explicit_group(m, t, a, b, (size_t)p) : NULL;
  check_head(m, t, a, b, p, &xp);
  emit_toks(&o, t, a, b, 0);
  bputc(&o, ';');
  if (t[a].flag != F_PRIV)
    collect_tags(m, t, a, b);
  add_item(m, I_BODY, cs, o.p, o.n, &t[a]);
  m->it[m->nit - 1].priv = t[a].flag == F_PRIV;
  m->it[m->nit - 1].soff = t[a].off;
  m->it[m->nit - 1].eoff = t[end].off + t[end].len;
  if (xp) {
    size_t q;
    m->it[m->nit - 1].xpar = xp->v;
    m->it[m->nit - 1].nxpar = xp->n;
    for (q = 0; q < xp->n; q++)
      if (name_index(m->par, m->npar, xp->v[q], strlen(xp->v[q])) < 0)
        m->it[m->nit - 1].manual = 1;
    head_dispatch(m, t, a, b, &m->it[m->nit - 1]);
    free(xp);
  }
  if (p > (long)a && t[p - 1].kind == T_ID)
    m->it[m->nit - 1].name = xstrndup(t[p - 1].s, t[p - 1].len);
  m->it[m->nit - 1].macro = p > (long)a && (size_t)p + 3 == b && t[p + 1].kind == T_ID &&
                            !tis(&t[p + 1], "void") && tp(&t[p + 2], ')');
  free(o.p);
}

/* The language server reports a failed check as a line: path TAB line TAB message. The
 * regeneration child writes it to a pipe (POSIX); an in-process build (Windows) keeps it in
 * g_diag_buf. */
#if !defined(_WIN32)
static int g_diag_fd = -1;
#endif
static Buf g_diag_buf;
static void record_diag(const char *path, int line, const char *msg) {
  Buf b = {0};
  char num[32];
  snprintf(num, sizeof num, "%d", line);
  bputs(&b, path);
  bputc(&b, '\t');
  bputs(&b, num);
  bputc(&b, '\t');
  bputs(&b, msg);
  bputc(&b, '\n');
#if !defined(_WIN32)
  if (g_diag_fd >= 0) {
    size_t off = 0;
    while (off < b.n) {
      ssize_t w = write(g_diag_fd, b.p + off, b.n - off);
      if (w <= 0)
        break;
      off += (size_t)w;
    }
    free(b.p);
    return;
  }
#endif
  bput(&g_diag_buf, b.p, b.n);
  free(b.p);
}

static void fail_path(const char *path, int line, const char *msg) {
  fprintf(stderr, "automod: %s:%d: %s\n", path, line, msg);
  if (g_lsp)
    record_diag(path, line, msg);
  if (g_fail_armed)
    longjmp(g_fail_jb, 1);
  automod_bail();
}

static int vendor_modules_mode(const char *prefix);

static void fail_at(const Mod *m, int line, const char *msg) {
  fail_path(m->path, line, msg);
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

/* struct NAME(params) {: a template's own type, whose tag is written with its parameters. Returns
 * 1 when the token at k, after an optional parameter list, opens a body before end. */
static int tag_params_brace(const Tok *t, size_t k, size_t end) {
  int d = 0;
  if (k < end && tp(&t[k], '(')) {
    for (; k < end; k++) {
      if (tp(&t[k], '('))
        d++;
      else if (tp(&t[k], ')') && --d == 0)
        break;
    }
    k++;
  }
  return k < end && tp(&t[k], '{');
}

static int is_default_name(const char *src, size_t n, char **par, size_t npar, const char *name,
                           size_t len);

static void finish_decl(Mod *m, const CS *cs, const Tok *t, size_t a,
                        size_t semi, int taint, int has_agg) {
  size_t b = semi;
  long p;
  Buf o = {0};
  if (b == a || taint)
    return;
  if (tis(&t[a], "typedef") && !has_agg && semi - a == 3 &&
      t[a + 2].kind == T_ID &&
      is_default_name(m->src, m->srclen, m->par, m->npar, t[a + 2].s, t[a + 2].len)) {
    /* typedef int T; names a parameter T: it gives T its editor default, as #define T int does.
     * It isn't an item, and an instance doesn't copy it (default_spans) */
    return;
  }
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
          t[k + 1].kind == T_ID && (tp(&t[k + 2], '{') || tag_params_brace(t, k + 2, semi))) {
        Buf tb = {0};
        bput(&tb, t[k].s, t[k].len);
        bputc(&tb, ' ');
        bput(&tb, t[k + 1].s, t[k + 1].len);
        tag = tb.p;
        tagname = xstrndup(t[k + 1].s, t[k + 1].len);
      }
    }
    if (is_td && !m->signame)
      check_typedef(m, t, a, semi, is_agg);
    {
      Buf tb = {0};
      emit_toks(&tb, t, a, semi + 1, 0);
      add_item(m, I_BODY, cs, tb.p, tb.n, &t[a]);
    }
    it = &m->it[m->nit - 1];
    it->priv = t[a].flag == F_PRIV;
    it->soff = t[a].off;
    it->eoff = t[semi].off + t[semi].len;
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
      has_id(t, a, b, "inline")) {
    keep_private(m, cs, t, a, b);
    return;
  }
  if (tis(&t[a], "_Static_assert") || tis(&t[a], "static_assert"))
    return;
  if (b - a == 2 &&
      (tis(&t[a], "struct") || tis(&t[a], "union") || tis(&t[a], "enum")))
    return;
  p = first_paren(t, a, b);
  if (p >= 0 && !((size_t)p + 1 < b && tp(&t[p + 1], '*'))) {
    if (m->signame && (size_t)p > a && t[p - 1].kind == T_ID) {
      /* a signature's prototype is an item: the module must define the function */
      emit_toks(&o, t, a, b, 0);
      bputc(&o, ';');
      add_item(m, I_BODY, cs, o.p, o.n, &t[a]);
      m->it[m->nit - 1].name = xstrndup(t[p - 1].s, t[p - 1].len);
      free(o.p);
    }
    return; /* prototype */
  }
  bputs(&o, "extern ");
  emit_toks(&o, t, a, b, 1);
  bputc(&o, ';');
  if (t[a].flag != F_PRIV)
    collect_tags(m, t, a, b);
  add_item(m, I_BODY, cs, o.p, o.n, &t[a]);
  m->it[m->nit - 1].priv = t[a].flag == F_PRIV;
  m->it[m->nit - 1].soff = t[a].off;
  m->it[m->nit - 1].eoff = t[semi].off + t[semi].len;
  m->it[m->nit - 1].name = decl_name(t, a, b);
  free(o.p);
}

/* Skips whitespace in a directive's text, from r up to e. A backslash at the end of a line
 * continues the directive, so it counts as a space; with comma, so does a comma. */
/* A name in a directive is one identifier: a dot after it means a submodule path, which isn't
 * supported yet, and is an error rather than a silent truncation of the name. */
static void no_dots(const Mod *m, int line, const char *r, const char *e) {
  if (r < e && *r == '.')
    fail_at(m, line, "a module name is one identifier: dotted submodules (foo.bar) aren't "
                     "supported yet; name it foo_bar");
}

static const char *dir_skip(const char *r, const char *e, int comma) {
  for (;;) {
    if (r + 1 < e && r[0] == '\\' && r[1] == '\n')
      r += 2;
    else if (r + 2 < e && r[0] == '\\' && r[1] == '\r' && r[2] == '\n')
      r += 3;
    else if (r < e && (isspace((unsigned char)*r) || (comma && *r == ',')))
      r++;
    else
      return r;
  }
}

/* A word of an import or export list that is package, followed by '(': the start of
 * package(NAME). r is just past the word, which starts at s2. */
static int pkg_word(const char *s2, const char *r, const char *e) {
  const char *q = dir_skip(r, e, 0);
  return r - s2 == 7 && !memcmp(s2, "package", 7) && q < e && *q == '(';
}

/* package(NAME) in an import or export list: *rp is just past the word package, and moves
 * past the ')'. Returns NAME. */
static char *pkg_arg(const Mod *m, int line, const char **rp, const char *e) {
  const char *r = dir_skip(*rp, e, 0), *s2;
  char *nm;
  if (r >= e || *r != '(')
    fail_at(m, line, "package takes a package name: package(my_lib)");
  r = dir_skip(r + 1, e, 0);
  s2 = r;
  while (r < e && idchar((unsigned char)*r))
    r++;
  if (r == s2)
    fail_at(m, line, "package takes a package name: package(my_lib)");
  nm = xstrndup(s2, (size_t)(r - s2));
  r = dir_skip(r, e, 0);
  if (r >= e || *r != ')') {
    free(nm);
    fail_at(m, line, "package takes a package name: package(my_lib)");
  }
  *rp = r + 1;
  return nm;
}


/* "#define module vec, (T, U)": the parameter names, from r just past the '(' */
/* After "#define module name": the parameters, "(t: type, O: Ordered)", then the
 * signatures the module asserts, ": Sig, Sig". A parameter's kind is type for a type,
 * or a signature for a module. */
static void module_head(Mod *m, const Tok *k, const char *r, const char *e, int tmpl) {
  const char *bad = "a parameter is a name and a kind: vec, (t: type) or Set, (O: Ordered)";
  r = dir_skip(r, e, 0);
  /* The parameters follow a comma: #define template vec, (T: type) for types, and
   * #define module Set, (O: Ordered) for signatures. That's the form an editor's preprocessor
   * reads inside the header's gates (see CMOD_THIS in the header). The keyword follows the kind. */
  if (r < e && *r == ',') {
    r++;
    r = dir_skip(r, e, 0);
    if (r >= e || *r != '(')
      fail_at(m, k->line, bad);
  } else if (r < e && *r == '(')
    fail_at(m, k->line, bad);
  else if (tmpl)
    fail_at(m, k->line, "a template needs parameters: #define template vec, (T: type)");
  if (r < e && *r == '(') {
    r++;
    m->aline = k->line;
    for (;;) {
      const char *n0, *kd;
      r = dir_skip(r, e, 1);
      if (r >= e)
        fail_at(m, k->line, "missing ')' in the parameter list");
      if (*r == ')')
        break;
      n0 = r;
      while (r < e && idchar((unsigned char)*r))
        r++;
      if (r == n0)
        fail_at(m, k->line, bad);
      PUSH(m->par, m->npar, m->cpar, xstrndup(n0, (size_t)(r - n0)));
      r = dir_skip(r, e, 0);
      if (r >= e || *r != ':')
        fail_at(m, k->line, bad);
      r++;
      r = dir_skip(r, e, 0);
      kd = r;
      while (r < e && idchar((unsigned char)*r))
        r++;
      if (r == kd)
        fail_at(m, k->line, bad);
      if (r - kd == 4 && !memcmp(kd, "type", 4))
        PUSH(m->parsig, m->nparsig, m->cparsig, NULL);
      else
        PUSH(m->parsig, m->nparsig, m->cparsig, xstrndup(kd, (size_t)(r - kd)));
    }
    r++;
    if (!m->npar)
      fail_at(m, k->line, "a parametric unit needs at least one parameter");
    {
      size_t j, nt = 0, ns = 0;
      for (j = 0; j < m->nparsig; j++) {
        if (m->parsig[j])
          ns++;
        else
          nt++;
      }
      if (nt && ns)
        fail_at(m, k->line, "a parameter list is all types, #define template vec, (T: type), or all "
                            "signatures, #define module Set, (O: Ordered), not both");
      if (tmpl && ns)
        fail_at(m, k->line, "a signature parameter needs #define module: a parametric module is "
                            "#define module Set, (O: Ordered)");
      if (!tmpl && nt)
        fail_at(m, k->line, "a type parameter needs #define template: a type constructor is "
                            "#define template vec, (T: type)");
    }
    r = dir_skip(r, e, 0);
  }
  if (r < e && *r == ':') {
    r++;
    m->sigline = k->line;
    for (;;) {
      const char *s3;
      r = dir_skip(r, e, 1);
      s3 = r;
      while (r < e && idchar((unsigned char)*r))
        r++;
      if (r == s3)
        break;
      PUSH(m->sigs, m->nsigs, m->csigs, xstrndup(s3, (size_t)(r - s3)));
    }
    if (!m->nsigs)
      fail_at(m, k->line, "#define module foo: needs a signature name after the ':'");
  }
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
    if (nl == 9 && !memcmp(q, "signature", 9)) {
      const char *s2;
      r = ne;
      r = dir_skip(r, e, 0);
      s2 = r;
      while (r < e && idchar((unsigned char)*r))
        r++;
      if (r == s2)
        fail_at(m, k->line, "#define signature needs a name");
      no_dots(m, k->line, r, e);
      if (m->modname || m->signame)
        fail_at(m, k->line, "a file is either a module or a signature, not both");
      if (r - s2 == 4 && !memcmp(s2, "type", 4))
        fail_at(m, k->line, "'type' is reserved: it's the kind of a template parameter");
      m->signame = xstrndup(s2, (size_t)(r - s2));
    } else if ((nl == strlen(g_mname) && !memcmp(q, g_mname, nl)) ||
               (nl == strlen(g_tname) && !memcmp(q, g_tname, nl))) {
      const char *s2;
      int tmpl = nl == strlen(g_tname) && !memcmp(q, g_tname, nl);
      r = ne;
      r = dir_skip(r, e, 0);
      s2 = r;
      while (r < e && idchar((unsigned char)*r))
        r++;
      if (r > s2 && !m->modname) {
        m->modname = xstrndup(s2, (size_t)(r - s2));
        no_dots(m, k->line, r, e);
        module_head(m, k, r, e, tmpl);
      } else if (r > s2 && tmpl) {
        /* a template in a module is the module's type: its name is the module's, since only the
         * module's name registers in the gates and imports */
        if (strlen(m->modname) != (size_t)(r - s2) || memcmp(m->modname, s2, (size_t)(r - s2)))
          fail_at(m, k->line, "a template in a module is named as the module: "
                              "#define template <the module's name>, (T: type)");
        if (m->has_mem)
          fail_at(m, k->line, "a module has one template member");
        m->has_mem = 1;
        m->mem_line = k->line;
        m->mem_off = k->off;
        m->mem_len = k->len;
        m->mem_text = xstrndup(k->s, k->len);
      }
    } else if (nl == strlen(g_iname) && !memcmp(q, g_iname, nl)) {
      r = ne;
      while (r < e && *r != '(')
        r++;
      if (r < e)
        r++;
      while (r < e && *r != ')') {
        const char *s2;
        r = dir_skip(r, e, 1);
        s2 = r;
        while (r < e && idchar((unsigned char)*r))
          r++;
        if (pkg_word(s2, r, e)) {
          m->pkline = k->line;
          PUSH(m->pkimp, m->npkimp, m->cpkimp, pkg_arg(m, k->line, &r, e));
        } else if (r > s2) {
          char *nm = xstrndup(s2, (size_t)(r - s2));
          PUSH(m->imp, m->nimp, m->cimp, nm);
        } else if (r < e && *r != ')') {
          char msg[160];
          no_dots(m, k->line, r, e);
          if (*r == '(')
            fail_at(m, k->line, "import takes module names: an instance needs no import, "
                              "write vec(int) where you use it");
          snprintf(msg, sizeof msg, "import takes module names, as in #define import (vec, math): "
                                    "found '%c'; a symbol isn't imported by name", *r);
          fail_at(m, k->line, msg);
        }
      }
      if (m->nimp > CMOD_IMPORT_MAX)
        fail_at(m, k->line, "a file can import at most 32 modules by name: import the template "
                            "that has them, or split the file");
    } else if (nl == 6 && !memcmp(q, "export", 6)) {
      if (!m->expline)
        m->expline = k->line;
      r = ne;
      while (r < e && *r != '(')
        r++;
      if (r < e)
        r++;
      while (r < e && *r != ')') {
        const char *s2;
        r = dir_skip(r, e, 1);
        s2 = r;
        while (r < e && idchar((unsigned char)*r))
          r++;
        if (r > s2 && pkg_word(s2, r, e)) {
          m->pkline = k->line;
          PUSH(m->pkexp, m->npkexp, m->cpkexp, pkg_arg(m, k->line, &r, e));
        } else if (r > s2) {
          PUSH(m->exp, m->nexp, m->cexp, xstrndup(s2, (size_t)(r - s2)));
        } else if (r < e && *r != ')') {
          no_dots(m, k->line, r, e);
          fail_at(m, k->line, "export takes module names: #define export (a, b)");
        }
      }
    } else if (nl == 6 && !memcmp(q, "fileid", 6)) {
      const char *s2;
      r = ne;
      r = dir_skip(r, e, 0);
      s2 = r;
      while (r < e && idchar((unsigned char)*r))
        r++;
      if (r > s2 && !m->fid)
        m->fid = xstrndup(s2, (size_t)(r - s2));
    } else {
      /* a macro is an item even when private: a template's macros are checked and
       * renamed per instance, and private only keeps a normal module's macro out */
      add_item(m, I_MACRO, cs, k->s, k->len, k);
      m->it[m->nit - 1].def1 = xstrndup(q, nl);
      m->it[m->nit - 1].priv = k->flag == F_PRIV;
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
          strlen(m->it[j].def1) == ul && !memcmp(m->it[j].def1, q, ul)) {
        m->it[j].priv = 1;
        m->it[j].local = 1;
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
        finish_func(m, &cs, t, start, bopen, taint, i);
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
static void free_pp(Pp *pp) {
  size_t h, q;
  for (h = 0; h < MTAB; h++)
    while (pp->tab[h]) {
      Macro *m = pp->tab[h];
      pp->tab[h] = m->next;
      for (q = 0; q < m->nparams; q++)
        free(m->params[q]);
      free(m->params);
      free(m->body);
      free(m->name);
      free(m);
    }
  free(pp);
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

static void free_tvs(TV *v, size_t n) {
  size_t q;
  for (q = 0; q < n; q++)
    free(v[q].v);
  free(v);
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

/* while the renamer expands the package's macro calls to find the names they paste, the
 * identifiers the pastes produce and the identifiers they paste are logged here */
static int rn_log_paste;
static char **rn_paste_log;
static size_t rn_paste_n, rn_paste_c;

static void rn_log_name(const Tok *t) {
  if (t->kind == T_ID)
    PUSH(rn_paste_log, rn_paste_n, rn_paste_c, xstrndup(t->s, t->len));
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
  if (rn_log_paste) {
    rn_log_name(&last);
    rn_log_name(&rhs);
  }
  for (k = 0; k < cnt; k++) {
    lx[k].off = last.off;
    lx[k].line = last.line;
    lx[k].flag = last.flag;
    lx[k].hs = hs_union(last.hs, rhs.hs);
    if (rn_log_paste)
      rn_log_name(&lx[k]);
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
static int rn_stop_macro(const Tok *t);
static const char *rn_call_name;
static int rn_expanding_pkg;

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
  if (ex)
    free_tvs(ex, ntot);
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
        !hs_has(t.hs, m) && !(rn_expanding_pkg && rn_stop_macro(&t))) {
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
          free_tvs(args, ntot ? ntot : 1);
          TVPUSH(out, t);
          continue;
        }
        subst(pp, m, args, &t, hs_add(hs_inter(t.hs, rp.hs), m), &rep);
        free_tvs(args, ntot ? ntot : 1);
      }
      if (rep.n) {
        rep.v[0].flag = t.flag;
        rep.v[0].ws = t.ws;
        rep.v[0].doc = t.doc;
        rep.v[0].doclen = t.doclen;
      }
      push_rep(&s, &rep);
      free(rep.v);
      continue;
    }
    TVPUSH(out, t);
  }
  free(s.pb.v);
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
  if (name_is(&dt[0], g_mname) || name_is(&dt[0], g_tname) || name_is(&dt[0], g_iname) ||
      name_is(&dt[0], "fileid") || name_is(&dt[0], "export"))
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
  {
    char *sub = dirof(path);
    pp_stream(pp, toks, cnt, sub, depth + 1, 0, &junk);
    free(sub);
  }
  /* src stays: the macros it defines point into its text */
  free(toks);
  free(junk.v);
  free(path);
  free(name);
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
      free(dt);
    }
  }
  if (emit && chunk.n)
    expand_all(pp, chunk.v, chunk.n, out);
  free(chunk.v);
  free(cs);
}

/* Built-in preprocessor (default): macros, conditionals, and includes of project
 * headers for their macros only. Declarations come from the module's own file. */
/* A declaration marked "// -- private" keeps its mark through macro expansion: the
 * tokens a macro produced inside it (they have a hide set; source tokens don't) are
 * private too, up to the declaration's end. */
static void inherit_privacy(TV *o) {
  int cur = F_NONE, depth = 0;
  size_t i;
  for (i = 0; i < o->n; i++) {
    Tok *t = &o->v[i];
    if (t->flag == F_PRIV)
      cur = F_PRIV;
    else if (t->hs && cur == F_PRIV)
      t->flag = F_PRIV;
    if (!t->hs && t->kind == T_P && t->len == 1) {
      if (t->s[0] == '{')
        depth++;
      else if (t->s[0] == '}' && depth > 0 && --depth == 0)
        cur = F_NONE;
      else if (t->s[0] == ';' && depth == 0)
        cur = F_NONE;
    }
  }
}

static void preprocess_local(Mod *m) {
  Pp *pp = calloc(1, sizeof *pp);
  TV out = {0};
  char *dir;
  if (!pp)
    die("out of memory", NULL);
  define_text(pp, "__STDC__", "1");
  define_text(pp, "__STDC_VERSION__", "199901L");
  dir = dirof(m->path);
  pp_stream(pp, m->tok, m->ntok, dir, 0, 1, &out);
  free(dir);
  free_pp(pp);
  free(m->tok);
  inherit_privacy(&out);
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
 * Templates, signatures, and functors.
 *   A template is a module with parameters on its module line: #define module
 *   vec, (T: type). A call in code or in a #define, vec(int), makes an instance: the
 *   template's text with each parameter replaced by its argument, and each name the
 *   template declares renamed (vec -> vec_int, vec_push -> vec_int_push). Instances go
 *   into the header, or into gen/ files with templates=source.
 *   A signature file, #define signature Ordered, lists what a module must define. A
 *   module asserts one with a colon, #define module IntOrd: Ordered, and the hub checks
 *   the names and types. A functor takes modules that satisfy a signature, #define module
 *   Set, (O: Ordered): SetS. Instances are named by a #define: #define IntSet Set(IntOrd). */

typedef struct {
  const Mod *tmpl;
  const char *inst;
  char **arg;
  char **fpar, **farg; /* a manual function's type parameters and this copy's arguments */
  size_t nfpar;
  const char *mname;   /* the manual function being copied, and its instance suffix */
  const char *msuffix;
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

/* Everything the hub writes besides the header goes in this folder, in the project's root: the
 * build files, mods/, stamps/, unity/, gen/, the symbols, and the vendored copies. */
#define AUTO_DIR ".automod"

/* The folder that instance sources go in (templates=source): gen, or gen= in automod.conf, in
 * the generated folder autodir. */
static char *source_dir(const char *autodir) {
  return join(autodir, g_gen ? g_gen : "gen");
}

/* a template name becomes the instance's: vec -> vec_int, vec_push -> vec_int_push */
static void put_renamed(Buf *o, const Inst *in, const char *s, size_t len) {
  size_t tl = strlen(in->tmpl->modname);
  bputs(o, in->inst);
  bput(o, s + tl, len - tl);
}

/* A functor's parameter as a prefix: O_t is IntOrd_t. The bare name is handled as a
 * parameter, since it's the same substitution as a type's. */
static int fsubst(Buf *o, const Inst *in, const char *s, size_t len) {
  size_t j;
  for (j = 0; j < in->tmpl->nparsig; j++) {
    size_t pl;
    if (!in->tmpl->parsig[j])
      continue;
    pl = strlen(in->tmpl->par[j]);
    if (len > pl + 1 && !memcmp(s, in->tmpl->par[j], pl) && s[pl] == '_') {
      bputs(o, in->arg[j]);
      bput(o, s + pl, len - pl);
      return 1;
    }
  }
  return 0;
}

/* In the template's text, NAME(T) before a declaration's parameters is an explicit type
 * argument list. Returns the index of its ')' if t[i] names such a function of tm, with the
 * group as written, or -1. An instance drops the group: NAME(T) is the instance's NAME_int. */
static long explicit_at(const Mod *tm, const Tok *t, size_t cnt, size_t i) {
  size_t it, q, j = i + 1;
  if (t[i].kind != T_ID || j >= cnt || !tp(&t[j], '('))
    return -1;
  if (!tm->nxit)
    return -1;
  for (it = 0; it < tm->nxit; it++) {
    const XItem *x = &tm->xit[it];
    if (x->manual)
      continue;
    j = i + 1;
    if (strlen(x->name) != t[i].len || memcmp(x->name, t[i].s, t[i].len))
      continue;
    for (q = 0; q < x->nxpar; q++) {
      j++;
      if (j >= cnt || t[j].kind != T_ID || strlen(x->xpar[q]) != t[j].len ||
          memcmp(x->xpar[q], t[j].s, t[j].len))
        break;
      j++;
      if (j >= cnt || !tp(&t[j], q + 1 < x->nxpar ? ',' : ')'))
        break;
    }
    if (q == x->nxpar && j < cnt && tp(&t[j], ')'))
      return (long)j;
  }
  return -1;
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
    /* the template's own macro says what a call means; an instance doesn't need it */
    if (w && (name_index(in->tmpl->par, in->tmpl->npar, w, wl) >= 0 ||
              (wl == strlen(in->tmpl->modname) && !memcmp(w, in->tmpl->modname, wl)))) {
      bput(o, s + pos, k->off - pos);
      put_newlines(o, k->s, k->len);
      pos = end;
      continue;
    }
    bput(o, s + pos, k->off - pos);
    pos = k->off;
    if (k->kind == T_ID && !(i > 0 && t[i - 1].kind == T_P && t[i - 1].len == 1 && t[i - 1].s[0] == '.')) {
      long xc;
      /* vec(T) in the template's own text is the instance: the template applied to its own
       * parameters, in order, is the instance's name */
      if (!(i > 0 && tp(&t[i - 1], '.')) && k->len == strlen(in->tmpl->modname) &&
          !memcmp(k->s, in->tmpl->modname, k->len) && i + 1 < cnt && tp(&t[i + 1], '(')) {
        size_t g = i + 2, q;
        int ok = 1;
        for (q = 0; ok && q < in->tmpl->npar; q++) {
          if (g >= cnt || t[g].kind != T_ID || t[g].len != strlen(in->tmpl->par[q]) ||
              memcmp(t[g].s, in->tmpl->par[q], t[g].len))
            ok = 0;
          g++;
          if (ok && q + 1 < in->tmpl->npar) {
            if (g >= cnt || !tp(&t[g], ','))
              ok = 0;
            g++;
          }
        }
        if (ok && in->tmpl->npar && g < cnt && tp(&t[g], ')')) {
          bputs(o, in->inst);
          pos = t[g].off + t[g].len;
          i = g;
          continue;
        }
      }
      xc = explicit_at(in->tmpl, t, cnt, i);
      if (xc >= 0) {
        if (name_index(in->tmpl->decl, in->tmpl->ndecl, k->s, k->len) >= 0)
          put_renamed(o, in, k->s, k->len);
        else
          bput(o, k->s, k->len);
        pos = t[xc].off + t[xc].len;
        i = (size_t)xc;
        continue;
      }
    }
    if (w && ((wl == strlen(g_mname) && !memcmp(w, g_mname, wl)) ||
              (wl == strlen(g_tname) && !memcmp(w, g_tname, wl)))) {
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
      long fp = member || !in->nfpar ? -1 : name_index(in->fpar, in->nfpar, k->s, k->len);
      if (!member && in->mname && k->len == strlen(in->mname) && !memcmp(k->s, in->mname, k->len) &&
          i + 1 < cnt && tp(&t[i + 1], '(')) {
        /* a copy of a manual function: its name is the instance's, with the tuple's arguments */
        size_t g = i + 1, depth = 0;
        for (; g < cnt; g++) {
          if (tp(&t[g], '('))
            depth++;
          else if (tp(&t[g], ')') && --depth == 0)
            break;
        }
        if (g < cnt) {
          if (name_index(in->tmpl->decl, in->tmpl->ndecl, k->s, k->len) >= 0)
            put_renamed(o, in, k->s, k->len);
          else
            bput(o, k->s, k->len);
          bfmt(o, "_%s", in->msuffix);
          pos = t[g].off + t[g].len;
          i = g;
          continue;
        }
      }
      if (fp >= 0) {
        bputs(o, in->farg[fp]);
        pos = end;
        continue;
      }
      /* vec(T) inside the template is a call of the template, which the instance's
       * own macro expands, so it isn't renamed like the struct vec */
      int call = i + 1 < cnt && tp(&t[i + 1], '(') &&
                 k->len == strlen(in->tmpl->modname) &&
                 !memcmp(k->s, in->tmpl->modname, k->len);
      if (p >= 0)
        bputs(o, in->arg[p]);
      else if (!member && fsubst(o, in, k->s, k->len)) {
      } else if (call)
        bput(o, k->s, k->len);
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

static int cls_ident(char c) {
  return isalnum((unsigned char)c) || c == '_';
}

/* the identifiers of a list (a, b, c) that starts at s[p], which is '('. Returns the index of the
 * ')' that closes it, or n if the list isn't identifiers only. */
static size_t cls_list(const char *s, size_t n, size_t p, char ***ids, size_t *nid) {
  size_t k = p + 1;
  for (;;) {
    size_t a;
    while (k < n && isspace((unsigned char)s[k]))
      k++;
    if (k < n && s[k] == ')')
      return k;
    a = k;
    while (k < n && cls_ident(s[k]))
      k++;
    if (k == a || isdigit((unsigned char)s[a]))
      return n;
    *ids = xrealloc(*ids, (*nid + 1) * sizeof **ids);
    (*ids)[(*nid)++] = xstrndup(s + a, k - a);
    while (k < n && isspace((unsigned char)s[k]))
      k++;
    if (k < n && s[k] == ',') {
      k++;
      continue;
    }
    if (k < n && s[k] == ')')
      return k;
    return n;
  }
}

/* Which parameters a declaration depends on, for the template tmpl with parameters par: bit 1 when
 * it applies the template to one of its own parameters (vec(T)), bit 2 when it applies it to a
 * parameter of its own, one that is listed as NAME(U)(...). Concrete arguments, vec(int), add
 * neither bit. */
static int classify_text(const char *s, size_t n, const char *tmpl, char **par, size_t npar) {
  size_t i, tl = strlen(tmpl), nu = 0, cu = 0;
  char **ul = NULL;
  int bits = 0;
  for (i = 0; i < n; i++) {
    size_t b;
    if (!cls_ident(s[i]) || (i > 0 && cls_ident(s[i - 1])))
      continue;
    b = i;
    while (b < n && cls_ident(s[b]))
      b++;
    if (b < n && s[b] == '(') {
      char **ids = NULL;
      size_t nid = 0, c, q = b;
      c = cls_list(s, n, b, &ids, &nid);
      if (c < n) {
        q = c + 1;
        while (q < n && isspace((unsigned char)s[q]))
          q++;
        if (q < n && s[q] == '(') {
          size_t w;
          for (w = 0; w < nid; w++)
            if (name_index(par, npar, ids[w], strlen(ids[w])) < 0)
              PUSH(ul, nu, cu, xstrdup(ids[w]));
        }
      }
      {
        size_t w2;
        for (w2 = 0; w2 < nid; w2++)
          free(ids[w2]);
      }
      free(ids);
    }
    i = b - 1;
  }
  /* a bare use of a template parameter, as in (T)x, depends on it too */
  for (i = 0; i < n; i++) {
    size_t b;
    if (!cls_ident(s[i]) || (i > 0 && cls_ident(s[i - 1])))
      continue;
    b = i;
    while (b < n && cls_ident(s[b]))
      b++;
    if (name_index(par, npar, s + i, b - i) >= 0)
      bits |= 1;
    i = b - 1;
  }
  for (i = 0; i < n; i++) {
    size_t b;
    if (!cls_ident(s[i]) || (i > 0 && cls_ident(s[i - 1])))
      continue;
    b = i;
    while (b < n && cls_ident(s[b]))
      b++;
    if (b - i == tl && !memcmp(s + i, tmpl, tl) && b < n && s[b] == '(') {
      char **ids = NULL;
      size_t nid = 0, c, w;
      c = cls_list(s, n, b, &ids, &nid);
      if (c < n)
        for (w = 0; w < nid; w++) {
          if (name_index(par, npar, ids[w], strlen(ids[w])) >= 0)
            bits |= 1;
          else if (name_index(ul, nu, ids[w], strlen(ids[w])) >= 0)
            bits |= 2;
        }
      for (w = 0; w < nid; w++)
        free(ids[w]);
      free(ids);
    }
    i = b - 1;
  }
  for (i = 0; i < nu; i++)
    free(ul[i]);
  free(ul);
  return bits;
}

/* whether name is a type a template's text names as its own: a parameter, or the type argument of an
 * explicit function, as U in option_map(U)(...). A typedef of such a name is its editor default. */
static int is_default_name(const char *src, size_t n, char **par, size_t npar, const char *name,
                           size_t len) {
  size_t i, pl = len;
  if (name_index(par, npar, name, len) >= 0)
    return 1;
  for (i = 0; i + pl + 4 <= n; i++)
    if (src[i] == '(' && !memcmp(src + i + 1, name, pl) && src[i + 1 + pl] == ')' &&
        src[i + 2 + pl] == '(')
      return 1;
  return 0;
}

/* the private typedefs that give a parameter its editor default, `typedef int T;`: they are left out
 * of the instances, as #define T int is */
static void default_spans(const Mod *tm, Span **sp, size_t *ns, size_t *cs) {
  const char *s = tm->src;
  size_t n = tm->srclen, i = 0;
  while (i < n) {
    size_t j = i, k, v, w;
    while (j < n && (s[j] == ' ' || s[j] == '\t'))
      j++;
    if (n - j > 7 && !memcmp(s + j, "typedef", 7) && (s[j + 7] == ' ' || s[j + 7] == '\t')) {
      k = j + 7;
      while (k < n && (s[k] == ' ' || s[k] == '\t'))
        k++;
      v = k;
      while (k < n && (isalnum((unsigned char)s[k]) || s[k] == '_'))
        k++;
      if (k > v) {
        while (k < n && (s[k] == ' ' || s[k] == '\t'))
          k++;
        w = k;
        while (k < n && (isalnum((unsigned char)s[k]) || s[k] == '_'))
          k++;
        if (k > w && is_default_name(s, n, tm->par, tm->npar, s + w, k - w)) {
          while (k < n && (s[k] == ' ' || s[k] == '\t'))
            k++;
          if (k < n && s[k] == ';') {
            Span x;
            x.soff = j;
            x.eoff = k + 1;
            PUSH(*sp, *ns, *cs, x);
          }
        }
      }
    }
    while (i < n && s[i] != '\n')
      i++;
    i++;
  }
}

/* the instance's source: #line makes its errors and debug info point at the template */
static char *instantiate(const Mod *t, const Inst *in, size_t *len) {
  Buf o = {0};
  size_t pos = 0, q;
  bputs(&o, "#line 1 ");
  put_c_string(&o, t->path);
  bfmt(&o, " /* automod: instance for %s, generated: do not edit */\n", g_hub);
  /* the text outside the manual functions and the parameters' defaults; each copy of a manual
   * function is a module of its own */
  {
    Span *sp = NULL;
    size_t ns = 0, cs = 0, k;
    for (q = 0; q < t->nxit; q++)
      if (t->xit[q].manual) {
        Span x;
        x.soff = t->xit[q].soff;
        x.eoff = t->xit[q].eoff;
        PUSH(sp, ns, cs, x);
      }
    default_spans(t, &sp, &ns, &cs);
    for (k = 1; k < ns; k++) {
      Span x = sp[k];
      size_t j = k;
      while (j > 0 && sp[j - 1].soff > x.soff) {
        sp[j] = sp[j - 1];
        j--;
      }
      sp[j] = x;
    }
    for (k = 0; k < ns; k++) {
      inst_text(&o, t->src + pos, sp[k].soff - pos, in);
      pos = sp[k].eoff;
    }
    free(sp);
  }
  inst_text(&o, t->src + pos, t->srclen - pos, in);
  *len = o.n;
  return o.p;
}

/* The template's macro, which automod writes: "#define vec(T) vec_##T", and
 * "#define map(K, V) map_##K##_##V" for two parameters. */
static char *gen_macro(const Mod *tm) {
  Buf b = {0};
  size_t i;
  /* two levels, so a parameter defined in the template's file (#define T int) is expanded
   * before it is pasted into the instance's name */
  bfmt(&b, "#define %s(", tm->modname);
  for (i = 0; i < tm->npar; i++) {
    if (i)
      bputs(&b, ", ");
    bputs(&b, tm->par[i]);
  }
  bfmt(&b, ") CMOD_I_%s(", tm->modname);
  for (i = 0; i < tm->npar; i++) {
    if (i)
      bputs(&b, ", ");
    bputs(&b, tm->par[i]);
  }
  bfmt(&b, ")\n#define CMOD_I_%s(", tm->modname);
  for (i = 0; i < tm->npar; i++) {
    if (i)
      bputs(&b, ", ");
    bputs(&b, tm->par[i]);
  }
  bfmt(&b, ") %s_", tm->modname);
  for (i = 0; i < tm->npar; i++) {
    bfmt(&b, "##%s", tm->par[i]);
    if (i + 1 < tm->npar)
      bputs(&b, "##_");
  }
  return b.p;
}

/* A template call in a file: vec(int), with its arguments as written. */
typedef struct {
  long tmpl;
  size_t first, last;
  int line;
  char **arg;
  size_t narg, carg;
  char *name; /* the instance's name: the template's name and the arguments */
} Use;

/* An instance a file asks for: the name a call expands to, and the call. */
typedef struct {
  size_t file;
  int line;
  long tmpl;
  char *name, *key;
  char **arg;
  size_t narg;
} Req;

/* "vec(int)" as the key that tells two calls of one template apart */
/* whether an instance's key, such as user(result), passes the template name as an argument: a
 * higher-kinded parameter is applied in the instance, and the caller that passed the name
 * imported it */
static int key_names_arg(const char *key, const char *name) {
  const char *p = strchr(key, '('), *s;
  size_t n = strlen(name);
  if (!p)
    return 0;
  for (s = p + 1; *s; s++)
    if ((s == p + 1 || s[-1] == ',' || s[-1] == ' ') && !strncmp(s, name, n) &&
        (s[n] == ',' || s[n] == ')'))
      return 1;
  return 0;
}

static char *call_key(const char *tmpl, char **arg, size_t narg) {
  Buf b = {0};
  size_t i;
  bputs(&b, tmpl);
  bputc(&b, '(');
  for (i = 0; i < narg; i++) {
    if (i)
      bputs(&b, ", ");
    bputs(&b, arg[i]);
  }
  bputc(&b, ')');
  return b.p;
}

/* The template calls in a file's code. Directives don't count, and neither do
 * member names (x.vec(1)). */
static void find_uses(const Mod *m, const Mod *ms, size_t n, Use **uv, size_t *nu,
                      size_t *cu) {
  size_t i, j, ntk = 0, ctk = 0, nal = 0, cal = 0;
  Tok *tk = NULL;
  size_t *tl = NULL, ntl = 0, ctl = 0; /* the indices of the templates in ms */
  char **al = NULL; /* per token: the name a define gives its call, "#define IntSet Set(IntOrd)" */
  /* a call inside a #define counts too: its tokens are read from the directive */
  for (i = 0; i < m->ntok; i++) {
    const Tok *k = &m->tok[i];
    if (k->kind == T_PP) {
      size_t cnt = 0, q, base = ntk, depth = 0;
      Tok *sub = lex(k->s + 1, k->len - 1, &cnt);
      for (q = 0; q < cnt; q++) {
        sub[q].line = k->line;
        PUSH(tk, ntk, ctk, sub[q]);
        PUSH(al, nal, cal, NULL);
      }
      /* a define whose whole body is one call names that call's instance */
      if (cnt >= 5 && tis(&sub[0], "define") && sub[1].kind == T_ID && sub[2].kind == T_ID &&
          tp(&sub[3], '(')) {
        int whole = 1;
        for (q = 3; q < cnt; q++) {
          if (tp(&sub[q], '('))
            depth++;
          else if (tp(&sub[q], ')') && --depth == 0 && q + 1 < cnt)
            whole = 0;
        }
        /* only a project file names an instance: a template's own defines (#define For
         * vec(T) in a trait impl) are its helpers, and keep their own names */
        if (whole && !m->is_inst && tp(&sub[cnt - 1], ')'))
          al[base + 2] = xstrndup(sub[1].s, sub[1].len);
      }
      free(sub);
    } else {
      PUSH(tk, ntk, ctk, *k);
      PUSH(al, nal, cal, NULL);
    }
  }
  for (j = 0; j < n; j++)
    if (ms[j].npar)
      PUSH(tl, ntl, ctl, j);
  for (i = 0; i < ntk; i++) {
    const Tok *k = &tk[i];
    long ti = -1;
    size_t depth = 0, x, a, q;
    Use u;
    char msg[512];
    if (k->kind != T_ID)
      continue;
    if (i > 0 && (tp(&tk[i - 1], '.') ||
                  (tk[i - 1].kind == T_P && tk[i - 1].len == 2 &&
                   tk[i - 1].s[0] == '-' && tk[i - 1].s[1] == '>')))
      continue;
    if (i + 1 >= ntk || !tp(&tk[i + 1], '('))
      continue;
    for (q = 0; q < ntl; q++)
      if (strlen(ms[tl[q]].modname) == k->len && !memcmp(ms[tl[q]].modname, k->s, k->len)) {
        ti = (long)tl[q];
        break;
      }
    if (ti < 0)
      continue;
    for (j = i + 1; j < ntk; j++) {
      if (tp(&tk[j], '('))
        depth++;
      else if (tp(&tk[j], ')') && --depth == 0)
        break;
    }
    if (j >= ntk)
      fail_at(m, k->line, "unclosed template call");
    memset(&u, 0, sizeof u);
    u.tmpl = ti;
    u.first = i;
    u.last = j;
    u.line = k->line;
    a = i + 2;
    for (x = i + 2; x <= j; x++)
      if (x == j || tp(&tk[x], ',')) {
        if (x - a != 1 || tk[a].kind != T_ID)
          fail_at(m, k->line,
                  "a template argument must be one identifier: typedef the type first");
        PUSH(u.arg, u.narg, u.carg, xstrndup(tk[a].s, tk[a].len));
        a = x + 1;
      }
    if (u.narg != ms[ti].npar) {
      snprintf(msg, sizeof msg, "'%s' takes %lu argument(s), not %lu", ms[ti].modname,
               (unsigned long)ms[ti].npar, (unsigned long)u.narg);
      fail_at(m, k->line, msg);
    }
    {
      Buf nb = {0};
      size_t x2;
      bputs(&nb, ms[ti].modname);
      for (x2 = 0; x2 < u.narg; x2++) {
        bputc(&nb, '_');
        bputs(&nb, u.arg[x2]);
      }
      if (al[i]) {
        free(nb.p);
        u.name = al[i];
        al[i] = NULL;
      } else
        u.name = nb.p;
    }
    PUSH(*uv, *nu, *cu, u);
    i = j;
  }
  for (i = 0; i < nal; i++)
    free(al[i]);
  free(al);
  free(tk);
  free(tl);
}


static void reject_templates(const Mod *ms, size_t n) {
  size_t i;
  for (i = 0; i < n; i++)
    if (ms[i].npar) {
      fprintf(stderr, "automod: %s: parametric modules need 'automod hub' or 'automod lsp'\n",
              ms[i].path);
      automod_bail();
    } else if (ms[i].npkimp || ms[i].npkexp) {
      fprintf(stderr, "automod: %s: package(NAME) needs 'automod hub' or 'automod lsp'\n",
              ms[i].path);
      automod_bail();
    }
}


/* Every template call in a non-template file becomes an instance, named by its
 * expansion. The templates are then dropped: only their instances are compiled. */
/* The parsed bodies of the functors in this run: a functor's result signature is checked
 * on its own names, before any application, and the signatures are parsed by then. */
static Mod **g_fshadow;
static size_t g_nfs, g_cfs;

static const Mod *find_sig(const Mod *ms, size_t n, const char *name);

/* A template whose parameters are signatures: a functor, which takes modules. */
static int is_functor(const Mod *m) {
  size_t i;
  for (i = 0; i < m->nparsig; i++)
    if (m->parsig[i])
      return 1;
  return 0;
}

static int in_list_c(const char **v, size_t n, const char *s) {
  size_t i;
  for (i = 0; i < n; i++)
    if (!strcmp(v[i], s))
      return 1;
  return 0;
}

/* The modules f sees: its imports, then what those export, transitively. The first
 * f->nimp are its imports, as written. */
static const char **visible_names(const Mod *ms, size_t n, const Mod *f, size_t *cnt) {
  const char **v = NULL;
  size_t *ex = NULL, nex = 0, cex = 0;
  size_t c = 0, p, x, k;
  *cnt = 0;
  for (k = 0; k < f->nimp; k++)
    PUSH(v, *cnt, c, f->imp[k]);
  /* only the modules that export anything can add names: a template's instances can be
   * many, and each of them is a visible name, so this scan must not go over every module */
  for (x = 0; x < n; x++)
    if (ms[x].nexp && ms[x].modname)
      PUSH(ex, nex, cex, x);
  for (p = 0; nex && p < *cnt; p++)
    for (k = 0; k < nex; k++) {
      const Mod *e = &ms[ex[k]];
      size_t j;
      if (strcmp(e->modname, v[p]))
        continue;
      for (j = 0; j < e->nexp; j++)
        if (!in_list_c(v, *cnt, e->exp[j]))
          PUSH(v, *cnt, c, e->exp[j]);
    }
  free(ex);
  return v;
}

/* A module's import or export list, with each template replaced by its instances. */
static void expand_names(Mod *ms, size_t n, char ***lp, size_t *np, size_t *cp) {
  char **ni = NULL;
  size_t nni = 0, cni = 0, x, j;
  for (x = 0; x < *np; x++) {
    size_t t;
    int tmpl = 0;
    /* a module and its template can share a name, so any entry with parameters makes it a template */
    for (t = 0; t < n; t++)
      if (ms[t].modname && ms[t].npar && !strcmp(ms[t].modname, (*lp)[x]))
        tmpl = 1;
    /* the name stays: it is the module that holds the template, and its unit is gated by the name */
    PUSH(ni, nni, cni, xstrdup((*lp)[x]));
    if (tmpl)
      for (j = 0; j < n; j++)
        if (ms[j].is_inst && !strcmp(ms[j].tmpl, (*lp)[x]))
          PUSH(ni, nni, cni, xstrdup(ms[j].modname));
  }
  *lp = ni;
  *np = nni;
  *cp = cni;
}

/* An export must be one of the module's imports, or a functor instance the module applies
 * itself, and only a module exports: not a template (import it where it's used) and not a
 * signature. Runs after the instances are made, so an applied name is one of them. */
static void check_exports(const Mod *ms, size_t n) {
  size_t i, k, x;
  for (i = 0; i < n; i++) {
    const Mod *m = &ms[i];
    if (!m->nexp)
      continue;
    if (m->signame)
      fail_at(m, m->expline, "a signature can't export: #define export is for a module");
    if (!m->modname)
      fail_at(m, m->expline, "#define export needs a #define module in the same file");
    if (m->npar)
      fail_at(m, m->expline, "a template can't export: import it and export it from the "
                             "module that uses it");
    for (k = 0; k < m->nexp; k++) {
      int imported = 0;
      char msg[256];
      for (x = 0; x < m->nimp; x++)
        if (!strcmp(m->imp[x], m->exp[k]))
          imported = 1;
      for (x = 0; !imported && x < n; x++)
        if (ms[x].is_inst && ms[x].callpath && ms[x].modname &&
            !strcmp(ms[x].modname, m->exp[k]) && !strcmp(ms[x].callpath, m->path))
          imported = 1;
      if (!imported) {
        snprintf(msg, sizeof msg, "export of %s needs #define import (%s)", m->exp[k],
                 m->exp[k]);
        fail_at(m, m->expline, msg);
      }
    }
  }
}

static Buf g_xmacro; /* NAME(T) macros of the templates, written at the top of the header */

/* NAME(float) at a call site: an explicit tuple of a manual function. Collected from the
 * project's files before the templates are expanded: each tuple makes one copy of the function
 * in every owner instance. */

static void xtup_add(const char *name, char **args, size_t nargs, size_t file, int line) {
  size_t k, v;
  for (k = 0; k < g_nxtup; k++) {
    int same = !strcmp(g_xtup[k].name, name) && g_xtup[k].nargs == nargs;
    for (v = 0; same && v < nargs; v++)
      same = !strcmp(g_xtup[k].args[v], args[v]);
    if (same)
      return;
  }
  {
    XTup x;
    x.name = xstrdup(name);
    x.file = file;
    x.line = line;
    x.nargs = nargs;
    x.canon = NULL;
    x.ncanon = x.ccanon = 0;
    x.args = xrealloc(NULL, nargs * sizeof *x.args);
    for (v = 0; v < nargs; v++)
      x.args[v] = xstrdup(args[v]);
    PUSH(g_xtup, g_nxtup, g_cxtup, x);
  }
}

/* the owner's arguments a tuple of manual function x carries before its own: the call names the
 * owner's type arguments, as it names the function's own */
static size_t tuple_owner_n(const Mod *tm) {
  return tm->npar;
}

/* whether a copy named name is already a module */
static int has_copy(const Mod *ms, size_t n, const char *name) {
  size_t i;
  for (i = 0; i < n; i++)
    if (ms[i].is_inst && ms[i].ispec && !strcmp(ms[i].ispec, name))
      return 1;
  return 0;
}

#if !defined(_WIN32)
/* the types pass's tuples: name, owner arguments, own arguments, and each parameter's C type. They're read as
 * explicit tuples, so the copies are made for them, and their dispatch types are the analyzer's. */
static void load_tuples(const char *path, const Mod *ms, size_t n) {
  size_t len = 0;
  char *text = slurp(path, &len), *s;
  if (!text)
    return;
  text = xstrndup(text, len);
  for (s = text; *s;) {
    char *e = strchr(s, '\n'), *f[6];
    size_t k = 0, v, file = 0;
    if (e)
      *e = 0;
    f[k++] = s;
    while (k < 6) {
      char *tab = strchr(f[k - 1], '\t');
      if (!tab)
        break;
      *tab = 0;
      f[k++] = tab + 1;
    }
    if (k == 6) {
      char **args = NULL;
      size_t nargs = 0, cargs = 0, x, i;
      char *list[2];
      int li;
      list[0] = f[1];
      list[1] = f[2];
      for (li = 0; li < 2; li++) {
        char *q = list[li];
        while (*q) {
          char *c = strchr(q, ',');
          size_t l = c ? (size_t)(c - q) : strlen(q);
          PUSH(args, nargs, cargs, xstrndup(q, l));
          q = c ? c + 1 : q + l;
        }
      }
      for (i = 0; i < n; i++)
        if (!strcmp(ms[i].path, f[4]))
          file = i;
      xtup_add(f[0], args, nargs, file, atoi(f[5]));
      for (x = g_nxtup; x-- > 0;)
        if (!strcmp(g_xtup[x].name, f[0]) && g_xtup[x].nargs == nargs) {
          int same = 1;
          for (v = 0; same && v < nargs; v++)
            same = !strcmp(g_xtup[x].args[v], args[v]);
          if (same) {
            if (!g_xtup[x].ncanon) {
              char *q = f[3];
              while (*q) {
                char *c = strchr(q, ';');
                size_t l = c ? (size_t)(c - q) : strlen(q);
                PUSH(g_xtup[x].canon, g_xtup[x].ncanon, g_xtup[x].ccanon, xstrndup(q, l));
                q = c ? c + 1 : q + l;
              }
            }
            break;
          }
        }
      for (v = 0; v < nargs; v++)
        free(args[v]);
      free(args);
    }
    if (!e)
      break;
    s = e + 1;
  }
  free(text);
}
#endif

static void collect_xtuples(const Mod *ms, size_t n) {
  size_t i, j, v;
  for (i = 0; i < g_nxtup; i++) {
    free(g_xtup[i].name);
    for (v = 0; v < g_xtup[i].nargs; v++)
      free(g_xtup[i].args[v]);
    free(g_xtup[i].args);
  }
  g_nxtup = 0;
  for (i = 0; i < n; i++) {
    const Mod *m = &ms[i];
    if (m->npar || !m->tok)
      continue;
    for (j = 0; j + 1 < m->ntok; j++) {
      size_t q = j + 2, na = 0;
      char **args = NULL;
      int ok = m->tok[j].kind == T_ID && tp(&m->tok[j + 1], '(');
      if (!ok)
        continue;
      if (j > 0 && (tp(&m->tok[j - 1], '.') ||
                    (m->tok[j - 1].kind == T_P && m->tok[j - 1].len == 2 &&
                     !memcmp(m->tok[j - 1].s, "->", 2))))
        continue;
      while (ok) {
        if (q >= m->ntok || m->tok[q].kind != T_ID) {
          ok = 0;
          break;
        }
        args = xrealloc(args, (na + 1) * sizeof *args);
        args[na++] = xstrndup(m->tok[q].s, m->tok[q].len);
        q++;
        if (q < m->ntok && tp(&m->tok[q], ',')) {
          q++;
          continue;
        }
        break;
      }
      if (ok && na && q + 1 < m->ntok && tp(&m->tok[q], ')') && tp(&m->tok[q + 1], '(')) {
        char *name = xstrndup(m->tok[j].s, m->tok[j].len);
        xtup_add(name, args, na, i, m->tok[j].line);
        free(name);
      }
      for (v = 0; v < na; v++)
        free(args[v]);
      free(args);
    }
  }
#if !defined(_WIN32)
  if (g_tuples_path)
    load_tuples(g_tuples_path, ms, n);
#endif
}

/* the value of the template's private #define of param, when it is one identifier */
static char *private_default(const char *src, size_t n, const char *param) {
  size_t i = 0, pl = strlen(param);
  while (i < n) {
    size_t e = i, j;
    while (e < n && src[e] != '\n')
      e++;
    j = i;
    while (j < e && (src[j] == ' ' || src[j] == '\t'))
      j++;
    if (e - j > 7 && !memcmp(src + j, "typedef", 7) && (src[j + 7] == ' ' || src[j + 7] == '\t')) {
      /* typedef int P; is P's default, like #define P int */
      size_t k = j + 7, v, w;
      while (k < e && (src[k] == ' ' || src[k] == '\t'))
        k++;
      v = k;
      while (k < e && (isalnum((unsigned char)src[k]) || src[k] == '_'))
        k++;
      if (k > v && !isdigit((unsigned char)src[v])) {
        char *val = xstrndup(src + v, k - v);
        while (k < e && (src[k] == ' ' || src[k] == '\t'))
          k++;
        w = k;
        while (k < e && (isalnum((unsigned char)src[k]) || src[k] == '_'))
          k++;
        if (k - w == pl && !memcmp(src + w, param, pl)) {
          while (k < e && (src[k] == ' ' || src[k] == '\t'))
            k++;
          if (k < e && src[k] == ';')
            return val;
        }
        free(val);
      }
    }
    if (e - j > 7 && !memcmp(src + j, "#define", 7) && (src[j + 7] == ' ' || src[j + 7] == '\t')) {
      size_t k = j + 7, v;
      while (k < e && (src[k] == ' ' || src[k] == '\t'))
        k++;
      if (e - k > pl && !memcmp(src + k, param, pl) && (src[k + pl] == ' ' || src[k + pl] == '\t')) {
        k += pl;
        while (k < e && (src[k] == ' ' || src[k] == '\t'))
          k++;
        v = k;
        while (k < e && (isalnum((unsigned char)src[k]) || src[k] == '_'))
          k++;
        if (k > v && !isdigit((unsigned char)src[v])) {
          size_t r = k;
          while (r < e && (src[r] == ' ' || src[r] == '\t'))
            r++;
          if (r == e || (r + 1 < e && src[r] == '/' && (src[r + 1] == '*' || src[r + 1] == '/')))
            return xstrndup(src + v, k - v);
        }
        return NULL;
      }
    }
    i = e + 1;
  }
  return NULL;
}

/* whether the template declares a struct, union, or enum named as the template, as struct vec(T) {...}:
 * then the editor's view of the file needs the type's name. A trait template has none. */
static int declares_own_tag(const Mod *tm) {
  const char *s = tm->src;
  size_t n = tm->srclen, i, ml = strlen(tm->modname);
  for (i = 0; i < n; i++) {
    size_t k = i, e;
    if (!(s[i] == 's' && n - i > 6 && !memcmp(s + i, "struct", 6)) &&
        !(s[i] == 'u' && n - i > 5 && !memcmp(s + i, "union", 5)) &&
        !(s[i] == 'e' && n - i > 4 && !memcmp(s + i, "enum", 4)))
      continue;
    k = i + (s[i] == 's' ? 6 : s[i] == 'u' ? 5 : 4);
    while (k < n && (s[k] == ' ' || s[k] == '\t'))
      k++;
    if (n - k < ml || memcmp(s + k, tm->modname, ml))
      continue;
    e = k + ml;
    if (e < n && (isalnum((unsigned char)s[e]) || s[e] == '_'))
      continue;
    while (e < n && (s[e] == ' ' || s[e] == '\t'))
      e++;
    if (e < n && s[e] == '(')
      return 1;
  }
  return 0;
}

/* the editor's name for a template's own type, from its private defaults; NULL when one has none */
static char *default_type_name(const Mod *tm) {
  Buf b = {0};
  size_t i;
  bputs(&b, tm->modname);
  for (i = 0; i < tm->npar; i++) {
    char *d = private_default(tm->src, tm->srclen, tm->par[i]);
    if (!d) {
      free(b.p);
      return NULL;
    }
    bfmt(&b, "_%s", d);
    free(d);
  }
  return b.p;
}

/* whether s[0..n) is one of the directive words automod reads (module, template, ...) */
static int name_is_keyword(const char *s, size_t n) {
  static const char *const kw[] = {"module", "template", "import", "export", "fileid", "signature", "type"};
  size_t i;
  for (i = 0; i < sizeof kw / sizeof kw[0]; i++)
    if (strlen(kw[i]) == n && !memcmp(s, kw[i], n))
      return 1;
  return 0;
}

/* whether the identifier name occurs as a whole word in s[0..n) */
static int text_mentions(const char *s, size_t n, const char *name) {
  size_t nl = strlen(name), i;
  for (i = 0; i + nl <= n; i++)
    if (!memcmp(s + i, name, nl) && (i == 0 || !(isalnum((unsigned char)s[i - 1]) || s[i - 1] == '_')) &&
        (i + nl == n || !(isalnum((unsigned char)s[i + nl]) || s[i + nl] == '_')))
      return 1;
  return 0;
}

/* blanks the bytes of buf from a to b, keeping its newlines, so line numbers stay put */
static void blank_span(char *buf, size_t a, size_t b) {
  size_t x;
  for (x = a; x < b; x++)
    if (buf[x] != '\n')
      buf[x] = ' ';
}

static void write_str(const char *path, const Buf *b);

/* blanks a declaration and the `// -- private` line just above it, which is the declaration's own: left
 * behind, the marker would make the next declaration private */
static void blank_marker(char *buf, size_t a) {
  size_t k = a;
  /* CRLF files end the marker's line with \r\n, so the \r is space too */
  while (k > 0 && (buf[k - 1] == ' ' || buf[k - 1] == '\t' || buf[k - 1] == '\n' || buf[k - 1] == '\r'))
    k--;
  if (k >= 13 && !memcmp(buf + k - 13, "// -- private", 13) &&
      (k == 13 || buf[k - 14] == '\n')) {
    size_t m = k - 13;
    blank_span(buf, m, k);
  }
}

static void blank_decl(char *buf, size_t a, size_t b) {
  blank_span(buf, a, b);
  blank_marker(buf, a);
}

static char **dir_names(const char *dir, size_t *n);
static void free_names(char **v, size_t n);

/* removes the units no module uses now: a module that lost its template member */
static void prune_units(const char *dir, const Mod *ms, size_t n) {
  size_t i, k, nn;
  char **names;
  Buf pat = {0};
  bfmt(&pat, "automod: unit for %s,", g_hub);
  names = dir_names(dir, &nn);
  for (i = 0; i < nn; i++) {
    const char *nm = names[i];
    size_t L = strlen(nm), len = 0, eol = 0, live = 0;
    char *p, *text;
    if (L < 3 || strcmp(nm + L - 2, ".c"))
      continue;
    p = join(dir, nm);
    text = slurp(p, &len);
    if (text) {
      while (eol < len && text[eol] != '\n')
        eol++;
      char *first = xstrndup(text, eol);
      if (strstr(first, pat.p)) {
        for (k = 0; k < n; k++)
          if (ms[k].unit) {
            const char *u = strrchr(ms[k].unit, '/');
            if (u && !strcmp(u + 1, nm))
              live = 1;
          }
        if (!live)
          remove(p);
      }
      free(first);
      free(text);
    }
    free(p);
  }
  free_names(names, nn);
  free(pat.p);
}

/* A module file with a template member, #define template <its name>, (T: type), is two units: the
 * module, which keeps the declarations that don't depend on the template's parameters, and the
 * template, which keeps those that do (classify_text). Each unit is a file of its own, with the
 * other's text blanked out, so the rest of the hub sees ordinary units. */
static void split_members(Mod **msp, size_t *np, size_t *cp, const char *root, const char *out) {
  size_t i, n0 = *np;
  for (i = 0; i < n0; i++) {
    Mod t, tm, tmp, nm_mod, nm_tpl;
    Tok fk;
    char *copy, *mtext, *ttext;
    size_t srclen_t;
    const char *q, *r, *e, *d;
    size_t k;
    Span *sp = NULL;
    size_t ns = 0, cs = 0;
    const char *path;
    size_t srclen;
    if (!(*msp)[i].has_mem)
      continue;
    path = (*msp)[i].path;
    srclen = (*msp)[i].srclen;
    copy = xstrndup((*msp)[i].src, srclen);
    t = load_text(path, copy, srclen, root);
    preprocess_local(&t);
    parse(&t);
    memset(&tm, 0, sizeof tm);
    memset(&fk, 0, sizeof fk);
    fk.line = (*msp)[i].mem_line;
    q = strstr((*msp)[i].mem_text, "template") + 8;
    while (*q == ' ' || *q == '\t')
      q++;
    while (idchar((unsigned char)*q))
      q++;
    r = q;
    e = (*msp)[i].mem_text + strlen((*msp)[i].mem_text);
    module_head(&tm, &fk, r, e, 1);
    mtext = xstrndup(copy, srclen);
    ttext = xstrndup(copy, srclen);
    srclen_t = srclen;
    /* the defaults, #define-like typedefs of the parameters, are the template's: the module's parse sees
     * them as ordinary typedefs, so they are found here, and kept out of the module's declarations */
    memset(&tmp, 0, sizeof tmp);
    tmp.src = copy;
    tmp.srclen = srclen;
    tmp.par = tm.par;
    tmp.npar = tm.npar;
    default_spans(&tmp, &sp, &ns, &cs);
    for (k = 0; k < ns; k++) {
      blank_decl(mtext, sp[k].soff, sp[k].eoff);
      /* the default stays in the template, for the editor, but its marker would make the template's next
       * declaration private */
      blank_marker(ttext, sp[k].soff);
    }
    {
      /* the group of each declaration: 0 is the module's, anything else the template's. A module declaration
       * that mentions a name the template declares is the template's too (a typedef of the template's
       * type, used by a function). Repeated until nothing moves. */
      size_t nit = t.nit;
      int *grp = xrealloc(NULL, (nit ? nit : 1) * sizeof *grp);
      int changed = 1;
      /* the #defines whose bodies depend on the template (#define For vec(T)): a declaration that uses
       * one of them depends on the template too */
      char **dn = NULL;
      size_t ndn = 0, cdn = 0;
      {
        size_t x = 0;
        while (x < srclen) {
          size_t e = x, q = x;
          while (e < srclen && copy[e] != '\n')
            e++;
          while (q < e && (copy[q] == ' ' || copy[q] == '\t'))
            q++;
          if (e - q > 7 && !memcmp(copy + q, "#define", 7)) {
            size_t r = q + 7, ns2;
            while (r < e && (copy[r] == ' ' || copy[r] == '\t'))
              r++;
            ns2 = r;
            while (r < e && (isalnum((unsigned char)copy[r]) || copy[r] == '_'))
              r++;
            if (r > ns2 && !name_is_keyword(copy + ns2, r - ns2) &&
                classify_text(copy + r, e - r, (*msp)[i].modname, tm.par, tm.npar) != 0)
              PUSH(dn, ndn, cdn, xstrndup(copy + ns2, r - ns2));
          }
          x = e + 1;
        }
      }
      for (k = 0; k < nit; k++) {
        const Item *it = &t.it[k];
        size_t dk;
        int isdef = 0;
        grp[k] = -1;
        if (it->kind != I_BODY || it->eoff <= it->soff)
          continue;
        for (dk = 0; dk < ns; dk++)
          if (it->soff >= sp[dk].soff && it->soff < sp[dk].eoff)
            isdef = 1;
        if (isdef)
          continue;
        grp[k] = classify_text(copy + it->soff, it->eoff - it->soff, (*msp)[i].modname, tm.par, tm.npar) != 0;
      }
      /* a template with a macro that depends on it (a trait's #define For vec(T)) may reach it through
       * macros the file can't be read for, so its declarations are all the template's */
      if (ndn)
        for (k = 0; k < nit; k++)
          if (grp[k] == 0)
            grp[k] = 1;
      while (changed) {
        changed = 0;
        for (k = 0; k < nit; k++) {
          const Item *it = &t.it[k];
          size_t j, di;
          if (grp[k] != 0)
            continue;
          for (di = 0; di < ndn; di++)
            if (text_mentions(copy + it->soff, it->eoff - it->soff, dn[di])) {
              grp[k] = 1;
              changed = 1;
            }
          if (grp[k] == 1)
            continue;
          for (j = 0; j < nit; j++) {
            const char *names[3];
            size_t q;
            if (grp[j] != 1)
              continue;
            names[0] = t.it[j].name;
            names[1] = t.it[j].def1;
            names[2] = t.it[j].def2;
            for (q = 0; q < 3; q++)
              if (names[q] && text_mentions(copy + it->soff, it->eoff - it->soff, names[q])) {
                grp[k] = 1;
                changed = 1;
              }
            if (grp[k] == 1)
              break;
          }
        }
      }
      for (k = 0; k < nit; k++) {
        const Item *it = &t.it[k];
        if (grp[k] < 0)
          continue;
        if (grp[k] == 1)
          blank_decl(mtext, it->soff, it->eoff);
        else
          blank_decl(ttext, it->soff, it->eoff);
      }
      free(grp);
      for (k = 0; k < ndn; k++)
        free(dn[k]);
      free(dn);
    }
    /* a #define that applies the template to its own parameters, such as #define For vec(T), is the
     * template's: the module's unit doesn't carry it */
    {
      size_t x = 0;
      size_t ml = strlen((*msp)[i].modname);
      while (x < srclen) {
        size_t e = x;
        const char *ln;
        size_t q;
        while (e < srclen && copy[e] != '\n')
          e++;
        ln = copy + x;
        q = 0;
        while (q < e - x && (ln[q] == ' ' || ln[q] == '\t'))
          q++;
        if (e - x - q > 7 && !memcmp(ln + q, "#define", 7)) {
          size_t r = q + 7;
          while (r < e - x && (ln[r] == ' ' || ln[r] == '\t'))
            r++;
          while (r < e - x && (isalnum((unsigned char)ln[r]) || ln[r] == '_'))
            r++;
          if (r + ml + 1 <= e - x) {
            size_t w;
            for (w = r; w + ml + 1 <= e - x; w++)
              if (!memcmp(ln + w, (*msp)[i].modname, ml) && ln[w + ml] == '(' &&
                  (w == 0 || !(isalnum((unsigned char)ln[w - 1]) || ln[w - 1] == '_'))) {
                blank_span(mtext, x, e);
                break;
              }
          }
        }
        x = e + 1;
      }
    }
    free(sp);
    blank_span(mtext, (*msp)[i].mem_off, (*msp)[i].mem_off + (*msp)[i].mem_len);
    d = strstr(copy, "#define module");
    if (d) {
      /* the template's directive takes the module's line, so it comes before the include, as a
       * template's directive does; the line count stays the same */
      size_t ds = (size_t)(d - copy), dl = strcspn(d, "\n");
      Buf nb = {0};
      blank_span(ttext, ds, ds + dl);
      blank_span(ttext, (*msp)[i].mem_off, (*msp)[i].mem_off + (*msp)[i].mem_len);
      bput(&nb, ttext, ds);
      bputs(&nb, (*msp)[i].mem_text);
      bput(&nb, ttext + ds + dl, srclen - ds - dl);
      free(ttext);
      ttext = nb.p;
      srclen_t = nb.n;
    }
    {
      /* the module's unit: the file's text as the build compiles it, with #line pointing at the file
       * and #include "mod.h" pointing at the header from .automod/units/ */
      Buf ub = {0}, up = {0}, full = {0};
      const char *base = strrchr((*msp)[i].noext, '/');
      const char *inc = "#include \"mod.h\"", *hit;
      char *hdr;
      base = base ? base + 1 : (*msp)[i].noext;
      bfmt(&up, "%s/units/%s.c", AUTO_DIR, base);
      hdr = out[0] == '/' ? xstrdup(out) : NULL;
      if (!hdr) {
        hdr = xrealloc(NULL, strlen(out) + 7);
        strcpy(hdr, "../../");
        strcat(hdr, out);
      }
      /* the unit is compiled, so the editor's overrides of the template's own names stay off in it */
      bfmt(&ub, "#define CMOD_IS_UNIT 1 /* automod: unit for %s, generated: do not edit */\n#line 1 ", g_hub);
      put_c_string(&ub, path);
      bputc(&ub, '\n');
      hit = strstr(mtext, inc);
      if (hit) {
        bput(&ub, mtext, (size_t)(hit - mtext));
        bfmt(&ub, "#include \"%s\"", hdr);
        bputs(&ub, hit + strlen(inc));
      } else
        bputs(&ub, mtext);
      if (root && *root)
        bfmt(&full, "%s/%s", root, up.p);
      else
        bfmt(&full, "%s", up.p);
      mkdirs(full.p);
      write_str(full.p, &ub);
      free(hdr);
      free(full.p);
      free(ub.p);
      nm_mod = load_text(path, mtext, srclen, root);
      nm_mod.unit = up.p;
    }
    nm_tpl = load_text(path, ttext, srclen_t, root);
    nm_tpl.aline = (*msp)[i].mem_line;
    if ((*msp)[i].pkg) {
      nm_mod.pkg = xstrdup((*msp)[i].pkg);
      nm_tpl.pkg = xstrdup((*msp)[i].pkg);
    }
    (*msp)[i] = nm_mod;
    PUSH(*msp, *np, *cp, nm_tpl);
    free(copy);
  }
}

/* a manual function that takes only its own type arguments, not the template's: a generic member, which
 * has no owner, so it's copied per explicit argument */
static int xit_is_generic(const Mod *tm, const XItem *x) {
  int b = classify_text(tm->src + x->soff, x->eoff - x->soff, tm->modname, tm->par, tm->npar);
  return (b & 1) == 0;
}

/* the start of a copy's text, as an instance's is: the copy names its module, and includes the header, so
 * it compiles on its own in source mode. Its body starts on line `line` of the template, as the padding
 * says. */
static void copy_head(Buf *ct, const char *path, const char *what, const char *cname, int line) {
  int pad;
  bputs(ct, "#line 1 ");
  put_c_string(ct, path);
  bfmt(ct, " /* automod: copy of %s, generated: do not edit */\n", what);
  bfmt(ct, "#define %s %s\n#include \"%s\"\n", g_mname, cname, g_hub);
  for (pad = 3; pad < line; pad++)
    bputc(ct, '\n');
}

/* the manual function item j of the template t (loaded from the template's file), recorded for the types pass */
static void record_mitem(const Mod *tm, const Mod *t, size_t j) {
  const Item *it = &t->it[j];
  MItem mi;
  size_t q;
  Buf dn = {0};
  mi.tmpl = xstrdup(tm->modname);
  mi.name = xstrdup(it->name);
  mi.ptext = xstrndup(t->src + it->pofs, it->peofs - it->pofs);
  mi.npar = tm->npar;
  mi.par = xrealloc(NULL, (tm->npar ? tm->npar : 1) * sizeof *mi.par);
  for (q = 0; q < tm->npar; q++)
    mi.par[q] = xstrdup(tm->par[q]);
  mi.nown = 0;
  mi.own = NULL;
  {
    size_t cown = 0;
    for (q = 0; q < it->nxpar; q++)
      if (name_index(tm->par, tm->npar, it->xpar[q], strlen(it->xpar[q])) < 0)
        PUSH(mi.own, mi.nown, cown, xstrdup(it->xpar[q]));
  }
  mi.ndpos = it->ndpos;
  mi.dpos = xrealloc(NULL, (it->ndpos ? it->ndpos : 1) * sizeof *mi.dpos);
  memcpy(mi.dpos, it->dpos, it->ndpos * sizeof *mi.dpos);
  if (it->manual)
    PUSH(g_mi, g_nmi, g_cmi, mi);
  bfmt(&dn, "%s_", it->name);
  PUSH(g_dnames, g_ndn, g_cdn, dn.p);
}

static void expand_templates(Mod **msp, size_t *np, size_t *cp, const char *gendir,
                             const char *root) {
  size_t i, q, nreq = 0, creq = 0, copy_start = 0, copy_end = 0;
  Req *req = NULL;
  g_nfs = 0;
  /* the buffer is freed, not just emptied: the header reads it as a string, and on Windows the
   * server builds in its own process, so an emptied buffer would still show the last build's text */
  free(g_xmacro.p);
  memset(&g_xmacro, 0, sizeof g_xmacro);
  g_nxsym = 0;
  g_ntdef = 0;
  g_nmdef = 0;
  collect_xtuples(*msp, *np);
  for (i = 0; i < *np; i++)
    if ((*msp)[i].npar && (*msp)[i].modname) {
      char *gm = gen_macro(&(*msp)[i]);
      char *dn = default_type_name(&(*msp)[i]);
      bfmt(&g_xmacro, "%s\n", gm);
      free(gm);
      if (dn) {
        TDef td;
        td.tmpl = xstrdup((*msp)[i].modname);
        td.name = dn;
        td.narg = (*msp)[i].npar;
        td.tag = declares_own_tag(&(*msp)[i]);
        PUSH(g_tdef, g_ntdef, g_ctdef, td);
      }
    }
  for (i = 0; i < *np; i++) {
    Mod *ms = *msp, t;
    size_t j, k, x;
    char *copy;
    if (!ms[i].npar)
      continue;
    for (x = 0; x < ms[i].nparsig; x++)
      if (ms[i].parsig[x] && !find_sig(ms, *np, ms[i].parsig[x])) {
        char msg[512];
        snprintf(msg, sizeof msg, "no signature '%s' for parameter %s", ms[i].parsig[x],
                 ms[i].par[x]);
        fail_at(&ms[i], ms[i].aline, msg);
      }

    copy = xstrndup(ms[i].src, ms[i].srclen);
    t = load_text(ms[i].path, copy, ms[i].srclen, root);
    preprocess_local(&t);
    parse(&t);
    if (getenv("AUTOMOD_CLASSIFY")) {
      size_t k2;
      for (k2 = 0; k2 < t.nit; k2++)
        if (t.it[k2].kind == I_BODY && t.it[k2].text)
          fprintf(stderr, "classify %s line %d group %d span %.40s\n", ms[i].modname, t.it[k2].oline,
                  classify_text(t.it[k2].text, strlen(t.it[k2].text), ms[i].modname, ms[i].par,
                                ms[i].npar),
                  t.src + t.it[k2].soff);
    }
    for (j = 1; j + 1 < t.ntok; j++) {
      /* a bare template name as a type is refused: the template's own type is written NAME(params) */
      int tag, decl;
      if (t.tok[j].kind != T_ID || t.tok[j].len != strlen(ms[i].modname) ||
          memcmp(t.tok[j].s, ms[i].modname, t.tok[j].len) || tp(&t.tok[j + 1], '('))
        continue;
      if (tp(&t.tok[j - 1], '.') || tp(&t.tok[j - 1], '>'))
        continue;
      tag = tis(&t.tok[j - 1], "struct") || tis(&t.tok[j - 1], "union") || tis(&t.tok[j - 1], "enum");
      decl = tis(&t.tok[j - 1], "const") ||
             ((tp(&t.tok[j - 1], ';') || tp(&t.tok[j - 1], '{') || tp(&t.tok[j - 1], '}') ||
               tp(&t.tok[j - 1], '(') || tp(&t.tok[j - 1], ',')) &&
              (tp(&t.tok[j + 1], '*') || t.tok[j + 1].kind == T_ID));
      if (tag || decl) {
        char msg[512];
        snprintf(msg, sizeof msg,
                 "'%s' is a template: write its own type as %s(params), e.g. struct %s(T) or %s(T)",
                 ms[i].modname, ms[i].modname, ms[i].modname, ms[i].modname);
        fail_at(&ms[i], t.tok[j].line, msg);
      }
    }
    if (is_functor(&t)) {
      Mod *keep = xrealloc(NULL, sizeof *keep);
      *keep = t;
      PUSH(g_fshadow, g_nfs, g_cfs, keep);
    }
    for (j = 0; j < t.nit; j++) {
      const char *names[3];
      if (t.it[j].macro)
        continue;
      if (t.it[j].nxpar) {
        /* NAME(T)(params): T is the template's parameter, and the macro NAME(T) makes the
         * instance's name. NAME(T, U)(params) with the function's own U is a manual function: one
         * copy per owner and explicit tuple, named by the call. */
        size_t q, nparam = 0, v;
        XItem x;
        if (strlen(t.it[j].name) <= strlen(ms[i].modname) ||
            strncmp(t.it[j].name, ms[i].modname, strlen(ms[i].modname)))
          fail_at(&ms[i], t.it[j].oline,
                  "a function with explicit type arguments must start with the template's name");
        for (q = 0; q < t.it[j].nxpar; q++)
          if (name_index(ms[i].par, ms[i].npar, t.it[j].xpar[q], strlen(t.it[j].xpar[q])) >= 0)
            nparam++;
        memset(&x, 0, sizeof x);
        x.name = xstrdup(t.it[j].name);
        x.nxpar = t.it[j].nxpar;
        x.manual = !nparam;
        x.soff = t.it[j].soff;
        x.eoff = t.it[j].eoff;
        x.line = t.it[j].oline;
        x.xpar = xrealloc(NULL, x.nxpar * sizeof *x.xpar);
        for (v = 0; v < x.nxpar; v++)
          x.xpar[v] = xstrdup(t.it[j].xpar[v]);
        PUSH(ms[i].xit, ms[i].nxit, ms[i].cxit, x);
        if (!nparam) {
          TDef md;
          md.tmpl = xstrdup(ms[i].modname);
          md.name = xstrdup(x.name);
          md.narg = 0;
          PUSH(g_mdef, g_nmdef, g_cmdef, md);
        }
        {
          XSym sy;
          sy.name = xstrdup(x.name);
          sy.path = xstrdup(ms[i].path);
          sy.line = x.line;
          PUSH(g_xsym, g_nxsym, g_cxsym, sy);
        }
        /* the macro: NAME(T) -> TMPL_T##suffix for a template's own parameters, and
         * NAME(A, B) -> the copy for owner A and the function's own type B */
        /* two levels, so the parameters are expanded before they are pasted (a #define T int
         * in the template's file must reach the name) */
        Buf *mb = &g_xmacro;
        if (!nparam && !xit_is_generic(&ms[i], &x)) {
          /* NAME(A.., B..) names the copy for the owner of the arguments A.., with the
           * function's own type arguments B..: option_map(int, float) is option_int_map_float */
          size_t o;
          bfmt(&g_xmacro, "#define %s(", x.name);
          for (o = 0; o < ms[i].npar; o++)
            bfmt(&g_xmacro, "A%lu, ", (unsigned long)o + 1);
          for (v = 0; v < x.nxpar; v++)
            bfmt(&g_xmacro, "%sB%lu", v ? ", " : "", (unsigned long)v + 1);
          bfmt(&g_xmacro, ") %s", ms[i].modname);
          for (o = 0; o < ms[i].npar; o++)
            bfmt(&g_xmacro, "##_##A%lu", (unsigned long)o + 1);
          if (strlen(x.name) > strlen(ms[i].modname))
            bfmt(&g_xmacro, "##%s", x.name + strlen(ms[i].modname));
          for (v = 0; v < x.nxpar; v++)
            bfmt(&g_xmacro, "##_##B%lu", (unsigned long)v + 1);
          bfmt(&g_xmacro, "\n");
          if (name_index(ms[i].decl, ms[i].ndecl, x.name, strlen(x.name)) < 0)
            PUSH(ms[i].decl, ms[i].ndecl, ms[i].cdecl, xstrdup(x.name));
          if (t.it[j].ndpos) {
            Op op;
            op.name = xstrdup(t.it[j].name);
            op.arity = t.it[j].arity;
            op.line = t.it[j].oline;
            op.ndpos = t.it[j].ndpos;
            op.dpos = xrealloc(NULL, op.ndpos * sizeof *op.dpos);
            memcpy(op.dpos, t.it[j].dpos, op.ndpos * sizeof *op.dpos);
            op.manual = 1;
            op.nown = t.it[j].nxpar;
            PUSH(ms[i].ops, ms[i].nops, ms[i].cops, op);
            record_mitem(&ms[i], &t, j);
          }
          continue;
        }
        bfmt(mb, "#define %s(", x.name);
        for (v = 0; v < x.nxpar; v++)
          bfmt(mb, "%s%s", v ? ", " : "", x.xpar[v]);
        bfmt(mb, ") CMOD_I_%s(", x.name);
        for (v = 0; v < x.nxpar; v++)
          bfmt(mb, "%s%s", v ? ", " : "", x.xpar[v]);
        bfmt(mb, ")\n#define CMOD_I_%s(", x.name);
        for (v = 0; v < x.nxpar; v++)
          bfmt(mb, "%s%s", v ? ", " : "", x.xpar[v]);
        bfmt(mb, ") ");
        if (nparam) {
          bfmt(mb, "%s_", ms[i].modname);
          for (v = 0; v < x.nxpar; v++)
            bfmt(mb, "##%s%s", x.xpar[v], v + 1 < x.nxpar ? "##_" : "");
          bfmt(mb, "##%s\n", x.name + strlen(ms[i].modname));
          if (name_index(ms[i].decl, ms[i].ndecl, x.name, strlen(x.name)) < 0)
            PUSH(ms[i].decl, ms[i].ndecl, ms[i].cdecl, xstrdup(x.name));
          if (t.it[j].ndpos) {
            Op op;
            op.name = xstrdup(t.it[j].name);
            op.arity = t.it[j].arity;
            op.line = t.it[j].oline;
            op.ndpos = t.it[j].ndpos;
            op.dpos = xrealloc(NULL, op.ndpos * sizeof *op.dpos);
            memcpy(op.dpos, t.it[j].dpos, op.ndpos * sizeof *op.dpos);
            op.manual = 0;
            op.nown = 0;
            PUSH(ms[i].ops, ms[i].nops, ms[i].cops, op);
            record_mitem(&ms[i], &t, j);
          }
        } else {
          bfmt(mb, "%s", x.name);
          for (v = 0; v < x.nxpar; v++)
            bfmt(mb, "_##%s", x.xpar[v]);
          bfmt(mb, "\n");
          if (name_index(ms[i].decl, ms[i].ndecl, x.name, strlen(x.name)) < 0)
            PUSH(ms[i].decl, ms[i].ndecl, ms[i].cdecl, xstrdup(x.name));
        }
        continue;
      }
      if (t.it[j].kind == I_MACRO &&
          (t.it[j].local || t.it[j].priv || name_index(ms[i].par, ms[i].npar, t.it[j].def1,
                                                        strlen(t.it[j].def1)) >= 0)) {
        /* a helper (undefined, or private), or a parameter's default: not checked, and
         * renamed only if it has the template's prefix, so instances don't collide */
        if (!t.it[j].local && name_index(ms[i].par, ms[i].npar, t.it[j].def1,
                                         strlen(t.it[j].def1)) < 0 &&
            prefixed(t.it[j].def1, ms[i].modname) &&
            name_index(ms[i].decl, ms[i].ndecl, t.it[j].def1, strlen(t.it[j].def1)) < 0)
          PUSH(ms[i].decl, ms[i].ndecl, ms[i].cdecl, xstrdup(t.it[j].def1));
        continue;
      }
      names[0] = t.it[j].name;
      names[1] = t.it[j].def1;
      names[2] = t.it[j].def2;
      for (k = 0; k < 3; k++) {
        char msg[512];
        if (!names[k])
          continue;
        if (!prefixed(names[k], ms[i].modname)) {
          if (ms[i].pkg && vendor_modules_mode(ms[i].pkg)) {
            /* a vendored package kept this name as written: an internal symbol, which a plain
             * module may declare. A template's instances would each declare it, so it must be
             * private there. */
            if (ms[i].npar) {
              snprintf(msg, sizeof msg,
                       "'%s' is internal to the vendored template %s: make it private "
                       "(// -- private), since each instance would declare it",
                       names[k], ms[i].modname);
              fail_at(&ms[i], t.it[j].oline, msg);
            }
          } else {
            snprintf(msg, sizeof msg,
                     "'%s' must start with '%s': a template's names are renamed per instance",
                     names[k], ms[i].modname);
            fail_at(&ms[i], t.it[j].oline, msg);
          }
        }
        if (name_index(ms[i].decl, ms[i].ndecl, names[k], strlen(names[k])) < 0)
          PUSH(ms[i].decl, ms[i].ndecl, ms[i].cdecl, xstrdup(names[k]));
      }
    }
  }

  /* a manual function's copies call templates with their own type arguments: option(U) with
   * U = float asks for option(float), as a call in the template's text would */
  copy_start = nreq;
  {
    size_t i2, g2;
    for (i2 = 0; i2 < *np; i2++) {
      const Mod *tm = &(*msp)[i2];
      size_t x2;
      if (!tm->npar)
        continue;
      for (x2 = 0; x2 < tm->nxit; x2++) {
        const XItem *x = &tm->xit[x2];
        size_t cnt = 0, k2;
        Tok *tk;
        if (!x->manual)
          continue;
        tk = lex(tm->src + x->soff, x->eoff - x->soff, &cnt);
        for (g2 = 0; g2 < g_nxtup; g2++) {
          if (strcmp(g_xtup[g2].name, x->name) ||
              g_xtup[g2].nargs != x->nxpar + (xit_is_generic(tm, x) ? 0 : tuple_owner_n(tm)))
            continue;
          for (k2 = 0; k2 + 3 < cnt; k2++) {
            size_t j2, mi = (size_t)-1, nb = 0, w;
            char **bind = NULL;
            if (tk[k2].kind != T_ID || !tp(&tk[k2 + 1], '('))
              continue;
            for (j2 = 0; j2 < *np; j2++)
              if ((*msp)[j2].npar && (*msp)[j2].modname && tk[k2].len == strlen((*msp)[j2].modname) &&
                  !memcmp(tk[k2].s, (*msp)[j2].modname, tk[k2].len))
                mi = j2;
            if (mi == (size_t)-1)
              continue;
            for (j2 = k2 + 2; j2 < cnt && !tp(&tk[j2], ')'); j2 += 2) {
              long ui;
              if (tk[j2].kind != T_ID) {
                nb = 0;
                break;
              }
              ui = name_index(x->xpar, x->nxpar, tk[j2].s, tk[j2].len);
              bind = xrealloc(bind, (nb + 1) * sizeof *bind);
              bind[nb++] = xstrdup(ui >= 0 ? g_xtup[g2].args[(xit_is_generic(tm, x) ? 0 : tuple_owner_n(tm)) + ui] : "");
              if (ui < 0) {
                nb = 0;
                break;
              }
              if (j2 + 1 < cnt && !tp(&tk[j2 + 1], ','))
                break;
            }
            if (nb && nb == (*msp)[mi].npar) {
              Req r;
              Buf nm = {0};
              bfmt(&nm, "%s", (*msp)[mi].modname);
              for (w = 0; w < nb; w++)
                bfmt(&nm, "_%s", bind[w]);
              r.file = i2;
              r.line = tk[k2].line;
              r.tmpl = (long)mi;
              r.name = nm.p;
              r.arg = bind;
              r.narg = nb;
              r.key = call_key((*msp)[mi].modname, bind, nb);
              PUSH(req, nreq, creq, r);
            } else {
              for (w = 0; w < nb; w++)
                free(bind[w]);
              free(bind);
            }
          }
        }
        free(tk);
      }
    }
  }
  /* a tuple that names its owner, option_map(int, float), requests the owner:
   * option(int) is made, as a call of option(int) would make it */
  size_t g4, i4, x4, w4;
  for (g4 = 0; g4 < g_nxtup; g4++)
    for (i4 = 0; i4 < *np; i4++) {
      const Mod *tm = &(*msp)[i4];
      if (!tm->npar)
        continue;
      for (x4 = 0; x4 < tm->nxit; x4++) {
        const XItem *x = &tm->xit[x4];
        Req r;
        Buf nm = {0};
        char **bind;
        if (!x->manual || strcmp(g_xtup[g4].name, x->name) || g_xtup[g4].nargs != x->nxpar + tm->npar)
          continue;
        bind = xrealloc(NULL, tm->npar * sizeof *bind);
        bfmt(&nm, "%s", tm->modname);
        for (w4 = 0; w4 < tm->npar; w4++) {
          bind[w4] = xstrdup(g_xtup[g4].args[w4]);
          bfmt(&nm, "_%s", bind[w4]);
        }
        r.file = g_xtup[g4].file;
        r.line = g_xtup[g4].line;
        r.tmpl = (long)i4;
        r.name = nm.p;
        r.arg = bind;
        r.narg = tm->npar;
        r.key = call_key(tm->modname, bind, tm->npar);
        PUSH(req, nreq, creq, r);
      }
    }
  copy_end = nreq;
  q = 0;
  {
    size_t scanned = 0, before;
    do {
      before = *np;
      for (i = scanned; i < before; i++) {
        Mod *ms = *msp;
        Use *uv = NULL;
        size_t nu = 0, cu = 0, u;
        if (ms[i].npar)
          continue;
        find_uses(&ms[i], ms, *np, &uv, &nu, &cu);
        if (!nu)
          continue;
        for (u = 0; u < nu; u++) {
          Req r;
          r.file = i;
          r.line = uv[u].line;
          r.tmpl = uv[u].tmpl;
          r.name = uv[u].name;
          r.arg = uv[u].arg;
          r.narg = uv[u].narg;
          r.key = call_key(ms[uv[u].tmpl].modname, r.arg, r.narg);
          PUSH(req, nreq, creq, r);
        }
      }
      scanned = before;
      for (; q < nreq; q++) {
        Mod *ms = *msp;
        long mi = find_module(ms, *np, req[q].name);
        if (mi < 0) {
          Inst in;
          memset(&in, 0, sizeof in);
          char *text;
          size_t len = 0;
          Mod im;
          in.tmpl = &ms[req[q].tmpl];
          in.inst = req[q].name;
          in.arg = req[q].arg;
          text = instantiate(in.tmpl, &in, &len);
          im = load_text_off(ms[req[q].tmpl].path, text, len, root, 1);
          im.is_inst = 1;
          im.ispec = req[q].key;
          im.sigline = ms[req[q].tmpl].sigline;
      if (is_functor(&ms[req[q].tmpl])) {
        size_t j, k2;
        const Mod *tm = &ms[req[q].tmpl];
        im.callpath = xstrdup(ms[req[q].file].path);
        im.callline = req[q].line;
        for (k2 = 0; k2 < im.nimp; k2++)
          for (j = 0; j < tm->nparsig; j++)
            if (tm->parsig[j] && !strcmp(im.imp[k2], tm->par[j])) {
              free(im.imp[k2]);
              im.imp[k2] = xstrdup(req[q].arg[j]);
            }
        for (j = 0; j < tm->nparsig; j++)
          if (tm->parsig[j]) {
            PUSH(im.fargs, im.nfargs, im.cfargs, xstrdup(req[q].arg[j]));
            PUSH(im.fsigs, im.nfsigs, im.cfsigs, xstrdup(tm->parsig[j]));
            PUSH(im.imp, im.nimp, im.cimp, xstrdup(req[q].arg[j]));
          }
      }
          {
            size_t o;
            for (o = 0; o < ms[req[q].tmpl].nsigs; o++)
              PUSH(im.sigs, im.nsigs, im.csigs, xstrdup(ms[req[q].tmpl].sigs[o]));
          }
          im.tmpl = xstrdup(ms[req[q].tmpl].modname);
          im.tmacro = gen_macro(&ms[req[q].tmpl]);

          im.aline = ms[req[q].tmpl].aline;
          {
            size_t o;
            for (o = 0; o < ms[req[q].tmpl].nops; o++) {
              Op op = ms[req[q].tmpl].ops[o];
              op.name = xstrdup(op.name);
              op.dpos = xrealloc(NULL, op.ndpos * sizeof *op.dpos);
              memcpy(op.dpos, ms[req[q].tmpl].ops[o].dpos, op.ndpos * sizeof *op.dpos);
              PUSH(im.ops, im.nops, im.cops, op);
            }
          }
          im.rel = xstrdup(req[q].name);
          im.noext = join(gendir, req[q].name);
          if (ms[req[q].tmpl].pkg)
            im.pkg = xstrdup(ms[req[q].tmpl].pkg);
          pkg_expand(&im, *msp, *np);
          PUSH(*msp, *np, *cp, im);
          {
            /* each copy of a manual function is a module: it imports its owner and the instances
             * it calls, and no owner imports a copy, so the copies can't form a cycle */
            const Mod *tm = &ms[req[q].tmpl];
            size_t x3, g3;
            for (x3 = 0; x3 < tm->nxit; x3++) {
              const XItem *x = &tm->xit[x3];
              if (!x->manual)
                continue;
              for (g3 = 0; g3 < g_nxtup; g3++) {
                Inst c;
                Buf suf = {0}, cname = {0}, ct = {0};
                size_t w, cr, on = tuple_owner_n(tm), off;
                Mod cm;
                int owner_ok = 1;
                if (strcmp(g_xtup[g3].name, x->name) || g_xtup[g3].nargs != x->nxpar + on)
                  continue;
                /* the tuple names its owner: this copy is for that owner alone */
                for (w = 0; w < on; w++)
                  if (w >= req[q].narg || strcmp(g_xtup[g3].args[w], req[q].arg[w]))
                    owner_ok = 0;
                if (!owner_ok)
                  continue;
                off = on;
                for (w = off; w < g_xtup[g3].nargs; w++)
                  bfmt(&suf, "%s%s", w > off ? "_" : "", g_xtup[g3].args[w]);
                bfmt(&cname, "%s%s_%s", req[q].name, x->name + strlen(tm->modname), suf.p);
                if (has_copy(*msp, *np, cname.p))
                  continue;
                memset(&c, 0, sizeof c);
                c.tmpl = tm;
                c.inst = req[q].name;
                c.arg = req[q].arg;
                c.fpar = x->xpar;
                c.farg = g_xtup[g3].args + off;
                c.nfpar = x->nxpar;
                c.mname = x->name;
                c.msuffix = suf.p;
                /* the function starts on its own line in the template: the copy's lines are
                 * counted from the first line, so pad it there and the symbol table is right */
                copy_head(&ct, tm->path, x->name, cname.p, x->line);
                inst_text(&ct, tm->src + x->soff, x->eoff - x->soff, &c);
                bfmt(&ct, "\n#define %s %s\n", g_mname, cname.p);
                cm = load_text_off(tm->path, ct.p, ct.n, root, 1);
                cm.is_inst = 1;
                cm.ispec = xstrdup(cname.p);
                cm.tmpl = xstrdup(tm->modname);
                PUSH(cm.imp, cm.nimp, cm.cimp, xstrdup(req[q].name));
                for (cr = copy_start; cr < copy_end; cr++)
                  if ((long)req[cr].file == req[q].tmpl)
                    PUSH(cm.imp, cm.nimp, cm.cimp, xstrdup(req[cr].name));
                cm.sigline = tm->sigline;
                PUSH(*msp, *np, *cp, cm);
              }
            }
          }
        } else if (!(ms[mi].is_inst && !strcmp(ms[mi].ispec, req[q].key))) {
          char msg[512];
          snprintf(msg, sizeof msg, "the name '%s' is already used by another module",
                   req[q].name);
          fail_at(&ms[req[q].file], req[q].line, msg);
        }
      }
    } while (*np > before);
  /* a generic member is copied for each explicit argument: it has no owner, so its name is its own and
   * its arguments' (box_get(int) is box_get_int). The indices are read again after each copy, since adding a
   * module can move the array. */
  {
    size_t i3, x3, g3, w3;
    for (i3 = 0; i3 < *np; i3++) {
      if (!(*msp)[i3].npar || !(*msp)[i3].modname)
        continue;
      for (x3 = 0; x3 < (*msp)[i3].nxit; x3++) {
        XItem xc;
        if (!(*msp)[i3].xit[x3].manual || !xit_is_generic(&(*msp)[i3], &(*msp)[i3].xit[x3]))
          continue;
        xc = (*msp)[i3].xit[x3];
        for (g3 = 0; g3 < g_nxtup; g3++) {
          Inst c;
          Buf suf = {0}, cname = {0}, ct = {0};
          Mod cm;
          size_t cr;
          const Mod *tm = &(*msp)[i3];
          if (strcmp(g_xtup[g3].name, xc.name) || g_xtup[g3].nargs != xc.nxpar)
            continue;
          for (w3 = 0; w3 < g_xtup[g3].nargs; w3++)
            bfmt(&suf, "%s%s", w3 ? "_" : "", g_xtup[g3].args[w3]);
          bfmt(&cname, "%s_%s", xc.name, suf.p);
          if (has_copy(*msp, *np, cname.p)) {
            free(suf.p);
            free(cname.p);
            continue;
          }
          memset(&c, 0, sizeof c);
          c.tmpl = tm;
          c.inst = tm->modname;
          c.fpar = xc.xpar;
          c.farg = g_xtup[g3].args;
          c.nfpar = xc.nxpar;
          c.mname = xc.name;
          c.msuffix = suf.p;
          copy_head(&ct, tm->path, xc.name, cname.p, xc.line);
          inst_text(&ct, tm->src + xc.soff, xc.eoff - xc.soff, &c);
          bfmt(&ct, "\n#define %s %s\n", g_mname, cname.p);
          cm = load_text_off(tm->path, ct.p, ct.n, root, 1);
          cm.is_inst = 1;
          cm.ispec = xstrdup(cname.p);
          cm.tmpl = xstrdup(tm->modname);
          for (cr = copy_start; cr < copy_end; cr++)
            if (req[cr].file == i3)
              PUSH(cm.imp, cm.nimp, cm.cimp, xstrdup(req[cr].name));
          cm.sigline = tm->sigline;
          PUSH(*msp, *np, *cp, cm);
          free(suf.p);
          free(cname.p);
        }
      }
    }
  }
  }

  for (q = 0; q < nreq; q++) {
    const Mod *f = &(*msp)[req[q].file];
    char msg[512];
    size_t x;
    int imported = 0;
    const char **vis;
    size_t nv;
    vis = visible_names(*msp, *np, f, &nv);
    for (x = 0; x < nv; x++)
      if (!strcmp(vis[x], (*msp)[req[q].tmpl].modname) || !strcmp(vis[x], req[q].name))
        imported = 1;
    free(vis);
    if (f->is_inst && !strcmp(f->tmpl, (*msp)[req[q].tmpl].modname))
      imported = 1; /* an instance calls its own template: that is its own macro */
    if (f->npar && f->modname && !strcmp(f->modname, (*msp)[req[q].tmpl].modname))
      imported = 1; /* a template calls its own template: the instance it makes is its own */
    if (f->is_inst && key_names_arg(f->ispec, (*msp)[req[q].tmpl].modname))
      imported = 1;
    if (!imported) {
      snprintf(msg, sizeof msg, "calls %s but doesn't import it: add #define import (%s)",
               req[q].key, (*msp)[req[q].tmpl].modname);
      fail_at(f, req[q].line, msg);
    }
  }

  check_exports(*msp, *np);
  /* importing a template means importing each of its instances */
  for (i = 0; i < *np; i++) {
    Mod *ms = *msp;
    if (ms[i].npar)
      continue;
    expand_names(ms, *np, &ms[i].imp, &ms[i].nimp, &ms[i].cimp);
    expand_names(ms, *np, &ms[i].exp, &ms[i].nexp, &ms[i].cexp);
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

#define CMOD_MAXIMP CMOD_IMPORT_MAX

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
/* The path to file to, from directory from. Both are normalized, and both are
 * absolute or both relative; NULL when they aren't. */
static char *relpath(const char *from, const char *to) {
  Buf b = {0};
  const char *f = from, *t = to;
  if ((from[0] == '/') != (to[0] == '/'))
    return NULL;
  for (;;) {
    const char *fe = f, *te = t;
    size_t fl, tl;
    if (!*f || !*t)
      break;
    while (*fe && *fe != '/')
      fe++;
    while (*te && *te != '/')
      te++;
    fl = (size_t)(fe - f);
    tl = (size_t)(te - t);
    if (fl != tl || memcmp(f, t, fl))
      break;
    f = *fe ? fe + 1 : fe;
    t = *te ? te + 1 : te;
  }
  while (*f) {
    bputs(&b, "../");
    while (*f && *f != '/')
      f++;
    if (*f)
      f++;
  }
  bputs(&b, t);
  return b.p ? b.p : xstrdup("");
}

/* an included project file, as a path from the header's directory hdir */
static char *inc_rel(const Mod *m, const char *inc, const char *hdir) {
  Buf x = {0};
  char *d = dirof(m->path), *target, *from, *rel, *r;
  if (*d) {
    bputs(&x, d);
    bputc(&x, '/');
  }
  bputs(&x, inc);
  target = normpath(x.p);
  from = normpath(hdir);
  rel = relpath(from, target);
  r = rel ? rel : xstrdup(target);
  free(d);
  free(target);
  free(from);
  free(x.p);
  return r;
}

/* an included project header, named relative to the header's directory hdir */
static char *hub_include(const Mod *m, const Item *it, const char *hdir) {
  Buf o = {0}, q = {0};
  char *hit = NULL;
  if (it->inc) {
    bputc(&q, '"');
    bputs(&q, it->inc);
    bputc(&q, '"');
    hit = strstr(it->text, q.p);
  }
  if (hit) {
    char *r = inc_rel(m, it->inc, hdir);
    bput(&o, it->text, (size_t)(hit - it->text));
    bputc(&o, '"');
    bputs(&o, r);
    bputc(&o, '"');
    bputs(&o, hit + q.n);
    free(r);
  } else
    bputs(&o, it->text);
  free(q.p);
  return o.p;
}

/* An instance's source file, for templates=source: its includes are written as paths from
 * the folder it's in, and the hub's header is named by its path from there. */
static char *instance_source(const Mod *m, const char *gdir, const char *out, size_t *len) {
  Buf o = {0};
  size_t n = 0, i, pos = 0;
  Tok *t = lex(m->src, m->srclen, &n);
  for (i = 0; i < n; i++) {
    const Tok *k = &t[i];
    const char *p, *e, *q = NULL, *qe = NULL;
    if (k->kind != T_PP)
      continue;
    p = k->s + 1;
    e = k->s + k->len;
    while (p < e && (*p == ' ' || *p == '\t'))
      p++;
    if (e - p >= 7 && !memcmp(p, "include", 7)) {
      q = memchr(p + 7, '"', (size_t)(e - p - 7));
      if (q)
        qe = memchr(q + 1, '"', (size_t)(e - q - 1));
    }
    if (q && qe) {
      char *name = xstrndup(q + 1, (size_t)(qe - q - 1)), *rel;
      const char *base = strrchr(name, '/');
      base = base ? base + 1 : name;
      if (!strcmp(base, g_hub)) {
        char *from = normpath(gdir), *to = normpath(out);
        rel = relpath(from, to);
        if (!rel)
          rel = xstrdup(out);
        free(from);
        free(to);
      } else
        rel = inc_rel(m, name, gdir);
      bput(&o, m->src + pos, k->off - pos);
      bputs(&o, "#include \"");
      bputs(&o, rel);
      bputc(&o, '"');
      bput(&o, qe + 1, (size_t)(k->s + k->len - (qe + 1)));
      pos = k->off + k->len;
      free(rel);
      free(name);
    }
  }
  bput(&o, m->src + pos, m->srclen - pos);
  free(t);
  *len = o.n;
  return o.p ? o.p : xstrdup("");
}

/* One statement of an instance's source, tokens a..e (e is its ';' or closing
 * '}'). A function (fn) or a function declaration gets static inline, so each file
 * that sees the instance has its own copy. A variable must be static: the header
 * gives each file its own copy, so an extern or shared variable can't work. */
static void inst_stmt(const Mod *m, const Tok *t, size_t a, size_t e, int fn,
                      unsigned char *mark) {
  size_t j, firstp = (size_t)-1;
  int d = 0, stat = 0, inl = 0, ext = 0, agg = 0, eq = 0;
  if (a >= e || tis(&t[a], "typedef") || tis(&t[a], "_Static_assert") ||
      tis(&t[a], "static_assert"))
    return;
  for (j = a; j < e; j++) {
    const Tok *k = &t[j];
    if (k->kind == T_PP)
      continue;
    if (tp(k, '(') || tp(k, '[') || tp(k, '{')) {
      if (d == 0 && tp(k, '{'))
        agg = 1;
      if (d == 0 && tp(k, '(') && !eq && firstp == (size_t)-1)
        firstp = j;
      d++;
    } else if (tp(k, ')') || tp(k, ']') || tp(k, '}'))
      d--;
    else if (d == 0 && tp(k, '='))
      eq = 1;
    else if (d == 0 && k->kind == T_ID) {
      if (tis(k, "static"))
        stat = 1;
      else if (tis(k, "inline") || tis(k, "__inline") || tis(k, "__inline__"))
        inl = 1;
      else if (tis(k, "extern"))
        ext = 1;
    }
  }
  if (stat)
    return;
  if (fn) {
    mark[a] = inl ? 2 : 1;
    return;
  }
  if (firstp != (size_t)-1 && !(firstp + 1 < e && tp(&t[firstp + 1], '*'))) {
    if (firstp == a + 1)
      return; /* a macro call, not a declaration */
    if (ext)
      fail_at(m, t[a].line - 1,
              "extern is not allowed in a template: its definitions go in the header");
    mark[a] = inl ? 2 : 1;
    return;
  }
  if (agg && !eq)
    return; /* a struct, union or enum definition */
  if (e - a == 2 && (tis(&t[a], "struct") || tis(&t[a], "union") || tis(&t[a], "enum")))
    return;
  fail_at(m, t[a].line - 1,
          "a template's variables must be static: each file that sees the instance has "
          "its own copy");
}

/* An instance's header text: its source, with the module and import lines and the hub
 * include left out, the other includes rewritten for the header's directory, and
 * each definition made static (see inst_stmt). The source's own lines are kept, so
 * the #line marker still maps errors to the template. */
static void inst_paste(Buf *o, const Mod *m, const char *hdir) {
  size_t n = 0, i, st = (size_t)-1, prev = (size_t)-1, pos = 0;
  Tok *t = lex(m->src, m->srclen, &n);
  unsigned char *mark = calloc(n ? n : 1, 1);
  int brc = 0, par = 0, brk = 0, fn = 0;
  if (!mark)
    die("out of memory", NULL);
  for (i = 0; i < n; i++) {
    if (t[i].kind == T_PP)
      continue;
    if (st == (size_t)-1) {
      st = i;
      fn = 0;
    }
    if (tp(&t[i], '('))
      par++;
    else if (tp(&t[i], ')'))
      par--;
    else if (tp(&t[i], '['))
      brk++;
    else if (tp(&t[i], ']'))
      brk--;
    else if (tp(&t[i], '{')) {
      if (brc == 0 && par == 0 && prev != (size_t)-1 && tp(&t[prev], ')'))
        fn = 1;
      brc++;
    } else if (tp(&t[i], '}')) {
      if (brc > 0 && --brc == 0 && fn) {
        inst_stmt(m, t, st, i, 1, mark);
        st = (size_t)-1;
      }
    } else if (tp(&t[i], ';') && brc == 0 && par == 0 && brk == 0) {
      inst_stmt(m, t, st, i, 0, mark);
      st = (size_t)-1;
    }
    prev = i;
  }
  for (i = 0; i < n; i++) {
    const Tok *k = &t[i];
    size_t end = k->off + k->len;
    if (k->kind == T_PP) {
      const char *p = k->s + 1, *e = k->s + k->len, *q = NULL, *qe = NULL;
      size_t wl = 0;
      const char *w = pp_word(k, "define", &wl);
      while (p < e && (*p == ' ' || *p == '\t'))
        p++;
      if (e - p >= 7 && !memcmp(p, "include", 7)) {
        q = memchr(p + 7, '"', (size_t)(e - p - 7));
        if (q)
          qe = memchr(q + 1, '"', (size_t)(e - q - 1));
      }
      if (w && (wis(w, wl, g_mname) || wis(w, wl, g_tname) || wis(w, wl, g_iname) ||
                wis(w, wl, "fileid") || wis(w, wl, "export"))) {
        bput(o, m->src + pos, k->off - pos);
        put_newlines(o, k->s, k->len);
        pos = end;
      } else if (q && qe) {
        char *name = xstrndup(q + 1, (size_t)(qe - q - 1));
        const char *base = strrchr(name, '/');
        base = base ? base + 1 : name;
        bput(o, m->src + pos, k->off - pos);
        if (!strcmp(base, g_hub))
          put_newlines(o, k->s, k->len);
        else {
          char *rel = inc_rel(m, name, hdir);
          bputs(o, "#include \"");
          bputs(o, rel);
          bputc(o, '"');
          bput(o, qe + 1, (size_t)(k->s + k->len - (qe + 1)));
          free(rel);
        }
        free(name);
        pos = end;
      }
      continue;
    }
    if (mark[i]) {
      bput(o, m->src + pos, k->off - pos);
      bputs(o, mark[i] == 2 ? "static " : "static inline ");
      pos = k->off;
    }
  }
  bput(o, m->src + pos, m->srclen - pos);
  free(mark);
  free(t);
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
/* Does the text so far end in the keyword const? If so it's taken off the buffer, so the
 * caller can write it after the type it qualifies. */
static int ends_in_const(Buf *o) {
  size_t e = o->n, b;
  while (e > 0 && isspace((unsigned char)o->p[e - 1]))
    e--;
  if (e < 5 || memcmp(o->p + e - 5, "const", 5))
    return 0;
  b = e - 5;
  if (b > 0 && idchar((unsigned char)o->p[b - 1]))
    return 0;
  o->n = b;
  o->p[o->n] = 0;
  return 1;
}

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
      if (al && al->text[0] && al->text[strlen(al->text) - 1] == '*' && ends_in_const(o)) {
        /* const applies to the pointer: const Set_t (Set_t a pointer) is struct X * const */
        bputs(o, al->text);
        bputs(o, " const");
      } else if (al)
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
/* A copy of text with the identifiers that start with from_ renamed to to_: a signature's
 * Ordered_compare becomes O_compare for a parameter O. */
static void bput_renamed(Buf *b, const char *text, const char *from, const char *to) {
  size_t fl = strlen(from), i = 0, n = strlen(text);
  while (i < n) {
    if (idstart((unsigned char)text[i])) {
      size_t e = i;
      while (e < n && idchar((unsigned char)text[e]))
        e++;
      if (e - i > fl && !memcmp(text + i, from, fl) && text[i + fl] == '_') {
        bputs(b, to);
        bput(b, text + i + fl, e - i - fl);
      } else
        bput(b, text + i, e - i);
      i = e;
    } else
      bputc(b, text[i++]);
  }
}

/* For a functor, the module's own file (and only that: the test is CMOD_THIS, which an
 * instance's file never equals) gets its parameters' names, as declarations: a parameter O
 * of signature Ordered gets O_t and O_compare, so the body reads without a placeholder of
 * the author's. A type the signature leaves incomplete gets a complete placeholder body,
 * since the body stores it by value. Nothing here is compiled into an instance. */
static void emit_param_names(Buf *pub, const Mod *m, const Mod *ms, size_t n) {
  size_t k, j;
  int open = 0;
  for (k = 0; k < m->npar; k++) {
    const Mod *sg;
    if (!m->parsig || !m->parsig[k])
      continue;
    sg = find_sig(ms, n, m->parsig[k]);
    if (!sg)
      continue;
    if (!open) {
      bfmt(pub, "#if CMOD_EQ(CMOD_THIS, %s)\n", m->modname);
      open = 1;
    }
    for (j = 0; j < sg->nit; j++) {
      Buf line = {0};
      const char *t;
      bput_renamed(&line, sg->it[j].text, m->parsig[k], m->par[k]);
      bputs(pub, line.p ? line.p : "");
      bputc(pub, '\n');
      t = strstr(line.p ? line.p : "", "struct ");
      if (t && !strchr(line.p, '{')) {
        const char *tag = t + 7;
        size_t tl = 0;
        while (tag[tl] && idchar((unsigned char)tag[tl]))
          tl++;
        bfmt(pub, "struct %.*s { int automod_placeholder; };\n", (int)tl, tag);
      }
      free(line.p);
    }
  }
  if (open)
    bputs(pub, "#endif\n");
}

static void build_module(const Mod *ms, size_t lo, size_t hi,
                         const char *hdir, Buf *pub) {
  char **seen = NULL;
  size_t ns = 0, cs = 0, f, i, k, j, no = 0, nL = 0, cL = 0;
  const Item **L = NULL;
  const Mod **LF = NULL;
  size_t nLF = 0, cLF = 0;
  int *state;
  size_t *ord;
  char *mod = mod_macro(ms[lo].modname);
  int inst = ms[lo].is_inst && g_templates == TPL_INLINE;
  for (f = lo; !inst && f < hi; f++)
    for (i = 0; i < ms[f].nexp; i++)
      bfmt(pub, "/* automod: exports %s */\n", ms[f].exp[i]);
  for (f = lo; !inst && f < hi; f++)
    for (i = 0; i < ms[f].nit; i++) {
      char *t;
      if (ms[f].it[i].kind != I_INC)
        continue;
      t = hub_include(&ms[f], &ms[f].it[i], hdir);
      if (in_list(seen, ns, t))
        free(t);
      else {
        bputs(pub, t);
        PUSH(seen, ns, cs, t);
      }
    }
  for (f = lo; !inst && f < hi; f++)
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
      if (it->kind != I_BODY || (it->priv && !inst) || !it->tag)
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
      if (!inst && it->kind == I_BODY && !it->priv && it->is_type) {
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
      bfmt(&cond, "!CMOD_EQ(CMOD_THIS, %s)", ms[lo].modname);
    if (g_unity == UNITY_ON) {
      if (LF[x]->fid)
        bfmt(&cond, " && !defined(CMOD_IN_UNIT_F_%s)", LF[x]->fid);
      else
        bfmt(&cond, " && !defined(CMOD_IN_UNIT_M_%s)", ms[lo].modname);
    }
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
  if (inst)
    inst_paste(pub, &ms[lo], hdir);
  for (f = lo; !inst && f < hi; f++) {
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
/* The module name, for ordering: a file that defines no module sorts as "". */
static const char *mod_name(const Mod *m) {
  return m->modname ? m->modname : "";
}

/* Compares the name a with the first len bytes of s, as strcmp would compare a with s. */
static int name_cmp(const char *a, const char *s, size_t len) {
  int c = strncmp(a, s, len);
  if (c)
    return c;
  return a[len] ? 1 : 0;
}

/* The index of the first module in ms (sorted by name) whose name is at least the
 * first len bytes of name. */
static size_t name_lower_n(const Mod *ms, size_t n, const char *name, size_t len) {
  size_t lo = 0, hi = n;
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2;
    if (name_cmp(mod_name(&ms[mid]), name, len) < 0)
      lo = mid + 1;
    else
      hi = mid;
  }
  return lo;
}

static size_t name_lower(const Mod *ms, size_t n, const char *name) {
  return name_lower_n(ms, n, name, strlen(name));
}

/* find_module for ms sorted by name, as run_hub leaves them: the same index, found by
 * binary search */
static long find_module_sorted(const Mod *ms, size_t n, const char *name) {
  size_t i = name_lower(ms, n, name);
  if (i < n && ms[i].modname && !strcmp(ms[i].modname, name))
    return (long)i;
  return -1;
}

/* The group named name, among the groups of ms in name order, or -1. */
static long group_named(const Mod *ms, const size_t *gl, size_t ng, const char *name) {
  size_t lo = 0, hi = ng;
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2;
    if (strcmp(mod_name(&ms[gl[mid]]), name) < 0)
      lo = mid + 1;
    else
      hi = mid;
  }
  if (lo < ng && !strcmp(mod_name(&ms[gl[lo]]), name))
    return (long)lo;
  return -1;
}

static void order_groups(const Mod *ms, const size_t *gl, const size_t *gh,
                         size_t ng, size_t g, int *state, size_t *ord, size_t *no) {
  size_t x, k;
  if (state[g])
    return;
  state[g] = 1;
  for (x = gl[g]; x < gh[g]; x++)
    for (k = 0; k < ms[x].nimp; k++) {
      long j = group_named(ms, gl, ng, ms[x].imp[k]);
      size_t j2;
      if (j >= 0 && (size_t)j != g)
        order_groups(ms, gl, gh, ng, (size_t)j, state, ord, no);
      /* importing a template means importing its instances, which must come before this group */
      for (j2 = 0; j2 < ng; j2++) {
        size_t y;
        if (j2 == g)
          continue;
        for (y = gl[j2]; y < gh[j2]; y++)
          if (ms[y].is_inst && ms[y].tmpl && !strcmp(ms[y].tmpl, ms[x].imp[k])) {
            order_groups(ms, gl, gh, ng, j2, state, ord, no);
            break;
          }
      }
    }
  ord[(*no)++] = g;
}

static void write_str(const char *path, const Buf *b) {
  write_if_changed(path, b->p ? b->p : "", b->n);
}

/* 1 if no instance before i, from index from on, comes from the same template */
static int first_of_tmpl(const Mod *ms, size_t from, size_t i) {
  size_t j;
  for (j = from; j < i; j++)
    if (ms[j].is_inst && !strcmp(ms[j].tmpl, ms[i].tmpl))
      return 0;
  return 1;
}

/* The instances a module's public API uses, by index in ms: a name in the API is the
 * instance's name, or a call of its template that makes its name (vec(float) in a return
 * type). Built once for all modules, so the hub looks it up rather than lexing a module
 * again for each instance. */
typedef struct {
  size_t *v, n, c;
} Uses;

static void uses_add(Uses *u, size_t x) {
  PUSH(u->v, u->n, u->c, x);
}

static int uses_has(const Uses *u, size_t x) {
  size_t lo = 0, hi = u->n;
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2;
    if (u->v[mid] < x)
      lo = mid + 1;
    else
      hi = mid;
  }
  return lo < u->n && u->v[lo] == x;
}

typedef struct {
  const char *key;
  size_t idx;
} InstKey;

static int inst_key_cmp(const void *a, const void *b) {
  return strcmp(((const InstKey *)a)->key, ((const InstKey *)b)->key);
}

static int uint_cmp(const void *a, const void *b) {
  size_t x = *(const size_t *)a, y = *(const size_t *)b;
  return x < y ? -1 : x > y;
}

/* The key of the call of name at tk[t]: the name, then its arguments as written. */
static char *call_key_at(const Tok *tk, size_t cn, size_t t) {
  Buf call = {0};
  size_t u = t + 2, depth = 0;
  int first = 1;
  bput(&call, tk[t].s, tk[t].len);
  bputc(&call, '(');
  for (; u < cn; u++) {
    if (tp(&tk[u], ')') && depth == 0)
      break;
    if (tp(&tk[u], '('))
      depth++;
    else if (tp(&tk[u], ')'))
      depth--;
    else if (tp(&tk[u], ',') && depth == 0) {
      bputs(&call, ", ");
      first = 1;
    } else if (tk[u].kind == T_ID) {
      if (!first)
        bputs(&call, ", ");
      bput(&call, tk[u].s, tk[u].len);
      first = 0;
    }
  }
  bputc(&call, ')');
  return call.p;
}


static Uses *api_uses_build(const Mod *ms, size_t n) {
  Uses *all = xrealloc(NULL, (n ? n : 1) * sizeof *all);
  InstKey *keys = NULL;
  size_t nk = 0, ck = 0, x;
  memset(all, 0, (n ? n : 1) * sizeof *all);
  for (x = 0; x < n; x++)
    if (ms[x].is_inst && ms[x].ispec) {
      InstKey k;
      k.key = ms[x].ispec;
      k.idx = x;
      PUSH(keys, nk, ck, k);
    }
  qsort(keys, nk, sizeof *keys, inst_key_cmp);
  for (x = 0; x < n; x++) {
    size_t i;
    for (i = 0; i < ms[x].nit; i++) {
      const Item *it = &ms[x].it[i];
      size_t cn = 0, t;
      Tok *tk;
      if (it->priv || !it->text)
        continue;
      tk = lex(it->text, strlen(it->text), &cn);
      for (t = 0; t < cn; t++) {
        size_t y;
        if (tk[t].kind != T_ID)
          continue;
        for (y = name_lower_n(ms, n, tk[t].s, tk[t].len);
             y < n && !name_cmp(mod_name(&ms[y]), tk[t].s, tk[t].len); y++)
          uses_add(&all[x], y);
        if (t + 1 < cn && tp(&tk[t + 1], '(') && nk) {
          char *key = call_key_at(tk, cn, t);
          InstKey probe, *hit;
          probe.key = key;
          hit = bsearch(&probe, keys, nk, sizeof *keys, inst_key_cmp);
          if (hit)
            uses_add(&all[x], hit->idx);
          free(key);
        }
      }
      free(tk);
    }
    qsort(all[x].v, all[x].n, sizeof *all[x].v, uint_cmp);
    {
      size_t r = 0, w;
      for (w = 0; w < all[x].n; w++)
        if (w == 0 || all[x].v[w] != all[x].v[w - 1])
          all[x].v[r++] = all[x].v[w];
      all[x].n = r;
    }
  }
  free(keys);
  return all;
}

static void uses_free(Uses *all, size_t n) {
  size_t x;
  for (x = 0; x < n; x++)
    free(all[x].v);
  free(all);
}

/* The instances module i sees, in index order: those it imports by template or by
 * name, and those a module it imports has in its public API. Each module is looked up
 * directly, so the list costs the imports, not every instance. */
/* The modules being sorted by template name, for inst_by_tmpl's comparison. */
static const Mod *sort_mods;

static int by_tmpl_cmp(const void *a, const void *b) {
  return strcmp(sort_mods[*(const size_t *)a].tmpl, sort_mods[*(const size_t *)b].tmpl);
}

/* The instances, sorted by their template's name: byt[], with count nt. */
static size_t *inst_by_tmpl(const Mod *ms, size_t n, size_t *nt) {
  size_t *v = NULL, c = 0, x;
  *nt = 0;
  for (x = 0; x < n; x++)
    if (ms[x].is_inst && ms[x].tmpl)
      PUSH(v, *nt, c, x);
  sort_mods = ms;
  qsort(v, *nt, sizeof *v, by_tmpl_cmp);
  return v;
}

static size_t *sees_build(const Mod *ms, size_t n, const Uses *uses, const size_t *byt,
                          size_t nt, const Mod *i, size_t *cnt) {
  size_t *v = NULL, c = 0, k, j;
  *cnt = 0;
  for (k = 0; k < i->nimp; k++) {
    const char *imp = i->imp[k];
    size_t x, lo = 0, hi = nt;
    for (x = name_lower(ms, n, imp); x < n && !strcmp(mod_name(&ms[x]), imp); x++) {
      for (j = 0; j < uses[x].n; j++)
        if (ms[uses[x].v[j]].is_inst)
          PUSH(v, *cnt, c, uses[x].v[j]);
      if (ms[x].is_inst)
        PUSH(v, *cnt, c, x);
    }
    while (lo < hi) {
      size_t mid = lo + (hi - lo) / 2;
      if (strcmp(ms[byt[mid]].tmpl, imp) < 0)
        lo = mid + 1;
      else
        hi = mid;
    }
    for (j = lo; j < nt && !strcmp(ms[byt[j]].tmpl, imp); j++)
      PUSH(v, *cnt, c, byt[j]);
  }
  qsort(v, *cnt, sizeof *v, uint_cmp);
  {
    size_t r = 0, w;
    for (w = 0; w < *cnt; w++)
      if (w == 0 || v[w] != v[w - 1])
        v[r++] = v[w];
    *cnt = r;
  }
  return v;
}

/* The base type of the parameter at position dpos of the instance function fname, as written in the
 * instance's own text ("struct vec_int *"), and whether it's a pointer. NULL if the instance has none. */
static char *dispatch_type(const Mod *k, const char *fname, size_t dpos, int *isptr) {
  size_t f;
  for (f = 0; f < k->nit; f++) {
    const Item *it = &k->it[f];
    size_t cnt = 0, i, depth = 0, cur = 0, st, en = (size_t)-1, q, nidx = 0, cidx = 0;
    size_t *idx = NULL;
    Tok *t;
    Buf b = {0};
    int ptr = 0;
    if (it->is_type || !it->name || strcmp(it->name, fname) || !it->text || !*it->text)
      continue;
    t = lex(it->text, strlen(it->text), &cnt);
    /* the parameter list is the one after the operation's name: a return type may be a call */
    for (i = 0; i + 1 < cnt; i++)
      if (t[i].kind == T_ID && t[i].len == strlen(fname) && !memcmp(t[i].s, fname, t[i].len) &&
          tp(&t[i + 1], '('))
        break;
    if (i + 1 >= cnt) {
      free(t);
      continue;
    }
    i++;
    st = i + 1;
    for (i = st; i < cnt; i++) {
      if (t[i].kind == T_PP)
        continue;
      if (depth == 0 && (tp(&t[i], ',') || tp(&t[i], ')'))) {
        if (cur == dpos) {
          en = i;
          break;
        }
        if (tp(&t[i], ')'))
          break;
        cur++;
        st = i + 1;
        continue;
      }
      if (tp(&t[i], '('))
        depth++;
      else if (tp(&t[i], ')'))
        depth--;
    }
    if (en == (size_t)-1) {
      free(t);
      continue;
    }
    for (q = st; q < en; q++)
      if (t[q].kind != T_PP && !tis(&t[q], "const")) {
        PUSH(idx, nidx, cidx, q);
        if (tp(&t[q], '*'))
          ptr = 1;
      }
    /* a trailing name goes: after a '*', or after a type name that isn't a tag keyword */
    if (nidx >= 2 && t[idx[nidx - 1]].kind == T_ID) {
      const Tok *pv = &t[idx[nidx - 2]];
      if (tp(pv, '*') || (pv->kind == T_ID && !tis(pv, "struct") && !tis(pv, "union") &&
                          !tis(pv, "enum")))
        nidx--;
    }
    for (q = 0; q < nidx; q++) {
      if (q)
        bputc(&b, ' ');
      bput(&b, t[idx[q]].s, t[idx[q]].len);
    }
    free(idx);
    free(t);
    if (!b.n) {
      free(b.p);
      continue;
    }
    bputc(&b, 0);
    *isptr = ptr;
    return b.p;
  }
  return NULL;
}

/* One argument of a dispatch: the candidates' types at a position, and the function each one selects. A
 * pointer's type is written with and without const, so the const and the plain pointer both match. */
typedef struct {
  char *fn;  /* the function the instance's copy is */
  char **ty; /* per dispatch position: the parameter's C type, without a leading const for a pointer */
  int *ptr;  /* per position: whether it's a pointer, so the const variant matches too */
} DInst;
typedef struct {
  char *ty, *body;
} DEnt;
typedef struct {
  char *ty;
  size_t k;
} DVar;

/* The dispatch expression for op from the dispatch position level on, over the candidates kset. The
 * candidates with the same type at this position share a branch, which cascades through the next position
 * with only them, so the search narrows by argument order. c11 writes a _Generic, builtin a chain of
 * __builtin_choose_expr. A type no candidate has is automod_no_instance, an int, so calling it is the error. */
static char *join3p(const char *a, const char *b) {
  char *r = xrealloc(NULL, strlen(a) + strlen(b) + 1);
  strcpy(r, a);
  strcat(r, b);
  return r;
}

static Buf dispatch_expr(const Op *op, const DInst *di, const size_t *kset, size_t nk, size_t level, int c11) {
  Buf e = {0};
  DVar *vs = NULL;
  DEnt *ents = NULL;
  size_t j, x, q, r, nv = 0, cv = 0, nent = 0, ce = 0;
  for (j = 0; j < nk; j++)
    for (x = 0; x < (size_t)(di[kset[j]].ptr[level] ? 2 : 1); x++) {
      DVar v;
      v.ty = x ? join3p("const ", di[kset[j]].ty[level]) : xstrdup(di[kset[j]].ty[level]);
      v.k = kset[j];
      PUSH(vs, nv, cv, v);
    }
  for (q = 0; q < nv; q++) {
    size_t *sub = NULL, ns = 0, cs = 0;
    DEnt en;
    int seen = 0;
    for (r = 0; r < q && !seen; r++)
      seen = !strcmp(vs[r].ty, vs[q].ty);
    if (seen)
      continue;
    for (r = q; r < nv; r++) {
      size_t z;
      int dup = 0;
      if (strcmp(vs[r].ty, vs[q].ty))
        continue;
      for (z = 0; z < ns && !dup; z++)
        dup = sub[z] == vs[r].k;
      if (!dup)
        PUSH(sub, ns, cs, vs[r].k);
    }
    en.ty = xstrdup(vs[q].ty);
    if (level + 1 == op->ndpos) {
      en.body = xstrdup(di[sub[0]].fn);
    } else {
      Buf inner = dispatch_expr(op, di, sub, ns, level + 1, c11);
      en.body = inner.p;
    }
    PUSH(ents, nent, ce, en);
    free(sub);
  }
  if (c11) {
    bfmt(&e, "_Generic((a%d), ", op->dpos[level] + 1);
    for (q = 0; q < nent; q++)
      bfmt(&e, "%s: %s, ", ents[q].ty, ents[q].body);
    bputs(&e, "default: automod_no_instance)");
  } else {
    bputs(&e, "automod_no_instance");
    for (q = nent; q-- > 0;) {
      Buf n = {0};
      /* a conditional decays a function designator to its pointer, as _Generic does */
      bfmt(&n, "__builtin_choose_expr(__builtin_types_compatible_p(__typeof__(1 ? (a%d) : (a%d)), %s), %s, %s)",
           op->dpos[level] + 1, op->dpos[level] + 1, ents[q].ty, ents[q].body, e.p);
      free(e.p);
      e = n;
    }
  }
  for (q = 0; q < nent; q++) {
    free(ents[q].ty);
    free(ents[q].body);
  }
  free(ents);
  for (q = 0; q < nv; q++)
    free(vs[q].ty);
  free(vs);
  return e;
}

/* the copy of a manual function for the tuple g: the owner instance's name, then the function's suffix and its
 * own arguments: option_int_map_float. -1 if the owner has no instance, so there's no copy */
static long tuple_instance(const Mod *ms, size_t n, const char *tmpl, const Op *op, size_t g, char **fn) {
  size_t nowner = g_xtup[g].nargs - op->nown, v, k;
  char *key = call_key(tmpl, g_xtup[g].args, nowner);
  Buf b = {0};
  for (k = 0; k < n; k++)
    if (ms[k].is_inst && ms[k].ispec && !strcmp(ms[k].ispec, key) && !strcmp(ms[k].tmpl, tmpl))
      break;
  free(key);
  if (k == n)
    return -1;
  bfmt(&b, "%s%s", ms[k].modname, op->name + strlen(tmpl));
  for (v = nowner; v < g_xtup[g].nargs; v++)
    bfmt(&b, "_%s", g_xtup[g].args[v]);
  *fn = b.p;
  return (long)k;
}

static void emit_dispatch(Buf *h, const Mod *ms, size_t n, size_t first) {
  size_t i, j, k;
  if (g_dispatch == DISP_OFF)
    return;
  bputs(h, "extern int automod_no_instance;\n");
  for (i = first; i < n; i++) {
    if (!ms[i].is_inst || !first_of_tmpl(ms, first, i))
      continue;
    for (j = 0; j < ms[i].nops; j++) {
      const Op *op = &ms[i].ops[j];
      const char *suffix = op->name + strlen(ms[i].tmpl) + 1;
      size_t ar = (size_t)op->arity, a, nk = 0, ck = 0, ndi, g;
      size_t *kset = NULL;
      DInst *di;
      Buf e = {0}, params = {0}, args = {0};
      if (ar == 0 || op->ndpos == 0)
        continue;
      ndi = op->manual ? g_nxtup : n;
      di = xrealloc(NULL, (ndi ? ndi : 1) * sizeof *di);
      memset(di, 0, (ndi ? ndi : 1) * sizeof *di);
      if (op->manual) {
        /* the tuples of the function: each copy's parameter types are the analyzer's, from the types pass */
        for (g = 0; g < g_nxtup; g++) {
          size_t p2;
          char *fn = NULL;
          int ok = 1;
          if (strcmp(g_xtup[g].name, op->name) || g_xtup[g].nargs < op->nown || !g_xtup[g].ncanon)
            continue;
          if (tuple_instance(ms, n, ms[i].tmpl, op, g, &fn) < 0) {
            free(fn);
            continue;
          }
          di[g].fn = fn;
          di[g].ty = xrealloc(NULL, op->ndpos * sizeof *di[g].ty);
          di[g].ptr = xrealloc(NULL, op->ndpos * sizeof *di[g].ptr);
          for (p2 = 0; p2 < op->ndpos && ok; p2++) {
            const char *c;
            size_t at = (size_t)op->dpos[p2];
            if (at >= g_xtup[g].ncanon) {
              ok = 0;
              break;
            }
            c = g_xtup[g].canon[at];
            if (c[strlen(c) - 1] == '*') {
              di[g].ptr[p2] = 1;
              di[g].ty[p2] = xstrdup(!strncmp(c, "const ", 6) ? c + 6 : c);
            } else {
              di[g].ptr[p2] = 0;
              di[g].ty[p2] = xstrdup(c);
            }
          }
          if (ok)
            PUSH(kset, nk, ck, g);
        }
      } else {
        for (k = 0; k < n; k++) {
          Buf fnb = {0};
          size_t p2;
          int ok = 1;
          if (!ms[k].is_inst || strcmp(ms[k].tmpl, ms[i].tmpl))
            continue;
          bfmt(&fnb, "%s_%s", ms[k].modname, suffix);
          di[k].fn = fnb.p;
          di[k].ty = xrealloc(NULL, op->ndpos * sizeof *di[k].ty);
          memset(di[k].ty, 0, op->ndpos * sizeof *di[k].ty);
          di[k].ptr = xrealloc(NULL, op->ndpos * sizeof *di[k].ptr);
          memset(di[k].ptr, 0, op->ndpos * sizeof *di[k].ptr);
          for (p2 = 0; p2 < op->ndpos && ok; p2++) {
            int isptr = 0;
            char *base = dispatch_type(&ms[k], fnb.p, (size_t)op->dpos[p2], &isptr);
            if (!base)
              ok = 0;
            else {
              di[k].ty[p2] = base;
              di[k].ptr[p2] = isptr;
            }
          }
          if (ok)
            PUSH(kset, nk, ck, k);
        }
      }
      e = dispatch_expr(op, di, kset, nk, 0, g_dispatch == DISP_C11);
      for (a = 1; a <= ar; a++) {
        bfmt(&params, "%sa%lu", a > 1 ? ", " : "", (unsigned long)a);
        bfmt(&args, "%sa%lu", a > 1 ? ", " : "", (unsigned long)a);
      }
      bfmt(h, "#if !CMOD_EQ(CMOD_THIS, %s)\n#line %d ", ms[i].tmpl, op->line);
      put_c_string(h, ms[i].path);
      bfmt(h, "\n#define %s_(%s) (%s)(%s)\n#endif\n", op->name, params.p, e.p, args.p);
      for (k = 0; k < ndi; k++)
        if (di[k].fn) {
          size_t x;
          free(di[k].fn);
          for (x = 0; x < op->ndpos; x++)
            free(di[k].ty[x]);
          free(di[k].ty);
          free(di[k].ptr);
        }
      free(di);
      free(kset);
      free(e.p);
      free(params.p);
      free(args.p);
    }
  }
}

/* whether the first line of the file at path contains needle */
static int first_line_has(const char *path, const char *needle) {
  char line[256] = "";
  FILE *f = fopen(path, "r");
  if (!f)
    return 0;
  if (!fgets(line, sizeof line, f))
    line[0] = '\0';
  fclose(f);
  return strstr(line, needle) != NULL;
}

/* The names in dir, without "." and "..", for prune. A folder that can't be read has none.
 * Free them with free_names. */
static char **dir_names(const char *dir, size_t *n) {
  char **v = NULL;
  size_t c = 0;
  *n = 0;
#if defined(_WIN32)
  struct _finddata_t fd;
  intptr_t h;
  char *pat = join(dir, "*");
  h = _findfirst(pat, &fd);
  free(pat);
  if (h != -1) {
    do {
      if (fd.name[0] != '.')
        PUSH(v, *n, c, xstrdup(fd.name));
    } while (_findnext(h, &fd) == 0);
    _findclose(h);
  }
#else
  DIR *d = opendir(dir);
  struct dirent *e;
  while (d && (e = readdir(d)) != NULL)
    if (strcmp(e->d_name, ".") && strcmp(e->d_name, ".."))
      PUSH(v, *n, c, xstrdup(e->d_name));
  if (d)
    closedir(d);
#endif
  return v;
}

static void free_names(char **v, size_t n) {
  size_t i;
  for (i = 0; i < n; i++)
    free(v[i]);
  free(v);
}

static int path_is_dir(const char *path) {
#if defined(_WIN32)
  struct _stat st;
  return _stat(path, &st) == 0 && (st.st_mode & _S_IFDIR);
#else
  struct stat st;
  return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

/* whether unity/group<k>.c is one of the ng groups this run writes */
static int unity_keep(const char *name, size_t ng) {
  size_t k;
  for (k = 0; k < ng; k++) {
    char want[64];
    snprintf(want, sizeof want, "group%lu.c", (unsigned long)k);
    if (!strcmp(name, want))
      return 1;
  }
  return 0;
}


/* Removes what an older run wrote: the instance sources (an instance is in the
 * header now, so none is written, and every marked file is stale), the fragments of a
 * module that is gone, and with sigs the .pub.sig files of older runs. Only files that
 * carry this header's marker are removed; the rest is the user's. */
static void prune(const char *dir, const Mod *ms, size_t n, int sigs, size_t ng) {
  size_t i, k, nn;
  char **names;
  Buf pat = {0}, md = {0};
  bfmt(&pat, "automod: instance for %s,", g_hub);
  names = dir_names(dir, &nn);
  for (i = 0; i < nn; i++) {
    const char *nm = names[i];
    size_t L = strlen(nm), len = 0, eol = 0;
    char *p, *text, *line;
    if (L < 3 || strcmp(nm + L - 2, ".c"))
      continue;
    p = join(dir, nm);
    text = slurp(p, &len);
    if (text) {
      while (eol < len && text[eol] != '\n')
        eol++;
      line = xstrndup(text, eol);
      if (strstr(line, pat.p)) {
        int live = 0;
        if (g_templates == TPL_SOURCE)
          for (k = 0; k < n; k++)
            if (ms[k].is_inst && strlen(ms[k].modname) + 2 == L &&
                !memcmp(nm, ms[k].modname, L - 2))
              live = 1;
        if (!live)
          remove(p);
      }
      free(line);
      free(text);
    }
    free(p);
  }
  free_names(names, nn);
  bfmt(&md, "%s/mods", dir);
  if (sigs) {
    /* signatures from older runs: a module's fragment is its signature now */
    names = dir_names(md.p, &nn);
    for (i = 0; i < nn; i++) {
      const char *nm = names[i];
      size_t L = strlen(nm);
      int keep = 0;
      if (L <= 8 || strcmp(nm + L - 8, ".pub.sig"))
        continue;
      for (k = 0; k < n; k++)
        if (ms[k].modname && strlen(ms[k].modname) == L - 8 &&
            !memcmp(nm, ms[k].modname, L - 8))
          keep = 1;
      /* with fragments on, no signature is written, so any left over goes */
      if (g_fragments == FRAG_ON || !keep) {
        char *p = join(md.p, nm);
        remove(p);
        free(p);
      }
    }
    free_names(names, nn);
  }
  /* mods/: a module's fragment (<name>.h) goes when its module does. Only fragments
   * with this header's marker on their first line are removed, so a file of the user's
   * in mods/ stays. */
  {
    Buf fpat = {0};
    bfmt(&fpat, "automod: fragment of %s,", g_hub);
    names = dir_names(md.p, &nn);
    for (i = 0; i < nn; i++) {
      const char *nm = names[i];
      size_t L = strlen(nm);
      int live = 0;
      char *p;
      if (L < 3 || strcmp(nm + L - 2, ".h"))
        continue;
      p = join(md.p, nm);
      if (first_line_has(p, fpat.p)) {
        for (k = 0; k < n; k++)
          if (ms[k].modname && strlen(ms[k].modname) == L - 2 &&
              !memcmp(nm, ms[k].modname, L - 2))
            live = 1;
        if (g_fragments == FRAG_OFF || !live)
          remove(p);
      }
      free(p);
    }
    free_names(names, nn);
    free(fpat.p);
  }
  /* unity/: a group file of an older run goes unless this run writes it */
  if (sigs) {
    Buf ud = {0}, upat = {0};
    bfmt(&ud, "%s/unity", dir);
    bfmt(&upat, "automod: unity group of %s,", g_hub);
    names = dir_names(ud.p, &nn);
    for (i = 0; i < nn; i++) {
      const char *nm = names[i];
      size_t L = strlen(nm);
      char *p;
      if (L < 3 || strcmp(nm + L - 2, ".c"))
        continue;
      p = join(ud.p, nm);
      if (!unity_keep(nm, ng) && first_line_has(p, upat.p))
        remove(p);
      free(p);
    }
    free_names(names, nn);
    free(ud.p);
    free(upat.p);
  }
  free(pat.p);
  free(md.p);
}

/* The condition under which module `name` is in a translation unit (the #if of its
 * header block): its own file, an import of it, and for an instance an import of its
 * template, or of the instance, or a module whose API uses it. An instance's code uses
 * the modules it imports, so those are in the unit wherever the instance is. */
static void gate_of(Buf *g, const Mod *ms, const Uses *uses, size_t n, size_t first,
                    const char *name, int depth) {
  size_t x, k;
  bfmt(g, "CMOD_EQ(CMOD_THIS, %s) || CMOD_HAS(%s, %s)", name, name, g_iname);
  for (x = first; x < n; x++)
    if (ms[x].pkg && ms[x].modname && !strcmp(ms[x].modname, name)) {
      bfmt(g, " || CMOD_HAS(CMOD_PKG_%s, %s)", ms[x].pkg, g_iname);
      break;
    }
  for (x = first; x < n; x++) {
    if (!ms[x].is_inst || !ms[x].modname || strcmp(ms[x].modname, name))
      continue;
    bfmt(g, " || CMOD_HAS(%s, %s)", ms[x].tmpl, g_iname);
    for (k = first; k < n; k++)
      if (k != x && uses_has(&uses[k], x))
        bfmt(g, " || CMOD_HAS(%s, %s)", ms[k].modname, g_iname);
  }
  if (depth >= 8)
    return;
  for (x = first; x < n; x++) {
    if (!ms[x].is_inst || !ms[x].modname || strcmp(ms[x].modname, name))
      continue;
    for (k = first; k < n; k++) {
      size_t i;
      if (ms[k].is_inst || !ms[k].modname)
        continue;
      for (i = 0; i < ms[k].nexp; i++)
        if (!strcmp(ms[k].exp[i], ms[x].tmpl)) {
          Buf sub = {0};
          gate_of(&sub, ms, uses, n, first, ms[k].modname, depth + 1);
          bfmt(g, " || (%s)", sub.p);
          free(sub.p);
          break;
        }
    }
  }
  for (x = first; x < n; x++) {
    size_t i;
    if (!ms[x].is_inst || !ms[x].modname || !strcmp(ms[x].modname, name))
      continue;
    for (i = 0; i < ms[x].nimp; i++)
      if (!strcmp(ms[x].imp[i], name)) {
        Buf sub = {0};
        gate_of(&sub, ms, uses, n, first, ms[x].modname, depth + 1);
        bfmt(g, " || (%s)", sub.p);
        free(sub.p);
        break;
      }
  }
  for (x = first; x < n; x++) {
    size_t i;
    if (ms[x].is_inst || !ms[x].modname || !strcmp(ms[x].modname, name))
      continue;
    for (i = 0; i < ms[x].nexp; i++)
      if (!strcmp(ms[x].exp[i], name)) {
        Buf sub = {0};
        gate_of(&sub, ms, uses, n, first, ms[x].modname, depth + 1);
        bfmt(g, " || (%s)", sub.p);
        free(sub.p);
        break;
      }
  }
}

/* The signature file named name, or NULL. */
static const Mod *find_sig(const Mod *ms, size_t n, const char *name) {
  size_t i;
  for (i = 0; i < n; i++)
    if (ms[i].signame && !strcmp(ms[i].signame, name))
      return &ms[i];
  return NULL;
}

/* The declaration's tokens, as a comparable key. A signature's prefix (from_) is
 * mapped to the module's (to_), a typedef the module records (in m) is expanded to its
 * type, and a parameter's name is left out: only types match. Preprocessor lines (#line)
 * aren't part of the declaration. */
static char *decl_key(const char *text, const char *from, const char *to, const Mod *m) {
  size_t cnt = 0, i, depth = 0, flen = from ? strlen(from) : 0;
  Tok *t = lex(text, strlen(text), &cnt);
  Buf b = {0};
  long prev = -1;
  for (i = 0; i < cnt; i++) {
    const Tok *k = &t[i];
    if (k->kind == T_PP)
      continue;
    if (tp(k, '('))
      depth++;
    else if (tp(k, ')'))
      depth--;
    if (k->kind == T_ID && depth == 1 && i + 1 < cnt &&
        (tp(&t[i + 1], ',') || tp(&t[i + 1], ')')) && prev >= 0) {
      const Tok *pv = &t[prev];
      if (tp(pv, '*') || (pv->kind == T_ID && !tis(pv, "const") && !tis(pv, "volatile") &&
                          !tis(pv, "restrict") && !tis(pv, "struct") && !tis(pv, "union") &&
                          !tis(pv, "enum"))) {
        prev = (long)i;
        continue;
      }
    }
    if (prev >= 0 && ((wordy(&t[prev]) && wordy(k)) || tp(&t[prev], ',')))
      bputc(&b, ' ');
    if (k->kind == T_ID) {
      Buf nm = {0};
      size_t x;
      int expanded = 0;
      if (from && k->len > flen && !memcmp(k->s, from, flen)) {
        bputs(&nm, to);
        bput(&nm, k->s + flen, k->len - flen);
      } else
        bput(&nm, k->s, k->len);
      for (x = 0; m && !expanded && x < m->nal; x++)
        if (!m->al[x].complex && strlen(m->al[x].name) == nm.n &&
            !memcmp(m->al[x].name, nm.p, nm.n)) {
          char *ak = decl_key(m->al[x].text, NULL, NULL, NULL);
          bputs(&b, ak);
          free(ak);
          expanded = 1;
        }
      if (!expanded)
        bput(&b, nm.p, nm.n);
      free(nm.p);
    } else
      bput(&b, k->s, k->len);
    prev = (long)i;
  }
  free(t);
  bputc(&b, 0);
  return b.p;
}

/* Does the module define the type name (a typedef or a struct tag)? */
static int has_type(const Mod *m, const char *name) {
  size_t i;
  for (i = 0; i < m->nit; i++) {
    const Item *it = &m->it[i];
    if ((it->def1 && !strcmp(it->def1, name)) || (it->def2 && !strcmp(it->def2, name)))
      return 1;
  }
  return 0;
}

/* Module m meets signature sg: it defines, under its own name for the same suffix,
 * each type and function sg declares. A missing one is reported at epath:eline (the
 * assertion, or the call that applies a functor); a mismatch at the definition itself. */
static void meet_sig(const Mod *m, const Mod *sg, const char *epath, int eline) {
  size_t j, f;
  for (j = 0; j < sg->nit; j++) {
    const Item *it = &sg->it[j];
    const char *sn = it->is_type ? (it->def2 ? it->def2 : it->def1) : it->name;
    Buf req = {0};
    char msg[1024];
    bfmt(&req, "%s_%s", m->modname, sn + strlen(sg->signame) + 1);
    if (it->is_type) {
      if (!has_type(m, req.p)) {
        snprintf(msg, sizeof msg, "%s does not define the type '%s' (required by %s)",
                 m->modname, req.p, sg->signame);
        fail_path(epath, eline, msg);
      }
    } else {
      const Item *found = NULL;
      char *want, *have;
      for (f = 0; f < m->nit; f++)
        if (!m->it[f].is_type && m->it[f].name && !strcmp(m->it[f].name, req.p))
          found = &m->it[f];
      if (!found) {
        snprintf(msg, sizeof msg, "%s does not define '%s' (required by %s)", m->modname,
                 req.p, sg->signame);
        fail_path(epath, eline, msg);
      }
      if (!strchr(found->text, '(')) {
        snprintf(msg, sizeof msg,
                 "'%s' is static or inline: a signature needs a function with external linkage",
                 req.p);
        fail_at(m, found->oline, msg);
      }
      want = decl_key(it->text, sg->signame, m->modname, m);
      have = decl_key(found->text, NULL, NULL, m);
      if (strcmp(want, have)) {
        Buf mb = {0};
        bfmt(&mb, "'%s' does not match %s: the signature has '%s', found '%s'", req.p,
             sg->signame, want, have);
        fail_at(m, found->oline, mb.p);
      }
      free(want);
      free(have);
    }
    free(req.p);
  }
}

/* Every signature a module asserts must be met (see meet_sig), and each argument of a
 * functor instance must meet its parameter's signature, reported at the call. A
 * signature is found by name, not imported; importing one is an error. */
static void check_sigs(Mod *ms, size_t n) {
  size_t i, k, x;
  for (i = 0; i < n; i++) {
    size_t sl;
    if (!ms[i].signame)
      continue;
    sl = strlen(ms[i].signame);
    for (k = 0; k < ms[i].nit; k++) {
      const Item *it = &ms[i].it[k];
      const char *nm = it->is_type ? (it->def2 ? it->def2 : it->def1) : it->name;
      if (!nm || it->kind != I_BODY)
        continue;
      if (strlen(nm) <= sl + 1 || strncmp(nm, ms[i].signame, sl) || nm[sl] != '_') {
        char msg[512];
        snprintf(msg, sizeof msg,
                 "'%s' must start with '%s_': a signature's names start with its name", nm,
                 ms[i].signame);
        fail_at(&ms[i], it->oline, msg);
      }
    }
  }
  for (i = 0; i < n; i++) {
    if (ms[i].npar || !ms[i].modname)
      continue;
    for (k = 0; k < ms[i].nimp; k++)
      if (find_module_sorted(ms, n, ms[i].imp[k]) < 0 && find_sig(ms, n, ms[i].imp[k])) {
        char msg[512];
        snprintf(msg, sizeof msg,
                 "'%s' is a signature, not a module: assert it with #define module %s: %s",
                 ms[i].imp[k], ms[i].modname, ms[i].imp[k]);
        fail_at(&ms[i], ms[i].sigline ? ms[i].sigline : 1, msg);
      }
    for (x = 0; x < ms[i].nsigs; x++) {
      const Mod *sg = find_sig(ms, n, ms[i].sigs[x]);
      if (!sg) {
        char msg[512];
        snprintf(msg, sizeof msg, "no signature '%s'", ms[i].sigs[x]);
        fail_at(&ms[i], ms[i].sigline, msg);
      }
      meet_sig(&ms[i], sg, ms[i].path, ms[i].sigline);
    }
    for (x = 0; x < ms[i].nfargs; x++) {
      long ai = find_module_sorted(ms, n, ms[i].fargs[x]);
      const Mod *sg = find_sig(ms, n, ms[i].fsigs[x]);
      if (ai < 0) {
        char msg[512];
        snprintf(msg, sizeof msg, "no module '%s' to apply %s to", ms[i].fargs[x],
                 ms[i].tmpl);
        fail_path(ms[i].callpath, ms[i].callline, msg);
      }
      meet_sig(&ms[ai], sg, ms[i].callpath, ms[i].callline);
    }
  }
  for (i = 0; i < g_nfs; i++) {
    const Mod *f = g_fshadow[i];
    for (x = 0; x < f->nsigs; x++) {
      const Mod *sg = find_sig(ms, n, f->sigs[x]);
      if (!sg) {
        char msg[512];
        snprintf(msg, sizeof msg, "no signature '%s'", f->sigs[x]);
        fail_at(f, f->sigline, msg);
      }
      meet_sig(f, sg, f->path, f->sigline);
    }
  }
}

/* The current directory's absolute form of p. */
static char *abs_of(const char *p) {
  char cwd[4096];
  char *j, *r;
  if (p[0] == '/' || (isalpha((unsigned char)p[0]) && p[1] == ':'))
    return normpath(p);
  if (!getcwd(cwd, sizeof cwd))
    die("cannot read the working directory", NULL);
  j = join(cwd, p);
  r = normpath(j);
  free(j);
  return r;
}

/* The path to the file src from the directory udir, for an #include in udir. */
static char *unity_rel(const char *udir, const char *src) {
  char *a = abs_of(udir), *b = abs_of(src), *r = relpath(a, b);
  free(a);
  free(b);
  return r ? r : xstrdup(src);
}

/* The source file of module m: an instance's is its file in the gen folder. */
static char *member_src(const Mod *m, const char *gd) {
  Buf b = {0};
  if (m->unit)
    return xstrdup(m->unit);
  if (!m->is_inst)
    return xstrdup(m->path);
  bfmt(&b, "%s/%s.c", gd, m->modname);
  return b.p;
}

static int unity_excluded(const char *name) {
  size_t k;
  for (k = 0; k < g_nunity_ex; k++)
    if (!strcmp(g_unity_ex[k], name))
      return 1;
  return 0;
}

/* A module file that unity=on can put in a unity file: not a template, a signature, or an
 * inline instance (which has no file of its own), and not excluded. */
static int unity_member(const Mod *m) {
  if (!m->modname || m->npar || m->signame)
    return 0;
  if (m->is_inst && g_templates == TPL_INLINE)
    return 0;
  return !unity_excluded(m->modname);
}

/* Assigns the module files to unity groups, in the order the header lists the modules
 * (imports first), so a type is defined before a file that uses it. ug[i] is the group of
 * ms[i], or -1 when it isn't in one; *seq lists the files in that order, *nseq of them.
 * Returns the number of groups (none with unity off). */
static size_t unity_plan(const Mod *ms, size_t n, size_t first, long *ug, size_t **seq,
                         size_t *nseq) {
  size_t *gl = xrealloc(NULL, (n ? n : 1) * sizeof *gl), *gh = xrealloc(NULL, (n ? n : 1) * sizeof *gh);
  size_t *ord = xrealloc(NULL, (n ? n : 1) * sizeof *ord);
  int *state = calloc(n ? n : 1, sizeof *state);
  size_t i, ng = 0, no = 0, lo, hi, g, p, x, G = g_unity_group, units = 0;
  if (!state)
    die("out of memory", NULL);
  *seq = xrealloc(NULL, (n ? n : 1) * sizeof **seq);
  *nseq = 0;
  for (i = 0; i < n; i++)
    ug[i] = -1;
  if (g_unity == UNITY_ON) {
    for (lo = first; lo < n; lo = hi) {
      for (hi = lo + 1; hi < n && !strcmp(ms[hi].modname, ms[lo].modname); hi++) {
      }
      gl[ng] = lo;
      gh[ng] = hi;
      ng++;
    }
    for (g = 0; g < ng; g++)
      order_groups(ms, gl, gh, ng, g, state, ord, &no);
    for (p = 0; p < no; p++)
      for (x = gl[ord[p]]; x < gh[ord[p]]; x++)
        if (unity_member(&ms[x]))
          (*seq)[(*nseq)++] = x;
    for (p = 0; p < *nseq; p++)
      ug[(*seq)[p]] = (long)(G ? p / G : 0);
    if (*nseq)
      units = G ? (*nseq + G - 1) / G : 1;
  }
  free(gl);
  free(gh);
  free(ord);
  free(state);
  return units;
}

/* The unity files: unity/group<k>.c includes the module files of group k, in order. A
 * file marks its modules as present, so the header leaves out their types, which the
 * file itself defines. Each file is followed by undefs, so the next can define its own
 * module and import. */
static void write_unity(const char *dir, const Mod *ms, size_t ng, const long *ug,
                        const size_t *seq, size_t nseq, const char *gd) {
  char *udir = join(dir, "unity");
  size_t k, p;
  for (k = 0; k < ng; k++) {
    Buf body = {0}, p2 = {0};
    bfmt(&body, "/* automod: unity group of %s, generated: do not edit */\n", g_hub);
    for (p = 0; p < nseq; p++) {
      const Mod *m = &ms[seq[p]];
      if (ug[seq[p]] != (long)k)
        continue;
      bfmt(&body, "#define CMOD_IN_UNIT_M_%s 1\n", m->modname);
      if (m->fid)
        bfmt(&body, "#define CMOD_IN_UNIT_F_%s 1\n", m->fid);
    }
    for (p = 0; p < nseq; p++) {
      const Mod *m = &ms[seq[p]];
      char *src, *rel;
      if (ug[seq[p]] != (long)k)
        continue;
      src = member_src(m, gd);
      rel = unity_rel(udir, src);
      bfmt(&body, "#include \"%s\"\n#undef %s\n#undef %s\n#undef %s\n#undef export\n#undef fileid\n", rel,
           g_mname, g_tname, g_iname);
      free(rel);
      free(src);
    }
    bfmt(&p2, "%s/group%lu.c", udir, (unsigned long)k);
    write_if_changed(p2.p, body.p, body.n);
    free(p2.p);
    free(body.p);
  }
  free(udir);
}

/* "<dir>/mods/<name>.h" (or .pub.sig): a module's file, which the build depends on */
static char *dep_file(const char *dir, const char *name) {
  Buf b = {0};
  bfmt(&b, "%s/mods/%s%s", dir, name, g_fragments == FRAG_ON ? ".h" : ".pub.sig");
  return b.p;
}

/* FNV-1a, 64 bits: the hash a stamp is made of. */
#define CMOD_FNV_BASIS 14695981039346656037ULL
static uint64_t fnv_add(uint64_t h, const void *p, size_t n) {
  const unsigned char *s = p;
  size_t k;
  for (k = 0; k < n; k++) {
    h ^= s[k];
    h *= 1099511628211ULL;
  }
  return h;
}

/* The groups a stamp can stand for: the instances of each template, and the modules of
 * each vendored package. A module that depends on every member of a group depends on the
 * group's stamp instead of on each member. */
typedef struct {
  long *tg, *pg;           /* per ms index: its template's group, its package's group, or -1 */
  const char **tnm, **pnm; /* each group's template, or package */
  size_t *tsz, *psz;       /* each group's members, by name */
  size_t nt, np;
  char *tuse, *puse;       /* 1 for a group a dependency names by its stamp */
} Grp;

/* the first entry of ms named as entry x is: a module and its template share a name, and count as one */
static size_t first_of_name(const Mod *ms, size_t n, size_t x) {
  size_t y;
  for (y = 0; y < x && y < n; y++)
    if (ms[y].modname && !strcmp(ms[y].modname, ms[x].modname))
      return y;
  return x;
}

static void group_build(Grp *G, const Mod *ms, size_t n, const size_t *byt, size_t nbyt) {
  size_t x, j;
  memset(G, 0, sizeof *G);
  G->tg = xrealloc(NULL, (n ? n : 1) * sizeof *G->tg);
  G->pg = xrealloc(NULL, (n ? n : 1) * sizeof *G->pg);
  G->pnm = xrealloc(NULL, (n ? n : 1) * sizeof *G->pnm);
  G->psz = xrealloc(NULL, (n ? n : 1) * sizeof *G->psz);
  G->tnm = xrealloc(NULL, (nbyt ? nbyt : 1) * sizeof *G->tnm);
  G->tsz = xrealloc(NULL, (nbyt ? nbyt : 1) * sizeof *G->tsz);
  G->tuse = calloc(nbyt ? nbyt : 1, 1);
  G->puse = calloc(n ? n : 1, 1);
  if (!G->tuse || !G->puse)
    die("out of memory", NULL);
  for (x = 0; x < n; x++) {
    G->tg[x] = -1;
    G->pg[x] = -1;
  }
  for (j = 0; j < nbyt; j++) {
    x = byt[j];
    if (j == 0 || strcmp(ms[byt[j - 1]].tmpl, ms[x].tmpl)) {
      G->tnm[G->nt] = ms[x].tmpl;
      G->tsz[G->nt] = 0;
      G->nt++;
    }
    G->tg[x] = (long)(G->nt - 1);
    G->tsz[G->nt - 1]++;
  }
  for (x = 0; x < n; x++) {
    size_t p;
    if (!ms[x].pkg || !ms[x].modname)
      continue;
    for (p = 0; p < G->np && strcmp(G->pnm[p], ms[x].pkg); p++)
      ;
    if (p == G->np) {
      G->pnm[p] = ms[x].pkg;
      G->psz[p] = 0;
      G->np++;
    }
    G->pg[x] = (long)p;
    if (first_of_name(ms, n, x) == x)
      G->psz[p]++;
  }
}

static void group_free(Grp *G) {
  free(G->tg);
  free(G->pg);
  free(G->pnm);
  free(G->psz);
  free(G->tnm);
  free(G->tsz);
  free(G->tuse);
  free(G->puse);
}

/* A group's name under stamps/: its template's name, or package-NAME for a package. */
static char *group_key(const Grp *G, int pkg, size_t id) {
  Buf b = {0};
  if (pkg)
    bfmt(&b, "package-%s", G->pnm[id]);
  else
    bfmt(&b, "%s", G->tnm[id]);
  return b.p;
}

/* "<dir>/stamps/<key>.stamp" */
static char *stamp_file(const char *dir, const char *key) {
  Buf b = {0};
  bfmt(&b, "%s/stamps/%s.stamp", dir, key);
  return b.p;
}

/* Writes the stamp of each group a dependency names: a hash of its members' names and
 * signatures, so it changes exactly when a member's signature does. A stamp is written
 * only on change, like a signature. A stamp of an older run that no dependency names any
 * more goes. */
static void write_stamps(const char *dir, const Mod *ms, size_t n, const Grp *G,
                         const uint64_t *mh) {
  size_t g, x, k, nk = 0, ck = 0, ng = G->nt + G->np;
  char **keep = NULL, *sdir;
  Buf sd = {0};
  bfmt(&sd, "%s/stamps", dir);
  sdir = sd.p;
  for (g = 0; g < ng; g++) {
    int pkg = g >= G->nt;
    size_t id = pkg ? g - G->nt : g;
    uint64_t h = CMOD_FNV_BASIS;
    char *key, *fname, *path;
    Buf body = {0}, fb = {0};
    if (!(pkg ? G->puse[id] : G->tuse[id]))
      continue;
    key = group_key(G, pkg, id);
    for (x = 0; x < n; x++) {
      if (!ms[x].modname ||
          (x > 0 && ms[x - 1].modname && !strcmp(ms[x - 1].modname, ms[x].modname)))
        continue;
      if (pkg ? G->pg[x] != (long)id : G->tg[x] != (long)id)
        continue;
      h = fnv_add(h, ms[x].modname, strlen(ms[x].modname) + 1);
      h = fnv_add(h, &mh[x], sizeof mh[x]);
    }
    bfmt(&body, "/* automod: stamp of %s, generated: do not edit */\n%08lx%08lx\n", g_hub,
         (unsigned long)(h >> 32), (unsigned long)(h & 0xffffffffUL));
    bfmt(&fb, "%s.stamp", key);
    fname = fb.p;
    path = join(sdir, fname);
    write_if_changed(path, body.p, body.n);
    PUSH(keep, nk, ck, xstrdup(fname));
    free(path);
    free(fname);
    free(body.p);
    free(key);
  }
  {
    char **names;
    size_t nn, i;
    Buf pat = {0};
    bfmt(&pat, "automod: stamp of %s,", g_hub);
    names = dir_names(sdir, &nn);
    for (i = 0; i < nn; i++) {
      int kept = 0;
      char *p;
      for (k = 0; k < nk; k++)
        if (!strcmp(names[i], keep[k]))
          kept = 1;
      if (kept)
        continue;
      p = join(sdir, names[i]);
      if (first_line_has(p, pat.p))
        remove(p);
      free(p);
    }
    free_names(names, nn);
    free(pat.p);
  }
  for (k = 0; k < nk; k++)
    free(keep[k]);
  free(keep);
  free(sdir);
}

/* The dependencies of module i, pushed onto d: the signature or fragment of each module it
 * imports, sees, or has exported to it, and of itself. Where every member of a group (an
 * instance of a template, or a module of a package) is among them, the group's stamp
 * stands for all of them. warn reports an import no module has. The modules are kept as
 * indices in ms, one per name, so the work is in numbers, not in name comparisons. */
static void module_deps(Strs *d, const char *dir, const Mod *ms, size_t n, const Uses *uses,
                        const size_t *byt, size_t nbyt, Grp *G, size_t i, int warn) {
  size_t *nm = NULL, nnm = 0, cnm = 0, k, w, self;
  size_t *tc, *pc;
  char *tdone, *pdone;
  self = name_lower(ms, n, ms[i].modname);
  PUSH(nm, nnm, cnm, self);
  for (k = 0; k < ms[i].nimp; k++) {
    size_t j = name_lower(ms, n, ms[i].imp[k]);
    if (j >= n || strcmp(mod_name(&ms[j]), ms[i].imp[k])) {
      if (warn)
        fprintf(stderr, "automod: warning: %s imports unknown module '%s'\n", ms[i].path,
                ms[i].imp[k]);
      continue;
    }
    PUSH(nm, nnm, cnm, j);
  }
  {
    size_t *sl, nsl, q;
    sl = sees_build(ms, n, uses, byt, nbyt, &ms[i], &nsl);
    for (q = 0; q < nsl; q++)
      PUSH(nm, nnm, cnm, sl[q]);
    free(sl);
  }
  {
    const char **vis;
    size_t nv, q;
    vis = visible_names(ms, n, &ms[i], &nv);
    for (q = 0; q < nv; q++) {
      size_t j = name_lower(ms, n, vis[q]);
      if (j < n && !strcmp(mod_name(&ms[j]), vis[q]))
        PUSH(nm, nnm, cnm, j);
    }
    free(vis);
  }
  qsort(nm, nnm, sizeof *nm, uint_cmp);
  for (k = 0, w = 0; k < nnm; k++)
    if (w == 0 || nm[w - 1] != nm[k])
      nm[w++] = nm[k];
  nnm = w;
  tc = calloc(G->nt ? G->nt : 1, sizeof *tc);
  pc = calloc(G->np ? G->np : 1, sizeof *pc);
  tdone = calloc(G->nt ? G->nt : 1, 1);
  pdone = calloc(G->np ? G->np : 1, 1);
  if (!tc || !pc || !tdone || !pdone)
    die("out of memory", NULL);
  for (k = 0; k < nnm; k++) {
    size_t x = nm[k], q;
    int dup = 0;
    if (G->tg[x] >= 0)
      tc[G->tg[x]]++;
    for (q = 0; q < k && G->pg[x] >= 0 && !dup; q++)
      if (G->pg[nm[q]] >= 0 && !strcmp(mod_name(&ms[nm[q]]), mod_name(&ms[x])))
        dup = 1;
    if (G->pg[x] >= 0 && !dup)
      pc[G->pg[x]]++;
  }
  for (k = 0; k < nnm; k++) {
    size_t x = nm[k];
    long p, t;
    char *key;
    if (x == self)
      continue; /* the module's own file: the caller depends on it */
    p = G->pg[x];
    t = G->tg[x];
    if (p >= 0 && pc[p] == G->psz[p]) {
      if (!pdone[p]) {
        pdone[p] = 1;
        G->puse[p] = 1;
        key = group_key(G, 1, (size_t)p);
        PUSH(d->v, d->n, d->c, stamp_file(dir, key));
        free(key);
      }
    } else if (t >= 0 && tc[t] == G->tsz[t]) {
      if (!tdone[t]) {
        tdone[t] = 1;
        G->tuse[t] = 1;
        key = group_key(G, 0, (size_t)t);
        PUSH(d->v, d->n, d->c, stamp_file(dir, key));
        free(key);
      }
    } else
      PUSH(d->v, d->n, d->c, dep_file(dir, ms[x].modname));
  }
  free(nm);
  free(tc);
  free(pc);
  free(tdone);
  free(pdone);
}

/* ---------- build files ---------- */

/* Escapes s for a make rule: spaces, hashes, and dollars. */
static void bput_make(Buf *b, const char *s) {
  for (; *s; s++) {
    if (*s == ' ' || *s == '#')
      bputc(b, '\\');
    if (*s == '$')
      bputc(b, '$');
    bputc(b, *s);
  }
}

/* Escapes s for a ninja build line: a space, a colon, or a dollar. */
static void bput_ninja(Buf *b, const char *s) {
  for (; *s; s++) {
    if (*s == ' ' || *s == ':' || *s == '$')
      bputc(b, '$');
    bputc(b, *s);
  }
}

/* A JSON string. */
static void bput_json(Buf *b, const char *s) {
  bputc(b, '"');
  for (; *s; s++) {
    if (*s == '"' || *s == '\\')
      bputc(b, '\\');
    bputc(b, *s);
  }
  bputc(b, '"');
}

/* A cmake path: ${CMAKE_CURRENT_LIST_DIR}, the folder of the file, then p from it. The
 * part from the folder is escaped for a quoted cmake argument. */
static void bput_cmake_path(Buf *b, const char *dir, const char *p) {
  char *r = unity_rel(dir, p);
  const char *s;
  bputs(b, "${CMAKE_CURRENT_LIST_DIR}/");
  for (s = r; *s; s++) {
    if (*s == '\\' || *s == '"' || *s == '$' || *s == ';')
      bputc(b, '\\');
    bputc(b, *s);
  }
  free(r);
}

/* make: the groups as AUTOMOD_UNITY, then each object's rule. */
static void write_make(Buf *o, const Edges *E, const char *hdr) {
  size_t k, j;
  bputs(o, "# generated by automod hub - do not edit\n");
  for (k = 0; k < E->n; k++)
    if (E->v[k].unit) {
      bputs(o, "AUTOMOD_UNITY =");
      for (j = 0; j < E->n; j++)
        if (E->v[j].unit) {
          bputc(o, ' ');
          bput_make(o, E->v[j].out);
        }
      bputc(o, '\n');
      break;
    }
  for (k = 0; k < E->n; k++) {
    const Edge *e = &E->v[k];
    size_t q;
    bput_make(o, e->out);
    bputs(o, ": ");
    bput_make(o, e->src);
    for (q = 0; q < e->ndep; q++) {
      bputc(o, ' ');
      bput_make(o, e->dep[q]);
    }
    bputs(o, " | ");
    bput_make(o, hdr);
    bputc(o, '\n');
  }
}

/* ninja: a compile rule, then each object; automod_unity and automod_objects collect them.
 * The header is order-only (||), as it is for make's |. */
static void write_ninja(Buf *o, const Edges *E, const char *hdr) {
  size_t k, q;
  int any_unit = 0;
  bputs(o, "# generated by automod hub - do not edit\n");
  bfmt(o, "rule automod_cc\n  command = %s %s -c $in -o $out\n  description = CC $out\n\n",
       g_cc ? g_cc : "cc", g_cflags ? g_cflags : "-std=gnu11");
  for (k = 0; k < E->n; k++) {
    const Edge *e = &E->v[k];
    bputs(o, "build ");
    bput_ninja(o, e->out);
    bputs(o, ": automod_cc ");
    bput_ninja(o, e->src);
    if (e->ndep) {
      bputs(o, " |");
      for (q = 0; q < e->ndep; q++) {
        bputc(o, ' ');
        bput_ninja(o, e->dep[q]);
      }
    }
    bputs(o, " || ");
    bput_ninja(o, hdr);
    bputc(o, '\n');
    any_unit = any_unit || e->unit;
  }
  if (any_unit) {
    bputs(o, "build automod_unity: phony");
    for (k = 0; k < E->n; k++)
      if (E->v[k].unit) {
        bputc(o, ' ');
        bput_ninja(o, E->v[k].out);
      }
    bputc(o, '\n');
  }
  if (E->n) {
    bputs(o, "build automod_objects: phony");
    for (k = 0; k < E->n; k++) {
      bputc(o, ' ');
      bput_ninja(o, E->v[k].out);
    }
    bputc(o, '\n');
  }
}

/* cmake: AUTOMOD_SOURCES lists each object's source, AUTOMOD_UNITY_SOURCES the groups, and
 * each source's OBJECT_DEPENDS lists what it depends on. cmake has no order-only
 * dependencies, so the header is a plain one here: it can cause a rebuild, never miss one. */
static void write_cmake(Buf *o, const Edges *E, const char *hdr, const char *dir) {
  size_t k, q;
  int any_unit = 0;
  bputs(o, "# generated by automod hub - do not edit\n");
  bputs(o, "# target_sources(app PRIVATE ${AUTOMOD_SOURCES}) and include(this file)\n");
  bputs(o, "set(AUTOMOD_SOURCES\n");
  for (k = 0; k < E->n; k++) {
    bputs(o, "  \"");
    bput_cmake_path(o, dir, E->v[k].src);
    bputs(o, "\"\n");
    any_unit = any_unit || E->v[k].unit;
  }
  bputs(o, ")\n");
  if (any_unit) {
    bputs(o, "set(AUTOMOD_UNITY_SOURCES\n");
    for (k = 0; k < E->n; k++)
      if (E->v[k].unit) {
        bputs(o, "  \"");
        bput_cmake_path(o, dir, E->v[k].src);
        bputs(o, "\"\n");
      }
    bputs(o, ")\n");
  }
  for (k = 0; k < E->n; k++) {
    const Edge *e = &E->v[k];
    bputs(o, "set_source_files_properties(\"");
    bput_cmake_path(o, dir, e->src);
    bputs(o, "\" PROPERTIES OBJECT_DEPENDS \"");
    for (q = 0; q < e->ndep; q++) {
      bput_cmake_path(o, dir, e->dep[q]);
      bputc(o, ';');
    }
    bput_cmake_path(o, dir, hdr);
    bputs(o, "\")\n");
  }
}

/* json: the objects with their inputs, for tools that aren't make, ninja, or cmake. Paths
 * are relative to the file's folder. */
static void write_json(Buf *o, const Edges *E, const char *hdr, const char *dir) {
  size_t k, q;
  int first_unit = 1;
  char *r;
  bputs(o, "{\"generator\": \"automod\", \"format\": 1,\n");
  r = unity_rel(dir, hdr);
  bputs(o, "  \"header\": ");
  bput_json(o, r);
  free(r);
  bputs(o, ",\n  \"unity_objects\": [");
  for (k = 0; k < E->n; k++)
    if (E->v[k].unit) {
      r = unity_rel(dir, E->v[k].out);
      bputs(o, first_unit ? "" : ", ");
      bput_json(o, r);
      free(r);
      first_unit = 0;
    }
  bputs(o, "],\n  \"objects\": [\n");
  for (k = 0; k < E->n; k++) {
    const Edge *e = &E->v[k];
    bputs(o, "    {\"output\": ");
    r = unity_rel(dir, e->out);
    bput_json(o, r);
    free(r);
    bputs(o, ", \"source\": ");
    r = unity_rel(dir, e->src);
    bput_json(o, r);
    free(r);
    bputs(o, ", \"inputs\": [");
    for (q = 0; q < e->ndep; q++) {
      r = unity_rel(dir, e->dep[q]);
      if (q)
        bputs(o, ", ");
      bput_json(o, r);
      free(r);
    }
    bputs(o, "], \"order_only\": [");
    r = unity_rel(dir, hdr);
    bput_json(o, r);
    free(r);
    bputs(o, "]}");
    bputs(o, k + 1 < E->n ? ",\n" : "\n");
  }
  bputs(o, "  ]\n}\n");
}

/* A POSIX shell word, in single quotes. */
static void bput_sh(Buf *b, const char *s) {
  bputc(b, '\'');
  for (; *s; s++) {
    if (*s == '\'')
      bputs(b, "'\\''");
    else
      bputc(b, *s);
  }
  bputc(b, '\'');
}

/* Text for a just recipe body. just reads {{ as the start of an interpolation, so each {
 * is written as the string '{' inside one. */
static void bput_just_body(Buf *b, const char *s) {
  for (; *s; s++) {
    if (*s == '{')
      bputs(b, "{{'{'}}");
    else
      bputc(b, *s);
  }
}

/* A shell word in a recipe body. */
static void bput_sh_body(Buf *b, const char *s) {
  Buf w = {0};
  bput_sh(&w, s);
  bput_just_body(b, w.p);
  free(w.p);
}

/* A just string, in double quotes. */
static void bput_just_str(Buf *b, const char *s) {
  bputc(b, '"');
  for (; *s; s++) {
    if (*s == '\\' || *s == '"')
      bputc(b, '\\');
    bputc(b, *s);
  }
  bputc(b, '"');
}

/* The recipe name of an object: automod- and its path, with each character that a just
 * name can't hold replaced by '-'. */
static char *just_name(const char *out) {
  Buf b = {0};
  const char *p = out;
  bputs(&b, "automod-");
  while (p[0] == '.' && p[1] == '/')
    p += 2;
  for (; *p; p++)
    bputc(&b, isalnum((unsigned char)*p) || *p == '_' ? *p : '-');
  return b.p;
}

/* just: recipes for import 'automod.just' in a justfile next to it. just has no file
 * dependencies, so each object's recipe compiles it when its source or a dependency is
 * newer than the object, which is the test make makes. The header isn't checked, as make's
 * | doesn't check it. just runs dependencies one after another, so the objects build in
 * series: make -j is the parallel choice. automod-objects is every object, and
 * automod-unity the groups when unity=on. The link recipe is yours. */
static void write_just(Buf *o, const Edges *E) {
  size_t k, q;
  int any_unit = 0;
  char **names = xrealloc(NULL, (E->n ? E->n : 1) * sizeof *names);
  bputs(o, "# generated by automod hub - do not edit\n");
  bputs(o, "automod_cc := ");
  bput_just_str(o, g_cc ? g_cc : "cc");
  bputs(o, "\nautomod_cflags := ");
  bput_just_str(o, g_cflags ? g_cflags : "-std=gnu11");
  bputc(o, '\n');
  for (k = 0; k < E->n; k++) {
    names[k] = just_name(E->v[k].out);
    for (q = 0; q < k; q++)
      if (!strcmp(names[q], names[k])) {
        char num[32];
        snprintf(num, sizeof num, "-%lu", (unsigned long)k);
        names[k] = xrealloc(names[k], strlen(names[k]) + strlen(num) + 1);
        strcat(names[k], num);
        break;
      }
    any_unit = any_unit || E->v[k].unit;
  }
  for (k = 0; k < E->n; k++) {
    const Edge *e = &E->v[k];
    bputs(o, "\n[private]\n");
    bputs(o, names[k]);
    bputs(o, ":\n    #!/usr/bin/env bash\n    set -e\n    if [ ! -e ");
    bput_sh_body(o, e->out);
    bputs(o, " ] || [ ");
    bput_sh_body(o, e->src);
    bputs(o, " -nt ");
    bput_sh_body(o, e->out);
    bputs(o, " ]");
    for (q = 0; q < e->ndep; q++) {
      bputs(o, " || [ ");
      bput_sh_body(o, e->dep[q]);
      bputs(o, " -nt ");
      bput_sh_body(o, e->out);
      bputs(o, " ]");
    }
    bputs(o, "; then\n        echo CC ");
    bput_sh_body(o, e->out);
    bputs(o, "\n        {{automod_cc}} {{automod_cflags}} -c ");
    bput_sh_body(o, e->src);
    bputs(o, " -o ");
    bput_sh_body(o, e->out);
    bputs(o, "\n    fi\n");
  }
  bputs(o, "\nautomod-objects:");
  for (k = 0; k < E->n; k++) {
    bputc(o, ' ');
    bputs(o, names[k]);
  }
  bputc(o, '\n');
  if (any_unit) {
    bputs(o, "automod-unity:");
    for (k = 0; k < E->n; k++)
      if (E->v[k].unit) {
        bputc(o, ' ');
        bputs(o, names[k]);
      }
    bputc(o, '\n');
  }
  for (k = 0; k < E->n; k++)
    free(names[k]);
  free(names);
}

/* A meson string, in single quotes. */
static void bput_meson(Buf *b, const char *s) {
  bputc(b, '\'');
  for (; *s; s++) {
    if (*s == '\\' || *s == '\'')
      bputc(b, '\\');
    bputc(b, *s);
  }
  bputc(b, '\'');
}

/* meson: the sources and the include folder, as a dependency. The project calls
 * subdir('.automod/meson') and then uses dependency('automod') for a target. meson tracks the
 * headers a source includes itself, so none is listed. */
static void write_meson(Buf *o, const Edges *E, const char *dir) {
  char *adir = join(dir, "meson");
  char *inc = unity_rel(adir, dir), *r;
  size_t k, n = strlen(inc);
  if (n > 1 && inc[n - 1] == '/')
    inc[n - 1] = '\0';
  bputs(o, "# generated by automod hub - do not edit\n");
  bputs(o, "# in the project's meson.build: subdir('.automod/meson'), then dependency('automod')\n");
  bputs(o, "automod_inc = include_directories(");
  bput_meson(o, inc);
  bputs(o, ")\nautomod_srcs = files(\n");
  for (k = 0; k < E->n; k++) {
    r = unity_rel(adir, E->v[k].src);
    bputs(o, "  ");
    bput_meson(o, r);
    bputs(o, ",\n");
    free(r);
  }
  bputs(o, ")\n");
  bputs(o, "automod_dep = declare_dependency(sources: automod_srcs, include_directories: automod_inc)\n");
  bputs(o, "meson.override_dependency('automod', automod_dep)\n");
  free(inc);
  free(adir);
}

/* Writes each requested build file into dir, and removes the ones of this hub that aren't
 * requested any more. A meson file the user wrote, rather than automod, is never
 * replaced: the run stops first, before any file is written. */
static void write_build_files(const Edges *E, const char *dir, const char *hdr) {
  static const struct {
    unsigned bit;
    const char *name, *marker, *format;
    int refuse; /* a file automod won't replace unless it wrote it */
  } F[] = {
      {BLD_MAKE, "deps.mk", "generated by automod hub", "make", 0},
      {BLD_NINJA, "automod.ninja", "generated by automod hub", "ninja", 0},
      {BLD_CMAKE, "automod.cmake", "generated by automod hub", "cmake", 0},
      {BLD_JSON, "automod.json", "\"generator\": \"automod\"", "json", 0},
      {BLD_MESON, "meson/meson.build", "generated by automod hub", "meson", 1},
      {BLD_JUST, "automod.just", "generated by automod hub", "just", 0},
  };
  size_t f;
  for (f = 0; f < sizeof F / sizeof F[0]; f++) {
    Buf path = {0};
    FILE *fp;
    bfmt(&path, "%s/%s", dir, F[f].name);
    fp = F[f].refuse && (g_build & F[f].bit) ? fopen(path.p, "r") : NULL;
    if (fp) {
      fclose(fp);
      if (!first_line_has(path.p, F[f].marker)) {
        fprintf(stderr,
                "automod: %s is yours, not automod's, so it isn't replaced; move it, or leave %s out of build=\n",
                path.p, F[f].format);
        automod_bail();
      }
    }
    free(path.p);
  }
  for (f = 0; f < sizeof F / sizeof F[0]; f++) {
    Buf path = {0};
    bfmt(&path, "%s/%s", dir, F[f].name);
    if (g_build & F[f].bit) {
      Buf b = {0};
      switch (F[f].bit) {
      case BLD_MAKE:
        write_make(&b, E, hdr);
        break;
      case BLD_NINJA:
        write_ninja(&b, E, hdr);
        break;
      case BLD_CMAKE:
        write_cmake(&b, E, hdr, dir);
        break;
      case BLD_JSON:
        write_json(&b, E, hdr, dir);
        break;
      case BLD_MESON:
        write_meson(&b, E, dir);
        break;
      case BLD_JUST:
        write_just(&b, E);
        break;
      }
      write_if_changed(path.p, b.p, b.n);
      free(b.p);
    } else if (first_line_has(path.p, F[f].marker)) {
      remove(path.p);
    }
    free(path.p);
  }
}

static void cfg_flag(Buf *h, const char *name, int on) {
  bfmt(h, "#define AUTOMOD_CONFIG_%s %d\n", name, on ? 1 : 0);
}

/* The settings the hub used, as macros, so code can test them with #if: every key is defined, with its
 * default when automod.conf doesn't set it. An enumerated key has one macro per value, 1 for the value
 * used and 0 for the others; a string key is its value. */
static void emit_config(Buf *h, const char *out) {
  size_t k, v;
  Buf up = {0}, lst = {0};
  bputs(h, "/* automod.conf, as the hub read it: each setting, with its default */\n");
  bputs(h, "#define AUTOMOD_CONFIG_OUT ");
  put_c_string(h, out);
  bputc(h, '\n');
  cfg_flag(h, "TYPEDEFS_EXPAND", g_typedefs == TD_EXPAND);
  cfg_flag(h, "TYPEDEFS_C11", g_typedefs == TD_C11);
  cfg_flag(h, "TYPEDEFS_FORBID", g_typedefs == TD_FORBID);
  bputs(h, "#define AUTOMOD_CONFIG_GEN ");
  put_c_string(h, g_gen ? g_gen : "gen");
  bputc(h, '\n');
  cfg_flag(h, "TEMPLATES_INLINE", g_templates == TPL_INLINE);
  cfg_flag(h, "TEMPLATES_SOURCE", g_templates == TPL_SOURCE);
  cfg_flag(h, "UNITY_OFF", g_unity == UNITY_OFF);
  cfg_flag(h, "UNITY_ON", g_unity == UNITY_ON);
  bfmt(h, "#define AUTOMOD_CONFIG_UNITY_GROUP %lu\n", (unsigned long)g_unity_group);
  for (k = 0; k < g_nunity_ex; k++)
    bfmt(&lst, "%s%s", k ? "," : "", g_unity_ex[k]);
  bputs(h, "#define AUTOMOD_CONFIG_UNITY_EXCLUDE ");
  put_c_string(h, lst.p ? lst.p : "");
  bputc(h, '\n');
  free(lst.p);
  cfg_flag(h, "BUILD_MAKE", g_build & BLD_MAKE);
  cfg_flag(h, "BUILD_NINJA", g_build & BLD_NINJA);
  cfg_flag(h, "BUILD_CMAKE", g_build & BLD_CMAKE);
  cfg_flag(h, "BUILD_JSON", g_build & BLD_JSON);
  cfg_flag(h, "BUILD_MESON", g_build & BLD_MESON);
  cfg_flag(h, "BUILD_JUST", g_build & BLD_JUST);
  cfg_flag(h, "FRAGMENTS_OFF", g_fragments == FRAG_OFF);
  cfg_flag(h, "FRAGMENTS_ON", g_fragments == FRAG_ON);
  cfg_flag(h, "DISPATCH_OFF", g_dispatch == DISP_OFF);
  cfg_flag(h, "DISPATCH_C11", g_dispatch == DISP_C11);
  cfg_flag(h, "DISPATCH_BUILTIN", g_dispatch == DISP_BUILTIN);
  bputs(h, "#define AUTOMOD_CONFIG_CC ");
  put_c_string(h, g_cc ? g_cc : "cc");
  bputc(h, '\n');
  bputs(h, "#define AUTOMOD_CONFIG_CFLAGS ");
  put_c_string(h, g_cflags ? g_cflags : "-std=gnu11");
  bputc(h, '\n');
  /* a vendored package: its directory, and how its names are kept (all, the default, or modules) */
  for (v = 0; v < g_nvendor; v++) {
    const char *pre = g_vendor[v].prefix;
    size_t j;
    int modules = 0;
    for (j = 0; j < g_nvnames; j++)
      if (!strcmp(g_vnames[j].prefix, pre))
        modules = g_vnames[j].modules;
    bputs(&up, "AUTOMOD_CONFIG_VENDOR_");
    for (j = 0; pre[j]; j++)
      bputc(&up, (char)toupper((unsigned char)pre[j]));
    bfmt(h, "#define %s ", up.p);
    put_c_string(h, g_vendor[v].dir);
    bputc(h, '\n');
    bfmt(h, "#define %s_NAMES_MODULES %d\n", up.p, modules ? 1 : 0);
    bfmt(h, "#define %s_NAMES_ALL %d\n", up.p, modules ? 0 : 1);
    free(up.p);
    up.p = NULL;
    up.n = 0;
  }
}

#if !defined(_WIN32)
/* The types pass, before the build: a child process goes on with the build up to the header, and types the
 * calls there, writing the tuples; the parent waits, and reads them. Only the child's own run types. */
static void types_pass(const char *ad) {
  Buf tp = {0};
  pid_t pid;
  int st = 0;
  if (g_dispatch == DISP_OFF || g_infer)
    return;
  bfmt(&tp, "%s/types/tuples.txt", ad);
  pid = fork();
  if (pid < 0)
    die("cannot start the types pass", NULL);
  if (pid == 0) {
    g_infer = 1;
    g_tuples_out = tp.p;
    return;
  }
  if (waitpid(pid, &st, 0) < 0 || !WIFEXITED(st) || WEXITSTATUS(st) != 0)
    exit(1);
  g_tuples_path = tp.p;
}
#endif

static void run_hub(Mod *ms, size_t n, const char *out, const char *autodir);

/* ---- the types pass: the argument types of the calls to a manual function's dispatch symbol ----
 * A manual function has its own type argument, so its copies can't be told apart by the type of the
 * owner's argument alone: the copy for option_map(T, U) depends on U, which the call's argument fixes. The
 * hub reads those types with the analyzer (types/decls.c). A child process does it, before the parent
 * generates anything. It writes the header without dispatch symbols, to .automod/types, and probes each
 * manual function's parameter types for each owner instance, with its own type arguments as placeholder
 * structs. Each call's argument types are matched to the probes: the owner instance by its parameters, and
 * the own types by unifying the placeholders with the argument types. Every tuple, the explicit ones and the
 * inferred, is probed once more with its types spelled, so the dispatch table has the C type of each
 * parameter. The parent reads the tuples as if the source named them. Only POSIX: elsewhere the types pass
 * is skipped. */
#if !defined(_WIN32)
int decls_main(int argc, char **argv);


typedef struct {
  size_t mi;      /* the manual function */
  char **owner;   /* the owner instance's arguments */
  size_t nowner;
} PMap; /* the probe with this id is the function's parameters for the owner instance */
static PMap *g_pm;
static size_t g_npm, g_cpm;

typedef struct {
  char *callee, *file, *type;
  int line, idx;
} CRow;

typedef struct {
  char *name;
  char **par;
  size_t npar, cpar;
} PFn;

typedef struct {
  size_t mi;
  char **args; /* the owner's arguments, then the own */
  size_t nargs;
  const char *file; /* the caller that makes the call, and the call's line: the tuple belongs to it */
  int line;
} TupT;
static TupT *g_tup;
static size_t g_ntup, g_ctup;

/* a row of the analyzer's output: file, line, col, kind, name, type. Splits it in place */
static int row_split(char *s, char **file, char **nm, char **ty, int *line, char **kind) {
  char *f[6];
  int k = 0;
  while (k < 5) {
    char *tab = strchr(s, '\t');
    if (!tab)
      return 0;
    *tab = 0;
    f[k++] = s;
    s = tab + 1;
  }
  f[5] = s;
  *file = f[0];
  *line = atoi(f[1]);
  *kind = f[3];
  *nm = f[4];
  *ty = f[5];
  return 1;
}

/* the lines of a file, each NUL-terminated in place */
static char **lines_of(const char *path, size_t *nout) {
  size_t len = 0, nl = 0, cl = 0;
  char *text = slurp(path, &len), *s, **rows;
  if (!text) {
    *nout = 0;
    return NULL;
  }
  for (s = text; s < text + len; s++)
    if (*s == '\n')
      nl++;
  rows = xrealloc(NULL, (nl + 1) * sizeof *rows);
  s = text;
  while (s < text + len) {
    char *e = memchr(s, '\n', (size_t)((text + len) - s));
    if (!e)
      e = text + len;
    *e = 0;
    rows[cl++] = s;
    s = e + 1;
  }
  *nout = cl;
  return rows;
}

/* the analyzer on the preprocessed file in, its rows to out. A child process: the analyzer's state is global */
static int run_decls(const char *in, const char *out) {
  pid_t pid = fork();
  int st = 0;
  if (pid < 0)
    die("cannot start the type analyzer", NULL);
  if (pid == 0) {
    int fd = open(out, O_WRONLY | O_CREAT | O_TRUNC, 0644), rc;
    char *av[] = {(char *)"decls", (char *)in, NULL};
    if (fd < 0)
      _exit(2);
    dup2(fd, 1);
    setenv("DECLS_C", "1", 1);
    rc = decls_main(2, av);
    fflush(stdout);
    _exit(rc);
  }
  if (waitpid(pid, &st, 0) < 0 || !WIFEXITED(st) || WEXITSTATUS(st) != 0)
    return -1;
  return 0;
}

/* the source preprocessed, with the given folders for its includes: the analyzer reads preprocessed text */
static int preprocess_for_types(const char *src, const char *out, const char *inc1, const char *inc2) {
  Buf cmd = {0};
  const char *cc = getenv("AUTOMOD_CC");
  int rc;
  bfmt(&cmd, "%s -E -x c -I%s -I%s %s %s > %s", cc ? cc : "cc", inc1, inc2, g_cppflags, src, out);
  rc = system(cmd.p);
  free(cmd.p);
  return rc == 0 ? 0 : -1;
}

/* the arguments of an instance's key, "vec(int, double)": int and double */
static char **key_args(const char *key, size_t *nout) {
  const char *o = strchr(key, '('), *e = strrchr(key, ')'), *s;
  char **v = NULL;
  size_t n = 0, c = 0;
  *nout = 0;
  if (!o || !e || e < o)
    return NULL;
  for (s = o + 1; s < e;) {
    const char *q = s, *a, *b;
    while (q < e && *q != ',')
      q++;
    a = s;
    b = q;
    while (a < b && *a == ' ')
      a++;
    while (b > a && b[-1] == ' ')
      b--;
    PUSH(v, n, c, xstrndup(a, (size_t)(b - a)));
    s = q < e ? q + 1 : e;
  }
  *nout = n;
  return v;
}

/* whether a placeholder starts at p: the index of the own argument, and the placeholder's length */
static int ph_at(const char *p, char **ph, size_t nph, size_t *j, size_t *len) {
  size_t q;
  for (q = 0; q < nph; q++) {
    size_t l = strlen(ph[q]);
    if (!strncmp(p, ph[q], l) && !idchar((unsigned char)p[l])) {
      *j = q;
      *len = l;
      return 1;
    }
  }
  return 0;
}

/* whether the type t is the pattern p, with the placeholders taking the spans they match. val holds the spans */
static int unify(const char *p, const char *t, char **ph, size_t nph, char **val) {
  size_t j, pl;
  while (*p) {
    if (ph_at(p, ph, nph, &j, &pl)) {
      size_t L, tl = strlen(t);
      if (val[j]) {
        size_t vl = strlen(val[j]);
        return !strncmp(t, val[j], vl) && unify(p + pl, t + vl, ph, nph, val);
      }
      for (L = 1; L <= tl; L++) {
        val[j] = xstrndup(t, L);
        if (unify(p + pl, t + L, ph, nph, val))
          return 1;
        free(val[j]);
        val[j] = NULL;
      }
      return 0;
    }
    if (*t != *p)
      return 0;
    p++;
    t++;
  }
  return *t == 0;
}

/* a probe of one manual function: its owner's arguments, and its own types (placeholders or spelled) */
static void probe_block(Buf *b, const MItem *mi, size_t id, char **owner, char **ownv) {
  size_t q;
  for (q = 0; q < mi->npar; q++)
    bfmt(b, "#undef %s\n#define %s %s\n", mi->par[q], mi->par[q], owner[q]);
  for (q = 0; q < mi->nown; q++)
    bfmt(b, "#undef %s\n#define %s %s\n", mi->own[q], mi->own[q], ownv[q]);
  bfmt(b, "void automod_probe_%lu(%s);\n", (unsigned long)id, mi->ptext);
}

/* the probes' parameter types, by function: the analyzer's rows for the probe file */
static PFn *probe_fns(const char *rows_path, size_t *nout) {
  size_t n = 0, i, cn = 0, nf = 0;
  char **rows = lines_of(rows_path, &n);
  PFn *f = NULL;
  for (i = 0; i < n; i++) {
    char *file, *nm, *ty, *kind;
    int line;
    if (!row_split(rows[i], &file, &nm, &ty, &line, &kind))
      continue;
    if (!strcmp(kind, "FunctionDecl") && !strncmp(nm, "automod_probe_", 14)) {
      PFn x;
      x.name = xstrdup(nm);
      x.par = NULL;
      x.npar = x.cpar = 0;
      PUSH(f, nf, cn, x);
    } else if (!strcmp(kind, "ParmVarDecl") && nf) {
      PUSH(f[nf - 1].par, f[nf - 1].npar, f[nf - 1].cpar, xstrdup(ty));
    }
  }
  *nout = nf;
  return f;
}

/* writes the probe file, with the header, and returns the probes the analyzer typed */
static PFn *run_probes(const char *dir, const char *name, const Buf *body, const Buf *imports, size_t *npf) {
  Buf path = {0}, text = {0}, ipath = {0}, rpath = {0};
  PFn *f;
  bfmt(&path, "%s/%s.c", dir, name);
  bputs(&text, "#define module automod_types\n");
  if (imports->n)
    bfmt(&text, "#define import (%s)\n", imports->p);
  bputs(&text, "#include \"mod.h\"\n");
  bput(&text, body->p ? body->p : "", body->n);
  write_str(path.p, &text);
  bfmt(&ipath, "%s/%s.i", dir, name);
  bfmt(&rpath, "%s/%s.rows", dir, name);
  if (preprocess_for_types(path.p, ipath.p, dir, dir) != 0)
    die("the system preprocessor failed on the types probe", path.p);
  if (run_decls(ipath.p, rpath.p) != 0)
    die("the type analyzer failed on the types probe", path.p);
  f = probe_fns(rpath.p, npf);
  free(path.p);
  free(text.p);
  free(ipath.p);
  free(rpath.p);
  return f;
}

static PFn *probe_find(PFn *f, size_t nf, size_t id) {
  char want[64];
  size_t k;
  snprintf(want, sizeof want, "automod_probe_%lu", (unsigned long)id);
  for (k = 0; k < nf; k++)
    if (!strcmp(f[k].name, want))
      return &f[k];
  return NULL;
}

/* the calls to the dispatch symbols in the file base, in order: each argument's type as the analyzer reads it */
static CRow *call_rows(const char *rows_path, const char *base, size_t *nout) {
  size_t n = 0, i, c = 0, nr = 0;
  char **rows = lines_of(rows_path, &n);
  CRow *r = NULL;
  for (i = 0; i < n; i++) {
    char *file, *nm, *ty, *kind, *hash;
    int line;
    CRow x;
    if (!row_split(rows[i], &file, &nm, &ty, &line, &kind) || strcmp(kind, "CallArg") || strcmp(file, base))
      continue;
    hash = strrchr(nm, '#');
    if (!hash)
      continue;
    x.file = xstrdup(file);
    x.line = line;
    x.callee = xstrndup(nm, (size_t)(hash - nm));
    x.idx = atoi(hash + 1);
    x.type = xstrdup(ty);
    PUSH(r, nr, c, x);
  }
  *nout = nr;
  return r;
}

/* whether sym is the dispatch symbol of the function name: NAME_ */
static int dispatch_is(const char *name, const char *sym) {
  size_t l = strlen(name);
  return strlen(sym) == l + 1 && !strncmp(sym, name, l) && sym[l] == '_';
}

static int ident_only(const char *s) {
  if (!*s)
    return 0;
  for (; *s; s++)
    if (!idchar((unsigned char)*s))
      return 0;
  return 1;
}

static int tup_same(const TupT *a, const TupT *b) {
  size_t v;
  if (a->mi != b->mi || a->nargs != b->nargs)
    return 0;
  for (v = 0; v < a->nargs; v++)
    if (strcmp(a->args[v], b->args[v]))
      return 0;
  return 1;
}

/* drops a leading "const " and the owner arguments' const: a call may pass a pointer to an owner without it */
static char *drop_const(const char *s) {
  char *r = xstrdup(s), *x = strstr(r, "const ");
  if (x)
    memmove(x, x + 6, strlen(x + 6) + 1);
  return r;
}

/* the own types of a call, read against a probe of the manual function: NULL when the call doesn't match it */
static char **match_call(const MItem *mi, const PFn *pf, char **args, size_t nargs, size_t *nown_out) {
  size_t q, k;
  char **ph = xrealloc(NULL, (mi->nown ? mi->nown : 1) * sizeof *ph);
  char **val = xrealloc(NULL, (mi->nown ? mi->nown : 1) * sizeof *val);
  char **own = NULL;
  int ok = 1;
  for (q = 0; q < mi->nown; q++) {
    Buf b = {0};
    bfmt(&b, "struct automod_%s_%s", mi->name, mi->own[q]);
    ph[q] = b.p;
    val[q] = NULL;
  }
  for (k = 0; k < mi->ndpos && ok; k++) {
    size_t p = (size_t)mi->dpos[k];
    if (p >= pf->npar || p >= nargs) {
      ok = 0;
      break;
    }
    if (strstr(pf->par[p], "struct automod_")) {
      if (!unify(pf->par[p], args[p], ph, mi->nown, val))
        ok = 0;
    } else {
      char *a = drop_const(args[p]), *b = drop_const(pf->par[p]);
      if (strcmp(a, b))
        ok = 0;
      free(a);
      free(b);
    }
  }
  for (q = 0; ok && q < mi->nown; q++)
    if (!val[q] || !ident_only(val[q]))
      ok = 0;
  if (ok) {
    own = xrealloc(NULL, (mi->nown ? mi->nown : 1) * sizeof *own);
    for (q = 0; q < mi->nown; q++)
      own[q] = xstrdup(val[q]);
    *nown_out = mi->nown;
  }
  for (q = 0; q < mi->nown; q++) {
    free(ph[q]);
    free(val[q]);
  }
  free(ph);
  free(val);
  if (!ok) {
    free(own);
    return NULL;
  }
  return own;
}

/* writes the tuples: name, owner arguments, own arguments, and each parameter's C type, all tab separated */
static void write_tuples(const char *path, const MItem *mi, TupT *tup, size_t ntup, PFn *pf, size_t npf) {
  Buf b = {0};
  size_t t, v, p;
  for (t = 0; t < ntup; t++) {
    const MItem *m = &mi[tup[t].mi];
    PFn *f = probe_find(pf, npf, t);
    size_t npar = tup[t].nargs - m->nown;
    if (!f) {
      fail_path(path, 0, "the type analyzer didn't type a tuple");
      continue;
    }
    bfmt(&b, "%s\t", m->name);
    for (v = 0; v < npar; v++)
      bfmt(&b, "%s%s", v ? "," : "", tup[t].args[v]);
    bputc(&b, '\t');
    for (v = npar; v < tup[t].nargs; v++)
      bfmt(&b, "%s%s", v > npar ? "," : "", tup[t].args[v]);
    bputc(&b, '\t');
    for (p = 0; p < f->npar; p++)
      bfmt(&b, "%s%s", p ? ";" : "", f->par[p]);
    bfmt(&b, "\t%s\t%d\n", tup[t].file, tup[t].line);
  }
    write_str(path, &b);
  free(b.p);
}

/* the types pass: runs in the child. Writes the tuples to tpath, or fails at a call it can't type */
static void infer_run(Mod *ms, size_t n, const char *ad, const char *tpath) {
  Buf dirb = {0}, hdr = {0}, body = {0}, imports = {0};
  char *dir;
  size_t i, k, npf = 0, npm = 0;
  PFn *pf = NULL;
  bfmt(&dirb, "%s/types", ad);
  dir = dirb.p ? dirb.p : dirb.p;
  mkdirs(dir);
  /* the header without dispatch symbols; the dispatch names are declared, so the callers parse */
  bfmt(&hdr, "%s/mod.h", dir);
  run_hub(ms, n, hdr.p, dir);
  {
    FILE *f = fopen(hdr.p, "ab");
    if (!f)
      die("cannot write the types header", hdr.p);
    for (k = 0; k < g_ndn; k++)
      fprintf(f, "int %s();\n", g_dnames[k]);
    fclose(f);
  }
  /* the templates the probes use, imported as the callers import theirs */
  for (i = 0; i < g_nmi; i++) {
    size_t d;
    int seen = 0;
    for (d = 0; d < i && !seen; d++)
      seen = !strcmp(g_mi[d].tmpl, g_mi[i].tmpl);
    if (!seen)
      bfmt(&imports, "%s%s", imports.n ? ", " : "", g_mi[i].tmpl);
  }
  /* round 1: each manual function's parameters for each owner instance, own types as placeholders */
  for (i = 0; i < g_nmi; i++) {
    for (k = 0; k < n; k++) {
      size_t na = 0, q2;
      char **owner, **ownv;
      if (!ms[k].is_inst || strcmp(ms[k].tmpl, g_mi[i].tmpl))
        continue;
      owner = key_args(ms[k].ispec, &na);
      if (!owner || na != g_mi[i].npar)
        continue;
      ownv = xrealloc(NULL, (g_mi[i].nown ? g_mi[i].nown : 1) * sizeof *ownv);
      for (q2 = 0; q2 < g_mi[i].nown; q2++) {
        Buf ph = {0};
        bfmt(&ph, "struct automod_%s_%s", g_mi[i].name, g_mi[i].own[q2]);
        ownv[q2] = ph.p;
      }
      probe_block(&body, &g_mi[i], g_npm, owner, ownv);
      PUSH(g_pm, g_npm, g_cpm, ((PMap){i, owner, na}));
      for (q2 = 0; q2 < g_mi[i].nown; q2++)
        free(ownv[q2]);
      free(ownv);
    }
  }
  pf = run_probes(dir, "probe1", &body, &imports, &npf);
  npm = npf;
  free(body.p);
  memset(&body, 0, sizeof body);
  /* each caller's calls to the dispatch symbols, matched to the probes */
  for (k = 0; k < n; k++) {
    Buf cp = {0}, ip = {0}, rp = {0};
    size_t nr = 0, j, occ = 0, g, x = 0;
    CRow *cr;
    char *base;
    int any = 0;
    if (!ms[k].modname || ms[k].npar || ms[k].is_inst || !ms[k].tok)
      continue;
    for (j = 0; j + 1 < ms[k].ntok; j++)
      if (ms[k].tok[j].kind == T_ID && tp(&ms[k].tok[j + 1], '(')) {
        for (g = 0; g < g_ndn; g++)
          if (strlen(g_dnames[g]) == ms[k].tok[j].len && !strncmp(g_dnames[g], ms[k].tok[j].s, ms[k].tok[j].len))
            occ++, any = 1;
      }
    if (!any)
      continue;
    bfmt(&cp, "%s/c%lu.c", dir, (unsigned long)k);
    {
      Buf sb = {0};
      bput(&sb, ms[k].src, ms[k].srclen);
      write_str(cp.p, &sb);
      free(sb.p);
    }
    bfmt(&ip, "%s/c%lu.i", dir, (unsigned long)k);
    bfmt(&rp, "%s/c%lu.rows", dir, (unsigned long)k);
    {
      char *cdir = dirof(ms[k].path);
      if (preprocess_for_types(cp.p, ip.p, dir, *cdir ? cdir : ".") != 0)
        die("the system preprocessor failed on a caller", ms[k].path);
      free(cdir);
    }
    if (run_decls(ip.p, rp.p) != 0)
      die("the type analyzer failed on a caller", ms[k].path);
    base = strrchr(cp.p, '/') ? strrchr(cp.p, '/') + 1 : cp.p;
    cr = call_rows(rp.p, base, &nr);
    {
      size_t groups = 0, d2;
      for (x = 0; x < nr; x++)
        if (cr[x].idx == 0)
          for (d2 = 0; d2 < g_ndn; d2++)
            if (!strcmp(g_dnames[d2], cr[x].callee))
              groups++;
      if (groups != occ) {
        size_t line = 0;
        for (j = 0; j + 1 < ms[k].ntok && !line; j++)
          if (ms[k].tok[j].kind == T_ID && tp(&ms[k].tok[j + 1], '('))
            for (g = 0; g < g_ndn; g++)
              if (strlen(g_dnames[g]) == ms[k].tok[j].len && !strncmp(g_dnames[g], ms[k].tok[j].s, ms[k].tok[j].len))
                line = (size_t)ms[k].tok[j].line;
        fail_at(&ms[k], (int)line, "the type analyzer couldn't type every call of a dispatch symbol here");
      }
    }
    x = 0;
    while (x < nr) {
      size_t y = x, na, mx;
      char **args;
      for (y = x + 1; y < nr && cr[y].idx != 0; y++)
        ;
      na = y - x;
      args = xrealloc(NULL, (na ? na : 1) * sizeof *args);
      for (j = 0; j < na; j++)
        args[j] = cr[x + j].type;
      {
        int isman = 0;
        for (mx = 0; mx < g_nmi; mx++)
          if (dispatch_is(g_mi[mx].name, cr[x].callee))
            isman = 1;
        if (!isman) {
          free(args);
          x = y;
          continue;
        }
      }
      for (mx = 0; mx < g_nmi; mx++) {
        const MItem *mi = &g_mi[mx];
        size_t e;
        if (!dispatch_is(mi->name, cr[x].callee))
          continue;
        for (e = 0; e < g_npm; e++) {
          PFn *f;
          char **own;
          size_t nown = 0;
          TupT t;
          size_t r;
          if (g_pm[e].mi != mx)
            continue;
          f = probe_find(pf, npm, e);
          if (!f)
            continue;
          own = match_call(mi, f, args, na, &nown);
          if (!own)
            continue;
          t.mi = mx;
          t.file = ms[k].path;
          t.line = cr[x].line;
          t.nargs = g_pm[e].nowner + nown;
          t.args = xrealloc(NULL, (t.nargs ? t.nargs : 1) * sizeof *t.args);
          for (r = 0; r < g_pm[e].nowner; r++)
            t.args[r] = xstrdup(g_pm[e].owner[r]);
          for (r = 0; r < nown; r++)
            t.args[g_pm[e].nowner + r] = own[r];
          {
            int dup = 0;
            size_t d;
            for (d = 0; d < g_ntup && !dup; d++)
              dup = tup_same(&g_tup[d], &t);
            if (!dup)
              PUSH(g_tup, g_ntup, g_ctup, t);
          }
          goto matched;
        }
        continue;
      matched:
        break;
      }
      if (mx == g_nmi) {
        Buf msg = {0};
        bfmt(&msg, "no instance of %s takes these argument types", cr[x].callee);
        fail_at(&ms[k], cr[x].line, msg.p);
      }
      free(args);
      x = y;
    }
    free(cp.p);
    free(ip.p);
    free(rp.p);
  }
  /* round 2: every tuple, the explicit ones too, probed with its types spelled, for the dispatch table */
  {
    size_t gi, t, mi;
    for (gi = 0; gi < g_nxtup; gi++)
      for (mi = 0; mi < g_nmi; mi++) {
        const MItem *m = &g_mi[mi];
        size_t npar = m->npar, v;
        TupT t;
        int dup = 0;
        if (strcmp(g_xtup[gi].name, m->name) || g_xtup[gi].nargs != npar + m->nown)
          continue;
        t.mi = mi;
        t.file = "";
        t.line = 0;
        t.nargs = g_xtup[gi].nargs;
        t.args = xrealloc(NULL, (t.nargs ? t.nargs : 1) * sizeof *t.args);
        for (v = 0; v < t.nargs; v++)
          t.args[v] = xstrdup(g_xtup[gi].args[v]);
        for (v = 0; v < g_ntup && !dup; v++)
          dup = tup_same(&g_tup[v], &t);
        if (dup)
          free(t.args);
        else
          PUSH(g_tup, g_ntup, g_ctup, t);
      }
    for (t = 0; t < g_ntup; t++) {
      const MItem *m = &g_mi[g_tup[t].mi];
      char **ownv = xrealloc(NULL, (m->nown ? m->nown : 1) * sizeof *ownv);
      size_t npar = m->npar, q2;
      for (q2 = 0; q2 < m->nown; q2++)
        ownv[q2] = g_tup[t].args[npar + q2];
      probe_block(&body, m, t, g_tup[t].args, ownv);
      free(ownv);
    }
    if (g_ntup) {
      PFn *pf2 = run_probes(dir, "probe2", &body, &imports, &npf);
      write_tuples(tpath, g_mi, g_tup, g_ntup, pf2, npf);
    } else {
      FILE *f = fopen(tpath, "w");
      if (f)
        fclose(f);
    }
  }
}
#endif

static void run_hub(Mod *ms, size_t n, const char *out, const char *autodir) {
  Buf h = {0};
#if !defined(_WIN32)
  if (g_infer == 1) {
    /* the types pass's child: the header it types from has no dispatch symbols, and no fragments */
    g_infer = 2;
    g_dispatch = DISP_OFF;
    g_fragments = FRAG_OFF;
    g_templates = TPL_INLINE;
    infer_run(ms, n, autodir, g_tuples_out);
    fflush(stdout);
    fflush(stderr);
    _exit(0);
  }
#endif
  char *dir = xstrdup(autodir);
  size_t first, lo, hi, i, k, p;
  Uses *uses;
  size_t *byt, nbyt;
  uint64_t *mh; /* per ms index of a module's first entry: the hash of its signature */
  qsort(ms, n, sizeof *ms, cmp_mod);
  check_sigs(ms, n);
  uses = api_uses_build(ms, n);
  byt = inst_by_tmpl(ms, n, &nbyt);
  mh = calloc(n + 1, sizeof *mh);
  if (!mh)
    die("out of memory", NULL);
  for (i = 0; i < n; i++)
    for (k = i + 1; k < n; k++)
      if (ms[i].fid && ms[k].fid && !strcmp(ms[i].fid, ms[k].fid)) {
        fprintf(stderr, "automod: fileid '%s' is used by both %s and %s\n",
                ms[i].fid, ms[i].path, ms[k].path);
        automod_bail();
      }
  for (first = 0; first < n && !ms[first].modname; first++)
    if (!ms[first].signame)
      fprintf(stderr, "automod: warning: %s defines no '%s'; skipped\n", ms[first].path,
              g_mname);
  long *ug = xrealloc(NULL, (n ? n : 1) * sizeof *ug);
  size_t *useq = NULL, nuseq = 0;
  size_t ng_unity = unity_plan(ms, n, first, ug, &useq, &nuseq);
  {
    char *gd = source_dir(autodir);
    if (g_templates == TPL_SOURCE)
      for (i = 0; i < n; i++)
        if (ms[i].is_inst) {
          Buf ip = {0};
          size_t len = 0;
          char *text = instance_source(&ms[i], gd, out, &len);
          bfmt(&ip, "%s/%s.c", gd, ms[i].modname);
          write_if_changed(ip.p, text, len);
          free(text);
          free(ip.p);
        }
    if (!g_lsp && g_unity == UNITY_ON)
      write_unity(dir, ms, ng_unity, ug, useq, nuseq, gd);
    prune(dir, ms, n, !g_lsp, ng_unity);
    prune(gd, ms, n, 0, 0);
    free(gd);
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
       "#if defined(%s) || defined(%s)\n#ifndef %s\n#define %s ()\n#define "
       "CMOD_AUTO_IMPORT\n#endif\n",
       g_mname, g_tname, g_iname, g_iname);
  bputs(&h, "#ifndef CMOD_HUB_DEFS\n#define CMOD_HUB_DEFS\n"
            "#define CMOD_EQ(a, b) CMOD_EQ_(a, b)\n"
            "#define CMOD_EQ_(a, b) CMOD_EQ__##a##_##b\n"
            "#define CMOD_MOD_NAME(...) CMOD_MOD_NAME_(__VA_ARGS__, ~)\n"
            "#define CMOD_MOD_NAME_(m, ...) m\n"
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
  for (k = 0; k < g_nfs; k++)
    bfmt(&h, "#define CMOD_EQ__%s_%s 1\n", g_fshadow[k]->modname, g_fshadow[k]->modname);
  for (i = first; i < n; i++)
    if (ms[i].fid)
      bfmt(&h, "#define CMOD_EQ__%s_%s 1\n", ms[i].fid, ms[i].fid);
  for (i = first; i < n; i++)
    if (ms[i].is_inst && first_of_tmpl(ms, first, i))
      bfmt(&h, "#define CMOD_EQ__%s_%s 1\n", ms[i].tmpl, ms[i].tmpl);
  bfmt(&h, "#ifdef %s\n#define CMOD_THIS CMOD_MOD_NAME(%s)\n#else\n#define CMOD_THIS CMOD_MOD_NAME(%s)\n#endif\n",
       g_tname, g_tname, g_mname);
  if (g_nvendor) {
    /* package(P) in an import list is the marker CMOD_PKG_P, which the gate of each module
     * of P tests once: a whole package is one test, not a list of its modules */
    size_t v;
    for (v = 0; v < g_nvendor; v++)
      bfmt(&h, "#define CMOD_EQ__CMOD_PKG_%s_CMOD_PKG_%s 1\n", g_vendor[v].prefix,
           g_vendor[v].prefix);
  }
  bputs(&h, "#endif\n");
  if (g_nvendor)
    bputs(&h, "#define package(P) CMOD_PKG_##P\n");
  emit_config(&h, out);
  /* the template macros are the same in every unit: one guard, so a unity group can include the header
   * more than once */
  bputs(&h, "#ifndef CMOD_XMACROS\n#define CMOD_XMACROS\n");
  bputs(&h, g_xmacro.p ? g_xmacro.p : "");
  bputs(&h, "#endif\n");
  {
    size_t td;
    for (td = 0; td < g_ntdef; td++) {
      size_t a;
      bfmt(&h, "#define CMOD_EQ__%s_%s 1\n#if !defined(CMOD_IS_UNIT) && CMOD_EQ(CMOD_THIS, %s)\n",
           g_tdef[td].tmpl, g_tdef[td].tmpl, g_tdef[td].tmpl);
      if (g_tdef[td].tag)
        bfmt(&h, "typedef struct %s %s;\n", g_tdef[td].name, g_tdef[td].name);
      /* in the template's own file each parameter is its default, so the template's macro names
       * the default instance, whatever the argument is written as (a typedef can't be expanded) */
      bfmt(&h, "#undef %s\n#define %s(", g_tdef[td].tmpl, g_tdef[td].tmpl);
      for (a = 0; a < g_tdef[td].narg; a++)
        bfmt(&h, "%sA%lu", a ? ", " : "", (unsigned long)a + 1);
      bfmt(&h, ") %s\n#endif\n", g_tdef[td].name);
    }
  {
    size_t md;
    for (md = 0; md < g_nmdef; md++) {
      /* a manual function's (U) is not its parameter list: the macro drops it; a plain operation's
       * parameters are its own, so the macro keeps them */
      /* only in the template's own file: a unit of the same module, in a unity group, must not see it */
      bfmt(&h, "#if !defined(CMOD_IS_UNIT) && CMOD_EQ(CMOD_THIS, %s)\n#undef %s\n", g_mdef[md].tmpl, g_mdef[md].name);
      if (g_mdef[md].narg)
        bfmt(&h, "#define %s(...) %s(__VA_ARGS__)\n", g_mdef[md].name, g_mdef[md].name);
      else
        bfmt(&h, "#define %s(...) %s\n", g_mdef[md].name, g_mdef[md].name);
      bfmt(&h, "#endif\n");
    }
  }
  }
  /* each template's own macro is in g_xmacro, written with the template's file */

  {
    size_t ng = 0, no = 0, g;
    char *mdir = join(dir, "mods");
    /* the header's folder: the fragments are included from it, and inline code is written into it */
    char *hd = dirof(out), *frel;
    if (!*hd) {
      free(hd);
      hd = xstrdup(".");
    }
    frel = unity_rel(hd, dir);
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
      Buf pub = {0}, fp = {0}, frag = {0}, sp = {0};
      lo = gl[ord[g]];
      hi = gh[ord[g]];
      M = ms[lo].modname;
      build_module(ms, lo, hi, g_fragments == FRAG_ON ? mdir : hd, &pub);
      bfmt(&h, "/* ===== module %s ===== */\n", M);
      {
        Buf gate = {0};
        gate_of(&gate, ms, uses, n, first, M, 0);
        bfmt(&h, "#if %s\n#ifndef CMOD_PUB_%s\n#define CMOD_PUB_%s\n", gate.p, M, M);
        free(gate.p);
      }
      if (g_fragments == FRAG_ON) {
        bfmt(&h, "#include \"%s/mods/%s.h\"\n", frel, M);
        bfmt(&frag, "/* automod: fragment of %s, generated: do not edit */\n", g_hub);
        bputs(&frag, pub.p);
        bfmt(&fp, "%s/%s.h", mdir, M);
        write_if_changed(fp.p, frag.p, frag.n);
        mh[lo] = fnv_add(CMOD_FNV_BASIS, frag.p, frag.n);
      } else {
        bputs(&h, pub.p);
        bfmt(&sp, "%s/mods/%s.pub.sig", dir, M);
        if (!g_lsp)
          write_str(sp.p, &pub);
        mh[lo] = fnv_add(CMOD_FNV_BASIS, pub.p, pub.n);
      }
      bputs(&h, "#endif\n#endif\n");
      free(sp.p);
      free(fp.p);
      free(frag.p);
      free(pub.p);
    }
    free(mdir);
    free(frel);
    free(hd);
    free(gl);
    free(gh);
    free(ord);
    free(state);
  }
  /* a functor's own file reads its parameters' names from the header (see emit_param_names) */
  for (k = 0; k < g_nfs; k++)
    emit_param_names(&h, g_fshadow[k], ms, n);
  emit_dispatch(&h, ms, n, first);
  if (g_nvendor)
    bputs(&h, "#undef package\n");
  bfmt(&h,
       "#undef %s\n#undef %s\n#undef %s\n#undef export\n#ifdef CMOD_AUTO_IMPORT\n#undef "
       "CMOD_AUTO_IMPORT\n#endif\n"
       "#define CMOD_HUB_SEEN\n#elif !defined(CMOD_HUB_SEEN)\n"
       "#error \"automod: #define %s <name> or #define %s <name, (params)> before including %s\"\n#endif\n"
       "#if defined(__GNUC__)\n#pragma GCC diagnostic pop\n#endif\n",
       g_mname, g_tname, g_iname, g_mname, g_tname, g_hub);
  bputs(&h, "#endif /* AUTOMOD_SCAN */\n");
  write_str(out, &h);

  if (!g_lsp) {
    Edges E = {0};
    char *gd = source_dir(autodir);
    Grp G;
    group_build(&G, ms, n, byt, nbyt);
    for (i = first; i < n; i++) {
      Edge e;
      Strs deps = {0};
      Buf ob = {0};
      if (ms[i].is_inst && g_templates == TPL_INLINE)
        continue; /* no object of its own: the header holds its code */
      if (ug[i] >= 0)
        continue; /* in a unity file: its group has the object */
      memset(&e, 0, sizeof e);
      bfmt(&ob, "%s.o", ms[i].noext);
      e.out = ob.p;
      e.src = member_src(&ms[i], gd);
      PUSH(deps.v, deps.n, deps.c, dep_file(dir, ms[i].modname));
      module_deps(&deps, dir, ms, n, uses, byt, nbyt, &G, i, 1);
      e.dep = deps.v;
      e.ndep = deps.n;
      PUSH(E.v, E.n, E.c, e);
    }
    for (k = 0; k < ng_unity; k++) {
      Edge e;
      Strs deps = {0};
      Buf ob = {0}, sb = {0};
      memset(&e, 0, sizeof e);
      bfmt(&ob, "%s/unity/group%lu.o", dir, (unsigned long)k);
      bfmt(&sb, "%s/unity/group%lu.c", dir, (unsigned long)k);
      e.out = ob.p;
      e.src = sb.p;
      e.unit = 1;
      for (p = 0; p < nuseq; p++) {
        char *src;
        i = useq[p];
        if (ug[i] != (long)k)
          continue;
        src = member_src(&ms[i], gd);
        PUSH(e.member, e.nmember, e.cmember, xstrdup(src));
        PUSH(deps.v, deps.n, deps.c, src);
        PUSH(deps.v, deps.n, deps.c, dep_file(dir, ms[i].modname));
        module_deps(&deps, dir, ms, n, uses, byt, nbyt, &G, i, 1);
      }
      e.dep = deps.v;
      e.ndep = deps.n;
      PUSH(E.v, E.n, E.c, e);
    }
    write_stamps(dir, ms, n, &G, mh);
    write_build_files(&E, dir, out);
    group_free(&G);
    for (k = 0; k < E.n; k++) {
      size_t q;
      free(E.v[k].out);
      free(E.v[k].src);
      for (q = 0; q < E.v[k].ndep; q++)
        free(E.v[k].dep[q]);
      free(E.v[k].dep);
      for (q = 0; q < E.v[k].nmember; q++)
        free(E.v[k].member[q]);
      free(E.v[k].member);
    }
    free(E.v);
    free(gd);
  }
  uses_free(uses, n);
  free(byt);
  free(ug);
  free(useq);
  free(mh);
}

/* ---------- language server (automod lsp) ----------
 * Speaks LSP over stdio. It keeps unsaved buffers, regenerates the header from them, and
 * answers textDocument/definition with source locations instead of mod.h. Regeneration
 * runs in a forked child on POSIX, so its memory goes away with it. Windows has no fork,
 * so there it runs in the server's own process, and a failure jumps back with longjmp. */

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
/* A project: the folder with an automod.conf, its header (out), and its module files. */
static void conf_reset(int td_given);
static char *load_conf(const char *dir, int out_given, int td_given);
static char *abs_path(const char *root, const char *rel);

typedef struct {
  char *root, *out;
  char **files;
  size_t nfiles, cfiles;
  char **diag; /* the files the last build reported an error in */
  size_t ndiag, cdiag;
} Proj;
typedef struct {
  Doc *docs;
  size_t ndocs, cdocs;
  char *root;            /* the workspace: the folder the editor opened */
  Proj **projs;
  size_t nprojs, cprojs;
  char *cli_out;         /* -o, which overrides every project's out */
  char **cli_files;      /* files named on the command line */
  size_t ncli, ccli;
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
/* whether dir is a project: it has an automod.conf */
static int has_conf(const char *dir) {
  Buf b = {0};
  FILE *f;
  bfmt(&b, "%s/automod.conf", dir);
  f = fopen(b.p, "r");
  free(b.p);
  if (f) {
    fclose(f);
    return 1;
  }
  return 0;
}

static int proj_has_file(const Proj *p, const char *path) {
  size_t i;
  for (i = 0; i < p->nfiles; i++)
    if (!strcmp(p->files[i], path))
      return 1;
  return 0;
}
static Proj *lsp_proj_of(Lsp *L, const char *path);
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
static Proj *lsp_set_doc(Lsp *L, const char *path, const char *text, size_t len) {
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
  {
    Proj *p = lsp_proj_of(L, path);
    if (has_c_suffix(path) && !proj_has_file(p, path))
      PUSH(p->files, p->nfiles, p->cfiles, xstrdup(path));
    return p;
  }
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
static void write_symbols(const Mod *ms, size_t n, const char *autodir, const char *out) {
  Buf b = {0};
  size_t i, k;
  char *path;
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
      if (it->name && !it->macro)
        bfmt(&b, "%s\t%s\t%d\n", it->name, it->ofile, it->oline);
    }
  for (i = 0; i < n; i++)
    if (ms[i].is_inst && first_of_tmpl(ms, 0, i)) {
      bfmt(&b, "%s\t%s\t%d\n", ms[i].tmpl, ms[i].path, ms[i].aline);
      bfmt(&b, "CMOD_I_%s\t%s\t%d\n", ms[i].tmpl, ms[i].path, ms[i].aline);
      for (k = 0; k < ms[i].nops; k++)
        bfmt(&b, "%s_\t%s\t%d\n", ms[i].ops[k].name, ms[i].path, ms[i].ops[k].line);
    }
  /* the macros a template generates for its explicit functions: NAME names the function's line
   * in the template, and CMOD_I_NAME is the macro that expands it */
  for (k = 0; k < g_nxsym; k++)
    if (g_xsym[k].line > 0) {
      bfmt(&b, "%s\t%s\t%d\n", g_xsym[k].name, g_xsym[k].path, g_xsym[k].line);
      bfmt(&b, "CMOD_I_%s\t%s\t%d\n", g_xsym[k].name, g_xsym[k].path, g_xsym[k].line);
    }
  {
    const char *base = strrchr(out, '/');
    Buf pb = {0};
    bfmt(&pb, "%s/%s.symbols", autodir, base ? base + 1 : out);
    path = pb.p;
  }
  mkdirs(path);
  f = fopen(path, "wb");
  if (f) {
    if (b.n)
      fwrite(b.p, 1, b.n, f);
    fclose(f);
  }
  free(path);
  free(b.p);
}

/* whether text has a module or signature declaration at the start of a line: only such files
 * take part in a project, so a C file that isn't automod's can't break it */
static int has_module_line(const char *text, size_t len) {
  size_t i = 0;
  while (i < len) {
    size_t b = i, e;
    while (b < len && (text[b] == ' ' || text[b] == '\t'))
      b++;
    e = b;
    while (e < len && text[e] != '\n')
      e++;
    if (e - b > 7 && !memcmp(text + b, "#define", 7) && (text[b + 7] == ' ' || text[b + 7] == '\t')) {
      size_t k = b + 7;
      while (k < e && (text[k] == ' ' || text[k] == '\t'))
        k++;
      if (e - k > 6 && (!memcmp(text + k, "module", 6) || !memcmp(text + k, "signature", 9)) &&
          (text[k + 6] == ' ' || text[k + 6] == '\t' || text[k + 6] == '\r' || text[k + 6] == '\0' ||
           (e - k > 9 && text[k + 9] == ' ')))
        return 1;
      if (e - k > 8 && !memcmp(text + k, "template", 8) &&
          (text[k + 8] == ' ' || text[k + 8] == '\t' || text[k + 8] == '\r' || text[k + 8] == '\0'))
        return 1;
    }
    i = e + 1;
  }
  return 0;
}

/* Builds one project's header and symbols. It runs with the project's own automod.conf:
 * the settings are reset first, since they are the globals the last project set. */
/* the copies a refresh wrote: each one's path, and the package (its prefix) it copies */
typedef struct {
  char **path, **pkg;
  size_t np, cp, nk, ck;
} VCopies;
static void vendor_refresh(const char *confdir, VCopies *vc);
static void vcopies_free(VCopies *vc) {
  size_t k;
  for (k = 0; k < vc->np; k++)
    free(vc->path[k]);
  for (k = 0; k < vc->nk; k++)
    free(vc->pkg[k]);
  free(vc->path);
  free(vc->pkg);
  memset(vc, 0, sizeof *vc);
}
static int vendor_upstream(const char *path);
static const char *vendor_clash(const char *modname);

static int lsp_build(Lsp *L, Proj *p) {
  Mod *ms = NULL;
  size_t n = 0, c = 0, i, total, nvp = 0;
  char *co;
  VCopies vc = {0};
  conf_reset(L->td_given);
  co = load_conf(p->root, L->out_given, L->td_given);
  free(co);
  g_hub = strrchr(p->out, '/') ? strrchr(p->out, '/') + 1 : p->out;
#if !defined(_WIN32)
  {
    char *ad = join(p->root, AUTO_DIR);
    types_pass(ad);
    free(ad);
  }
#endif
  /* the vendored copies are written first, and are project files like the others */
  vendor_refresh(p->root, &vc);
  nvp = vc.np;
  total = p->nfiles + nvp;
  for (i = 0; i < total; i++) {
    size_t len = 0;
    const char *fpath = i < p->nfiles ? p->files[i] : vc.path[i - p->nfiles];
    char *text;
    Mod m;
    if (vendor_upstream(fpath)) /* a package's own file: the project has its copies */
      continue;
    /* a copy is read from disk: an open buffer of it would be stale */
    text = i < p->nfiles ? lsp_text(L, fpath, &len) : slurp(fpath, &len);
    if (!text) /* gone since the scan, e.g. a generated source that was pruned */
      continue;
    if (is_generated(text, len) || !has_module_line(text, len)) {
      free(text);
      continue;
    }
    m = load_text(fpath, text, len, p->root);
    if (i >= p->nfiles)
      m.pkg = xstrdup(vc.pkg[i - p->nfiles]);
    if (i < p->nfiles && m.modname && vendor_clash(m.modname)) { /* the copies are the prefix's */
      fprintf(stderr, "automod: module %s has the prefix of vendor %s: rename the module\n",
              m.modname, vendor_clash(m.modname));
      vcopies_free(&vc);
      return 1;
    }
    PUSH(ms, n, c, m);
  }
  vcopies_free(&vc);
  for (i = 0; i < n; i++)
    pkg_expand(&ms[i], ms, n);
  {
    char *ad = join(p->root, AUTO_DIR), *gd = source_dir(ad);
    split_members(&ms, &n, &c, p->root, p->out);
    {
      Buf ud = {0};
      if (p->root && *p->root)
        bfmt(&ud, "%s/%s/units", p->root, AUTO_DIR);
      else
        bfmt(&ud, "%s/units", AUTO_DIR);
      prune_units(ud.p, ms, n);
      free(ud.p);
    }
    expand_templates(&ms, &n, &c, gd, p->root);
    free(gd);
    free(ad);
  }
  for (i = 0; i < n; i++)
    preprocess_local(&ms[i]);
  for (i = 0; i < n; i++)
    parse(&ms[i]);
  {
    char *ad = join(p->root, AUTO_DIR);
    run_hub(ms, n, p->out, ad);
    write_symbols(ms, n, ad, p->out);
    free(ad);
  }
  return 0;
}

/* The line of text that number line (1-based) is, and its length in bytes (without the line
 * break). An editor's column is a UTF-16 unit; for ASCII that's the same. */
static size_t line_length(const char *text, size_t len, int line) {
  size_t i = 0, l = 1, e;
  while ((int)l < line && i < len) {
    if (text[i] == '\n')
      l++;
    i++;
  }
  e = i;
  while (e < len && text[e] != '\n' && text[e] != '\r')
    e++;
  return e - i;
}

/* Publishes a project's failed check as the editor's diagnostics: each recorded line is an
 * error, at its line, from "automod". A file the last build flagged and this one doesn't
 * gets an empty list, which clears it. */
static void lsp_publish(Lsp *L, Proj *p, const char *rec, size_t n) {
  struct Hit {
    char *path, *msg;
    int line;
  } *hits = NULL;
  size_t nh = 0, ch = 0, i, k;
  char **now = NULL;
  size_t nnow = 0, cnow = 0;
  size_t off = 0;
  while (off < n) {
    const char *nl = memchr(rec + off, '\n', n - off), *t1, *t2;
    size_t e = nl ? (size_t)(nl - rec) : n;
    struct Hit h;
    t1 = memchr(rec + off, '\t', e - off);
    t2 = t1 ? memchr(t1 + 1, '\t', e - (size_t)(t1 - rec) - 1) : NULL;
    if (t1 && t2) {
      h.path = xstrndup(rec + off, (size_t)(t1 - (rec + off)));
      h.line = atoi(t1 + 1);
      h.msg = xstrndup(t2 + 1, e - (size_t)(t2 + 1 - rec));
      PUSH(hits, nh, ch, h);
    }
    off = e + 1;
  }
  for (i = 0; i < nh; i++) {
    int seen = 0;
    size_t j;
    for (j = 0; j < nnow; j++)
      if (!strcmp(now[j], hits[i].path))
        seen = 1;
    if (seen)
      continue;
    PUSH(now, nnow, cnow, xstrdup(hits[i].path));
    {
      Buf b = {0};
      size_t tl = 0, lnlen;
      char *text, *uri;
      char num[32];
      int first = 1;
      text = lsp_text(L, hits[i].path, &tl);
      bputs(&b, "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/publishDiagnostics\",\"params\":{\"uri\":");
      uri = path_to_uri(hits[i].path);
      jw_str(&b, uri);
      free(uri);
      bputs(&b, ",\"diagnostics\":[");
      for (k = 0; k < nh; k++) {
        int ln;
        if (strcmp(hits[k].path, hits[i].path))
          continue;
        ln = hits[k].line > 0 ? hits[k].line - 1 : 0;
        lnlen = text ? line_length(text, tl, ln + 1) : 0;
        if (!first)
          bputc(&b, ',');
        first = 0;
        bputs(&b, "{\"range\":{\"start\":{\"line\":");
        snprintf(num, sizeof num, "%d", ln);
        bputs(&b, num);
        bputs(&b, ",\"character\":0},\"end\":{\"line\":");
        bputs(&b, num);
        snprintf(num, sizeof num, "%lu", (unsigned long)lnlen);
        bputs(&b, ",\"character\":");
        bputs(&b, num);
        bputs(&b, "}},\"severity\":1,\"source\":\"automod\",\"message\":");
        jw_str(&b, hits[k].msg);
        bputc(&b, '}');
      }
      bputs(&b, "]}}");
      lsp_send(b.p, b.n);
      free(b.p);
      free(text);
    }
  }
  for (i = 0; i < p->ndiag; i++) {
    int still = 0;
    size_t j;
    for (j = 0; j < nnow; j++)
      if (!strcmp(now[j], p->diag[i]))
        still = 1;
    if (still)
      continue;
    {
      Buf b = {0};
      char *uri = path_to_uri(p->diag[i]);
      bputs(&b, "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/publishDiagnostics\",\"params\":{\"uri\":");
      jw_str(&b, uri);
      free(uri);
      bputs(&b, ",\"diagnostics\":[]}}");
      lsp_send(b.p, b.n);
      free(b.p);
    }
  }
  for (i = 0; i < p->ndiag; i++)
    free(p->diag[i]);
  free(p->diag);
  p->diag = now;
  p->ndiag = nnow;
  p->cdiag = cnow;
  for (i = 0; i < nh; i++) {
    free(hits[i].path);
    free(hits[i].msg);
  }
  free(hits);
}

/* Regeneration in the server's own process: this memory is not freed until the server exits, so
 * a build's globals carry into the next one. Windows has no fork, so it always runs here;
 * AUTOMOD_LSP_INPROC=1 runs it here on POSIX too, so the tests can check this path anywhere. */
static void lsp_regenerate_inproc(Lsp *L, Proj *p) {
  volatile int ok = 0;
  g_diag_buf.n = 0;
  if (setjmp(g_fail_jb) == 0) {
    g_fail_armed = 1;
    lsp_build(L, p);
    ok = 1;
  }
  g_fail_armed = 0;
  if (!ok)
    fprintf(stderr, "automod: header generation failed\n");
  lsp_publish(L, p, g_diag_buf.p ? g_diag_buf.p : "", g_diag_buf.n);
  g_diag_buf.n = 0;
}
#if defined(_WIN32)
static void lsp_regenerate(Lsp *L, Proj *p) {
  lsp_regenerate_inproc(L, p);
}
#else
static void lsp_regenerate_forked(Lsp *L, Proj *p) {
  pid_t pid;
  int status = 0, fds[2];
  Buf rec = {0};
  if (pipe(fds) != 0) {
    fprintf(stderr, "automod: pipe failed\n");
    return;
  }
  pid = fork();
  if (pid < 0) {
    fprintf(stderr, "automod: fork failed\n");
    close(fds[0]);
    close(fds[1]);
    return;
  }
  if (pid == 0) {
    close(fds[0]);
    g_diag_fd = fds[1];
    _exit(lsp_build(L, p));
  }
  close(fds[1]);
  {
    char chunk[1024];
    ssize_t r;
    while ((r = read(fds[0], chunk, sizeof chunk)) > 0)
      bput(&rec, chunk, (size_t)r);
  }
  close(fds[0]);
  if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
    fprintf(stderr, "automod: header generation failed\n");
  lsp_publish(L, p, rec.p ? rec.p : "", rec.n);
  free(rec.p);
}
static void lsp_regenerate(Lsp *L, Proj *p) {
  if (getenv("AUTOMOD_LSP_INPROC"))
    lsp_regenerate_inproc(L, p);
  else
    lsp_regenerate_forked(L, p);
}
#endif

/* the symbol table of the project rooted at root, for a header named out: AUTO_DIR/<name>.symbols,
 * the same file write_symbols writes */
static char *symbols_path(const char *root, const char *out) {
  const char *base = strrchr(out, '/');
  Buf b = {0};
  bfmt(&b, "%s/%s/%s.symbols", root, AUTO_DIR, base ? base + 1 : out);
  return b.p;
}

/* the symbol table of a project, as symbols_path names it */
static char *symbols_of(const Proj *p) {
  return symbols_path(p->root, p->out);
}

/* first symbol named `name`, preferring one declared in file `from`; symbols is the file of the
 * project's symbol table */
static int lsp_lookup(const char *symbols, const char *name, const char *from, char **file,
                      int *line) {
  size_t len = 0, i, ls = 0, nl = strlen(name);
  char *text;
  int have_any = 0, have_here = 0;
  char *any_file = NULL, *here_file = NULL;
  int any_line = 0, here_line = 0;
  text = slurp(symbols, &len);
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

/* If file is a vendored copy and the package is still there, the package's file, and the
 * name as the package writes it (rename.map gives it). The copy keeps the package's line
 * numbers, so the line is the same. */
static char *conf_trim(const char *s, size_t n);
static int path_exists(const char *path);

static int vendor_origin(const char *file, const char *name, char **upath, char **uname) {
  const char *slash = strrchr(file, '/');
  char *dir, *from, *origin, *map, *text;
  const char *p;
  size_t n = 0;
  if (!slash)
    return 0;
  dir = xstrndup(file, (size_t)(slash - file));
  if (!strstr(dir, "/.automod/vendor/")) {
    free(dir);
    return 0;
  }
  from = join(dir, "from");
  text = slurp(from, &n);
  free(from);
  if (!text) {
    free(dir);
    return 0;
  }
  origin = conf_trim(text, strcspn(text, "\r\n"));
  free(text);
  *upath = join(origin, slash + 1);
  free(origin);
  if (!path_exists(*upath)) {
    free(*upath);
    free(dir);
    return 0;
  }
  *uname = xstrdup(name);
  map = join(dir, "rename.map");
  text = slurp(map, &n);
  free(map);
  for (p = text; p && *p;) {
    const char *eol = strchr(p, '\n');
    char old[512], nw[512], line[1024];
    size_t ll = eol ? (size_t)(eol - p) : strlen(p);
    if (ll < sizeof line) {
      memcpy(line, p, ll);
      line[ll] = '\0';
      if (sscanf(line, "%*s %511s %511s", old, nw) == 2 && !strcmp(nw, name)) {
        free(*uname);
        *uname = xstrdup(old);
        break;
      }
    }
    p = eol ? eol + 1 : p + ll;
  }
  free(text);
  free(dir);
  return 1;
}

static void lsp_definition(Lsp *L, const JV *id, const JV *params) {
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
  if (name) {
    char *sym = symbols_of(lsp_proj_of(L, path));
    int found = lsp_lookup(sym, name, path, &tfile, &tline);
    free(sym);
    if (!found) {
      free(name);
      lsp_reply(id, "null");
      return;
    }
  } else {
    lsp_reply(id, "null");
    return;
  }
  {
    char *up = NULL, *un = NULL;
    if (vendor_origin(tfile, name, &up, &un)) {
      free(tfile);
      tfile = up;
      free(name);
      name = un;
    }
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
/* the .c files under dir; with skip, the folders of other projects (those with an automod.conf) are left out */
static int vendor_upstream(const char *path);
static void scan_c(const char *dir, char ***files, size_t *n, size_t *c, int skip) {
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
      if (!skip || (!has_conf(p) && !vendor_upstream(p)))
        scan_c(p, files, n, c, skip);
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
/* the .c files under dir; with skip, the folders of other projects (those with an automod.conf) are left out */
static void scan_c(const char *dir, char ***files, size_t *n, size_t *c, int skip) {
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
      if (!skip || (!has_conf(p) && !vendor_upstream(p)))
        scan_c(p, files, n, c, skip);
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

/* the folder of path's project: the nearest folder above it, inside the workspace, that has
 * an automod.conf; the workspace itself when none does */
static char *project_root_of(const Lsp *L, const char *path) {
  char *d = dirof(path);
  size_t rl = strlen(L->root);
  for (;;) {
    char *up;
    if (has_conf(d))
      return d;
    if (strlen(d) <= rl || strncmp(d, L->root, rl))
      break;
    up = dirof(d);
    free(d);
    d = up;
  }
  free(d);
  return xstrdup(L->root);
}

/* A project's config, read for discovery. A bad value stops the build, not the server: the
 * error is reported, and the project's settings are the defaults. The build reads the
 * config again and reports it there. */
static char *lsp_load_conf(Lsp *L, const char *root) {
  char *volatile co = NULL;
  volatile int ok = 0;
  conf_reset(L->td_given);
  if (setjmp(g_fail_jb) == 0) {
    g_fail_armed = 1;
    co = load_conf(root, L->out_given, L->td_given);
    ok = 1;
  }
  g_fail_armed = 0;
  if (!ok) {
    conf_reset(L->td_given);
    co = NULL;
  }
  return co;
}

/* the project rooted at root, made the first time one of its files is opened */
static Proj *lsp_proj_for_root(Lsp *L, const char *root) {
  size_t k;
  Proj *p;
  char *co;
  for (k = 0; k < L->nprojs; k++)
    if (!strcmp(L->projs[k]->root, root))
      return L->projs[k];
  if (L->nprojs >= L->cprojs) {
    L->cprojs = L->cprojs ? L->cprojs * 2 : 4;
    L->projs = xrealloc(L->projs, L->cprojs * sizeof *L->projs);
  }
  p = calloc(1, sizeof *p);
  if (!p)
    die("out of memory", NULL);
  L->projs[L->nprojs++] = p;
  p->root = xstrdup(root);
  co = lsp_load_conf(L, root);
  p->out = abs_path(root, L->cli_out ? L->cli_out : co ? co : "mod.h");
  free(co);
  scan_c(root, &p->files, &p->nfiles, &p->cfiles, 1);
  for (k = 0; k < p->nfiles; k++)
    p->files[k] = abs_path(root, p->files[k]);
  for (k = 0; k < L->ncli; k++) {
    char *f = abs_path(L->root, L->cli_files[k]), *r = project_root_of(L, f);
    if (!strcmp(r, root) && !proj_has_file(p, f))
      PUSH(p->files, p->nfiles, p->cfiles, f);
    else
      free(f);
    free(r);
  }
  return p;
}

static Proj *lsp_proj_of(Lsp *L, const char *path) {
  char *r = project_root_of(L, path);
  Proj *p = lsp_proj_for_root(L, r);
  free(r);
  return p;
}

/* the settings a project starts from, before its automod.conf is read on top of them */
static int rn_prefix_ok(const char *s);
static char *conf_trim(const char *s, size_t n);


static void vendor_names_set(const char *prefix, size_t pl, const char *val) {
  char *pre = xstrndup(prefix, pl);
  VNames v;
  size_t k;
  if (!rn_prefix_ok(pre)) {
    fprintf(stderr, "automod: automod.conf: vendor.%s.names needs a vendor prefix\n", pre);
    automod_bail();
  }
  if (!strcmp(val, "modules"))
    v.modules = 1;
  else if (!strcmp(val, "all"))
    v.modules = 0;
  else {
    fprintf(stderr, "automod: automod.conf: vendor.%s.names is modules or all, not %s\n", pre, val);
    automod_bail();
  }
  for (k = 0; k < g_nvnames; k++)
    if (!strcmp(g_vnames[k].prefix, pre)) {
      fprintf(stderr, "automod: automod.conf: vendor.%s.names is given twice\n", pre);
      automod_bail();
    }
  v.prefix = pre;
  PUSH(g_vnames, g_nvnames, g_cvnames, v);
}

static int vendor_modules_mode(const char *prefix) {
  size_t k;
  for (k = 0; k < g_nvnames; k++)
    if (!strcmp(g_vnames[k].prefix, prefix))
      return g_vnames[k].modules;
  return 0;
}

static void vendor_clear(void) {
  size_t k;
  for (k = 0; k < g_nvnames; k++)
    free(g_vnames[k].prefix);
  free(g_vnames);
  g_vnames = NULL;
  g_nvnames = g_cvnames = 0;
  for (k = 0; k < g_nvendor; k++) {
    free(g_vendor[k].dir);
    free(g_vendor[k].prefix);
    free(g_vendor[k].root);
  }
  free(g_vendor);
  g_vendor = NULL;
  g_nvendor = g_cvendor = 0;
}

/* One vendor.PREFIX=DIR line: the package at DIR, used through copies renamed with PREFIX.
 * The prefix names the package, so the lines are an object keyed by prefix. Two prefixes
 * that are equal, or one the other followed by '_', would name the same things: an error. */
static void vendor_add(const char *prefix, const char *dir, const char *root) {
  Vendor v;
  size_t k;
  if (!rn_prefix_ok(prefix) || !dir[0]) {
    fprintf(stderr, "automod: automod.conf: vendor.PREFIX=DIR needs an identifier as the prefix, "
                    "e.g. vendor.lib=./vendor/foo\n");
    automod_bail();
  }
  v.prefix = xstrdup(prefix);
  v.dir = xstrdup(dir);
  v.root = xstrdup(root);
  for (k = 0; k < g_nvendor; k++) {
    const char *a = g_vendor[k].prefix, *b = v.prefix;
    size_t al = strlen(a), bl = strlen(b);
    if (!strcmp(a, b)) {
      fprintf(stderr, "automod: automod.conf: vendor.%s is given twice\n", a);
      automod_bail();
    }
    if ((al < bl && !strncmp(a, b, al) && b[al] == '_') ||
        (bl < al && !strncmp(a, b, bl) && a[bl] == '_')) {
      fprintf(stderr, "automod: automod.conf: vendor prefixes '%s' and '%s' would name the same things\n",
              a, b);
      automod_bail();
    }
  }
  PUSH(g_vendor, g_nvendor, g_cvendor, v);
}

/* The vendor whose prefix a module of the project would clash with: a module named
 * prefix, or prefix_ and more, is a name the copies use. NULL if none. */
static const char *vendor_clash(const char *modname) {
  size_t k;
  for (k = 0; k < g_nvendor; k++) {
    size_t pl = strlen(g_vendor[k].prefix);
    if (!strncmp(modname, g_vendor[k].prefix, pl) &&
        (modname[pl] == '\0' || modname[pl] == '_'))
      return g_vendor[k].prefix;
  }
  return NULL;
}

static int vendor_has(const char *prefix) {
  size_t k;
  for (k = 0; k < g_nvendor; k++)
    if (!strcmp(g_vendor[k].prefix, prefix))
      return 1;
  return 0;
}

/* package(NAME) in m's import or export list: the modules of that vendored package, added
 * to the list by name. A package's own copies can't name a package: their imports are the
 * package's, so a package can't use another one through the project. */
static void pkg_expand(Mod *m, const Mod *ms, size_t n) {
  size_t k;
  if (!m->npkimp && !m->npkexp)
    return;
  if (m->pkg)
    fail_at(m, m->pkline, "a vendored package can't import a package: import it in your own code");
  for (k = 0; k < m->npkimp + m->npkexp; k++) {
    int isexp = k >= m->npkimp;
    const char *P = isexp ? m->pkexp[k - m->npkimp] : m->pkimp[k];
    size_t x, found = 0;
    if (!vendor_has(P)) {
      char msg[256];
      snprintf(msg, sizeof msg, "package %s is not a vendor: add vendor.%s=DIR to automod.conf",
               P, P);
      fail_at(m, m->pkline, msg);
    }
    for (x = 0; x < n; x++) {
      if (!ms[x].pkg || ms[x].is_inst || !ms[x].modname || strcmp(ms[x].pkg, P))
        continue;
      found = 1;
      if (isexp) {
        if (!in_list(m->exp, m->nexp, ms[x].modname))
          PUSH(m->exp, m->nexp, m->cexp, xstrdup(ms[x].modname));
      } else if (!in_list(m->imp, m->nimp, ms[x].modname))
        PUSH(m->imp, m->nimp, m->cimp, xstrdup(ms[x].modname));
    }
    if (!found) {
      char msg[256];
      snprintf(msg, sizeof msg, "package %s has no modules to import", P);
      fail_at(m, m->pkline, msg);
    }
    if (isexp) {
      size_t j;
      for (j = 0; j < m->npkimp && strcmp(m->pkimp[j], P); j++)
        ;
      if (j == m->npkimp) {
        char msg[256];
        snprintf(msg, sizeof msg,
                 "export of package %s needs #define import (package(%s))", P, P);
        fail_at(m, m->pkline, msg);
      }
    }
  }
}

/* whether path is a vendored package's folder, or inside one: its files are the package's,
 * not the project's, since the project uses their renamed copies */
static int vendor_upstream(const char *path) {
  size_t k, pl;
  char *q = normpath(path);
  int r = 0;
  for (k = 0; k < g_nvendor && !r; k++) {
    char *up = normpath(join(g_vendor[k].root, g_vendor[k].dir));
    pl = strlen(up);
    if (!strncmp(q, up, pl) && (q[pl] == '\0' || q[pl] == '/'))
      r = 1;
    free(up);
  }
  free(q);
  return r;
}

static void conf_reset(int td_given) {
  size_t k;
  vendor_clear();
  if (!td_given)
    g_typedefs = TD_EXPAND;
  free(g_gen);
  g_gen = NULL;
  g_templates = TPL_INLINE;
  g_dispatch = DISP_OFF;
  g_fragments = FRAG_OFF;
  g_unity = UNITY_OFF;
  g_unity_group = 16;
  for (k = 0; k < g_nunity_ex; k++)
    free(g_unity_ex[k]);
  g_nunity_ex = 0;
  g_build = BLD_MAKE;
  free(g_cc);
  g_cc = NULL;
  free(g_cflags);
  g_cflags = NULL;
}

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
/* unity_exclude: the comma-separated names of modules that stay out of the unity files */
static void set_unity_exclude(const char *list) {
  const char *p = list;
  size_t k;
  for (k = 0; k < g_nunity_ex; k++)
    free(g_unity_ex[k]);
  g_nunity_ex = 0;
  while (*p) {
    const char *e = strchr(p, ',');
    char *name;
    if (!e)
      e = p + strlen(p);
    name = conf_trim(p, (size_t)(e - p));
    if (name[0])
      PUSH(g_unity_ex, g_nunity_ex, g_cunity_ex, name);
    else
      free(name);
    p = *e ? e + 1 : e;
  }
}

/* build=: a comma-separated list of the build files to write, make, ninja, cmake, json */
static void set_build(const char *list) {
  const char *p = list;
  unsigned bits = 0;
  while (*p) {
    const char *e = strchr(p, ',');
    char *name;
    if (!e)
      e = p + strlen(p);
    name = conf_trim(p, (size_t)(e - p));
    if (!strcmp(name, "make"))
      bits |= BLD_MAKE;
    else if (!strcmp(name, "ninja"))
      bits |= BLD_NINJA;
    else if (!strcmp(name, "cmake"))
      bits |= BLD_CMAKE;
    else if (!strcmp(name, "json"))
      bits |= BLD_JSON;
    else if (!strcmp(name, "meson"))
      bits |= BLD_MESON;
    else if (!strcmp(name, "just"))
      bits |= BLD_JUST;
    else if (name[0]) {
      fprintf(stderr,
              "automod: automod.conf: bad build value: %s (make, ninja, cmake, json, meson, or just)\n",
              name);
      automod_bail();
    }
    free(name);
    p = *e ? e + 1 : e;
  }
  if (!bits) {
    fprintf(stderr, "automod: automod.conf: build needs one or more of make, ninja, cmake, json, meson, just\n");
    automod_bail();
  }
  g_build = bits;
}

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
        int td = -1;
        if (!strcmp(val, "expand"))
          td = TD_EXPAND;
        else if (!strcmp(val, "c11"))
          td = TD_C11;
        else if (!strcmp(val, "forbid"))
          td = TD_FORBID;
        if (td < 0) {
          fprintf(stderr, "automod: automod.conf: bad typedefs value: %s (expand, c11, or forbid)\n",
                  val);
          automod_bail();
        }
        if (!td_given)
          g_typedefs = td;
      } else if (!strcmp(key, "gen")) {
        free(g_gen);
        g_gen = val;
        val = NULL;
      } else if (!strcmp(key, "templates")) {
        if (!strcmp(val, "inline"))
          g_templates = TPL_INLINE;
        else if (!strcmp(val, "source"))
          g_templates = TPL_SOURCE;
        else {
          fprintf(stderr, "automod: automod.conf: bad templates value: %s (inline or source)\n",
                  val);
          automod_bail();
        }
      } else if (!strcmp(key, "unity")) {
        if (!strcmp(val, "off"))
          g_unity = UNITY_OFF;
        else if (!strcmp(val, "on"))
          g_unity = UNITY_ON;
        else {
          fprintf(stderr, "automod: automod.conf: bad unity value: %s (off or on)\n", val);
          automod_bail();
        }
      } else if (!strcmp(key, "unity_group")) {
        char *end = NULL;
        unsigned long v = strtoul(val, &end, 10);
        if (!val[0] || *end) {
          fprintf(stderr, "automod: automod.conf: bad unity_group value: %s (a number; 0 for all)\n",
                  val);
          automod_bail();
        }
        g_unity_group = (size_t)v;
      } else if (!strcmp(key, "unity_exclude")) {
        set_unity_exclude(val);
      } else if (!strcmp(key, "build")) {
        set_build(val);
      } else if (!strncmp(key, "vendor.", 7) && strlen(key) > 13 &&
                 !strcmp(key + strlen(key) - 6, ".names")) {
        vendor_names_set(key + 7, strlen(key) - 13, val);
      } else if (!strncmp(key, "vendor.", 7)) {
        vendor_add(key + 7, val, dir);
      } else if (!strcmp(key, "vendor")) {
        fprintf(stderr, "automod: automod.conf: a package is vendor.PREFIX=DIR, e.g. "
                        "vendor.lib=./vendor/foo\n");
        automod_bail();
      } else if (!strcmp(key, "cc")) {
        free(g_cc);
        g_cc = val;
        val = NULL;
      } else if (!strcmp(key, "cflags")) {
        free(g_cflags);
        g_cflags = val;
        val = NULL;
      } else if (!strcmp(key, "fragments")) {
        if (!strcmp(val, "off"))
          g_fragments = FRAG_OFF;
        else if (!strcmp(val, "on"))
          g_fragments = FRAG_ON;
        else {
          fprintf(stderr, "automod: automod.conf: bad fragments value: %s (off or on)\n", val);
          automod_bail();
        }
      } else if (!strcmp(key, "dispatch")) {
        if (!strcmp(val, "off"))
          g_dispatch = DISP_OFF;
        else if (!strcmp(val, "c11"))
          g_dispatch = DISP_C11;
        else if (!strcmp(val, "builtin"))
          g_dispatch = DISP_BUILTIN;
        else {
          fprintf(stderr, "automod: automod.conf: bad dispatch value: %s (off, c11, or builtin)\n",
                  val);
          automod_bail();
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
    L->root = ru ? uri_to_path(ru) : (rp ? xstrdup(rp) : xstrdup("."));
    L->root = normpath(L->root);
    lsp_reply(id,
              "{\"capabilities\":{\"textDocumentSync\":{\"openClose\":true,\"change\":1},"
              "\"definitionProvider\":true},\"serverInfo\":{\"name\":\"automod\"}}");
    return;
  }
  if (!strcmp(method, "initialized")) {
    /* every project that has module files gets its header now, as the editor opens them */
    char **all = NULL;
    size_t na = 0, ca = 0, k;
    scan_c(L->root, &all, &na, &ca, 0);
    for (k = 0; k < na; k++) {
      char *f = abs_path(L->root, all[k]);
      lsp_proj_of(L, f);
      free(f);
    }
    for (k = 0; k < L->nprojs; k++)
      lsp_regenerate(L, L->projs[k]);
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
    {
      Proj *p;
      path = uri_to_path(uri);
      p = lsp_set_doc(L, path, text, strlen(text));
      free(path);
      lsp_regenerate(L, p);
    }
    return;
  }
  if (!strcmp(method, "textDocument/didClose")) {
    const char *uri = jv_strv(jv_get(jv_get(params, "textDocument"), "uri"));
    char *path;
    if (!uri)
      return;
    {
      Proj *p;
      path = uri_to_path(uri);
      lsp_drop_doc(L, path);
      p = lsp_proj_of(L, path);
      free(path);
      lsp_regenerate(L, p);
    }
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
      L.cli_out = argv[++i];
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
      PUSH(L.cli_files, L.ncli, L.ccli, argv[i]);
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
      "usage: automod hub   [-o mod.h] [-m module] [-i import] [--typedefs=expand|c11|forbid]\n"
      "                     [--cpp=local|cc] [--cpp-flags=STRING] files...\n"
      "       automod gen   [-r root] [-o outdir] files...\n"
      "       automod print file.c\n"
      "       automod link  [-r root] [-e ext] entry.c files...\n"
      "       automod lsp   [-o mod.h] [files...]\n"
      "       automod rename -o outdir PREFIX files...\n",
      f);
}

static void usage(void) {
  print_usage(stderr);
  exit(2);
}

/* ---------- renaming: automod rename ----------
 * Vendoring copies a package's sources with each name it declares prefixed, so the copy
 * can sit beside a project's own modules. The renamer changes identifiers and nothing
 * else: every other byte of each file is kept, line breaks included, so a copy differs
 * from its upstream file only inside renamed identifiers.
 *
 * Renamed: the package's file-scope names (functions, variables, typedefs, enumerators,
 * macros, module and signature names) and its tags. A name is renamed in its own namespace
 * everywhere it appears, so scopes keep their meaning even where a local shadows it.
 * Never renamed: member names, labels, and attribute operands, which are separate
 * namespaces, and names the package doesn't declare, such as system functions.
 * Anything the renamer can't place is an error, and no file is written. */

typedef struct {
  char **v;
  size_t n, c;
  int sorted;
} RnSet;
static RnSet rn_ord, rn_tag;
/* names and files the caller keeps as written: rename --keep=NAME, --keep-file=PATH */
static RnSet rn_kept, rn_keep_files;
/* rename --cpp=cc: the build configurations (--cpp-flags), and the names the package defines
 * as a function or a variable, which are never kept since their symbols would override the
 * system's */
static RnSet rn_cfgs, rn_defs, rn_pkg_macros;
static RnSet rn_modnames;   /* the package's module names, from #define module */
static int rn_modules_only; /* vendor.PREFIX.names=modules: rename only the modules' names */
static int rn_auto;
static RnSet rn_fwd; /* tags that are only forward-declared: 'struct X;' */
static RnSet rn_tmpl, rn_par; /* template names, and their parameters */
/* a template instance a package names: pre is as written (vec_int, or an alias), npre
 * its renamed form, tmpl its template */
typedef struct {
  char *pre, *npre, *tmpl;
} RnInst;
static RnInst *rn_inst;
static size_t rn_ninst, rn_cinst;
static size_t *rn_iord; /* rn_inst's indices, sorted by pre: the lookup in rn_inst_to */
static const char *rn_prefix;

typedef struct RnFile RnFile;
/* a file-scope macro call, replaced in the copy by its expansion, renamed: the text is in
 * ef, lines is the call's line count, which the copy keeps as newlines */
typedef struct {
  size_t off, end;
  int line, endline, nl;
  const char *path, *macro;
  RnFile *ef;
  char *text;
} RnExp;
struct RnFile {
  const char *path, *src;
  size_t len, nt, np;
  Tok *t;
  const Tok **p; /* the tokens that aren't preprocessor lines */
  int *cpp, *pcpp; /* 1 in a branch only C++ builds see, parallel to t and p */
  RnSet decl, tdecl; /* the ordinary names and tags this file declares, for the system check */
  RnSet defs;        /* the functions and variables this file defines */
  int included;      /* another file of the package #includes it, so it isn't a unit of its own */
  int shim;      /* a copy of a system header, such as a bundled dirent.h: its names are the
                  * system's, so they're left as written */
  int keep;      /* rename --keep-file: copied as written, its references included */
  int sigfile;   /* a file that declares a signature: its declarations are the package's */
  int top;       /* a file of the package, not an expansion: its macro calls are expanded */
  RnSet mdefs;   /* the macros this file defines */
  RnSet incs;    /* the base names of the files it #includes */
  RnSet inE;     /* the package's macros in effect in this file: its own and those of the files it
                  * reaches through #include, as the preprocessor sees them */
  RnExp *exps;
  int tailfdef; /* the statement after the last declaration is a definition: a macro that expands
                 * to a function header, followed by its body */
  size_t nexps, cexps;
};
static Pp *rn_pp;             /* the package's macros */
static RnSet rn_ambig;        /* macros defined more than once, or undefined: not expanded */
static RnSet rn_cambig;       /* macros defined more than once, one under #if: not expanded */
static RnSet rn_conddef;      /* macros whose first definition is under #if */
static RnSet rn_cdef;         /* ordinary macros defined under #if */
static RnSet rn_cppmac;       /* macros defined only in C++-only branches */
static RnSet rn_othermac;     /* macros defined anywhere else */

typedef struct {
  size_t off, len;
  char *to; /* the text that replaces the identifier */
} RnSpan;
typedef struct {
  RnSpan *v;
  size_t n, c;
} RnSpans;

typedef struct {
  int body; /* a struct or union body: its identifiers are members */
  int pd;   /* the parenthesis depth where it opened */
} RnBrace;

static const char *rn_kw[] = {
    "auto", "break", "case", "char", "const", "continue", "default", "do", "double",
    "else", "enum", "extern", "float", "for", "goto", "if", "inline", "int", "long",
    "register", "restrict", "return", "short", "signed", "sizeof", "static", "struct",
    "switch", "typedef", "union", "unsigned", "void", "volatile", "while", "_Bool",
    "_Complex", "_Imaginary", "_Alignas", "_Alignof", "_Atomic", "_Generic", "_Noreturn",
    "_Static_assert", "_Thread_local", "__inline", "__inline__", "__restrict",
    "__restrict__", "__extension__", "__attribute__", "__declspec", "__asm__", "__asm",
    "asm", "__typeof__", "typeof", "__volatile__", "__const", "__signed__", NULL};

static int rn_kwd(const Tok *t) {
  size_t i;
  if (t->kind != T_ID)
    return 0;
  for (i = 0; rn_kw[i]; i++)
    if (tis(t, rn_kw[i]))
      return 1;
  return 0;
}

/* Names the C standard library owns. A package may define one itself for an old compiler
 * (raylib's C89 bool is the common case), but on a build where the standard header defines
 * it, prefixing the package's branch would leave every use without a definition. Leaving
 * these names alone keeps both branches valid. */
static int rn_std_name(const Tok *t) {
  /* a name that starts with two underscores, or an underscore and a capital, is reserved for
   * the implementation: the system's headers test some, such as _GNU_SOURCE, so it stays */
  if (t->len >= 2 && t->s[0] == '_' && (t->s[1] == '_' || (t->s[1] >= 'A' && t->s[1] <= 'Z')))
    return 1;
  static const char *v[] = {
      "bool",         "true",          "false",         "NULL",
      "size_t",       "ssize_t",       "ptrdiff_t",     "wchar_t",
      "char16_t",     "char32_t",      "va_list",       "FILE",
      "time_t",       "clock_t",       "off_t",         "errno",
      "intptr_t",     "uintptr_t",     "intmax_t",      "uintmax_t",
      "int8_t",       "uint8_t",       "int16_t",       "uint16_t",
      "int32_t",      "uint32_t",      "int64_t",       "uint64_t",
      "int_least8_t", "uint_least8_t", "int_least16_t", "uint_least16_t",
      "int_least32_t", "uint_least32_t", "int_least64_t", "uint_least64_t",
      "int_fast8_t",  "uint_fast8_t",  "int_fast16_t",  "uint_fast16_t",
      "int_fast32_t", "uint_fast32_t", "int_fast64_t",  "uint_fast64_t",
      "stdin",        "stdout",        "stderr",        "localtime_r",
      "gmtime_r",     "remove",        "rename",        "tmpfile",
      "tmpnam",       "fclose",        "fflush",        "fopen",
      "freopen",      "setbuf",        "setvbuf",       "fprintf",
      "fscanf",       "printf",        "scanf",         "snprintf",
      "sprintf",      "sscanf",        "vfprintf",      "vfscanf",
      "vprintf",      "vscanf",        "vsnprintf",     "vsprintf",
      "vsscanf",      "fgetc",         "fgets",         "fputc",
      "fputs",        "getc",          "getchar",       "gets",
      "putc",         "putchar",       "puts",          "ungetc",
      "fread",        "fwrite",        "fgetpos",       "fseek",
      "fsetpos",      "ftell",         "rewind",        "clearerr",
      "feof",         "ferror",        "perror",        "abort",
      "atexit",       "exit",          "getenv",        "system",
      "bsearch",      "qsort",         "abs",           "labs",
      "llabs",        "div",           "ldiv",          "lldiv",
      "malloc",       "calloc",        "realloc",       "free",
      "atof",         "atoi",          "atol",          "atoll",
      "strtod",       "strtof",        "strtold",       "strtol",
      "strtoll",      "strtoul",       "strtoull",      "rand",
      "srand",        "mblen",         "mbtowc",        "wctomb",
      "mbstowcs",     "wcstombs",      "memcpy",        "memmove",
      "strcpy",       "strncpy",       "strcat",        "strncat",
      "memcmp",       "strcmp",        "strcoll",       "strncmp",
      "strxfrm",      "memchr",        "strchr",        "strcspn",
      "strpbrk",      "strrchr",       "strspn",        "strstr",
      "strtok",       "memset",        "strerror",      "strlen",
      "acos",         "asin",          "atan",          "atan2",
      "cos",          "sin",           "tan",           "cosh",
      "sinh",         "tanh",          "exp",           "frexp",
      "ldexp",        "log",           "log10",         "modf",
      "pow",          "sqrt",          "ceil",          "fabs",
      "floor",        "fmod",          "isalnum",       "isalpha",
      "iscntrl",      "isdigit",       "isgraph",       "islower",
      "isprint",      "ispunct",       "isspace",       "isupper",
      "isxdigit",     "tolower",       "toupper",       "clock",
      "time",         "difftime",      "mktime",        "asctime",
      "ctime",        "gmtime",        "localtime",     "strftime",
      "setjmp",       "longjmp",       "signal",        "raise",
      "setlocale",    "localeconv",
      NULL};
  size_t i;
  if (t->kind != T_ID)
    return 0;
  for (i = 0; v[i]; i++)
    if (tis(t, v[i]))
      return 1;
  return 0;
}
static int rn_isop(const Tok *t, const char *op) {
  size_t n = strlen(op);
  return t->kind == T_P && t->len == n && !memcmp(t->s, op, n);
}
static int rn_tagkw(const Tok *t) {
  return tis(t, "struct") || tis(t, "union") || tis(t, "enum");
}
static int rn_attr(const Tok *t) {
  return tis(t, "__attribute__") || tis(t, "__declspec") || tis(t, "__asm__") ||
         tis(t, "__asm") || tis(t, "asm");
}
/* the directive words that aren't names: automod's own keywords and the type kind */
static int rn_skipword(const Tok *t) {
  return tis(t, "module") || tis(t, "template") || tis(t, "import") || tis(t, "export") || tis(t, "fileid") ||
         tis(t, "signature") || tis(t, "type");
}

static int rn_cmp(const char *a, size_t al, const char *b, size_t bl) {
  size_t m = al < bl ? al : bl;
  int r = memcmp(a, b, m);
  if (r)
    return r;
  return al < bl ? -1 : al > bl;
}
static int rn_elem_cmp(const void *x, const void *y) {
  const char *a = *(char *const *)x, *b = *(char *const *)y;
  return rn_cmp(a, strlen(a), b, strlen(b));
}
static int rn_key_cmp(const void *k, const void *y) {
  const Tok *t = (const Tok *)k;
  const char *b = *(char *const *)y;
  return rn_cmp(t->s, t->len, b, strlen(b));
}
static void rn_add(RnSet *s, const Tok *t) {
  PUSH(s->v, s->n, s->c, xstrndup(t->s, t->len));
  s->sorted = 0;
}
static void rn_sort(RnSet *s) {
  size_t i, w = 0;
  if (s->sorted)
    return;
  if (s->n)
    qsort(s->v, s->n, sizeof *s->v, rn_elem_cmp);
  for (i = 0; i < s->n; i++) {
    if (w && !rn_elem_cmp(&s->v[w - 1], &s->v[i])) {
      free(s->v[i]);
      continue;
    }
    s->v[w++] = s->v[i];
  }
  s->n = w;
  s->sorted = 1;
}
static int rn_find(const RnSet *s, const Tok *t) {
  return s->n && bsearch(t, s->v, s->n, sizeof *s->v, rn_key_cmp) != NULL;
}
/* the first element of s that isn't less than the prefix pfx, or the end of s; elements
 * with the prefix pfx follow it */
static size_t rn_lower(const RnSet *s, const char *pfx, size_t pl) {
  size_t lo = 0, hi = s->n;
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2;
    const char *e = s->v[mid];
    if (rn_cmp(e, strlen(e), pfx, pl) < 0)
      lo = mid + 1;
    else
      hi = mid;
  }
  return lo;
}

static int rn_has(const RnSet *s, const char *name) {
  return s->n && bsearch(&name, s->v, s->n, sizeof *s->v, rn_elem_cmp) != NULL;
}

static int rn_has_unsorted(const RnSet *s, const char *name) {
  size_t i;
  for (i = 0; i < s->n; i++)
    if (!strcmp(s->v[i], name))
      return 1;
  return 0;
}
static void rn_set_drop(RnSet *s, const char *name) {
  size_t i;
  for (i = 0; i < s->n; i++)
    if (!strcmp(s->v[i], name)) {
      free(s->v[i]);
      memmove(&s->v[i], &s->v[i + 1], (s->n - i - 1) * sizeof *s->v);
      s->n--;
      i--;
    }
}
static void rn_set_str(RnSet *s, const char *str) {
  PUSH(s->v, s->n, s->c, xstrdup(str));
  s->sorted = 0;
}

static void rn_fail(const char *path, int line, const char *msg) {
  fprintf(stderr, "automod: %s:%d: %s\n", path, line, msg);
  automod_bail();
}

/* the index of the token that closes the group opened at p[i], or n */
static size_t rn_close(const Tok **p, size_t n, size_t i) {
  int d = 0;
  size_t k;
  for (k = i; k < n; k++) {
    if (tp(p[k], '(') || tp(p[k], '[') || tp(p[k], '{'))
      d++;
    else if (tp(p[k], ')') || tp(p[k], ']') || tp(p[k], '}')) {
      if (--d == 0)
        return k;
    }
  }
  return n;
}

/* The index of the name the declarator p[a..b) declares, or -1. It's the last identifier
 * outside any group, before a '(', '[' or '=', and a brace group before it (a struct's
 * body) is skipped. A lone name in parentheses is the name, and a function pointer's name is
 * the identifier after its '*'. */
static long rn_declname(const Tok **p, size_t a, size_t b) {
  long name = -1;
  size_t i = a;
  while (i < b) {
    if (rn_attr(p[i]) && i + 1 < b && tp(p[i + 1], '(')) {
      i = rn_close(p, b, i + 1) + 1;
      continue;
    }
    if (tp(p[i], '{')) {
      i = rn_close(p, b, i) + 1;
      name = -1;
      continue;
    }
    if (tp(p[i], '=') || tp(p[i], '['))
      break;
    if (tp(p[i], '(')) {
      size_t e = rn_close(p, b, i);
      /* a macro call's argument, as FT_DEFINE_SERVICE( Properties ), is not a declarator: the
       * expansion declares the names */
      if (e == i + 2 && p[i + 1]->kind == T_ID && !rn_kwd(p[i + 1]) &&
          !(e + 1 < b && tp(p[e + 1], '(')) &&
          !(i > a && p[i - 1]->kind == T_ID && rn_pp && mfind(rn_pp, p[i - 1]->s, p[i - 1]->len))) {
        name = (long)(i + 1);
        i = e + 1;
        continue;
      }
      if (i + 1 < e && tp(p[i + 1], '*'))
        name = -1;
      break;
    }
    if (p[i]->kind == T_ID && !rn_kwd(p[i]) && !(i > a && rn_tagkw(p[i - 1])))
      name = (long)i;
    i++;
  }
  if (name < 0 && i < b && tp(p[i], '(')) {
    size_t e = rn_close(p, b, i), k;
    for (k = i + 1; k < e; k++) {
      if (tp(p[k], '*')) {
        size_t m = k + 1;
        while (m < e && (tp(p[m], '*') || tis(p[m], "const") || tis(p[m], "volatile")))
          m++;
        if (m < e && p[m]->kind == T_ID && !rn_kwd(p[m]))
          return (long)m;
        break;
      }
    }
  }
  return name;
}

/* an object-like macro, such as FreeType's FT_BEGIN_HEADER before a declaration: it isn't
 * a declarator, so the declaration's name is the one the renamer reads */
static int rn_objmacro(const Tok *t) {
  Macro *m = rn_pp ? mfind(rn_pp, t->s, t->len) : NULL;
  return m != NULL && !m->is_func;
}

/* whether p[a..b) has an identifier that would declare something, so a declarator the
 * renamer can't read is an error rather than a silent skip */
static int rn_declid(const Tok **p, size_t a, size_t b) {
  size_t i;
  for (i = a; i < b; i++) {
    if (rn_attr(p[i]) && i + 1 < b && tp(p[i + 1], '(')) {
      i = rn_close(p, b, i + 1);
      continue;
    }
    if (tp(p[i], '(') || tp(p[i], '[') || tp(p[i], '{')) {
      i = rn_close(p, b, i);
      continue;
    }
    if (p[i]->kind == T_ID && !rn_kwd(p[i]) && !(i > a && rn_tagkw(p[i - 1])) &&
        !rn_objmacro(p[i]))
      return 1;
  }
  return 0;
}

static int is_td_stmt(const Tok **p, size_t a, size_t b) {
  size_t i;
  for (i = a; i < b; i++)
    if (tis(p[i], "typedef"))
      return 1;
  return 0;
}

/* One file-scope statement p[a..b): what it declares goes into the sets. A fdef's body
 * (from its first top-level '{') declares nothing at file scope. */
/* the brace that opens a tag's body: struct NAME {, or struct NAME(params) { for a template's own
 * type. Returns 1 when the token at k, after an optional parameter list, is '{'. */
static int rn_tag_open(const Tok **p, size_t k, size_t end) {
  int d = 0;
  if (k < end && tp(p[k], '(')) {
    for (; k < end; k++) {
      if (tp(p[k], '('))
        d++;
      else if (tp(p[k], ')') && --d == 0)
        break;
    }
    k++;
  }
  return k < end && tp(p[k], '{');
}

static void rn_stmt(RnFile *f, const Tok **p, size_t a, size_t b, int fdef) {
  size_t i, hend = b, end, k;
  int is_static = 0, is_extern = 0, d = 0;
  if (a >= b)
    return;
  /* Declaration macros head a statement, CJSON_PUBLIC(type) name(...): the macro is left
   * as written, and what follows is the declaration to read. A call that ends the
   * declarator, as a function's parameter list does, is not such a macro. */
  while (p[a]->kind == T_ID && !rn_kwd(p[a]) && a + 1 < b && tp(p[a + 1], '(')) {
    size_t close = rn_close(p, b, a + 1);
    if (close >= b || close + 1 >= b || tp(p[close + 1], ';') || tp(p[close + 1], ',') ||
        tp(p[close + 1], '=') || tp(p[close + 1], '{'))
      break;
    a = close + 1;
  }
  if (tis(p[a], "_Static_assert") || rn_attr(p[a]))
    return;
  for (i = a; i < b; i++) {
    if (tp(p[i], '(') || tp(p[i], '[') || tp(p[i], '{')) {
      if (tp(p[i], '{') && d == 0 && hend == b)
        hend = i;
      d++;
      continue;
    }
    if (tp(p[i], ')') || tp(p[i], ']') || tp(p[i], '}')) {
      d--;
      continue;
    }
    if (d == 0 && tis(p[i], "static"))
      is_static = 1;
    if (d == 0 && tis(p[i], "extern"))
      is_extern = 1;
  }
  end = fdef ? hend : b;
  for (i = a; i + 1 < end; i++) {
    if (rn_tagkw(p[i]) && p[i + 1]->kind == T_ID && !rn_kwd(p[i + 1])) {
      if (rn_tag_open(p, i + 2, b)) {
        if (!rn_std_name(p[i + 1])) {
          rn_add(&rn_tag, p[i + 1]);
          /* the hub gives every struct, union, and enum a typedef of its name, so the name
           * is also an ordinary name of the package */
          rn_add(&rn_ord, p[i + 1]);
        }
      }
      else if (i == a && end == a + 2 && !rn_std_name(p[i + 1]))
        /* A forward declaration may be the package's own opaque type, 'struct X;' with
         * 'typedef struct X X;', or a system type it only names, 'struct timespec;'. It's
         * the package's if the same statement's name is also one of its typedefs: see
         * rn_own_forward_tags. A tag it merely names belongs to the header that defines it. */
        rn_add(&rn_fwd, p[i + 1]);
    }
  }
  for (i = a; i < end; i++) {
    if (!tis(p[i], "enum"))
      continue;
    k = i + 1;
    if (k < end && p[k]->kind == T_ID)
      k++;
    if (k < end && tp(p[k], '{')) {
      size_t e = rn_close(p, end, k), j;
      int entry = 1, dd = 0;
      for (j = k + 1; j < e; j++) {
        if (entry && p[j]->kind == T_ID && !rn_kwd(p[j]) && !rn_std_name(p[j]) && dd == 0)
          rn_add(&rn_ord, p[j]);
        entry = 0;
        if (tp(p[j], '(') || tp(p[j], '[') || tp(p[j], '{'))
          dd++;
        else if (tp(p[j], ')') || tp(p[j], ']') || tp(p[j], '}'))
          dd--;
        else if (dd == 0 && tp(p[j], ','))
          entry = 1;
      }
      i = e;
    }
  }
  {
    size_t ps = a;
    int dd = 0;
    for (i = a; i <= end; i++) {
      if (i < end) {
        if (tp(p[i], '(') || tp(p[i], '[') || tp(p[i], '{')) {
          dd++;
          continue;
        }
        if (tp(p[i], ')') || tp(p[i], ']') || tp(p[i], '}')) {
          dd--;
          continue;
        }
        if (!(dd == 0 && tp(p[i], ',')))
          continue;
      }
      if (!is_static && i > ps) {
        long nm = rn_declname(p, ps, i);
        /* a prototype or extern declaration names a symbol the package may only use, so
         * it's not a name of the package unless the package also defines it */
        int decl = !fdef && !f->sigfile && !is_td_stmt(p, a, b) &&
                   (is_extern || (nm >= 0 && (size_t)nm + 1 < i && tp(p[nm + 1], '(')));
        if (nm >= 0) {
          /* main is a program's entry point, not a name a package exports */
          if (!decl && !tis(p[nm], "main") && !rn_std_name(p[nm])) {
            rn_add(&rn_ord, p[nm]);
            if (fdef || !is_td_stmt(p, a, b))
              rn_add(&rn_defs, p[nm]);
          }
        } else if (rn_declid(p, ps, i))
          rn_fail(f->path, p[ps]->line,
                  "the renamer can't tell which name this declares");
      }
      ps = i + 1;
    }
  }
}

/* Whether the directive at t[i] is a header's include guard: #ifndef NAME followed by
 * #define NAME. A guard wraps the whole file, but it isn't a branch of the build: what it
 * wraps is always there, so its macros are ordinary ones. */
static int rn_guard_at(RnFile *f, size_t i, const Tok *sb, size_t n) {
  size_t j, m;
  Tok *nb;
  int hit = 0;
  if (!(tis(&sb[0], "ifndef") && n == 2 && sb[1].kind == T_ID))
    return 0;
  for (j = i + 1; j < f->nt; j++) {
    if (f->t[j].kind != T_PP)
      continue;
    nb = lex(f->t[j].s + 1, f->t[j].len - 1, &m);
    hit = m == 2 && tis(&nb[0], "define") && nb[1].kind == T_ID &&
          nb[1].len == sb[1].len && !memcmp(nb[1].s, sb[1].s, nb[1].len);
    free(nb);
    break;
  }
  return hit;
}

/* The conditional depth at each of f's tokens. A #define inside an #if is conditional: which
 * branch is active depends on the build, so a name defined there isn't the package's to
 * rename. This is what keeps a platform macro such as CLOCK_MONOTONIC, defined in an
 * ESP8266-only branch, from being renamed at its system-header uses. An include guard isn't
 * a branch: every file has one, and its macros are the package's ordinary ones. */
static int *rn_cond_depth(RnFile *f) {
  int *d = xrealloc(NULL, (f->nt ? f->nt : 1) * sizeof *d);
  int *guard = NULL;
  size_t ng = 0, cg = 0, i;
  int depth = 0;
  for (i = 0; i < f->nt; i++) {
    size_t n;
    Tok *sb;
    d[i] = depth;
    if (f->t[i].kind != T_PP)
      continue;
    sb = lex(f->t[i].s + 1, f->t[i].len - 1, &n);
    if (n && (tis(&sb[0], "if") || tis(&sb[0], "ifdef") || tis(&sb[0], "ifndef"))) {
      int g = rn_guard_at(f, i, sb, n);
      PUSH(guard, ng, cg, g);
      if (!g)
        depth++;
    } else if (n && tis(&sb[0], "endif") && ng > 0) {
      if (!guard[--ng])
        depth--;
    }
    free(sb);
  }
  free(guard);
  return d;
}

/* The branch a directive opens if it tests only __cplusplus: 1 when only a C++ build sees
 * it, 0 when only a C build does, and -1 when the test is about something else, or mixes
 * __cplusplus with other conditions. A test that merely mentions __cplusplus, such as
 * '#if defined(__STDC_VERSION__) || defined(__cplusplus)', is part of both builds. */
static int rn_cpp_branch(const Tok *sb, size_t n) {
  size_t i = 1;
  int neg = 0;
  if (n < 2 || !(tis(&sb[0], "if") || tis(&sb[0], "ifdef") || tis(&sb[0], "ifndef")))
    return -1;
  if (tis(&sb[0], "ifdef") || tis(&sb[0], "ifndef"))
    return n == 2 && sb[1].kind == T_ID && tis(&sb[1], "__cplusplus")
               ? (tis(&sb[0], "ifdef") ? 1 : 0)
               : -1;
  if (i < n && (rn_isop(&sb[i], "!") || tis(&sb[i], "not"))) {
    neg = 1;
    i++;
  }
  if (i + 1 < n && tis(&sb[i], "defined") && rn_isop(&sb[i + 1], "(")) {
    i += 2;
    if (i < n && sb[i].kind == T_ID && tis(&sb[i], "__cplusplus"))
      i++;
    if (i < n && rn_isop(&sb[i], ")"))
      i++;
  } else if (i < n && tis(&sb[i], "defined")) {
    i++;
    if (i < n && sb[i].kind == T_ID && tis(&sb[i], "__cplusplus"))
      i++;
  } else if (i < n && sb[i].kind == T_ID && tis(&sb[i], "__cplusplus")) {
    i++;
  }
  if (i != n)
    return -1;
  return neg ? 0 : 1;
}

/* Whether the directive tests one macro's definedness, and whether it wants that macro
 * defined. A library sometimes turns a C++ option on inside '#ifdef __cplusplus' and then
 * tests it later, outside, as lodepng does with LODEPNG_COMPILE_CPP. */
static int rn_cpp_macro_test(const Tok *sb, size_t n, const Tok **name, int *want) {
  size_t i;
  int neg = 0;
  if (n < 2)
    return 0;
  if (tis(&sb[0], "ifdef") || tis(&sb[0], "ifndef")) {
    if (n != 2 || sb[1].kind != T_ID)
      return 0;
    *name = &sb[1];
    *want = tis(&sb[0], "ifdef");
    return 1;
  }
  if (!tis(&sb[0], "if"))
    return 0;
  i = 1;
  if (i < n && (rn_isop(&sb[i], "!") || tis(&sb[i], "not"))) {
    neg = 1;
    i++;
  }
  if (i >= n || !tis(&sb[i], "defined"))
    return 0;
  i++;
  if (i < n && rn_isop(&sb[i], "(")) {
    i++;
    if (i >= n || sb[i].kind != T_ID)
      return 0;
    *name = &sb[i];
    i++;
    if (i >= n || !rn_isop(&sb[i], ")"))
      return 0;
    i++;
  } else {
    if (i >= n || sb[i].kind != T_ID)
      return 0;
    *name = &sb[i];
    i++;
  }
  if (i != n)
    return 0;
  *want = !neg;
  return 1;
}

/* Mark the tokens in a branch that only C++ builds see. The renamer is a C renamer, and
 * class and namespace syntax isn't C, so those regions are left exactly as written. A
 * macro defined only in such a branch isn't defined in a C build, so a test of it later is
 * a test in the same direction: rn_cpp_classify works that out before this pass runs. */
typedef struct {
  int hits;   /* the condition tests C++-only code */
  int outer;  /* the state outside this conditional */
  int branch; /* the state of the current branch */
} RnCpp;

static int rn_set_tok_has(const RnSet *s, const Tok *t) {
  size_t i;
  for (i = 0; i < s->n; i++)
    if (strlen(s->v[i]) == t->len && !memcmp(s->v[i], t->s, t->len))
      return 1;
  return 0;
}

static void rn_cpp_pass(RnFile *f) {
  RnCpp *st = NULL;
  size_t ns = 0, cs = 0, k = 0, i;
  int cpp = 0;
  for (i = 0; i < f->nt; i++) {
    Tok *x = &f->t[i];
    if (x->kind != T_PP) {
      f->cpp[i] = cpp;
      f->pcpp[k++] = cpp;
      continue;
    }
    {
      size_t n;
      Tok *sb = lex(x->s + 1, x->len - 1, &n);
      if (n >= 2 && tis(&sb[0], "define") && sb[1].kind == T_ID && !rn_skipword(&sb[1])) {
        /* remember where each macro is defined: only one defined nowhere but a C++ branch
         * is C++-only */
        if (cpp)
          rn_add(&rn_cppmac, &sb[1]);
        else
          rn_add(&rn_othermac, &sb[1]);
      }
      if (n && (tis(&sb[0], "if") || tis(&sb[0], "ifdef") || tis(&sb[0], "ifndef"))) {
        RnCpp c;
        int br = rn_cpp_branch(sb, n);
        if (br < 0) {
          const Tok *name;
          int want;
          if (rn_cpp_macro_test(sb, n, &name, &want) && rn_set_tok_has(&rn_cppmac, name) &&
              !rn_set_tok_has(&rn_othermac, name))
            br = want;
        }
        c.hits = br >= 0;
        c.outer = cpp;
        c.branch = br >= 0 ? br : cpp;
        PUSH(st, ns, cs, c);
        cpp = c.branch;
      } else if (n && tis(&sb[0], "else") && ns && st[ns - 1].hits) {
        st[ns - 1].branch = !st[ns - 1].branch;
        cpp = st[ns - 1].branch;
      } else if (n && tis(&sb[0], "elif") && ns && st[ns - 1].hits) {
        /* another branch of a C++ test: leave it as C++ rather than guess */
        st[ns - 1].branch = 1;
        cpp = 1;
      } else if (n && tis(&sb[0], "endif") && ns) {
        cpp = st[--ns].outer;
      }
      free(sb);
    }
    f->cpp[i] = 0;
  }
  free(st);
}

/* Classify every file's branches. The sets only grow, so a few passes settle: a macro
 * defined in a C++ branch can make a later test of it C++-only, which can define more. */
static void rn_cpp_classify(RnFile *fs, size_t nf) {
  size_t k, before;
  for (k = 0; k < nf; k++) {
    fs[k].cpp = xrealloc(NULL, (fs[k].nt ? fs[k].nt : 1) * sizeof *fs[k].cpp);
    fs[k].pcpp = xrealloc(NULL, (fs[k].np ? fs[k].np : 1) * sizeof *fs[k].pcpp);
  }
  do {
    rn_sort(&rn_cppmac);
    rn_sort(&rn_othermac);
    before = rn_cppmac.n + rn_othermac.n;
    for (k = 0; k < nf; k++)
      if (!fs[k].shim)
        rn_cpp_pass(&fs[k]);
    rn_sort(&rn_cppmac);
    rn_sort(&rn_othermac);
  } while (rn_cppmac.n + rn_othermac.n != before);
}

/* a directive's names: #define NAME declares a macro, and module and signature names are
 * declared on the same line as their keyword. A template's module line declares its
 * template and parameters. cond is the directive's conditional depth. */
static void rn_pp_names(RnFile *f, const Tok *x, int cond) {
  size_t n, i;
  Tok *sb = lex(x->s + 1, x->len - 1, &n);
  if (n >= 2 && tis(&sb[0], "define")) {
    size_t nm = 1;
    if (tis(&sb[1], "signature"))
      f->sigfile = 1;
    if (tis(&sb[1], "module") || tis(&sb[1], "template") || tis(&sb[1], "signature"))
      nm = 2;
    /* An ordinary macro defined under #if isn't renamed: its definition is platform-specific.
     * rn_typedef_guards later renames the X11-style guard that suppresses one of the
     * package's own types, since that name must follow the type. */
    if (cond && nm == 1 && n > 1 && sb[1].kind == T_ID && !rn_skipword(&sb[1]))
      PUSH(rn_cdef.v, rn_cdef.n, rn_cdef.c, xstrndup(sb[1].s, sb[1].len));
    if (nm == 1 && n > 1 && sb[1].kind == T_ID)
      rn_add(&rn_pkg_macros, &sb[1]);
    if (nm == 2 && (tis(&sb[1], "module") || tis(&sb[1], "template")) && n > 2 && sb[2].kind == T_ID)
      rn_add(&rn_modnames, &sb[2]);
    if (n > nm && sb[nm].kind == T_ID && !rn_skipword(&sb[nm]) &&
        (nm == 2 || (!cond && !rn_std_name(&sb[nm])))) {
      /* a module's name is also a C name, and a program's main is its entry point, so a
       * module named main can't be renamed without renaming main: name the module otherwise */
      if (nm == 2 && tis(&sb[nm], "main"))
        rn_fail(f->path, x->line, "a module named main: main is the program's entry point, "
                                  "so the renamer can't rename the module");
      rn_add(&rn_ord, &sb[nm]);
    }
    if (nm == 2 && n > 4 && sb[2].kind == T_ID && tp(&sb[3], ',') && tp(&sb[4], '(')) {
      rn_add(&rn_tmpl, &sb[2]);
      for (i = 5; i + 1 < n; i++)
        if (sb[i].kind == T_ID && tp(&sb[i + 1], ':'))
          rn_add(&rn_par, &sb[i]);
    }
  }
  free(sb);
}

static void rn_collect_tokens(RnFile *f);

/* The scans read a conditional's branches one after another, so a '{' or '(' in each
 * branch of an '#if'/'#else' is counted twice, and the depth is wrong for the rest of the
 * file. These events let a scan start each later branch from the depth its conditional
 * started at, and after the '#endif' keep the depth the first branch left. Code that is
 * compiled in one build only, such as an '#if' that opens a block a later '#if' closes,
 * balances that way. */
enum { RN_CIF, RN_CELSE, RN_CENDIF };
typedef struct {
  size_t k;  /* the event comes before p[k] */
  int kind;  /* RN_CIF, RN_CELSE, or RN_CENDIF */
} RnCev;
typedef struct {
  int pd;       /* paren depth when the conditional began */
  size_t depth; /* brace depth (or, in rn_occurrences, struct body count) when it began */
  int hadelse;  /* a later branch has started */
  int ipd;      /* the first branch's paren depth at its end */
  size_t idepth; /* the first branch's depth at its end */
} RnCbr;

static RnCev *rn_cond_events(RnFile *f, size_t *nout) {
  RnCev *ev = NULL;
  size_t ne = 0, ce = 0, ki = 0, i;
  for (i = 0; i < f->nt; i++) {
    Tok *x = &f->t[i];
    size_t n = 0;
    Tok *sb;
    int kind = -1;
    if (x->kind != T_PP) {
      ki++;
      continue;
    }
    sb = lex(x->s + 1, x->len - 1, &n);
    if (n && (tis(&sb[0], "if") || tis(&sb[0], "ifdef") || tis(&sb[0], "ifndef")))
      kind = RN_CIF;
    else if (n && (tis(&sb[0], "else") || tis(&sb[0], "elif")))
      kind = RN_CELSE;
    else if (n && tis(&sb[0], "endif"))
      kind = RN_CENDIF;
    free(sb);
    if (kind >= 0) {
      RnCev e;
      e.k = ki;
      e.kind = kind;
      PUSH(ev, ne, ce, e);
    }
  }
  *nout = ne;
  return ev;
}

static int rn_known_macro(const Tok *t) {
  return rn_pp && t->kind == T_ID && mfind(rn_pp, t->s, t->len) != NULL;
}

/* the file whose macro calls are being expanded: a package macro that isn't in its scope is not
 * expanded there, since the preprocessor sees no definition of it in that file */
static RnFile *rn_scope_f;

static int rn_pkg_has(const Tok *t);

/* a package macro that isn't in effect in f: a call to it is a call to the name, as the
 * preprocessor reads it */
static int rn_out_of_scope(const RnFile *f, const Tok *t) {
  return rn_pkg_has(t) && !rn_find(&f->inE, t);
}

/* A file-scope macro call p[a..close]: its expansion, renamed, replaces it in the copy,
 * and the names it declares are collected. */
/* A macro whose definition depends on the branch, or that is defined more than once, is
 * left for the C preprocessor to expand: expanding it here would pick one platform's body
 * for every platform. A macro that builds tokens with ## or # can create names the renamer
 * can't track, so it is also left alone. This is only used for file-scope calls. */
/* A macro defined more than once, or under a branch and also redefined, is left for the C
 * preprocessor: expanding it here would pick one platform's body. A conditionally defined
 * macro is expanded only as the call's own name, since its body may build names with ##
 * (miniaudio's MA_ATOMIC_SAFE_TYPE_IMPL). Macros in the call's arguments and in another
 * expansion stay as written, since the definition that applies depends on the platform. */
static int rn_stop_macro(const Tok *t) {
  if (rn_find(&rn_ambig, t) || rn_find(&rn_cambig, t))
    return 1;
  if (rn_scope_f && rn_out_of_scope(rn_scope_f, t))
    return 1;
  return rn_find(&rn_conddef, t) && t->s != rn_call_name;
}

static void rn_expand(RnFile *f, const Tok **p, size_t a, size_t close, int fdef) {
  size_t n = close - a + 1, i, nl = 0, off, end;
  Tok *cs;
  TV out = {0};
  Buf txt = {0};
  RnFile *ef = calloc(1, sizeof *ef);
  RnExp e;
  if (!ef)
    die("out of memory", NULL);
  if (rn_find(&rn_ambig, p[a]))
    rn_fail(f->path, p[a]->line,
            "a macro defined more than once (or undefined): the renamer can't tell which "
            "definition this call uses");
  cs = xrealloc(NULL, n * sizeof *cs);
  for (i = 0; i < n; i++)
    cs[i] = *p[a + i];
  rn_expanding_pkg = 1;
  rn_scope_f = f;
  rn_call_name = p[a]->s;
  expand_all(rn_pp, cs, n, &out);
  rn_call_name = NULL;
  rn_scope_f = NULL;
  rn_expanding_pkg = 0;
  emit_toks(&txt, out.v, 0, out.n, 0);
  free(cs);
  free(out.v);
  off = (size_t)(p[a]->s - f->src);
  end = (size_t)(p[close]->s - f->src) + p[close]->len;
  for (i = off; i < end; i++)
    if (f->src[i] == '\n')
      nl++;
  ef->path = f->path;
  ef->src = txt.p ? txt.p : xstrdup("");
  ef->len = txt.n;
  ef->t = lex(ef->src, ef->len, &ef->nt);
  ef->p = xrealloc(NULL, (ef->nt ? ef->nt : 1) * sizeof *ef->p);
  for (i = 0; i < ef->nt; i++) {
    if (ef->t[i].kind != T_PP)
      ef->p[ef->np++] = &ef->t[i];
  }
  ef->tailfdef = fdef;
  rn_collect_tokens(ef);
  e.off = off;
  e.end = end;
  e.nl = (int)nl;
  e.line = p[a]->line;
  e.endline = p[close]->line;
  e.path = f->path;
  e.macro = xstrndup(p[a]->s, p[a]->len);
  e.ef = ef;
  e.text = NULL;
  PUSH(f->exps, f->nexps, f->cexps, e);
}

/* A struct, union, or enum that a macro's body defines, as PCRE2's PCRE2_STRUCTURE_LIST does,
 * is a struct of the package: its tag is renamed wherever it's used. */
static void rn_pp_tags(const Tok *x) {
  size_t n = 0, j;
  Tok *sb = lex(x->s + 1, x->len - 1, &n);
  if (n >= 2 && tis(&sb[0], "define")) {
    for (j = 2; j + 2 < n; j++)
      if ((tis(&sb[j], "struct") || tis(&sb[j], "union") || tis(&sb[j], "enum")) &&
          sb[j + 1].kind == T_ID && !rn_kwd(&sb[j + 1]) && tp(&sb[j + 2], '{') &&
          !rn_std_name(&sb[j + 1])) {
        rn_add(&rn_tag, &sb[j + 1]);
        rn_add(&rn_ord, &sb[j + 1]);
      }
  }
  free(sb);
}

static void rn_collect(RnFile *f) {
  size_t i;
  int *cond = rn_cond_depth(f);
  for (i = 0; i < f->nt; i++) {
    if (f->t[i].kind == T_PP) {
      rn_pp_names(f, &f->t[i], cond[i]);
      rn_pp_tags(&f->t[i]);
    }
  }
  free(cond);
  rn_collect_tokens(f);
}

static void rn_collect_tokens(RnFile *f) {
  size_t st = 0, k, nev = 0, ei = 0, nb = 0, cb = 0;
  int pd = 0, bd = 0, fdef = 0, xc = 0; /* xc: extern "C" brace depth */
  const Tok **p = f->p;
  RnCev *ev = rn_cond_events(f, &nev);
  RnCbr *bs = NULL;
  for (k = 0; k < f->np; k++) {
    while (ei < nev && ev[ei].k <= k) {
      RnCev *e = &ev[ei++];
      if (e->kind == RN_CIF) {
        RnCbr c;
        c.pd = pd;
        c.depth = (size_t)bd;
        c.hadelse = 0;
        PUSH(bs, nb, cb, c);
      } else if (e->kind == RN_CELSE && nb) {
        RnCbr *c = &bs[nb - 1];
        if (!c->hadelse) {
          c->hadelse = 1;
          c->ipd = pd;
          c->idepth = (size_t)bd;
        }
        pd = c->pd;
        bd = (int)c->depth;
      } else if (e->kind == RN_CENDIF && nb) {
        RnCbr *c = &bs[nb - 1];
        if (c->hadelse) {
          pd = c->ipd;
          bd = (int)c->idepth;
        }
        nb--;
      }
    }
    if (f->pcpp && f->pcpp[k]) {
      /* C++-only code is left as written, braces included, so it can't unbalance the C
       * declarations that the other branch of the same conditional holds */
      if (bd == 0 && pd == 0)
        st = k + 1;
      continue;
    }
    if (k == st && pd == 0 && bd == 0 && p[k]->kind == T_ID && !rn_kwd(p[k]) &&
        k + 1 < f->np && tp(p[k + 1], '(')) {
      size_t close = rn_close(p, f->np, k + 1);
      if (close >= f->np)
        rn_fail(f->path, p[k]->line, "a macro call that isn't closed");
      if (!rn_known_macro(p[k]) || rn_out_of_scope(f, p[k]) || rn_find(&rn_cambig, p[k]) ||
          !f->top) {
        /* a macro from a system header, or one defined once per platform branch: the
         * renamer can't tell what the call expands to, so it's left as written and the
         * rest of the declaration is read. A macro defined twice unconditionally is a
         * contradiction, and rn_expand refuses it. The text an expansion produced is
         * already expanded, so a call left in it is read the same way. */
        k = close;
        continue;
      }
      if (close + 1 < f->np && tp(p[close + 1], '{')) {
        /* a macro that expands to a function header, such as libpng's PNG_FUNCTION, followed
         * by its body: the header is the definition. Anything else is refused. */
        RnFile *ef;
        int head;
        rn_expand(f, p, k, close, 1);
        ef = f->exps[f->nexps - 1].ef;
        head = ef->nt && !(tis(&ef->t[0], "if") || tis(&ef->t[0], "for") ||
                           tis(&ef->t[0], "while") || tis(&ef->t[0], "switch") ||
                           tis(&ef->t[0], "return") || tis(&ef->t[0], "do") ||
                           tis(&ef->t[0], "else"));
        {
          size_t q;
          int paren = 0, tagh;
          for (q = 0; q < ef->nt; q++)
            if (tp(&ef->t[q], '('))
              paren = 1;
          /* a macro that ends in a struct, union or enum header, such as FreeType's
           * FT_DEFINE_SERVICE, takes the braces that follow as its body */
          tagh = ef->nt >= 2 && ef->t[ef->nt - 1].kind == T_ID &&
                 (tis(&ef->t[ef->nt - 2], "struct") || tis(&ef->t[ef->nt - 2], "union") ||
                  tis(&ef->t[ef->nt - 2], "enum"));
          head = head && (paren || tagh);
        }
        if (!head)
          rn_fail(f->path, p[k]->line,
                  "a macro call followed by a block that isn't a function or struct body: write it out");
      } else {
        rn_expand(f, p, k, close, 0);
      }
      st = close + 1;
      k = close;
      continue;
    }
    if (tp(p[k], '(') || tp(p[k], '['))
      pd++;
    else if (tp(p[k], ')') || tp(p[k], ']'))
      pd--;
    else if (tp(p[k], '{')) {
      /* extern "C" { ... } wraps declarations without adding a C scope */
      if (bd == 0 && pd == 0 && xc == 0 && k >= 2 && p[k - 1]->kind == T_STR &&
          p[k - 2]->kind == T_ID && tis(p[k - 2], "extern")) {
        xc++;
        st = k + 1;
        continue;
      }
      if (bd == 0 && pd == 0 && k > st && tp(p[k - 1], ')'))
        fdef = 1;
      bd++;
    } else if (tp(p[k], '}')) {
      if (bd == 0 && pd == 0 && xc > 0) {
        xc--;
        st = k + 1;
        continue;
      }
      bd--;
      if (bd == 0 && fdef) {
        rn_stmt(f, p, st, k + 1, 1);
        st = k + 1;
        fdef = 0;
      }
    } else if (tp(p[k], ';') && bd == 0 && pd == 0) {
      rn_stmt(f, p, st, k, 0);
      st = k + 1;
    }
  }
  if (st < f->np)
    rn_stmt(f, p, st, f->np, f->tailfdef);
  free(bs);
  free(ev);
}

static char *rn_renamed(const Tok *x) {
  Buf b = {0};
  bputs(&b, rn_prefix);
  bputc(&b, '_');
  bput(&b, x->s, x->len);
  return b.p;
}

/* The package's macros, for expanding file-scope calls. Two unconditional definitions, or a
 * definition and an #undef, are a contradiction: rn_expand refuses their calls. A macro
 * defined once per branch is platform-specific: its calls are left as written. */
static const char *rn_base(const char *path);

static void rn_macros(RnFile *fs, size_t nf) {
  size_t k, i;
  rn_pp = calloc(1, sizeof *rn_pp);
  if (!rn_pp)
    die("out of memory", NULL);
  for (k = 0; k < nf; k++) {
    int *cond = rn_cond_depth(&fs[k]);
    for (i = 0; i < fs[k].nt; i++) {
      size_t n;
      Tok *sb;
      const Tok *x = &fs[k].t[i];
      if (x->kind != T_PP)
        continue;
      sb = lex(x->s + 1, x->len - 1, &n);
      /* A definition under #if is expanded too: a macro such as miniaudio's declaration
       * macro is defined once, in the implementation section, and its calls build names by
       * pasting. A name defined twice unconditionally is ambiguous, and its calls are
       * refused. A platform macro defined once per branch, such as the Vulkan handle
       * macros, is left as written: which definition a call uses depends on the build. */
      if (n >= 2 && tis(&sb[0], "define") && sb[1].kind == T_ID && !rn_skipword(&sb[1]) &&
          !rn_std_name(&sb[1]) && !tis(&sb[1], "signature")) {
        char *nm = xstrndup(sb[1].s, sb[1].len);
        if (mfind(rn_pp, sb[1].s, sb[1].len)) {
          if (!cond[i] && !rn_has_unsorted(&rn_conddef, nm))
            rn_add(&rn_ambig, &sb[1]);
          else
            PUSH(rn_cambig.v, rn_cambig.n, rn_cambig.c, xstrdup(nm));
        } else if (cond[i]) {
          PUSH(rn_conddef.v, rn_conddef.n, rn_conddef.c, xstrdup(nm));
        }
        free(nm);
        define_macro(rn_pp, &sb[1], n - 1);
        rn_add(&fs[k].mdefs, &sb[1]);
      } else if (!cond[i] && n >= 2 && tis(&sb[0], "undef") && sb[1].kind == T_ID) {
        rn_add(&rn_ambig, &sb[1]);
        mundef(rn_pp, sb[1].s, sb[1].len);
      }
      free(sb);
    }
    free(cond);
  }
  rn_sort(&rn_ambig);
  rn_sort(&rn_cambig);
  rn_sort(&rn_conddef);
  rn_sort(&rn_pkg_macros);
  for (k = 0; k < nf; k++)
    rn_sort(&fs[k].mdefs);
  {
    /* the #include graph: adj[j * nf + g] when file j includes file g by its base name */
    char *adj = calloc(nf ? nf * nf : 1, 1);
    size_t j, g, e;
    if (!adj)
      die("out of memory", NULL);
    for (j = 0; j < nf; j++)
      for (g = 0; g < nf; g++)
        if (g != j && rn_has(&fs[j].incs, rn_base(fs[g].path)))
          adj[j * nf + g] = 1;
    for (k = 0; k < nf; k++) {
      char *seen = calloc(nf ? nf : 1, 1);
      size_t *q = xrealloc(NULL, (nf ? nf : 1) * sizeof *q), qh = 0, qt = 0, qi;
      RnSet in = {0};
      if (!seen)
        die("out of memory", NULL);
      seen[k] = 1;
      q[qt++] = k;
      while (qh < qt) {
        size_t cur = q[qh++];
        for (g = 0; g < nf; g++)
          if (adj[cur * nf + g] && !seen[g]) {
            seen[g] = 1;
            q[qt++] = g;
          }
      }
      for (qi = 0; qi < qt; qi++)
        for (e = 0; e < fs[q[qi]].mdefs.n; e++)
          rn_set_str(&in, fs[q[qi]].mdefs.v[e]);
      rn_sort(&in);
      fs[k].inE = in;
      free(seen);
      free(q);
    }
    free(adj);
  }
}

static int rn_in_exp(const RnFile *f, const Tok *x) {
  size_t k, o = (size_t)(x->s - f->src);
  for (k = 0; k < f->nexps; k++)
    if (o >= f->exps[k].off && o < f->exps[k].end)
      return 1;
  return 0;
}

static void rn_span(RnFile *f, RnSpans *sp, const Tok *x, char *to) {
  RnSpan s;
  s.off = (size_t)(x->s - f->src);
  s.len = x->len;
  s.to = to;
  PUSH(sp->v, sp->n, sp->c, s);
}

static int rn_inst_cmp(const void *a, const void *b) {
  const RnInst *x = &rn_inst[*(const size_t *)a], *y = &rn_inst[*(const size_t *)b];
  return strcmp(x->pre, y->pre);
}

/* the instance whose pre is the first n bytes of s, or -1 */
static long rn_inst_find(const char *s, size_t n) {
  size_t lo = 0, hi = rn_ninst;
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2;
    const RnInst *e = &rn_inst[rn_iord[mid]];
    int c = rn_cmp(e->pre, strlen(e->pre), s, n);
    if (c == 0)
      return (long)rn_iord[mid];
    if (c < 0)
      lo = mid + 1;
    else
      hi = mid;
  }
  return -1;
}

static void rn_inst_index(void) {
  size_t i;
  free(rn_iord);
  rn_iord = xrealloc(NULL, (rn_ninst ? rn_ninst : 1) * sizeof *rn_iord);
  for (i = 0; i < rn_ninst; i++)
    rn_iord[i] = i;
  if (rn_ninst)
    qsort(rn_iord, rn_ninst, sizeof *rn_iord, rn_inst_cmp);
}

/* The renamed form of an identifier that's a template instance, or NULL. An instance's
 * name is its template's name and arguments, and its functions are that name and the
 * template's operation: vec_int_push is vec_push of vec(int). The instance is looked up by
 * each prefix that ends at an '_', so the cost doesn't grow with the number of instances. */
static char *rn_inst_to(const Tok *x) {
  size_t k;
  for (k = 1; k <= x->len; k++) {
    long idx;
    const RnInst *e;
    if (k < x->len && x->s[k] != '_')
      continue;
    idx = rn_inst_find(x->s, k);
    if (idx < 0)
      continue;
    e = &rn_inst[idx];
    if (k == x->len)
      return xstrdup(e->npre);
    if (k + 1 < x->len) {
      Buf op = {0}, to = {0};
      int hit;
      bputs(&op, e->tmpl);
      bputc(&op, '_');
      bput(&op, x->s + k + 1, x->len - k - 1);
      hit = rn_has(&rn_ord, op.p);
      free(op.p);
      if (hit) {
        bputs(&to, e->npre);
        bputc(&to, '_');
        bput(&to, x->s + k + 1, x->len - k - 1);
        return to.p;
      }
    }
  }
  return NULL;
}

/* identifiers of a directive that name something: the body of a macro, an import list,
 * a condition. Member names and struct tags are read as in code. */
static int rn_pkg_has(const Tok *t);

/* a macro call in a struct's tag position, such as 'struct ADD_PREFIX(item)' in a template
 * header, is a use of the macro: the name the call builds is the macro's business */
static int rn_tag_macro_call(const Tok *x, const Tok *next) {
  return next && tp(next, '(') && rn_pkg_has(x);
}

static void rn_generic(RnFile *f, const Tok *sb, size_t n, size_t from, RnSpans *sp) {
  size_t k;
  for (k = from; k < n; k++) {
    const Tok *x = &sb[k], *prev = k ? &sb[k - 1] : NULL;
    const Tok *next = k + 1 < n ? &sb[k + 1] : NULL;
    const RnSet *set;
    char *to;
    if (x->kind != T_ID || rn_kwd(x) || rn_skipword(x))
      continue;
    if (prev && (rn_isop(prev, ".") || rn_isop(prev, "->")))
      continue;
    /* a label, and the target of a goto, are never renamed, as in the code */
    if ((prev && tis(prev, "goto")) ||
        (next && tp(next, ':') && prev && (tp(prev, ';') || tp(prev, '{') || tp(prev, '}'))))
      continue;
    /* a struct's name used as a member declared by a macro, such as uv's 'void* heap[3];',
     * is a member, not the struct */
    if (k + 1 < n && rn_find(&rn_tag, x) && prev &&
        (tp(&sb[k + 1], '[') || tp(&sb[k + 1], ';') || tp(&sb[k + 1], ',')) &&
        (tp(prev, '*') || (prev->kind == T_ID && !rn_tagkw(prev))))
      continue;
    set = prev && rn_tagkw(prev) && !rn_tag_macro_call(x, next) ? &rn_tag : &rn_ord;
    to = rn_find(set, x) ? rn_renamed(x) : rn_inst_to(x);
    if (to)
      rn_span(f, sp, x, to);
  }
}

static void rn_pp_spans(RnFile *f, const Tok *x, RnSpans *sp) {
  size_t n, nm = 1;
  Tok *sb = lex(x->s + 1, x->len - 1, &n);
  if (n && tis(&sb[0], "define")) {
    if (n > 1 && (tis(&sb[1], "module") || tis(&sb[1], "template") || tis(&sb[1], "signature")))
      nm = 2;
    if (n > nm && sb[nm].kind == T_ID && !rn_skipword(&sb[nm]) && rn_find(&rn_ord, &sb[nm]))
      rn_span(f, sp, &sb[nm], rn_renamed(&sb[nm]));
    rn_generic(f, sb, n, nm + 1, sp);
  } else if (n && (tis(&sb[0], "undef") || tis(&sb[0], "ifdef") || tis(&sb[0], "ifndef") ||
                   tis(&sb[0], "if") || tis(&sb[0], "elif") || tis(&sb[0], "pragma")))
    rn_generic(f, sb, n, 1, sp);
  free(sb);
}

/* the identifiers in code that refer to the package's names */
static void rn_occurrences(RnFile *f, RnSpans *sp) {
  const Tok **p = f->p;
  size_t np = f->np, i, ns = 0, cs = 0, nev = 0, ei = 0, nb = 0, cb = 0;
  RnBrace *st = NULL;
  int pd = 0;
  RnCev *ev = rn_cond_events(f, &nev);
  RnCbr *bs = NULL;
  for (i = 0; i < np; i++) {
    const Tok *x = p[i];
    while (ei < nev && ev[ei].k <= i) {
      RnCev *e = &ev[ei++];
      if (e->kind == RN_CIF) {
        RnCbr c;
        c.pd = pd;
        c.depth = ns;
        c.hadelse = 0;
        PUSH(bs, nb, cb, c);
      } else if (e->kind == RN_CELSE && nb) {
        RnCbr *c = &bs[nb - 1];
        if (!c->hadelse) {
          c->hadelse = 1;
          c->ipd = pd;
          c->idepth = ns;
        }
        pd = c->pd;
        ns = c->depth;
      } else if (e->kind == RN_CENDIF && nb) {
        RnCbr *c = &bs[nb - 1];
        if (c->hadelse) {
          pd = c->ipd;
          ns = c->idepth;
        }
        nb--;
      }
    }
    const Tok *prev = i ? p[i - 1] : NULL;
    const Tok *next = i + 1 < np ? p[i + 1] : NULL;
    const RnSet *set;
    char *to;
    int tagctx;
    if (rn_in_exp(f, x))
      continue;
    if (rn_attr(x) && next && tp(next, '(')) {
      /* an attribute's name is not a reference, but the identifiers in its arguments are:
       * cleanup(fn) names fn */
      size_t close = rn_close(p, np, i + 1), j;
      int d = 0;
      for (j = i + 1; j < close; j++) {
        char *to;
        if (tp(p[j], '('))
          d++;
        else if (tp(p[j], ')'))
          d--;
        else if (d >= 3 && p[j]->kind == T_ID && !rn_kwd(p[j])) {
          to = rn_find(&rn_ord, p[j]) ? rn_renamed(p[j]) : rn_inst_to(p[j]);
          if (to)
            rn_span(f, sp, p[j], to);
        }
      }
      i = close;
      continue;
    }
    if (tp(x, '(') || tp(x, '[')) {
      pd++;
      continue;
    }
    if (tp(x, ')') || tp(x, ']')) {
      pd--;
      continue;
    }
    if (tp(x, '{')) {
      RnBrace b;
      b.body = prev && (tis(prev, "struct") || tis(prev, "union") ||
                        (i >= 2 && prev->kind == T_ID &&
                         (tis(p[i - 2], "struct") || tis(p[i - 2], "union"))));
      b.pd = pd;
      PUSH(st, ns, cs, b);
      continue;
    }
    if (tp(x, '}')) {
      if (ns)
        ns--;
      continue;
    }
    if (x->kind != T_ID || rn_kwd(x))
      continue;
    tagctx = prev && rn_tagkw(prev) && !rn_tag_macro_call(x, next);
    set = tagctx ? &rn_tag : &rn_ord;
    to = rn_find(set, x) ? rn_renamed(x) : rn_inst_to(x);
    if (!to)
      continue;
    if (prev && (rn_isop(prev, ".") || rn_isop(prev, "->"))) {
      free(to);
      continue;
    }
    if (ns && st[ns - 1].body) {
      int rel = pd - st[ns - 1].pd;
      /* a macro that expands to members, used alone as a statement, such as lobject.h's
       * 'TValuefields;', is a use of the macro, not a member named like it */
      int macro_stmt = rel == 0 && next && tp(next, ';') && prev &&
                       (tp(prev, ';') || tp(prev, '{') || tp(prev, '}')) &&
                       mfind(rn_pp, x->s, x->len) != NULL;
      if (rel == 0 && next && !macro_stmt &&
          (tp(next, ';') || tp(next, ',') || tp(next, '[') || tp(next, ':'))) {
        free(to);
        continue;
      }
      if (prev && tp(prev, '*') && next && (tp(next, ')') || tp(next, '['))) {
        free(to);
        continue;
      }
    }
    if ((prev && tis(prev, "goto")) ||
        (!tagctx && next && tp(next, ':') && prev &&
         (tp(prev, ';') || tp(prev, '{') || tp(prev, '}') || tp(prev, ':') ||
          tis(prev, "else") || tis(prev, "do")))) {
      free(to);
      continue;
    }
    rn_span(f, sp, x, to);
  }
  free(st);
  free(bs);
  free(ev);
}

static int rn_by_off(const void *a, const void *b) {
  const RnSpan *x = a, *y = b;
  return x->off < y->off ? -1 : x->off > y->off;
}

/* the file with its names renamed, in out */
static void rn_write(RnFile *f, RnSpans *sp, Buf *out) {
  size_t pos = 0, k;
  if (sp->n)
    qsort(sp->v, sp->n, sizeof *sp->v, rn_by_off);
  for (k = 0; k < sp->n; k++) {
    RnSpan s = sp->v[k];
    bput(out, f->src + pos, s.off - pos);
    bputs(out, s.to);
    pos = s.off + s.len;
  }
  bput(out, f->src + pos, f->len - pos);
}

static int rn_prefix_ok(const char *s) {
  size_t i;
  if (!s[0] || !(isalpha((unsigned char)s[0]) || s[0] == '_'))
    return 0;
  for (i = 1; s[i]; i++)
    if (!(isalnum((unsigned char)s[i]) || s[i] == '_'))
      return 0;
  return !rn_kwd(&(Tok){.kind = T_ID, .s = s, .len = strlen(s)});
}

/* Adds the instance a call or alias names: tmpl(a, b) is tmpl_a_b, and its renamed form
 * uses the renamed arguments, as the hub names instances from the arguments it's given.
 * The arguments are the tokens p[open+1 .. close-1], one identifier each, or the instance
 * isn't one. */
static void rn_add_inst(const Tok **p, size_t tok, size_t open, size_t close,
                        const char *alias) {
  Buf pre = {0}, npre = {0};
  size_t k, a;
  int nargs = 0;
  if (alias) {
    bputs(&pre, alias);
    bputs(&npre, rn_prefix);
    bputc(&npre, '_');
    bputs(&npre, alias);
  } else {
    bput(&pre, p[tok]->s, p[tok]->len);
    bputs(&npre, rn_prefix);
    bputc(&npre, '_');
    bput(&npre, p[tok]->s, p[tok]->len);
  }
  for (k = open + 1; k < close; k++) {
    if (tp(p[k], ','))
      continue;
    if (p[k]->kind != T_ID)
      goto none;
    if (k + 1 < close && !tp(p[k + 1], ','))
      goto none;
    if (rn_find(&rn_par, p[k]))
      goto none;
    nargs++;
    if (alias)
      continue;
    bputc(&pre, '_');
    bput(&pre, p[k]->s, p[k]->len);
    bputc(&npre, '_');
    if (rn_find(&rn_ord, p[k]) || rn_find(&rn_tag, p[k])) {
      bputs(&npre, rn_prefix);
      bputc(&npre, '_');
    }
    bput(&npre, p[k]->s, p[k]->len);
  }
  if (!nargs && !alias)
    goto none;
  for (a = 0; a < rn_ninst; a++)
    if (!strcmp(rn_inst[a].pre, pre.p))
      goto none;
  if (rn_ninst == rn_cinst) {
    rn_cinst = rn_cinst ? rn_cinst * 2 : 16;
    rn_inst = xrealloc(rn_inst, rn_cinst * sizeof *rn_inst);
  }
  rn_inst[rn_ninst].pre = pre.p;
  rn_inst[rn_ninst].npre = npre.p;
  rn_inst[rn_ninst].tmpl = xstrndup(p[tok]->s, p[tok]->len);
  rn_ninst++;
  return;
none:
  free(pre.p);
  free(npre.p);
}

/* the instances of one file's calls and aliases */
static void rn_instances_in(RnFile *f) {
  size_t i;
  for (i = 0; i + 1 < f->np; i++) {
    if (f->pcpp && f->pcpp[i])
      continue;
    if (f->p[i]->kind == T_ID && rn_find(&rn_tmpl, f->p[i]) && tp(f->p[i + 1], '(')) {
      size_t close = rn_close(f->p, f->np, i + 1);
      if (close < f->np)
        rn_add_inst(f->p, i, i + 1, close, NULL);
    }
  }
  for (i = 0; i < f->nt; i++) {
    size_t n, j;
    Tok *sb;
    const Tok **q;
    if (f->t[i].kind != T_PP || (f->cpp && f->cpp[i]))
      continue;
    sb = lex(f->t[i].s + 1, f->t[i].len - 1, &n);
    q = xrealloc(NULL, (n ? n : 1) * sizeof *q);
    for (j = 0; j < n; j++)
      q[j] = &sb[j];
    if (n >= 6 && tis(&sb[0], "define") && sb[1].kind == T_ID && sb[2].kind == T_ID &&
        rn_find(&rn_tmpl, &sb[2]) && tp(&sb[3], '(')) {
      size_t close = rn_close(q, n, 3);
      if (close == n - 1) {
        char *alias = xstrndup(sb[1].s, sb[1].len);
        rn_add_inst(q, 2, 3, close, alias);
        free(alias);
      }
    }
    free(q);
    free(sb);
  }
}

/* the template instances the files name: each call of a template, and each alias
 * #define NAME tmpl(args), in the files and in their expansions. Run after every name is
 * known. */
static void rn_instances(RnFile *fs, size_t nf) {
  size_t k, e;
  for (k = 0; k < nf; k++) {
    rn_instances_in(&fs[k]);
    for (e = 0; e < fs[k].nexps; e++)
      rn_instances_in(fs[k].exps[e].ef);
  }
}

static const char *rn_base(const char *path);
static void rn_set_free(RnSet *s);

/* The name a #include directive names, or NULL. *angled says whether it was written with
 * <...>, which names a header the compiler provides. */
static char *rn_inc_name(const Tok *sb, size_t n, int *angled) {
  Buf b = {0};
  size_t i;
  if (n < 2 || !tis(&sb[0], "include"))
    return NULL;
  if (sb[1].kind == T_STR && sb[1].len >= 2 && sb[1].s[0] == '"') {
    *angled = 0;
    return xstrndup(sb[1].s + 1, sb[1].len - 2);
  }
  if (!rn_isop(&sb[1], "<"))
    return NULL;
  *angled = 1;
  for (i = 2; i < n && !rn_isop(&sb[i], ">"); i++)
    bput(&b, sb[i].s, sb[i].len);
  return b.p ? b.p : xstrdup("");
}

/* A bundled copy of a system header, such as a Win32 dirent.h, reimplements names the
 * compiler provides elsewhere. The package includes both "path/dirent.h" and <dirent.h>
 * in platform branches, so the copy's names belong to the system: they're left as written,
 * and both branches build. */
static void rn_mark_shims(RnFile *fs, size_t nf) {
  RnSet sys = {0}, quoted = {0};
  size_t k, i;
  for (k = 0; k < nf; k++) {
    for (i = 0; i < fs[k].nt; i++) {
      size_t n;
      Tok *sb;
      char *name;
      int angled;
      const char *base;
      if (fs[k].t[i].kind != T_PP)
        continue;
      sb = lex(fs[k].t[i].s + 1, fs[k].t[i].len - 1, &n);
      name = rn_inc_name(sb, n, &angled);
      if (name) {
        base = rn_base(name);
        if (angled) {
          char *dup = xstrdup(base);
          PUSH(sys.v, sys.n, sys.c, dup);
          sys.sorted = 0;
        } else {
          char *dup = xstrdup(base);
          PUSH(quoted.v, quoted.n, quoted.c, dup);
          quoted.sorted = 0;
        }
        free(name);
      }
      free(sb);
    }
  }
  rn_sort(&sys);
  rn_sort(&quoted);
  for (k = 0; k < nf; k++)
    fs[k].shim = rn_has(&sys, rn_base(fs[k].path)) && rn_has(&quoted, rn_base(fs[k].path));
  rn_set_free(&sys);
  rn_set_free(&quoted);
}

/* The quoted includes of each file must be files of the package too, since the copy's
 * declarations have to be renamed with the rest. mod.h is the hub's header, not a file
 * of the package. */
static void rn_check_includes(RnFile *fs, const char **names, size_t nf) {
  size_t k, j;
  for (k = 0; k < nf; k++) {
    size_t i;
    for (i = 0; i < fs[k].nt; i++) {
      size_t n;
      Tok *sb;
      if (fs[k].t[i].kind != T_PP)
        continue;
      sb = lex(fs[k].t[i].s + 1, fs[k].t[i].len - 1, &n);
      if (n >= 2 && tis(&sb[0], "include") && sb[1].kind == T_STR && sb[1].len >= 2 &&
          sb[1].s[0] == '"') {
        char *inc = xstrndup(sb[1].s + 1, sb[1].len - 2), *base = (char *)rn_base(inc);
        int known = !strcmp(base, "mod.h");
        for (j = 0; j < nf && !known; j++)
          if (!strcmp(rn_base(names[j]), base))
            known = 1;
        if (!known) {
          Buf dir = {0};
          FILE *fp;
          const char *slash = strrchr(names[k], '/');
          if (slash)
            bput(&dir, names[k], (size_t)(slash - names[k]) + 1);
          bputs(&dir, inc);
          fp = fopen(dir.p, "rb");
          if (fp) {
            char msg[512];
            fclose(fp);
            snprintf(msg, sizeof msg,
                     "includes %s, which the package doesn't include: pass it to rename too",
                     inc);
            rn_fail(names[k], sb[1].line, msg);
          }
          free(dir.p);
        }
        free(inc);
      }
      free(sb);
    }
  }
}

static const char *rn_base(const char *path) {
  const char *a = strrchr(path, '/'), *b = strrchr(path, '\\');
  if (b && (!a || b > a))
    a = b;
  return a ? a + 1 : path;
}

/* X11 lets a program replace one of its typedefs by defining '_XTYPEDEF_<NAME>' before
 * including Xlib.h. A package that does this has its own type of that name; once the type is
 * prefixed, the system header must define its own again, or Xlib.h itself stops compiling.
 * So a conditional definition that is such a guard for one of the package's names is
 * renamed too, like any other package name. */
static int rn_ci_eq(const char *a, const char *b) {
  for (; *a && *b; a++, b++) {
    int ca = *a >= 'A' && *a <= 'Z' ? *a + ('a' - 'A') : *a;
    int cb = *b >= 'A' && *b <= 'Z' ? *b + ('a' - 'A') : *b;
    if (ca != cb)
      return 0;
  }
  return *a == *b;
}

static void rn_typedef_guards(void) {
  size_t i, j;
  for (i = 0; i < rn_cdef.n; i++) {
    const char *g = rn_cdef.v[i], *t = NULL, *p;
    for (p = g; *p; p++)
      if (p[0] == 'T' && p[1] == 'Y' && p[2] == 'P' && p[3] == 'E' && p[4] == 'D' &&
          p[5] == 'E' && p[6] == 'F' && p[7] == '_')
        t = p + 8;
    if (!t || !*t)
      continue;
    for (j = 0; j < rn_ord.n; j++)
      if (rn_ci_eq(t, rn_ord.v[j])) {
        PUSH(rn_ord.v, rn_ord.n, rn_ord.c, xstrdup(g));
        rn_ord.sorted = 0;
        break;
      }
  }
}

/* A forward-declared tag is the package's own opaque type if the package also has a
 * typedef of the same name, 'typedef struct X X;'. Otherwise it names a type from a system
 * header, such as 'struct timespec;', and is left as written. */
static void rn_own_forward_tags(void) {
  size_t i;
  rn_sort(&rn_fwd);
  for (i = 0; i < rn_fwd.n; i++)
    if (rn_has(&rn_ord, rn_fwd.v[i]))
      PUSH(rn_tag.v, rn_tag.n, rn_tag.c, xstrdup(rn_fwd.v[i]));
  rn_tag.sorted = 0;
}

/* automod rename -o outdir PREFIX files...|dir...: writes each file with the package's
 * names prefixed, and outdir/rename.map with every renamed name and its new name. A folder
 * is taken whole, with its .c, .h, and .m files keeping their relative paths, so a package
 * that includes "sub/part.h" still finds its copy. */
static void rn_package(const char *prefix, const char **names, const char **rels,
                       size_t nfiles, const char *outdir, const char *marker);

typedef struct {
  const char **path, **rel;
  size_t n, cp, cr;
} RnFiles;

static void rn_files_add(RnFiles *fs, const char *path, const char *rel) {
  if (fs->n >= fs->cp) {
    fs->cp = fs->cp ? fs->cp * 2 : 16;
    fs->path = xrealloc(fs->path, fs->cp * sizeof *fs->path);
  }
  if (fs->n >= fs->cr) {
    fs->cr = fs->cr ? fs->cr * 2 : 16;
    fs->rel = xrealloc(fs->rel, fs->cr * sizeof *fs->rel);
  }
  fs->path[fs->n] = path;
  fs->rel[fs->n] = rel;
  fs->n++;
}

static int rn_src_suffix(const char *name) {
  size_t L = strlen(name);
  return L > 2 && (!strcmp(name + L - 2, ".c") || !strcmp(name + L - 2, ".h") ||
                   !strcmp(name + L - 2, ".m"));
}

static int rn_name_cmp(const void *a, const void *b) {
  return strcmp(*(char *const *)a, *(char *const *)b);
}

/* every source under dir, with the path relative to root */
static void rn_scan_dir(const char *root, const char *dir, RnFiles *fs) {
  size_t i, n;
  char **names = dir_names(dir, &n);
  qsort(names, n, sizeof *names, rn_name_cmp);
  for (i = 0; i < n; i++) {
    char *full = join(dir, names[i]);
    if (path_is_dir(full)) {
      rn_scan_dir(root, full, fs);
      free(full);
    } else if (rn_src_suffix(names[i])) {
      size_t rl = strlen(root);
      const char *rel = full;
      if (rl && !strncmp(full, root, rl)) {
        rel = full + rl;
        while (*rel == '/' || *rel == '\\')
          rel++;
      }
      rn_files_add(fs, full, rel);
    } else {
      free(full);
    }
  }
  free_names(names, n);
}

static char *rn_norm(const char *s);

static int rename_main(int argc, char **argv) {
  const char *outdir = NULL, *prefix = NULL;
  RnFiles in = {0};
  size_t i;
  for (i = 2; i < (size_t)argc; i++) {
    if (!strcmp(argv[i], "--cpp=cc"))
      rn_auto = 1;
    else if (!strcmp(argv[i], "--cpp=local"))
      rn_auto = 0;
    else if (!strncmp(argv[i], "--cpp-flags=", 12))
      rn_set_str(&rn_cfgs, argv[i] + 12);
    else if (!strncmp(argv[i], "--keep=", 7))
      rn_set_str(&rn_kept, argv[i] + 7);
    else if (!strncmp(argv[i], "--keep-file=", 12))
      rn_set_str(&rn_keep_files, argv[i] + 12);
    else if (!strcmp(argv[i], "-o") && i + 1 < (size_t)argc)
      outdir = argv[++i];
    else if (!prefix)
      prefix = argv[i];
    else if (path_is_dir(argv[i]))
      rn_scan_dir(argv[i], argv[i], &in);
    else {
      /* a file keeps its path, relative to where rename runs, so a quoted include of it still
       * finds the copy; an absolute path or one that leaves the directory keeps its name */
      const char *a = argv[i];
      char *rel = (a[0] != '/' && strncmp(a, "..", 2)) ? rn_norm(a) : NULL;
      rn_files_add(&in, a, rel ? rel : rn_base(a));
    }
  }
  if (!outdir || !prefix || !in.n) {
    fprintf(stderr, "usage: automod rename [--cpp=cc [--cpp-flags=STR]...] [--keep=NAME] [--keep-file=PATH] -o outdir PREFIX files...|dir...\n");
    return 2;
  }
  if (!rn_prefix_ok(prefix)) {
    fprintf(stderr, "automod: rename: '%s' isn't a valid prefix (an identifier)\n", prefix);
    return 1;
  }
  rn_package(prefix, in.path, in.rel, in.n, outdir, NULL);
  return 0;
}

/* exits if a token of f, or of its expansions, is one of the prefixed names cand */
static void rn_clash_toks(const RnFile *f, const Tok *t, size_t n, const RnSet *cand,
                          const char *prefix) {
  size_t i;
  for (i = 0; i < n; i++) {
    char **hit;
    if (t[i].kind != T_ID)
      continue;
    hit = bsearch(&t[i], cand->v, cand->n, sizeof *cand->v, rn_key_cmp);
    if (hit) {
      fprintf(stderr,
              "automod: rename: '%s' would become '%s', which the package already uses (%s:%d)\n",
              *hit + strlen(prefix) + 1, *hit, f->path, t[i].line);
      automod_bail();
    }
  }
}

static void rn_clash_in(const RnFile *f, const RnSet *cand, const char *prefix) {
  size_t i, e;
  rn_clash_toks(f, f->t, f->nt, cand, prefix);
  for (i = 0; i < f->nt; i++) {
    size_t n;
    Tok *sb;
    if (f->t[i].kind != T_PP)
      continue;
    sb = lex(f->t[i].s + 1, f->t[i].len - 1, &n);
    rn_clash_toks(f, sb, n, cand, prefix);
    free(sb);
  }
  for (e = 0; e < f->nexps; e++)
    rn_clash_toks(f->exps[e].ef, f->exps[e].ef->t, f->exps[e].ef->nt, cand, prefix);
}

static void rn_set_free(RnSet *s) {
  size_t i;
  for (i = 0; i < s->n; i++)
    free(s->v[i]);
  free(s->v);
  memset(s, 0, sizeof *s);
}

/* The names a system header region declares at file scope: an identifier followed by '(',
 * ';', '[', '=' or ',' outside any parentheses and braces, a name after struct, union, or
 * enum, a macro named in a #define (the preprocessor's -dD keeps them), and the name in a
 * function-pointer typedef. Parameter names and struct fields are inside parentheses or
 * braces, so they aren't declarations. */
static void rn_sys_decls(const char *t, size_t n, RnSet *out) {
  size_t nt = 0, i;
  Tok *tk = lex(t, n, &nt);
  int pd = 0, bd = 0;
  for (i = 0; i < nt; i++) {
    const Tok *x = &tk[i];
    const Tok *prev = i ? &tk[i - 1] : NULL;
    const Tok *prev2 = i > 1 ? &tk[i - 2] : NULL;
    const Tok *next = i + 1 < nt ? &tk[i + 1] : NULL;
    int add = 0;
    if (x->kind == T_PP) {
      /* a #define line, kept by -dD: its name is a macro the header declares */
      size_t m = 0;
      Tok *sb = lex(x->s + 1, x->len - 1, &m);
      if (m >= 2 && tis(&sb[0], "define") && sb[1].kind == T_ID) {
        PUSH(out->v, out->n, out->c, xstrndup(sb[1].s, sb[1].len));
        out->sorted = 0;
      }
      free(sb);
      continue;
    }
    if (tp(x, '('))
      pd++;
    else if (tp(x, ')')) {
      if (pd)
        pd--;
    } else if (tp(x, '{'))
      bd++;
    else if (tp(x, '}')) {
      if (bd)
        bd--;
    } else if (x->kind == T_ID && !rn_kwd(x)) {
      if (prev && (tis(prev, "struct") || tis(prev, "union") || tis(prev, "enum")))
        add = 1;
      else if (pd == 0 && bd == 0 && next &&
               (tp(next, '(') || tp(next, ';') || tp(next, '[') || tp(next, '=') || tp(next, ',')))
        add = 1;
      else if (pd == 1 && prev && tp(prev, '*') && prev2 && tp(prev2, '('))
        add = 1;
    }
    if (add) {
      PUSH(out->v, out->n, out->c, xstrndup(x->s, x->len));
      out->sorted = 0;
    }
  }
  free(tk);
}

/* A .c file that another file of the package #includes, such as a platform's rcore file
 * that rcore.c includes, is part of that file's unit, not a unit of its own. */
static void rn_mark_included(RnFile *fs, size_t nf) {
  RnSet inc = {0};
  size_t k, i;
  for (k = 0; k < nf; k++)
    for (i = 0; i < fs[k].nt; i++) {
      size_t n;
      Tok *sb;
      char *name;
      int angled;
      if (fs[k].t[i].kind != T_PP)
        continue;
      sb = lex(fs[k].t[i].s + 1, fs[k].t[i].len - 1, &n);
      name = rn_inc_name(sb, n, &angled);
      if (name) {
        rn_set_str(&inc, rn_base(name));
        rn_set_str(&fs[k].incs, rn_base(name));
        free(name);
      }
      free(sb);
    }
  rn_sort(&inc);
  for (k = 0; k < nf; k++) {
    rn_sort(&fs[k].incs);
    fs[k].included = rn_has(&inc, rn_base(fs[k].path));
  }
  rn_set_free(&inc);
}

/* A macro the package also uses as a member name, such as zlib's '#define Freq fc.freq' with
 * '.Freq' in the code, keeps its name: renaming it would stop the member accesses from
 * expanding to the member. */
static int rn_pkg_has(const Tok *t);
static void rn_member_macros(RnFile *fs, size_t nf) {
  RnSet mem = {0};
  size_t k, i, j;
  for (k = 0; k < nf; k++)
    for (i = 1; i < fs[k].np; i++) {
      const Tok *b = fs[k].p[i - 1];
      int member = tp(b, '.') || (b->kind == T_P && b->len == 2 && !memcmp(b->s, "->", 2));
      if (member && fs[k].p[i]->kind == T_ID)
        rn_add(&mem, fs[k].p[i]);
    }
  /* the same for member accesses in macro bodies, which the expansion above never sees: PCRE2's
   * tp_IS_NEWLINE in a header reads ->PSEND, a macro that a .c file defines */
  for (k = 0; k < nf; k++)
    for (i = 0; i < fs[k].nt; i++) {
      const Tok *x = &fs[k].t[i];
      size_t n = 0;
      Tok *sb;
      if (x->kind != T_PP)
        continue;
      sb = lex(x->s + 1, x->len - 1, &n);
      for (j = 1; j < n; j++) {
        const Tok *b = &sb[j - 1];
        int member = tp(b, '.') || (b->kind == T_P && b->len == 2 && !memcmp(b->s, "->", 2));
        if (member && sb[j].kind == T_ID)
          rn_add(&mem, &sb[j]);
      }
      free(sb);
    }
  for (k = 0; k < nf; k++) {
    size_t d = 0;
    char *sbody = xrealloc(NULL, (fs[k].np + 1) * sizeof *sbody);
    for (i = 0; i < fs[k].np; i++) {
      const Tok *x = fs[k].p[i];
      if (tp(x, '{')) {
        const Tok *b = i >= 1 ? fs[k].p[i - 1] : NULL;
        int sb = b && (tis(b, "struct") || tis(b, "union") ||
                       (i >= 2 && b->kind == T_ID && (tis(fs[k].p[i - 2], "struct") || tis(fs[k].p[i - 2], "union"))));
        sbody[d++] = (char)sb;
      } else if (tp(x, '}')) {
        if (d)
          d--;
      } else if (x->kind == T_ID && d && sbody[d - 1] && i >= 1 && i + 1 < fs[k].np &&
                 fs[k].p[i - 1]->kind == T_ID && !rn_kwd(fs[k].p[i - 1]) &&
                 (tp(fs[k].p[i + 1], ';') || tp(fs[k].p[i + 1], ',') || tp(fs[k].p[i + 1], '[')) &&
                 rn_pkg_has(x)) {
        char *nm = xstrndup(x->s, x->len);
        rn_set_str(&rn_kept, nm);
        free(nm);
      }
    }
    free(sbody);
  }
  rn_sort(&mem);
  for (j = 0; j < mem.n; j++) {
    size_t q;
    int macro = mfind(rn_pp, mem.v[j], strlen(mem.v[j])) != NULL;
    /* a macro that #undef ends is no longer in rn_pp, so the names defined in the package count too */
    for (q = 0; q < rn_pkg_macros.n && !macro; q++)
      macro = !strcmp(rn_pkg_macros.v[q], mem.v[j]);
    if (macro)
      rn_set_str(&rn_kept, mem.v[j]);
  }
  rn_set_free(&mem);
}

/* whether the renamer expands a macro of this name at file scope, which renames its pastes */
static int rn_file_expanded(RnFile *fs, size_t nf, const Tok *t) {
  size_t k, e;
  for (k = 0; k < nf; k++)
    for (e = 0; e < fs[k].nexps; e++)
      if (strlen(fs[k].exps[e].macro) == t->len && !memcmp(fs[k].exps[e].macro, t->s, t->len))
        return 1;
  return 0;
}

/* The fragment a ## paste starts with stands for the names the paste builds, which the renamer
 * can't see when a macro has several bodies or its argument is one: every package name that
 * starts with the fragment keeps its name. This is coarse, and it keeps names it needn't, but
 * a kept name is just unprefixed, while a renamed one a paste builds breaks the build. */
static void rn_paste_stems(RnFile *fs, size_t nf) {
  size_t k, i, m, j;
  for (k = 0; k < nf; k++) {
    if (fs[k].shim)
      continue;
    for (i = 0; i < fs[k].nt; i++) {
      const Tok *x = &fs[k].t[i];
      size_t n = 0;
      Tok *sb;
      if (x->kind != T_PP)
        continue;
      sb = lex(x->s + 1, x->len - 1, &n);
      if (n >= 2 && tis(&sb[0], "define") && sb[1].kind == T_ID && !rn_file_expanded(fs, nf, &sb[1])) {
        for (j = 2; j + 1 < n; j++) {
          const Tok *l;
          if (!(sb[j].kind == T_P && sb[j].len == 2 && !memcmp(sb[j].s, "##", 2)))
            continue;
          l = &sb[j - 1];
          if (j >= 3 && sb[j - 2].kind == T_P && sb[j - 2].len == 2 && !memcmp(sb[j - 2].s, "##", 2))
            continue;
          if (l->kind != T_ID || l->len < 3)
            continue;
          for (m = 0; m < rn_ord.n; m++)
            if (!strncmp(rn_ord.v[m], l->s, l->len))
              rn_set_str(&rn_kept, rn_ord.v[m]);
          for (m = 0; m < rn_tag.n; m++)
            if (!strncmp(rn_tag.v[m], l->s, l->len))
              rn_set_str(&rn_kept, rn_tag.v[m]);
        }
      }
      free(sb);
    }
  }
}

/* A function-like macro that pastes a parameter (vmcase(OP) building the label L_OP) turns the
 * argument into part of a name: an identifier passed there keeps its name. */
typedef struct {
  char *name;
  unsigned mask; /* bit i: parameter i is adjacent to ## */
} RnPasteArg;
static void rn_paste_args(RnFile *fs, size_t nf) {
  RnPasteArg *pa = NULL;
  size_t npa = 0, cpa = 0, k, i, m;
  for (k = 0; k < nf; k++) {
    if (fs[k].shim)
      continue;
    for (i = 0; i < fs[k].nt; i++) {
      const Tok *x = &fs[k].t[i];
      size_t n = 0, j, q;
      Tok *sb;
      RnSet params = {0};
      unsigned mask = 0;
      if (x->kind != T_PP)
        continue;
      sb = lex(x->s + 1, x->len - 1, &n);
      if (n >= 4 && tis(&sb[0], "define") && sb[1].kind == T_ID && tp(&sb[2], '(') && sb[2].ws == 0 &&
          !rn_file_expanded(fs, nf, &sb[1])) {
        for (j = 3; j < n && !tp(&sb[j], ')'); j++)
          if (sb[j].kind == T_ID)
            rn_add(&params, &sb[j]);
        rn_sort(&params);
        for (j = 2; j + 1 < n; j++) {
          size_t side;
          if (!(sb[j].kind == T_P && sb[j].len == 2 && !memcmp(sb[j].s, "##", 2)))
            continue;
          for (side = 0; side < 2; side++) {
            const Tok *w = side == 0 ? (j >= 3 ? &sb[j - 1] : NULL) : (j + 2 < n ? &sb[j + 1] : NULL);
            size_t pi = 0;
            if (!w || w->kind != T_ID || !rn_find(&params, w))
              continue;
            for (q = 3; q < n && !tp(&sb[q], ')'); q++)
              if (sb[q].kind == T_ID) {
                if (sb[q].len == w->len && !memcmp(sb[q].s, w->s, w->len) && pi < 32)
                  mask |= 1u << pi;
                pi++;
              }
          }
        }
        if (mask) {
          RnPasteArg pa1;
          pa1.name = xstrndup(sb[1].s, sb[1].len);
          pa1.mask = mask;
          PUSH(pa, npa, cpa, pa1);
        }
      }
      rn_set_free(&params);
      free(sb);
    }
  }
  for (k = 0; k < nf; k++) {
    if (fs[k].shim)
      continue;
    for (i = 0; i < fs[k].np; i++) {
      const Tok **p = fs[k].p;
      size_t close, a = 0, st;
      if (p[i]->kind != T_ID || i + 1 >= fs[k].np || !tp(p[i + 1], '('))
        continue;
      for (m = 0; m < npa; m++)
        if (strlen(pa[m].name) == p[i]->len && !memcmp(pa[m].name, p[i]->s, p[i]->len))
          break;
      if (m == npa)
        continue;
      close = rn_close(p, fs[k].np, i + 1);
      if (close >= fs[k].np)
        continue;
      st = i + 2;
      {
        size_t j;
        for (j = i + 2; j <= close; j++) {
          int d = 0;
          if (j < close && (tp(p[j], '(') || tp(p[j], '[') || tp(p[j], '{')))
            d = 1;
          if (j == close || (!d && tp(p[j], ','))) {
            if (a < 32 && (pa[m].mask & (1u << a)) && j == st + 1 && p[st]->kind == T_ID)
              rn_add(&rn_kept, p[st]);
            a++;
            st = j + 1;
          }
        }
      }
    }
  }
  for (m = 0; m < npa; m++)
    free(pa[m].name);
  free(pa);
}

/* Every macro call in the package's code is expanded, and each name that a ## paste produces,
 * or that a paste takes as an operand, keeps its name as written: the renamer can't see the
 * name a paste builds (crc_braid##n##_table), and an operand becomes part of one (vmcase(OP)
 * builds the label L_OP). The expansions are the preprocessor's, so the names are the ones the
 * compiler would build. */
/* whether t names a macro the package defines, even one it #undef's again */
static int rn_pkg_has(const Tok *t) {
  size_t q;
  if (rn_pp && mfind(rn_pp, t->s, t->len))
    return 1;
  for (q = 0; q < rn_pkg_macros.n; q++)
    if (strlen(rn_pkg_macros.v[q]) == t->len && !memcmp(rn_pkg_macros.v[q], t->s, t->len))
      return 1;
  return 0;
}

/* whether t names a macro of the package, which the renamer renames with its definition */
static int rn_pp_has(const Tok *t) {
  return rn_pp && mfind(rn_pp, t->s, t->len) != NULL;
}

/* An identifier passed to a macro the renamer doesn't expand, since the macro is defined more
 * than once or undefined (a template header #undef's its macros), keeps its name: the macro may
 * paste it, and the renamer can't see the name the paste builds. */
static void rn_unexp_args(RnFile *fs, size_t nf) {
  size_t k, i;
  for (k = 0; k < nf; k++) {
    const Tok **p = fs[k].p;
    if (fs[k].shim)
      continue;
    for (i = 0; i + 1 < fs[k].np; i++) {
      size_t close, j, st, d = 0;
      if (p[i]->kind != T_ID || !tp(p[i + 1], '(') ||
          !(rn_find(&rn_ambig, p[i]) || rn_find(&rn_cambig, p[i])))
        continue;
      close = rn_close(p, fs[k].np, i + 1);
      if (close >= fs[k].np)
        continue;
      st = i + 2;
      for (j = i + 2; j <= close; j++) {
        if (j < close && (tp(p[j], '(') || tp(p[j], '[') || tp(p[j], '{'))) {
          d++;
          continue;
        }
        if (j < close && (tp(p[j], ')') || tp(p[j], ']') || tp(p[j], '}'))) {
          d--;
          continue;
        }
        if (j == close || (d == 0 && tp(p[j], ','))) {
          if (j == st + 1 && p[st]->kind == T_ID && !rn_pp_has(p[st]))
            rn_add(&rn_kept, p[st]);
          st = j + 1;
        }
      }
    }
  }
}

static void rn_paste_names(RnFile *fs, size_t nf) {
  RnSet expanded = {0};
  size_t k, i, j;
  /* a macro the renamer expands at file scope renames its pastes with the rest */
  for (k = 0; k < nf; k++)
    for (i = 0; i < fs[k].nexps; i++)
      rn_set_str(&expanded, fs[k].exps[i].macro);
  rn_sort(&expanded);
  rn_log_paste = 1;
  for (k = 0; k < nf; k++) {
    if (fs[k].shim)
      continue;
    for (i = 0; i < fs[k].np; i++) {
      const Tok **p = fs[k].p;
      Macro *m;
      size_t close = i, n, q;
      Tok *cs;
      TV out = {0};
      if (p[i]->kind != T_ID || !(m = mfind(rn_pp, p[i]->s, p[i]->len)) ||
          rn_find(&expanded, p[i]))
        continue;
      if (m->is_func) {
        if (i + 1 >= fs[k].np || !tp(p[i + 1], '('))
          continue;
        close = rn_close(p, fs[k].np, i + 1);
        if (close >= fs[k].np)
          continue;
      }
      n = close - i + 1;
      cs = xrealloc(NULL, n * sizeof *cs);
      for (q = 0; q < n; q++)
        cs[q] = *p[i + q];
      expand_all(rn_pp, cs, n, &out);
      free(cs);
      free(out.v);
    }
  }
  rn_log_paste = 0;
  rn_paste_stems(fs, nf);
  rn_paste_args(fs, nf);
  rn_unexp_args(fs, nf);
  rn_set_free(&expanded);
  for (j = 0; j < rn_paste_n; j++) {
    rn_set_str(&rn_kept, rn_paste_log[j]);
    free(rn_paste_log[j]);
  }
  free(rn_paste_log);
  rn_paste_log = NULL;
  rn_paste_n = rn_paste_c = 0;
}

/* The path with its '.' and '..' parts resolved, so a path the preprocessor prints and one
 * given on the command line compare equal. */
static char *rn_norm(const char *s) {
  char **seg = NULL;
  size_t n = 0, c = 0, i = 0;
  Buf b = {0};
  int absolute = s[0] == '/';
  while (s[i]) {
    size_t st = i, len;
    while (s[i] && s[i] != '/')
      i++;
    len = i - st;
    if (s[i] == '/')
      i++;
    if (len == 0 || (len == 1 && s[st] == '.'))
      continue;
    if (len == 2 && s[st] == '.' && s[st + 1] == '.' && n && strcmp(seg[n - 1], "..")) {
      n--;
      free(seg[n]);
      continue;
    }
    PUSH(seg, n, c, xstrndup(s + st, len));
  }
  if (absolute)
    bputc(&b, '/');
  for (i = 0; i < n; i++) {
    if (i)
      bputc(&b, '/');
    bputs(&b, seg[i]);
    free(seg[i]);
  }
  free(seg);
  return b.p ? b.p : xstrdup("");
}

/* adds each identifier in text t, outside string and character literals, to s */
static void rn_ids_add(RnSet *s, const char *t, size_t n) {
  size_t i = 0;
  while (i < n) {
    if (t[i] == '"' || t[i] == '\'') {
      char q = t[i++];
      while (i < n && t[i] != q) {
        if (t[i] == '\\')
          i++;
        i++;
      }
      i++;
    } else if (isdigit((unsigned char)t[i])) {
      while (i < n && idchar((unsigned char)t[i]))
        i++;
    } else if (idstart((unsigned char)t[i])) {
      size_t st = i;
      while (i < n && idchar((unsigned char)t[i]))
        i++;
      PUSH(s->v, s->n, s->c, xstrndup(t + st, i - st));
      s->sorted = 0;
    } else {
      i++;
    }
  }
}

/* A name the system header declares, that the package's code in one configuration uses,
 * and that the package declares only in other files, is the system's name in that
 * configuration. The renamer keeps it as written, unless the package defines it as a
 * function or variable, since that definition would override the system's symbol. The
 * RGFW backend of raylib is the case: GLXContext comes from <GL/glx.h>, and the GLFW
 * backend's typedef of it is in a different unit. */
/* What one configuration's preprocessed unit declares (the system's and the package's), uses,
 * and includes. */
typedef struct {
  RnSet sys, use, dset;
  char *inpkg; /* 1 for each package file the unit includes */
} RnUnit;

static void rn_auto_keep(RnFile *fs, size_t nf) {
  char **norm = calloc(nf ? nf : 1, sizeof *norm);
  const char *cc = getenv("AUTOMOD_CC");
  const char *q = AUTOMOD_QUOTE;
  size_t c, k, names = 0, nu = 0, cu = 0, u, j;
  RnUnit *units = NULL;
  RnSet built = {0}, reported = {0};
  Buf report = {0};
  if (!norm)
    die("out of memory", NULL);
  for (k = 0; k < nf; k++)
    norm[k] = rn_norm(fs[k].path);
  if (!rn_cfgs.n)
    rn_set_str(&rn_cfgs, "");
  /* pass one: every configuration's units. A name the package defines counts only when a unit
   * that some configuration builds includes the file defining it. */
  for (c = 0; c < rn_cfgs.n; c++)
    for (k = 0; k < nf; k++) {
      Buf cmd = {0}, ob = {0};
      RnUnit un;
      FILE *pf;
      char buf[4096], *cur = NULL, *text;
      Buf sysreg = {0};
      size_t nr, i;
      int sysr = 0;
      size_t len = strlen(fs[k].path);
      if (fs[k].shim || fs[k].included || len < 2 || strcmp(fs[k].path + len - 2, ".c"))
        continue;
      memset(&un, 0, sizeof un);
      un.inpkg = calloc(nf ? nf : 1, 1);
      if (!un.inpkg)
        die("out of memory", NULL);
      bfmt(&cmd, "%s -E -dD -w -x c %s %s%s%s", cc ? cc : "cc", rn_cfgs.v[c], q, fs[k].path, q);
      pf = AUTOMOD_POPEN(cmd.p, "r");
      if (!pf)
        die("cannot run the system preprocessor", NULL);
      while ((nr = fread(buf, 1, sizeof buf, pf)) > 0)
        bput(&ob, buf, nr);
      if (AUTOMOD_PCLOSE(pf) != 0) {
        /* a file that doesn't preprocess in this configuration isn't part of its build */
        fprintf(stderr, "automod: rename: %s isn't part of configuration %zu, skipped\n",
                fs[k].path, c + 1);
        free(un.inpkg);
        free(cmd.p);
        free(ob.p);
        continue;
      }
      text = ob.p ? ob.p : "";
      for (i = 0; i < ob.n;) {
        size_t e = i;
        while (e < ob.n && text[e] != '\n')
          e++;
        if (text[i] == '#' && i + 2 < e && text[i + 1] == ' ' && isdigit((unsigned char)text[i + 2])) {
          /* a line marker: # line "file" flags, where flag 3 means a system header */
          if (sysreg.n) {
            rn_sys_decls(sysreg.p, sysreg.n, &un.sys);
            sysreg.n = 0;
          }
          const char *a = memchr(text + i, '"', e - i);
          const char *z = a ? memchr(a + 1, '"', e - (size_t)(a + 1 - text)) : NULL;
          const char *w;
          free(cur);
          cur = NULL;
          sysr = 0;
          if (a && z) {
            char *pathtext = xstrndup(a + 1, (size_t)(z - a - 1));
            cur = rn_norm(pathtext);
            free(pathtext);
            for (w = z + 1; w < text + e;) {
              while (w < text + e && *w == ' ')
                w++;
              if (w < text + e && *w == '3' && (w + 1 == text + e || w[1] == ' '))
                sysr = 1;
              while (w < text + e && *w != ' ')
                w++;
            }
          }
        } else if (sysr) {
          bput(&sysreg, text + i, e - i);
          bputc(&sysreg, '\n');
        } else if (cur) {
          for (j = 0; j < nf; j++)
            if (!strcmp(norm[j], cur))
              un.inpkg[j] = 1;
        }
        i = e + 1;
      }
      if (sysreg.n)
        rn_sys_decls(sysreg.p, sysreg.n, &un.sys);
      free(sysreg.p);
      free(cur);
      /* the package's own uses are read from its tokens: the preprocessed text has lost any
       * macro the system expands, such as GLX_ALPHA_SIZE, which the source still names */
      for (j = 0; j < nf; j++)
        if (un.inpkg[j]) {
          size_t x;
          for (x = 0; x < fs[j].nt; x++)
            if (fs[j].t[x].kind == T_ID || fs[j].t[x].kind == T_PP)
              rn_ids_add(&un.use, fs[j].t[x].s, fs[j].t[x].len);
          for (x = 0; x < fs[j].decl.n; x++)
            rn_set_str(&un.dset, fs[j].decl.v[x]);
          for (x = 0; x < fs[j].tdecl.n; x++)
            rn_set_str(&un.dset, fs[j].tdecl.v[x]);
          for (x = 0; x < fs[j].defs.n; x++)
            rn_set_str(&built, fs[j].defs.v[x]);
        }
      PUSH(units, nu, cu, un);
      free(cmd.p);
      free(ob.p);
    }
  /* pass two: a name the unit's system header declares, the unit's package code uses, and
   * the package doesn't declare in the unit, nor define in a built file, is the system's */
  rn_sort(&built);
  for (u = 0; u < nu; u++) {
    RnUnit *un = &units[u];
    rn_sort(&un->sys);
    rn_sort(&un->use);
    rn_sort(&un->dset);
    for (j = 0; j < un->sys.n; j++) {
      const char *nm = un->sys.v[j];
      if (!rn_has(&un->use, nm) || rn_has(&un->dset, nm) || rn_has(&built, nm))
        continue;
      if (!rn_has(&rn_ord, nm) && !rn_has(&rn_tag, nm))
        continue;
      rn_set_str(&rn_kept, nm);
      rn_set_str(&reported, nm);
    }
  }
  rn_sort(&reported);
  for (j = 0; j < reported.n; j++) {
    if (names++)
      bputc(&report, ' ');
    bputs(&report, reported.v[j]);
  }
  rn_set_free(&reported);
  for (u = 0; u < nu; u++) {
    rn_set_free(&units[u].sys);
    rn_set_free(&units[u].use);
    rn_set_free(&units[u].dset);
    free(units[u].inpkg);
  }
  free(units);
  rn_set_free(&built);
  if (names)
    fprintf(stderr, "automod: rename: keeping as the system's (a system header declares them): %s\n",
            report.p);
  free(report.p);
  for (k = 0; k < nf; k++)
    free(norm[k]);
  free(norm);
}

/* names.modules: a module's name, and a name a module declares with its own name as the prefix
 * (vec, vec_push), are renamed. Every other name the package declares is an internal symbol and
 * is kept as written, so the package's own names stay as they are. */
static int rn_module_owned(const char *nm) {
  size_t m;
  for (m = 0; m < rn_modnames.n; m++) {
    size_t ml = strlen(rn_modnames.v[m]);
    if (!strncmp(nm, rn_modnames.v[m], ml) && (nm[ml] == '\0' || nm[ml] == '_'))
      return 1;
  }
  return 0;
}

static void rn_modules_filter(void) {
  size_t q;
  for (q = 0; q < rn_ord.n; q++)
    if (!rn_module_owned(rn_ord.v[q]))
      rn_set_str(&rn_kept, rn_ord.v[q]);
  for (q = 0; q < rn_tag.n; q++)
    if (!rn_module_owned(rn_tag.v[q]))
      rn_set_str(&rn_kept, rn_tag.v[q]);
}

/* the renamer's state for one package: the next package starts clean */
static void rn_reset(void) {
  size_t i;
  rn_set_free(&rn_modnames);
  rn_set_free(&rn_ord);
  rn_set_free(&rn_tag);
  rn_set_free(&rn_fwd);
  rn_set_free(&rn_tmpl);
  rn_set_free(&rn_par);
  rn_set_free(&rn_ambig);
  rn_set_free(&rn_cambig);
  rn_set_free(&rn_conddef);
  rn_set_free(&rn_cdef);
  rn_set_free(&rn_cppmac);
  rn_set_free(&rn_othermac);
  for (i = 0; i < rn_ninst; i++) {
    free(rn_inst[i].pre);
    free(rn_inst[i].npre);
    free(rn_inst[i].tmpl);
  }
  free(rn_inst);
  rn_inst = NULL;
  rn_ninst = rn_cinst = 0;
  free(rn_iord);
  rn_iord = NULL;
  if (rn_pp) {
    free_pp(rn_pp);
    rn_pp = NULL;
  }
}

static void rn_free_all(RnFile *fs, Buf *outs, size_t nf) {
  size_t k, e;
  for (k = 0; k < nf; k++) {
    for (e = 0; e < fs[k].nexps; e++) {
      RnExp *x = &fs[k].exps[e];
      free(x->text);
      free((char *)x->macro);
      free((char *)fs[k].exps[e].ef->src);
      free(fs[k].exps[e].ef->t);
      free(fs[k].exps[e].ef->p);
      free(fs[k].exps[e].ef);
    }
    free(fs[k].exps);
    free((char *)fs[k].src);
    free(fs[k].t);
    free(fs[k].p);
    free(fs[k].cpp);
    free(fs[k].pcpp);
    free(outs[k].p);
  }
  free(fs);
  free(outs);
}

/* The copies of one package, written into outdir: each file with its names prefixed, and
 * rename.map. marker, if not NULL, is appended to each copy as its last line, which keeps
 * the copy's line numbers. A failure exits, after printing why. */
static void rn_package(const char *prefix, const char **names, const char **rels,
                       size_t nfiles, const char *outdir, const char *marker) {
  size_t k, j;
  RnFile *fs;
  Buf *outs;
  rn_reset();
  rn_prefix = prefix;
  fs = calloc(nfiles, sizeof *fs);
  outs = calloc(nfiles, sizeof *outs);
  if (!fs || !outs)
    die("out of memory", NULL);
  for (k = 0; k < nfiles; k++) {
    size_t len = 0;
    char *src = slurp(names[k], &len);
    if (!src)
      die("cannot read", names[k]);
    fs[k].path = names[k];
    fs[k].src = src;
    fs[k].len = len;
    fs[k].t = lex(src, len, &fs[k].nt);
    fs[k].p = xrealloc(NULL, (fs[k].nt ? fs[k].nt : 1) * sizeof *fs[k].p);
    fs[k].np = 0;
    for (j = 0; j < fs[k].nt; j++)
      if (fs[k].t[j].kind != T_PP)
        fs[k].p[fs[k].np++] = &fs[k].t[j];
    for (j = 0; j < k; j++)
      if (!strcmp(rels[j], rels[k])) {
        fprintf(stderr, "automod: rename: %s and %s would be the same file\n", names[j],
                names[k]);
        automod_bail();
      }
  }
  rn_check_includes(fs, names, nfiles);
  rn_mark_shims(fs, nfiles);
  rn_mark_included(fs, nfiles);
  for (k = 0; k < nfiles; k++)
    if (rn_has_unsorted(&rn_keep_files, rels[k]) || rn_has_unsorted(&rn_keep_files, rn_base(rels[k]))) {
      fs[k].shim = 1;
      fs[k].keep = 1;
    }
  for (k = 0; k < nfiles; k++)
    fs[k].top = 1;
  rn_cpp_classify(fs, nfiles);
  rn_macros(fs, nfiles);
  for (k = 0; k < nfiles; k++)
    if (!fs[k].shim) {
      size_t o = rn_ord.n, t = rn_tag.n, d = rn_defs.n, q;
      rn_collect(&fs[k]);
      for (q = o; q < rn_ord.n; q++)
        rn_set_str(&fs[k].decl, rn_ord.v[q]);
      for (q = t; q < rn_tag.n; q++)
        rn_set_str(&fs[k].tdecl, rn_tag.v[q]);
      for (q = d; q < rn_defs.n; q++)
        rn_set_str(&fs[k].defs, rn_defs.v[q]);
    }
  rn_sort(&rn_pkg_macros);
  rn_sort(&rn_ord);
  rn_typedef_guards();
  rn_sort(&rn_ord);
  rn_own_forward_tags();
  rn_sort(&rn_tag);
  if (rn_auto)
    rn_auto_keep(fs, nfiles);
  rn_member_macros(fs, nfiles);
  rn_paste_names(fs, nfiles);
  if (rn_modules_only)
    rn_modules_filter();
  {
    size_t q;
    for (q = 0; q < rn_kept.n; q++) {
      rn_set_drop(&rn_ord, rn_kept.v[q]);
      rn_set_drop(&rn_tag, rn_kept.v[q]);
    }
  }
  rn_sort(&rn_tmpl);
  rn_sort(&rn_par);
  rn_instances(fs, nfiles);
  rn_inst_index();
  {
    /* a name the package already uses, anywhere in it, would clash with its prefixed form */
    RnSet cand = {0};
    for (k = 0; k < rn_ord.n + rn_tag.n; k++) {
      const RnSet *s = k < rn_ord.n ? &rn_ord : &rn_tag;
      Buf to = {0};
      bfmt(&to, "%s_%s", prefix, s->v[k < rn_ord.n ? k : k - rn_ord.n]);
      PUSH(cand.v, cand.n, cand.c, to.p);
    }
    rn_sort(&cand);
    for (k = 0; k < nfiles; k++)
      rn_clash_in(&fs[k], &cand, prefix);
    rn_set_free(&cand);
  }
  for (k = 0; k < nfiles; k++) {
    RnSpans sp = {0};
    size_t e;
    if (!fs[k].keep) {
      rn_occurrences(&fs[k], &sp);
      for (j = 0; j < fs[k].nt; j++)
        if (fs[k].t[j].kind == T_PP && !(fs[k].cpp && fs[k].cpp[j]))
          rn_pp_spans(&fs[k], &fs[k].t[j], &sp);
    }
    /* a file-scope macro call becomes its expansion, renamed, and the copy keeps its
     * line count */
    for (e = 0; e < fs[k].nexps; e++) {
      RnExp *x = &fs[k].exps[e];
      RnSpans esp = {0};
      RnSpan sx;
      Buf o = {0};
      rn_occurrences(x->ef, &esp);
      rn_write(x->ef, &esp, &o);
      for (j = 0; j < (size_t)x->nl; j++)
        bputc(&o, '\n');
      x->text = o.p ? o.p : xstrdup("");
      sx.off = x->off;
      sx.len = x->end - x->off;
      sx.to = x->text;
      PUSH(sp.v, sp.n, sp.c, sx);
      free(esp.v);
    }
    rn_write(&fs[k], &sp, &outs[k]);
    free(sp.v);
  }
  for (k = 0; k < nfiles; k++) {
    Buf path = {0};
    bfmt(&path, "%s/%s", outdir, rels[k]);
    if (marker) {
      if (outs[k].n && outs[k].p[outs[k].n - 1] != '\n')
        bputc(&outs[k], '\n');
      bfmt(&outs[k], "%s\n", marker);
    }
    write_str(path.p, &outs[k]);
    free(path.p);
  }
  {
    Buf m = {0}, path = {0};
    for (k = 0; k < rn_ord.n; k++)
      bfmt(&m, "ord %s %s_%s\n", rn_ord.v[k], prefix, rn_ord.v[k]);
    for (k = 0; k < rn_tag.n; k++)
      bfmt(&m, "tag %s %s_%s\n", rn_tag.v[k], prefix, rn_tag.v[k]);
    for (k = 0; k < nfiles; k++)
      for (j = 0; j < fs[k].nexps; j++)
        bfmt(&m, "expand %s %d %d %s\n", rn_base(fs[k].exps[j].path), fs[k].exps[j].line,
             fs[k].exps[j].endline, fs[k].exps[j].macro);
    for (k = 0; k < rn_ninst; k++) {
      size_t j, tl = strlen(rn_inst[k].tmpl);
      Buf pf = {0};
      bfmt(&m, "ord %s %s\n", rn_inst[k].pre, rn_inst[k].npre);
      /* the template's operations are a run of rn_ord, from its first name with prefix tmpl_ */
      bputs(&pf, rn_inst[k].tmpl);
      bputc(&pf, '_');
      for (j = rn_lower(&rn_ord, pf.p, tl + 1); j < rn_ord.n; j++) {
        const char *nm = rn_ord.v[j];
        if (strncmp(nm, pf.p, tl + 1))
          break;
        bfmt(&m, "ord %s_%s %s_%s\n", rn_inst[k].pre, nm + tl + 1, rn_inst[k].npre, nm + tl + 1);
      }
      free(pf.p);
    }
    bfmt(&path, "%s/rename.map", outdir);
    write_str(path.p, &m);
    free(path.p);
    free(m.p);
  }
  rn_free_all(fs, outs, nfiles);
}

/* ---------- vendoring: vendor.PREFIX=DIR in automod.conf ----------
 * The project uses a package at DIR through renamed copies of its .c and .h files, written
 * to .automod/vendor/PREFIX/. The copies are regenerated on every run, so an edit to the
 * package reaches the next run. Each copy ends with a marker line, which is how a later run
 * knows a file is a copy it may replace or remove. The package's own automod.conf isn't read:
 * the project's settings apply to its copies. */
#define VENDOR_MARK "automod: vendored from "

static int path_exists(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f)
    return 0;
  fclose(f);
  return 1;
}

static int vendor_marked(const char *path) {
  size_t n = 0;
  char *t = slurp(path, &n);
  int r;
  if (!t)
    return 0;
  r = strstr(t, VENDOR_MARK) != NULL;
  free(t);
  return r;
}

static int vendor_cmp(const void *a, const void *b) {
  return strcmp(*(char *const *)a, *(char *const *)b);
}

static int vendor_is_src(const char *name) {
  size_t L = strlen(name);
  return (L > 2 && !strcmp(name + L - 2, ".c")) || (L > 2 && !strcmp(name + L - 2, ".h"));
}

/* whether a file near its top says the hub wrote it: a package that is also a project has
 * its own mod.h in its folder, and that isn't the package's source */
static int vendor_generated(const char *path) {
  const char *pat = "generated by automod hub";
  size_t n = 0, i, pl = strlen(pat);
  char *t = slurp(path, &n);
  int r = 0;
  for (i = 0; t && !r && i < 512 && i + pl <= n; i++)
    if (!memcmp(t + i, pat, pl))
      r = 1;
  free(t);
  return r;
}

static int vendor_in(char **v, size_t n, const char *s) {
  size_t i;
  for (i = 0; i < n; i++)
    if (!strcmp(v[i], s))
      return 1;
  return 0;
}

/* a project's vendored prefixes must not be written into by anything else: a file in the
 * folder that isn't a copy is the user's, and the run stops rather than replace it */
static void vendor_remove_stale(const char *dir, char **keep, size_t nkeep) {
  size_t n, i;
  char **names = dir_names(dir, &n);
  for (i = 0; i < n; i++) {
    char *path;
    if (!vendor_is_src(names[i]) || vendor_in(keep, nkeep, names[i]))
      continue;
    path = join(dir, names[i]);
    if (vendor_marked(path))
      remove(path);
    free(path);
  }
  free_names(names, n);
}

/* Writes the copies of every vendored package under confdir, and returns the copies' .c
 * paths, which the hub compiles with the project. A package that can't be renamed stops the
 * run, as rename does. */
static void vendor_refresh(const char *confdir, VCopies *vc) {
  Buf root = {0};
  size_t v, i, n;
  char **prefixes = NULL;
  size_t nprefix = 0, cprefix = 0;
  bfmt(&root, "%s/.automod/vendor", confdir);
  for (v = 0; v < g_nvnames; v++)
    if (!vendor_has(g_vnames[v].prefix)) {
      fprintf(stderr, "automod: automod.conf: vendor.%s.names needs vendor.%s=DIR\n",
              g_vnames[v].prefix, g_vnames[v].prefix);
      automod_bail();
    }
  for (v = 0; v < g_nvendor; v++) {
    Vendor *V = &g_vendor[v];
    char *dir = join(confdir, V->dir);
    char **names = dir_names(dir, &n), **up = NULL, *outdir_s, *marker_s;
    size_t nsrc = 0, k, cs = 0;
    Buf outdir = {0}, marker = {0};
    const char **upstream, **rels;
    for (i = 0; i < n; i++) {
      char *full;
      int gen;
      if (!vendor_is_src(names[i]))
        continue;
      full = join(dir, names[i]);
      gen = vendor_generated(full);
      free(full);
      if (!gen)
        PUSH(up, nsrc, cs, xstrdup(names[i]));
    }
    if (!nsrc) {
      fprintf(stderr, "automod: vendor folder %s is missing, or has no .c or .h files\n", V->dir);
      automod_bail();
    }
    qsort(up, nsrc, sizeof *up, vendor_cmp);
    upstream = xrealloc(NULL, nsrc * sizeof *upstream);
    rels = xrealloc(NULL, nsrc * sizeof *rels);
    for (k = 0; k < nsrc; k++) {
      char *src = join(dir, up[k]);
      upstream[k] = src;
      rels[k] = up[k];
    }
    bfmt(&outdir, "%s/%s", root.p, V->prefix);
    outdir_s = outdir.p;
    bfmt(&marker, "/* %s%s as %s, generated: do not edit */", VENDOR_MARK, V->dir, V->prefix);
    marker_s = marker.p;
    for (k = 0; k < nsrc; k++) {
      char *target = join(outdir_s, up[k]);
      if (path_exists(target) && !vendor_marked(target)) {
        fprintf(stderr,
                "automod: %s is yours, not a vendored copy; move it, or change the prefix of %s\n",
                target, V->dir);
        automod_bail();
      }
      free(target);
    }
    rn_modules_only = vendor_modules_mode(V->prefix);
    rn_package(V->prefix, upstream, rels, nsrc, outdir_s, marker_s);
    rn_modules_only = 0;
    {
      /* the package's folder, so the editor can send a definition back to the package */
      Buf fp = {0}, fb = {0};
      char *origin = abs_path(confdir, V->dir);
      char *norm = normpath(origin);
      bfmt(&fp, "%s/from", outdir_s);
      bfmt(&fb, "%s\n", norm);
      write_str(fp.p, &fb);
      free(fp.p);
      free(fb.p);
      free(origin);
      free(norm);
    }
    vendor_remove_stale(outdir_s, up, nsrc);
    for (k = 0; k < nsrc; k++) {
      if (strlen(up[k]) > 2 && !strcmp(up[k] + strlen(up[k]) - 2, ".c")) {
        char *copy = join(outdir_s, up[k]);
        PUSH(vc->path, vc->np, vc->cp, copy);
        PUSH(vc->pkg, vc->nk, vc->ck, xstrdup(V->prefix));
      }
      free((char *)upstream[k]);
    }
    free(upstream);
    free(rels);
    for (k = 0; k < nsrc; k++)
      free(up[k]);
    free(up);
    free_names(names, n);
    free(dir);
    free(outdir.p);
    free(marker.p);
    PUSH(prefixes, nprefix, cprefix, xstrdup(V->prefix));
  }
  /* a folder for a prefix the config no longer names: its copies go, and so does its map */
  {
    char **subs = dir_names(root.p, &n);
    for (i = 0; i < n; i++) {
      Buf sub = {0};
      char **files;
      size_t nf, j;
      if (vendor_in(prefixes, nprefix, subs[i]))
        continue;
      bfmt(&sub, "%s/%s", root.p, subs[i]);
      files = dir_names(sub.p, &nf);
      for (j = 0; j < nf; j++) {
        Buf f = {0};
        bfmt(&f, "%s/%s", sub.p, files[j]);
        if (vendor_is_src(files[j]) && vendor_marked(f.p)) {
          remove(f.p);
          /* the copies are gone, so the map and the origin that described them go too */
          Buf map = {0}, from = {0};
          bfmt(&map, "%s/rename.map", sub.p);
          remove(map.p);
          bfmt(&from, "%s/from", sub.p);
          remove(from.p);
          free(map.p);
          free(from.p);
        }
        free(f.p);
      }
      free_names(files, nf);
      free(sub.p);
    }
    free_names(subs, n);
  }
  for (i = 0; i < nprefix; i++)
    free(prefixes[i]);
  free(prefixes);
  free(root.p);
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
  if (!strcmp(cmd, "rename"))
    return rename_main(argc, argv);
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
    out = normpath(out ? out : "mod.h");
    sl = strrchr(out, '/');
    g_hub = sl ? sl + 1 : out;
  } else if (!out)
    out = AUTO_DIR;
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
    /* the project's own modules can't carry a vendored prefix: the copies' names would clash.
     * With no vendor lines, this still removes the copies of a prefix that was dropped. */
    VCopies vc = {0};
    size_t j;
    for (k = 0; k < n; k++)
      if (ms[k].modname && vendor_clash(ms[k].modname)) {
        fprintf(stderr, "automod: module %s has the prefix of vendor %s: rename the module\n",
                ms[k].modname, vendor_clash(ms[k].modname));
        automod_bail();
      }
    vendor_refresh(".", &vc);
    for (j = 0; j < vc.np; j++) {
      Mod m = load(vc.path[j], nroot);
      m.pkg = xstrdup(vc.pkg[j]);
      PUSH(ms, n, c, m);
    }
    vcopies_free(&vc);
  }
  if (!strcmp(cmd, "hub")) {
    char *gd = source_dir(AUTO_DIR);
#if !defined(_WIN32)
    types_pass(AUTO_DIR);
#endif
    split_members(&ms, &n, &c, nroot, out);
    {
      Buf ud = {0};
      if (*nroot)
        bfmt(&ud, "%s/%s/units", nroot, AUTO_DIR);
      else
        bfmt(&ud, "%s/units", AUTO_DIR);
      prune_units(ud.p, ms, n);
      free(ud.p);
    }
    for (k = 0; k < n; k++)
      pkg_expand(&ms[k], ms, n);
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
    run_hub(ms, n, out, AUTO_DIR);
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
        size_t j, x, nv;
        const char **vis = visible_names(ms, n, m, &nv);
        for (j = 0; j < n; j++) {
          int want = ms[j].modname && !strcmp(ms[j].modname, m->modname);
          for (x = 0; x < nv && ms[j].modname && !want; x++)
            want = !strcmp(ms[j].modname, vis[x]);
          if (want && !seen[j]) {
            seen[j] = 1;
            q[qt++] = j;
          }
        }
        free(vis);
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
