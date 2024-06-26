# SPDX-License-Identifier: GPL-2.0-or-later OR MIT
from __future__ import annotations

import json
import socket
from typing import Any


class MgmtClient:
    """JSON-over-UNIX-socket client for cnuasgpu-link-switchd."""

    def __init__(self, socket_path: str = "/var/run/cnuaslink/mgmt.sock") -> None:
        self._path = socket_path

    def send(self, command: dict[str, Any]) -> dict[str, Any]:
        sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        sock.settimeout(5.0)
        try:
            sock.connect(self._path)
            sock.sendall(json.dumps(command).encode())
            data = b""
            while True:
                chunk = sock.recv(8192)
                if not chunk:
                    break
                data += chunk
                if b"\n" in data:
                    break
            return json.loads(data.decode().strip())
        finally:
            sock.close()
