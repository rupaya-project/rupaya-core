/* The few OS calls that differ on Windows (MinGW-w64), each under one name. On POSIX every one is
 * the call the code made before, so Linux, macOS and Android behave exactly as they did. Windows is
 * built for the desktop wallet's librupx; what it cannot do (an SMS modem on a serial port,
 * pluggable-transport child processes) says so where it is used. Node and wallet code only: the
 * consensus libraries never include this. */
#ifndef RUPX_OS_H
#define RUPX_OS_H

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <afunix.h>
#include <windows.h>
#include <bcrypt.h>
#include <iphlpapi.h>
#include <direct.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <pthread_time.h> /* clock_gettime, nanosleep (winpthreads) */
#include <unistd.h>

#define RUPX_HOME_ENV "USERPROFILE"
typedef unsigned long nfds_t;
#define poll(fds, n, ms) WSAPoll((fds), (ULONG)(n), (ms))
#define mkdir(path, mode) _mkdir(path)
#define fsync(fd) _commit(fd)
#define strtok_r strtok_s
#define _SC_NPROCESSORS_ONLN 1
#define sysconf(name) rupx_os_ncpu()
#define rename(from, to) rupx_os_rename((from), (to))
#define pread rupx_os_pread
#define pwrite rupx_os_pwrite

/* Winsock needs starting once per process; it counts calls, so more than once is harmless. */
static inline void rupx_os_net_init(void) {
    static int done;
    WSADATA d;
    if (!done && WSAStartup(MAKEWORD(2, 2), &d) == 0) done = 1;
}
#define rupx_sock_close(fd) closesocket((SOCKET)(fd))
static inline ssize_t rupx_sock_read(int fd, void *b, size_t n) { return recv((SOCKET)fd, (char *)b, (int)n, 0); }
static inline ssize_t rupx_sock_write(int fd, const void *b, size_t n) { return send((SOCKET)fd, (const char *)b, (int)n, 0); }
static inline int rupx_sock_nonblock(int fd, int on) {
    u_long v = (u_long)(on != 0);
    return ioctlsocket((SOCKET)fd, FIONBIO, &v) == 0 ? 0 : -1;
}
static inline int rupx_sock_again(void) { return WSAGetLastError() == WSAEWOULDBLOCK; }
static inline int rupx_sock_inprogress(void) { return WSAGetLastError() == WSAEWOULDBLOCK || WSAGetLastError() == WSAEINPROGRESS; }
static inline int rupx_sock_intr(void) { return WSAGetLastError() == WSAEINTR; }
/* AF_UNIX paths are file paths: Windows' own separator. */
static inline void rupx_unix_path(char *p) {
    for (; *p; p++)
        if (*p == '/') *p = '\\';
}

static inline int rupx_os_random(void *buf, size_t n) {
    return BCryptGenRandom(NULL, (PUCHAR)buf, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0 ? 0 : -1;
}
/* POSIX rename replaces the target; Windows' does not. */
static inline int rupx_os_rename(const char *from, const char *to) {
    return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 0 : -1;
}
static inline long rupx_os_ncpu(void) {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return (long)si.dwNumberOfProcessors;
}
/* Positional I/O on the file's own handle: no shared file pointer, no text-mode translation. */
static inline ssize_t rupx_os_pread(int fd, void *buf, size_t n, off_t off) {
    OVERLAPPED o;
    DWORD got = 0;
    memset(&o, 0, sizeof o);
    o.Offset = (DWORD)((unsigned long long)off & 0xffffffffu);
    o.OffsetHigh = (DWORD)((unsigned long long)off >> 32);
    if (!ReadFile((HANDLE)_get_osfhandle(fd), buf, (DWORD)n, &got, &o)) return GetLastError() == ERROR_HANDLE_EOF ? 0 : -1;
    return (ssize_t)got;
}
static inline ssize_t rupx_os_pwrite(int fd, const void *buf, size_t n, off_t off) {
    OVERLAPPED o;
    DWORD put = 0;
    memset(&o, 0, sizeof o);
    o.Offset = (DWORD)((unsigned long long)off & 0xffffffffu);
    o.OffsetHigh = (DWORD)((unsigned long long)off >> 32);
    return WriteFile((HANDLE)_get_osfhandle(fd), buf, (DWORD)n, &put, &o) ? (ssize_t)put : -1;
}

#else /* POSIX */
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

#define RUPX_HOME_ENV "HOME"
#define rupx_os_net_init() ((void)0)
#define rupx_sock_close(fd) close(fd)
#define rupx_sock_read(fd, b, n) read((fd), (b), (n))
#define rupx_sock_write(fd, b, n) write((fd), (b), (n))
static inline int rupx_sock_nonblock(int fd, int on) {
    int flags = fcntl(fd, F_GETFL, 0);
    return flags < 0 ? -1 : fcntl(fd, F_SETFL, on ? flags | O_NONBLOCK : flags & ~O_NONBLOCK);
}
#define rupx_sock_again() (errno == EAGAIN || errno == EWOULDBLOCK)
#define rupx_sock_inprogress() (errno == EINPROGRESS)
#define rupx_sock_intr() (errno == EINTR)
#define rupx_unix_path(p) ((void)(p))

static inline int rupx_os_random(void *buf, size_t n) {
    FILE *f = fopen("/dev/urandom", "rb");
    size_t got = f ? fread(buf, 1, n, f) : 0;
    if (f) fclose(f);
    return got == n ? 0 : -1;
}
#endif

#ifndef O_BINARY
#define O_BINARY 0 /* Windows opens files as text unless told */
#endif

#endif
