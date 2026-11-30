void release_it(int *p) { *p = *p + 1; }
int use_c(void) {
  int x __attribute__((cleanup(release_it))) = 4;
  return 0;
}
int total(void) { use_c(); return 6; }
