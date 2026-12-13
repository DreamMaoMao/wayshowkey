#ifndef WAYSHOWKEY_KEY_NAME_H
#define WAYSHOWKEY_KEY_NAME_H

#include <stdbool.h>
#include <stddef.h>

bool wayshowkey_key_name_is_modifier(const char *name);
bool wayshowkey_key_name_is_repeat_marker(const char *name);
void wayshowkey_key_name_format(const char *name, char *formatted,
								size_t formatted_size);

#endif
