# cnuaslink-cli

CLI for the CnuasLink Switch daemon (`cnuasgpu-link-switchd`). Talks JSON over the
mgmt UNIX socket exposed by the daemon (default `/var/run/cnuaslink/mgmt.sock`).

## Install (editable)

```sh
pip install -e .
```

## Usage

```sh
cnuaslink-cli port status
cnuaslink-cli port status 0
cnuaslink-cli fdb dump
cnuaslink-cli telemetry show
cnuaslink-cli telemetry clear
cnuaslink-cli link up 0
cnuaslink-cli link down 1
cnuaslink-cli version
cnuaslink-cli --socket /run/myrun/mgmt.sock port status
```

JSON output is available on most commands via `--json`.
