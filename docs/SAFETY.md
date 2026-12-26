<!-- SPDX-License-Identifier: MIT -->

# Safety

The Pixel 8a has per-phone calibration data that cannot be regenerated.
Everything below exists to keep it out of reach of a mistake.

## What the kit writes

Only the target slot's five boot partitions and, only with a userdata install,
`userdata` — through `tools/flash-slot-b`:

- the selected slot's `boot_*`, `init_boot_*`, `vendor_boot_*`,
  `vendor_kernel_boot_*`, `dtbo_*` (`*` is the chosen slot, `a` or `b`)
- `userdata` (only with `--rootfs`; this erases it)

The default NFS target writes slot B only and leaves `userdata` and stock
Android on slot A intact. A userdata install writes to **slot A by default**
(replacing stock Android's boot images); `--slot b` installs on slot B
instead, still erasing `userdata`.

It never writes an unsuffixed partition, the other slot, the bootloader,
`radio`, `devinfo`, `persist`, `efs*`, `modem*`, `vbmeta`, Trusty or any other
calibration partition. There is no code path for them.

## The storage guard

The initramfs runs before anything else. It marks every UFS partition
read-only except the running slot's boot images and `userdata` (the
descriptor's `UFS_RW` may name both slots, but the init keeps only the
running slot's entries plus `userdata`), and removes the whole-disk
`/dev/sda` node so nothing can write across partitions. It fails closed: a
missing or malformed allowlist leaves everything read-only and the initramfs
shell stays up over USB instead of handing over.

Do not weaken it. Do not `blockdev --setrw` a partition, recreate `/dev/sda`
or mount an Android partition read-write.

## Before the first write

1. Unlock the bootloader if it is not already. Unlocking erases `userdata`
   and is your decision, not the kit's.
2. Install to userdata only when you mean to erase `userdata` (this also
   loses stock Android's data). The NFS target leaves both untouched.
3. Boot stock once, if you have not, and take a read-only backup of the
   radio and calibration partitions. `tools/flash-slot-b` does not do this
   for you and does not need them, but you will want them if anything later
   goes wrong. At minimum: `efs`, `efs_backup`, `modem_userdata`, `persist`,
   `modem_a`, `modem_b`, `devinfo`, `trusty_persist`, `trusty_userdata`.
4. Keep that backup off the phone and out of any repository. It holds the
   IMEI and other identifiers.
5. Read the dry run. It prints every command before it runs one.

## The way back

With the NFS target, stock Android on slot A is the recovery path and its
data stays intact. With a userdata install, `userdata` is erased and Android's
data is gone; by default slot A's boot images are replaced too, so recovering
Android requires restoring the factory image (Android will then create fresh
encrypted data). With `--slot b`, stock Android's boot images remain on slot
A as a fallback after a reset.

If the active slot does not boot, the bootloader tries the other slot after
its retries. On the stock recovery screen do not choose "Factory data reset"
if your Linux root is on `userdata` — it would erase it. Volume Down + Power
reaches fastboot.

If a stock boot ever happens, its modem stack writes `efs`, `persist` and
`modem_userdata`; take a fresh backup before comparing or restoring the old
one.

## Risky hardware work

This kit configures the MAX77759 charger and USB-C PD sink (5 V / 3 A and
9 V / 2.2 A fixed PDOs): 500 mA default input on a plain USB port, DTB
battery limits 4.48 V / 2 A, battery temperature guard and CPU/GPU thermal
charging limits; termination is 300 mA with a 30 s top-off timer. The gauge
model is extracted privately from the owner's factory image into the boot
DTB. Wireless charging and higher-current/PPS fast-charging paths are not
enabled. If you change charging limits or add bring-up for modem, cameras,
fingerprint or AoC:

- ask a human before every reboot, flash or irreversible write;
- arm a dead-man switch for anything that can cut USB (USB is the only link);
- change one thing per boot, read-only steps first;
- never read/write PMU registers from userspace;
- never write the modem's NV partitions.

## Identifiers

Never commit or paste a MAC address, Bluetooth address, serial number,
IMEI, SSID, account name, `getprop` dump, `persist`/`efs` contents, partition
image or vendor blob. A backup is for you, not for a repository.
