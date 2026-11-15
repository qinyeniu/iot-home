#include "fake_rmt.h"

#include <string.h>

struct rmt_channel_t {
    int unused;
};

struct rmt_encoder_t {
    int unused;
};

static struct rmt_channel_t s_channel;
static struct rmt_encoder_t s_encoder;
static uint8_t s_payload[64];
static size_t s_payload_len;
static rmt_bytes_encoder_config_t s_encoder_cfg;
static uint32_t s_resolution_hz;
static uint32_t s_channel_count;
static uint32_t s_encoder_count;
static uint32_t s_enable_count;
static uint32_t s_disable_count;
static uint32_t s_del_channel_count;
static uint32_t s_del_encoder_count;
static uint32_t s_transmit_count;
static uint32_t s_wait_count;
static int s_channel_error;
static int s_encoder_error;
static int s_enable_error;
static int s_transmit_error;
static int s_wait_error;
static int s_disable_error;
static int s_del_channel_error;
static int s_del_encoder_error;

void fake_rmt_reset(void)
{
    memset(s_payload, 0, sizeof(s_payload));
    s_payload_len = 0;
    memset(&s_encoder_cfg, 0, sizeof(s_encoder_cfg));
    s_resolution_hz = 0;
    s_channel_count = 0;
    s_encoder_count = 0;
    s_enable_count = 0;
    s_disable_count = 0;
    s_del_channel_count = 0;
    s_del_encoder_count = 0;
    s_transmit_count = 0;
    s_wait_count = 0;
    s_channel_error = 0;
    s_encoder_error = 0;
    s_enable_error = 0;
    s_transmit_error = 0;
    s_wait_error = 0;
    s_disable_error = 0;
    s_del_channel_error = 0;
    s_del_encoder_error = 0;
}

void fake_rmt_set_channel_error(int error) { s_channel_error = error; }
void fake_rmt_set_encoder_error(int error) { s_encoder_error = error; }
void fake_rmt_set_enable_error(int error) { s_enable_error = error; }
void fake_rmt_set_transmit_error(int error) { s_transmit_error = error; }
void fake_rmt_set_wait_error(int error) { s_wait_error = error; }
void fake_rmt_set_disable_error(int error) { s_disable_error = error; }
void fake_rmt_set_del_channel_error(int error) { s_del_channel_error = error; }
void fake_rmt_set_del_encoder_error(int error) { s_del_encoder_error = error; }

uint32_t fake_rmt_channel_count(void) { return s_channel_count; }
uint32_t fake_rmt_encoder_count(void) { return s_encoder_count; }
uint32_t fake_rmt_enable_count(void) { return s_enable_count; }
uint32_t fake_rmt_disable_count(void) { return s_disable_count; }
uint32_t fake_rmt_del_channel_count(void) { return s_del_channel_count; }
uint32_t fake_rmt_del_encoder_count(void) { return s_del_encoder_count; }
uint32_t fake_rmt_transmit_count(void) { return s_transmit_count; }
uint32_t fake_rmt_wait_count(void) { return s_wait_count; }
uint32_t fake_rmt_last_resolution_hz(void) { return s_resolution_hz; }

const rmt_bytes_encoder_config_t *fake_rmt_last_encoder_config(void)
{
    return &s_encoder_cfg;
}

const uint8_t *fake_rmt_last_payload(void)
{
    return s_payload;
}

size_t fake_rmt_last_payload_len(void)
{
    return s_payload_len;
}

esp_err_t rmt_new_tx_channel(const rmt_tx_channel_config_t *config,
                             rmt_channel_handle_t *out)
{
    if (config == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_channel_error != 0) {
        return s_channel_error;
    }
    s_resolution_hz = config->resolution_hz;
    s_channel_count++;
    *out = &s_channel;
    return ESP_OK;
}

esp_err_t rmt_enable(rmt_channel_handle_t channel)
{
    if (channel == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_enable_error != 0) {
        return s_enable_error;
    }
    s_enable_count++;
    return ESP_OK;
}

esp_err_t rmt_disable(rmt_channel_handle_t channel)
{
    if (channel == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_disable_error != 0) {
        return s_disable_error;
    }
    s_disable_count++;
    return ESP_OK;
}

esp_err_t rmt_del_channel(rmt_channel_handle_t channel)
{
    if (channel == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_del_channel_error != 0) {
        return s_del_channel_error;
    }
    s_del_channel_count++;
    return ESP_OK;
}

esp_err_t rmt_new_bytes_encoder(const rmt_bytes_encoder_config_t *config,
                                rmt_encoder_handle_t *out)
{
    if (config == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_encoder_error != 0) {
        return s_encoder_error;
    }
    s_encoder_cfg = *config;
    s_encoder_count++;
    *out = &s_encoder;
    return ESP_OK;
}

esp_err_t rmt_del_encoder(rmt_encoder_handle_t encoder)
{
    if (encoder == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_del_encoder_error != 0) {
        return s_del_encoder_error;
    }
    s_del_encoder_count++;
    return ESP_OK;
}

esp_err_t rmt_transmit(rmt_channel_handle_t channel,
                       rmt_encoder_handle_t encoder,
                       const void *payload, size_t payload_bytes,
                       const rmt_transmit_config_t *config)
{
    (void)config;
    if (channel == NULL || encoder == NULL || payload == NULL ||
        payload_bytes > sizeof(s_payload)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_transmit_error != 0) {
        return s_transmit_error;
    }
    memcpy(s_payload, payload, payload_bytes);
    s_payload_len = payload_bytes;
    s_transmit_count++;
    return ESP_OK;
}

esp_err_t rmt_tx_wait_all_done(rmt_channel_handle_t channel, int timeout_ms)
{
    (void)timeout_ms;
    if (channel == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_wait_error != 0) {
        return s_wait_error;
    }
    s_wait_count++;
    return ESP_OK;
}
