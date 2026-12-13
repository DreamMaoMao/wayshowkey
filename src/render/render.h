#ifndef WAYSHOWKEY_RENDER_H
#define WAYSHOWKEY_RENDER_H

struct wayshowkey_state;

void wayshowkey_render_keys_frame(struct wayshowkey_state *state);
void wayshowkey_render_mouse_frame(struct wayshowkey_state *state);
void wayshowkey_render_mouse_geometry(struct wayshowkey_state *state);
void wayshowkey_render_shutdown(void);

#endif
