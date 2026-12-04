/* Tests the actual extracted driver lifecycle callbacks using explicit
 * kernel/datapath doubles. Not a native hardware or ABI test. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include "aott_vuni_txn.h"
typedef uint32_t u32;
typedef struct {int port_id,subif;} dp_subif_t;
struct module {char name[32];};
struct intel_vuni_priv {
 int id,vani,dp_port_id,extra_subif_domain,lock;
 struct module *owner; dp_subif_t dp_subif;
 bool subif_uncertain,subif_registered,net_registered;
};
struct net_device {
 char name[16];
 int dev_id,watchdog_timeo,needed_headroom,features,hw_features,vlan_features;
 const void *netdev_ops,*ethtool_ops,*parent;
 struct intel_vuni_priv priv; int idx; int dev;
};
struct platform_device {int dev;};
struct intel_net_soc_data {int queue_num;};
struct dp_subif_data {unsigned flag_ops,domain_id,domain_members,rx_en_flag;};
struct dp_port_data {int dummy;};
typedef struct {unsigned eg_pmac_flags;struct {int pmac;} eg_pmac;} dp_pmac_cfg_t;
typedef int (*dp_restart_tx_fn_t)(void *);
typedef int (*dp_rx_fn_t)(void *);
typedef struct {int (*stop_fn)(void *);dp_restart_tx_fn_t restart_fn;dp_rx_fn_t rx_fn;} dp_cb_t;
struct dp_dev_data {int max_ctp;};
struct dp_bp_attr {int inst,en;struct net_device *dev;};
#define DP_SUCCESS 0
#define DP_FAILURE -1
#define DP_F_VUNI (1U<<17)
#define DP_F_DEREGISTER 1U
#define DP_SUBIF_VANI (1U<<3)
#define DP_SUBIF_RX_FLAG (1U<<5)
#define DP_SUBIF_SWDEV (1U<<6)
#define DP_SUBIF_BR_DOMAIN (1U<<14)
#define DP_BR_DM_MEMBER(n) (1U<<(n))
enum {DP_BR_DM_UC,DP_BR_DM_MC,DP_BR_DM_BC1,DP_BR_DM_BC2,DP_BR_DM_US};
enum {VUNI_BR_DOMAIN_NO,VUNI_BR_DOMAIN_UC,VUNI_BR_DOMAIN_MC,VUNI_BR_DOMAIN_BC,VUNI_BR_DOMAIN_US};
#define EG_PMAC_F_PMAC 1U
#define IFNAMSIZ 16
#define DP_MAX_PMAC_LEN 8
#define INTEL_VUNI_TX_TIMEOUT 100
#define NETIF_F_SG 1
#define netdev_priv(d) (&(d)->priv)
#define WRITE_ONCE(dst,src) ((dst)=(src))
#define SET_NETDEV_DEV(d,p) ((d)->parent=(p))
#define spin_lock_init(p) (*(p)=0)
#define eth_hw_addr_random(d) ((void)(d))
#define pr_info(...) ((void)0)

static struct module g_intel_vuni_module[1];
static struct net_device *eth_dev[1][AOTT_VUNI_ENDPOINTS];
static int aott_port=DP_FAILURE;
static const int intel_vuni_drv_ops,ethtool_ops;
static const char *const aott_names[]={"VANI0","VUNI0_0","VUNI0_1","VUNI0_us","VUNI0_2"};
static const u32 aott_domains[]={0,1,2,4,3};
static int dp_fp_stop_tx(void *p){(void)p;return 0;}
static int dp_fp_restart_tx(void *p){(void)p;return 0;}
static int dp_fp_rx(void *p){(void)p;return 0;}
static int vuni_init(struct net_device *dev);
static struct fixture {
 int fail,mode,relfail,alloc_seq;
 unsigned allocated,attached,registered,policies;
 bool port,device;
 unsigned assigned_checks,freed;
} f;
/* 1=definite, 2=partial vendor failure, 3=Linux fails after ndo_init. */
static bool fail(int step,int mode){return f.fail==step&&f.mode==mode;}
static struct net_device *alloc_etherdev_mq(size_t size,int queues){
 int i=f.alloc_seq++;
 assert(size==sizeof(struct intel_vuni_priv)&&queues==8&&i<5);
 if(fail(i,1))return NULL;
 struct net_device *d=calloc(1,sizeof(*d));assert(d);
 d->idx=i;f.allocated|=1U<<i;return d;
}
static void free_netdev(struct net_device *d){
 unsigned bit=1U<<d->idx;
 assert(!f.port&&!f.device&&!(f.attached&bit)&&!(f.registered&bit));
 assert(f.allocated&bit);f.allocated&=~bit;f.freed++;free(d);
}
static int dp_alloc_port_ext(int inst,struct module *owner,struct net_device *d,
 int dev_port,int port,dp_pmac_cfg_t *pmac,struct dp_port_data *data,unsigned flags){
 assert(!inst&&owner==&g_intel_vuni_module[0]&&!dev_port);
 if(flags==DP_F_DEREGISTER){
  assert(f.port&&!f.device&&!f.attached&&port==9);
  if(f.relfail==5)return -1;
  f.port=false;return 0;
 }
 assert(flags==DP_F_VUNI&&d==eth_dev[0][0]&&!port&&pmac&&data);
 assert(f.allocated==31&&!f.port&&pmac->eg_pmac.pmac==1);
 f.port=true;return fail(5,2)?-1:9;
}
static int dp_register_dev_ext(int inst,struct module *owner,unsigned port,
 dp_cb_t *cb,struct dp_dev_data *data,unsigned flags){
 assert(!inst&&owner==&g_intel_vuni_module[0]&&port==9&&f.port&&data);
 if(flags==DP_F_DEREGISTER){
  assert(f.device&&!cb&&!f.attached);
  if(f.relfail==6)return -1;
  f.device=false;return 0;
 }
 assert(!flags&&!f.device&&cb&&cb->rx_fn&&data->max_ctp==6);
 f.device=true;return fail(6,2)?-1:0;
}
static int dp_register_subif_ext(int inst,struct module *owner,struct net_device *d,
 char *name,dp_subif_t *id,struct dp_subif_data *data,unsigned flags){
 int i=d->idx,step=7+i; unsigned bit=1U<<i;
 assert(!inst&&owner==&g_intel_vuni_module[0]&&f.device&&id->port_id==9);
 assert(!strcmp(name,aott_names[i]));
 if(flags==DP_F_DEREGISTER){
  assert(f.attached&bit);assert(id->subif==17+16*i);f.assigned_checks++;
  assert(i?data==NULL:data&&data->flag_ops==(DP_SUBIF_VANI|DP_SUBIF_SWDEV));
  if(f.relfail==step)return -1;
  f.attached&=~bit;f.policies&=~bit;return 0;
 }
 assert(!flags&&!(f.attached&bit)&&id->subif==-1&&data);
 assert(data->flag_ops&DP_SUBIF_RX_FLAG);assert(!data->rx_en_flag);
 if(!i)assert(data->flag_ops==(DP_SUBIF_VANI|DP_SUBIF_SWDEV|DP_SUBIF_RX_FLAG));
 else{
  const int domains[]={-1,DP_BR_DM_UC,DP_BR_DM_MC,DP_BR_DM_US,DP_BR_DM_BC1};
  assert(data->flag_ops==(DP_SUBIF_BR_DOMAIN|DP_SUBIF_RX_FLAG));
  assert(data->domain_id==(unsigned)domains[i]);
 }
 f.attached|=bit;id->subif=17+16*i;return fail(step,2)?-1:0;
}
static int register_netdev(struct net_device *d){
 unsigned bit=1U<<d->idx;int step=7+d->idx;
 assert(f.device&&!(f.registered&bit)&&d->parent);
 if(fail(step,1))return -EIO;
 int rc=vuni_init(d);if(rc)return rc;
 if(fail(step,3))return -EIO;
 f.registered|=bit;return 0;
}
static void unregister_netdev(struct net_device *d){
 unsigned bit=1U<<d->idx;
 assert((f.registered&bit)&&!(f.attached&bit));f.registered&=~bit;
}
static int dp_set_bp_attr(struct dp_bp_attr *bp,int flags){
 int i=bp->dev->idx;assert(!flags&&!bp->inst&&!bp->en&&i>0);
 assert(f.attached==31&&f.registered==31);
 f.policies|=1U<<i;return fail(11+i,2)?-1:0;
}
static void synchronize_net(void){assert(!f.device&&!f.attached);}
#include "actual_callbacks.inc"
static const struct aott_vuni_txn_ops ops={aott_vuni_acquire,aott_vuni_release};
static void reset(int step,int mode,int relfail){
 for(int i=0;i<5;i++){free(eth_dev[0][i]);eth_dev[0][i]=NULL;}
 memset(&f,0,sizeof(f));aott_port=DP_FAILURE;
 f.fail=step;f.mode=mode;f.relfail=relfail;
}
int main(void){
 struct net_device pd={0};struct aott_vuni_txn t;int n=0;
 reset(-1,0,-1);memset(&t,0,sizeof(t));
 assert(!aott_vuni_txn_start(&t,&ops,&pd));
 assert(t.state==AOTT_VUNI_READY&&f.allocated==31&&f.attached==31&&f.registered==31&&f.policies==30);
 n++;
 for(int i=0;i<5;i++){
  reset(i,1,-1);memset(&t,0,sizeof(t));
  assert(aott_vuni_txn_start(&t,&ops,&pd)<0&&t.state==AOTT_VUNI_ROLLED_BACK);
  assert(!f.allocated&&!f.port&&!f.device&&!f.attached&&!f.registered&&f.freed==(unsigned)i);n++;
 }
 for(int i=5;i<16;i++){
  reset(i,2,-1);memset(&t,0,sizeof(t));
  assert(aott_vuni_txn_start(&t,&ops,&pd)==1&&t.state==AOTT_VUNI_QUARANTINED);
  assert(f.allocated==31&&!f.freed&&f.port&&t.failed_step==i);n++;
 }
 for(int i=7;i<12;i++)for(int mode=1;mode<=3;mode+=2){
  reset(i,mode,-1);memset(&t,0,sizeof(t));
  assert(aott_vuni_txn_start(&t,&ops,&pd)<0&&t.state==AOTT_VUNI_ROLLED_BACK);
  assert(!f.allocated&&!f.port&&!f.device&&!f.attached&&!f.registered&&f.freed==5);
  assert(f.assigned_checks==(unsigned)(i-7+(mode==3)));n++;
 }
 for(int j=5;j<=10;j++){
  reset(11,1,j);memset(&t,0,sizeof(t));
  assert(aott_vuni_txn_start(&t,&ops,&pd)==1&&t.state==AOTT_VUNI_QUARANTINED);
  assert(t.rollback_failed_step==j&&f.allocated==31&&!f.freed&&f.port);n++;
 }
 for(int i=7;i<12;i++){
  reset(i,3,i);memset(&t,0,sizeof(t));
  assert(aott_vuni_txn_start(&t,&ops,&pd)==1&&t.state==AOTT_VUNI_QUARANTINED);
  assert(t.failed_step==i&&f.allocated==31&&!f.freed&&(f.attached&(1U<<(i-7))));n++;
 }
 reset(-1,0,-1);
 printf("PASS: %d actual-callback scenarios; assigned subinterface IDs and quarantine ownership preserved\n",n);
 return 0;
}
