"""
REST API 认证。
使用简单 API Key（请求头 X-API-Key）保护云 FastAPI 端点，
供本地 Spring Boot 业务后端调用。

- 未配置 API_KEYS 时（本地开发/无 .env）不启用认证，保持向后兼容；
- 配置后所有 /api 端点必须携带有效的 X-API-Key。
"""

from typing import Optional
from fastapi import Header, HTTPException, status

from app.config import settings


def _valid_keys() -> set[str]:
    """从配置解析有效的 API Key 集合。"""
    return {key.strip() for key in settings.API_KEYS.split(",") if key.strip()}


async def require_api_key(
    x_api_key: Optional[str] = Header(None, alias="X-API-Key"),
) -> None:
    """FastAPI 依赖：校验 X-API-Key。"""
    valid_keys = _valid_keys()
    # 开发模式：未配置任何 key 时放行，方便本地测试与无 .env 启动。
    if not valid_keys:
        return
    if not x_api_key or x_api_key not in valid_keys:
        raise HTTPException(
            status_code=status.HTTP_401_UNAUTHORIZED,
            detail="无效或缺失的 API Key",
            headers={"WWW-Authenticate": "ApiKey"},
        )
