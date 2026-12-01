#define MEMBERS unsigned short freq; unsigned short code;
struct cell {
  int tag;
  MEMBERS;
};

int get(struct cell *c) {
  return c->freq + c->code;
}

int main(void) {
  struct cell c = {0, 2, 3};
  return get(&c) - 5;
}
