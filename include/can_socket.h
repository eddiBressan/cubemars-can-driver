#ifndef CAN_SOCKET_H
#define CAN_SOCKET_H

#include <linux/can.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Apre un socket raw SocketCAN sull'interfaccia specificata (es. "can0", "vcan0").
 * timeout_ms: timeout di ricezione in millisecondi (<= 0 per lettura bloccante).
 * Ritorna il file descriptor del socket (>= 0) oppure -1 in caso di errore.
 */
int can_socket_open(const char *ifname, int timeout_ms);

/**
 * Invia un singolo frame CAN sul socket.
 * Ritorna 0 in caso di successo, -1 in caso di errore.
 */
int can_socket_send(int fd, const struct can_frame *frame);

/**
 * Legge un frame CAN dal socket.
 * Ritorna:
 *   1 se un frame valido è stato letto,
 *   0 se è scaduto il timeout (nessun dato disponibile),
 *  -1 in caso di errore di sistema.
 */
int can_socket_recv(int fd, struct can_frame *frame);

/**
 * Chiude il socket CAN.
 */
void can_socket_close(int fd);

#ifdef __cplusplus
}
#endif

#endif // CAN_SOCKET_H