/* feederd entry points (a process, or a thread in the monolith build). */
#ifndef MIDAIR_FEEDERD_H
#define MIDAIR_FEEDERD_H

int feederd_main(int argc, char **argv);
void feederd_stop(void);

#endif
