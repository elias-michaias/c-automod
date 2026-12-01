#include <stdio.h>
struct blk { int start; int end; };
#define GET(p) ((p)->PSEND)
#define PSEND end
int f(struct blk *b) { return GET(b); }
#undef PSEND

int main(void) {
  struct blk b = {1, 2};
  printf("%d\n", f(&b));
  return 0;
}
