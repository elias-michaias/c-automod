#include <stdio.h>
#define DEFINE_SVC(name) \
  typedef struct Svc_##name##Rec_ Svc_##name##Rec; \
  struct Svc_##name##Rec_

DEFINE_SVC( Props )
{
  int (*get)(void);
};

static int seven(void) { return 7; }

int main(void) {
  Svc_PropsRec s = { seven };
  printf("%d\n", s.get());
  return 0;
}
