/*
 * vfs.c — sanal dosya sistemi cekirdegi (bkz. vfs.h)
 *
 * Bu dosya donanima ve cekirdege dokunmaz (gorev numarasi arguman olarak
 * gelir); bu yuzden PC'de sahte bir dosya sistemiyle sinanir (tests/test_vfs.c).
 *
 * Kok ("/") icin kucuk bir yerlesik dosya sistemi vardir: icinde dosya yoktur,
 * "ls /" mount edilmis dosya sistemlerini listeler. Kartta vfs_mount_root ile
 * yerini TermFS alir (orada /dev ve /proc TermFS'teki bos klasorlerdir, devfs
 * ve procfs onlarin ustune mount edilir); yerlesik kok testlerde kullanilir.
 */
#include "vfs.h"

typedef struct {
    const vfs_ops_t *ops;       /* 0 = bos yuva */
    uint32_t root;
    char     prefix[FS_NAME_MAX + 2];   /* "/dev"; kok icin "/" */
    uint8_t  len;
} mount_t;

typedef struct {
    const vfs_ops_t *ops;       /* 0 = kapali */
    uint32_t ino;
    uint32_t offset;
    uint16_t flags;
    uint8_t  type;              /* FS_TYPE_* (acilirken stat'tan) */
} file_t;

typedef struct {
    file_t fd[FS_FD_MAX];
    char   cwd[FS_PATH_MAX];
} task_fs_t;

static mount_t   mounts[VFS_MOUNT_MAX];
static task_fs_t tasks[VFS_TASK_MAX];

/* ---- kucuk yazi yardimcilari (libc yok) ---- */
static uint32_t str_len(const char *s)
{
    uint32_t n = 0;

    while (s[n] != '\0') {
        n++;
    }
    return n;
}

static int str_eq(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static void str_copy(char *dst, const char *src)
{
    while ((*dst++ = *src++) != '\0') {
    }
}

/* ---- yerlesik kok dosya sistemi ---- */
#define ROOT_INO 0

static int root_lookup(uint32_t dir, const char *name, uint32_t *ino)
{
    (void)dir;
    (void)name;
    (void)ino;
    return -E_NOENT;            /* mount noktalari buraya gelmeden cozulur */
}

static int root_readdir(uint32_t dir, uint32_t index, struct sys_dirent *ent)
{
    (void)dir;
    for (uint32_t i = 0; i < VFS_MOUNT_MAX; i++) {
        if (mounts[i].ops == 0 || mounts[i].len <= 1) {
            continue;           /* bos yuva ya da kokun kendisi */
        }
        if (index == 0) {
            ent->type = FS_TYPE_DIR;
            str_copy(ent->name, mounts[i].prefix + 1);
            return 0;
        }
        index--;
    }
    return -E_NOENT;
}

static int root_stat(uint32_t ino, struct sys_stat *st)
{
    (void)ino;
    st->type = FS_TYPE_DIR;
    st->size = 0;
    return 0;
}

static const vfs_ops_t root_ops = {
    .lookup = root_lookup, .readdir = root_readdir, .stat = root_stat,
};

/* ---- yol sadelestirme ---- */

/*
 * path mutlaksa ("/" ile basliyorsa) oldugu gibi, degilse cwd'nin sonuna
 * eklenmis gibi islenir. "." atilir, ".." bir ust klasore cikar (kokun ustu
 * yine koktur), art arda ve sondaki "/" isaretleri yok sayilir.
 * Sonuc her zaman "/" ile baslar ve (kok disinda) "/" ile bitmez.
 */
int vfs_normalize(const char *cwd, const char *path, char *out)
{
    uint32_t len = 0;           /* out'un o anki boyu (sondaki 0 haric) */
    const char *parts[2];

    if (path[0] == '\0') {
        return -E_NOENT;
    }
    parts[0] = (path[0] == '/') ? "" : cwd;
    parts[1] = path;

    for (uint32_t p = 0; p < 2; p++) {
        const char *s = parts[p];

        while (*s != '\0') {
            uint32_t n = 0;

            while (*s == '/') {
                s++;
            }
            while (s[n] != '\0' && s[n] != '/') {
                n++;
            }
            if (n == 0) {
                break;
            }
            if (n == 1 && s[0] == '.') {
                /* oldugu yerde kal */
            } else if (n == 2 && s[0] == '.' && s[1] == '.') {
                while (len > 0 && out[--len] != '/') {
                }               /* son bileseni at */
            } else {
                if (n > FS_NAME_MAX) {
                    return -E_NAMETOOLONG;
                }
                if (len + 1 + n >= FS_PATH_MAX) {
                    return -E_NAMETOOLONG;
                }
                out[len++] = '/';
                for (uint32_t i = 0; i < n; i++) {
                    out[len++] = s[i];
                }
            }
            s += n;
        }
    }
    if (len == 0) {
        out[len++] = '/';
    }
    out[len] = '\0';
    return 0;
}

/* ---- mount tablosu ve yol cozumleme ---- */

void vfs_init(void)
{
    for (uint32_t i = 0; i < VFS_MOUNT_MAX; i++) {
        mounts[i].ops = 0;
    }
    mounts[0].ops = &root_ops;
    mounts[0].root = ROOT_INO;
    mounts[0].prefix[0] = '/';
    mounts[0].prefix[1] = '\0';
    mounts[0].len = 1;
    for (uint32_t t = 0; t < VFS_TASK_MAX; t++) {
        vfs_task_reset(t, 0);
    }
}

int vfs_mount_root(const vfs_ops_t *ops, uint32_t root_ino)
{
    if (ops == 0 || ops->lookup == 0 || ops->stat == 0) {
        return -E_INVAL;
    }
    mounts[0].ops = ops;
    mounts[0].root = root_ino;
    return 0;
}

int vfs_mount(const char *prefix, const vfs_ops_t *ops, uint32_t root_ino)
{
    uint32_t len = str_len(prefix);

    if (prefix[0] != '/' || len < 2 || len > FS_NAME_MAX + 1 || ops == 0) {
        return -E_INVAL;
    }
    for (uint32_t i = 1; i < len; i++) {
        if (prefix[i] == '/') {
            return -E_INVAL;    /* yalnizca kokun hemen altina mount edilir */
        }
    }
    for (uint32_t i = 0; i < VFS_MOUNT_MAX; i++) {
        if (mounts[i].ops != 0 && str_eq(mounts[i].prefix, prefix)) {
            return -E_INVAL;    /* ayni yere iki kez mount edilmez */
        }
    }
    for (uint32_t i = 0; i < VFS_MOUNT_MAX; i++) {
        if (mounts[i].ops == 0) {
            mounts[i].ops = ops;
            mounts[i].root = root_ino;
            str_copy(mounts[i].prefix, prefix);
            mounts[i].len = (uint8_t)len;
            return 0;
        }
    }
    return -E_NOMEM;
}

/* Sade mutlak yolu cozer: once en uzun onekle eslesen mount, sonra kalan adlar. */
static int resolve_abs(const char *abs, const vfs_ops_t **ops_out, uint32_t *ino_out)
{
    const mount_t *m = &mounts[0];
    const char *rest = abs + 1;         /* kokten sonrasi */
    uint32_t ino;

    for (uint32_t i = 1; i < VFS_MOUNT_MAX; i++) {
        const mount_t *c = &mounts[i];

        if (c->ops == 0) {
            continue;
        }
        /* "/dev" oneki "/dev" ve "/dev/x" ile eslesir, "/device" ile eslesmez */
        uint32_t k = 0;

        while (k < c->len && abs[k] == c->prefix[k]) {
            k++;
        }
        if (k == c->len && (abs[k] == '\0' || abs[k] == '/')) {
            m = c;
            rest = abs + k + (abs[k] == '/' ? 1 : 0);
            break;                      /* onekler tek duzeyli: ilk eslesen en uzunudur */
        }
    }

    ino = m->root;
    while (*rest != '\0') {
        char name[FS_NAME_MAX + 1];
        uint32_t n = 0;
        struct sys_stat st;
        int r;

        while (rest[n] != '\0' && rest[n] != '/') {
            name[n] = rest[n];
            n++;
        }
        name[n] = '\0';
        r = m->ops->stat(ino, &st);     /* yolun ortasindaki her sey klasor olmali */
        if (r < 0) {
            return r;
        }
        if (st.type != FS_TYPE_DIR) {
            return -E_NOTDIR;
        }
        r = m->ops->lookup(ino, name, &ino);
        if (r < 0) {
            return r;
        }
        rest += n + (rest[n] == '/' ? 1 : 0);
    }
    *ops_out = m->ops;
    *ino_out = ino;
    return 0;
}

static int resolve(uint32_t task, const char *path, const vfs_ops_t **ops, uint32_t *ino, char *abs)
{
    int r = vfs_normalize(tasks[task].cwd, path, abs);

    if (r < 0) {
        return r;
    }
    return resolve_abs(abs, ops, ino);
}

static int is_mount_point(const char *abs)
{
    for (uint32_t i = 1; i < VFS_MOUNT_MAX; i++) {
        if (mounts[i].ops != 0 && str_eq(mounts[i].prefix, abs)) {
            return 1;
        }
    }
    return 0;
}

/*
 * Olusturma / silme / tasima icin: yolun SON bileseni haric kismini cozer.
 * "/home/a.txt" -> dir = /home klasoru, name = "a.txt". Son bilesenin var
 * olmasi gerekmez. Kok ve mount noktalari bu islemlerin hedefi olamaz (-E_BUSY).
 */
static int resolve_parent(uint32_t task, const char *path, const vfs_ops_t **ops, uint32_t *dir,
                          char *name, char *abs)
{
    struct sys_stat st;
    uint32_t cut = 0;
    uint32_t k = 0;
    int r = vfs_normalize(tasks[task].cwd, path, abs);

    if (r < 0) {
        return r;
    }
    if (abs[1] == '\0' || is_mount_point(abs)) {
        return -E_BUSY;
    }
    for (uint32_t i = 0; abs[i] != '\0'; i++) {
        if (abs[i] == '/') {
            cut = i;                    /* son '/' */
        }
    }
    while ((name[k] = abs[cut + 1 + k]) != '\0') {
        k++;
    }
    if (cut == 0) {
        r = resolve_abs("/", ops, dir);
    } else {
        abs[cut] = '\0';                /* gecici olarak ust klasorun yolu */
        r = resolve_abs(abs, ops, dir);
        abs[cut] = '/';
    }
    if (r < 0) {
        return r;
    }
    r = (*ops)->stat(*dir, &st);
    if (r < 0) {
        return r;
    }
    return st.type == FS_TYPE_DIR ? 0 : -E_NOTDIR;
}

/* Bu dosya herhangi bir gorevde acik mi? */
static int is_open(const vfs_ops_t *ops, uint32_t ino)
{
    for (uint32_t t = 0; t < VFS_TASK_MAX; t++) {
        for (uint32_t i = 0; i < FS_FD_MAX; i++) {
            if (tasks[t].fd[i].ops == ops && tasks[t].fd[i].ino == ino) {
                return 1;
            }
        }
    }
    return 0;
}

/* ---- gorev tablolari ---- */

void vfs_task_reset(uint32_t task, const char *console_path)
{
    task_fs_t *t;

    if (task >= VFS_TASK_MAX) {
        return;
    }
    t = &tasks[task];
    for (uint32_t i = 0; i < FS_FD_MAX; i++) {
        if (t->fd[i].ops != 0 && t->fd[i].ops->close != 0) {
            t->fd[i].ops->close(t->fd[i].ino, task);    /* acik kalan aygiti birak */
        }
        t->fd[i].ops = 0;
    }
    t->cwd[0] = '/';
    t->cwd[1] = '\0';
    if (console_path != 0) {
        (void)vfs_open(task, console_path, O_RDWR);     /* fd 0: stdin */
        (void)vfs_open(task, console_path, O_RDWR);     /* fd 1: stdout */
        (void)vfs_open(task, console_path, O_RDWR);     /* fd 2: stderr */
    }
}

static file_t *get_file(uint32_t task, int fd)
{
    if (task >= VFS_TASK_MAX || fd < 0 || fd >= FS_FD_MAX || tasks[task].fd[fd].ops == 0) {
        return 0;
    }
    return &tasks[task].fd[fd];
}

int vfs_open(uint32_t task, const char *path, uint32_t flags)
{
    char abs[FS_PATH_MAX];
    const vfs_ops_t *ops;
    struct sys_stat st;
    uint32_t ino;
    uint32_t acc = flags & O_ACCMODE;
    int r;

    if (task >= VFS_TASK_MAX || acc == O_ACCMODE) {
        return -E_INVAL;
    }
    r = resolve(task, path, &ops, &ino, abs);
    if (r == -E_NOENT && (flags & O_CREAT) != 0) {
        char     name[FS_NAME_MAX + 1];
        uint32_t dir;
        int      fd = 0;

        while (fd < FS_FD_MAX && tasks[task].fd[fd].ops != 0) {
            fd++;
        }
        if (fd == FS_FD_MAX) {
            return -E_MFILE;    /* fd yoksa dosyayi hic olusturma */
        }
        r = resolve_parent(task, path, &ops, &dir, name, abs);
        if (r < 0) {
            return r;           /* aradaki bir klasor yok: -E_NOENT */
        }
        if (ops->create == 0) {
            return -E_ROFS;
        }
        r = ops->create(dir, name, &ino);
    }
    if (r < 0) {
        return r;
    }
    r = ops->stat(ino, &st);
    if (r < 0) {
        return r;
    }
    if (st.type == FS_TYPE_DIR && acc != O_RDONLY) {
        return -E_ISDIR;        /* klasor yalnizca okumak (listelemek) icin acilir */
    }
    if (acc != O_RDONLY && ops->write == 0) {
        return -E_ROFS;
    }
    for (int fd = 0; fd < FS_FD_MAX; fd++) {
        file_t *f = &tasks[task].fd[fd];

        if (f->ops != 0) {
            continue;
        }
        if ((flags & O_TRUNC) != 0 && acc != O_RDONLY && st.type == FS_TYPE_FILE &&
            ops->truncate != 0) {
            r = ops->truncate(ino);
            if (r < 0) {
                return r;
            }
        }
        if (ops->open != 0) {
            r = ops->open(ino, task);
            if (r < 0) {
                return r;       /* aygit acilmayi reddetti (or. /dev/gfx zaten acik) */
            }
        }
        f->ops = ops;
        f->ino = ino;
        f->offset = 0;
        f->flags = (uint16_t)flags;
        f->type = st.type;
        return fd;              /* bos olan en kucuk numara */
    }
    return -E_MFILE;
}

int vfs_close(uint32_t task, int fd)
{
    file_t *f = get_file(task, fd);

    if (f == 0) {
        return -E_BADF;
    }
    if (f->ops->close != 0) {
        f->ops->close(f->ino, task);
    }
    f->ops = 0;
    return 0;
}

int vfs_read(uint32_t task, int fd, void *buf, uint32_t n)
{
    file_t *f = get_file(task, fd);
    int r;

    if (f == 0 || (f->flags & O_ACCMODE) == O_WRONLY) {
        return -E_BADF;
    }
    if (f->type == FS_TYPE_DIR) {
        return -E_ISDIR;
    }
    if (f->ops->read == 0) {
        return -E_ACCES;
    }
    if (n == 0) {
        return 0;
    }
    r = f->ops->read(f->ino, f->offset, buf, n);
    if (r > 0 && f->type != FS_TYPE_DEV) {
        f->offset += (uint32_t)r;
    }
    return r;
}

int vfs_write(uint32_t task, int fd, const void *buf, uint32_t n)
{
    file_t *f = get_file(task, fd);
    int r;

    if (f == 0 || (f->flags & O_ACCMODE) == O_RDONLY) {
        return -E_BADF;
    }
    if (f->ops->write == 0) {
        return -E_ROFS;
    }
    if (n == 0) {
        return 0;
    }
    if ((f->flags & O_APPEND) != 0 && f->type == FS_TYPE_FILE) {
        struct sys_stat st;

        r = f->ops->stat(f->ino, &st);
        if (r < 0) {
            return r;
        }
        f->offset = st.size;
    }
    r = f->ops->write(f->ino, f->offset, buf, n);
    if (r > 0 && f->type != FS_TYPE_DEV) {
        f->offset += (uint32_t)r;
    }
    return r;
}

int vfs_lseek(uint32_t task, int fd, int32_t off, uint32_t whence)
{
    file_t *f = get_file(task, fd);
    struct sys_stat st;
    int64_t pos;
    int r;

    if (f == 0) {
        return -E_BADF;
    }
    if (f->type != FS_TYPE_FILE) {
        return -E_INVAL;        /* aygit ve klasorde konum yoktur */
    }
    switch (whence) {
    case SEEK_SET:
        pos = off;
        break;
    case SEEK_CUR:
        pos = (int64_t)f->offset + off;
        break;
    case SEEK_END:
        r = f->ops->stat(f->ino, &st);
        if (r < 0) {
            return r;
        }
        pos = (int64_t)st.size + off;
        break;
    default:
        return -E_INVAL;
    }
    if (pos < 0 || pos > INT32_MAX) {
        return -E_INVAL;
    }
    f->offset = (uint32_t)pos;
    return (int)pos;
}

int vfs_readdir(uint32_t task, int fd, struct sys_dirent *ent)
{
    file_t *f = get_file(task, fd);
    int r;

    if (f == 0) {
        return -E_BADF;
    }
    if (f->type != FS_TYPE_DIR || f->ops->readdir == 0) {
        return -E_NOTDIR;
    }
    r = f->ops->readdir(f->ino, f->offset, ent);
    if (r == -E_NOENT) {
        return 0;               /* klasorun sonu */
    }
    if (r < 0) {
        return r;
    }
    f->offset++;                /* klasorde konum = siradaki girdinin numarasi */
    return 1;
}

int vfs_stat(uint32_t task, const char *path, struct sys_stat *st)
{
    char abs[FS_PATH_MAX];
    const vfs_ops_t *ops;
    uint32_t ino;
    int r;

    if (task >= VFS_TASK_MAX) {
        return -E_INVAL;
    }
    r = resolve(task, path, &ops, &ino, abs);
    if (r < 0) {
        return r;
    }
    return ops->stat(ino, st);
}

int vfs_fd_type(uint32_t task, int fd)
{
    file_t *f = get_file(task, fd);

    return f == 0 ? -E_BADF : (int)f->type;
}

int vfs_poll(uint32_t task, int fd, uint32_t timeout_ms)
{
    file_t *f = get_file(task, fd);

    if (f == 0) {
        return -E_BADF;
    }
    if (f->type != FS_TYPE_DEV || f->ops->poll == 0) {
        return 1;                       /* dosya ve klasor okumasi hic bekletmez */
    }
    return f->ops->poll(f->ino, timeout_ms);
}

int vfs_mkdir(uint32_t task, const char *path)
{
    char abs[FS_PATH_MAX];
    char name[FS_NAME_MAX + 1];
    const vfs_ops_t *ops;
    uint32_t dir;
    int r;

    if (task >= VFS_TASK_MAX) {
        return -E_INVAL;
    }
    r = resolve_parent(task, path, &ops, &dir, name, abs);
    if (r < 0) {
        return r == -E_BUSY ? -E_EXIST : r;     /* kok ve mount noktalari zaten var */
    }
    return ops->mkdir == 0 ? -E_ROFS : ops->mkdir(dir, name);
}

int vfs_unlink(uint32_t task, const char *path)
{
    char abs[FS_PATH_MAX];
    char name[FS_NAME_MAX + 1];
    const vfs_ops_t *ops;
    uint32_t dir;
    uint32_t ino;
    int r;

    if (task >= VFS_TASK_MAX) {
        return -E_INVAL;
    }
    r = resolve_parent(task, path, &ops, &dir, name, abs);
    if (r < 0) {
        return r;
    }
    if (ops->unlink == 0) {
        return -E_ROFS;
    }
    r = ops->lookup(dir, name, &ino);
    if (r < 0) {
        return r;
    }
    if (is_open(ops, ino)) {
        return -E_BUSY;         /* inode bosalirsa acik fd baska bir dosyayi gosterirdi */
    }
    return ops->unlink(dir, name);
}

int vfs_rename(uint32_t task, const char *old_path, const char *new_path)
{
    char old_abs[FS_PATH_MAX];
    char new_abs[FS_PATH_MAX];
    char old_name[FS_NAME_MAX + 1];
    char new_name[FS_NAME_MAX + 1];
    const vfs_ops_t *old_ops;
    const vfs_ops_t *new_ops;
    uint32_t old_dir;
    uint32_t new_dir;
    uint32_t k = 0;
    int r;

    if (task >= VFS_TASK_MAX) {
        return -E_INVAL;
    }
    r = resolve_parent(task, old_path, &old_ops, &old_dir, old_name, old_abs);
    if (r < 0) {
        return r;
    }
    r = resolve_parent(task, new_path, &new_ops, &new_dir, new_name, new_abs);
    if (r < 0) {
        return r;
    }
    if (old_ops != new_ops) {
        return -E_XDEV;
    }
    if (old_ops->rename == 0) {
        return -E_ROFS;
    }
    while (old_abs[k] != '\0' && old_abs[k] == new_abs[k]) {
        k++;
    }
    if (old_abs[k] == '\0' && new_abs[k] == '/') {
        return -E_INVAL;        /* klasor kendi icine tasinamaz: /a -> /a/b/c */
    }
    return old_ops->rename(old_dir, old_name, new_dir, new_name);
}

int vfs_chdir(uint32_t task, const char *path)
{
    char abs[FS_PATH_MAX];
    const vfs_ops_t *ops;
    struct sys_stat st;
    uint32_t ino;
    int r;

    if (task >= VFS_TASK_MAX) {
        return -E_INVAL;
    }
    r = resolve(task, path, &ops, &ino, abs);
    if (r < 0) {
        return r;
    }
    r = ops->stat(ino, &st);
    if (r < 0) {
        return r;
    }
    if (st.type != FS_TYPE_DIR) {
        return -E_NOTDIR;
    }
    str_copy(tasks[task].cwd, abs);
    return 0;
}

int vfs_getcwd(uint32_t task, char *buf, uint32_t n)
{
    uint32_t len;

    if (task >= VFS_TASK_MAX) {
        return -E_INVAL;
    }
    len = str_len(tasks[task].cwd);
    if (n < len + 1) {
        return -E_INVAL;        /* tampon kucuk */
    }
    str_copy(buf, tasks[task].cwd);
    return (int)len;
}
