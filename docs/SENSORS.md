<!-- SPDX-License-Identifier: MIT -->

# Pixel 8a (akita) sensors / AoC notes

Status: 2026-12-24 (late). **Persistent sensor proxy and owner registry
installer are implemented and running on the phone.** The AoC's sensors are
exposed through iio-sensor-proxy's standard D-Bus API
(`net.hadess.SensorProxy`). All vendor registry/calibration data stays
private on the owner's phone/PC and is never committed.

## Architecture

- The accelerometer, gyroscope, ALS/proximity, barometer/magnetometer are
  **not on AP buses**; there are no `/sys/bus/iio/devices`. They are driven
  by the Always-on Compute (AoC) subsystem (`aoc.bin`), reached from Linux
  through Trusty/GSA/AoC and the USF sensor protocol on
  `/dev/acd-com.google.usf` (and its `.non_wake_up` twin).
- The AoC needs its sensor rails: S2MPG15 **LDO5S/LDO7S**. The akita DT
  describes the real rails (commit `804df66fa`, fork `main`), and the kit's
  `userspace/bin/akita-aoc-start` (`akita-aoc.service`) cycles them off/on
  before loading Trusty/GSA and starting the AoC.
- `akita-sensor-proxy.service` requires `akita-aoc.service`, starts after it
  and `dbus.service`, waits until `/run/akita/aoc-loaded` is at least 15 s old
  (so the I3C LSM6DSV probe is not missed), then loads the sensor registry
  once per AoC boot.
- The owner's sensor registry is extracted from the owner's own factory
  image (private) by the neutral kit tool `tools/provision-owner-data`
  (which also extracts the AoC/speaker/haptics/Wi-Fi/BT firmware), or by
  `tools/install-sensor-registry` for just the registry:
  `tools/provision-owner-data --root ROOT stuff/vendor.img`
  into `/usr/share/akita/sensors/registry` (with `append/`), mode 700/600.
  The tools support `vendor.img` or the factory/image zip (unzip + debugfs),
  including sparse images with `simg2img`. Owner overrides go in
  `/etc/akita/sensors/registry/*.reg` (loaded last, soft-fail so a typo
  cannot stop the stock/calibration scripts).
  `tools/install-device-support --root DIR --owner-image SOURCE` does the
  device-support install and owner-data provisioning in one command. For a
  fresh image, `tools/build-rootfs --distro alarm --owner-image SOURCE` /
  `--distro fedora --owner-image SOURCE` (and `tools/root-on-pc build`)
  runs the provisioning automatically in the same build and installs the
  runtime packages (`python-gobject`/`python3-gobject`, `f2fs-tools`) and
  `neard`/`nfctool` too (built from the `akita-hwe/neard` fork on Arch, packaged 0.19 + `neard-tools` on Fedora).
- Factory calibration: akita's `persist` is **f2fs** (unlike the Pixel 7
  Pro's ext4). `usf_backend.py` detects the filesystem magic read-only and
  uses `dump.f2fs -f -r -o <tempdir> /dev/...` (f2fs-tools installed in the
  root) to extract `/sensors/registry/*.reg` (5 files: accel, gyro, ALS,
  prox, baro). The persist partition stays `ro=1`, is never mounted or
  written. `debugfs` remains the fallback for ext4.
- Loaded private registry files on this boot: 5 `akita_*.reg` + append
  `motion_state.reg`, `power.reg`, plus the 5 calibration scripts. No
  registry/calibration contents are stored in this repository.

## Persistent Linux stack in the kit

| Piece | Path | Notes |
| --- | --- | --- |
| Service | `userspace/systemd/system/akita-sensor-proxy.service` | Type=dbus, `BusName=net.hadess.SensorProxy`, `Requires=akita-aoc.service`, `Environment=AKITA_PANEL_HZ=drm`, enabled at boot via multi-user wants |
| Python modules | `userspace/lib/akita-sensors/` (`usf.py`, `usf_backend.py`, `sensor_proxy.py`, `gyro.py`) | Adapted from the reference sensor package 0.2.6 (MIT, copyright retained in NOTICE); neutral paths/names; gyro interface renamed `org.akita.SensorProxy.Gyro1` |
| CLI wrappers | `userspace/bin/akita-sensor-proxy`, `akita-usf`, `akita-gyro` | installed in `/usr/bin`; `akita-usf` is the bring-up/list/sample client; `akita-gyro` reads the 240 Hz gyro stream |
| D-Bus policy | `userspace/dbus/net.hadess.SensorProxy.conf` | `/etc/dbus-1/system.d`; root owns name, everyone can read/claim sensors |
| Installer | `tools/install-device-support` | installs modules, wrappers, service, policy; enables `akita-sensor-proxy.service` |
| Owner provisioning | `tools/provision-owner-data` (also `build-rootfs --owner-image`, `root-on-pc build --owner-image`, `install-device-support --owner-image`) | owner-run once with their factory image; private sensor registry + AoC/CS35L41/CS40L26/BCM4383 firmware; never shipped. Fresh Arch builds also install `python-gobject`/`f2fs-tools` and build `neard`+`nfctool` automatically |
| Registry installer | `tools/install-sensor-registry` | owner-run; private registry only from owner's image |
| AoC start | `userspace/bin/akita-aoc-start` | unchanged: Trusty/GSA/AoC rails cycle/firmware/sound; writes `/run/akita/aoc-loaded` |
| Auto-rotate | not included | the upstream Hyprland autorotate helper was intentionally not ported (no DE on this root; neutral kit). Desktops (Hyprland/Plasma) consume `net.hadess.SensorProxy` themselves; add a compositor-specific hook later if desired |

## Standard API exposed

`net.hadess.SensorProxy` on the system bus at `/net/hadess/SensorProxy`:

- `HasAccelerometer`, `AccelerometerOrientation`, `AccelerometerTilt`,
  `Claim/ReleaseAccelerometer`
- `HasAmbientLight`, `LightLevelUnit` (`lux`), `LightLevel`,
  `Claim/ReleaseLight`
- `HasProximity`, `ProximityNear`, `Claim/ReleaseProximity`
- `/net/hadess/SensorProxy/Compass` (`net.hadess.SensorProxy.Compass`):
  `HasCompass`, `CompassHeading`, `Claim/ReleaseCompass`
- `/net/hadess/SensorProxy/Gyro` (`org.akita.SensorProxy.Gyro1`):
  `HasGyroscope`, `MinRate`, `MaxRate`, `RecordSize` (24),
  `TimestampClock=monotonic`, `ClaimGyroscope(rate_hz) -> (fd, rate_hz)`,
  `ReleaseGyroscope`; SOCK_SEQPACKET records `u64 timestamp_ns, f32 x/y/z,
  u32 seq`

As in iio-sensor-proxy, a sensor runs only while some client holds a claim,
and a claim ends when the client leaves the bus. UI sensors use the
non-wake-up USF channel so they do not block suspend. D-Bus claim failures
are now returned as D-Bus errors (they no longer hang the method call).

## Physical sensors / akita-specific findings

| Sensor | Part | AoC/USF path | Exposed kind |
| --- | --- | --- | --- |
| Accelerometer | ST LSM6DSV | `/dev/lsm6dsv/0/accel` (type 1) | accel (15 Hz) |
| Gyroscope | ST LSM6DSV | `/dev/lsm6dsv/0/gyro` (type 2) | gyro stream 15–480 Hz |
| Ambient light | TI TMD3719 | `/dev/tmd3719/0/als` (type 9) | light (lux) |
| Proximity | TI TMD3719 | `/dev/tmd3719/0/prox` (type 3) | proximity |
| Barometer + temp | ICP20100 | `/dev/icp20100/0/baro` (type 4), temp (5) | listed, not exposed by proxy |
| Magnetometer | MMC56X3X | `/dev/mmc56x3x/0/mag` (type 6) | compass heading |
| Magnetometer temp | MMC56X3X | `/dev/mmc56x3x/0/temp` etc | listed |
| Virtual sensors | AoC fusion | orientation, rotation, gravity, linear accel, step, tilt, significant motion, pickup, binned brightness, etc. | listed (not all exposed) |
| Touch gestures | Goodix | `/dev/gtx/0` touch single-tap/long-press | listed |

- Full registry load on this boot reports **40 sensors** (the earlier 36
  count was from a shorter wait; `akita-usf --list` with the registry loaded
  lists all 40).
- **Fused auto-brightness (type 48) and fused orientation (type 24)
  fail StartSampling with `UsfErr 2 (FAILED)` on akita** even when their
  physical dependencies are started or panel props/display info are sent.
  The proxy therefore uses the physical TMD3719 Ambient Light (`type 9`,
  `vals[0]` is the calibrated lux reading) for light, and the MMC56X3X
  Magnetometer (`type 6`, heading from `atan2(-x, y)`) for compass instead
  of the fused sensors. `AccelerometerOrientation`/`Tilt` are computed from
  accel by iio-sensor-proxy's algorithm as before.
- Display state: TMD3719 is timed to the panel, so the proxy sends
  `display_info` (DPMS, backlight DBV, refresh rate) every second while
  light/proximity are claimed. `AKITA_PANEL_HZ=drm` reads the active DSI
  CRTC's refresh rate from `/sys/kernel/debug/dri/*/state`; with no active
  CRTC (headless boot) it falls back to 60 Hz once and logs that.

## Verified on the phone (2026-12-24)

- Service active; logs show calibration scripts loaded via `dump.f2fs`,
  registry `/` loaded=1 (CDT 0x46100), and sensors: `accel (handle 35),
  light (handle 47), proximity (handle 49), compass (handle 46), gyro
  (handle 36, 15-480 Hz)`.
- D-Bus claims with a persistent client verified:
  - `LightLevel` = `4.04 lux` (room ambient; TMD3719 raw ALS)
  - `AccelerometerTilt` = `tilted-up`
  - `ProximityNear` = `false` (nothing covering the sensor)
  - `CompassHeading` = `341.8°`
  - Gyroscope stream: requested 200 → 240 Hz, 441 records in 1.92 s
    (228.6 Hz by timestamps), latency median 1.55 ms, 0 dropped records
- `akita-usf --list --wait 5` shows 40 sensors including all physical parts.
- **Cold-boot autostart verified** (boot 2026-12-24 16:26 UTC): systemd
  started `akita-sensor-proxy.service` at 16:31 after the AoC settle wait;
  it loaded the 7 registry scripts + 5 f2fs `persist` calibration files by
  itself and exposed the sensors. `neard.service` and `akita-aoc.service`
  were also active on that boot.
- **Suspend/resume verified** (2026-12-27, s2idle on the NFS root with RTC
  wake): all services stayed active, internal AoC speaker/mic and PipeWire
  nodes came back, and an active gyroscope claim resumed automatically after
  the sleep (the sequence gap covers the suspended interval). Still
  unverified: proximity near with a hand, ambient-light response to strong
  light, and any desktop auto-rotate.

## Remaining work

1. Test physical changes across suspend/resume (tilt/rotate, cover proximity,
   light changes); verify suspend without a claim too.
2. When a desktop is installed (Hyprland/Plasma Mobile), use the standard
   `net.hadess.SensorProxy` API for auto-rotate/ambient brightness; no DE is
   currently installed on this root.
3. Keep registry/calibration private; `tools/provision-owner-data` (or
   `build-rootfs --owner-image` / `tools/install-sensor-registry`) is the
   owner run step; never copy vendor files into git.

## Owners' check commands

```sh
systemctl status akita-sensor-proxy.service
journalctl -u akita-sensor-proxy.service -n 30
akita-usf --list --wait 5
busctl --system tree net.hadess.SensorProxy
# A persistent client must hold the bus connection while a claim is active
# (busctl call exits and releases the claim immediately); use e.g. a short
# Python Gio client, or akita-gyro for the gyroscope:
akita-gyro --stats --duration 2
```
