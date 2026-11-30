#ifdef __cplusplus
extern "C" {
#endif
struct Counter;
typedef struct Counter Counter;
typedef unsigned int u32;
#define AUTOMOD_OK_COUNTER_0 1
#if !CMOD_EQ(module, counter)
#define AUTOMOD_OK_COUNTER_1 1
struct Counter {
    union {
        char bytes[24];
        long long align_ll;
        double align_d;
        void *align_p;
    } opaque;
};
#endif
/* example/c11/counter.c */
void counter_init(Counter *c, u32 step);
void counter_tick(Counter *c);
long long counter_total(const Counter *c);
int counter_count(const Counter *c);
#ifdef __cplusplus
}
#endif
