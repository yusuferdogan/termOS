/*
 * fs_types.h — dosya sistemi cagrilarinin uygulama ile cekirdek arasinda
 * paylasilan turleri ve sabitleri (hem syscall.h hem vfs.h include eder)
 */
#ifndef FS_TYPES_H
#define FS_TYPES_H

#include <stdint.h>

#define FS_NAME_MAX     27      /* bir adin en fazla karakter sayisi */
#define FS_PATH_MAX     128     /* bir yolun en fazla boyu (sondaki 0 dahil) */
#define FS_FD_MAX       8       /* gorev basina acik dosya */

/* open() bayraklari (degerler Linux'takilerle ayni) */
#define O_RDONLY        0x000
#define O_WRONLY        0x001
#define O_RDWR          0x002
#define O_ACCMODE       0x003
#define O_CREAT         0x040   /* yoksa olustur (Asama 9) */
#define O_TRUNC         0x200   /* acarken icerigi sil */
#define O_APPEND        0x400   /* her yazma dosyanin sonuna */

/* lseek() baslangic noktasi */
#define SEEK_SET        0       /* dosyanin basi */
#define SEEK_CUR        1       /* gecerli konum */
#define SEEK_END        2       /* dosyanin sonu */

/* dosya turleri */
#define FS_TYPE_FILE    1
#define FS_TYPE_DIR     2
#define FS_TYPE_DEV     3       /* aygit: boyu yoktur, lseek anlamsizdir */

struct sys_stat {
    uint32_t size;              /* bayt (aygit ve klasorde 0) */
    uint8_t  type;              /* FS_TYPE_* */
};

struct sys_dirent {
    uint8_t  type;              /* FS_TYPE_* */
    char     name[FS_NAME_MAX + 1];
};

#endif /* FS_TYPES_H */
