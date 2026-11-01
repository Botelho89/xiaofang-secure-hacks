# Manual do Boot de Teste Seguro (Test Boot via MicroSD)

Este documento orienta o procedimento de **boot de teste** do novo sistema operacional da Xiaomi XiaoFang (Sonix SN98600) executado **100% a partir de um cartão MicroSD novo**.

---

## 1. Por que este método é 100% à Prova de Brick?

* **Gravação na Flash NOR Desativada:** Nenhuma partição da memória interna (`mtd0` a `mtd5`) é gravada ou alterada.
* **Isolamento de Falhas:** O sistema operacional customizado (Buildroot, bibliotecas, Busybox, SSH, RTSP) é executado inteiramente a partir da Partição 2 (`ext2`) do cartão MicroSD.
* **Rollback Instantâneo:** Se houver qualquer travamento, basta retirar a câmera da tomada e **remover o cartão MicroSD**. Ao ligar novamente, a câmera inicia normalmente pelo firmware anterior da memória Flash.

---

## 2. Estrutura das Partições no Cartão Novo

| Partição | Formato | Rótulo | Tamanho | Função |
| :--- | :--- | :--- | :--- | :--- |
| **Partição 1 (`p1`)** | FAT32 | `FANG_BOOT` | 256 MB | Ponto de entrada hotplug (`snx_autorun.sh`) e chave mestre de ativação (`ENABLE_CUSTOM_BOOT`). |
| **Partição 2 (`p2`)** | Linux ext2 | `FANG_ROOTFS` | Restante | Raiz completa (`/`) do novo sistema operacional (XiaoFang Secure OS). |

---

## 3. Passo a Passo para Quando Você Inserir o Cartão Novo no PC

Quando você estiver com o cartão MicroSD novo conectado no leitor do seu computador:

### Passo 1: Identificar o dispositivo de bloco do cartão
Execute no terminal:
```bash
lsblk -d -o NAME,SIZE,MODEL,TRAN,TYPE
```
*(Identifique o nome do dispositivo, por exemplo `/dev/sdb` ou `/dev/sdc` — NUNCA selecione `/dev/nvme0n1` ou `/dev/sda` do seu sistema operacional).*

### Passo 2: Executar o provisionador automatizado
```bash
cd xiaofang-secure-hacks
sudo ./prepare_sdcard.sh /dev/sdX
```
*(Substitua `/dev/sdX` pelo dispositivo real do seu cartão).*

O script solicitará confirmação digitando `sim`, criará a tabela de partições MBR, formatará em FAT32 e ext2, e instalará a base do novo sistema operacional.

### Passo 3: Configurar o seu Wi-Fi (Interativo, FAT32 ou Auto-AP)
* **Durante o script:** O próprio `prepare_sdcard.sh` pergunta seu SSID e senha do Wi-Fi.
* **Via Windows/Mac:** Caso prefira, crie um arquivo simples `wifi.txt` na partição FAT32 com `ssid=...` e `password=...`.
* **Herança da Câmera:** Se a câmera já foi pareada no app Mi Home anteriormente, ela herdará as credenciais automaticamente.
* **Failover Auto-AP:** Caso não haja Wi-Fi configurado ou o roteador esteja offline, a câmera subirá como Ponto de Acesso `XiaoFang-XXXX` no IP `192.168.4.1`.

### Passo 4: Testar na Câmera
1. Ejete o cartão com segurança do computador:
   ```bash
   sync
   ```
2. Insira o MicroSD na Xiaomi XiaoFang.
3. Ligue a câmera na tomada.
4. Em cerca de 10 a 15 segundos:
   * O kernel da câmera sobe pela Flash;
   * O script detecta o cartão e transfere o controle (`chroot`) para o novo sistema operacional no SD;
   * O novo Busybox, o novo Dropbear SSH e o servidor RTSP com autenticação sobem a partir do SD.
5. Verifique o IP atribuído à câmera no seu roteador e conecte via SSH:
   ```bash
   ssh root@<IP_DA_CAMERA>
   ```
   *(Senha padrão: `ismart12`)*

---

## 4. O que Fazer se Quiser Desativar o Teste

Para voltar imediatamente ao sistema anterior:
* **Opção A:** Desligue a câmera da tomada e remova o cartão MicroSD.
* **Opção B:** No computador, abra a partição FAT32 do cartão e apague o arquivo `ENABLE_TEST_BOOT`. Ao ligar a câmera, o autorun ignorará o boot de teste e continuará no sistema stock.

