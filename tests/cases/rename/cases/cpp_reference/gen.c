struct Pt { int x; };

int get_x(struct Pt p) { return p.x; }

#ifdef __cplusplus
struct Holder {
  Pt pt;
  int get() { return get_x(pt); }
};
#endif

int main(void) {
  struct Pt p = {7};
  return get_x(p) - 7;
}
