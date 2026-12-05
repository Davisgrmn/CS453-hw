#ifdef __KERNEL__
#include <linux/errno.h>
#include <linux/string.h>
#else
#include <errno.h>
#include <string.h>
#endif

#include "scanner_core.h"

void scanner_core_reset(struct scanner_core *s, const void *data, size_t n)
{
    s->data = data;
    s->length = n;
    s->position = 0;
    s->exhausted = n == 0;
}

void scanner_core_separators(struct scanner_core *s, const void *bytes, size_t n)
{
    const unsigned char *p = bytes;
    size_t i;

    memset(s->separators, 0, sizeof(s->separators));
    for (i = 0; i < n; i++)
        s->separators[p[i] / 8] |= (unsigned char)(1u << (p[i] % 8));
    scanner_core_reset(s, s->data, s->length);
}

void scanner_core_init(struct scanner_core *s, const void *separators, size_t n)
{
    memset(s, 0, sizeof(*s));
    scanner_core_separators(s, separators, n);
}

ssize_t scanner_core_read(struct scanner_core *s, size_t count, size_t *offset)
{
    size_t start;

    if (!count)
        return 0;
    if (s->exhausted)
        return -ENODATA;

    start = s->position;
    *offset = start;
    while (s->position < s->length && s->position - start < count) {
        unsigned char c = s->data[s->position];
        if (s->separators[c / 8] & (1u << (c % 8)))
            break;
        s->position++;
    }
    if (s->position != start)
        return (ssize_t)(s->position - start);

    /* The separator is consumed by the end-of-token read, not the last
     * positive read. Thus an exact-sized final fragment still gets its zero
     * on the following call, and adjacent separators each end an empty token.
     */
    if (s->position < s->length)
        s->position++;
    else
        s->exhausted = 1;
    return 0;
}
