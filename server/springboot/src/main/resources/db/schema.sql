-- IoT-Home 本地 Spring Boot 业务库表结构
-- 说明：云上 devices/metrics/commands 仍在 FastAPI 侧 MySQL，本地只存业务数据。
-- 生产 MySQL 请先创建数据库：CREATE DATABASE iot_home_local DEFAULT CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;

-- 本地用户表
CREATE TABLE IF NOT EXISTS local_user (
    id BIGINT AUTO_INCREMENT PRIMARY KEY,
    username VARCHAR(64) NOT NULL UNIQUE,
    password VARCHAR(128) NOT NULL,
    nickname VARCHAR(64) DEFAULT NULL,
    created_at DATETIME DEFAULT CURRENT_TIMESTAMP
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='本地用户表';

-- 本地设备镜像表（可选，用于业务关联；设备实时数据仍来自云 API）
CREATE TABLE IF NOT EXISTS local_device (
    id BIGINT AUTO_INCREMENT PRIMARY KEY,
    device_id VARCHAR(64) NOT NULL UNIQUE,
    name VARCHAR(128) NOT NULL,
    type VARCHAR(32) NOT NULL,
    status VARCHAR(16) DEFAULT 'unknown',
    last_seen DATETIME DEFAULT NULL,
    created_at DATETIME DEFAULT CURRENT_TIMESTAMP
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='本地设备镜像表';

-- 场景联动规则表
CREATE TABLE IF NOT EXISTS local_scene_rule (
    id BIGINT AUTO_INCREMENT PRIMARY KEY,
    name VARCHAR(128) NOT NULL,
    condition_json TEXT,
    action_json TEXT,
    enabled TINYINT(1) DEFAULT 1,
    created_at DATETIME DEFAULT CURRENT_TIMESTAMP
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='场景联动规则表';

-- 告警日志表
CREATE TABLE IF NOT EXISTS local_alert_log (
    id BIGINT AUTO_INCREMENT PRIMARY KEY,
    device_id VARCHAR(64) DEFAULT NULL,
    level VARCHAR(16) DEFAULT 'info',
    message VARCHAR(512) NOT NULL,
    acknowledged TINYINT(1) DEFAULT 0,
    created_at DATETIME DEFAULT CURRENT_TIMESTAMP
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='告警日志表';

-- 默认管理员（密码 admin123，后续应改）
INSERT INTO local_user (username, password, nickname) VALUES ('admin', 'admin123', '管理员')
    ON DUPLICATE KEY UPDATE username = username;

