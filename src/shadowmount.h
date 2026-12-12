/* Pausar e religar o ShadowMount+ em volta da ejeção.
 *
 * Motivo (testado em 12/12/2026): com o ShadowMount+ rodando, o PS5 recusa desmontar o
 * /mnt/usb1 (errno 16) mesmo sem jogo aberto; parando só ele, o HD desmonta na hora. */
#pragma once

#include <stdbool.h>

/* Registro em /data/ejetar-hd-externo/ultimo.log (definido em main.c). */
void registrar(const char *fmt, ...);

/* -1 = estava rodando e não parou; 0 = não estava rodando; 1 = parado. */
int parar_shadowmount(void);

/* Envia o .elf do ShadowMount+ guardado no Payload Manager para o elfldr (127.0.0.1:9021). */
bool ligar_shadowmount(void);
