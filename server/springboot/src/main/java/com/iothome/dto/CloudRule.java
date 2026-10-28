package com.iothome.dto;

import com.fasterxml.jackson.annotation.JsonAlias;
import com.fasterxml.jackson.annotation.JsonIgnoreProperties;
import lombok.Data;

import java.util.List;
import java.util.Map;

/**
 * 云 FastAPI 规则对象（与 /api/rules 的 RuleResponse 对应）。
 */
@Data
@JsonIgnoreProperties(ignoreUnknown = true)
public class CloudRule {
    @JsonAlias("rule_id")
    private String ruleId;
    @JsonAlias("gateway_id")
    private String gatewayId;
    private String name;
    private Integer version;
    private Boolean enabled;
    private Integer priority;
    private String scope;
    private String target;
    private Map<String, Object> conditions;
    private List<Map<String, Object>> actions;
    @JsonAlias("created_at")
    private String createdAt;
    @JsonAlias("updated_at")
    private String updatedAt;
    @JsonAlias("mqtt_published")
    private Boolean mqttPublished;
    @JsonAlias("mqtt_op")
    private String mqttOp;
}
