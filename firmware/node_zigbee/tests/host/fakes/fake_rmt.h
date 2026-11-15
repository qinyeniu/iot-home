#pragma once

#include <stddef.h>
#include <stdint.h>

#include "driver/rmt_tx.h"

void fake_rmt_reset(void);
void fake_rmt_set_channel_error(int error);
void fake_rmt_set_encoder_error(int error);
void fake_rmt_set_enable_error(int error);
void fake_rmt_set_transmit_error(int error);
void fake_rmt_set_wait_error(int error);
void fake_rmt_set_disable_error(int error);
void fake_rmt_set_del_channel_error(int error);
void fake_rmt_set_del_encoder_error(int error);

uint32_t fake_rmt_channel_count(void);
uint32_t fake_rmt_encoder_count(void);
uint32_t fake_rmt_enable_count(void);
uint32_t fake_rmt_disable_count(void);
uint32_t fake_rmt_del_channel_count(void);
uint32_t fake_rmt_del_encoder_count(void);
uint32_t fake_rmt_transmit_count(void);
uint32_t fake_rmt_wait_count(void);
uint32_t fake_rmt_last_resolution_hz(void);
const rmt_bytes_encoder_config_t *fake_rmt_last_encoder_config(void);
const uint8_t *fake_rmt_last_payload(void);
size_t fake_rmt_last_payload_len(void);
