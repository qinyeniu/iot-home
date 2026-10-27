package com.iothome;

import org.junit.jupiter.api.Test;
import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.test.context.ActiveProfiles;

@SpringBootTest
@ActiveProfiles("test")
class IotHomeApplicationTests {

    @Test
    void contextLoads() {
        // 验证 Spring 上下文能加载（H2 内存库）
    }
}
