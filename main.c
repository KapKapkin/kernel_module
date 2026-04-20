#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/proc_fs.h>
#include <linux/uaccess.h>
#include <linux/ip.h>
#include <linux/icmp.h>
#include <linux/inet.h>
#include <linux/skbuff.h>
#include <net/ip.h>
#include <net/checksum.h>

MODULE_LICENSE("GPL");
MODULE_AUTHOR("OLEG HUDYAKOFF");
MODULE_DESCRIPTION("Virtual network interface with procfs-controlled IP responding to ping");
MODULE_VERSION("1.0");

#define VNET_NAME "vnet0"
#define PROC_NAME "vnet_ip"
#define IP_BUF_SIZE 16

static struct net_device *vnet_dev;
static struct proc_dir_entry *proc_entry;
static __be32 vnet_ip;
static char ip_str[IP_BUF_SIZE] = "10.0.0.1";

static void vnet_send_ping_reply(struct sk_buff *skb)
{
    struct sk_buff *reply;
    struct iphdr *iph, *riph;
    struct icmphdr *icmph, *ricmph;
    unsigned int ip_hlen;
    int data_len;

    iph = ip_hdr(skb);
    ip_hlen = iph->ihl * 4;
    icmph = (struct icmphdr *)((u8 *)iph + ip_hlen);
    data_len = ntohs(iph->tot_len) - ip_hlen - sizeof(struct icmphdr);
    if (data_len < 0)
        data_len = 0;

    reply = alloc_skb(LL_MAX_HEADER + sizeof(struct iphdr) +
                      sizeof(struct icmphdr) + data_len, GFP_ATOMIC);
    if (!reply)
        return;

    skb_reserve(reply, LL_MAX_HEADER);

    
    skb_reset_network_header(reply);
    riph = skb_put(reply, sizeof(struct iphdr));
    memset(riph, 0, sizeof(struct iphdr));
    riph->version  = 4;
    riph->ihl      = 5;
    riph->ttl      = 64;
    riph->protocol = IPPROTO_ICMP;
    riph->saddr    = iph->daddr;
    riph->daddr    = iph->saddr;
    riph->tot_len  = htons(sizeof(struct iphdr) + sizeof(struct icmphdr) + data_len);
    riph->check    = ip_fast_csum((u8 *)riph, riph->ihl);

    
    skb_set_transport_header(reply, sizeof(struct iphdr));
    ricmph = skb_put(reply, sizeof(struct icmphdr));
    ricmph->type             = ICMP_ECHOREPLY;
    ricmph->code             = 0;
    ricmph->un.echo.id       = icmph->un.echo.id;
    ricmph->un.echo.sequence = icmph->un.echo.sequence;
    ricmph->checksum         = 0;

    
    if (data_len > 0)
        skb_put_data(reply, (u8 *)icmph + sizeof(struct icmphdr), data_len);

    
    ricmph->checksum = ip_compute_csum(ricmph, sizeof(struct icmphdr) + data_len);

    reply->dev       = vnet_dev;
    reply->protocol  = htons(ETH_P_IP);
    reply->ip_summed = CHECKSUM_UNNECESSARY;
    skb_reset_mac_header(reply);

    netif_rx(reply);
}

static netdev_tx_t vnet_xmit(struct sk_buff *skb, struct net_device *dev)
{
    struct iphdr *iph;
    struct icmphdr *icmph;

    dev->stats.tx_packets++;
    dev->stats.tx_bytes += skb->len;

    if (skb->protocol == htons(ETH_P_IP)) {
        iph = ip_hdr(skb);
        if (iph && iph->protocol == IPPROTO_ICMP && iph->daddr == vnet_ip) {
            icmph = (struct icmphdr *)((u8 *)iph + iph->ihl * 4);
            if (icmph->type == ICMP_ECHO) {
                vnet_send_ping_reply(skb);
                dev->stats.rx_packets++;
                dev->stats.rx_bytes += skb->len;
            }
        }
    }

    dev_kfree_skb(skb);
    return NETDEV_TX_OK;
}

static int vnet_open(struct net_device *dev)
{
    netif_start_queue(dev);
    return 0;
}

static int vnet_stop(struct net_device *dev)
{
    netif_stop_queue(dev);
    return 0;
}

static const struct net_device_ops vnet_ops = {
    .ndo_open       = vnet_open,
    .ndo_stop       = vnet_stop,
    .ndo_start_xmit = vnet_xmit,
};

static ssize_t proc_read(struct file *f, char __user *buf,
                          size_t count, loff_t *off)
{
    char tmp[IP_BUF_SIZE + 1];
    int len;

    len = snprintf(tmp, sizeof(tmp), "%s\n", ip_str);
    return simple_read_from_buffer(buf, count, off, tmp, len);
}

static ssize_t proc_write(struct file *f, const char __user *buf,
                           size_t count, loff_t *off)
{
    char tmp[IP_BUF_SIZE];
    size_t len = min(count, sizeof(tmp) - 1);
    __be32 addr;

    if (copy_from_user(tmp, buf, len))
        return -EFAULT;
    tmp[len] = '\0';

    if (len > 0 && tmp[len - 1] == '\n')
        tmp[--len] = '\0';

    addr = in_aton(tmp);
    if (addr == 0 && strcmp(tmp, "0.0.0.0") != 0) {
        printk(KERN_WARNING "vnet: invalid IP address: %s\n", tmp);
        return -EINVAL;
    }

    vnet_ip = addr;
    strncpy(ip_str, tmp, IP_BUF_SIZE - 1);
    ip_str[IP_BUF_SIZE - 1] = '\0';

    printk(KERN_INFO "vnet: IP address set to %s\n", ip_str);
    return count;
}

static const struct proc_ops proc_fops = {
    .proc_read  = proc_read,
    .proc_write = proc_write,
};

static void vnet_setup(struct net_device *dev)
{
    ether_setup(dev);
    dev->netdev_ops = &vnet_ops;
    dev->flags     |= IFF_NOARP;
    dev->features  |= NETIF_F_HW_CSUM;
    eth_hw_addr_random(dev);
}

static int __init vnet_init(void)
{
    int ret;

    vnet_ip = in_aton(ip_str);

    vnet_dev = alloc_netdev(0, VNET_NAME, NET_NAME_ENUM, vnet_setup);
    if (!vnet_dev)
        return -ENOMEM;

    ret = register_netdev(vnet_dev);
    if (ret) {
        free_netdev(vnet_dev);
        return ret;
    }

    proc_entry = proc_create(PROC_NAME, 0666, NULL, &proc_fops);
    if (!proc_entry) {
        unregister_netdev(vnet_dev);
        free_netdev(vnet_dev);
        return -ENOMEM;
    }

    printk(KERN_INFO "vnet: interface %s created, IP=%s\n", VNET_NAME, ip_str);
    return 0;
}

static void __exit vnet_exit(void)
{
    proc_remove(proc_entry);
    unregister_netdev(vnet_dev);
    free_netdev(vnet_dev);
    printk(KERN_INFO "vnet: interface removed\n");
}

module_init(vnet_init);
module_exit(vnet_exit);
