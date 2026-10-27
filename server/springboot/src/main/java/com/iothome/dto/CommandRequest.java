package com.iothome.dto;

import jakarta.validation.constraints.NotBlank;
import lombok.Data;

import java.util.Map;

/**
 * 命令下发请求（透传给云 FastAPI）。
 */
@Data
public class CommandRequest {
    @NotBlank(message = "命令名不能为空")
    private String command;
    private Map<String, Object> payload;
}
