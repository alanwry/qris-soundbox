#ifndef ENV_INFO_H
#define ENV_INFO_H

#include <stddef.h>

void env_info_loop();
void env_info_request_refresh();
bool env_info_consume_updated();
void get_env_location(char* out, size_t out_len);
void get_env_temp(char* out, size_t out_len);

#endif
