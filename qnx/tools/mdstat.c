/* mdstat: print one feeder's live status (feederd's shared block) as JSON.
 * Usage: mdstat F [--watch MS]
 * Read-only: maps the block without creating it and never writes to it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "farend.h"
#include "shm.h"
#include "tables.h"
#include "timeutil.h"

static int print_one(const midair_status *s)
{
    midair_status c;
    if (s->magic != MIDAIR_TABLE_MAGIC || !mt_seq_read(&s->seq, &c, s, sizeof c)) {
        printf("{\"error\":\"no feederd status\"}\n");
        return 1;
    }
    uint64_t now = mt_now_ns();
    double age_ms = now > c.heartbeat_ns ? (double)(now - c.heartbeat_ns) / 1e6 : 0.0;
    printf("{\"feeder\":%u,\"state\":%u,\"heartbeat_age_ms\":%.1f,\"samples\":%llu,\"lost_samples\":%llu,"
           "\"deadline_misses\":%llu,\"max_latency_us\":%.1f,\"mode\":%u,"
           "\"i_rms\":[%.2f,%.2f,%.2f],\"v_rms\":[%.1f,%.1f,%.1f],\"farend_nodes\":%u,\"farend_fresh\":[",
           c.feeder, c.state, age_ms, (unsigned long long)c.samples, (unsigned long long)c.lost_samples,
           (unsigned long long)c.deadline_misses, (double)c.max_latency_ns / 1e3, c.mode, (double)c.i_rms[0],
           (double)c.i_rms[1], (double)c.i_rms[2], (double)c.v_rms[0], (double)c.v_rms[1], (double)c.v_rms[2],
           c.farend_nodes);
    for (unsigned i = 0; i < c.farend_nodes && i < MD_MAX_FAREND; i++)
        printf("%s%s", i ? "," : "", (c.farend_fresh >> i) & 1u ? "true" : "false");
    printf("],\"n_events\":%u,\"last_event\":{\"cause\":\"%s\",\"sample\":%llu},\"trip\":{\"trip\":%s,"
           "\"cause\":\"%s\",\"phases\":%u,\"sample_event\":%llu,\"sample_decision\":%llu}}\n",
           c.n_events, md_cause_name(c.last_event.cause), (unsigned long long)c.last_event.sample_event,
           c.trip.trip ? "true" : "false", md_cause_name(c.trip.cause), c.trip.phases,
           (unsigned long long)c.trip.sample_event, (unsigned long long)c.trip.sample_decision);
    fflush(stdout);
    return 0;
}

int main(int argc, char **argv)
{
    int feeder = argc > 1 ? atoi(argv[1]) : 0;
    long watch_ms = 0;
    if (argc > 3 && !strcmp(argv[2], "--watch"))
        watch_ms = atol(argv[3]);
    if (feeder < 1 || feeder > MIDAIR_MAX_FEEDERS || (argc > 2 && watch_ms <= 0)) {
        fprintf(stderr, "usage: mdstat F [--watch MS]   (F = 1..%d)\n", MIDAIR_MAX_FEEDERS);
        return 2;
    }
    char nm[32];
    snprintf(nm, sizeof nm, "status_F%d", feeder);
    const midair_status *s = midair_shm_map(nm, sizeof(midair_status), 0);
    if (!s) {
        printf("{\"error\":\"feeder %d has no status block\"}\n", feeder);
        return 1;
    }
    if (!watch_ms)
        return print_one(s);
    struct timespec ts = { watch_ms / 1000, (watch_ms % 1000) * 1000000L };
    for (;;) {
        print_one(s);
        nanosleep(&ts, NULL);
    }
}
