#!/usr/bin/env python3
"""Exercise the local Vue app against the deployed FastAPI without changing Vite config."""

from __future__ import annotations

import json
import re
import time
from pathlib import Path
from urllib.error import HTTPError, URLError
from urllib.parse import urlsplit
from urllib.request import ProxyHandler, Request, build_opener

from playwright.sync_api import sync_playwright


ROOT = Path(__file__).resolve().parents[2]
REMOTE_BASE = "http://8.163.110.27:8000"
DEVICE_ID = "gw-001-zb-c49d"
SCREENSHOT_DIR = ROOT / "tools" / "tests"
last_command_response: dict | None = None
OPENER = build_opener(ProxyHandler({}))


def proxy_api(route) -> None:
    global last_command_response
    request = route.request
    parsed = urlsplit(request.url)
    target = REMOTE_BASE + parsed.path
    if parsed.query:
        target += "?" + parsed.query

    headers = {
        key: value
        for key, value in request.headers.items()
        if key.lower() not in {"host", "content-length", "origin", "referer"}
    }
    headers["Accept-Encoding"] = "identity"
    payload = request.post_data_buffer
    upstream = Request(target, data=payload, headers=headers, method=request.method)

    try:
        response = OPENER.open(upstream, timeout=60)
        status = response.status
        body = response.read()
        content_type = response.headers.get("Content-Type", "application/json")
    except HTTPError as exc:
        status = exc.code
        body = exc.read()
        content_type = exc.headers.get("Content-Type", "application/json")
    except URLError as exc:
        status = 504
        body = json.dumps({"detail": f"upstream unavailable: {exc.reason}"}).encode("utf-8")
        content_type = "application/json"

    if request.method == "POST" and parsed.path.endswith("/commands") and status == 200:
        last_command_response = json.loads(body.decode("utf-8"))

    route.fulfill(
        status=status,
        headers={"Content-Type": content_type},
        body=body,
    )


def fetch_commands() -> list[dict]:
    with OPENER.open(
        f"{REMOTE_BASE}/api/commands?device_id={DEVICE_ID}&limit=5",
        timeout=45,
    ) as response:
        return json.loads(response.read().decode("utf-8"))


def main() -> None:
    SCREENSHOT_DIR.mkdir(parents=True, exist_ok=True)
    console_errors: list[str] = []
    page_errors: list[str] = []

    with sync_playwright() as playwright:
        browser = playwright.chromium.launch(headless=True)
        context = browser.new_context(viewport={"width": 1440, "height": 900})
        context.add_init_script("localStorage.setItem('token', 'frontend-live-check')")
        page = context.new_page()
        page.set_default_timeout(60000)
        page.route(re.compile(r"^http://127\.0\.0\.1:5173/api/"), proxy_api)
        page.on("console", lambda msg: console_errors.append(msg.text) if msg.type == "error" else None)
        page.on("pageerror", lambda exc: page_errors.append(str(exc)))

        page.goto("http://127.0.0.1:5173/dashboard", wait_until="networkidle")
        page.screenshot(path=str(SCREENSHOT_DIR / "frontend_dashboard_recon_20261108.png"), full_page=True)
        print(
            json.dumps(
                {
                    "url": page.url,
                    "title": page.title(),
                    "body": page.locator("body").inner_text()[:2000],
                    "console_errors": console_errors,
                    "page_errors": page_errors,
                },
                ensure_ascii=False,
                indent=2,
            )
        )
        page.get_by_text("设备列表", exact=True).wait_for()
        page.get_by_text("zb-c49d", exact=True).wait_for()
        page.get_by_text("在线", exact=True).first.wait_for()
        page.screenshot(path=str(SCREENSHOT_DIR / "frontend_dashboard_20261108.png"), full_page=True)

        page.goto(
            f"http://127.0.0.1:5173/control?device={DEVICE_ID}",
            wait_until="networkidle",
        )
        page.get_by_text(f"当前设备：{DEVICE_ID}", exact=False).wait_for()
        switch = page.locator(".el-switch").first
        if "is-checked" in (switch.get_attribute("class") or ""):
            switch.click()
        page.get_by_role("button", name="下发命令").click()
        page.get_by_text("命令已下发", exact=False).first.wait_for()
        page.get_by_text("commandId=", exact=False).first.wait_for()
        page.screenshot(path=str(SCREENSHOT_DIR / "frontend_control_20261108.png"), full_page=True)

        if not last_command_response:
            raise RuntimeError("前端命令请求未得到 200 响应")
        command_id = last_command_response.get("id")
        if not command_id:
            raise RuntimeError(f"命令响应缺少 id: {last_command_response}")

        acknowledged = None
        deadline = time.monotonic() + 40
        while time.monotonic() < deadline:
            for command in fetch_commands():
                if command.get("id") == command_id:
                    acknowledged = command
                    break
            if acknowledged and acknowledged.get("status") == "acknowledged":
                break
            time.sleep(2)

        if not acknowledged or acknowledged.get("status") != "acknowledged":
            raise RuntimeError(f"命令 {command_id} 未在窗口内 ACK: {acknowledged}")

        if page_errors:
            raise RuntimeError(f"页面异常: {page_errors}")
        relevant_console_errors = [
            text for text in console_errors
            if "favicon" not in text.lower()
        ]
        if relevant_console_errors:
            raise RuntimeError(f"控制台错误: {relevant_console_errors}")

        print(json.dumps({
            "dashboard": "ok",
            "control": "ok",
            "command_id": command_id,
            "command_status": acknowledged.get("status"),
            "screenshots": [
                str(SCREENSHOT_DIR / "frontend_dashboard_20261108.png"),
                str(SCREENSHOT_DIR / "frontend_control_20261108.png"),
            ],
        }, ensure_ascii=False, indent=2))

        browser.close()


if __name__ == "__main__":
    main()
