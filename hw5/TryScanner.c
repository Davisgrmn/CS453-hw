/* Example scanner client, extended to handle empty lines and real errors. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static void fail(const char *what)
{
    perror(what);
    exit(EXIT_FAILURE);
}

int main(int argc, char **argv)
{
    const char *separators = argc > 1 ? argv[1] : ":";
    const char *device = argc > 2 ? argv[2] : "/dev/Scanner";
    char *line = NULL;
    size_t capacity = 0;
    ssize_t length;
    int fd;

    if (argc > 3) {
        fprintf(stderr, "usage: %s [separators [device]]\n", argv[0]);
        return EXIT_FAILURE;
    }
    fd = open(device, O_RDWR);
    if (fd < 0) fail("open scanner");
    if (ioctl(fd, 0, 0) < 0) fail("set separator mode");
    length = (ssize_t)strlen(separators);
    if (write(fd, separators, (size_t)length) != length) fail("write separators");
    while ((length = getline(&line, &capacity, stdin)) >= 0) {
        unsigned char buf[100];
        ssize_t n;
        if (length && line[length - 1] == '\n') length--;
        if (write(fd, line, (size_t)length) != length) fail("write input");
        for (;;) {
            n = read(fd, buf, sizeof(buf));
            if (n < 0) {
                if (errno == ENODATA) break;
                if (errno == EINTR) continue;
                fail("read token");
            }
            if (n) {
                if (fwrite(buf, 1, (size_t)n, stdout) != (size_t)n) fail("stdout");
            } else if (putchar('\n') == EOF) {
                fail("stdout");
            }
        }
    }
    if (ferror(stdin)) fail("stdin");
    free(line);
    if (close(fd)) fail("close scanner");
    if (fflush(stdout)) fail("stdout");
    return EXIT_SUCCESS;
}
