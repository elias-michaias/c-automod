#ifdef __cplusplus
#define HAVE_CPP
#endif

int add(int a, int b);

#ifdef HAVE_CPP
namespace cpp {
int add(int a, int b);
}
#endif

int add(int a, int b) { return a + b; }

int main(void) { return add(2, 3) - 5; }
