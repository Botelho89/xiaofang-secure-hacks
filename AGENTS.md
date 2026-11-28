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

## Session protocol

1. **At the start:** read `docs/project/STATUS.md`, then the relevant items in `docs/project/BACKLOG.md`. Check `docs/project/JOURNAL.md` before re-investigating anything.
2. **While working:** every new bug, open question or postponed task goes into `BACKLOG.md` with the next free ID. Every non-obvious finding (hardware behavior, root cause, dead end) is appended to `JOURNAL.md` with Finding / Evidence / Consequence / Refs.
3. **When closing an item:** move it to the Closed table in `BACKLOG.md` with the date and commit.
4. **At the end:** rewrite the "Last session", "Next steps" and "Blockers" sections of `STATUS.md`. Include anything not yet committed or not yet deployed to the camera.
5. Commit the doc updates together with the code they describe.
