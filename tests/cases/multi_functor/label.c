#define module Label: Showable
#include <stdio.h>
typedef int Label_t;
int Label_show(const Label_t *x, char *buf, int n) { return snprintf(buf, (size_t)n, "#%d", *x); }
