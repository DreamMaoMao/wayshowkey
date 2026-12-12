#include "devmgr.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#include "xdg-output-unstable-v1-client-protocol.h"
#include <assert.h>
#include <cairo/cairo.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <libinput.h>
#include <libudev.h>
#include <linux/input-event-codes.h>
#include <pango/pangocairo.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>
#ifndef INPUTDEVPATH
#define INPUTDEVPATH "/dev/input/"
#endif
#define WSK_PI 3.14159265358979323846
#define MOUSE_VB_XMIN 13.5568
#define MOUSE_VB_XMAX 179.8089
#define MOUSE_VB_YMIN 8.0175
#define MOUSE_VB_YMAX 177.0807
#define MOUSE_VB_WIDTH (MOUSE_VB_XMAX - MOUSE_VB_XMIN)
#define MOUSE_VB_HEIGHT (MOUSE_VB_YMAX - MOUSE_VB_YMIN)

/* ---- 共享内存 buffer 的简单封装 ---- */
struct pool_buffer {
	struct wl_buffer *buffer;
	cairo_surface_t *surface;
	cairo_t *cairo;
	void *data;
	size_t size;
	int width, height;
};

static int create_shm_file(void) {
	char name[] = "/tmp/wshowkeys-XXXXXX";
	int fd = mkstemp(name);
	if (fd < 0)
		return -1;
	unlink(name);
	return fd;
}

static bool create_buffer(struct wl_shm *shm, struct pool_buffer *buf,
						  int width, int height, uint32_t format) {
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
	buf->buffer =
		wl_shm_pool_create_buffer(pool, 0, width, height, stride, format);
	wl_shm_pool_destroy(pool);
	close(fd);

	buf->data = data;
	buf->size = size;
	buf->width = width;
	buf->height = height;
	buf->surface = cairo_image_surface_create_for_data(
		data, CAIRO_FORMAT_ARGB32, width, height, stride);
	buf->cairo = cairo_create(buf->surface);
	return true;
}

static void destroy_buffer(struct pool_buffer *buf) {
	if (buf->cairo)
		cairo_destroy(buf->cairo);
	if (buf->surface)
		cairo_surface_destroy(buf->surface);
	if (buf->buffer)
		wl_buffer_destroy(buf->buffer);
	if (buf->data)
		munmap(buf->data, buf->size);
	memset(buf, 0, sizeof(*buf));
}

/* ---- 用 Pango 计算和绘制文本 ---- */
static void get_text_size(cairo_t *cairo, const char *font, int *width,
						  int *height, int *baseline, int scale,
						  const char *fmt, ...) {
	char text[1024];
	va_list args;
	va_start(args, fmt);
	vsnprintf(text, sizeof(text), fmt, args);
	va_end(args);

	PangoLayout *layout = pango_cairo_create_layout(cairo);
	PangoFontDescription *desc = pango_font_description_from_string(font);
	pango_layout_set_font_description(layout, desc);
	pango_font_description_free(desc);
	pango_layout_set_text(layout, text, -1);

	PangoRectangle logical;
	pango_layout_get_pixel_extents(layout, NULL, &logical);
	if (width)
		*width = logical.width;
	if (height)
		*height = logical.height;
	if (baseline)
		*baseline = pango_layout_get_baseline(layout) / PANGO_SCALE;
	g_object_unref(layout);
}

static void pango_printf(cairo_t *cairo, const char *font, int scale,
						 const char *fmt, ...) {
	char text[1024];
	va_list args;
	va_start(args, fmt);
	vsnprintf(text, sizeof(text), fmt, args);
	va_end(args);

	PangoLayout *layout = pango_cairo_create_layout(cairo);
	PangoFontDescription *desc = pango_font_description_from_string(font);
	pango_layout_set_font_description(layout, desc);
	pango_font_description_free(desc);
	pango_layout_set_text(layout, text, -1);
	pango_cairo_show_layout(cairo, layout);
	g_object_unref(layout);
}

struct wsk_keypress {
	xkb_keysym_t sym;
	char name[128];
	char utf8[128];
	int render_width; /* 实际渲染像素宽度 */
	struct timespec stamp;
	struct wsk_keypress *next;
};

struct wsk_output {
	struct wl_output *output;
	int scale;
	int width, height;
	enum wl_output_subpixel subpixel;
	struct wsk_output *next;
};

struct wsk_indicator {
	bool active;
	struct timespec stamp;
};

/* ---- 整个应用的状态 ---- */
struct wsk_state {
	int devmgr;
	pid_t devmgr_pid;
	struct udev *udev;
	struct libinput *libinput;

	uint32_t foreground, background, specialfg;
	const char *font;
	int timeout;
	int length_limit; /* 最大像素宽度 */
	int mod_icon_height;
	unsigned int anchor;
	int margin;
	int screen_width, screen_height;
	bool show_mods;

	struct wl_display *display;
	struct wl_registry *registry;
	struct wl_compositor *compositor;
	struct wl_shm *shm;
	struct wl_seat *seat;
	struct wl_keyboard *keyboard;
	struct zxdg_output_manager_v1 *output_mgr;
	struct zwlr_layer_shell_v1 *layer_shell;

	struct wl_surface *keys_surface;
	struct zwlr_layer_surface_v1 *keys_layer_surface;
	uint32_t keys_width, keys_height;

	struct wl_surface *mods_surface;
	struct zwlr_layer_surface_v1 *mods_layer_surface;
	uint32_t mods_width, mods_height;
	bool keys_configured;
	bool mods_configured;

	struct wsk_output *output, *outputs;

	struct xkb_state *xkb_state;
	struct xkb_context *xkb_context;
	struct xkb_keymap *xkb_keymap;

	struct wsk_keypress *keys;
	struct timespec last_key;

	bool run;
	int ctrl_l_hold, ctrl_r_hold;
	int alt_l_hold, alt_r_hold;
	int super_l_hold, supre_r_hold;
	int shift_l_hold, shift_r_hold;

	int mouse_left, mouse_middle, mouse_right;
	int scroll_up_active;
	int scroll_down_active;
	struct timespec last_scroll;
	struct wsk_indicator indicators[12];

	char current_combination_key[128];
	char prev_combination_keye[128];
	int combination_keye_repetition;
	int repeat_suffix_nodes;

	bool pending_clear;
	bool recent_highlight;
};

/* 提前声明 */
static void clear_full_keylink(struct wsk_state *state);
static void set_dirty(struct wsk_state *state);
static void calc_key_render_width(struct wsk_state *state,
								  struct wsk_keypress *key);

static struct pool_buffer buffer_mods;
static struct pool_buffer buffer_keys;

/* 用于测量文本宽度的全局 cairo 上下文 */
static cairo_t *measure_cairo = NULL;

/* ---------- 工具函数 ---------- */
static void cairo_set_source_u32(cairo_t *cairo, uint32_t color) {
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

/* 将一些键的原始名字替换成好看一点的符号 */
static void custome_key_name(char *name) {
	if (strcmp(name, "Return") == 0) {
		strcpy(name, "⏎");
	} else if (strcmp(name, "space") == 0) {
		strcpy(name, "␣");
	} else if (strcmp(name, "Escape") == 0) {
		strcpy(name, "Esc");
	} else if (strcmp(name, "Control_L") == 0) {
		strcpy(name, "Ctrl+");
	} else if (strcmp(name, "Control_R") == 0) {
		strcpy(name, "Ctrl+");
	} else if (strcmp(name, "Alt_L") == 0 || strcmp(name, "Meta_L") == 0) {
		strcpy(name, "Alt+");
	} else if (strcmp(name, "Alt_R") == 0 || strcmp(name, "Meta_R") == 0) {
		strcpy(name, "Alt+");
	} else if (strcmp(name, "Shift_L") == 0) {
		strcpy(name, "Shift+");
	} else if (strcmp(name, "Shift_R") == 0) {
		strcpy(name, "Shift+");
	} else if (strcmp(name, "Super_L") == 0) {
		strcpy(name, "Super+");
	} else if (strcmp(name, "Super_R") == 0) {
		strcpy(name, "Super+");
	} else if (strcmp(name, "Tab") == 0) {
		strcpy(name, "Tab");
	} else if (strcmp(name, "backslash") == 0) {
		strcpy(name, "\\");
	} else if (strcmp(name, "BackSpace") == 0) {
		strcpy(name, "⌫");
	} else if (strcmp(name, "Delete") == 0) {
		strcpy(name, "Del");
	} else if (strcmp(name, "Caps_Lock") == 0) {
		strcpy(name, "Caps");
	} else if (strcmp(name, "Insert") == 0) {
		strcpy(name, "Ins");
	} else if (strcmp(name, "Prior") == 0) {
		strcpy(name, "PgUp");
	} else if (strcmp(name, "Next") == 0) {
		strcpy(name, "PgDn");
	} else if (strcmp(name, "Left") == 0) {
		strcpy(name, "⇦");
	} else if (strcmp(name, "Up") == 0) {
		strcpy(name, "⇧");
	} else if (strcmp(name, "Down") == 0) {
		strcpy(name, "⇩");
	} else if (strcmp(name, "Right") == 0) {
		strcpy(name, "⇨");
	} else if (strcmp(name, "KP_Delete") == 0) {
		strcpy(name, "(.)");
	} else if (strcmp(name, "KP_Insert") == 0) {
		strcpy(name, "0ᴷᴾ");
	} else if (strcmp(name, "KP_End") == 0) {
		strcpy(name, "1ᴷᴾ");
	} else if (strcmp(name, "KP_Down") == 0) {
		strcpy(name, "2ᴷᴾ");
	} else if (strcmp(name, "KP_Next") == 0) {
		strcpy(name, "3ᴷᴾ");
	} else if (strcmp(name, "KP_Left") == 0) {
		strcpy(name, "4ᴷᴾ");
	} else if (strcmp(name, "KP_Begin") == 0) {
		strcpy(name, "5ᴷᴾ");
	} else if (strcmp(name, "KP_Right") == 0) {
		strcpy(name, "6ᴷᴾ");
	} else if (strcmp(name, "KP_Home") == 0) {
		strcpy(name, "7ᴷᴾ");
	} else if (strcmp(name, "KP_Up") == 0) {
		strcpy(name, "8ᴷᴾ");
	} else if (strcmp(name, "KP_Prior") == 0) {
		strcpy(name, "9ᴷᴾ");
	} else if (strcmp(name, "KP_Enter") == 0) {
		strcpy(name, "⏎");
	} else if (strcmp(name, "KP_Add") == 0) {
		strcpy(name, "(+)");
	} else if (strcmp(name, "KP_Subtract") == 0) {
		strcpy(name, "(-)");
	} else if (strcmp(name, "KP_Multiply") == 0) {
		strcpy(name, "(*)");
	} else if (strcmp(name, "KP_Divide") == 0) {
		strcpy(name, "(/)");
	}
}

/* 计算某个按键在屏幕上实际渲染的像素宽度，并存入 key->render_width */
static void calc_key_render_width(struct wsk_state *state,
								  struct wsk_keypress *key) {
	if (!measure_cairo) {
		cairo_surface_t *surf =
			cairo_recording_surface_create(CAIRO_CONTENT_COLOR_ALPHA, NULL);
		measure_cairo = cairo_create(surf);
		cairo_surface_destroy(surf);
	}

	char temp_name[128];
	const char *display_text;
	if (key->utf8[0] != '\0') {
		display_text = key->utf8;
	} else {
		strcpy(temp_name, key->name);
		custome_key_name(temp_name);
		display_text = temp_name;
	}

	int w, h, bl;
	get_text_size(measure_cairo, state->font, &w, &h, &bl, 1, "%s",
				  display_text);
	key->render_width = w;
}

static void get_mod_font(const char *font, char *mod_font, size_t buf_size) {
	int size = 24;
	const char *last_space = strrchr(font, ' ');
	if (last_space && sscanf(last_space + 1, "%d", &size) == 1) {
		size = (int)(size * 0.6);
		if (size < 8)
			size = 8;
		size_t prefix_len = last_space - font;
		snprintf(mod_font, buf_size, "%.*s %d", (int)prefix_len, font, size);
		return;
	}
	snprintf(mod_font, buf_size, "Sans Bold %d", size);
}

static void get_text_metrics(cairo_t *cairo, const char *font, const char *text,
							 int scale, int *width, int *height,
							 int *baseline) {
	PangoLayout *layout = pango_cairo_create_layout(cairo);
	PangoFontDescription *desc = pango_font_description_from_string(font);
	pango_layout_set_font_description(layout, desc);
	pango_font_description_free(desc);
	pango_layout_set_text(layout, text, -1);
	PangoRectangle logical;
	pango_layout_get_pixel_extents(layout, NULL, &logical);
	*width = logical.width;
	*height = logical.height;
	*baseline = -logical.y;
	g_object_unref(layout);
}

/* ---------- 绘制函数（仅绘制内容，不负责创建缓冲区和提交） ---------- */
static double indicator_alpha(const struct wsk_indicator *indicator) {
	if (indicator->active)
		return 1.0;
	if (indicator->stamp.tv_sec == 0)
		return 0.0;

	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	double elapsed = (now.tv_sec - indicator->stamp.tv_sec) +
					 (now.tv_nsec - indicator->stamp.tv_nsec) / 1e9;
	if (elapsed < 0)
		elapsed = 0;
	if (elapsed < 1.0 / 30.0)
		return 1.0;
	if (elapsed >= 1.0)
		return 0.0;
	return 127.0 / 255.0 * (1.0 - elapsed);
}

static long indicator_age_ms(const struct wsk_indicator *indicator,
							 const struct timespec *now) {
	return (now->tv_sec - indicator->stamp.tv_sec) * 1000 +
		   (now->tv_nsec - indicator->stamp.tv_nsec) / 1000000;
}

static bool any_indicator_visible(const struct wsk_state *state) {
	if (!state->show_mods)
		return false;
	for (int i = 1; i < 12; i++) {
		if (indicator_alpha(&state->indicators[i]) > 0)
			return true;
	}
	return false;
}

static void set_indicator(struct wsk_state *state, int index, bool active) {
	if (index < 1 || index >= 12)
		return;
	state->indicators[index].active = active;
	clock_gettime(CLOCK_MONOTONIC, &state->indicators[index].stamp);
}

static void set_source_alpha(cairo_t *cairo, uint32_t color, double alpha) {
	cairo_set_source_rgba(
		cairo, ((color >> 24) & 0xFF) / 255.0, ((color >> 16) & 0xFF) / 255.0,
		((color >> 8) & 0xFF) / 255.0, ((color >> 0) & 0xFF) / 255.0 * alpha);
}

static void set_source_tinted(cairo_t *cairo, uint32_t color, double scale,
							  double alpha) {
	double r = ((color >> 24) & 0xFF) / 255.0 * scale;
	double g = ((color >> 16) & 0xFF) / 255.0 * scale;
	double b = ((color >> 8) & 0xFF) / 255.0 * scale;
	double a = ((color >> 0) & 0xFF) / 255.0 * alpha;
	cairo_set_source_rgba(cairo, r, g, b, a);
}

static void add_tinted_stop(cairo_pattern_t *pattern, double offset,
							uint32_t color, double scale, double alpha) {
	double r = ((color >> 24) & 0xFF) / 255.0 * scale;
	double g = ((color >> 16) & 0xFF) / 255.0 * scale;
	double b = ((color >> 8) & 0xFF) / 255.0 * scale;
	if (r > 1)
		r = 1;
	if (g > 1)
		g = 1;
	if (b > 1)
		b = 1;
	cairo_pattern_add_color_stop_rgba(pattern, offset, r, g, b, alpha);
}

static void draw_mouse_frame(cairo_t *cairo, uint32_t accent, double alpha) {
	cairo_save(cairo);
	cairo_set_line_width(cairo, 5.9457);
	cairo_set_line_cap(cairo, CAIRO_LINE_CAP_ROUND);

	/* Main mouse body, with a subtle fill so it reads as a physical mouse. */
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
	cairo_pattern_t *body_gradient =
		cairo_pattern_create_linear(13.6, 34.4, 113.4, 177.1);
	add_tinted_stop(body_gradient, 0.0, accent, 0.50, alpha);
	add_tinted_stop(body_gradient, 0.52, accent, 0.22, alpha);
	add_tinted_stop(body_gradient, 1.0, accent, 0.055, alpha);
	cairo_set_source(cairo, body_gradient);
	cairo_fill_preserve(cairo);
	cairo_pattern_destroy(body_gradient);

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

	/* Upper button cavity. */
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

	/* Left/right button separators. */
	cairo_set_line_width(cairo, 2.4);
	cairo_move_to(cairo, 63.5, 44.4);
	cairo_line_to(cairo, 63.5, 101.5);
	cairo_move_to(cairo, 21.9, 101.5);
	cairo_line_to(cairo, 105.1, 101.5);
	set_source_tinted(cairo, accent, 0.34, alpha);
	cairo_stroke(cairo);

	/* Always-visible scroll wheel. */
	double wheel_x = 56.9597;
	double wheel_y = 51.5702;
	double wheel_w = 13.0805;
	double wheel_h = 29.7285;
	double wheel_r = 4.7566;
	cairo_new_sub_path(cairo);
	cairo_arc(cairo, wheel_x + wheel_w - wheel_r, wheel_y + wheel_r, wheel_r,
			  -WSK_PI / 2, 0);
	cairo_arc(cairo, wheel_x + wheel_w - wheel_r, wheel_y + wheel_h - wheel_r,
			  wheel_r, 0, WSK_PI / 2);
	cairo_arc(cairo, wheel_x + wheel_r, wheel_y + wheel_h - wheel_r, wheel_r,
			  WSK_PI / 2, WSK_PI);
	cairo_arc(cairo, wheel_x + wheel_r, wheel_y + wheel_r, wheel_r, WSK_PI,
			  3 * WSK_PI / 2);
	cairo_close_path(cairo);
	cairo_pattern_t *wheel_gradient = cairo_pattern_create_linear(
		wheel_x, wheel_y, wheel_x, wheel_y + wheel_h);
	add_tinted_stop(wheel_gradient, 0.0, accent, 0.32, alpha);
	add_tinted_stop(wheel_gradient, 1.0, accent, 0.055, alpha);
	cairo_set_source(cairo, wheel_gradient);
	cairo_fill_preserve(cairo);
	cairo_pattern_destroy(wheel_gradient);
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
	double w = 13.0805;
	double h = 29.7285;
	double r = 4.7566;
	cairo_new_sub_path(cairo);
	cairo_arc(cairo, x + w - r, y + r, r, -WSK_PI / 2, 0);
	cairo_arc(cairo, x + w - r, y + h - r, r, 0, WSK_PI / 2);
	cairo_arc(cairo, x + r, y + h - r, r, WSK_PI / 2, WSK_PI);
	cairo_arc(cairo, x + r, y + r, r, WSK_PI, 3 * WSK_PI / 2);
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

static void draw_mod_key(cairo_t *cairo, const char *label, double x, double y,
						 double width, double height, double font_pixels,
						 uint32_t color, double alpha) {
	if (alpha <= 0)
		return;
	set_source_alpha(cairo, color, alpha);
	cairo_set_line_width(cairo, 1.2);
	cairo_rectangle(cairo, x, y, width, height);
	cairo_fill_preserve(cairo);
	cairo_stroke(cairo);

	PangoLayout *layout = pango_cairo_create_layout(cairo);
	PangoFontDescription *desc = pango_font_description_new();
	pango_font_description_set_family(desc, "Sans");
	pango_font_description_set_weight(desc, PANGO_WEIGHT_BOLD);
	pango_font_description_set_absolute_size(desc, font_pixels * PANGO_SCALE);
	pango_layout_set_font_description(layout, desc);
	pango_font_description_free(desc);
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

static void render_mods_only(cairo_t *cairo, struct wsk_state *state, int scale,
							 uint32_t *width, uint32_t *height) {
	double pixel_height = state->mods_height * scale;
	double padding = 2 * scale;
	double svg_scale = (pixel_height - 2 * padding) / MOUSE_VB_HEIGHT;
	*width = state->mods_width * scale;
	*height = pixel_height;

	bool indicator_visible = any_indicator_visible(state);
	if (!state->keys && !indicator_visible)
		return;

	cairo_push_group(cairo);
	cairo_save(cairo);
	cairo_translate(cairo, padding - MOUSE_VB_XMIN * svg_scale,
					padding - MOUSE_VB_YMIN * svg_scale);
	cairo_scale(cairo, svg_scale, svg_scale);
	uint32_t highlight_color = state->specialfg;
	if (state->show_mods)
		draw_mouse_frame(cairo, state->specialfg, 1.0);
	double alpha = indicator_alpha(&state->indicators[1]);
	if (state->show_mods && alpha > 0)
		draw_left_button(cairo, highlight_color, alpha);
	alpha = indicator_alpha(&state->indicators[2]);
	if (state->show_mods && alpha > 0)
		draw_middle_button(cairo, highlight_color, alpha);
	alpha = indicator_alpha(&state->indicators[3]);
	if (state->show_mods && alpha > 0)
		draw_right_button(cairo, highlight_color, alpha);
	if (state->show_mods) {
		for (int button = 4; button <= 7; button++) {
			alpha = indicator_alpha(&state->indicators[button]);
			if (alpha > 0) {
				draw_scroll_path(cairo, highlight_color, button, 5.9457, alpha);
			}
		}
	}
	cairo_restore(cairo);

	if (state->show_mods) {
		double font_pixels = 18.0 * svg_scale;
		double x_offset = padding - MOUSE_VB_XMIN * svg_scale;
		double y_offset = padding - MOUSE_VB_YMIN * svg_scale;
		alpha = indicator_alpha(&state->indicators[8]);
		draw_mod_key(cairo, "Ctrl", x_offset + 127.0 * svg_scale,
					 y_offset + 30.0 * svg_scale, 50.0 * svg_scale,
					 32.0 * svg_scale, font_pixels, highlight_color, alpha);
		alpha = indicator_alpha(&state->indicators[11]);
		draw_mod_key(cairo, "Super", x_offset + 120.0 * svg_scale,
					 y_offset + 68.0 * svg_scale, 60.0 * svg_scale,
					 32.0 * svg_scale, font_pixels, highlight_color, alpha);
		alpha = indicator_alpha(&state->indicators[9]);
		draw_mod_key(cairo, "Alt", x_offset + 130.0 * svg_scale,
					 y_offset + 106.0 * svg_scale, 44.0 * svg_scale,
					 32.0 * svg_scale, font_pixels, highlight_color, alpha);
		alpha = indicator_alpha(&state->indicators[10]);
		draw_mod_key(cairo, "Shift", x_offset + 120.0 * svg_scale,
					 y_offset + 144.0 * svg_scale, 60.0 * svg_scale,
					 29.0 * svg_scale, font_pixels, highlight_color, alpha);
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

static bool key_name_is_modifier(const char *name) {
	return strcmp(name, "Control_L") == 0 || strcmp(name, "Control_R") == 0 ||
		   strcmp(name, "Alt_L") == 0 || strcmp(name, "Alt_R") == 0 ||
		   strcmp(name, "Meta_L") == 0 || strcmp(name, "Meta_R") == 0 ||
		   strcmp(name, "Shift_L") == 0 || strcmp(name, "Shift_R") == 0 ||
		   strcmp(name, "Super_L") == 0 || strcmp(name, "Super_R") == 0;
}

static bool key_name_is_repeat_marker(const char *name) {
	return ((unsigned char)name[0] == 0xE2 && (unsigned char)name[1] == 0x82 &&
			(unsigned char)name[2] >= 0x80 && (unsigned char)name[2] <= 0x93);
}

static bool append_text(char *text, size_t size, const char *value) {
	size_t used = strlen(text);
	size_t len = strlen(value);
	if (used + len >= size)
		return false;
	memcpy(text + used, value, len + 1);
	return true;
}

static void append_char(char *text, size_t size, char value) {
	size_t used = strlen(text);
	if (used + 1 >= size)
		return;
	text[used] = value;
	text[used + 1] = '\0';
}

static void render_keys_only(cairo_t *cairo, struct wsk_state *state, int scale,
							 uint32_t *width, uint32_t *height) {
	char text[8192] = "";
	size_t recent_offset = 0;
	bool recent_found = false;
	bool previous_modifier = false;
	bool previous_spaced = false;
	struct {
		int start, end;
	} special_ranges[256];
	size_t special_count = 0;
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);

	for (struct wsk_keypress *key = state->keys; key; key = key->next) {
		char name_buf[128];
		const char *display_text;
		bool modifier = key_name_is_modifier(key->name);
		bool continuation = key_name_is_repeat_marker(key->name);
		bool special = key->utf8[0] == '\0' && !modifier && !continuation;
		if (key->utf8[0] != '\0') {
			display_text = key->utf8;
		} else {
			snprintf(name_buf, sizeof(name_buf), "%s", key->name);
			custome_key_name(name_buf);
			display_text = name_buf;
		}

		long age_ms = (now.tv_sec - key->stamp.tv_sec) * 1000 +
					  (now.tv_nsec - key->stamp.tv_nsec) / 1000000;
		if (!recent_found && age_ms >= 0 && age_ms < 100) {
			recent_offset = strlen(text);
			recent_found = true;
		}

		if (strlen(text) > 0 && !continuation) {
			if (modifier && !previous_modifier)
				append_char(text, sizeof(text), ' ');
			else if (!modifier && !previous_modifier &&
					 (special || previous_spaced))
				append_char(text, sizeof(text), ' ');
		}
		size_t token_start = strlen(text);
		if (!append_text(text, sizeof(text), display_text))
			break;
		if (key->utf8[0] == '\0' &&
			special_count <
				sizeof(special_ranges) / sizeof(special_ranges[0])) {
			special_ranges[special_count].start = token_start;
			special_ranges[special_count].end = strlen(text);
			special_count++;
		}
		previous_modifier = modifier;
		previous_spaced = special;
	}

	size_t text_len = strlen(text);
	*width = 0;
	*height = 0;
	if (text_len == 0)
		return;

	PangoLayout *layout = pango_cairo_create_layout(cairo);
	PangoFontDescription *desc =
		pango_font_description_from_string(state->font);
	pango_layout_set_font_description(layout, desc);
	pango_font_description_free(desc);
	pango_layout_set_text(layout, text, -1);
	pango_layout_set_single_paragraph_mode(layout, TRUE);

	if (recent_found || special_count > 0) {
		PangoAttrList *attrs = pango_attr_list_new();
		if (recent_found && recent_offset < text_len) {
			PangoAttribute *underline =
				pango_attr_underline_new(PANGO_UNDERLINE_SINGLE);
			underline->start_index = recent_offset;
			underline->end_index = G_MAXUINT;
			pango_attr_list_insert(attrs, underline);
		}
		for (size_t i = 0; i < special_count; i++) {
			PangoAttribute *foreground = pango_attr_foreground_new(
				((state->specialfg >> 24) & 0xFF) * 257,
				((state->specialfg >> 16) & 0xFF) * 257,
				((state->specialfg >> 8) & 0xFF) * 257);
			foreground->start_index = special_ranges[i].start;
			foreground->end_index = special_ranges[i].end;
			pango_attr_list_insert(attrs, foreground);
			PangoAttribute *alpha = pango_attr_foreground_alpha_new(
				(state->specialfg & 0xFF) * 257);
			alpha->start_index = special_ranges[i].start;
			alpha->end_index = special_ranges[i].end;
			pango_attr_list_insert(attrs, alpha);
		}
		pango_layout_set_attributes(layout, attrs);
		pango_attr_list_unref(attrs);
	}

	int text_height = 0;
	pango_layout_get_pixel_size(layout, NULL, &text_height);
	int padding = 2 * scale;
	int mouse_gap = 10 * scale;
	int icon_height =
		state->show_mods ? state->mod_icon_height * scale : text_height;
	int overlay_height = text_height > icon_height ? text_height : icon_height;
	int indicator_width = state->show_mods
							  ? (int)((icon_height - 4 * scale) *
										  MOUSE_VB_WIDTH / MOUSE_VB_HEIGHT +
									  4 * scale)
							  : 0;
	int fixed_width =
		(state->length_limit > 0 ? state->length_limit : 800) * scale;
	int text_width = fixed_width - indicator_width - padding - mouse_gap;
	if (text_width < 1)
		text_width = 1;
	pango_layout_set_width(layout, text_width * PANGO_SCALE);
	pango_layout_set_alignment(layout, PANGO_ALIGN_CENTER);
	pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_START);
	PangoRectangle ink;
	pango_layout_get_pixel_extents(layout, &ink, NULL);
	if (state->show_mods) {
		state->mods_width = indicator_width;
		state->mods_height = icon_height;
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

	cairo_set_source_u32(cairo, state->foreground);
	cairo_move_to(cairo, padding, text_y);
	pango_cairo_show_layout(cairo, layout);
	g_object_unref(layout);
}

/* ---------- 核心渲染：同时处理尺寸变化与缓冲区提交 ---------- */
static void render_mods_frame(struct wsk_state *state) {
	if (!state->show_mods || !state->mods_surface || !state->mods_configured ||
		!state->mods_width || !state->mods_height)
		return;
	int scale = state->output ? state->output->scale : 1;

	cairo_surface_t *recorder =
		cairo_recording_surface_create(CAIRO_CONTENT_COLOR_ALPHA, NULL);
	cairo_t *cairo = cairo_create(recorder);
	cairo_set_antialias(cairo, CAIRO_ANTIALIAS_BEST);
	cairo_font_options_t *fo = cairo_font_options_create();
	cairo_font_options_set_hint_style(fo, CAIRO_HINT_STYLE_FULL);
	cairo_font_options_set_antialias(fo, CAIRO_ANTIALIAS_SUBPIXEL);
	if (state->output)
		cairo_font_options_set_subpixel_order(
			fo, to_cairo_subpixel_order(state->output->subpixel));
	cairo_set_font_options(cairo, fo);
	cairo_font_options_destroy(fo);
	cairo_save(cairo);
	cairo_set_operator(cairo, CAIRO_OPERATOR_CLEAR);
	cairo_paint(cairo);
	cairo_restore(cairo);

	uint32_t w, h;
	render_mods_only(cairo, state, scale, &w, &h);

	if (!create_buffer(state->shm, &buffer_mods, state->mods_width * scale,
					   state->mods_height * scale, WL_SHM_FORMAT_ARGB8888)) {
		cairo_destroy(cairo);
		cairo_surface_destroy(recorder);
		return;
	}
	cairo_t *shm = buffer_mods.cairo;
	cairo_save(shm);
	cairo_set_operator(shm, CAIRO_OPERATOR_CLEAR);
	cairo_paint(shm);
	cairo_restore(shm);
	cairo_set_source_surface(shm, recorder, 0.0, 0.0);
	cairo_paint(shm);

	wl_surface_set_buffer_scale(state->mods_surface, scale);
	wl_surface_attach(state->mods_surface, buffer_mods.buffer, 0, 0);
	wl_surface_damage_buffer(state->mods_surface, 0, 0,
							 state->mods_width * scale,
							 state->mods_height * scale);
	wl_surface_commit(state->mods_surface);
	destroy_buffer(&buffer_mods);

	cairo_destroy(cairo);
	cairo_surface_destroy(recorder);
}

static void render_keys_frame(struct wsk_state *state) {
	if (!state->keys_surface || !state->keys_configured)
		return;
	int scale = state->output ? state->output->scale : 1;

	cairo_surface_t *recorder =
		cairo_recording_surface_create(CAIRO_CONTENT_COLOR_ALPHA, NULL);
	cairo_t *cairo = cairo_create(recorder);
	cairo_set_antialias(cairo, CAIRO_ANTIALIAS_BEST);
	cairo_font_options_t *fo = cairo_font_options_create();
	cairo_font_options_set_hint_style(fo, CAIRO_HINT_STYLE_FULL);
	cairo_font_options_set_antialias(fo, CAIRO_ANTIALIAS_SUBPIXEL);
	if (state->output)
		cairo_font_options_set_subpixel_order(
			fo, to_cairo_subpixel_order(state->output->subpixel));
	cairo_set_font_options(cairo, fo);
	cairo_font_options_destroy(fo);
	cairo_save(cairo);
	cairo_set_operator(cairo, CAIRO_OPERATOR_CLEAR);
	cairo_paint(cairo);
	cairo_restore(cairo);

	bool indicator_visible = any_indicator_visible(state);
	uint32_t content_width = state->keys_width * scale;
	uint32_t content_height = state->keys_height * scale;
	if (state->keys || indicator_visible) {
		cairo_set_operator(cairo, CAIRO_OPERATOR_SOURCE);
		cairo_set_source_u32(cairo, state->background);
		cairo_paint(cairo);
		cairo_set_operator(cairo, CAIRO_OPERATOR_OVER);

		if (state->keys) {
			uint32_t w, h;
			render_keys_only(cairo, state, scale, &w, &h);
			content_width = w;
			content_height = h;
		} else {
			int text_height;
			get_text_size(cairo, state->font, NULL, &text_height, NULL, scale,
						  "M");
			int icon_height =
				state->show_mods ? state->mod_icon_height * scale : text_height;
			int overlay_height =
				text_height > icon_height ? text_height : icon_height;
			int indicator_width =
				state->show_mods ? (int)((icon_height - 4 * scale) *
											 MOUSE_VB_WIDTH / MOUSE_VB_HEIGHT +
										 4 * scale)
								 : 0;
			content_width =
				(state->length_limit > 0 ? state->length_limit : 800) * scale;
			content_height = overlay_height;
			if (state->show_mods) {
				state->mods_width = indicator_width;
				state->mods_height = icon_height;
			}
		}
	}

	uint32_t new_w = (content_width + scale - 1) / scale;
	uint32_t new_h = (content_height + scale - 1) / scale;
	if (new_w < 1)
		new_w = 1;
	if (new_h < 1)
		new_h = 1;
	if ((state->keys || indicator_visible) &&
		(new_w != state->keys_width || new_h != state->keys_height)) {
		state->keys_width = new_w;
		state->keys_height = new_h;
		zwlr_layer_surface_v1_set_size(state->keys_layer_surface, new_w, new_h);
	}

	if (!create_buffer(state->shm, &buffer_keys, state->keys_width * scale,
					   state->keys_height * scale, WL_SHM_FORMAT_ARGB8888)) {
		cairo_destroy(cairo);
		cairo_surface_destroy(recorder);
		return;
	}
	cairo_t *shm = buffer_keys.cairo;
	cairo_save(shm);
	cairo_set_operator(shm, CAIRO_OPERATOR_CLEAR);
	cairo_paint(shm);
	cairo_restore(shm);
	cairo_set_source_surface(shm, recorder, 0.0, 0.0);
	cairo_paint(shm);

	wl_surface_set_buffer_scale(state->keys_surface, scale);
	wl_surface_attach(state->keys_surface, buffer_keys.buffer, 0, 0);
	wl_surface_damage_buffer(state->keys_surface, 0, 0,
							 state->keys_width * scale,
							 state->keys_height * scale);
	wl_surface_commit(state->keys_surface);
	destroy_buffer(&buffer_keys);

	cairo_destroy(cairo);
	cairo_surface_destroy(recorder);
}

static void update_mods_geometry(struct wsk_state *state) {
	if (!state->mods_layer_surface || !state->mods_width || !state->mods_height)
		return;

	int left_margin = 0;
	if (state->anchor & ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT)
		left_margin =
			state->margin + (int)state->keys_width - (int)state->mods_width;
	else if (state->anchor & ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT)
		left_margin =
			state->screen_width - state->margin - (int)state->mods_width;
	else
		left_margin = (state->screen_width - (int)state->keys_width) / 2 +
					  (int)state->keys_width - (int)state->mods_width;
	if (left_margin < 0)
		left_margin = 0;

	int top_margin =
		(state->anchor & ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP) ? state->margin : 0;
	int bottom_margin = (state->anchor & ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM)
							? state->margin
							: 0;
	int vertical_extra =
		((int)state->keys_height - (int)state->mods_height) / 2;
	if (vertical_extra > 0) {
		top_margin += vertical_extra;
		bottom_margin += vertical_extra;
	}
	uint32_t mods_anchor =
		(state->anchor & (ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
						  ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM)) |
		ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT;
	zwlr_layer_surface_v1_set_anchor(state->mods_layer_surface, mods_anchor);
	zwlr_layer_surface_v1_set_margin(state->mods_layer_surface, top_margin, 0,
									 bottom_margin, left_margin);
	zwlr_layer_surface_v1_set_size(state->mods_layer_surface, state->mods_width,
								   state->mods_height);
}

static void set_dirty(struct wsk_state *state) {
	render_keys_frame(state);
	if (state->show_mods) {
		update_mods_geometry(state);
		render_mods_frame(state);
	}
}

/* ---------- Layer surface 回调（仅处理合成器触发的尺寸确认） ---------- */
static void mods_layer_surface_configure(void *data,
										 struct zwlr_layer_surface_v1 *surface,
										 uint32_t serial, uint32_t width,
										 uint32_t height) {
	struct wsk_state *state = data;
	state->mods_configured = true;
	if (width != state->mods_width || height != state->mods_height) {
		state->mods_width = width;
		state->mods_height = height;
	}
	zwlr_layer_surface_v1_ack_configure(surface, serial);
	render_mods_frame(state);
}
static void mods_layer_surface_closed(void *data,
									  struct zwlr_layer_surface_v1 *surface) {
	struct wsk_state *state = data;
	state->run = false;
}
static const struct zwlr_layer_surface_v1_listener mods_layer_surface_listener =
	{
		.configure = mods_layer_surface_configure,
		.closed = mods_layer_surface_closed,
};

static void keys_layer_surface_configure(void *data,
										 struct zwlr_layer_surface_v1 *surface,
										 uint32_t serial, uint32_t width,
										 uint32_t height) {
	struct wsk_state *state = data;
	state->keys_configured = true;
	if (width != state->keys_width || height != state->keys_height) {
		state->keys_width = width;
		state->keys_height = height;
	}
	zwlr_layer_surface_v1_ack_configure(surface, serial);
	render_keys_frame(state);
}
static void keys_layer_surface_closed(void *data,
									  struct zwlr_layer_surface_v1 *surface) {
	/* ignored */
}
static const struct zwlr_layer_surface_v1_listener keys_layer_surface_listener =
	{
		.configure = keys_layer_surface_configure,
		.closed = keys_layer_surface_closed,
};

static void surface_enter(void *data, struct wl_surface *wl_surface,
						  struct wl_output *output) {
	struct wsk_state *state = data;
	struct wsk_output *out = state->outputs;
	while (out && out->output != output)
		out = out->next;
	if (out)
		state->output = out;
}
static void surface_leave(void *data, struct wl_surface *wl_surface,
						  struct wl_output *output) {}
static const struct wl_surface_listener wl_surface_listener = {
	.enter = surface_enter,
	.leave = surface_leave,
};

/* ---------- 键盘相关（Wayland 协议，实际输入走 libinput） ---------- */
static void keyboard_keymap(void *data, struct wl_keyboard *wl_keyboard,
							uint32_t format, int32_t fd, uint32_t size) {
	struct wsk_state *state = data;
	char *map_shm = mmap(NULL, size, PROT_READ, MAP_SHARED, fd, 0);
	if (map_shm == MAP_FAILED) {
		close(fd);
		fprintf(stderr, "Unable to mmap keymap: %s", strerror(errno));
		return;
	}
	if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
		munmap(map_shm, size);
		close(fd);
		return;
	}
	struct xkb_keymap *keymap = xkb_keymap_new_from_string(
		state->xkb_context, map_shm, XKB_KEYMAP_FORMAT_TEXT_V1,
		XKB_KEYMAP_COMPILE_NO_FLAGS);
	munmap(map_shm, size);
	close(fd);
	struct xkb_state *xkb_state = xkb_state_new(keymap);
	xkb_keymap_unref(state->xkb_keymap);
	xkb_state_unref(state->xkb_state);
	state->xkb_keymap = keymap;
	state->xkb_state = xkb_state;
}
static void keyboard_enter(void *data, struct wl_keyboard *wl_keyboard,
						   uint32_t serial, struct wl_surface *surface,
						   struct wl_array *keys) {}
static void keyboard_leave(void *data, struct wl_keyboard *wl_keyboard,
						   uint32_t serial, struct wl_surface *surface) {}
static void keyboard_key(void *data, struct wl_keyboard *wl_keyboard,
						 uint32_t serial, uint32_t time, uint32_t key,
						 uint32_t state) {}
static void keyboard_modifiers(void *data, struct wl_keyboard *wl_keyboard,
							   uint32_t serial, uint32_t mods_depressed,
							   uint32_t mods_latched, uint32_t mods_locked,
							   uint32_t group) {}
static void keyboard_repeat_info(void *data, struct wl_keyboard *wl_keyboard,
								 int32_t rate, int32_t delay) {}
static const struct wl_keyboard_listener wl_keyboard_listener = {
	.keymap = keyboard_keymap,
	.enter = keyboard_enter,
	.leave = keyboard_leave,
	.key = keyboard_key,
	.modifiers = keyboard_modifiers,
	.repeat_info = keyboard_repeat_info,
};

/* ---------- Seat ---------- */
static void seat_capabilities(void *data, struct wl_seat *wl_seat,
							  uint32_t capabilities) {
	struct wsk_state *state = data;
	if (state->keyboard)
		return;
	if (!(capabilities & WL_SEAT_CAPABILITY_KEYBOARD)) {
		fprintf(stderr, "wl_seat does not support keyboard\n");
		state->run = false;
		return;
	}
	state->keyboard = wl_seat_get_keyboard(wl_seat);
	wl_keyboard_add_listener(state->keyboard, &wl_keyboard_listener, state);
}
static void seat_name(void *data, struct wl_seat *wl_seat, const char *name) {
	struct wsk_state *state = data;
	if (libinput_udev_assign_seat(state->libinput, "seat0") != 0) {
		fprintf(stderr, "Failed to assign libinput seat\n");
		state->run = false;
	}
}
static const struct wl_seat_listener wl_seat_listener = {
	.capabilities = seat_capabilities,
	.name = seat_name,
};

/* ---------- Output ---------- */
static void output_geometry(void *data, struct wl_output *wl_output, int32_t x,
							int32_t y, int32_t physical_width,
							int32_t physical_height, int32_t subpixel,
							const char *make, const char *model,
							int32_t transform) {
	struct wsk_output *output = data;
	output->subpixel = subpixel;
}
static void output_mode(void *data, struct wl_output *wl_output, uint32_t flags,
						int32_t width, int32_t height, int32_t refresh) {
	struct wsk_output *output = data;
	output->width = width;
	output->height = height;
}
static void output_done(void *data, struct wl_output *wl_output) {}
static void output_scale(void *data, struct wl_output *wl_output,
						 int32_t factor) {
	struct wsk_output *output = data;
	output->scale = factor;
}
static const struct wl_output_listener wl_output_listener = {
	.geometry = output_geometry,
	.mode = output_mode,
	.done = output_done,
	.scale = output_scale,
};

/* ---------- Registry ---------- */
static void registry_global(void *data, struct wl_registry *wl_registry,
							uint32_t name, const char *interface,
							uint32_t version) {
	struct wsk_state *state = data;
	if (strcmp(interface, wl_compositor_interface.name) == 0) {
		state->compositor =
			wl_registry_bind(wl_registry, name, &wl_compositor_interface, 4);
	} else if (strcmp(interface, wl_shm_interface.name) == 0) {
		state->shm = wl_registry_bind(wl_registry, name, &wl_shm_interface, 1);
	} else if (strcmp(interface, wl_seat_interface.name) == 0) {
		state->seat =
			wl_registry_bind(wl_registry, name, &wl_seat_interface, 5);
	} else if (strcmp(interface, zxdg_output_manager_v1_interface.name) == 0) {
		state->output_mgr = wl_registry_bind(
			wl_registry, name, &zxdg_output_manager_v1_interface, 1);
	} else if (strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0) {
		state->layer_shell = wl_registry_bind(
			wl_registry, name, &zwlr_layer_shell_v1_interface, 1);
	} else if (strcmp(interface, wl_output_interface.name) == 0) {
		struct wsk_output *output = calloc(1, sizeof(struct wsk_output));
		output->output =
			wl_registry_bind(wl_registry, name, &wl_output_interface, 3);
		output->scale = 1;
		struct wsk_output **link = &state->outputs;
		while (*link)
			link = &(*link)->next;
		*link = output;
		wl_output_add_listener(output->output, &wl_output_listener, output);
		if (!state->output)
			state->output = output;
	}
}
static void registry_global_remove(void *data, struct wl_registry *wl_registry,
								   uint32_t name) {}
static const struct wl_registry_listener registry_listener = {
	.global = registry_global,
	.global_remove = registry_global_remove,
};

/* ---------- 按键组合显示与重复检测 ---------- */
static int caculat_del_charnum_of_int(int num) {
	int count = 0;
	if (num == 1)
		return 0;
	while (num != 0) {
		num /= 10;
		++count;
	}
	return count + 2;
}
static int caculat_add_charnum_of_int(int num) {
	int count = 0;
	while (num != 0) {
		num /= 10;
		++count;
	}
	return count + 1;
}
static void del_last_key(struct wsk_state *state, int n) {
	while (n > 0) {
		struct wsk_keypress **link = &state->keys;
		while (*link) {
			struct wsk_keypress **next = &(*link)->next;
			if (*next == NULL) {
				free(*link);
				*link = NULL;
				break;
			}
			link = next;
		}
		n--;
	}
}
static void attach_to_last(struct wsk_state *state, struct wsk_keypress *key) {
	struct wsk_keypress **attach = &state->keys;
	while (*attach)
		attach = &(*attach)->next;
	*attach = key;
}
static void change_numchar_to_special(char *target, char numchar) {
	switch (numchar) {
	case '0':
		strcpy(target, "₀");
		break;
	case '1':
		strcpy(target, "₁");
		break;
	case '2':
		strcpy(target, "₂");
		break;
	case '3':
		strcpy(target, "₃");
		break;
	case '4':
		strcpy(target, "₄");
		break;
	case '5':
		strcpy(target, "₅");
		break;
	case '6':
		strcpy(target, "₆");
		break;
	case '7':
		strcpy(target, "₇");
		break;
	case '8':
		strcpy(target, "₈");
		break;
	case '9':
		strcpy(target, "₉");
		break;
	}
}
static int attach_repeat_flag(struct wsk_state *state, int num) {
	int node_count = 0;
	struct wsk_keypress *repeat_flag = calloc(1, sizeof(struct wsk_keypress));
	clock_gettime(CLOCK_MONOTONIC, &repeat_flag->stamp);
	strcpy(repeat_flag->name, "ₓ");
	calc_key_render_width(state, repeat_flag);
	attach_to_last(state, repeat_flag);
	node_count++;

	char repeat_num_char[32];
	snprintf(repeat_num_char, sizeof(repeat_num_char), "%d", num);
	for (size_t i = 0; repeat_num_char[i]; i++) {
		struct wsk_keypress *repeat_num =
			calloc(1, sizeof(struct wsk_keypress));
		clock_gettime(CLOCK_MONOTONIC, &repeat_num->stamp);
		change_numchar_to_special(repeat_num->name, repeat_num_char[i]);
		calc_key_render_width(state, repeat_num);
		attach_to_last(state, repeat_num);
		node_count++;
	}
	return node_count;
}

static void clear_full_keylink(struct wsk_state *state) {
	struct wsk_keypress *key = state->keys;
	while (key) {
		struct wsk_keypress *next = key->next;
		free(key);
		key = next;
	}
	state->combination_keye_repetition = 1;
	state->repeat_suffix_nodes = 0;
	memset(state->current_combination_key, 0,
		   sizeof(state->current_combination_key));
	memset(state->prev_combination_keye, 0,
		   sizeof(state->prev_combination_keye));
	state->keys = NULL;
	state->pending_clear = false;
	state->recent_highlight = false;
	set_dirty(state);
}

static void safe_strcat(char *dest, size_t dest_size, const char *src) {
	size_t dest_len = strlen(dest);
	if (dest_len < dest_size) {
		snprintf(dest + dest_len, dest_size - dest_len, "%s", src);
	}
}

static void handle_libinput_event(struct wsk_state *state,
								  struct libinput_event *event) {
	if (libinput_event_get_type(event) == LIBINPUT_EVENT_POINTER_BUTTON) {
		struct libinput_event_pointer *pev =
			libinput_event_get_pointer_event(event);
		uint32_t button = libinput_event_pointer_get_button(pev);
		enum libinput_button_state bstate =
			libinput_event_pointer_get_button_state(pev);
		int pressed = (bstate == LIBINPUT_BUTTON_STATE_PRESSED);
		switch (button) {
		case BTN_LEFT:
			state->mouse_left = pressed;
			set_indicator(state, 1, pressed);
			break;
		case BTN_MIDDLE:
			state->mouse_middle = pressed;
			set_indicator(state, 2, pressed);
			break;
		case BTN_RIGHT:
			state->mouse_right = pressed;
			set_indicator(state, 3, pressed);
			break;
		default:
			return;
		}
		set_dirty(state);
		return;
	}

	if (libinput_event_get_type(event) == LIBINPUT_EVENT_POINTER_AXIS) {
		struct libinput_event_pointer *pev =
			libinput_event_get_pointer_event(event);
		double value = libinput_event_pointer_get_axis_value(
			pev, LIBINPUT_POINTER_AXIS_SCROLL_VERTICAL);
		if (value > 0.0) {
			state->scroll_down_active = 1;
			state->scroll_up_active = 0;
			set_indicator(state, 5, true);
		} else if (value < 0.0) {
			state->scroll_up_active = 1;
			state->scroll_down_active = 0;
			set_indicator(state, 4, true);
		}
		if (value != 0.0) {
			clock_gettime(CLOCK_MONOTONIC, &state->last_scroll);
			set_dirty(state);
		}
		double horizontal = 0.0;
		if (libinput_event_pointer_has_axis(
				pev, LIBINPUT_POINTER_AXIS_SCROLL_HORIZONTAL))
			horizontal = libinput_event_pointer_get_axis_value(
				pev, LIBINPUT_POINTER_AXIS_SCROLL_HORIZONTAL);
		if (horizontal > 0.0) {
			set_indicator(state, 7, true);
			clock_gettime(CLOCK_MONOTONIC, &state->last_scroll);
			set_dirty(state);
		} else if (horizontal < 0.0) {
			set_indicator(state, 6, true);
			clock_gettime(CLOCK_MONOTONIC, &state->last_scroll);
			set_dirty(state);
		}
		return;
	}

	if (!state->xkb_state)
		return;
	if (libinput_event_get_type(event) != LIBINPUT_EVENT_KEYBOARD_KEY)
		return;

	if (state->pending_clear) {
		clear_full_keylink(state);
	}

	struct libinput_event_keyboard *kbevent =
		libinput_event_get_keyboard_event(event);
	uint32_t keycode = libinput_event_keyboard_get_key(kbevent) + 8;
	enum libinput_key_state key_state =
		libinput_event_keyboard_get_key_state(kbevent);

	xkb_state_update_key(
		state->xkb_state, keycode,
		key_state == LIBINPUT_KEY_STATE_RELEASED ? XKB_KEY_UP : XKB_KEY_DOWN);

	xkb_keysym_t keysym = xkb_state_key_get_one_sym(state->xkb_state, keycode);
	bool pressed = key_state == LIBINPUT_KEY_STATE_PRESSED;
	if (pressed)
		state->recent_highlight = true;
	struct wsk_keypress *keypress = calloc(1, sizeof(struct wsk_keypress));
	assert(keypress);
	clock_gettime(CLOCK_MONOTONIC, &keypress->stamp);
	keypress->sym = keysym;
	xkb_keysym_get_name(keypress->sym, keypress->name, sizeof(keypress->name));
	if (strcmp(keypress->name, "Control_L") == 0 ||
		strcmp(keypress->name, "Control_R") == 0)
		set_indicator(state, 8, pressed);
	else if (strcmp(keypress->name, "Alt_L") == 0 ||
			 strcmp(keypress->name, "Alt_R") == 0 ||
			 strcmp(keypress->name, "Meta_L") == 0 ||
			 strcmp(keypress->name, "Meta_R") == 0)
		set_indicator(state, 9, pressed);
	else if (strcmp(keypress->name, "Super_L") == 0 ||
			 strcmp(keypress->name, "Super_R") == 0)
		set_indicator(state, 11, pressed);
	else if (strcmp(keypress->name, "Shift_L") == 0 ||
			 strcmp(keypress->name, "Shift_R") == 0)
		set_indicator(state, 10, pressed);

	if (xkb_state_key_get_utf8(state->xkb_state, keycode, keypress->utf8,
							   sizeof(keypress->utf8)) <= 0 ||
		keypress->utf8[0] <= ' ') {
		keypress->utf8[0] = '\0';
	}

	// 强制清空 Delete 和 KP_Delete 的 utf8，避免被当成可打印字符
	if (keysym == XKB_KEY_Delete || keysym == XKB_KEY_KP_Delete) {
		keypress->utf8[0] = '\0';
	}

	calc_key_render_width(state, keypress);

	memset(state->current_combination_key, 0,
		   sizeof(state->current_combination_key));
	int special_key_num = 0;

	switch (key_state) {
	case LIBINPUT_KEY_STATE_RELEASED:
		if (strlen(keypress->name) > 2 &&
			strstr("Control_LControl_RAlt_LAlt_RSuper_LSuper_RShift_LShift_"
				   "RMeta_LMeta_R",
				   keypress->name)) {
			if (strcmp(keypress->name, "Control_L") == 0)
				state->ctrl_l_hold = 0;
			else if (strcmp(keypress->name, "Control_R") == 0)
				state->ctrl_r_hold = 0;
			else if (strcmp(keypress->name, "Alt_L") == 0 ||
					 strcmp(keypress->name, "Meta_L") == 0)
				state->alt_l_hold = 0;
			else if (strcmp(keypress->name, "Alt_R") == 0 ||
					 strcmp(keypress->name, "Meta_R") == 0)
				state->alt_r_hold = 0;
			else if (strcmp(keypress->name, "Super_L") == 0)
				state->super_l_hold = 0;
			else if (strcmp(keypress->name, "Super_R") == 0)
				state->supre_r_hold = 0;
			else if (strcmp(keypress->name, "Shift_L") == 0)
				state->shift_l_hold = 0;
			else if (strcmp(keypress->name, "Shift_R") == 0)
				state->shift_r_hold = 0;
		}
		break;
	case LIBINPUT_KEY_STATE_PRESSED:
		if (strlen(keypress->name) > 2 &&
			strstr("Control_LControl_RAlt_LAlt_RSuper_LSuper_RShift_LShift_"
				   "RMeta_LMeta_R",
				   keypress->name)) {
			if (strcmp(keypress->name, "Control_L") == 0)
				state->ctrl_l_hold = 1;
			else if (strcmp(keypress->name, "Control_R") == 0)
				state->ctrl_r_hold = 1;
			else if (strcmp(keypress->name, "Alt_L") == 0 ||
					 strcmp(keypress->name, "Meta_L") == 0)
				state->alt_l_hold = 1;
			else if (strcmp(keypress->name, "Alt_R") == 0 ||
					 strcmp(keypress->name, "Meta_R") == 0)
				state->alt_r_hold = 1;
			else if (strcmp(keypress->name, "Super_L") == 0)
				state->super_l_hold = 1;
			else if (strcmp(keypress->name, "Super_R") == 0)
				state->supre_r_hold = 1;
			else if (strcmp(keypress->name, "Shift_L") == 0)
				state->shift_l_hold = 1;
			else if (strcmp(keypress->name, "Shift_R") == 0)
				state->shift_r_hold = 1;
		} else {
			struct wsk_keypress **link = &state->keys;
			while (*link)
				link = &(*link)->next;

			if (state->ctrl_l_hold) {
				struct wsk_keypress *k = calloc(1, sizeof(struct wsk_keypress));
				k->stamp = keypress->stamp;
				strcpy(k->name, "Control_L");
				calc_key_render_width(state, k);
				safe_strcat(state->current_combination_key,
							sizeof(state->current_combination_key),
							"Control_L");
				special_key_num++;
				*link = k;
				link = &(*link)->next;
			}
			if (state->ctrl_r_hold) {
				struct wsk_keypress *k = calloc(1, sizeof(struct wsk_keypress));
				k->stamp = keypress->stamp;
				strcpy(k->name, "Control_R");
				calc_key_render_width(state, k);
				safe_strcat(state->current_combination_key,
							sizeof(state->current_combination_key),
							"Control_R");
				special_key_num++;
				*link = k;
				link = &(*link)->next;
			}
			if (state->super_l_hold) {
				struct wsk_keypress *k = calloc(1, sizeof(struct wsk_keypress));
				k->stamp = keypress->stamp;
				strcpy(k->name, "Super_L");
				calc_key_render_width(state, k);
				safe_strcat(state->current_combination_key,
							sizeof(state->current_combination_key), "Super_L");
				special_key_num++;
				*link = k;
				link = &(*link)->next;
			}
			if (state->supre_r_hold) {
				struct wsk_keypress *k = calloc(1, sizeof(struct wsk_keypress));
				k->stamp = keypress->stamp;
				strcpy(k->name, "Super_R");
				calc_key_render_width(state, k);
				safe_strcat(state->current_combination_key,
							sizeof(state->current_combination_key), "Super_R");
				special_key_num++;
				*link = k;
				link = &(*link)->next;
			}
			if (state->alt_l_hold) {
				struct wsk_keypress *k = calloc(1, sizeof(struct wsk_keypress));
				k->stamp = keypress->stamp;
				strcpy(k->name, "Alt_L");
				calc_key_render_width(state, k);
				safe_strcat(state->current_combination_key,
							sizeof(state->current_combination_key), "Alt_L");
				special_key_num++;
				*link = k;
				link = &(*link)->next;
			}
			if (state->alt_r_hold) {
				struct wsk_keypress *k = calloc(1, sizeof(struct wsk_keypress));
				k->stamp = keypress->stamp;
				strcpy(k->name, "Alt_R");
				calc_key_render_width(state, k);
				safe_strcat(state->current_combination_key,
							sizeof(state->current_combination_key), "Alt_R");
				special_key_num++;
				*link = k;
				link = &(*link)->next;
			}
			if (state->shift_l_hold) {
				struct wsk_keypress *k = calloc(1, sizeof(struct wsk_keypress));
				k->stamp = keypress->stamp;
				strcpy(k->name, "Shift_L");
				calc_key_render_width(state, k);
				safe_strcat(state->current_combination_key,
							sizeof(state->current_combination_key), "Shift_L");
				special_key_num++;
				*link = k;
				link = &(*link)->next;
			}
			if (state->shift_r_hold) {
				struct wsk_keypress *k = calloc(1, sizeof(struct wsk_keypress));
				k->stamp = keypress->stamp;
				strcpy(k->name, "Shift_R");
				calc_key_render_width(state, k);
				safe_strcat(state->current_combination_key,
							sizeof(state->current_combination_key), "Shift_R");
				special_key_num++;
				*link = k;
				link = &(*link)->next;
			}

			*link = keypress;
			safe_strcat(state->current_combination_key,
						sizeof(state->current_combination_key), keypress->name);
			special_key_num++;

			if (strcmp(state->prev_combination_keye, "") != 0 &&
				strcmp(state->prev_combination_keye,
					   state->current_combination_key) == 0) {
				/* Keep the first occurrence, replace its count suffix. */
				del_last_key(state, special_key_num);
				if (state->repeat_suffix_nodes > 0)
					del_last_key(state, state->repeat_suffix_nodes);
				state->combination_keye_repetition++;
				state->repeat_suffix_nodes = attach_repeat_flag(
					state, state->combination_keye_repetition);
			} else {
				memset(state->prev_combination_keye, 0,
					   sizeof(state->prev_combination_keye));
				snprintf(state->prev_combination_keye,
						 sizeof(state->prev_combination_keye), "%s",
						 state->current_combination_key);
				state->combination_keye_repetition = 1;
				state->repeat_suffix_nodes = 0;
			}
		}
		break;
	}

	clock_gettime(CLOCK_MONOTONIC, &state->last_key);
	set_dirty(state);
}

/* ---------- libinput 接口 ---------- */
static int libinput_open_restricted(const char *path, int flags, void *data) {
	int *fd = data;
	return devmgr_open(*fd, path);
}
static void libinput_close_restricted(int fd, void *data) { close(fd); }
static const struct libinput_interface libinput_impl = {
	.open_restricted = libinput_open_restricted,
	.close_restricted = libinput_close_restricted,
};

static uint32_t parse_color(const char *color) {
	if (color[0] == '#')
		++color;
	int len = strlen(color);
	if (len != 6 && len != 8) {
		fprintf(stderr, "Invalid color %s, defaulting to 0xFFFFFFFF\n", color);
		return 0xFFFFFFFF;
	}
	uint32_t res = (uint32_t)strtoul(color, NULL, 16);
	if (strlen(color) == 6)
		res = (res << 8) | 0xFF;
	return res;
}

static uint32_t derive_foreground_color(uint32_t accent) {
	uint32_t r = (accent >> 24) & 0xFF;
	uint32_t g = (accent >> 16) & 0xFF;
	uint32_t b = (accent >> 8) & 0xFF;
	uint32_t a = accent & 0xFF;
	r += (255 - r) * 42 / 100;
	g += (255 - g) * 42 / 100;
	b += (255 - b) * 42 / 100;
	return (r << 24) | (g << 16) | (b << 8) | a;
}

int main(int argc, char *argv[]) {
	struct wsk_state state = {0};
	if (devmgr_start(&state.devmgr, &state.devmgr_pid, INPUTDEVPATH) > 0)
		return 1;

	int ret = 0;
	unsigned int anchor = 0;
	int margin = 32;
	state.background = 0x00000000;
	state.specialfg = 0xAAAAAAFF;
	state.foreground = 0xFFFFFFFF;
	state.font = "Sans Bold 40";
	state.timeout = 200;
	state.length_limit = 800;
	state.mod_icon_height = 96;
	state.combination_keye_repetition = 1;
	state.pending_clear = false;
	state.show_mods = false;
	state.scroll_up_active = 0;
	state.scroll_down_active = 0;

	int c;
	while ((c = getopt(argc, argv, "hs:F:t:a:m:o:l:MH:")) != -1) {
		switch (c) {
		case 'l':
			state.length_limit = atoi(optarg);
			break;
		case 's':
			state.specialfg = parse_color(optarg);
			break;
		case 'F':
			state.font = optarg;
			break;
		case 't':
			state.timeout = atoi(optarg);
			break;
		case 'a':
			if (strcmp(optarg, "top") == 0)
				anchor |= ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP;
			else if (strcmp(optarg, "left") == 0)
				anchor |= ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT;
			else if (strcmp(optarg, "right") == 0)
				anchor |= ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT;
			else if (strcmp(optarg, "bottom") == 0)
				anchor |= ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM;
			break;
		case 'm':
			margin = atoi(optarg);
			break;
		case 'M':
			state.show_mods = true;
			break;
		case 'H':
			state.mod_icon_height = atoi(optarg);
			if (state.mod_icon_height < 1)
				state.mod_icon_height = 96;
			break;
		case 'o':
			fprintf(stderr, "-o is unimplemented\n");
			return 0;
		default:
			fprintf(stderr,
					"usage: wshowkeys [-s #RRGGBB[AA]] [-F font] "
					"[-t timeout]\n\t[-a top|left|right|bottom] [-m margin] "
					"[-M] [-H mouse_height] [-o output] "
					"[-l max_pixel_width]\n");
			return 1;
		}
	}

	state.foreground = derive_foreground_color(state.specialfg);

	state.udev = udev_new();
	if (!state.udev) {
		ret = 1;
		goto exit;
	}
	state.libinput =
		libinput_udev_create_context(&libinput_impl, &state.devmgr, state.udev);
	udev_unref(state.udev);
	if (!state.libinput) {
		ret = 1;
		goto exit;
	}

	state.xkb_context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	if (!state.xkb_context) {
		ret = 1;
		goto exit;
	}

	state.display = wl_display_connect(NULL);
	if (!state.display) {
		ret = 1;
		goto exit;
	}

	state.registry = wl_display_get_registry(state.display);
	wl_registry_add_listener(state.registry, &registry_listener, &state);
	wl_display_roundtrip(state.display);

	if (!state.compositor || !state.shm || !state.seat || !state.layer_shell) {
		fprintf(stderr, "Missing required Wayland interfaces\n");
		ret = 1;
		goto exit;
	}
	wl_seat_add_listener(state.seat, &wl_seat_listener, &state);
	wl_display_roundtrip(state.display);

	int screen_width =
		state.output && state.output->width > 0 ? state.output->width : 1920;
	int screen_height =
		state.output && state.output->height > 0 ? state.output->height : 1080;
	state.anchor = anchor;
	state.margin = margin;
	state.screen_width = screen_width;
	state.screen_height = screen_height;
	state.keys_width = 1;
	state.keys_height = 1;
	state.mods_width = 1;
	state.mods_height = 1;

	state.keys_surface = wl_compositor_create_surface(state.compositor);
	assert(state.keys_surface);
	wl_surface_add_listener(state.keys_surface, &wl_surface_listener, &state);
	state.keys_layer_surface = zwlr_layer_shell_v1_get_layer_surface(
		state.layer_shell, state.keys_surface, NULL,
		ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "showkeys-keys");
	assert(state.keys_layer_surface);
	struct wl_region *keys_input =
		wl_compositor_create_region(state.compositor);
	wl_surface_set_input_region(state.keys_surface, keys_input);
	wl_region_destroy(keys_input);
	zwlr_layer_surface_v1_add_listener(state.keys_layer_surface,
									   &keys_layer_surface_listener, &state);
	zwlr_layer_surface_v1_set_anchor(state.keys_layer_surface, anchor);
	zwlr_layer_surface_v1_set_margin(state.keys_layer_surface, margin, margin,
									 margin, margin);
	zwlr_layer_surface_v1_set_exclusive_zone(state.keys_layer_surface, -1);
	zwlr_layer_surface_v1_set_size(state.keys_layer_surface, 1, 1);
	wl_surface_commit(state.keys_surface);

	if (state.show_mods) {
		state.mods_surface = wl_compositor_create_surface(state.compositor);
		assert(state.mods_surface);
		wl_surface_add_listener(state.mods_surface, &wl_surface_listener,
								&state);
		state.mods_layer_surface = zwlr_layer_shell_v1_get_layer_surface(
			state.layer_shell, state.mods_surface, NULL,
			ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "showkeys-mods");
		assert(state.mods_layer_surface);
		struct wl_region *mods_input =
			wl_compositor_create_region(state.compositor);
		wl_surface_set_input_region(state.mods_surface, mods_input);
		wl_region_destroy(mods_input);
		zwlr_layer_surface_v1_add_listener(
			state.mods_layer_surface, &mods_layer_surface_listener, &state);
		zwlr_layer_surface_v1_set_anchor(state.mods_layer_surface, anchor);
		zwlr_layer_surface_v1_set_margin(state.mods_layer_surface, margin,
										 margin, margin, margin);
		zwlr_layer_surface_v1_set_exclusive_zone(state.mods_layer_surface, -1);
		zwlr_layer_surface_v1_set_size(state.mods_layer_surface, 1, 1);
		wl_surface_commit(state.mods_surface);
	}

	wl_display_roundtrip(state.display);

	struct pollfd pollfds[] = {
		{.fd = libinput_get_fd(state.libinput), .events = POLLIN},
		{.fd = wl_display_get_fd(state.display), .events = POLLIN},
	};

	state.run = true;
	while (state.run) {
		errno = 0;
		do {
			if (wl_display_flush(state.display) == -1 && errno != EAGAIN)
				break;
		} while (errno == EAGAIN);

		struct timespec now;
		clock_gettime(CLOCK_MONOTONIC, &now);

		int poll_timeout = -1;
		if (state.keys) {
			long elapsed_ms = (now.tv_sec - state.last_key.tv_sec) * 1000 +
							  (now.tv_nsec - state.last_key.tv_nsec) / 1000000;
			if (elapsed_ms >= state.timeout) {
				state.pending_clear = true;
				poll_timeout = -1;
			} else {
				poll_timeout = state.timeout - (int)elapsed_ms;
				if (poll_timeout < 1)
					poll_timeout = 1;
				if (state.recent_highlight) {
					if (elapsed_ms >= 200) {
						state.recent_highlight = false;
						set_dirty(&state);
					} else {
						int underline_timeout = 200 - (int)elapsed_ms;
						if (underline_timeout < poll_timeout)
							poll_timeout = underline_timeout;
					}
				}
			}
		}

		bool indicators_need_redraw = false;
		for (int i = 1; i < 12; i++) {
			struct wsk_indicator *indicator = &state.indicators[i];
			if (indicator->active) {
				if (i >= 4 && i <= 7 &&
					indicator_age_ms(indicator, &now) >= 33) {
					indicator->active = false;
					indicator->stamp = now;
					indicators_need_redraw = true;
				}
			} else if (indicator_alpha(indicator) > 0) {
				indicators_need_redraw = true;
			}
			if (indicator_alpha(indicator) > 0 &&
				(poll_timeout < 0 || poll_timeout > 33))
				poll_timeout = 33;
		}
		if (indicators_need_redraw) {
			bool scroll_indicator_active = false;
			for (int i = 4; i <= 7; i++) {
				if (state.indicators[i].active) {
					scroll_indicator_active = true;
					break;
				}
			}
			if (!scroll_indicator_active) {
				state.scroll_up_active = 0;
				state.scroll_down_active = 0;
			}
			set_dirty(&state);
		}

		if (poll(pollfds, 2, poll_timeout) < 0)
			break;
		clock_gettime(CLOCK_MONOTONIC, &now);

		if (state.keys && state.length_limit > 0) {
			int total_width = 0;
			for (struct wsk_keypress *key = state.keys; key; key = key->next)
				total_width += key->render_width;

			bool changed = false;
			while (total_width > state.length_limit && state.keys) {
				struct wsk_keypress *old = state.keys;
				state.keys = old->next;
				total_width -= old->render_width;
				free(old);
				changed = true;
			}
			if (changed)
				set_dirty(&state);
		}

		if (pollfds[0].revents & POLLIN) {
			if (libinput_dispatch(state.libinput) != 0)
				break;
			struct libinput_event *event;
			while ((event = libinput_get_event(state.libinput))) {
				handle_libinput_event(&state, event);
				libinput_event_destroy(event);
			}
		}
		if (pollfds[1].revents & POLLIN) {
			if (wl_display_dispatch(state.display) == -1)
				break;
		}
	}

exit:
	if (measure_cairo) {
		cairo_destroy(measure_cairo);
		measure_cairo = NULL;
	}
	if (state.mods_layer_surface)
		zwlr_layer_surface_v1_destroy(state.mods_layer_surface);
	if (state.keys_layer_surface)
		zwlr_layer_surface_v1_destroy(state.keys_layer_surface);
	if (state.mods_surface)
		wl_surface_destroy(state.mods_surface);
	if (state.keys_surface)
		wl_surface_destroy(state.keys_surface);
	wl_display_disconnect(state.display);
	libinput_unref(state.libinput);
	devmgr_finish(state.devmgr, state.devmgr_pid);
	return ret;
}
