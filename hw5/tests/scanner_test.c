#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "scanner_core.h"

static const char *device_path;
static unsigned cases;
static const unsigned char defaults[] = {' ', '\t', '\n', '\r'};
typedef struct {
    int fd, separators_next;
    struct scanner_core state;
    unsigned char *data;
} Handle;

static Handle *open_scanner(void)
{
    Handle *h = calloc(1, sizeof(*h));
    assert(h);
    h->fd = -1;
    if (device_path) {
        h->fd = open(device_path, O_RDWR);
        if (h->fd < 0) { perror(device_path); exit(1); }
    } else {
        scanner_core_init(&h->state, defaults, sizeof(defaults));
    }
    return h;
}

static void close_scanner(Handle *h)
{
    if (device_path) assert(close(h->fd) == 0);
    free(h->data);
    free(h);
}

static int control(Handle *h, unsigned request)
{
    if (device_path) return ioctl(h->fd, request, 0);
    if (request) { errno = ENOTTY; return -1; }
    h->separators_next = 1;
    return 0;
}

static ssize_t send_bytes(Handle *h, const void *data, size_t n)
{
    unsigned char *copy;
    if (device_path) return write(h->fd, data, n);
    copy = n ? malloc(n) : NULL;
    assert(!n || copy);
    if (n) memcpy(copy, data, n);
    if (h->separators_next) {
        scanner_core_separators(&h->state, copy, n);
        h->separators_next = 0;
        free(copy);
    } else {
        free(h->data);
        h->data = copy;
        scanner_core_reset(&h->state, copy, n);
    }
    return (ssize_t)n;
}

static ssize_t receive(Handle *h, void *data, size_t n)
{
    size_t offset = 0;
    ssize_t result;
    if (device_path) return read(h->fd, data, n);
    result = scanner_core_read(&h->state, n, &offset);
    if (result < 0) { errno = (int)-result; return -1; }
    if (result) memcpy(data, h->data + offset, (size_t)result);
    return result;
}

static void separators(Handle *h, const void *bytes, size_t n)
{
    assert(control(h, 0) == 0);
    assert(send_bytes(h, bytes, n) == (ssize_t)n);
}

static void end_of_data(Handle *h)
{
    unsigned char buf[32];
    for (int i = 0; i < 3; i++) {
        memset(buf, 0xa5, sizeof(buf));
        errno = 0;
        assert(receive(h, buf, sizeof(buf)) == -1 && errno == ENODATA);
        for (size_t j = 0; j < sizeof(buf); j++) assert(buf[j] == 0xa5);
    }
    assert(receive(h, NULL, 0) == 0); // Even EOF does not change zero-read rules.
}

/* Independent reference: split the complete input into fields first, then
 * verify the driver's incremental reads against each complete field. No
 * reference state machine shares scanner_core_read's implementation.
 */
static void verify(Handle *h, const unsigned char *input, size_t length,
                   const unsigned char *sep, size_t nsep, size_t chunk)
{
    unsigned char table[256] = {0};
    size_t start = 0;
    assert(chunk > 0 && chunk <= 32);
    for (size_t i = 0; i < nsep; i++) table[sep[i]] = 1;
    if (length) {
        for (size_t end = 0; end <= length; end++) {
            if (end < length && !table[input[end]]) continue;
            size_t used = 0, token_length = end - start;
            unsigned char buf[40];
            assert(receive(h, NULL, 0) == 0);
            while (used < token_length) {
                size_t wanted = token_length - used;
                if (wanted > chunk) wanted = chunk;
                memset(buf, 0xa5, sizeof(buf));
                ssize_t n = receive(h, buf, chunk);
                assert(n == (ssize_t)wanted);
                assert(memcmp(buf, input + start + used, wanted) == 0);
                for (size_t j = wanted; j < sizeof(buf); j++) assert(buf[j] == 0xa5);
                used += wanted;
            }
            memset(buf, 0xa5, sizeof(buf));
            assert(receive(h, buf, chunk) == 0);
            for (size_t j = 0; j < sizeof(buf); j++) assert(buf[j] == 0xa5);
            start = end + 1;
        }
    }
    end_of_data(h);
}

static void example(const void *input, size_t length, const void *sep, size_t nsep)
{
    const size_t chunks[] = {1, 2, 3, 7, 16, 32};
    Handle *h = open_scanner();
    separators(h, sep, nsep);
    for (size_t i = 0; i < sizeof(chunks) / sizeof(chunks[0]); i++) {
        assert(send_bytes(h, input, length) == (ssize_t)length);
        verify(h, input, length, sep, nsep, chunks[i]);
        cases++;
    }
    close_scanner(h);
}

static void fixed_cases(void)
{
    example(NULL, 0, ":", 1);
    example("abc", 3, ":", 1);
    example("a:b:ccc", 7, ":", 1);
    example(":a::b:", 6, ":", 1);
    example(":", 1, ":", 1);
    example("::::", 4, ":", 1);
    example("hello world", 11, NULL, 0);
    example("abc", 3, "aaabcc", 6);
    {
        const unsigned char input[] = {0, 'a', 0, 'b', 255, ':', 0};
        const unsigned char sep[] = {0, 255};
        example(input, sizeof(input), sep, sizeof(sep));
        example(input, sizeof(input), ":", 1);
        example(input, sizeof(input), NULL, 0);
    }
    {
        unsigned char bytes[256];
        for (int i = 0; i < 256; i++) bytes[i] = (unsigned char)i;
        example(bytes, sizeof(bytes), bytes, sizeof(bytes));
        example(bytes, sizeof(bytes), NULL, 0);
    }
    {
        unsigned char *large = malloc(16384);
        assert(large);
        memset(large, 'x', 16384);
        large[4096] = ':';
        large[8192] = 0;
        example(large, 16384, ":", 1);
        free(large);
    }
}

static void state_changes(void)
{
    Handle *a = open_scanner(), *b = open_scanner();
    unsigned char buf[32];
    const unsigned char text[] = "a b\tc\nd\re";
    end_of_data(a);
    assert(send_bytes(a, text, sizeof(text) - 1) == (ssize_t)sizeof(text) - 1);
    verify(a, text, sizeof(text) - 1, defaults, sizeof(defaults), 2);
    separators(a, ":", 1);
    separators(b, ",", 1);
    assert(send_bytes(a, "old:tail", 8) == 8);
    assert(send_bytes(b, "u,v", 3) == 3);
    assert(receive(a, buf, 1) == 1 && buf[0] == 'o');
    assert(send_bytes(a, "new:data", 8) == 8); // Replace while inside a token.
    verify(a, (const unsigned char *)"new:data", 8, (const unsigned char *)":", 1, 3);
    verify(b, (const unsigned char *)"u,v", 3, (const unsigned char *)",", 1, 3);
    assert(send_bytes(a, "one:two", 7) == 7);
    assert(receive(a, buf, 32) == 3);
    assert(send_bytes(a, "z", 1) == 1); // Replace with an end-of-token pending.
    verify(a, (const unsigned char *)"z", 1, (const unsigned char *)":", 1, 3);
    assert(send_bytes(a, "x:y,z", 5) == 5);
    assert(receive(a, buf, 1) == 1);
    separators(a, ",", 1); // Changing separators restarts existing input.
    verify(a, (const unsigned char *)"x:y,z", 5, (const unsigned char *)",", 1, 3);
    assert(control(a, 0) == 0);
    errno = 0;
    assert(control(a, 42) == -1 && errno == ENOTTY);
    assert(send_bytes(a, ":", 1) == 1); // Invalid ioctl did not cancel the mode.
    assert(send_bytes(a, "k:l", 3) == 3);
    verify(a, (const unsigned char *)"k:l", 3, (const unsigned char *)":", 1, 2);
    assert(send_bytes(a, NULL, 0) == 0); // A zero write clears input.
    end_of_data(a);
    close_scanner(a);
    close_scanner(b);
    // Closing an instance never changes the defaults for a new open.
    a = open_scanner();
    assert(send_bytes(a, text, sizeof(text) - 1) == (ssize_t)sizeof(text) - 1);
    verify(a, text, sizeof(text) - 1, defaults, sizeof(defaults), 32);
    close_scanner(a);
    cases++;
}

static uint32_t random_state = 0x13572468u;
static uint32_t next_random(void)
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}

static void randomized(void)
{
    Handle *h = open_scanner();
    for (unsigned i = 0; i < 1000; i++) {
        unsigned char input[128], sep[16];
        size_t length = next_random() % 129, nsep = next_random() % 17;
        for (size_t j = 0; j < length; j++) input[j] = (unsigned char)next_random();
        for (size_t j = 0; j < nsep; j++) sep[j] = (unsigned char)next_random();
        separators(h, sep, nsep);
        assert(send_bytes(h, input, length) == (ssize_t)length);
        verify(h, input, length, sep, nsep, 1 + next_random() % 32);
        cases++;
    }
    close_scanner(h);
}

static void faults_and_dup(void)
{
    Handle *h = open_scanner();
    unsigned char buf[32];
    long page = sysconf(_SC_PAGESIZE);
    unsigned char *guard = mmap(NULL, (size_t)page * 2, PROT_READ | PROT_WRITE,
                                MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(guard != MAP_FAILED);
    assert(mprotect(guard + page, (size_t)page, PROT_NONE) == 0);
    separators(h, ":", 1);
    assert(send_bytes(h, "abcdefgh", 8) == 8);
    // The first four bytes are writable; the remaining four fault mid-copy.
    errno = 0;
    assert(read(h->fd, guard + page - 4, 8) == -1 && errno == EFAULT);
    assert(receive(h, buf, 8) == 8 && memcmp(buf, "abcdefgh", 8) == 0);
    assert(receive(h, buf, 8) == 0);
    end_of_data(h);
    assert(send_bytes(h, "preserved", 9) == 9);
    errno = 0;
    assert(write(h->fd, guard + page - 4, 8) == -1 && errno == EFAULT);
    verify(h, (const unsigned char *)"preserved", 9, (const unsigned char *)":", 1, 4);
    assert(control(h, 0) == 0);
    errno = 0;
    assert(write(h->fd, guard + page - 4, 8) == -1 && errno == EFAULT);
    assert(send_bytes(h, ",", 1) == 1); // Failed separator write keeps mode armed.
    assert(send_bytes(h, "a,b", 3) == 3);
    verify(h, (const unsigned char *)"a,b", 3, (const unsigned char *)",", 1, 2);
    assert(send_bytes(h, "abcdef", 6) == 6);
    int second = dup(h->fd);
    assert(second >= 0);
    assert(read(second, buf, 2) == 2 && memcmp(buf, "ab", 2) == 0);
    assert(receive(h, buf, 32) == 4 && memcmp(buf, "cdef", 4) == 0);
    assert(read(second, buf, 32) == 0);
    end_of_data(h);
    errno = 0;
    assert(lseek(h->fd, 0, SEEK_SET) == -1 && errno == ESPIPE);
    assert(close(second) == 0);
    assert(munmap(guard, (size_t)page * 2) == 0);
    close_scanner(h);
    cases++;
}

static void *independent_instance(void *arg)
{
    unsigned char sep = *(unsigned char *)arg;
    unsigned char input[] = {'a', 0, 'b', 'c'};
    unsigned char buf[8];
    input[1] = sep;
    Handle *h = open_scanner();
    separators(h, &sep, 1);
    for (int i = 0; i < 200; i++) {
        assert(send_bytes(h, input, sizeof(input)) == (ssize_t)sizeof(input));
        assert(receive(h, buf, 8) == 1 && buf[0] == 'a');
        assert(receive(h, buf, 8) == 0);
        assert(receive(h, buf, 8) == 2 && memcmp(buf, "bc", 2) == 0);
        assert(receive(h, buf, 8) == 0);
        end_of_data(h);
    }
    close_scanner(h);
    return NULL;
}

static void concurrent_instances(void)
{
    pthread_t threads[4];
    unsigned char sep[] = {0, ':', ',', 255};
    for (int i = 0; i < 4; i++) assert(pthread_create(&threads[i], NULL, independent_instance, &sep[i]) == 0);
    for (int i = 0; i < 4; i++) assert(pthread_join(threads[i], NULL) == 0);
    cases++;
}

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "--device") == 0) device_path = argv[2];
    else if (argc != 1) { fprintf(stderr, "usage: %s [--device /dev/Scanner]\n", argv[0]); return 1; }
    alarm(120);
    fixed_cases();
    puts("PASS: binary bytes, empty fields, all separators, chunk boundaries, large input");
    state_changes();
    puts("PASS: defaults, independent opens, replacement writes, ioctl state, zero-length I/O");
    randomized();
    puts("PASS: 1,000 randomized inputs compared with full-input token reference");
    concurrent_instances();
    puts("PASS: four concurrent independent scanners, 200 replacements each");
    if (device_path) {
        faults_and_dup();
        puts("PASS: partial user-copy faults, state rollback, dup cursor, nonseekable device");
    }
    printf("%s scanner tests passed (%u cases).\n", device_path ? "Kernel-device" : "User-space core", cases);
    return 0;
}
