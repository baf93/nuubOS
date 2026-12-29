#!/bin/sh
# Host test: the driver disc of a USB Wi-Fi adapter is found in its
# descriptors, nothing else is, and the commands are the eject ones.
# Run: sh package/nuubos/nuubos-notify/tests/dongle-eject.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
cat > "$T/t.c" <<EOC
#include <assert.h>
#define TEST
#include "$HERE/../src/dongle-eject.c"
#define DEVICE 18, 1, 0, 2, 0, 0, 0, 64, 0xda, 0x0b, 0x2b, 0x1a, 0, 2, 1, 2, 3, 1
#define CONFIG 9, 2, 32, 0, 1, 1, 0, 128, 250
int main(void)
{
	const unsigned char disc[] = { DEVICE, CONFIG, 9, 4, 0, 0, 2, 8, 6, 80, 0,
		7, 5, 0x81, 2, 0, 2, 0, 7, 5, 0x0a, 2, 0, 2, 0 };
	const unsigned char radio[] = { DEVICE, CONFIG, 9, 4, 0, 0, 2, 255, 255, 255, 0,
		7, 5, 0x81, 2, 0, 2, 0, 7, 5, 0x02, 2, 0, 2, 0 };
	unsigned char cbw[31];
	struct disc d;

	assert(find_disc(disc, sizeof(disc), &d) == 0 && d.interface == 0 && d.in == 0x81 && d.out == 0x0a);
	assert(find_disc(radio, sizeof(radio), &d) != 0);
	for (size_t n = 0; n < sizeof(disc); n++) /* cut short: refused, never read past */
		assert(find_disc(disc, n, &d) != 0);
	wrap(cbw, 0x1b, 2);
	assert(!memcmp(cbw, "USBC", 4) && cbw[14] == 6 && cbw[15] == 0x1b && cbw[19] == 2 && !cbw[8] && !cbw[12]);
	(void)open; (void)printf; (void)errno;
	return 0;
}
EOC
cc -D_GNU_SOURCE -Wall -Wextra -Werror -fsanitize=address -o "$T/t" "$T/t.c" && "$T/t" || { echo "[FAIL] driver disc"; exit 1; }
echo "[PASS] driver disc found, a radio left alone"
