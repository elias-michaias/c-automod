CC ?= cc
CFLAGS ?= -std=c99 -Wpedantic -Wall -Wextra -Werror -O2

EX_FILES = vec.c geom_seg.c geom_pt.c math_a.c math_b.c counter.c stats.c mac.c app.c main.c
C99_SRCS = $(addprefix example/c99/,$(EX_FILES))
C11_SRCS = $(addprefix example/c11/,$(EX_FILES))

all: automod

automod: automod.c
	$(CC) $(CFLAGS) -o $@ automod.c

# example/c99: default --typedefs=expand, strict C99 with -Wpedantic.
test: automod
	./automod hub -o example/c99/mod.h $(C99_SRCS)
	for f in $(C99_SRCS); do $(CC) $(CFLAGS) -Iexample/c99 -c $$f -o $${f%.c}.o || exit 1; done
	$(CC) -o example/c99/app $(C99_SRCS:.c=.o)
	./example/c99/app
	rm -f $(C99_SRCS:.c=.o) example/c99/app

# example/c11: --typedefs=c11, the header repeats identical typedefs, which C11 allows.
# Built as C11 with -Wpedantic -Werror: as C99, clang rejects the repeat (see doc/language.md).
test-c11: automod
	./automod hub --typedefs=c11 -o example/c11/mod.h $(C11_SRCS)
	for f in $(C11_SRCS); do $(CC) -std=c11 -Wpedantic -Wall -Wextra -Werror -O2 -Iexample/c11 -c $$f -o $${f%.c}.o || exit 1; done
	$(CC) -o example/c11/app $(C11_SRCS:.c=.o)
	./example/c11/app
	rm -f $(C11_SRCS:.c=.o) example/c11/app

# --cpp=cc: the same example, with the system preprocessor doing the expansion.
test-cpp: automod
	rm -rf /tmp/automod-cpp && mkdir -p /tmp/automod-cpp && cp example/c99/*.c /tmp/automod-cpp/
	./automod hub --cpp=cc -o /tmp/automod-cpp/mod.h $(addprefix /tmp/automod-cpp/,$(EX_FILES))
	for f in $(addprefix /tmp/automod-cpp/,$(EX_FILES)); do $(CC) $(CFLAGS) -I/tmp/automod-cpp -c $$f -o $${f%.c}.o || exit 1; done
	$(CC) -o /tmp/automod-cpp/app $(addprefix /tmp/automod-cpp/,$(EX_FILES:.c=.o))
	/tmp/automod-cpp/app

# `automod lsp` driven by a scripted client: definitions skip mod.h, and unsaved buffers count.
test-lsp: automod
	python3 tests/lsp_check.py

# Parametric modules through the language server.
test-lsp-param: automod
	python3 tests/lsp_param_check.py

# go-to-definition for signatures, functors, dispatch, and fileid, and unsaved functor edits
test-lsp-features: automod
	python3 tests/lsp_features_check.py

# the module system's errors (signatures, functor arguments and results) as the editor's diagnostics
test-lsp-diagnostics: automod
	python3 tests/lsp_diagnostics_check.py

# clang reads a template file on its own: the comma form parses, and dispatch leaves it alone.
test-clang: automod
	sh tests/clang.sh $(CURDIR)/automod

# These must be rejected.
test-negative: automod
	./automod hub -o example/c99/mod.h $(C99_SRCS)
	! ./automod hub -o /tmp/automod-neg.h tests/aggregate_typedef.c 2>/dev/null
	! ./automod hub -o /tmp/automod-neg.h tests/fnptr_signature.c 2>/dev/null
	! ./automod hub --typedefs=forbid -o /tmp/automod-neg.h $(C99_SRCS) 2>/dev/null
	rm -rf /tmp/automod-nofid && mkdir -p /tmp/automod-nofid && cp example/c99/*.c /tmp/automod-nofid/
	grep -v '#define fileid' /tmp/automod-nofid/geom_pt.c > /tmp/automod-nofid/geom_pt.tmp && mv /tmp/automod-nofid/geom_pt.tmp /tmp/automod-nofid/geom_pt.c
	./automod hub -o /tmp/automod-nofid/mod.h $(addprefix /tmp/automod-nofid/,$(EX_FILES))
	! $(CC) -std=c99 -I/tmp/automod-nofid -c /tmp/automod-nofid/geom_seg.c -o /dev/null 2>/dev/null
	rm -rf /tmp/automod-priv && mkdir -p /tmp/automod-priv && cp example/c99/*.c /tmp/automod-priv/
	echo 'int leaked(void) { return VEC2_SECRET; }' >> /tmp/automod-priv/app.c
	./automod hub -o /tmp/automod-priv/mod.h $(addprefix /tmp/automod-priv/,$(EX_FILES))
	! $(CC) -std=c99 -I/tmp/automod-priv -c /tmp/automod-priv/app.c -o /dev/null 2>/dev/null

# Parametric modules: vec(T) is instantiated twice, and each file that uses an
# instance compiles its own copy from mod.h. The template itself is not compiled.
test-param: automod
	cd example/param && $(CURDIR)/automod hub -o mod.h vec.c app.c run.c foo.c
	cd example/param && for f in app.c run.c foo.c; do $(CC) -std=gnu11 -Wall -Wextra -Werror -I. -c $$f -o $${f%.c}.o || exit 1; done
	cd example/param && $(CC) -o app_demo run.o app.o foo.o
	test "$$(./example/param/app_demo)" = 3
	rm -f example/param/*.o example/param/app_demo

# Each of these must be rejected.
test-param-negative: automod
	rm -rf /tmp/automod-pneg && mkdir -p /tmp/automod-pneg
	cd tests/param && ! ../../automod hub -o /tmp/automod-pneg/mod.h badtpl.c 2>/dev/null
	cd tests/param && ! ../../automod hub -o /tmp/automod-pneg/mod.h tpl.c arity.c 2>/dev/null
	cd tests/param && ! ../../automod hub -o /tmp/automod-pneg/mod.h tpl.c compound.c 2>/dev/null
	cd tests/param && ! ../../automod hub -o /tmp/automod-pneg/mod.h tpl.c clash.c collide.c 2>/dev/null
	cd tests/param && ! ../../automod hub -o /tmp/automod-pneg/mod.h tpl.c oldsyntax.c 2>/dev/null
	cd tests/param && ! ../../automod hub -o /tmp/automod-pneg/mod.h tpl.c paren_import.c 2>/dev/null
	cd tests/param && ! ../../automod hub -o /tmp/automod-pneg/mod.h tpl.c noimport.c 2>/dev/null
	cd tests/param && ! ../../automod hub -o /tmp/automod-pneg/mod.h tpl.c usage.c 2>/dev/null
	cd tests/param && ! ../../automod hub -o /tmp/automod-pneg/mod.h macroname.c 2>/dev/null
	cd tests/param && ! ../../automod gen -o /tmp/automod-pneg tpl.c 2>/dev/null

# Forwarding macros under each dispatch mode, and pruning from the command line.
test-dispatch: automod
	sh tests/dispatch.sh $(CURDIR)/automod c11 -std=c11
	sh tests/dispatch.sh $(CURDIR)/automod builtin -std=gnu99
	sh tests/dispatch.sh $(CURDIR)/automod off -std=c11

test-prune: automod
	sh tests/prune.sh $(CURDIR)/automod

# fragments=off (mod.h holds the code) and fragments=on (mods/<name>.h, included by mod.h).
test-fragments: automod
	sh tests/fragments.sh $(CURDIR)/automod

# unity=on: module files compiled as unity/group<k>.c, linked into the program.
test-unity: automod
	sh tests/unity.sh $(CURDIR)/automod

# build=: make, ninja, cmake, and json build files for the same objects.
test-build: automod
	sh tests/build.sh $(CURDIR)/automod

# Static trait dispatch across files (needs C_TRAIT_H=/path/to/c-trait/trait.h).
test-trait: automod
	sh tests/trait.sh $(CURDIR)/automod

# A generic trait family (Into(T)) implemented by a template (vec(T)).
test-trait-generic: automod
	sh tests/trait_generic.sh $(CURDIR)/automod

# A trait family and a template, each with two parameters.
test-trait-multi: automod
	sh tests/trait_multi.sh $(CURDIR)/automod

# Signatures: asserted by a module, checked against what the module defines.
test-sig: automod
	sh tests/sig.sh $(CURDIR)/automod

# Functors: a module with a signature parameter, applied to a module.
test-functor: automod
	sh tests/functor.sh $(CURDIR)/automod

# automod rename: the renamer on tests/rename/cases (AST oracle, skeleton, and behavior).
test-rename: automod
	python3 tests/rename.py

# vendor=DIR as PREFIX: the hub's copies, and the language server's view of them.
test-vendor: automod
	sh tests/vendor.sh $(CURDIR)/automod
	python3 tests/vendor_lsp_check.py

# package(NAME) in import and export lists: the stamps, what an edit rebuilds, and the refusals
test-package: automod
	sh tests/package.sh $(CURDIR)/automod

# The README quick start, built and run as written.
test-quickstart: automod
	sh tests/quickstart.sh $(CURDIR)/automod

# #define export (a, b): a module passes its imports on to the modules that import it.
test-export: automod
	sh tests/export.sh $(CURDIR)/automod

# The feature benchmarks at a tiny size, so the scripts and their reports keep working.
test-bench: automod
	python3 bench/features.py --sizes 2 --repeat 1 --lsp --edits 2 --label check --json /tmp/automod-bench-check.json > /dev/null
	python3 bench/report.py /tmp/automod-bench-check.json > /dev/null
	python3 bench/rename.py --files 5,10 --repeat 1 > /dev/null

# Templates built as instance sources (templates=source in automod.conf).
test-source: automod
	sh tests/source.sh $(CURDIR)/automod

# automod.conf in the current directory sets typedefs and out; command-line options win.
test-conf: automod
	rm -rf /tmp/automod-conf && mkdir -p /tmp/automod-conf && cp example/c11/counter.c /tmp/automod-conf/
	printf 'out=gen/mod.h\ntypedefs=forbid\n' > /tmp/automod-conf/automod.conf
	cd /tmp/automod-conf && ! $(CURDIR)/automod hub counter.c 2>/dev/null
	cd /tmp/automod-conf && $(CURDIR)/automod hub --typedefs=c11 counter.c && test -f gen/mod.h

check: test test-c11 test-cpp test-negative test-lsp test-conf test-param test-param-negative test-lsp-param test-lsp-features test-lsp-diagnostics test-clang test-dispatch test-prune test-fragments test-unity test-build test-sig test-functor test-export test-quickstart test-rename test-vendor test-package test-bench test-source

clean:
	rm -rf automod /tmp/automod-nofid /tmp/automod-cpp /tmp/automod-priv /tmp/automod-lsp /tmp/automod-conf /tmp/automod-pneg example/param/mod.h example/param/mod.h.symbols example/param/deps.mk example/param/mods example/param/vec_int.c example/param/vec_cstr.c example/c99/app example/c11/app example/c99/*.o example/c11/*.o example/c99/mod.h example/c11/mod.h example/c99/mods example/c11/mods example/c99/deps.mk example/c11/deps.mk example/export/mod.h example/export/mod.h.symbols example/export/deps.mk example/export/mods example/*/stamps tests/*/stamps

.PHONY: all test test-c11 test-cpp test-lsp test-lsp-param test-negative test-conf test-param test-param-negative test-dispatch test-prune test-trait test-trait-generic test-trait-multi test-sig test-functor test-export test-quickstart test-rename test-vendor test-package test-bench test-source check clean
