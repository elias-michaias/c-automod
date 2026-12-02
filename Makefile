CC ?= cc
CFLAGS ?= -std=c99 -Wpedantic -Wall -Wextra -Werror -O2

all: automod

# the hub runs the type analyzer, types/decls.c, on the preprocessed files; AUTOMOD_HUB leaves out its main
automod: automod.c types/decls.c
	$(CC) $(CFLAGS) -DAUTOMOD_HUB -o $@ automod.c types/decls.c

# every test: the projects in tests/cases, and the language server's in tests/lsp (tests/run.py)
check: automod
	CC=$(CC) python3 tests/run.py

clean:
	rm -rf automod tests/cases/*/mod.h tests/cases/*/mod.h.symbols tests/cases/*/.automod

.PHONY: all check clean
