#include "comtrade.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#define CT_MAX_VALUE 99999

static const char *const AN_NAME[8] = { "Ia", "Ib", "Ic", "In", "Va", "Vb", "Vc", "Vn" };
static const char *const AN_PH[8] = { "A", "B", "C", "N", "A", "B", "C", "N" };
static const char *const AN_UNIT[8] = { "A", "A", "A", "A", "V", "V", "V", "V" };
static const double AN_SCALE[8] = { 0.001, 0.001, 0.001, 0.001, 0.01, 0.01, 0.01, 0.01 };   /* 9-2LE units */

uint32_t ct_divisor(int64_t max_abs)
{
    if (max_abs <= CT_MAX_VALUE)
        return 1;
    return (uint32_t)((max_abs + CT_MAX_VALUE - 1) / CT_MAX_VALUE);
}

static void put_time(FILE *f, uint64_t wall_ns)
{
    time_t sec = (time_t)(wall_ns / 1000000000ull);
    unsigned long us = (unsigned long)((wall_ns % 1000000000ull) / 1000ull);
    struct tm tm;
    gmtime_r(&sec, &tm);
    fprintf(f, "%02d/%02d/%04d,%02d:%02d:%02d.%06lu\r\n", tm.tm_mday, tm.tm_mon + 1, tm.tm_year + 1900, tm.tm_hour,
            tm.tm_min, tm.tm_sec, us);
}

/* Integer division rounding half away from zero. */
static int32_t div_round(int32_t v, uint32_t d)
{
    if (d == 1)
        return v;
    int64_t x = v, dd = d;
    return (int32_t)(x >= 0 ? (x + dd / 2) / dd : -((-x + dd / 2) / dd));
}

int ct_write(const char *path_base, const ct_meta *m, uint32_t n, ct_get_fn get, void *ctx)
{
    if (!n || m->n_dig > CT_MAX_DIG || !m->fs)
        return -1;
    int64_t max_abs[8] = { 0 };
    for (uint32_t i = 0; i < n; i++) {
        int32_t v[8];
        uint16_t d;
        get(ctx, i, v, &d);
        for (int c = 0; c < 8; c++) {
            int64_t a = v[c] < 0 ? -(int64_t)v[c] : v[c];
            if (a > max_abs[c])
                max_abs[c] = a;
        }
    }
    uint32_t div[8];
    for (int c = 0; c < 8; c++)
        div[c] = ct_divisor(max_abs[c]);

    char path[512];
    snprintf(path, sizeof path, "%s.cfg", path_base);
    FILE *f = fopen(path, "w");
    if (!f)
        return -1;
    fprintf(f, "%s,%s,1999\r\n", m->station, m->device);
    fprintf(f, "%u,8A,%uD\r\n", 8 + m->n_dig, m->n_dig);
    for (int c = 0; c < 8; c++)
        fprintf(f, "%d,%s,%s,%s,%s,%.9g,0,0,%d,%d,1,1,P\r\n", c + 1, AN_NAME[c], AN_PH[c],
                c == 3 || c == 7 ? "test" : "", AN_UNIT[c], AN_SCALE[c] * div[c], -CT_MAX_VALUE, CT_MAX_VALUE);
    for (unsigned k = 0; k < m->n_dig; k++)
        fprintf(f, "%u,%s,,,0\r\n", k + 1, m->dig_name[k]);
    fprintf(f, "%g\r\n1\r\n%u,%u\r\n", m->line_hz, m->fs, n);
    put_time(f, m->start_wall_ns);
    put_time(f, m->start_wall_ns + (uint64_t)m->trigger_index * 1000000000ull / m->fs);
    fprintf(f, "ASCII\r\n1\r\n");
    int bad = ferror(f);
    if (fclose(f) != 0 || bad)
        return -1;

    snprintf(path, sizeof path, "%s.dat", path_base);
    f = fopen(path, "w");
    if (!f)
        return -1;
    for (uint32_t i = 0; i < n; i++) {
        int32_t v[8];
        uint16_t d;
        get(ctx, i, v, &d);
        fprintf(f, "%u,%llu", i + 1, (unsigned long long)((uint64_t)i * 1000000ull / m->fs));
        for (int c = 0; c < 8; c++)
            fprintf(f, ",%d", div_round(v[c], div[c]));
        for (unsigned k = 0; k < m->n_dig; k++)
            fprintf(f, ",%u", (d >> k) & 1u);
        fputs("\r\n", f);
    }
    bad = ferror(f);
    if (fclose(f) != 0 || bad)
        return -1;
    return 0;
}
