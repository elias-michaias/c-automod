#define module run
#define import (app)
#include "mod.h"
#include <stdio.h>

int main(void) {
    int a[32], i, n, bad = 0;
    n = app_explicit(a);
    for (i = 0; i < n; i++)
        printf("%d %d\n", i, a[i]);
#if !AUTOMOD_CONFIG_DISPATCH_OFF
    {
        int b[32];
        app_dispatch(b);
        for (i = 0; i < n; i++)
            if (a[i] != b[i]) {
                printf("mismatch %d: explicit %d, dispatch %d\n", i, a[i], b[i]);
                bad++;
            }
        printf("dispatch agrees with explicit: %s\n", bad ? "no" : "yes");
    }
#endif
    return bad;
}
