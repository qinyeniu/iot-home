package com.iothome.controller;

import com.iothome.dto.CloudRuleExecution;
import com.iothome.dto.Result;
import com.iothome.service.CloudFastApiClient;
import lombok.RequiredArgsConstructor;
import org.springframework.web.bind.annotation.*;

import java.util.List;

/**
 * 规则执行审计 API（云 FastAPI 只读代理）。
 *
 * <p>只转发查询请求，不提供任何写操作；执行记录的唯一来源是云侧。</p>
 */
@RestController
@RequestMapping("/api/rule-executions")
@RequiredArgsConstructor
public class RuleExecutionController {

    private final CloudFastApiClient cloudClient;

    @GetMapping
    public Result<List<CloudRuleExecution>> list(
            @RequestParam(required = false) String gatewayId,
            @RequestParam(required = false) String ruleId,
            @RequestParam(required = false) String status,
            @RequestParam(required = false) Integer offset,
            @RequestParam(required = false) Integer limit) {
        return Result.ok(cloudClient.getRuleExecutions(gatewayId, ruleId, status, offset, limit));
    }

    @GetMapping("/{executionId}")
    public Result<CloudRuleExecution> detail(@PathVariable String executionId) {
        return Result.ok(cloudClient.getRuleExecution(executionId));
    }
}
