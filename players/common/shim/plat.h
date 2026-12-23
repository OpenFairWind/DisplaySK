#pragma once
/* Thin portability layer: threads, locks, time and sockets on POSIX and Windows. */
#include <stdbool.h>
#include <stdint.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef SOCKET plat_sock_t;
#define PLAT_BAD_SOCK INVALID_SOCKET
typedef CRITICAL_SECTION plat_mutex_t;
typedef CONDITION_VARIABLE plat_cond_t;
typedef HANDLE plat_thread_t;
#else
#include <pthread.h>
typedef int plat_sock_t;
#define PLAT_BAD_SOCK (-1)
typedef pthread_mutex_t plat_mutex_t;
typedef pthread_cond_t plat_cond_t;
typedef pthread_t plat_thread_t;
#endif

void plat_init(void);                 /* sockets (Windows), once */
int64_t plat_mono_us(void);           /* monotonic clock */
void plat_sleep_ms(int ms);

void plat_mutex_init(plat_mutex_t *m);
void plat_mutex_lock(plat_mutex_t *m);
void plat_mutex_unlock(plat_mutex_t *m);
void plat_mutex_destroy(plat_mutex_t *m);
void plat_cond_init(plat_cond_t *c);
/* false on timeout */
bool plat_cond_wait_ms(plat_cond_t *c, plat_mutex_t *m, int ms);
void plat_cond_broadcast(plat_cond_t *c);

bool plat_thread_start(plat_thread_t *t, void (*fn)(void *), void *arg);
void plat_thread_join(plat_thread_t t);

/* TCP connect with a timeout; PLAT_BAD_SOCK on failure. */
plat_sock_t plat_tcp_connect(const char *host, int port, int timeout_ms);
/* Wait for data: 1 = readable, 0 = timeout, -1 = error. */
int plat_sock_wait(plat_sock_t s, int timeout_ms);
int plat_sock_send_all(plat_sock_t s, const void *buf, int len);
int plat_sock_recv(plat_sock_t s, void *buf, int len);
void plat_sock_close(plat_sock_t s);
/* A send blocked longer than ms fails (dead peer). */
void plat_sock_set_send_timeout(plat_sock_t s, int ms);
/* Interrupt a thread blocked on s (shutdown both ways) without closing it. */
void plat_sock_shutdown(plat_sock_t s);

/* Random bytes for WebSocket masks / keys (not for secrets). */
void plat_random(void *buf, int n);
