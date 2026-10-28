package com.iothome.dto;

import com.fasterxml.jackson.annotation.JsonIgnoreProperties;
import lombok.Data;

import java.util.Map;

/**
 * 云 FastAPI 命令响应。
 */
@Data
@JsonIgnoreProperties(ignoreUnknown = true)
public class CloudCommand {
    private Long id;
    @com.fasterxml.jackson.annotation.JsonAlias("device_id")
    private String deviceId;
    private String command;
    private Map<String, Object> payload;
    private String status;
    private String createdAt;
    private String sentAt;
    private String acknowledgedAt;
}

