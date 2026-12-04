#define SWAP16(v) ({ unsigned short _x = (unsigned short) (v); (unsigned short) ((_x << 8) | (_x >> 8)); })
#define COUNT_TO(n) ({ int _c = 0; for (int _i = 0; _i < (n); _i++) _c++; _c; })
