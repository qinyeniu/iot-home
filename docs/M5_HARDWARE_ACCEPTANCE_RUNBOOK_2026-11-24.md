# M5 硬件验收运行手册（2026-11-24）

适用工具：`tools/m5_acceptance_serial.py`

本工具只读串口并记录证据，不烧录、不擦 NVS/Zigbee、不修改 Wi-Fi。
打开 ESP32 USB-Serial/JTAG 串口本身可能触发一次复位；不要在长测或
其他串口监视器同时运行时使用。

## 1. 前置检查

1. 确认节点 A 已烧录当前固件，且 `CONFIG_NODE_A_DEBUG_MODE=y`；
2. 按 MAC 和串口内容确认端口，不要只凭 COM 号猜测；
3. 关闭其它串口监视器、logger、`idf.py monitor`；
4. 需要舵机时先接外部 5V 并共地；本工具不控制舵机；
5. 先运行无硬件自检：

```powershell
python tools/m5_acceptance_serial.py selftest
```

预期输出：`SELFTEST PASSED (24 checks)`。

## 2. 冷启动 5 次

```powershell
python tools/m5_acceptance_serial.py cold-start --port COM5 --cycles 5
```

流程：

1. 工具提示后，拔掉节点电源（USB）；工具会轮询串口，确认端口真正消失；
2. 看到“已确认断电”后，等待 2 秒再把 USB 插回；
3. 工具等待 `ESP-ROM:esp32c6` 或 `app_init: Project name:` 启动标记；
4. 继续等待六个驱动初始化完成：AHT21、BH1750、BMP280、ENS160、
   MPU6500、LD2410C 各出现一条 ready/setup OK 日志；
5. 单轮通过后自动进入下一轮。

注意：打开 USB-Serial/JTAG 串口本身可能触发一次复位。工具必须先看到
端口消失，才能把后面的启动标记算作真正的冷启动；如果端口一直存在，
该轮直接判 FAIL，避免把串口复位伪装成冷启动。

冷启动只判定“六个驱动是否初始化成功”，不等待 180 秒采样周期和
ENS160 预热。ENS160 预热、雷达首帧和样本有效性由 24 h 长测与断线/
重插验收覆盖，避免每轮白等 3–5 分钟。

判定：

- PASS：看到启动标记 + 六个驱动初始化完成，且窗口内无 panic、断言、看门狗、
  Brownout；
- FAIL：启动标记缺失、驱动初始化超时或检测到故障标记；
- 默认第一次 FAIL 即停止，便于保留现场；需要跑满 5 轮可加
  `--keep-going`。

预计时长：每轮约 10–20 秒（驱动初始化在启动后约 6 秒完成），
5 轮约 2–5 分钟。

输出：

- `backups/m5-cold-start-日期时间/serial.log`
- `backups/m5-cold-start-日期时间/cold-start.json`
- `backups/m5-cold-start-日期时间/cold-start.md`

## 3. 单传感器断线/重插 2 次

一次只测一个传感器：

```powershell
python tools/m5_acceptance_serial.py sensor-replug --port COM5 `
  --sensor aht21 --cycles 2
```

可选传感器：

| 参数 | 器件 |
|---|---|
| `aht21` | AHT20/AHT21 |
| `bh1750` | BH1750 |
| `bmp280` | BMP280 |
| `mpu` | MPU6500/MPU6050 |
| `ens160` | ENS160 |
| `radar` | LD2410C |

流程：

1. 工具先等待一次 `HEALTH` 基线，记录该传感器的 `read_ok`；
2. 按提示拔下传感器，保持默认 190 秒；
3. 按提示插回，工具开始计时；
4. 等待该传感器的恢复日志，或 `HEALTH` 中 `online=1` 且
   `read_ok` 超过基线。

为什么默认断开 190 秒：

- 节点 A 的 I2C 采样周期是 180 秒（`SENSOR_INTERVAL_MS=180000`）；
- 断开时间必须覆盖至少一个采样周期，否则可能根本没触发故障，
  测试会变成假通过。

判定：

- PASS：恢复日志/健康行在 `--recovery-timeout` 内出现，且无 panic；
- FAIL：恢复超时或检测到 panic/复位/看门狗/Brownout；
- 默认第一次 FAIL 即停止；需要跑满 2 轮可加 `--keep-going`。

预计时长：

- 每轮基线 + 190 秒断开 + 恢复约 4–5 分钟；
- 2 轮约 8–10 分钟/传感器；
- 六个传感器全部做完约 1 小时。

输出：

- `backups/m5-replug-<sensor>-日期时间/serial.log`
- `backups/m5-replug-<sensor>-日期时间/replug-<sensor>.json`
- `backups/m5-replug-<sensor>-日期时间/replug-<sensor>.md`

### 3.1 I2C 总线级断线/重插 2 次（一次验证五个 I2C 传感器）

节点 A 的 I2C 模块有并联也有级联，单拔一个可能切断多个下游器件。
这种情况下用总线级断线作为等效故障注入，一次验证五个 I2C 传感器：

```powershell
python tools/m5_acceptance_serial.py bus-replug --port COM5 --cycles 2
```

覆盖范围：`aht21`、`bh1750`、`bmp280`、`ens160`、`mpu`。

**LD2410C 不在本项内**：雷达走 UART，不受 I2C 总线影响，必须单独执行：

```powershell
python tools/m5_acceptance_serial.py sensor-replug --port COM5 `
  --sensor radar --cycles 2
```

操作要求：

1. 保持节点 USB 供电，**只拔 I2C 总线 `SDA=IO2` 即可**，`SCL=IO3`
   可以不动；不要拔 VCC/GND，否则会变成掉电重启而不是热断线；
2. 拔下后按 Enter，保持默认 190 秒，让至少一个采样周期触发离线；
3. 插回 IO2（SDA）后按 Enter，工具等待五个传感器全部恢复。

判定：

- PASS：五个 I2C 传感器都出现恢复日志，或 `HEALTH` 中 `online=1`
  且 `read_ok` 超过断线前基线；
- 断线期间捕获到的 `online=0` 会写入 `offline_seen`，便于复核；
- 证据类型标记为 `bus-level`，不冒充六个传感器的单器件隔离测试。

预计时长：每轮基线 + 190 秒断开 + 最坏约 540 秒重建恢复，
2 轮约 20–25 分钟。恢复超时默认 700 秒，覆盖固件连续 3 次
采样失败（180 s × 3）后才重建 I2C 的最坏路径。

输出：

- `backups/m5-bus-replug-日期时间/serial.log`
- `backups/m5-bus-replug-日期时间/bus-replug.json`
- `backups/m5-bus-replug-日期时间/bus-replug.md`

## 4. 证据汇总与判定

全部硬件证据采集完成后，用汇总器做一次机器判定，避免人工数轮次：

```powershell
# 先保存门禁完整日志（主机测试、覆盖率、cppcheck、两套固件构建）
.\firmware\tests\run_driver_checks.ps1 *>&1 |
  Tee-Object -FilePath backups\m5-driver-checks.log

python tools/m5_evidence_summary.py selftest
python tools/m5_evidence_summary.py summarize `
  --evidence-dir backups `
  --driver-check-log backups\m5-driver-checks.log
```

判定规则（任一不满足即退出码 1）：

- 门禁日志必须出现 `ALL DRIVER CHECKS PASSED`，且不能有 `FAILED:` 行；
- 冷启动必须正好 5 轮、轮次 1..5 不重不漏、全部 PASS；
- 六个传感器必须各 2 轮、全部 PASS；
- 任何一轮记录 panic、断言、看门狗或 Brownout 都算失败；
- 冷启动 PASS 轮次必须同时记录 `boot_seen` 和 `ready_seen`；
- 重插 JSON 内的 `sensor` 字段必须与传感器一致。

`backups` 中同一传感器存在多次重测时，默认取目录时间戳最新的一份，其余
列入 `superseded`；需要严格核对时加 `--fail-on-superseded`，或用
`--replug aht21=backups/.../replug-aht21.json` 显式指定。

输出：

- `backups/m5-evidence-summary-日期时间/summary.json`
- `backups/m5-evidence-summary-日期时间/summary.md`

只有输出 **证据完整，可以进入签字评审** 才能更新评分和签字状态；
`未就绪` 时按阻断项继续补证据，不要手工改判定。

## 5. 结果归档

每个目录保留原始 `serial.log`、JSON 和 Markdown 表格，不要只截图。
全部完成后：

1. 把每个传感器的 PASS/FAIL 次数写进
   `docs/M5_ACTUATOR_ACTION_MATRIX_AND_FAULT_INJECTION_2026-11-24.md`
   的相关章节；
2. 更新 `docs/DRIVER_API_FREEZE_2026-11-22.md` 的评分和签字状态；
3. 更新当天交接和 `docs/HANDOFF/README.md`；
4. 不删除失败轮次的日志，失败证据同样需要保留。

## 6. 常见问题

- **串口打不开**：确认没有其它监视器占用；确认 COM 号对应节点 A；
- **一直等不到启动标记**：检查是否真的断电重启，或串口是否接在
  网关/节点 B；
- **一直等不到 META valid=63**：检查传感器是否全部接好、ENS160 是否
  还在预热；
- **重插一直超时**：先用 `--verbose` 看原始日志；确认断开时间覆盖了
  180 秒采样周期；确认该传感器恢复日志关键字没有变化；
- **出现 Brownout**：先检查 USB 5V/外部供电和共地，不要把供电问题
  当成驱动通过。
