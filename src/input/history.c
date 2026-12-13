#include "history.h"
#include "app.h"
#include "render/text.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void wayshowkey_history_append(struct wayshowkey_state *state,
							   struct wayshowkey_keypress *key) {
	struct wayshowkey_keypress **link = &state->keys;
	while (*link)
		link = &(*link)->next;
	*link = key;
}

void wayshowkey_history_delete_tail(struct wayshowkey_state *state, int count) {
	while (count > 0) {
		struct wayshowkey_keypress **link = &state->keys;
		while (*link) {
			struct wayshowkey_keypress **next = &(*link)->next;
			if (*next == NULL) {
				free(*link);
				*link = NULL;
				break;
			}
			link = next;
		}
		count--;
	}
}

static void change_digit_to_subscript(char *target, char digit) {
	static const char *const subscripts[] = {
		"₀", "₁", "₂", "₃", "₄", "₅", "₆", "₇", "₈", "₉",
	};
	if (digit >= '0' && digit <= '9')
		strcpy(target, subscripts[digit - '0']);
}

int wayshowkey_history_append_repetition(struct wayshowkey_state *state,
										 int count) {
	int node_count = 0;
	struct wayshowkey_keypress *marker =
		calloc(1, sizeof(struct wayshowkey_keypress));
	if (!marker)
		return 0;
	clock_gettime(CLOCK_MONOTONIC, &marker->stamp);
	strcpy(marker->name, "ₓ");
	wayshowkey_text_measure_key(state->config.font, marker);
	wayshowkey_history_append(state, marker);
	node_count++;

	char count_text[32];
	snprintf(count_text, sizeof(count_text), "%d", count);
	for (size_t i = 0; count_text[i]; i++) {
		struct wayshowkey_keypress *digit =
			calloc(1, sizeof(struct wayshowkey_keypress));
		if (!digit)
			break;
		clock_gettime(CLOCK_MONOTONIC, &digit->stamp);
		change_digit_to_subscript(digit->name, count_text[i]);
		wayshowkey_text_measure_key(state->config.font, digit);
		wayshowkey_history_append(state, digit);
		node_count++;
	}
	return node_count;
}

void wayshowkey_history_clear(struct wayshowkey_state *state) {
	struct wayshowkey_keypress *key = state->keys;
	while (key) {
		struct wayshowkey_keypress *next = key->next;
		free(key);
		key = next;
	}
	state->keys = NULL;
	state->combination_repetition = 1;
	state->repeat_suffix_nodes = 0;
	memset(state->current_combination, 0, sizeof(state->current_combination));
	memset(state->previous_combination, 0, sizeof(state->previous_combination));
	state->pending_clear = false;
	state->recent_highlight = false;
}

bool wayshowkey_history_trim(struct wayshowkey_state *state, int max_width) {
	if (!state->keys || max_width <= 0)
		return false;

	int total_width = 0;
	for (struct wayshowkey_keypress *key = state->keys; key; key = key->next)
		total_width += key->render_width;

	bool changed = false;
	while (total_width > max_width && state->keys) {
		struct wayshowkey_keypress *oldest = state->keys;
		state->keys = oldest->next;
		total_width -= oldest->render_width;
		free(oldest);
		changed = true;
	}
	return changed;
}
