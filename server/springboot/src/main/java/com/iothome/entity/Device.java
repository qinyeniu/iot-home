package com.iothome.entity;

import com.baomidou.mybatisplus.annotation.IdType;
import com.baomidou.mybatisplus.annotation.TableId;
import com.baomidou.mybatisplus.annotation.TableName;
import lombok.Data;

import java.time.LocalDateTime;

/**
 * 设备实体（本地镜像云设备，用于业务关联）。
 */
@Data
@TableName("local_device")
public class Device {
    @TableId(type = IdType.AUTO)
    private Long id;
    /** 云设备 ID，如 gw-001-zb-xxxx */
    private String deviceId;
    private String name;
    private String type;
    private String status;
    private LocalDateTime lastSeen;
    private LocalDateTime createdAt;
}
