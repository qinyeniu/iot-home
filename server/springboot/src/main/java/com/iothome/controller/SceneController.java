package com.iothome.controller;

import com.baomidou.mybatisplus.core.conditions.query.LambdaQueryWrapper;
import com.iothome.dto.Result;
import com.iothome.entity.SceneRule;
import com.iothome.mapper.SceneRuleMapper;
import lombok.RequiredArgsConstructor;
import org.springframework.web.bind.annotation.*;

import java.time.LocalDateTime;
import java.util.List;

/**
 * 场景联动规则 API（本地业务，后续扩展定时扫描逻辑）。
 */
@RestController
@RequestMapping("/api/scenes")
@RequiredArgsConstructor
public class SceneController {

    private final SceneRuleMapper sceneRuleMapper;

    @GetMapping
    public Result<List<SceneRule>> list() {
        return Result.ok(sceneRuleMapper.selectList(
                new LambdaQueryWrapper<SceneRule>().orderByDesc(SceneRule::getCreatedAt)));
    }

    @PostMapping
    public Result<SceneRule> create(@RequestBody SceneRule rule) {
        rule.setCreatedAt(LocalDateTime.now());
        if (rule.getEnabled() == null) {
            rule.setEnabled(true);
        }
        sceneRuleMapper.insert(rule);
        return Result.ok(rule);
    }

    @PutMapping("/{id}")
    public Result<SceneRule> update(@PathVariable Long id, @RequestBody SceneRule rule) {
        rule.setId(id);
        sceneRuleMapper.updateById(rule);
        return Result.ok(rule);
    }

    @DeleteMapping("/{id}")
    public Result<Void> delete(@PathVariable Long id) {
        sceneRuleMapper.deleteById(id);
        return Result.ok(null);
    }
}
