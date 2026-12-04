"""Exercise the standalone headset fixture with local Chromium and a synthetic microphone."""
import functools
import math
import os
import shutil
import struct
import tempfile
import threading
import time
import wave
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from playwright.sync_api import expect, sync_playwright


class LocalHandler(SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass


def run():
    folder = Path(__file__).resolve().parent
    chromium = os.environ.get("CHROMIUM") or shutil.which("chromium") or shutil.which("google-chrome")
    server = ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(LocalHandler, directory=folder))
    origin = f"http://127.0.0.1:{server.server_port}"
    insecure = f"http://probe.test:{server.server_port}"
    threading.Thread(target=server.serve_forever, daemon=True).start()

    try:
        with tempfile.TemporaryDirectory() as tmp, sync_playwright() as pw:
            tone = Path(tmp, "synthetic.wav")
            with wave.open(str(tone), "wb") as wav:
                wav.setparams((1, 2, 48000, 0, "NONE", ""))
                wav.writeframes(b"".join(struct.pack("<h", int(8192 * math.sin(i * math.tau * 440 / 48000)))
                                         for i in range(48000)))
            browser = pw.chromium.launch(executable_path=chromium, args=[
                "--use-fake-device-for-media-stream", f"--use-file-for-fake-audio-capture={tone}",
                "--no-proxy-server", "--host-resolver-rules=MAP probe.test 127.0.0.1",
            ])
            ctx = browser.new_context()
            ctx.grant_permissions(["microphone"], origin=origin)
            page = ctx.new_page()
            page.set_viewport_size({"width": 1280, "height": 720})
            def wait_for(expression):
                deadline = time.monotonic() + 5
                while not page.evaluate(expression):
                    if time.monotonic() >= deadline:
                        raise AssertionError(expression)
                    page.wait_for_timeout(50)

            requests = []
            page.on("request", lambda r: requests.append(r.url))
            page.add_init_script("""
                window.reported = [];
                window.chrome = window.chrome || {};
                window.chrome.webview = {postMessage: state => reported.push(state)};
            """)
            page.goto(origin + "/")
            expect(page.locator("#rtc")).to_have_text("Available")
            expect(page.locator("#opus")).to_have_text("Advertised")
            expect(page.locator("#status")).to_have_text("Ready.")
            # Test-only observers retain synthetic tracks to verify their real state.
            page.evaluate("""() => {
                window.tracks = []; window.mics = 0; window.outputs = 0; window.hold = false;
                // Observe ordering at the actual DOM entry point. A platform
                // dialog can be open long after the original gesture expires.
                window.activationPath = [];
                const resumeAudio = AudioContext.prototype.resume;
                AudioContext.prototype.resume = function() {
                    activationPath.push(navigator.userActivation.isActive ? 'resume-active' : 'resume-inactive');
                    return resumeAudio.call(this);
                };
                const get = navigator.mediaDevices.getUserMedia.bind(navigator.mediaDevices);
                navigator.mediaDevices.getUserMedia = async options => {
                    activationPath.push('request'); mics++; const stream = await get(options); tracks.push(...stream.getTracks());
                    if (hold) await new Promise(resolve => window.releaseMic = resolve);
                    return stream;
                };
                const connect = AudioNode.prototype.connect;
                AudioNode.prototype.connect = function(node, ...rest) {
                    if (node instanceof AudioDestinationNode) outputs++;
                    return connect.call(this, node, ...rest);
                };
                window.pressed = 0; window.padPresent = true;
                Object.defineProperty(navigator, 'getGamepads', {value: () => padPresent ? [{
                    mapping:'standard', connected:true,
                    buttons:Array.from({length:16}, (_,i) => ({pressed:i===pressed}))
                }] : []});
            }""")
            page.wait_for_timeout(220)
            assert page.evaluate("mics === 0")  # A was held on initial detection
            page.evaluate("padPresent = false")
            page.wait_for_timeout(220)
            page.evaluate("padPresent = true")
            page.wait_for_timeout(220)
            assert page.evaluate("mics === 0")  # A was held on reconnect
            page.evaluate("pressed = -1")
            page.wait_for_timeout(220)
            assert page.locator("dl").bounding_box()["y"] + page.locator("dl").bounding_box()["height"] <= 720
            page.locator("#start").focus()
            page.keyboard.press("Enter")
            expect(page.locator("#status")).to_contain_text("Listening")
            wait_for("document.getElementById('level').value > 0")
            assert page.evaluate("activationPath.join(',') === 'resume-active,request'")
            if os.environ.get("PROBE_SCREENSHOT"):
                page.screenshot(path=os.environ["PROBE_SCREENSHOT"], animations="disabled")
            page.keyboard.press("Escape")
            assert page.evaluate("tracks[0].readyState === 'ended' && document.querySelector('meter').value === 0")

            # Raw A can arrive before the Xbox pointer delivers the trusted click.
            # Polling and synthetic clicks must leave the request available to that click.
            def pad(index):
                page.evaluate("(index) => window.pressed = index", index)
                page.wait_for_timeout(220)

            pad(14)
            assert page.evaluate("mics === 1")
            pad(0)
            page.evaluate("document.querySelector('#start').click()")
            page.dispatch_event("#start", "keydown", {"key": "GamepadA"})
            assert page.evaluate("mics === 1 && reported.at(-1) === 'headset_input'")
            page.locator("#start").click()
            expect(page.locator("#status")).to_contain_text("Listening")
            assert page.evaluate("mics === 2")
            pad(15)
            expect(page.locator("#stop")).to_be_focused()
            page.keyboard.press("Enter")
            expect(page.locator("#status")).to_have_text("Stopped.")
            assert page.evaluate("tracks[1].readyState === 'ended'")
            pad(14)
            page.keyboard.press("Enter")
            expect(page.locator("#status")).to_contain_text("Listening")
            pad(1)
            expect(page.locator("#status")).to_have_text("Stopped.")
            pad(-1)

            # Stop before the permission/stream promise resolves; the late track must be released.
            page.evaluate("hold = true")
            page.locator("#start").click()
            wait_for("typeof window.releaseMic === 'function'")
            page.locator("#stop").click()
            page.evaluate("releaseMic(); hold = false")
            wait_for("tracks.every(t => t.readyState === 'ended')")
            assert page.evaluate("outputs === 0")

            # Bound both permission and Web Audio startup independently. A late
            # permission grant must release its track without opening the meter.
            page.evaluate("""window.schedule = window.setTimeout.bind(window);
                window.setTimeout = (fn, ms, ...rest) => schedule(fn, ms === 30000 || ms === 8000 ? 500 : ms, ...rest);
                hold = true; delete window.releaseMic;""")
            page.locator("#start").click()
            wait_for("typeof releaseMic === 'function'")
            expect(page.locator("html")).to_have_attribute("data-lab-media", "headset_timeout")
            page.evaluate("releaseMic(); hold = false")
            wait_for("tracks.every(t => t.readyState === 'ended')")
            page.evaluate("""() => { window.originalResume = AudioContext.prototype.resume;
                AudioContext.prototype.resume = () => new Promise(() => {}); }""")
            page.locator("#start").click()
            expect(page.locator("html")).to_have_attribute("data-lab-media", "headset_resume_timeout")
            wait_for("tracks.every(t => t.readyState === 'ended')")
            assert page.evaluate("""reported.includes('headset_permission') && reported.includes('headset_opening_meter') &&
                reported.includes('headset_timeout') && reported.includes('headset_resume_timeout')""")
            page.evaluate("() => { AudioContext.prototype.resume = originalResume; window.setTimeout = schedule; }")

            # A permission sheet may temporarily hide and then restore the page.
            # Hold a real stream until after the simulated cover. A late stream
            # delivered while still hidden must be released without using audio.
            page.evaluate("""() => {
                window.coverPage = hidden => {
                    Object.defineProperty(document, 'hidden', {value:hidden, configurable:true});
                    document.dispatchEvent(new Event('visibilitychange'));
                };
            }""")
            for restore in [True, False]:
                page.evaluate("hold = true; delete window.releaseMic")
                page.locator("#start").click()
                wait_for("typeof window.releaseMic === 'function'")
                page.evaluate("coverPage(true)")
                if restore:
                    page.evaluate("coverPage(false)")
                page.evaluate("releaseMic(); hold = false")
                if restore:
                    expect(page.locator("#status")).to_contain_text("Listening")
                    page.evaluate("coverPage(true)")
                else:
                    expect(page.locator("#status")).to_contain_text("hidden")
                wait_for("tracks.every(t => t.readyState === 'ended')")
                page.evaluate("coverPage(false)")
            page.evaluate("delete document.hidden")

            # A real navigation triggers the fixture's pagehide handler before the observer.
            page.locator("#start").click()
            expect(page.locator("#status")).to_contain_text("Listening")
            # Store the assertion only in the test tab's session storage. DevTools console events can disappear with a torn-down page.
            page.evaluate("""window.addEventListener('pagehide', () => {
                sessionStorage.setItem('cleanup-test', JSON.stringify([tracks.every(t => t.readyState === 'ended'), outputs]));
            })""")
            page.goto(origin + "/?closed")
            receipt = page.evaluate("sessionStorage.getItem('cleanup-test')")
            assert receipt == "[true,0]", receipt
            page.goto(insecure + "/")
            expect(page.locator("#status")).to_contain_text("secure origin")
            expect(page.locator("#start")).to_have_attribute("aria-disabled", "true")
            assert page.evaluate("!window.isSecureContext")
            assert set(requests) == {origin + "/", origin + "/?closed", insecure + "/"}
            # A restricted embedding can withhold capabilities or deny the mic.
            restricted = ctx.new_page()
            restricted.add_init_script("""
                Object.defineProperty(window, 'RTCRtpReceiver', {value: undefined});
                Object.defineProperty(window, 'RTCPeerConnection', {value: undefined});
                if (navigator.mediaDevices) navigator.mediaDevices.getUserMedia = async () => {
                    throw new DOMException('', 'NotAllowedError');
                };
            """)
            restricted.goto(origin + "/")
            expect(restricted.locator("#rtc")).to_have_text("Unavailable")
            expect(restricted.locator("#opus")).to_have_text("Unreported")
            restricted.locator("#start").click()
            expect(restricted.locator("#status")).to_contain_text("Microphone access was denied")
            for reason, expected in [("NotFoundError", "no_device"), ("NotReadableError", "device_error"), ("NotSupportedError", "unsupported")]:
                restricted.evaluate("""(name) => { navigator.mediaDevices.getUserMedia =
                    async () => { throw new DOMException('', name) }; }""", reason)
                restricted.locator("#start").click()
                expect(restricted.locator("html")).to_have_attribute("data-lab-media", "headset_" + expected)
            browser.close()
    finally:
        server.shutdown()
        server.server_close()
    print("PASS: microphone meter, trusted activation, gamepad focus and stop, permission sheet lifecycle, navigation cleanup, secure origin, local-only traffic, zero playback")


if __name__ == "__main__":
    run()
