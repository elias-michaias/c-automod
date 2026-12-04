#include <stdarg.h>
enum mode { M_A, M_B };
void g(enum mode m, ...) {
  va_list ap;
  va_start(ap, m);
  va_end(ap);
}
