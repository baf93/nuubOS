/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Which lines of inputd's raw stream ("RAW <controller> <type> <code>
 * <value>", axes in -100..100) mean that somebody uses the console. Every
 * line counted: a stick whose resting value flickers, or a wireless pad
 * with a little drift, sent one at each step, the idle time started over
 * each time and the console never slept (GitHub #73). A button always
 * counts; an axis once it has moved well away from where it last was.
 *
 * Header-only, host test tests/idle-input.sh.
 */
#ifndef NUUBOS_IDLE_INPUT_H
#define NUUBOS_IDLE_INPUT_H

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IDLE_AXES 64
#define IDLE_AXIS_MOVED 15 /* of 100: more than any drift, less than a use */

struct idle_input {
    struct { char id[64]; unsigned code; int value; } axis[IDLE_AXES];
    int axes;
    char line[320];
    size_t used;
};

static inline bool idle_input_line(struct idle_input *in, const char *line)
{
    char id[64];
    unsigned type, code;
    int value, i;

    if (sscanf(line, "RAW %63s %u %u %d", id, &type, &code, &value) != 4)
        return false;
    if (type == 1) /* EV_KEY */
        return true;
    if (type != 3) /* EV_ABS */
        return false;
    for (i = 0; i < in->axes; i++)
        if (in->axis[i].code == code && !strcmp(in->axis[i].id, id))
            break;
    if (i == in->axes) {
        /* First seen: a full deflection is a use, anything less is taken
         * as where it rests. Table full (many pads came and went): over. */
        if (in->axes == IDLE_AXES)
            in->axes = i = 0;
        snprintf(in->axis[i].id, sizeof(in->axis[i].id), "%s", id);
        in->axis[i].code = code;
        in->axis[i].value = value;
        in->axes++;
        return value >= 50;
    }
    if (abs(value - in->axis[i].value) < IDLE_AXIS_MOVED)
        return false;
    in->axis[i].value = value;
    return true;
}

/* Bytes as read from the socket, lines may be split anywhere. */
static inline bool idle_input_feed(struct idle_input *in, const char *buf, size_t len)
{
    bool used = false;

    for (size_t i = 0; i < len; i++) {
        if (buf[i] != '\n') {
            if (in->used < sizeof(in->line) - 1)
                in->line[in->used++] = buf[i];
            continue;
        }
        in->line[in->used] = '\0';
        in->used = 0;
        if (idle_input_line(in, in->line))
            used = true;
    }
    return used;
}

#endif
