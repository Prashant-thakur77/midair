/* Hardwired trip outputs, one GPIO per feeder (high = trip).
 * QNX on the Pi 5: the rpi_gpio resource manager through the vendored client
 * (third_party/rpi-gpio-client). Host: a text file per output under
 * $MIDAIR_RUN, so tests can see the line's level. */
#ifndef MIDAIR_GPIO_H
#define MIDAIR_GPIO_H

#include <stdint.h>

/* The line toggles so the station box can tell three things apart: relay
 * healthy and the feeder may stay closed (edge every 5 ms), relay wants the
 * feeder open (edge every 20 ms), relay dead or wire cut (no edges). The
 * polarity does not matter, only the edge spacing (firmware/station/st_logic.h). */
#define MIDAIR_HW_OK_HALF_NS 5000000ull
#define MIDAIR_HW_TRIP_HALF_NS 20000000ull

int midair_gpio_setup(int feeder, int pin);   /* pin < 0: no output for this feeder */
int midair_gpio_set(int feeder, int trip);     /* 1 = trip asserted */
int midair_gpio_get(int feeder);               /* last trip state set, -1 if none */
/* Drive the toggle pattern; call at least every millisecond. Returns the
 * line level now (0/1), or -1 when the feeder has no output. */
int midair_gpio_tick(int feeder, int trip, uint64_t now_ns);
/* 1 when this build drives real pins (QNX with the rpi_gpio client), 0 when
 * outputs are only recorded (host files, or QNX built without the client). */
int midair_gpio_hardware(void);

#endif
