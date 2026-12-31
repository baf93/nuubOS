#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# USB File Transfer: the USB connection drops while a file is sent to the
# computer. umtprd must end that transfer and answer the next connection
# (1.1.0: it stayed stuck until the service was turned off and on).
# Builds umtprd's own handle_ffs_ep0() with our patch and plays the kernel:
# ep0 is a socket, the endpoint a pipe nobody reads.
set -e
ROOT="$(cd "$(dirname "$0")/../../../.." && pwd)"
TAR="$(ls "$ROOT"/dl/umtprd/umtprd-*.tar.gz 2>/dev/null | head -1)"
[ -n "$TAR" ] || { echo "SKIP: no umtprd source in dl/"; exit 0; }
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
tar xzf "$TAR" -C "$W" --strip-components=1
for p in "$ROOT"/patches/packages/umtprd/*.patch; do
    [ "${NUUBOS_TEST_UNPATCHED:-0}" = 1 ] || patch -s -p1 -d "$W" < "$p"
done
cat > "$W/t.c" <<'C'
#include "buildconf.h"
#include <stdint.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <linux/usb/functionfs.h>
#include "mtp.h"
#include "usb_gadget.h"
#include "usb_gadget_fct.h"

mtp_ctx *mtp_context;
static volatile int sessions;
static volatile int blocked;

/* As send_file_data(): the result of the writes is not looked at. */
void *io_thread(void *arg)
{
    usb_gadget *ctx = arg;
    static unsigned char block[65536];
    sessions++;
    while (is_usb_up(ctx)) {
        mtp_context->transferring_file_data = 1;
        do {
            blocked = 1;
            write_usb(ctx, EP_DESCRIPTOR_IN, block, sizeof block);
        } while (!mtp_context->cancel_req);
        mtp_context->transferring_file_data = 0;
        mtp_context->cancel_req = 0;
    }
    return NULL;
}

static void woken(int sig) { (void)sig; }
static void late(int sig) { (void)sig; static const char m[] = "FAIL: stuck after the USB drop\n"; write(1, m, sizeof m - 1); _exit(1); }
static int ep0[2];
static usb_gadget g;
static void event(int type)
{
    struct usb_functionfs_event e;
    memset(&e, 0, sizeof e);
    e.type = type;
    if (write(ep0[1], &e, sizeof e) != sizeof e) exit(2);
}

static void *computer(void *arg)
{
    (void)arg;
    for (int i = 1; i <= 3; i++) {
        event(FUNCTIONFS_ENABLE);
        while (sessions < i || !blocked) usleep(1000);
        usleep(50000);
        blocked = 0;
        event(FUNCTIONFS_DISABLE);
    }
    while (!*(volatile int *)&g.thread_not_started || mtp_context->cancel_req) usleep(1000);
    printf("ok   3 drops during a transfer, %d new connections answered\n", sessions);
    exit(0);
}

int main(void)
{
    int p[2];
    pthread_t t;
    struct sigaction sa = { .sa_handler = woken };
    sigaction(SIGUSR1, &sa, NULL);
    signal(SIGALRM, late);
    alarm(5);
    mtp_context = calloc(1, sizeof *mtp_context);
    pthread_mutex_init(&mtp_context->cancel_mutex, NULL);
    pthread_mutex_init(&mtp_context->inotify_mutex, NULL);
    if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, ep0) || pipe(p)) return 2;
    g.usb_device = ep0[0];
    for (int i = 0; i < EP_NB_OF_DESCRIPTORS; i++) g.ep_handles[i] = p[1];
    g.thread_not_started = 1;
    pthread_create(&t, NULL, computer, NULL);
    handle_ffs_ep0(&g);
    puts("FAIL: umtprd stopped listening");
    return 1;
}
C
# Only what usb_gadget.c needs; the rest of the program is not called here.
printf 'void deinit_fs_db(void *p) {}\nvoid timestamp(char *s, int n) { if (n) *s = 0; }\nint usb_gadget_get_string(void *t, int i, void *b) { return -1; }\n' > "$W/s.c"
${CC:-cc} -w -O1 -D_GNU_SOURCE -DUSB_FFS_SUPPORT -I"$W/inc" -I"$W" "$W/t.c" "$W/s.c" "$W/src/usb_gadget.c" \
    -lpthread -o "$W/t" 2> "$W/cc.log" || { head -20 "$W/cc.log"; echo "FAIL: does not build"; exit 1; }
"$W/t"
echo "PASS mtp-drop"
