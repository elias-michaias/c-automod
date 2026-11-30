typedef int Num;
struct q { int a; };
int size_of(void) { return (int)sizeof(Num) + (int)sizeof(struct q) + (int)(Num)3; }
