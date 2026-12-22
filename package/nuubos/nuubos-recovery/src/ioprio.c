/* nuubos-ioprio CLASS LEVEL PROGRAM [ARGS...]
 *
 * Runs PROGRAM with the given I/O priority (class 1 realtime, 2 best
 * effort, 3 idle; level 0-7), which its children inherit. Only BFQ honours
 * it: the boot runs on BFQ with the UI (labwc, nuubUI) in the realtime
 * class, and mq-deadline comes back once the UI is ready
 * (docs/dev/platform.md "Boot time"). BusyBox has no ionice. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

#define IOPRIO_WHO_PROCESS 1
#define IOPRIO_CLASS_SHIFT 13

int main(int argc, char **argv)
{
    char *end;
    long cls, level;

    if (argc < 4) {
        fprintf(stderr, "usage: nuubos-ioprio CLASS LEVEL PROGRAM [ARGS...]\n");
        return 2;
    }
    cls = strtol(argv[1], &end, 10);
    if (*end || cls < 1 || cls > 3)
        return 2;
    level = strtol(argv[2], &end, 10);
    if (*end || level < 0 || level > 7)
        return 2;
    /* A failure leaves the default priority: the program runs anyway. */
    if (syscall(SYS_ioprio_set, IOPRIO_WHO_PROCESS, 0, (int)((cls << IOPRIO_CLASS_SHIFT) | level)) < 0)
        fprintf(stderr, "nuubos-ioprio: %s\n", strerror(errno));
    execv(argv[3], argv + 3);
    fprintf(stderr, "nuubos-ioprio: %s: %s\n", argv[3], strerror(errno));
    return 127;
}
