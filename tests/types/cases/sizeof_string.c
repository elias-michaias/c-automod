char a[sizeof("abc")];
int f(void) { char buff[sizeof("\x1bLua") + sizeof("ab" "c")]; return buff[0]; }
