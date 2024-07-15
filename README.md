# CnuasLink - Cnuas Virtual GPU Interconnect

CnuasLink is an **NVSwitch-equivalent** virtual interconnect for the
[CnuasGPU](https://github.com/PacketFive/CnuasGPU) virtual GPU. It provides a
software switch daemon (`cnuasgpu-link-switchd`) and a management CLI
(`cnuaslink-cli`) that together emulate a multi-GPU interconnect over UNIX
sockets.

See [`docs/CnuasLink_Switch_Design.md`](docs/CnuasLink_Switch_Design.md)
for the architecture spec.

## Components

| Path | Description |
|---|---|
| `switch/` | `cnuasgpu-link-switchd` daemon: SOCK_SEQPACKET ports, FDB learning, JSON mgmt API |
| `cli/` | `cnuaslink-cli`: Typer/Rich CLI for the daemon (port/fdb/telemetry/link/version) |
| `docs/` | Design document |

## Quick build

```sh
# Sources
git clone git@github.com:PacketFive/CnuasLink.git
cd CnuasLink

# Switch daemon
make -C switch

# CLI (Python, Typer + Rich)
pip install -e cli
```

## Run

```sh
# Start the switch with 8 ports
sudo mkdir -p /var/run/cnuaslink
switch/cnuasgpu-link-switchd --run-dir /var/run/cnuaslink --ports 8 &

# Inspect it
cnuaslink-cli port status
cnuaslink-cli fdb dump
cnuaslink-cli telemetry show
```

## Wire protocol

12-byte header + payload, little-endian on the wire:

```
+--------+------+------+----------+----------+--------+---------+
| Magic  | Ver  | Type | Src GPU  | Dst GPU  | Length | Payload |
| 0x484C | 0x01 |  1B  |    2B    |    2B    |   4B   |   N B   |
+--------+------+------+----------+----------+--------+---------+
```

Frame types: DATA, DOORBELL, ATOMIC, COLLECTIVE_REDUCE, COLLECTIVE_GATHER,
DISCOVERY, LINK_KEEPALIVE. See `switch/include/cnuaslink_proto.h`.

## License

Dual-licensed under GPL-2.0-or-later **OR** MIT. See `LICENSE`.

## Project context

CnuasLink is one of three independent components used by the
[Cnuas Virtual Datacenter (vdc)](https://github.com/PacketFive/vdc):

- **[CnuasGPU](https://github.com/PacketFive/CnuasGPU)** - virtual GPU
- **[CnuasLink](https://github.com/PacketFive/CnuasLink)** - GPU interconnect (this repo)
- **[CnuasSwitch](https://github.com/PacketFive/CnuasSwitch)** - virtual Ethernet /
  InfiniBand switch (RoCEv2)
