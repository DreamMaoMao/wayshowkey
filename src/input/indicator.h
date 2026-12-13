#ifndef WAYSHOWKEY_INDICATOR_H
#define WAYSHOWKEY_INDICATOR_H

#include <stdbool.h>
#include <time.h>

#define WAYSHOWKEY_INDICATOR_COUNT 12

struct wayshowkey_indicator {
	bool active;
	struct timespec stamp;
};

struct wayshowkey_state;

double wayshowkey_indicator_alpha(const struct wayshowkey_indicator *indicator);
long wayshowkey_indicator_age_ms(const struct wayshowkey_indicator *indicator,
								 const struct timespec *now);
bool wayshowkey_any_indicator_visible(const struct wayshowkey_state *state);
void wayshowkey_set_indicator(struct wayshowkey_state *state, int index,
							  bool active);

#endif
