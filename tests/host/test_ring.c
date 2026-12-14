/* Shared-memory ring: ordering, wrap, overrun accounting, and a two-thread
 * stress run where every sample read must be intact and in order. */
#include <pthread.h>
#include <stdlib.h>

#include "check.h"
#include "ring.h"
#include "tables.h"

static midair_ring ring;
static const uint64_t TOTAL = 3000000;

static void fill(midair_sample *s, uint64_t k)
{
    memset(s, 0, sizeof *s);
    s->smpcnt = (uint16_t)(k % 4000);
    s->rx_cycles = k;
    for (int c = 0; c < 8; c++)
        s->v[c] = (int32_t)(k * 8 + (uint64_t)c);
}

static bool intact(const midair_sample *s)
{
    uint64_t k = s->rx_cycles;
    if (s->smpcnt != k % 4000)
        return false;
    for (int c = 0; c < 8; c++)
        if (s->v[c] != (int32_t)(k * 8 + (uint64_t)c))
            return false;
    return true;
}

static void *writer(void *arg)
{
    (void)arg;
    midair_sample s;
    for (uint64_t k = 0; k < TOTAL; k++) {
        fill(&s, k);
        midair_ring_put(&ring, &s);
    }
    return NULL;
}

/* A writer killed between begin and end, then restarted: readers recover. */
static void test_seq_after_killed_writer(void)
{
    static struct {
        _Atomic uint32_t seq;
        int v;
    } blk;
    int got = 0;
    mt_seq_begin(&blk.seq);
    blk.v = 1;                          /* killed here: no mt_seq_end */
    CHECK(!mt_seq_read(&blk.seq, &got, &blk.v, sizeof got));
    for (int i = 2; i < 5; i++) {       /* the restarted writer */
        mt_seq_begin(&blk.seq);
        CHECK(atomic_load(&blk.seq) & 1u);
        blk.v = i;
        mt_seq_end(&blk.seq);
        CHECK(mt_seq_read(&blk.seq, &got, &blk.v, sizeof got) && got == i);
    }
}

int main(void)
{
    test_seq_after_killed_writer();
    midair_ring_init(&ring, 3);
    CHECK(midair_ring_valid(&ring) && ring.feeder == 3);
    CHECK(sizeof(midair_sample) == 48);

    /* single thread: in order, wrap-around */
    midair_ring_reader rd;
    midair_ring_reader_init(&rd, &ring);
    midair_sample s, out[64];
    for (uint64_t k = 0; k < 20000; k++) {
        fill(&s, k);
        midair_ring_put(&ring, &s);
        if (k % 50 == 49) {
            unsigned n = midair_ring_get(&rd, &ring, out, 64);
            CHECK(n == 50);
            for (unsigned i = 0; i < n; i++)
                CHECK(out[i].rx_cycles == k - 49 + i);
        }
    }
    /* a reader that falls behind loses the oldest samples and counts them */
    for (uint64_t k = 20000; k < 20000 + MIDAIR_RING_N + 1000; k++) {
        fill(&s, k);
        midair_ring_put(&ring, &s);
    }
    unsigned n = midair_ring_get(&rd, &ring, out, 1);
    CHECK(n == 1);
    CHECK(rd.overrun == 1000 + 64);
    CHECK(out[0].rx_cycles == 20000 + 1000 + 64);

    /* two threads */
    midair_ring_init(&ring, 1);
    midair_ring_reader_init(&rd, &ring);
    pthread_t t;
    pthread_create(&t, NULL, writer, NULL);
    uint64_t got = 0, expect = 0, bad = 0, order = 0;
    midair_sample buf[256];
    for (;;) {
        unsigned m = midair_ring_get(&rd, &ring, buf, 256);
        for (unsigned i = 0; i < m; i++) {
            if (!intact(&buf[i]))
                bad++;
            if (buf[i].rx_cycles < expect)
                order++;
            expect = buf[i].rx_cycles + 1;
        }
        got += m;
        if (m == 0 && atomic_load(&ring.head) == TOTAL && rd.tail == TOTAL)
            break;
    }
    pthread_join(t, NULL);
    CHECK(bad == 0);
    CHECK(order == 0);
    CHECK(got + rd.overrun == TOTAL);
    printf("stress: read %llu, overrun %llu\n", (unsigned long long)got, (unsigned long long)rd.overrun);
    return check_report("test_ring");
}
