#ifndef WAYSHOWKEY_MOUSE_H
#define WAYSHOWKEY_MOUSE_H

#include <cairo/cairo.h>
#include <stdint.h>

struct wayshowkey_state;

int wayshowkey_mouse_width_for_height(int height, int scale);
void wayshowkey_mouse_draw(cairo_t *cairo, struct wayshowkey_state *state,
						   int scale, uint32_t *width, uint32_t *height);

#endif
