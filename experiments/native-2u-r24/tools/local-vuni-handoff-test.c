/* R24 native local endpoint handoff smoke test.
 * Send ONE frame through the VUNI driver's local TX->VANI RX branch.
 * Does not transmit through VANI, physical Ethernet or a GEM interface.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <linux/if_packet.h>
#include <linux/if_ether.h>
#include <net/if.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#define TEST_ETHERTYPE 0x88b5
static int getmac(int fd, const char *name, unsigned char *mac) {
 struct ifreq q;
 memset(&q,0,sizeof(q));
 snprintf(q.ifr_name,sizeof(q.ifr_name),"%s",name);
 if(ioctl(fd,SIOCGIFFLAGS,&q)<0 || !(q.ifr_flags&IFF_UP)) return -1;
 if(ioctl(fd,SIOCGIFHWADDR,&q)<0) return -1;
 memcpy(mac,q.ifr_hwaddr.sa_data,6);return 0;
}
int main(void) {
 const char *src="VUNI0_0",*dst="VANI0";
 unsigned int si=if_nametoindex(src),di=if_nametoindex(dst);
 unsigned char frame[64]={0},received[2048],sm[6],dm[6];
 const char payload[]="AOTT-R24-LOCAL-VUNI-HANDOFF-ONLY";
 struct sockaddr_ll sa={0},from={0};
 struct pollfd pfd;
 int rx=-1,tx=-1,rc=1;
 if(!si||!di||si==di){fprintf(stderr,"Missing distinct native endpoints\n");return 2;}
 rx=socket(AF_PACKET,SOCK_RAW,htons(TEST_ETHERTYPE));
 tx=socket(AF_PACKET,SOCK_RAW,htons(TEST_ETHERTYPE));
 if(rx<0||tx<0){perror("packet socket");goto done;}
 if(getmac(tx,src,sm)||getmac(rx,dst,dm)){perror("endpoint MAC or state");goto done;}
 sa.sll_family=AF_PACKET;sa.sll_protocol=htons(TEST_ETHERTYPE);sa.sll_ifindex=di;
 if(bind(rx,(struct sockaddr*)&sa,sizeof(sa))<0){perror("bind VANI0");goto done;}
 memcpy(frame,dm,6);memcpy(frame+6,sm,6);
 frame[12]=0x88;frame[13]=0xb5;memcpy(frame+14,payload,sizeof(payload)-1);
 sa.sll_ifindex=si;sa.sll_halen=6;memcpy(sa.sll_addr,dm,6);
 if(sendto(tx,frame,sizeof(frame),0,(struct sockaddr*)&sa,sizeof(sa))!=sizeof(frame)){perror("send VUNI0_0");goto done;}
 pfd.fd=rx;pfd.events=POLLIN;
 if(poll(&pfd,1,1500)<=0){fprintf(stderr,"No local VANI0 receive within 1.5 seconds\n");goto done;}
 socklen_t n=sizeof(from);
 ssize_t len=recvfrom(rx,received,sizeof(received),MSG_DONTWAIT,(struct sockaddr*)&from,&n);
 if(len!=(ssize_t)sizeof(frame)||from.sll_ifindex!=(int)di||from.sll_pkttype==PACKET_OUTGOING||memcmp(received,frame,sizeof(frame))){
  fprintf(stderr,"Local frame mismatch (len=%zd ifindex=%d type=%u)\n",len,from.sll_ifindex,from.sll_pkttype);goto done;
 }
 printf("PASS: one %zu-byte frame delivered byte-for-byte from %s to %s (native local handoff only)\n",sizeof(frame),src,dst);rc=0;
done:
 if(rx>=0)close(rx);
 if(tx>=0)close(tx);
 return rc;
}
