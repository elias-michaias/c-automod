#define module bad
#include "mod.h"

typedef void (*callback)(int);

void register_callback(callback cb) {
    (void)cb;
}
