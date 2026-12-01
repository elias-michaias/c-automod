#include <stdio.h>
#define lockedby
struct item { int id lockedby; int count; };
int main(void) {
  struct item it = {4, 5};
  printf("%d\n", it.id + it.count);
  return 0;
}
