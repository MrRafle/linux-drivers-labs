#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/pci.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/io.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/uaccess.h>
#include <linux/mm.h>

#define DRV_NAME    "pci_net_lab"
#define DEV_NAME    "pci_net_dev"
#define CLASS_NAME  "pci_net_class"

/* Приватные данные драйвера */
struct rtl_priv {
    struct pci_dev      *pdev;
    struct net_device   *netdev;
    struct cdev          cdev;
    dev_t                devt;
    void __iomem        *mmio;          /* Виртуальный адрес BAR2 */
    unsigned long        mmio_start;    /* Физический адрес BAR2 */
    unsigned long        mmio_len;      /* Длина BAR2 */
};

static struct class *pci_net_class;
static int major;

/* ---------- Сетевые операции ---------- */

static int rtl_open(struct net_device *dev)
{
    pr_info("pci_net: net open %s\n", dev->name);
    netif_start_queue(dev);
    return 0;
}

static int rtl_stop(struct net_device *dev)
{
    pr_info("pci_net: net stop %s\n", dev->name);
    netif_stop_queue(dev);
    return 0;
}

static netdev_tx_t rtl_start_xmit(struct sk_buff *skb, struct net_device *dev)
{
    struct ethhdr *eth = (struct ethhdr *)skb->data;

    dev->stats.tx_packets++;
    dev->stats.tx_bytes += skb->len;

    pr_info("pci_net: xmit %d bytes, dst=%pM src=%pM proto=0x%04x\n",
            skb->len, eth->h_dest, eth->h_source, ntohs(eth->h_proto));

    dev_kfree_skb(skb);
    return NETDEV_TX_OK;
}

static const struct net_device_ops rtl_netdev_ops = {
    .ndo_open       = rtl_open,
    .ndo_stop       = rtl_stop,
    .ndo_start_xmit = rtl_start_xmit,
};

/* ---------- Символьные операции (для mmap) ---------- */

static int chr_open(struct inode *inode, struct file *filp)
{
    struct rtl_priv *priv = container_of(inode->i_cdev, struct rtl_priv, cdev);
    filp->private_data = priv;
    pr_info("pci_net: char open, mmio at phys=0x%lx\n", priv->mmio_start);
    return 0;
}

static int chr_release(struct inode *inode, struct file *filp)
{
    pr_info("pci_net: char release\n");
    return 0;
}

/*
 * mmap: отображаем физическую память BAR2 в user-space.
 * Используем remap_pfn_range — стандартный способ для I/O памяти.
 */
static int chr_mmap(struct file *filp, struct vm_area_struct *vma)
{
    struct rtl_priv *priv = filp->private_data;
    unsigned long size   = vma->vm_end - vma->vm_start;
    unsigned long pfn    = priv->mmio_start >> PAGE_SHIFT;
    int ret;

    pr_info("pci_net: mmap request: size=%lu, pfn=0x%lx\n", size, pfn);

    if (size > priv->mmio_len) {
        pr_err("pci_net: mmap size %lu exceeds BAR size %lu\n",
               size, priv->mmio_len);
        return -EINVAL;
    }

    /* Отключаем кэширование */
    vma->vm_page_prot = pgprot_noncached(vma->vm_page_prot);

    /* Запрещаем выгружать эту область в swap */
    vm_flags_set(vma, VM_IO | VM_DONTEXPAND | VM_DONTDUMP);

    /* Собственно отображение: физический адрес -> виртуальный user-space */
    ret = remap_pfn_range(vma, vma->vm_start, pfn, size, vma->vm_page_prot);
    if (ret) {
        pr_err("pci_net: remap_pfn_range failed: %d\n", ret);
        return ret;
    }

    pr_info("pci_net: mmap success, mapped %lu bytes at user virt 0x%lx\n",
            size, vma->vm_start);
    return 0;
}

static const struct file_operations chr_fops = {
    .owner   = THIS_MODULE,
    .open    = chr_open,
    .release = chr_release,
    .mmap    = chr_mmap,
};

/* ---------- PCI probe / remove ---------- */

static int rtl_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
    struct rtl_priv *priv;
    struct net_device *netdev;
    unsigned char mac[ETH_ALEN];
    int ret;
    dev_t devt;

    pr_info("pci_net: probe device %04x:%04x\n", pdev->vendor, pdev->device);

    /* 1. Активируем PCI-устройство */
    ret = pci_enable_device(pdev);
    if (ret) {
        pr_err("pci_net: pci_enable_device failed\n");
        return ret;
    }

    /* 2. Резервируем все ресурсы */
    ret = pci_request_regions(pdev, DRV_NAME);
    if (ret) {
        pr_err("pci_net: pci_request_regions failed\n");
        goto err_disable;
    }

    /* 3. Выделяем приватные данные */
    priv = kzalloc(sizeof(*priv), GFP_KERNEL);
    if (!priv) {
        ret = -ENOMEM;
        goto err_release;
    }

    priv->pdev       = pdev;
    priv->mmio_start = pci_resource_start(pdev, 2);
    priv->mmio_len   = pci_resource_len(pdev, 2);

    /* 4. Отображаем BAR2 в виртуальную память ядра */
    priv->mmio = ioremap(priv->mmio_start, priv->mmio_len);
    if (!priv->mmio) {
        pr_err("pci_net: ioremap failed\n");
        ret = -ENOMEM;
        goto err_free_priv;
    }

    pr_info("pci_net: BAR2 mapped at phys=0x%lx virt=%p len=0x%lx\n",
            priv->mmio_start, priv->mmio, priv->mmio_len);

    /* 5. Читаем MAC из регистров карты */
    memcpy_fromio(mac, priv->mmio, ETH_ALEN);
    pr_info("pci_net: Hardware MAC: %pM\n", mac);

    /* 6. Регистрируем сетевой интерфейс */
    netdev = alloc_etherdev(sizeof(*priv));
    if (!netdev) {
        ret = -ENOMEM;
        goto err_unmap;
    }

    priv->netdev = netdev;
    SET_NETDEV_DEV(netdev, &pdev->dev);
    eth_hw_addr_set(netdev, mac);
    netdev->netdev_ops = &rtl_netdev_ops;

    ret = register_netdev(netdev);
    if (ret) {
        pr_err("pci_net: register_netdev failed\n");
        goto err_free_netdev;
    }

    pr_info("pci_net: registered %s with MAC %pM\n", netdev->name, netdev->dev_addr);

    /* 7. Регистрируем символьный драйвер для mmap */
    ret = alloc_chrdev_region(&devt, 0, 1, DEV_NAME);
    if (ret < 0) {
        pr_err("pci_net: alloc_chrdev_region failed\n");
        goto err_unreg_net;
    }
    priv->devt = devt;
    major = MAJOR(devt);

    cdev_init(&priv->cdev, &chr_fops);
    priv->cdev.owner = THIS_MODULE;
    ret = cdev_add(&priv->cdev, devt, 1);
    if (ret) {
        pr_err("pci_net: cdev_add failed\n");
        goto err_unreg_chr;
    }

    /* 8. Создаём /dev/pci_net_dev автоматически через udev */
    if (IS_ERR(pci_net_class)) {
        ret = PTR_ERR(pci_net_class);
        goto err_cdev_del;
    }

    device_create(pci_net_class, &pdev->dev, devt, priv, DEV_NAME);

    pci_set_drvdata(pdev, priv);

    pr_info("pci_net: probe completed, /dev/%s created (major=%d)\n",
            DEV_NAME, major);
    return 0;

err_cdev_del:
    cdev_del(&priv->cdev);
err_unreg_chr:
    unregister_chrdev_region(devt, 1);
err_unreg_net:
    unregister_netdev(netdev);
err_free_netdev:
    free_netdev(netdev);
err_unmap:
    iounmap(priv->mmio);
err_free_priv:
    kfree(priv);
err_release:
    pci_release_regions(pdev);
err_disable:
    pci_disable_device(pdev);
    return ret;
}

static void rtl_remove(struct pci_dev *pdev)
{
    struct rtl_priv *priv = pci_get_drvdata(pdev);

    pr_info("pci_net: remove\n");

    device_destroy(pci_net_class, priv->devt);
    cdev_del(&priv->cdev);
    unregister_chrdev_region(priv->devt, 1);

    if (priv->netdev) {
        unregister_netdev(priv->netdev);
        free_netdev(priv->netdev);
    }
    if (priv->mmio)
        iounmap(priv->mmio);

    pci_release_regions(pdev);
    pci_disable_device(pdev);
    kfree(priv);

    pr_info("pci_net: removed\n");
}

/* ---------- Таблица устройств и регистрация ---------- */

static const struct pci_device_id rtl_pci_tbl[] = {
    { PCI_DEVICE(0x10ec, 0x8168) },   /* Realtek RTL8168/8111 */
    { 0, }
};
MODULE_DEVICE_TABLE(pci, rtl_pci_tbl);

static struct pci_driver rtl_pci_driver = {
    .name     = DRV_NAME,
    .id_table = rtl_pci_tbl,
    .probe    = rtl_probe,
    .remove   = rtl_remove,
};

static int __init pci_net_init(void)
{
    pci_net_class = class_create(CLASS_NAME);
    if (IS_ERR(pci_net_class)) {
        pr_err("pci_net: class_create failed\n");
        return PTR_ERR(pci_net_class);
    }
    return pci_register_driver(&rtl_pci_driver);
}

static void __exit pci_net_exit(void)
{
    pci_unregister_driver(&rtl_pci_driver);
    class_destroy(pci_net_class);
}

module_init(pci_net_init);
module_exit(pci_net_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Felix Loushkin");
MODULE_DESCRIPTION("PCI + char + net driver with mmap for Realtek RTL8168");
MODULE_VERSION("3.0");
