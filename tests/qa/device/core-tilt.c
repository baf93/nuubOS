/* From birdOS (github.com/danielbuva/birdOS, GPL-2.0-or-later).
 * nuubOS: EMU-23, libretro-mgba patch 0001. */
/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A built GBA core with no motion sensor: the left stick is what a game's tilt sensor or gyro reads
 * (mgba-tilt.patch, arqgba-tilt.patch, docs/TILT.md). Makes three tiny games, one for each kind of
 * sensor, plays them in the core and reads what they read. cores.sh runs it on the core it built.
 *
 *     check-tilt CORE.so WRITABLE_DIRECTORY
 */
#include <dlfcn.h>
#include <libretro.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *dir;
static int stick_x, stick_y, sensors_on;
static unsigned long stick_reads;

static bool no_sensor(unsigned port, enum retro_sensor_action action, unsigned rate) {
    (void)port, (void)action, (void)rate;
    return false;
}
static float no_value(unsigned port, unsigned id) { (void)port, (void)id; return 0.0f; }
static bool environment(unsigned command, void *data) {
    switch (command) {
    case RETRO_ENVIRONMENT_GET_SENSOR_INTERFACE:
        /* As RetroArch on this handheld: the interface is there and every sensor is refused. */
        *(struct retro_sensor_interface *)data = (struct retro_sensor_interface){no_sensor, no_value};
        sensors_on = 1;
        return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *(const char **)data = dir;
        return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        return true;
    default:
        return false;
    }
}
static void video(const void *d, unsigned w, unsigned h, size_t p) { (void)d, (void)w, (void)h, (void)p; }
static void audio(int16_t l, int16_t r) { (void)l, (void)r; }
static size_t audio_batch(const int16_t *d, size_t n) { (void)d; return n; }
static void poll(void) {}
static int16_t input(unsigned port, unsigned device, unsigned index, unsigned id) {
    if (port || device != RETRO_DEVICE_ANALOG || index != RETRO_DEVICE_INDEX_ANALOG_LEFT)
        return 0;
    stick_reads++;
    return (int16_t)(id == RETRO_DEVICE_ID_ANALOG_X ? stick_x : stick_y);
}

/* Game Boy Advance: the cartridge's gyro, clocked out bit by bit into 0x02000000. */
static const uint32_t gyro_code[] = {
    0xE59F0064, 0xE3A01001, 0xE1C010B4, 0xE3A0100B, 0xE1C010B2, 0xE3A04402, /* pins: 0xC8, 0xC6 */
    0xE3A05000, 0xE3A01001, 0xE1C010B0, 0xE1D020B0, 0xE2022004, 0xE1855122, /* sample, bit 15 */
    0xE3A01000, 0xE1C010B0, 0xE3A0600F,
    0xE3A01002, 0xE1C010B0, 0xE3A01000, 0xE1C010B0, 0xE1D020B0, 0xE2022004, 0xE1A02122, 0xE1825085,
    0xE2566001, 0x1AFFFFF5, 0xE1C450B0, 0xEAFFFFEA, 0x080000C4};
/* The tilt sensor: x to 0x02000000, y to 0x02000002. */
static const uint32_t tilt_code[] = {
    0xE3A0040E, 0xE2800902, 0xE3A04402, 0xE3A01055, 0xE5C01000, 0xE3A010AA, 0xE5C01100,
    0xE5D01200, 0xE5D02300, 0xE202200F, 0xE1811402, 0xE1C410B0,
    0xE5D01400, 0xE5D02500, 0xE202200F, 0xE1811402, 0xE1C410B2, 0xEAFFFFF0};
/* Game Boy with a tilt cartridge (MBC7): x low and high, y low and high, to 0xC000. */
static const uint8_t mbc7_code[] = {
    0x3E, 0x0A, 0xEA, 0x00, 0x00, 0x3E, 0x40, 0xEA, 0x00, 0x40,
    0x3E, 0x55, 0xEA, 0x00, 0xA0, 0x3E, 0xAA, 0xEA, 0x10, 0xA0,
    0xFA, 0x20, 0xA0, 0xEA, 0x00, 0xC0, 0xFA, 0x30, 0xA0, 0xEA, 0x01, 0xC0,
    0xFA, 0x40, 0xA0, 0xEA, 0x02, 0xC0, 0xFA, 0x50, 0xA0, 0xEA, 0x03, 0xC0, 0x18, 0xDC};

static uint8_t rom[0x8000];

static void gba_rom(const char code[4], const uint32_t *program, size_t size) {
    static const uint32_t jump = 0xEA00007E; /* to 0x200 */
    memset(rom, 0, sizeof(rom));
    memcpy(rom, &jump, 4);
    memcpy(rom + 0xAC, code, 4);
    rom[0xB2] = 0x96;
    memcpy(rom + 0x200, program, size);
}

static void mbc7_rom(void) {
    static const uint8_t entry[] = {0x00, 0xC3, 0x50, 0x01, 0xCE, 0xED, 0x66, 0x66};
    memset(rom, 0, sizeof(rom));
    memcpy(rom + 0x100, entry, sizeof(entry));
    rom[0x143] = 0x80;
    rom[0x147] = 0x22;
    memcpy(rom + 0x150, mbc7_code, sizeof(mbc7_code));
}

#define CORE(name) __typeof__(name) *name##_ = (__typeof__(name) *)dlsym(core, #name)

/* One game with the stick held somewhere; the four bytes it wrote. */
static uint32_t play(void *core, const char *name, int x, int y) {
    CORE(retro_load_game); CORE(retro_run); CORE(retro_unload_game); CORE(retro_get_memory_data);
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *file = fopen(path, "wb");
    if (!file || fwrite(rom, 1, sizeof(rom), file) != sizeof(rom) || fclose(file))
        exit(2);
    struct retro_game_info game = {path, rom, sizeof(rom), NULL};
    if (!retro_load_game_(&game)) {
        fprintf(stderr, "check-tilt: the core refused %s\n", name);
        exit(1);
    }
    stick_x = x, stick_y = y;
    stick_reads = 0;
    for (int frame = 0; frame < 600; frame++)
        retro_run_();
    uint32_t value = 0;
    void *memory = retro_get_memory_data_(RETRO_MEMORY_SYSTEM_RAM);
    if (!memory)
        exit(2);
    memcpy(&value, memory, 4);
    retro_unload_game_();
    return value;
}

static int failed;
static void near(const char *what, int got, int want) {
    if (got < want - 1 || got > want + 1) {
        fprintf(stderr, "check-tilt: %s read %d, not %d\n", what, got, want);
        failed = 1;
    }
}

int main(int argc, char **argv) {
    if (argc != 3)
        return 2;
    int arq = strstr(argv[1], "arq_gba") != NULL;
    dir = argv[2];
    void *core = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!core) {
        fprintf(stderr, "check-tilt: %s\n", dlerror());
        return 2;
    }
    CORE(retro_set_environment); CORE(retro_init); CORE(retro_deinit); CORE(retro_set_video_refresh);
    CORE(retro_set_audio_sample); CORE(retro_set_audio_sample_batch); CORE(retro_set_input_poll);
    CORE(retro_set_input_state);
    retro_set_environment_(environment);
    retro_init_();
    retro_set_video_refresh_(video);
    retro_set_audio_sample_(audio);
    retro_set_audio_sample_batch_(audio_batch);
    retro_set_input_poll_(poll);
    retro_set_input_state_(input);

    /* The gyro rests at 0x700. A full push is 400 counts, half a push 100: the square. */
    static const int push[] = {0, 32767, -32768, 16384, -16384}, turn[] = {0, 400, -400, 100, -100};
    gba_rom("RZWE", gyro_code, sizeof(gyro_code));
    for (int i = 0; i < 5; i++) {
        char what[64];
        snprintf(what, sizeof(what), "the gyro at stick %d", push[i]);
        near(what, (int)(play(core, "gyro.gba", push[i], 0) & 0xFFFF), 0x700 + turn[i]);
    }
    /* The tilt sensor rests at 0x3A0 on both axes; a full push is 112 counts. */
    gba_rom("KYGE", tilt_code, sizeof(tilt_code));
    uint32_t value = play(core, "tilt.gba", 0, 0);
    near("tilt x at rest", (int)(value & 0xFFFF), 0x3A0);
    near("tilt y at rest", (int)(value >> 16), 0x3A0);
    value = play(core, "tilt.gba", 32767, -32768);
    near("tilt x, stick right", (int)(value & 0xFFFF), 0x3A0 - 112);
    near("tilt y, stick up", (int)(value >> 16), 0x3A0 + 112);
    /* A game without a sensor never has its stick read, so the stick stays a D-pad there. */
    gba_rom("AAAE", tilt_code, sizeof(tilt_code));
    play(core, "plain.gba", 32767, 32767);
    if (stick_reads && !arq)
        fprintf(stderr, "check-tilt: a game without a sensor read the stick\n"), failed = 1;
    mbc7_rom();
    value = play(core, "tilt.gbc", 0, 0);
    near("Game Boy tilt x at rest", (int)(value & 0xFFFF), 0x81D0);
    near("Game Boy tilt y at rest", (int)(value >> 16), 0x81D0);
    value = play(core, "tilt.gbc", 32767, -32768);
    /* mGBA gives a full push twice the force of gravity, arqGBA once: each as its makers chose. */
    int reach = arq ? 112 : 224;
    near("Game Boy tilt x, stick right", (int)(value & 0xFFFF), 0x81D0 - reach);
    near("Game Boy tilt y, stick up", (int)(value >> 16), 0x81D0 + reach);
    retro_deinit_();
    /* arqGBA asks only when its option says the device has sensors. */
    if (!sensors_on && !arq)
        fprintf(stderr, "check-tilt: the core never asked for sensors\n"), failed = 1;
    if (!failed)
        puts("tilt: the left stick is the gyro and the tilt sensor");
    return failed;
}
