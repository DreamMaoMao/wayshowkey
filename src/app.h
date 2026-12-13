#ifndef WAYSHOWKEY_APP_H
#define WAYSHOWKEY_APP_H

#include "config.h"
#include "display/display.h"
#include "input/indicator.h"
#include "input/keypress.h"
#include <libinput.h>
#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>
#include <time.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

struct wayshowkey_state {
	int input_manager_fd;
	pid_t input_manager_pid;
	bool input_manager_started;
	struct libinput *libinput;
	struct wayshowkey_config config;

	struct wl_display *display;
	struct wl_registry *registry;
	struct wl_compositor *compositor;
	struct wl_shm *shm;
	struct wl_seat *seat;
	struct wl_keyboard *keyboard;
	struct zwlr_layer_shell_v1 *layer_shell;

	struct wl_surface *keys_surface;
	struct zwlr_layer_surface_v1 *keys_layer_surface;
	uint32_t keys_width;
	uint32_t keys_height;

	struct wl_surface *mouse_surface;
	struct zwlr_layer_surface_v1 *mouse_layer_surface;
	uint32_t mouse_width;
	uint32_t mouse_height;
	bool keys_configured;
	bool mouse_configured;

	struct wayshowkey_output *output;
	struct wayshowkey_output *outputs;
	int screen_width;
	int screen_height;

	struct xkb_state *xkb_state;
	struct xkb_context *xkb_context;
	struct xkb_keymap *xkb_keymap;

	struct wayshowkey_keypress *keys;
	struct timespec last_key;

	bool running;
	int ctrl_l_hold;
	int ctrl_r_hold;
	int alt_l_hold;
	int alt_r_hold;
	int super_l_hold;
	int super_r_hold;
	int shift_l_hold;
	int shift_r_hold;

	struct wayshowkey_indicator indicators[WAYSHOWKEY_INDICATOR_COUNT];

	char current_combination[128];
	char previous_combination[128];
	int combination_repetition;
	int repeat_suffix_nodes;

	bool pending_clear;
	bool recent_highlight;
};

int wayshowkey_app_run(const struct wayshowkey_config *config);
void wayshowkey_request_render(struct wayshowkey_state *state);

#endif
