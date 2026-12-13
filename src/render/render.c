#include "render.h"
#include "app.h"
#include "buffer.h"
#include "input/indicator.h"
#include "mouse.h"
#include "text.h"
#include <cairo/cairo.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

static struct wayshowkey_pool_buffer key_buffer;
static struct wayshowkey_pool_buffer mouse_buffer;

static void set_source_u32(cairo_t *cairo, uint32_t color) {
	cairo_set_source_rgba(
		cairo, ((color >> 24) & 0xFF) / 255.0, ((color >> 16) & 0xFF) / 255.0,
		((color >> 8) & 0xFF) / 255.0, ((color >> 0) & 0xFF) / 255.0);
}

static cairo_subpixel_order_t
to_cairo_subpixel_order(enum wl_output_subpixel subpixel) {
	switch (subpixel) {
	case WL_OUTPUT_SUBPIXEL_HORIZONTAL_RGB:
		return CAIRO_SUBPIXEL_ORDER_RGB;
	case WL_OUTPUT_SUBPIXEL_HORIZONTAL_BGR:
		return CAIRO_SUBPIXEL_ORDER_BGR;
	case WL_OUTPUT_SUBPIXEL_VERTICAL_RGB:
		return CAIRO_SUBPIXEL_ORDER_VRGB;
	case WL_OUTPUT_SUBPIXEL_VERTICAL_BGR:
		return CAIRO_SUBPIXEL_ORDER_VBGR;
	default:
		return CAIRO_SUBPIXEL_ORDER_DEFAULT;
	}
}

static cairo_t *create_recording_context(struct wayshowkey_state *state,
										 cairo_surface_t **surface) {
	*surface = cairo_recording_surface_create(CAIRO_CONTENT_COLOR_ALPHA, NULL);
	cairo_t *cairo = cairo_create(*surface);
	cairo_set_antialias(cairo, CAIRO_ANTIALIAS_BEST);
	cairo_font_options_t *font_options = cairo_font_options_create();
	cairo_font_options_set_hint_style(font_options, CAIRO_HINT_STYLE_FULL);
	cairo_font_options_set_antialias(font_options, CAIRO_ANTIALIAS_SUBPIXEL);
	if (state->output) {
		cairo_font_options_set_subpixel_order(
			font_options, to_cairo_subpixel_order(state->output->subpixel));
	}
	cairo_set_font_options(cairo, font_options);
	cairo_font_options_destroy(font_options);
	cairo_save(cairo);
	cairo_set_operator(cairo, CAIRO_OPERATOR_CLEAR);
	cairo_paint(cairo);
	cairo_restore(cairo);
	return cairo;
}

static bool commit_frame(struct wayshowkey_state *state, cairo_t *recorder,
						 struct wayshowkey_pool_buffer *buffer,
						 struct wl_surface *surface, uint32_t width,
						 uint32_t height, int scale) {
	if (!wayshowkey_buffer_create(state->shm, buffer, width * scale,
								  height * scale, WL_SHM_FORMAT_ARGB8888)) {
		return false;
	}

	cairo_t *shm_cairo = buffer->cairo;
	cairo_save(shm_cairo);
	cairo_set_operator(shm_cairo, CAIRO_OPERATOR_CLEAR);
	cairo_paint(shm_cairo);
	cairo_restore(shm_cairo);
	cairo_set_source_surface(shm_cairo, cairo_get_target(recorder), 0.0, 0.0);
	cairo_paint(shm_cairo);

	wl_surface_set_buffer_scale(surface, scale);
	wl_surface_attach(surface, buffer->buffer, 0, 0);
	wl_surface_damage_buffer(surface, 0, 0, width * scale, height * scale);
	wl_surface_commit(surface);
	wayshowkey_buffer_destroy(buffer);
	return true;
}

void wayshowkey_render_mouse_frame(struct wayshowkey_state *state) {
	if (!state->config.show_mouse || !state->mouse_surface ||
		!state->mouse_configured || !state->mouse_width ||
		!state->mouse_height) {
		return;
	}

	int scale = state->output ? state->output->scale : 1;
	cairo_surface_t *recording;
	cairo_t *cairo = create_recording_context(state, &recording);
	uint32_t width;
	uint32_t height;
	wayshowkey_mouse_draw(cairo, state, scale, &width, &height);
	commit_frame(state, cairo, &mouse_buffer, state->mouse_surface,
				 state->mouse_width, state->mouse_height, scale);
	cairo_destroy(cairo);
	cairo_surface_destroy(recording);
}

void wayshowkey_render_keys_frame(struct wayshowkey_state *state) {
	if (!state->keys_surface || !state->keys_configured)
		return;

	int scale = state->output ? state->output->scale : 1;
	cairo_surface_t *recording;
	cairo_t *cairo = create_recording_context(state, &recording);

	bool indicator_visible = wayshowkey_any_indicator_visible(state);
	uint32_t content_width = state->keys_width * scale;
	uint32_t content_height = state->keys_height * scale;
	if (state->keys || indicator_visible) {
		cairo_set_operator(cairo, CAIRO_OPERATOR_SOURCE);
		set_source_u32(cairo, state->config.background);
		cairo_paint(cairo);
		cairo_set_operator(cairo, CAIRO_OPERATOR_OVER);

		if (state->keys) {
			wayshowkey_text_draw_keys(cairo, state, scale, &content_width,
									  &content_height);
		} else {
			int text_height = wayshowkey_text_height(cairo, state->config.font);
			int mouse_height = state->config.show_mouse
								   ? state->config.mouse_height * scale
								   : text_height;
			int overlay_height =
				text_height > mouse_height ? text_height : mouse_height;
			int mouse_width =
				state->config.show_mouse
					? wayshowkey_mouse_width_for_height(mouse_height, scale)
					: 0;
			content_width =
				(state->config.max_width > 0 ? state->config.max_width : 800) *
				scale;
			content_height = overlay_height;
			if (state->config.show_mouse) {
				state->mouse_width = mouse_width;
				state->mouse_height = mouse_height;
			}
		}
	}

	uint32_t new_width = (content_width + scale - 1) / scale;
	uint32_t new_height = (content_height + scale - 1) / scale;
	if (new_width < 1)
		new_width = 1;
	if (new_height < 1)
		new_height = 1;
	if ((state->keys || indicator_visible) &&
		(new_width != state->keys_width || new_height != state->keys_height)) {
		state->keys_width = new_width;
		state->keys_height = new_height;
		zwlr_layer_surface_v1_set_size(state->keys_layer_surface, new_width,
									   new_height);
	}

	commit_frame(state, cairo, &key_buffer, state->keys_surface,
				 state->keys_width, state->keys_height, scale);
	cairo_destroy(cairo);
	cairo_surface_destroy(recording);
}

static uint32_t top_bottom_layer_anchor(unsigned int anchor) {
	uint32_t layer_anchor = 0;
	if (anchor & WAYSHOWKEY_ANCHOR_TOP)
		layer_anchor |= ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP;
	if (anchor & WAYSHOWKEY_ANCHOR_BOTTOM)
		layer_anchor |= ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM;
	return layer_anchor;
}

void wayshowkey_render_mouse_geometry(struct wayshowkey_state *state) {
	if (!state->mouse_layer_surface || !state->mouse_width ||
		!state->mouse_height) {
		return;
	}

	int left_margin;
	if (state->config.anchor & WAYSHOWKEY_ANCHOR_LEFT) {
		left_margin = state->config.margin + (int)state->keys_width -
					  (int)state->mouse_width;
	} else if (state->config.anchor & WAYSHOWKEY_ANCHOR_RIGHT) {
		left_margin = state->screen_width - state->config.margin -
					  (int)state->mouse_width;
	} else {
		left_margin = (state->screen_width - (int)state->keys_width) / 2 +
					  (int)state->keys_width - (int)state->mouse_width;
	}
	if (left_margin < 0)
		left_margin = 0;

	int top_margin = (state->config.anchor & WAYSHOWKEY_ANCHOR_TOP)
						 ? state->config.margin
						 : 0;
	int bottom_margin = (state->config.anchor & WAYSHOWKEY_ANCHOR_BOTTOM)
							? state->config.margin
							: 0;
	int vertical_extra =
		((int)state->keys_height - (int)state->mouse_height) / 2;
	if (vertical_extra > 0) {
		top_margin += vertical_extra;
		bottom_margin += vertical_extra;
	}

	uint32_t mouse_anchor = top_bottom_layer_anchor(state->config.anchor) |
							ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT;
	zwlr_layer_surface_v1_set_anchor(state->mouse_layer_surface, mouse_anchor);
	zwlr_layer_surface_v1_set_margin(state->mouse_layer_surface, top_margin, 0,
									 bottom_margin, left_margin);
	zwlr_layer_surface_v1_set_size(state->mouse_layer_surface,
								   state->mouse_width, state->mouse_height);
}

void wayshowkey_request_render(struct wayshowkey_state *state) {
	wayshowkey_render_keys_frame(state);
	if (state->config.show_mouse) {
		wayshowkey_render_mouse_geometry(state);
		wayshowkey_render_mouse_frame(state);
	}
}

void wayshowkey_render_shutdown(void) {
	wayshowkey_buffer_destroy(&key_buffer);
	wayshowkey_buffer_destroy(&mouse_buffer);
	wayshowkey_text_shutdown();
}
