/* The few C functions mbedTLS needs inside mcptls.library, which links no C library (as
 * src/lib/mcplib_crt.c for mcp.library, whose memory and string functions are compiled in here
 * too: the same source, nothing shared at run time). Listed by `nm -u` of the private mbedTLS:
 * calloc, free, clock_gettime, time, gmtime, snprintf, strstr.
 *
 * - calloc and free are never called: mcp_tls.c gives mbedTLS its arena allocator before the first
 *   allocation (mbedtls_platform_set_calloc_free). They exist for the link and refuse.
 * - time from dos.library's DateStamp (1/50 s, the system clock, which AROS usually keeps as local
 *   time: TLS uses it for the TLS 1.2 hello's time field and ticket ages, not for security).
 * - snprintf: the conversions mbedTLS uses (%s %d %u %x %X %c %p, flags 0 and -, width, l). */
#include <exec/types.h>
#include <dos/dos.h>
#define __NOLIBBASE__
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdarg.h>
#include <stddef.h>
#include <time.h>

extern struct DosLibrary *DOSBase;

void *calloc(size_t n, size_t s) { (void)n; (void)s; return NULL; }
void free(void *p) { (void)p; }

#define AMIGA_TO_UNIX 252460800UL      /* 1978-01-01 - 1970-01-01, in seconds */

static unsigned long now_ticks(unsigned long *ticks)
{
    struct DateStamp ds;
    DateStamp(&ds);
    *ticks = (unsigned long)ds.ds_Tick % TICKS_PER_SECOND;
    return AMIGA_TO_UNIX + (unsigned long)ds.ds_Days * 86400UL + (unsigned long)ds.ds_Minute * 60UL +
           (unsigned long)ds.ds_Tick / TICKS_PER_SECOND;
}

time_t time(time_t *t)
{
    unsigned long k, s = now_ticks(&k);
    if (t) *t = (time_t)s;
    return (time_t)s;
}

int clock_gettime(clockid_t c, struct timespec *ts)
{
    unsigned long k, s = now_ticks(&k);
    (void)c;
    ts->tv_sec = (time_t)s;
    ts->tv_nsec = (long)(k * (1000000000UL / TICKS_PER_SECOND));
    return 0;
}

/* Days since 1970-01-01 to a civil date (H. Hinnant's algorithm), no tables. */
struct tm *gmtime(const time_t *t)
{
    static struct tm r;
    long s = (long)*t, days = s / 86400, rem = s % 86400, era, doe, yoe, doy, mp, y, m, d;
    if (rem < 0) { rem += 86400; days--; }
    r.tm_hour = (int)(rem / 3600); r.tm_min = (int)(rem % 3600 / 60); r.tm_sec = (int)(rem % 60);
    r.tm_wday = (int)((days % 7 + 11) % 7);                 /* 1970-01-01 was a Thursday */
    days += 719468;
    era = (days >= 0 ? days : days - 146096) / 146097;
    doe = days - era * 146097;
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = yoe + era * 400;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2) y++;
    r.tm_year = (int)(y - 1900); r.tm_mon = (int)(m - 1); r.tm_mday = (int)d;
    r.tm_yday = 0; r.tm_isdst = 0;
    return &r;
}

char *strstr(const char *h, const char *n)
{
    const char *a, *b;
    if (!*n) return (char *)h;
    for (; *h; h++) {
        for (a = h, b = n; *a && *b && *a == *b; a++, b++) ;
        if (!*b) return (char *)h;
    }
    return NULL;
}

/* Bounded output: what does not fit is counted, not written; the result is the full length. */
typedef struct { char *b; size_t cap, n; } out_t;
static void put(out_t *o, char c) { if (o->n + 1 < o->cap) o->b[o->n] = c; o->n++; }

int vsnprintf(char *b, size_t cap, const char *f, va_list ap)
{
    out_t o = { b, cap, 0 };
    for (; *f; f++) {
        char d[24];
        const char *s;
        int width = 0, left = 0, zero = 0, lng = 0, k = 0, len;
        unsigned long u;
        if (*f != '%') { put(&o, *f); continue; }
        f++;
        for (;; f++) { if (*f == '-') left = 1; else if (*f == '0') zero = 1; else break; }
        while (*f >= '0' && *f <= '9') width = width * 10 + (*f++ - '0');
        while (*f == 'l' || *f == 'z' || *f == 'h') { if (*f != 'h') lng = 1; f++; }
        switch (*f) {
        case 's':
            s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            for (len = 0; s[len]; len++) ;
            if (!left) while (width-- > len) put(&o, ' ');
            while (*s) put(&o, *s++);
            if (left) while (width-- > len) put(&o, ' ');
            continue;
        case 'c':
            put(&o, (char)va_arg(ap, int));
            continue;
        case 'd': case 'i': {
            long v = lng ? va_arg(ap, long) : va_arg(ap, int);
            int neg = v < 0;
            u = neg ? 0UL - (unsigned long)v : (unsigned long)v;
            do d[k++] = (char)('0' + u % 10); while ((u /= 10) != 0);
            if (neg) d[k++] = '-';
            break;
        }
        case 'u': case 'x': case 'X': case 'p': {
            unsigned base = *f == 'u' ? 10 : 16;
            const char *dig = *f == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
            u = *f == 'p' ? (unsigned long)va_arg(ap, void *) : lng ? va_arg(ap, unsigned long) : va_arg(ap, unsigned);
            do d[k++] = dig[u % base]; while ((u /= base) != 0);
            break;
        }
        case '%':
            put(&o, '%');
            continue;
        default:
            if (!*f) f--;
            continue;
        }
        len = k;
        if (!left) while (width-- > len) put(&o, zero ? '0' : ' ');
        while (k) put(&o, d[--k]);
        if (left) while (width-- > len) put(&o, ' ');
    }
    if (cap) o.b[o.n < cap ? o.n : cap - 1] = 0;
    return (int)o.n;
}

int snprintf(char *b, size_t cap, const char *f, ...)
{
    va_list ap;
    int n;
    va_start(ap, f);
    n = vsnprintf(b, cap, f, ap);
    va_end(ap);
    return n;
}
