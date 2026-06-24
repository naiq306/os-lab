#include <e1000.h>
#include <type.h>
#include <os/sched.h>
#include <os/string.h>
#include <os/list.h>
#include <os/smp.h>
#include <os/net.h>
#include <os/time.h>
#include <printk.h>

static LIST_HEAD(send_block_queue);
static LIST_HEAD(recv_block_queue);

// Configs for reliable stream protocol
#define NET_MAX_PKTS 128
#define NET_HDR_SIZE 8

typedef struct {
    uint32_t seq;
    uint16_t len;
    uint8_t  flags;
    uint8_t  valid;
} pkt_meta_t;

static uint8_t  stream_buf[NET_MAX_PKTS * RX_PKT_SIZE];
static pkt_meta_t stream_meta[NET_MAX_PKTS];
static uint32_t expected_seq;
static uint32_t total_size;
static int stream_active;
static uint8_t last_prefix[NET_DATA_OFFSET];
static int last_prefix_valid;
static uint8_t last_frame[RX_PKT_SIZE];
static int last_frame_len;
static uint32_t max_seen;
static uint32_t last_acked;

static inline uint16_t load_u16(const uint8_t *p){ return ((uint16_t)p[0] << 8) | p[1]; }
static inline uint32_t load_u32(const uint8_t *p){ return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static inline void store_u16(uint8_t *p, uint16_t v){ p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }

// Recompute IPv4 header checksum (assumes no options, ihl=5)
static uint16_t ip_checksum(uint8_t *ip)
{
    uint16_t sum1 = 0;
    uint16_t sum2 = 0;
    for (int i = 0; i < 20; i++) {
        sum1 = (sum1 + ip[i]) % 0xff;
        sum2 = (sum2 + sum1) % 0xff;
    }
    return (sum2 << 8) | sum1;
}

// Build ACK/RSD by reusing the most recent DAT prefix so L2 headers are sane.
static inline void build_reply_prefix(uint8_t *tx)
{
    memcpy(tx, last_frame, (size_t)last_frame_len);

    // swap MACs
    for (int i = 0; i < 6; ++i) {
        uint8_t tmp = tx[i];
        tx[i] = tx[6 + i];
        tx[6 + i] = tmp;
    }

    // swap IPv4 src/dst (Ethernet header 14 bytes, then IP)
    if (last_frame_len >= 34) {
        uint8_t *ip = tx + 14;
        // Only handle IPv4 with no options (IHL=5)
        uint8_t ihl = ip[0] & 0x0f;
        if (ihl == 5) {
            uint8_t tmp[4];
            memcpy(tmp, ip + 12, 4);
            memcpy(ip + 12, ip + 16, 4);
            memcpy(ip + 16, tmp, 4);
            // swap L4 ports (assuming TCP/UDP header right after IP)
            if (last_frame_len >= 14 + 20 + 4) {
                uint8_t *l4 = ip + 20;
                uint8_t ptmp[2];
                memcpy(ptmp, l4, 2);
                memcpy(l4, l4 + 2, 2);
                memcpy(l4 + 2, ptmp, 2);
            }
            // set total length to preserved value (already in ip[2:4])
            ip[10] = 0; ip[11] = 0;
            uint16_t csum = ip_checksum(ip);
            store_u16(ip + 10, csum);
        }
    }
}

static inline void send_ack(uint32_t seq){
    if (!last_prefix_valid) return;
    uint8_t tx[RX_PKT_SIZE];
    int len = last_frame_len;
    build_reply_prefix(tx);
    tx[NET_DATA_OFFSET + 0] = NET_MAGIC;
    tx[NET_DATA_OFFSET + 1] = NET_FLAG_ACK;
    tx[NET_DATA_OFFSET + 2] = 0;
    tx[NET_DATA_OFFSET + 3] = 0;
    tx[NET_DATA_OFFSET + 4] = (seq >> 24) & 0xff;
    tx[NET_DATA_OFFSET + 5] = (seq >> 16) & 0xff;
    tx[NET_DATA_OFFSET + 6] = (seq >> 8) & 0xff;
    tx[NET_DATA_OFFSET + 7] = seq & 0xff;
    do_net_send(tx, len);
}

static inline void send_rsd(uint32_t seq){
    if (!last_prefix_valid) return;
    uint8_t tx[RX_PKT_SIZE];
    int len = last_frame_len;
    build_reply_prefix(tx);
    tx[NET_DATA_OFFSET + 0] = NET_MAGIC;
    tx[NET_DATA_OFFSET + 1] = NET_FLAG_RSD;
    tx[NET_DATA_OFFSET + 2] = 0;
    tx[NET_DATA_OFFSET + 3] = 0;
    tx[NET_DATA_OFFSET + 4] = (seq >> 24) & 0xff;
    tx[NET_DATA_OFFSET + 5] = (seq >> 16) & 0xff;
    tx[NET_DATA_OFFSET + 6] = (seq >> 8) & 0xff;
    tx[NET_DATA_OFFSET + 7] = seq & 0xff;
    do_net_send(tx, len);
}

static void net_unblock_send(void) {
    while (!list_is_empty(&send_block_queue))
        do_unblock(send_block_queue.next);
}

static void net_unblock_recv(void) {
    while (!list_is_empty(&recv_block_queue))
        do_unblock(recv_block_queue.next);
}

int do_net_send(void *txpacket, int length)
{
    // TODO: [p5-task1] Transmit one network packet via e1000 device
    int sent;
    while ((sent = e1000_transmit(txpacket, length)) < 0) {
        // TODO: [p5-task3] Call do_block when e1000 transmit queue is full
        do_block(&current_running->list_node, &send_block_queue);
        // TODO: [p5-task4] Enable TXQE interrupt if transmit queue is full
        e1000_write_reg(e1000, E1000_IMS, E1000_IMS_TXQE);
        do_scheduler();
    }

    return sent;  // Bytes it has transmitted
}

int do_net_recv(void *rxbuffer, int pkt_num, int *pkt_lens)
{
    // TODO: [p5-task2] Receive one network packet via e1000 device
    if (pkt_num <= 0) {
        return 0;
    }

    int received = 0;
    for (int i = 0; i < pkt_num; i++) {
        int len;
        while ((len = e1000_poll((uint8_t *)rxbuffer + received)) <= 0) {
            do_block(&current_running->list_node, &recv_block_queue);
            do_scheduler();
        }
        if (pkt_lens) {
            pkt_lens[i] = len;
        }
        received += len;
    }
    // TODO: [p5-task3] Call do_block when there is no packet on the way

    return received;  // Bytes it has received
}

void net_handle_irq(void)
{
    // TODO: [p5-task4] Handle interrupts from network device
    uint32_t icr = e1000_read_reg(e1000, E1000_ICR);
    if (icr & E1000_ICR_TXQE) {
        e1000_write_reg(e1000, E1000_IMC, E1000_IMC_TXQE);
        net_unblock_send();
    }
    if (icr & (E1000_ICR_RXDMT0 | E1000_ICR_RXT0)) {
        net_unblock_recv();
    }
}

void check_recv_block(void) {
    list_node_t *node = recv_block_queue.next;
    while (node != &recv_block_queue) {
        list_node_t *next = node->next; // in case that node is moved into ready_queue
        if (node_to_pcb(node)->wakeup_time && node_to_pcb(node)->wakeup_time <= get_timer()) {
            // printk("[sched] recv_block_queue waking up pid = %d, wakeup_time = %lu. \n", node_to_pcb(node)->pid, node_to_pcb(node)->wakeup_time);
            do_unblock(node);
        }
        node = next;
    }
}

// Simplified reliable stream receive
int do_net_recv_stream(void *buffer, int *nbytes)
{
    if (!buffer || !nbytes) return -1;

    int max_bytes = *nbytes;
    if (max_bytes <= 0 || max_bytes > (int)sizeof(stream_buf)) {
        max_bytes = sizeof(stream_buf);
    }

    // initialize state if new session
    if (!stream_active) {
        memset(stream_meta, 0, sizeof(stream_meta));
        expected_seq = 0;
        total_size = 0;
        stream_active = 1;
        last_prefix_valid = 0;
        max_seen = 0;
        last_acked = 0;
    }

    int advanced = 0;
    while (1) {
        int pkt_len = 0;
        uint8_t rxbuf[RX_PKT_SIZE];
        while ((pkt_len = e1000_poll(rxbuf)) <= 0) {
            // periodic NACK if we are waiting for a missing seq and no traffic arrives
            printl("[net] polling failed.\n");
            if (expected_seq < max_seen || (total_size && expected_seq < total_size)) {
                printl("[net] ... sending rsd for seq = %u\n", expected_seq);
                send_rsd(expected_seq);
            }
            do_block(&current_running->list_node, &recv_block_queue);
            current_running->wakeup_time = get_timer() + 3;
            do_scheduler();
        }

        if (pkt_len < NET_DATA_OFFSET + NET_HDR_SIZE) {
            continue; // ignore malformed
        }
        uint8_t *hdr = rxbuf + NET_DATA_OFFSET;
        if (hdr[0] != NET_MAGIC) continue;
        uint8_t flags = hdr[1];
        uint16_t payload_len = load_u16(hdr + 2);
        uint32_t seq = load_u32(hdr + 4);
        if ((int)(payload_len + NET_DATA_OFFSET + NET_HDR_SIZE) > pkt_len) {
            continue;
        }

        if (flags & NET_FLAG_DAT) {
            printl("[net] received data packet: seq = %u\n", seq);
            // remember full frame for replies
            memcpy(last_prefix, rxbuf, NET_DATA_OFFSET);
            memcpy(last_frame, rxbuf, (size_t)pkt_len);
            last_frame_len = pkt_len;
            last_prefix_valid = 1;

            // drop if beyond buffer window
            if (seq < (uint32_t)max_bytes && payload_len <= RX_PKT_SIZE && seq + payload_len <= (uint32_t)max_bytes) {
                // ignore duplicates
                int dup = 0;
                for (int i = 0; i < NET_MAX_PKTS; ++i) {
                    if (stream_meta[i].valid && stream_meta[i].seq == seq) {
                        dup = 1; break;
                    }
                }
                if (!dup) {
                    // store in first free slot
                    for (int i = 0; i < NET_MAX_PKTS; ++i) {
                        if (!stream_meta[i].valid) {
                            stream_meta[i].seq = seq;
                            stream_meta[i].len = payload_len;
                            stream_meta[i].flags = flags;
                            stream_meta[i].valid = 1;
                            memcpy((uint8_t *)buffer + seq,
                                   rxbuf + NET_DATA_OFFSET + NET_HDR_SIZE,
                                   payload_len);
                            break;
                        }
                    }
                    if (seq == 0 && payload_len >= 4 && total_size == 0) {
                        total_size = *(uint32_t *)buffer;   // local endian
                        printl("[net] total size = %u\n", total_size);
                    }
                    if (seq + payload_len > max_seen) {
                        max_seen = seq + payload_len;
                    }
                }
            }
        }

        // attempt to advance contiguous prefix
        advanced = 0;
        while (1) {
            int found = 0;
            for (int i = 0; i < NET_MAX_PKTS; ++i) {
                if (stream_meta[i].valid && stream_meta[i].seq == expected_seq) {
                    printl("[net] valid packet: seq = %u\n", expected_seq);
                    // for (int j = 0; j < stream_meta[i].len; j++) {
                        // static char chtable[16] = "0123456789ABCDEF";
                        // uint8_t byte = *((uint8_t *)buffer + seq + j);
                        // printl("%c%c ", chtable[byte >> 4], chtable[byte & 0xf]);
                        // printl("%c", byte);
                        // if (j % 32 == 31)
                        //     printl("\n");
                    // }
                    // printl("\n");
                    found = 1;
                    stream_meta[i].valid = 0;
                    expected_seq += stream_meta[i].len;
                    advanced = 1;
                    break;
                }
            }
            if (!found) break;
        }

        // send cumulative ACK only when we have advanced
        if (last_prefix_valid && expected_seq != last_acked) {
            printl("[net] sending ack for seq = %u\n", expected_seq);
            send_ack(expected_seq);
            last_acked = expected_seq;
        }

        // completion check
        if ((total_size && expected_seq >= total_size) || expected_seq >= (uint32_t)max_bytes) {
            printl("[net] Streaming completed.\n");
            *nbytes = total_size ? (int)total_size : (int)expected_seq;
            stream_active = 0;
            return *nbytes;
        }

        // if hole remains within seen window, ask for retransmission of first missing
        if (!advanced && last_prefix_valid && (expected_seq < max_seen || (total_size && expected_seq < total_size))) {
            printl("[net] sending rsd for seq = %u\n", expected_seq);
            send_rsd(expected_seq);
        }
    }
}