# Xiaomi XiaoFang 1S - Project Context and Agent Rules

Consult [.agents/rules/xiaofang_camera.md](.agents/rules/xiaofang_camera.md) for detailed hardware specifications, cross-compilation toolchains, audio/video pipelines, and service scripts.

* **Camera IP**: `192.168.10.110` (SSH: `root` / `ismart12`)
* **RTSP Streaming**: `rtsp://192.168.10.110/unicast` (Port 554)
* **Web Management Console**: `http://192.168.10.110` (Port 80)
* **Cross-Compilation Toolchain**: Buildroot ARMv5 uClibc (`armv5-eabi--uclibc--stable-2024.05-1`)
* **Audio Capture Constraint**: ALSA microphone ADC boots muted; audio capture code must call `snx_audio_mic_vol_set(0, 18)` and `snx_audio_mic_vol_set_mute(0, 0)`. The RTSP SDP requires `a=rtpmap:8 PCMA/8000/1`.
* **Build Isolation**: Always compile into `build/` directories. Never pollute source directories with compilation artifacts.
* **Device Safety Constraint**: Never write directly to SPI NOR flash (`/dev/mtd*`) without explicit validation. All development and testing run strictly from the MicroSD card.
