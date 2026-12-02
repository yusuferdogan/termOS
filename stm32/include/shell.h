/*
 * shell.h — TermOS komut satiri (apps/shell.c)
 *
 * Shell ayricaliksiz bir uygulamadir: yalnizca sistem cagrilarini kullanir.
 * Bu sayede PC'de de derlenir ve sinanir (tests/test_shell.c sistem
 * cagrilarini VFS + TermFS + sahte bir ekranla saglar).
 */
#ifndef SHELL_H
#define SHELL_H

#include <stdint.h>

#define SH_ARGS_MAX     8       /* komut adi dahil */
#define SH_DEPTH_MAX    3       /* ic ice betik: /etc/rc -> sh a -> sh b */
#define SH_RC_PATH      "/etc/rc"
#define SH_HOME         "/home"

void shell_task(void *arg);     /* gorev girisi (geri donmez) */
/* Acilis betigini calistirir, sonra klavyeden satir okuyup isler. Klavye
 * "dosya sonu" verirse doner (kartta olmaz; testler boyle bitirir). */
void shell_main(void);
/* Tek bir komut satirini isler (satir yerinde degistirilir).
 * 0 = basarili, negatif = hata kodu. */
int  shell_exec(char *line);

/* ST-LINK ile okunabilen sayaclar (tools/termkey.py) */
extern volatile uint32_t sh_lines;      /* klavyeden okunan satir sayisi */
extern volatile uint32_t sh_last_len;   /* son satirin boyu */
extern volatile uint8_t  sh_last[16];   /* son satirin basi */
extern volatile uint32_t sh_cmds_done;  /* islenmesi biten satir sayisi */

#endif /* SHELL_H */
