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

# example/c11: --typedefs=c11, the header repeats identical typedefs, which C11
# allows. Built as C99 without -Wpedantic, the way a user would opt in.
test-c11: automod
	./automod hub --typedefs=c11 -o example/c11/mod.h $(C11_SRCS)
	for f in $(C11_SRCS); do $(CC) -std=c99 -Wall -Wextra -Werror -O2 -Iexample/c11 -c $$f -o $${f%.c}.o || exit 1; done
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

# These must be rejected.
test-negative: automod
	./automod hub -o example/c99/mod.h $(C99_SRCS)
	! ./automod hub -o /tmp/automod-neg.h tests/aggregate_typedef.c 2>/dev/null
	! ./automod hub -o /tmp/automod-neg.h tests/fnptr_signature.c 2>/dev/null
	! ./automod hub --typedefs=forbid -o /tmp/automod-neg.h $(C99_SRCS) 2>/dev/null
	rm -rf /tmp/automod-nofid && mkdir -p /tmp/automod-nofid && cp example/c99/*.c /tmp/automod-nofid/
	sed -i '/#define fileid/d' /tmp/automod-nofid/geom_pt.c
	./automod hub -o /tmp/automod-nofid/mod.h $(addprefix /tmp/automod-nofid/,$(EX_FILES))
	! $(CC) -std=c99 -I/tmp/automod-nofid -c /tmp/automod-nofid/geom_seg.c -o /dev/null 2>/dev/null
	rm -rf /tmp/automod-priv && mkdir -p /tmp/automod-priv && cp example/c99/*.c /tmp/automod-priv/
	echo 'int leaked(void) { return VEC2_SECRET; }' >> /tmp/automod-priv/app.c
	./automod hub -o /tmp/automod-priv/mod.h $(addprefix /tmp/automod-priv/,$(EX_FILES))
	! $(CC) -std=c99 -I/tmp/automod-priv -c /tmp/automod-priv/app.c -o /dev/null 2>/dev/null

# Parametric modules: vec(T) is instantiated twice. The instances are written next to
# the header, and the build compiles them like any other module.
test-param: automod
	./automod hub -o example/param/mod.h $(addprefix example/param/,vec.c app.c run.c)
	cd example/param && for f in app.c run.c vec_int.c vec_const_char_ptr.c; do $(CC) -std=c99 -Wpedantic -Wall -Wextra -Werror -I. -c $$f -o $${f%.c}.o || exit 1; done
	cd example/param && $(CC) -o app_demo run.o app.o vec_int.o vec_const_char_ptr.o
	test "$$(./example/param/app_demo)" = 3
	rm -f example/param/*.o example/param/app_demo

# Each of these must be rejected.
test-param-negative: automod
	rm -rf /tmp/automod-pneg && mkdir -p /tmp/automod-pneg
	cd tests/param && ! ../../automod hub -o /tmp/automod-pneg/mod.h badtpl.c 2>/dev/null
	cd tests/param && ! ../../automod hub -o /tmp/automod-pneg/mod.h tpl.c arity.c 2>/dev/null
	cd tests/param && ! ../../automod hub -o /tmp/automod-pneg/mod.h tpl.c unknown.c 2>/dev/null
	cd tests/param && ! ../../automod hub -o /tmp/automod-pneg/mod.h tpl.c paren_import.c 2>/dev/null
	cd tests/param && ! ../../automod hub -o /tmp/automod-pneg/mod.h tpl.c twolines.c 2>/dev/null
	cd tests/param && ! ../../automod hub -o /tmp/automod-pneg/mod.h tpl.c collide.c 2>/dev/null
	cd tests/param && ! ../../automod gen -o /tmp/automod-pneg tpl.c 2>/dev/null

# automod.conf in the current directory sets typedefs and out; command-line options win.
test-conf: automod
	rm -rf /tmp/automod-conf && mkdir -p /tmp/automod-conf && cp example/c11/counter.c /tmp/automod-conf/
	printf 'out=gen/mod.h\ntypedefs=forbid\n' > /tmp/automod-conf/automod.conf
	cd /tmp/automod-conf && ! $(CURDIR)/automod hub counter.c 2>/dev/null
	cd /tmp/automod-conf && $(CURDIR)/automod hub --typedefs=c11 counter.c && test -f gen/mod.h

check: test test-c11 test-cpp test-negative test-lsp test-conf test-param test-param-negative test-lsp-param

clean:
	rm -rf automod /tmp/automod-nofid /tmp/automod-cpp /tmp/automod-priv /tmp/automod-lsp /tmp/automod-conf /tmp/automod-pneg example/param/mod.h example/param/mod.h.symbols example/param/deps.mk example/param/mods example/param/vec_int.c example/param/vec_const_char_ptr.c example/c99/app example/c11/app example/c99/*.o example/c11/*.o example/c99/mod.h example/c11/mod.h example/c99/mods example/c11/mods example/c99/deps.mk example/c11/deps.mk

.PHONY: all test test-c11 test-cpp test-lsp test-lsp-param test-negative test-conf test-param test-param-negative check clean
