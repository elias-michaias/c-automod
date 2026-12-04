#ifndef WIDTH
#error WIDTH is needed
#endif
#ifdef FLAG
int flagged = 1;
#else
int flagged = 0;
#endif
int answer = 42;
const char *name = "NAME";
int width = WIDTH;
int value(void) { return NAME + width + flagged; }
