# SPDX-License-Identifier: GPL-2.0-or-later OR MIT
from __future__ import annotations

import typer

from cnuaslink_cli.client import MgmtClient
from cnuaslink_cli.commands import port, fdb, telemetry, link, version

app = typer.Typer(
    name="cnuaslink-cli",
    help="CnuasLink Switch (NVSwitch-equivalent) management CLI",
    no_args_is_help=True,
)

app.add_typer(port.app,      name="port",      help="Port status / counters")
app.add_typer(fdb.app,       name="fdb",       help="GPU forwarding database")
app.add_typer(telemetry.app, name="telemetry", help="Switch-wide counters")
app.add_typer(link.app,      name="link",      help="Enable / disable ports")
app.add_typer(version.app,   name="version",   help="Daemon version")


@app.callback()
def _root(
    ctx: typer.Context,
    socket: str = typer.Option(
        "/var/run/cnuaslink/mgmt.sock", "--socket",
        help="Path to cnuasgpu-link-switchd mgmt socket",
    ),
) -> None:
    ctx.ensure_object(dict)
    ctx.obj["client"] = MgmtClient(socket)


def cli() -> None:
    app()


if __name__ == "__main__":
    cli()
