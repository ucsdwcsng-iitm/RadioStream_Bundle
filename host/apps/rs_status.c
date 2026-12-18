/* Show once a second what passes through the shared memories. Only reads; can be started and stopped at any time.
   rs_status --config FILE: only check a settings file, exit code 1 if something in it is wrong. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include "stream_cfg.h"
#include "rs_dl_shm.h"
#include "rs_ul_shm.h"

/* Maps a shared memory read-only; NULL if it is not there or too small. */
static const void *map(const char *name, size_t size)
{
    struct stat st;
    int fd = shm_open(name, O_RDONLY, 0);
    if (fd < 0) return NULL;
    void *p = fstat(fd, &st) == 0 && st.st_size >= (off_t)size ? mmap(NULL, size, PROT_READ, MAP_SHARED, fd, 0) : MAP_FAILED;
    close(fd);
    return p == MAP_FAILED ? NULL : p;
}

/* --carrier FILE and --config FILE are for run_stream.sh; without arguments it prints the live numbers. */
int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "--carrier")) {         /* for run_stream.sh: carriers for the choice of the Nyquist zones, and whether both zones are needed */
        stream_cfg c; int a, b;
        if (stream_cfg_load(argv[2], &c)) return 1;
        double u = stream_cfg_zone_carrier(c.nco_ul, &a), d = stream_cfg_zone_carrier(c.nco_dl, &b);
        printf("%.6f %.6f %d\n", u, d, a || b);
        return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "--config")) { stream_cfg c; return stream_cfg_load(argv[2], &c) ? 1 : 0; }      /* only check a settings file */
    uint64_t tick0 = 0, sent0 = 0, left0 = 0, late0 = 0, ul0 = 0;
    for (int i = 0; ; i++) {            /* map again every time: the programs may have made a new one */
        const rs_dl_shm_t *d = map(RS_DL_SHM_NAME, sizeof(*d));
        const uint64_t *u = map(RS_UL_SHM_NAME, 4096);
        uint64_t tick = d ? d->tick : 0, sent = d ? d->sent : 0, left = d ? d->left_out : 0, late = d ? d->late : 0, ul = u ? u[8] : 0;      /* u[8]: consume_seq */
        if (i) {
            if (d && tick != tick0) printf("frame %4lu slot %2lu | DL: %5ld sent/s, %ld left out, %ld too late", tick / 20 % 1024, tick % 20, (long)(sent - sent0), (long)(left - left0), (long)(late - late0));
            else printf("DL: no bridge running, or no DL slot in the schedule");
            if (u) printf(" | UL: %5ld read/s\n", (long)(ul - ul0)); else printf(" | UL: no consumer\n");
            fflush(stdout);
        }
        tick0 = tick; sent0 = sent; left0 = left; late0 = late; ul0 = ul;
        if (d) munmap((void *)d, sizeof(*d));
        if (u) munmap((void *)u, 4096);
        sleep(1);
    }
}
