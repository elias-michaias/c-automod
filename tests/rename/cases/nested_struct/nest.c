struct outer { struct inner { int id; } in; int inner_count; };
int id(struct outer *o) { return o->in.id; }
int run_nest(void) { struct outer o; o.in.id = 5; o.inner_count = 1; return id(&o) + o.inner_count; }
