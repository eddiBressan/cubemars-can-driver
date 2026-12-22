#define _GNU_SOURCE
#include <errno.h>
#include <math.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "can_socket.h"
#include "cubemars_ak10.h"

#define NUM_MOTORS 16

static volatile sig_atomic_t running = 1;

static void handle_sigint(int sig) {
    (void)sig;
    running = 0;
}

static inline uint64_t timespec_to_ns(const struct timespec *ts) {
    return (uint64_t)ts->tv_sec * 1000000000ULL + (uint64_t)ts->tv_nsec;
}

static inline void add_ns(struct timespec *ts, uint64_t ns) {
    ts->tv_nsec += (long)(ns % 1000000000ULL);
    ts->tv_sec  += (time_t)(ns / 1000000000ULL);
    if (ts->tv_nsec >= 1000000000L) {
        ts->tv_nsec -= 1000000000L;
        ts->tv_sec  += 1;
    }
}

static int enable_realtime(int prio) {
    struct sched_param sp = { .sched_priority = prio };
    if (sched_setscheduler(0, SCHED_FIFO, &sp) != 0) {
        fprintf(stderr, "[warn] SCHED_FIFO prio %d non attivo (%s) — continuo in CFS\n",
                prio, strerror(errno));
        return -1;
    }
    if (mlockall(MCL_CURRENT | MCL_FUTURE) != 0) {
        fprintf(stderr, "[warn] mlockall fallito (%s)\n", strerror(errno));
    }
    return 0;
}

int main(int argc, char **argv) {
    const char *ifname = (argc > 1) ? argv[1] : "can0";
    int cycle_hz       = (argc > 2) ? atoi(argv[2]) : 100;
    int slot_us        = (argc > 3) ? atoi(argv[3]) : 250;
    int duration_s     = (argc > 4) ? atoi(argv[4]) : 20;
    int rt_prio        = (argc > 5) ? atoi(argv[5]) : 80;

    if (cycle_hz <= 0 || slot_us <= 0 || duration_s <= 0) {
        fprintf(stderr, "Uso: %s [ifname] [cycle_hz] [slot_us] [duration_s] [rt_prio]\n", argv[0]);
        return 1;
    }

    uint64_t cycle_ns = 1000000000ULL / (uint64_t)cycle_hz;
    uint64_t slot_ns  = (uint64_t)slot_us * 1000ULL;
    if ((uint64_t)NUM_MOTORS * slot_ns >= cycle_ns) {
        fprintf(stderr, "Errore: %d * %d us (%llu us) supera il periodo di ciclo (%llu us)\n",
                NUM_MOTORS, slot_us,
                (unsigned long long)(NUM_MOTORS * slot_us),
                (unsigned long long)(cycle_ns / 1000ULL));
        return 1;
    }

    // 15 ID fittizi (0x01..0x0F) + motore reale al banco (0x68)
    const uint8_t motor_ids[NUM_MOTORS] = {
        0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
        0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x68
    };

    // Pre-compila i frame sicuri (0.0 A) fuori dal loop RT
    struct can_frame frames[NUM_MOTORS];
    for (int i = 0; i < NUM_MOTORS; i++) {
        memset(&frames[i], 0, sizeof(frames[i]));
        ak10_pack_current(&frames[i], motor_ids[i], 0.0f);
    }

    int fd = can_socket_open(ifname, 10);
    if (fd < 0) {
        fprintf(stderr, "Impossibile aprire %s\n", ifname);
        return 1;
    }

    signal(SIGINT, handle_sigint);
    int rt_ok = enable_realtime(rt_prio);

    printf("TDMA bench: %s | %d motori | ciclo %d Hz (%llu us) | slot %d us | finestra TX %d us | %d s | %s\n",
           ifname, NUM_MOTORS, cycle_hz, (unsigned long long)(cycle_ns / 1000ULL),
           slot_us, NUM_MOTORS * slot_us, duration_s,
           rt_ok == 0 ? "SCHED_FIFO attivo" : "CFS standard");

    int total_cycles = cycle_hz * duration_s;
    uint64_t sent_ok = 0, write_err = 0, enobufs = 0;
    uint64_t late_200us = 0, late_1ms = 0;
    double slot_err_sum_us = 0.0, slot_err_max_us = 0.0;

    struct timespec cycle_start, target, now;
    clock_gettime(CLOCK_MONOTONIC, &cycle_start);

    for (int c = 0; c < total_cycles && running; c++) {
        for (int m = 0; m < NUM_MOTORS && running; m++) {
            target = cycle_start;
            add_ns(&target, (uint64_t)m * slot_ns);

            clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &target, NULL);
            clock_gettime(CLOCK_MONOTONIC, &now);

            double err_us = (double)((int64_t)timespec_to_ns(&now) - (int64_t)timespec_to_ns(&target)) / 1000.0;
            if (err_us < 0.0) err_us = -err_us;
            slot_err_sum_us += err_us;
            if (err_us > slot_err_max_us) slot_err_max_us = err_us;
            if (err_us > 200.0) late_200us++;
            if (err_us > 1000.0) late_1ms++;

            if (can_socket_send(fd, &frames[m]) == 0) {
                sent_ok++;
            } else {
                write_err++;
                if (errno == ENOBUFS) enobufs++;
            }
        }
        add_ns(&cycle_start, cycle_ns);
    }

    can_socket_close(fd);

    printf("\n--- Risultati TDMA ---\n");
    printf("Frame inviati: %llu / %d (%.1f frame/s)\n",
           (unsigned long long)sent_ok,
           total_cycles * NUM_MOTORS,
           (double)sent_ok / (double)duration_s);
    printf("Slot jitter medio/max: %.1f us / %.3f ms\n",
           sent_ok ? slot_err_sum_us / (double)(sent_ok + write_err) : 0.0,
           slot_err_max_us / 1000.0);
    printf("Slot > 200 us: %llu | > 1 ms: %llu\n",
           (unsigned long long)late_200us, (unsigned long long)late_1ms);
    printf("write_err: %llu (ENOBUFS: %llu)\n",
           (unsigned long long)write_err, (unsigned long long)enobufs);

    return 0;
}