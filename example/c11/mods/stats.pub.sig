#ifdef __cplusplus
extern "C" {
#endif
struct Histo;
typedef struct Histo Histo;
#if !CMOD_EQ(module, stats)
#define AUTOMOD_OK_STATS_0 1
struct Histo {
    Counter bins[3];
    Vec2 origin;
};
#endif
/* example/c11/stats.c */
void histo_init(Histo *h, Vec2 origin);
void histo_add(Histo *h, Vec2 v);
long long histo_total(const Histo *h);
#ifdef __cplusplus
}
#endif
