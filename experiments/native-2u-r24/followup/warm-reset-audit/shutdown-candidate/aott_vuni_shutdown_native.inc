/* Reboot preparation is explicit and one-shot. The owner must first remove
 * secondary OMCI, bridge and TC dependencies. We never stop primary OMCI,
 * delete provisioned GEMs or modify physical interfaces here.
 * RTNL serializes netdevice attach/open and stock QoS configuration.
 * Native API success is only SOFTWARE_RELEASED, not permission to reboot.
 * Vendor DMA callback drain is not qualified: pin every endpoint allocation,
 * the host reference, QoS guard and module code until reset.
 */
#include "aott_vuni_shutdown.h"
static struct aott_shutdown_txn shutdown_txn={.failed_step=-1};
static int shutdown_state;
static int shutdown_failed_step = -1;
static int shutdown_port = -1;
module_param_named(shutdown_state,shutdown_state,int,0444);
module_param_named(shutdown_failed_step,shutdown_failed_step,int,0444);
module_param_named(shutdown_port,shutdown_port,int,0444);
#define AOTT_DP_PORT_FREE 0
#define AOTT_DP_PORT_ALLOCATED 1
#define AOTT_DP_PORT_DEVICE 2
#define AOTT_DP_PORT_SUBIF 3

static int aott_shutdown_port_check(unsigned int count,int status)
{
    struct dp_port_prop prop;
    memset(&prop,0xff,sizeof(prop));
    if (aott_port<=0 || aott_port>15 ||
        dp_get_port_prop(0,aott_port,&prop)!=DP_SUCCESS)
        return -EIO;
    if(prop.status!=status || prop.num_subif!=count)
        return -EIO;
    if(status==AOTT_DP_PORT_FREE)
        return (prop.owner || prop.alloc_flags || prop.deq_port_num)?-EIO:0;
    if(prop.owner!=&g_intel_vuni_module[0] || prop.port_id!=aott_port ||
       !(prop.alloc_flags & DP_F_VUNI))
        return -EIO;
    return 0;
}

static int aott_shutdown_preflight(void *ctx)
{
    unsigned int i;
    if(!aott_is_ready() || aott_txn.state!=AOTT_VUNI_READY ||
       aott_shutdown_port_check(AOTT_VUNI_ENDPOINTS,AOTT_DP_PORT_SUBIF))
        return -EBUSY;
    for(i=0;i<AOTT_VUNI_ENDPOINTS;i++){
        struct net_device *dev=READ_ONCE(eth_dev[0][i]);
        struct intel_vuni_priv *priv;
        dp_subif_t actual={0};
        if(!dev || netif_running(dev) || netdev_has_any_upper_dev(dev))
            return -EBUSY;
        priv=netdev_priv(dev);
        if(!priv->subif_registered || priv->subif_uncertain ||
           !priv->net_registered ||
           dp_get_netif_subifid(dev,NULL,NULL,NULL,&actual,0)!=DP_SUCCESS ||
           actual.inst!=0 || actual.port_id!=aott_port ||
           actual.subif!=priv->dp_subif.subif ||
           !(actual.alloc_flag & DP_F_VUNI))
            return -EIO;
    }
    return 0;
}
static int aott_shutdown_gate(void *ctx)
{
    shutdown_port=aott_port;
    WRITE_ONCE(shutdown_state,AOTT_SHUTDOWN_RUNNING);
    smp_store_release(&aott_ready,false);
    return 0;
}
static int aott_shutdown_quiesce(void *ctx,unsigned int i)
{
    struct net_device *dev=eth_dev[0][i];
    netif_tx_disable(dev);
    return dp_rx_enable(dev,dev->name,0)==DP_SUCCESS?0:-EIO;
}
static int aott_shutdown_drain(void *ctx)
{
    /* Network RCU grace period, not proof of vendor DMA drain. */
    synchronize_net();
    return 0;
}
static int aott_shutdown_detach(void *ctx,unsigned int i,unsigned int remaining)
{
    struct net_device *dev=eth_dev[0][i];
    struct intel_vuni_priv *priv=netdev_priv(dev);
    dp_subif_t actual={0};
    if(netif_running(dev) || netdev_has_any_upper_dev(dev))
        return -EBUSY;
    if(aott_vuni_detach(dev))
        return -EIO;
    if(dp_get_netif_subifid(dev,NULL,NULL,NULL,&actual,0)==DP_SUCCESS)
        return -EIO;
    if(aott_shutdown_port_check(remaining,remaining?
            AOTT_DP_PORT_SUBIF:AOTT_DP_PORT_DEVICE))
        return -EIO;
    unregister_netdevice(dev);
    priv->net_registered=false;
    /* No free_netdev: native callback drain has not been qualified. */
    return 0;
}
static int aott_shutdown_device(void *ctx)
{
    struct dp_dev_data data={0};
    if(aott_shutdown_port_check(0,AOTT_DP_PORT_DEVICE))
        return -EIO;
    if(dp_register_dev_ext(0,&g_intel_vuni_module[0],aott_port,NULL,
                           &data,DP_F_DEREGISTER)!=DP_SUCCESS)
        return -EIO;
    return aott_shutdown_port_check(0,AOTT_DP_PORT_ALLOCATED);
}
static int aott_shutdown_release_port(void *ctx)
{
    if(aott_shutdown_port_check(0,AOTT_DP_PORT_ALLOCATED))
        return -EIO;
    /* The stock DPM can discard the CQM deallocation error. Independent
     * readback is mandatory; its return is not a hardware success receipt. */
    if(dp_alloc_port_ext(0,&g_intel_vuni_module[0],NULL,0,aott_port,
                          NULL,NULL,DP_F_DEREGISTER)!=DP_SUCCESS)
        return -EIO;
    return 0;
}
static int aott_shutdown_verify(void *ctx)
{
    unsigned int i;
    if(aott_shutdown_port_check(0,AOTT_DP_PORT_FREE))
        return -EIO;
    for(i=0;i<AOTT_VUNI_ENDPOINTS;i++){
        struct intel_vuni_priv *priv=netdev_priv(eth_dev[0][i]);
        if(priv->subif_registered || priv->subif_uncertain ||
           priv->net_registered)
            return -EIO;
    }
    return 0;
}
static const struct aott_shutdown_ops shutdown_ops={
    .preflight=aott_shutdown_preflight,.gate=aott_shutdown_gate,
    .quiesce=aott_shutdown_quiesce,.drain=aott_shutdown_drain,
    .detach=aott_shutdown_detach,.device=aott_shutdown_device,
    .port=aott_shutdown_release_port,.verify=aott_shutdown_verify
};
static int aott_shutdown_request(const char *value,const struct kernel_param *kp)
{
    int rc;
    /* Explicit one-shot owner action, never an insmod parameter or
     * a reboot notifier that might run after dependent services stop. */
    if(!sysfs_streq(value,"prepare") || !aott_is_ready())
        return -EINVAL;
    rtnl_lock();
    rc=aott_shutdown_execute(&shutdown_txn,&shutdown_ops,NULL);
    rtnl_unlock();
    /* unregister completion (including netdev_run_todo) precedes publication. */
    WRITE_ONCE(shutdown_failed_step,shutdown_txn.failed_step);
    WRITE_ONCE(shutdown_state,shutdown_txn.state);
    if(rc){
        if(shutdown_txn.state==AOTT_SHUTDOWN_QUARANTINED)
            pr_err("AoTT shutdown QUARANTINED step=%d; no retry or reboot permitted by owner workflow\n",
                   shutdown_failed_step);
        return -EBUSY;
    }
    /* The guard stays claimed and all memory remains pinned. Its final
     * release is intentionally separate from the native software teardown. */
    pr_info("AoTT shutdown software release complete; hardware readback required; port=%d\n",
            shutdown_port);
    return 0;
}
static const struct kernel_param_ops aott_shutdown_param_ops={
    .set=aott_shutdown_request
};
module_param_cb(shutdown_request,&aott_shutdown_param_ops,NULL,0200);

/* Last-resort notification only. The stock kernel cannot veto reboot with
 * this notifier. Do not deregister resources without dependency checks. */
static int aott_vuni_restart_notice(struct notifier_block *nb,
                                    unsigned long event,void *unused)
{
    if(event==SYS_RESTART || event==SYS_HALT || event==SYS_POWER_OFF){
        smp_store_release(&aott_ready,false);
        if(READ_ONCE(shutdown_state)!=AOTT_SHUTDOWN_SOFTWARE_RELEASED)
            pr_err("AoTT: unqualified reboot/shutdown; VUNI hardware cleanup not completed\n");
    }
    return NOTIFY_DONE;
}
static struct notifier_block aott_vuni_restart_nb={
    .notifier_call=aott_vuni_restart_notice
};
