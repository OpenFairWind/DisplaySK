#include "plat.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef _WIN32
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/time.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

void plat_init(void)
{
#ifdef _WIN32
    static bool done;
    if (!done) {
        WSADATA w;
        WSAStartup(MAKEWORD(2, 2), &w);
        done = true;
    }
#else
    signal(SIGPIPE, SIG_IGN);   /* a peer that went away must not kill the player */
#endif
}

int64_t plat_mono_us(void)
{
#ifdef _WIN32
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (int64_t)((double)c.QuadPart * 1e6 / (double)f.QuadPart);
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
#endif
}

void plat_sleep_ms(int ms)
{
#ifdef _WIN32
    Sleep(ms);
#else
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) { }
#endif
}

#ifdef _WIN32
void plat_mutex_init(plat_mutex_t *m) { InitializeCriticalSection(m); }
void plat_mutex_lock(plat_mutex_t *m) { EnterCriticalSection(m); }
void plat_mutex_unlock(plat_mutex_t *m) { LeaveCriticalSection(m); }
void plat_mutex_destroy(plat_mutex_t *m) { DeleteCriticalSection(m); }
void plat_cond_init(plat_cond_t *c) { InitializeConditionVariable(c); }
bool plat_cond_wait_ms(plat_cond_t *c, plat_mutex_t *m, int ms)
{
    return SleepConditionVariableCS(c, m, ms < 0 ? INFINITE : (DWORD)ms) != 0;
}
void plat_cond_broadcast(plat_cond_t *c) { WakeAllConditionVariable(c); }

typedef struct { void (*fn)(void *); void *arg; } tstart_t;
static DWORD WINAPI thread_main(LPVOID p)
{
    tstart_t s = *(tstart_t *)p;
    free(p);
    s.fn(s.arg);
    return 0;
}
bool plat_thread_start(plat_thread_t *t, void (*fn)(void *), void *arg)
{
    tstart_t *s = malloc(sizeof *s);
    if (!s) return false;
    s->fn = fn;
    s->arg = arg;
    *t = CreateThread(NULL, 0, thread_main, s, 0, NULL);
    if (!*t) { free(s); return false; }
    return true;
}
void plat_thread_join(plat_thread_t t)
{
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
}
#else
void plat_mutex_init(plat_mutex_t *m) { pthread_mutex_init(m, NULL); }
void plat_mutex_lock(plat_mutex_t *m) { pthread_mutex_lock(m); }
void plat_mutex_unlock(plat_mutex_t *m) { pthread_mutex_unlock(m); }
void plat_mutex_destroy(plat_mutex_t *m) { pthread_mutex_destroy(m); }
void plat_cond_init(plat_cond_t *c) { pthread_cond_init(c, NULL); }
bool plat_cond_wait_ms(plat_cond_t *c, plat_mutex_t *m, int ms)
{
    if (ms < 0) return pthread_cond_wait(c, m) == 0;
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += ms / 1000;
    ts.tv_nsec += (long)(ms % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
    return pthread_cond_timedwait(c, m, &ts) == 0;
}
void plat_cond_broadcast(plat_cond_t *c) { pthread_cond_broadcast(c); }

typedef struct { void (*fn)(void *); void *arg; } tstart_t;
static void *thread_main(void *p)
{
    tstart_t s = *(tstart_t *)p;
    free(p);
    s.fn(s.arg);
    return NULL;
}
bool plat_thread_start(plat_thread_t *t, void (*fn)(void *), void *arg)
{
    tstart_t *s = malloc(sizeof *s);
    if (!s) return false;
    s->fn = fn;
    s->arg = arg;
    if (pthread_create(t, NULL, thread_main, s) != 0) { free(s); return false; }
    return true;
}
void plat_thread_join(plat_thread_t t) { pthread_join(t, NULL); }
#endif

static void set_nonblock(plat_sock_t s, bool nb)
{
#ifdef _WIN32
    u_long v = nb;
    ioctlsocket(s, FIONBIO, &v);
#else
    int fl = fcntl(s, F_GETFL, 0);
    fcntl(s, F_SETFL, nb ? (fl | O_NONBLOCK) : (fl & ~O_NONBLOCK));
#endif
}

static int wait_fd(plat_sock_t s, bool write, int timeout_ms)
{
#ifdef _WIN32
    WSAPOLLFD p = { s, write ? POLLWRNORM : POLLRDNORM, 0 };
    int r = WSAPoll(&p, 1, timeout_ms);
#else
    struct pollfd p = { s, write ? POLLOUT : POLLIN, 0 };
    int r;
    do r = poll(&p, 1, timeout_ms); while (r < 0 && errno == EINTR);
#endif
    if (r < 0) return -1;
    if (r == 0) return 0;
    if (p.revents & (POLLERR | POLLNVAL)) return -1;
    return 1;   /* POLLHUP: readable, recv returns 0 */
}

plat_sock_t plat_tcp_connect(const char *host, int port, int timeout_ms)
{
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    char ps[8];
    snprintf(ps, sizeof ps, "%d", port);
    if (getaddrinfo(host, ps, &hints, &res) != 0 || !res) return PLAT_BAD_SOCK;
    plat_sock_t ok = PLAT_BAD_SOCK;
    for (struct addrinfo *a = res; a && ok == PLAT_BAD_SOCK; a = a->ai_next) {
        plat_sock_t s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (s == PLAT_BAD_SOCK) continue;
        set_nonblock(s, true);
        int r = connect(s, a->ai_addr, (int)a->ai_addrlen);
        bool connected = r == 0;
        if (!connected) {
#ifdef _WIN32
            bool inprog = WSAGetLastError() == WSAEWOULDBLOCK;
#else
            bool inprog = errno == EINPROGRESS;
#endif
            if (inprog && wait_fd(s, true, timeout_ms) == 1) {
                int err = 0;
                socklen_t el = sizeof err;
                getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&err, &el);
                connected = err == 0;
            }
        }
        if (connected) {
            set_nonblock(s, false);
            int one = 1;
            setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof one);
#ifdef SO_NOSIGPIPE
            setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
            ok = s;
        } else {
            plat_sock_close(s);
        }
    }
    freeaddrinfo(res);
    return ok;
}

int plat_sock_wait(plat_sock_t s, int timeout_ms) { return wait_fd(s, false, timeout_ms); }

int plat_sock_send_all(plat_sock_t s, const void *buf, int len)
{
    const char *p = buf;
    int left = len;
    while (left > 0) {
#ifdef _WIN32
        int n = send(s, p, left, 0);
#else
#ifdef MSG_NOSIGNAL
        int n = (int)send(s, p, (size_t)left, MSG_NOSIGNAL);
#else
        int n = (int)send(s, p, (size_t)left, 0);
#endif
        if (n < 0 && errno == EINTR) continue;
#endif
        if (n <= 0) return -1;
        p += n;
        left -= n;
    }
    return len;
}

int plat_sock_recv(plat_sock_t s, void *buf, int len)
{
#ifdef _WIN32
    return recv(s, buf, len, 0);
#else
    int n;
    do n = (int)recv(s, buf, (size_t)len, 0); while (n < 0 && errno == EINTR);
    return n;
#endif
}

void plat_sock_close(plat_sock_t s)
{
#ifdef _WIN32
    closesocket(s);
#else
    close(s);
#endif
}

void plat_sock_set_send_timeout(plat_sock_t s, int ms)
{
#ifdef _WIN32
    DWORD t = (DWORD)ms;
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&t, sizeof t);
#else
    struct timeval tv = { ms / 1000, (ms % 1000) * 1000 };
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#endif
}

void plat_sock_shutdown(plat_sock_t s)
{
#ifdef _WIN32
    shutdown(s, SD_BOTH);
#else
    shutdown(s, SHUT_RDWR);
#endif
}

void plat_random(void *buf, int n)
{
    static uint64_t st;
    if (!st) st = (uint64_t)plat_mono_us() ^ ((uint64_t)time(NULL) << 20) ^ (uint64_t)(uintptr_t)&st;
    uint8_t *b = buf;
    for (int i = 0; i < n; i++) {
        st ^= st << 13; st ^= st >> 7; st ^= st << 17;   /* xorshift64 */
        b[i] = (uint8_t)st;
    }
}
