#define module app
#define import (option, result, user)
#include "mod.h"

int app_run(void) {
    user(option) a = {0};
    user(result) b = {0};
    user_fill_option(&a, option_some_int(7));
    user_fill_result(&b, result_ok_int(5));
    return user_get_option(&a).value + user_get_result(&b).value;
}
