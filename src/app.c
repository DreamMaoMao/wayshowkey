#include "app.h"
#include "input/history.h"
#include "input/indicator.h"
#include "input/input.h"
#include "privileged/devmgr.h"
#include "render/render.h"
#include <errno.h>
#include <libudev.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#ifndef INPUTDEVPATH
#define INPUTDEVPATH "/dev/input/"
#endif

static int libinput_open_restricted(const char *path, int flags, void *data) {
	int *manager_fd = data;
	return devmgr_open(*manager_fd, path);
}

static void libinput_close_restricted(int fd, void *data) { close(fd); }

static const struct libinput_interface libinput_implementation = {
	.open_restricted = libinput_open_restricted,
	.close_restricted = libinput_close_restricted,
};

static int initialize_input(struct wayshowkey_state *state) {
	struct udev *udev = udev_new();
	if (!udev)
		return -1;
	state->libinput = libinput_udev_create_context(
		&libinput_implementation, &state->input_manager_fd, udev);
	udev_unref(udev);
	if (!state->libinput)
		return -1;

	state->xkb_context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	return state->xkb_context ? 0 : -1;
}

static int current_poll_timeout(struct wayshowkey_state *state,
								const struct timespec *now) {
	int poll_timeout = -1;
	if (!state->keys)
		return poll_timeout;

	long elapsed_ms = (now->tv_sec - state->last_key.tv_sec) * 1000 +
					  (now->tv_nsec - state->last_key.tv_nsec) / 1000000;
	if (elapsed_ms >= state->config.timeout_ms) {
		state->pending_clear = true;
		return -1;
	}

	poll_timeout = state->config.timeout_ms - (int)elapsed_ms;
	if (poll_timeout < 1)
		poll_timeout = 1;
	if (state->recent_highlight) {
		if (elapsed_ms >= 200) {
			state->recent_highlight = false;
			wayshowkey_request_render(state);
		} else {
			int underline_timeout = 200 - (int)elapsed_ms;
			if (underline_timeout < poll_timeout)
				poll_timeout = underline_timeout;
		}
	}
	return poll_timeout;
}

static void update_indicators(struct wayshowkey_state *state,
							  const struct timespec *now, int *poll_timeout) {
	bool redraw = false;
	for (int i = 1; i < WAYSHOWKEY_INDICATOR_COUNT; i++) {
		struct wayshowkey_indicator *indicator = &state->indicators[i];
		if (indicator->active && i >= 4 && i <= 7 &&
			wayshowkey_indicator_age_ms(indicator, now) >= 33) {
			indicator->active = false;
			indicator->stamp = *now;
			redraw = true;
		} else if (!indicator->active &&
				   wayshowkey_indicator_alpha(indicator) > 0) {
			redraw = true;
		}
		if (wayshowkey_indicator_alpha(indicator) > 0 &&
			(*poll_timeout < 0 || *poll_timeout > 33)) {
			*poll_timeout = 33;
		}
	}
	if (redraw)
		wayshowkey_request_render(state);
}

static void run_event_loop(struct wayshowkey_state *state) {
	struct pollfd poll_fds[] = {
		{.fd = libinput_get_fd(state->libinput), .events = POLLIN},
		{.fd = wayshowkey_display_get_fd(state), .events = POLLIN},
	};

	while (state->running) {
		errno = 0;
		do {
			if (wl_display_flush(state->display) == -1 && errno != EAGAIN)
				break;
		} while (errno == EAGAIN);

		struct timespec now;
		clock_gettime(CLOCK_MONOTONIC, &now);
		int poll_timeout = current_poll_timeout(state, &now);
		update_indicators(state, &now, &poll_timeout);

		if (poll(poll_fds, 2, poll_timeout) < 0)
			break;
		clock_gettime(CLOCK_MONOTONIC, &now);

		if (wayshowkey_history_trim(state, state->config.max_width))
			wayshowkey_request_render(state);

		if (poll_fds[0].revents & POLLIN) {
			if (libinput_dispatch(state->libinput) != 0)
				break;
			struct libinput_event *event;
			while ((event = libinput_get_event(state->libinput))) {
				wayshowkey_input_handle_event(state, event);
				libinput_event_destroy(event);
			}
		}
		if (poll_fds[1].revents & POLLIN) {
			if (wl_display_dispatch(state->display) == -1)
				break;
		}
	}
}

static void cleanup(struct wayshowkey_state *state) {
	wayshowkey_history_clear(state);
	wayshowkey_display_destroy(state);
	if (state->xkb_state)
		xkb_state_unref(state->xkb_state);
	if (state->xkb_keymap)
		xkb_keymap_unref(state->xkb_keymap);
	if (state->xkb_context)
		xkb_context_unref(state->xkb_context);
	if (state->libinput)
		libinput_unref(state->libinput);
	if (state->input_manager_started) {
		devmgr_finish(state->input_manager_fd, state->input_manager_pid);
	}
	wayshowkey_render_shutdown();
}

int wayshowkey_app_run(const struct wayshowkey_config *config) {
	struct wayshowkey_state state = {.config = *config};
	if (devmgr_start(&state.input_manager_fd, &state.input_manager_pid,
					 INPUTDEVPATH) != 0) {
		return 1;
	}
	state.input_manager_started = true;

	int result = 1;
	if (initialize_input(&state) != 0)
		goto done;
	if (wayshowkey_display_init(&state) != 0)
		goto done;

	state.keys_width = 1;
	state.keys_height = 1;
	state.mouse_width = 1;
	state.mouse_height = 1;
	if (wayshowkey_display_create_surfaces(&state) != 0)
		goto done;

	result = 0;
	run_event_loop(&state);

done:
	cleanup(&state);
	return result;
}
