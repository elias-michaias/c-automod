#include <glib.h>
#include <glib-object.h>

typedef struct { int hits; } Counter;

static void count_up (Counter *c, int n)
{
  g_atomic_int_add (&c->hits, n);
}

int main (void)
{
  Counter c = { 0 };
  GString *s = g_string_new ("hello");
  gchar *copy = g_strdup (s->str);
  gboolean ok = G_LIKELY (copy != NULL);
  count_up (&c, (int) g_strv_length (NULL));
  g_assert (ok);
  g_string_free (s, TRUE);
  g_free (copy);
  return c.hits;
}
