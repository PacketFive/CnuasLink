/*
 * CnuasLink Switch - core, FDB, log helpers.
 * SPDX-License-Identifier: GPL-2.0-or-later OR MIT
 */
#define _GNU_SOURCE
#include "cnuaslink_switch.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

enum cnuaslink_log_level g_cnuaslink_log_level = CNUASLINK_LOG_INFO;

void cnuaslink_log(enum cnuaslink_log_level lvl, const char *fmt, ...)
{
	if (lvl < g_cnuaslink_log_level)
		return;
	const char *tag;
	switch (lvl) {
	case CNUASLINK_LOG_DEBUG: tag = "DEBUG"; break;
	case CNUASLINK_LOG_INFO:  tag = "INFO";  break;
	case CNUASLINK_LOG_WARN:  tag = "WARN";  break;
	default:               tag = "ERROR"; break;
	}
	struct timespec ts;
	clock_gettime(CLOCK_REALTIME, &ts);
	struct tm tm;
	localtime_r(&ts.tv_sec, &tm);
	char buf[32];
	strftime(buf, sizeof(buf), "%H:%M:%S", &tm);
	fprintf(stderr, "[%s.%03ld %s] ", buf,
	        ts.tv_nsec / 1000000, tag);
	va_list ap;
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}

uint64_t cnuaslink_now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000ULL + ts.tv_nsec / 1000000ULL;
}

static int make_listener(const char *path)
{
	int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
	if (fd < 0) {
		HL_ERROR("socket(SEQPACKET): %s", strerror(errno));
		return -1;
	}
	struct sockaddr_un addr = { .sun_family = AF_UNIX };
	if (strlen(path) >= sizeof(addr.sun_path)) {
		HL_ERROR("path too long: %s", path);
		close(fd);
		return -1;
	}
	strcpy(addr.sun_path, path);
	unlink(path);
	if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		HL_ERROR("bind(%s): %s", path, strerror(errno));
		close(fd);
		return -1;
	}
	if (listen(fd, 1) < 0) {
		HL_ERROR("listen(%s): %s", path, strerror(errno));
		close(fd);
		return -1;
	}
	chmod(path, 0666);
	return fd;
}

int cnuaslink_switch_init(struct cnuaslink_switch *s,
                       const char *run_dir,
                       const char *switch_id,
                       int n_ports)
{
	memset(s, 0, sizeof(*s));
	s->run_dir = run_dir;
	s->switch_id = switch_id;
	s->n_ports = n_ports;

	if (n_ports > CNUASLINK_MAX_PORTS) {
		HL_ERROR("n_ports=%d exceeds max %d", n_ports, CNUASLINK_MAX_PORTS);
		return -1;
	}

	if (mkdir(run_dir, 0755) < 0 && errno != EEXIST) {
		HL_ERROR("mkdir(%s): %s", run_dir, strerror(errno));
		return -1;
	}

	for (int i = 0; i < n_ports; i++) {
		struct cnuaslink_port *p = &s->ports[i];
		p->port_id = i;
		p->enabled = true;
		p->link_up = false;
		p->client_fd = -1;
		p->peer_gpu_id = CNUASLINK_GPU_INVALID;

		char path[256];
		snprintf(path, sizeof(path), "%s/port_%d.sock", run_dir, i);
		p->listen_fd = make_listener(path);
		if (p->listen_fd < 0)
			return -1;
		HL_INFO("port %d listening on %s", i, path);
	}

	char mgmt_path[256];
	snprintf(mgmt_path, sizeof(mgmt_path), "%s/mgmt.sock", run_dir);
	int mfd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (mfd < 0) {
		HL_ERROR("socket(STREAM): %s", strerror(errno));
		return -1;
	}
	struct sockaddr_un maddr = { .sun_family = AF_UNIX };
	if (strlen(mgmt_path) >= sizeof(maddr.sun_path)) {
		HL_ERROR("mgmt path too long: %s", mgmt_path);
		close(mfd);
		return -1;
	}
	strcpy(maddr.sun_path, mgmt_path);
	unlink(mgmt_path);
	if (bind(mfd, (struct sockaddr *)&maddr, sizeof(maddr)) < 0 ||
	    listen(mfd, 4) < 0) {
		HL_ERROR("mgmt bind/listen: %s", strerror(errno));
		close(mfd);
		return -1;
	}
	chmod(mgmt_path, 0666);
	s->mgmt_fd = mfd;
	HL_INFO("mgmt socket listening on %s", mgmt_path);

	s->epoll_fd = epoll_create1(EPOLL_CLOEXEC);
	if (s->epoll_fd < 0) {
		HL_ERROR("epoll_create1: %s", strerror(errno));
		return -1;
	}

	s->running = true;
	return 0;
}

void cnuaslink_switch_destroy(struct cnuaslink_switch *s)
{
	for (int i = 0; i < s->n_ports; i++) {
		if (s->ports[i].client_fd >= 0)
			close(s->ports[i].client_fd);
		if (s->ports[i].listen_fd >= 0) {
			close(s->ports[i].listen_fd);
			char path[256];
			snprintf(path, sizeof(path), "%s/port_%d.sock",
			         s->run_dir, i);
			unlink(path);
		}
	}
	if (s->mgmt_fd >= 0) {
		close(s->mgmt_fd);
		char path[256];
		snprintf(path, sizeof(path), "%s/mgmt.sock", s->run_dir);
		unlink(path);
	}
	if (s->epoll_fd >= 0)
		close(s->epoll_fd);
}

int cnuaslink_fdb_learn(struct cnuaslink_switch *s, uint16_t gpu_id, int port)
{
	if (gpu_id == CNUASLINK_GPU_INVALID || gpu_id == CNUASLINK_GPU_BROADCAST)
		return -1;

	int free_slot = -1;
	for (int i = 0; i < CNUASLINK_FDB_SIZE; i++) {
		if (s->fdb[i].in_use && s->fdb[i].gpu_id == gpu_id) {
			s->fdb[i].port_id = port;
			s->fdb[i].last_seen_ms = cnuaslink_now_ms();
			return 0;
		}
		if (!s->fdb[i].in_use && free_slot < 0)
			free_slot = i;
	}
	if (free_slot < 0)
		return -1;
	s->fdb[free_slot].gpu_id = gpu_id;
	s->fdb[free_slot].port_id = port;
	s->fdb[free_slot].last_seen_ms = cnuaslink_now_ms();
	s->fdb[free_slot].in_use = true;
	HL_INFO("fdb learn: gpu_id=%u port=%d", gpu_id, port);
	return 0;
}

int cnuaslink_fdb_lookup(struct cnuaslink_switch *s, uint16_t gpu_id)
{
	if (gpu_id == CNUASLINK_GPU_INVALID || gpu_id == CNUASLINK_GPU_BROADCAST)
		return -1;
	for (int i = 0; i < CNUASLINK_FDB_SIZE; i++) {
		if (s->fdb[i].in_use && s->fdb[i].gpu_id == gpu_id)
			return s->fdb[i].port_id;
	}
	return -1;
}

void cnuaslink_fdb_dump(struct cnuaslink_switch *s,
                     void (*emit)(void *ctx, uint16_t gpu_id, int port,
                                  uint64_t last_seen_ms),
                     void *ctx)
{
	for (int i = 0; i < CNUASLINK_FDB_SIZE; i++) {
		if (!s->fdb[i].in_use)
			continue;
		emit(ctx, s->fdb[i].gpu_id, s->fdb[i].port_id,
		     s->fdb[i].last_seen_ms);
	}
}
