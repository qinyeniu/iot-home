package com.iothome.controller;

import com.iothome.dto.CloudCommand;
import com.iothome.dto.CloudDevice;
import com.iothome.dto.CloudTelemetry;
import com.iothome.dto.CommandRequest;
import com.iothome.dto.Result;
import com.iothome.service.CloudFastApiClient;
import jakarta.validation.Valid;
import lombok.RequiredArgsConstructor;
import org.springframework.format.annotation.DateTimeFormat;
import org.springframework.web.bind.annotation.*;

import java.time.LocalDateTime;
import java.util.List;

/**
 * 设备相关 API：设备列表、详情、历史遥测、命令下发。
 * 所有数据通过云 FastAPI 中转获取/下发。
 */
@RestController
@RequestMapping("/api/devices")
@RequiredArgsConstructor
public class DeviceController {

    private final CloudFastApiClient cloudClient;

    @GetMapping
    public Result<List<CloudDevice>> listDevices() {
        return Result.ok(cloudClient.getDevices());
    }

    @GetMapping("/{deviceId}")
    public Result<CloudDevice> getDevice(@PathVariable String deviceId) {
        return Result.ok(cloudClient.getDevice(deviceId));
    }

    @GetMapping("/{deviceId}/telemetry")
    public Result<List<CloudTelemetry>> getTelemetry(
            @PathVariable String deviceId,
            @RequestParam(required = false) String metric,
            @RequestParam(required = false) @DateTimeFormat(iso = DateTimeFormat.ISO.DATE_TIME) LocalDateTime from,
            @RequestParam(required = false) @DateTimeFormat(iso = DateTimeFormat.ISO.DATE_TIME) LocalDateTime to) {
        String fromStr = from != null ? from.toString() : null;
        String toStr = to != null ? to.toString() : null;
        return Result.ok(cloudClient.getTelemetry(deviceId, metric, fromStr, toStr));
    }

    @PostMapping("/{deviceId}/commands")
    public Result<CloudCommand> sendCommand(
            @PathVariable String deviceId,
            @Valid @RequestBody CommandRequest request) {
        return Result.ok(cloudClient.sendCommand(deviceId, request));
    }
}
