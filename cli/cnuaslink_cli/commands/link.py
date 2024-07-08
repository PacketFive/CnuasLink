# SPDX-License-Identifier: GPL-2.0-or-later OR MIT
from __future__ import annotations

import typer
from rich.console import Console

from cnuaslink_cli.client import MgmtClient

app = typer.Typer(no_args_is_help=True)
console = Console()


def _client(ctx: typer.Context) -> MgmtClient:
    return ctx.obj["client"]


def _set(client: MgmtClient, port: int, enabled: bool) -> None:
    resp = client.send({"cmd": "set_link_state", "port": port,
                        "enabled": enabled})
    if not resp.get("ok"):
        console.print(f"[red]Error:[/red] {resp.get('error', resp)}")
        raise typer.Exit(3)
    state = "[green]UP[/green]" if enabled else "[red]DOWN[/red]"
    console.print(f"port {port} {state}")


@app.command("up")
def up(
    ctx: typer.Context,
    port: int = typer.Argument(..., help="Port number"),
) -> None:
    """Enable a port."""
    _set(_client(ctx), port, True)


@app.command("down")
def down(
    ctx: typer.Context,
    port: int = typer.Argument(..., help="Port number"),
) -> None:
    """Disable a port."""
    _set(_client(ctx), port, False)
