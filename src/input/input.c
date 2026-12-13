#include "input.h"
#include "app.h"
#include "history.h"
#include "indicator.h"
#include "key_name.h"
#include "render/text.h"
#include <assert.h>
#include <linux/input-event-codes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <xkbcommon/xkbcommon.h>

static void safe_strcat(char *destination, size_t size, const char *source) {
	size_t used = strlen(destination);
	if (used < size)
		snprintf(destination + used, size - used, "%s", source);
}

static void set_modifier_hold(struct wayshowkey_state *state, const char *name,
							  bool pressed) {
	if (strcmp(name, "Control_L") == 0)
		state->ctrl_l_hold = pressed;
	else if (strcmp(name, "Control_R") == 0)
		state->ctrl_r_hold = pressed;
	else if (strcmp(name, "Alt_L") == 0 || strcmp(name, "Meta_L") == 0)
		state->alt_l_hold = pressed;
	else if (strcmp(name, "Alt_R") == 0 || strcmp(name, "Meta_R") == 0)
		state->alt_r_hold = pressed;
	else if (strcmp(name, "Super_L") == 0)
		state->super_l_hold = pressed;
	else if (strcmp(name, "Super_R") == 0)
		state->super_r_hold = pressed;
	else if (strcmp(name, "Shift_L") == 0)
		state->shift_l_hold = pressed;
	else if (strcmp(name, "Shift_R") == 0)
		state->shift_r_hold = pressed;
}

static void update_modifier_indicators(struct wayshowkey_state *state,
									   const char *name, bool pressed) {
	if (strcmp(name, "Control_L") == 0 || strcmp(name, "Control_R") == 0)
		wayshowkey_set_indicator(state, 8, pressed);
	else if (strcmp(name, "Alt_L") == 0 || strcmp(name, "Alt_R") == 0 ||
			 strcmp(name, "Meta_L") == 0 || strcmp(name, "Meta_R") == 0)
		wayshowkey_set_indicator(state, 9, pressed);
	else if (strcmp(name, "Super_L") == 0 || strcmp(name, "Super_R") == 0)
		wayshowkey_set_indicator(state, 11, pressed);
	else if (strcmp(name, "Shift_L") == 0 || strcmp(name, "Shift_R") == 0)
		wayshowkey_set_indicator(state, 10, pressed);
}

static struct wayshowkey_keypress *
new_display_key(struct wayshowkey_state *state, const char *name,
				const struct timespec *stamp) {
	struct wayshowkey_keypress *key =
		calloc(1, sizeof(struct wayshowkey_keypress));
	assert(key);
	snprintf(key->name, sizeof(key->name), "%s", name);
	key->stamp = *stamp;
	wayshowkey_text_measure_key(state->config.font, key);
	return key;
}

static void append_modifier(struct wayshowkey_state *state,
							struct wayshowkey_keypress ***link,
							const char *name, const struct timespec *stamp,
							int *key_count) {
	struct wayshowkey_keypress *key = new_display_key(state, name, stamp);
	safe_strcat(state->current_combination, sizeof(state->current_combination),
				name);
	(*key_count)++;
	**link = key;
	*link = &key->next;
}

static void record_key_press(struct wayshowkey_state *state,
							 const struct wayshowkey_keypress *event_key,
							 const struct timespec *stamp) {
	memset(state->current_combination, 0, sizeof(state->current_combination));
	int key_count = 0;
	struct wayshowkey_keypress **link = &state->keys;
	while (*link)
		link = &(*link)->next;

	if (state->ctrl_l_hold)
		append_modifier(state, &link, "Control_L", stamp, &key_count);
	if (state->ctrl_r_hold)
		append_modifier(state, &link, "Control_R", stamp, &key_count);
	if (state->super_l_hold)
		append_modifier(state, &link, "Super_L", stamp, &key_count);
	if (state->super_r_hold)
		append_modifier(state, &link, "Super_R", stamp, &key_count);
	if (state->alt_l_hold)
		append_modifier(state, &link, "Alt_L", stamp, &key_count);
	if (state->alt_r_hold)
		append_modifier(state, &link, "Alt_R", stamp, &key_count);
	if (state->shift_l_hold)
		append_modifier(state, &link, "Shift_L", stamp, &key_count);
	if (state->shift_r_hold)
		append_modifier(state, &link, "Shift_R", stamp, &key_count);

	struct wayshowkey_keypress *key =
		calloc(1, sizeof(struct wayshowkey_keypress));
	assert(key);
	*key = *event_key;
	key->next = NULL;
	*link = key;
	safe_strcat(state->current_combination, sizeof(state->current_combination),
				key->name);
	key_count++;

	if (state->previous_combination[0] != '\0' &&
		strcmp(state->previous_combination, state->current_combination) == 0) {
		wayshowkey_history_delete_tail(state, key_count);
		if (state->repeat_suffix_nodes > 0)
			wayshowkey_history_delete_tail(state, state->repeat_suffix_nodes);
		state->combination_repetition++;
		state->repeat_suffix_nodes = wayshowkey_history_append_repetition(
			state, state->combination_repetition);
	} else {
		snprintf(state->previous_combination,
				 sizeof(state->previous_combination), "%s",
				 state->current_combination);
		state->combination_repetition = 1;
		state->repeat_suffix_nodes = 0;
	}
}

void wayshowkey_input_handle_event(struct wayshowkey_state *state,
								   struct libinput_event *event) {
	enum libinput_event_type type = libinput_event_get_type(event);
	if (type == LIBINPUT_EVENT_POINTER_BUTTON) {
		struct libinput_event_pointer *pointer_event =
			libinput_event_get_pointer_event(event);
		uint32_t button = libinput_event_pointer_get_button(pointer_event);
		bool pressed = libinput_event_pointer_get_button_state(pointer_event) ==
					   LIBINPUT_BUTTON_STATE_PRESSED;
		switch (button) {
		case BTN_LEFT:
			wayshowkey_set_indicator(state, 1, pressed);
			break;
		case BTN_MIDDLE:
			wayshowkey_set_indicator(state, 2, pressed);
			break;
		case BTN_RIGHT:
			wayshowkey_set_indicator(state, 3, pressed);
			break;
		default:
			return;
		}
		wayshowkey_request_render(state);
		return;
	}

	if (type == LIBINPUT_EVENT_POINTER_AXIS) {
		struct libinput_event_pointer *pointer_event =
			libinput_event_get_pointer_event(event);
		double vertical = libinput_event_pointer_get_axis_value(
			pointer_event, LIBINPUT_POINTER_AXIS_SCROLL_VERTICAL);
		if (vertical > 0.0)
			wayshowkey_set_indicator(state, 5, true);
		else if (vertical < 0.0)
			wayshowkey_set_indicator(state, 4, true);

		double horizontal = 0.0;
		if (libinput_event_pointer_has_axis(
				pointer_event, LIBINPUT_POINTER_AXIS_SCROLL_HORIZONTAL)) {
			horizontal = libinput_event_pointer_get_axis_value(
				pointer_event, LIBINPUT_POINTER_AXIS_SCROLL_HORIZONTAL);
		}
		if (horizontal > 0.0)
			wayshowkey_set_indicator(state, 7, true);
		else if (horizontal < 0.0)
			wayshowkey_set_indicator(state, 6, true);

		if (vertical != 0.0 || horizontal != 0.0)
			wayshowkey_request_render(state);
		return;
	}

	if (!state->xkb_state || type != LIBINPUT_EVENT_KEYBOARD_KEY)
		return;

	if (state->pending_clear) {
		wayshowkey_history_clear(state);
		wayshowkey_request_render(state);
	}

	struct libinput_event_keyboard *keyboard_event =
		libinput_event_get_keyboard_event(event);
	uint32_t keycode = libinput_event_keyboard_get_key(keyboard_event) + 8;
	enum libinput_key_state key_state =
		libinput_event_keyboard_get_key_state(keyboard_event);
	bool pressed = key_state == LIBINPUT_KEY_STATE_PRESSED;

	xkb_state_update_key(state->xkb_state, keycode,
						 pressed ? XKB_KEY_DOWN : XKB_KEY_UP);

	xkb_keysym_t keysym = xkb_state_key_get_one_sym(state->xkb_state, keycode);
	struct wayshowkey_keypress event_key = {0};
	event_key.sym = keysym;
	clock_gettime(CLOCK_MONOTONIC, &event_key.stamp);
	xkb_keysym_get_name(keysym, event_key.name, sizeof(event_key.name));

	if (pressed)
		state->recent_highlight = true;
	update_modifier_indicators(state, event_key.name, pressed);

	if (xkb_state_key_get_utf8(state->xkb_state, keycode, event_key.utf8,
							   sizeof(event_key.utf8)) <= 0 ||
		event_key.utf8[0] <= ' ') {
		event_key.utf8[0] = '\0';
	}
	if (keysym == XKB_KEY_Delete || keysym == XKB_KEY_KP_Delete)
		event_key.utf8[0] = '\0';

	if (wayshowkey_key_name_is_modifier(event_key.name)) {
		set_modifier_hold(state, event_key.name, pressed);
	} else if (pressed) {
		wayshowkey_text_measure_key(state->config.font, &event_key);
		record_key_press(state, &event_key, &event_key.stamp);
	}

	clock_gettime(CLOCK_MONOTONIC, &state->last_key);
	wayshowkey_request_render(state);
}
