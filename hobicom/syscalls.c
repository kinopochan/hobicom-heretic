/* syscalls.c -- newlib を ほびこん の IOCS につなぐ (DOOM の中だけで持つ。SDK には入れていない)
 *
 * newlib (sh-elf-gcc に付いている m2 用の libc) が OS に頼る関数の実体。
 *   メモリ   _sbrk     : _end (doom.ld) から hw_mem_user_end() まで。末尾 1MB は起動 ROM の RAM
 *   ファイル _open / _read / _write / _lseek / _close / _fstat / _unlink / mkdir
 *            : IOCS の FS 呼び出し (位置と大きさを渡す形) に、fd ごとの位置を覚えて渡す。
 *              パスは先頭 '/' の 8.3 名 (iocs.h)。"./" を取って '/' を足す
 *   出力     fd 1 / 2 : UART1 (0x0200_00A0) と、テキスト面 (IOCS_PUTC) の両方へ
 *   時刻     _gettimeofday / _times : 1ms タイマー (IOCS_GETTICK)
 *   終わり   _exit : 「EXIT」を出して止まる
 */
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/times.h>
#include <stdint.h>
#include "iocs.h"
#include "hwmap.h"

#undef errno
extern int errno;

/* ---- メモリ ---- */
extern char _end[];
static char *heap_top;

void *_sbrk(ptrdiff_t incr)
{
    char *prev;
    if (!heap_top) heap_top = _end;
    if (heap_top + incr > (char *)hw_mem_user_end()) {
        errno = ENOMEM;
        return (void *)-1;
    }
    prev = heap_top;
    heap_top += incr;
    return prev;
}

/* ---- 出力 (fd 1 / 2) ---- */
static void con_putc(char c)
{
    unsigned int t = 0;
    while (!(UART_STATUS & 1u) && ++t < 100000u) { }   /* tx_ready を待つ (つながっていなくても止まらない) */
    UART_DATA = (unsigned char)c;
    iocs_putc((unsigned char)c);
}

/* ---- ファイル ---- */
#define MAXFD     16
#define PATH_MAX_ 64
static struct {
    int      used;
    int      wr;                  /* 書き込みで開いた */
    uint32_t pos;
    uint32_t size;
    char     path[PATH_MAX_];
} fds[MAXFD];

/* newlib から来たパスを IOCS の形 ("/NAME.EXT") に。"./" や "." の重なりを取る */
static int fix_path(const char *in, char *out)
{
    int n = 0;
    /* "./" の重なりと、"." だけ (DOOM は設定のディレクトリとして mkdir(".") を呼ぶ。そのまま "/." にすると
     * FatFs が空白名のディレクトリを作った) はルートにする */
    while (in[0] == '.' && (in[1] == '/' || in[1] == 0)) in += in[1] ? 2 : 1;
    if (in[0] != '/') out[n++] = '/';
    while (*in && n < PATH_MAX_ - 1) {
        if (in[0] == '/' && in[1] == '.' && in[2] == '/') { in += 2; continue; }
        if (in[0] == '/' && in[1] == '/') { in++; continue; }
        out[n++] = *in++;
    }
    while (n > 1 && out[n - 1] == '/') n--;          /* 最後の '/' (ディレクトリ) は取る */
    out[n] = 0;
    return *in ? -1 : 0;
}

static int fs_cache_on;
static uint8_t fs_cache_buf[8 * IOCS_FS_SLOT_BYTES] __attribute__((aligned(4)));

int _open(const char *name, int flags, int mode)
{
    int fd, r;
    (void)mode;
    if (!fs_cache_on) {           /* 開いた FIL を使い回す (WAD を少しずつ読むので) */
        iocs_fs_cache(fs_cache_buf, sizeof(fs_cache_buf) / IOCS_FS_SLOT_BYTES);
        fs_cache_on = 1;
    }
    for (fd = 3; fd < MAXFD && fds[fd].used; fd++) { }
    if (fd >= MAXFD) { errno = EMFILE; return -1; }
    if (fix_path(name, fds[fd].path) < 0) { errno = ENAMETOOLONG; return -1; }
    r = iocs_fs_stat(fds[fd].path);
    if (r == -2) { errno = EISDIR; return -1; }
    if ((flags & O_ACCMODE) == O_RDONLY) {
        if (r < 0) { errno = ENOENT; return -1; }
        fds[fd].size = (uint32_t)r;
        fds[fd].wr = 0;
    } else {
        if (r < 0 && !(flags & O_CREAT)) { errno = ENOENT; return -1; }
        if (r < 0 || (flags & O_TRUNC)) {
            if (iocs_fs_write(fds[fd].path, 0, 0, 0) < 0) { errno = EIO; return -1; }   /* touch */
            if (iocs_fs_truncate(fds[fd].path, 0) < 0) { errno = EIO; return -1; }
            r = 0;
        }
        fds[fd].size = (uint32_t)r;
        fds[fd].wr = 1;
    }
    fds[fd].pos = (flags & O_APPEND) ? fds[fd].size : 0;
    fds[fd].used = 1;
    return fd;
}

int _close(int fd)
{
    if (fd >= 3 && fd < MAXFD) fds[fd].used = 0;
    return 0;
}

int _read(int fd, void *buf, size_t len)
{
    int r;
    if (fd < 3 || fd >= MAXFD || !fds[fd].used) { errno = EBADF; return -1; }
    if (fds[fd].pos >= fds[fd].size) return 0;
    if (len > fds[fd].size - fds[fd].pos) len = fds[fd].size - fds[fd].pos;
    r = iocs_fs_read(fds[fd].path, fds[fd].pos, len, buf);
    if (r < 0) { errno = EIO; return -1; }
    fds[fd].pos += (uint32_t)r;
    return r;
}

int _write(int fd, const void *buf, size_t len)
{
    const char *p = buf;
    int r;
    if (fd == 1 || fd == 2) {
        size_t i;
        for (i = 0; i < len; i++) con_putc(p[i]);
        return (int)len;
    }
    if (fd < 3 || fd >= MAXFD || !fds[fd].used || !fds[fd].wr) { errno = EBADF; return -1; }
    r = iocs_fs_write(fds[fd].path, fds[fd].pos, len, buf);
    if (r < 0) { errno = EIO; return -1; }
    fds[fd].pos += (uint32_t)r;
    if (fds[fd].pos > fds[fd].size) fds[fd].size = fds[fd].pos;
    return r;
}

int _lseek(int fd, int off, int whence)
{
    int64_t p;
    if (fd < 3 || fd >= MAXFD || !fds[fd].used) { errno = EBADF; return -1; }
    if (whence == SEEK_SET)      p = off;
    else if (whence == SEEK_CUR) p = (int64_t)fds[fd].pos + off;
    else                         p = (int64_t)fds[fd].size + off;
    if (p < 0) { errno = EINVAL; return -1; }
    fds[fd].pos = (uint32_t)p;
    return (int)p;
}

int _fstat(int fd, struct stat *st)
{
    memset(st, 0, sizeof(*st));
    if (fd >= 0 && fd < 3) { st->st_mode = S_IFCHR; return 0; }
    if (fd >= MAXFD || !fds[fd].used) { errno = EBADF; return -1; }
    st->st_mode = S_IFREG;
    st->st_size = fds[fd].size;
    return 0;
}

int _stat(const char *name, struct stat *st)
{
    char p[PATH_MAX_];
    int r;
    memset(st, 0, sizeof(*st));
    if (fix_path(name, p) < 0) { errno = ENAMETOOLONG; return -1; }
    r = iocs_fs_stat(p);
    if (r == -2) { st->st_mode = S_IFDIR; return 0; }
    if (r < 0) { errno = ENOENT; return -1; }
    st->st_mode = S_IFREG;
    st->st_size = r;
    return 0;
}

int _isatty(int fd) { return fd >= 0 && fd < 3; }

int _unlink(const char *name)
{
    char p[PATH_MAX_];
    if (fix_path(name, p) < 0 || iocs_fs_delete(p) < 0) { errno = ENOENT; return -1; }
    return 0;
}

int _rename(const char *a, const char *b)
{
    char pa[PATH_MAX_], pb[PATH_MAX_];
    if (fix_path(a, pa) < 0 || fix_path(b, pb) < 0 || iocs_fs_rename(pa, pb) < 0) { errno = EIO; return -1; }
    return 0;
}

int rename(const char *a, const char *b) { return _rename(a, b); }

int mkdir(const char *name, mode_t mode)
{
    char p[PATH_MAX_];
    (void)mode;
    if (fix_path(name, p) < 0) { errno = ENAMETOOLONG; return -1; }
    if (iocs_fs_stat(p) == -2) { errno = EEXIST; return -1; }
    if (iocs_fs_mkdir(p) < 0) { errno = EIO; return -1; }
    return 0;
}

int _link(const char *a, const char *b) { (void)a; (void)b; errno = EMLINK; return -1; }

/* ---- 時刻 ---- */
int _gettimeofday(struct timeval *tv, void *tz)
{
    uint32_t ms = iocs_gettick();
    (void)tz;
    tv->tv_sec = ms / 1000u;
    tv->tv_usec = (ms % 1000u) * 1000u;
    return 0;
}

clock_t _times(struct tms *t)
{
    clock_t c = (clock_t)iocs_gettick();
    if (t) { t->tms_utime = c; t->tms_stime = 0; t->tms_cutime = 0; t->tms_cstime = 0; }
    return c;
}

/* ---- プロセス (1 つだけ) ---- */
int _getpid(void) { return 1; }
int _kill(int pid, int sig) { (void)pid; (void)sig; errno = EINVAL; return -1; }

void _exit(int code)
{
    static const char msg[] = "\n[EXIT]\n";
    const char *p;
    (void)code;
    for (p = msg; *p; p++) con_putc(*p);
    for (;;) { }
}
