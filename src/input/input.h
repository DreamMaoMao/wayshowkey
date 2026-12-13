#ifndef WAYSHOWKEY_INPUT_H
#define WAYSHOWKEY_INPUT_H

struct libinput_event;
struct wayshowkey_state;

void wayshowkey_input_handle_event(struct wayshowkey_state *state,
								   struct libinput_event *event);

#endif
