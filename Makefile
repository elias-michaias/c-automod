CC ?= cc
CFLAGS ?= -std=c99 -Wpedantic -Wall -Wextra -Werror -O2

all: automod

# BUILTINS=1 (the default) includes the table of clang's builtin declarations, which the type analyzer reads for
# calls to them. BUILTINS=0 leaves it out: a smaller binary, which can't type those calls.
BUILTINS ?= 1
BUILTIN_DEFS = $(if $(filter 1,$(BUILTINS)),-DAUTOMOD_BUILTINS)

automod: automod.c profile.h
	$(CC) $(CFLAGS) $(BUILTIN_DEFS) -o $@ automod.c

# every test: the projects in tests/cases, and the language server's in tests/lsp (tests/run.py)
check: automod
	CC=$(CC) python3 tests/run.py
	bash tests/cpp/run.sh

clean:
	rm -rf automod tests/cases/*/mod.h tests/cases/*/mod.h.symbols tests/cases/*/.automod

.PHONY: all check clean
