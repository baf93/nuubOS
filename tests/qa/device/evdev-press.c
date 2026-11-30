/* evdev-press NAME KEY [MS]: a press of KEY (input-event-codes number, e.g.
 * 315 = BTN_START) written into the evdev node of the input device called
 * NAME (e.g. gpio-keys-gamepad, the built-in controller). Readers of that
 * node (inputd) see it as a real press on that controller: player 1.
 * QA tool (docs/dev/qa.md), pushed to /tmp by the runner. */
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int emit(int fd, int type, int code, int value)
{
	struct input_event ev;

	memset(&ev, 0, sizeof(ev));
	ev.type = type;
	ev.code = code;
	ev.value = value;
	return write(fd, &ev, sizeof(ev)) == (ssize_t)sizeof(ev) ? 0 : -1;
}

int main(int argc, char **argv)
{
	char path[300], name[256];
	struct dirent *e;
	DIR *d;
	int fd = -1, key, ms;

	if (argc < 3) {
		fprintf(stderr, "usage: evdev-press NAME KEY [MS]\n");
		return 2;
	}
	key = atoi(argv[2]);
	ms = argc > 3 ? atoi(argv[3]) : 150;
	d = opendir("/dev/input");
	while (d && (e = readdir(d))) {
		if (strncmp(e->d_name, "event", 5))
			continue;
		snprintf(path, sizeof(path), "/dev/input/%s", e->d_name);
		fd = open(path, O_WRONLY);
		if (fd < 0)
			continue;
		name[0] = 0;
		if (ioctl(fd, EVIOCGNAME(sizeof(name)), name) >= 0 && !strcmp(name, argv[1]))
			break;
		close(fd);
		fd = -1;
	}
	if (d)
		closedir(d);
	if (fd < 0) {
		fprintf(stderr, "no input device %s\n", argv[1]);
		return 1;
	}
	if (emit(fd, EV_KEY, key, 1) || emit(fd, EV_SYN, SYN_REPORT, 0)) {
		perror("write");
		return 1;
	}
	usleep(ms * 1000);
	if (emit(fd, EV_KEY, key, 0) || emit(fd, EV_SYN, SYN_REPORT, 0)) {
		perror("write");
		return 1;
	}
	close(fd);
	printf("pressed %d on %s (%s)\n", key, argv[1], path);
	return 0;
}
