/* LD_PRELOAD for pc-run.py: what is still allocated, and from where. SIGUSR1
 * writes PC_HEAP: "bytes blocks address..." per place, for pc-heap.py. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <execinfo.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define DEPTH 26
#define SLOTS (1 << 20)
#define SITES (1 << 17)
struct site { size_t bytes, n, peak; int depth; void *at[DEPTH]; };
static struct { void *p; size_t size; unsigned site; } live[SLOTS];
static struct site sites[SITES];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static void *(*real_malloc)(size_t), *(*real_realloc)(void *, size_t), *(*real_calloc)(size_t, size_t), *(*real_align)(size_t, size_t);
static int (*real_pma)(void **, size_t, size_t);
static void (*real_free)(void *);
static __thread int inside __attribute__((tls_model("initial-exec")));
static char early[65536]; static size_t used;
static void *say(void *arg)
{
	sigset_t s; int sig;
	(void)arg; inside = 1;
	sigemptyset(&s); sigaddset(&s, SIGUSR1);
	while (!sigwait(&s, &sig)) {
		FILE *f = fopen(getenv("PC_HEAP") ? getenv("PC_HEAP") : "/run/heap", "w");
		pthread_mutex_lock(&lock);
		for (int i = 0; f && i < SITES; i++) if (sites[i].bytes) { fprintf(f, "%zu %zu", sites[i].bytes, sites[i].n); for (int k = 2; k < sites[i].depth; k++) fprintf(f, " %p", sites[i].at[k]); fputc('\n', f); }
		pthread_mutex_unlock(&lock);
		if (f) fclose(f);
	}
	return NULL;
}
__attribute__((constructor)) static void init(void)
{
	pthread_t t; sigset_t s; void *b[4];
	inside = 1;
	real_malloc = dlsym(RTLD_NEXT, "malloc"); real_calloc = dlsym(RTLD_NEXT, "calloc"); real_realloc = dlsym(RTLD_NEXT, "realloc");
	real_align = dlsym(RTLD_NEXT, "aligned_alloc"); real_pma = dlsym(RTLD_NEXT, "posix_memalign"); real_free = dlsym(RTLD_NEXT, "free");
	backtrace(b, 4);
	sigemptyset(&s); sigaddset(&s, SIGUSR1); pthread_sigmask(SIG_BLOCK, &s, NULL);
	pthread_create(&t, NULL, say, NULL);
	inside = 0;
}
static size_t slot(void *p) { return ((size_t)p >> 4) * 0x9E3779B97F4A7C15ull >> 44; }
static void add(void *p, size_t size)
{
	void *b[DEPTH];
	if (!p || inside) return;
	inside = 1;
	int n = backtrace(b, DEPTH);
	size_t h = 0;
	for (int i = 2; i < n; i++) h = (h ^ (size_t)b[i]) * 0x100000001B3ull;
	pthread_mutex_lock(&lock);
	unsigned s = (h >> 20) % SITES;
	while (sites[s].depth && (sites[s].depth != n || memcmp(sites[s].at + 2, b + 2, sizeof(void *) * (size_t)(n - 2)))) s = (s + 1) % SITES;
	if (!sites[s].depth) { sites[s].depth = n; memcpy(sites[s].at, b, sizeof b); }
	sites[s].bytes += size; sites[s].n++;
	size_t i = slot(p);
	while (live[i].p && live[i].p != (void *)1) i = (i + 1) % SLOTS;
	live[i].p = p; live[i].size = size; live[i].site = s;
	pthread_mutex_unlock(&lock);
	inside = 0;
}
static void del(void *p)
{
	if (!p) return;
	pthread_mutex_lock(&lock);
	for (size_t i = slot(p); live[i].p; i = (i + 1) % SLOTS) if (live[i].p == p) { sites[live[i].site].bytes -= live[i].size; sites[live[i].site].n--; live[i].p = (void *)1; break; }
	pthread_mutex_unlock(&lock);
}
void *malloc(size_t n) { if (!real_malloc) { void *p = early + used; used += (n + 15) & ~15ul; return p; } void *p = real_malloc(n); add(p, n); return p; }
void *calloc(size_t a, size_t n) { if (!real_calloc) return malloc(a * n); void *p = real_calloc(a, n); add(p, a * n); return p; }
void *aligned_alloc(size_t a, size_t n) { void *p = real_align(a, n); add(p, n); return p; }
int posix_memalign(void **p, size_t a, size_t n) { int rc = real_pma(p, a, n); if (!rc) add(*p, n); return rc; }
void free(void *p) { if ((char *)p >= early && (char *)p < early + sizeof early) return; if (!real_free) return; del(p); real_free(p); }
void *realloc(void *p, size_t n) { del(p); void *q = real_realloc(p, n); add(q, n); return q; }
