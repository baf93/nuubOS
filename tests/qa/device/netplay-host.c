/* netplay-host CORE CONTENT [SECONDS]: a stand-in for a RetroArch that hosts
 * CONTENT with CORE: answers the LAN discovery ("RANQ" to UDP 55435, packet of
 * network/netplay/netplay_frontend.c). Nothing listens on the game port: who
 * joins starts the game and does not connect.
 * QA tool (docs/dev/qa.md), pushed to /tmp by the runner. */
#include <arpa/inet.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

struct ad {
	uint32_t header;
	int32_t crc, port;
	uint32_t password;
	char nick[32], frontend[32], core[32], core_version[32], version[32], content[256], subsystem[256];
};

int main(int argc, char **argv)
{
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(55435) };
	struct ad ad;
	uint32_t q[64];
	int on = 1, fd = socket(AF_INET, SOCK_DGRAM, 0);

	if (argc < 3 || fd < 0)
		return 2;
	alarm(argc > 3 ? (unsigned int)atoi(argv[3]) : 60);
	setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
	if (bind(fd, (struct sockaddr *)&a, sizeof(a)) != 0) {
		perror("bind");
		return 1;
	}
	memset(&ad, 0, sizeof(ad));
	ad.header = htonl(0x52414E53u);
	ad.port = (int32_t)htonl(55435);
	snprintf(ad.nick, sizeof(ad.nick), "QA host");
	snprintf(ad.frontend, sizeof(ad.frontend), "linux");
	snprintf(ad.core, sizeof(ad.core), "%s", argv[1]);
	snprintf(ad.content, sizeof(ad.content), "%s", argv[2]);
	for (;;) {
		struct sockaddr_in from;
		socklen_t len = sizeof(from);

		if (recvfrom(fd, q, sizeof(q), 0, (struct sockaddr *)&from, &len) >= 4 && q[0] == htonl(0x52414E51u))
			(void)sendto(fd, &ad, sizeof(ad), 0, (struct sockaddr *)&from, len);
	}
}
