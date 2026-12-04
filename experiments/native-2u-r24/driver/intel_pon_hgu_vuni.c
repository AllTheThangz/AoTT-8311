#include <net/sock.h>
// SPDX-License-Identifier: GPL-2.0
/* Copyright (C) 2019 Intel Corporation.
 * Copyright (c) 2021 MaxLinear, Inc.
 */
#include <linux/version.h>
#include <linux/module.h>
#include <linux/of.h>
#include <net/net_namespace.h>
#include <linux/interrupt.h>
#include <linux/kernel.h> /* printk() */
#include <linux/types.h>  /* size_t */
#include <linux/etherdevice.h>
#include <linux/ethtool.h>
#include <linux/etherdevice.h> /* eth_type_trans */
#include <linux/delay.h>
#include <linux/init.h>





#include <net/datapath_api.h>
#include <net/datapath_br_domain.h>
#include <net/switch_api/lantiq_gsw_api.h>
#include <linux/err.h>
#include "intel_pon_hgu_vuni.h"
#include "aott_vuni_txn.h"

#include <dt-bindings/net/mxl,vuni.h>

#define MAX_SUB_IF 5

#define DRV_MODULE_NAME		"intel_pon_hgu_vuni"
#define DRV_MODULE_VERSION	"1.0"

/* length of time before we decide the hardware is borked,
 * and dev->eth_tx_timeout() should be called to fix the problem
 */
#define INTEL_VUNI_TX_TIMEOUT	 (10 * HZ)

/* Init of the network device */
static int vuni_init(struct net_device *dev);
/* Start the network device interface queue */
static int vuni_open(struct net_device *dev);
/* Stop the network device interface queue */
static int vuni_stop(struct net_device *dev);
/* Transmit packet from Tx Queue to MAC */
static int vuni_xmit(struct sk_buff *skb, struct net_device *dev);
/*  Set mac address*/
static int vuni_set_mac_address(struct net_device *dev, void *p);
/* Hardware specific IOCTL's  */
static int vuni_ioctl(struct net_device *dev, struct ifreq *ifr, int cmd);
/* Get the network device statistics */
static
struct rtnl_link_stats64 *vuni_get_stats(struct net_device *dev,
					 struct rtnl_link_stats64 *storage);
/* Transmit timeout*/
static void vuni_tx_timeout(struct net_device *dev);
static int aott_vuni_change_mtu(struct net_device *dev, int mtu);

/**
 *  Datapath directpath functions
 */
static int32_t dp_fp_stop_tx(struct net_device *);
static int32_t dp_fp_restart_tx(struct net_device *);
static int32_t dp_fp_rx(struct net_device *, struct net_device *,
			struct sk_buff *, int32_t);

/* One static group; callbacks and parent remain pinned after admission. */
static struct module g_intel_vuni_module[NUM_IF];
static struct net_device *eth_dev[NUM_IF][MAX_SUB_IF];
static struct aott_vuni_txn aott_txn;
static struct net_device *aott_host;
static bool bench_enable;
module_param(bench_enable, bool, 0400);
MODULE_PARM_DESC(bench_enable, "Explicit laboratory opt-in; not qualified for loading");
static int aott_port = DP_FAILURE;
static bool aott_ready;
static const char * const aott_names[AOTT_VUNI_ENDPOINTS] = {
    "VANI0", "VUNI0_0", "VUNI0_1", "VUNI0_us", "VUNI0_2"
};
static const u32 aott_domains[AOTT_VUNI_ENDPOINTS] = {
    VUNI_BR_DOMAIN_NO, VUNI_BR_DOMAIN_UC, VUNI_BR_DOMAIN_MC,
    VUNI_BR_DOMAIN_US, VUNI_BR_DOMAIN_BC
};
static bool aott_is_ready(void)
{
    return smp_load_acquire(&aott_ready);
}
static bool aott_known_endpoint(const struct net_device *dev)
{
    unsigned int i;
    if (!dev)
        return false;
    for (i=0; i<AOTT_VUNI_ENDPOINTS; i++)
        if (dev == READ_ONCE(eth_dev[0][i]))
            return true;
    return false;
}

static const struct net_device_ops intel_vuni_drv_ops = {
	.ndo_init		= vuni_init,
	.ndo_open		= vuni_open,
	.ndo_stop		= vuni_stop,
	.ndo_start_xmit		= vuni_xmit,
	.ndo_set_mac_address	= vuni_set_mac_address,
	.ndo_get_stats64	= vuni_get_stats,
	.ndo_do_ioctl		= vuni_ioctl,
	.ndo_tx_timeout		= vuni_tx_timeout,
	.ndo_change_mtu		= aott_vuni_change_mtu,
};

/* Get the driver information, used by ethtool_ops  */
static void get_drvinfo(struct net_device *dev, struct ethtool_drvinfo *info)
{
	/* driver driver short name (Max 32 characters) */
	strcpy(info->driver, DRV_MODULE_NAME);
	/* driver version(Max 32 characters) */
	strcpy(info->version, DRV_MODULE_VERSION);
}

/* Names requested by libponnet 1.18.10 during ME 11 creation. */
#define AOTT_VUNI_CLASS_SELECT BIT(0)
#define AOTT_VUNI_BP_CPU_ENABLE BIT(1)
#define AOTT_VUNI_SUPPORTED_FLAGS (AOTT_VUNI_CLASS_SELECT | AOTT_VUNI_BP_CPU_ENABLE)

static const char aott_vuni_priv_names[][ETH_GSTRING_LEN] = {
    "qos_class_select_spcp_dscp",
    "bp_to_cpu_enable",
};

static void get_strings(struct net_device *netdev, u32 stringset, u8 *data)
{
	switch (stringset) {
    case ETH_SS_PRIV_FLAGS:
        memcpy(data, aott_vuni_priv_names, sizeof(aott_vuni_priv_names));
        break;
	case ETH_SS_STATS:
		dp_net_dev_get_ss_stat_strings(netdev, data);
		break;
	default:
		break;
	}
}

static int get_stringset_count(struct net_device *netdev, int sset)
{
	switch (sset) {
    case ETH_SS_PRIV_FLAGS:
        return ARRAY_SIZE(aott_vuni_priv_names);
	case ETH_SS_STATS:
		return dp_net_dev_get_ss_stat_strings_count(netdev);
	default:
		return -EOPNOTSUPP;
	}
}

static void get_ethtool_stats(struct net_device *dev,
			      struct ethtool_stats *stats, u64 *data)
{
	dp_net_dev_get_ethtool_stats(dev, stats, data);
}

/*
 * A virtual UNI shares the host-facing PHY. These link settings describe
 * the logical interface, not a separate physical PHY. Do not reconfigure
 * the physical Ethernet controller from the logical endpoint.
 */
static int aott_vuni_get_link_ksettings(struct net_device *dev,
                                       struct ethtool_link_ksettings *cmd)
{
    ethtool_link_ksettings_zero_link_mode(cmd, supported);
    ethtool_link_ksettings_zero_link_mode(cmd, advertising);
    ethtool_link_ksettings_add_link_mode(cmd, supported, 100baseT_Full);
    ethtool_link_ksettings_add_link_mode(cmd, supported, 1000baseT_Full);
    ethtool_link_ksettings_add_link_mode(cmd, supported, 10000baseT_Full);
    ethtool_link_ksettings_add_link_mode(cmd, supported, Autoneg);
    ethtool_link_ksettings_add_link_mode(cmd, advertising, 10000baseT_Full);
    cmd->base.port = PORT_MII;
    cmd->base.speed = SPEED_10000;
    cmd->base.duplex = DUPLEX_FULL;
    cmd->base.autoneg = AUTONEG_DISABLE;
    return 0;
}

static int aott_vuni_set_link_ksettings(struct net_device *dev,
                                       const struct ethtool_link_ksettings *cmd)
{
    if (cmd->base.duplex != DUPLEX_FULL &&
        cmd->base.duplex != DUPLEX_UNKNOWN)
        return -EOPNOTSUPP;
    if (cmd->base.autoneg == AUTONEG_ENABLE)
        return 0;
    switch (cmd->base.speed) {
    case SPEED_UNKNOWN:
    case SPEED_100:
    case SPEED_1000:
    case SPEED_10000:
        return 0;
    default:
        return -EOPNOTSUPP;
    }
}

/* Propagate the real datapath MTU result, not a fabricated success. */
static int aott_vuni_change_mtu(struct net_device *dev, int mtu)
{
    if (!aott_is_ready())
        return -EAGAIN;
    if (mtu < 68 || mtu > 9582)
        return -EINVAL;
    if (dp_set_mtu_size(dev, mtu) != DP_SUCCESS)
        return -EIO;
    dev->mtu = mtu;
    return 0;
}

/*
 * A VUNI is a logical port, not a separate PHY/MAC with a pause-frame
 * engine. Report pause disabled and reject requests to enable it. Never
 * change pause configuration on the physical management/UNI1 MAC.
 */
static void aott_vuni_get_pauseparam(struct net_device *dev,
                                    struct ethtool_pauseparam *p)
{
    p->autoneg = 0;
    p->rx_pause = 0;
    p->tx_pause = 0;
}

static int aott_vuni_set_pauseparam(struct net_device *dev,
                                    struct ethtool_pauseparam *p)
{
    if (p->autoneg || p->rx_pause || p->tx_pause)
        return -EOPNOTSUPP;
    return 0;
}

static u32 aott_vuni_get_priv_flags(struct net_device *dev)
{
    struct intel_vuni_priv *priv = netdev_priv(dev);
    return priv->ethtool_flags;
}

static int aott_vuni_set_priv_flags(struct net_device *dev, u32 flags)
{
    struct intel_vuni_priv *priv = netdev_priv(dev);
    GSW_API_HANDLE handle;
    GSW_QoS_portCfg_t qos = {0};
    struct dp_bp_attr bp = {0};
    u32 change = priv->ethtool_flags ^ flags;
    int ret;

    if (!aott_is_ready())
        return -EAGAIN;
    if (flags & ~AOTT_VUNI_SUPPORTED_FLAGS)
        return -EINVAL;
    if (priv->vani || priv->dp_port_id == DP_FAILURE)
        return -EPERM;
    if (!change)
        return 0;
    /* The native adapter updates one named flag at a time. Reject
     * compound changes instead of claiming a partially applied update. */
    if (change == AOTT_VUNI_CLASS_SELECT) {
        /* Use the stock exported kernel ioctl API, not the private
         * core_ops table. It dispatches to the same QoS callbacks and
         * marshals a kernel-owned parameter buffer. */
        handle = gsw_api_kopen("/dev/switch_api/0");
        if (IS_ERR_OR_NULL(handle))
            return -EOPNOTSUPP;

        qos.nPortId = priv->dp_port_id;
        ret = gsw_api_kioctl(handle, GSW_QOS_PORT_CFG_GET, &qos);
        if (ret == GSW_statusOk) {
            qos.eClassMode = (flags & AOTT_VUNI_CLASS_SELECT) ?
                GSW_QOS_CLASS_SELECT_SPCP_DSCP : GSW_QOS_CLASS_SELECT_NO;
            ret = gsw_api_kioctl(handle, GSW_QOS_PORT_CFG_SET, &qos);
        }
        gsw_api_kclose(handle);
        if (ret != GSW_statusOk)
            return -EIO;
    } else if (change == AOTT_VUNI_BP_CPU_ENABLE) {
        bp.inst = 0;
        bp . dev = dev;
        bp.en = !!(flags & AOTT_VUNI_BP_CPU_ENABLE);
        ret = dp_set_bp_attr(&bp, 0);
        if (ret != DP_SUCCESS)
            return -EIO;
    } else {
        return -EINVAL;
    }
    priv->ethtool_flags = flags;
    return 0;
}

static const struct ethtool_ops ethtool_ops = {
    .get_pauseparam = aott_vuni_get_pauseparam,
    .set_pauseparam = aott_vuni_set_pauseparam,
    .get_priv_flags = aott_vuni_get_priv_flags,
    .set_priv_flags = aott_vuni_set_priv_flags,
    .get_link_ksettings = aott_vuni_get_link_ksettings,
    .set_link_ksettings = aott_vuni_set_link_ksettings,
	.get_drvinfo		= get_drvinfo,
	.get_link		= ethtool_op_get_link,
	.get_strings		= get_strings,
	.get_sset_count		= get_stringset_count,
	.get_ethtool_stats	= get_ethtool_stats,
};

/* Set the MAC address */
static int vuni_set_mac_address(struct net_device *dev, void *p)
{
	struct sockaddr *addr = p;

	if (netif_running(dev))
		return -EBUSY;

	if (!is_valid_ether_addr(addr->sa_data))
		return -EINVAL;

	memcpy(dev->dev_addr, addr->sa_data, dev->addr_len);

	return 0;
}

/* No interface may be opened before the complete group is admitted. */
static int vuni_open(struct net_device *dev)
{
    struct intel_vuni_priv *priv = netdev_priv(dev);
    if (!aott_is_ready() || !priv->subif_registered)
        return -EAGAIN;
    if (dp_rx_enable(dev, dev->name, 1) != DP_SUCCESS)
        return -EIO;
    netif_tx_start_all_queues(dev);
    return 0;
}
static int vuni_stop(struct net_device *dev)
{
    struct intel_vuni_priv *priv = netdev_priv(dev);
    netif_tx_disable(dev);
    if (!priv->subif_registered)
        return 0;
    if (dp_rx_enable(dev, dev->name, 0) != DP_SUCCESS) {
        pr_err("AoTT: RX disable failed for %s; reboot recovery required\n", dev->name);
        smp_store_release(&aott_ready, false);
        return -EIO;
    }
    return 0;
}
/* No ndo_uninit callback. The explicit transaction owns subif teardown,
 * including Linux's register_netdev error path. */

/* Send the packet to netwrok rx queue */
static void eth_rx(struct net_device *dev, int len, struct sk_buff *skb)
{
	struct intel_vuni_priv *priv;

    if (!aott_is_ready() || !aott_known_endpoint(dev) ||
        !netif_running(dev) || !skb || skb->len < ETH_HLEN) {
        if (skb)
            dev_kfree_skb_any(skb);
        return;
    }
	priv = netdev_priv(dev);
	skb->protocol = eth_type_trans(skb, dev);

	if (dev->features & NETIF_F_RXCSUM)
		skb->ip_summed = CHECKSUM_UNNECESSARY;

	netif_rx(skb);
	priv->stats.rx_packets++;
	priv->stats.rx_bytes += len;
}

static int32_t dp_fp_stop_tx(struct net_device *netif)
{
	return 0;
}

static int32_t dp_fp_restart_tx(struct net_device *netif)
{
	return 0;
}

static int32_t dp_fp_rx(struct net_device *rxif, struct net_device *txif,
                        struct sk_buff *skb, int32_t len)
{
    struct net_device *vani_dev;
    if (!aott_is_ready() || !skb || len < ETH_HLEN)
        goto reject;
#ifndef CONFIG_INTEL_DATAPATH_HAL_GSWIP32
    if (len < DP_MAX_PMAC_LEN + ETH_HLEN ||
        !skb_pull(skb, DP_MAX_PMAC_LEN))
        goto reject;
    len -= DP_MAX_PMAC_LEN;
#endif
    if (rxif) {
        if (!aott_known_endpoint(rxif))
            goto reject;
        eth_rx(rxif, len, skb);
    } else {
        if (!aott_known_endpoint(txif))
            goto reject;
        vani_dev = READ_ONCE(eth_dev[0][0]);
        if (!vani_dev)
            goto reject;
        skb->dev = vani_dev;
        skb->offload_fwd_mark = 0;
        eth_rx(vani_dev, len, skb);
    }
    return 0;
reject:
    if (skb)
        dev_kfree_skb_any(skb);
    return -1;
}

/* Get the network device stats information */
static struct
rtnl_link_stats64 *vuni_get_stats(struct net_device *dev,
				  struct rtnl_link_stats64 *storage)
{
#ifndef CONFIG_INTEL_DATAPATH_MIB
	struct intel_vuni_priv *priv = netdev_priv(dev);
	*storage = priv->stats;
#else
	dp_get_netif_stats(dev, NULL, storage, 0);
#endif
	return storage;
}

/* Trasmit timeout */
static void vuni_tx_timeout(struct net_device *dev)
{
}

static int vuni_xmit(struct sk_buff *skb, struct net_device *dev)
{
	struct intel_vuni_priv *priv = netdev_priv(dev);
	int ret;
	int len;
	struct net_device *vuni_dev;
	struct net_device *vani_dev;

    if (!aott_is_ready() || !priv->subif_registered ||
        !netif_running(dev)) {
        priv->stats.tx_dropped++;
        dev_kfree_skb_any(skb);
        return NETDEV_TX_OK;
    }
	if (skb_put_padto(skb, ETH_ZLEN)) {
		priv->stats.tx_dropped++;
		return NETDEV_TX_OK;
	}

	if (dev != eth_dev[priv->id][0]) {
		vani_dev = eth_dev[priv->id][0];
		skb->dev = vani_dev;
		skb->offload_fwd_mark = 0;
		if (vani_dev) {
			eth_rx(vani_dev, skb->len, skb);
			return 0;
		}
		pr_err("Invalid Tx\n");
		priv->stats.tx_dropped++;
		kfree_skb(skb);
		return 0;
	}
	/*convert vANIx to vUNIx_0, use the first subif*/
	vuni_dev = READ_ONCE(eth_dev[priv->id][1]);
    if (!vuni_dev || vuni_dev->reg_state != NETREG_REGISTERED ||
        !netif_running(vuni_dev)) {
        priv->stats.tx_dropped++;
        dev_kfree_skb_any(skb);
        return NETDEV_TX_OK;
    }
	skb->dev = vuni_dev;
	priv = netdev_priv(vuni_dev);
	/* Call the Datapath Library's TX function */
	((struct dma_tx_desc_1 *)&skb->DW1)->field.ep = priv->dp_subif.port_id;
	((struct dma_tx_desc_0 *)&skb->DW0)->field.dest_sub_if_id =
		priv->dp_subif.subif;

	len = skb->len;

	if (dev->features & NETIF_F_HW_CSUM) {
		ret = dp_xmit(vuni_dev, &priv->dp_subif, skb, skb->len,
			      DP_TX_CAL_CHKSUM);
	} else {
		ret = dp_xmit(vuni_dev, &priv->dp_subif, skb, skb->len, 0);
	}
	if (!ret) {
		priv->stats.tx_packets++;
		priv->stats.tx_bytes += len;
	} else {
		priv->stats.tx_dropped++;
	}
	return 0;
}

/* Platform specific IOCTL's handler */
static int vuni_ioctl(struct net_device *dev, struct ifreq *ifr, int cmd)
{
	return -EOPNOTSUPP;
}

static void vuni_domain_set(struct net_device *dev,
			    struct dp_subif_data *data)
{
	struct intel_vuni_priv *priv;

	priv = netdev_priv(dev);
	if (priv->extra_subif_domain != VUNI_BR_DOMAIN_NO) {
		data->flag_ops |= DP_SUBIF_BR_DOMAIN;

		switch (priv->extra_subif_domain) {
		case VUNI_BR_DOMAIN_UC:
			data->domain_id = DP_BR_DM_UC;
			break;
		case VUNI_BR_DOMAIN_MC:
			data->domain_id = DP_BR_DM_MC;
			break;
		case VUNI_BR_DOMAIN_BC:
			data->domain_id = DP_BR_DM_BC1;
			break;
		case VUNI_BR_DOMAIN_US:
			data->domain_id = DP_BR_DM_US;
			break;
		default:
			data->domain_id = DP_BR_DM_UC;
			break;
		}

		if (priv->extra_subif_domain == VUNI_BR_DOMAIN_UC)
			data->domain_members = DP_BR_DM_MEMBER(DP_BR_DM_UC) |
					       DP_BR_DM_MEMBER(DP_BR_DM_BC1);
		else if (priv->extra_subif_domain == VUNI_BR_DOMAIN_US)
			data->domain_members = DP_BR_DM_MEMBER(DP_BR_DM_UC);

		pr_info("domain set for dev %s id %d member 0x%x\n",
			dev->name, data->domain_id, data->domain_members);
	}
}

/* Register with RX disabled and preserve assigned ID. */
static int vuni_init(struct net_device *dev)
{
    struct intel_vuni_priv *priv = netdev_priv(dev);
    struct dp_subif_data data = {0};
    int ret;

    dev->ethtool_ops = &ethtool_ops;
    priv->dp_subif.subif = -1;
    priv->dp_subif.port_id = priv->dp_port_id;
    if (priv->vani)
        data.flag_ops = DP_SUBIF_VANI | DP_SUBIF_SWDEV;
    else
        vuni_domain_set(dev, &data);
    data.flag_ops |= DP_SUBIF_RX_FLAG;
    data.rx_en_flag = 0;
    ret = dp_register_subif_ext(0, priv->owner, dev, dev->name,
                                &priv->dp_subif, &data, 0);
    if (ret != DP_SUCCESS) {
        /* A negative vendor result may leave partial ownership. */
        priv->subif_uncertain = true;
        return -EIO;
    }
    priv->subif_registered = true;
    return 0;
}

static int aott_vuni_detach(struct net_device *dev)
{
    struct intel_vuni_priv *priv = netdev_priv(dev);
    struct dp_subif_data data = {0};
    dp_subif_t assigned;
    int ret;

    if (priv->subif_uncertain)
        return -EIO;
    if (!priv->subif_registered)
        return 0;
    assigned = priv->dp_subif;
    if (priv->vani)
        data.flag_ops = DP_SUBIF_VANI | DP_SUBIF_SWDEV;
    ret = dp_register_subif_ext(0, priv->owner, dev, dev->name,
             &assigned, priv->vani ? &data : NULL, DP_F_DEREGISTER);
    if (ret != DP_SUCCESS)
        return -EIO;
    priv->subif_registered = false;
    return 0;
}

static int aott_vuni_acquire(void *ctx, unsigned int step)
{
    struct net_device *host = ctx;
    struct net_device *dev;
    struct intel_vuni_priv *priv;
    unsigned int i;
    int ret;

    if (step < AOTT_VUNI_ENDPOINTS) {
        i = step;
        dev = alloc_etherdev_mq(sizeof(*priv), 8);
        if (!dev)
            return -ENOMEM;
        priv = netdev_priv(dev);
        priv->id = 0;
        priv->vani = !i;
        priv->owner = &g_intel_vuni_module[0];
        priv->dp_port_id = DP_FAILURE;
        priv->extra_subif_domain = aott_domains[i];
        spin_lock_init(&priv->lock);
        snprintf(dev->name, IFNAMSIZ, "%s", aott_names[i]);
        dev->netdev_ops = &intel_vuni_drv_ops;
        dev->ethtool_ops = &ethtool_ops;
        dev->watchdog_timeo = INTEL_VUNI_TX_TIMEOUT;
        dev->needed_headroom = DP_MAX_PMAC_LEN;
        /* No checksum/TSO advertising before hardware qualification. */
        dev->features = NETIF_F_SG;
        dev->hw_features = NETIF_F_SG;
        dev->vlan_features = NETIF_F_SG;
        SET_NETDEV_DEV(dev, &host->dev);
        eth_hw_addr_random(dev);
        WRITE_ONCE(eth_dev[0][i], dev);
        return 0;
    }

    if (step == AOTT_VUNI_PORT_STEP) {
        struct dp_port_data data = {0};
        dp_pmac_cfg_t pmac_cfg = {0};
        dev = eth_dev[0][0];
        pmac_cfg.eg_pmac_flags = EG_PMAC_F_PMAC;
        pmac_cfg.eg_pmac.pmac = 1;
        ret = dp_alloc_port_ext(0, &g_intel_vuni_module[0], dev,
                                0, 0, &pmac_cfg, &data, DP_F_VUNI);
        if (ret <= 0)
            return AOTT_VUNI_UNCERTAIN;
        aott_port = ret;
        dev->dev_id = ret;
        for (i=0; i<AOTT_VUNI_ENDPOINTS; i++) {
            priv = netdev_priv(eth_dev[0][i]);
            priv->dp_port_id = ret;
        }
        return 0;
    }

    if (step == AOTT_VUNI_DEVICE_STEP) {
        struct dp_dev_data data = {0};
        dp_cb_t cb = {0};
        data.max_ctp = AOTT_VUNI_ENDPOINTS + 1;
        cb.stop_fn = dp_fp_stop_tx;
        cb.restart_fn = dp_fp_restart_tx;
        cb.rx_fn = dp_fp_rx;
        ret = dp_register_dev_ext(0, &g_intel_vuni_module[0],
                                  aott_port, &cb, &data, 0);
        return ret == DP_SUCCESS ? 0 : AOTT_VUNI_UNCERTAIN;
    }

    if (step < AOTT_VUNI_POLICY_BASE) {
        i = step - AOTT_VUNI_ATTACH_BASE;
        dev = eth_dev[0][i];
        priv = netdev_priv(dev);
        ret = register_netdev(dev);
        if (ret) {
            if (priv->subif_uncertain || aott_vuni_detach(dev))
                return AOTT_VUNI_UNCERTAIN;
            return ret < 0 ? ret : -EIO;
        }
        priv->net_registered = true;
        if (!priv->subif_registered)
            return AOTT_VUNI_UNCERTAIN;
        return 0;
    }

    /* Each non-VANI endpoint must establish its intended CPU membership. */
    {
        struct dp_bp_attr bp = {0};
        i = step - AOTT_VUNI_POLICY_BASE + 1;
        dev = eth_dev[0][i];
        bp.inst = 0;
        bp . dev = dev;
        bp.en = 0;
        ret = dp_set_bp_attr(&bp, 0);
        return ret == DP_SUCCESS ? 0 : AOTT_VUNI_UNCERTAIN;
    }
}

static int aott_vuni_release(void *ctx, unsigned int step)
{
    struct net_device *dev;
    struct intel_vuni_priv *priv;
    unsigned int i;
    int ret;

    /* Startup rollback only. RX is disabled and open() refuses before
     * admission. Vendor callback-drain guarantees remain unqualified. */
    if (step >= AOTT_VUNI_POLICY_BASE)
        return 0; /* policy belongs to the subinterface being removed */
    if (step >= AOTT_VUNI_ATTACH_BASE) {
        i = step - AOTT_VUNI_ATTACH_BASE;
        dev = eth_dev[0][i];
        priv = netdev_priv(dev);
        if (aott_vuni_detach(dev))
            return -EIO;
        if (priv->net_registered) {
            unregister_netdev(dev);
            priv->net_registered = false;
        }
        return 0;
    }
    if (step == AOTT_VUNI_DEVICE_STEP) {
        struct dp_dev_data data = {0};
        ret = dp_register_dev_ext(0, &g_intel_vuni_module[0],
                        aott_port, NULL, &data, DP_F_DEREGISTER);
        if (ret != DP_SUCCESS)
            return -EIO;
        synchronize_net();
        return 0;
    }
    if (step == AOTT_VUNI_PORT_STEP) {
        ret = dp_alloc_port_ext(0, &g_intel_vuni_module[0], NULL,
                               0, aott_port, NULL, NULL, DP_F_DEREGISTER);
        if (ret != DP_SUCCESS)
            return -EIO;
        aott_port = DP_FAILURE;
        return 0;
    }
    dev = eth_dev[0][step];
    if (!dev)
        return -EINVAL;
    priv = netdev_priv(dev);
    if (priv->subif_registered || priv->subif_uncertain ||
        priv->net_registered)
        return -EBUSY;
    WRITE_ONCE(eth_dev[0][step], NULL);
    free_netdev(dev);
    return 0;
}

static const struct aott_vuni_txn_ops aott_vuni_ops = {
    .acquire = aott_vuni_acquire,
    .release = aott_vuni_release,
};

/*
 * Stock-kernel binding: use the immutable stock board identity and hold
 * a reference to the actual physical host device. No DT overlay, platform
 * driver, or changes to the stock kernel are needed for this design.
 * OFFLINE PROTOTYPE: full vendor ABI qualification is mandatory before
 * producing or loading a .ko. The physical forwarding path is unproven.
 */
static int __init aott_stock_vuni_init(void)
{
    struct net_device *dev, *lct;
    unsigned int i;
    int ret;

    /* Stock-binary-verified field offsets; CRC admission remains mandatory. */
    BUILD_BUG_ON(offsetof(struct net_device, state) != 48);
    BUILD_BUG_ON(offsetof(struct net_device, ethtool_ops) != 316);
    BUILD_BUG_ON(offsetof(struct net_device, netdev_ops) != 312);
    BUILD_BUG_ON(offsetof(struct net_device, mtu) != 348);
    BUILD_BUG_ON(offsetof(struct net_device, rx_handler) != 548);
    BUILD_BUG_ON(offsetof(struct net_device, rx_handler_data) != 552);
    BUILD_BUG_ON(offsetof(struct net_device, stats) != 200);
    BUILD_BUG_ON(offsetof(struct net_device, rx_dropped) != 292);
    BUILD_BUG_ON(offsetof(struct net_device, tx_dropped) != 296);
    BUILD_BUG_ON(offsetof(struct net_device, rx_nohandler) != 300);
    BUILD_BUG_ON(offsetof(struct net_device, gso_max_size) != 1040);
    BUILD_BUG_ON(offsetof(struct net_device, gso_max_segs) != 1044);
    BUILD_BUG_ON(offsetof(struct net_device_ops, ndo_get_stats64) != 64);
    BUILD_BUG_ON(offsetof(struct net_device_ops, ndo_get_stats) != 76);
    BUILD_BUG_ON(offsetof(struct net_device_ops, ndo_change_mtu) != 52);
    BUILD_BUG_ON(offsetof(struct sk_buff, dev) != 20);
    BUILD_BUG_ON(offsetof(struct sk_buff, cb) != 24);
    BUILD_BUG_ON(offsetof(struct sk_buff, _skb_refdst) != 72);
    BUILD_BUG_ON(offsetof(struct sk_buff, nfct) != 80);
    BUILD_BUG_ON(offsetof(struct sk_buff, queue_mapping) != 96);
    BUILD_BUG_ON(offsetof(struct sk_buff, headers_start) != 100);
    BUILD_BUG_ON(sizeof(GSW_QoS_portCfg_t) != 12);
    BUILD_BUG_ON(_IOC_SIZE(GSW_QOS_PORT_CFG_GET) != 12);
    BUILD_BUG_ON(_IOC_SIZE(GSW_QOS_PORT_CFG_SET) != 12);
    BUILD_BUG_ON(offsetof(GSW_QoS_portCfg_t, nTrafficClass) != 8);
    BUILD_BUG_ON(offsetof(GSW_QoS_portCfg_t, nPortId) != 0);
    BUILD_BUG_ON(offsetof(GSW_QoS_portCfg_t, eClassMode) != 4);
    BUILD_BUG_ON(offsetof(struct dp_bp_attr, inst) != 0);
    BUILD_BUG_ON(offsetof(struct dp_bp_attr, dev) != 4);
    BUILD_BUG_ON(offsetof(struct dp_bp_attr, en) != 8);
    BUILD_BUG_ON(offsetof(struct sock, sk_napi_id) != 192);
    BUILD_BUG_ON(offsetof(struct sock, sk_ll_usec) != 196);
    BUILD_BUG_ON(sizeof(struct dp_rx_ring) != 248);
    BUILD_BUG_ON(sizeof(struct dp_tx_ring) != 56);
    BUILD_BUG_ON(sizeof(struct dp_dev_data) != 1104);
    BUILD_BUG_ON(offsetof(struct dp_dev_data, max_ctp) != 1070);
    BUILD_BUG_ON(sizeof(struct dp_subif_data) != 76);
    BUILD_BUG_ON(sizeof(dp_subif_t) != 212);
    BUILD_BUG_ON(sizeof(dp_cb_t) != 32);
    BUILD_BUG_ON(offsetof(dp_subif_t, associate_netif) != 204);
    BUILD_BUG_ON(offsetof(dp_cb_t, rx_fn) != 0);
    BUILD_BUG_ON(offsetof(dp_cb_t, stop_fn) != 4);
    BUILD_BUG_ON(offsetof(dp_cb_t, restart_fn) != 8);
    BUILD_BUG_ON(offsetof(dp_subif_t, port_id) != 4);
    BUILD_BUG_ON(offsetof(dp_subif_t, subif) != 124);


    if (!bench_enable)
        return -EPERM;
    if (!of_machine_is_compatible("intel,prx126-sfp-pon"))
        return -ENODEV;
    if (aott_txn.state != AOTT_VUNI_IDLE)
        return -EBUSY;

    aott_host = dev_get_by_name(&init_net, "eth0_0");
    if (!aott_host)
        return -ENODEV;
    lct = dev_get_by_name(&init_net, "eth0_0_1_lct");
    if (!lct) {
        ret = -ENODEV;
        goto release_host;
    }
    dev_put(lct);
    for (i = 0; i < AOTT_VUNI_ENDPOINTS; i++) {
        dev = dev_get_by_name(&init_net, aott_names[i]);
        if (dev) {
            dev_put(dev);
            ret = -EEXIST;
            goto release_host;
        }
    }
    /*
     * Pin module code and host reference for all admitted and ambiguous
     * states. An init error must never unload registered callbacks.
     * No automatic retries or hot removal.
     */
    if (!try_module_get(THIS_MODULE)) {
        ret = -ENODEV;
        goto release_host;
    }
    snprintf(g_intel_vuni_module[0].name,
             sizeof(g_intel_vuni_module[0].name), "aott-vuni00");
    ret = aott_vuni_txn_start(&aott_txn, &aott_vuni_ops, aott_host);
    if (ret == AOTT_VUNI_UNCERTAIN) {
        pr_err("AoTT stock VUNI QUARANTINED step=%d rollback=%d retained=0x%x; reboot required\n",
               aott_txn.failed_step, aott_txn.rollback_failed_step,
               aott_txn.acquired);
        /* Keep module loaded and delivery gated until a controlled reboot. */
        return 0;
    }
    if (ret) {
        module_put(THIS_MODULE);
        goto release_host;
    }
    smp_store_release(&aott_ready, true);
    pr_info("AoTT stock VUNI endpoints admitted; physical forwarding unqualified\n");
    return 0;
release_host:
    dev_put(aott_host);
    aott_host = NULL;
    return ret;
}
module_init(aott_stock_vuni_init);
/* Intentionally no module_exit: callbacks remain pinned after admission. */

MODULE_DESCRIPTION("Intel PON HGU vUNI driver");
MODULE_LICENSE("GPL v2");
