#include "display.h"
#include "app.h"
#include "input/indicator.h"
#include "render/render.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon.h>

static uint32_t to_layer_anchor(unsigned int anchor) {
	uint32_t layer_anchor = 0;
	if (anchor & WAYSHOWKEY_ANCHOR_TOP)
		layer_anchor |= ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP;
	if (anchor & WAYSHOWKEY_ANCHOR_BOTTOM)
		layer_anchor |= ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM;
	if (anchor & WAYSHOWKEY_ANCHOR_LEFT)
		layer_anchor |= ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT;
	if (anchor & WAYSHOWKEY_ANCHOR_RIGHT)
		layer_anchor |= ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT;
	return layer_anchor;
}

static void mouse_configure(void *data, struct zwlr_layer_surface_v1 *surface,
							uint32_t serial, uint32_t width, uint32_t height) {
	struct wayshowkey_state *state = data;
	state->mouse_configured = true;
	state->mouse_width = width;
	state->mouse_height = height;
	zwlr_layer_surface_v1_ack_configure(surface, serial);
	wayshowkey_render_mouse_frame(state);
}

static void mouse_closed(void *data, struct zwlr_layer_surface_v1 *surface) {
	struct wayshowkey_state *state = data;
	state->running = false;
}

static const struct zwlr_layer_surface_v1_listener mouse_listener = {
	.configure = mouse_configure,
	.closed = mouse_closed,
};

static void keys_configure(void *data, struct zwlr_layer_surface_v1 *surface,
						   uint32_t serial, uint32_t width, uint32_t height) {
	struct wayshowkey_state *state = data;
	state->keys_configured = true;
	state->keys_width = width;
	state->keys_height = height;
	zwlr_layer_surface_v1_ack_configure(surface, serial);
	wayshowkey_render_keys_frame(state);
}

static void keys_closed(void *data, struct zwlr_layer_surface_v1 *surface) {
	/* Keep the overlay alive if only the key layer is dismissed. */
}

static const struct zwlr_layer_surface_v1_listener keys_listener = {
	.configure = keys_configure,
	.closed = keys_closed,
};

static void surface_enter(void *data, struct wl_surface *surface,
						  struct wl_output *output) {
	struct wayshowkey_state *state = data;
	struct wayshowkey_output *current = state->outputs;
	while (current && current->output != output)
		current = current->next;
	if (current)
		state->output = current;
}

static void surface_leave(void *data, struct wl_surface *surface,
						  struct wl_output *output) {}

static const struct wl_surface_listener surface_listener = {
	.enter = surface_enter,
	.leave = surface_leave,
};

static void keyboard_keymap(void *data, struct wl_keyboard *keyboard,
							uint32_t format, int32_t fd, uint32_t size) {
	struct wayshowkey_state *state = data;
	if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
		close(fd);
		return;
	}

	char *map = mmap(NULL, size, PROT_READ, MAP_SHARED, fd, 0);
	if (map == MAP_FAILED) {
		close(fd);
		fprintf(stderr, "Unable to mmap keymap: %s\n", strerror(errno));
		return;
	}
	struct xkb_keymap *keymap = xkb_keymap_new_from_string(
		state->xkb_context, map, XKB_KEYMAP_FORMAT_TEXT_V1,
		XKB_KEYMAP_COMPILE_NO_FLAGS);
	munmap(map, size);
	close(fd);
	if (!keymap)
		return;

	struct xkb_state *xkb_state = xkb_state_new(keymap);
	if (!xkb_state) {
		xkb_keymap_unref(keymap);
		return;
	}
	xkb_keymap_unref(state->xkb_keymap);
	xkb_state_unref(state->xkb_state);
	state->xkb_keymap = keymap;
	state->xkb_state = xkb_state;
}

static void keyboard_enter(void *data, struct wl_keyboard *keyboard,
						   uint32_t serial, struct wl_surface *surface,
						   struct wl_array *keys) {}
static void keyboard_leave(void *data, struct wl_keyboard *keyboard,
						   uint32_t serial, struct wl_surface *surface) {}
static void keyboard_key(void *data, struct wl_keyboard *keyboard,
						 uint32_t serial, uint32_t time, uint32_t key,
						 uint32_t state) {}
static void keyboard_modifiers(void *data, struct wl_keyboard *keyboard,
							   uint32_t serial, uint32_t depressed,
							   uint32_t latched, uint32_t locked,
							   uint32_t group) {}
static void keyboard_repeat_info(void *data, struct wl_keyboard *keyboard,
								 int32_t rate, int32_t delay) {}

static const struct wl_keyboard_listener keyboard_listener = {
	.keymap = keyboard_keymap,
	.enter = keyboard_enter,
	.leave = keyboard_leave,
	.key = keyboard_key,
	.modifiers = keyboard_modifiers,
	.repeat_info = keyboard_repeat_info,
};

static void seat_capabilities(void *data, struct wl_seat *seat,
							  uint32_t capabilities) {
	struct wayshowkey_state *state = data;
	if (state->keyboard)
		return;
	if (!(capabilities & WL_SEAT_CAPABILITY_KEYBOARD)) {
		fprintf(stderr, "wl_seat does not support keyboard\n");
		state->running = false;
		return;
	}
	state->keyboard = wl_seat_get_keyboard(seat);
	wl_keyboard_add_listener(state->keyboard, &keyboard_listener, state);
}

static void seat_name(void *data, struct wl_seat *seat, const char *name) {
	struct wayshowkey_state *state = data;
	if (libinput_udev_assign_seat(state->libinput, "seat0") != 0) {
		fprintf(stderr, "Failed to assign libinput seat\n");
		state->running = false;
	}
}

static const struct wl_seat_listener seat_listener = {
	.capabilities = seat_capabilities,
	.name = seat_name,
};

static void output_geometry(void *data, struct wl_output *output, int32_t x,
							int32_t y, int32_t physical_width,
							int32_t physical_height, int32_t subpixel,
							const char *make, const char *model,
							int32_t transform) {
	struct wayshowkey_output *wayshowkey_output = data;
	wayshowkey_output->subpixel = subpixel;
}

static void output_mode(void *data, struct wl_output *output, uint32_t flags,
						int32_t width, int32_t height, int32_t refresh) {
	struct wayshowkey_output *wayshowkey_output = data;
	wayshowkey_output->width = width;
	wayshowkey_output->height = height;
}

static void output_done(void *data, struct wl_output *output) {}

static void output_scale(void *data, struct wl_output *output, int32_t factor) {
	struct wayshowkey_output *wayshowkey_output = data;
	wayshowkey_output->scale = factor;
}

static const struct wl_output_listener output_listener = {
	.geometry = output_geometry,
	.mode = output_mode,
	.done = output_done,
	.scale = output_scale,
};

static void registry_global(void *data, struct wl_registry *registry,
							uint32_t name, const char *interface,
							uint32_t version) {
	struct wayshowkey_state *state = data;
	if (strcmp(interface, wl_compositor_interface.name) == 0) {
		state->compositor =
			wl_registry_bind(registry, name, &wl_compositor_interface, 4);
	} else if (strcmp(interface, wl_shm_interface.name) == 0) {
		state->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
	} else if (strcmp(interface, wl_seat_interface.name) == 0) {
		state->seat = wl_registry_bind(registry, name, &wl_seat_interface, 5);
	} else if (strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0) {
		state->layer_shell =
			wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, 1);
	} else if (strcmp(interface, wl_output_interface.name) == 0) {
		struct wayshowkey_output *output =
			calloc(1, sizeof(struct wayshowkey_output));
		if (!output)
			return;
		output->output =
			wl_registry_bind(registry, name, &wl_output_interface, 3);
		output->scale = 1;
		struct wayshowkey_output **link = &state->outputs;
		while (*link)
			link = &(*link)->next;
		*link = output;
		wl_output_add_listener(output->output, &output_listener, output);
		if (!state->output)
			state->output = output;
	}
}

static void registry_global_remove(void *data, struct wl_registry *registry,
								   uint32_t name) {}

static const struct wl_registry_listener registry_listener = {
	.global = registry_global,
	.global_remove = registry_global_remove,
};

int wayshowkey_display_init(struct wayshowkey_state *state) {
	state->display = wl_display_connect(NULL);
	if (!state->display)
		return -1;

	state->registry = wl_display_get_registry(state->display);
	wl_registry_add_listener(state->registry, &registry_listener, state);
	wl_display_roundtrip(state->display);

	if (!state->compositor || !state->shm || !state->seat ||
		!state->layer_shell) {
		fprintf(stderr, "Missing required Wayland interfaces\n");
		return -1;
	}

	state->running = true;
	wl_seat_add_listener(state->seat, &seat_listener, state);
	wl_display_roundtrip(state->display);
	state->screen_width =
		state->output && state->output->width > 0 ? state->output->width : 1920;
	state->screen_height = state->output && state->output->height > 0
							   ? state->output->height
							   : 1080;
	return state->running ? 0 : -1;
}

static struct wl_surface *
create_layer_surface(struct wayshowkey_state *state, const char *name,
					 struct zwlr_layer_surface_v1 **layer_surface,
					 const struct zwlr_layer_surface_v1_listener *listener) {
	struct wl_surface *surface =
		wl_compositor_create_surface(state->compositor);
	if (!surface)
		return NULL;
	wl_surface_add_listener(surface, &surface_listener, state);

	*layer_surface = zwlr_layer_shell_v1_get_layer_surface(
		state->layer_shell, surface, NULL, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY,
		name);
	if (!*layer_surface) {
		wl_surface_destroy(surface);
		return NULL;
	}

	struct wl_region *input = wl_compositor_create_region(state->compositor);
	wl_surface_set_input_region(surface, input);
	wl_region_destroy(input);

	zwlr_layer_surface_v1_add_listener(*layer_surface, listener, state);
	zwlr_layer_surface_v1_set_anchor(*layer_surface,
									 to_layer_anchor(state->config.anchor));
	zwlr_layer_surface_v1_set_margin(*layer_surface, state->config.margin,
									 state->config.margin, state->config.margin,
									 state->config.margin);
	zwlr_layer_surface_v1_set_exclusive_zone(*layer_surface, -1);
	zwlr_layer_surface_v1_set_size(*layer_surface, 1, 1);
	wl_surface_commit(surface);
	return surface;
}

int wayshowkey_display_create_surfaces(struct wayshowkey_state *state) {
	state->keys_surface = create_layer_surface(
		state, "wayshowkey-keys", &state->keys_layer_surface, &keys_listener);
	if (!state->keys_surface)
		return -1;

	if (state->config.show_mouse) {
		state->mouse_surface =
			create_layer_surface(state, "wayshowkey-mouse",
								 &state->mouse_layer_surface, &mouse_listener);
		if (!state->mouse_surface)
			return -1;
	}
	if (wl_display_roundtrip(state->display) < 0)
		return -1;
	return 0;
}

int wayshowkey_display_get_fd(const struct wayshowkey_state *state) {
	return wl_display_get_fd(state->display);
}

void wayshowkey_display_destroy(struct wayshowkey_state *state) {
	if (state->mouse_layer_surface)
		zwlr_layer_surface_v1_destroy(state->mouse_layer_surface);
	if (state->keys_layer_surface)
		zwlr_layer_surface_v1_destroy(state->keys_layer_surface);
	if (state->mouse_surface)
		wl_surface_destroy(state->mouse_surface);
	if (state->keys_surface)
		wl_surface_destroy(state->keys_surface);
	if (state->keyboard)
		wl_keyboard_destroy(state->keyboard);
	if (state->seat)
		wl_seat_destroy(state->seat);

	struct wayshowkey_output *output = state->outputs;
	while (output) {
		struct wayshowkey_output *next = output->next;
		wl_output_destroy(output->output);
		free(output);
		output = next;
	}
	state->output = NULL;
	state->outputs = NULL;

	if (state->layer_shell)
		zwlr_layer_shell_v1_destroy(state->layer_shell);
	if (state->shm)
		wl_shm_destroy(state->shm);
	if (state->compositor)
		wl_compositor_destroy(state->compositor);
	if (state->registry)
		wl_registry_destroy(state->registry);
	if (state->display)
		wl_display_disconnect(state->display);
}
