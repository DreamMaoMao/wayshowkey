#ifndef WAYSHOWKEY_KEYPRESS_H
#define WAYSHOWKEY_KEYPRESS_H

#include <time.h>
#include <xkbcommon/xkbcommon.h>

#define WAYSHOWKEY_KEY_NAME_SIZE 128

struct wayshowkey_keypress {
	xkb_keysym_t sym;
	char name[WAYSHOWKEY_KEY_NAME_SIZE];
	char utf8[WAYSHOWKEY_KEY_NAME_SIZE];
	int render_width;
	struct timespec stamp;
	struct wayshowkey_keypress *next;
};

#endif
