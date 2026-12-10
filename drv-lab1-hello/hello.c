#include <linux/module.h>   /* Нужно для всех модулей */
#include <linux/kernel.h>   /* Нужно для KERN_INFO */
#include <linux/init.h>     /* Нужно для module_init/module_exit */

/* Мета-данные модуля */
MODULE_LICENSE("GPL");
MODULE_AUTHOR("Felix Loushkin");
MODULE_DESCRIPTION("First Hello World Kernel Module");
MODULE_VERSION("1.0");

/* Точка входа */
static int __init hello_init(void) {
    printk(KERN_INFO "Hello world 1.\n");
    return 0; /* 0 значит, что модуль успешно загрузился */
}

/* Точка выхода */
static void __exit hello_exit(void) {
    printk(KERN_INFO "Goodbye world 1.\n");
}

/* Регистрируем функции */
module_init(hello_init);
module_exit(hello_exit);
