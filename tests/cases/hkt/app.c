#define module app
#define import (option, result, user)
#include "mod.h"

int app_run(void) {
    user(option) a = {0};
    user(result) b = {0};
    user_option_fill(&a, option_int_some(7));
    user_result_fill(&b, result_int_ok(5));
    return user_option_get(&a).value + user_result_get(&b).value;
}
