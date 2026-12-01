#include <stdio.h>
#define DEFINE_SERVICE(name) \
  typedef struct Svc_##name##Rec_ Svc_##name##Rec; \
  struct Svc_##name##Rec_

DEFINE_SERVICE(BDF)
{
  int (*get)(void);
  int (*set)(int);
};

static int twice(int v) { return 2 * v; }
static int seven(void) { return 7; }

int main(void) {
  Svc_BDFRec s = {seven, twice};
  printf("%d\n", s.set(s.get()));
  return 0;
}
