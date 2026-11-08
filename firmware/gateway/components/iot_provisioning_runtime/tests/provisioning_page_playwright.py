import json
from pathlib import Path

from playwright.sync_api import sync_playwright


PAGE_URL = "http://127.0.0.1:8137/iot_provisioning_page.html"
SCREENSHOT_DIR = Path("tools/tests")


def main() -> None:
    state = {"name": "waiting", "test_id": None}
    console_errors: list[str] = []
    page_errors: list[str] = []

    def status_route(route):
        route.fulfill(
            status=200,
            content_type="application/json",
            body=json.dumps(
                {
                    "state": state["name"],
                    "ap_ssid": "IoT-Home-3F9A",
                    "firmware_version": "mvp-1",
                    "can_commit": state["name"] == "test_passed",
                    "test_expires_at": None,
                    "tests": {
                        "input": "passed",
                        "wifi": "passed"
                        if state["name"] in ("test_passed", "committed")
                        else "pending",
                        "mqtt": "passed"
                        if state["name"] in ("test_passed", "committed")
                        else "pending",
                    },
                    "errors": [],
                }
            ),
        )

    def test_route(route):
        payload = route.request.post_data_json
        assert payload["wifi_ssid"] == "HomeWiFi"
        assert payload["mqtt_host"] == "mqtt.example.com"
        assert "wifi_secret" not in payload
        state["name"] = "test_passed"
        state["test_id"] = "tmp-ui0001"
        route.fulfill(
            status=202,
            content_type="application/json",
            body=json.dumps({"test_id": "tmp-ui0001", "state": "testing"}),
        )

    def commit_route(route):
        payload = route.request.post_data_json
        assert payload["test_id"] == "tmp-ui0001"
        state["name"] = "committed"
        route.fulfill(
            status=200,
            content_type="application/json",
            body=json.dumps({"state": "committed", "can_commit": False}),
        )

    def cancel_route(route):
        state["name"] = "waiting"
        state["test_id"] = None
        route.fulfill(
            status=200,
            content_type="application/json",
            body=json.dumps({"state": "waiting"}),
        )

    SCREENSHOT_DIR.mkdir(parents=True, exist_ok=True)

    with sync_playwright() as playwright:
        browser = playwright.chromium.launch(headless=True)
        page = browser.new_page(viewport={"width": 1280, "height": 900})
        page.on(
            "console",
            lambda message: console_errors.append(message.text)
            if message.type == "error"
            else None,
        )
        page.on("pageerror", lambda error: page_errors.append(str(error)))
        page.route("**/api/provision/status", status_route)
        page.route("**/api/provision/test", test_route)
        page.route("**/api/provision/commit", commit_route)
        page.route("**/api/provision/cancel", cancel_route)

        page.goto(PAGE_URL)
        page.wait_for_load_state("networkidle")
        page.locator("#wifiSsid").fill("HomeWiFi")
        page.locator("#wifiPassword").fill("wifi_secret")
        page.locator("#mqttHost").fill("mqtt.example.com")
        page.locator("#mqttUsername").fill("gateway")
        page.locator("#mqttPassword").fill("mqtt_secret")
        page.get_by_role("button", name="测试连接").click()
        page.get_by_text("连接测试通过").wait_for()
        assert page.locator("#commitButton").is_enabled()
        page.screenshot(
            path=str(SCREENSHOT_DIR / "provisioning_page_desktop_20261108.png"),
            full_page=True,
        )
        page.get_by_role("button", name="保存配置").click()
        page.get_by_text("配置已保存").wait_for()

        state["name"] = "waiting"
        state["test_id"] = None
        mobile = browser.new_page(viewport={"width": 390, "height": 844})
        mobile.on(
            "console",
            lambda message: console_errors.append(message.text)
            if message.type == "error"
            else None,
        )
        mobile.on("pageerror", lambda error: page_errors.append(str(error)))
        mobile.route("**/api/provision/status", status_route)
        mobile.route("**/api/provision/test", test_route)
        mobile.route("**/api/provision/commit", commit_route)
        mobile.route("**/api/provision/cancel", cancel_route)
        mobile.goto(PAGE_URL)
        mobile.wait_for_load_state("networkidle")
        mobile.screenshot(
            path=str(SCREENSHOT_DIR / "provisioning_page_mobile_20261108.png"),
            full_page=True,
        )
        assert mobile.locator("h1").is_visible()
        assert mobile.locator("#testButton").is_visible()
        browser.close()

    if console_errors or page_errors:
        raise RuntimeError(
            f"browser errors: console={console_errors}, page={page_errors}"
        )
    print("provisioning page browser flow passed")


if __name__ == "__main__":
    main()
