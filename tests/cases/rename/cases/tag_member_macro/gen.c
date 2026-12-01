struct heap {
  int x;
};
#define NODE void *heap[3];
struct node {
  NODE
};

int main(void) {
  struct heap *p = 0;
  struct node n;
  n.heap[0] = 0;
  return (p == 0 && n.heap[0] == 0) ? 0 : 1;
}
