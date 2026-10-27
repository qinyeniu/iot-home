package com.iothome.controller;

import com.baomidou.mybatisplus.core.conditions.query.LambdaQueryWrapper;
import com.iothome.common.BusinessException;
import com.iothome.dto.Result;
import com.iothome.entity.AlertLog;
import com.iothome.mapper.AlertLogMapper;
import lombok.RequiredArgsConstructor;
import org.springframework.web.bind.annotation.*;

import java.time.LocalDateTime;
import java.util.List;

/**
 * 告警日志 API（本地业务，后续接入场景触发）。
 */
@RestController
@RequestMapping("/api/alerts")
@RequiredArgsConstructor
public class AlertController {

    private final AlertLogMapper alertLogMapper;

    @GetMapping
    public Result<List<AlertLog>> list(
            @RequestParam(required = false) String level,
            @RequestParam(defaultValue = "100") int limit) {
        LambdaQueryWrapper<AlertLog> wrapper = new LambdaQueryWrapper<>();
        if (level != null && !level.isEmpty()) {
            wrapper.eq(AlertLog::getLevel, level);
        }
        wrapper.orderByDesc(AlertLog::getCreatedAt).last("limit " + Math.min(limit, 500));
        return Result.ok(alertLogMapper.selectList(wrapper));
    }

    @PostMapping
    public Result<AlertLog> create(@RequestBody AlertLog log) {
        log.setCreatedAt(LocalDateTime.now());
        alertLogMapper.insert(log);
        return Result.ok(log);
    }

    @PutMapping("/{id}/ack")
    public Result<AlertLog> ack(@PathVariable Long id) {
        AlertLog log = alertLogMapper.selectById(id);
        if (log == null) {
            throw BusinessException.notFound("告警不存在");
        }
        log.setAcknowledged(true);
        alertLogMapper.updateById(log);
        return Result.ok(log);
    }
}
