# Contributing

Thanks for helping. This page explains how the repository is organized, how to build and test, and how we keep track of the work.

## Before you start

1. Read [STATUS.md](../project/STATUS.md) (current focus) and [BACKLOG.md](../project/BACKLOG.md) (open bugs, tasks and analyses). Pick an item or open a new one.
2. Skim [ARCHITECTURE.md](ARCHITECTURE.md) and [BOOT_AND_MICROSD.md](BOOT_AND_MICROSD.md) to see how the card boot works.
3. Check [JOURNAL.md](../project/JOURNAL.md) before trying an idea: it may already have been explored.

## Repository map

| Path | What lives there |
| :--- | :--- |
| `prepare_sdcard.sh`, `backup_flash.sh` | User-facing host tools |
| `custom_os/boot/` | Stage 1 (`snx_autorun.sh`, on FAT32) and stage 2 (`pivot_boot.sh`, on ext2) of the card boot |
| `custom_os/rootfs_overlay/` | The complete root filesystem copied to the card, **including prebuilt binaries** |
| `custom_os/rootfs_overlay/etc/scripts/` | Services started by `rcS` (network, button, logs, NTP, SSH, RTSP, IR) |
| `custom_os/rootfs_overlay/www/cgi-bin/` | Web console (shell CGI) |
| `src/` | C/C++ sources: `snx_rtsp_server`, `snx_snapshot`, `audio_diag` |
| `tests/` | Host unit tests (`make test`) and the hardware-in-the-loop suite (`make hil_test`) |
| `stock_firmware/` | Vendor artifacts: downgrade image, stock `/etc` extract, vendor tools and kernel modules |
| `docs/` | `user/` for end users, `technical/` for contributors, `project/` for status, backlog and journal |

## Building

Only needed when you change code in `src/`. Shell scripts and web pages in the overlay are used as they are.

```bash
# Bootlin toolchain armv5-eabi--uclibc--stable-2024.05-1 under ~/.toolchains (or set TOOLCHAIN_PATH)
make            # builds into build/ directories
make install_overlay   # copies the binaries into custom_os/rootfs_overlay/
```

Details and pitfalls (32-bit `time_t`, uClibc shims, `ld-uClibc.so.1`): [src/snx_rtsp_server/BUILD_INSTRUCTIONS.md](../../src/snx_rtsp_server/BUILD_INSTRUCTIONS.md).

## Testing

```bash
make test                                  # host unit tests: G.711, DSP filter, H.264 SPS
CAM_IP=<ip> make hil_test                  # 7-tier suite against a real camera
CAM_IP=<ip> CAM_PASS=... RTSP_PASS=... make hil_test   # with non-default passwords
```

A change that affects the camera is "done" when it has been deployed to a unit and `make hil_test` passes. Record the result in STATUS.md.

To try changes on a running camera without re-provisioning the card, copy the files over SSH (for example `scp file root@<ip>:/etc/scripts/`) and reboot with `sync && reboot -f`.

## Hard rules

* **Never write SPI NOR flash** (`/dev/mtd*`, `/dev/mtdblock*`) without an explicit, reviewed decision. Everything runs from the MicroSD card. Reading flash is fine (`backup_flash.sh`).
* Build artifacts stay in `build/` directories, never in `src/`.
* Audio capture must unmute and set the microphone gain (`snx_audio_mic_vol_set(0, 18)`, `snx_audio_mic_vol_set_mute(0, 0)`), and the SDP must declare `a=rtpmap:8 PCMA/8000/1`.
* Never commit flash dumps (`*.bin` in `backup_flash_mtd/`), Wi-Fi credentials or personal network details.
* Code, comments and documentation are written in English.

## Applying critical changes to a camera

Changes to the boot chain, networking, kernel modules, the provisioner or persistent configuration, and any reboot, can make a camera unreachable. Its only remote access path is its own Wi-Fi. Follow the **critical change protocol** in [`AGENTS.md`](../../AGENTS.md):

1. Get a review from the `embedded-reviewer` agent ([`.claude/agents/embedded-reviewer.md`](../../.claude/agents/embedded-reviewer.md)), or from a human with the same checklist.
2. Have a rollback plan that does not need the network.
3. Test without rebooting first.
4. Reboot only with someone next to the camera.
5. Verify with `make hil_test`.

## Keeping the project log up to date

Every change that fixes, discovers or postpones something updates the project docs **in the same commit**:

| Situation | Update |
| :--- | :--- |
| You found a bug or an open question | Add a `BUG-`/`ANL-` item to BACKLOG.md (next free ID) |
| You learned something non-obvious about the hardware or firmware | Append an entry to JOURNAL.md (Finding / Evidence / Consequence / Refs) |
| You closed an item | Move it to BACKLOG.md → Closed with the date and commit, and add a journal entry if there is a lesson |
| You end a work session | Rewrite STATUS.md: last session, next steps, blockers |

Commit messages follow `type(scope): summary` (`fix(rtsp): …`, `feat(web): …`, `docs: …`), and the body explains *why*.
