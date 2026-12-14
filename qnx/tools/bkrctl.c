/* bkrctl: talk to lockoutd from a shell, in one role.
 *
 *   bkrctl status F                      lock state of feeder F (JSON)
 *   bkrctl close F CREW PIN              one crew confirmation (role crew)
 *   bkrctl linecheck F pass|fail [MISSING]  line-check result (role linecheck)
 *   bkrctl probe F on|off                energise or release the probe (role linecheck)
 *   bkrctl trip F [CAUSE]                trip request (role feeder)
 *   bkrctl hold F SECONDS                hold a feeder connection open (role feeder)
 *   bkrctl pinhash CREW PIN              print the crew-file line for a PIN
 *   --role feeder|crew|linecheck|observer  speak in another role (to test refusals)
 *
 * Exit status 0 when lockoutd accepted, 1 when it refused, 2 when it is not there. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bkr.h"
#include "ipc.h"

static int role_of(const char *s)
{
    if (!strcmp(s, "feeder"))
        return MIDAIR_ROLE_FEEDER;
    if (!strcmp(s, "crew"))
        return MIDAIR_ROLE_CREW;
    if (!strcmp(s, "linecheck"))
        return MIDAIR_ROLE_LINECHECK;
    if (!strcmp(s, "observer"))
        return MIDAIR_ROLE_OBSERVER;
    return -1;
}

static const char *refuse_name(int rc)
{
    switch (rc) {
    case 0: return "accepted";
    case MIDAIR_REFUSE_ROLE: return "role";
    case MIDAIR_REFUSE_STATE: return "state";
    case MIDAIR_REFUSE_TOKENS: return "tokens";
    case MIDAIR_REFUSE_LINECHECK: return "linecheck";
    case MIDAIR_REFUSE_BLIND: return "blind";
    case MIDAIR_REFUSE_FEEDER: return "feeder";
    case MIDAIR_REFUSE_STORAGE: return "storage";
    case MIDAIR_REFUSE_BAD: return "bad";
    case MIDAIR_REFUSE_PIN: return "pin";
    case MIDAIR_REFUSE_BREAKER: return "breaker";
    case IPC_ERR_LINK: return "no_lockoutd";
    default: return "other";
    }
}

static int usage(void)
{
    fprintf(stderr, "usage: bkrctl [--role R] status|close|linecheck|probe|trip|hold|pinhash F ...\n");
    return 2;
}

static int done(int rc, const midair_reply *r)
{
    printf("{\"result\":%d,\"reason\":\"%s\",\"state\":%u}\n", rc, refuse_name(rc), r ? r->state : 0u);
    return rc == 0 ? 0 : (rc == IPC_ERR_LINK ? 2 : 1);
}

int main(int argc, char **argv)
{
    int role = -1, i = 1;
    if (i + 1 < argc && !strcmp(argv[i], "--role")) {
        role = role_of(argv[i + 1]);
        if (role < 0)
            return usage();
        i += 2;
    }
    if (i + 1 >= argc)
        return usage();
    const char *cmd = argv[i];
    if (!strcmp(cmd, "pinhash")) {
        if (i + 2 >= argc)
            return usage();
        uint32_t crew = (uint32_t)strtoul(argv[i + 1], NULL, 10);
        printf("%u %u\n", crew, midair_pin_hash(crew, argv[i + 2]));
        return 0;
    }
    int feeder = atoi(argv[i + 1]);
    if (feeder < 1 || feeder > MIDAIR_MAX_FEEDERS)
        return usage();
    int def = !strcmp(cmd, "close") ? MIDAIR_ROLE_CREW
            : (!strcmp(cmd, "linecheck") || !strcmp(cmd, "probe")) ? MIDAIR_ROLE_LINECHECK
            : (!strcmp(cmd, "trip") || !strcmp(cmd, "hold")) ? MIDAIR_ROLE_FEEDER : MIDAIR_ROLE_OBSERVER;
    if (role < 0)
        role = def;
    bkr_conn *c = bkr_open(feeder, (midair_role)role);
    if (!c) {
        printf("{\"result\":%d,\"reason\":\"open_refused_or_no_lockoutd\",\"state\":0}\n", IPC_ERR_LINK);
        return 2;
    }
    midair_reply r;
    memset(&r, 0, sizeof r);
    int rc;
    if (!strcmp(cmd, "status")) {
        midair_bkr_status st;
        rc = bkr_cmd(c, BKR_CMD_STATUS, NULL, 0, &st, sizeof st);
        bkr_close(c);
        if (rc != 0)
            return done(rc, NULL);
        printf("{\"feeder\":%u,\"state\":%u,\"cause\":%u,\"blind\":%u,\"breaker_healthy\":%u,\"tokens\":%u,"
               "\"linecheck_pass\":%u,\"phases\":%u,\"fire_season\":%u,\"blind_ms_total\":%llu,\"trips\":%u,"
               "\"closes\":%u}\n",
               st.feeder, st.state, st.cause, st.blind, st.breaker_healthy, st.tokens, st.linecheck_pass, st.phases,
               st.fire_season, (unsigned long long)st.blind_ms_total, st.trips, st.closes);
        return 0;
    }
    if (!strcmp(cmd, "close")) {
        if (i + 3 >= argc)
            return usage();
        midair_close_msg m;
        memset(&m, 0, sizeof m);
        m.feeder = (uint8_t)feeder;
        m.crew_id = (uint32_t)strtoul(argv[i + 2], NULL, 10);
        m.pin_hash = midair_pin_hash(m.crew_id, argv[i + 3]);
        rc = bkr_cmd(c, BKR_CMD_CLOSE_REQUEST, &m, sizeof m, &r, sizeof r);
    } else if (!strcmp(cmd, "linecheck")) {
        if (i + 2 >= argc)
            return usage();
        midair_linecheck_msg m;
        memset(&m, 0, sizeof m);
        m.feeder = (uint8_t)feeder;
        m.pass = !strcmp(argv[i + 2], "pass");
        m.missing = (uint8_t)(i + 3 < argc ? atoi(argv[i + 3]) : (m.pass ? 0 : 7));
        m.span_hint = -1;
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        m.done_ns = (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
        rc = bkr_cmd(c, BKR_CMD_LINECHECK, &m, sizeof m, &r, sizeof r);
    } else if (!strcmp(cmd, "probe")) {
        if (i + 2 >= argc || (strcmp(argv[i + 2], "on") && strcmp(argv[i + 2], "off")))
            return usage();
        midair_probe_msg m = { (uint8_t)feeder, (uint8_t)!strcmp(argv[i + 2], "on"), { 0, 0 } };
        rc = bkr_cmd(c, BKR_CMD_PROBE, &m, sizeof m, &r, sizeof r);
    } else if (!strcmp(cmd, "trip")) {
        midair_trip_msg m;
        memset(&m, 0, sizeof m);
        m.feeder = (uint8_t)feeder;
        m.cause = (uint16_t)(i + 2 < argc ? atoi(argv[i + 2]) : 1);
        m.phases = 7;
        m.span_hint = -1;
        rc = bkr_cmd(c, BKR_CMD_TRIP, &m, sizeof m, &r, sizeof r);
    } else if (!strcmp(cmd, "hold")) {
        double s = i + 2 < argc ? atof(argv[i + 2]) : 1.0;
        printf("{\"holding\":%d}\n", feeder);
        fflush(stdout);
        struct timespec ts = { (time_t)s, (long)((s - (double)(time_t)s) * 1e9) };
        nanosleep(&ts, NULL);
        bkr_close(c);
        return 0;
    } else {
        bkr_close(c);
        return usage();
    }
    bkr_close(c);
    return done(rc, &r);
}
