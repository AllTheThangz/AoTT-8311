#include <stdbool.h>
#include <stdint.h>
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
typedef uint32_t u32;
#define AOTT_VUNI_CLASS_SELECT 1U
#define AOTT_VUNI_BP_CPU_ENABLE 2U
#define AOTT_VUNI_SUPPORTED_FLAGS 3U
#define DP_FAILURE -1
#define DP_SUCCESS 0
#define GSW_statusOk 0
#define GSW_QOS_PORT_CFG_GET 1
#define GSW_QOS_PORT_CFG_SET 2
#define GSW_QOS_CLASS_SELECT_NO 0
#define GSW_QOS_CLASS_SELECT_SPCP_DSCP 6
typedef void *GSW_API_HANDLE;
typedef struct { uint16_t nPortId; int eClassMode; uint8_t nTrafficClass; } GSW_QoS_portCfg_t;
struct intel_vuni_priv {u32 ethtool_flags;int vani,dp_port_id;};
struct net_device { struct intel_vuni_priv priv; };
struct dp_bp_attr {int inst; struct net_device *dev;bool en;};
#define netdev_priv(d) (&(d)->priv)
#define IS_ERR_OR_NULL(p) (!(p))
static struct {bool ready;int fail,opened,closed,got,set,bp;unsigned port,traffic,mode;} f;
static bool aott_is_ready(void){return f.ready;}
static GSW_API_HANDLE gsw_api_kopen(char *p){assert(!strcmp(p,"/dev/switch_api/0"));f.opened++;return f.fail==1?NULL:&f;}
static int gsw_api_kclose(GSW_API_HANDLE h){assert(h==&f);f.closed++;return 0;}
static int gsw_api_kioctl(GSW_API_HANDLE h,u32 cmd,void *arg){GSW_QoS_portCfg_t *q=arg;assert(h==&f&&q->nPortId==f.port);if(cmd==GSW_QOS_PORT_CFG_GET){f.got++;q->eClassMode=9;q->nTrafficClass=f.traffic;return f.fail==2?-1:0;}assert(cmd==GSW_QOS_PORT_CFG_SET&&f.got==1&&q->nTrafficClass==f.traffic);f.set++;f.mode=q->eClassMode;return f.fail==3?-1:0;}
static int dp_set_bp_attr(struct dp_bp_attr *bp,int flag){assert(bp->inst==0&&flag==0&&bp->dev);f.bp++;return f.fail==4?-1:0;}
#include "actual_qos.inc"
static void reset(struct net_device *d){memset(&f,0,sizeof(f));f.ready=true;f.port=9;f.traffic=7;d->priv=(struct intel_vuni_priv){0,0,9};}
int main(void){
struct net_device d;int n=0;
reset(&d);f.ready=false;assert(aott_vuni_set_priv_flags(&d,1)==-EAGAIN&&!f.opened);n++;
reset(&d);assert(aott_vuni_set_priv_flags(&d,4)==-EINVAL&&!f.opened);n++;
reset(&d);d.priv.vani=1;assert(aott_vuni_set_priv_flags(&d,1)==-EPERM&&!f.opened);n++;
reset(&d);d.priv.dp_port_id=-1;assert(aott_vuni_set_priv_flags(&d,1)==-EPERM&&!f.opened);n++;
reset(&d);assert(!aott_vuni_set_priv_flags(&d,0)&&!f.opened);n++;
reset(&d);assert(aott_vuni_set_priv_flags(&d,3)==-EINVAL&&!f.opened&&!f.bp);n++;
reset(&d);f.fail=1;assert(aott_vuni_set_priv_flags(&d,1)==-EOPNOTSUPP&&f.opened==1&&!f.closed&&!d.priv.ethtool_flags);n++;
reset(&d);f.fail=2;assert(aott_vuni_set_priv_flags(&d,1)==-EIO&&f.got==1&&!f.set&&f.closed==1&&!d.priv.ethtool_flags);n++;
reset(&d);f.fail=3;assert(aott_vuni_set_priv_flags(&d,1)==-EIO&&f.set==1&&f.closed==1&&!d.priv.ethtool_flags);n++;
reset(&d);assert(!aott_vuni_set_priv_flags(&d,1)&&f.mode==6&&f.closed==1&&d.priv.ethtool_flags==1);n++;
reset(&d);d.priv.ethtool_flags=1;assert(!aott_vuni_set_priv_flags(&d,0)&&f.mode==0&&f.closed==1&&!d.priv.ethtool_flags);n++;
reset(&d);f.fail=4;assert(aott_vuni_set_priv_flags(&d,2)==-EIO&&f.bp==1&&!d.priv.ethtool_flags);n++;
reset(&d);assert(!aott_vuni_set_priv_flags(&d,2)&&f.bp==1&&d.priv.ethtool_flags==2&&!f.opened);n++;
printf("PASS: %d extracted switch-policy callback tests\n",n);
}
