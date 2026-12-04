#if defined(__unix__) || defined(__linux__) || defined(__APPLE__) || defined(_WIN32)
#define _XTYPEDEF_Thing
#endif

typedef struct Thing { int value; } Thing;

#ifdef _XTYPEDEF_Thing
int read_thing(Thing *t) { return t->value; }
#else
int read_thing(Thing *t) { return -1; }
#endif

int main(void) { Thing t; t.value = 7; return read_thing(&t) - 7; }
