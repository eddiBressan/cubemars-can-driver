#include "can_socket.h"
#include "cubemars_ak10.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BENCH_MAX_CURRENT_AMP 5.0f

static void print_usage(const char *prog) {
    fprintf(stderr, "Uso: %s <interfaccia> <motor_id_hex_o_dec> <comando> <parametri...>\n", prog);
    fprintf(stderr, "Comandi:\n");
    fprintf(stderr, "  current <ampere>                      (Mode 0x01 - Current Loop, max +/-%.1f A al banco)\n", BENCH_MAX_CURRENT_AMP);
    fprintf(stderr, "  brake   <ampere>                      (Mode 0x02 - BLOCCATO al banco senza brake chopper)\n");
    fprintf(stderr, "  vel     <mech_rpm>                    (Mode 0x03 - Velocity Loop in RPM meccanici)\n");
    fprintf(stderr, "  pos     <gradi>                       (Mode 0x04 - Position Loop in gradi)\n");
    fprintf(stderr, "  posvel  <gradi> <max_rpm> <max_acc>   (Mode 0x06 - Position-Velocity Loop controllato)\n");
    fprintf(stderr, "Esempio 1: %s vcan0 0x68 current 0.4\n", prog);
    fprintf(stderr, "Esempio 2: %s vcan0 0x68 posvel 30.0 5.0 5.0\n", prog);
}

int main(int argc, char **argv) {
    if (argc < 5) {
        print_usage(argv[0]);
        return 1;
    }

    const char *ifname = argv[1];
    uint8_t motor_id   = (uint8_t)strtoul(argv[2], NULL, 0);
    const char *cmd    = argv[3];

    struct can_frame frame;

    if (strcmp(cmd, "posvel") == 0) {
        if (argc != 7) {
            print_usage(argv[0]);
            return 1;
        }
        float pos_deg = strtof(argv[4], NULL);
        float max_rpm = strtof(argv[5], NULL);
        float max_acc = strtof(argv[6], NULL);
        ak10_pack_pos_vel(&frame, motor_id, pos_deg, max_rpm, max_acc);
    } else {
        if (argc != 5) {
            print_usage(argv[0]);
            return 1;
        }
        float value = strtof(argv[4], NULL);

        if (strcmp(cmd, "current") == 0) {
            if (value > BENCH_MAX_CURRENT_AMP || value < -BENCH_MAX_CURRENT_AMP) {
                fprintf(stderr, "Errore: corrente %.2f A oltre il limite di sicurezza al banco (+/-%.1f A).\n",
                        value, BENCH_MAX_CURRENT_AMP);
                return 1;
            }
            ak10_pack_current(&frame, motor_id, value);
        } else if (strcmp(cmd, "brake") == 0) {
            fprintf(stderr, "BLOCCATO: Current Brake (0x02) disabilitato al banco in assenza di dissipatore rigenerativo.\n");
            return 1;
        } else if (strcmp(cmd, "vel") == 0) {
            ak10_pack_velocity_mech_rpm(&frame, motor_id, value);
        } else if (strcmp(cmd, "pos") == 0) {
            ak10_pack_position_deg(&frame, motor_id, value);
        } else {
            print_usage(argv[0]);
            return 1;
        }
    }

    int fd = can_socket_open(ifname, 100);
    if (fd < 0) {
        perror("can_socket_open");
        return 1;
    }

    if (can_socket_send(fd, &frame) < 0) {
        perror("can_socket_send");
        can_socket_close(fd);
        return 1;
    }

    printf("Inviato su %s -> CAN ID: 0x%08X [DLC=%d] Data:",
           ifname, frame.can_id & CAN_EFF_MASK, frame.can_dlc);
    for (int i = 0; i < frame.can_dlc; ++i) {
        printf(" %02X", frame.data[i]);
    }
    printf("\n");

    can_socket_close(fd);
    return 0;
}