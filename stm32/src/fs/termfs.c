/*
 * termfs.c — TermFS'in tasinabilir cekirdegi (bkz. termfs.h, docs/TERMFS.md)
 *
 * Donanima dokunmaz: uzerinde calistigi goruntu duz bir bellek alanidir. Bu
 * yuzden PC'de sinanir (tests/test_termfs.c). Kilit kullanmaz; kartta cagrilar
 * tek bir dosya sistemi kilidinin icinden gelir (vfs/sys_file.c).
 *
 * Kurallar (termfs_check bunlari denetler):
 *   - Bir inode'un blok sayisi tam olarak ceil(size / 512)'dir; delik yoktur.
 *     Boyutun otesinde kalan baytlar hep sifirdir.
 *   - Klasorun boyu 32'nin katidir, ilk iki girdisi "." ve ".." dir, son
 *     girdisi bos olamaz (silinen girdiler sondan kirpilir).
 *   - Her inode (kok haric) tam bir klasor girdisinden gosterilir (hard link yok).
 *   - Bitmap, inode'larin gosterdigi bloklarla birebir ayni olmalidir.
 *   - Bos bloklar ve bos inode'lar sifirdir: bir dosyayi olusturup silmek goruntuyu
 *     bayt bayt eski haline getirir (kalici kayit "degisiklik yok" diyebilsin diye).
 */
#include "termfs.h"

#define DIRENT_SIZE     ((uint32_t)sizeof(tfs_dirent_t))
#define DIR_HEADER      (2u * DIRENT_SIZE)      /* "." ve ".." */

static uint8_t *img;            /* mount edilmis goruntu */
static uint32_t generation;

/* ---- kucuk yardimcilar (libc yok) ---- */
static void mem_zero(void *dst, uint32_t n)
{
    uint8_t *d = dst;

    while (n-- > 0) {
        *d++ = 0;
    }
}

static void mem_copy(void *dst, const void *src, uint32_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;

    while (n-- > 0) {
        *d++ = *s++;
    }
}

static int name_eq(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

/* Ad gecerli mi: 1..FS_NAME_MAX karakter, '/' yok, "." ve ".." degil. */
static int name_ok(const char *name)
{
    uint32_t n = 0;

    while (name[n] != '\0') {
        if (name[n] == '/' || n >= FS_NAME_MAX) {
            return 0;
        }
        n++;
    }
    if (n == 0 || (n == 1 && name[0] == '.') || (n == 2 && name[0] == '.' && name[1] == '.')) {
        return 0;
    }
    return 1;
}

/* ---- goruntu erisimi ---- */
static uint8_t *block_ptr(uint32_t b)
{
    return img + b * TFS_BLOCK_SIZE;
}

static tfs_inode_t *inode_ptr(uint32_t ino)
{
    return (tfs_inode_t *)(void *)(block_ptr(TFS_INODE_BLOCK) + ino * sizeof(tfs_inode_t));
}

/* Gecerli ve kullanimda bir inode ise isaretcisi, degilse 0. */
static tfs_inode_t *inode_get(uint32_t ino)
{
    tfs_inode_t *node;

    if (ino >= TFS_INODES) {
        return 0;
    }
    node = inode_ptr(ino);
    return node->type == TFS_FREE ? 0 : node;
}

static int bit_get(uint32_t b)
{
    return (block_ptr(TFS_BITMAP_BLOCK)[b / 8u] >> (b % 8u)) & 1u;
}

static void bit_put(uint32_t b, int value)
{
    uint8_t *byte = &block_ptr(TFS_BITMAP_BLOCK)[b / 8u];

    if (value) {
        *byte |= (uint8_t)(1u << (b % 8u));
    } else {
        *byte &= (uint8_t)~(1u << (b % 8u));
    }
}

/* Bos bir veri blogu bulur, isaretler, sifirlar. Yer yoksa 0. */
static uint32_t block_alloc(void)
{
    for (uint32_t b = TFS_DATA_START; b < TFS_BLOCKS; b++) {
        if (!bit_get(b)) {
            bit_put(b, 1);
            mem_zero(block_ptr(b), TFS_BLOCK_SIZE);
            return b;
        }
    }
    return 0;
}

static uint32_t blocks_for(uint32_t size)
{
    return (size + TFS_BLOCK_SIZE - 1u) / TFS_BLOCK_SIZE;
}

/* Inode'un boyutunun gerektirdiginden fazla blogu varsa geri verir. */
static void inode_trim(tfs_inode_t *node)
{
    for (uint32_t i = blocks_for(node->size); i < TFS_DIRECT; i++) {
        if (node->block[i] != 0) {
            mem_zero(block_ptr(node->block[i]), TFS_BLOCK_SIZE);     /* silinen veri goruntude kalmasin */
            bit_put(node->block[i], 0);
            node->block[i] = 0;
        }
    }
}

/* [0, end) araligini kapsayacak kadar blok ayirir. Yer yetmezse 0 doner
 * (o ana kadar ayrilanlar inode'da kalir; cagiran inode_trim ile temizler). */
static int inode_grow(tfs_inode_t *node, uint32_t end)
{
    for (uint32_t i = 0; i < blocks_for(end); i++) {
        if (node->block[i] == 0) {
            uint32_t b = block_alloc();

            if (b == 0) {
                return 0;
            }
            node->block[i] = (uint16_t)b;
        }
    }
    return 1;
}

static int inode_alloc(uint32_t type)
{
    for (uint32_t ino = 0; ino < TFS_INODES; ino++) {
        tfs_inode_t *node = inode_ptr(ino);

        if (node->type == TFS_FREE && ino != TFS_ROOT_INO) {
            mem_zero(node, sizeof *node);
            node->type = (uint16_t)type;
            return (int)ino;
        }
    }
    return -E_NOSPC;
}

static void inode_free(tfs_inode_t *node)
{
    node->size = 0;
    inode_trim(node);
    node->type = TFS_FREE;
}

/* ---- klasorler ---- */

/* Klasorun off konumundaki girdisi (off < size ve 32'nin kati olmali). */
static tfs_dirent_t *dirent_at(tfs_inode_t *dir, uint32_t off)
{
    return (tfs_dirent_t *)(void *)(block_ptr(dir->block[off / TFS_BLOCK_SIZE]) + off % TFS_BLOCK_SIZE);
}

static tfs_dirent_t *dir_find(tfs_inode_t *dir, const char *name)
{
    for (uint32_t off = 0; off < dir->size; off += DIRENT_SIZE) {
        tfs_dirent_t *de = dirent_at(dir, off);

        if (de->name[0] != '\0' && name_eq(de->name, name)) {
            return de;
        }
    }
    return 0;
}

static int dir_add(tfs_inode_t *dir, const char *name, uint32_t ino)
{
    tfs_dirent_t *de = 0;
    uint32_t k = 0;

    for (uint32_t off = 0; off < dir->size; off += DIRENT_SIZE) {
        if (dirent_at(dir, off)->name[0] == '\0') {
            de = dirent_at(dir, off);           /* silinmis bir girdinin yeri */
            break;
        }
    }
    if (de == 0) {
        if (dir->size + DIRENT_SIZE > TFS_MAX_FILE || !inode_grow(dir, dir->size + DIRENT_SIZE)) {
            inode_trim(dir);
            return -E_NOSPC;
        }
        de = dirent_at(dir, dir->size);
        dir->size += DIRENT_SIZE;
    }
    mem_zero(de, sizeof *de);
    de->ino = (uint16_t)ino;
    while (name[k] != '\0') {
        de->name[k] = name[k];
        k++;
    }
    return 0;
}

/* Girdiyi bosaltir; klasorun sonunda kalan bos girdileri ve bloklari kirpar. */
static void dir_remove(tfs_inode_t *dir, tfs_dirent_t *de)
{
    mem_zero(de, sizeof *de);
    while (dir->size > DIR_HEADER && dirent_at(dir, dir->size - DIRENT_SIZE)->name[0] == '\0') {
        dir->size -= DIRENT_SIZE;
    }
    inode_trim(dir);
}

static int dir_is_empty(tfs_inode_t *dir)
{
    for (uint32_t off = DIR_HEADER; off < dir->size; off += DIRENT_SIZE) {
        if (dirent_at(dir, off)->name[0] != '\0') {
            return 0;
        }
    }
    return 1;
}

/* Yeni bir klasor inode'unu "." ve ".." ile doldurur. */
static int dir_init(tfs_inode_t *dir, uint32_t self, uint32_t parent)
{
    int r = dir_add(dir, ".", self);

    return r < 0 ? r : dir_add(dir, "..", parent);
}

/* ---- kurulum ---- */

void termfs_format(void *image)
{
    tfs_super_t *sb = image;

    img = image;
    mem_zero(img, TFS_IMAGE_SIZE);
    sb->magic[0] = 'T';
    sb->magic[1] = 'M';
    sb->magic[2] = 'F';
    sb->magic[3] = 'S';
    sb->version = TFS_VERSION;
    sb->blocks = TFS_BLOCKS;
    sb->inodes = TFS_INODES;
    sb->root = TFS_ROOT_INO;
    for (uint32_t b = 0; b < TFS_DATA_START; b++) {
        bit_put(b, 1);                  /* super blok, bitmap, inode tablosu */
    }
    inode_ptr(TFS_ROOT_INO)->type = FS_TYPE_DIR;
    (void)dir_init(inode_ptr(TFS_ROOT_INO), TFS_ROOT_INO, TFS_ROOT_INO);       /* bos diskte yer var */
    generation++;
}

int termfs_mount(void *image)
{
    const tfs_super_t *sb = image;

    if (image == 0 || ((uintptr_t)image & 3u) != 0) {
        return -E_INVAL;
    }
    if (sb->magic[0] != 'T' || sb->magic[1] != 'M' || sb->magic[2] != 'F' || sb->magic[3] != 'S' ||
        sb->version != TFS_VERSION || sb->blocks != TFS_BLOCKS || sb->inodes != TFS_INODES ||
        sb->root != TFS_ROOT_INO) {
        return -E_INVAL;
    }
    if (((const tfs_inode_t *)(const void *)((const uint8_t *)image +
                                             TFS_INODE_BLOCK * TFS_BLOCK_SIZE))->type != FS_TYPE_DIR) {
        return -E_INVAL;                /* kok inode klasor degil */
    }
    img = image;                        /* basarisiz mount oncekini bozmaz */
    return 0;
}

uint32_t termfs_generation(void)
{
    return generation;
}

void termfs_stats(termfs_stats_t *st)
{
    st->blocks_total = TFS_DATA_BLOCKS;
    st->blocks_free = 0;
    st->inodes_total = TFS_INODES;
    st->inodes_free = 0;
    for (uint32_t b = TFS_DATA_START; b < TFS_BLOCKS; b++) {
        st->blocks_free += bit_get(b) ? 0u : 1u;
    }
    for (uint32_t i = 0; i < TFS_INODES; i++) {
        st->inodes_free += inode_ptr(i)->type == TFS_FREE ? 1u : 0u;
    }
}

/* ---- VFS islemleri ---- */

static int tfs_lookup(uint32_t dir, const char *name, uint32_t *ino)
{
    tfs_inode_t *d = inode_get(dir);
    tfs_dirent_t *de;

    if (d == 0) {
        return -E_NOENT;
    }
    if (d->type != FS_TYPE_DIR) {
        return -E_NOTDIR;
    }
    de = dir_find(d, name);
    if (de == 0) {
        return -E_NOENT;
    }
    *ino = de->ino;
    return 0;
}

static int tfs_read(uint32_t ino, uint32_t off, void *buf, uint32_t n)
{
    tfs_inode_t *node = inode_get(ino);
    uint8_t *out = buf;
    uint32_t done = 0;

    if (node == 0) {
        return -E_NOENT;
    }
    if (node->type != FS_TYPE_FILE) {
        return -E_ISDIR;
    }
    if (off >= node->size) {
        return 0;
    }
    if (n > node->size - off) {
        n = node->size - off;
    }
    while (done < n) {
        uint32_t pos = off + done;
        uint32_t in_block = pos % TFS_BLOCK_SIZE;
        uint32_t chunk = TFS_BLOCK_SIZE - in_block;

        if (chunk > n - done) {
            chunk = n - done;
        }
        mem_copy(out + done, block_ptr(node->block[pos / TFS_BLOCK_SIZE]) + in_block, chunk);
        done += chunk;
    }
    return (int)done;
}

/*
 * off dosyanin sonundan ilerideyse aradaki bosluk sifirla dolar (bloklari
 * ayrilir). Dosya TFS_MAX_FILE'i asamaz: sigan kadari yazilir, hic sigmiyorsa
 * -E_FBIG. Disk dolarsa sigan kadari yazilir, hic yazilamadiysa -E_NOSPC.
 */
static int tfs_write(uint32_t ino, uint32_t off, const void *buf, uint32_t n)
{
    tfs_inode_t *node = inode_get(ino);
    const uint8_t *in = buf;
    uint32_t done = 0;

    if (node == 0) {
        return -E_NOENT;
    }
    if (node->type != FS_TYPE_FILE) {
        return -E_ISDIR;
    }
    if (n == 0) {
        return 0;
    }
    if (off >= TFS_MAX_FILE) {
        return -E_FBIG;
    }
    if (n > TFS_MAX_FILE - off) {
        n = TFS_MAX_FILE - off;
    }
    while (done < n) {
        uint32_t pos = off + done;
        uint32_t in_block = pos % TFS_BLOCK_SIZE;
        uint32_t chunk = TFS_BLOCK_SIZE - in_block;

        if (chunk > n - done) {
            chunk = n - done;
        }
        if (!inode_grow(node, pos + chunk)) {
            break;                      /* disk doldu */
        }
        mem_copy(block_ptr(node->block[pos / TFS_BLOCK_SIZE]) + in_block, in + done, chunk);
        done += chunk;
        if (pos + chunk > node->size) {
            node->size = pos + chunk;
        }
    }
    inode_trim(node);                   /* yarim kalan buyutmenin bloklarini geri ver */
    generation++;
    return done == 0 ? -E_NOSPC : (int)done;
}

static int tfs_truncate(uint32_t ino)
{
    tfs_inode_t *node = inode_get(ino);

    if (node == 0) {
        return -E_NOENT;
    }
    if (node->type != FS_TYPE_FILE) {
        return -E_ISDIR;
    }
    node->size = 0;
    inode_trim(node);
    generation++;
    return 0;
}

/* Yeni inode + klasor girdisi. type: FS_TYPE_FILE ya da FS_TYPE_DIR. */
static int make_node(uint32_t dir, const char *name, uint32_t type, uint32_t *ino_out)
{
    tfs_inode_t *d = inode_get(dir);
    tfs_inode_t *node;
    int ino;
    int r;

    if (d == 0) {
        return -E_NOENT;
    }
    if (d->type != FS_TYPE_DIR) {
        return -E_NOTDIR;
    }
    if (!name_ok(name)) {
        return -E_INVAL;
    }
    if (dir_find(d, name) != 0) {
        return -E_EXIST;
    }
    ino = inode_alloc(type);
    if (ino < 0) {
        return ino;
    }
    node = inode_ptr((uint32_t)ino);
    r = (type == FS_TYPE_DIR) ? dir_init(node, (uint32_t)ino, dir) : 0;
    if (r == 0) {
        r = dir_add(d, name, (uint32_t)ino);
    }
    if (r < 0) {
        inode_free(node);               /* yarim kalani geri al */
        return r;
    }
    generation++;
    if (ino_out != 0) {
        *ino_out = (uint32_t)ino;
    }
    return 0;
}

static int tfs_create(uint32_t dir, const char *name, uint32_t *ino)
{
    return make_node(dir, name, FS_TYPE_FILE, ino);
}

static int tfs_mkdir(uint32_t dir, const char *name)
{
    return make_node(dir, name, FS_TYPE_DIR, 0);
}

static int tfs_unlink(uint32_t dir, const char *name)
{
    tfs_inode_t *d = inode_get(dir);
    tfs_inode_t *node;
    tfs_dirent_t *de;

    if (d == 0) {
        return -E_NOENT;
    }
    if (d->type != FS_TYPE_DIR) {
        return -E_NOTDIR;
    }
    if (!name_ok(name)) {
        return -E_INVAL;                /* "." ve ".." silinemez */
    }
    de = dir_find(d, name);
    if (de == 0) {
        return -E_NOENT;
    }
    node = inode_ptr(de->ino);
    if (node->type == FS_TYPE_DIR && !dir_is_empty(node)) {
        return -E_NOTEMPTY;
    }
    inode_free(node);
    dir_remove(d, de);
    generation++;
    return 0;
}

/* Hedef varsa -E_EXIST (uzerine yazilmaz). Klasor tasinirsa ".." guncellenir.
 * Bir klasorun kendi alt klasorune tasinmasini VFS engeller. */
static int tfs_rename(uint32_t old_dir, const char *old_name, uint32_t new_dir, const char *new_name)
{
    tfs_inode_t *od = inode_get(old_dir);
    tfs_inode_t *nd = inode_get(new_dir);
    tfs_inode_t *node;
    tfs_dirent_t *de;
    uint32_t ino;
    int r;

    if (od == 0 || nd == 0) {
        return -E_NOENT;
    }
    if (od->type != FS_TYPE_DIR || nd->type != FS_TYPE_DIR) {
        return -E_NOTDIR;
    }
    if (!name_ok(old_name) || !name_ok(new_name)) {
        return -E_INVAL;
    }
    de = dir_find(od, old_name);
    if (de == 0) {
        return -E_NOENT;
    }
    if (old_dir == new_dir && name_eq(old_name, new_name)) {
        return 0;
    }
    if (dir_find(nd, new_name) != 0) {
        return -E_EXIST;
    }
    ino = de->ino;
    r = dir_add(nd, new_name, ino);     /* once yeni ad: basarisiz olursa eskisi durur */
    if (r < 0) {
        return r;
    }
    dir_remove(od, dir_find(od, old_name));     /* dir_add ayni klasorde girdileri kaydirmaz ama yeniden bul */
    node = inode_ptr(ino);
    if (node->type == FS_TYPE_DIR && old_dir != new_dir) {
        dirent_at(node, DIRENT_SIZE)->ino = (uint16_t)new_dir;  /* ".." */
    }
    generation++;
    return 0;
}

/* "." ve ".." listelenmez (devfs ve procfs ile ayni gorunum). */
static int tfs_readdir(uint32_t dir, uint32_t index, struct sys_dirent *ent)
{
    tfs_inode_t *d = inode_get(dir);

    if (d == 0) {
        return -E_NOENT;
    }
    if (d->type != FS_TYPE_DIR) {
        return -E_NOTDIR;
    }
    for (uint32_t off = DIR_HEADER; off < d->size; off += DIRENT_SIZE) {
        tfs_dirent_t *de = dirent_at(d, off);
        uint32_t k = 0;

        if (de->name[0] == '\0') {
            continue;
        }
        if (index > 0) {
            index--;
            continue;
        }
        ent->type = (uint8_t)inode_ptr(de->ino)->type;
        while ((ent->name[k] = de->name[k]) != '\0') {
            k++;
        }
        return 0;
    }
    return -E_NOENT;
}

static int tfs_stat(uint32_t ino, struct sys_stat *st)
{
    tfs_inode_t *node = inode_get(ino);

    if (node == 0) {
        return -E_NOENT;
    }
    st->type = (uint8_t)node->type;
    st->size = node->type == FS_TYPE_FILE ? node->size : 0;
    return 0;
}

const vfs_ops_t termfs_ops = {
    .lookup = tfs_lookup, .read = tfs_read, .write = tfs_write, .truncate = tfs_truncate,
    .readdir = tfs_readdir, .stat = tfs_stat,
    .create = tfs_create, .mkdir = tfs_mkdir, .unlink = tfs_unlink, .rename = tfs_rename,
};

/* ---- ilk acilis icerigi ---- */

static int put_file(uint32_t dir, const char *name, const char *text)
{
    uint32_t ino;
    uint32_t len = 0;
    int r = tfs_create(dir, name, &ino);

    if (r < 0) {
        return r;
    }
    while (text[len] != '\0') {
        len++;
    }
    r = tfs_write(ino, 0, text, len);
    return r == (int)len ? 0 : -E_NOSPC;
}

int termfs_make_defaults(void)
{
    uint32_t etc;
    uint32_t home;
    int r;

    /* /dev ve /proc bos klasorlerdir: devfs ve procfs bunlarin "ustune" mount edilir */
    if ((r = tfs_mkdir(TFS_ROOT_INO, "dev")) < 0 || (r = tfs_mkdir(TFS_ROOT_INO, "proc")) < 0 ||
        (r = tfs_mkdir(TFS_ROOT_INO, "etc")) < 0 || (r = tfs_mkdir(TFS_ROOT_INO, "home")) < 0 ||
        (r = tfs_lookup(TFS_ROOT_INO, "etc", &etc)) < 0 ||
        (r = tfs_lookup(TFS_ROOT_INO, "home", &home)) < 0) {
        return r;
    }
    if ((r = put_file(etc, "rc",
                      "# /etc/rc - acilis betigi: shell her acilista bu dosyayi calistirir\n"
                      "cat /etc/motd\n")) < 0 ||
        (r = put_file(etc, "motd",
                      "TermOS'a hos geldin!\n"
                      "STM32F407 + FPGA metin GPU'su uzerinde calisan mini isletim sistemi.\n"
                      "Komutlar icin help yaz.\n")) < 0 ||
        (r = put_file(home, "readme.txt",
                      "Bu dosya TermFS'te duruyor: RAM'deki 48 KB'lik disk goruntusunde.\n"
                      "Dene: cat readme.txt, echo merhaba > a.txt, ls -l, rm a.txt\n"
                      "Degisiklikler 30 sn sonra (ya da sync komutuyla) flash'a kaydedilir.\n")) < 0) {
        return r;
    }
    return 0;
}

/* ---- tutarlilik denetimi ---- */

#define REQUIRE(cond) do { if (!(cond)) { return __LINE__; } } while (0)

int termfs_check(void)
{
    static uint8_t  seen[TFS_BLOCKS];   /* blogu kac inode gosteriyor */
    static uint8_t  refs[TFS_INODES];   /* inode'u kac klasor girdisi gosteriyor */
    static uint16_t parent[TFS_INODES]; /* inode'u gosteren klasor */
    const tfs_super_t *sb = (const tfs_super_t *)(void *)img;

    REQUIRE(img != 0);
    REQUIRE(sb->magic[0] == 'T' && sb->magic[1] == 'M' && sb->magic[2] == 'F' && sb->magic[3] == 'S');
    REQUIRE(sb->version == TFS_VERSION && sb->blocks == TFS_BLOCKS && sb->inodes == TFS_INODES);
    REQUIRE(inode_ptr(TFS_ROOT_INO)->type == FS_TYPE_DIR);
    mem_zero(seen, sizeof seen);
    mem_zero(refs, sizeof refs);
    for (uint32_t b = 0; b < TFS_DATA_START; b++) {
        seen[b] = 1;
    }

    for (uint32_t i = 0; i < TFS_INODES; i++) {
        tfs_inode_t *node = inode_ptr(i);

        if (node->type == TFS_FREE) {
            continue;
        }
        REQUIRE(node->type == FS_TYPE_FILE || node->type == FS_TYPE_DIR);
        REQUIRE(node->size <= TFS_MAX_FILE);
        for (uint32_t k = 0; k < TFS_DIRECT; k++) {
            uint32_t b = node->block[k];

            if (k < blocks_for(node->size)) {
                REQUIRE(b >= TFS_DATA_START && b < TFS_BLOCKS);
                REQUIRE(seen[b] == 0);          /* bir blok tek inode'a aittir */
                seen[b] = 1;
            } else {
                REQUIRE(b == 0);
            }
        }
        if (node->type == FS_TYPE_FILE && node->size % TFS_BLOCK_SIZE != 0) {
            const uint8_t *last = block_ptr(node->block[node->size / TFS_BLOCK_SIZE]);

            for (uint32_t k = node->size % TFS_BLOCK_SIZE; k < TFS_BLOCK_SIZE; k++) {
                REQUIRE(last[k] == 0);          /* boyutun otesi sifir */
            }
        }
    }
    for (uint32_t b = 0; b < TFS_BLOCKS; b++) {
        REQUIRE(bit_get(b) == seen[b]);         /* bitmap = gercek kullanim */
    }

    for (uint32_t i = 0; i < TFS_INODES; i++) {
        tfs_inode_t *dir = inode_ptr(i);

        if (dir->type != FS_TYPE_DIR) {
            continue;
        }
        REQUIRE(dir->size >= DIR_HEADER && dir->size % DIRENT_SIZE == 0);
        REQUIRE(name_eq(dirent_at(dir, 0)->name, ".") && dirent_at(dir, 0)->ino == i);
        REQUIRE(name_eq(dirent_at(dir, DIRENT_SIZE)->name, ".."));
        REQUIRE(dir->size == DIR_HEADER || dirent_at(dir, dir->size - DIRENT_SIZE)->name[0] != '\0');
        for (uint32_t off = DIR_HEADER; off < dir->size; off += DIRENT_SIZE) {
            tfs_dirent_t *de = dirent_at(dir, off);

            if (de->name[0] == '\0') {
                continue;
            }
            REQUIRE(de->name[FS_NAME_MAX] == '\0' && name_ok(de->name));
            REQUIRE(de->ino < TFS_INODES && de->ino != TFS_ROOT_INO);
            REQUIRE(inode_ptr(de->ino)->type != TFS_FREE);
            REQUIRE(refs[de->ino] == 0);        /* hard link yok */
            refs[de->ino] = 1;
            parent[de->ino] = (uint16_t)i;
            for (uint32_t o2 = off + DIRENT_SIZE; o2 < dir->size; o2 += DIRENT_SIZE) {
                REQUIRE(!name_eq(de->name, dirent_at(dir, o2)->name));  /* ayni ad iki kez olmaz */
            }
        }
    }
    REQUIRE(dirent_at(inode_ptr(TFS_ROOT_INO), DIRENT_SIZE)->ino == TFS_ROOT_INO);
    for (uint32_t i = 1; i < TFS_INODES; i++) {
        tfs_inode_t *node = inode_ptr(i);

        REQUIRE(refs[i] == (node->type == TFS_FREE ? 0 : 1));   /* sahipsiz ya da olu inode yok */
        if (node->type == FS_TYPE_DIR) {
            REQUIRE(dirent_at(node, DIRENT_SIZE)->ino == parent[i]);    /* ".." dogru yeri gosterir */
        }
    }
    return 0;
}
