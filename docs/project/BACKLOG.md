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
| [BUG-011](#bug-011) | P1 | After a warm `reboot -f`, Wi-Fi may be missing and the camera never recovers | Fix deployed (`01-network` `ensure_wlan0`), pending attended reboot test |
| [BUG-015](#bug-015) | P1 | `snx_rtsp_server_auth` crashed with SIGSEGV in `StreamReplicator::deactivateStreamReplica` after 7 days (no auto-restart) | Open: stack trace symbolized (2026-12-12) |
| [ANL-006](#anl-006) | P1 | Why does the RTL8188EUS disappear after a warm reboot? | Open |
| [TASK-013](#task-013) | P3 | Move hardware snapshots out of the H.264 read thread | Open: deferred on purpose |
| [TASK-014](#task-014) | P2 | Check in-session RTSP auth with VLC, go2rtc and a real NVR | Open |
| [TASK-001](#task-001) | P0 | Validate `prepare_sdcard.sh` on a real card (install and `--recovery`) | Open |
| [ANL-002](#anl-002) | P1 | Which stock services listen on a factory-stock unit (Telnet, boa, FTP)? | Open |
| [TASK-004](#task-004) | P1 | Rotate default passwords on the dev unit | Open |
| [ANL-003](#anl-003) | P2 | Which partitions does the `FIRMWARE_660R.bin` downgrade rewrite? | Open |
| [ANL-004](#anl-004) | P2 | Can the Mi Home app still pair a XiaoFang today? | Open |
| [ANL-005](#anl-005) | P2 | Which sensor variants exist in the field? | Open |
| [TASK-007](#task-007) | P2 | Prebuilt card image for Windows/macOS users | Open |
| [BUG-003](#bug-003) | P3 | `libsnx_rc` "Can find folder rc->rc_folder" message on FPS change | Open (cosmetic; stock firmware ships no `/etc/rc/rc.ini`) |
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
* **Status (2026-12-12):** `ensure_wlan0()` implemented in [`01-network`](../../custom_os/rootfs_overlay/etc/scripts/01-network) (waits up to 10 s for `/sys/class/net/wlan0`, reloads `8188eu.ko` once and waits 10 s, otherwise writes `boot_diag.log` via `fang-boot-diag wlan0-missing` and blinks blue LED fast at 100 ms), reviewed by `embedded-reviewer` (`GO WITH CONDITIONS`), and deployed to `192.168.10.110` without reboot (rollback backups kept in `/var/updates/bak/`).
* **Done when:** attended reboot tests next to the camera confirm recovery or clear LED + `boot_diag.log` diagnostics.
* **Until then:** don't reboot the camera remotely unless someone is next to it.

<a id="bug-015"></a>
### BUG-015: `snx_rtsp_server_auth` crashed with SIGSEGV in `StreamReplicator::deactivateStreamReplica` after 7 days

* **Found:** 2026-12-12 during the 13-day soak inspection (see [journal](JOURNAL.md#2026-12-12-13-day-soak-test-and-rtsp-sigsegv-in-streamreplicator)).
* **Problem:** On 2026-12-06 at 14:48 (after ~7 days continuous uptime), `snx_rtsp_server_auth` died with `SIGSEGV` at `0x41236014` inside `StreamReplicator::deactivateStreamReplica(StreamReplica*)` while tearing down `SimpleRTPSink` (audio) during rapid reconnects from `192.168.10.100`. Because nothing supervises `snx_rtsp_server_auth`, the stream stayed down until manually restarted (SSH, HTTP, and Wi-Fi stayed up for the full 13 days).
* **Proposed fix:**
  1. Investigate the lifetime/use-after-free in LIVE555 `StreamReplicator::deactivateStreamReplica()` / `AlsaDeviceSource` / `ServerMediaSubsession` when a client reconnects rapidly.
  2. Add lightweight process supervision (auto-restart with backoff) for `snx_rtsp_server_auth` so a future crash self-heals within seconds.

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

<a id="task-007"></a>
### TASK-007: Prebuilt card image for Windows/macOS users

`prepare_sdcard.sh` requires Linux. Publish a `.img` per release (built on a loop device) that users can flash with balenaEtcher or Raspberry Pi Imager. Wi-Fi is then set with `wifi.txt` or the setup hotspot.

---

## P3: Nice to have / ideas

<a id="bug-003"></a>
### BUG-003: `libsnx_rc` "Can find folder rc->rc_folder" message

The vendor rate-control library prints `Can find folder rc->rc_folder, default folder is /etc/rc` when the FPS changes. `strings libsnx_rc.so` (2026-11-29) confirmed the library checks for `/etc/rc/rc.ini`, which stock firmware 3.0.3.56 does not ship either; the message is cosmetic.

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
| TASK-012 | 2026-12-12 | Persist bounded boot diagnostics to FAT32 (`fang-boot-diag`, `rcS` `boot` + `post60`, `build_release.sh`) | Writes capped 16 KB `boot_diag.log` to `/proc/1/root/media/mmcblk0p1` with RTSP `-A` credentials masked (`******`). Reviewed by `embedded-reviewer` (NO-GO → 4 fixes → GO WITH CONDITIONS), verified live on `192.168.10.110` |
| BUG-006 | 2026-12-12 | `rcS` unconditionally ran `insmod snx_isp.ko sensor=sc2135` | Guarded with `if [ ! -f /proc/isp/sensor/name ]` so stock `videomdprob.sh` sensor auto-detection is preserved while keeping `sc2135` fallback |
| TASK-006 | 2026-12-12 | Send system hostname in DHCP requests (`udhcpc -x hostname:...`) | Verified BusyBox `udhcpc` supports `-x OPT:VAL`; added sanitized `-x "hostname:$dhcp_host"` in `01-network` and `rcS` fallback |
| TASK-005 | 2026-12-12 | Multi-day soak test | Confirmed `13 days, 9:54` continuous uptime on `192.168.10.110` (`16,360 KB` free, load `0.00`, clean `logread`, Wi-Fi/SSH/HTTP healthy); uncovered 7-day RTSP crash filed as `BUG-015` |
| BUG-004 | 2026-11-29 | `build.sh` edited shared toolchain `bits/typesizes.h` in place and linked a legacy `-Wl,-rpath` | `3e4f054` — Private `build/compat_inc/bits/typesizes.h` override passed via `-I` to LIVE555 and `snx_rtsp_server`; legacy rpath removed (`readelf -d` verified clean) |
| BUG-014 | 2026-11-29 | Unauthenticated `SETUP` leaked a 65 s `RTSPClientSession` and returned `453` before `401` | `3e4f054` — `handleRequestBytes()` now authenticates `SETUP` before `createNewClientSession()` and deletes newly-created sessions that fail without binding `fOurServerMediaSession`. Verified in HIL Tier 4 (`12/12` 401, `fds 7 -> 7`) and Tier 7 (`401` before `453` when full) |
| BUG-002 | 2026-11-29 | Per-second `Stats::notify` flooded `/tmp/rtsp.log` (~25 min rotation) | `3e4f054` — Rate-limited `V4L2DeviceSource::Stats` and `AlsaDeviceSource::Stats` to 60 s averages (64-bit accumulator); updated HIL `_rtsp_server_state()` to inspect `/proc/$P/fd` socket count. Full 3-min HIL run logged only 35 lines; HIL **52/52** |
| TASK-015 | 2026-11-29 | MicroSD firmware update system with rollback (`build_release.sh`, `fang-update`, `/cgi-bin/update`, System UI, `deploy_update.sh`) | `5fafaf9`, `ea06fe5`, `26096ed` — Reviewed by `embedded-reviewer` (NO-GO → 7 security/BusyBox fixes → GO WITH CONDITIONS), deployed with MD5 parity and zero reboot, live HTTP `verify` passed (`556,662` bytes), `make test` + `test_update.sh` (11 checks) passed, HIL **51/51** |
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
