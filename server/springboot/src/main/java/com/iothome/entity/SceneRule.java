package com.iothome.entity;

import com.baomidou.mybatisplus.annotation.IdType;
import com.baomidou.mybatisplus.annotation.TableId;
import com.baomidou.mybatisplus.annotation.TableField;
import com.baomidou.mybatisplus.annotation.TableName;
import lombok.Data;

import java.time.LocalDateTime;

/**
 * 场景联动规则实体。
 */
@Data
@TableName("local_scene_rule")
public class SceneRule {
    @TableId(type = IdType.AUTO)
    private Long id;
    /** 规则名称 */
    private String name;
    /** 触发条件 JSON，如 {"metric":"lux","operator":"lt","threshold":50,"durationSec":10} */
    private String conditionJson;
    /** 执行动作 JSON，如 {"deviceId":"gw-001-zb-b","command":"on","payload":{}} */
    private String actionJson;
    /** 启用状态 */
    private Boolean enabled;
    /** 触发条件（展示用，不落库） */
    @TableField(exist = false)
    private String trigger;
    /** 执行动作（展示用，不落库） */
    @TableField(exist = false)
    private String action;
    private LocalDateTime createdAt;
}
