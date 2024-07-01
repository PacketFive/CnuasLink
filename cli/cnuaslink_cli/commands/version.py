# SPDX-License-Identifier: GPL-2.0-or-later OR MIT
from __future__ import annotations

import json

import typer
from rich.console import Console

from cnuaslink_cli.client import MgmtClient
from cnuaslink_cli import __version__

app = typer.Typer(invoke_without_command=True)
console = Console()


@app.callback(invoke_without_command=True)
def show(
    ctx: typer.Context,
    json_output: bool = typer.Option(False, "--json", help="JSON output"),
) -> None:
    """Show daemon and CLI versions."""
    if ctx.invoked_subcommand is not None:
        return
    client: MgmtClient = ctx.obj["client"]
    try:
        resp = client.send({"cmd": "version"})
    except (ConnectionRefusedError, FileNotFoundError) as e:
        if json_output:
            console.print(json.dumps({"cli_version": __version__,
                                      "daemon_error": str(e)}))
        else:
            console.print(f"cnuaslink-cli  : {__version__}")
            console.print(f"daemon      : [red]unreachable[/red] ({e})")
        return

    if json_output:
        resp["cli_version"] = __version__
        console.print(json.dumps(resp, indent=2))
        return
    console.print(f"cnuaslink-cli  : {__version__}")
    console.print(f"daemon      : {resp.get('daemon')} {resp.get('version')}")
    console.print(f"protocol    : v{resp.get('protocol_version')}")
