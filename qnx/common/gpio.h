/* Hardwired trip outputs, one GPIO per feeder (high = trip).
 * QNX on the Pi 5: the rpi_gpio resource manager through the vendored client
 * (third_party/rpi-gpio-client). Host: a text file per output under
 * $MIDAIR_RUN, so tests can see the line's level. */
#ifndef MIDAIR_GPIO_H
#define MIDAIR_GPIO_H

int midair_gpio_setup(int feeder, int pin);   /* pin < 0: no output for this feeder */
int midair_gpio_set(int feeder, int trip);     /* 1 = trip asserted */
int midair_gpio_get(int feeder);               /* last level written, -1 if none */

#endif
