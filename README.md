# Ejetar HD externo (PS5)

Payload para PS5 desbloqueado que tira o HD externo (USB) com um toque, sem computador. Ele desmonta o HD sem forçar e avisa na TV "Pode tirar o HD externo" ou qual jogo ainda está usando o disco.

> *English summary at the end.*

## O problema

Com um HD externo comum (exFAT), o PS5 não oferece "ejetar": no menu de armazenamento só aparece "formatar". Programas de PC que tentam desmontar recebem "ocupado" (erro 16), mesmo sem jogo aberto. Se você puxa o cabo assim, pode estragar um arquivo.

## Quem segura o HD externo

Testamos num PS5 com firmware 13.60 e achamos três coisas:

1. Um jogo aberto. O ShadowMount+ coloca o HD dentro da área do jogo (`/mnt/sandbox/<código>_000/mnt/usb1`), e o disco fica preso enquanto o jogo estiver aberto, mesmo em segundo plano.
2. O próprio PS5, que abre uma "janela" do HD para o programa que procura atualização em pendrive (`/mnt/sandbox/NPXS40091_000/usb1`).
3. O ShadowMount+ rodando, mesmo sem jogo aberto. Paramos um programa por vez: com Disk Space Analyzer, App Dumper, FTP, Web File Manager e ProsperoMgr parados, o HD continuou ocupado. Quando paramos o ShadowMount+, ele desmontou na hora.

A Sony bloqueia a pergunta "quem tem este arquivo aberto" (`kern.proc.filedesc is not approved`), por isso descobrimos por eliminação.

## O que o payload faz

1. Acha as partições do HD externo (`/mnt/usbN`).
2. Se um jogo estiver usando o HD, para sem mexer em nada e mostra o nome dele, por exemplo "HD externo em uso por eFootball PES 2021".
3. Fecha a janela do sistema no HD.
4. Pausa o ShadowMount+.
5. Grava o que estiver pendente (`sync`) e desmonta com `unmount(path, 0)`, sem `MNT_FORCE`. Se o sistema responder "ocupado", ele para e avisa.
6. Religa o ShadowMount+, tenha dado certo ou não. Quando você ligar o HD de novo, os jogos dele voltam para a tela inicial.
7. Mostra o resultado na TV e grava um registro em `/data/ejetar-hd-externo/ultimo.log`.

O `verificar-hd-externo.elf` faz só o passo 2. Ele não tem a função de desmontar; confira com `llvm-nm build/verificar-hd-externo.elf | grep unmount`.

## Instalar

Você precisa de um PS5 desbloqueado com elfldr (porta 9021) e kstuff. Testamos no firmware 13.60, com ShadowMount+ 1.7beta12 e Payload Manager 0.6.6.

1. Baixe o `ejetar-hd-externo.elf` em Releases.
2. Escolha um jeito:
   - No Payload Manager (recomendado): guarde o arquivo lá e deixe fora da lista de carregar ao ligar. Assim ele só roda quando você tocar, e ninguém da casa ejeta sem querer.
   - Pela rede: `nc -w 1 <ip-do-ps5> 9021 < ejetar-hd-externo.elf`, ou qualquer enviador de payload.
3. Para usar, feche o jogo (botão PS → Fechar), rode o `ejetar-hd-externo` e espere "Pode tirar o HD externo".

**Com qualquer outra mensagem, não tire o HD.**

### ShadowMount+ fora do Payload Manager

O payload religa o ShadowMount+ a partir de `/data/pldmgr/payloads/repo/shadowmountplus@<versão>/`. Se o seu ShadowMount+ estiver em outro lugar, o HD ejeta do mesmo jeito, e a notificação pede para você abrir o ShadowMount+ à mão. Se ele não estiver rodando, o payload pula essa etapa.

## Mensagens na TV

| Mensagem | O que fazer |
| --- | --- |
| Pode tirar o HD externo | Pode puxar o cabo. |
| HD externo em uso por <jogo> | Feche esse jogo e tente de novo. O HD continua montado. |
| HD externo em uso (/mnt/usb1) | Outro programa tem arquivo aberto, como uma cópia por FTP. O HD continua montado. |
| Nao achei o HD externo | Nenhuma partição USB montada. Não tire nada. |
| Nao consegui pausar o ShadowMount+ | O HD continua montado. |

As mensagens saem sem acento para não depender da fonte da notificação.

## Compilar

Com o [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) (testado com a v0.50) e um LLVM de 15 a 23:

```bash
export PS5_PAYLOAD_SDK=~/ps5-payload-sdk
export LLVM_CONFIG=/caminho/do/llvm/bin/llvm-config
make
```

O `make` gera `build/ejetar-hd-externo.elf` e `build/verificar-hd-externo.elf`.

Em Mac Intel, o Homebrew pode não ter LLVM pronto e começar a compilar do zero, o que leva horas. Use o pacote oficial `LLVM-19.1.7-macOS-X64.tar.xz` do [llvm-project](https://github.com/llvm/llvm-project/releases/tag/llvmorg-19.1.7) e aponte o `LLVM_CONFIG` para ele.

## English summary

Payload for a jailbroken PS5 that unmounts an exFAT USB drive with one tap. If a game is using the drive, it stops and names the game. Otherwise it closes the system's own nullfs view (`NPXS40091`), pauses ShadowMount+ (on FW 13.60 it keeps `/mnt/usb1` busy while running; we found this by stopping payloads one at a time), unmounts with `unmount(path, 0)` without `MNT_FORCE`, relaunches ShadowMount+ through elfldr (port 9021) and shows a toast. Keep it in Payload Manager, out of autoload.

## Licença

GPL-3.0. Usa o ps5-payload-sdk.
