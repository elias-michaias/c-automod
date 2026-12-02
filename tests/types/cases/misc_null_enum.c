#include <stddef.h>
typedef enum { ST_OK = 0, ST_BAD = -2 } status;
typedef enum { FL_A = 0, FL_B = 4 } flag;
struct L { void (*hook)(int); };
status g(void *a, void (*cb)(int), int flags);
flag h(void);
int f(struct L *L, unsigned flags) {
  if (g(NULL, NULL, flags) != ST_OK) return 1;
  if (h() == FL_B) return 2;
  L->hook = NULL;
  static const char *const names[] = {"a", NULL};
  return names[0] != NULL;
}
