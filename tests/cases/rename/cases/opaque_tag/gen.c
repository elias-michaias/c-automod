struct Opaque;
typedef struct Opaque Opaque;

struct Opaque { int value; };

Opaque make(int v) { Opaque o; o.value = v; return o; }
int read(Opaque o) { return o.value; }

int main(void) { return read(make(5)) - 5; }
