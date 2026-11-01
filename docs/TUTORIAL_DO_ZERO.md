# Tutorial: Como Instalar e Recuperar o Hack na Xiaomi XiaoFang

Este tutorial documenta o passo a passo completo para:
1. **Recuperar ou trocar o cartão microSD** caso o atual queime ou corrompa.
2. **Aplicar o hack do zero** em uma nova câmera Xiaomi XiaoFang (Sonix SN98600).

> [!IMPORTANT]
> **Único Requisito de Compatibilidade:** O firmware de fábrica instalado na memória interna da câmera deve ser **igual ou inferior à versão 3.0.3.56**. Versões superiores bloqueiam o gatilho `snx_autorun.sh`. Se a câmera estiver em versão mais recente, execute o downgrade para a 3.0.3.56 com o arquivo [`FIRMWARE_660R.bin`](../stock_firmware/downgrade_recovery/FIRMWARE_660R.bin) conforme detalhado na Seção 3.

---

## 1. Como Criar um Novo Cartão MicroSD (Método Rápido)

Se o cartão atual queimar, você não precisa baixar nada da internet novamente. Tudo já está salvo e pronto nesta pasta.

### Requisitos:
- Qualquer cartão microSD (recomendado: 8 GB ou maior, Classe 10 de boa qualidade, ex: SanDisk Ultra / Kingston Canvas).
- Um leitor de cartão USB no seu computador com Linux.

### Passo a Passo no Linux (Automático):
1. Insira o novo cartão microSD no leitor do computador.
2. Abra o terminal e navegue até a pasta do projeto:
   ```bash
   cd xiaofang-secure-hacks
   ```
3. Identifique a letra da unidade do cartão (ex: `/dev/sdb`, `/dev/sdc` ou `/dev/mmcblk0`):
   ```bash
   lsblk
   ```
4. Execute o script de preparação automática:
   ```bash
   sudo ./prepare_sdcard.sh /dev/sdX
   ```
   *(Substitua `/dev/sdX` pelo dispositivo real do cartão. O script fará a partição, formatação FAT32 + ext2 e cópia de todos os arquivos).*
5. Pronto! O cartão estará 100% pronto para uso.

---

## 2. Como Configurar o Wi-Fi no Cartão (3 Formas Flexíveis)

O sistema possui uma arquitetura de resiliência em 3 camadas para que a câmera nunca fique inacessível na rede:

### Método A: Pré-configuração no script (Recomendado no Linux)
Ao executar o `./prepare_sdcard.sh /dev/sdX`, o assistente perguntará interativamente se você deseja configurar o Wi-Fi. Basta digitar o nome da rede (SSID) e a senha; o script já grava tudo pronto nas partições.

### Método B: Configuração Offline no Windows, Mac ou Linux (via FAT32)
Usuários de Windows e macOS não conseguem abrir partições Linux (`ext2`), mas a **Partição 1 (`FANG_BOOT`) é FAT32** e abre nativamente:
1. Abra a Partição 1 do cartão em qualquer computador.
2. Crie ou renomeie o arquivo `wifi.txt.example` para **`wifi.txt`** na raiz do cartão.
3. Preencha seus dados de forma simples:
   ```ini
   ssid=Nome_Da_Sua_Rede
   password=Sua_Senha_WiFi
   ```
4. No boot, o sistema lerá o `wifi.txt` e configurará a conexão automaticamente.

### Método C: Herança Automática do Firmware de Fábrica
Se a câmera já tiver sido pareada no aplicativo Mi Home em algum momento, ela já possui a rede Wi-Fi gravada na memória interna. O sistema operacional detecta essa configuração e **herda o Wi-Fi automaticamente**, sem necessidade de digitar senha.

---

### Plano de Contingência: Modo Ponto de Acesso Automático (Auto-AP)
Se o roteador estiver desligado, a senha for digitada errada ou a câmera nunca tiver sido pareada:
1. Após 25 segundos tentando conectar sem sucesso, a câmera ativa o **Modo Ponto de Acesso (Hotspot)**:
   * **Nome da Rede (SSID):** `XiaoFang-XXXX` (onde `XXXX` são os últimos dígitos do MAC)
   * **IP da Câmera:** `192.168.4.1`
2. Conecte seu celular ou notebook na rede Wi-Fi `XiaoFang-XXXX`.
3. Abra o navegador e acesse: `http://192.168.4.1/`.
4. Vá na aba **Rede Wi-Fi**, clique em **Escanear Redes**, selecione sua rede doméstica, digite a senha e clique em salvar. A câmera reconectará à sua rede de casa automaticamente.

---

## 3. Aplicando o Hack em uma Câmera Virgem (Do Zero)

Caso você adquira outra câmera Xiaomi XiaoFang 1080p virgem de fábrica (firmware stock da Xiaomi):

### Passo A: Conectar à rede Wi-Fi inicialmente
1. Ligue a câmera na tomada.
2. Baixe o app **Mi Home** (Xiaomi Home) no celular.
3. Se a câmera falar chinês solicitando leitura do QR Code, faça o pareamento normal pelo aplicativo Mi Home para que ela receba as credenciais do seu Wi-Fi.
4. Anote o endereço IP que a câmera recebeu no seu roteador (ex: `192.168.1.100` ou `<IP_DA_CAMERA>`).

### Passo B: Downgrade de Firmware (Se necessário)
*Câmeras com firmware oficial superior a 3.0.3.56 bloqueiam a execução de scripts do cartão SD (`snx_autorun.sh`).*
1. Na primeira partição (FAT32) do cartão preparado, copie o arquivo de downgrade oficial [`stock_firmware/downgrade_recovery/FIRMWARE_660R.bin`](../stock_firmware/downgrade_recovery/FIRMWARE_660R.bin) diretamente na raiz da partição FAT32.
2. Desligue a câmera da tomada.
3. Insira o microSD.
4. Pressione e mantenha pressionado o botão de **Setup/Reset** embaixo da câmera com um clipe.
5. Conecte o cabo de alimentação mantendo o botão pressionado por **15 segundos** até o LED ficar amarelo constante.
6. Solte o botão e aguarde 2 minutos. A câmera piscará e reiniciará no firmware 3.0.3.56 compatível.
*(Procedimento e binário preservados graças ao guia técnico de Jan D. [@jandhe](https://medium.com/@jandhe/how-to-re-purpose-a-useless-ismartalarm-spot-isc5p-camera-dd68af31996c)).*

### Passo C: Inicialização do Hack
1. Com a câmera ligada e conectada ao Wi-Fi, insira o cartão microSD preparado.
2. Em menos de 10 segundos, o script `snx_autorun.sh` executará automaticamente via montagem hotplug.
3. Abra o navegador no computador ou celular:
   ```text
   http://<IP_DA_CAMERA>/
   ```
4. O painel solicitará autenticação:
   - **Usuário:** `admin` (ou `root`)
   - **Senha:** `ismart12`
5. Vá na aba **Segurança** e clique em **Reforçar Blindagem** para encerrar FTP/Telnet e troque a senha padrão para uma senha forte.
6. Na aba **Câmera & RTSP**, defina as opções de vídeo desejadas e ative a senha do stream RTSP se desejar.

---

## 4. O que Fazer se a Câmera Travar

1. **Nunca use apenas `reboot`:** Nessa arquitetura, o comando `reboot` normal trava esperando o desligamento dos módulos.
2. **Reinicialização correta via SSH:**
   ```bash
   ssh root@<IP_DA_CAMERA>
   # Digite a senha
   sync && reboot -f
   ```
3. **Reinicialização via Painel Web:** Vá na aba **Segurança** e clique no botão vermelho **Reiniciar Câmera Agora** (ele executa `sync && reboot -f` automaticamente).

---

## 5. Referências e Créditos

- **Jan D. ([@jandhe](https://medium.com/@jandhe)):** Artigo [*How to re-purpose a useless iSmartAlarm SPOT (iSC5P) camera*](https://medium.com/@jandhe/how-to-re-purpose-a-useless-ismartalarm-spot-isc5p-camera-dd68af31996c), pelo método de recuperação de firmware stock e fornecimento do binário `FIRMWARE_660R.bin`.
- **Sam Taplin ([@samtap](https://github.com/samtap)):** Projeto [fang-hacks](https://github.com/samtap/fang-hacks), pela descoberta original da execução em 3.0.3.56.
- **David Beitey ([@davidjb](https://github.com/davidjb)):** Pela adaptação inicial do Live555 com o driver V4L2 da Sonix.

