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
struct Pt {
  int x;
  int y;
};
#endif
#if !CMOD_EQ(fileid, geom_pt_c) && AUTOMOD_OK_GEOM_0
#define AUTOMOD_OK_GEOM_1 1
struct PtNode {
  PtNode *next;
  Pt pt;
};
#endif
#if !CMOD_EQ(module, geom) && AUTOMOD_OK_GEOM_0
#define AUTOMOD_OK_GEOM_2 1
struct Segment {
  Pt a;
  Pt b;
};
#endif
/* example/c11/geom_pt.c */
Pt pt_from_vec(Vec2 v);
int pt_manhattan(Pt p);
int pt_manhattan_p(const Pt *p);
/* example/c11/geom_seg.c */
int seg_len1(const struct Segment *s);
#ifdef __cplusplus
}
#endif
