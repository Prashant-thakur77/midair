#include "check.h"
#include "timeutil.h"

int main(void)
{
    struct timespec ts = { .tv_sec = 1, .tv_nsec = 999999999L };
    mt_ts_add_ns(&ts, 2);
    CHECK(ts.tv_sec == 2 && ts.tv_nsec == 1);
    struct timespec a = { .tv_sec = 5, .tv_nsec = 100 }, b = { .tv_sec = 4, .tv_nsec = 200 };
    CHECK(mt_ts_diff_ns(&a, &b) == 999999900LL);
    CHECK(mt_cycles_to_ns(mt_cycles_per_sec() * 3) == 3000000000ull);
    uint64_t t0 = mt_now_ns(), c0 = mt_cycles();
    CHECK(mt_now_ns() >= t0);
    CHECK(mt_cycles() >= c0);
    return check_report("test_timeutil");
}
