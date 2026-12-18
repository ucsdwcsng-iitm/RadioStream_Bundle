/* UL to another program over UDP. Arguments: [address, default 127.0.0.1] [port, default 5005] [every n-th slot, default 1]
   Each datagram: 16 bytes header (uint32 frame, slot, part, parts; little endian), then up to 8192 bytes of samples. UDP may lose datagrams;
   the receiver sees it from "part". At the full rate, send over the local machine or a fast link, or use every n-th slot. */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <unistd.h>
#include "rs_client.h"
#define PART 8192u
static int fd = -1; static unsigned every; static uint64_t failed;

/* Opens the UDP socket to the address and port given. */
int sink_init(int argc, char **argv, int channels, size_t samples)
{
    (void)channels; (void)samples;
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)(argc > 2 ? atoi(argv[2]) : 5005)) };
    every = argc > 3 ? (unsigned)atoi(argv[3]) : 1;
    if (every < 1 || inet_pton(AF_INET, argc > 1 ? argv[1] : "127.0.0.1", &a.sin_addr) != 1) { fprintf(stderr, "sink_udp: [address] [port] [every n-th slot]\n"); return -1; }
    int size = 8 << 20;
    fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0 || connect(fd, (struct sockaddr *)&a, sizeof(a)) < 0) { perror("sink_udp"); return -1; }
    setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &size, sizeof(size));
    return 0;
}
/* Sends every n-th slot as datagrams of at most 8 KB; never blocks. */
int on_slot(const int16_t *iq, size_t samples, const rs_slot_info *info)
{
    if (info->count % every) return 0;
    const uint32_t bytes = (uint32_t)samples * 4, parts = (bytes + PART - 1) / PART;
    uint32_t head[64][4]; struct iovec iov[64][2]; struct mmsghdr msg[64] = { 0 };
    for (uint32_t p = 0; p < parts; ) {
        unsigned n = 0;
        for (; n < 64 && p < parts; n++, p++) {
            head[n][0] = info->frame; head[n][1] = info->slot; head[n][2] = p; head[n][3] = parts;
            iov[n][0] = (struct iovec){ head[n], 16 };
            iov[n][1] = (struct iovec){ (char *)iq + (size_t)p * PART, bytes - p * PART < PART ? bytes - p * PART : PART };
            msg[n].msg_hdr = (struct msghdr){ .msg_iov = iov[n], .msg_iovlen = 2 };
        }
        int s = sendmmsg(fd, msg, n, 0);
        if (s < (int)n) failed += n - (unsigned)(s < 0 ? 0 : s);        /* nobody listens, or the network is full: go on, never block the radio */
    }
    return 0;
}
/* Closes the socket. */
void sink_exit(void) { if (failed) printf("sink_udp: %lu datagrams not sent\n", failed); if (fd >= 0) close(fd); }
