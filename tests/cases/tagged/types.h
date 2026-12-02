#ifndef TYPES_H
#define TYPES_H
/* the error of parsing: each code is a value the checks name */
enum parse_error { PARSE_EMPTY = 10, PARSE_BAD_CHAR = 20, PARSE_ZERO = 30 };
typedef enum parse_error parse_err_t;
#endif
