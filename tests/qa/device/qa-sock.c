/* SPDX-License-Identifier: GPL-3.0-or-later
 * qa-sock: one line to a nuubOS service socket, prints the reply.
 * Test tool of tests/qa (docs/dev/qa.md), copied to the console's /tmp for a
 * run only; never part of the image.
 *   qa-sock <socket name|path> <line> [timeout seconds, default 5]
 * The line may contain \t for tabs. */
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	char line[8192], buf[65536];
	size_t n = 0;
	int fd, ms;

	if (argc < 3) {
		fprintf(stderr, "usage: qa-sock SOCKET LINE [SECONDS]\n");
		return 2;
	}
	ms = (argc > 3 ? atoi(argv[3]) : 5) * 1000;
	if (strchr(argv[1], '/'))
		snprintf(a.sun_path, sizeof(a.sun_path), "%s", argv[1]);
	else
		snprintf(a.sun_path, sizeof(a.sun_path), "/run/nuubos/%s.sock", argv[1]);
	for (const char *p = argv[2]; *p && n < sizeof(line) - 2; p++) {
		if (p[0] == '\\' && p[1] == 't') {
			line[n++] = '\t';
			p++;
		} else {
			line[n++] = *p;
		}
	}
	line[n++] = '\n';
	fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0 || connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0) {
		perror("connect");
		return 1;
	}
	if (write(fd, line, n) != (ssize_t)n)
		return 1;
	shutdown(fd, SHUT_WR);
	for (;;) {
		struct pollfd p = { fd, POLLIN, 0 };
		ssize_t r;

		if (poll(&p, 1, ms) <= 0) {
			fputs("<timeout>\n", stdout);
			return 3;
		}
		r = read(fd, buf, sizeof(buf));
		if (r <= 0)
			break;
		fwrite(buf, 1, (size_t)r, stdout);
	}
	return 0;
}
