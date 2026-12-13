#include "mouse.h"
#include "app.h"
#include "input/indicator.h"
#include <cairo/cairo.h>
#include <pango/pangocairo.h>
#include <stdint.h>

#define WAYSHOWKEY_PI 3.14159265358979323846
#define MOUSE_VIEWBOX_XMIN 13.5568
#define MOUSE_VIEWBOX_XMAX 179.8089
#define MOUSE_VIEWBOX_YMIN 8.0175
#define MOUSE_VIEWBOX_YMAX 177.0807
#define MOUSE_VIEWBOX_WIDTH (MOUSE_VIEWBOX_XMAX - MOUSE_VIEWBOX_XMIN)
#define MOUSE_VIEWBOX_HEIGHT (MOUSE_VIEWBOX_YMAX - MOUSE_VIEWBOX_YMIN)

static void set_source_alpha(cairo_t *cairo, uint32_t color, double alpha) {
	cairo_set_source_rgba(
		cairo, ((color >> 24) & 0xFF) / 255.0, ((color >> 16) & 0xFF) / 255.0,
		((color >> 8) & 0xFF) / 255.0, ((color >> 0) & 0xFF) / 255.0 * alpha);
}

static void set_source_tinted(cairo_t *cairo, uint32_t color, double scale,
							  double alpha) {
	double red = ((color >> 24) & 0xFF) / 255.0 * scale;
	double green = ((color >> 16) & 0xFF) / 255.0 * scale;
	double blue = ((color >> 8) & 0xFF) / 255.0 * scale;
	double opacity = ((color >> 0) & 0xFF) / 255.0 * alpha;
	cairo_set_source_rgba(cairo, red, green, blue, opacity);
}

static void add_tinted_stop(cairo_pattern_t *pattern, double offset,
							uint32_t color, double scale, double alpha) {
	double red = ((color >> 24) & 0xFF) / 255.0 * scale;
	double green = ((color >> 16) & 0xFF) / 255.0 * scale;
	double blue = ((color >> 8) & 0xFF) / 255.0 * scale;
	if (red > 1)
		red = 1;
	if (green > 1)
		green = 1;
	if (blue > 1)
		blue = 1;
	cairo_pattern_add_color_stop_rgba(pattern, offset, red, green, blue, alpha);
}

static void draw_mouse_frame(cairo_t *cairo, uint32_t accent, double alpha) {
	cairo_save(cairo);
	cairo_set_line_width(cairo, 5.9457);
	cairo_set_line_cap(cairo, CAIRO_LINE_CAP_ROUND);

	cairo_move_to(cairo, 53.9879, 34.3845);
	cairo_curve_to(cairo, 31.5889, 34.3845, 13.5568, 52.4165, 13.5568, 74.8149);
	cairo_line_to(cairo, 13.5568, 136.65);
	cairo_curve_to(cairo, 13.5568, 159.0486, 31.5889, 177.0807, 53.9879,
				   177.0807);
	cairo_line_to(cairo, 73.0141, 177.0807);
	cairo_curve_to(cairo, 95.4131, 177.0807, 113.4452, 159.0486, 113.4452,
				   136.65);
	cairo_line_to(cairo, 113.4452, 74.8149);
	cairo_curve_to(cairo, 113.4452, 52.4165, 95.4131, 34.3845, 73.0141,
				   34.3845);
	cairo_close_path(cairo);

	cairo_pattern_t *body =
		cairo_pattern_create_linear(13.6, 34.4, 113.4, 177.1);
	add_tinted_stop(body, 0.0, accent, 0.50, alpha);
	add_tinted_stop(body, 0.52, accent, 0.22, alpha);
	add_tinted_stop(body, 1.0, accent, 0.055, alpha);
	cairo_set_source(cairo, body);
	cairo_fill_preserve(cairo);
	cairo_pattern_destroy(body);

	cairo_pattern_t *highlight =
		cairo_pattern_create_radial(37.0, 62.0, 4.0, 37.0, 62.0, 105.0);
	cairo_pattern_add_color_stop_rgba(highlight, 0.0, 1.0, 1.0, 1.0,
									  alpha * 0.20);
	cairo_pattern_add_color_stop_rgba(highlight, 0.38, 1.0, 1.0, 1.0,
									  alpha * 0.045);
	cairo_pattern_add_color_stop_rgba(highlight, 1.0, 0.0, 0.0, 0.0, 0.0);
	cairo_set_source(cairo, highlight);
	cairo_fill_preserve(cairo);
	cairo_pattern_destroy(highlight);

	set_source_tinted(cairo, accent, 0.58, alpha);
	cairo_stroke(cairo);

	cairo_move_to(cairo, 57.1427, 34.3845);
	cairo_line_to(cairo, 57.1414, 44.3706);
	cairo_curve_to(cairo, 52.5221, 46.0115, 49.2295, 50.4049, 49.2295, 55.5955);
	cairo_line_to(cairo, 49.2295, 76.9998);
	cairo_curve_to(cairo, 49.2295, 83.5876, 54.5331, 88.8911, 61.1209, 88.8911);
	cairo_line_to(cairo, 65.8775, 88.8911);
	cairo_curve_to(cairo, 72.4653, 88.8911, 77.7689, 83.5876, 77.7689, 76.9998);
	cairo_line_to(cairo, 77.7689, 55.5955);
	cairo_curve_to(cairo, 77.7689, 50.3869, 74.4536, 45.9809, 69.8099, 44.3652);
	cairo_line_to(cairo, 69.7786, 34.3845);
	cairo_close_path(cairo);
	set_source_tinted(cairo, accent, 0.58, alpha);
	cairo_stroke(cairo);

	cairo_set_line_width(cairo, 2.4);
	cairo_move_to(cairo, 63.5, 44.4);
	cairo_line_to(cairo, 63.5, 101.5);
	cairo_move_to(cairo, 21.9, 101.5);
	cairo_line_to(cairo, 105.1, 101.5);
	set_source_tinted(cairo, accent, 0.34, alpha);
	cairo_stroke(cairo);

	double wheel_x = 56.9597;
	double wheel_y = 51.5702;
	double wheel_width = 13.0805;
	double wheel_height = 29.7285;
	double wheel_radius = 4.7566;
	cairo_new_sub_path(cairo);
	cairo_arc(cairo, wheel_x + wheel_width - wheel_radius,
			  wheel_y + wheel_radius, wheel_radius, -WAYSHOWKEY_PI / 2, 0);
	cairo_arc(cairo, wheel_x + wheel_width - wheel_radius,
			  wheel_y + wheel_height - wheel_radius, wheel_radius, 0,
			  WAYSHOWKEY_PI / 2);
	cairo_arc(cairo, wheel_x + wheel_radius,
			  wheel_y + wheel_height - wheel_radius, wheel_radius,
			  WAYSHOWKEY_PI / 2, WAYSHOWKEY_PI);
	cairo_arc(cairo, wheel_x + wheel_radius, wheel_y + wheel_radius,
			  wheel_radius, WAYSHOWKEY_PI, 3 * WAYSHOWKEY_PI / 2);
	cairo_close_path(cairo);
	cairo_pattern_t *wheel = cairo_pattern_create_linear(
		wheel_x, wheel_y, wheel_x, wheel_y + wheel_height);
	add_tinted_stop(wheel, 0.0, accent, 0.32, alpha);
	add_tinted_stop(wheel, 1.0, accent, 0.055, alpha);
	cairo_set_source(cairo, wheel);
	cairo_fill_preserve(cairo);
	cairo_pattern_destroy(wheel);
	cairo_set_line_width(cairo, 2.0);
	set_source_tinted(cairo, accent, 0.58, alpha);
	cairo_stroke(cairo);
	cairo_restore(cairo);
}

static void draw_left_button(cairo_t *cairo, uint32_t color, double alpha) {
	cairo_move_to(cairo, 46.232, 44.336);
	cairo_curve_to(cairo, 32.052, 49.049, 21.880, 62.387, 21.880, 78.189);
	cairo_line_to(cairo, 21.880, 101.496);
	cairo_line_to(cairo, 63.500, 101.496);
	cairo_line_to(cairo, 63.500, 96.524);
	cairo_line_to(cairo, 61.121, 96.524);
	cairo_curve_to(cairo, 50.616, 96.524, 41.991, 87.895, 41.991, 77.391);
	cairo_line_to(cairo, 41.991, 55.987);
	cairo_curve_to(cairo, 41.991, 51.531, 43.616, 47.524, 46.232, 44.336);
	cairo_close_path(cairo);
	set_source_alpha(cairo, color, alpha);
	cairo_set_line_width(cairo, 3.0);
	cairo_fill_preserve(cairo);
	cairo_stroke(cairo);
}

static void draw_right_button(cairo_t *cairo, uint32_t color, double alpha) {
	cairo_move_to(cairo, 80.768, 44.336);
	cairo_curve_to(cairo, 94.948, 49.049, 105.120, 62.387, 105.120, 78.189);
	cairo_line_to(cairo, 105.120, 101.496);
	cairo_line_to(cairo, 63.500, 101.496);
	cairo_line_to(cairo, 63.500, 96.524);
	cairo_line_to(cairo, 65.879, 96.524);
	cairo_curve_to(cairo, 76.384, 96.524, 85.009, 87.895, 85.009, 77.391);
	cairo_line_to(cairo, 85.009, 55.987);
	cairo_curve_to(cairo, 85.009, 51.531, 83.384, 47.524, 80.768, 44.336);
	cairo_close_path(cairo);
	set_source_alpha(cairo, color, alpha);
	cairo_set_line_width(cairo, 3.0);
	cairo_fill_preserve(cairo);
	cairo_stroke(cairo);
}

static void draw_middle_button(cairo_t *cairo, uint32_t color, double alpha) {
	double x = 56.9597;
	double y = 51.5702;
	double width = 13.0805;
	double height = 29.7285;
	double radius = 4.7566;
	cairo_new_sub_path(cairo);
	cairo_arc(cairo, x + width - radius, y + radius, radius, -WAYSHOWKEY_PI / 2,
			  0);
	cairo_arc(cairo, x + width - radius, y + height - radius, radius, 0,
			  WAYSHOWKEY_PI / 2);
	cairo_arc(cairo, x + radius, y + height - radius, radius, WAYSHOWKEY_PI / 2,
			  WAYSHOWKEY_PI);
	cairo_arc(cairo, x + radius, y + radius, radius, WAYSHOWKEY_PI,
			  3 * WAYSHOWKEY_PI / 2);
	cairo_close_path(cairo);
	set_source_alpha(cairo, color, alpha);
	cairo_set_line_width(cairo, 2.5);
	cairo_fill_preserve(cairo);
	cairo_stroke(cairo);
}

static void draw_scroll_path(cairo_t *cairo, uint32_t color, int button,
							 double line_width, double alpha) {
	set_source_alpha(cairo, color, alpha);
	cairo_set_line_width(cairo, line_width);
	cairo_new_path(cairo);
	switch (button) {
	case 4:
		cairo_move_to(cairo, 53.191, 18.360);
		cairo_line_to(cairo, 63.533, 8.018);
		cairo_line_to(cairo, 73.809, 18.293);
		cairo_move_to(cairo, 63.533, 29.640);
		cairo_line_to(cairo, 63.533, 8.018);
		break;
	case 5:
		cairo_move_to(cairo, 53.191, 105.468);
		cairo_line_to(cairo, 63.533, 115.811);
		cairo_line_to(cairo, 73.809, 105.535);
		cairo_move_to(cairo, 63.533, 94.188);
		cairo_line_to(cairo, 63.533, 115.811);
		break;
	case 6:
		cairo_move_to(cairo, 33.065, 56.638);
		cairo_line_to(cairo, 22.722, 66.980);
		cairo_line_to(cairo, 32.998, 77.256);
		cairo_move_to(cairo, 44.345, 66.980);
		cairo_line_to(cairo, 22.722, 66.980);
		break;
	case 7:
		cairo_move_to(cairo, 93.935, 77.256);
		cairo_line_to(cairo, 104.278, 66.913);
		cairo_line_to(cairo, 94.002, 56.638);
		cairo_move_to(cairo, 82.655, 66.913);
		cairo_line_to(cairo, 104.278, 66.913);
		break;
	}
	cairo_stroke(cairo);
}

static void draw_modifier_key(cairo_t *cairo, const char *label, double x,
							  double y, double width, double height,
							  double font_pixels, uint32_t color,
							  double alpha) {
	if (alpha <= 0)
		return;
	set_source_alpha(cairo, color, alpha);
	cairo_set_line_width(cairo, 1.2);
	cairo_rectangle(cairo, x, y, width, height);
	cairo_fill_preserve(cairo);
	cairo_stroke(cairo);

	PangoLayout *layout = pango_cairo_create_layout(cairo);
	PangoFontDescription *description = pango_font_description_new();
	pango_font_description_set_family(description, "Sans");
	pango_font_description_set_weight(description, PANGO_WEIGHT_BOLD);
	pango_font_description_set_absolute_size(description,
											 font_pixels * PANGO_SCALE);
	pango_layout_set_font_description(layout, description);
	pango_font_description_free(description);
	pango_layout_set_text(layout, label, -1);
	PangoRectangle ink;
	pango_layout_get_pixel_extents(layout, &ink, NULL);
	double text_x = x + (width - ink.width) / 2.0;
	double text_y = y + (height - ink.height) / 2.0 - ink.y;
	set_source_alpha(cairo, 0x000000FF, alpha);
	cairo_move_to(cairo, text_x, text_y);
	pango_cairo_show_layout(cairo, layout);
	g_object_unref(layout);
}

int wayshowkey_mouse_width_for_height(int height, int scale) {
	return (int)((height - 4 * scale) * MOUSE_VIEWBOX_WIDTH /
					 MOUSE_VIEWBOX_HEIGHT +
				 4 * scale);
}

void wayshowkey_mouse_draw(cairo_t *cairo, struct wayshowkey_state *state,
						   int scale, uint32_t *width, uint32_t *height) {
	double pixel_height = state->mouse_height * scale;
	double padding = 2 * scale;
	double svg_scale = (pixel_height - 2 * padding) / MOUSE_VIEWBOX_HEIGHT;
	*width = state->mouse_width * scale;
	*height = pixel_height;

	bool indicator_visible = wayshowkey_any_indicator_visible(state);
	if (!state->keys && !indicator_visible)
		return;

	cairo_push_group(cairo);
	cairo_save(cairo);
	cairo_translate(cairo, padding - MOUSE_VIEWBOX_XMIN * svg_scale,
					padding - MOUSE_VIEWBOX_YMIN * svg_scale);
	cairo_scale(cairo, svg_scale, svg_scale);
	uint32_t highlight = state->config.accent;
	if (state->config.show_mouse)
		draw_mouse_frame(cairo, highlight, 1.0);
	double alpha = wayshowkey_indicator_alpha(&state->indicators[1]);
	if (state->config.show_mouse && alpha > 0)
		draw_left_button(cairo, highlight, alpha);
	alpha = wayshowkey_indicator_alpha(&state->indicators[2]);
	if (state->config.show_mouse && alpha > 0)
		draw_middle_button(cairo, highlight, alpha);
	alpha = wayshowkey_indicator_alpha(&state->indicators[3]);
	if (state->config.show_mouse && alpha > 0)
		draw_right_button(cairo, highlight, alpha);
	if (state->config.show_mouse) {
		for (int button = 4; button <= 7; button++) {
			alpha = wayshowkey_indicator_alpha(&state->indicators[button]);
			if (alpha > 0)
				draw_scroll_path(cairo, highlight, button, 5.9457, alpha);
		}
	}
	cairo_restore(cairo);

	if (state->config.show_mouse) {
		double font_pixels = 18.0 * svg_scale;
		double x_offset = padding - MOUSE_VIEWBOX_XMIN * svg_scale;
		double y_offset = padding - MOUSE_VIEWBOX_YMIN * svg_scale;
		alpha = wayshowkey_indicator_alpha(&state->indicators[8]);
		draw_modifier_key(cairo, "Ctrl", x_offset + 127.0 * svg_scale,
						  y_offset + 30.0 * svg_scale, 50.0 * svg_scale,
						  32.0 * svg_scale, font_pixels, highlight, alpha);
		alpha = wayshowkey_indicator_alpha(&state->indicators[11]);
		draw_modifier_key(cairo, "Super", x_offset + 120.0 * svg_scale,
						  y_offset + 68.0 * svg_scale, 60.0 * svg_scale,
						  32.0 * svg_scale, font_pixels, highlight, alpha);
		alpha = wayshowkey_indicator_alpha(&state->indicators[9]);
		draw_modifier_key(cairo, "Alt", x_offset + 130.0 * svg_scale,
						  y_offset + 106.0 * svg_scale, 44.0 * svg_scale,
						  32.0 * svg_scale, font_pixels, highlight, alpha);
		alpha = wayshowkey_indicator_alpha(&state->indicators[10]);
		draw_modifier_key(cairo, "Shift", x_offset + 120.0 * svg_scale,
						  y_offset + 144.0 * svg_scale, 60.0 * svg_scale,
						  29.0 * svg_scale, font_pixels, highlight, alpha);
	}

	cairo_pattern_t *layer = cairo_pop_group(cairo);
	cairo_save(cairo);
	cairo_set_source_rgba(cairo, 0, 0, 0, 1);
	cairo_translate(cairo, 1.0, 2.0);
	cairo_mask(cairo, layer);
	cairo_restore(cairo);
	cairo_set_source(cairo, layer);
	cairo_paint(cairo);
	cairo_pattern_destroy(layer);
}
