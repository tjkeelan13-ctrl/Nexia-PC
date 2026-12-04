"""Check the shipped one-bit Discord readiness test using in-memory pages only."""
import os
import shutil
from pathlib import Path

from playwright.sync_api import sync_playwright


def run():
    probe = (Path(__file__).resolve().parents[1] / "DiscordControls.js").read_text()
    with sync_playwright() as playwright:
        browser = playwright.chromium.launch(executable_path=os.environ.get("CHROMIUM") or shutil.which("chromium"))
        page = browser.new_page(viewport={"width": 960, "height": 540})
        # No connection is made to Discord. Use its origin to exercise the same
        # JavaScript origin guard and the real browser's hit-test behavior.
        page.route("**/*", lambda route: route.fulfill(content_type="text/html", body="<body></body>"))
        page.goto("https://discord.com/login")
        for content, ready in [
            ("", False),
            ('<main id="app-mount"><i role="progressbar">Loading</i></main>', False),
            ('<button>Outside the client</button><div id="app-mount"></div>', False),
            ('<div id="app-mount"><input type="hidden"><button disabled>Go</button></div>', False),
            ('<div id="app-mount" style="opacity:0"><button>Hidden</button></div>', False),
            ('<div id="app-mount"><button style="position:absolute;left:1100px">Outside</button></div>', False),
            ('<div id="app-mount"><button>Behind</button><div style="position:fixed;inset:0"></div></div>', False),
            ('<div id="app-mount"><form><input type="password"></form></div>', True),
            ('<div id="app-mount"><div role="button"><span>Open</span></div></div>', True),
        ]:
            page.set_content(content)
            assert page.evaluate(probe) is ready, content
        page.goto("https://example.test/")
        page.set_content('<div id="app-mount"><button>Unrelated</button></div>')
        assert page.evaluate(probe) is False
        browser.close()
    print("Discord readiness recognized visible controls and rejected empty, loading, occluded and unrelated pages.")


if __name__ == "__main__":
    run()
