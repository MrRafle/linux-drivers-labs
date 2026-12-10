#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>

#define DEVICE_PATH "/dev/ringbuf"

int main(int argc, char *argv[])
{
    int fd;
    ssize_t ret;
    int nonblock = 0;

    if (argc < 2) {
        printf("Usage: %s [-n] <message>\n", argv[0]);
        printf("  -n  non-blocking mode\n");
        return 1;
    }

    if (strcmp(argv[1], "-n") == 0) {
        nonblock = 1;
        if (argc < 3) {
            fprintf(stderr, "message required\n");
            return 1;
        }
    }

    fd = open(DEVICE_PATH, O_WRONLY | (nonblock ? O_NONBLOCK : 0));
    if (fd < 0) {
        perror("open");
        return 1;
    }

    ret = write(fd, argv[argc - 1], strlen(argv[argc - 1]));
    if (ret < 0) {
        if (errno == EAGAIN)
            fprintf(stderr, "write: buffer full (non-blocking)\n");
        else
            perror("write");
        close(fd);
        return 1;
    }

    printf("Written %zd bytes: [%s]\n", ret, argv[argc - 1]);
    close(fd);
    return 0;
}
