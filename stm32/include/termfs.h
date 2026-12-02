/*
 * termfs.h — TermFS: RAM'deki bir "disk goruntusu" uzerinde calisan dosya sistemi
 * (fs/termfs.c; donanimdan bagimsiz, PC'de sinanir)
 *
 * Goruntu TFS_IMAGE_SIZE baytlik duz bir bellek alanidir (kartta CCM RAM'in
 * basi). 512 baytlik bloklara bolunur:
 *
 *   blok 0      super blok: magic "TMFS", surum, blok sayisi, inode sayisi, kok inode
 *   blok 1      blok bitmap'i: her blok icin 1 bit (1 = dolu)
 *   blok 2-5    inode tablosu: 64 inode x 32 bayt
 *   blok 6-95   veri bloklari
 *
 * Ayrinti ve kavramlarin anlatimi: docs/TERMFS.md
 */
#ifndef TERMFS_H
#define TERMFS_H

#include <stdint.h>
#include "vfs.h"

#define TFS_BLOCK_SIZE      512u
#define TFS_BLOCKS          96u
#define TFS_IMAGE_SIZE      (TFS_BLOCKS * TFS_BLOCK_SIZE)       /* 48 KB */
#define TFS_INODES          64u
#define TFS_DIRECT          12u                                 /* inode basina blok */
#define TFS_MAX_FILE        (TFS_DIRECT * TFS_BLOCK_SIZE)       /* 6144 bayt */
#define TFS_BITMAP_BLOCK    1u
#define TFS_INODE_BLOCK     2u
#define TFS_DATA_START      6u                                  /* ilk veri blogu */
#define TFS_DATA_BLOCKS     (TFS_BLOCKS - TFS_DATA_START)       /* 90 */
#define TFS_ROOT_INO        0u
#define TFS_VERSION         1u

/* inode turleri (FS_TYPE_* ile ayni degerler; 0 = bos inode) */
#define TFS_FREE            0u

typedef struct {
    char     magic[4];          /* "TMFS" */
    uint32_t version;
    uint32_t blocks;
    uint32_t inodes;
    uint32_t root;
} tfs_super_t;

typedef struct {
    uint16_t type;              /* TFS_FREE, FS_TYPE_FILE, FS_TYPE_DIR */
    uint16_t reserved;
    uint32_t size;              /* bayt */
    uint16_t block[TFS_DIRECT]; /* veri blogu numaralari; 0 = yok */
} tfs_inode_t;

typedef struct {
    uint16_t ino;
    char     name[FS_NAME_MAX + 1];     /* name[0] == 0: bos girdi */
    uint16_t pad;
} tfs_dirent_t;

_Static_assert(sizeof(tfs_inode_t) == 32, "inode 32 bayt");
_Static_assert(sizeof(tfs_dirent_t) == 32, "klasor girdisi 32 bayt");

typedef struct {
    uint32_t blocks_total;      /* veri bloklari */
    uint32_t blocks_free;
    uint32_t inodes_total;
    uint32_t inodes_free;
} termfs_stats_t;

/* Goruntuyu sifirlar ve bos bir dosya sistemi kurar (yalnizca kok klasor). */
void termfs_format(void *image);
/* Goruntuyu kullanima alir. Super blok gecersizse -E_INVAL (goruntu degismez). */
int  termfs_mount(void *image);
/* Ilk acilis icerigi: /dev, /proc (mount noktalari), /etc/rc, /etc/motd, /home/readme.txt */
int  termfs_make_defaults(void);
/* Tutarlilik denetimi (fsck): 0 = saglam; degilse tutmayan kuralin satir numarasi. */
int  termfs_check(void);
void termfs_stats(termfs_stats_t *st);
/* Goruntuyu degistiren her islemde artar (Asama 10: "kirli mi?" sorusu icin). */
uint32_t termfs_generation(void);

extern const vfs_ops_t termfs_ops;

#endif /* TERMFS_H */
