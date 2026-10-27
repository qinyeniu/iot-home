package com.iothome.config;

import lombok.Data;
import org.springframework.boot.context.properties.ConfigurationProperties;
import org.springframework.stereotype.Component;

/**
 * 云 FastAPI 连接配置。
 */
@Data
@Component
@ConfigurationProperties(prefix = "cloud.fastapi")
public class CloudFastApiProperties {
    /** 云 FastAPI 基础地址 */
    private String baseUrl = "http://8.163.110.27:8000";
    /** 云 FastAPI API Key（X-API-Key 请求头） */
    private String apiKey = "";
    private int connectTimeoutMs = 5000;
    private int readTimeoutMs = 15000;
}
