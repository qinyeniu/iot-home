package com.iothome.entity;

import com.baomidou.mybatisplus.annotation.IdType;
import com.baomidou.mybatisplus.annotation.TableId;
import com.baomidou.mybatisplus.annotation.TableName;
import lombok.Data;

import java.time.LocalDateTime;

/**
 * 告警日志实体。
 */
@Data
@TableName("local_alert_log")
public class AlertLog {
    @TableId(type = IdType.AUTO)
    private Long id;
    /** 关联设备 ID */
    private String deviceId;
    /** 告警级别：info/warn/critical */
    private String level;
    /** 告警内容 */
    private String message;
    /** 是否已确认 */
    private Boolean acknowledged;
    private LocalDateTime createdAt;
}
