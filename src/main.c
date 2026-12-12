/* Ejetar HD externo — payload do PS5 para desmontar o HD externo USB sem forçar.
 *
 * O que faz:
 *  1. Lista as montagens do console e acha as partições USB (/mnt/usbN vindas de /dev/da*).
 *  2. Procura quem está "pendurado" no HD: montagens nullfs/unionfs cuja origem é /mnt/usbN
 *     (ex.: o ShadowMount+ pendura o HD dentro da caixa do jogo aberto, /mnt/sandbox/CUSA18676_000).
 *     Se achar, NÃO desmonta nada e avisa o nome do jogo.
 *  3. Se estiver livre: sync(), fecha as "janelas" do sistema (NPXS...), pausa o ShadowMount+
 *     (que segura o HD enquanto roda) e faz unmount(path, 0) — nunca MNT_FORCE. Se o sistema
 *     responder "ocupado" (EBUSY), para ali e avisa. O ShadowMount+ é religado no fim, sempre.
 *  4. Mostra o resultado numa notificação e grava um registro em /data/ejetar-hd-externo/ultimo.log.
 *
 * Compilado com -DSO_VERIFICAR vira o "verificar-hd.elf": faz os passos 1, 2 e 4 e nunca desmonta.
 */

#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "shadowmount.h"

#define USUARIO_SISTEMA 0xFE
#define MAX_ALVOS 8
#define MAX_PRESOS 16
#define MAX_JANELAS 32
#define PASTA_LOG "/data/ejetar-hd-externo"
#define ARQ_LOG PASTA_LOG "/ultimo.log"

int sceNotificationSend(int userId, bool isLogged, const char *payload);

static FILE *g_log;

void registrar(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vprintf(fmt, ap);
  va_end(ap);
  printf("\n");
  if (g_log) {
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fprintf(g_log, "\n");
    fflush(g_log);
  }
}

/* ---------- notificação ---------- */

static void json_escapar(char *dst, size_t cap, const char *src) {
  size_t j = 0;
  for (size_t i = 0; src[i] && j + 7 < cap; i++) {
    unsigned char c = (unsigned char)src[i];
    if (c == '"' || c == '\\') {
      dst[j++] = '\\';
      dst[j++] = (char)c;
    } else if (c < 0x20) {
      j += (size_t)snprintf(dst + j, cap - j, "\\u%04x", c);
    } else {
      dst[j++] = (char)c;
    }
  }
  dst[j] = 0;
}

static void notificar(const char *titulo, const char *detalhe) {
  char t[512], d[1024], json[3072];
  json_escapar(t, sizeof t, titulo);
  json_escapar(d, sizeof d, detalhe);
  snprintf(json, sizeof json,
           "{\"rawData\":{\"viewTemplateType\":\"InteractiveToastTemplateB\","
           "\"channelType\":\"Downloads\",\"useCaseId\":\"IDC\","
           "\"toastOverwriteType\":\"No\",\"isImmediate\":true,\"priority\":100,"
           "\"viewData\":{\"message\":{\"body\":\"%s\"},\"subMessage\":{\"body\":\"%s\"}},"
           "\"platformViews\":{\"previewDisabled\":{\"viewData\":{"
           "\"icon\":{\"type\":\"Predefined\",\"parameters\":{\"icon\":\"download\"}},"
           "\"message\":{\"body\":\"%s\"}}}}},"
           "\"createdDateTime\":\"2026-01-01T00:00:00.000Z\",\"localNotificationId\":\"%ld\"}",
           t, d, t, (long)time(NULL));
  int r = sceNotificationSend(USUARIO_SISTEMA, true, json);
  registrar("notificacao: \"%s\" / \"%s\" (retorno %d)", titulo, detalhe, r);
}

/* ---------- nome do jogo pelo código (CUSA18676 -> eFootball PES 2027) ---------- */

static bool ler_arquivo(const char *caminho, char *buf, size_t cap, size_t *lido) {
  FILE *f = fopen(caminho, "rb");
  if (!f) return false;
  *lido = fread(buf, 1, cap - 1, f);
  buf[*lido] = 0;
  fclose(f);
  return *lido > 0;
}

static bool nome_do_param_json(const char *caminho, char *out, size_t cap) {
  static char buf[65536];
  size_t n;
  if (!ler_arquivo(caminho, buf, sizeof buf, &n)) return false;
  char *p = strstr(buf, "\"titleName\"");
  if (!p) return false;
  p = strchr(p + 11, ':');
  if (!p) return false;
  p = strchr(p, '"');
  if (!p) return false;
  p++;
  size_t j = 0;
  while (*p && *p != '"' && j + 1 < cap) out[j++] = *p++;
  out[j] = 0;
  return j > 0;
}

static uint32_t le32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const unsigned char *p) { return (uint16_t)(p[0] | p[1] << 8); }

static bool nome_do_param_sfo(const char *caminho, char *out, size_t cap) {
  static unsigned char buf[65536];
  size_t n;
  if (!ler_arquivo(caminho, (char *)buf, sizeof buf, &n) || n < 20) return false;
  if (memcmp(buf, "\0PSF", 4) != 0) return false;
  uint32_t chaves = le32(buf + 8), dados = le32(buf + 12), qtd = le32(buf + 16);
  for (uint32_t i = 0; i < qtd && 20 + i * 16 + 16 <= n; i++) {
    const unsigned char *e = buf + 20 + i * 16;
    uint32_t k = chaves + le16(e), tam = le32(e + 4), d = dados + le32(e + 12);
    if (k >= n || d + tam > n) continue;
    if (strcmp((const char *)buf + k, "TITLE") == 0) {
      size_t j = 0;
      while (j < tam && buf[d + j] && j + 1 < cap) { out[j] = (char)buf[d + j]; j++; }
      out[j] = 0;
      return j > 0;
    }
  }
  return false;
}

static void nome_do_jogo(const char *codigo, char *out, size_t cap) {
  char c[256];
  snprintf(c, sizeof c, "/system_data/priv/appmeta/%s/param.json", codigo);
  if (nome_do_param_json(c, out, cap)) return;
  snprintf(c, sizeof c, "/system_data/priv/appmeta/%s/param.sfo", codigo);
  if (nome_do_param_sfo(c, out, cap)) return;
  snprintf(c, sizeof c, "/user/appmeta/%s/param.json", codigo);
  if (nome_do_param_json(c, out, cap)) return;
  snprintf(out, cap, "%s", codigo);
}

/* ---------- montagens ---------- */

typedef struct {
  char ponto[MNAMELEN];   /* /mnt/usb1 */
  char origem[MNAMELEN];  /* /dev/da1p2 */
  uint64_t total;
} alvo_t;

static bool e_particao_usb(const struct statfs *m) {
  return strncmp(m->f_mntonname, "/mnt/usb", 8) == 0 && strncmp(m->f_mntfromname, "/dev/da", 7) == 0;
}

static bool comeca_com_pasta(const char *caminho, const char *pasta) {
  size_t n = strlen(pasta);
  return strncmp(caminho, pasta, n) == 0 && (caminho[n] == 0 || caminho[n] == '/');
}

/* De "/mnt/sandbox/CUSA18676_000/mnt/usb1" tira "CUSA18676". */
static bool codigo_da_caixa(const char *ponto, char *out, size_t cap) {
  const char *p = strstr(ponto, "/mnt/sandbox/");
  if (!p) return false;
  p += 13;
  size_t j = 0;
  while (p[j] && p[j] != '_' && p[j] != '/' && j + 1 < cap) { out[j] = p[j]; j++; }
  out[j] = 0;
  return j == 9;
}

__attribute__((unused)) static int por_tamanho_desc(const void *a, const void *b) {
  const alvo_t *x = a, *y = b;
  return x->total < y->total ? 1 : x->total > y->total ? -1 : 0;
}

int main(void) {
  mkdir(PASTA_LOG, 0777);
  g_log = fopen(ARQ_LOG, "w");
  time_t agora = time(NULL);
#ifdef SO_VERIFICAR
  registrar("verificar-hd-externo (so olha, nao desmonta) - %s", ctime(&agora));
#else
  registrar("ejetar-hd-externo - %s", ctime(&agora));
#endif

  struct statfs *m = NULL;
  int n = getmntinfo(&m, MNT_WAIT);
  if (n <= 0) {
    registrar("getmntinfo falhou: errno %d", errno);
    notificar("Ejetar HD externo: erro", "Nao consegui ler as montagens do console.");
    return 1;
  }

  alvo_t alvos[MAX_ALVOS];
  int na = 0;
  for (int i = 0; i < n && na < MAX_ALVOS; i++) {
    if (!e_particao_usb(&m[i])) continue;
    snprintf(alvos[na].ponto, sizeof alvos[na].ponto, "%s", m[i].f_mntonname);
    snprintf(alvos[na].origem, sizeof alvos[na].origem, "%s", m[i].f_mntfromname);
    alvos[na].total = (uint64_t)m[i].f_blocks * m[i].f_bsize;
    registrar("HD: %s em %s (%s, %llu MB)", alvos[na].origem, alvos[na].ponto, m[i].f_fstypename,
              (unsigned long long)(alvos[na].total >> 20));
    na++;
  }
  if (na == 0) {
    /* Nunca dizer "pode tirar" sem ter visto e desmontado o HD. */
    registrar("nenhuma particao USB reconhecida entre %d montagens:", n);
    for (int i = 0; i < n; i++) {
      if (strstr(m[i].f_mntonname, "/mnt/sandbox/")) continue;
      registrar("  %s on %s (%s)", m[i].f_mntfromname, m[i].f_mntonname, m[i].f_fstypename);
    }
    notificar("Nao achei o HD externo", "NAO tire o HD externo ainda. Veja /data/ejetar-hd-externo/ultimo.log.");
    return 4;
  }

  /* Quem está pendurado no HD?
   * - caixa de jogo (CUSA/PPSA...): bloqueia e avisa o nome;
   * - caixa de programa do sistema (NPXS..., ex.: NPXS40091, que procura atualização em pendrive):
   *   é só uma "janela" nullfs para o HD; fecha a janela (sem forçar) antes de desmontar. */
  char presos[MAX_PRESOS][128];
  int np = 0;
  char janelas[MAX_JANELAS][MNAMELEN];
  int nj = 0;
  for (int i = 0; i < n; i++) {
    if (strcmp(m[i].f_fstypename, "nullfs") != 0 && strcmp(m[i].f_fstypename, "unionfs") != 0) continue;
    for (int a = 0; a < na; a++) {
      if (!comeca_com_pasta(m[i].f_mntfromname, alvos[a].ponto)) continue;
      char codigo[16], nome[128];
      bool tem_codigo = codigo_da_caixa(m[i].f_mntonname, codigo, sizeof codigo);
      if (tem_codigo && strncmp(codigo, "NPXS", 4) == 0 && strcmp(m[i].f_fstypename, "nullfs") == 0) {
        registrar("janela do sistema: %s -> %s (%s)", m[i].f_mntfromname, m[i].f_mntonname, codigo);
        if (nj < MAX_JANELAS) snprintf(janelas[nj++], MNAMELEN, "%s", m[i].f_mntonname);
        continue;
      }
      registrar("preso: %s -> %s (%s)", m[i].f_mntfromname, m[i].f_mntonname, m[i].f_fstypename);
      if (tem_codigo) {
        nome_do_jogo(codigo, nome, sizeof nome);
      } else {
        snprintf(nome, sizeof nome, "%s", m[i].f_mntonname);
      }
      bool repetido = false;
      for (int k = 0; k < np; k++) repetido |= strcmp(presos[k], nome) == 0;
      if (!repetido && np < MAX_PRESOS) snprintf(presos[np++], sizeof presos[0], "%s", nome);
    }
  }

  if (np > 0) {
    char lista[512] = "";
    for (int k = 0; k < np; k++) {
      if (k) strncat(lista, ", ", sizeof lista - strlen(lista) - 1);
      strncat(lista, presos[k], sizeof lista - strlen(lista) - 1);
    }
    char titulo[640];
    snprintf(titulo, sizeof titulo, "HD externo em uso por %s", lista);
    notificar(titulo, "Feche o jogo (botao PS > Fechar) e tente de novo. Nada foi desmontado.");
    return 2;
  }

#ifdef SO_VERIFICAR
  (void)janelas;
  notificar("Nenhum jogo usando o HD externo", "O Ejetar HD externo pausa o ShadowMount+ e desmonta. Pode usar.");
  return 0;
#else
  sync();
  for (int j = 0; j < nj; j++) {
    if (unmount(janelas[j], 0) == 0) {  /* sem MNT_FORCE */
      registrar("janela fechada: %s", janelas[j]);
      continue;
    }
    int e = errno;
    registrar("janela %s nao fechou: errno %d (%s)", janelas[j], e, strerror(e));
    notificar("HD externo em uso pelo sistema", "Um programa do PS5 esta lendo o HD externo. Espere um pouco e tente de novo. Nada foi desmontado.");
    return 3;
  }
  int sm = parar_shadowmount();
  if (sm < 0) {
    notificar("Nao consegui pausar o ShadowMount+", "Nada foi desmontado. Nao tire o HD externo.");
    return 3;
  }
  sync();
  qsort(alvos, (size_t)na, sizeof alvos[0], por_tamanho_desc);
  int feitos = 0, ret = 0;
  char titulo[256] = "Pode tirar o HD externo", detalhe[256] = "Tire o cabo agora. Nao deixe o HD ligado depois de ejetar.";
  for (int a = 0; a < na; a++) {
    if (unmount(alvos[a].ponto, 0) == 0) {  /* 0 = sem MNT_FORCE, nunca forçar */
      registrar("desmontado: %s", alvos[a].ponto);
      feitos++;
      continue;
    }
    int e = errno;
    registrar("unmount %s falhou: errno %d (%s)", alvos[a].ponto, e, strerror(e));
    if (e == EBUSY) {
      snprintf(titulo, sizeof titulo, "HD externo em uso (%s)", alvos[a].ponto);
      snprintf(detalhe, sizeof detalhe,
               "Algum programa tem arquivo aberto (copia pelo FTP/PS5Upload?). Feche e tente de novo.%s",
               feitos ? " Parte pequena ja desmontada." : " Nada foi desmontado.");
    } else {
      snprintf(titulo, sizeof titulo, "Nao deu para ejetar %s", alvos[a].ponto);
      snprintf(detalhe, sizeof detalhe, "Erro %d: %s. Nao tire o HD externo.", e, strerror(e));
    }
    ret = 3;
    break;
  }
  /* Religa o ShadowMount+ sempre, para os jogos do HD voltarem quando ele for ligado de novo. */
  if (sm == 1 && !ligar_shadowmount()) {
    strncat(detalhe, " ShadowMount+ nao religou: abra pelo Payload Manager.", sizeof detalhe - strlen(detalhe) - 1);
  }
  notificar(titulo, detalhe);
  return ret;
#endif
}
