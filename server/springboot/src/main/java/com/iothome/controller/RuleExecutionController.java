package com.iothome.controller;

import com.iothome.common.BusinessException;
import com.iothome.dto.CloudRuleExecution;
import com.iothome.dto.Result;
import com.iothome.service.CloudFastApiClient;
import lombok.RequiredArgsConstructor;
import org.springframework.web.bind.annotation.*;

import java.util.List;
import java.util.Set;

/**
 * 规则执行审计 API（云 FastAPI 只读代理）。
 *
 * <p>只转发查询请求，不提供任何写操作；执行记录的唯一来源是云侧。</p>
 */
@RestController
@RequestMapping("/api/rule-executions")
@RequiredArgsConstructor
public class RuleExecutionController {

    private static final Set<String> EXECUTION_STATUSES =
            Set.of("dispatched", "partial", "failed", "confirmed");

    private final CloudFastApiClient cloudClient;

    @GetMapping
    public Result<List<CloudRuleExecution>> list(
            @RequestParam(required = false) String gatewayId,
            @RequestParam(required = false) String ruleId,
            @RequestParam(required = false) String status,
            @RequestParam(required = false) Integer offset,
            @RequestParam(required = false) Integer limit) {
        validateFilters(status, offset, limit);
        return Result.ok(cloudClient.getRuleExecutions(gatewayId, ruleId, status, offset, limit));
    }

    @GetMapping("/{executionId}")
    public Result<CloudRuleExecution> detail(@PathVariable String executionId) {
        return Result.ok(cloudClient.getRuleExecution(executionId));
    }

    private void validateFilters(String status, Integer offset, Integer limit) {
        if (status != null && !status.isEmpty() && !EXECUTION_STATUSES.contains(status)) {
            throw BusinessException.badRequest(
                    "status 必须是 dispatched/partial/failed/confirmed");
        }
        if (offset != null && offset < 0) {
            throw BusinessException.badRequest("offset 不能小于 0");
        }
        if (limit != null && (limit < 1 || limit > 500)) {
            throw BusinessException.badRequest("limit 必须在 1..500");
        }
    }
}
