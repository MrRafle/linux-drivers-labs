#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>

#define DEVICE_PATH "/dev/kthread_dev"

int main(int argc, char *argv[])
{
    int fd;
    int val;
    ssize_t ret;
    int max_reads = 5;   /* по умолчанию читаем 5 чисел */

    if (argc > 1)
        max_reads = atoi(argv[1]);

    fd = open(DEVICE_PATH, O_RDONLY);
    if (fd < 0) {
        perror("open");
        return 1;
    }

    printf("Reading %d values from %s...\n", max_reads, DEVICE_PATH);

    while (max_reads > 0) {
        ret = read(fd, &val, sizeof(val));
        if (ret < 0) {
            perror("read");
            break;
        }
        if (ret == 0) {
            printf("EOF\n");
            break;
        }
        printf("Got value: %d\n", val);
        max_reads--;
    }

    close(fd);
    return 0;
}
