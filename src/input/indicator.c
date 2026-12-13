#include "indicator.h"
#include "app.h"

double
wayshowkey_indicator_alpha(const struct wayshowkey_indicator *indicator) {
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

long wayshowkey_indicator_age_ms(const struct wayshowkey_indicator *indicator,
								 const struct timespec *now) {
	return (now->tv_sec - indicator->stamp.tv_sec) * 1000 +
		   (now->tv_nsec - indicator->stamp.tv_nsec) / 1000000;
}

bool wayshowkey_any_indicator_visible(const struct wayshowkey_state *state) {
	if (!state->config.show_mouse)
		return false;
	for (int i = 1; i < WAYSHOWKEY_INDICATOR_COUNT; i++) {
		if (wayshowkey_indicator_alpha(&state->indicators[i]) > 0)
			return true;
	}
	return false;
}

void wayshowkey_set_indicator(struct wayshowkey_state *state, int index,
							  bool active) {
	if (index < 1 || index >= WAYSHOWKEY_INDICATOR_COUNT)
		return;
	state->indicators[index].active = active;
	clock_gettime(CLOCK_MONOTONIC, &state->indicators[index].stamp);
}
