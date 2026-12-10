#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/pci.h>
#include <linux/io.h>      /* Для ioremap / iounmap */
#include <linux/ioport.h>  /* Для request_mem_region */

#define MY_VENDOR_ID 0x10ec
#define MY_DEVICE_ID 0x8168

/* Таблица поддерживаемых устройств */
static const struct pci_device_id pci_net_tbl[] = {
    { PCI_DEVICE(MY_VENDOR_ID, MY_DEVICE_ID) },
    { 0, } /* Обязательный завершающий элемент */
};

MODULE_DEVICE_TABLE(pci, pci_net_tbl);
MODULE_LICENSE("GPL");
MODULE_AUTHOR("Felix Loushkin");
MODULE_DESCRIPTION("Minimal PCI Network Driver for Lab");

/* Номер BAR (Base Address Register), где лежит память устройства. */
#define MY_PCI_BAR 2 

static int pci_net_probe(struct pci_dev *dev, const struct pci_device_id *ent) 
{
    unsigned long port_addr;
    unsigned long len;
    void __iomem *mapped_mem;
    int i;
    unsigned char __iomem *ptr;

    pr_info("pci_net: Probe started for device %04x:%04x\n", dev->vendor, dev->device);

    /* 1. Активируем PCI устройство (включаем память и IO) */
    if (pci_enable_device(dev)) {
        pr_err("pci_net: Failed to enable PCI device\n");
        return -EIO;
    }

    /* 2. Получаем физический адрес и длину области памяти из BAR */
    port_addr = pci_resource_start(dev, MY_PCI_BAR);
    len       = pci_resource_len(dev, MY_PCI_BAR);

    if (port_addr == 0 || len == 0) {
        pr_err("pci_net: BAR %d is not valid (addr=0x%lx, len=0x%lx)\n", MY_PCI_BAR, port_addr, len);
        pci_disable_device(dev);
        return -ENODEV;
    }

    /* 3. Проверяем, что это именно область памяти (MEM), а не портов (IO) */
    if (!(pci_resource_flags(dev, MY_PCI_BAR) & IORESOURCE_MEM)) {
        pr_err("pci_net: BAR %d is not a memory resource\n", MY_PCI_BAR);
        pci_disable_device(dev);
        return -ENODEV;
    }

    /* 4. Резервируем область памяти, чтобы никто другой её не занял */
    if (!request_mem_region(port_addr, len, "pci_net_driver")) {
        pr_err("pci_net: Failed to request memory region 0x%lx\n", port_addr);
        pci_disable_device(dev);
        return -EBUSY;
    }

    /* 5. Отображаем физическую память устройства в виртуальное адресное пространство ядра */
    mapped_mem = ioremap(port_addr, len);
    if (!mapped_mem) {
        pr_err("pci_net: Failed to ioremap memory\n");
        release_mem_region(port_addr, len);
        pci_disable_device(dev);
        return -ENOMEM;
    }

    pr_info("pci_net: Successfully mapped BAR %d: phys=0x%lx, virt=%p, len=0x%lx\n", 
            MY_PCI_BAR, port_addr, mapped_mem, len);

    /* 6. Эвристический поиск MAC-адреса */
    ptr = (unsigned char __iomem *)mapped_mem;
    for (i = 0; i < len - 6; i++) {
        /* Ищем байт 0x70  */
        if (ioread8(ptr + i) == 0x70) {
            pr_info("pci_net: Found potential MAC marker at offset %d\n", i);
            pr_info("pci_net: MAC bytes: %02x %02x %02x %02x %02x %02x\n",
                    ioread8(ptr + i), ioread8(ptr + i + 1), ioread8(ptr + i + 2),
                    ioread8(ptr + i + 3), ioread8(ptr + i + 4), ioread8(ptr + i + 5));
            break; 
        }
    }

    /* Сохраняем указатель на отображенную память в структуре устройства */
    pci_set_drvdata(dev, mapped_mem);

    pr_info("pci_net: Probe completed successfully\n");
    return 0;
}

static void pci_net_remove(struct pci_dev *dev)
{
    void __iomem *mapped_mem = pci_get_drvdata(dev);
    unsigned long port_addr = pci_resource_start(dev, MY_PCI_BAR);
    unsigned long len = pci_resource_len(dev, MY_PCI_BAR);

    pr_info("pci_net: Remove started\n");

    if (mapped_mem) {
        iounmap(mapped_mem);
        pr_info("pci_net: Memory unmapped\n");
    }

    if (port_addr && len) {
        release_mem_region(port_addr, len);
        pr_info("pci_net: Memory region released\n");
    }

    pci_disable_device(dev);
    pr_info("pci_net: Device disabled and removed\n");
}

/* Регистрация драйвера */
static struct pci_driver pci_net_driver = {
    .name     = "pci_net_lab",
    .id_table = pci_net_tbl,
    .probe    = pci_net_probe,
    .remove   = pci_net_remove,
};

/* Современный макрос для регистрации/дерегистрации (заменяет init_module/cleanup_module) */
module_pci_driver(pci_net_driver);
