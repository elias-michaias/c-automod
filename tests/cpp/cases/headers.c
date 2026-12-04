#include <stdint.h>
#include <assert.h>
#include <stddef.h>

#define CHECK(c) assert(c)

#if defined __has_attribute && __has_attribute(__always_inline__)
#define ALWAYS __attribute__((__always_inline__)) static inline
#else
#define ALWAYS static
#endif

#if __has_include(<stdint.h>) && !__has_include(<no_such_header.h>)
#define HAVE_STDINT 1
#else
#define HAVE_STDINT 0
#endif

ALWAYS int twice(int x) { return 2 * x; }

int64_t wide(uint8_t b) { return (int64_t) b << 40; }

int f(int *p, const char *s)
{
  CHECK(p != NULL);
  assert(s != NULL);
  int line = __LINE__;
  const char *file = __FILE__;
  return twice(*p) + line + (int) wide(3) + (file[0] != 0) + (s[0] == 'x') + HAVE_STDINT;
}
