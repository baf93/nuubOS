/* LD_PRELOAD for pc-run.py: where the CPU time goes. SIGUSR1 starts a sample
 * per ms of CPU, SIGXCPU writes /run/prof (the calls of a sample per line, innermost first). */
#define _GNU_SOURCE
#include <execinfo.h>
#include <signal.h>
#include <stdio.h>
#include <sys/time.h>
#include <ucontext.h>
#define DEPTH 60
static void *at[30000][DEPTH]; static int deep[30000]; static volatile int n;
static void tick(int s, siginfo_t *i, void *u) { (void)s; (void)i; (void)u; int k = __atomic_fetch_add(&n, 1, __ATOMIC_RELAXED); if (k < 30000) deep[k] = backtrace(at[k], DEPTH); }
static void go(int s) { struct itimerval t = { { 0, 1000 }, { 0, 1000 } }, off = { { 0, 0 }, { 0, 0 } };
	if (s == SIGUSR1) { n = 0; setitimer(ITIMER_PROF, &t, NULL); return; }
	setitimer(ITIMER_PROF, &off, NULL); FILE *f = fopen("/run/prof", "w"); for (int k = 0; f && k < n && k < 30000; k++) { for (int d = 2; d < deep[k]; d++) fprintf(f, "%p ", at[k][d]); fputc(10, f); } if (f) fclose(f); }
__attribute__((constructor)) static void init(void) { void *w[4]; backtrace(w, 4); struct sigaction a = { .sa_sigaction = tick, .sa_flags = SA_SIGINFO | SA_RESTART }, b = { .sa_handler = go, .sa_flags = SA_RESTART }; sigaction(SIGPROF, &a, NULL); sigaction(SIGUSR1, &b, NULL); sigaction(SIGXCPU, &b, NULL); }
