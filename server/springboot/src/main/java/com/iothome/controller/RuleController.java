package com.iothome.controller;

import com.iothome.dto.CloudRule;
import com.iothome.dto.Result;
import com.iothome.service.CloudFastApiClient;
import lombok.RequiredArgsConstructor;
import org.springframework.web.bind.annotation.*;

import java.util.List;
import java.util.Map;

/**
 * 规则配置 API（云 FastAPI 代理）。
 *
 * <p>职责：上位机规则 CRUD 请求转发到云 /api/rules，
 * 云侧负责唯一持久化，并触发 MQTT {@code rule/set}（QoS1, retained）下发给网关执行。</p>
 */
@RestController
@RequestMapping("/api/rules")
@RequiredArgsConstructor
public class RuleController {

    private final CloudFastApiClient cloudClient;

    @GetMapping
    public Result<List<CloudRule>> list(
            @RequestParam(required = false) String gatewayId) {
        return Result.ok(cloudClient.getRules(gatewayId));
    }

    @PostMapping
    public Result<CloudRule> create(@RequestBody Map<String, Object> request) {
        return Result.ok(cloudClient.createRule(request));
    }

    @PutMapping("/{ruleId}")
    public Result<CloudRule> update(
            @PathVariable String ruleId,
            @RequestBody Map<String, Object> request) {
        return Result.ok(cloudClient.updateRule(ruleId, request));
    }

    @DeleteMapping("/{ruleId}")
    public Result<CloudRule> delete(@PathVariable String ruleId) {
        return Result.ok(cloudClient.deleteRule(ruleId));
    }

    @PostMapping("/{ruleId}/enable")
    public Result<CloudRule> enable(@PathVariable String ruleId) {
        return Result.ok(cloudClient.enableRule(ruleId));
    }

    @PostMapping("/{ruleId}/disable")
    public Result<CloudRule> disable(@PathVariable String ruleId) {
        return Result.ok(cloudClient.disableRule(ruleId));
    }
}
