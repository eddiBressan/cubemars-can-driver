#include "can_socket.h"
#include "cubemars_ak10.h"

#include <signal.h>
#include <stdbool.h>
#include <stdio.h>

static volatile bool running = true;

static void handle_sigint(int sig) {
    (void)sig;
    running = false;
}

int main(int argc, char **argv) {
    const char *ifname = (argc > 1) ? argv[1] : "can0";

    signal(SIGINT, handle_sigint);

    int fd = can_socket_open(ifname, 500);
    if (fd < 0) {
        perror("can_socket_open");
        return 1;
    }

    printf("In ascolto su %s (Ctrl+C per uscire)...\n", ifname);

    struct can_frame frame;
    ak10_telemetry_t state;

    while (running) {
        int res = can_socket_recv(fd, &frame);
        if (res < 0) {
            perror("can_socket_recv");
            break;
        }
        if (res == 0) {
            continue; // Timeout: nessun pacchetto ricevuto negli ultimi 500 ms
        }

        if (ak10_unpack_telemetry(&frame, &state)) {
            printf("[ID 0x%02X | raw CAN 0x%08X] Pos: %7.2f deg | Vel: %6.2f RPM (%7.0f eRPM) | Curr: %6.2f A | Temp: %3d C | Err: %s (%u)\n",
                   state.motor_id,
                   frame.can_id & CAN_EFF_MASK,
                   state.position_deg,
                   state.velocity_mech_rpm,
                   state.velocity_erpm,
                   state.current_amp,
                   state.temp_celsius,
                   ak10_error_to_string(state.error),
                   state.error);
        }
    }

    can_socket_close(fd);
    printf("\nSocket chiuso.\n");
    return 0;
}