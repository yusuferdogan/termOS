/*
 * procfs.c — /proc: cekirdegin durumu, okunabilir metin dosyalari olarak
 *
 *   /proc/tasks    gorev tablosu (ps bunu okuyacak)
 *   /proc/uptime   acilistan beri gecen sure, saniye.milisaniye
 *   /proc/meminfo  bellek ayiricinin ve gorev yiginlarinin durumu
 *
 * Bu dosyalar hicbir yerde saklanmaz: her read cagrisinda metin o an bastan
 * uretilir (gecici bir kmem blogunda), istenen dilim kopyalanir, blok
 * birakilir. Salt okunurdur. Bir dosya iki read ile parca parca okunursa
 * arada icerik degismis olabilir (ornegin uptime); kucuk dosyalar tek read'e
 * sigdigi icin pratikte sorun olmaz.
 *
 *   /proc/fs       TermFS blok ve inode kullanimi (df bunu okuyacak)
 */
#include "fs_dev.h"
#include "fmt.h"
#include "kernel.h"
#include "termfs.h"

enum { PROC_TASKS = 1, PROC_UPTIME, PROC_MEMINFO, PROC_FS, PROC_COUNT_PLUS_1 };
#define NODE_COUNT (PROC_COUNT_PLUS_1 - 1)

static const char *const names[NODE_COUNT] = { "tasks", "uptime", "meminfo", "fs" };

static int name_eq(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static const char *state_name(uint32_t state)
{
    switch (state) {
    case TASK_READY:    return "hazir";
    case TASK_SLEEPING: return "uyuyor";
    case TASK_BLOCKED:  return "bekliyor";
    case TASK_FAULT:    return "HATA";
    default:            return "?";
    }
}

static void gen_tasks(strbuf_t *sb)
{
    char num[12];

    sb_puts(sb, "NO  AD            DURUM     ONC  YIGIN        CPU(ms)\n");
    for (uint32_t i = 0; i < OS_MAX_TASKS; i++) {
        uint32_t state = k_tasks[i].state;

        if (state == TASK_FREE) {
            continue;
        }
        sb_u32_pad(sb, i, 2, ' ');
        sb_puts(sb, "  ");
        sb_field(sb, k_tasks[i].name, 14);
        sb_field(sb, i == os_current_id() ? "calisiyor" : state_name(state), 10);
        sb_u32_pad(sb, k_tasks[i].prio, 3, ' ');
        sb_puts(sb, "  ");
        sb_u32_pad(sb, os_task_stack_used(i), 5, ' ');
        sb_putc(sb, '/');
        (void)fmt_u32(k_tasks[i].stack_size, num);
        sb_field(sb, num, 5);
        sb_u32_pad(sb, k_task_ticks[i], 10, ' ');       /* tick basina ornekleme: 1 ms'den kisa isler gorunmez */
        sb_putc(sb, '\n');
    }
}

static void gen_uptime(strbuf_t *sb)
{
    uint32_t ms = os_uptime_ms();

    sb_u32(sb, ms / 1000u);
    sb_putc(sb, '.');
    sb_u32_pad(sb, ms % 1000u, 3, '0');
    sb_putc(sb, '\n');
}

static void gen_meminfo(strbuf_t *sb)
{
    uint32_t free_blocks = kmem_free_count();
    uint32_t stack_total = 0;
    uint32_t stack_used = 0;

    for (uint32_t i = 0; i < OS_MAX_TASKS; i++) {
        if (k_tasks[i].state != TASK_FREE) {
            stack_total += k_tasks[i].stack_size;
            stack_used += os_task_stack_used(i);
        }
    }
    sb_puts(sb, "kmem blok boyu  : ");
    sb_u32(sb, KMEM_BLOCK_SIZE);
    sb_puts(sb, " bayt\nkmem toplam     : ");
    sb_u32(sb, KMEM_BLOCKS);
    sb_puts(sb, " blok\nkmem bos        : ");
    sb_u32(sb, free_blocks);        /* bu dosyayi ureten blok dolu sayilir */
    sb_puts(sb, " blok\ngorev yiginlari : ");
    sb_u32(sb, stack_used);
    sb_puts(sb, " / ");
    sb_u32(sb, stack_total);
    sb_puts(sb, " bayt (en fazla kullanilan / ayrilan)\n");
}

static void gen_persist(strbuf_t *sb)
{
    persist_stats_t ps;

    persist_get(&ps);
    sb_puts(sb, "acilis          : ");
    sb_puts(sb, ps.loaded ? "flash'taki kayittan yuklendi\n" : "kayit yoktu, yeni formatlandi\n");
    sb_puts(sb, "son kayit       : ");
    if (ps.slot < 0) {
        sb_puts(sb, "yok\n");
    } else {
        sb_puts(sb, "sira ");
        sb_u32(sb, ps.seq);
        sb_puts(sb, ", flash sektor ");
        sb_u32(sb, ps.slot == 0 ? FLASH_FS_SECTOR_A : FLASH_FS_SECTOR_B);
        sb_puts(sb, "\n");
    }
    sb_puts(sb, "durum           : ");
    sb_puts(sb, ps.dirty ? "degisti, kaydedilmedi (30 sn sonra ya da sync ile)\n" : "kayitla ayni\n");
    sb_puts(sb, "bu acilista     : ");
    sb_u32(sb, ps.writes);
    sb_puts(sb, " kayit, ");
    sb_u32(sb, ps.errors);
    sb_puts(sb, " hata");
    if (ps.writes != 0) {
        sb_puts(sb, ", son kayit ");
        sb_u32(sb, ps.last_ms);
        sb_puts(sb, " ms");
    }
    sb_puts(sb, "\n");
}

static void gen_fs(strbuf_t *sb)
{
    termfs_stats_t st;

    termfs_stats(&st);
    sb_puts(sb, "dosya sistemi   : TermFS (RAM, ");
    sb_u32(sb, TFS_IMAGE_SIZE / 1024u);
    sb_puts(sb, " KB goruntu)\nblok boyu       : ");
    sb_u32(sb, TFS_BLOCK_SIZE);
    sb_puts(sb, " bayt\nveri bloklari   : ");
    sb_u32(sb, st.blocks_total - st.blocks_free);
    sb_puts(sb, " dolu / ");
    sb_u32(sb, st.blocks_total);
    sb_puts(sb, " (");
    sb_u32(sb, st.blocks_free * TFS_BLOCK_SIZE);
    sb_puts(sb, " bayt bos)\ninode           : ");
    sb_u32(sb, st.inodes_total - st.inodes_free);
    sb_puts(sb, " dolu / ");
    sb_u32(sb, st.inodes_total);
    sb_puts(sb, "\ndegisiklik no   : ");
    sb_u32(sb, termfs_generation());
    sb_puts(sb, "\n");
    gen_persist(sb);
}

static int proc_lookup(uint32_t dir, const char *name, uint32_t *ino)
{
    if (dir != PROCFS_ROOT) {
        return -E_NOTDIR;
    }
    for (uint32_t i = 0; i < NODE_COUNT; i++) {
        if (name_eq(names[i], name)) {
            *ino = i + 1;
            return 0;
        }
    }
    return -E_NOENT;
}

static int proc_read(uint32_t ino, uint32_t off, void *buf, uint32_t n)
{
    strbuf_t sb;
    char    *block;
    int      r;

    if (ino == PROCFS_ROOT || ino > NODE_COUNT) {
        return -E_NOENT;
    }
    block = kmem_alloc();
    if (block == 0) {
        return -E_NOMEM;
    }
    sb_init(&sb, block, KMEM_BLOCK_SIZE);
    switch (ino) {
    case PROC_TASKS:
        gen_tasks(&sb);
        break;
    case PROC_UPTIME:
        gen_uptime(&sb);
        break;
    case PROC_FS:
        gen_fs(&sb);
        break;
    default:
        gen_meminfo(&sb);
        break;
    }
    r = fs_read_slice(block, sb.len, off, buf, n);
    (void)kmem_free(block);
    return r;
}

static int proc_readdir(uint32_t dir, uint32_t index, struct sys_dirent *ent)
{
    uint32_t k = 0;

    if (dir != PROCFS_ROOT) {
        return -E_NOTDIR;
    }
    if (index >= NODE_COUNT) {
        return -E_NOENT;
    }
    ent->type = FS_TYPE_FILE;
    while ((ent->name[k] = names[index][k]) != '\0') {
        k++;
    }
    return 0;
}

static int proc_stat(uint32_t ino, struct sys_stat *st)
{
    if (ino > NODE_COUNT) {
        return -E_NOENT;
    }
    st->type = (ino == PROCFS_ROOT) ? FS_TYPE_DIR : FS_TYPE_FILE;
    st->size = 0;               /* icerik okunurken uretilir; boyu onceden bilinmez */
    return 0;
}

const vfs_ops_t procfs_ops = {
    .lookup = proc_lookup, .read = proc_read,
    .readdir = proc_readdir, .stat = proc_stat,
};
