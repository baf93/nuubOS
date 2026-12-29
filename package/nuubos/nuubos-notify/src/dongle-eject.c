// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * nuubos-dongle-eject /dev/bus/usb/BBB/DDD: ejects the driver disc a USB Wi-Fi
 * adapter shows first; it leaves and comes back as the adapter. Two SCSI
 * commands (allow removal, eject) over the disc's bulk endpoints, as
 * usb_modeswitch does (70-nuubos-dongles.rules says for which adapters).
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <linux/usb/ch9.h>
#include <linux/usbdevice_fs.h>

struct disc { int interface, in, out; };

/* The first mass storage interface in the descriptors of a usbfs file. */
static int find_disc(const unsigned char *d, size_t n, struct disc *disc)
{
	disc->interface = disc->in = disc->out = -1;
	for (size_t at = 0; at + 2 <= n && d[at] >= 2 && at + d[at] <= n; at += d[at]) {
		if (d[at + 1] == USB_DT_INTERFACE && d[at] >= USB_DT_INTERFACE_SIZE) {
			if (disc->interface >= 0)
				break;
			if (d[at + 5] == USB_CLASS_MASS_STORAGE)
				disc->interface = d[at + 2];
		} else if (d[at + 1] == USB_DT_ENDPOINT && d[at] >= USB_DT_ENDPOINT_SIZE &&
			   disc->interface >= 0 && (d[at + 3] & 3) == USB_ENDPOINT_XFER_BULK) {
			if (d[at + 2] & USB_DIR_IN)
				disc->in = d[at + 2];
			else
				disc->out = d[at + 2];
		}
	}
	return disc->interface >= 0 && disc->in >= 0 && disc->out >= 0 ? 0 : -1;
}

/* A command block wrapper without data: 31 bytes, the command from byte 15. */
static void wrap(unsigned char cbw[31], unsigned char op, unsigned char arg)
{
	memset(cbw, 0, 31);
	memcpy(cbw, "USBC\x12\x34\x56\x78", 8);
	cbw[14] = 6;
	cbw[15] = op;
	cbw[19] = arg;
}

#ifndef TEST
static int transfer(int fd, int endpoint, void *data, unsigned len)
{
	struct usbdevfs_bulktransfer t = {
		.ep = (unsigned)endpoint, .len = len, .timeout = 2000, .data = data };

	return ioctl(fd, USBDEVFS_BULK, &t);
}

int main(int argc, char **argv)
{
	unsigned char d[4096], cbw[31], csw[13];
	struct usbdevfs_disconnect_claim claim = { .flags = 0 };
	struct disc disc;
	ssize_t n;
	int fd;

	if (argc != 2 || (fd = open(argv[1], O_RDWR | O_CLOEXEC)) < 0)
		return 1;
	n = read(fd, d, sizeof(d));
	if (n <= 0 || find_disc(d, (size_t)n, &disc) != 0)
		return 1;
	claim.interface = (unsigned)disc.interface;
	if (ioctl(fd, USBDEVFS_DISCONNECT_CLAIM, &claim) != 0) {
		fprintf(stderr, "nuubos-dongle-eject: %s: %s\n", argv[1], strerror(errno));
		return 1;
	}
	wrap(cbw, 0x1e, 0); /* PREVENT ALLOW MEDIUM REMOVAL: allow */
	if (transfer(fd, disc.out, cbw, sizeof(cbw)) == (int)sizeof(cbw))
		(void)transfer(fd, disc.in, csw, sizeof(csw));
	wrap(cbw, 0x1b, 2); /* START STOP UNIT: eject */
	if (transfer(fd, disc.out, cbw, sizeof(cbw)) != (int)sizeof(cbw))
		return 1;
	/* It may be gone before it answers. */
	(void)transfer(fd, disc.in, csw, sizeof(csw));
	return 0;
}
#endif
