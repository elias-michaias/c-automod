#define module sig
#include "mod.h"

// -- private
#define T int

struct sig(T) { T items[8]; int len; };
typedef struct sig(T) *sig_ref;

int sig_len(const sig_ref r) { return r->len; }
