struct g { int a; };
extern int ga(int m, struct g *__list[restrict], int e);
int ga(int m, struct g *__list[restrict], int e) { return __list[0]->a + m + e; }
int h(int *const q[const 3]) { return q[0][0]; }
