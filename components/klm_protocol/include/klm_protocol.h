/*
 * KLM_CAN_PROT, the KL Motorsport CAN protocol (called "KLM Dash" up to v1.2), dash side.
 *
 * Mirror of the ECU implementation in sansvirus/epicefi_fw:
 *   firmware/controllers/can/can_klm_prot.cpp   (ECU encoder / command decoder)
 *   firmware/controllers/can/klm_can_prot.md    (wire spec)
 *   firmware/controllers/can/klm_can_prot.dbc
 *
 * Portable C99, no ESP-IDF dependency, so it is unit-tested on a PC (test/).
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KLM_DEFAULT_BASE_ID 0x640u
#define KLM_PROTOCOL_MAJOR 1
#define KLM_PROTOCOL_MINOR 3

/* Frame offsets from the base ID (klm_can_prot.md section 2 and 3). */
enum {
	KLM_FAST = 0x00,
	KLM_MIXTURE = 0x01,
	KLM_PRESSURES = 0x02,
	KLM_STATUS = 0x03,
	KLM_SPEED = 0x04,
	KLM_ALS = 0x05,
	KLM_EGT_1_4 = 0x06,
	KLM_EGT_5_8 = 0x07,
	KLM_TEMP_A = 0x08,
	KLM_TEMP_B = 0x09,
	KLM_TEMP_C = 0x0A,
	KLM_DTC = 0x0B,
	KLM_IDENT = 0x0C,
	KLM_BUTTON_BOX = 0x0D,   /* v1.1, section 7 */
	KLM_INJECTION = 0x0E,    /* v1.2 */
	KLM_FUNCTIONS = 0x0F,    /* v1.3: state of every KLM_CAN_IN function */
	KLM_ECU_FRAME_COUNT = 0x10,
	KLM_COMMAND = 0x10,      /* this dash -> ECU */
	KLM_BOX_COMMAND = 0x11,  /* v1.3: KLM button box -> ECU (not decoded here) */
};

/* B+0x0F: state of KLM_CAN_IN_n (2 bits each). */
enum {
	KLM_FN_UNUSED = 0,  /* no ECU function is set to this input */
	KLM_FN_OFF = 1,
	KLM_FN_ON = 2,      /* held by the dash or the button box, function not acting yet */
	KLM_FN_ENGAGED = 3, /* the ECU is acting on it (launch held, ALS running, pit limit in force...) */
};
#define KLM_FN_COUNT 16

/* Temperatures, indexes into klm_ecu_state_t.temp (frames TEMP_A, TEMP_B, TEMP_C). */
enum {
	KLM_T_CLT,
	KLM_T_IAT,
	KLM_T_OIL,
	KLM_T_FUEL,
	KLM_T_AMBIENT,
	KLM_T_AUX1,
	KLM_T_AUX2,
	KLM_T_COMPRESSOR,
	KLM_T_TRANS,
	KLM_T_MCU,
	KLM_TEMP_COUNT,
};

#define KLM_EGT_COUNT 8
#define KLM_DTC_MAX 9

/*
 * Every analog value is a float; NAN means "absent or invalid on the ECU" (wire sentinel
 * 0xFFFF / 0x8000 / 0xFF). The UI hides a gauge whose value is NAN.
 */
typedef struct {
	/* B+0x00, 100 Hz */
	float rpm;
	float map_kpa;
	float tps_pct;
	float pedal_pct;
	bool cut_active;
	bool launch_active;
	bool als_active;
	bool shift_light;

	/* B+0x01, 50 Hz */
	float lambda1;
	float lambda2;
	float lambda_target;
	float ign_timing_deg;

	/* B+0x02, 20 Hz */
	float oil_press_kpa;
	float fuel_press_kpa;
	float vbatt;
	float boost_target_kpa;

	/* B+0x03, 10 Hz */
	bool launch_armed;
	bool flat_shift;
	bool tc_enabled;
	bool tc_active;
	bool check_engine;
	bool fan1;
	bool fan2;
	bool fuel_pump;
	bool pit_limiter;
	bool table_switch;
	bool dfco;
	bool dash_link_ok; /* the ECU receives our command frame */
	uint8_t pit_level;
	uint8_t cruise_state; /* 0 off, 1 armed, 2 engaged, 3 suspended */
	int8_t tc_trim;
	uint8_t fuel_cut_code;
	uint8_t spark_cut_code;
	int8_t gear; /* -1 R, 0 N, 1..10 */
	uint8_t bbox_echo;     /* v1.1: counter of the last button-box command the ECU acted on */
	bool bbox_refused;     /* v1.1: that command was refused */

	/* B+0x0F, 10 Hz, v1.3: what each KLM_CAN_IN function is doing (seen[KLM_FUNCTIONS] once received) */
	uint8_t fn_state[KLM_FN_COUNT]; /* KLM_FN_* */
	bool box_link_ok;      /* the ECU receives the KLM button box */
	bool fn_shift_light;
	bool fn_cut_active;
	uint8_t box_bbox_echo; /* the button box's command echo */

	/* B+0x0D, 10 Hz, v1.1 button-box state */
	float afr_trim;        /* lambda added to the target, NAN until seen */
	uint8_t etb_map;
	uint8_t blend_bits;    /* bit 0 VE1, 1 VE2, 2 IGN1, 3 IGN2, 4 AFR1, 5 boost CL, 6 boost OL */
	uint16_t can_toggles;  /* bit 0 = toggle 1 */
	uint16_t can_keyboard;

	/* B+0x0E, 20 Hz, v1.2 injection (0 = not injecting, NAN until seen) */
	float inj_pw_ms;       /* every correction and injection mode applied */
	float inj_pw2_ms;      /* stage 2 */
	float inj_duty_pct;
	float inj_duty2_pct;
	float inj_timing_deg;

	/* B+0x04, 20 Hz */
	float speed_kph;
	float cruise_target_kph;
	float rev_limit_rpm;
	float ethanol_pct;
	float fuel_level_pct;

	/* B+0x05, 20 Hz */
	bool als_enabled;
	bool als_switch;
	bool als_armed_idle;
	bool als_timed_out;
	float als_time_left_s;
	float als_cut_pct;
	float als_timing_deg;

	/* B+0x06 / 0x07, 10 Hz */
	float egt_c[KLM_EGT_COUNT];

	/* B+0x08..0x0A, 5 Hz */
	float temp_c[KLM_TEMP_COUNT];

	/* B+0x0B, 5 Hz, paged */
	uint8_t dtc_count;
	uint16_t dtc[KLM_DTC_MAX];

	/* B+0x0C, 1 Hz */
	uint8_t proto_major;
	uint8_t proto_minor;
	uint32_t fw_version;
	uint16_t uptime_s;

	/* Bookkeeping */
	uint32_t last_rx_ms[KLM_ECU_FRAME_COUNT];
	bool seen[KLM_ECU_FRAME_COUNT];
	uint8_t last_fast_counter;
	uint32_t rx_good;
	uint32_t rx_crc_errors;
	uint32_t rx_counter_errors;
} klm_ecu_state_t;

void klm_state_init(klm_ecu_state_t* s);

/* SAE J1850 CRC8 (poly 0x1D, init 0xFF, xorout 0xFF) over [id lo, id hi, data[0..6]]. */
uint8_t klm_crc8(uint32_t id, const uint8_t* data);

/*
 * Decode one received standard-ID frame. Returns true if the frame belonged to the protocol and
 * was applied. now_ms is any monotonic millisecond clock.
 */
bool klm_decode(klm_ecu_state_t* s, uint32_t base_id, uint32_t id, const uint8_t* data, uint8_t dlc, uint32_t now_ms);

/*
 * True when the fast frame (100 Hz) arrived within timeout_ms. A display must treat everything
 * as stale when this is false.
 */
bool klm_ecu_link_ok(const klm_ecu_state_t* s, uint32_t now_ms, uint32_t timeout_ms);

/* True when frame `offset` arrived within timeout_ms. */
bool klm_frame_fresh(const klm_ecu_state_t* s, uint8_t offset, uint32_t now_ms, uint32_t timeout_ms);

/* Dash -> ECU command frame. */
typedef struct {
	uint16_t buttons;   /* bit n -> KLM_CAN_IN_n on the ECU */
	uint8_t tc_preset;  /* 0 = no request, 1..4 = TRAC_TRIM_1..4, applied by the ECU on change */
	uint8_t counter;    /* 0..14, advanced by klm_encode_command */
	uint16_t bbox_cmd;  /* v1.1: button-box command id (ts_buttonbox_e), sent as id + 1 */
	bool bbox_valid;    /* false: no command (wire 0) */
	uint8_t bbox_counter; /* 0..15: the ECU runs bbox_cmd once per change */
} klm_command_t;

/* Fills out[8] and advances cmd->counter. Returns the CAN ID to send on. */
uint32_t klm_encode_command(klm_command_t* cmd, uint32_t base_id, uint8_t out[8]);

/* Default button assignment, matching the ECU .msqpart (klm_can_prot.md, section 3). */
enum {
	KLM_BTN_LAUNCH = 0,
	KLM_BTN_ALS = 1,
	KLM_BTN_TC = 2,
	KLM_BTN_PIT1 = 3,
	KLM_BTN_PIT2 = 4,
	KLM_BTN_PIT3 = 5,
	KLM_BTN_MAP2 = 6,
	KLM_BTN_CRUISE_ENABLE = 7,
	KLM_BTN_CRUISE_SET = 8,
	KLM_BTN_CRUISE_RESUME = 9,
	KLM_BTN_CRUISE_INC = 10,
	KLM_BTN_CRUISE_DEC = 11,
	KLM_BTN_CRUISE_OFF = 12,
};

#ifdef __cplusplus
}
#endif
