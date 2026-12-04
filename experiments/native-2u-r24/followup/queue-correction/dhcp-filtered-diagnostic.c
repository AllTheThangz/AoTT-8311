/* One DHCPDISCOVER on a native secondary UNI, no REQUEST, no IP changes.
 * Count only frames matching this probe's transaction and interface MAC.
 * No packet content, provider identity, or lease address is printed.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/if_packet.h>
#include <linux/if_ether.h>
#include <linux/filter.h>
#include <net/if.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define N 5
#define IP 20
#define UDP 8
#define DHCP 300
static uint16_t get16(const unsigned char *p) { return ((uint16_t)p[0]<<8)|p[1]; }
static void put16(unsigned char *p,uint16_t v) { p[0]=v>>8;p[1]=v&255; }
static uint16_t checksum(const unsigned char *p,size_t n) {
    uint32_t s=0;
    while(n>=2){s+=get16(p);p+=2;n-=2;}
    if(n)s+=(uint16_t)*p<<8;
    while(s>>16)s=(s&0xffff)+(s>>16);
    return (uint16_t)~s;
}
static int match(const unsigned char *p,size_t n,const unsigned char *xid,const unsigned char *mac){
    size_t off=14,ihl,end,i; const unsigned char *b,*u;
    uint16_t proto;
    if(n<14)return 0;
    proto=get16(p+12);
    for(unsigned int tags=0;tags<2&&(proto==0x8100||proto==0x88a8);tags++){
        if(n<off+4)return 0;
        proto=get16(p+off+2);off+=4;
    }
    if(proto!=0x0800||n<off+20||(p[off]>>4)!=4||p[off+9]!=17)return 0;
    ihl=(p[off]&15)*4;
    if(ihl<20||n<off+ihl+8||(get16(p+off+6)&0x3fff))return 0;
    if(get16(p+off+2)<ihl+8||get16(p+off+2)>n-off)return 0;
    u=p+off+ihl;
    size_t len=get16(u+4);
    if(len<248||len>get16(p+off+2)-ihl||n<off+ihl+len)return 0;
    b=u+8;
    if(b[1]!=1||b[2]!=6||memcmp(b+4,xid,4)||memcmp(b+28,mac,6)||
       memcmp(b+236,"\x63\x82\x53\x63",4))return 0;
    if(get16(u)==68&&get16(u+2)==67&&b[0]==1)return 1;
    if(get16(u)!=67||get16(u+2)!=68||b[0]!=2)return 0;
    end=len-8;i=240;
    while(i<end){
        unsigned int code=b[i++],l;
        if(code==255)break;
        if(!code)continue;
        if(i>=end)return 0;
        l=b[i++];if(i+l>end)return 0;
        if(code==53&&l==1&&b[i]==2)return 2;
        i+=l;
    }
    return 0;
}

static int matched_offer_offset(const unsigned char *p,size_t n,
                               const unsigned char *xid,const unsigned char *mac) {
    for(size_t o=0;o<=96 && o+244<=n;o++){
        const unsigned char *b=p+o;
        if(b[0]!=2||b[1]!=1||b[2]!=6||memcmp(b+4,xid,4)||
           memcmp(b+28,mac,6)||memcmp(b+236,"\x63\x82\x53\x63",4))continue;
        size_t i=o+240;
        while(i<n){
            unsigned int code=p[i++],l;
            if(code==255)break;
            if(!code)continue;
            if(i>=n)break;
            l=p[i++];if(i+l>n)break;
            if(code==53&&l==1&&p[i]==2)return (int)o;
            i+=l;
        }
    }
    return -1;
}

/* Kernel-side transaction-only capture. The XID, BOOTP hardware address,
 * and DHCP cookie must all agree before any frame reaches userspace.
 * Accept ordinary, VLAN-tagged, and plausible shifted header positions.
 * No promiscuous membership, address assignment, REQUEST or lease handling. */
static int install_transaction_filter(int fd, const unsigned char *xid,
                                      const unsigned char *mac) {
    struct sock_filter ins[256];
    unsigned int n=0;
    uint32_t x=((uint32_t)xid[0]<<24)|((uint32_t)xid[1]<<16)|((uint32_t)xid[2]<<8)|xid[3];
    uint32_t m=((uint32_t)mac[0]<<24)|((uint32_t)mac[1]<<16)|((uint32_t)mac[2]<<8)|mac[3];
    uint32_t tail=((uint32_t)mac[4]<<8)|mac[5];
    for(unsigned int o=26;o<=98;o+=4){
        ins[n++]=(struct sock_filter)BPF_STMT(BPF_LD|BPF_W|BPF_ABS,o+4);
        ins[n++]=(struct sock_filter)BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,x,0,7);
        ins[n++]=(struct sock_filter)BPF_STMT(BPF_LD|BPF_W|BPF_ABS,o+28);
        ins[n++]=(struct sock_filter)BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,m,0,5);
        ins[n++]=(struct sock_filter)BPF_STMT(BPF_LD|BPF_H|BPF_ABS,o+32);
        ins[n++]=(struct sock_filter)BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,tail,0,3);
        ins[n++]=(struct sock_filter)BPF_STMT(BPF_LD|BPF_W|BPF_ABS,o+236);
        ins[n++]=(struct sock_filter)BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,0x63825363U,0,1);
        ins[n++]=(struct sock_filter)BPF_STMT(BPF_RET|BPF_K,2048);
    }
    ins[n++]=(struct sock_filter)BPF_STMT(BPF_RET|BPF_K,0);
    struct sock_fprog prog={.len=n,.filter=ins};
    return setsockopt(fd,SOL_SOCKET,SO_ATTACH_FILTER,&prog,sizeof(prog));
}
static int64_t now_ms(void) {
    struct timespec ts;
    if(clock_gettime(CLOCK_MONOTONIC,&ts))return -1;
    return (int64_t)ts.tv_sec*1000+ts.tv_nsec/1000000;
}
int main(int argc,char **argv){
    struct pollfd f[N]; unsigned int counts[N][3][2]={{{0}}};
    unsigned int candidates[N]={0},noncanonical[N]={0},packets[N]={0};
    int first_offset[N]={-1,-1,-1,-1,-1};
    int first_len[N]={0};

    unsigned char mac[6],xid[4],frame[14+IP+UDP+DHCP]={0},buf[2048];
    unsigned char *ip=frame+14,*udp=ip+IP,*b=udp+UDP,*opt=b+240;
    struct ifreq req={0}; struct sockaddr_ll sa={0};
    int ur=-1,rc=1;int64_t deadline;
    for(int i=0;i<N;i++){f[i].fd=-1;f[i].events=POLLIN;}
    if(argc!=N+1||strcmp(argv[1],"VANI0")||strcmp(argv[2],"VUNI0_0")){
        fprintf(stderr,"Usage: probe VANI0 VUNI0_0 SECOND_GEM PRIMARY_UNI PRIMARY_GEM\n");return 2;
    }
    int ctl=socket(AF_INET,SOCK_DGRAM,0);
    if(ctl<0)goto done;
    snprintf(req.ifr_name,sizeof(req.ifr_name),"%s",argv[1]);
    if(ioctl(ctl,SIOCGIFFLAGS,&req)||!(req.ifr_flags&IFF_UP)||
       ioctl(ctl,SIOCGIFHWADDR,&req)){close(ctl);goto done;}
    memcpy(mac,req.ifr_hwaddr.sa_data,6);close(ctl);
    ur=open("/dev/urandom",O_RDONLY);if(ur<0||read(ur,xid,4)!=4)goto done;
    close(ur);ur=-1;
    for(int i=0;i<N;i++){
        unsigned int idx=if_nametoindex(argv[i+1]);if(!idx)goto done;
        f[i].fd=socket(AF_PACKET,SOCK_RAW,0);if(f[i].fd<0)goto done;
        if(install_transaction_filter(f[i].fd,xid,mac))goto done;
        memset(&sa,0,sizeof(sa));sa.sll_family=AF_PACKET;sa.sll_protocol=htons(ETH_P_ALL);sa.sll_ifindex=idx;
        if(bind(f[i].fd,(struct sockaddr*)&sa,sizeof(sa)))goto done;
        if(fcntl(f[i].fd,F_SETFL,O_NONBLOCK))goto done;
    }
    puts("Transaction-only socket filters installed before discovery.");
    memset(frame,255,6);memcpy(frame+6,mac,6);put16(frame+12,0x0800);
    ip[0]=0x45;put16(ip+2,IP+UDP+DHCP);ip[8]=64;ip[9]=17;memset(ip+16,255,4);
    put16(ip+10,checksum(ip,IP));
    put16(udp,68);put16(udp+2,67);put16(udp+4,UDP+DHCP);
    b[0]=1;b[1]=1;b[2]=6;memcpy(b+4,xid,4);put16(b+10,0x8000);memcpy(b+28,mac,6);
    memcpy(b+236,"\x63\x82\x53\x63",4);
    *opt++=53;*opt++=1;*opt++=1; *opt++=55;*opt++=5;*opt++=1;*opt++=3;*opt++=6;*opt++=51;*opt++=54;*opt++=255;
    memset(&sa,0,sizeof(sa));sa.sll_family=AF_PACKET;sa.sll_ifindex=if_nametoindex(argv[1]);sa.sll_protocol=htons(ETH_P_IP);sa.sll_halen=6;memset(sa.sll_addr,255,6);
    if(sendto(f[0].fd,frame,sizeof(frame),0,(struct sockaddr*)&sa,sizeof(sa))!=(ssize_t)sizeof(frame))goto done;
    printf("One DHCPDISCOVER submitted on VANI0; DHCPREQUEST disabled.\n");fflush(stdout);
    deadline=now_ms()+3000;
    while(now_ms()<deadline){
        int left=(int)(deadline-now_ms());if(left<0)break;
        int pr=poll(f,N,left);if(pr<0&&errno==EINTR)continue;if(pr<=0)break;
        for(int i=0;i<N;i++)if(f[i].revents&POLLIN){
            for(int j=0;j<32;j++){
                struct sockaddr_ll from;socklen_t sl=sizeof(from);
                ssize_t n=recvfrom(f[i].fd,buf,sizeof(buf),MSG_DONTWAIT,(struct sockaddr*)&from,&sl);
                if(n<0)break;
                int type=match(buf,(size_t)n,xid,mac);
                packets[i]++;
                int off=matched_offer_offset(buf,(size_t)n,xid,mac);
                if(off>=0 && from.sll_pkttype!=PACKET_OUTGOING){
                    candidates[i]++;
                    if(first_offset[i]<0){first_offset[i]=off;first_len[i]=(int)n;}
                    if(type!=2)noncanonical[i]++;
                }

                if(type)counts[i][type][from.sll_pkttype==PACKET_OUTGOING]++;
                if(i==0 && type==2 && from.sll_pkttype!=PACKET_OUTGOING){
                    int64_t shortened=now_ms()+250;
                    if(shortened<deadline)deadline=shortened;
                }
            }
        }
    }
    for(int i=0;i<N;i++)printf("%s discover_rx=%u discover_tx=%u offer_rx=%u offer_tx=%u\n",argv[i+1],counts[i][1][0],counts[i][1][1],counts[i][2][0],counts[i][2][1]);
    for(int i=0;i<N;i++){
        struct tpacket_stats st={0};socklen_t sl=sizeof(st);
        int have=getsockopt(f[i].fd,SOL_PACKET,PACKET_STATISTICS,&st,&sl)==0;
        printf("%s sampled=%u matching_offer_payload=%u noncanonical=%u first_bootp_offset=%d first_length=%d capture_drops=%u stats_valid=%d\n",
            argv[i+1],packets[i],candidates[i],noncanonical[i],first_offset[i],first_len[i],st.tp_drops,have);
    }
    if(counts[0][2][0]&&!counts[3][1][0]&&!counts[3][1][1]&&!counts[4][1][0]&&!counts[4][1][1]&&!counts[3][2][0]&&!counts[3][2][1]&&!counts[4][2][0]&&!counts[4][2][1]){
        puts("PASS: matched secondary-service DHCP offer on VANI0; no matching primary-path frame observed.");
        rc=0;
    }else{
        puts("INCONCLUSIVE: no isolated matching offer on VANI0; inspect native counters. No lease accepted.");
        rc=3;
    }
done:
    if(rc==1)perror("DHCP discovery probe setup/send");
    if(ur>=0)close(ur);
    for(int i=0;i<N;i++)if(f[i].fd>=0)close(f[i].fd);
    return rc;
}
