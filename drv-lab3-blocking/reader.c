#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>

#define DEVICE_PATH "/dev/ringbuf"
#define BUF_SIZE    256

int main(int argc, char *argv[])
{
    int fd;
    char buf[BUF_SIZE];
    ssize_t ret;
    int nonblock = 0;

    if (argc > 1 && strcmp(argv[1], "-n") == 0)
        nonblock = 1;

    fd = open(DEVICE_PATH, O_RDONLY | (nonblock ? O_NONBLOCK : 0));
    if (fd < 0) {
        perror("open");
        return 1;
    }

    ret = read(fd, buf, sizeof(buf) - 1);
    if (ret < 0) {
        if (errno == EAGAIN)
            fprintf(stderr, "read: buffer empty (non-blocking)\n");
        else
            perror("read");
        close(fd);
        return 1;
    }

    buf[ret] = '\0';
    printf("Read %zd bytes: [%s]\n", ret, buf);
    close(fd);
    return 0;
}
