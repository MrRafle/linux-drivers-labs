#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/skbuff.h>

#define DEV_NAME "netdemo%d"

static struct net_device *demo_nic;

/* объявляем все функции-обработчики */

static int demo_nic_open(struct net_device *dev) {
    pr_info("netdemo: Interface %s opened\n", dev->name);
    netif_start_queue(dev);
    return 0;
}

static int demo_nic_release(struct net_device *dev) {
    pr_info("netdemo: Interface %s released\n", dev->name);
    netif_stop_queue(dev);
    return 0;
}

static netdev_tx_t demo_nic_xmit(struct sk_buff *skb, struct net_device *dev) {
    struct ethhdr *eth = (struct ethhdr *)skb->data;

    dev->stats.tx_bytes += skb->len;
    dev->stats.tx_packets++;

    pr_info("netdemo: Packet transmitted! Length: %d bytes\n", skb->len);
    pr_info("netdemo: Dest MAC: %pM, Src MAC: %pM, Proto: 0x%04x\n",
            eth->h_dest, eth->h_source, ntohs(eth->h_proto));

    dev_kfree_skb(skb);
    return NETDEV_TX_OK;
}

static int demo_nic_init(struct net_device *dev) {
    pr_info("netdemo: Device initialized\n");
    return 0;
}

/* определяем структуру операций (теперь компилятор знает про функции выше) */
static const struct net_device_ops demo_nic_netdev_ops = {
    .ndo_init       = demo_nic_init,
    .ndo_open       = demo_nic_open,
    .ndo_stop       = demo_nic_release,
    .ndo_start_xmit = demo_nic_xmit,
};

/* объявляем функцию настройки, которая использует эту структуру */
static void demo_nic_setup(struct net_device *dev) {
    ether_setup(dev);
    
    dev->netdev_ops = &demo_nic_netdev_ops;
    
    /* Генерируем случайный валидный MAC-адрес */
    eth_hw_addr_random(dev);
    pr_info("netdemo: Assigned random MAC address: %pM\n", dev->dev_addr);
}
/* Инициализация и очистка модуля */
static int __init netdemo_init(void) {
    int result;

    demo_nic = alloc_netdev(0, DEV_NAME, NET_NAME_UNKNOWN, demo_nic_setup);
    if (!demo_nic) {
        pr_err("netdemo: Failed to allocate net_device\n");
        return -ENOMEM;
    }

    result = register_netdev(demo_nic);
    if (result) {
        pr_err("netdemo: Error %d registering device\n", result);
        free_netdev(demo_nic);
        return result;
    }

    pr_info("netdemo: Module loaded successfully. Interface: %s\n", demo_nic->name);
    return 0;
}

static void __exit netdemo_exit(void) {
    pr_info("netdemo: Cleaning up module\n");
    unregister_netdev(demo_nic);
    free_netdev(demo_nic);
}

module_init(netdemo_init);
module_exit(netdemo_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Felix Loushkin");
MODULE_DESCRIPTION("Dummy network driver for lab 5");
MODULE_VERSION("1.0");
