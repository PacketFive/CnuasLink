# SPDX-License-Identifier: GPL-2.0-or-later OR MIT
from __future__ import annotations

import json
import time

import typer
from rich.console import Console
from rich.table import Table

from cnuaslink_cli.client import MgmtClient

app = typer.Typer(no_args_is_help=True)
console = Console()


def _client(ctx: typer.Context) -> MgmtClient:
    return ctx.obj["client"]


@app.command("dump")
def dump(
    ctx: typer.Context,
    json_output: bool = typer.Option(False, "--json", help="JSON output"),
) -> None:
    """Dump GPU forwarding table."""
    resp = _client(ctx).send({"cmd": "gpu_fdb_dump"})
    if not resp.get("ok"):
        console.print(f"[red]Error:[/red] {resp.get('error', resp)}")
        raise typer.Exit(3)

    entries = resp.get("fdb", [])
    if json_output:
        console.print(json.dumps(entries, indent=2))
        return

    if not entries:
        console.print("(empty)")
        return

    now_ms = int(time.monotonic() * 1000)
    t = Table(title="CnuasLink GPU FDB")
    t.add_column("GPU ID")
    t.add_column("PORT", justify="right")
    t.add_column("AGE (ms)", justify="right")
    for e in sorted(entries, key=lambda x: x["gpu_id"]):
        age = max(0, now_ms - e["last_seen_ms"])
        t.add_row(f"0x{e['gpu_id']:04x}", str(e["port"]), str(age))
    console.print(t)
