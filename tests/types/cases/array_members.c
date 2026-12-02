struct s { unsigned lit[4]; const char name[3]; };
int f(const struct s *q, struct s *w, int i) {
  return q->lit[i] + w->lit[i] + q->name[0] + (int)sizeof(q->lit);
}
