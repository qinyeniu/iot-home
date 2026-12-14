"""
MQTT 客户端服务
- QoS1 订阅遥测/状态，减少传输层静默丢消息；
- 网络循环只负责快速排空消息，数据库写入由独立 worker 串行完成，
  保持同一设备的消息顺序，慢数据库只造成短暂积压；
- 数据库瞬时错误有限重试；重试用尽写入本地 dead letter，消息不消失；
- 关停时先排空队列再退出，避免已收消息未落库。
"""

import asyncio
import json
import logging
import math
import os
import re
from datetime import datetime, timedelta
from typing import Any, Optional

import aiomqtt
import paho.mqtt.client as paho_mqtt
from sqlalchemy import select
from sqlalchemy.exc import IntegrityError, SQLAlchemyError
from sqlalchemy.ext.asyncio import AsyncSession

from app.config import settings
from app.services.topics import device_command_topic, split_device_id
from app.services.command_ack import SWITCH_COMMANDS, acknowledge_switch_command
from app.services.rf_policy import rf_policy_states, SUPPORTED_POWERS
from app.services.rule_execution_ack import (
    confirm_rule_executions,
    record_rule_action_commands,
)
from app.services.envelope import parse_envelope, validate_message_id
from app.models.session import async_session_factory
from app.models.database import (
    Alert,
    Command,
    Device,
    Metric,
    ProcessedMessage,
    Rule,
    RuleExecution,
)

logger = logging.getLogger(__name__)

# 网关只能上报本地执行结果；confirmed 必须由云端物理状态匹配写入，
# 不能接受网关自报，避免把“已下发”伪装成“已确认”。
RULE_EXECUTION_STATUSES = frozenset(
    {"dispatched", "partial", "failed"}
)
RULE_EVENT_MAX_ACTIONS = 32


def flatten_radar_metrics(data: dict[str, Any]) -> None:
    """将嵌套的 LD2410C radar 对象展开为扁平指标（原地修改）。

    ``data`` 形如 {"radar": {"state": 2, "move_cm": 170, ...}}。展开后写入
    ``data["radar_state"]``、``data["radar_move_cm"]`` 等键，供通用指标
    入库循环使用；非数值/非法键名会被忽略。
    """
    radar = data.get("radar")
    if not isinstance(radar, dict):
        return
    for radar_metric, radar_value in radar.items():
        if (
            isinstance(radar_metric, str)
            and re.fullmatch(r"[A-Za-z0-9_.:-]{1,64}", radar_metric) is not None
            and isinstance(radar_value, (int, float))
            and not isinstance(radar_value, bool)
            and math.isfinite(radar_value)
        ):
            data[f"radar_{radar_metric}"] = radar_value


# 已解码但尚未写入数据库的消息最大积压量。持续增长说明处理速度跟不上
# （通常是数据库过载），监控应关注对应的积压告警。
MESSAGE_QUEUE_MAXSIZE = 2000

# 单条消息遇到数据库瞬时错误时的处理参数。
MAX_PROCESS_ATTEMPTS = 3
PROCESS_RETRY_BASE_DELAY = 0.5

# 关停时最多等待多久让在途消息落库。
SHUTDOWN_DRAIN_TIMEOUT = 20

# 重试用尽的消息落盘位置（容器内默认 /app/dead_letter.jsonl）。
DEAD_LETTER_PATH = os.getenv("IOT_DEAD_LETTER_PATH", "dead_letter.jsonl")

# message_id 只在最近保留期内需要用于 broker/网关重投去重；
# 到期后由后台任务清理，避免幂等表无限增长。
PROCESSED_MESSAGE_RETENTION_DAYS = 30
PROCESSED_MESSAGE_CLEANUP_INTERVAL_SECONDS = 6 * 60 * 60
MESSAGE_ID_PATTERN = re.compile(r"^[A-Za-z0-9_.:-]{1,80}$")


class BadMessageError(ValueError):
    """永久无法处理的消息（格式/主题/data 非法），不重试。"""


class MQTTService:
    """MQTT 服务类"""

    def __init__(self):
        self.client: Optional[aiomqtt.Client] = None
        self._running = False
        self._message_queue: Optional[asyncio.Queue[aiomqtt.Message]] = None
        self._worker_task: Optional[asyncio.Task] = None
        self._cleanup_task: Optional[asyncio.Task] = None

    async def start(self):
        """启动 MQTT 客户端"""
        self._running = True
        self._message_queue = asyncio.Queue(maxsize=MESSAGE_QUEUE_MAXSIZE)
        self._worker_task = asyncio.create_task(self._process_messages())
        self._cleanup_task = asyncio.create_task(self._cleanup_processed_messages())
        logger.info("连接 MQTT: %s:%s", settings.MQTT_HOST, settings.MQTT_PORT)

        try:
            await self._run_client()
        finally:
            await self._shutdown_worker()
            await self._shutdown_cleanup()

    async def _run_client(self):
        while self._running:
            try:
                mqtt_client = aiomqtt.Client(
                    hostname=settings.MQTT_HOST,
                    port=settings.MQTT_PORT,
                    # 固定 ID + 持久会话：后端短暂重启期间，broker 会替本
                    # 会话排队消息，重连后补发；随机 ID/clean session 会丢弃。
                    identifier=settings.MQTT_CLIENT_ID,
                    protocol=aiomqtt.ProtocolVersion.V311,
                    clean_session=False,
                    username=settings.mqtt_username,
                    password=settings.mqtt_password,
                    keepalive=60,
                )
                # 手动确认：只有数据库事务提交后才 PUBACK，避免“已确认但未落库”。
                mqtt_client._client.manual_ack_set(True)
                async with mqtt_client as client:
                    self.client = client
                    logger.info("MQTT 连接成功")

                    # QoS1 订阅：broker 必须收到本进程的 PUBACK 才完成投递；
                    # QoS0 在网络抖动/处理积压时会静默丢消息。
                    await client.subscribe(settings.mqtt_topic_telemetry, qos=1)
                    await client.subscribe(settings.mqtt_topic_status, qos=1)
                    await client.subscribe(settings.mqtt_topic_rf_policy, qos=1)
                    await client.subscribe(settings.mqtt_topic_cmd_ack, qos=1)
                    await client.subscribe(settings.mqtt_topic_alert, qos=1)
                    await client.subscribe(settings.mqtt_topic_discovery, qos=1)
                    await client.subscribe(settings.mqtt_topic_rule_ack, qos=1)
                    await client.subscribe(settings.mqtt_topic_rule_event, qos=1)
                    logger.info("已订阅(QoS1): %s", settings.mqtt_topic_telemetry)
                    logger.info("已订阅(QoS1): %s", settings.mqtt_topic_status)
                    logger.info("已订阅(QoS1): %s", settings.mqtt_topic_rf_policy)
                    logger.info("已订阅(QoS1): %s", settings.mqtt_topic_cmd_ack)
                    logger.info("已订阅(QoS1): %s", settings.mqtt_topic_alert)
                    logger.info("已订阅(QoS1): %s", settings.mqtt_topic_discovery)
                    logger.info("已订阅(QoS1): %s", settings.mqtt_topic_rule_ack)
                    logger.info("已订阅(QoS1): %s", settings.mqtt_topic_rule_event)

                    # 网络循环只负责快速排空；数据库写入由独立 worker
                    # 串行完成，保持同一设备的消息顺序。
                    async for message in client.messages:
                        assert self._message_queue is not None
                        # 记录该帧归属的底层连接，禁止拿新连接确认旧帧。
                        setattr(
                            message,
                            "_mqtt_underlying",
                            mqtt_client._client,
                        )
                        await self._message_queue.put(message)

            except aiomqtt.MqttError as e:
                if not self._running:
                    logger.info("MQTT disconnected during shutdown")
                    break
                logger.warning("MQTT 连接断开: %s，5秒后重连...", e)
                await asyncio.sleep(5)
            except Exception:
                logger.exception("MQTT 客户端循环异常，5秒后重连...")
                await asyncio.sleep(5)

    async def _process_messages(self):
        """单 worker 串行处理消息，保证同一设备的命令/状态顺序。"""
        assert self._message_queue is not None
        while True:
            message = await self._message_queue.get()
            try:
                await self._process_with_retry(message)
            finally:
                self._message_queue.task_done()

    async def _process_with_retry(self, message: aiomqtt.Message):
        """对数据库瞬时错误做有限退避重试；坏消息不重试。"""
        backlog = self._message_queue.qsize()
        if backlog >= 50:
            logger.warning("MQTT 待处理消息积压: %d 条（数据库可能过载）", backlog)

        delay = PROCESS_RETRY_BASE_DELAY
        for attempt in range(1, MAX_PROCESS_ATTEMPTS + 1):
            try:
                await self._handle_message(message)
                await self._ack_message(message)
                return
            except BadMessageError:
                # 永久坏消息：已在处理处记录，确认后丢弃，不重试/不入死信。
                await self._ack_message(message)
                return
            except SQLAlchemyError as exc:
                if attempt >= MAX_PROCESS_ATTEMPTS:
                    logger.error("数据库错误重试 %d 次仍失败", attempt)
                    saved = self._write_dead_letter(message, exc)
                    if saved:
                        await self._ack_message(message)
                    return
                logger.warning(
                    "数据库瞬时错误(第%d/%d次)，%.1fs 后重试: %s",
                    attempt, MAX_PROCESS_ATTEMPTS, delay, exc,
                )
                await asyncio.sleep(delay)
                delay *= 2
            except Exception as exc:
                # 未预期错误：保留堆栈并落死信，避免毒消息永久阻塞队列。
                logger.exception("处理消息出现未预期错误")
                saved = self._write_dead_letter(message, exc)
                if saved:
                    await self._ack_message(message)
                return

    async def _shutdown_worker(self):
        """关停时先排空在途队列，再取消 worker。"""
        if self._message_queue is None or self._worker_task is None:
            return
        try:
            await asyncio.wait_for(
                self._message_queue.join(), timeout=SHUTDOWN_DRAIN_TIMEOUT
            )
        except asyncio.TimeoutError:
            logger.warning(
                "关停 drain 超时(%ds)，仍有消息未落库", SHUTDOWN_DRAIN_TIMEOUT
            )
        self._worker_task.cancel()
        try:
            await self._worker_task
        except asyncio.CancelledError:
            pass
        self._worker_task = None

    async def _cleanup_old_processed_messages_once(self) -> int:
        """清理一次超过保留期的 message_id，并返回删除行数。"""
        cutoff = datetime.now() - timedelta(
            days=PROCESSED_MESSAGE_RETENTION_DAYS
        )
        async with async_session_factory() as session:
            result = await session.execute(
                ProcessedMessage.__table__.delete().where(
                    ProcessedMessage.processed_at < cutoff
                )
            )
            await session.commit()
            return result.rowcount

    async def _cleanup_processed_messages(self):
        """定期清理超过保留期的 message_id，控制幂等表大小。"""
        while True:
            try:
                deleted = await self._cleanup_old_processed_messages_once()
                logger.info("已清理 %d 条过期幂等消息", deleted)
            except Exception:
                logger.exception("清理幂等消息失败，将在下次周期重试")
            await asyncio.sleep(PROCESSED_MESSAGE_CLEANUP_INTERVAL_SECONDS)

    async def _shutdown_cleanup(self):
        """取消幂等消息清理任务。"""
        if self._cleanup_task is None:
            return
        self._cleanup_task.cancel()
        try:
            await self._cleanup_task
        except asyncio.CancelledError:
            pass
        self._cleanup_task = None

    async def _ack_message(self, message: aiomqtt.Message) -> bool:
        """数据库处理成功后，手动确认 QoS1/QoS2 消息。"""
        underlying = getattr(message, "_mqtt_underlying", None)
        if underlying is None:
            logger.warning("无法确认消息：缺少底层 MQTT 连接标记")
            return False

        try:
            rc = underlying.ack(message.mid, message.qos)
            if rc == paho_mqtt.MQTT_ERR_SUCCESS:
                logger.debug("MQTT 消息已确认: mid=%s qos=%s",
                             message.mid, message.qos)
                return True
            logger.warning("MQTT 消息确认失败: mid=%s rc=%s",
                           message.mid, rc)
        except Exception:
            logger.exception("MQTT 消息确认异常: mid=%s", message.mid)
        return False

    def _write_dead_letter(self, message: aiomqtt.Message, exc: Exception) -> bool:
        entry = {
            "topic": str(message.topic),
            "payload": message.payload.decode(errors="replace"),
            "qos": message.qos,
            "error": repr(exc),
            "failed_at": datetime.now().isoformat(),
        }
        try:
            with open(DEAD_LETTER_PATH, "a", encoding="utf-8") as f:
                f.write(json.dumps(entry, ensure_ascii=False) + "\n")
            logger.error("消息已写入 dead letter：%s（topic=%s）",
                         DEAD_LETTER_PATH, message.topic)
            return True
        except OSError:
            logger.exception("无法写入 dead letter 文件：%s", DEAD_LETTER_PATH)
            return False

    async def stop(self):
        """停止 MQTT 客户端（FastAPI lifespan 关停时调用）"""
        self._running = False
        client = self.client
        self.client = None
        if client is not None:
            disconnect = getattr(client, "disconnect", None)
            if asyncio.iscoroutinefunction(disconnect):
                await disconnect()
            else:
                # aiomqtt 2.0.x disconnects when leaving its async context.
                underlying = getattr(client, "_client", None)
                if underlying is not None:
                    underlying.disconnect()
        logger.info("MQTT 客户端已停止")

    async def _handle_message(self, message: aiomqtt.Message):
        """处理 MQTT 消息；坏消息抛 BadMessageError，数据库错误向上传播。"""
        topic = str(message.topic)
        try:
            payload = json.loads(message.payload.decode())
        except (json.JSONDecodeError, UnicodeDecodeError):
            logger.warning("忽略无法解析的 MQTT 消息: %s", topic)
            raise BadMessageError("invalid JSON")

        if not isinstance(payload, dict):
            logger.warning("忽略非对象 MQTT 消息: %s", topic)
            raise BadMessageError("payload not an object")

        logger.debug("收到消息: %s -> %s", topic, payload)

        # 主题：iot-home/{gateway_id}/...
        # 支持 5 段设备主题：  iot-home/{gw}/nodes/{node}/{telemetry|status|rf_policy|cmd_ack}
        # 支持 3 段告警/发现： iot-home/{gw}/alert | iot-home/{gw}/discovery
        # 支持 4 段规则回执： iot-home/{gw}/rule/ack
        parts = topic.split("/")
        if len(parts) < 3 or parts[0] != settings.MQTT_TOPIC_PREFIX:
            logger.warning("忽略主题结构不匹配的消息: %s", topic)
            raise BadMessageError("unexpected topic structure")

        gateway_id = parts[1]
        node_id = None
        msg_type = None

        if len(parts) == 5 and parts[2] == "nodes":
            node_id = parts[3]
            msg_type = parts[4]
            device_id = f"{gateway_id}-{node_id}"
            target = split_device_id(device_id)
            if target is None or target[0] != gateway_id:
                logger.warning("忽略无法识别的设备主题: %s", topic)
                raise BadMessageError("unresolvable device topic")
        elif len(parts) == 3 and parts[2] in (
            "alert", "discovery", "rule_event"
        ):
            msg_type = parts[2]
        elif len(parts) == 4 and parts[2] == "rule" and parts[3] == "ack":
            msg_type = "rule_ack"
        else:
            logger.warning("忽略未知消息类型: %s", topic)
            raise BadMessageError("unknown message type")

        if msg_type == "telemetry":
            await self._handle_telemetry(
                gateway_id, node_id, payload, message.retain
            )
        elif msg_type == "status":
            await self._handle_status(
                gateway_id, node_id, payload, message.retain
            )
        elif msg_type == "rf_policy":
            await self._handle_rf_policy(
                gateway_id, node_id, payload, message.retain
            )
        elif msg_type == "cmd_ack":
            await self._handle_cmd_ack(
                gateway_id, node_id, payload, message.retain
            )
        elif msg_type == "alert":
            await self._handle_alert(
                gateway_id, payload, message.retain
            )
        elif msg_type == "discovery":
            await self._handle_discovery(
                gateway_id, node_id, payload, message.retain
            )
        elif msg_type == "rule_ack":
            await self._handle_rule_ack(
                gateway_id, payload, message.retain
            )
        elif msg_type == "rule_event":
            await self._handle_rule_event(
                gateway_id, payload, message.retain
            )
        else:
            logger.warning("忽略未知消息类型 %s: %s", msg_type, topic)
            raise BadMessageError("unknown message type")

    async def _handle_telemetry(
        self,
        gateway_id: str,
        node_id: str,
        payload: dict[str, Any],
        retained: bool = False,
    ) -> None:
        """处理遥测数据：一个事务批量写入本帧全部指标。"""
        device_id = f"{gateway_id}-{node_id}"

        message_id = self._validate_message_id(payload)

        try:
            metric_ts = datetime.fromisoformat(
                payload.get("ts", datetime.now().isoformat())
            )
            if metric_ts.tzinfo is not None:
                metric_ts = metric_ts.astimezone().replace(tzinfo=None)
        except (TypeError, ValueError):
            logger.warning("设备上报了无效时间戳，改用服务端时间: %s",
                           device_id)
            metric_ts = datetime.now()
        received_at = datetime.now()

        data = payload.get("data", {})
        if not isinstance(data, dict):
            logger.warning("设备上报 data 不是对象: %s", device_id)
            raise BadMessageError("data not an object")

        # LD2410C 雷达以嵌套对象上报（radar:{state,move_cm,move_e,static_cm,
        # static_e,detect_cm}），展开为扁平指标以便入库。
        flatten_radar_metrics(data)

        async with async_session_factory() as session:
            if message_id is not None:
                processed = await session.get(ProcessedMessage, message_id)
                if processed is not None:
                    if processed.device_id != device_id:
                        logger.warning(
                            "message_id 已被其他设备使用: %s -> %s/%s",
                            message_id, processed.device_id, device_id,
                        )
                        raise BadMessageError("message_id ownership conflict")
                    logger.info("忽略 QoS1 重投的重复消息: %s", message_id)
                    return

            await self._ensure_device(
                session, device_id, node_id, "sensor", gateway_id
            )
            device = await session.get(Device, device_id)
            device.status = "online"
            # retained 是 broker 的旧帧，不代表设备此刻在线，不刷新心跳。
            if not retained:
                device.last_seen = datetime.now()

            metric_records: list[Metric] = []
            saved_metrics: list[str] = []
            for metric, value in data.items():
                if (
                    not isinstance(metric, str)
                    or re.fullmatch(r"[A-Za-z0-9_.:-]{1,64}", metric) is None
                ):
                    logger.warning("忽略非法指标名: %s", metric)
                    continue
                if not (
                    isinstance(value, (int, float))
                    and not isinstance(value, bool)
                    and math.isfinite(value)
                ):
                    logger.warning("忽略非数值指标 %s: %s", metric, device_id)
                    continue
                try:
                    numeric = float(value)
                except OverflowError:
                    logger.warning("忽略超出范围的指标 %s: %s", metric, device_id)
                    continue

                metric_records.append(
                    Metric(
                        device_id=device_id,
                        metric=metric,
                        value=numeric,
                        ts=metric_ts,
                        received_at=received_at,
                    )
                )
                saved_metrics.append(metric)

            if metric_records:
                session.add_all(metric_records)
                await session.flush()

            # on_off 确认在途开关命令；状态归属按 received_at 判断。
            on_off = data.get("on_off")
            if (
                isinstance(on_off, int)
                and not isinstance(on_off, bool)
                and on_off in (0, 1)
            ):
                await acknowledge_switch_command(
                    session, device_id, on_off, received_at
                )
                await confirm_rule_executions(
                    session, gateway_id, node_id, on_off, received_at
                )

            if message_id is not None:
                session.add(ProcessedMessage(
                    message_id=message_id,
                    device_id=device_id,
                    processed_at=received_at,
                ))

            try:
                await session.commit()
            except IntegrityError:
                # 并发消费者可能已提交同一 message_id（单 worker 下主要是
                # 旧进程/多副本竞争）；回滚后确认归属，确认是重复则视为成功。
                await session.rollback()
                if message_id is not None:
                    processed = await session.get(ProcessedMessage, message_id)
                    if (
                        processed is not None
                        and processed.device_id == device_id
                    ):
                        logger.info("忽略并发提交的重复消息: %s", message_id)
                        return
                raise
            logger.info("遥测数据已保存: %s - %s", device_id, saved_metrics)

    @staticmethod
    def _validate_message_id(payload: dict[str, Any]) -> Optional[str]:
        """校验 message_id；字段缺省允许兼容旧固件，字段非法则永久拒绝。"""
        message_id = payload.get("message_id")
        if message_id is None:
            return None
        if (
            not isinstance(message_id, str)
            or MESSAGE_ID_PATTERN.fullmatch(message_id) is None
        ):
            logger.warning("忽略非法 message_id: %r", message_id)
            raise BadMessageError("invalid message_id")
        return message_id

    async def _handle_status(
        self,
        gateway_id: str,
        node_id: str,
        payload: dict[str, Any],
        retained: bool = False,
    ) -> None:
        """处理设备状态。

        - retained 是 broker 保存的最后状态，可能很旧：不据此创建设备、
          不刷新 last_seen，避免幻影在线；
        - 非 retained 由设备切实发出，才更新心跳；
        - 非法状态值归一化为 unknown 并正常落库。
        """
        device_id = f"{gateway_id}-{node_id}"

        async with async_session_factory() as session:
            device = await session.get(Device, device_id)

            if device is None:
                if retained:
                    logger.info("忽略无对应设备的 retained 状态: %s", device_id)
                    return
                await self._ensure_device(
                    session, device_id, node_id, "sensor", gateway_id
                )
                device = await session.get(Device, device_id)

            raw_status = payload.get("status")
            status = raw_status if raw_status in ("online", "offline") else "unknown"

            device.status = status
            if not retained:
                device.last_seen = datetime.now()
            await session.commit()
            suffix = "（retained，last_seen 未更新）" if retained else ""
            logger.info("设备状态更新: %s -> %s%s", device_id, status, suffix)

    async def _ensure_device(
        self,
        session: AsyncSession,
        device_id: str,
        name: str,
        device_type: str,
        parent_id: str,
    ) -> Device:
        """确保设备存在，并返回设备实例"""
        device = await session.get(Device, device_id)
        if not device:
            device = Device(
                id=device_id,
                name=name,
                type=device_type,
                status="online",
                parent_id=parent_id,
            )
            session.add(device)
            await session.flush()
            logger.info("新设备已注册: %s", device_id)
        return device

    async def _handle_rf_policy(
        self,
        gateway_id: str,
        node_id: str,
        payload: dict[str, Any],
        retained: bool = False,
    ) -> None:
        """处理射频功率策略上报，并在 confirmed 时写入历史指标。

        - 任意状态都更新内存缓存，供 REST API 展示与等待者匹配；
        - 只有 ``status="confirmed"`` 才写入 ``tx_power_dbm`` / ``rf_mode``
          指标，避免 querying 等中间态污染历史曲线。
        """
        device_id = f"{gateway_id}-{node_id}"
        rf_policy_states.update_state(
            device_id, payload, retained=retained
        )

        if payload.get("status") != "confirmed":
            return

        power = payload.get("power_dbm")
        mode = payload.get("mode")
        if (
            not isinstance(power, int)
            or isinstance(power, bool)
            or power not in SUPPORTED_POWERS
        ):
            return
        mode_value: Optional[int]
        if mode == "auto":
            mode_value = 0
        elif mode == "manual":
            mode_value = 1
        else:
            mode_value = None

        now = datetime.now()
        async with async_session_factory() as session:
            device = await session.get(Device, device_id)
            if device is None:
                if retained:
                    logger.info(
                        "忽略无对应设备的 retained rf_policy: %s", device_id
                    )
                    return
                await self._ensure_device(
                    session, device_id, node_id, "sensor", gateway_id
                )

            session.add(
                Metric(
                    device_id=device_id,
                    metric="tx_power_dbm",
                    value=float(power),
                    ts=now,
                    received_at=now,
                )
            )
            if mode_value is not None:
                session.add(
                    Metric(
                        device_id=device_id,
                        metric="rf_mode",
                        value=float(mode_value),
                        ts=now,
                        received_at=now,
                    )
                )
            await session.commit()
        logger.info(
            "射频功率策略已保存: %s -> %s/%d dBm",
            device_id, mode, power,
        )

    async def _handle_cmd_ack(
        self,
        gateway_id: str,
        node_id: str,
        payload: dict[str, Any],
        retained: bool = False,
    ) -> None:
        """处理命令回执 cmd_ack。

        统一信封：data 内携带 request_id / command / status / detail。
        旧固件可能直接顶层字段。云端 Command 表以 request_id 关联更新。
        """
        msg_type, data, message_id, ts = parse_envelope(
            payload, fallback_type="cmd_ack"
        )
        _ = (msg_type, message_id, ts, retained)
        request_id = data.get("request_id")
        status = data.get("status")
        if not isinstance(request_id, str) or not request_id:
            logger.warning("cmd_ack 缺少 request_id: %s/%s", gateway_id, node_id)
            return
        if not isinstance(status, str) or not status:
            logger.warning("cmd_ack 缺少 status: %s/%s", gateway_id, node_id)
            return

        from sqlalchemy import select
        from app.models.database import Command

        device_id = f"{gateway_id}-{node_id}"
        accepted_at = datetime.now()
        async with async_session_factory() as session:
            result = await session.execute(
                select(Command)
                .where(
                    Command.request_id == request_id,
                    Command.device_id == device_id,
                    Command.status.in_(("pending", "sent")),
                )
                .order_by(Command.id.desc())
                .limit(1)
            )
            command = result.scalar_one_or_none()
            if command is None:
                logger.info(
                    "cmd_ack 无匹配命令: request_id=%s status=%s device=%s",
                    request_id, status, device_id,
                )
                return

            # cmd_ack 只证明“网关已接受”。开关命令必须等 on_off 物理状态
            # 回报才能置 acknowledged；其余命令没有物理反馈，接受即记录。
            command.accepted_at = accepted_at
            if status in ("success", "acknowledged"):
                if command.command not in SWITCH_COMMANDS:
                    command.status = "acknowledged"
                    command.acknowledged_at = accepted_at
            else:
                detail = data.get("detail")
                command.error = str(detail or status)[:255]
                command.status = "timeout" if status == "timeout" else "failed"
            await session.commit()
            logger.info(
                "命令回执已记录: %s -> %s (%s, status=%s)",
                request_id, status, command.command, command.status,
            )

    async def _handle_alert(
        self,
        gateway_id: str,
        payload: dict[str, Any],
        retained: bool = False,
    ) -> None:
        """处理告警事件并落库。"""
        msg_type, data, message_id, ts = parse_envelope(
            payload, fallback_type="alert"
        )
        _ = (msg_type, retained)
        received_at = datetime.now()

        alert_id = data.get("alert_id")
        if (
            not isinstance(alert_id, str)
            or not alert_id
            or len(alert_id) > 80
        ):
            logger.warning("alert 缺少或超长 alert_id: %s", gateway_id)
            return

        device_id = data.get("device")
        if isinstance(device_id, str) and device_id:
            device_id = f"{gateway_id}-{device_id}"
        else:
            device_id = None

        level = data.get("level")
        if level not in ("info", "warn", "critical"):
            level = "warn"

        rule_id = data.get("rule_id")
        message = data.get("message")
        if message is not None:
            message = str(message)[:512]
        metrics_snapshot = data.get("metrics_snapshot")
        if not isinstance(metrics_snapshot, dict):
            metrics_snapshot = None

        event_ts = ts or received_at

        async with async_session_factory() as session:
            if message_id is not None:
                processed = await session.get(ProcessedMessage, message_id)
                if processed is not None:
                    logger.info("忽略重复告警: %s", message_id)
                    return

            session.add(Alert(
                alert_id=alert_id,
                gateway_id=gateway_id,
                device_id=device_id,
                rule_id=rule_id if isinstance(rule_id, str) else None,
                level=level,
                message=message,
                metrics_snapshot=metrics_snapshot,
                event_ts=event_ts,
                received_at=received_at,
            ))
            if message_id is not None:
                session.add(ProcessedMessage(
                    message_id=message_id,
                    device_id=gateway_id,
                    processed_at=received_at,
                ))
            await session.commit()
            logger.info("告警已保存: %s level=%s", alert_id, level)

    async def _handle_discovery(
        self,
        gateway_id: str,
        node_id: str,
        payload: dict[str, Any],
        retained: bool = False,
    ) -> None:
        """处理设备发现/能力上报。

        统一信封 data：device / event / capabilities / fw_version / zb_addr。
        目前能力由 capabilities.py 从指标动态推导，这里主要做设备注册与
        日志记录；``capabilities`` 字段作为余量预留。
        """
        msg_type, data, message_id, ts = parse_envelope(
            payload, fallback_type="discovery"
        )
        _ = (msg_type, message_id, ts, retained)

        # data 里可能带完整 device（短标识），否则用 topic 的 node_id
        device_short = data.get("device")
        if isinstance(device_short, str) and device_short:
            node_id = device_short
        if not node_id:
            logger.warning("discovery 缺少设备标识: %s", gateway_id)
            return
        device_id = f"{gateway_id}-{node_id}"

        event = data.get("event")
        if event not in ("joined", "left", "capability_changed"):
            event = "joined"

        capabilities = data.get("capabilities")
        fw_version = data.get("fw_version")

        async with async_session_factory() as session:
            device = await session.get(Device, device_id)
            if device is None:
                await self._ensure_device(
                    session, device_id, node_id, "sensor", gateway_id
                )
                device = await session.get(Device, device_id)

            if event == "left":
                device.status = "offline"
            else:
                device.status = "online"
                if not retained:
                    device.last_seen = datetime.now()
            await session.commit()

        logger.info(
            "设备发现: %s event=%s capabilities=%s fw=%s",
            device_id, event, capabilities, fw_version or "",
        )

    async def _handle_rule_ack(
        self,
        gateway_id: str,
        payload: dict[str, Any],
        retained: bool = False,
    ) -> None:
        """处理规则回执 rule_ack，更新 Rule 状态。"""
        msg_type, data, message_id, ts = parse_envelope(
            payload, fallback_type="rule_ack"
        )
        _ = (msg_type, message_id, ts, retained)

        rule_id = data.get("rule_id")
        version = data.get("version")
        status = data.get("status")
        message = data.get("message")

        if not isinstance(rule_id, str) or not rule_id:
            logger.warning("rule_ack 缺少 rule_id: %s", gateway_id)
            return

        async with async_session_factory() as session:
            rule = await session.get(Rule, rule_id)
            if rule is None:
                logger.info("rule_ack 无对应规则: %s", rule_id)
                return
            if isinstance(version, int):
                rule.version = version
            # status 枚举：active/disabled/conflict/error/deleted
            if status == "deleted":
                rule.deleted = True
                rule.enabled = False
            elif status == "disabled":
                rule.enabled = False
            elif status == "active":
                rule.enabled = True
            elif status == "error" or status == "conflict":
                logger.warning("规则回执异常: %s status=%s message=%s",
                               rule_id, status, message)
            else:
                logger.warning(
                    "rule_ack 未知状态，保持 enabled 不变: %s status=%s",
                    rule_id,
                    status,
                )
            await session.commit()
            logger.info("规则回执已更新: %s status=%s", rule_id, status)

    async def _handle_rule_event(
        self,
        gateway_id: str,
        payload: dict[str, Any],
        retained: bool = False,
    ) -> None:
        """处理网关本地规则执行事件，幂等写入 RuleExecution。"""
        msg_type, data, message_id, ts = parse_envelope(
            payload, fallback_type="rule_event"
        )
        _ = (msg_type, message_id, retained)

        execution_id = data.get("execution_id")
        rule_id = data.get("rule_id")
        status = data.get("status", "dispatched")
        if (
            not isinstance(execution_id, str)
            or not execution_id
            or len(execution_id) > 80
        ):
            logger.warning("rule_event 缺少 execution_id: %s", gateway_id)
            return
        if not isinstance(rule_id, str) or not 1 <= len(rule_id) <= 80:
            logger.warning("rule_event 缺少 rule_id: %s", gateway_id)
            return
        if status not in RULE_EXECUTION_STATUSES:
            logger.warning(
                "rule_event 非法 status: %s (%s)", status, execution_id
            )
            return

        actions = data.get("actions")
        results = data.get("results")
        snapshot = data.get("trigger_snapshot")
        condition = data.get("trigger_condition")
        if actions is not None and (
            not isinstance(actions, list)
            or len(actions) > RULE_EVENT_MAX_ACTIONS
            or any(not isinstance(item, dict) for item in actions)
        ):
            logger.warning("rule_event actions 非法: %s", execution_id)
            return
        if results is not None and (
            not isinstance(results, list)
            or len(results) > RULE_EVENT_MAX_ACTIONS
            or any(not isinstance(item, dict) for item in results)
        ):
            logger.warning("rule_event results 非法: %s", execution_id)
            return
        if snapshot is not None and not isinstance(snapshot, dict):
            logger.warning("rule_event snapshot 非对象: %s", execution_id)
            return
        if condition is not None and not isinstance(condition, dict):
            logger.warning(
                "rule_event trigger_condition 非对象: %s", execution_id
            )
            condition = None

        trigger_device = data.get("trigger_device")
        if trigger_device is not None and (
            not isinstance(trigger_device, str)
            or not trigger_device
            or len(trigger_device) > 64
        ):
            logger.warning(
                "rule_event trigger_device 非法: %s", execution_id
            )
            return

        error = data.get("error")
        if not isinstance(error, str):
            error = None
        else:
            error = error[:255]

        version = data.get("rule_version")
        if not isinstance(version, int) or isinstance(version, bool):
            version = None
        uptime = data.get("gw_uptime_ms")
        if not isinstance(uptime, int) or isinstance(uptime, bool):
            uptime = None

        received_at = datetime.now()
        async with async_session_factory() as session:
            existing = await session.scalar(
                select(RuleExecution.id).where(
                    RuleExecution.execution_id == execution_id
                )
            )
            if existing is not None:
                logger.info(
                    "忽略重复 rule_event: %s", execution_id
                )
                return

            session.add(
                RuleExecution(
                    execution_id=execution_id,
                    gateway_id=gateway_id,
                    rule_id=rule_id,
                    rule_version=version,
                    trigger_device=trigger_device,
                    trigger_snapshot=snapshot,
                    trigger_condition=condition,
                    actions=actions,
                    results=results,
                    status=status,
                    error=error,
                    gw_uptime_ms=uptime,
                    event_ts=ts,
                    received_at=received_at,
                )
            )
            await record_rule_action_commands(
                session,
                gateway_id,
                rule_id,
                execution_id,
                actions,
                results,
                received_at,
            )
            await session.commit()
            logger.info(
                "规则执行已记录: %s rule=%s status=%s",
                execution_id, rule_id, status,
            )

    async def publish_command(
        self,
        device_id: str,
        command: str,
        payload: Optional[dict[str, Any]] = None,
        request_id: Optional[str] = None,
    ) -> bool:
        """发布命令到设备"""
        if not self.client:
            logger.error("MQTT 客户端未连接")
            return False

        try:
            topic = device_command_topic(settings.MQTT_TOPIC_PREFIX, device_id)
            if topic is None:
                logger.error("无效的设备ID: %s", device_id)
                return False

            message = {
                "command": command,
                "payload": payload or {},
                "ts": datetime.now().isoformat(),
            }
            if request_id:
                message["request_id"] = request_id
            # QoS1：命令至少送达 broker 一次，失败由上层记录为 failed。
            await self.client.publish(
                topic, json.dumps(message).encode(), qos=1
            )
            logger.info("命令已发送: %s -> %s", device_id, command)
            return True

        except Exception:
            logger.exception("发送命令失败: %s", device_id)
            return False


# 全局 MQTT 服务实例
mqtt_service = MQTTService()
