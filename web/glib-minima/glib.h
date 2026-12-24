/*
** Versão mínima da glib para o build web do raze-duke3d.
**
** O fluidsynth que vem no ZMusic só usa a glib para travas, contadores e
** tempo. No navegador o jogo roda numa única thread, então as travas não
** fazem nada e os contadores "atômicos" são inteiros comuns.
*/
#pragma once

#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

typedef void *gpointer;
typedef int gboolean;
typedef struct { int code; const char *message; } GError;

/* Diz ser a 2.29, a última antes da API nova de threads: fica mais simples. */
#define GLIB_CHECK_VERSION(x, y, z) ((x) * 1000 + (y) <= 2029)
#define GLIB_MAJOR_VERSION 2
#define GLIB_MINOR_VERSION 29

#define TRUE 1
#define FALSE 0
#define G_LIKELY(e) __builtin_expect(!!(e), 1)
#define G_UNLIKELY(e) __builtin_expect(!!(e), 0)

#define g_new(t, n) ((t *)malloc(sizeof(t) * (n)))
#define g_newa(t, n) ((t *)__builtin_alloca(sizeof(t) * (n)))
#define g_free(p) free(p)
#define g_strfreev(p) free(p)
#define g_assert(a) assert(a)
#define g_snprintf snprintf
#define g_vsnprintf vsnprintf
#define g_return_val_if_fail(e, v) do { if (!(e)) return (v); } while (0)
#define g_clear_error(e) do {} while (0)

#define G_BYTE_ORDER __BYTE_ORDER__
#define G_BIG_ENDIAN __ORDER_BIG_ENDIAN__
#define GINT16_FROM_LE(x) (x)
#define GINT32_FROM_LE(x) (x)

#define G_FILE_TEST_EXISTS 1
#define G_FILE_TEST_IS_REGULAR 2
static inline gboolean g_file_test(const char *path, int flags)
{
	struct stat st;
	if (stat(path, &st) != 0) return FALSE;
	return !(flags & G_FILE_TEST_IS_REGULAR) || S_ISREG(st.st_mode);
}
static inline gboolean g_shell_parse_argv(const char *line, int *argc, char ***argv, void *err) { return FALSE; }

static inline double g_get_monotonic_time(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000000.0 + ts.tv_nsec / 1000.0;
}
typedef struct { long tv_sec, tv_usec; } GTimeVal;
static inline void g_get_current_time(GTimeVal *tv)
{
	struct timespec ts;
	clock_gettime(CLOCK_REALTIME, &ts);
	tv->tv_sec = ts.tv_sec;
	tv->tv_usec = ts.tv_nsec / 1000;
}

/* Threads: não existem aqui. Quem pede uma recebe falha e segue sem ela. */
typedef gpointer (*GThreadFunc)(void *data);
typedef struct { int unused; } GThread;
#define g_thread_supported() 1
#define g_thread_init(x) do {} while (0)
#define g_thread_create(f, d, j, e) ((void)(f), (GThread *)NULL)
#define g_thread_join(t) do {} while (0)
#define g_usleep(us) usleep(us)

typedef int GStaticMutex, GStaticRecMutex, GMutex, GCond;
#define G_STATIC_MUTEX_INIT 0
#define g_static_mutex_init(m) ((void)(m))
#define g_static_mutex_free(m) ((void)(m))
#define g_static_mutex_lock(m) ((void)(m))
#define g_static_mutex_unlock(m) ((void)(m))
#define g_static_rec_mutex_init(m) ((void)(m))
#define g_static_rec_mutex_free(m) ((void)(m))
#define g_static_rec_mutex_lock(m) ((void)(m))
#define g_static_rec_mutex_unlock(m) ((void)(m))
#define g_mutex_new() ((GMutex *)calloc(1, sizeof(GMutex)))
#define g_mutex_free(m) free(m)
#define g_mutex_lock(m) ((void)(m))
#define g_mutex_unlock(m) ((void)(m))
#define g_cond_new() ((GCond *)calloc(1, sizeof(GCond)))
#define g_cond_free(c) free(c)
#define g_cond_signal(c) ((void)(c))
#define g_cond_broadcast(c) ((void)(c))
#define g_cond_wait(c, m) ((void)(c), (void)(m))

typedef void *GStaticPrivate;
#define g_static_private_init(p) (*(p) = NULL)
#define g_static_private_get(p) (*(p))
#define g_static_private_set(p, d, f) (*(p) = (d))
#define g_static_private_free(p) ((void)(p))

#define g_atomic_int_inc(p) ((void)++*(p))
#define g_atomic_int_get(p) (*(p))
#define g_atomic_int_set(p, v) ((void)(*(p) = (v)))
#define g_atomic_int_dec_and_test(p) (--*(p) == 0)
#define g_atomic_int_add(p, v) __sync_fetch_and_add(p, v)
#define g_atomic_int_exchange_and_add(p, v) __sync_fetch_and_add(p, v)
#define g_atomic_int_compare_and_exchange(p, o, n) __sync_bool_compare_and_swap(p, o, n)
#define g_atomic_pointer_get(p) (*(p))
#define g_atomic_pointer_set(p, v) ((void)(*(p) = (v)))
#define g_atomic_pointer_compare_and_exchange(p, o, n) __sync_bool_compare_and_swap(p, o, n)
