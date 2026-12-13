#include "key_name.h"
#include <stdio.h>
#include <string.h>

struct key_name_replacement {
	const char *name;
	const char *display;
};

static const struct key_name_replacement replacements[] = {
	{"Return", "⏎"},
	{"space", "␣"},
	{"Escape", "Esc"},
	{"Control_L", "Ctrl+"},
	{"Control_R", "Ctrl+"},
	{"Alt_L", "Alt+"},
	{"Meta_L", "Alt+"},
	{"Alt_R", "Alt+"},
	{"Meta_R", "Alt+"},
	{"Shift_L", "Shift+"},
	{"Shift_R", "Shift+"},
	{"Super_L", "Super+"},
	{"Super_R", "Super+"},
	{"Tab", "Tab"},
	{"backslash", "\\"},
	{"BackSpace", "⌫"},
	{"Delete", "Del"},
	{"Caps_Lock", "Caps"},
	{"Insert", "Ins"},
	{"Prior", "PgUp"},
	{"Next", "PgDn"},
	{"Left", "⇦"},
	{"Up", "⇧"},
	{"Down", "⇩"},
	{"Right", "⇨"},
	{"KP_Delete", "(.)"},
	{"KP_Insert", "0ᴷᴾ"},
	{"KP_End", "1ᴷᴾ"},
	{"KP_Down", "2ᴷᴾ"},
	{"KP_Next", "3ᴷᴾ"},
	{"KP_Left", "4ᴷᴾ"},
	{"KP_Begin", "5ᴷᴾ"},
	{"KP_Right", "6ᴷᴾ"},
	{"KP_Home", "7ᴷᴾ"},
	{"KP_Up", "8ᴷᴾ"},
	{"KP_Prior", "9ᴷᴾ"},
	{"KP_Enter", "⏎"},
	{"KP_Add", "(+)"},
	{"KP_Subtract", "(-)"},
	{"KP_Multiply", "(*)"},
	{"KP_Divide", "(/)"},
};

bool wayshowkey_key_name_is_modifier(const char *name) {
	return strcmp(name, "Control_L") == 0 || strcmp(name, "Control_R") == 0 ||
		   strcmp(name, "Alt_L") == 0 || strcmp(name, "Alt_R") == 0 ||
		   strcmp(name, "Meta_L") == 0 || strcmp(name, "Meta_R") == 0 ||
		   strcmp(name, "Shift_L") == 0 || strcmp(name, "Shift_R") == 0 ||
		   strcmp(name, "Super_L") == 0 || strcmp(name, "Super_R") == 0;
}

bool wayshowkey_key_name_is_repeat_marker(const char *name) {
	return ((unsigned char)name[0] == 0xE2 && (unsigned char)name[1] == 0x82 &&
			(unsigned char)name[2] >= 0x80 && (unsigned char)name[2] <= 0x93);
}

void wayshowkey_key_name_format(const char *name, char *formatted,
								size_t formatted_size) {
	snprintf(formatted, formatted_size, "%s", name);
	for (size_t i = 0; i < sizeof(replacements) / sizeof(replacements[0]);
		 i++) {
		if (strcmp(name, replacements[i].name) == 0) {
			snprintf(formatted, formatted_size, "%s", replacements[i].display);
			return;
		}
	}
}
