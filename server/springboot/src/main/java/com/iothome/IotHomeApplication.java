package com.iothome;

import org.mybatis.spring.annotation.MapperScan;
import org.springframework.boot.SpringApplication;
import org.springframework.boot.autoconfigure.SpringBootApplication;

@SpringBootApplication
@MapperScan("com.iothome.mapper")
public class IotHomeApplication {

    public static void main(String[] args) {
        SpringApplication.run(IotHomeApplication.class, args);
    }
}
