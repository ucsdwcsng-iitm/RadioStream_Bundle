/* UL program: calls on_slot() for every UL slot from the bridge. The sink (file, count, UDP, your own) is linked in, see Makefile. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "rs_client.h"
#include "stream_cfg.h"
#ifndef LAYER_NUM
#define LAYER_NUM 1
#endif
#ifndef BW_FACTOR
#define BW_FACTOR 1
#endif
static volatile sig_atomic_t running = 1;
/* Ctrl+C or kill: end the loop. */
static void stop(int sig) { (void)sig; running = 0; }

/* Opens the UL shared memory and the sink, then serves slots until Ctrl+C or until the sink asks to stop. */
int main(int argc, char **argv)
{
    struct sigaction sa = { .sa_handler = stop };
    sigaction(SIGINT, &sa, NULL); sigaction(SIGTERM, &sa, NULL);
    setvbuf(stdout, NULL, _IOLBF, 0);
    int channels = LAYER_NUM;
#ifdef RUNTIME_CONFIG                  /* number of channels from stream.cfg, or from the file named in the environment variable STREAM_CFG */
    stream_cfg cfg;
    if (stream_cfg_load(stream_cfg_file(), &cfg) != 0) return 1;
    channels = cfg.layers_ul;
#endif
    rs_ul *u = rs_ul_open(channels, BW_FACTOR);
    if (!u) return 1;
    if (sink_init(argc, argv, channels, rs_ul_samples(u)) != 0) { rs_ul_close(u); return 1; }
    uint64_t slots = 0, skipped = 0, lost = 0, damaged = 0; time_t report = time(NULL) + 10;
    printf("consumer: %d channels, %zu samples per slot\n", channels, rs_ul_samples(u));
    while (running) {
        rs_slot_info info;
        const int16_t *iq = rs_ul_get(u, &info, 200);
        if (iq) {
            slots++; skipped += info.skipped; lost += info.lost_packets; damaged += info.lost_packets != 0;
            int ret = on_slot(iq, rs_ul_samples(u), &info);
            rs_ul_release(u);
            if (ret < 0) break;
        }
        if (time(NULL) >= report) { report = time(NULL) + 10; printf("consumer: %lu slots, %lu missing, %lu with lost packets\n", slots, skipped, damaged); }
    }
    printf("consumer: finished. %lu slots, %lu missing, %lu with lost packets (%lu packets)\n", slots, skipped, damaged, lost);
    sink_exit();
    rs_ul_close(u);
    return 0;
}
