#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later OR MIT
"""End-to-end test: cnuaslink-cli against a real cnuasgpu-link-switchd.

The cases share one daemon and run in file order, because the link up and
link down cases assert on state the previous case set.
"""

from __future__ import annotations

import os
import socket
import struct
import subprocess
import sys
import time
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
DAEMON = REPO / "switch" / "cnuasgpu-link-switchd"
CLI_PKG = REPO / "cli"

DISCOVERED_GPU = 0xABCD


def make_discovery(src_gpu: int) -> bytes:
    return struct.pack("<HBBHHI", 0x484C, 1, 0x06, src_gpu, 0, 0)


def run_cli(socket_path: str, *args: str) -> subprocess.CompletedProcess:
    env = os.environ.copy()
    env["PYTHONPATH"] = str(CLI_PKG) + os.pathsep + env.get("PYTHONPATH", "")
    return subprocess.run(
        [sys.executable, "-m", "cnuaslink_cli.main",
         "--socket", socket_path, *args],
        capture_output=True, text=True, env=env, timeout=10,
    )


class Cli:
    """Bound to one running daemon's management socket."""

    def __init__(self, run_dir: str):
        self.run_dir = run_dir
        self.socket_path = os.path.join(run_dir, "mgmt.sock")

    def __call__(self, *args: str) -> subprocess.CompletedProcess:
        return run_cli(self.socket_path, *args)


@pytest.fixture(scope="module")
def cli(tmp_path_factory):
    if not DAEMON.exists():
        pytest.skip(f"cnuasgpu-link-switchd not built at {DAEMON}; "
                    f"run 'make -C switch' first")

    run_dir = str(tmp_path_factory.mktemp("cnuaslink-cli"))
    proc = subprocess.Popen(
        [str(DAEMON), "--run-dir", run_dir, "--ports", "4",
         "--switch-id", "cli-test", "--log-level", "warn"],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    time.sleep(0.5)
    if proc.poll() is not None:
        _, err = proc.communicate(timeout=2)
        pytest.fail(f"daemon exited early: {err.decode(errors='replace')}")

    try:
        yield Cli(run_dir)
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=3)
        except subprocess.TimeoutExpired:
            proc.kill()


def test_version(cli):
    r = cli("version")
    assert r.returncode == 0, (r.stdout, r.stderr)
    assert "cnuasgpu-link-switchd" in r.stdout, r.stdout


def test_port_status(cli):
    r = cli("port", "status")
    assert r.returncode == 0, (r.stdout, r.stderr)
    assert "CnuasLink Switch Ports" in r.stdout, r.stdout


def test_fdb_dump_shows_discovered_gpu(cli):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
    s.connect(os.path.join(cli.run_dir, "port_2.sock"))
    s.send(make_discovery(DISCOVERED_GPU))
    time.sleep(0.2)
    s.close()

    r = cli("fdb", "dump")
    assert r.returncode == 0, (r.stdout, r.stderr)
    assert f"{DISCOVERED_GPU:#x}" in r.stdout.lower(), r.stdout


def test_fdb_dump_json(cli):
    r = cli("fdb", "dump", "--json")
    assert r.returncode == 0, (r.stdout, r.stderr)
    assert '"gpu_id"' in r.stdout, r.stdout


def test_telemetry_show(cli):
    r = cli("telemetry", "show")
    assert r.returncode == 0, (r.stdout, r.stderr)
    assert "Frames RX" in r.stdout, r.stdout


def test_telemetry_clear(cli):
    r = cli("telemetry", "clear")
    assert r.returncode == 0, (r.stdout, r.stderr)
    assert "cleared" in r.stdout, r.stdout


def test_link_down(cli):
    r = cli("link", "down", "1")
    assert r.returncode == 0, (r.stdout, r.stderr)
    assert "DOWN" in r.stdout, r.stdout


def test_disabled_state_is_visible(cli):
    r = cli("port", "status", "1", "--json")
    assert r.returncode == 0, (r.stdout, r.stderr)
    assert '"enabled": false' in r.stdout, r.stdout


def test_link_up(cli):
    r = cli("link", "up", "1")
    assert r.returncode == 0, (r.stdout, r.stderr)
    assert "UP" in r.stdout, r.stdout


def test_bad_socket_path_fails_gracefully():
    bad = run_cli("/nonexistent/mgmt.sock", "port", "status")
    assert bad.returncode != 0, (bad.stdout, bad.stderr)
