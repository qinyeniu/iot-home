package com.iothome.dto;

import com.fasterxml.jackson.annotation.JsonIgnoreProperties;
import lombok.Data;

import java.util.List;
import java.util.Map;

/**
 * 云 FastAPI 返回的设备对象。
 */
@Data
@JsonIgnoreProperties(ignoreUnknown = true)
public class CloudDevice {
    private String id;
    private String name;
    private String type;
    @com.fasterxml.jackson.annotation.JsonAlias("parent_id")
    private String parentId;
    private String status;
    private String lastSeen;
    private String createdAt;
    private Map<String, Object> capabilities;
    private List<String> sensors;
    private Boolean switchCapability;
}
