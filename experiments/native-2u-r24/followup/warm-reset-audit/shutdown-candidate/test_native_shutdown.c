/* SPDX-License-Identifier: GPL-2.0-only */
/* Execute the actual native shutdown adapter with explicit stock-API doubles.
 * This is a sequencing/ownership test, not hardware/DMA qualification. */
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <stdint.h>
#define AOTT_VUNI_ENDPOINTS 5
#define AOTT_VUNI_READY 2
#define DP_F_VUNI (1U<<17)
#define DP_F_DEREGISTER 1U
#define DP_SUCCESS 0
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x,v) ((x)=(v))
#define smp_store_release(x,v) (*(x)=(v))
#define module_param_named(n,v,t,m)
#define module_param_cb(n,o,a,m)
#define pr_err(...) ((void)0)
#define pr_info(...) ((void)0)
#define SYS_RESTART 1
#define SYS_HALT 2
#define SYS_POWER_OFF 3
#define NOTIFY_DONE 0
struct module {char name[32];};
struct notifier_block {int (*notifier_call)(struct notifier_block *,unsigned long,void *);};
struct kernel_param {int dummy;};
struct kernel_param_ops {int (*set)(const char *,const struct kernel_param *);};
typedef struct {int inst,port_id,subif,alloc_flag;} dp_subif_t;
struct intel_vuni_priv {dp_subif_t dp_subif;bool subif_registered,subif_uncertain,net_registered;};
struct net_device {char name[16];struct intel_vuni_priv priv;unsigned int index;bool running,upper;};
struct dp_dev_data {int dummy;};
struct dp_port_prop {int status;unsigned int num_subif;struct module *owner;int port_id,alloc_flags;unsigned int deq_port_num;};
static struct module g_intel_vuni_module[1],other;
static struct net_device devs[5],*eth_dev[1][5];
static struct {int state;} aott_txn={AOTT_VUNI_READY};
static int aott_port=9;
static bool aott_ready,locked;
static struct {int fail,stage,port_state,count;unsigned int rx,detached,unregistered;bool gate_seen,drained,port_freed;} f;
static int sysfs_streq(const char *a,const char *b){return !strcmp(a,b);}
static bool aott_is_ready(void){return aott_ready;}
static struct intel_vuni_priv *netdev_priv(struct net_device*d){return &d->priv;}
static bool netif_running(struct net_device*d){return d->running;}
static bool netdev_has_any_upper_dev(struct net_device*d){assert(locked);return d->upper;}
static void rtnl_lock(void){assert(!locked);locked=true;}
static void rtnl_unlock(void){assert(locked);locked=false;}
static int dp_get_port_prop(int inst,int port,struct dp_port_prop*p){
 assert(locked&&!inst&&port==9);
 if(f.fail==1)return -1;
 *p=(struct dp_port_prop){.status=f.port_state,.num_subif=(unsigned)f.count,
 .owner=f.port_state?g_intel_vuni_module:NULL,.port_id=port,
 .alloc_flags=f.port_state?DP_F_VUNI:0,.deq_port_num=f.port_state?1:0};
 if(f.fail==2)p->owner=&other;
 if(f.fail==3)p->num_subif=6;
 if(f.fail==30&&f.port_freed)p->deq_port_num=1;
 if(f.fail==31&&f.detached)p->num_subif++;
 if(f.fail==32&&f.port_state==1)p->owner=&other;
 return 0;
}
static int dp_get_netif_subifid(struct net_device*d,void*a,void*b,void*c,dp_subif_t*p,int flags){
 assert(locked&&!a&&!b&&!c&&!flags);
 if(!d->priv.subif_registered){
  if(f.fail==33){*p=d->priv.dp_subif;return 0;}
  return -1;
 }
 *p=d->priv.dp_subif;
 if(f.fail==4&&d->index==3)p->port_id=7;
 return 0;
}
static void netif_tx_disable(struct net_device*d){assert(locked&&!aott_ready&&!d->running);}
static int dp_rx_enable(struct net_device*d,char*n,int en){
 assert(locked&&!aott_ready&&!en&&n==d->name);
 if(f.fail==10+(int)d->index)return -1;
 f.rx|=1U<<d->index;return 0;
}
static void synchronize_net(void){assert(locked&&f.rx==31&&!aott_ready);f.drained=true;}
static int aott_vuni_detach(struct net_device*d){
 assert(locked&&f.drained&&!aott_ready&&d->priv.subif_registered&&d->index==(unsigned)(f.count-1));
 if(f.fail==20+(int)d->index)return -1;
 d->priv.subif_registered=false;
 f.detached|=1U<<d->index;
 if(!--f.count)f.port_state=2;
 return 0;
}
static void unregister_netdevice(struct net_device*d){
 assert(locked&&!aott_ready&&!d->priv.subif_registered&&d->priv.net_registered);
 f.unregistered|=1U<<d->index;
}
static int dp_register_dev_ext(int inst,struct module*owner,int port,void*cb,struct dp_dev_data*d,unsigned flags){
 assert(locked&&!inst&&owner==g_intel_vuni_module&&port==9&&!cb&&d&&flags==DP_F_DEREGISTER);
 assert(f.detached==31&&f.unregistered==31&&!f.count&&f.port_state==2);
 if(f.fail==25)return -1;
 f.port_state=1;
 return 0;
}
static int dp_alloc_port_ext(int inst,struct module*owner,void*dev,int devport,int port,void*p,void*d,unsigned flags){
 assert(locked&&!inst&&owner==g_intel_vuni_module&&!dev&&!devport&&port==9&&!p&&!d&&flags==DP_F_DEREGISTER);
 assert(f.port_state==1&&!f.count&&f.unregistered==31);
 if(f.fail==26)return -1;
 f.port_state=0;f.port_freed=true;
 return 0;
}
#include "aott_vuni_shutdown_native.inc"
static void reset(int fail){
 memset(&f,0,sizeof(f));memset(devs,0,sizeof(devs));
 f.fail=fail;f.port_state=3;f.count=5;locked=false;aott_ready=true;
 shutdown_txn=(struct aott_shutdown_txn){.failed_step=-1};
 shutdown_state=0;shutdown_failed_step=-1;shutdown_port=-1;
 for(unsigned int i=0;i<5;i++){
  eth_dev[0][i]=&devs[i];devs[i].index=i;
  devs[i].priv=(struct intel_vuni_priv){.dp_subif={0,9,(int)i*256,DP_F_VUNI},.subif_registered=true,.net_registered=true};
 }
}
int main(void){
 unsigned int n=0;
 reset(0);assert(!aott_shutdown_param_ops.set("prepare",NULL));
 assert(shutdown_state==2&&shutdown_port==9&&shutdown_failed_step==-1&&f.port_freed&&!aott_ready&&!locked);
 assert(aott_shutdown_param_ops.set("prepare",NULL)<0);
 assert(f.unregistered==31);n++;
 for(int fail=1;fail<=4;fail++){
  reset(fail);assert(aott_shutdown_request("prepare",NULL)<0);
  assert(shutdown_state==0&&aott_ready&&!f.rx&&!f.detached&&!f.port_freed&&!locked);n++;
 }
 for(unsigned int i=0;i<5;i++){
  reset(0);devs[i].upper=true;assert(aott_shutdown_request("prepare",NULL)<0);
  assert(shutdown_state==0&&aott_ready&&!f.detached);n++;
  reset(0);devs[i].running=true;assert(aott_shutdown_request("prepare",NULL)<0);
  assert(shutdown_state==0&&aott_ready&&!f.detached);n++;
  reset(0);devs[i].priv.subif_uncertain=true;assert(aott_shutdown_request("prepare",NULL)<0);
  assert(shutdown_state==0&&aott_ready&&!f.detached);n++;
 }
 const int failures[]={10,11,12,13,14,20,21,22,23,24,25,26,30,31,32,33};
 for(unsigned int j=0;j<sizeof(failures)/sizeof(failures[0]);j++){
  reset(failures[j]);assert(aott_shutdown_request("prepare",NULL)<0);
  assert(shutdown_state==3&&!aott_ready&&shutdown_failed_step>=0&&!locked);
  unsigned int d=f.detached,u=f.unregistered;
  assert(aott_shutdown_request("prepare",NULL)<0&&f.detached==d&&f.unregistered==u);
  if(failures[j]<25||failures[j]==31||failures[j]==33)assert(!f.port_freed);
  n++;
 }
 reset(0);assert(aott_shutdown_request("invalid",NULL)<0&&aott_ready&&!f.rx);n++;
 reset(0);assert(aott_vuni_restart_nb.notifier_call(&aott_vuni_restart_nb,SYS_RESTART,NULL)==NOTIFY_DONE);
 assert(!aott_ready&&!f.detached&&!f.port_freed);n++;
 printf("PASS: %u actual native shutdown adapter cases; false success, lost ownership, dependency and retry gates\n",n);
 return 0;
}
