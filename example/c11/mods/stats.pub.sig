#ifdef __cplusplus
extern "C" {
#endif
struct Histo;
typedef struct Histo Histo;
#if !CMOD_EQ(module, stats)
#define AUTOMOD_OK_STATS_0 1
#line 6 "example/c11/stats.c"
struct Histo { Counter bins[3]; Vec2 origin; };
#endif
/* example/c11/stats.c */
#line 15 "example/c11/stats.c"
void histo_init(Histo *h, Vec2 origin);
#line 22 "example/c11/stats.c"
void histo_add(Histo *h, Vec2 v);
#line 26 "example/c11/stats.c"
long long histo_total(const Histo *h);
#ifdef __cplusplus
}
#endif
