CC ?= cc
CFLAGS ?= -std=c99 -Wpedantic -Wall -Wextra -Werror -O2

EX_SRCS = example/vec.c example/geom_seg.c example/geom_pt.c example/math_a.c \
          example/math_b.c example/counter.c example/stats.c example/app.c example/main.c
EX_OBJS = $(EX_SRCS:.c=.o)

all: automod

automod: automod.c
	$(CC) $(CFLAGS) -o $@ automod.c

# Default --typedefs=expand: strict C99 with -Wpedantic.
test: automod
	./automod hub -o example/module.h $(EX_SRCS)
	for f in $(EX_SRCS); do $(CC) $(CFLAGS) -Iexample -c $$f -o $${f%.c}.o || exit 1; done
	$(CC) -o example/app $(EX_OBJS)
	./example/app
	rm -f $(EX_OBJS) example/app

# --typedefs=c11: the header repeats identical typedefs, which C11 allows. Built
# as C99 without -Wpedantic, the way a user would opt in.
test-c11: automod
	./automod hub --typedefs=c11 -o example/module.h $(EX_SRCS)
	for f in $(EX_SRCS); do $(CC) -std=c99 -Wall -Wextra -Werror -O2 -Iexample -c $$f -o $${f%.c}.o || exit 1; done
	$(CC) -o example/app $(EX_OBJS)
	./example/app
	rm -f $(EX_OBJS) example/app

# These must be rejected.
test-negative: automod
	./automod hub -o example/module.h $(EX_SRCS)
	! ./automod hub -o /tmp/automod-neg.h tests/aggregate_typedef.c 2>/dev/null
	! ./automod hub -o /tmp/automod-neg.h tests/fnptr_signature.c 2>/dev/null
	! ./automod hub --typedefs=forbid -o /tmp/automod-neg.h $(EX_SRCS) 2>/dev/null
	rm -rf /tmp/automod-nofid && mkdir -p /tmp/automod-nofid && cp example/*.c /tmp/automod-nofid/
	sed -i '/#define fileid/d' /tmp/automod-nofid/geom_pt.c
	./automod hub -o /tmp/automod-nofid/module.h $(addprefix /tmp/automod-nofid/,$(notdir $(EX_SRCS)))
	! $(CC) -std=c99 -I/tmp/automod-nofid -c /tmp/automod-nofid/geom_seg.c -o /dev/null 2>/dev/null

check: test test-c11 test-negative

clean:
	rm -rf automod example/app $(EX_OBJS) example/mods example/deps.mk /tmp/automod-nofid

.PHONY: all test test-c11 test-negative check clean
