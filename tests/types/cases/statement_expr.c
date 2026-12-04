#include <assert.h>
#include <stddef.h>
int f(int *ctx, int n) {
  int r = ({ int t = n; t + 1; });
  assert(ctx != NULL);
  ({ n = 3; });
  int q = (({ char c = 'a'; c; }));
  __extension__ ({ if (n) r = 2; else r = 3; });
  return r + q + (int)({ double d = 1; d; });
}
