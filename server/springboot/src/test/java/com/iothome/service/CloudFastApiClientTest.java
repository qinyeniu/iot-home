package com.iothome.service;

import com.iothome.config.CloudFastApiProperties;
import com.iothome.dto.CloudRuleExecution;
import com.sun.net.httpserver.HttpServer;
import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;

import java.io.IOException;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.nio.charset.StandardCharsets;
import java.util.List;
import java.util.concurrent.atomic.AtomicReference;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNull;
import static org.junit.jupiter.api.Assertions.assertTrue;

/**
 * 云客户端规则执行接口的 HTTP 线协议测试。
 */
class CloudFastApiClientTest {

    private static final String LIST_BODY = """
            [{"execution_id":"rexec-1","gateway_id":"gw-001","rule_id":"rule-1",
              "rule_version":3,"trigger_device":"gw-001-zb-2b6a",
              "status":"partial","error":null,"gw_uptime_ms":123456,
              "event_ts":"2026-12-13T10:00:00",
              "received_at":"2026-12-13T10:00:01","confirmed_at":null,
              "actions":[],"results":[{"accepted":true}]}]
            """;

    private static final String DETAIL_BODY = """
            {"execution_id":"rexec-1","gateway_id":"gw-001","rule_id":"rule-1",
             "status":"failed","error":"physical_confirmation_timeout",
             "received_at":"2026-12-13T10:00:01"}
            """;

    private HttpServer server;
    private CloudFastApiClient client;
    private final AtomicReference<String> path = new AtomicReference<>();
    private final AtomicReference<String> query = new AtomicReference<>();
    private final AtomicReference<String> apiKey = new AtomicReference<>();

    @BeforeEach
    void setUp() throws IOException {
        server = HttpServer.create(new InetSocketAddress("127.0.0.1", 0), 0);
        server.createContext("/api/rule-executions", exchange -> {
            path.set(exchange.getRequestURI().getPath());
            query.set(exchange.getRequestURI().getRawQuery());
            apiKey.set(exchange.getRequestHeaders().getFirst("X-API-Key"));
            String body = "/api/rule-executions".equals(exchange.getRequestURI().getPath())
                    ? LIST_BODY
                    : DETAIL_BODY;
            byte[] bytes = body.getBytes(StandardCharsets.UTF_8);
            exchange.getResponseHeaders().add("Content-Type", "application/json");
            exchange.sendResponseHeaders(200, bytes.length);
            try (OutputStream out = exchange.getResponseBody()) {
                out.write(bytes);
            }
        });
        server.start();

        CloudFastApiProperties props = new CloudFastApiProperties();
        props.setBaseUrl("http://127.0.0.1:" + server.getAddress().getPort());
        props.setApiKey("test-key");
        client = new CloudFastApiClient(props);
    }

    @AfterEach
    void tearDown() {
        server.stop(0);
    }

    @Test
    void listSendsSnakeCaseQueryAndParsesResponse() {
        List<CloudRuleExecution> executions =
                client.getRuleExecutions("gw-001", "rule-1", "failed", 0, 10);

        assertEquals("/api/rule-executions", path.get());
        assertTrue(query.get().contains("gateway_id=gw-001"));
        assertTrue(query.get().contains("rule_id=rule-1"));
        assertTrue(query.get().contains("status=failed"));
        assertTrue(query.get().contains("offset=0"));
        assertTrue(query.get().contains("limit=10"));
        assertEquals("test-key", apiKey.get());

        assertEquals(1, executions.size());
        CloudRuleExecution execution = executions.get(0);
        assertEquals("rexec-1", execution.getExecutionId());
        assertEquals("gw-001", execution.getGatewayId());
        assertEquals(3, execution.getRuleVersion());
        assertEquals("gw-001-zb-2b6a", execution.getTriggerDevice());
        assertEquals(123456L, execution.getGwUptimeMs());
        assertNull(execution.getConfirmedAt());
    }

    @Test
    void detailUsesExecutionIdPathAndParsesError() {
        CloudRuleExecution execution = client.getRuleExecution("rexec-1");

        assertEquals("/api/rule-executions/rexec-1", path.get());
        assertNull(query.get());
        assertEquals("failed", execution.getStatus());
        assertEquals("physical_confirmation_timeout", execution.getError());
    }
}
