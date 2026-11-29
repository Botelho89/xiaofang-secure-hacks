# Backlog: Bugs, Pending Work and Open Analyses

The single list of everything that is known to be broken, unfinished or not yet understood.

**How to use this file**

* Every item has a permanent ID: `BUG-` (something wrong), `TASK-` (work to do), `ANL-` (a question we must investigate before we can act). IDs are never reused.
* Priorities: **P0** blocks other users from installing; **P1** next up; **P2** should do; **P3** nice to have / idea.
* When an item is closed, move it to [Closed](#closed) with the date and the commit, and write what we learned in [JOURNAL.md](JOURNAL.md).
* Findings go to the journal, the current focus to [STATUS.md](STATUS.md), and every open item here.

---

## Summary

| ID | P | Title | State |
| :--- | :-: | :--- | :--- |
| [BUG-001](#bug-001) | P0 | Vendor cloud app and watchdog are not neutralized on factory-stock firmware | Open: fix designed, needs a factory-stock unit |
| [ANL-001](#anl-001) | P0 | Factory-stock boot order and watchdog behavior | Open |
| [BUG-011](#bug-011) | P1 | After a warm `reboot -f`, Wi-Fi may be missing and the camera never recovers | Open: found in the 2026-11-28 incident |
| [ANL-006](#anl-006) | P1 | Why does the RTL8188EUS disappear after a warm reboot? | Open |
| [TASK-013](#task-013) | P3 | Move hardware snapshots out of the H.264 read thread | Open: deferred on purpose |
| [TASK-014](#task-014) | P2 | Check in-session RTSP auth with VLC, go2rtc and a real NVR | Open |
| [BUG-014](#bug-014) | P3 | Unauthenticated SETUP still creates a session that lives 65 s (SETUP flood can exhaust memory) | Open (stock LIVE555 behavior) |
| [TASK-012](#task-012) | P1 | Persist boot diagnostics (USB/Wi-Fi kernel messages) to the FAT32 partition | Open |
| [TASK-001](#task-001) | P0 | Validate `prepare_sdcard.sh` on a real card (install and `--recovery`) | Open |
| [ANL-002](#anl-002) | P1 | Which stock services listen on a factory-stock unit (Telnet, boa, FTP)? | Open |
| [TASK-004](#task-004) | P1 | Rotate default passwords on the dev unit | Open |
| [ANL-003](#anl-003) | P2 | Which partitions does the `FIRMWARE_660R.bin` downgrade rewrite? | Open |
| [ANL-004](#anl-004) | P2 | Can the Mi Home app still pair a XiaoFang today? | Open |
| [ANL-005](#anl-005) | P2 | Which sensor variants exist in the field? | Open |
| [BUG-006](#bug-006) | P2 | `rcS` and the ISP tuning assume an SC2135 sensor | Open: probably harmless, see notes |
| [BUG-002](#bug-002) | P2 | Per-second statistics flood `/tmp/rtsp.log` | Open |
| [BUG-004](#bug-004) | P2 | `build.sh` edits the shared toolchain in place and keeps a legacy rpath | Open |
| [TASK-005](#task-005) | P2 | Multi-day soak test | Open |
| [TASK-006](#task-006) | P2 | Send hostname in DHCP requests | Open |
| [TASK-007](#task-007) | P2 | Prebuilt card image for Windows/macOS users | Open |
| [BUG-003](#bug-003) | P3 | `libsnx_rc` "Can find folder rc->rc_folder" message on FPS change | Open |
| [BUG-005](#bug-005) | P2 | Plain `reboot` hangs; `reboot -f` is unreliable too (see BUG-011) | Open (workaround in place) |
| [TASK-008](#task-008) | P3 | Token or HTTP Basic auth option for `snapshot.cgi` | Open |
| [TASK-009](#task-009) | P3 | Single C supervisor daemon instead of shell polling loops | Open |
| [TASK-010](#task-010) | P3 | Monitor `snx_vb2` DMA fragmentation on long uptimes | Open |
| [TASK-011](#task-011) | P3 | Idea: optional permanent install of the rootfs in `mtd2` | Idea: needs explicit approval |

---

## P0: Blocks other users

<a id="bug-001"></a>
### BUG-001: Vendor cloud app and watchdog are not neutralized on factory-stock firmware

* **Found:** 2026-11-28 (see [journal](JOURNAL.md#2026-11-28-the-dev-unit-is-not-a-factory-stock-camera)).
* **Problem:** The dev unit only works because an earlier fang-hacks install patched its stock `/etc/init.d/rcS` in `mtd4` (`DISABLE_CLOUD=1`). With that patch, the stock boot skips `modprobe snx_wdt` and `/usr/bin/iSC3S/iSC3S &`. On a factory-stock 3.0.3.56 unit both still run. `iSC3S` then competes with our chroot for `/dev/video*`, ALSA and `wlan0`, and the hardware watchdog is armed. Our `rcS` never calls `/etc/scripts/00-stop-cloud`.
* **Evidence:** `diff /proc/1/root/etc/init.d/rcS~ /proc/1/root/etc/init.d/rcS` on the dev unit (the `rcS~` is the pre-patch original kept by `patch`).
* **Proposed fix:** a boot guard in our `rcS`, active only when `/proc/1/root/etc/fang_hacks.cfg` does not set `DISABLE_CLOUD=1`:
  1. unload `snx_wdt` if nothing holds it;
  2. wait (bounded, about 120 s) for `iSC3S`, `iCamera`, `miio_client` or `test_UP`, kill them, and unload `snx_wdt` again;
  3. only then start network, web and RTSP services.

  On the dev unit the guard must be a no-op, with no boot delay.
* **Done when:** a factory-stock unit boots the card and passes `make hil_test`, and the dev unit still passes with an unchanged boot time.
* **Depends on:** [ANL-001](#anl-001), and access to a factory-stock camera.

<a id="anl-001"></a>
### ANL-001: Factory-stock boot order and watchdog behavior

Questions to answer on a factory-stock unit, with a serial console or `custom_boot.log` timestamps:

* When does `/etc/hotplug/sdcard` run `snx_autorun.sh`, relative to `singleBoadTest` and the `iSC3S` start at the end of the stock `rcS`?
* Does `snx_wdt` start counting on `modprobe`, or only when `/dev/watchdog` is opened? What is its timeout, and does killing `iSC3S` without unloading it reboot the camera?
* Does `iSC3S` respawn, or reconfigure `wlan0` or play voice prompts before it can be killed?

<a id="bug-011"></a>
### BUG-011: After a warm `reboot -f`, Wi-Fi may be missing and the camera never recovers

* **Found:** 2026-11-28, [incident](JOURNAL.md#2026-11-28-incident-remote-reboot-left-the-camera-offline-until-a-power-cycle).
* **Problem:** After `sync && reboot -f`, `01-network` found no `wlan0` (`No such device`). It started `udhcpc` in the background anyway and never retried the interface, so the camera stayed offline until someone power-cycled it. The web console's **Reboot Camera** button uses the same `reboot -f`, so users can hit this too.
* **Proposed fix (needs embedded-reviewer GO):** in `01-network`, wait for `wlan0` to appear (bounded). If it is missing, unload and reload `8188eu.ko` once and wait again. If it is still missing, log it clearly to `custom_boot.log` and turn on a distinct LED pattern so the user knows to power-cycle. Whether a hardware reset through `snx_wdt` could replace the power cycle depends on ANL-006.
* **Done when:** 10 consecutive remote reboots each come back on the network with no power cycle, or come back with a clear LED signal when they can't.
* **Until then:** don't reboot the camera remotely unless someone is next to it.

<a id="anl-006"></a>
### ANL-006: Why does the RTL8188EUS disappear after a warm reboot?

Questions:

* Does `reboot -f` leave the USB Wi-Fi chip powered and in a state that fails enumeration?
* Does the stock firmware toggle a GPIO that powers or resets the Wi-Fi module?
* Does a watchdog reset (`snx_wdt`) behave like a cold boot?

Collect `dmesg` from a failed boot, which TASK-012 makes possible. On a good cold boot (2026-11-28), `8188eu` loads from the stock `rcS` (`modprobe 8188eu`) before our chroot starts.

<a id="task-013"></a>
### TASK-013: Move hardware snapshots out of the H.264 read thread

Each capture (`snx_process_snapshot_request()`) opens, starts, reads, stops and closes the JPEG codec inside `snx98600_video_read`, freezing every stream twice for about 0.17 s. With the 5 s capture limit (BUG-012) this costs at most about 0.35 s per 5 s, so it was deferred. Moving the capture to its own thread needs evidence that the vendor `snx_codec_*` calls are safe to run concurrently with the H.264 `m2m` path. The stall may also come from the ISP reconfiguring, in which case a thread won't help. Measure first: video gaps with ffprobe while forcing captures.

<a id="task-014"></a>
### TASK-014: Check in-session RTSP auth with real clients

Since BUG-013, every RTSP command needs Digest auth. ffmpeg (HIL) and `rtsp_probe` are verified. The reviewer checked VLC's LIVE555 client, go2rtc and NVRs in code only. Play the stream with each of them, plus Home Assistant and Frigate, and confirm that GET_PARAMETER keep-alives and TEARDOWN get 200.

<a id="bug-014"></a>
### BUG-014: Unauthenticated SETUP creates a 65 s session

In stock LIVE555, `handleRequestBytes` creates the `RTSPClientSession` before `handleCmd_SETUP` runs, so a rejected (401) SETUP still leaves a session alive until the 65 s liveness timeout. A flood of SETUPs could exhaust the camera's ~12 MB of free RAM. Also, the 453 "full" answer is sent before authentication (it only reveals that the camera is busy). A fix would delete the session right after a failed auth, or authenticate before the session is created. Found by embedded-reviewer, 2026-11-28.

<a id="task-012"></a>
### TASK-012: Persist boot diagnostics to the FAT32 partition

Logs live in RAM, so the failed boot's `dmesg` was lost. At the end of `rcS`, and again about 60 s later, append to a small file on `p1` (`boot_diag.log`, capped at a few KB): the USB and Wi-Fi lines from `dmesg`, `ifconfig -a`, `lsmod`, and the uptime. This is a boot-chain change, so it needs a reviewer pass.

<a id="task-001"></a>
### TASK-001: Validate `prepare_sdcard.sh` on a real card

The 2026-11-28 rewrite (dependency check, whole-disk check, host-disk guard that also works through LVM, `--recovery` mode, no plaintext `wifi.txt` on FAT32) passed `bash -n` and a dry run of the guard, but it has not been run against a card yet. Test both modes with a USB reader (`/dev/sdX`) and, if possible, a built-in reader (`/dev/mmcblk0`, which uses the `p1` partition naming).

---

## P1: Next up

<a id="anl-002"></a>
### ANL-002: Stock services on a factory-stock unit

On the dev unit, ports 21, 23 and 2323 are closed. On a factory unit, the stock firmware may run Telnet (root / `ismart12`), FTP and the `boa` web server. Find out what listens, and whether a stock `boa` started by `iSC3S` can win port 80 before our `httpd` does. Feeds into BUG-001.

<a id="task-004"></a>
### TASK-004: Rotate default passwords on the dev unit

Change `ismart12` for Web/SSH (Security page) and RTSP (Camera & RTSP page) when field testing is over. Run `make hil_test` with `CAM_PASS=` and `RTSP_PASS=` afterwards.

---

## P2: Should do

<a id="anl-003"></a>
### ANL-003: Which partitions does the downgrade rewrite?

[EMBEDDED_LINUX_FIRMWARE_STUDY.md §4](../technical/EMBEDDED_LINUX_FIRMWARE_STUDY.md) says the rescue updater rewrites `mtd1` and `mtd2`. If `mtd4` (`/etc`) is kept, a downgrade preserves old Wi-Fi settings and earlier fang-hacks patches. Compare `backup_flash.sh` dumps taken before and after a downgrade.

<a id="anl-004"></a>
### ANL-004: Can Mi Home still pair a XiaoFang?

The install guide mentions inheriting Wi-Fi from a Mi Home pairing. If the cloud no longer accepts these units, drop that path from the user docs and rely on the `prepare_sdcard.sh` prompt, `wifi.txt` and the setup hotspot.

<a id="anl-005"></a>
### ANL-005: Sensor variants in the field

Collect the `dmesg` and `/proc/isp` output from other users' units (XiaoFang 1S, iSmartAlarm Spot, different production batches) to learn which sensors actually occur. Decides whether BUG-006 matters.

<a id="bug-006"></a>
### BUG-006: `rcS` and the ISP tuning assume an SC2135 sensor

`rcS` runs `insmod snx_isp.ko sensor=sc2135`, and the overlay also ships `sc2035.ko` and `imx322.ko`. In practice this is probably a no-op. Before our chroot starts, the stock `/etc/init.d/videomdprob.sh` already loads `snx_isp` with auto-detection from `/etc/firmware/sensor.list` (on the dev unit, `/proc/isp/sensor/name` reports `sc2135`). The remaining SC2135 assumptions are the 25 fps cap, the day/night ISP profiles and `gpio_ms1 -n 6` sensor power. Make the `insmod` fall back to the detected name, and revisit the rest once [ANL-005](#anl-005) shows another sensor exists.

<a id="bug-002"></a>
### BUG-002: Per-second statistics flood `/tmp/rtsp.log`

`Stats::notify` in [`V4l2DeviceSource.cpp`](../../src/snx_rtsp_server/V4l2DeviceSource.cpp) and [`AlsaDeviceSource.cpp`](../../src/snx_rtsp_server/AlsaDeviceSource.cpp) writes one line per second, so `04-logrotate` rotates the log about every 25 minutes during 24/7 streaming. Rate-limit or drop these lines on the next C++ rebuild.

<a id="bug-004"></a>
### BUG-004: `build.sh` edits the shared toolchain in place

[`build.sh`](../../src/snx_rtsp_server/build.sh) runs `sed -i` on the toolchain's `bits/typesizes.h` (32-bit `time_t` ABI), which changes the toolchain for every other project. It also still passes `-Wl,-rpath,/media/mmcblk0p2/data/usr/lib/rtsp_lib` from the fang-hacks layout. Use a private include override inside `build/`, and drop the rpath.

<a id="task-005"></a>
### TASK-005: Multi-day soak test

Uptime on 2026-11-28 was about 22.5 h, which fits an overnight power cut rather than a crash (`snx_wdt` is unloaded and the logs are clean). After several days on stable power, check `uptime`, `free` and `logread`.

<a id="task-006"></a>
### TASK-006: Send hostname in DHCP requests

Add `-x hostname:$(hostname)` to the `udhcpc` call in [`01-network`](../../custom_os/rootfs_overlay/etc/scripts/01-network), so the camera shows up by name in router client lists. Check that the camera's BusyBox `udhcpc` supports `-x`.

<a id="task-007"></a>
### TASK-007: Prebuilt card image for Windows/macOS users

`prepare_sdcard.sh` requires Linux. Publish a `.img` per release (built on a loop device) that users can flash with balenaEtcher or Raspberry Pi Imager. Wi-Fi is then set with `wifi.txt` or the setup hotspot.

---

## P3: Nice to have / ideas

<a id="bug-003"></a>
### BUG-003: `libsnx_rc` "Can find folder rc->rc_folder" message

The vendor rate-control library prints `Can find folder rc->rc_folder, default folder is /etc/rc` when the FPS changes. Find out whether it expects an `/etc/rc` folder with tuning files, and whether providing one improves rate control.

<a id="bug-005"></a>
### BUG-005: Plain `reboot` hangs

`reboot` waits on kernel modules inside the chroot and never completes. The web console and the docs use `sync && reboot -f`, but that has left Wi-Fi missing at least once ([BUG-011](#bug-011)). The root cause of both has not been analyzed.

<a id="task-008"></a>
### TASK-008: Token or HTTP Basic auth for `snapshot.cgi`

`snapshot.cgi` requires the `fang_sid` session cookie. Home Assistant `still_image_url` polling needs a cookie-less option, such as HTTP Basic auth or a pre-shared token.

<a id="task-009"></a>
### TASK-009: Single C supervisor daemon

`03-button-daemon` (500 ms) and `fang-ir-control` (2 s) poll from shell, costing about 2.5 `fork/exec` per second (about 216k PIDs a day). Replace both with one small C daemon.

<a id="task-010"></a>
### TASK-010: Monitor `snx_vb2` DMA fragmentation

Each hardware snapshot allocates about 3.1 MB of contiguous DMA memory. Watch for allocation failures over multi-week uptimes with frequent `snapshot.cgi` polling.

<a id="task-011"></a>
### TASK-011: Idea: permanent install in `mtd2`

[EMBEDDED_LINUX_FIRMWARE_STUDY.md §8](../technical/EMBEDDED_LINUX_FIRMWARE_STUDY.md) sketches packing the rootfs into ≤ 7 MB CramFS/SquashFS for `mtd2`. **This writes SPI NOR flash, which the project rules forbid without explicit review.** Keep it as a documented idea only.

---

## Closed

| ID | Closed | Title | Commit / notes |
| :--- | :--- | :--- | :--- |
| TASK-015 | 2026-11-29 | MicroSD firmware update system with rollback (`build_release.sh`, `fang-update`, `/cgi-bin/update`, System UI, `deploy_update.sh`) | Reviewed by `embedded-reviewer` (NO-GO → 7 security/BusyBox fixes → GO WITH CONDITIONS), deployed with MD5 parity and zero reboot, live HTTP `verify` passed (`556,662` bytes), `make test` + `test_update.sh` (11 checks) passed, HIL **51/51** |
| TASK-003 | 2026-11-28 | Push local commits to `origin/master` | Pushed by the maintainer up to `388b7a2` |
| BUG-013 | 2026-11-28 | **Security:** the RTSP stream could be played without a password. LIVE555 2014 authenticated only DESCRIBE, so a raw SETUP + PLAY streamed with no credentials | `XIAOFANG PATCH` in `RTSPServer.cpp` authenticates SETUP and all in-session commands. Verified on the dev unit: unauthenticated SETUP, PLAY, GET_PARAMETER and TEARDOWN all get 401; new HIL Tier 4 test. See the [journal](JOURNAL.md#2026-11-28-bug-012-and-bug-013-fixed-deployed-with-a-reviewer-gate) |
| BUG-012 | 2026-11-28 | 3 clients + a snapshot burst exceeded the camera's ~7.5 Mbit/s uplink and CPU; slow clients hung forever | Max 2 streaming clients (`-C`, extra ones get 453, slot freed when the connection closes). Slow clients are disconnected instead of abandoned, with a 128 KB TCP send buffer. At most one hardware snapshot every 5 s (server + `snapshot.cgi`, whose window never worked because BusyBox has no `stat`). Tier 7 redefined. HIL 48/48. Snapshot thread split deferred as TASK-013 |
| TASK-002 | 2026-11-28 | Deploy the one-shot `wifi.txt` `pivot_boot.sh` to the dev unit | MD5 parity restored (`1e56dd1b…`). On hardware, `wifi.txt` was applied once and deleted, and the next boot kept the config. HIL 44/46: both failures are BUG-012, unrelated. The deploy reboot caused the [incident](JOURNAL.md#2026-11-28-incident-remote-reboot-left-the-camera-offline-until-a-power-cycle) |
| BUG-007 | 2026-11-28 | `wifi.txt` was re-applied on every boot, overwriting Wi-Fi changes made in the web console and leaving the password on FAT32 | Fixed in `pivot_boot.sh` (one-shot), deployed and verified on the dev unit (TASK-002) |
| BUG-008 | 2026-11-28 | `prepare_sdcard.sh` host-disk guard missed LVM/NVMe roots (`sed` stripping, `lsblk -s` tree glyphs) | Rewritten with `lsblk -nrso` |
| BUG-009 | 2026-11-28 | Home Assistant / go2rtc examples used an unauthenticated URL although RTSP auth is on by default | Examples fixed |
| BUG-010 | 2026-11-28 | Docs placed "Reboot" on the Security page, claimed the hotspot opens when association fails, and said `00-stop-cloud` runs at boot | Docs fixed |
| — | 2026-11-28 | Snapshot endpoint reachable without a session | `d29a28c` |
| — | 2026-11-20 | Stored XSS through Wi-Fi scan SSIDs and RTSP password in inline JS | `c95a6de` |
| — | 2026-11-20 | RTSP sessions of clients that vanished without TEARDOWN leaked encoders forever | `12f03a4` |
| — | 2026-11-20 | Stock `syslogd` stole `/dev/log` from the ring-buffer logger | `462ef4c` |
| — | 2026-11-20 | Build reported success with a binary still needing `ld-uClibc.so.1` | `97f6445` |
