/* SPDX-License-Identifier: GPL-3.0-or-later
 * nuubos-kexec IMAGE CMDLINE : loads a zImage (with its device tree behind it); nuubos-kexec go : starts it.
 * A restart without going through the stock system.
 */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <linux/kexec.h>
#include <linux/reboot.h>

#define RAM	0x20000000u
#define IMAGE	(RAM + 0x02008000u)	/* the kernel wants its parameters 0x7000 before the image */
#define TAGS	(IMAGE - 0x7000u)

int main(int argc, char **argv)
{
	static uint32_t tags[1024];
	struct kexec_segment seg[2];
	uint32_t *image, n, words;
	struct stat st;
	int fd;

	if (argc == 2 && !strcmp(argv[1], "go")) {
		sync();
		syscall(SYS_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2, LINUX_REBOOT_CMD_KEXEC, NULL);
		perror("kexec");
		return 1;
	}
	if (argc != 3 || strlen(argv[2]) > 1000)
		return 2;
	fd = open(argv[1], O_RDONLY);
	if (fd < 0 || fstat(fd, &st) || st.st_size < 0x100000 || !(image = malloc(st.st_size)) ||
	    read(fd, image, st.st_size) != st.st_size) {
		perror(argv[1]);
		return 1;
	}
	if (image[9] != 0x016f2818 || image[11] + 8 > st.st_size || *(uint32_t *)((char *)image + image[11]) != 0xedfe0dd0) {
		fprintf(stderr, "not a zImage with its device tree\n");
		return 1;
	}
	n = 0;
	tags[n++] = 2; tags[n++] = 0x54410001;			/* core */
	words = (strlen(argv[2]) + 1 + 3) / 4;
	tags[n++] = 2 + words; tags[n++] = 0x54410009;		/* command line */
	strcpy((char *)&tags[n], argv[2]); n += words;
	tags[n++] = 0; tags[n++] = 0;
	/* room behind the image: the start code makes the device tree larger */
	seg[0] = (struct kexec_segment){ image, st.st_size, (void *)IMAGE, (st.st_size + 0x20fff) & ~0xfffu };
	seg[1] = (struct kexec_segment){ tags, n * 4, (void *)TAGS, 0x1000 };
	if (syscall(SYS_kexec_load, IMAGE, 2, seg, KEXEC_ARCH_ARM)) {
		perror("kexec_load");
		return 1;
	}
	return 0;
}
