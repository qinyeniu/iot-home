package com.iothome.service;

import com.iothome.common.BusinessException;
import com.iothome.config.CloudFastApiProperties;
import com.iothome.dto.CloudCommand;
import com.iothome.dto.CloudDevice;
import com.iothome.dto.CloudRuleExecution;
import com.iothome.dto.CloudTelemetry;
import com.iothome.dto.CommandRequest;
import com.iothome.dto.CloudRule;
import lombok.extern.slf4j.Slf4j;
import org.springframework.core.ParameterizedTypeReference;
import org.springframework.http.HttpHeaders;
import org.springframework.http.MediaType;
import org.springframework.stereotype.Service;
import org.springframework.web.reactive.function.client.WebClient;
import reactor.core.publisher.Mono;

import java.time.Duration;
import java.util.Collections;
import java.util.List;
import java.util.Map;

/**
 * 云 FastAPI HTTP 客户端。
 * 负责：设备列表/详情、历史遥测、命令下发。
 * 所有请求携带 X-API-Key 认证头（若配置了 API Key）。
 */
@Slf4j
@Service
public class CloudFastApiClient {

    private final WebClient webClient;

    public CloudFastApiClient(CloudFastApiProperties props) {
        WebClient.Builder builder = WebClient.builder()
                .baseUrl(props.getBaseUrl())
                .defaultHeader(HttpHeaders.CONTENT_TYPE, MediaType.APPLICATION_JSON_VALUE);
        if (props.getApiKey() != null && !props.getApiKey().isEmpty()) {
            builder.defaultHeader("X-API-Key", props.getApiKey());
        }
        this.webClient = builder.build();
    }

    /**
     * 获取设备列表。
     */
    public List<CloudDevice> getDevices() {
        try {
            List<CloudDevice> devices = webClient.get()
                    .uri("/api/devices")
                    .retrieve()
                    .onStatus(status -> status.is4xxClientError() || status.is5xxServerError(),
                            resp -> resp.bodyToMono(String.class).flatMap(body -> {
                                log.error("云 API 设备列表失败: status={}, body={}", resp.statusCode(), body);
                                return Mono.error(BusinessException.badRequest("云 API 返回错误: " + body));
                            }))
                    .bodyToMono(new ParameterizedTypeReference<List<CloudDevice>>() {
                    })
                    .block(Duration.ofMillis(15000));
            return devices != null ? devices : Collections.emptyList();
        } catch (BusinessException e) {
            throw e;
        } catch (Exception e) {
            log.error("调用云 API 设备列表异常", e);
            throw BusinessException.badRequest("无法连接云 API: " + e.getMessage());
        }
    }

    /**
     * 获取设备详情。
     */
    public CloudDevice getDevice(String deviceId) {
        try {
            return webClient.get()
                    .uri("/api/devices/{id}", deviceId)
                    .retrieve()
                    .onStatus(status -> status.is4xxClientError() || status.is5xxServerError(),
                            resp -> resp.bodyToMono(String.class).flatMap(body -> {
                                log.error("云 API 设备详情失败: status={}, body={}", resp.statusCode(), body);
                                return Mono.error(BusinessException.badRequest("云 API 返回错误: " + body));
                            }))
                    .bodyToMono(CloudDevice.class)
                    .block(Duration.ofMillis(15000));
        } catch (BusinessException e) {
            throw e;
        } catch (Exception e) {
            log.error("调用云 API 设备详情异常", e);
            throw BusinessException.badRequest("无法连接云 API: " + e.getMessage());
        }
    }

    /**
     * 获取历史遥测数据。
     */
    public List<CloudTelemetry> getTelemetry(String deviceId, String metric, String from, String to) {
        try {
            Map<String, Object> params = new java.util.HashMap<>();
            params.put("metric", metric != null ? metric : "");
            if (from != null) params.put("from", from);
            if (to != null) params.put("to", to);
            // 过滤空参数
            params.entrySet().removeIf(e -> e.getValue() == null || e.getValue().toString().isEmpty());

            List<CloudTelemetry> list = webClient.get()
                    .uri(uriBuilder -> {
                        var b = uriBuilder.path("/api/devices/{deviceId}/telemetry");
                        if (params.get("metric") != null) {
                            b = b.queryParam("metric", params.get("metric"));
                        }
                        if (params.get("from") != null) {
                            b = b.queryParam("from", params.get("from"));
                        }
                        if (params.get("to") != null) {
                            b = b.queryParam("to", params.get("to"));
                        }
                        return b.build(deviceId);
                    })
                    .retrieve()
                    .onStatus(status -> status.is4xxClientError() || status.is5xxServerError(),
                            resp -> resp.bodyToMono(String.class).flatMap(body -> {
                                log.error("云 API 遥测失败: status={}, body={}", resp.statusCode(), body);
                                return Mono.error(BusinessException.badRequest("云 API 返回错误: " + body));
                            }))
                    .bodyToMono(new ParameterizedTypeReference<List<CloudTelemetry>>() {
                    })
                    .block(Duration.ofMillis(15000));
            return list != null ? list : Collections.emptyList();
        } catch (BusinessException e) {
            throw e;
        } catch (Exception e) {
            log.error("调用云 API 遥测异常", e);
            throw BusinessException.badRequest("无法连接云 API: " + e.getMessage());
        }
    }

    /**
     * 下发命令到设备。
     */
    public CloudCommand sendCommand(String deviceId, CommandRequest request) {
        try {
            return webClient.post()
                    .uri("/api/devices/{id}/commands", deviceId)
                    .bodyValue(Map.of(
                            "command", request.getCommand(),
                            "payload", request.getPayload() != null ? request.getPayload() : Map.of()
                    ))
                    .retrieve()
                    .onStatus(status -> status.is4xxClientError() || status.is5xxServerError(),
                            resp -> resp.bodyToMono(String.class).flatMap(body -> {
                                log.error("云 API 命令下发失败: status={}, body={}", resp.statusCode(), body);
                                return Mono.error(BusinessException.badRequest("云 API 返回错误: " + body));
                            }))
                    .bodyToMono(CloudCommand.class)
                    .block(Duration.ofMillis(15000));
        } catch (BusinessException e) {
            throw e;
        } catch (Exception e) {
            log.error("调用云 API 命令下发异常", e);
            throw BusinessException.badRequest("无法连接云 API: " + e.getMessage());
        }
    }
    /**
     * 获取规则列表（可指定网关过滤）。
     */
    public List<CloudRule> getRules(String gatewayId) {
        try {
            String uri = gatewayId != null && !gatewayId.isEmpty()
                    ? "/api/rules?gateway_id=" + gatewayId
                    : "/api/rules";
            List<CloudRule> rules = webClient.get()
                    .uri(uri)
                    .retrieve()
                    .onStatus(status -> status.is4xxClientError() || status.is5xxServerError(),
                            resp -> resp.bodyToMono(String.class).flatMap(body -> {
                                log.error("云 API 规则列表失败: status={}, body={}", resp.statusCode(), body);
                                return Mono.error(BusinessException.badRequest("云 API 返回错误: " + body));
                            }))
                    .bodyToMono(new ParameterizedTypeReference<List<CloudRule>>() {
                    })
                    .block(Duration.ofMillis(15000));
            return rules != null ? rules : Collections.emptyList();
        } catch (BusinessException e) {
            throw e;
        } catch (Exception e) {
            log.error("调用云 API 规则列表异常", e);
            throw BusinessException.badRequest("无法连接云 API: " + e.getMessage());
        }
    }

    /**
     * 创建规则并触发云侧 MQTT 下发（op=upsert）。
     */
    public CloudRule createRule(Map<String, Object> request) {
        try {
            return webClient.post()
                    .uri("/api/rules")
                    .bodyValue(request)
                    .retrieve()
                    .onStatus(status -> status.is4xxClientError() || status.is5xxServerError(),
                            resp -> resp.bodyToMono(String.class).flatMap(body -> {
                                log.error("云 API 创建规则失败: status={}, body={}", resp.statusCode(), body);
                                return Mono.error(BusinessException.badRequest("云 API 返回错误: " + body));
                            }))
                    .bodyToMono(CloudRule.class)
                    .block(Duration.ofMillis(15000));
        } catch (BusinessException e) {
            throw e;
        } catch (Exception e) {
            log.error("调用云 API 创建规则异常", e);
            throw BusinessException.badRequest("无法连接云 API: " + e.getMessage());
        }
    }

    /**
     * 更新规则（云侧 version+1）并触发 MQTT 下发。
     */
    public CloudRule updateRule(String ruleId, Map<String, Object> request) {
        try {
            return webClient.put()
                    .uri("/api/rules/{ruleId}", ruleId)
                    .bodyValue(request)
                    .retrieve()
                    .onStatus(status -> status.is4xxClientError() || status.is5xxServerError(),
                            resp -> resp.bodyToMono(String.class).flatMap(body -> {
                                log.error("云 API 更新规则失败: status={}, body={}", resp.statusCode(), body);
                                return Mono.error(BusinessException.badRequest("云 API 返回错误: " + body));
                            }))
                    .bodyToMono(CloudRule.class)
                    .block(Duration.ofMillis(15000));
        } catch (BusinessException e) {
            throw e;
        } catch (Exception e) {
            log.error("调用云 API 更新规则异常", e);
            throw BusinessException.badRequest("无法连接云 API: " + e.getMessage());
        }
    }

    /**
     * 删除规则（云侧软删除）并触发 MQTT 删除下发。
     */
    public CloudRule deleteRule(String ruleId) {
        try {
            return webClient.delete()
                    .uri("/api/rules/{ruleId}", ruleId)
                    .retrieve()
                    .onStatus(status -> status.is4xxClientError() || status.is5xxServerError(),
                            resp -> resp.bodyToMono(String.class).flatMap(body -> {
                                log.error("云 API 删除规则失败: status={}, body={}", resp.statusCode(), body);
                                return Mono.error(BusinessException.badRequest("云 API 返回错误: " + body));
                            }))
                    .bodyToMono(CloudRule.class)
                    .block(Duration.ofMillis(15000));
        } catch (BusinessException e) {
            throw e;
        } catch (Exception e) {
            log.error("调用云 API 删除规则异常", e);
            throw BusinessException.badRequest("无法连接云 API: " + e.getMessage());
        }
    }

    /**
     * 启用规则并触发 MQTT 下发（op=enable）。
     */
    public CloudRule enableRule(String ruleId) {
        try {
            return webClient.post()
                    .uri("/api/rules/{ruleId}/enable", ruleId)
                    .retrieve()
                    .onStatus(status -> status.is4xxClientError() || status.is5xxServerError(),
                            resp -> resp.bodyToMono(String.class).flatMap(body -> {
                                log.error("云 API 启用规则失败: status={}, body={}", resp.statusCode(), body);
                                return Mono.error(BusinessException.badRequest("云 API 返回错误: " + body));
                            }))
                    .bodyToMono(CloudRule.class)
                    .block(Duration.ofMillis(15000));
        } catch (BusinessException e) {
            throw e;
        } catch (Exception e) {
            log.error("调用云 API 启用规则异常", e);
            throw BusinessException.badRequest("无法连接云 API: " + e.getMessage());
        }
    }

    /**
     * 停用规则并触发 MQTT 下发（op=disable）。
     */
    public CloudRule disableRule(String ruleId) {
        try {
            return webClient.post()
                    .uri("/api/rules/{ruleId}/disable", ruleId)
                    .retrieve()
                    .onStatus(status -> status.is4xxClientError() || status.is5xxServerError(),
                            resp -> resp.bodyToMono(String.class).flatMap(body -> {
                                log.error("云 API 停用规则失败: status={}, body={}", resp.statusCode(), body);
                                return Mono.error(BusinessException.badRequest("云 API 返回错误: " + body));
                            }))
                    .bodyToMono(CloudRule.class)
                    .block(Duration.ofMillis(15000));
        } catch (BusinessException e) {
            throw e;
        } catch (Exception e) {
            log.error("调用云 API 停用规则异常", e);
            throw BusinessException.badRequest("无法连接云 API: " + e.getMessage());
        }
    }

    /**
     * 获取规则执行审计列表（只读）。
     */
    public List<CloudRuleExecution> getRuleExecutions(
            String gatewayId, String ruleId, String status, Integer offset, Integer limit) {
        try {
            List<CloudRuleExecution> executions = webClient.get()
                    .uri(uriBuilder -> {
                        var b = uriBuilder.path("/api/rule-executions");
                        if (gatewayId != null && !gatewayId.isEmpty()) {
                            b = b.queryParam("gateway_id", gatewayId);
                        }
                        if (ruleId != null && !ruleId.isEmpty()) {
                            b = b.queryParam("rule_id", ruleId);
                        }
                        if (status != null && !status.isEmpty()) {
                            b = b.queryParam("status", status);
                        }
                        if (offset != null) {
                            b = b.queryParam("offset", offset);
                        }
                        if (limit != null) {
                            b = b.queryParam("limit", limit);
                        }
                        return b.build();
                    })
                    .retrieve()
                    .onStatus(statusCode -> statusCode.is4xxClientError() || statusCode.is5xxServerError(),
                            resp -> resp.bodyToMono(String.class).flatMap(body -> {
                                log.error("云 API 规则执行列表失败: status={}, body={}", resp.statusCode(), body);
                                return Mono.error(BusinessException.badRequest("云 API 返回错误: " + body));
                            }))
                    .bodyToMono(new ParameterizedTypeReference<List<CloudRuleExecution>>() {
                    })
                    .block(Duration.ofMillis(15000));
            return executions != null ? executions : Collections.emptyList();
        } catch (BusinessException e) {
            throw e;
        } catch (Exception e) {
            log.error("调用云 API 规则执行列表异常", e);
            throw BusinessException.badRequest("无法连接云 API: " + e.getMessage());
        }
    }

    /**
     * 获取单条规则执行审计详情（只读）。
     */
    public CloudRuleExecution getRuleExecution(String executionId) {
        try {
            return webClient.get()
                    .uri("/api/rule-executions/{executionId}", executionId)
                    .retrieve()
                    .onStatus(status -> status.is4xxClientError() || status.is5xxServerError(),
                            resp -> resp.bodyToMono(String.class).flatMap(body -> {
                                log.error("云 API 规则执行详情失败: status={}, body={}", resp.statusCode(), body);
                                return Mono.error(BusinessException.badRequest("云 API 返回错误: " + body));
                            }))
                    .bodyToMono(CloudRuleExecution.class)
                    .block(Duration.ofMillis(15000));
        } catch (BusinessException e) {
            throw e;
        } catch (Exception e) {
            log.error("调用云 API 规则执行详情异常", e);
            throw BusinessException.badRequest("无法连接云 API: " + e.getMessage());
        }
    }
}

