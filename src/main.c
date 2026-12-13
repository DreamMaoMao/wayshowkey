#include "app.h"
#include "config.h"

int main(int argc, char *argv[]) {
	struct wayshowkey_config config;
	wayshowkey_config_init(&config);

	enum wayshowkey_config_result parse_result =
		wayshowkey_config_parse(&config, argc, argv);
	if (parse_result == WAYSHOWKEY_CONFIG_EXIT_SUCCESS)
		return 0;
	if (parse_result == WAYSHOWKEY_CONFIG_EXIT_FAILURE)
		return 1;

	return wayshowkey_app_run(&config);
}
