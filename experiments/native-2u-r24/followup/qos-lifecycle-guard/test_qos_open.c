/* SPDX-License-Identifier: GPL-2.0-only */
/* Host/MIPS tests of the actual extracted queue-readback and open gates. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include "aott_qos_vuni_policy.h"
#define DP_SUCCESS 0
#define DP_FAILURE -1
#define DP_F_VUNI (1U<<17)
#define READ_ONCE(x) (x)
#define EXPORT_SYMBOL_GPL(x)
#define AOTT_CPU_MAP_CAPACITY 1024
struct dp_q_map {unsigned int mpe1,mpe2,dp_port,flowid,subif,dec,enc,class,egflag;};
struct dp_queue_map_entry {struct dp_q_map qmap;};
struct dp_queue_map_get {int inst,q_id;unsigned int egflag;int num_entry,qmap_size;struct dp_queue_map_entry *qmap_entry;};
struct dp_queue_res {int q_id,cqm_deq_port;unsigned int cpu_id;};
struct dp_dequeue_res {int inst;void *dev;int dp_port,cqm_deq_idx,cqm_deq_port,num_deq_ports,num_q,q_res_size;struct dp_queue_res *q_res;};
typedef struct {int inst,port_id,alloc_flag,subif;unsigned char lookup_mode;} dp_subif_t;
struct intel_vuni_priv {bool subif_registered,vani;dp_subif_t dp_subif;};
struct net_device {char name[16];struct intel_vuni_priv priv;};
#define netdev_priv(d) (&(d)->priv)
static struct dp_queue_map_entry cpu_maps[AOTT_CPU_MAP_CAPACITY];
static int owned_port;
static bool locked;
static struct net_device devs[2],*eth_dev[1][2];
static struct {
 int mode,res_calls,get_calls,rx_calls,tx_calls;
 int cpu_q;
 bool ready;
} f;
static int rtnl_is_locked(void){return locked;}
static int dp_deq_port_res_get(struct dp_dequeue_res *r,int flag){
 assert(!flag&&!r->inst&&!r->dev&&!r->dp_port&&!r->cqm_deq_idx);
 f.res_calls++;
 if(f.mode==1 || (f.mode==2&&r->q_res))return -1;
 r->cqm_deq_port=f.mode==3?24:0;
 r->num_deq_ports=1;r->num_q=f.mode==4?2:1;
 if(r->q_res){
  assert(r->q_res_size==1);
  r->q_res[0]=(struct dp_queue_res){f.cpu_q,f.mode==5?24:0,f.mode==6?1U:0U};
 }
 return 0;
}
static int dp_queue_map_get(struct dp_queue_map_get *g,int flag){
 assert(!flag&&!g->inst&&g->q_id==f.cpu_q);
 f.get_calls++;
 if(f.mode==7 || (f.mode==8&&g->qmap_entry))return -1;
 g->num_entry=f.mode==9?1025:f.mode==10?31:33;
 if(!g->qmap_entry)return 0;
 assert(g->qmap_size==1024);
 if(f.mode==11)return 0; /* vendor says success but omitted output */
 for(int i=0;i<32;i++)
  g->qmap_entry[i].qmap=(struct dp_q_map){.mpe2=i/16,.dp_port=6,.subif=256,.class=i%16};
 g->qmap_entry[32].qmap=(struct dp_q_map){.dp_port=4,.subif=256};
 if(f.mode==12)g->qmap_entry[0].qmap.subif=512;
 if(f.mode==13)g->qmap_entry[0].qmap.class=1;
 if(f.mode==14)g->qmap_entry[0].qmap.mpe2=2;
 if(f.mode==15)g->qmap_entry[32].qmap.dp_port=16;
 return 0;
}
#include "actual_qos_ready.inc"
static int aott_is_ready(void){return f.ready;}
static int dp_get_netif_subifid(struct net_device *d,void *a,void *b,void *c,dp_subif_t *id,int flag){
 assert(!a&&!b&&!c&&!flag&&d==&devs[1]);
 if(f.mode==16)return -1;
 *id=d->priv.dp_subif;
 if(f.mode==17)id->lookup_mode=1;
 if(f.mode==18)id->alloc_flag=0;
 if(f.mode==19)id->port_id=4;
 if(f.mode==20)id->subif=512;
 return 0;
}
static int dp_rx_enable(struct net_device *d,char *n,int en){
 assert((d==&devs[0]||d==&devs[1])&&n==d->name&&en==1);
 f.rx_calls++;return f.mode==21?-1:0;
}
static void netif_tx_start_all_queues(struct net_device *d){assert(d);f.tx_calls++;}
#include "actual_vuni_open.inc"
static void reset(int mode){
 memset(&f,0,sizeof(f));memset(devs,0,sizeof(devs));
 f.mode=mode;f.cpu_q=37;f.ready=true;locked=true;owned_port=6;
 for(int i=0;i<2;i++){
  eth_dev[0][i]=&devs[i];devs[i].priv.subif_registered=true;
  devs[i].priv.vani=i==0;
  devs[i].priv.dp_subif=(dp_subif_t){0,6,DP_F_VUNI,i*256,2};
 }
}
int main(void){
 int tests=0;
 reset(0);assert(!vuni_open(&devs[1])&&f.rx_calls==1&&f.tx_calls==1);tests++;
 reset(0);assert(!vuni_open(&devs[0])&&f.rx_calls==1&&f.tx_calls==1);tests++;
 for(int mode=1;mode<=20;mode++){
  reset(mode);assert(vuni_open(&devs[1])==-EIO&&!f.rx_calls&&!f.tx_calls);tests++;
  reset(mode);assert(vuni_open(&devs[0])==-EIO&&!f.rx_calls&&!f.tx_calls);tests++;
 }
 reset(21);assert(vuni_open(&devs[1])==-EIO&&f.rx_calls==1&&!f.tx_calls);tests++;
 reset(0);locked=false;assert(vuni_open(&devs[1])==-EIO&&!f.rx_calls);tests++;
 reset(0);owned_port=4;assert(vuni_open(&devs[1])==-EIO&&!f.rx_calls);tests++;
 reset(0);f.ready=false;assert(vuni_open(&devs[1])==-EAGAIN&&!f.rx_calls);tests++;
 reset(0);eth_dev[0][1]=NULL;assert(vuni_open(&devs[0])==-EIO&&!f.rx_calls);tests++;
 reset(0);devs[1].priv.subif_registered=false;assert(vuni_open(&devs[0])==-EIO&&!f.rx_calls);tests++;
 reset(0);f.cpu_q=0;assert(vuni_open(&devs[1])==-EIO&&!f.rx_calls);tests++;
 printf("PASS: %d extracted native readback/open scenarios; RX gated on failures\n",tests);
 return 0;
}
