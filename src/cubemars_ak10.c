#include "cubemars_ak10.h"

#include <math.h>
#include <string.h>

static void pack_int32_be(struct can_frame *frame, uint8_t motor_id, ak10_cmd_id_t cmd, int32_t val) {
    memset(frame, 0, sizeof(*frame));
    frame->can_id  = (((uint32_t)cmd << 8) | (uint32_t)motor_id) | CAN_EFF_FLAG;
    frame->can_dlc = 4;

    frame->data[0] = (uint8_t)((val >> 24) & 0xFF);
    frame->data[1] = (uint8_t)((val >> 16) & 0xFF);
    frame->data[2] = (uint8_t)((val >> 8)  & 0xFF);
    frame->data[3] = (uint8_t)(val & 0xFF);
}

static float clampf(float val, float min_val, float max_val) {
    if (val < min_val) return min_val;
    if (val > max_val) return max_val;
    return val;
}

void ak10_pack_current(struct can_frame *frame, uint8_t motor_id, float current_amp) {
    float clamped = clampf(current_amp, -60.0f, 60.0f);
    pack_int32_be(frame, motor_id, AK10_CMD_SET_CURRENT, (int32_t)(clamped * 1000.0f));
}

void ak10_pack_current_brake(struct can_frame *frame, uint8_t motor_id, float brake_amp) {
    float clamped = clampf(fabsf(brake_amp), 0.0f, 60.0f);
    pack_int32_be(frame, motor_id, AK10_CMD_SET_CURRENT_BRAKE, (int32_t)(clamped * 1000.0f));
}

void ak10_pack_velocity_erpm(struct can_frame *frame, uint8_t motor_id, float erpm) {
    float clamped = clampf(erpm, -100000.0f, 100000.0f);
    pack_int32_be(frame, motor_id, AK10_CMD_SET_RPM, (int32_t)clamped);
}

void ak10_pack_velocity_mech_rpm(struct can_frame *frame, uint8_t motor_id, float mech_rpm) {
    ak10_pack_velocity_erpm(frame, motor_id, mech_rpm * AK10_ERPM_PER_RPM);
}

void ak10_pack_position_deg(struct can_frame *frame, uint8_t motor_id, float pos_deg) {
    float clamped = clampf(pos_deg, -36000.0f, 36000.0f);
    pack_int32_be(frame, motor_id, AK10_CMD_SET_POS, (int32_t)(clamped * 10000.0f));
}

void ak10_pack_pos_vel(struct can_frame *frame, uint8_t motor_id, float pos_deg, float max_mech_rpm, float max_mech_acc) {
    if (!frame) return;

    memset(frame, 0, sizeof(struct can_frame));
    frame->can_id  = ((uint32_t)AK10_CMD_SET_POS_SPD << 8) | (uint32_t)motor_id | CAN_EFF_FLAG;
    frame->can_dlc = 8;

    float pos_clamped = clampf(pos_deg, -36000.0f, 36000.0f);
    float spd_clamped = clampf(fabsf(max_mech_rpm) * AK10_ERPM_PER_RPM, 0.0f, 100000.0f);
    float acc_clamped = clampf(fabsf(max_mech_acc) * AK10_ERPM_PER_RPM, 0.0f, 100000.0f);

    int32_t pos_raw = (int32_t)(pos_clamped * 10000.0f);
    int16_t spd_raw = (int16_t)(spd_clamped / 10.0f);
    int16_t acc_raw = (int16_t)(acc_clamped / 10.0f);

    frame->data[0] = (uint8_t)((pos_raw >> 24) & 0xFF);
    frame->data[1] = (uint8_t)((pos_raw >> 16) & 0xFF);
    frame->data[2] = (uint8_t)((pos_raw >> 8)  & 0xFF);
    frame->data[3] = (uint8_t)(pos_raw & 0xFF);

    frame->data[4] = (uint8_t)((spd_raw >> 8) & 0xFF);
    frame->data[5] = (uint8_t)(spd_raw & 0xFF);

    frame->data[6] = (uint8_t)((acc_raw >> 8) & 0xFF);
    frame->data[7] = (uint8_t)(acc_raw & 0xFF);
}

bool ak10_unpack_telemetry(const struct can_frame *frame, ak10_telemetry_t *out) {
    if (!frame || !out || frame->can_dlc != 8) {
        return false;
    }

    int16_t pos_raw  = (int16_t)(((uint16_t)frame->data[0] << 8) | frame->data[1]);
    int16_t spd_raw  = (int16_t)(((uint16_t)frame->data[2] << 8) | frame->data[3]);
    int16_t curr_raw = (int16_t)(((uint16_t)frame->data[4] << 8) | frame->data[5]);

    out->motor_id          = (uint8_t)(frame->can_id & 0xFF);
    out->position_deg      = pos_raw  * 0.1f;
    out->velocity_erpm     = spd_raw  * 10.0f;
    out->velocity_mech_rpm = out->velocity_erpm / AK10_ERPM_PER_RPM;
    out->current_amp       = curr_raw * 0.01f;
    out->temp_celsius      = (int8_t)frame->data[6];
    out->error             = (ak10_error_t)frame->data[7];

    return true;
}

const char *ak10_error_to_string(ak10_error_t err) {
    switch (err) {
        case AK10_ERR_NONE:            return "NONE";
        case AK10_ERR_MOTOR_OVERTEMP:  return "MOTOR_OVERTEMP";
        case AK10_ERR_OVERCURRENT:     return "OVERCURRENT";
        case AK10_ERR_OVERVOLTAGE:     return "OVERVOLTAGE";
        case AK10_ERR_UNDERVOLTAGE:    return "UNDERVOLTAGE";
        case AK10_ERR_ENCODER_FAULT:   return "ENCODER_FAULT";
        case AK10_ERR_MOSFET_OVERTEMP: return "MOSFET_OVERTEMP";
        case AK10_ERR_MOTOR_LOCKUP:    return "MOTOR_LOCKUP";
        default:                       return "UNKNOWN";
    }
}