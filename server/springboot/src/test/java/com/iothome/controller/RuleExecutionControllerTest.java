package com.iothome.controller;

import com.iothome.common.GlobalExceptionHandler;
import com.iothome.dto.CloudRuleExecution;
import com.iothome.service.CloudFastApiClient;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.springframework.test.web.servlet.MockMvc;
import org.springframework.test.web.servlet.setup.MockMvcBuilders;

import java.util.List;
import java.util.Map;

import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.verifyNoInteractions;
import static org.mockito.Mockito.when;
import static org.springframework.test.web.servlet.request.MockMvcRequestBuilders.get;
import static org.springframework.test.web.servlet.result.MockMvcResultMatchers.jsonPath;
import static org.springframework.test.web.servlet.result.MockMvcResultMatchers.status;

/**
 * 规则执行只读代理契约测试。
 */
class RuleExecutionControllerTest {

    private MockMvc mockMvc;

    private CloudFastApiClient cloudClient;

    @BeforeEach
    void setUp() {
        cloudClient = mock(CloudFastApiClient.class);
        mockMvc = MockMvcBuilders
                .standaloneSetup(new RuleExecutionController(cloudClient))
                .setControllerAdvice(new GlobalExceptionHandler())
                .build();
    }

    private CloudRuleExecution sample() {
        CloudRuleExecution execution = new CloudRuleExecution();
        execution.setExecutionId("rexec-1");
        execution.setGatewayId("gw-001");
        execution.setRuleId("rule-1");
        execution.setStatus("failed");
        execution.setError("physical_confirmation_timeout");
        execution.setReceivedAt("2026-12-13T10:00:00");
        execution.setResults(List.of(Map.of("device_id", "gw-001-zb-2b6a")));
        return execution;
    }

    @Test
    void listForwardsFiltersToCloudAndWrapsResult() throws Exception {
        when(cloudClient.getRuleExecutions("gw-001", "rule-1", "failed", 0, 10))
                .thenReturn(List.of(sample()));

        mockMvc.perform(get("/api/rule-executions")
                        .param("gatewayId", "gw-001")
                        .param("ruleId", "rule-1")
                        .param("status", "failed")
                        .param("offset", "0")
                        .param("limit", "10"))
                .andExpect(status().isOk())
                .andExpect(jsonPath("$.code").value(0))
                .andExpect(jsonPath("$.data[0].executionId").value("rexec-1"))
                .andExpect(jsonPath("$.data[0].gatewayId").value("gw-001"))
                .andExpect(jsonPath("$.data[0].status").value("failed"));
    }

    @Test
    void detailForwardsExecutionId() throws Exception {
        when(cloudClient.getRuleExecution("rexec-1")).thenReturn(sample());

        mockMvc.perform(get("/api/rule-executions/rexec-1"))
                .andExpect(status().isOk())
                .andExpect(jsonPath("$.code").value(0))
                .andExpect(jsonPath("$.data.executionId").value("rexec-1"))
                .andExpect(jsonPath("$.data.error").value("physical_confirmation_timeout"));
    }

    @Test
    void rejectsUnknownStatusWithoutCallingCloud() throws Exception {
        mockMvc.perform(get("/api/rule-executions").param("status", "bogus"))
                .andExpect(status().isBadRequest())
                .andExpect(jsonPath("$.code").value(400))
                .andExpect(jsonPath("$.message").value(
                        "status 必须是 dispatched/partial/failed/confirmed"));

        verifyNoInteractions(cloudClient);
    }

    @Test
    void rejectsOutOfRangePagingWithoutCallingCloud() throws Exception {
        mockMvc.perform(get("/api/rule-executions").param("limit", "501"))
                .andExpect(status().isBadRequest())
                .andExpect(jsonPath("$.code").value(400));

        mockMvc.perform(get("/api/rule-executions").param("offset", "-1"))
                .andExpect(status().isBadRequest());

        verifyNoInteractions(cloudClient);
    }
}
