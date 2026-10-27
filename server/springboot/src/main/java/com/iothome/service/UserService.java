package com.iothome.service;

import com.baomidou.mybatisplus.core.conditions.query.LambdaQueryWrapper;
import com.iothome.common.BusinessException;
import com.iothome.entity.User;
import com.iothome.mapper.UserMapper;
import com.iothome.security.JwtUtil;
import lombok.RequiredArgsConstructor;
import org.springframework.stereotype.Service;

/**
 * 用户认证服务：登录校验 + JWT 签发。
 */
@Service
@RequiredArgsConstructor
public class UserService {

    private final UserMapper userMapper;
    private final JwtUtil jwtUtil;

    public String login(String username, String password) {
        User user = userMapper.selectOne(
                new LambdaQueryWrapper<User>()
                        .eq(User::getUsername, username)
                        .last("limit 1")
        );
        if (user == null || !user.getPassword().equals(password)) {
            throw BusinessException.unauthorized("用户名或密码错误");
        }
        return jwtUtil.generateToken(username);
    }
}
