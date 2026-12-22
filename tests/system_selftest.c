#include "can_socket.h"
#include "cubemars_ak10.h"

#include <linux/can.h>
#include <linux/can/raw.h>
#include <math.h>
#include <net/if.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

static int tests_run    = 0;
static int tests_passed = 0;

#define ASSERT_TRUE(cond, msg) do { \
    tests_run++; \
    if (!(cond)) { \
        fprintf(stderr, "  [FAIL] %s (riga %d)\n", (msg), __LINE__); \
        return false; \
    } \
    tests_passed++; \
} while (0)

#define ASSERT_FLOAT_EQ(actual, expected, tol, msg) do { \
    tests_run++; \
    if (fabsf((actual) - (expected)) > (tol)) { \
        fprintf(stderr, "  [FAIL] %s: atteso %.4f, ottenuto %.4f (riga %d)\n", \
                (msg), (double)(expected), (double)(actual), __LINE__); \
        return false; \
    } \
    tests_passed++; \
} while (0)

static bool check_bytes(const uint8_t *actual, const uint8_t *expected, size_t len) {
    return memcmp(actual, expected, len) == 0;
}

/* 1. Verifica impacchettamento comandi TX (0x01, 0x02, 0x03, 0x04, 0x06) */
static bool test_tx_packing(void) {
    struct can_frame f;
    const uint8_t id = 0x68;

    /* Current Loop positivo: +4.0 A -> 4000 (0x00000FA0) */
    ak10_pack_current(&f, id, 4.0f);
    const uint8_t exp_curr_pos[4] = {0x00, 0x00, 0x0F, 0xA0};
    ASSERT_TRUE(f.can_id == (0x00000168U | CAN_EFF_FLAG), "Current TX CAN ID");
    ASSERT_TRUE(f.can_dlc == 4, "Current TX DLC = 4");
    ASSERT_TRUE(check_bytes(f.data, exp_curr_pos, 4), "Current TX +4.0A Big-Endian");

    /* Current Loop negativo: -1.5 A -> -1500 (0xFFFFFA24) */
    ak10_pack_current(&f, id, -1.5f);
    const uint8_t exp_curr_neg[4] = {0xFF, 0xFF, 0xFA, 0x24};
    ASSERT_TRUE(check_bytes(f.data, exp_curr_neg, 4), "Current TX -1.5A complemento a due");

    /* Clamping corrente oltre limite protocollo (+99 A -> +60.0 A = 60000 = 0x0000EA60) */
    ak10_pack_current(&f, id, 99.0f);
    const uint8_t exp_curr_clamp[4] = {0x00, 0x00, 0xEA, 0x60};
    ASSERT_TRUE(check_bytes(f.data, exp_curr_clamp, 4), "Current TX clamping +60A");

    /* Current Brake: -5.0 A -> fabsf -> +5000 (0x00001388) */
    ak10_pack_current_brake(&f, id, -5.0f);
    const uint8_t exp_brake[4] = {0x00, 0x00, 0x13, 0x88};
    ASSERT_TRUE(f.can_id == (0x00000268U | CAN_EFF_FLAG), "Brake TX CAN ID");
    ASSERT_TRUE(check_bytes(f.data, exp_brake, 4), "Brake TX valore assoluto 5.0A");

    /* Velocity Loop meccanico: 10.0 RPM -> 1890 eRPM (0x00000762) */
    ak10_pack_velocity_mech_rpm(&f, id, 10.0f);
    const uint8_t exp_vel[4] = {0x00, 0x00, 0x07, 0x62};
    ASSERT_TRUE(f.can_id == (0x00000368U | CAN_EFF_FLAG), "Velocity TX CAN ID");
    ASSERT_TRUE(check_bytes(f.data, exp_vel, 4), "Velocity TX 10 RPM -> 1890 eRPM");

    /* Position Loop negativo: -30.0 deg -> -300000 (0xFFFB6C20) */
    ak10_pack_position_deg(&f, id, -30.0f);
    const uint8_t exp_pos[4] = {0xFF, 0xFB, 0x6C, 0x20};
    ASSERT_TRUE(f.can_id == (0x00000468U | CAN_EFF_FLAG), "Position TX CAN ID");
    ASSERT_TRUE(check_bytes(f.data, exp_pos, 4), "Position TX -30.0 deg");

    /* Position-Velocity Loop (0x06): +30.0 deg, 5.0 RPM, 5.0 RPM/s */
    ak10_pack_pos_vel(&f, id, 30.0f, 5.0f, 5.0f);
    const uint8_t exp_posvel[8] = {0x00, 0x04, 0x93, 0xE0, 0x00, 0x5E, 0x00, 0x5E};
    ASSERT_TRUE(f.can_id == (0x00000668U | CAN_EFF_FLAG), "PosVel TX CAN ID (0x06)");
    ASSERT_TRUE(f.can_dlc == 8, "PosVel TX DLC = 8");
    ASSERT_TRUE(check_bytes(f.data, exp_posvel, 8), "PosVel TX payload 8-byte");

    return true;
}

/* 2. Verifica decodifica telemetria RX (inclusi valori negativi, fault e frame malformati) */
static bool test_rx_unpacking(void) {
    struct can_frame rx;
    ak10_telemetry_t tel;

    memset(&rx, 0, sizeof(rx));
    rx.can_id  = 0x00002968U | CAN_EFF_FLAG;
    rx.can_dlc = 8;

    /* Pos: -45.5 deg (-455 = 0xFE39)
     * Vel: -1890 eRPM / -10.0 mech RPM (-189 = 0xFF43)
     * Cur: -2.50 A (-250 = 0xFF06)
     * Tmp: -10 C (0xF6)
     * Err: AK10_ERR_MOSFET_OVERTEMP (6)
     */
    const uint8_t payload[8] = {0xFE, 0x39, 0xFF, 0x43, 0xFF, 0x06, 0xF6, 0x06};
    memcpy(rx.data, payload, 8);

    ASSERT_TRUE(ak10_unpack_telemetry(&rx, &tel), "Unpack telemetria valida");
    ASSERT_TRUE(tel.motor_id == 0x68, "Estrazione motor_id 0x68");
    ASSERT_FLOAT_EQ(tel.position_deg, -45.5f, 0.01f, "Posizione negativa -45.5 deg");
    ASSERT_FLOAT_EQ(tel.velocity_erpm, -1890.0f, 0.1f, "Velocita -1890 eRPM");
    ASSERT_FLOAT_EQ(tel.velocity_mech_rpm, -10.0f, 0.01f, "Velocita meccanica -10.0 RPM");
    ASSERT_FLOAT_EQ(tel.current_amp, -2.50f, 0.01f, "Corrente negativa -2.50 A");
    ASSERT_TRUE(tel.temp_celsius == -10, "Temperatura negativa -10 C");
    ASSERT_TRUE(tel.error == AK10_ERR_MOSFET_OVERTEMP, "Codice errore MOSFET_OVERTEMP");
    ASSERT_TRUE(strcmp(ak10_error_to_string(tel.error), "MOSFET_OVERTEMP") == 0, "Stringa errore");

    /* Rigetto frame con DLC != 8 e puntatori NULL */
    rx.can_dlc = 4;
    ASSERT_TRUE(!ak10_unpack_telemetry(&rx, &tel), "Rigetto DLC != 8");
    ASSERT_TRUE(!ak10_unpack_telemetry(NULL, &tel), "Rigetto frame NULL");
    ASSERT_TRUE(!ak10_unpack_telemetry(&rx, NULL), "Rigetto struct out NULL");

    return true;
}

/* 3. Test end-to-end su SocketCAN reale (TX tramite HAL -> Kernel -> RX & decode) */
static bool test_socketcan_loopback(const char *ifname) {
    int tx_fd = can_socket_open(ifname, 100);
    if (tx_fd < 0) {
        fprintf(stderr, "  [SKIP] Interfaccia '%s' non disponibile (avvia ./scripts/setup_vcan.sh)\n", ifname);
        return false;
    }

    /* Socket ricevente separato per verificare il passaggio reale sul bus */
    int rx_fd = socket(PF_CAN, SOCK_RAW, CAN_RAW);
    ASSERT_TRUE(rx_fd >= 0, "Apertura socket RX di verifica");

    struct timeval tv = {.tv_sec = 0, .tv_usec = 200000}; /* 200 ms timeout */
    setsockopt(rx_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);
    ASSERT_TRUE(ioctl(rx_fd, SIOCGIFINDEX, &ifr) >= 0, "Risoluzione ifindex");

    struct sockaddr_can addr;
    memset(&addr, 0, sizeof(addr));
    addr.can_family  = AF_CAN;
    addr.can_ifindex = ifr.ifr_ifindex;
    ASSERT_TRUE(bind(rx_fd, (struct sockaddr *)&addr, sizeof(addr)) >= 0, "Bind socket RX");

    /* Invio comando PosVel tramite HAL */
    struct can_frame tx_frame, rx_frame;
    ak10_pack_pos_vel(&tx_frame, 0x68, 45.0f, 8.0f, 4.0f);
    ASSERT_TRUE(can_socket_send(tx_fd, &tx_frame) == 0, "can_socket_send su bus");

    ssize_t nbytes = recv(rx_fd, &rx_frame, sizeof(rx_frame), 0);
    ASSERT_TRUE(nbytes == (ssize_t)sizeof(struct can_frame), "Ricezione frame dal bus");
    ASSERT_TRUE(rx_frame.can_id == tx_frame.can_id, "Integrita CAN ID sul bus");
    ASSERT_TRUE(rx_frame.can_dlc == tx_frame.can_dlc, "Integrita DLC sul bus");
    ASSERT_TRUE(check_bytes(rx_frame.data, tx_frame.data, 8), "Integrita payload 8-byte sul bus");

    /* Simulazione risposta telemetria dal bus e decodifica */
    struct can_frame sim_tel;
    memset(&sim_tel, 0, sizeof(sim_tel));
    sim_tel.can_id  = 0x00002968U | CAN_EFF_FLAG;
    sim_tel.can_dlc = 8;
    const uint8_t tel_bytes[8] = {0x01, 0xC2, 0x00, 0x65, 0x00, 0x28, 0x23, 0x00}; /* 45.0 deg, 1010 eRPM, 0.40 A, 35 C, OK */
    memcpy(sim_tel.data, tel_bytes, 8);

    ASSERT_TRUE(can_socket_send(tx_fd, &sim_tel) == 0, "Invio telemetria simulata");
    nbytes = recv(rx_fd, &rx_frame, sizeof(rx_frame), 0);
    ASSERT_TRUE(nbytes == (ssize_t)sizeof(struct can_frame), "Ricezione telemetria dal bus");

    ak10_telemetry_t decoded;
    ASSERT_TRUE(ak10_unpack_telemetry(&rx_frame, &decoded), "Decodifica telemetria dal bus");
    ASSERT_FLOAT_EQ(decoded.position_deg, 45.0f, 0.01f, "Loopback posizione 45.0 deg");
    ASSERT_FLOAT_EQ(decoded.current_amp, 0.40f, 0.01f, "Loopback corrente 0.40 A");
    ASSERT_TRUE(decoded.temp_celsius == 35, "Loopback temperatura 35 C");
    ASSERT_TRUE(decoded.error == AK10_ERR_NONE, "Loopback error NONE");

    close(rx_fd);
    can_socket_close(tx_fd);
    return true;
}

int main(int argc, char **argv) {
    const char *ifname = (argc >= 2) ? argv[1] : "vcan0";

    printf("=== CubeMars AKA10-9 Driver Self-Test ===\n");

    printf("[1/3] Test serializzazione comandi TX...\n");
    if (!test_tx_packing()) return 1;

    printf("[2/3] Test decodifica telemetria RX...\n");
    if (!test_rx_unpacking()) return 1;

    printf("[3/3] Test loopback SocketCAN su '%s'...\n", ifname);
    if (!test_socketcan_loopback(ifname)) return 1;

    printf("\nTUTTI I TEST SUPERATI (%d/%d asserzioni OK).\n", tests_passed, tests_run);
    return 0;
}