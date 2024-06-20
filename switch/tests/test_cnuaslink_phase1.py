#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later OR MIT
#
# CnuasLink Switch Phase 1 integration test.
#
# Spawns cnuasgpu-link-switchd in a temp run-dir with two SOCK_SEQPACKET
# endpoints attached, then walks discovery, unicast, broadcast, port status
# and link-down drop behaviour.
#
# The cases in this module share one daemon and run in file order, because
# each stage depends on the switch state the previous stage produced (a
# forwarding-database entry has to be learned before unicast can be tested).
# pytest preserves definition order within a module, so that holds.
import json
import os
import socket
import struct
import subprocess
import time

import pytest

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DAEMON = os.path.join(REPO, "switch", "cnuasgpu-link-switchd")

CNUASLINK_MAGIC = 0x484C
CNUASLINK_VERSION = 0x01
TYPE_DATA = 0x01
TYPE_DISCOVERY = 0x06
GPU_BCAST = 0xFFFF

GPU_A = 0x0101
GPU_B = 0x0102


def frame(t: int, src: int, dst: int, payload: bytes) -> bytes:
    hdr = struct.pack("<HBBHHI", CNUASLINK_MAGIC, CNUASLINK_VERSION, t,
                      src, dst, len(payload))
    return hdr + payload


def parse_hdr(buf: bytes):
    magic, ver, t, src, dst, ln = struct.unpack("<HBBHHI", buf[:12])
    return dict(magic=magic, ver=ver, type=t, src=src, dst=dst, length=ln,
                payload=buf[12:12 + ln])


def mgmt_call(run_dir: str, obj: dict) -> dict:
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.connect(os.path.join(run_dir, "mgmt.sock"))
    s.sendall(json.dumps(obj).encode())
    data = b""
    while True:
        chunk = s.recv(8192)
        if not chunk:
            break
        data += chunk
        if b"\n" in chunk:
            break
    s.close()
    return json.loads(data.decode().strip())


def connect_port(run_dir: str, port: int) -> socket.socket:
    s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
    s.connect(os.path.join(run_dir, f"port_{port}.sock"))
    s.settimeout(2.0)
    return s


def assert_no_frame(sock: socket.socket, msg: str) -> None:
    """Assert that nothing arrives on ``sock`` within a short window."""
    sock.settimeout(0.3)
    try:
        leaked = sock.recv(4096)
    except socket.timeout:
        return
    finally:
        sock.settimeout(2.0)
    pytest.fail(f"{msg}: {leaked!r}")


class Link:
    """The daemon under test plus its two connected endpoints."""

    def __init__(self, run_dir, proc, a, b):
        self.run_dir = run_dir
        self.proc = proc
        self.a = a
        self.b = b

    def mgmt(self, obj):
        return mgmt_call(self.run_dir, obj)


@pytest.fixture(scope="module")
def link(tmp_path_factory):
    if not os.path.exists(DAEMON):
        pytest.skip(f"cnuasgpu-link-switchd not built at {DAEMON}; "
                    f"run 'make -C switch' first")

    run_dir = str(tmp_path_factory.mktemp("cnuaslink"))
    proc = subprocess.Popen(
        [DAEMON, "--run-dir", run_dir, "--ports", "4",
         "--switch-id", "test-switch", "--log-level", "info"],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    time.sleep(0.5)
    if proc.poll() is not None:
        _, err = proc.communicate(timeout=2)
        pytest.fail(f"daemon exited early: {err.decode(errors='replace')}")

    a = connect_port(run_dir, 0)
    b = connect_port(run_dir, 1)
    time.sleep(0.2)
    try:
        yield Link(run_dir, proc, a, b)
    finally:
        a.close()
        b.close()
        proc.terminate()
        try:
            proc.wait(timeout=2)
        except subprocess.TimeoutExpired:
            proc.kill()


def test_version(link):
    v = link.mgmt({"cmd": "version"})
    assert v.get("ok") is True, v
    assert v.get("daemon") == "cnuasgpu-link-switchd", v


def test_discovery_learns_gpu_fdb(link):
    link.a.send(frame(TYPE_DISCOVERY, GPU_A, 0, b"hello"))
    link.b.send(frame(TYPE_DISCOVERY, GPU_B, 0, b"hello"))
    time.sleep(0.2)

    fdb = link.mgmt({"cmd": "gpu_fdb_dump"})
    assert fdb["ok"] is True, fdb
    ids = {e["gpu_id"]: e["port"] for e in fdb["fdb"]}
    assert ids.get(GPU_A) == 0, ids
    assert ids.get(GPU_B) == 1, ids


def test_unicast_forwarding(link):
    link.a.send(frame(TYPE_DATA, GPU_A, GPU_B, b"unicast-payload"))
    f = parse_hdr(link.b.recv(4096))
    assert f["type"] == TYPE_DATA, f
    assert f["src"] == GPU_A, f
    assert f["dst"] == GPU_B, f
    assert f["payload"] == b"unicast-payload", f


def test_broadcast_reaches_peer(link):
    link.b.send(frame(TYPE_DATA, GPU_B, GPU_BCAST, b"broadcast"))
    fa = parse_hdr(link.a.recv(4096))
    assert fa["payload"] == b"broadcast", fa


def test_broadcast_not_looped_back_to_ingress(link):
    assert_no_frame(link.b, "sender received its own broadcast")


def test_port_status_counters(link):
    ps = link.mgmt({"cmd": "port_status"})
    assert ps["ok"] is True, ps
    port0 = next(p for p in ps["ports"] if p["port"] == 0)
    port1 = next(p for p in ps["ports"] if p["port"] == 1)
    assert port0["link_up"] and port1["link_up"], ps
    assert port0["peer_gpu_id"] == GPU_A, port0
    assert port1["peer_gpu_id"] == GPU_B, port1
    assert port0["rx_frames"] >= 2, port0
    assert port1["tx_frames"] >= 1, port1


def test_disabled_port_drops_frames(link):
    r = link.mgmt({"cmd": "set_link_state", "port": 1, "enabled": False})
    assert r["ok"] is True, r

    link.a.send(frame(TYPE_DATA, GPU_A, GPU_B, b"should-drop"))
    assert_no_frame(link.b, "frame forwarded to a disabled port")


def test_telemetry_records_the_drop(link):
    tel = link.mgmt({"cmd": "telemetry_dump"})
    assert tel["ok"] is True, tel
    assert tel["switch_id"] == "test-switch", tel
    assert tel["frames_dropped"] >= 1, tel
