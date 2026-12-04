struct s { int a; int :32; int :3, b; unsigned :0; };
int f(struct s *p) { return p->a; }
