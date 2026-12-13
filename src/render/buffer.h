#ifndef WAYSHOWKEY_BUFFER_H
#define WAYSHOWKEY_BUFFER_H

#include <cairo/cairo.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <wayland-client.h>

struct wayshowkey_pool_buffer {
	struct wl_buffer *buffer;
	cairo_surface_t *surface;
	cairo_t *cairo;
	void *data;
	size_t size;
	int width;
	int height;
};

bool wayshowkey_buffer_create(struct wl_shm *shm,
							  struct wayshowkey_pool_buffer *buffer, int width,
							  int height, uint32_t format);
void wayshowkey_buffer_destroy(struct wayshowkey_pool_buffer *buffer);

#endif
