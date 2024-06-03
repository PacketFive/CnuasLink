/*
 * CnuasLink Switch - daemon entry point.
 * SPDX-License-Identifier: GPL-2.0-or-later OR MIT
 */
#define _GNU_SOURCE
#include "cnuaslink_switch.h"

#include <getopt.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static struct cnuaslink_switch *g_switch;

static void on_signal(int sig)
{
	(void)sig;
	if (g_switch)
		g_switch->running = false;
}

static enum cnuaslink_log_level parse_level(const char *s)
{
	if (strcmp(s, "debug") == 0) return CNUASLINK_LOG_DEBUG;
	if (strcmp(s, "info") == 0)  return CNUASLINK_LOG_INFO;
	if (strcmp(s, "warn") == 0)  return CNUASLINK_LOG_WARN;
	if (strcmp(s, "error") == 0) return CNUASLINK_LOG_ERROR;
	return CNUASLINK_LOG_INFO;
}

static void usage(const char *prog)
{
	fprintf(stderr,
		"Usage: %s [options]\n\n"
		"CnuasLink Switch daemon (NVSwitch-equivalent for CnuasGPU)\n\n"
		"Options:\n"
		"  --run-dir DIR     Runtime dir for sockets (default: %s)\n"
		"  --switch-id ID    Switch identifier (default: hostname)\n"
		"  --ports N         Number of ports (default: %d)\n"
		"  --log-level LVL   debug|info|warn|error (default: info)\n"
		"  --foreground      Run in foreground (default: foreground)\n"
		"  --help            Show this help\n\n",
		prog, CNUASLINK_DEFAULT_RUN_DIR, CNUASLINK_DEFAULT_PORTS);
}

int main(int argc, char **argv)
{
	const char *run_dir = CNUASLINK_DEFAULT_RUN_DIR;
	const char *switch_id = NULL;
	int n_ports = CNUASLINK_DEFAULT_PORTS;

	static const struct option lo[] = {
		{ "run-dir",    required_argument, 0, 'r' },
		{ "switch-id",  required_argument, 0, 'i' },
		{ "ports",      required_argument, 0, 'p' },
		{ "log-level",  required_argument, 0, 'l' },
		{ "foreground", no_argument,       0, 'f' },
		{ "help",       no_argument,       0, 'h' },
		{ 0, 0, 0, 0 }
	};
	int c;
	while ((c = getopt_long(argc, argv, "r:i:p:l:fh", lo, NULL)) != -1) {
		switch (c) {
		case 'r': run_dir = optarg; break;
		case 'i': switch_id = optarg; break;
		case 'p': n_ports = atoi(optarg); break;
		case 'l': g_cnuaslink_log_level = parse_level(optarg); break;
		case 'f': /* foreground is the only mode in v1 */ break;
		case 'h': usage(argv[0]); return 0;
		default:  usage(argv[0]); return 2;
		}
	}

	char host[64] = "cnuaslink";
	if (!switch_id) {
		gethostname(host, sizeof(host) - 1);
		switch_id = host;
	}

	struct cnuaslink_switch sw;
	if (cnuaslink_switch_init(&sw, run_dir, switch_id, n_ports) < 0)
		return 1;

	g_switch = &sw;
	struct sigaction sa = { .sa_handler = on_signal };
	sigemptyset(&sa.sa_mask);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);
	signal(SIGPIPE, SIG_IGN);

	int rc = cnuaslink_switch_run(&sw);
	cnuaslink_switch_destroy(&sw);
	return rc < 0 ? 1 : 0;
}
