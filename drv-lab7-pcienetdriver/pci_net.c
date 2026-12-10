#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/pci.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/io.h>

#define DRV_NAME "pci_net_lab"

/* Приватные данные драйвера */
struct rtl_priv {
    struct pci_dev *pdev;
    struct net_device *netdev;
    void __iomem *mmio;      /* Отображённая память BAR2 */
    unsigned long mmio_start;
    unsigned long mmio_len;
};

/* ---------- Сетевые операции ---------- */

static int rtl_open(struct net_device *dev)
{
    pr_info("pci_net: open %s\n", dev->name);
    netif_start_queue(dev);
    return 0;
}

static int rtl_stop(struct net_device *dev)
{
    pr_info("pci_net: stop %s\n", dev->name);
    netif_stop_queue(dev);
    return 0;
}

/* Имитация отправки пакета — просто освобождаем skb и печатаем в лог */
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

/* ---------- PCI probe / remove ---------- */

static int rtl_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
    struct rtl_priv *priv;
    struct net_device *netdev;
    unsigned char mac[ETH_ALEN];
    int ret;

    pr_info("pci_net: probe device %04x:%04x\n", pdev->vendor, pdev->device);

    /* 1. Активируем PCI-устройство */
    ret = pci_enable_device(pdev);
    if (ret) {
        pr_err("pci_net: pci_enable_device failed\n");
        return ret;
    }

    /* 2. Резервируем все ресурсы устройства */
    ret = pci_request_regions(pdev, DRV_NAME);
    if (ret) {
        pr_err("pci_net: pci_request_regions failed\n");
        goto err_disable;
    }

    /* 3. Отображаем BAR2 (MMIO) в виртуальную память */
    priv = kzalloc(sizeof(*priv), GFP_KERNEL);
    if (!priv) {
        ret = -ENOMEM;
        goto err_release;
    }

    priv->pdev = pdev;
    priv->mmio_start = pci_resource_start(pdev, 2);
    priv->mmio_len   = pci_resource_len(pdev, 2);

    priv->mmio = ioremap(priv->mmio_start, priv->mmio_len);
    if (!priv->mmio) {
        pr_err("pci_net: ioremap failed\n");
        ret = -ENOMEM;
        goto err_free_priv;
    }

    pr_info("pci_net: BAR2 mapped at phys=0x%lx virt=%p len=0x%lx\n",
            priv->mmio_start, priv->mmio, priv->mmio_len);

    /* 4. Читаем MAC-адрес из регистров карты (IDR0..IDR5 по смещению 0x00..0x05) */
    memcpy_fromio(mac, priv->mmio, ETH_ALEN);
    pr_info("pci_net: Hardware MAC: %pM\n", mac);

    /* 5. Выделяем сетевое устройство */
    netdev = alloc_netdev(sizeof(*priv), "eth_pci%d", NET_NAME_UNKNOWN, ether_setup);
    if (!netdev) {
        ret = -ENOMEM;
        goto err_unmap;
    }


    priv->netdev = netdev;
    SET_NETDEV_DEV(netdev, &pdev->dev);

    /* 6. Устанавливаем MAC-адрес */
    eth_hw_addr_set(netdev, mac);

    netdev->netdev_ops = &rtl_netdev_ops;

    /* 7. Сохраняем priv в drvdata - чтобы remove мог его достать */
    pci_set_drvdata(pdev, priv);

    /* 8. Регистрируем сетевое устройство */
    ret = register_netdev(netdev);
    if (ret) {
        pr_err("pci_net: register_netdev failed\n");
        goto err_free_netdev;
    }

    pr_info("pci_net: registered %s with MAC %pM\n", netdev->name, netdev->dev_addr);
    return 0;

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

module_pci_driver(rtl_pci_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Felix Loushkin");
MODULE_DESCRIPTION("PCI network driver for Realtek RTL8168");
MODULE_VERSION("2.0");
