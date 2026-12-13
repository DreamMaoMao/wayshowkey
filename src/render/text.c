#include "text.h"
#include "app.h"
#include "input/key_name.h"
#include "mouse.h"
#include <cairo/cairo.h>
#include <pango/pangocairo.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static cairo_t *measure_cairo;

static void get_text_size(cairo_t *cairo, const char *font, int *width,
						  int *height, const char *text) {
	PangoLayout *layout = pango_cairo_create_layout(cairo);
	PangoFontDescription *description =
		pango_font_description_from_string(font);
	pango_layout_set_font_description(layout, description);
	pango_font_description_free(description);
	pango_layout_set_text(layout, text, -1);

	PangoRectangle logical;
	pango_layout_get_pixel_extents(layout, NULL, &logical);
	if (width)
		*width = logical.width;
	if (height)
		*height = logical.height;
	g_object_unref(layout);
}

static const char *display_text(const struct wayshowkey_keypress *key,
								char *formatted, size_t formatted_size) {
	if (key->utf8[0] != '\0')
		return key->utf8;
	wayshowkey_key_name_format(key->name, formatted, formatted_size);
	return formatted;
}

void wayshowkey_text_measure_key(const char *font,
								 struct wayshowkey_keypress *key) {
	if (!measure_cairo) {
		cairo_surface_t *surface =
			cairo_recording_surface_create(CAIRO_CONTENT_COLOR_ALPHA, NULL);
		measure_cairo = cairo_create(surface);
		cairo_surface_destroy(surface);
	}

	char formatted[WAYSHOWKEY_KEY_NAME_SIZE];
	const char *text = display_text(key, formatted, sizeof(formatted));
	int width;
	get_text_size(measure_cairo, font, &width, NULL, text);
	key->render_width = width;
}

int wayshowkey_text_height(cairo_t *cairo, const char *font) {
	int height;
	get_text_size(cairo, font, NULL, &height, "M");
	return height;
}

static bool append_text(char *text, size_t size, const char *value) {
	size_t used = strlen(text);
	size_t length = strlen(value);
	if (used + length >= size)
		return false;
	memcpy(text + used, value, length + 1);
	return true;
}

static void append_char(char *text, size_t size, char value) {
	size_t used = strlen(text);
	if (used + 1 >= size)
		return;
	text[used] = value;
	text[used + 1] = '\0';
}

struct text_range {
	size_t start;
	size_t end;
};

static void build_key_text(struct wayshowkey_state *state,
						   const struct timespec *now, char *text,
						   size_t text_size, size_t *recent_offset,
						   bool *recent_found,
						   struct text_range *special_ranges,
						   size_t *special_count) {
	bool previous_modifier = false;
	bool previous_spaced = false;
	for (struct wayshowkey_keypress *key = state->keys; key; key = key->next) {
		char formatted[WAYSHOWKEY_KEY_NAME_SIZE];
		const char *key_text = display_text(key, formatted, sizeof(formatted));
		bool modifier = wayshowkey_key_name_is_modifier(key->name);
		bool continuation = wayshowkey_key_name_is_repeat_marker(key->name);
		bool special = key->utf8[0] == '\0' && !modifier && !continuation;

		long age_ms = (now->tv_sec - key->stamp.tv_sec) * 1000 +
					  (now->tv_nsec - key->stamp.tv_nsec) / 1000000;
		if (!*recent_found && age_ms >= 0 && age_ms < 100) {
			*recent_offset = strlen(text);
			*recent_found = true;
		}

		if (strlen(text) > 0 && !continuation) {
			if (modifier && !previous_modifier)
				append_char(text, text_size, ' ');
			else if (!modifier && !previous_modifier &&
					 (special || previous_spaced))
				append_char(text, text_size, ' ');
		}

		size_t token_start = strlen(text);
		if (!append_text(text, text_size, key_text))
			break;
		if (key->utf8[0] == '\0' && !modifier && !continuation &&
			*special_count < 256) {
			special_ranges[*special_count] =
				(struct text_range){token_start, strlen(text)};
			(*special_count)++;
		}
		previous_modifier = modifier;
		previous_spaced = special;
	}
}

static void apply_text_attributes(struct wayshowkey_state *state,
								  PangoLayout *layout, size_t text_length,
								  size_t recent_offset, bool recent_found,
								  const struct text_range *special_ranges,
								  size_t special_count) {
	if (!recent_found && special_count == 0)
		return;

	PangoAttrList *attributes = pango_attr_list_new();
	if (recent_found && recent_offset < text_length) {
		PangoAttribute *underline =
			pango_attr_underline_new(PANGO_UNDERLINE_SINGLE);
		underline->start_index = recent_offset;
		underline->end_index = G_MAXUINT;
		pango_attr_list_insert(attributes, underline);
	}
	for (size_t i = 0; i < special_count; i++) {
		PangoAttribute *foreground = pango_attr_foreground_new(
			((state->config.accent >> 24) & 0xFF) * 257,
			((state->config.accent >> 16) & 0xFF) * 257,
			((state->config.accent >> 8) & 0xFF) * 257);
		foreground->start_index = special_ranges[i].start;
		foreground->end_index = special_ranges[i].end;
		pango_attr_list_insert(attributes, foreground);

		PangoAttribute *alpha = pango_attr_foreground_alpha_new(
			(state->config.accent & 0xFF) * 257);
		alpha->start_index = special_ranges[i].start;
		alpha->end_index = special_ranges[i].end;
		pango_attr_list_insert(attributes, alpha);
	}
	pango_layout_set_attributes(layout, attributes);
	pango_attr_list_unref(attributes);
}

void wayshowkey_text_draw_keys(cairo_t *cairo, struct wayshowkey_state *state,
							   int scale, uint32_t *width, uint32_t *height) {
	char text[8192] = "";
	size_t recent_offset = 0;
	bool recent_found = false;
	struct text_range special_ranges[256];
	size_t special_count = 0;
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);

	build_key_text(state, &now, text, sizeof(text), &recent_offset,
				   &recent_found, special_ranges, &special_count);

	size_t text_length = strlen(text);
	*width = 0;
	*height = 0;
	if (text_length == 0)
		return;

	PangoLayout *layout = pango_cairo_create_layout(cairo);
	PangoFontDescription *description =
		pango_font_description_from_string(state->config.font);
	pango_layout_set_font_description(layout, description);
	pango_font_description_free(description);
	pango_layout_set_text(layout, text, -1);
	pango_layout_set_single_paragraph_mode(layout, TRUE);
	apply_text_attributes(state, layout, text_length, recent_offset,
						  recent_found, special_ranges, special_count);

	int text_height = 0;
	pango_layout_get_pixel_size(layout, NULL, &text_height);
	int padding = 2 * scale;
	int mouse_gap = 10 * scale;
	int icon_height = state->config.show_mouse
						  ? state->config.mouse_height * scale
						  : text_height;
	int overlay_height = text_height > icon_height ? text_height : icon_height;
	int indicator_width =
		state->config.show_mouse
			? wayshowkey_mouse_width_for_height(icon_height, scale)
			: 0;
	int fixed_width =
		(state->config.max_width > 0 ? state->config.max_width : 800) * scale;
	int text_width = fixed_width - indicator_width - padding - mouse_gap;
	if (text_width < 1)
		text_width = 1;

	pango_layout_set_width(layout, text_width * PANGO_SCALE);
	pango_layout_set_alignment(layout, PANGO_ALIGN_CENTER);
	pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_START);
	PangoRectangle ink;
	pango_layout_get_pixel_extents(layout, &ink, NULL);
	if (state->config.show_mouse) {
		state->mouse_width = indicator_width;
		state->mouse_height = icon_height;
	}
	*width = fixed_width;
	*height = overlay_height;

	double text_y = (overlay_height - ink.height) / 2.0 - ink.y;
	cairo_set_operator(cairo, CAIRO_OPERATOR_OVER);
	cairo_set_source_rgba(cairo, 0, 0, 0, 1);
	cairo_set_line_width(cairo, 3.0);
	cairo_set_line_join(cairo, CAIRO_LINE_JOIN_ROUND);
	cairo_move_to(cairo, padding + 1.0, text_y + 2.0);
	pango_cairo_layout_path(cairo, layout);
	cairo_stroke(cairo);

	uint32_t foreground = state->config.foreground;
	cairo_set_source_rgba(cairo, ((foreground >> 24) & 0xFF) / 255.0,
						  ((foreground >> 16) & 0xFF) / 255.0,
						  ((foreground >> 8) & 0xFF) / 255.0,
						  (foreground & 0xFF) / 255.0);
	cairo_move_to(cairo, padding, text_y);
	pango_cairo_show_layout(cairo, layout);
	g_object_unref(layout);
}

void wayshowkey_text_shutdown(void) {
	if (measure_cairo)
		cairo_destroy(measure_cairo);
	measure_cairo = NULL;
}
