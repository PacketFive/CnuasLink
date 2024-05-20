/*
 * CnuasLink Switch - epoll loop and frame forwarding.
 * SPDX-License-Identifier: GPL-2.0-or-later OR MIT
 *
 * Phase 1 scope:
 * - Accept one endpoint per port (SOCK_SEQPACKET).
 * - Receive frames, validate header.
 * - Learn src_gpu -> port via DISCOVERY frames or any valid src_gpu.
 * - Forward DATA / DOORBELL / ATOMIC / COLLECTIVE_* frames by
 *   dst_gpu lookup. Unknown dst -> drop and increment counter.
 *   Broadcast (0xFFFF) -> fan out to all enabled link-up ports
 *   except ingress.
 * - Mgmt API serviced inline via JSON (see cnuaslink_mgmt.c).
 */
#define _GNU_SOURCE
#include "cnuaslink_switch.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

#define EV_TAG_PORT_LISTEN  0x10000000u
#define EV_TAG_PORT_CLIENT  0x20000000u
#define EV_TAG_MGMT_LISTEN  0x30000000u
#define EV_TAG_MGMT_CLIENT  0x40000000u
#define EV_TAG_MASK         0xF0000000u
#define EV_PORT_MASK        0x0000FFFFu

static int unpack_fd(uint64_t v) { return (int)(v >> 32); }
static uint32_t unpack_tag(uint64_t v) { return ((uint32_t)v) & EV_TAG_MASK; }
static int unpack_port(uint64_t v) { return (int)(((uint32_t)v) & EV_PORT_MASK); }

static uint64_t make_port_listen(int port_id, int fd)
{
	return ((uint64_t)(EV_TAG_PORT_LISTEN | (uint32_t)port_id)) |
	       ((uint64_t)(uint32_t)fd << 32);
}
static uint64_t make_port_client(int port_id, int fd)
{
	return ((uint64_t)(EV_TAG_PORT_CLIENT | (uint32_t)port_id)) |
	       ((uint64_t)(uint32_t)fd << 32);
}

static int epoll_add(int epfd, int fd, uint64_t tag)
{
	struct epoll_event ev = { .events = EPOLLIN, .data.u64 = tag };
	return epoll_ctl(epfd, EPOLL_CTL_ADD, fd, &ev);
}

static int epoll_del(int epfd, int fd)
{
	return epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL);
}

static int port_id_for_listen_fd(struct cnuaslink_switch *s, int fd)
{
	for (int i = 0; i < s->n_ports; i++) {
		if (s->ports[i].listen_fd == fd)
			return i;
	}
	return -1;
}

static void port_disconnect(struct cnuaslink_switch *s, int port_id)
{
	struct cnuaslink_port *p = &s->ports[port_id];
	if (p->client_fd >= 0) {
		epoll_del(s->epoll_fd, p->client_fd);
		close(p->client_fd);
		p->client_fd = -1;
	}
	p->link_up = false;
	HL_INFO("port %d link DOWN", port_id);
}

static void on_port_listen_event(struct cnuaslink_switch *s, int port_id)
{
	struct cnuaslink_port *p = &s->ports[port_id];
	int cfd = accept4(p->listen_fd, NULL, NULL, SOCK_CLOEXEC);
	if (cfd < 0) {
		HL_WARN("port %d accept: %s", port_id, strerror(errno));
		return;
	}
	if (p->client_fd >= 0) {
		HL_WARN("port %d: rejecting second connection (already in use)",
		        port_id);
		close(cfd);
		return;
	}
	p->client_fd = cfd;
	p->link_up = true;
	if (epoll_add(s->epoll_fd, cfd, make_port_client(port_id, cfd)) < 0) {
		HL_ERROR("port %d epoll_add: %s", port_id, strerror(errno));
		port_disconnect(s, port_id);
		return;
	}
	HL_INFO("port %d link UP (fd=%d)", port_id, cfd);
}

static void on_port_client_event(struct cnuaslink_switch *s, int port_id)
{
	struct cnuaslink_port *p = &s->ports[port_id];
	if (p->client_fd < 0)
		return;
	uint8_t buf[CNUASLINK_MAX_FRAME];
	ssize_t n = recv(p->client_fd, buf, sizeof(buf), 0);
	if (n == 0) {
		port_disconnect(s, port_id);
		return;
	}
	if (n < 0) {
		if (errno == EAGAIN || errno == EINTR)
			return;
		HL_WARN("port %d recv: %s", port_id, strerror(errno));
		port_disconnect(s, port_id);
		return;
	}
	(void)n;
}

static void on_mgmt_listen_event(struct cnuaslink_switch *s)
{
	int cfd = accept4(s->mgmt_fd, NULL, NULL, SOCK_CLOEXEC);
	if (cfd < 0) {
		HL_WARN("mgmt accept: %s", strerror(errno));
		return;
	}
	cnuaslink_mgmt_handle(s, cfd);
	close(cfd);
}

int cnuaslink_switch_run(struct cnuaslink_switch *s)
{
	for (int i = 0; i < s->n_ports; i++) {
		if (epoll_add(s->epoll_fd, s->ports[i].listen_fd,
		              make_port_listen(i, s->ports[i].listen_fd)) < 0) {
			HL_ERROR("epoll_add port %d listener: %s", i,
			         strerror(errno));
			return -1;
		}
	}
	if (epoll_add(s->epoll_fd, s->mgmt_fd,
	              ((uint64_t)EV_TAG_MGMT_LISTEN) |
	              ((uint64_t)(uint32_t)s->mgmt_fd << 32)) < 0) {
		HL_ERROR("epoll_add mgmt: %s", strerror(errno));
		return -1;
	}

	HL_INFO("CnuasLink Switch '%s' running with %d ports",
	        s->switch_id, s->n_ports);

	while (s->running) {
		struct epoll_event evs[16];
		int n = epoll_wait(s->epoll_fd, evs,
		                   (int)(sizeof(evs)/sizeof(evs[0])), 1000);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			HL_ERROR("epoll_wait: %s", strerror(errno));
			return -1;
		}
		for (int i = 0; i < n; i++) {
			uint64_t v = evs[i].data.u64;
			uint32_t tag = unpack_tag(v);
			int      fd  = unpack_fd(v);
			if (tag == EV_TAG_PORT_LISTEN) {
				int pid = port_id_for_listen_fd(s, fd);
				if (pid >= 0)
					on_port_listen_event(s, pid);
			} else if (tag == EV_TAG_PORT_CLIENT) {
				on_port_client_event(s, unpack_port(v));
			} else if (tag == EV_TAG_MGMT_LISTEN) {
				on_mgmt_listen_event(s);
			} else {
				HL_WARN("unknown epoll tag 0x%08x", tag);
			}
		}
	}

	HL_INFO("shutdown");
	return 0;
}
