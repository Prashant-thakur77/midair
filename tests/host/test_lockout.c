/* lockoutd core and lock file: states, every close rule and refusal code,
 * BLIND handling, fire season, and the two-copy lock file under corruption
 * and torn writes. */
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "check.h"
#include "lock_core.h"
#include "lockfile.h"
#include "md_types.h"

#define S (1000000000ull)

static midair_trip_msg trip(int feeder, uint16_t cause)
{
    midair_trip_msg m;
    memset(&m, 0, sizeof m);
    m.feeder = (uint8_t)feeder;
    m.cause = cause;
    m.phases = MD_PH_A;
    m.evidence_id = 77;
    m.span_hint = 5;
    return m;
}

static midair_linecheck_msg lc(int feeder, int pass, uint8_t missing)
{
    midair_linecheck_msg m;
    memset(&m, 0, sizeof m);
    m.feeder = (uint8_t)feeder;
    m.pass = (uint8_t)pass;
    m.missing = missing;
    m.span_hint = pass ? -1 : 3;
    return m;
}

/* bring feeder 1 to CLOSED_OK through the full procedure */
static void close_it(lk_core *c, uint64_t *t)
{
    unsigned a = 0;
    lk_close_request(c, 1, 11, 1111, *t, *t, &a);
    lk_close_request(c, 1, 22, 2222, *t + S, *t, &a);
    midair_linecheck_msg m = lc(1, 1, 0);
    lk_linecheck(c, &m, *t + 2 * S, *t, &a);
    *t += 3 * S;
}

static void test_core(void)
{
    lk_core c;
    unsigned a;
    uint64_t t = 100 * S;
    midair_bkr_status st;

    /* boot without a lock file: unknown is locked */
    lk_init(&c, 4, false, NULL, 0, 5);
    for (int k = 1; k <= 4; k++) {
        lk_status(&c, k, t, &st);
        CHECK(st.state == BKR_ST_LOCKED && st.cause == LK_CAUSE_BOOT_UNKNOWN);
    }
    CHECK(lk_add_crew(&c, 11, 1111) == 0 && lk_add_crew(&c, 22, 2222) == 0 && lk_add_crew(&c, 33, 3333) == 0);
    CHECK(lk_add_crew(&c, 0, 1) == -1);
    uint8_t tb, cp;
    lk_goose_bits(&c, &tb, &cp);
    CHECK(tb == 0x0F && cp == 0);

    /* refusals before anything is ready */
    a = 0;
    CHECK(lk_close_request(&c, 9, 11, 1111, t, t, &a) == MIDAIR_REFUSE_FEEDER);
    CHECK(lk_close_request(&c, 0, 11, 1111, t, t, &a) == MIDAIR_REFUSE_FEEDER);
    CHECK(lk_close_request(&c, 1, 11, 9999, t, t, &a) == MIDAIR_REFUSE_PIN);
    CHECK(lk_close_request(&c, 1, 44, 1111, t, t, &a) == MIDAIR_REFUSE_PIN);
    CHECK(lk_close_request(&c, 1, 11, 1111, t, t, &a) == MIDAIR_REFUSE_BLIND);   /* no feederd yet */
    CHECK(a == 0);

    lk_feederd_connected(&c, 1, t, &a);
    /* rule 2: two different people */
    a = 0;
    CHECK(lk_close_request(&c, 1, 11, 1111, t, t, &a) == MIDAIR_REFUSE_TOKENS);
    CHECK(lk_close_request(&c, 1, 11, 1111, t + S, t, &a) == MIDAIR_REFUSE_TOKENS);  /* same person twice */
    /* the second person more than 60 s after the first: still one valid token */
    CHECK(lk_close_request(&c, 1, 22, 2222, t + 62 * S, t, &a) == MIDAIR_REFUSE_TOKENS);
    t += 62 * S;
    /* second person in time: tokens ok, no line check yet -> test requested */
    a = 0;
    CHECK(lk_close_request(&c, 1, 11, 1111, t + S, t, &a) == MIDAIR_REFUSE_LINECHECK);
    CHECK((a & LK_ACT_LINECHECK) && (a & LK_ACT_PERSIST));
    lk_status(&c, 1, t + S, &st);
    CHECK(st.state == BKR_ST_CLOSE_PENDING_TEST && st.tokens == 2);
    /* an unsolicited line-check result for another feeder is refused */
    midair_linecheck_msg m2 = lc(2, 1, 0);
    CHECK(lk_linecheck(&c, &m2, t + 2 * S, t, &a) == MIDAIR_REFUSE_STATE);
    m2 = lc(12, 1, 0);
    CHECK(lk_linecheck(&c, &m2, t + 2 * S, t, &a) == MIDAIR_REFUSE_FEEDER);

    /* the probe: only for the feeder waiting for its test, only through a healthy breaker IED,
     * at most 250 ms, released by the result */
    a = 0;
    CHECK(lk_probe(&c, 2, true, t + S, &a) == MIDAIR_REFUSE_STATE && lk_probe_bits(&c, t + S) == 0);
    CHECK(lk_probe(&c, 12, true, t + S, &a) == MIDAIR_REFUSE_FEEDER);
    lk_breaker_health(&c, 1, false);
    CHECK(lk_probe(&c, 1, true, t + S, &a) == MIDAIR_REFUSE_BREAKER && !(a & LK_ACT_PROBE));
    lk_breaker_health(&c, 1, true);
    CHECK(lk_probe(&c, 1, true, t + S, &a) == 0 && (a & LK_ACT_PROBE));
    CHECK(lk_probe_bits(&c, t + S + 249000000ull) == 1u);
    CHECK(lk_probe_bits(&c, t + S + 250000000ull) == 0);          /* expired by itself */
    a = 0;
    CHECK(lk_probe(&c, 1, true, t + S + S / 2, &a) == 0 && lk_probe_bits(&c, t + S + S / 2) == 1u);
    CHECK(lk_probe(&c, 1, false, t + S + S / 2, &a) == 0 && lk_probe_bits(&c, t + S + S / 2) == 0);
    CHECK(lk_probe(&c, 1, true, t + 2 * S - 1000, &a) == 0 && lk_probe_bits(&c, t + 2 * S - 1000) == 1u);

    /* line check fails: back to LOCKED with the missing phase and span */
    midair_linecheck_msg m = lc(1, 0, MD_PH_B);
    a = 0;
    CHECK(lk_linecheck(&c, &m, t + 2 * S, t, &a) == 0);
    CHECK((a & LK_ACT_PROBE) && lk_probe_bits(&c, t + 2 * S) == 0);   /* the result releases the probe */
    CHECK(lk_probe(&c, 1, true, t + 2 * S, &a) == MIDAIR_REFUSE_STATE); /* LOCKED again: no probe */
    lk_status(&c, 1, t + 2 * S, &st);
    CHECK(st.state == BKR_ST_LOCKED && st.cause == LK_CAUSE_LINECHECK_FAIL && st.phases == MD_PH_B);
    CHECK(st.span_hint == 3 && st.tokens == 0 && (a & LK_ACT_PERSIST));

    /* the breaker position is the IED's 52a, reported as heard and never decided on */
    CHECK(!st.breaker_closed);
    lk_breaker_position(&c, 1, true);
    lk_status(&c, 1, t + 2 * S, &st);
    CHECK(st.breaker_closed && st.state == BKR_ST_LOCKED);
    lk_breaker_position(&c, 1, false);
    lk_breaker_position(&c, 12, true);                              /* no such feeder: ignored */
    lk_status(&c, 1, t + 2 * S, &st);
    CHECK(!st.breaker_closed);

    /* the full procedure: close */
    t += 3 * S;
    close_it(&c, &t);
    lk_status(&c, 1, t, &st);
    CHECK(st.state == BKR_ST_CLOSED_OK && st.closes == 1);
    lk_goose_bits(&c, &tb, &cp);
    CHECK(tb == 0x0E && cp == 0x01);
    /* close on a closed feeder: refused */
    CHECK(lk_close_request(&c, 1, 11, 1111, t, t, &a) == MIDAIR_REFUSE_STATE);

    /* trips: overcurrent -> TRIPPED; break -> LOCKED; never downgraded */
    midair_trip_msg tm = trip(1, MD_CAUSE_OC51);
    a = 0;
    CHECK(lk_trip(&c, &tm, 9, &a) == 0 && (a & LK_ACT_PERSIST) && (a & LK_ACT_GOOSE));
    lk_status(&c, 1, t, &st);
    CHECK(st.state == BKR_ST_TRIPPED && st.trips == 1 && st.evidence_id == 77);
    tm = trip(1, MD_CAUSE_BREAK_FAREND);
    lk_trip(&c, &tm, 10, &a);
    lk_status(&c, 1, t, &st);
    CHECK(st.state == BKR_ST_LOCKED && st.cause == MD_CAUSE_BREAK_FAREND);
    tm = trip(1, MD_CAUSE_OC50);
    lk_trip(&c, &tm, 11, &a);
    lk_status(&c, 1, t, &st);
    CHECK(st.state == BKR_ST_LOCKED);
    tm = trip(0, MD_CAUSE_OC50);
    CHECK(lk_trip(&c, &tm, 11, &a) == MIDAIR_REFUSE_FEEDER);

    /* a stale line check (older than 10 s) is not enough: a new test is asked for */
    t += S;
    close_it(&c, &t);
    lk_status(&c, 1, t, &st);
    CHECK(st.state == BKR_ST_CLOSED_OK);
    tm = trip(1, MD_CAUSE_OC51);
    lk_trip(&c, &tm, 12, &a);

    /* blind: feederd dies -> BLIND, close refused; reconnect clears and counts blind time */
    a = 0;
    lk_feederd_disconnected(&c, 1, t, t, &a);
    CHECK(a & LK_ACT_ALARM);
    lk_status(&c, 1, t + 2 * S, &st);
    CHECK(st.blind && st.blind_ms_total == 2000);
    CHECK(lk_close_request(&c, 1, 11, 1111, t, t, &a) == MIDAIR_REFUSE_BLIND);
    lk_feederd_connected(&c, 1, t + 3 * S, &a);
    lk_status(&c, 1, t + 3 * S, &st);
    CHECK(!st.blind && st.blind_ms_total == 3000);

    /* blind while waiting for the line check: the close is abandoned */
    t += 4 * S;
    a = 0;
    lk_close_request(&c, 1, 11, 1111, t, t, &a);
    lk_close_request(&c, 1, 22, 2222, t, t, &a);
    lk_status(&c, 1, t, &st);
    CHECK(st.state == BKR_ST_CLOSE_PENDING_TEST);
    lk_feederd_disconnected(&c, 1, t, t, &a);
    lk_status(&c, 1, t, &st);
    CHECK(st.state == BKR_ST_LOCKED);
    m = lc(1, 1, 0);
    CHECK(lk_linecheck(&c, &m, t, t, &a) == MIDAIR_REFUSE_STATE);
    lk_feederd_connected(&c, 1, t, &a);

    /* breaker IED unhealthy before the close: refused, and no line check is asked for */
    t += S;
    lk_breaker_health(&c, 1, false);
    a = 0;
    lk_close_request(&c, 1, 11, 1111, t, t, &a);
    CHECK(lk_close_request(&c, 1, 22, 2222, t, t, &a) == MIDAIR_REFUSE_BREAKER);
    CHECK(!(a & LK_ACT_LINECHECK));
    lk_status(&c, 1, t, &st);
    CHECK(st.state == BKR_ST_LOCKED);
    lk_breaker_health(&c, 1, true);

    /* breaker IED goes unhealthy while the line check runs: refused even after it passes */
    t += S;
    lk_close_request(&c, 1, 11, 1111, t, t, &a);
    lk_close_request(&c, 1, 22, 2222, t, t, &a);
    lk_breaker_health(&c, 1, false);
    m = lc(1, 1, 0);
    CHECK(lk_linecheck(&c, &m, t + S, t, &a) == MIDAIR_REFUSE_BREAKER);
    lk_status(&c, 1, t, &st);
    CHECK(st.state == BKR_ST_LOCKED);
    lk_breaker_health(&c, 1, true);

    /* tokens expire while the line check runs: refused, stays locked
     * (20 s later, so the earlier passing check is no longer fresh) */
    t += 20 * S;
    lk_close_request(&c, 1, 11, 1111, t, t, &a);
    lk_close_request(&c, 1, 22, 2222, t, t, &a);
    CHECK(lk_linecheck(&c, &m, t + 61 * S, t, &a) == MIDAIR_REFUSE_TOKENS);

    /* fire season: a blind feeder that was closed trips and locks; in normal season it only alarms */
    lk_core f;
    lk_init(&f, 2, true, NULL, 0, 0);
    lk_add_crew(&f, 11, 1111);
    lk_add_crew(&f, 22, 2222);
    uint64_t t2 = 10 * S;
    lk_feederd_connected(&f, 1, t2, &a);
    close_it(&f, &t2);
    a = 0;
    lk_feederd_disconnected(&f, 1, t2, t2, &a);
    lk_status(&f, 1, t2, &st);
    CHECK(st.state == BKR_ST_LOCKED && st.cause == LK_CAUSE_BLIND && (a & LK_ACT_GOOSE));
    lk_init(&f, 2, false, NULL, 0, 0);
    lk_add_crew(&f, 11, 1111);
    lk_add_crew(&f, 22, 2222);
    t2 = 10 * S;
    lk_feederd_connected(&f, 1, t2, &a);
    close_it(&f, &t2);
    a = 0;
    lk_feederd_disconnected(&f, 1, t2, t2, &a);
    lk_status(&f, 1, t2, &st);
    CHECK(st.state == BKR_ST_CLOSED_OK && st.blind && !(a & LK_ACT_GOOSE) && (a & LK_ACT_ALARM));

    /* two feederd connections: one dropping is not blind */
    lk_init(&f, 2, false, NULL, 0, 0);
    lk_feederd_connected(&f, 2, 0, &a);
    lk_feederd_connected(&f, 2, 0, &a);
    lk_feederd_disconnected(&f, 2, 0, 0, &a);
    lk_status(&f, 2, 0, &st);
    CHECK(!st.blind);

    /* restart with a persisted image keeps states; a pending close becomes LOCKED */
    lk_persist p[MIDAIR_MAX_FEEDERS];
    memset(p, 0, sizeof p);
    p[0].state = BKR_ST_CLOSED_OK;
    p[1].state = BKR_ST_CLOSE_PENDING_TEST;
    p[2].state = BKR_ST_TRIPPED;
    lk_init(&f, 3, false, p, 41, 0);
    CHECK(f.f[0].p.state == BKR_ST_CLOSED_OK && f.f[1].p.state == BKR_ST_LOCKED && f.f[2].p.state == BKR_ST_TRIPPED);
    CHECK(f.generation == 41);
}

static void test_image_and_file(void)
{
    lk_core c;
    lk_init(&c, 3, false, NULL, 0, 0);
    lk_image img, img2;
    lk_image_make(&c, 7, &img);
    CHECK(lk_image_valid(&img));
    img2 = img;
    ((uint8_t *)&img2)[20] ^= 1;
    CHECK(!lk_image_valid(&img2));
    lk_image_make(&c, 8, &img2);
    CHECK(lk_image_pick(&img, &img2) == 1);
    CHECK(lk_image_pick(&img2, &img) == 0);
    img2.crc ^= 1;
    CHECK(lk_image_pick(&img, &img2) == 0);
    img.magic = 0;
    CHECK(lk_image_pick(&img, &img2) == -1);

    char path[] = "/tmp/midair-lock-XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    close(fd);
    unlink(path);
    lk_image got;
    CHECK(lockfile_read(path, &got) == 0);          /* no file: unknown */

    midair_trip_msg m = trip(2, MD_CAUSE_BREAK_SINGLE);
    unsigned a = 0;
    lk_init(&c, 3, false, NULL, 0, 0);
    c.f[0].p.state = BKR_ST_CLOSED_OK;
    CHECK(lockfile_write(path, &c) == 0 && c.generation == 1);
    lk_trip(&c, &m, 99, &a);
    CHECK(lockfile_write(path, &c) == 0 && c.generation == 2);
    CHECK(lockfile_read(path, &got) == 1);
    CHECK(got.generation == 2 && got.f[1].state == BKR_ST_LOCKED && got.f[1].cause == MD_CAUSE_BREAK_SINGLE);
    CHECK(got.f[0].state == BKR_ST_CLOSED_OK);

    /* a torn write of generation 3 (half an image): generation 2 still wins */
    lk_image g3;
    c.f[0].p.state = BKR_ST_TRIPPED;
    lk_image_make(&c, 3, &g3);
    fd = open(path, O_RDWR);
    CHECK(pwrite(fd, &g3, sizeof g3 / 2, (3 % 2) * LOCKFILE_SLOT) == (ssize_t)(sizeof g3 / 2));
    close(fd);
    CHECK(lockfile_read(path, &got) == 1 && got.generation == 2 && got.f[0].state == BKR_ST_CLOSED_OK);

    /* the newest copy corrupted on disk: the older one is used */
    CHECK(lockfile_write(path, &c) == 0 && c.generation == 3);
    fd = open(path, O_RDWR);
    uint8_t byte = 0x5A;
    CHECK(pwrite(fd, &byte, 1, LOCKFILE_SLOT + 40) == 1);
    close(fd);
    CHECK(lockfile_read(path, &got) == 1 && got.generation == 2);

    /* both copies destroyed: unknown, so lockoutd locks everything */
    fd = open(path, O_RDWR | O_TRUNC);
    close(fd);
    CHECK(lockfile_read(path, &got) == 0);

    /* write to a directory that does not exist fails and leaves the generation alone */
    uint64_t g = c.generation;
    CHECK(lockfile_write("/nonexistent-dir/lock.bin", &c) == -1 && c.generation == g);

    /* after a failed write: no copy may outlive it, whatever it says */
    CHECK(lockfile_write(path, &c) == 0 && lockfile_write(path, &c) == 0);
    CHECK(lockfile_read(path, &got) == 1);
    CHECK(lockfile_invalidate(path) == 0 && lockfile_read(path, &got) == 0);
    CHECK(lockfile_write(path, &c) == 0 && lockfile_read(path, &got) == 1);   /* and the file works again */
    unlink(path);
    CHECK(lockfile_invalidate(path) == 0);          /* no file is already no valid copy */
}

int main(void)
{
    test_core();
    test_image_and_file();
    return check_report("test_lockout");
}
