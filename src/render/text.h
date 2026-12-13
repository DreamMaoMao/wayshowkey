#ifndef WAYSHOWKEY_TEXT_H
#define WAYSHOWKEY_TEXT_H

#include <cairo/cairo.h>
#include <stdint.h>

struct wayshowkey_keypress;
struct wayshowkey_state;

void wayshowkey_text_measure_key(const char *font,
								 struct wayshowkey_keypress *key);
int wayshowkey_text_height(cairo_t *cairo, const char *font);
void wayshowkey_text_draw_keys(cairo_t *cairo, struct wayshowkey_state *state,
							   int scale, uint32_t *width, uint32_t *height);
void wayshowkey_text_shutdown(void);

#endif
