<!-- SPDX-License-Identifier: MIT -->

# GNSS on Pixel 8a (akita)

Status: **working (first fix verified 2026-12-26)**. The S5300's integrated
Samsung KEPLER receiver is driven entirely by open-source userspace tools;
the receiver firmware and the board session profile are owner-private data
kept on the phone root, never in the kit.

## Hardware and kernel

- The KEPLER core is inside the Exynos 5300 modem and receives firmware over
  CPIF shared memory. Kernel support is mainline:
  - `samsung,exynos-gnss` handshake device on `gpa5-3` / `gpp4-3` (`gnssif`),
    which creates `/dev/gnss_ipc`.
  - `samsung,gnss-spi` on USI3 of HSI0 (`spi21`) at 3.125 MHz with
    `samsung,spi-feedback-delay = <2>`; the mainline SPI controller needed
    delay 2 (with 0, CHPP frames came back with bit slips).
  - S2MPG15 `ldo9s`, `ldo10s`, `ldo11s` (GNSS core/RF/aux) enabled
    always-on.
- CPIF creates `/dev/gnss_boot`, `/dev/gnss_dump` and `/dev/umts_boot0`.
- Kernel commits: `af8acc015` (GNSS link) and `3fd0ac028` (rails + delay 2)
  on `akita-hwe/linux` `main`.

## Userspace stack

- **`gnss-codeload`** (private `/usr/local/sbin/gnss-codeload`, built from the
  `akita-hwe/exynos-modem` fork): waits for the CP ONLINE, resets the receiver
  with the stock BLC/INIT sequence, stages `/usr/lib/firmware/kepler.bin` into
  the GNSS shared-memory window and starts the core. Its `--vendor-cpif`
  option selects the vendor `cpif` `struct gnss_image` layout and accepts the
  BLC status-1 replies that stock ignores.
- **`kepler-gnssd`** (private `/usr/local/sbin/kepler-gnssd`, same fork):
  opens `/dev/gnss_ipc` and `/dev/gnss_dump`, performs CHPP reset/discovery/
  timesync/BETP service open, sends the six-record board configuration
  prologue from `/etc/kepler-gnssd/session-prologue.bin`, and serves NMEA
  over `/run/gnss-share.sock`. Navigation starts when the first NMEA client
  connects and stops when the last disconnects. It treats `cpif`'s 100 ms
  empty-read return (0) as idle instead of EOF and retries transient `EBUSY`
  CHPP writes while the receiver boots or resets.
- The `akita-hwe/exynos-modem` fork (branch `sd-libsamsung-sit`, commits
  `5a3cf17`, `cd78490`, `7a9e22b`) carries these GNSS userspace changes,
  the cpif `poll()` fix for the OEM/GEMS daemon and the SIT SIM PIN1 builder
  on top of the exynos-modem tree.

### Private files (never committed)

- `/usr/lib/firmware/kepler.bin` — owner's firmware, extracted privately from
  the factory `vendor.img` (`debugfs -R 'dump /firmware/kepler.bin ...'`).
- `/etc/kepler-gnssd/session-prologue.bin` — captured board session profile
  (six records, 526 bytes). Keep it private on the root; the service will not
  start without it.
- The two binaries above, built from the exynos-modem workspace (GPL-2.0-or-
  later; attribution in `NOTICE` and the licensing terms of that workspace).

## Services and normal application access

The kit installs two units (enabled only when the private GNSS files above
are present):

1. `akita-gnss-codeload.service` (oneshot, after `akita-modem-online.service`)
   loads and starts the KEPLER core.
2. `akita-gnss.service` runs `kepler-gnssd`, owning `/dev/gnss_ipc`/
   `/dev/gnss_dump` and exposing `/run/gnss-share.sock` (mode 0660, group
   `geoclue`).

A GeoClue drop-in (`/etc/geoclue/conf.d/90-akita-gnss.conf`) points GeoClue's
Network NMEA source at `/run/gnss-share.sock`. GeoClue's IP, Wi-Fi, 3G and
modem sources remain enabled at their defaults, so coarse network location
works while GNSS acquires a fix (the same split Android uses: network
location is the coarse fallback; GNSS gives the precise fix). GeoClue's
network sources are not fed back into the KEPLER receiver as AGPS/SUPL
assistance; the receiver acquires ephemeris from the satellites itself.

GeoClue needs the distribution packages `geoclue`, `avahi`, `json-glib` and
`libsoup3` (plus the usual `glib2`, `libmm-glib`, `NetworkManager` and
`ModemManager` already present). GeoClue runs as the `geoclue` user/group
created by its sysusers file; D-Bus activates `geoclue.service` on demand.

Useful checks on the phone:

```sh
systemctl status akita-gnss-codeload akita-gnss
ls -l /run/gnss-share.sock
# GeoClue test client (needs a running GeoClue authorization agent):
/usr/lib/geoclue-2.0/demos/where-am-i
# Or connect directly to the NMEA socket:
python3 - <<'PY'
import socket
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.connect("/run/gnss-share.sock")
print(s.recv(4096).decode(errors="replace"))
PY
```

`where-am-i` or a browser should report coordinates once GeoClue connects and
the receiver has a fix. Typical time-to-first-fix near a window is a few
seconds to a minute; indoors it can need considerably longer, as the receiver
requires at least five usable satellites.

If the receiver is wedged after a crash or manual experiment, reset it with:

```sh
systemctl stop akita-gnss
systemctl restart akita-gnss-codeload
systemctl start akita-gnss
```

## Build and provisioning sketch

On the owner's PC, clone the `akita-hwe/exynos-modem` fork (branch
`sd-libsamsung-sit`, based on commit `eba1e23`):

```sh
git clone --branch sd-libsamsung-sit \
  https://github.com/akita-hwe/exynos-modem.git
cd exynos-modem
export CARGO_TARGET_AARCH64_UNKNOWN_LINUX_GNU_LINKER=/path/to/aarch64-linux-gnu-gcc
cargo build --release --target aarch64-unknown-linux-gnu -p gnss-codeload -p kepler-gnssd
```

Install `gnss-codeload` and `kepler-gnssd` to `/usr/local/sbin/` on the root,
copy the owner's `kepler.bin` to `/usr/lib/firmware/kepler.bin` and the
captured `session-prologue.bin` to
`/etc/kepler-gnssd/session-prologue.bin`, then run
`tools/install-device-support --root ROOT --cc aarch64-linux-gnu-gcc`
(or on the phone). On a fresh root, install GeoClue and its dependencies with
the distribution package manager before relying on `where-am-i`/browser
location.
