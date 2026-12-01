#define BRAID(n) crc_braid##n##_table

unsigned crc_braid2_table[2] = {1, 2};
unsigned crc_braid3_table[2] = {3, 4};

unsigned pick(int n) {
  return n == 2 ? BRAID(2)[1] : BRAID(3)[0];
}

int main(void) {
  return (int)pick(2) - 2;
}
