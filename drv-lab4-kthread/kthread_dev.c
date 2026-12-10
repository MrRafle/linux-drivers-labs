#include <linux/init.h>
#include <linux/module.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/uaccess.h>
#include <linux/wait.h>
#include <linux/mutex.h>
#include <linux/kthread.h>
#include <linux/random.h>
#include <linux/delay.h>
#include <linux/slab.h>

#define DEVICE_NAME "kthread_dev"
#define CLASS_NAME  "kthread_class"
#define BUF_SIZE    16   /* размер буфера на каждый процесс (в int'ах) */

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Felix Loushkin");
MODULE_DESCRIPTION("Char driver with per-process buffer filled by kernel thread");
MODULE_VERSION("1.0");

/* ---------- Параметры модуля ---------- */
static int period_ms = 1000;   /* период генерации в миллисекундах */
static int max_val   = 100;    /* максимальное значение (числа от 0 до M) */

module_param(period_ms, int, 0644);
MODULE_PARM_DESC(period_ms, "Generation period in milliseconds");
module_param(max_val, int, 0644);
MODULE_PARM_DESC(max_val, "Maximum generated value (0..M)");

/* ---------- Структура буфера на каждый открытый процесс ---------- */
struct proc_buf {
    struct list_head list;       /* для включения в глобальный список */
    int buffer[BUF_SIZE];        /* кольцевой буфер */
    int read_pos;
    int write_pos;
    int count;                   /* сколько элементов сейчас в буфере */
    wait_queue_head_t wq;        /* очередь ожидания для read */
    struct mutex lock;           /* защита буфера */
};

/* ---------- Глобальные данные драйвера ---------- */
static LIST_HEAD(open_procs);            /* список всех открытых процессов */
static DEFINE_MUTEX(procs_list_lock);    /* защита списка */
static struct task_struct *kthread_task; /* поток-генератор */

static int major;
static struct class  *dev_class;
static struct device *dev_device;
static struct cdev    dev_cdev;

/* ---------- File operations ---------- */

static int mydev_open(struct inode *inode, struct file *filp)
{
    struct proc_buf *pb;

    /* Выделяем буфер для этого процесса */
    pb = kmalloc(sizeof(*pb), GFP_KERNEL);
    if (!pb)
        return -ENOMEM;

    pb->read_pos  = 0;
    pb->write_pos = 0;
    pb->count     = 0;
    init_waitqueue_head(&pb->wq);
    mutex_init(&pb->lock);

    /* Добавляем в глобальный список открытых процессов */
    mutex_lock(&procs_list_lock);
    list_add(&pb->list, &open_procs);
    mutex_unlock(&procs_list_lock);

    /* Сохраняем указатель в private_data — теперь у каждого
     * открытого файла свой собственный контекст */
    filp->private_data = pb;

    printk(KERN_INFO "kthread_dev: opened, new buffer allocated\n");
    return 0;
}

static int mydev_release(struct inode *inode, struct file *filp)
{
    struct proc_buf *pb = filp->private_data;

    /* Убираем из списка и освобождаем память */
    mutex_lock(&procs_list_lock);
    list_del(&pb->list);
    mutex_unlock(&procs_list_lock);

    kfree(pb);
    filp->private_data = NULL;

    printk(KERN_INFO "kthread_dev: closed, buffer freed\n");
    return 0;
}

/*
 * read: возвращает одно int из буфера.
 * Если буфер пуст — блокирует процесс до появления данных.
 */
static ssize_t mydev_read(struct file *filp, char __user *buf,
                          size_t count, loff_t *ppos)
{
    struct proc_buf *pb = filp->private_data;
    int val;

    if (count < sizeof(int))
        return -EINVAL;

    /* Ждём, пока в буфере что-то появится */
    if (wait_event_interruptible(pb->wq, pb->count > 0))
        return -ERESTARTSYS;

    mutex_lock(&pb->lock);

    /* Повторная проверка — на случай race condition */
    if (pb->count == 0) {
        mutex_unlock(&pb->lock);
        return 0;
    }

    val = pb->buffer[pb->read_pos];
    pb->read_pos = (pb->read_pos + 1) % BUF_SIZE;
    pb->count--;

    mutex_unlock(&pb->lock);

    if (copy_to_user(buf, &val, sizeof(val)))
        return -EFAULT;

    return sizeof(val);
}

static struct file_operations fops = {
    .owner   = THIS_MODULE,
    .open    = mydev_open,
    .release = mydev_release,
    .read    = mydev_read,
};

/* ---------- Kernel thread: генератор чисел ---------- */

static int generator_thread(void *data)
{
    printk(KERN_INFO "kthread_dev: generator started, period=%d ms, max=%d\n",
           period_ms, max_val);

    /* kthread_should_stop() — стандартный способ проверки,
     * не пора ли потоку завершаться */
    while (!kthread_should_stop()) {
        int new_val;
        struct proc_buf *pb;

        msleep(period_ms);

        /* Генерируем число от 0 до max_val */
        new_val = get_random_u32() % (max_val + 1);

        /* Раскладываем его по буферам всех открытых процессов */
        mutex_lock(&procs_list_lock);
        list_for_each_entry(pb, &open_procs, list) {
            mutex_lock(&pb->lock);
            if (pb->count < BUF_SIZE) {
                pb->buffer[pb->write_pos] = new_val;
                pb->write_pos = (pb->write_pos + 1) % BUF_SIZE;
                pb->count++;
                /* Будим процесс, если он спит в read() */
                wake_up_interruptible(&pb->wq);
            }
            /* Если буфер полон — просто пропускаем (число теряется) */
            mutex_unlock(&pb->lock);
        }
        mutex_unlock(&procs_list_lock);
    }

    printk(KERN_INFO "kthread_dev: generator stopped\n");
    return 0;
}

/* ---------- Init / Exit ---------- */

static int __init mydev_init(void)
{
    dev_t dev_num;
    int ret;

    if (max_val < 0) {
        printk(KERN_ERR "kthread_dev: max_val must be >= 0\n");
        return -EINVAL;
    }
    if (period_ms <= 0) {
        printk(KERN_ERR "kthread_dev: period_ms must be > 0\n");
        return -EINVAL;
    }

    ret = alloc_chrdev_region(&dev_num, 0, 1, DEVICE_NAME);
    if (ret < 0)
        return ret;
    major = MAJOR(dev_num);

    dev_class = class_create(CLASS_NAME);
    if (IS_ERR(dev_class)) {
        unregister_chrdev_region(dev_num, 1);
        return PTR_ERR(dev_class);
    }

    dev_device = device_create(dev_class, NULL, dev_num, NULL, DEVICE_NAME);
    if (IS_ERR(dev_device)) {
        class_destroy(dev_class);
        unregister_chrdev_region(dev_num, 1);
        return PTR_ERR(dev_device);
    }

    cdev_init(&dev_cdev, &fops);
    dev_cdev.owner = THIS_MODULE;
    ret = cdev_add(&dev_cdev, dev_num, 1);
    if (ret < 0) {
        device_destroy(dev_class, dev_num);
        class_destroy(dev_class);
        unregister_chrdev_region(dev_num, 1);
        return ret;
    }

    /* Запускаем поток-генератор */
    kthread_task = kthread_run(generator_thread, NULL, "kthread_dev_gen");
    if (IS_ERR(kthread_task)) {
        cdev_del(&dev_cdev);
        device_destroy(dev_class, dev_num);
        class_destroy(dev_class);
        unregister_chrdev_region(dev_num, 1);
        return PTR_ERR(kthread_task);
    }

    printk(KERN_INFO "kthread_dev: registered, major=%d\n", major);
    return 0;
}

static void __exit mydev_exit(void)
{
    dev_t dev_num = MKDEV(major, 0);

    /* Сначала останавливаем поток */
    if (kthread_task)
        kthread_stop(kthread_task);

    cdev_del(&dev_cdev);
    device_destroy(dev_class, dev_num);
    class_destroy(dev_class);
    unregister_chrdev_region(dev_num, 1);

    printk(KERN_INFO "kthread_dev: unregistered\n");
}

module_init(mydev_init);
module_exit(mydev_exit);
