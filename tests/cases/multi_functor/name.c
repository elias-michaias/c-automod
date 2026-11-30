#define module Name: Showable
#include <stdio.h>
typedef const char *Name_t;
int Name_show(const Name_t *x, char *buf, int n) { return snprintf(buf, (size_t)n, "%s", *x); }
