#include <stddef.h>
#include <assert.h>
typedef void (*hook_t)(int *L, int *ar);
struct L { hook_t hook; int *errorJmp; };
#define CHECK(c) assert(c)
int f(struct L *L) {
  L->hook = NULL;
  L->errorJmp = NULL;
  CHECK(L->hook == NULL);
  return 0;
}
