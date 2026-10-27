package com.iothome.controller;

import com.iothome.dto.LoginRequest;
import com.iothome.dto.LoginResponse;
import com.iothome.dto.Result;
import com.iothome.service.UserService;
import jakarta.validation.Valid;
import lombok.RequiredArgsConstructor;
import org.springframework.web.bind.annotation.*;

/**
 * 认证 API：登录获取 JWT。
 */
@RestController
@RequestMapping("/api/auth")
@RequiredArgsConstructor
public class AuthController {

    private final UserService userService;

    @PostMapping("/login")
    public Result<LoginResponse> login(@Valid @RequestBody LoginRequest request) {
        String token = userService.login(request.getUsername(), request.getPassword());
        return Result.ok(new LoginResponse(token, "Bearer", request.getUsername()));
    }
}
