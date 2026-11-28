# Xiaomi XiaoFang 1S - Project Context and Agent Rules

Consult [.agents/rules/xiaofang_camera.md](.agents/rules/xiaofang_camera.md) for detailed hardware specifications, cross-compilation toolchains, audio/video pipelines, and service scripts.

* **Camera IP**: `192.168.10.110` (SSH: `root` / `ismart12`)
* **RTSP Streaming**: `rtsp://192.168.10.110/unicast` (Port 554)
* **Web Management Console**: `http://192.168.10.110` (Port 80)
* **Cross-Compilation Toolchain**: Buildroot ARMv5 uClibc (`armv5-eabi--uclibc--stable-2024.05-1`)
* **Audio Capture Constraint**: ALSA microphone ADC boots muted; audio capture code must call `snx_audio_mic_vol_set(0, 18)` and `snx_audio_mic_vol_set_mute(0, 0)`. The RTSP SDP requires `a=rtpmap:8 PCMA/8000/1`.
* **Build Isolation**: Always compile into `build/` directories. Never pollute source directories with compilation artifacts.
* **Device Safety Constraint**: Never write directly to SPI NOR flash (`/dev/mtd*`) without explicit validation. All development and testing run strictly from the MicroSD card.
* **Dev unit caveat**: the dev camera's stock `/etc` (`mtd4`) still carries fang-hacks patches (`DISABLE_CLOUD=1`), so it does not behave like a factory-stock camera. See BUG-001 in the backlog.

## Documentation layout

* `README.md` and `docs/user/`: for end users. Plain language, no internals.
* `docs/technical/`: for contributors. How it works, studies, how to build and test.
* `docs/project/`: for resuming work. `STATUS.md` (where we stopped), `BACKLOG.md` (all open `BUG-`/`TASK-`/`ANL-` items), `JOURNAL.md` (append-only findings).

## Critical change protocol (mandatory)

A change is **critical** if it touches the boot chain (`custom_os/boot/*`, `etc/init.d/rcS`, `etc/scripts/*`), networking or Wi-Fi, kernel modules, `prepare_sdcard.sh`, persistent configuration on the camera, or if it reboots or power-cycles the camera. The camera's only remote access path is its own Wi-Fi: when that breaks, someone has to be physically at the camera (see the 2026-11-28 incident in `docs/project/JOURNAL.md`).

Before applying a critical change to the camera:

1. **Review:** run the `embedded-reviewer` subagent (`.claude/agents/embedded-reviewer.md`) on the diff **and** on the deployment plan. Do not apply on `NO-GO`. On `GO WITH CONDITIONS`, meet every condition first.
2. **Plan:** write down which files go where, how parity is checked (MD5), and how to roll back **without network access** (e.g. keep the previous file on the SD card; remove `ENABLE_CUSTOM_BOOT` from a PC).
3. **Test without rebooting first** whenever possible: `sh -n`, run the script by hand, or use a dry run.
4. **Ask before any reboot or power-affecting command.** Tell the user what can go wrong, and reboot only after they confirm they are next to the camera and can power-cycle it. Prefer a power cycle by the user over a remote `reboot -f` (a warm reboot has already left Wi-Fi missing).
5. **Verify** afterwards (`make hil_test` or the check named in the review), and record the result in `STATUS.md`. Record incidents in `JOURNAL.md`.

## Session protocol

1. **At the start:** read `docs/project/STATUS.md`, then the relevant items in `docs/project/BACKLOG.md`. Check `docs/project/JOURNAL.md` before re-investigating anything.
2. **While working:** every new bug, open question or postponed task goes into `BACKLOG.md` with the next free ID. Every non-obvious finding (hardware behavior, root cause, dead end) is appended to `JOURNAL.md` with Finding / Evidence / Consequence / Refs.
3. **When closing an item:** move it to the Closed table in `BACKLOG.md` with the date and commit.
4. **At the end:** rewrite the "Last session", "Next steps" and "Blockers" sections of `STATUS.md`. Include anything not yet committed or not yet deployed to the camera.
5. Commit the doc updates together with the code they describe.
