/*
 * tfsdump.c — karttan indirilen TermFS goruntusunu PC'de inceler
 *
 * Goruntuyu karttaki kodun aynisiyla (fs/termfs.c, vfs/vfs.c) mount eder,
 * tutarlilik denetimini (fsck) calistirir ve butun dosyalari listeler.
 *
 * Derleme (stm32 klasorunde):
 *   gcc -std=c11 -Iinclude ../tools/tfsdump.c src/fs/termfs.c src/vfs/vfs.c -o build/tfsdump.exe
 * Goruntuyu indirme (OpenOCD, islemci durdurulmus):
 *   dump_image build/termfs.img 0x10000000 49152
 * Kullanim:
 *   build/tfsdump.exe build/termfs.img
 */
#include <stdio.h>
#include <string.h>
#include "termfs.h"

static _Alignas(8) uint8_t image[TFS_IMAGE_SIZE];

static void list(const char *path, int depth)
{
    struct sys_dirent ent;
    struct sys_stat st;
    char child[FS_PATH_MAX];
    int fd = vfs_open(0, path, O_RDONLY);

    if (fd < 0) {
        printf("%*s(acilamadi: %d)\n", depth * 2, "", fd);
        return;
    }
    while (vfs_readdir(0, fd, &ent) == 1) {
        snprintf(child, sizeof child, "%s/%s", strcmp(path, "/") == 0 ? "" : path, ent.name);
        if (vfs_stat(0, child, &st) < 0) {
            continue;
        }
        if (ent.type == FS_TYPE_DIR) {
            printf("%*s%s/\n", depth * 2, "", ent.name);
            list(child, depth + 1);
        } else {
            char buf[61];
            int f = vfs_open(0, child, O_RDONLY);
            int n = f < 0 ? 0 : vfs_read(0, f, buf, sizeof buf - 1);

            if (f >= 0) {
                (void)vfs_close(0, f);
            }
            if (n < 0) {
                n = 0;
            }
            for (int i = 0; i < n; i++) {
                if (buf[i] < 0x20 || buf[i] > 0x7E) {
                    buf[i] = buf[i] == '\n' ? '|' : '?';
                }
            }
            buf[n] = '\0';
            printf("%*s%-14s %5u bayt  \"%s\"%s\n", depth * 2, "", ent.name, (unsigned)st.size, buf,
                   st.size > (uint32_t)n ? "..." : "");
        }
    }
    (void)vfs_close(0, fd);
}

int main(int argc, char **argv)
{
    termfs_stats_t st;
    FILE *f;
    int line;

    if (argc != 2 || (f = fopen(argv[1], "rb")) == NULL) {
        fprintf(stderr, "kullanim: tfsdump goruntu.img\n");
        return 2;
    }
    if (fread(image, 1, sizeof image, f) != sizeof image) {
        fprintf(stderr, "HATA: dosya %u bayt degil\n", (unsigned)sizeof image);
        return 2;
    }
    fclose(f);
    vfs_init();
    if (termfs_mount(image) != 0) {
        printf("FAIL: gecerli bir TermFS goruntusu degil (super blok)\n");
        return 1;
    }
    (void)vfs_mount_root(&termfs_ops, TFS_ROOT_INO);
    line = termfs_check();
    termfs_stats(&st);
    printf("fsck: %s", line == 0 ? "PASS" : "FAIL");
    if (line != 0) {
        printf(" (termfs.c satir %d)", line);
    }
    printf("\nbloklar: %u / %u dolu, inode: %u / %u dolu\n/\n",
           (unsigned)(st.blocks_total - st.blocks_free), (unsigned)st.blocks_total,
           (unsigned)(st.inodes_total - st.inodes_free), (unsigned)st.inodes_total);
    list("/", 1);
    return line == 0 ? 0 : 1;
}
