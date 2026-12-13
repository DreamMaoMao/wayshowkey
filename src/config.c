#include "config.h"
#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t parse_color(const char *color) {
	if (color[0] == '#')
		++color;
	int len = strlen(color);
	if (len != 6 && len != 8) {
		fprintf(stderr, "Invalid color %s, defaulting to 0xFFFFFFFF\n", color);
		return 0xFFFFFFFF;
	}

	uint32_t result = (uint32_t)strtoul(color, NULL, 16);
	if (len == 6)
		result = (result << 8) | 0xFF;
	return result;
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

static void print_usage(FILE *stream) {
	fprintf(stream,
			"usage: wayshowkey [-s #RRGGBB[AA]] [-F font] [-t timeout]\n"
			"\t[-a top|left|right|bottom] [-m margin] [-M] "
			"[-H mouse_height] [-o output] [-l max_pixel_width]\n");
}

void wayshowkey_config_init(struct wayshowkey_config *config) {
	*config = (struct wayshowkey_config){
		.foreground = 0xFFFFFFFF,
		.background = 0x00000000,
		.accent = 0xB5B520FF,
		.font = "Sans Bold 30",
		.timeout_ms = 500,
		.max_width = 600,
		.mouse_height = 96,
		.margin = 32,
		.anchor = WAYSHOWKEY_ANCHOR_BOTTOM | WAYSHOWKEY_ANCHOR_RIGHT,
		.show_mouse = true,
	};
}

enum wayshowkey_config_result
wayshowkey_config_parse(struct wayshowkey_config *config, int argc,
						char *argv[]) {
	int option;
	while ((option = getopt(argc, argv, "hs:F:t:a:m:o:l:MH:")) != -1) {
		switch (option) {
		case 'h':
			print_usage(stdout);
			return WAYSHOWKEY_CONFIG_EXIT_SUCCESS;
		case 'l':
			config->max_width = atoi(optarg);
			break;
		case 's':
			config->accent = parse_color(optarg);
			break;
		case 'F':
			config->font = optarg;
			break;
		case 't':
			config->timeout_ms = atoi(optarg);
			break;
		case 'a':
			if (strcmp(optarg, "top") == 0)
				config->anchor |= WAYSHOWKEY_ANCHOR_TOP;
			else if (strcmp(optarg, "left") == 0)
				config->anchor |= WAYSHOWKEY_ANCHOR_LEFT;
			else if (strcmp(optarg, "right") == 0)
				config->anchor |= WAYSHOWKEY_ANCHOR_RIGHT;
			else if (strcmp(optarg, "bottom") == 0)
				config->anchor |= WAYSHOWKEY_ANCHOR_BOTTOM;
			break;
		case 'm':
			config->margin = atoi(optarg);
			break;
		case 'M':
			config->show_mouse = true;
			break;
		case 'H':
			config->mouse_height = atoi(optarg);
			if (config->mouse_height < 1)
				config->mouse_height = 96;
			break;
		case 'o':
			fprintf(stderr, "-o is unimplemented\n");
			return WAYSHOWKEY_CONFIG_EXIT_SUCCESS;
		default:
			print_usage(stderr);
			return WAYSHOWKEY_CONFIG_EXIT_FAILURE;
		}
	}

	config->foreground = derive_foreground_color(config->accent);
	return WAYSHOWKEY_CONFIG_OK;
}
