/*
 * CnuasLink Switch - management JSON API.
 * SPDX-License-Identifier: GPL-2.0-or-later OR MIT
 *
 * Phase 1 commands (one per request, one JSON object per response):
 *   {"cmd":"port_status"}
 *   {"cmd":"gpu_fdb_dump"}
 *   {"cmd":"telemetry_dump"}
 *   {"cmd":"telemetry_clear"}
 *   {"cmd":"set_link_state","port":N,"enabled":true|false}
 *   {"cmd":"version"}
 *
 * No external JSON library: handwritten emitter, simple substring
 * parsing on input. Sufficient for v1; will revisit if commands
 * grow beyond a couple of fields.
 */
#define _GNU_SOURCE
#include "cnuaslink_switch.h"

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

struct buf {
	char  *p;
	size_t cap;
	size_t len;
};

static int buf_init(struct buf *b)
{
	b->cap = 4096;
	b->len = 0;
	b->p = malloc(b->cap);
	if (!b->p) return -1;
	b->p[0] = 0;
	return 0;
}

static int buf_reserve(struct buf *b, size_t extra)
{
	if (b->len + extra + 1 <= b->cap) return 0;
	size_t nc = b->cap * 2;
	while (b->len + extra + 1 > nc) nc *= 2;
	char *np = realloc(b->p, nc);
	if (!np) return -1;
	b->p = np; b->cap = nc;
	return 0;
}

static int buf_appendf(struct buf *b, const char *fmt, ...)
	__attribute__((format(printf,2,3)));

static int buf_appendf(struct buf *b, const char *fmt, ...)
{
	va_list ap;
	for (int attempt = 0; attempt < 2; attempt++) {
		va_start(ap, fmt);
		int n = vsnprintf(b->p + b->len, b->cap - b->len, fmt, ap);
		va_end(ap);
		if (n < 0) return -1;
		if ((size_t)n < b->cap - b->len) {
			b->len += (size_t)n;
			return 0;
		}
		if (buf_reserve(b, (size_t)n + 1) < 0) return -1;
	}
	return -1;
}

static const char *find_kv(const char *json, const char *key)
{
	const char *p = strstr(json, key);
	if (!p) return NULL;
	p += strlen(key);
	while (*p && (*p == ' ' || *p == ':' || *p == '"')) p++;
	return p;
}

static int parse_int(const char *s)
{
	while (*s == ' ' || *s == '\t') s++;
	return atoi(s);
}

static int parse_bool(const char *s)
{
	while (*s == ' ' || *s == '\t' || *s == '"') s++;
	if (strncmp(s, "true", 4) == 0) return 1;
	if (strncmp(s, "false", 5) == 0) return 0;
	return -1;
}

static void emit_port_status(struct cnuaslink_switch *s, struct buf *b)
{
	buf_appendf(b, "{\"ok\":true,\"ports\":[");
	for (int i = 0; i < s->n_ports; i++) {
		struct cnuaslink_port *p = &s->ports[i];
		buf_appendf(b,
			"%s{\"port\":%d,\"enabled\":%s,\"link_up\":%s,"
			"\"peer_gpu_id\":%u,"
			"\"rx_frames\":%llu,\"rx_bytes\":%llu,"
			"\"tx_frames\":%llu,\"tx_bytes\":%llu,"
			"\"rx_drop_invalid\":%llu,"
			"\"rx_drop_no_route\":%llu}",
			i ? "," : "",
			p->port_id,
			p->enabled ? "true" : "false",
			p->link_up ? "true" : "false",
			p->peer_gpu_id,
			(unsigned long long)p->stats.rx_frames,
			(unsigned long long)p->stats.rx_bytes,
			(unsigned long long)p->stats.tx_frames,
			(unsigned long long)p->stats.tx_bytes,
			(unsigned long long)p->stats.rx_dropped_invalid,
			(unsigned long long)p->stats.rx_dropped_no_route);
	}
	buf_appendf(b, "]}");
}

struct fdb_emit_ctx {
	struct buf *b;
	int first;
};

static void fdb_emit(void *ctx, uint16_t gpu_id, int port,
                     uint64_t last_seen_ms)
{
	struct fdb_emit_ctx *c = ctx;
	buf_appendf(c->b, "%s{\"gpu_id\":%u,\"port\":%d,\"last_seen_ms\":%llu}",
	            c->first ? "" : ",", gpu_id, port,
	            (unsigned long long)last_seen_ms);
	c->first = 0;
}

static void emit_fdb_dump(struct cnuaslink_switch *s, struct buf *b)
{
	buf_appendf(b, "{\"ok\":true,\"fdb\":[");
	struct fdb_emit_ctx ctx = { .b = b, .first = 1 };
	cnuaslink_fdb_dump(s, fdb_emit, &ctx);
	buf_appendf(b, "]}");
}

static void emit_telemetry(struct cnuaslink_switch *s, struct buf *b)
{
	buf_appendf(b,
		"{\"ok\":true,\"switch_id\":\"%s\","
		"\"frames_rx\":%llu,\"frames_tx\":%llu,\"frames_dropped\":%llu,"
		"\"ports\":%d}",
		s->switch_id,
		(unsigned long long)s->total_frames_rx,
		(unsigned long long)s->total_frames_tx,
		(unsigned long long)s->total_frames_dropped,
		s->n_ports);
}

static void clear_telemetry(struct cnuaslink_switch *s, struct buf *b)
{
	for (int i = 0; i < s->n_ports; i++)
		memset(&s->ports[i].stats, 0, sizeof(s->ports[i].stats));
	s->total_frames_rx = 0;
	s->total_frames_tx = 0;
	s->total_frames_dropped = 0;
	buf_appendf(b, "{\"ok\":true}");
}

static void set_link_state(struct cnuaslink_switch *s, struct buf *b,
                           int port, int enabled)
{
	if (port < 0 || port >= s->n_ports) {
		buf_appendf(b, "{\"ok\":false,\"error\":\"port out of range\"}");
		return;
	}
	s->ports[port].enabled = enabled ? true : false;
	buf_appendf(b, "{\"ok\":true,\"port\":%d,\"enabled\":%s}",
	            port, enabled ? "true" : "false");
}

static void emit_version(struct buf *b)
{
	buf_appendf(b,
		"{\"ok\":true,\"daemon\":\"cnuasgpu-link-switchd\","
		"\"version\":\"0.1.0\",\"protocol_version\":%d}",
		CNUASLINK_VERSION);
}

int cnuaslink_mgmt_handle(struct cnuaslink_switch *s, int conn_fd)
{
	char in[CNUASLINK_MGMT_BUF_SIZE];
	ssize_t n = recv(conn_fd, in, sizeof(in) - 1, 0);
	if (n <= 0)
		return -1;
	in[n] = 0;

	struct buf out;
	if (buf_init(&out) < 0)
		return -1;

	const char *cmd = find_kv(in, "\"cmd\"");
	if (!cmd) {
		buf_appendf(&out, "{\"ok\":false,\"error\":\"missing cmd\"}");
		goto send;
	}

	if (strncmp(cmd, "port_status", 11) == 0) {
		emit_port_status(s, &out);
	} else if (strncmp(cmd, "gpu_fdb_dump", 12) == 0) {
		emit_fdb_dump(s, &out);
	} else if (strncmp(cmd, "telemetry_dump", 14) == 0) {
		emit_telemetry(s, &out);
	} else if (strncmp(cmd, "telemetry_clear", 15) == 0) {
		clear_telemetry(s, &out);
	} else if (strncmp(cmd, "set_link_state", 14) == 0) {
		const char *pp = find_kv(in, "\"port\"");
		const char *pe = find_kv(in, "\"enabled\"");
		if (!pp || !pe) {
			buf_appendf(&out,
				"{\"ok\":false,\"error\":\"port and enabled required\"}");
		} else {
			set_link_state(s, &out, parse_int(pp), parse_bool(pe));
		}
	} else if (strncmp(cmd, "version", 7) == 0) {
		emit_version(&out);
	} else {
		buf_appendf(&out, "{\"ok\":false,\"error\":\"unknown cmd\"}");
	}

send:
	buf_appendf(&out, "\n");
	send(conn_fd, out.p, out.len, MSG_NOSIGNAL);
	free(out.p);
	return 0;
}
