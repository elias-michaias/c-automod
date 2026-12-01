#include <stdio.h>
#define WRAP(x) JOIN(Box_, x)
#define JOIN(a, b) JOIN_(a, b)
#define JOIN_(a, b) a##b
#define box(name) WRAP(name)
int box(item) = 5;
int item(void) { return 6; }
int main(void) {
  printf("%d\n", Box_item + item());
  return 0;
}
