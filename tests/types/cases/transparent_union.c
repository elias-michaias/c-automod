#include <stddef.h>
typedef union { struct sockaddr_a *__a; struct sockaddr_b *__restrict __b; void *__c; } ARG __attribute__((__transparent_union__));
union TU { int *ip; long *lp; } __attribute__((transparent_union));
struct sockaddr_a { int x; };
struct sockaddr_b { int y; };
int take(ARG a, int n);
int use(union TU u);
int f(struct sockaddr_a *pa, struct sockaddr_b *pb, int *ip, long *lp) {
  return take(pa, 1) + take(pb, 2) + take(NULL, 3) + use(ip) + use(lp);
}
