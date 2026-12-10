#include <linux/init.h>
#include <linux/module.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/uaccess.h>

#include "chardev_ioctl.h"

#define DEVICE_NAME "chardev"
#define CLASS_NAME  "chardev_class"
#define BUF_SIZE    1024

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Felix Loushkin");
MODULE_DESCRIPTION("Character device driver with internal buffer");
MODULE_VERSION("1.0");

static int major;
static struct class *chardev_class;
static struct device *chardev_device;
static struct cdev chardev_cdev;

/* Внутренний буфер драйвера */
static char buffer[BUF_SIZE];
static int buffer_len = 0;   /* сколько байт реально записано */
static int open_count = 0;

/* ---------- Точки входа ---------- */

static int chardev_open(struct inode *inode, struct file *file)
{
    open_count++;
    printk(KERN_INFO "chardev: opened (count=%d)\n", open_count);
    return 0;
}

static int chardev_release(struct inode *inode, struct file *file)
{
    open_count--;
    printk(KERN_INFO "chardev: closed (count=%d)\n", open_count);
    return 0;
}

/* read: читаем из внутреннего буфера в user-space */
static ssize_t chardev_read(struct file *file, char __user *buf,
                            size_t count, loff_t *ppos)
{
    size_t to_read;

    if (*ppos >= buffer_len || buffer_len == 0)
        return 0;   /* EOF */

    to_read = min(count, (size_t)(buffer_len - *ppos));

    /* copy_to_user — единственный легальный способ передать данные
     * из kernel space в user space */
    if (copy_to_user(buf, buffer + *ppos, to_read))
        return -EFAULT;

    *ppos += to_read;
    printk(KERN_INFO "chardev: read %zu bytes\n", to_read);
    return to_read;
}

/* write: пишем из user-space во внутренний буфер */
static ssize_t chardev_write(struct file *file, const char __user *buf,
                             size_t count, loff_t *ppos)
{
    size_t to_write;

    if (*ppos >= BUF_SIZE)
        return -ENOSPC;

    to_write = min(count, (size_t)(BUF_SIZE - *ppos));

    if (copy_from_user(buffer + *ppos, buf, to_write))
        return -EFAULT;

    *ppos += to_write;
    if (*ppos > buffer_len)
        buffer_len = *ppos;

    printk(KERN_INFO "chardev: wrote %zu bytes\n", to_write);
    return to_write;
}

/* ioctl: сброс буфера */
static long chardev_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    switch (cmd) {
    case CHARDEV_IOC_RESET:
        memset(buffer, 0, BUF_SIZE);
        buffer_len = 0;
        printk(KERN_INFO "chardev: buffer reset\n");
        return 0;
    default:
        return -ENOTTY;   /* "Inappropriate ioctl for device" */
    }
}

/* Таблица операций — "лицо" драйвера */
static struct file_operations fops = {
    .owner          = THIS_MODULE,
    .open           = chardev_open,
    .release        = chardev_release,
    .read           = chardev_read,
    .write          = chardev_write,
    .unlocked_ioctl = chardev_ioctl,   /* современный вариант ioctl */
};

/* ---------- Init / Exit ---------- */

static int __init chardev_init(void)
{
    dev_t dev_num;
    int ret;

    /* Динамическое выделение major-номера */
    ret = alloc_chrdev_region(&dev_num, 0, 1, DEVICE_NAME);
    if (ret < 0) {
        printk(KERN_ALERT "chardev: alloc region failed: %d\n", ret);
        return ret;
    }
    major = MAJOR(dev_num);

    /* Создаём класс и устройство — это автоматически породит
     * /dev/chardev через udev, без ручного mknod */
    chardev_class = class_create(CLASS_NAME);
    if (IS_ERR(chardev_class)) {
        unregister_chrdev_region(dev_num, 1);
        return PTR_ERR(chardev_class);
    }

    chardev_device = device_create(chardev_class, NULL, dev_num, NULL, DEVICE_NAME);
    if (IS_ERR(chardev_device)) {
        class_destroy(chardev_class);
        unregister_chrdev_region(dev_num, 1);
        return PTR_ERR(chardev_device);
    }

    /* Регистрируем cdev с нашими операциями */
    cdev_init(&chardev_cdev, &fops);
    chardev_cdev.owner = THIS_MODULE;
    ret = cdev_add(&chardev_cdev, dev_num, 1);
    if (ret < 0) {
        device_destroy(chardev_class, dev_num);
        class_destroy(chardev_class);
        unregister_chrdev_region(dev_num, 1);
        return ret;
    }

    memset(buffer, 0, BUF_SIZE);
    printk(KERN_INFO "chardev: registered with major %d\n", major);
    return 0;
}

static void __exit chardev_exit(void)
{
    dev_t dev_num = MKDEV(major, 0);

    cdev_del(&chardev_cdev);
    device_destroy(chardev_class, dev_num);
    class_destroy(chardev_class);
    unregister_chrdev_region(dev_num, 1);

    printk(KERN_INFO "chardev: unregistered\n");
}

module_init(chardev_init);
module_exit(chardev_exit);
