#define _GNU_SOURCE
#include <errno.h>
#include <linux/can.h>
#include <linux/can/raw.h>
#include <math.h>
#include <net/if.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static inline uint64_t ts_to_ns(const struct timespec *ts) {
    return (uint64_t)ts->tv_sec * 1000000000ULL + (uint64_t)ts->tv_nsec;
}

static inline void ns_to_ts(uint64_t ns, struct timespec *ts) {
    ts->tv_sec = (time_t)(ns / 1000000000ULL);
    ts->tv_nsec = (long)(ns % 1000000000ULL);
}

static int cmp_double(const void *a, const void *b) {
    double da = *(const double *)a;
    double db = *(const double *)b;
    return (da > db) - (da < db);
}

typedef struct {
    double min, max, mean, stddev;
    double p50, p95, p99, p999;
} stats_t;

static stats_t compute_stats(double *arr, size_t n) {
    stats_t s = {0};
    if (n == 0) return s;

    qsort(arr, n, sizeof(double), cmp_double);
    double sum = 0.0;
    for (size_t i = 0; i < n; i++) sum += arr[i];
    double mean = sum / (double)n;

    double var = 0.0;
    for (size_t i = 0; i < n; i++) {
        double d = arr[i] - mean;
        var += d * d;
    }

    s.min = arr[0];
    s.max = arr[n - 1];
    s.mean = mean;
    s.stddev = sqrt(var / (double)n);
    s.p50 = arr[(size_t)(0.500 * (n - 1))];
    s.p95 = arr[(size_t)(0.950 * (n - 1))];
    s.p99 = arr[(size_t)(0.990 * (n - 1))];
    s.p999 = arr[(size_t)(0.999 * (n - 1))];
    return s;
}

static void print_stats(const char *label, const stats_t *s) {
    printf("%s (us):\n", label);
    printf("  min=%.1f | p50=%.1f | p95=%.1f | p99=%.1f | p99.9=%.1f | max=%.1f | mean=%.1f | std=%.1f\n",
           s->min, s->p50, s->p95, s->p99, s->p999, s->max, s->mean, s->stddev);
}

int main(int argc, char **argv) {
    const char *ifname = "can0";
    const char *csv_path = NULL;
    int motors = 16;
    int hz = 100;
    int slot_us = 250;
    int duration_s = 20;
    int use_rt = 0;
    int rt_prio = 80;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--if") && i + 1 < argc) ifname = argv[++i];
        else if (!strcmp(argv[i], "--motors") && i + 1 < argc) motors = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--hz") && i + 1 < argc) hz = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--slot-us") && i + 1 < argc) slot_us = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--duration") && i + 1 < argc) duration_s = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--rt")) use_rt = 1;
        else if (!strcmp(argv[i], "--prio") && i + 1 < argc) rt_prio = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--csv") && i + 1 < argc) csv_path = argv[++i];
    }

    if (use_rt) {
        struct sched_param sp = { .sched_priority = rt_prio };
        if (sched_setscheduler(0, SCHED_FIFO, &sp) != 0) {
            perror("sched_setscheduler(SCHED_FIFO)");
            return 1;
        }
    }

    int sock = socket(PF_CAN, SOCK_RAW, CAN_RAW);
    if (sock < 0) {
        perror("socket");
        return 1;
    }

    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);
    if (ioctl(sock, SIOCGIFINDEX, &ifr) < 0) {
        perror("ioctl SIOCGIFINDEX");
        close(sock);
        return 1;
    }

    struct sockaddr_can addr = {0};
    addr.can_family = AF_CAN;
    addr.can_ifindex = ifr.ifr_ifindex;
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(sock);
        return 1;
    }

    const uint64_t cycle_ns = 1000000000ULL / (uint64_t)hz;
    const uint64_t slot_ns = (uint64_t)slot_us * 1000ULL;
    const size_t cycles = (size_t)hz * (size_t)duration_s;
    const size_t total_slots = cycles * (size_t)motors;

    double *jitter_us = malloc(total_slots * sizeof(double));
    double *write_us  = malloc(total_slots * sizeof(double));
    if (!jitter_us || !write_us) {
        fprintf(stderr, "Errore allocazione memoria\n");
        close(sock);
        return 1;
    }

    FILE *csv = NULL;
    if (csv_path) {
        csv = fopen(csv_path, "w");
        if (csv) fprintf(csv, "cycle,motor,jitter_us,write_us,errno\n");
    }

    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    uint64_t t0 = ts_to_ns(&now) + 100000000ULL; // +100 ms margine iniziale

    size_t sent = 0, idx = 0;
    size_t write_err = 0, enobufs = 0, eagain = 0;
    size_t gt_100 = 0, gt_200 = 0, gt_500 = 0, gt_1000 = 0;

    struct can_frame frame;
    memset(&frame, 0, sizeof(frame));
    frame.can_dlc = 8;

    for (size_t c = 0; c < cycles; c++) {
        uint64_t cycle_start = t0 + c * cycle_ns;
        for (int m = 0; m < motors; m++) {
            uint64_t target = cycle_start + (uint64_t)m * slot_ns;
            struct timespec ts_target;
            ns_to_ts(target, &ts_target);
            clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts_target, NULL);

            struct timespec ts_wake;
            clock_gettime(CLOCK_MONOTONIC, &ts_wake);
            int64_t jit_ns = (int64_t)ts_to_ns(&ts_wake) - (int64_t)target;
            if (jit_ns < 0) jit_ns = 0;
            double j_us = (double)jit_ns / 1000.0;

            frame.can_id = 0x100 + (canid_t)m;
            uint32_t seq = (uint32_t)idx;
            memcpy(frame.data, &seq, sizeof(seq));

            struct timespec tw0, tw1;
            clock_gettime(CLOCK_MONOTONIC, &tw0);
            ssize_t n = write(sock, &frame, sizeof(frame));
            clock_gettime(CLOCK_MONOTONIC, &tw1);
            double w_us = (double)(ts_to_ns(&tw1) - ts_to_ns(&tw0)) / 1000.0;

            int err = 0;
            if (n != (ssize_t)sizeof(frame)) {
                err = errno;
                write_err++;
                if (err == ENOBUFS) enobufs++;
                else if (err == EAGAIN || err == EWOULDBLOCK) eagain++;
            } else {
                sent++;
            }

            if (j_us > 100.0)  gt_100++;
            if (j_us > 200.0)  gt_200++;
            if (j_us > 500.0)  gt_500++;
            if (j_us > 1000.0) gt_1000++;

            jitter_us[idx] = j_us;
            write_us[idx]  = w_us;
            if (csv) fprintf(csv, "%zu,%d,%.2f,%.2f,%d\n", c, m, j_us, w_us, err);
            idx++;
        }
    }

    if (csv) fclose(csv);
    close(sock);

    stats_t sj = compute_stats(jitter_us, idx);
    stats_t sw = compute_stats(write_us, idx);

    printf("=== TDMA SocketCAN Benchmark ===\n");
    printf("if=%s | motors=%d | cycle=%d Hz (%llu us) | slot=%d us | tx_win=%d us | dur=%ds | mode=%s\n",
           ifname, motors, hz, (unsigned long long)(cycle_ns / 1000ULL),
           slot_us, motors * slot_us, duration_s,
           use_rt ? "SCHED_FIFO" : "SCHED_OTHER");
    printf("Frame inviati: %zu / %zu (%.1f frame/s)\n",
           sent, total_slots, (double)sent / (double)duration_s);
    print_stats("Slot wakeup jitter", &sj);
    print_stats("write() syscall latency", &sw);
    printf("Deadline/jitter buckets: >100us=%zu | >200us=%zu | >500us=%zu | >1ms=%zu\n",
           gt_100, gt_200, gt_500, gt_1000);
    printf("write_err=%zu (ENOBUFS=%zu, EAGAIN=%zu)\n\n", write_err, enobufs, eagain);

    free(jitter_us);
    free(write_us);
    return 0;
}