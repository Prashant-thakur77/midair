/* samplerd entry points (a process of its own, or a thread in the monolith build). */
#ifndef MIDAIR_SAMPLERD_H
#define MIDAIR_SAMPLERD_H

int samplerd_main(int argc, char **argv);
void samplerd_stop(void);

#endif
