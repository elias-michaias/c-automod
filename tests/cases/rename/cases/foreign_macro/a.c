#include <stdio.h>
#define Trace() do { } while (0)

int main(void) {
  Trace();
  printf("%s\n", "ok");
  return 0;
}
