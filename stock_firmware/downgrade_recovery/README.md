# Procedimento de Downgrade para Firmware 3.0.3.56

Este diretório contém a imagem oficial de recuperação e downgrade de firmware: **`FIRMWARE_660R.bin`** (versão **3.0.3.56**).

---

## 1. Por que o Downgrade é Necessário?

O **único requisito** para que o **XiaoFang Secure OS** inicialize a partir do cartão MicroSD é que a câmera esteja executando um firmware de fábrica com versão **menor ou igual a 3.0.3.56**.

Nas versões posteriores distribuídas pela Xiaomi / iSmartAlarm (como 3.3.x ou superiores), o hook de inicialização automática via montagem de cartão (`snx_autorun.sh`) foi desativado no firmware stock.

Ao realizar o downgrade para a versão **3.0.3.56**, o suporte a `snx_autorun.sh` é restaurado com sucesso, permitindo o carregamento imediato do nosso sistema operacional autônomo sem necessidade de soldas, pinos UART ou modificações destrutivas na placa.

---

## 2. Agradecimentos e Créditos

Expressamos nossos sinceros agradecimentos a **Jan D. ([@jandhe](https://medium.com/@jandhe))** pelo artigo de referência e pelas instruções disponibilizadas à comunidade:

* **Artigo Original:** [How to re-purpose a useless iSmartAlarm SPOT (iSC5P) camera](https://medium.com/@jandhe/how-to-re-purpose-a-useless-ismartalarm-spot-isc5p-camera-dd68af31996c)

O artigo de Jan D. foi fundamental para consolidar o método de downgrade e preservar a integridade do arquivo `FIRMWARE_660R.bin`.

---

## 3. Passo a Passo do Procedimento de Downgrade

### Materiais Necessários:
* 1x Cartão MicroSD (formatado em **FAT32**).
* Arquivo [`FIRMWARE_660R.bin`](FIRMWARE_660R.bin) deste diretório.
* Um clipe de papel ou pino para pressionar o botão de Setup.

### Procedimento:

1. **Preparação do Cartão:**
   * Formate o cartão MicroSD em **FAT32**.
   * Copie o arquivo `FIRMWARE_660R.bin` diretamente para a **raiz do cartão** (não coloque dentro de pastas).
2. **Desenergizar a Câmera:**
   * Desconecte o cabo Micro-USB de alimentação da câmera.
3. **Inserir o Cartão:**
   * Insira o cartão MicroSD com o `FIRMWARE_660R.bin` no slot da câmera.
4. **Acionar o Bootloader de Downgrade:**
   * Com o clipe de papel, **mantenha pressionado o botão Setup/Reset** localizado na base da câmera.
   * Enquanto mantém o botão pressionado, **conecte o cabo USB de alimentação**.
   * **Continue segurando o botão Setup por 15 segundos**.
   * O LED traseiro mudará para **amarelo constante (laranja fixo)**.
5. **Gravação Automática:**
   * Assim que o LED estiver amarelo constante, solte o botão Setup.
   * Aguarde cerca de **2 a 3 minutos** sem interromper a energia. O bootloader interno da câmera lerá o arquivo `.bin` e regravará o firmware stock na versão 3.0.3.56.
6. **Conclusão:**
   * A câmera emitirá um bipe ou comando de voz e reiniciará automaticamente.
   * O firmware agora estará fixado na versão compatível **3.0.3.56**.
   * Desligue a câmera, retire o cartão de downgrade e insira o seu cartão preparado com o **XiaoFang Secure OS**.

