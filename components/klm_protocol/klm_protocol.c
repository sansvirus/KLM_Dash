#include "klm_protocol.h"

#include <math.h>
#include <string.h>

static uint16_t rd_u16(const uint8_t* d, int off) {
	return (uint16_t)(d[off] | (d[off + 1] << 8));
}

static int16_t rd_i16(const uint8_t* d, int off) {
	return (int16_t)rd_u16(d, off);
}

static float u16_scaled(const uint8_t* d, int off, float factor) {
	uint16_t raw = rd_u16(d, off);
	return raw == 0xFFFF ? NAN : raw * factor;
}

static float i16_scaled(const uint8_t* d, int off, float factor) {
	int16_t raw = rd_i16(d, off);
	return raw == INT16_MIN ? NAN : raw * factor;
}

static float u8_scaled(uint8_t raw, float factor) {
	return raw == 0xFF ? NAN : raw * factor;
}

static bool bit(uint8_t b, int n) {
	return (b >> n) & 1;
}

void klm_state_init(klm_ecu_state_t* s) {
	memset(s, 0, sizeof(*s));
	s->rpm = NAN;
	s->map_kpa = s->tps_pct = s->pedal_pct = NAN;
	s->lambda1 = s->lambda2 = s->lambda_target = s->ign_timing_deg = NAN;
	s->oil_press_kpa = s->fuel_press_kpa = s->vbatt = s->boost_target_kpa = NAN;
	s->speed_kph = s->cruise_target_kph = s->rev_limit_rpm = NAN;
	s->ethanol_pct = s->fuel_level_pct = NAN;
	s->als_time_left_s = s->als_cut_pct = s->als_timing_deg = NAN;
	s->inj_pw_ms = s->inj_pw2_ms = s->inj_duty_pct = s->inj_duty2_pct = s->inj_timing_deg = NAN;
	for (int i = 0; i < KLM_EGT_COUNT; i++) {
		s->egt_c[i] = NAN;
	}
	for (int i = 0; i < KLM_TEMP_COUNT; i++) {
		s->temp_c[i] = NAN;
	}
	s->afr_trim = NAN;
	s->last_fast_counter = 0xFF;
}

static uint8_t crc8_step(uint8_t crc, uint8_t byte) {
	crc ^= byte;
	for (int i = 0; i < 8; i++) {
		crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x1D) : (uint8_t)(crc << 1);
	}
	return crc;
}

uint8_t klm_crc8(uint32_t id, const uint8_t* data) {
	uint8_t crc = 0xFF;
	crc = crc8_step(crc, (uint8_t)(id & 0xFF));
	crc = crc8_step(crc, (uint8_t)((id >> 8) & 0xFF));
	for (int i = 0; i < 7; i++) {
		crc = crc8_step(crc, data[i]);
	}
	return crc ^ 0xFF;
}

static bool decode_fast(klm_ecu_state_t* s, uint32_t id, const uint8_t* d) {
	if (klm_crc8(id, d) != d[7]) {
		s->rx_crc_errors++;
		return false;
	}
	uint8_t counter = d[6] & 0x0F;
	if (counter == 0x0F || counter == s->last_fast_counter) {
		s->rx_counter_errors++;
		return false;
	}
	s->last_fast_counter = counter;

	s->rpm = rd_u16(d, 0);
	s->map_kpa = u16_scaled(d, 2, 0.1f);
	s->tps_pct = u8_scaled(d[4], 0.5f);
	s->pedal_pct = u8_scaled(d[5], 0.5f);
	s->cut_active = bit(d[6], 4);
	s->launch_active = bit(d[6], 5);
	s->als_active = bit(d[6], 6);
	s->shift_light = bit(d[6], 7);
	return true;
}

static void decode_four_i16(const uint8_t* d, float* out, float factor) {
	for (int i = 0; i < 4; i++) {
		out[i] = i16_scaled(d, 2 * i, factor);
	}
}

bool klm_decode(klm_ecu_state_t* s, uint32_t base_id, uint32_t id, const uint8_t* d, uint8_t dlc, uint32_t now_ms) {
	if (id < base_id || id >= base_id + KLM_ECU_FRAME_COUNT) {
		return false;
	}
	if (dlc != 8) {
		return false;
	}

	const uint8_t offset = (uint8_t)(id - base_id);

	switch (offset) {
	case KLM_FAST:
		if (!decode_fast(s, id, d)) {
			return false;
		}
		break;

	case KLM_MIXTURE:
		s->lambda1 = u16_scaled(d, 0, 0.0001f);
		s->lambda2 = u16_scaled(d, 2, 0.0001f);
		s->lambda_target = u16_scaled(d, 4, 0.0001f);
		s->ign_timing_deg = i16_scaled(d, 6, 0.02f);
		break;

	case KLM_PRESSURES:
		s->oil_press_kpa = u16_scaled(d, 0, 0.1f);
		s->fuel_press_kpa = u16_scaled(d, 2, 0.1f);
		s->vbatt = u16_scaled(d, 4, 0.001f);
		s->boost_target_kpa = u16_scaled(d, 6, 0.1f);
		break;

	case KLM_STATUS:
		s->launch_armed = bit(d[0], 0);
		s->flat_shift = bit(d[0], 1);
		s->tc_enabled = bit(d[0], 2);
		s->tc_active = bit(d[0], 3);
		s->check_engine = bit(d[0], 4);
		s->fan1 = bit(d[0], 5);
		s->fan2 = bit(d[0], 6);
		s->fuel_pump = bit(d[0], 7);
		s->pit_limiter = bit(d[1], 0);
		s->table_switch = bit(d[1], 1);
		s->dfco = bit(d[1], 2);
		s->dash_link_ok = bit(d[1], 3);
		s->pit_level = d[2] & 0x0F;
		s->cruise_state = d[2] >> 4;
		s->tc_trim = (int8_t)d[3];
		s->fuel_cut_code = d[4];
		s->spark_cut_code = d[5];
		s->gear = (int8_t)d[6];
		s->bbox_echo = d[7] & 0x0F;
		s->bbox_refused = bit(d[7], 4);
		break;

	case KLM_FUNCTIONS: { /* v1.3 */
		const uint32_t states = d[0] | (d[1] << 8) | ((uint32_t)d[2] << 16) | ((uint32_t)d[3] << 24);
		for (int n = 0; n < KLM_FN_COUNT; n++) {
			s->fn_state[n] = (uint8_t)((states >> (2 * n)) & 3);
		}
		s->box_link_ok = bit(d[4], 1);
		s->fn_shift_light = bit(d[4], 2);
		s->fn_cut_active = bit(d[4], 3);
		s->box_bbox_echo = d[5];
		break;
	}

	case KLM_BUTTON_BOX: {
		const int16_t trim = (int16_t)(d[0] | (d[1] << 8));
		s->afr_trim = trim / 1000.0f;
		s->etb_map = d[2];
		s->blend_bits = d[3];
		s->can_toggles = (uint16_t)(d[4] | (d[5] << 8));
		s->can_keyboard = (uint16_t)(d[6] | (d[7] << 8));
		break;
	}

	case KLM_SPEED:
		s->speed_kph = u16_scaled(d, 0, 0.1f);
		s->cruise_target_kph = u16_scaled(d, 2, 0.1f);
		s->rev_limit_rpm = u16_scaled(d, 4, 1.0f);
		s->ethanol_pct = u8_scaled(d[6], 0.5f);
		s->fuel_level_pct = u8_scaled(d[7], 0.5f);
		break;

	case KLM_INJECTION: /* v1.2 */
		s->inj_pw_ms = u16_scaled(d, 0, 0.001f);
		s->inj_pw2_ms = u16_scaled(d, 2, 0.001f);
		s->inj_duty_pct = u8_scaled(d[4], 0.5f);
		s->inj_duty2_pct = u8_scaled(d[5], 0.5f);
		s->inj_timing_deg = i16_scaled(d, 6, 0.1f);
		break;

	case KLM_ALS:
		s->als_enabled = bit(d[0], 0);
		s->als_switch = bit(d[0], 1);
		/* bit 2 duplicates the fast frame's ALS-active flag */
		s->als_armed_idle = bit(d[0], 3);
		s->als_timed_out = bit(d[0], 4);
		s->als_time_left_s = u16_scaled(d, 1, 0.01f);
		s->als_cut_pct = i16_scaled(d, 3, 0.01f);
		s->als_timing_deg = i16_scaled(d, 5, 0.01f);
		break;

	case KLM_EGT_1_4:
		decode_four_i16(d, &s->egt_c[0], 0.1f);
		break;

	case KLM_EGT_5_8:
		decode_four_i16(d, &s->egt_c[4], 0.1f);
		break;

	case KLM_TEMP_A:
		decode_four_i16(d, &s->temp_c[KLM_T_CLT], 0.1f);
		break;

	case KLM_TEMP_B:
		decode_four_i16(d, &s->temp_c[KLM_T_AMBIENT], 0.1f);
		break;

	case KLM_TEMP_C:
		s->temp_c[KLM_T_TRANS] = i16_scaled(d, 0, 0.1f);
		s->temp_c[KLM_T_MCU] = i16_scaled(d, 2, 0.1f);
		break;

	case KLM_DTC: {
		const uint8_t page = d[0];
		if (page > 2) {
			return false;
		}
		s->dtc_count = d[1];
		for (int slot = 0; slot < 3; slot++) {
			s->dtc[page * 3 + slot] = rd_u16(d, 2 + 2 * slot);
		}
		break;
	}

	case KLM_IDENT:
		s->proto_major = d[0];
		s->proto_minor = d[1];
		s->fw_version = (uint32_t)d[2] | ((uint32_t)d[3] << 8) | ((uint32_t)d[4] << 16) | ((uint32_t)d[5] << 24);
		s->uptime_s = rd_u16(d, 6);
		break;

	default:
		return false;
	}

	s->last_rx_ms[offset] = now_ms;
	s->seen[offset] = true;
	s->rx_good++;
	return true;
}

bool klm_frame_fresh(const klm_ecu_state_t* s, uint8_t offset, uint32_t now_ms, uint32_t timeout_ms) {
	if (offset >= KLM_ECU_FRAME_COUNT || !s->seen[offset]) {
		return false;
	}
	return (uint32_t)(now_ms - s->last_rx_ms[offset]) <= timeout_ms;
}

bool klm_ecu_link_ok(const klm_ecu_state_t* s, uint32_t now_ms, uint32_t timeout_ms) {
	return klm_frame_fresh(s, KLM_FAST, now_ms, timeout_ms);
}

uint32_t klm_encode_command(klm_command_t* cmd, uint32_t base_id, uint8_t out[8]) {
	const uint32_t id = base_id + KLM_COMMAND;
	if (cmd->counter > 14) {
		cmd->counter = 0;
	}
	out[0] = cmd->buttons & 0xFF;
	out[1] = cmd->buttons >> 8;
	out[2] = (cmd->tc_preset <= 4 ? cmd->tc_preset : 0) | ((cmd->bbox_counter & 0x0F) << 4);
	out[3] = KLM_PROTOCOL_MAJOR;
	const uint16_t wire = cmd->bbox_valid ? (uint16_t)(cmd->bbox_cmd + 1) : 0;
	out[4] = wire & 0xFF;
	out[5] = wire >> 8;
	out[6] = cmd->counter & 0x0F;
	out[7] = klm_crc8(id, out);
	cmd->counter = (cmd->counter >= 14) ? 0 : cmd->counter + 1;
	return id;
}
