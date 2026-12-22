#ifndef CUBEMARS_AK10_H
#define CUBEMARS_AK10_H

#include <stdbool.h>
#include <stdint.h>
#include <linux/can.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AK10_POLE_PAIRS   21.0f
#define AK10_GEAR_RATIO   9.0f
#define AK10_ERPM_PER_RPM (AK10_POLE_PAIRS * AK10_GEAR_RATIO) // 189.0f

typedef enum {
    AK10_CMD_SET_DUTY          = 0x00,
    AK10_CMD_SET_CURRENT       = 0x01,
    AK10_CMD_SET_CURRENT_BRAKE = 0x02,
    AK10_CMD_SET_RPM           = 0x03,
    AK10_CMD_SET_POS           = 0x04,
    AK10_CMD_SET_ORIGIN        = 0x05,
    AK10_CMD_SET_POS_SPD       = 0x06
} ak10_cmd_id_t;

typedef enum {
    AK10_ERR_NONE            = 0,
    AK10_ERR_MOTOR_OVERTEMP  = 1,
    AK10_ERR_OVERCURRENT     = 2,
    AK10_ERR_OVERVOLTAGE     = 3,
    AK10_ERR_UNDERVOLTAGE    = 4,
    AK10_ERR_ENCODER_FAULT   = 5,
    AK10_ERR_MOSFET_OVERTEMP = 6,
    AK10_ERR_MOTOR_LOCKUP    = 7
} ak10_error_t;

typedef struct {
    uint8_t      motor_id;
    float        position_deg;
    float        velocity_erpm;
    float        velocity_mech_rpm;
    float        current_amp;
    int8_t       temp_celsius;
    ak10_error_t error;
} ak10_telemetry_t;

// Codifica comandi Servo Mode (0x01 - 0x04, 0x06)
void ak10_pack_current(struct can_frame *frame, uint8_t motor_id, float current_amp);
void ak10_pack_current_brake(struct can_frame *frame, uint8_t motor_id, float brake_amp);
void ak10_pack_velocity_erpm(struct can_frame *frame, uint8_t motor_id, float erpm);
void ak10_pack_velocity_mech_rpm(struct can_frame *frame, uint8_t motor_id, float mech_rpm);
void ak10_pack_position_deg(struct can_frame *frame, uint8_t motor_id, float pos_deg);
void ak10_pack_pos_vel(struct can_frame *frame, uint8_t motor_id, float pos_deg, float max_mech_rpm, float max_mech_acc);

// Decodifica telemetria periodica da 8 byte
bool ak10_unpack_telemetry(const struct can_frame *frame, ak10_telemetry_t *out);

// Descrizione testuale del codice errore
const char *ak10_error_to_string(ak10_error_t err);

#ifdef __cplusplus
}
#endif

#endif // CUBEMARS_AK10_H