#ifdef __cplusplus
extern "C" {
#endif
struct Counter;
typedef struct Counter Counter;
#if !CMOD_EQ(module, counter)
#define AUTOMOD_OK_COUNTER_0 1
#line 4 "example/c99/counter.c"
typedef unsigned int u32;
#endif
#if !CMOD_EQ(module, counter)
#define AUTOMOD_OK_COUNTER_1 1
#line 7 "example/c99/counter.c"
struct Counter { union { char bytes[24]; long long align_ll; double align_d; void *align_p; } opaque; };
#endif
/* example/c99/counter.c */
#line 30 "example/c99/counter.c"
void counter_init(Counter *c, unsigned int step);
#line 37 "example/c99/counter.c"
void counter_tick(Counter *c);
#line 43 "example/c99/counter.c"
long long counter_total(const Counter *c);
#line 47 "example/c99/counter.c"
int counter_count(const Counter *c);
#ifdef __cplusplus
}
#endif
