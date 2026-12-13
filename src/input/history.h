#ifndef WAYSHOWKEY_HISTORY_H
#define WAYSHOWKEY_HISTORY_H

#include <stdbool.h>

struct wayshowkey_state;
struct wayshowkey_keypress;

void wayshowkey_history_append(struct wayshowkey_state *state,
							   struct wayshowkey_keypress *key);
void wayshowkey_history_delete_tail(struct wayshowkey_state *state, int count);
int wayshowkey_history_append_repetition(struct wayshowkey_state *state,
										 int count);
void wayshowkey_history_clear(struct wayshowkey_state *state);
bool wayshowkey_history_trim(struct wayshowkey_state *state, int max_width);

#endif
