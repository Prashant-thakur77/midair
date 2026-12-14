/* Hardwired trip outputs. See gpio.h. */
#include "gpio.h"

#include <stdio.h>
#include <stdlib.h>

#include "msgs.h"

#if defined(__QNX__) && defined(MIDAIR_HAVE_RPI_GPIO)
#include "public/rpi_gpio.h"
#endif

static int pins[MIDAIR_MAX_FEEDERS + 1] = { -1, -1, -1, -1, -1, -1, -1, -1, -1 };
static int level[MIDAIR_MAX_FEEDERS + 1] = { -1, -1, -1, -1, -1, -1, -1, -1, -1 };
static int line[MIDAIR_MAX_FEEDERS + 1];
static uint64_t last_edge_ns[MIDAIR_MAX_FEEDERS + 1];

int midair_gpio_setup(int feeder, int pin)
{
    if (feeder < 1 || feeder > MIDAIR_MAX_FEEDERS)
        return -1;
    pins[feeder] = pin;
#if defined(__QNX__) && defined(MIDAIR_HAVE_RPI_GPIO)
    if (pin >= 0 && rpi_gpio_setup(pin, GPIO_OUT) != 0)
        return -1;
#endif
    return 0;
}

int midair_gpio_set(int feeder, int trip)
{
    if (feeder < 1 || feeder > MIDAIR_MAX_FEEDERS || pins[feeder] < 0)
        return -1;
    level[feeder] = trip ? 1 : 0;
#if defined(__QNX__) && defined(MIDAIR_HAVE_RPI_GPIO)
    return rpi_gpio_output(pins[feeder], trip ? GPIO_HIGH : GPIO_LOW) == 0 ? 0 : -1;
#else
    const char *dir = getenv("MIDAIR_RUN");
    char path[256];
    snprintf(path, sizeof path, "%s/gpio_F%d", dir && *dir ? dir : "/tmp/midair-run", feeder);
    FILE *f = fopen(path, "w");
    if (!f)
        return -1;
    fprintf(f, "%d\n", level[feeder]);
    fclose(f);
    return 0;
#endif
}

int midair_gpio_tick(int feeder, int trip, uint64_t now_ns)
{
    if (feeder < 1 || feeder > MIDAIR_MAX_FEEDERS || pins[feeder] < 0)
        return -1;
    uint64_t half = trip ? MIDAIR_HW_TRIP_HALF_NS : MIDAIR_HW_OK_HALF_NS;
    if (last_edge_ns[feeder] == 0 || now_ns - last_edge_ns[feeder] >= half) {
        line[feeder] ^= 1;
        /* keep the grid: late ticks do not stretch the next half period */
        last_edge_ns[feeder] = last_edge_ns[feeder] == 0 || now_ns - last_edge_ns[feeder] >= 2 * half
                                   ? now_ns : last_edge_ns[feeder] + half;
#if defined(__QNX__) && defined(MIDAIR_HAVE_RPI_GPIO)
        rpi_gpio_output(pins[feeder], line[feeder] ? GPIO_HIGH : GPIO_LOW);
#endif
    }
    return line[feeder];
}

int midair_gpio_hardware(void)
{
#if defined(__QNX__) && defined(MIDAIR_HAVE_RPI_GPIO)
    return 1;
#else
    return 0;
#endif
}

int midair_gpio_get(int feeder)
{
    if (feeder < 1 || feeder > MIDAIR_MAX_FEEDERS)
        return -1;
    return level[feeder];
}
