# SPDX-License-Identifier: GPL-2.0-or-later OR MIT
from __future__ import annotations

import json

import typer
from rich.console import Console
from rich.table import Table

from cnuaslink_cli.client import MgmtClient

app = typer.Typer(no_args_is_help=True)
console = Console()


def _client(ctx: typer.Context) -> MgmtClient:
    return ctx.obj["client"]


@app.command("show")
def show(
    ctx: typer.Context,
    json_output: bool = typer.Option(False, "--json", help="JSON output"),
) -> None:
    """Switch-wide counters."""
    resp = _client(ctx).send({"cmd": "telemetry_dump"})
    if not resp.get("ok"):
        console.print(f"[red]Error:[/red] {resp}")
        raise typer.Exit(3)

    if json_output:
        console.print(json.dumps(resp, indent=2))
        return

    t = Table(title=f"CnuasLink Switch '{resp.get('switch_id')}'")
    t.add_column("Counter")
    t.add_column("Value", justify="right")
    t.add_row("Ports",          str(resp["ports"]))
    t.add_row("Frames RX",      str(resp["frames_rx"]))
    t.add_row("Frames TX",      str(resp["frames_tx"]))
    t.add_row("Frames Dropped", str(resp["frames_dropped"]))
    console.print(t)


@app.command("clear")
def clear(ctx: typer.Context) -> None:
    """Reset all counters."""
    resp = _client(ctx).send({"cmd": "telemetry_clear"})
    if not resp.get("ok"):
        console.print(f"[red]Error:[/red] {resp}")
        raise typer.Exit(3)
    console.print("[green]counters cleared[/green]")
