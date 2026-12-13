#include "buffer.h"
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static int create_shm_file(void) {
	char name[] = "/tmp/wayshowkey-XXXXXX";
	int fd = mkstemp(name);
	if (fd < 0)
		return -1;
	unlink(name);
	return fd;
}

bool wayshowkey_buffer_create(struct wl_shm *shm,
							  struct wayshowkey_pool_buffer *buffer, int width,
							  int height, uint32_t format) {
	int stride = width * 4;
	int size = stride * height;
	int fd = create_shm_file();
	if (fd < 0)
		return false;
	if (ftruncate(fd, size) < 0) {
		close(fd);
		return false;
	}
	void *data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (data == MAP_FAILED) {
		close(fd);
		return false;
	}

	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
	buffer->buffer =
		wl_shm_pool_create_buffer(pool, 0, width, height, stride, format);
	wl_shm_pool_destroy(pool);
	close(fd);

	buffer->data = data;
	buffer->size = size;
	buffer->width = width;
	buffer->height = height;
	buffer->surface = cairo_image_surface_create_for_data(
		data, CAIRO_FORMAT_ARGB32, width, height, stride);
	buffer->cairo = cairo_create(buffer->surface);
	return true;
}

void wayshowkey_buffer_destroy(struct wayshowkey_pool_buffer *buffer) {
	if (buffer->cairo)
		cairo_destroy(buffer->cairo);
	if (buffer->surface)
		cairo_surface_destroy(buffer->surface);
	if (buffer->buffer)
		wl_buffer_destroy(buffer->buffer);
	if (buffer->data)
		munmap(buffer->data, buffer->size);
	memset(buffer, 0, sizeof(*buffer));
}
