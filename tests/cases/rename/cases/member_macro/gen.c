struct cell {
  union bits { unsigned short freq; unsigned short code; } fc;
};
#define Freq fc.freq

int total(struct cell *c, int n) {
  int i, t = 0;
  for (i = 0; i < n; i++)
    t += c[i].Freq;
  return t;
}

int main(void) {
  struct cell c[2] = {{{3}}, {{4}}};
  return total(c, 2) - 7;
}
