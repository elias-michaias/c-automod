CC ?= cc
CFLAGS ?= -std=c99 -Wpedantic -Wall -Wextra -Werror -O2

all: automod

automod: automod.c
	$(CC) $(CFLAGS) -o $@ automod.c

# every test: the projects in tests/cases, and the language server's in tests/lsp (tests/run.py)
check: automod
	CC=$(CC) python3 tests/run.py

clean:
	rm -rf automod tests/cases/*/mod.h tests/cases/*/mod.h.symbols tests/cases/*/.automod

.PHONY: all check clean
