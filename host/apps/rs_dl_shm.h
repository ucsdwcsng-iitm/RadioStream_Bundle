/*
 * Shared memory for DL slots: producer -> bridge (dpdk_slot_transmission).
 * Applications do not use this file directly; they use apps/rs_client.h.
 *
 * Every buffer belongs to one fixed slot on the air. Slots are counted without wrapping: n = 20 * frame + slot + k * 20480, so
 * slot = n % 20 and frame = (n / 20) % 1024. Slot n is always in buffer n % RS_DL_RING.
 *   tick     last slot tick the bridge has seen. At tick n the bridge sends DL for slot n + 2. Changed only by the bridge.
 *   closed   DL is decided up to this slot: sent or left out. Changed only by the bridge.
 *   ready[i] slot whose samples are complete in buffer i. Changed only by the producer.
 * The producer may write slots tick + 3 to tick + 2 + RS_DL_LEAD, so a buffer is never written while the bridge reads it.
 * The bridge never waits: if slot n + 2 is not ready DL_WAIT_PERCENT of a slot after tick n, it is left out. It can not be played later,
 * because the buffer then holds the wrong slot number.
 *
 * Either side may start first, stop, crash or restart at any time. Each side holds a file lock while it runs (the system drops it even
 * after a crash), so a second producer, or one with another slot size, is refused.
 */
#ifndef RS_DL_SHM_H
#define RS_DL_SHM_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>

#ifndef RS_DL_SHM_NAME
#define RS_DL_SHM_NAME "/rs_dl_shm"
#endif
#define RS_DL_RING      8               /* buffers */
#define RS_DL_LEAD      4               /* slots the producer may be ahead; at most RS_DL_RING - 3 */
#define RS_DL_MAGIC     0x32445352u     /* "RSD2": change it when the layout changes */
#define RS_DL_DATAOFF   4096u
#define RS_SLOTS_PER_FRAME 20u
#define RS_SLOT_WRAP    (1024u * RS_SLOTS_PER_FRAME)

enum { RS_DL_PRODUCER = 0, RS_DL_BRIDGE = 1 };

typedef struct {
    uint32_t magic;             /* written last, when everything else is valid */
    uint32_t bytes_per_slot;
    uint32_t pad0[14];
    /* written by the bridge */
    uint64_t tick;
    uint64_t closed;
    uint64_t sent;              /* DL slots sent since the bridge started */
    uint64_t left_out;          /* DL slots left out because they were not ready in time */
    uint32_t dl_slots;          /* bit s: slot s of a frame is a DL slot */
    uint32_t pad1[7];
    /* written by the producer */
    uint64_t ready[RS_DL_RING];
    uint64_t late;              /* slots handed over after the bridge had given them up, since the producer started */
    uint64_t pad2[7];
} rs_dl_shm_t;

/* Lock byte <who> of the object. set = 0: only look whether another program holds it. Returns 1 if it is free (or now ours). */
static inline int rs_dl_lock(int fd, int who, int set)
{
    struct flock l;
    memset(&l, 0, sizeof(l));
    l.l_type = F_WRLCK;
    l.l_whence = SEEK_SET;
    l.l_start = who;
    l.l_len = 1;
    if (set) return fcntl(fd, F_OFD_SETLK, &l) == 0;
    return fcntl(fd, F_OFD_GETLK, &l) == 0 && l.l_type == F_UNLCK;
}

/* Create or attach. Returns the mapped object, or NULL after printing the reason. *lock_fd holds the lock: close it to give it back. */
static inline rs_dl_shm_t *rs_dl_attach(int who, uint32_t bytes_per_slot, int *lock_fd)
{
    const char *me = who == RS_DL_PRODUCER ? "producer" : "bridge", *other = who == RS_DL_PRODUCER ? "bridge" : "producer";
    const size_t size = RS_DL_DATAOFF + (size_t)RS_DL_RING * bytes_per_slot;

    for (int attempt = 0; attempt < 20; attempt++) {
        struct stat st;
        int fd = shm_open(RS_DL_SHM_NAME, O_RDWR, 0);       /* no O_CREAT here: root may not "create" a file of another user in /dev/shm */
        if (fd < 0 && errno != ENOENT) { perror("DL shm: open"); return NULL; }

        if (fd < 0) {                                       /* first one: create it */
            fd = shm_open(RS_DL_SHM_NAME, O_RDWR | O_CREAT | O_EXCL, 0666);
            if (fd < 0) { if (errno == EEXIST) continue; perror("DL shm: create"); return NULL; }
            if (!rs_dl_lock(fd, who, 1) || fchmod(fd, 0666) < 0 || ftruncate(fd, (off_t)size) < 0) { perror("DL shm: set up"); close(fd); shm_unlink(RS_DL_SHM_NAME); return NULL; }
            rs_dl_shm_t *s = (rs_dl_shm_t *)mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_POPULATE, fd, 0);
            if (s == MAP_FAILED) { perror("DL shm: mmap"); close(fd); shm_unlink(RS_DL_SHM_NAME); return NULL; }
            s->bytes_per_slot = bytes_per_slot;
            __atomic_store_n(&s->magic, RS_DL_MAGIC, __ATOMIC_RELEASE);
            printf("DL shm: created %s, %d slots x %u B\n", RS_DL_SHM_NAME, RS_DL_RING, bytes_per_slot);
            *lock_fd = fd;
            return s;
        }

        if (!rs_dl_lock(fd, who, 1)) { fprintf(stderr, "DL shm: another %s is already running\n", me); close(fd); return NULL; }
        int other_runs = !rs_dl_lock(fd, 1 - who, 0);
        int complete = 0;
        if (fstat(fd, &st) == 0 && st.st_size >= (off_t)RS_DL_DATAOFF) {
            rs_dl_shm_t *s = (rs_dl_shm_t *)mmap(NULL, (size_t)st.st_size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_POPULATE, fd, 0);
            if (s == MAP_FAILED) { perror("DL shm: mmap"); close(fd); return NULL; }
            uint32_t magic = __atomic_load_n(&s->magic, __ATOMIC_ACQUIRE), bytes = s->bytes_per_slot;
            complete = magic != 0;
            if (magic == RS_DL_MAGIC && bytes == bytes_per_slot && st.st_size == (off_t)size) {
                printf("DL shm: attached to %s, %d slots x %u B\n", RS_DL_SHM_NAME, RS_DL_RING, bytes);
                *lock_fd = fd;
                return s;
            }
            munmap(s, (size_t)st.st_size);
            if (complete && other_runs) {
                if (magic != RS_DL_MAGIC) fprintf(stderr, "DL shm: the running %s was built from another version of rs_dl_shm.h\n", other);
                else fprintf(stderr, "DL shm: the running %s uses %u B per slot, this %s needs %u B (other number of channels or bandwidth?)\n", other, bytes, me, bytes_per_slot);
                close(fd);
                return NULL;
            }
        }
        if (other_runs || (!complete && attempt < 10)) { close(fd); usleep(50000); continue; }     /* the other side may just be creating it */
        shm_unlink(RS_DL_SHM_NAME);                                 /* left over from programs that no longer run */
        close(fd);
    }
    fprintf(stderr, "DL shm: could not attach to %s\n", RS_DL_SHM_NAME);
    return NULL;
}

/* Buffer of slot n. */
static inline uint8_t *rs_dl_slot(rs_dl_shm_t *s, uint64_t n)
{
    return (uint8_t *)s + RS_DL_DATAOFF + (size_t)(n % RS_DL_RING) * s->bytes_per_slot;
}

#endif
