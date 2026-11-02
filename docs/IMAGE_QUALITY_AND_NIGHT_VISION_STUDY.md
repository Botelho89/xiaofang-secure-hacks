# Technical Study: Optical Pipeline Optimization & Night Vision Calibration (Xiaomi XiaoFang 1S)

This document details the optical diagnostics, reverse engineering of the Sonix SN98600/SN98660 ISP pipeline, and register-level solutions implemented for dual day/night calibration on the Xiaomi XiaoFang 1S IP security camera.

---

## 1. Hardware Context & Optical Pipeline Architecture

* **SoC:** Sonix SN98660 / SN98600 (ARM926EJ-S @ 402 MHz)
* **Image Sensor:** SmartSens SC2135 (CMOS 1/2.7", 1080p, 2.8 µm pixel pitch, max 25 fps, linear dynamic range ~65 dB)
* **Mechanical IR-Cut Filter:** Bi-stable solenoid actuator driven via `gpio_ms1 -n 2`
* **Infrared Emitters:** Dual 850 nm IR LEDs driven via `gpio_aud write 1 0 [0|1]`
* **Ambient Light Sensor (LDR):** Digitized photodiode read via `gpio_aud read 2` (1 = Day, 0 = Night)
* **Hardware ISP Engine:** Kernel registers exposed via `/proc/isp/` (`ae`, `drc`, `filter`, `iq`, `nr3d`, `sensor`)

---

## 2. Root Cause Analysis of Factory Image Deficiencies

### Deficiency 1: Foreground IR Bounce-Back & AEC Starvation
When operating horizontally flat on a table, the bottom third of the video frame exhibited severe white blowout (850 nm specular glare).

![01 - Initial Reflection and Sensor Noise](images/qualidade_noturna/01_inicial_reflexo_ruido.jpg)

* **Root Cause:** Integrated IR LEDs struck the tabletop surface less than 10 cm ahead of the lens assembly.
* **Sensor Impact:** The Auto-Exposure Control (**AEC**) metering algorithm sampled foreground saturation, dramatically shortening integration time and digital gain, which cast the rest of the room into pitch black.
* **Remediation:** Camera elevation/tilt adjustment or tabletop edge placement.

### Deficiency 2: 3D Temporal Noise Reduction (NR3D) Disabled in Kernel
Auditing `/proc/isp/nr3d/` revealed:
* `/proc/isp/nr3d/enable` was set to `0x1`, but `/proc/isp/nr3d/intensity` was defaulting to `0x0`.
* With zero hardware temporal filtering, high analog gain in low light produced excessive thermal noise and speckle artifacts.

---

## 3. Reverse-Engineered Sonix ISP Register Map

Through static disassembly of the proprietary vendor kernel module `snx_isp.ko`:

| Register Parameter | Path in `/proc/isp/` | Valid Domain | Function & Calibrated Targets |
| :--- | :--- | :--- | :--- |
| **NR3D Enable** | `/proc/isp/nr3d/enable` | `0x0` / `0x1` | Toggles hardware 3D temporal noise reduction |
| **NR3D Intensity** | `/proc/isp/nr3d/intensity` | `0x0` to `0xff` (0 to 255) | Temporal filter weight (Optimal: `0x60` night, `0x20` day) |
| **DRC Enable** | `/proc/isp/drc/enable` | `0x0` / `0x1` | Dynamic Range Compression (Digital WDR) |
| **DRC Intensity** | `/proc/isp/drc/intensity` | `0x0` to `0x10` (0 to 16) | Tone mapping curve compression strength |
| **AE Offset** | `/proc/isp/ae/offset` | `-74` to `+75` | Target luminance bias (EV compensation) |
| **Gamma** | `/proc/isp/filter/gamma` | `0` to `500` (`0x64` = 100 = 1.0) | Tone reproduction curve exponent |
| **Brightness** | `/proc/isp/filter/brightness` | `0x0` to `0xff` (`0x40` = 64) | Baseline black level pedestal |
| **Contrast** | `/proc/isp/filter/contrast` | `0x0` to `0xff` (`0x20` = 32) | Sigmoid curve slope across midtones |
| **Sharpness** | `/proc/isp/filter/sharpness` | `0` to `4` (`2` night, `3` day) | Edge kernel scaling (lowered at night to avoid noise amplification) |

---

## 4. Optical Calibration Progression

### Visual Iteration Walkthrough

1. **Uncalibrated Baseline:** Heavy noise, severe foreground hotspot, room underexposed.
2. **ISP Kernel Tuning:** Hardware NR3D activated at `0x60`, eliminating thermal grain.

![02 - ISP Filter Tuned](images/qualidade_noturna/02_isp_otimizado.jpg)

3. **Elevation & Bounce Removal:** Table surface removed from optical cone, revealing floor and hallway geometry.

![03 - Elevated Camera](images/qualidade_noturna/03_camera_levantada.jpg)

4. **Daytime Calibration (Illuminated Scene):** Accurate color reproduction, balanced exposure, and crisp sharpness under natural light.

![04 - Illuminated Room Daylight](images/qualidade_noturna/04_ambiente_luz_acesa.jpg)

5. **Extended Night Vision Calibration:** Applying `NIGHT_OFFSET=25`, `GAMMA=128`, `BRIGHTNESS=80`, and `DRC=0x10` lifted deep shadows across lateral zones without blowing out central IR illumination:

![05 - Extended Night Profile](images/qualidade_noturna/05_noturno_estendido_tv_visivel.jpg)

---

## 5. Architectural Implementation: Dual Dynamic ISP Profiles

To ensure fully autonomous transitions without user interaction, `/usr/bin/fang-ir-control` was redesigned with temporal hysteresis and atomic register reconfiguration:

```mermaid
stateDiagram-v2
    [*] --> LDR_Monitoring
    LDR_Monitoring --> Day_Transition: LDR = 1 (Light sustained for 4s)
    LDR_Monitoring --> Night_Transition: LDR = 0 (Darkness sustained for 4s)
    
    state Day_Transition {
        IRCut_Engage: Engage IR-Cut Solenoid (gpio_ms1 pin 2 = 1)
        IR_LEDs_Off: De-energize IR LEDs (gpio_aud pin 0 = 0)
        Apply_Day_Profile: Load Color Matrix (Sat=0x40, Off=0, Gam=1.0, NR3D=0x20, DRC=0x8)
    }
    
    state Night_Transition {
        IRCut_Retract: Retract IR-Cut Solenoid (gpio_ms1 pin 2 = 0)
        IR_LEDs_On: Energize IR LEDs (gpio_aud pin 0 = 1)
        Apply_Night_Profile: Load Monochrome (Sat=0x0, Off=+25, Gam=1.28, NR3D=0x60, DRC=0x10)
    }
```

---

## 6. Embedded Industry Comparative Analysis

| Optical Challenge | Root Cause on XiaoFang Hardware | Professional Embedded Standard (Hikvision / Dahua / Axis) |
| :--- | :--- | :--- |
| **Hotspot Central Glare vs Dark Periphery** | 110° wide-angle lens paired with narrow (~45°) circular IR LED cones. | **EXIR Rectangular Diffusers (16:9 Beam Shaping)**; **Smart IR PWM**: Dynamic dimming of LEDs based on foreground distance. |
| **High Dynamic Scenes (> 100 dB)** | Cost-optimized SC2135 sensor with single-exposure linear ADC (~65 dB). | **True Multi-Exposure WDR (120-140 dB)**: Multi-shutter line interleaving merged by ISP hardware. |
| **Long-Range Low-Light Sensitivity** | $f/2.8$ aperture and 2.8 µm front-illuminated pixels. | **Back-Illuminated (BSI) Sensors (Sony STARVIS)**: 3 µm–4 µm pixels and fast $f/1.4$–$f/1.6$ optics capturing $4\times$ ambient photons. |
| **Hysteresis & Day/Night Switching** | Photodiode toggles solenoid and profiles. | 3 to 5-second software debouncing loop preventing state chatter from vehicle headlamps or transient shadows. |
