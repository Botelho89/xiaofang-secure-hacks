# Xiaomi XiaoFang 1S - Regras e Contexto do Projeto

Consulte [.agents/rules/xiaofang_camera.md](.agents/rules/xiaofang_camera.md) para especificações completas de hardware, toolchain, áudio/vídeo e scripts.

* **IP da Câmera**: `192.168.0.201` (SSH: `root` / `ismart12`)
* **Streaming RTSP**: `rtsp://192.168.0.201/unicast` (Porta 554)
* **Painel Web**: `http://192.168.0.201` (Porta 80)
* **Toolchain de Compilação**: Buildroot ARMv5 uClibc (`armv5-eabi--uclibc--stable-2024.05-1`)
* **Captura de Áudio**: Microfone ALSA inicia mudo; é obrigatório chamar `snx_audio_mic_vol_set(0, 18)` e `snx_audio_mic_vol_set_mute(0, 0)`. O SDP exige `a=rtpmap:8 PCMA/8000/1`.
* **Isolamento de Compilação**: Sempre compilar na pasta `build/`. Nunca poluir diretórios de código-fonte.
* **Segurança do Dispositivo**: Nunca gravar diretamente na SPI NOR (`/dev/mtd*`) sem validação prévia. Todo teste roda no cartão MicroSD.
