enum { OP_ADD, OP_EXTRAARG };
#define CASE(op) L_##op:

int run(int op) {
  if (op == OP_ADD)
    return 1;
  goto L_OP_EXTRAARG;
  CASE(OP_EXTRAARG)
  return 7;
}

int main(void) {
  return run(OP_EXTRAARG) - 7;
}
