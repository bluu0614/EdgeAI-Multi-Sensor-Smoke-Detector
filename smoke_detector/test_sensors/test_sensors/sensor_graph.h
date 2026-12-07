#ifndef SENSOR_GRAPH_H
#define SENSOR_GRAPH_H

#include "sensors.h"

/* Handle a complete 'graph' command. Return false for all other commands. */
bool sensor_graph_command(const char *cmd, const test_config_t *config);

/* Return true while a capture is active. The console can still accept input. */
bool sensor_graph_active(void);

/* Call once per main-loop pass. True means skip ordinary CSV/button sampling
 * on this pass, including the pass that prints the finished graph. */
bool sensor_graph_poll(hdc_t *hdc, const test_config_t *config);

#endif
