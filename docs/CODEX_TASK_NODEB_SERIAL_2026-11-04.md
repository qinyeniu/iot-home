# Codex 任务书：补齐节点 B 执行器的串口侧证据（2026-11-04）

> 用法：在 Codex 里执行 `读 docs/CODEX_TASK_NODEB_SERIAL_2026-11-04.md 并照做`。
> 本文档自包含，按顺序执行即可，不需要额外提问。

> **2026-11-04 用户指示（优先于本任务书）**：暂停舵机测试。当前 MG90S 从电脑 USB 5V 取电，电脑 USB 口无法保证启动/堵转电流；舵机动作会导致节点 `USB_UART_HPSYS` 复位并干扰网关 WiFi。**不得再触发舵机（含 1000/2000/1500us）或补抓舵机串口行**；等用户改用电池/独立 5V（≥2A）并明确通知后再恢复。除舵机外的执行器证据已补齐。

## 0. 环境事实（先确认，别猜）

| 项 | 值 |
|---|---|
| 仓库根目录 | `C:\Users\HJB\Documents\iot-home` |
| 串口 | `COM6` = 网关 C6-1，`COM7` = 节点 B，波特率 115200 |
| MQTT broker | `8.163.110.27:1883`（凭据在 `server/.env`） |
| 主题前缀 | `iot-home`，网关固定 `gw-001` |
| 节点 B 设备 ID | `zb-c49d`，IEEE `98:88:e0:ff:fe:71:32:cc` |
| RF 映射 | 继电器/蜂鸣器/风扇/舵机/WS2812 = `0x21`~`0x24` 段 |

**不要用 `192.168.137.167` 做健康检查。** 那是旧的本机 broker 地址，现已改用云端 broker；
之前追加 31~34 就是被这个 IP 误导，误判网关离线。

## 1. 开工必读（AGENTS.md 铁律）

1. 读 `AGENTS.md`
2. 读 `docs/HANDOFF/README.md`
3. 读 `docs/HANDOFF/_2026-11-04.md` 的「追加 37」
4. 本条任务的上游结论：执行器 MQTT 全量已通过（13 条命令 / 15 ACK / 13 success / `missing_acks=[]`），
   **唯一缺口是串口侧证据** —— 上一次 240 秒抓取里 COM7 日志只写到 `FAN FORWARD` 就断行。

## 2. 本次目标

拿到一份**完整、不丢行**的 COM6 + COM7 双串口日志，覆盖执行器逐项下发全过程，
用它证明「MQTT 命令 → 网关 RF 转发 → 节点 B 执行」这条链路在串口侧也成立。

## 3. 关键教训（上一次失败的根因，必须遵守）

**前台跑 240 秒抓包会被工具调用超时杀掉，子进程一起死，日志永久 0 字节。**

所以：

- 抓包脚本 `tools\_capture_dual_serial_logged.ps1` **必须用后台方式启动**（background，无超时）；
- 启动后**不要**用 `Start-Sleep 100+` 轮询，改为等后台任务完成通知；
- 如果必须轮询，单次 sleep ≤ 30 秒，且只 `Get-ChildItem` 看文件大小，不要反复读全量日志。

## 4. 执行步骤

### 4.1 预检（前台，快）

```powershell
$env:PYTHONIOENCODING='utf-8'
Get-CimInstance Win32_SerialPort | Select-Object DeviceID,Name,Status | Format-Table -AutoSize
python -c "import paho.mqtt.client as m; print('paho ok')"
Test-NetConnection -ComputerName 8.163.110.27 -Port 1883 -InformationLevel Quiet
```

判定：COM6/COM7 都是 `OK`，`paho ok`，TCP 为 `True`。任一不满足就停下来报告，不要继续。

### 4.2 后台启动双串口抓包（240 秒）

**必须后台执行**，工作目录 `C:\Users\HJB\Documents\iot-home`：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\_capture_dual_serial_logged.ps1 -Tag serial_verify_20261104 -Seconds 240
```

### 4.3 抓包开始约 10 秒后，前台跑执行器重放（约 200 秒）

**也需要后台执行**（`_mqtt_verify_nodeb_actuators_slow.py` 约 200 秒，超前台 120 秒限制）：

```powershell
python tools\_mqtt_verify_nodeb_actuators_slow.py *> tools\_mqtt_serial_verify_20261104.log
```

两个后台任务并行即可，互不冲突（MQTT 走网络，抓包走串口）。

### 4.4 等两个后台任务都结束，再读结果

```powershell
Get-ChildItem tools\*serial_verify_20261104* | Select-Object Name,Length,LastWriteTime | Format-Table -AutoSize
Get-Content tools\_mqtt_serial_verify_20261104.log -Tail 40
```

**第一个硬指标：`com6_serial_verify_20261104.log` 和 `com7_serial_verify_20261104.log` 都必须大于 0 字节。**
如果是 0 字节，说明后台启动方式没生效，回到 4.2 重来，不要解释成"设备静默"。

### 4.5 提取串口证据

```powershell
$env:PYTHONIOENCODING='utf-8'
Select-String tools\com7_serial_verify_20261104.log -Pattern 'RELAY ON|RELAY OFF|BUZZER ON|BUZZER OFF|FAN FORWARD|FAN REVERSE|FAN STOP|SERVO|WS2812|JOIN|STEERING|parent unavailable|rejoin'
Select-String tools\com6_serial_verify_20261104.log -Pattern 'CMD nodeb|SERVO|WS2812|RELAY|BUZZER|FAN|RF|uptime'
Select-String tools\com6_serial_verify_20261104.log -Pattern 'rst:|Guru|assert|abort|Backtrace|panic|WDT'
```

## 5. 验收标准（四条全绿才算完成）

1. COM6、COM7 日志均 > 0 字节，且总覆盖时长 ≥ 200 秒；
2. COM7 日志中能按时间顺序看到继电器、风扇、WS2812、蜂鸣器的执行行，**不再出现"只到 FAN FORWARD 就断行"**；
   **舵机（1000/2000/1500）按用户 2026-11-04 指示暂停，不计入本轮验收**，等电池供电后再补；
3. COM6 日志显示对应 RF 命令已实际转发（`0x21`~`0x24` 段），且**无** `rst:` / `panic` / `Guru` / `WDT` 记录；
4. MQTT 侧 `_mqtt_serial_verify_20261104.log` 结尾满足 `success` 条数 == 命令条数、`missing_acks=[]`，
   最终安全状态为 `relay=off buzzer=off fan=stop servo=1500 ws2812=off`。

## 6. 收尾（AGENTS.md 铁律，不可省）

1. 在 `docs/HANDOFF_2026-10-31.md` 追加 `## 追加 38 更新（2026-11-04）`，写：抓包参数、四条验收结果、串口关键行摘录、遗留问题；
2. 在 `docs/HANDOFF/_2026-11-04.md` 追加同编号的简短摘要（3~5 行）；
3. **显式** `git add` 这两个文件（禁止 `git add -A`），提交信息建议：
   `docs: record node B serial-side actuator evidence`；
4. 不 push、不部署、不擦 Flash、不动 Zigbee NVRAM、不读密码文件。

## 9. 舵机测试暂停（2026-11-04）

- 停止一切舵机实测和补证，直到用户明确切换到电池供电。
- 原因：MG90S 红线接电脑 USB 5V，USB 口供电能力不足；动作会拉垮电压，导致节点复位、网关 WiFi 掉线。
- 禁止：不得再发送舵机命令，不得用临时断开舵机 5V 红线的方式绕过，也不得把 2000/1500us 缺失解释为代码问题。
- 恢复条件：用户使用电池/独立 5V（≥2A）给舵机供电，并明确通知可以继续。
- 代码约束：`tools/_mqtt_verify_nodeb_actuators_slow.py` 与 `tools/_mqtt_nodeb_safe_state.py` 默认跳过舵机；只有满足恢复条件后才可显式加 `--include-servo`。

## 7. 硬性禁止

- 禁止用 RTS/DTR 脉冲去"软复位"板子（会进下载模式，把设备搞挂）；
- 抓包进行中禁止 `idf.py flash`（占用串口会打断抓包）；
- 禁止把 0 字节日志当成"设备无输出"的结论；
- 禁止在结论里写"已验证"却不附日志文件名和行号。

## 8. 回报格式

```
预检: COM6=OK COM7=OK paho=OK broker=TCP-OK
抓包: com6=NNNN字节 com7=NNNN字节 覆盖=NNNs
执行器: commands=N acks=N success=N missing_acks=[]
串口证据: COM7 继电器√ 风扇√ 舵机√ WS2812√ 蜂鸣器√（关键行见 追加38）
异常: 无 / 具体描述
提交: <commit hash>
```
