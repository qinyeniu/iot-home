#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 传感器驱动统一错误码。0 表示成功，便于与 esp_err_t 的成功值对齐。 */
typedef enum {
    IOT_SENSOR_OK = 0,
    IOT_SENSOR_ERR_INVALID_ARG,
    IOT_SENSOR_ERR_NOT_INITIALIZED,
    IOT_SENSOR_ERR_BUS,
    IOT_SENSOR_ERR_TIMEOUT,
    IOT_SENSOR_ERR_CRC,
    IOT_SENSOR_ERR_RANGE,
    IOT_SENSOR_ERR_CHIP_ID,
    IOT_SENSOR_ERR_NOT_READY,
    IOT_SENSOR_ERR_PROTOCOL,
    IOT_SENSOR_ERR_UNSUPPORTED,
    IOT_SENSOR_ERR_INTERNAL,
} iot_sensor_error_t;

/* 单次样本元数据：业务数据与有效性/时间戳/序号分离保存。 */
typedef struct {
    bool valid;
    uint32_t sequence;
    uint64_t timestamp_us;
    iot_sensor_error_t error;
} iot_sensor_sample_meta_t;

/*
 * 批量样本元数据 v1。
 *
 * 位序与 iot_sample_channel_t 一致；valid_mask 表示本轮哪些通道产出了
 * 有效样本，error_mask 表示哪些通道本轮失败。JSON 中的单位约定：
 * temp=C、hum=%、lux=lx、pressure=hPa、eco2=ppm、tvoc=ppb、距离=cm。
 */
#define IOT_SAMPLE_BATCH_CHANNEL_COUNT 6U

typedef enum {
    IOT_SAMPLE_CHANNEL_TEMP_HUM = 0,
    IOT_SAMPLE_CHANNEL_LUX,
    IOT_SAMPLE_CHANNEL_PRESSURE,
    IOT_SAMPLE_CHANNEL_AIR,
    IOT_SAMPLE_CHANNEL_IMU,
    IOT_SAMPLE_CHANNEL_RADAR,
} iot_sample_channel_t;

/* 驱动健康快照。所有字段由驱动在读写/恢复路径中维护。 */
typedef struct {
    bool initialized;
    bool online;
    iot_sensor_error_t last_error;
    uint32_t consecutive_failures;
    uint32_t read_ok;
    uint32_t read_fail;
    uint32_t invalid_samples;
    uint32_t recover_attempts;
    uint32_t recover_ok;
    uint32_t bus_errors;
    uint32_t timeout_errors;
    uint32_t crc_errors;
    uint32_t protocol_errors;
    uint64_t last_ok_us;
    uint64_t last_error_us;
    uint64_t last_sample_us;
} iot_driver_health_t;

typedef struct {
    uint32_t sequence;
    uint64_t timestamp_us;
    uint8_t valid_mask;
    uint8_t error_mask;
    iot_sensor_error_t channel_error[IOT_SAMPLE_BATCH_CHANNEL_COUNT];
} iot_sample_batch_meta_t;

void iot_sensor_health_reset(iot_driver_health_t *health);
void iot_sensor_health_mark_initialized(iot_driver_health_t *health);
void iot_sensor_health_mark_deinitialized(iot_driver_health_t *health);
void iot_sensor_health_on_success(iot_driver_health_t *health, uint64_t now_us,
                                  bool sample_valid);

/*
 * 输出一行紧凑健康状态：
 *   name=online/last_error/consecutive_failures/read_ok/read_fail/
 *        invalid_samples/recover_attempts
 * 例：aht21=1/0/0/120/2/1/3
 *
 * 缓冲区不足或参数非法时把 out 写成空字符串并返回 false。
 */
bool iot_driver_health_format_line(const char *name,
                                   const iot_driver_health_t *health,
                                   char *out, size_t cap);
void iot_sensor_health_on_failure(iot_driver_health_t *health,
                                  iot_sensor_error_t error, uint64_t now_us);
void iot_sensor_health_on_recover_attempt(iot_driver_health_t *health);
void iot_sensor_health_on_recover_result(iot_driver_health_t *health,
                                         bool success, uint64_t now_us);

void iot_sensor_sample_meta_init(iot_sensor_sample_meta_t *meta,
                                 uint32_t sequence, uint64_t timestamp_us);
void iot_sensor_sample_meta_set_valid(iot_sensor_sample_meta_t *meta);
void iot_sensor_sample_meta_set_error(iot_sensor_sample_meta_t *meta,
                                      iot_sensor_error_t error);

void iot_sample_batch_meta_init(iot_sample_batch_meta_t *meta,
                                uint32_t sequence, uint64_t timestamp_us);

/*
 * 记录一个通道。valid=true 时清除该通道错误并置有效位；valid=false 时
 * 清除有效位并按 error 置错误位。通道越界或 meta 为 NULL 时不做修改。
 */
void iot_sample_batch_meta_set_channel(iot_sample_batch_meta_t *meta,
                                       iot_sample_channel_t channel,
                                       bool valid,
                                       iot_sensor_error_t error);

/*
 * 从驱动健康快照记录通道。valid=true 一律记为 OK；valid=false 时优先
 * 使用 health->last_error，health 缺失或仍为 OK 时回退到 NOT_INITIALIZED
 * 或 NOT_READY。
 */
void iot_sample_batch_meta_set_channel_from_health(
    iot_sample_batch_meta_t *meta, iot_sample_channel_t channel, bool valid,
    const iot_driver_health_t *health);

/*
 * 输出样本元数据对象 {"v":1,...}，供节点 META 日志或后续 ZCL 透传使用。
 * 输出缓冲区不足时写空字符串并返回 false；meta 或 out 为 NULL 时返回
 * false。失败不会产生截断的 JSON。
 */
bool iot_sample_batch_meta_format_json(const iot_sample_batch_meta_t *meta,
                                       char *out, size_t out_size);

/*
 * 样本元数据二进制帧 v1，用于 ZCL 自定义集群透传。
 *
 * 定长布局（小端）：
 *   [0]     版本 = IOT_SAMPLE_FRAME_VERSION
 *   [1]     valid_mask
 *   [2]     error_mask
 *   [3..6]  sequence (u32)
 *   [7..10] timestamp_ms (u32，由 timestamp_us/1000 截断得到)
 *   [11..16] 各通道错误码，顺序同 iot_sample_channel_t
 *   [17..18] CRC16-CCITT-FALSE，覆盖 [0..16]
 *
 * 编码拒绝内部状态不一致的 meta（有效位与错误位重叠、保留位、错误码越界、
 * 错误掩码与通道错误码不匹配），失败时清零输出，不发送半帧。
 */
#define IOT_SAMPLE_FRAME_VERSION 1U
#define IOT_SAMPLE_FRAME_SIZE 19U

bool iot_sample_frame_encode(const iot_sample_batch_meta_t *meta,
                             uint8_t *out, size_t out_size);

/*
 * 严格解析定长帧：长度必须恰好等于 IOT_SAMPLE_FRAME_SIZE，版本、掩码、
 * 通道错误码和 CRC 全部校验通过才写入 out；任何失败都清零 out 并返回
 * false，避免上层把损坏数据当有效样本。
 */
bool iot_sample_frame_decode(const uint8_t *frame, size_t frame_size,
                             iot_sample_batch_meta_t *out);

/*
 * 定长帧的三段表示，便于映射到 ZCL 的 U64/U64/U24 属性：
 *   word[0] = 帧字节 [0..7]
 *   word[1] = 帧字节 [8..15]
 *   tail    = 帧字节 [16..18]，只用低 24 位
 *
 * 转换按小端解释字节，与 ZCL 数值属性的线格式一致。网关可用
 * iot_sample_frame_from_parts() 重组后交给 iot_sample_frame_decode()。
 * from_parts 拒绝 tail 超出 24 位，失败时清零输出。
 */
typedef struct {
    uint64_t word[2];
    uint32_t tail;
} iot_sample_frame_parts_t;

void iot_sample_frame_to_parts(const uint8_t *frame,
                               iot_sample_frame_parts_t *parts);
bool iot_sample_frame_from_parts(const iot_sample_frame_parts_t *parts,
                                 uint8_t *out, size_t out_size);

/*
 * 三段属性聚合器：网关按到达顺序累积 U64/U64/U24，重复属性覆盖旧值。
 * 只有三段都到齐才 complete；单段长度错误、part 越界或参数非法返回
 * false 且不置位，避免错误长度污染已收到的段。
 */
#define IOT_SAMPLE_FRAME_SEEN_ALL 0x07U

typedef struct {
    uint8_t seen_mask;
    iot_sample_frame_parts_t parts;
} iot_sample_frame_accum_t;

void iot_sample_frame_accum_reset(iot_sample_frame_accum_t *accum);
bool iot_sample_frame_accum_add(iot_sample_frame_accum_t *accum, uint8_t part,
                                const uint8_t *data, size_t len);
bool iot_sample_frame_accum_complete(const iot_sample_frame_accum_t *accum);

const char *iot_sensor_error_to_string(iot_sensor_error_t error);

#ifdef __cplusplus
}
#endif
