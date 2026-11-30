#define module bad
#include "module.h"

typedef void (*callback)(int);

void register_callback(callback cb) {
    (void)cb;
}
