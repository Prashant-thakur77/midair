/* lockoutd: lock state, close rules and the breaker interface. */
#ifndef MIDAIR_LOCKOUTD_H
#define MIDAIR_LOCKOUTD_H

int lockoutd_main(int argc, char **argv);
void lockoutd_stop(void);

#endif
