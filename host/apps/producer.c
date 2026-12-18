/* DL program: calls fill_slot() for every DL slot and gives the slot to the bridge. The source (file, tone, your own) is linked in, see Makefile. */
#include <errno.h>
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

/* Opens the DL shared memory and the source, then serves slots until Ctrl+C or until the source asks to stop. */
int main(int argc, char **argv)
{
    struct sigaction sa = { .sa_handler = stop };       /* no SA_RESTART: a source that waits for data wakes up on Ctrl+C */
    sigaction(SIGINT, &sa, NULL); sigaction(SIGTERM, &sa, NULL);
    setvbuf(stdout, NULL, _IOLBF, 0);
    int channels = LAYER_NUM;
#ifdef RUNTIME_CONFIG                  /* number of channels from stream.cfg, or from the file named in the environment variable STREAM_CFG */
    stream_cfg cfg;
    if (stream_cfg_load(stream_cfg_file(), &cfg) != 0) return 1;
    channels = cfg.layers_dl;
#endif
    rs_dl *d = rs_dl_open(channels, BW_FACTOR);
    if (!d) return 1;
    if (source_init(argc, argv, channels, rs_dl_samples(d)) != 0) { rs_dl_close(d); return 1; }
    uint64_t sent = 0, empty = 0, skipped = 0; int told = 0, ret = 0; time_t report = time(NULL) + 10;
    printf("producer: %d channels, %zu samples per slot\n", channels, rs_dl_samples(d));
    while (running) {
        rs_slot_info info;
        int16_t *iq = rs_dl_get(d, &info, 200);
        if (!iq) { if (!told) printf("producer: waiting for the bridge\n"); told = 1; continue; }
        if (told) { printf("producer: bridge is running\n"); told = 0; }
        skipped += info.skipped;
        ret = fill_slot(iq, rs_dl_samples(d), &info);
        if (ret < 0) break;
        if (ret > 0) empty++; else sent += (uint64_t)rs_dl_submit(d);
        if (time(NULL) >= report) { report = time(NULL) + 10; printf("producer: %lu slots in time, %lu too late, %lu skipped, %lu left empty by the source\n", sent, rs_dl_late(d), skipped, empty); }
    }
    printf("producer: finished. %lu slots in time, %lu too late, %lu skipped, %lu left empty by the source\n", sent, rs_dl_late(d), skipped, empty);
    source_exit();
    rs_dl_close(d);
    return 0;
}
