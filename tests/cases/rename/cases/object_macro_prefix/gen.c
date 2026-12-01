#include <stdio.h>
#ifdef __cplusplus
#define BEGIN_HDR extern "C" {
#else
#define BEGIN_HDR
#endif

BEGIN_HDR
enum { ONE = 1, TWO = 2 };

int main(void) {
  printf("%d\n", TWO + ONE);
  return 0;
}
