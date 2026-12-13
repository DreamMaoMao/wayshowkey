#ifndef WAYSHOWKEY_DISPLAY_H
#define WAYSHOWKEY_DISPLAY_H

#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#include <stdint.h>
#include <wayland-client.h>

struct wayshowkey_output {
	struct wl_output *output;
	int scale;
	int width;
	int height;
	enum wl_output_subpixel subpixel;
	struct wayshowkey_output *next;
};

struct wayshowkey_state;

int wayshowkey_display_init(struct wayshowkey_state *state);
int wayshowkey_display_create_surfaces(struct wayshowkey_state *state);
int wayshowkey_display_get_fd(const struct wayshowkey_state *state);
void wayshowkey_display_destroy(struct wayshowkey_state *state);

#endif
