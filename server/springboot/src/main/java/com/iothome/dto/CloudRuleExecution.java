package com.iothome.dto;

import com.fasterxml.jackson.annotation.JsonAlias;
import com.fasterxml.jackson.annotation.JsonIgnoreProperties;
import lombok.Data;

import java.util.List;
import java.util.Map;

/**
 * 云 FastAPI 规则执行审计对象（与 /api/rule-executions 响应对应）。
 */
@Data
@JsonIgnoreProperties(ignoreUnknown = true)
public class CloudRuleExecution {
    @JsonAlias("execution_id")
    private String executionId;
    @JsonAlias("gateway_id")
    private String gatewayId;
    @JsonAlias("rule_id")
    private String ruleId;
    @JsonAlias("rule_version")
    private Integer ruleVersion;
    @JsonAlias("trigger_device")
    private String triggerDevice;
    @JsonAlias("trigger_snapshot")
    private Map<String, Object> triggerSnapshot;
    @JsonAlias("trigger_condition")
    private Map<String, Object> triggerCondition;
    private List<Map<String, Object>> actions;
    private List<Map<String, Object>> results;
    private String status;
    private String error;
    @JsonAlias("gw_uptime_ms")
    private Long gwUptimeMs;
    @JsonAlias("event_ts")
    private String eventTs;
    @JsonAlias("received_at")
    private String receivedAt;
    @JsonAlias("confirmed_at")
    private String confirmedAt;
}
