# SPDX-License-Identifier: GPL-2.0-or-later OR MIT
from __future__ import annotations

import json
from typing import Optional

import typer
from rich.console import Console
from rich.table import Table

from cnuaslink_cli.client import MgmtClient

app = typer.Typer(no_args_is_help=True)
console = Console()


def _client(ctx: typer.Context) -> MgmtClient:
    return ctx.obj["client"]


def _err(resp: dict) -> None:
    if not resp.get("ok"):
        console.print(f"[red]Error:[/red] {resp.get('error', resp)}")
        raise typer.Exit(3)


@app.command("status")
def status(
    ctx: typer.Context,
    port: Optional[int] = typer.Argument(None, help="Port number"),
    json_output: bool = typer.Option(False, "--json", help="JSON output"),
) -> None:
    """Show one or all ports."""
    resp = _client(ctx).send({"cmd": "port_status"})
    _err(resp)

    ports = resp.get("ports", [])
    if port is not None:
        ports = [p for p in ports if p["port"] == port]
        if not ports:
            console.print(f"[red]Error:[/red] port {port} not found")
            raise typer.Exit(3)

    if json_output:
        console.print(json.dumps(ports, indent=2))
        return

    t = Table(title="CnuasLink Switch Ports")
    t.add_column("PORT", justify="right")
    t.add_column("ENABLED")
    t.add_column("LINK")
    t.add_column("PEER GPU", justify="right")
    t.add_column("RX-FR", justify="right")
    t.add_column("RX-B", justify="right")
    t.add_column("TX-FR", justify="right")
    t.add_column("TX-B", justify="right")
    t.add_column("DROP-INV", justify="right")
    t.add_column("DROP-NORT", justify="right")

    for p in ports:
        link = "[green]UP[/green]" if p["link_up"] else "[red]DOWN[/red]"
        peer = f"0x{p['peer_gpu_id']:04x}" if p["peer_gpu_id"] else "-"
        t.add_row(
            str(p["port"]),
            "yes" if p["enabled"] else "no",
            link,
            peer,
            str(p["rx_frames"]), str(p["rx_bytes"]),
            str(p["tx_frames"]), str(p["tx_bytes"]),
            str(p["rx_drop_invalid"]),
            str(p["rx_drop_no_route"]),
        )
    console.print(t)
