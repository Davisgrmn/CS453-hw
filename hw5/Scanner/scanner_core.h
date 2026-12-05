#ifndef SCANNER_CORE_H
#define SCANNER_CORE_H

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include <stddef.h>
#include <sys/types.h>
#endif

/* No allocation, user pointers, or kernel APIs in the scanner algorithm.
 * The caller owns data and must retain it until the next reset/destruction.
 */
struct scanner_core {
    unsigned char separators[32]; /* One bit for each of the 256 byte values. */
    const unsigned char *data;
    size_t length;
    size_t position;
    int exhausted;
};

void scanner_core_init(struct scanner_core *s, const void *separators, size_t n);
void scanner_core_separators(struct scanner_core *s, const void *bytes, size_t n);
void scanner_core_reset(struct scanner_core *s, const void *data, size_t n);

/* Positive result: data[offset..offset+result) is the next token fragment.
 * Zero: one token has ended. -ENODATA: the input is exhausted.
 * count==0 returns zero without changing state, as a zero-length read should.
 * Adjacent/leading/trailing separators preserve empty fields. Empty input
 * has no tokens. A caller can run this on a state copy and commit that copy
 * only after successfully delivering the indicated bytes.
 */
ssize_t scanner_core_read(struct scanner_core *s, size_t count, size_t *offset);

#endif
