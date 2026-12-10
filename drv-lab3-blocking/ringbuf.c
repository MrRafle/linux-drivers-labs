#include <linux/init.h>
#include <linux/module.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/uaccess.h>
#include <linux/wait.h>
#include <linux/mutex.h>

#define DEVICE_NAME "ringbuf"
#define CLASS_NAME  "ringbuf_class"
#define BUF_SIZE    64

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Felix Loushkin");
MODULE_DESCRIPTION("Character driver with blocking/non-blocking ring buffer");
MODULE_VERSION("1.0");

/* Кольцевой буфер */
static char buffer[BUF_SIZE];
static int read_pos = 0;
static int write_pos = 0;
static int count = 0;  /* сколько байт в буфере */

static DEFINE_MUTEX(buf_mutex);
static DECLARE_WAIT_QUEUE_HEAD(read_wq);
static DECLARE_WAIT_QUEUE_HEAD(write_wq);

static int major;
static struct class *ringbuf_class;
static struct device *ringbuf_device;
static struct cdev ringbuf_cdev;

static int ringbuf_open(struct inode *inode, struct file *file)
{
    printk(KERN_INFO "ringbuf: opened\n");
    return 0;
}

static int ringbuf_release(struct inode *inode, struct file *file)
{
    printk(KERN_INFO "ringbuf: closed\n");
    return 0;
}

/* Блокирующее/неблокирующее чтение */
static ssize_t ringbuf_read(struct file *file, char __user *buf,
                            size_t count_len, loff_t *ppos)
{
    size_t to_read;
    int ret;
    int i;

    /* Неблокирующий режим: если данных нет, возвращаем -EAGAIN */
    if (count == 0 && (file->f_flags & O_NONBLOCK))
        return -EAGAIN;

    /* Ждём, пока в буфере появятся данные */
    ret = wait_event_interruptible(read_wq, count > 0);
    if (ret)
        return -ERESTARTSYS;

    if (mutex_lock_interruptible(&buf_mutex))
        return -ERESTARTSYS;

    /* Проверяем ещё раз после получения мьютекса */
    if (count == 0) {
        mutex_unlock(&buf_mutex);
        if (file->f_flags & O_NONBLOCK)
            return -EAGAIN;
        return 0;
    }

    to_read = min(count_len, (size_t)count);

    /* Копируем данные по одному байту, учитывая кольцевую структуру */
    for (i = 0; i < to_read; i++) {
        if (put_user(buffer[read_pos], buf + i)) {
            mutex_unlock(&buf_mutex);
            return -EFAULT;
        }
        read_pos = (read_pos + 1) % BUF_SIZE;
        count--;
    }

    printk(KERN_INFO "ringbuf: read %zu bytes\n", to_read);
    mutex_unlock(&buf_mutex);

    /* Будим писателей — освободили место */
    wake_up_interruptible(&write_wq);
    return to_read;
}

/* Блокирующая запись */
static ssize_t ringbuf_write(struct file *file, const char __user *buf,
                             size_t count_len, loff_t *ppos)
{
    size_t to_write;
    int ret;
    int i;

    /* Неблокирующий режим: если буфер полон, возвращаем -EAGAIN */
    if (count == BUF_SIZE && (file->f_flags & O_NONBLOCK))
        return -EAGAIN;

    /* Ждём, пока в буфере появится место */
    ret = wait_event_interruptible(write_wq, count < BUF_SIZE);
    if (ret)
        return -ERESTARTSYS;

    if (mutex_lock_interruptible(&buf_mutex))
        return -ERESTARTSYS;

    /* Проверяем ещё раз после получения мьютекса */
    if (count == BUF_SIZE) {
        mutex_unlock(&buf_mutex);
        if (file->f_flags & O_NONBLOCK)
            return -EAGAIN;
        return 0;
    }

    to_write = min(count_len, (size_t)(BUF_SIZE - count));

    /* Копируем данные по одному байту, учитывая кольцевую структуру */
    for (i = 0; i < to_write; i++) {
        char c;
        if (get_user(c, buf + i)) {
            mutex_unlock(&buf_mutex);
            return -EFAULT;
        }
        buffer[write_pos] = c;
        write_pos = (write_pos + 1) % BUF_SIZE;
        count++;
    }

    printk(KERN_INFO "ringbuf: wrote %zu bytes\n", to_write);
    mutex_unlock(&buf_mutex);

    /* Будим читателей — появились данные */
    wake_up_interruptible(&read_wq);
    return to_write;
}

static struct file_operations fops = {
    .owner   = THIS_MODULE,
    .open    = ringbuf_open,
    .release = ringbuf_release,
    .read    = ringbuf_read,
    .write   = ringbuf_write,
};

static int __init ringbuf_init(void)
{
    dev_t dev_num;
    int ret;

    /* Динамическое выделение major-номера */
    ret = alloc_chrdev_region(&dev_num, 0, 1, DEVICE_NAME);
    if (ret < 0)
        return ret;
    major = MAJOR(dev_num);

    /* Автоматическое создание /dev/ringbuf через udev */
    ringbuf_class = class_create(CLASS_NAME);
    if (IS_ERR(ringbuf_class)) {
        unregister_chrdev_region(dev_num, 1);
        return PTR_ERR(ringbuf_class);
    }

    ringbuf_device = device_create(ringbuf_class, NULL, dev_num, NULL, DEVICE_NAME);
    if (IS_ERR(ringbuf_device)) {
        class_destroy(ringbuf_class);
        unregister_chrdev_region(dev_num, 1);
        return PTR_ERR(ringbuf_device);
    }

    cdev_init(&ringbuf_cdev, &fops);
    ringbuf_cdev.owner = THIS_MODULE;
    ret = cdev_add(&ringbuf_cdev, dev_num, 1);
    if (ret < 0) {
        device_destroy(ringbuf_class, dev_num);
        class_destroy(ringbuf_class);
        unregister_chrdev_region(dev_num, 1);
        return ret;
    }

    printk(KERN_INFO "ringbuf: registered with major %d\n", major);
    return 0;
}

static void __exit ringbuf_exit(void)
{
    dev_t dev_num = MKDEV(major, 0);

    cdev_del(&ringbuf_cdev);
    device_destroy(ringbuf_class, dev_num);
    class_destroy(ringbuf_class);
    unregister_chrdev_region(dev_num, 1);

    printk(KERN_INFO "ringbuf: unregistered\n");
}

module_init(ringbuf_init);
module_exit(ringbuf_exit);
