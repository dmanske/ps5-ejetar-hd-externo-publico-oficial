#include "shadowmount.h"

#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <sys/user.h>
#include <unistd.h>

#define NOME_PROCESSO "shadowmountplus"
#define PASTA_PAYLOADS "/data/pldmgr/payloads/repo"
#define PREFIXO_PASTA "shadowmountplus@"
#define PORTA_ELFLDR 9021

/* PID do processo cujo nome começa com `nome`, ou 0. */
static pid_t achar_pid(const char *nome) {
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
  size_t tam = 0;
  if (sysctl(mib, 4, NULL, &tam, NULL, 0) != 0 || tam == 0) return 0;
  tam += 16 * sizeof(struct kinfo_proc);
  char *buf = malloc(tam);
  if (!buf) return 0;
  pid_t achado = 0;
  if (sysctl(mib, 4, buf, &tam, NULL, 0) == 0) {
    for (char *p = buf; p < buf + tam;) {
      struct kinfo_proc *ki = (struct kinfo_proc *)p;
      if (ki->ki_structsize <= 0) break;
      if (ki->ki_pid != getpid() && strncmp(ki->ki_comm, nome, strlen(nome)) == 0) {
        achado = ki->ki_pid;
        break;
      }
      p += ki->ki_structsize;
    }
  }
  free(buf);
  return achado;
}

int parar_shadowmount(void) {
  pid_t pid = achar_pid(NOME_PROCESSO);
  if (!pid) {
    registrar("ShadowMount+ nao esta rodando");
    return 0;
  }
  if (kill(pid, SIGTERM) != 0) {
    registrar("kill %d falhou: errno %d", pid, errno);
    return -1;
  }
  for (int i = 0; i < 50; i++) { /* espera até 5 s */
    usleep(100000);
    if (achar_pid(NOME_PROCESSO) != pid) {
      registrar("ShadowMount+ parado (pid %d)", pid);
      return 1;
    }
  }
  registrar("ShadowMount+ (pid %d) nao parou em 5 s", pid);
  return -1;
}

/* Acha /data/pldmgr/payloads/repo/shadowmountplus@<versao>/<arquivo>.elf */
static bool achar_elf(char *out, size_t cap) {
  DIR *d = opendir(PASTA_PAYLOADS);
  if (!d) return false;
  struct dirent *e;
  bool ok = false;
  while (!ok && (e = readdir(d))) {
    if (strncmp(e->d_name, PREFIXO_PASTA, strlen(PREFIXO_PASTA)) != 0) continue;
    char pasta[512];
    snprintf(pasta, sizeof pasta, PASTA_PAYLOADS "/%s", e->d_name);
    DIR *d2 = opendir(pasta);
    if (!d2) continue;
    struct dirent *f;
    while ((f = readdir(d2))) {
      size_t n = strlen(f->d_name);
      if (n > 4 && strcmp(f->d_name + n - 4, ".elf") == 0) {
        snprintf(out, cap, "%s/%s", pasta, f->d_name);
        ok = true;
        break;
      }
    }
    closedir(d2);
  }
  closedir(d);
  return ok;
}

bool ligar_shadowmount(void) {
  if (achar_pid(NOME_PROCESSO)) {
    registrar("ShadowMount+ ja estava rodando");
    return true;
  }
  char caminho[768];
  if (!achar_elf(caminho, sizeof caminho)) {
    registrar("nao achei o .elf do ShadowMount+ em " PASTA_PAYLOADS);
    return false;
  }
  FILE *f = fopen(caminho, "rb");
  if (!f) {
    registrar("nao abri %s: errno %d", caminho, errno);
    return false;
  }
  int s = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in end = {0};
  end.sin_family = AF_INET;
  end.sin_port = htons(PORTA_ELFLDR);
  end.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (s < 0 || connect(s, (struct sockaddr *)&end, sizeof end) != 0) {
    registrar("nao conectei no elfldr (porta %d): errno %d", PORTA_ELFLDR, errno);
    if (s >= 0) close(s);
    fclose(f);
    return false;
  }
  char buf[65536];
  size_t n, total = 0;
  bool ok = true;
  while (ok && (n = fread(buf, 1, sizeof buf, f)) > 0) {
    for (size_t enviado = 0; enviado < n;) {
      ssize_t w = write(s, buf + enviado, n - enviado);
      if (w <= 0) { ok = false; break; }
      enviado += (size_t)w;
    }
    total += n;
  }
  close(s);
  fclose(f);
  registrar("ShadowMount+ religado: %s (%zu bytes enviados)%s", caminho, total, ok ? "" : " COM ERRO");
  return ok;
}
