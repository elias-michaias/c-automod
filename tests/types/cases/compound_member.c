typedef struct { unsigned char r, g; } C;
#define WH ((C){ 255, 255 })
int f(C *p, int i) { return (p[i].r == WH.r) && (p[i].g == (C){1,2}.g); }
