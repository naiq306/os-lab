#ifndef __INCLUDE_NET_H__
#define __INCLUDE_NET_H__

#include <os/list.h>
#include <type.h>

#define PKT_NUM 32

#define ETH_ALEN 6u                 // Length of MAC address
#define ETH_P_IP 0x0800u            // IP protocol
// Ethernet header
struct ethhdr {
    uint8_t ether_dmac[ETH_ALEN];   // destination mac address
    uint8_t ether_smac[ETH_ALEN];   // source mac address
    uint16_t ether_type;            // protocol format
};

// Simplified reliable stream protocol
#define NET_MAGIC 0x45
#define NET_FLAG_DAT 0x01
#define NET_FLAG_RSD 0x02
#define NET_FLAG_ACK 0x04
#define NET_DATA_OFFSET 54  // payload starts at the 55th byte of the frame

void net_handle_irq(void);
void check_recv_block(void);
int do_net_recv(void *rxbuffer, int pkt_num, int *pkt_lens);
int do_net_send(void *txpacket, int length);
int do_net_recv_stream(void *buffer, int *nbytes);

#endif  // __INCLUDE_NET_H__
