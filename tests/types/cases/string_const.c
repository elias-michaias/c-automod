int f(void) {
  static const char v[] = "abc";
  const char w[] = "xy";
  char z[5] = "ab";
  return v[0] + w[0] + z[0];
}
