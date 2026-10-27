package com.iothome.dto;

import com.fasterxml.jackson.annotation.JsonIgnoreProperties;
import lombok.Data;

/**
 * 云 FastAPI 遥测点。
 */
@Data
@JsonIgnoreProperties(ignoreUnknown = true)
public class CloudTelemetry {
    private String deviceId;
    private String metric;
    private Double value;
    private String ts;
}
