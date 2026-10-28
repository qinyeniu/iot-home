package com.iothome.dto;

import com.fasterxml.jackson.annotation.JsonIgnoreProperties;
import lombok.Data;

/**
 * 云 FastAPI 遥测点。
 */
@Data
@JsonIgnoreProperties(ignoreUnknown = true)
public class CloudTelemetry {
    @com.fasterxml.jackson.annotation.JsonAlias("device_id")
    private String deviceId;
    private String metric;
    private Double value;
    private String ts;
}
