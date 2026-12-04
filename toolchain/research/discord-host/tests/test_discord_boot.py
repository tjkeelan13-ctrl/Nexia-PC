"""Exercise the shipped document-start observer before any simulated client code."""
import os
from pathlib import Path
import shutil

from playwright.sync_api import sync_playwright

ROOT = Path(__file__).resolve().parents[1]


def run():
    with sync_playwright() as p:
        browser = p.chromium.launch(executable_path=os.environ.get("CHROMIUM") or shutil.which("chromium"))
        page = browser.new_page()
        page.add_init_script(path=ROOT / "DiscordBoot.js")
        fixture = ""
        def respond(route):
            if route.request.resource_type == "script":
                route.abort()
            elif route.request.frame.parent_frame:
                route.fulfill(content_type="text/html", body="<body></body>")
            else:
                route.fulfill(content_type="text/html", body=fixture)
        page.route("**/*", respond)
        sample = "window.__nexiaDiscordBoot()"
        page.goto("https://discord.com/app")
        assert page.evaluate(sample) & (2 | 4 | 8 | 64 | 128 | 256) == 2
        fixture = ('<div id="app-mount"><button>Test</button></div>'
                   '<script src="/fixture-only.js"></script><script>throw new Error("fixture")</script>')
        page.goto("https://discord.com/login")
        page.wait_for_function("window.__nexiaDiscordBoot() & 32")
        flags = page.evaluate(sample)
        assert flags == 2 | 4 | 8 | 16 | 32 | 64 | 128, flags
        page.locator("button").click()
        assert page.evaluate(sample) & 256
        page.goto("https://discord.com/login")
        assert not page.evaluate(sample) & 256
        page.goto("https://decorative.example/")
        assert page.evaluate("typeof window.__nexiaDiscordBoot") == "undefined"
        fixture = '<iframe src="https://discord.com/subframe"></iframe>'
        page.goto("https://example.test/")
        # The frame keeps a trusted hostname but is embedded in an unrelated page.
        assert page.frames[1].evaluate("typeof window.__nexiaDiscordBoot") == "undefined"
        browser.close()
    print("Discord boot observer distinguished document, script, paint and input signals; other origins and child frames excluded.")


if __name__ == "__main__":
    run()
