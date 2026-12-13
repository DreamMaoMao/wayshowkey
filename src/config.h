#ifndef WAYSHOWKEY_CONFIG_H
#define WAYSHOWKEY_CONFIG_H

#include <stdbool.h>
#include <stdint.h>

enum wayshowkey_anchor {
	WAYSHOWKEY_ANCHOR_TOP = 1 << 0,
	WAYSHOWKEY_ANCHOR_BOTTOM = 1 << 1,
	WAYSHOWKEY_ANCHOR_LEFT = 1 << 2,
	WAYSHOWKEY_ANCHOR_RIGHT = 1 << 3,
};

struct wayshowkey_config {
	uint32_t foreground;
	uint32_t background;
	uint32_t accent;
	const char *font;
	int timeout_ms;
	int max_width;
	int mouse_height;
	int margin;
	unsigned int anchor;
	bool show_mouse;
};

enum wayshowkey_config_result {
	WAYSHOWKEY_CONFIG_OK,
	WAYSHOWKEY_CONFIG_EXIT_SUCCESS,
	WAYSHOWKEY_CONFIG_EXIT_FAILURE,
};

void wayshowkey_config_init(struct wayshowkey_config *config);
enum wayshowkey_config_result
wayshowkey_config_parse(struct wayshowkey_config *config, int argc,
						char *argv[]);

#endif
