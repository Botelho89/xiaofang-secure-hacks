# Estudo Técnico: Otimização de Imagem e Visão Noturna (Xiaomi XiaoFang 1S)

Este documento registra a análise técnica, diagnósticos ópticos, engenharia reversa do pipeline de ISP do SoC Sonix SN98600 / SN98660 e as soluções implementadas para calibração diurna/noturna na câmera de segurança Xiaomi XiaoFang 1S.

---

## 1. Contexto do Hardware e Pipeline Óptico

* **SoC**: Sonix SN98660 / SN98600 (ARM926EJ-S @ 402 MHz)
* **Sensor de Imagem**: SmartSens SC2135 (CMOS 1/2.7", 1080p, pixel size 2.8µm, taxa máxima 25 fps, faixa dinâmica linear ~65 dB)
* **Filtro Mecânico IR-Cut**: Solenoide bi-estável acionado via `gpio_ms1 -n 2`
* **Emissores Infravermelho**: 2 LEDs IR de 850nm acionados via `gpio_aud write 1 0 [0|1]`
* **Sensor de Luminosidade (LDR)**: Leitura analógica/digital via `gpio_aud read 2` (1 = Claro, 0 = Escuro)
* **Controlador ISP de Hardware**: Registradores do kernel expostos em `/proc/isp/` (`ae`, `drc`, `filter`, `iq`, `nr3d`, `sensor`)

---

## 2. Diagnóstico dos Problemas Iniciais

### Problema 1: Reflexão Imediata de IR na Superfície de Apoio ("IR Bounce-Back")
Ao iniciar a análise com a câmera repousando plana sobre uma mesa, o terço inferior do enquadramento apresentava saturação branca absoluta (flare de infravermelho).

![01 - Inicial com Reflexo e Ruído](images/qualidade_noturna/01_inicial_reflexo_ruido.jpg)

* **Causa**: Os LEDs infravermelhos incidiam na mesa a menos de 10 cm da lente.
* **Impacto no Sensor**: O algoritmo de Auto Exposure (**AEC**) detectou o excesso de luz na mesa e reduziu o ganho e o tempo de integração, jogando todo o restante do cômodo no preto absoluto.
* **Solução**: Ajuste físico da articulação da base da câmera ou posicionamento na borda da mesa.

### Problema 2: Redutor de Ruído 3D (NR3D) com Intensidade Zerada no Kernel
Ao auditar `/proc/isp/nr3d/`:
* `/proc/isp/nr3d/enable` estava em `0x1`, mas `/proc/isp/nr3d/intensity` estava em `0x0`.
* Sem filtragem temporal em hardware, o ganho analógico elevado gerava chuvisco estático intenso (ruído térmico/speckle).

---

## 3. Descoberta e Mapeamento dos Registradores do ISP Sonix

Através da desmontagem e análise do módulo `snx_isp.ko`:

| Registrador | Caminho em `/proc/isp/` | Faixa de Valores | Função |
| :--- | :--- | :--- | :--- |
| **NR3D Enable** | `/proc/isp/nr3d/enable` | `0x0` / `0x1` | Ativa a filtragem temporal de ruído 3D |
| **NR3D Intensity** | `/proc/isp/nr3d/intensity` | `0x0` a `0xff` (0 a 255) | Força da filtragem de ruído (ideal: `0x60` à noite, `0x20` de dia) |
| **DRC Enable** | `/proc/isp/drc/enable` | `0x0` / `0x1` | Dynamic Range Compression (WDR Digital) |
| **DRC Intensity** | `/proc/isp/drc/intensity` | `0x0` a `0x10` (0 a 16) | Intensidade da compressão de alcance dinâmico |
| **AE Offset** | `/proc/isp/ae/offset` | `-74` a `+75` | Compensação de exposição (EV bias) |
| **Gamma** | `/proc/isp/filter/gamma` | `0` a `500` (`0x64` = 100 = 1.0) | Curva de transferência tonal |
| **Brightness** | `/proc/isp/filter/brightness` | `0x0` a `0xff` (`0x40` = 64) | Nível de preto/brilho geral |
| **Contrast** | `/proc/isp/filter/contrast` | `0x0` a `0xff` (`0x20` = 32) | Inclinação da curva de contraste |
| **Sharpness** | `/proc/isp/filter/sharpness` | `0` a `4` (`2` noturno, `3` diurno) | Realce de bordas (evita realçar ruído térmico à noite) |

---

## 4. Evolução dos Ajustes e Resultados Visuais

### Comparativo Visual Passo a Passo

1. **Imagem Inicial**: Ruído severo, mesa com clarão estourado e sala escura.
2. **Otimização do ISP**: Redução de ruído NR3D ativada (`0x60`), eliminando o chuvisco.

![02 - ISP Otimizado](images/qualidade_noturna/02_isp_otimizado.jpg)

3. **Câmera Levantada (Eliminação do Reflexo)**: A mesa sumiu do campo de visão, revelando o piso e o corredor. Porém, a sala à direita ainda permanecia escura devido ao cone do IR.

![03 - Câmera Levantada](images/qualidade_noturna/03_camera_levantada.jpg)

4. **Ambiente com Luz Acesa (Calibração Diurna)**: Revelou toda a geometria da sala (mesa de jantar à esquerda, corredor no centro e sala de TV à direita). Imagem extremamente nítida com cores fiéis ao aplicar o Perfil Diurno.

![04 - Ambiente com Luz Acesa](images/qualidade_noturna/04_ambiente_luz_acesa.jpg)

5. **Calibração Noturna Estendida (Perfil Noturno Atualizado)**: Com `NIGHT_OFFSET=25`, `GAMMA=128`, `BRIGHTNESS=80` e `DRC=0x10`, a sala à direita (televisão, gavetas do rack e móveis) emergiu com nitidez mesmo no escuro total:

![05 - Noturno Estendido com Sala Visível](images/qualidade_noturna/05_noturno_estendido_tv_visivel.jpg)

---

## 5. Arquitetura da Solução: Perfis Dinâmicos de ISP

Para garantir que a câmera funcione de forma autônoma sem intervenção manual, o daemon `/usr/bin/fang-ir-control` foi reprojetado com controle de histerese e dois perfis de calibração completos:

```mermaid
stateDiagram-v2
    [*] --> Monitoramento_LDR
    Monitoramento_LDR --> Transicao_Para_Dia: LDR = 1 (Luz detectada por 4s)
    Monitoramento_LDR --> Transicao_Para_Noite: LDR = 0 (Escuro detectado por 4s)
    
    state Transicao_Para_Dia {
        Filtro_IRCut_ON: Inserir Filtro IR-Cut (gpio_ms1 pin 2 = 1)
        LEDs_IR_OFF: Desligar LEDs IR (gpio_aud pin 0 = 0)
        Perfil_Diurno: Aplicar Cores (Sat=0x40, Off=0, Gam=1.0, NR3D=0x20, DRC=0x8)
    }
    
    state Transicao_Para_Noite {
        Filtro_IRCut_OFF: Retrair Filtro IR-Cut (gpio_ms1 pin 2 = 0)
        LEDs_IR_ON: Ligar LEDs IR (gpio_aud pin 0 = 1)
        Perfil_Noturno: Aplicar P&B (Sat=0x0, Off=+25, Gam=1.28, NR3D=0x60, DRC=0x10)
    }
```

---

## 6. O Padrão da Indústria para Desafios de Monitoramento Noturno

| Desafio | Por que acontece na XiaoFang | Padrão da Indústria Profissional (Hikvision / Dahua / Axis) |
| :--- | :--- | :--- |
| **Centro claro vs Bordas escuras ("Efeito Lanterna")** | Lente ultra-aberta de 110° com LEDs IR de feixe cônico estreito (~45°). | **Tecnologia EXIR (Lentes Difusoras Retangulares 16:9)**: feixe moldado no formato exato do sensor; **Smart IR com PWM**: dimerização automática dos LEDs para objetos próximos. |
| **Porta com luz acesa ao lado de cômodo escuro (> 100 dB)** | Sensor econômico SC2135 com faixa dinâmica linear única (~65 dB). | **True WDR Multi-Exposição (120-140 dB)**: O sensor dispara múltiplas exposições (curta e longa) no mesmo quadro e o ISP funde as duas. |
| **Baixa sensibilidade em cômodos amplos (> 4 metros)** | Abertura f/2.8 e pixels de 2.8µm. | **Sensores BSI de Alta Sensibilidade (Sony STARVIS / Starlight)**: pixels maiores (3µm-4µm) e lentes f/1.4 a f/1.6 captam 4x mais luz residual. |
| **Transição suave Dia / Noite** | Fotossensor LDR aciona filtro e perfis. | Histerese temporizada (3 a 5 segundos) para evitar "flicker" de relé por faróis de carros ou sombras passageiras. |

