#include "can_socket.h"

#include <errno.h>
#include <net/if.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <linux/can/raw.h>

int can_socket_open(const char *ifname, int timeout_ms) {
    if (!ifname) {
        errno = EINVAL;
        return -1;
    }

    int fd = socket(PF_CAN, SOCK_RAW, CAN_RAW);
    if (fd < 0) {
        return -1;
    }

    if (timeout_ms > 0) {
        struct timeval tv;
        tv.tv_sec  = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;
        if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) < 0) {
            close(fd);
            return -1;
        }
    }

    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);

    if (ioctl(fd, SIOCGIFINDEX, &ifr) < 0) {
        close(fd);
        return -1;
    }

    struct sockaddr_can addr;
    memset(&addr, 0, sizeof(addr));
    addr.can_family  = AF_CAN;
    addr.can_ifindex = ifr.ifr_ifindex;

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }

    return fd;
}

int can_socket_send(int fd, const struct can_frame *frame) {
    if (fd < 0 || !frame) {
        errno = EINVAL;
        return -1;
    }

    ssize_t nbytes = write(fd, frame, sizeof(struct can_frame));
    if (nbytes != (ssize_t)sizeof(struct can_frame)) {
        return -1;
    }

    return 0;
}

int can_socket_recv(int fd, struct can_frame *frame) {
    if (fd < 0 || !frame) {
        errno = EINVAL;
        return -1;
    }

    ssize_t nbytes = read(fd, frame, sizeof(struct can_frame));
    if (nbytes < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return 0; // Timeout scaduto regolarmente
        }
        return -1;
    }

    if (nbytes < (ssize_t)sizeof(struct can_frame)) {
        return -1;
    }

    return 1;
}

void can_socket_close(int fd) {
    if (fd >= 0) {
        close(fd);
    }
}