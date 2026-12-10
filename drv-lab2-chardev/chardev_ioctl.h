#ifndef CHARDEV_IOCTL_H
#define CHARDEV_IOCTL_H

#include <linux/ioctl.h>

/* "Магическое число" для нашего драйвера */
#define CHARDEV_MAGIC 0xF1

/* Команда сброса буфера драйвера.
 * _IO — команда без передачи данных (только сам факт вызова).
 * Аргумент 0 — номер команды внутри драйвера.
 */
#define CHARDEV_IOC_RESET _IO(CHARDEV_MAGIC, 0)

#endif /* CHARDEV_IOCTL_H */
