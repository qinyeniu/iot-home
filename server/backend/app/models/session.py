"""
数据库会话管理
使用 SQLAlchemy 2.0 异步引擎
带重连机制，等待 MySQL 就绪
"""

import asyncio
import logging
from sqlalchemy.ext.asyncio import create_async_engine, AsyncSession, async_sessionmaker
from app.config import settings

logger = logging.getLogger(__name__)

# 创建异步引擎：
# - 池上限 5+5=10，给 MySQL max_connections 留出 Grafana/健康检查余量；
# - pool_pre_ping 处理 MySQL 重启后的死连接；
# - pool_timeout 让连接耗尽时快速失败，而不是无限挂起 API。
engine = create_async_engine(
    settings.database_url,
    echo=False,
    pool_size=5,
    max_overflow=5,
    pool_timeout=10,
    pool_pre_ping=True,
    pool_recycle=1800
)

# SQLAlchemy 2.0.31 的 pymysql 方言在 pre-ping 时调用 ping()，
# 但 aiomysql 0.2.0 的异步适配器要求 ping(reconnect)。
# 置位后方言会调用 ping(False)，只探测连接，不自动重连。
if engine.sync_engine.dialect.driver == "aiomysql":
    engine.sync_engine.dialect._send_false_to_ping = True

# 创建异步会话工厂
async_session_factory = async_sessionmaker(
    engine,
    class_=AsyncSession,
    expire_on_commit=False
)


async def get_session() -> AsyncSession:
    """获取数据库会话（依赖注入用）"""
    async with async_session_factory() as session:
        try:
            yield session
        finally:
            await session.close()


async def init_db(max_retries=30, retry_interval=2):
    """初始化数据库表（如果不存在），带重试机制"""
    from app.models.database import Base

    for attempt in range(1, max_retries + 1):
        try:
            async with engine.begin() as conn:
                await conn.run_sync(Base.metadata.create_all)
            logger.info("数据库表初始化成功")
            return
        except Exception as e:
            if attempt < max_retries:
                logger.warning(f"等待 MySQL 就绪... ({attempt}/{max_retries}): {e}")
                await asyncio.sleep(retry_interval)
            else:
                logger.error(f"MySQL 连接失败，已重试 {max_retries} 次: {e}")
                raise


async def close_db():
    """关闭数据库连接"""
    await engine.dispose()
