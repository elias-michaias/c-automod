#ifdef __cplusplus
extern "C" {
#endif
struct Pt;
struct PtNode;
struct Segment;
typedef struct Pt Pt;
typedef struct PtNode PtNode;
typedef struct Segment Segment;
#if !CMOD_EQ(fileid, geom_pt_c)
#define AUTOMOD_OK_GEOM_0 1
#line 6 "example/c11/geom_pt.c"
struct Pt { int x; int y; };
#endif
#if !CMOD_EQ(fileid, geom_pt_c) && AUTOMOD_OK_GEOM_0
#define AUTOMOD_OK_GEOM_1 1
#line 11 "example/c11/geom_pt.c"
struct PtNode { PtNode *next; Pt pt; };
#endif
#if !CMOD_EQ(module, geom) && AUTOMOD_OK_GEOM_0
#define AUTOMOD_OK_GEOM_2 1
#line 7 "example/c11/geom_seg.c"
struct Segment { Pt a; Pt b; };
#endif
/* example/c11/geom_pt.c */
#line 16 "example/c11/geom_pt.c"
Pt pt_from_vec(Vec2 v);
#line 23 "example/c11/geom_pt.c"
int pt_manhattan(Pt p);
#line 27 "example/c11/geom_pt.c"
int pt_manhattan_p(const Pt *p);
/* example/c11/geom_seg.c */
#line 12 "example/c11/geom_seg.c"
int seg_len1(const struct Segment *s);
#ifdef __cplusplus
}
#endif
