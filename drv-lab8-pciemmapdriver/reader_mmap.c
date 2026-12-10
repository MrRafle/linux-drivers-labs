#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <string.h>

#define DEVICE_PATH "/dev/pci_net_dev"
#define READ_SIZE   100

int main(void)
{
    int fd;
    unsigned char *mapped;
    int i;

    fd = open(DEVICE_PATH, O_RDONLY);
    if (fd < 0) {
        perror("open");
        return 1;
    }

    /* Отображаем 100 байт из BAR2 */
    mapped = mmap(NULL, READ_SIZE, PROT_READ, MAP_SHARED, fd, 0);
    if (mapped == MAP_FAILED) {
        perror("mmap");
        close(fd);
        return 1;
    }

    printf("Read %d bytes from device:\n", READ_SIZE);
    for (i = 0; i < READ_SIZE; i++) {
        if (i % 16 == 0)
            printf("\n%03x: ", i);
        printf("%02x ", mapped[i]);
    }
    printf("\n\n");

    /* Ищем MAC по сигнатуре: первые 6 байт BAR2 + валидность */
    if (mapped[0] != 0x00 && !(mapped[0] & 0x01)) {
        printf("MAC address found at offset 0x00: "
               "%02x:%02x:%02x:%02x:%02x:%02x\n",
               mapped[0], mapped[1], mapped[2],
               mapped[3], mapped[4], mapped[5]);
    } else {
        printf("MAC not found in first 6 bytes (got %02x)\n", mapped[0]);
    }

    munmap(mapped, READ_SIZE);
    close(fd);
    return 0;
}
