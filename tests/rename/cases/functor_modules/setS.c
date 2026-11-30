struct SetS_t;
struct SetS_elem;
#define signature SetS
typedef struct SetS_t SetS_t;
typedef struct SetS_elem SetS_elem;
int SetS_insert(SetS_t *s, SetS_elem x);
int SetS_size(const SetS_t *s);
