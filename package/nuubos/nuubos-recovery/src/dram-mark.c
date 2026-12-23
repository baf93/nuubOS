/* nuubos-dram-mark hold | allow: the SPL's leave to reuse the trained DRAM
 * setup lasts only across a clean Restart / Power Off (user decision
 * 2026-12-23, docs/dev/platform.md "Fast Startup").
 *
 * RTC GP0 holds "ND01" when the last DRAM init passed its checks (U-Boot
 * 0006/0007). hold, at every start, takes it away and remembers it in
 * /run; allow, at the end of a clean stop, gives it back. A freeze, a
 * kernel panic, a watchdog reset or a battery cut never reach allow, so the
 * next start trains the DRAM in full. Any other value of GP0 (HyperSleep's
 * resume flag) is left alone. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define RTC_PAGE 0x07000000UL
#define RTC_GP0 0x100
#define DRAM_TRAINED_MARK 0x4e440001u
#define HELD_FILE "/run/nuubos/dram-trained"

int main(int argc, char **argv)
{
	/* Set only by the host test: plain files instead of the RTC and /run. */
	const char *mem = getenv("NUUBOS_DRAM_MARK_MEM");
	const char *held = getenv("NUUBOS_DRAM_MARK_HELD");
	volatile uint32_t *gp0;
	unsigned char *page;
	int fd, hold;

	if (argc != 2 || (strcmp(argv[1], "hold") && strcmp(argv[1], "allow"))) {
		fprintf(stderr, "Usage: nuubos-dram-mark hold|allow\n");
		return 2;
	}
	hold = !strcmp(argv[1], "hold");
	if (!held)
		held = HELD_FILE;
	/* This start's DRAM setup was never known good: nothing to give back. */
	if (!hold && access(held, F_OK) != 0)
		return 0;

	fd = open(mem ? mem : "/dev/mem", O_RDWR | O_SYNC | O_CLOEXEC);
	if (fd < 0)
		return perror(mem ? mem : "/dev/mem"), 1;
	page = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd,
		    mem ? 0 : RTC_PAGE);
	close(fd);
	if (page == MAP_FAILED)
		return perror("mmap"), 1;
	gp0 = (volatile uint32_t *)(void *)(page + RTC_GP0);

	if (hold) {
		if (*gp0 == DRAM_TRAINED_MARK) {
			*gp0 = 0;
			fd = open(held, O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
			if (fd < 0)
				return perror(held), 1;
			close(fd);
		}
	} else if (*gp0 == 0) {
		*gp0 = DRAM_TRAINED_MARK;
	}
	return 0;
}
