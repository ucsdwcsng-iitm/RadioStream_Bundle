/* See rs_client.h. The shared memories are described in rs_dl_shm.h and rs_ul_shm.h; the bridge uses the same layouts. */
#define _GNU_SOURCE
#include <stdlib.h>
#include <time.h>
#include "rs_client.h"
#include "rs_dl_shm.h"
#include "rs_ul_shm.h"

#define SAMPLES_PER_CHANNEL 61440u      /* per slot at bw_factor 1 */

/* Monotonic time in ms. */
static int64_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000ll + t.tv_nsec / 1000000; }

/* Bytes of one slot for all channels; 0 (with a message) if the numbers are not possible. */
static uint32_t slot_bytes(int channels, int bw_factor)
{
    if (channels < 1 || channels > 8 || bw_factor < 1 || bw_factor > 8) { fprintf(stderr, "rs_client: %d channels, bandwidth factor %d: not possible\n", channels, bw_factor); return 0; }
    return (uint32_t)channels * (uint32_t)bw_factor * SAMPLES_PER_CHANNEL * 4u;
}

/* ------------------------------------------------ DL ------------------------------------------------ */
struct rs_dl { rs_dl_shm_t *shm; int lock_fd, channels; uint32_t bytes; uint64_t slot, last, count, tick; int64_t tick_ms; };

/* Attaches to the DL shared memory as the producer. */
rs_dl *rs_dl_open(int channels, int bw_factor)
{
    uint32_t bytes = slot_bytes(channels, bw_factor);
    rs_dl *d = bytes ? calloc(1, sizeof(*d)) : NULL;
    if (!d) return NULL;
    d->shm = rs_dl_attach(RS_DL_PRODUCER, bytes, &d->lock_fd);
    if (!d->shm) { free(d); return NULL; }
    d->bytes = bytes;
    d->channels = channels;
    d->shm->late = 0;
    d->tick = d->shm->tick;             /* left over from an earlier run, until it changes */
    return d;
}

/* Samples per slot (all channels), and slots handed over too late. */
size_t rs_dl_samples(const rs_dl *d) { return d->bytes / 4; }
uint64_t rs_dl_late(const rs_dl *d) { return d->shm->late; }

/* 1 if slot n is a DL slot of the schedule. */
static int is_dl(uint32_t dl_slots, uint64_t n) { return dl_slots >> (n % RS_SLOTS_PER_FRAME) & 1; }

/* Waits for the next DL slot that can still be reached and returns its buffer (see rs_client.h). */
int16_t *rs_dl_get(rs_dl *d, rs_slot_info *info, int timeout_ms)
{
    const int64_t end = now_ms() + timeout_ms;
    for (;;) {
        uint64_t tick = __atomic_load_n(&d->shm->tick, __ATOMIC_ACQUIRE);
        uint32_t dl_slots = __atomic_load_n(&d->shm->dl_slots, __ATOMIC_ACQUIRE);
        if (tick != d->tick) { d->tick = tick; d->tick_ms = now_ms(); }
        if (d->tick_ms && now_ms() - d->tick_ms < 50 && dl_slots) {     /* the bridge is running */
            uint64_t n = d->last + 1;
            uint32_t skipped = 0;
            if (n < tick + 3) {
                if (d->last && tick + 3 - n < 1000) for (uint64_t k = n; k < tick + 3; k++) skipped += is_dl(dl_slots, k);
                n = tick + 3;
            }
            while (!is_dl(dl_slots, n)) n++;
            if (n <= tick + 2 + RS_DL_LEAD) {
                __atomic_store_n(&d->shm->ready[n % RS_DL_RING], 0, __ATOMIC_RELEASE);
                d->slot = d->last = n;
                if (info) *info = (rs_slot_info){ .frame = (uint32_t)(n / RS_SLOTS_PER_FRAME % 1024), .slot = (uint32_t)(n % RS_SLOTS_PER_FRAME), .count = d->count, .channels = (uint32_t)d->channels, .skipped = skipped };
                d->count++;
                return (int16_t *)rs_dl_slot(d->shm, n);
            }
        }
        if (now_ms() >= end) return NULL;
        usleep(20);
    }
}

/* Marks the slot from rs_dl_get() as ready. 1: in time, 0: the bridge had already given it up. */
int rs_dl_submit(rs_dl *d)
{
    if (!d->slot) return 0;
    uint64_t n = d->slot;
    d->slot = 0;
    /* First "ready", then look at "closed"; the bridge does it the other way round. So a slot can not fall between the two. */
    if (__atomic_load_n(&d->shm->closed, __ATOMIC_SEQ_CST) < n) {
        __atomic_store_n(&d->shm->ready[n % RS_DL_RING], n, __ATOMIC_SEQ_CST);
        if (__atomic_load_n(&d->shm->closed, __ATOMIC_SEQ_CST) < n) return 1;
    }
    d->shm->late++;
    return 0;
}

/* Detaches; the shared memory stays for the bridge. */
void rs_dl_close(rs_dl *d)
{
    if (!d) return;
    munmap(d->shm, RS_DL_DATAOFF + (size_t)RS_DL_RING * d->bytes);
    close(d->lock_fd);
    free(d);
}

/* ------------------------------------------------ UL ------------------------------------------------ */
struct rs_ul { rs_ul_shm_t *shm; int lock_fd, channels, held, any; uint32_t bytes, dropped; uint64_t count; };

/* Takes the lock that marks the running consumer; the system drops it even after a crash. 1: ours. */
static int ul_lock(int fd)
{
    struct flock l;
    memset(&l, 0, sizeof(l));
    l.l_type = F_WRLCK;
    l.l_whence = SEEK_SET;
    l.l_len = 1;
    return fcntl(fd, F_OFD_SETLK, &l) == 0;
}

/* Creates the UL shared memory, or takes over the one that is there, so that a running bridge need not be restarted. */
rs_ul *rs_ul_open(int channels, int bw_factor)
{
    uint32_t bytes = slot_bytes(channels, bw_factor);
    if (!bytes) return NULL;
    const size_t size = RS_UL_SHM_DATAOFF + (size_t)UL_SLOTS * bytes;
    struct stat st;
    rs_ul_shm_t *s = NULL;
    int fd = shm_open(RS_UL_SHM_NAME, O_RDWR, 0);
    if (fd < 0 && errno != ENOENT) { perror("UL shm: open"); return NULL; }
    if (fd >= 0) {
        if (!ul_lock(fd)) { fprintf(stderr, "UL shm: another consumer is already running\n"); close(fd); return NULL; }
        if (fstat(fd, &st) == 0 && st.st_size == (off_t)size) {
            s = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_POPULATE, fd, 0);
            if (s == MAP_FAILED) { perror("UL shm: mmap"); close(fd); return NULL; }
            if (!__atomic_load_n(&s->initialized, __ATOMIC_ACQUIRE) || s->ring_size != UL_SLOTS || s->bytes_per_slot != bytes || s->data_off != RS_UL_SHM_DATAOFF) { munmap(s, size); s = NULL; }
            else printf("UL shm: attached to %s, %d slots x %u B\n", RS_UL_SHM_NAME, UL_SLOTS, bytes);
        }
        if (!s) { close(fd); shm_unlink(RS_UL_SHM_NAME); }      /* made for another number of channels */
    }
    if (!s) {
        fd = shm_open(RS_UL_SHM_NAME, O_RDWR | O_CREAT | O_EXCL, 0666);
        if (fd < 0 || !ul_lock(fd) || fchmod(fd, 0666) < 0 || ftruncate(fd, (off_t)size) < 0) { perror("UL shm: create"); if (fd >= 0) close(fd); return NULL; }
        s = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_POPULATE, fd, 0);
        if (s == MAP_FAILED) { perror("UL shm: mmap"); close(fd); return NULL; }
        s->ring_size = UL_SLOTS;
        s->bytes_per_slot = bytes;
        s->data_off = RS_UL_SHM_DATAOFF;
        __atomic_store_n(&s->initialized, 1u, __ATOMIC_RELEASE);
        printf("UL shm: created %s, %d slots x %u B\n", RS_UL_SHM_NAME, UL_SLOTS, bytes);
    }
    rs_ul *u = calloc(1, sizeof(*u));
    if (!u) { munmap(s, size); close(fd); return NULL; }
    u->shm = s;
    u->lock_fd = fd;                    /* stays open: it holds the lock */
    u->channels = channels;
    u->bytes = bytes;
    /* Slots that are still there were received before this program started, perhaps in an earlier run: give them back unread */
    for (int i = 0; i < UL_SLOTS; i++) {
        rs_ul_slot_t *e = &s->slot[s->consume_seq % UL_SLOTS];
        if (!__atomic_load_n(&e->ready, __ATOMIC_ACQUIRE)) break;
        u->dropped = e->dropped;
        u->held = 1;
        rs_ul_release(u);
    }
    return u;
}

/* Samples per slot (all channels). */
size_t rs_ul_samples(const rs_ul *u) { return u->bytes / 4; }

/* Waits for the next UL slot, in order, and returns its samples (see rs_client.h). */
const int16_t *rs_ul_get(rs_ul *u, rs_slot_info *info, int timeout_ms)
{
    const int64_t end = now_ms() + timeout_ms;
    if (u->held) rs_ul_release(u);
    for (;;) {
        if (__atomic_load_n(&u->shm->initialized, __ATOMIC_ACQUIRE) == 2u)      /* a bridge has started and asks whether we are there */
            __atomic_store_n(&u->shm->initialized, 3u, __ATOMIC_RELEASE);
        uint64_t seq = __atomic_load_n(&u->shm->consume_seq, __ATOMIC_ACQUIRE);
        rs_ul_slot_t *e = &u->shm->slot[seq % UL_SLOTS];
        if (__atomic_load_n(&e->ready, __ATOMIC_ACQUIRE)) {
            if (info) *info = (rs_slot_info){ .frame = e->sfn_slot >> 16, .slot = e->sfn_slot & 0xffff, .count = u->count, .channels = (uint32_t)u->channels,
                                              .skipped = u->any && e->dropped >= u->dropped ? e->dropped - u->dropped : 0, .lost_packets = e->lost };
            u->dropped = e->dropped;
            u->any = u->held = 1;
            u->count++;
            return (const int16_t *)((uint8_t *)u->shm + RS_UL_SHM_DATAOFF + (size_t)(seq % UL_SLOTS) * u->bytes);
        }
        if (now_ms() >= end) return NULL;
        usleep(20);
    }
}

/* Gives the slot from rs_ul_get() back to the bridge. */
void rs_ul_release(rs_ul *u)
{
    if (!u->held) return;
    uint64_t seq = u->shm->consume_seq;
    rs_ul_slot_t *e = &u->shm->slot[seq % UL_SLOTS];
    u->held = 0;
    __atomic_store_n(&e->commit, 0ull, __ATOMIC_RELAXED);
    __atomic_store_n(&e->ready, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&u->shm->consume_seq, seq + 1, __ATOMIC_RELEASE);
}

/* Detaches; the shared memory stays, so that this program can be restarted while the bridge runs. */
void rs_ul_close(rs_ul *u)
{
    if (!u) return;
    rs_ul_release(u);
    munmap(u->shm, RS_UL_SHM_DATAOFF + (size_t)UL_SLOTS * u->bytes);
    close(u->lock_fd);
    free(u);
}
