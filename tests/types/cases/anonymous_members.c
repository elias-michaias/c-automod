struct s { int a; union { long x; char c[8]; }; struct { int q; struct { double z; } in2; }; };
int f(struct s *p, struct s v, const struct s *cp) { return (int)(p->x + v.c[1] + v.q + cp->in2.z + p->in2.z) ; }
