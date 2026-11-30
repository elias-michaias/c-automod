CC ?= cc
CFLAGS ?= -std=c99 -Wpedantic -Wall -Wextra -Werror -O2

EX_FILES = vec.c geom_seg.c geom_pt.c math_a.c math_b.c counter.c stats.c app.c main.c
C99_SRCS = $(addprefix example/c99/,$(EX_FILES))
C11_SRCS = $(addprefix example/c11/,$(EX_FILES))

all: automod

automod: automod.c
	$(CC) $(CFLAGS) -o $@ automod.c

# example/c99: default --typedefs=expand, strict C99 with -Wpedantic.
test: automod
	./automod hub -o example/c99/module.h $(C99_SRCS)
	for f in $(C99_SRCS); do $(CC) $(CFLAGS) -Iexample/c99 -c $$f -o $${f%.c}.o || exit 1; done
	$(CC) -o example/c99/app $(C99_SRCS:.c=.o)
	./example/c99/app
	rm -f $(C99_SRCS:.c=.o) example/c99/app

# example/c11: --typedefs=c11, the header repeats identical typedefs, which C11
# allows. Built as C99 without -Wpedantic, the way a user would opt in.
test-c11: automod
	./automod hub --typedefs=c11 -o example/c11/module.h $(C11_SRCS)
	for f in $(C11_SRCS); do $(CC) -std=c99 -Wall -Wextra -Werror -O2 -Iexample/c11 -c $$f -o $${f%.c}.o || exit 1; done
	$(CC) -o example/c11/app $(C11_SRCS:.c=.o)
	./example/c11/app
	rm -f $(C11_SRCS:.c=.o) example/c11/app

# These must be rejected.
test-negative: automod
	./automod hub -o example/c99/module.h $(C99_SRCS)
	! ./automod hub -o /tmp/automod-neg.h tests/aggregate_typedef.c 2>/dev/null
	! ./automod hub -o /tmp/automod-neg.h tests/fnptr_signature.c 2>/dev/null
	! ./automod hub --typedefs=forbid -o /tmp/automod-neg.h $(C99_SRCS) 2>/dev/null
	rm -rf /tmp/automod-nofid && mkdir -p /tmp/automod-nofid && cp example/c99/*.c /tmp/automod-nofid/
	sed -i '/#define fileid/d' /tmp/automod-nofid/geom_pt.c
	./automod hub -o /tmp/automod-nofid/module.h $(addprefix /tmp/automod-nofid/,$(EX_FILES))
	! $(CC) -std=c99 -I/tmp/automod-nofid -c /tmp/automod-nofid/geom_seg.c -o /dev/null 2>/dev/null

check: test test-c11 test-negative

clean:
	rm -rf automod /tmp/automod-nofid example/c99/app example/c11/app example/c99/*.o example/c11/*.o example/c99/module.h example/c11/module.h example/c99/mods example/c11/mods example/c99/deps.mk example/c11/deps.mk

.PHONY: all test test-c11 test-negative check clean
