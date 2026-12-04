/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Offline PRX126 native QoS guard candidate. No runtime function-pointer
 * replacement, register writes, or queue-table patching.
 *
 * The stock QoS object's dp_queue_map_set import may be relinked to
 * aott_qos_queue_map_set after exact module/ABI qualification. The native
 * VUNI driver claims its dynamically allocated port before registering
 * its netdevices. Native DPM default maps remain under DPM ownership.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/rtnetlink.h>
#include <linux/string.h>
#include <net/datapath_api.h>
#include <net/datapath_api_qos.h>
#include "aott_qos_vuni_policy.h"

static int owned_port = -1;
module_param(owned_port, int, 0444);
MODULE_PARM_DESC(owned_port, "Native VUNI datapath port (read only)");

int aott_qos_vuni_claim(unsigned int port)
{
    int ret = 0;
    if (!port || port > 15)
        return -EINVAL;
    /* This function is called by the allocation transaction, not by an
     * RTNL-held netdev callback. Serialize against stock qos_tc_setup. */
    rtnl_lock();
    if (READ_ONCE(owned_port) != -1)
        ret = -EBUSY;
    else {
        WRITE_ONCE(owned_port, (int)port);
        pr_info("AoTT QoS: protecting native VUNI port %u\n", port);
    }
    rtnl_unlock();
    return ret;
}
EXPORT_SYMBOL_GPL(aott_qos_vuni_claim);

int aott_qos_vuni_release(unsigned int port)
{
    int ret = 0;
    /* Caller must have deregistered the native port successfully. */
    rtnl_lock();
    if (!port || port > 15 || READ_ONCE(owned_port) != (int)port)
        ret = -EINVAL;
    else
        WRITE_ONCE(owned_port, -1);
    rtnl_unlock();
    return ret;
}
EXPORT_SYMBOL_GPL(aott_qos_vuni_release);

int aott_qos_queue_map_set(struct dp_queue_map_set *cfg, int flag)
{
    int port = READ_ONCE(owned_port);
    enum aott_qos_action action;
    if (!cfg)
        return DP_FAILURE;
    action = aott_qos_vuni_policy(port, cfg->inst, cfg->map.dp_port,
                                  cfg->mask.dp_port, 1, flag);
    if (action == AOTT_QOS_FORWARD)
        return dp_queue_map_set(cfg, flag);
    if (action == AOTT_QOS_KEEP_VUNI_MAP)
        return DP_SUCCESS;
    return DP_FAILURE;
}
EXPORT_SYMBOL(aott_qos_queue_map_set);

/* Readback under the same RTNL serialization as stock QoS. No writes.
 * Static bounded storage avoids high-order allocations in ndo_open.
 * The vendor GET interface reports num_entry even on insufficient buffer;
 * reject that state and every unknown/duplicate key. */
#define AOTT_CPU_MAP_CAPACITY 1024
static struct dp_queue_map_entry cpu_maps[AOTT_CPU_MAP_CAPACITY];
int aott_qos_vuni_ready(unsigned int port,unsigned int subif)
{
    struct dp_dequeue_res res = {0};
    struct dp_queue_res queue = {0};
    struct dp_queue_map_get get = {0};
    unsigned int seen=0;
    int i;
    if(!rtnl_is_locked() || READ_ONCE(owned_port)!=(int)port ||
       !port || port>15 || !subif || (subif & ~0xf00U))
        return -EINVAL;
    /* CPU logical port and absolute CPU0 dequeue port are both zero.
     * Discover its physical queue; do not assume queue 1 on later boots. */
    if(dp_deq_port_res_get(&res,0)!=DP_SUCCESS ||
       res.cqm_deq_port!=0 || res.num_deq_ports!=1 || res.num_q!=1)
        return -EIO;
    res.q_res=&queue;
    res.q_res_size=1;
    queue.q_id=-1;
    queue.cqm_deq_port=-1;
    queue.cpu_id=~0U;
    if(dp_deq_port_res_get(&res,0)!=DP_SUCCESS ||
       res.num_q!=1 || queue.q_id<=0 || queue.q_id>255 ||
       queue.cqm_deq_port!=0 || queue.cpu_id!=0)
        return -EIO;
    get.q_id=queue.q_id;
    if(dp_queue_map_get(&get,0)!=DP_SUCCESS || get.num_entry<32 ||
       get.num_entry>AOTT_CPU_MAP_CAPACITY)
        return -EIO;
    memset(cpu_maps,0xff,sizeof(cpu_maps));
    get.qmap_entry=cpu_maps;
    get.qmap_size=AOTT_CPU_MAP_CAPACITY;
    if(dp_queue_map_get(&get,0)!=DP_SUCCESS || get.num_entry<32 ||
       get.num_entry>AOTT_CPU_MAP_CAPACITY)
        return -EIO;
    for(i=0;i<get.num_entry;i++) {
        struct dp_q_map *v=&cpu_maps[i].qmap;
        if(v->dp_port>15 || v->mpe1>1 || v->mpe2>1 || v->class>15 ||
           aott_qos_vuni_seen(port,subif,v->dp_port,v->subif,
                              v->mpe1,v->mpe2,v->class,&seen))
            return -EIO;
    }
    if(seen!=~0U)
        return -EIO;
    return 0;
}
EXPORT_SYMBOL_GPL(aott_qos_vuni_ready);

static int __init aott_qos_guard_init(void)
{
    BUILD_BUG_ON(sizeof(struct dp_q_map) != 36);
    BUILD_BUG_ON(sizeof(struct dp_q_map_mask) != 12);
    BUILD_BUG_ON(sizeof(struct dp_queue_map_set) != 56);
    BUILD_BUG_ON(offsetof(struct dp_queue_map_set, map) != 8);
    BUILD_BUG_ON(offsetof(struct dp_queue_map_set, mask) != 44);
    /* A read-only module parameter is still assignable at insmod. Never
     * permit a caller to pre-claim an unrelated port through a parameter. */
    if (owned_port != -1)
        return -EINVAL;
    return 0;
}
module_init(aott_qos_guard_init);
/* Intentionally no exit: QoS dependency and VUNI ownership are boot-scoped. */
MODULE_DESCRIPTION("AoTT PRX126 native VUNI QoS queue ownership guard");
MODULE_LICENSE("GPL v2");
