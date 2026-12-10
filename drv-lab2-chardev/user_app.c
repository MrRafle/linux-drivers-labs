#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <sys/ioctl.h>

#include "chardev_ioctl.h"

#define DEVICE_PATH "/dev/chardev"

int main(int argc, char *argv[])
{
    int fd;
    char buf[256];
    ssize_t ret;

    if (argc < 2) {
        printf("Usage: %s <write|read|reset> [data]\n", argv[0]);
        return 1;
    }

    fd = open(DEVICE_PATH, O_RDWR);
    if (fd < 0) {
        perror("open");
        return 1;
    }

    if (strcmp(argv[1], "write") == 0) {
        if (argc < 3) {
            fprintf(stderr, "write requires data argument\n");
            close(fd);
            return 1;
        }
        ret = write(fd, argv[2], strlen(argv[2]));
        if (ret < 0) {
            perror("write");
            close(fd);
            return 1;
        }
        printf("Written %zd bytes\n", ret);

    } else if (strcmp(argv[1], "read") == 0) {
        ret = read(fd, buf, sizeof(buf) - 1);
        if (ret < 0) {
            perror("read");
            close(fd);
            return 1;
        }
        buf[ret] = '\0';
        printf("Read %zd bytes: [%s]\n", ret, buf);

    } else if (strcmp(argv[1], "reset") == 0) {
        ret = ioctl(fd, CHARDEV_IOC_RESET);
        if (ret < 0) {
            perror("ioctl");
            close(fd);
            return 1;
        }
        printf("Buffer reset via ioctl\n");

    } else {
        fprintf(stderr, "Unknown command: %s\n", argv[1]);
        close(fd);
        return 1;
    }

    close(fd);
    return 0;
}
