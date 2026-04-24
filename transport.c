#include "consts.h"
#include <arpa/inet.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/fcntl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

void to_network(packet* p) {
    p->seq    = htons(p->seq);
    p->ack    = htons(p->ack);
    p->length = htons(p->length);
    p->win    = htons(p->win);
}

void to_host(packet* p) {
    p->seq    = ntohs(p->seq);
    p->ack    = ntohs(p->ack);
    p->length = ntohs(p->length);
    p->win    = ntohs(p->win);
}

/*
 * the following variables are only informational,
 * not necessarily required for a valid implementation.
 * feel free to edit/remove.
 */
int state = 0;           // Current state for handshake
int our_send_window = 0; // Total number of bytes in our send buf
int their_receiving_window = MIN_WINDOW;   // Receiver window size
int our_max_receiving_window = MIN_WINDOW; // Our max receiving window
int our_recv_window = 0;                   // Bytes in our recv buf
int dup_acks = 0;        // Duplicate acknowledgements received
uint32_t ack = 0;        // Acknowledgement number
uint32_t seq = 0;        // Sequence number
uint32_t curr_ack = 0;    // Current ACK number
uint32_t last_ack = 0;   // Last ACK number to keep track of duplicate ACKs
uint32_t len = 0;        // Length of the current packet
bool pure_ack = false;  // Require ACK to be sent out
packet* base_pkt = NULL; // Lowest outstanding packet to be sent out
bool syn_flag = false;      // SYN flag
bool ack_flag = false;  // ACK flag

buffer_node* recv_buf =
    NULL; // Linked list storing out of order received packets
buffer_node* send_buf =
    NULL; // Linked list storing packets that were sent but not acknowledged

ssize_t (*input)(uint8_t*, size_t); // Get data from layer
void (*output)(uint8_t*, size_t);   // Output data from layer

struct timeval start; // Last packet sent at this time
struct timeval now;   // Temp for current time

// Get data from standard input / make handshake packets
packet* get_data() {
    packet *p = NULL;
    if(base_pkt != NULL && base_pkt->seq == seq){
        return base_pkt;
    }
    if(base_pkt != NULL && seq > base_pkt->seq){
        free(base_pkt);
        base_pkt = NULL;
    }
    switch (state) {
    case CLIENT_START: { 
        p = malloc(sizeof(packet));
        memset(p, 0, sizeof(packet));
        p->seq   = seq;
        p->flags = SYN | ACK;
        len = 0;
        if(base_pkt != NULL){
            free(base_pkt);
        }
        base_pkt = p;
        gettimeofday(&start, NULL);
        pure_ack = false;
        state = CLIENT_AWAIT;
        syn_flag = 0;
        return p;
    }

    case SERVER_START: {
        if (!syn_flag) return NULL;
        p = malloc(sizeof(packet));
        memset(p, 0, sizeof(packet));
        p->seq   = seq;
        p->flags = SYN | ACK;
        len = 0;
        if(base_pkt != NULL){
            free(base_pkt);
        }
        base_pkt = p;
        gettimeofday(&start, NULL);
        pure_ack = false;
        state = SERVER_AWAIT;
        syn_flag = 0;
        return p;
    }

    case CLIENT_AWAIT:
    case SERVER_AWAIT: {
        uint8_t payload[MAX_PAYLOAD];
        ssize_t n = input(payload, sizeof(payload));
        if (n <= 0) 
            return NULL;

        p = malloc(sizeof(packet) + n);
        memset(p, 0, sizeof(packet));
        p->seq    = seq;
        p->win    = our_max_receiving_window;
        p->flags  = ACK;
        p->length = n;
        memcpy(p + 1, payload, n);
        len = n;
        if(base_pkt != NULL){
            free(base_pkt);
        }
        base_pkt = p;
        gettimeofday(&start, NULL);
        pure_ack = false;
        return p;
    }

    default:
        break;
    }
    return NULL;
}

// Process data received from socket
void recv_data(packet* pkt) {
    pure_ack = false;
    uint32_t rcv_seq = pkt->seq;
    uint32_t rcv_ack = pkt->ack;
    uint16_t rcv_len = pkt->length;
    uint16_t rcv_win = pkt->win;
    uint16_t rflags  = pkt->flags;

    syn_flag = rflags & SYN;
    ack_flag = rflags & ACK;
    their_receiving_window = rcv_win;

    last_ack = curr_ack;
    curr_ack = rcv_ack;

    if (curr_ack == last_ack) {
        dup_acks++;
    } else {
        dup_acks = 0;
    }

    switch (state) {
    case CLIENT_START:
        if (syn_flag) {
            ack = rcv_seq + 1;
            
            if(rcv_ack == seq + 1){
                seq++;
                base_pkt = NULL;
            }
            pure_ack = true;
        }
        break;

    case SERVER_START:
        if (syn_flag) {
            ack = rcv_seq + 1;
            pure_ack = true;
            // SYN+ACK will be sent by get_data()
        }
        break;

    case CLIENT_AWAIT:
    case SERVER_AWAIT: {
        if (syn_flag && ack == 0) {
            ack = rcv_seq + 1;
            pure_ack = true;
        }

        if(seq != 0 && rcv_len == 0 && !syn_flag){
            break;
        }
        
        if(rcv_ack == seq + 1){
            seq++;
            base_pkt = NULL;          // clear base_pkt on successful ACK
        }

        fprintf(stderr, "!!ack %hu rcv_seq %hu len %hu!!\n", ack, rcv_seq, rcv_len);
        if (rcv_seq == ack){
            ack++;
            if(rcv_len > 0){
                fprintf(stderr, "SHOULD BE PRINTING DATA\n");
                output((uint8_t*)(pkt + 1), rcv_len);
                pure_ack = true;
            }
        }
        fprintf(stderr, "!!ack %hu rcv_seq %hu len %hu!!\n", ack, rcv_seq, rcv_len);
        // (out-of-order or duplicate → silently drop)
        break;
    }

    default:
        break;
    }
}

// Main function of transport layer; never quits
void listen_loop(int sockfd, struct sockaddr_in* addr, int initial_state,
                 ssize_t (*input_p)(uint8_t*, size_t),
                 void (*output_p)(uint8_t*, size_t)) {
    state   = initial_state;
    input   = input_p;
    output  = output_p;

    int flags = fcntl(sockfd, F_GETFL);
    flags |= O_NONBLOCK;
    fcntl(sockfd, F_SETFL, flags);
    int one = 1;
    setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    setsockopt(sockfd, SOL_SOCKET, SO_REUSEPORT, &one, sizeof(one));

    uint32_t r;
    int rfd = open("/dev/urandom", O_RDONLY);
    read(rfd, &r, sizeof(r));
    close(rfd);
    srand(r);
    seq = (uint16_t)((rand() % 800) + 5);

    gettimeofday(&now, NULL);
    start = now;

    char buffer[sizeof(packet) + MAX_PAYLOAD];
    packet *pkt = (packet *)buffer;
    socklen_t addr_size = sizeof(*addr);

    while (true) {
        memset(buffer, 0, sizeof(buffer));

        int bytes_recvd = recvfrom(sockfd, buffer, sizeof(buffer), 0,
                                   (struct sockaddr*)addr, &addr_size);
        
        if (bytes_recvd > 0) {
            print_diag(pkt, RECV);
            to_host(pkt);
            recv_data(pkt);
            //printf("recv: %u %u %u\n", pkt->seq, pkt->ack, pkt->flags);
        }

        packet *tosend = get_data();
        if (tosend) {
            if(ack_flag) {
                tosend->ack = ack;
            }
            //printf("send: %u %u %u\n", tosend->seq, tosend->ack, tosend->flags);
            to_network(tosend);
            print_diag(tosend, SEND);
            sendto(sockfd, tosend, sizeof(packet) + len, 0,
                   (struct sockaddr*)addr, addr_size);
            to_host(tosend);
        }
        else if (pure_ack) {
            packet ackpkt;
            memset(&ackpkt, 0, sizeof(ackpkt));
            ackpkt.seq   = seq;
            ackpkt.ack   = ack;
            ackpkt.flags = 0;
            //printf("send: %u %u %u\n", ackpkt.seq, ackpkt.ack, ackpkt.flags);
            to_network(&ackpkt);
            print_diag(&ackpkt, SEND);
            sendto(sockfd, &ackpkt, sizeof(packet), 0,
                   (struct sockaddr*)addr, addr_size);
        }

        gettimeofday(&now, NULL);
        if (dup_acks >= DUP_ACKS) {
            dup_acks = 0;
            packet ackpkt;
            memset(&ackpkt, 0, sizeof(ackpkt));
            ackpkt.ack = ack;
            ackpkt.flags = ACK;
            //printf("timeout: %u %u %u\n", ackpkt.seq, ackpkt.ack, ackpkt.flags);
            to_network(&ackpkt);
            print_diag(&ackpkt, DUPS);
            sendto(sockfd, &ackpkt, sizeof(packet) + len, 0,
                   (struct sockaddr*)addr, addr_size);
            gettimeofday(&start, NULL);
        }
        //sleep(1);
    }
}