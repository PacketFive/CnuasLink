/*
 * CnuasLink Switch - internal types.
 * SPDX-License-Identifier: GPL-2.0-or-later OR MIT
 */
#ifndef CNUASLINK_SWITCH_H
#define CNUASLINK_SWITCH_H

#include "cnuaslink_proto.h"

#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>

#define CNUASLINK_DEFAULT_RUN_DIR   "/var/run/cnuaslink"
#define CNUASLINK_DEFAULT_PORTS     8
#define CNUASLINK_MAX_PORTS         32
#define CNUASLINK_MGMT_BUF_SIZE     8192

enum cnuaslink_log_level {
	CNUASLINK_LOG_DEBUG,
	CNUASLINK_LOG_INFO,
	CNUASLINK_LOG_WARN,
	CNUASLINK_LOG_ERROR,
};

extern enum cnuaslink_log_level g_cnuaslink_log_level;

void cnuaslink_log(enum cnuaslink_log_level lvl, const char *fmt, ...)
	__attribute__((format(printf, 2, 3)));

#define HL_DEBUG(fmt, ...) cnuaslink_log(CNUASLINK_LOG_DEBUG, fmt, ##__VA_ARGS__)
#define HL_INFO(fmt, ...)  cnuaslink_log(CNUASLINK_LOG_INFO,  fmt, ##__VA_ARGS__)
#define HL_WARN(fmt, ...)  cnuaslink_log(CNUASLINK_LOG_WARN,  fmt, ##__VA_ARGS__)
#define HL_ERROR(fmt, ...) cnuaslink_log(CNUASLINK_LOG_ERROR, fmt, ##__VA_ARGS__)

struct cnuaslink_port_stats {
	uint64_t rx_frames;
	uint64_t rx_bytes;
	uint64_t tx_frames;
	uint64_t tx_bytes;
	uint64_t rx_dropped_invalid;
	uint64_t rx_dropped_no_route;
};

struct cnuaslink_port {
	int      port_id;
	bool     enabled;
	bool     link_up;
	int      listen_fd;     /* SOCK_SEQPACKET listener */
	int      client_fd;     /* current connected endpoint, -1 if none */
	uint16_t peer_gpu_id;   /* learned from DISCOVERY frames */

	struct cnuaslink_port_stats stats;
};

struct cnuaslink_fdb_entry {
	uint16_t gpu_id;
	int      port_id;
	uint64_t last_seen_ms;
	bool     in_use;
};

#define CNUASLINK_FDB_SIZE 1024

struct cnuaslink_switch {
	const char *run_dir;
	const char *switch_id;
	int        n_ports;
	struct cnuaslink_port ports[CNUASLINK_MAX_PORTS];

	int        mgmt_fd;
	int        epoll_fd;
	bool       running;

	struct cnuaslink_fdb_entry fdb[CNUASLINK_FDB_SIZE];

	uint64_t   total_frames_rx;
	uint64_t   total_frames_tx;
	uint64_t   total_frames_dropped;
};

int  cnuaslink_switch_init(struct cnuaslink_switch *s,
                        const char *run_dir,
                        const char *switch_id,
                        int n_ports);
void cnuaslink_switch_destroy(struct cnuaslink_switch *s);
int  cnuaslink_switch_run(struct cnuaslink_switch *s);

/* fdb */
int  cnuaslink_fdb_learn(struct cnuaslink_switch *s, uint16_t gpu_id, int port);
int  cnuaslink_fdb_lookup(struct cnuaslink_switch *s, uint16_t gpu_id);
void cnuaslink_fdb_dump(struct cnuaslink_switch *s,
                     void (*emit)(void *ctx, uint16_t gpu_id, int port,
                                  uint64_t last_seen_ms),
                     void *ctx);

/* mgmt */
int  cnuaslink_mgmt_handle(struct cnuaslink_switch *s, int conn_fd);

/* time helper */
uint64_t cnuaslink_now_ms(void);

#endif
