# Documentation Index

## For users: installing and using the camera

| Document | Contents |
| :--- | :--- |
| [user/INSTALL.md](user/INSTALL.md) | Step-by-step installation from a stock camera: card, first boot, downgrade, login, stream, backup, troubleshooting |
| [user/HOME_ASSISTANT.md](user/HOME_ASSISTANT.md) | Home Assistant Generic Camera, instant motion push notifications with photo (HTTP webhook), on-demand MP4 clips, and Auto-Presence |
| [../homeassistant/](../homeassistant/) | Ready-made Home Assistant, go2rtc and Frigate snippets |

## For contributors: how it works

| Document | Contents |
| :--- | :--- |
| [technical/CONTRIBUTING.md](technical/CONTRIBUTING.md) | Repository map, build, tests, rules, how to keep the project log |
| [technical/ARCHITECTURE.md](technical/ARCHITECTURE.md) | Motivation, hardware, flash map, video/audio/IR subsystems, security model |
| [technical/BOOT_AND_MICROSD.md](technical/BOOT_AND_MICROSD.md) | Card layout, boot sequence, Wi-Fi configuration priority |
| [technical/EMBEDDED_LINUX_FIRMWARE_STUDY.md](technical/EMBEDDED_LINUX_FIRMWARE_STUDY.md) | Reverse engineering of the stock firmware, memory budget, toolchain choices |
| [technical/AUDIO_CALIBRATION_AND_QUALITY_STUDY.md](technical/AUDIO_CALIBRATION_AND_QUALITY_STUDY.md) | Microphone path, spectral analysis, DSP filter design |
| [technical/IMAGE_QUALITY_AND_NIGHT_VISION_STUDY.md](technical/IMAGE_QUALITY_AND_NIGHT_VISION_STUDY.md) | ISP registers, night-vision tuning, day/night profiles |
| [../src/snx_rtsp_server/BUILD_INSTRUCTIONS.md](../src/snx_rtsp_server/BUILD_INSTRUCTIONS.md) | Cross-compiling the RTSP server |

## For the project: where we are and what is left

| Document | Contents | Updated |
| :--- | :--- | :--- |
| [project/STATUS.md](project/STATUS.md) | Where we stopped, next steps, blockers, verification baseline | Rewritten every session |
| [project/BACKLOG.md](project/BACKLOG.md) | Every open bug (`BUG-`), task (`TASK-`) and analysis (`ANL-`) with priority | On every change |
| [project/JOURNAL.md](project/JOURNAL.md) | Chronological findings: what we learned, how, and what we decided | Append only |
