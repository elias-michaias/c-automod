#ifdef __cplusplus
struct Cpp { int x; };
#else
struct C { int x; };
#endif

int run(void) {
  struct C c;
  c.x = 4;
  return c.x;
}

int main(void) { return run() - 4; }
