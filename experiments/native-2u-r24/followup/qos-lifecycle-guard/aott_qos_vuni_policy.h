/* SPDX-License-Identifier: GPL-2.0-only */
/* Native VUNI policy only. No register, queue or interface changes here.
 * The guard is claimed by the VUNI driver before netdev registration.
 * The stock QoS setup path is serialized by RTNL.
 */
#ifndef AOTT_QOS_VUNI_POLICY_H
#define AOTT_QOS_VUNI_POLICY_H
enum aott_qos_action {
    AOTT_QOS_FORWARD=0,
    AOTT_QOS_KEEP_VUNI_MAP=1,
    AOTT_QOS_REJECT=2
};
static inline enum aott_qos_action
aott_qos_vuni_policy(int owned_port, int inst, unsigned int requested_port,
                     int port_wildcard, int valid, int flag)
{
    if (!valid)
        return AOTT_QOS_REJECT;
    /* Exact transparent pass-through before VUNI ownership. */
    if (owned_port <= 0 || inst != 0)
        return AOTT_QOS_FORWARD;
    /* Never split or broaden an unknown multi-port write. */
    if (port_wildcard || requested_port > 15)
        return AOTT_QOS_REJECT;
    if (requested_port != (unsigned int)owned_port)
        return AOTT_QOS_FORWARD;
    /* Only the reviewed stock API flag (zero) is understood. */
    if (flag)
        return AOTT_QOS_REJECT;
    return AOTT_QOS_KEEP_VUNI_MAP;
}
/* Only accept unique exact downstream keys from the verified CPU queue.
 * Return 0 for unrelated entries; reject malformed or duplicate matches. */
static inline int
aott_qos_vuni_seen(unsigned int port,unsigned int subif,
                   unsigned int map_port,unsigned int map_subif,
                   unsigned int mpe1,unsigned int mpe2,unsigned int tc,
                   unsigned int *seen)
{
    unsigned int bit;
    if(map_port!=port || map_subif!=subif || mpe1==1)
        return 0;
    if(mpe1 || mpe2>1 || tc>15)
        return -1;
    bit=1U<<(mpe2*16+tc);
    if(*seen&bit) return -1;
    *seen|=bit;
    return 0;
}
#endif
