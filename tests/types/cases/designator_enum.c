enum { A_ = 2, B_ };
int f(void) {
  int arr[6] = {[A_] = 5, [B_ + 1] = 7, 9};
  return arr[0];
}
