"""Screenshots of every HMI screen against a running crewd, with a headless
browser (Playwright). Used by the pipeline run (--screens DIR) so the images
show the real processes after a real (simulated) break.

Also checks each screen rendered without a page error and returns what it saw.
"""
from __future__ import annotations

import os

SCREENS = [("network", "/network"), ("fall-clock", "/fall"), ("phasors", "/phasors"), ("events", "/events"),
           ("lockout", "/lockout"), ("ticket", "/ticket"), ("evidence", "/evidence"), ("coverage", "/coverage")]


def shoot(base: str, out_dir: str, feeder: int = 1) -> list[dict]:
    from playwright.sync_api import sync_playwright
    os.makedirs(out_dir, exist_ok=True)
    seen = []
    with sync_playwright() as p:
        b = p.chromium.launch()
        for size, suffix in (({"width": 1920, "height": 1080}, ""),):
            ctx = b.new_context(viewport=size, device_scale_factor=1)
            page = ctx.new_page()
            errors: list[str] = []
            page.on("pageerror", lambda e: errors.append(str(e)))
            for name, path in SCREENS:
                n0 = len(errors)
                page.goto(f"{base}{path}?f={feeder}", wait_until="load")
                page.wait_for_timeout(2500)        # live data, waves, the fall clock's replay
                file = os.path.join(out_dir, f"{name}{suffix}.png")
                page.screenshot(path=file, full_page=name in ("events", "evidence", "lockout"))
                try:
                    text = page.inner_text("main", timeout=3000)[:400]
                except Exception:      # the app did not render a screen: the page errors say why
                    text = ""
                    errors.append(f"{name}: no screen rendered")
                seen.append({"screen": name, "file": file, "errors": errors[n0:], "text": text})
            ctx.close()
        # the crew ticket on a phone
        ctx = b.new_context(viewport={"width": 390, "height": 844}, device_scale_factor=2, is_mobile=True)
        page = ctx.new_page()
        errors = []
        page.on("pageerror", lambda e: errors.append(str(e)))
        page.goto(f"{base}/ticket?f={feeder}", wait_until="load")
        page.wait_for_timeout(2000)
        file = os.path.join(out_dir, "ticket-phone.png")
        page.screenshot(path=file, full_page=True)
        try:
            text = page.inner_text("main", timeout=3000)[:400]
        except Exception:
            text = ""
            errors.append("ticket-phone: no screen rendered")
        seen.append({"screen": "ticket-phone", "file": file, "errors": errors, "text": text})
        ctx.close()
        b.close()
    return seen
