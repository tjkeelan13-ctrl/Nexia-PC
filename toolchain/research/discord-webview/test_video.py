"""Run the video fixture with real browser-local WebRTC and Chromium's fake desktop."""
import os
import shutil
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from playwright.sync_api import expect, sync_playwright


class Fixture(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path.split("?", 1)[0] != "/video.html":
            self.send_error(404)
            return
        content = Path(__file__).with_name("video.html").read_bytes()
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(content)))
        self.end_headers()
        self.wfile.write(content)

    def log_message(self, *args):
        pass


# The observers keep track objects in test memory. They do not enumerate devices,
# record frames, or inspect candidates, session descriptions, names or identifiers.
OBSERVE = """
    window.reported = [];
    window.chrome = window.chrome || {};
    const host = new EventTarget();
    host.postMessage = code => reported.push(code);
    window.chrome.webview = host;
    window.probe = {peers:[], tracks:new Set(), display:new Set(), sent:[], constraints:[],
                    userMedia:0, picker:'normal', pad:-1};
    window.RTCPeerConnection = new Proxy(RTCPeerConnection, {
        construct(target,args) {
            const pc = Reflect.construct(target,args);
            probe.peers.push(pc);
            pc.addEventListener('track', e => probe.tracks.add(e.track));
            return pc;
        }
    });
    const capture = HTMLCanvasElement.prototype.captureStream;
    HTMLCanvasElement.prototype.captureStream = function(...args) {
        const stream = capture.apply(this,args);
        stream.getTracks().forEach(t => probe.tracks.add(t));
        return stream;
    };
    const send = RTCPeerConnection.prototype.addTrack, replace = RTCRtpSender.prototype.replaceTrack;
    RTCPeerConnection.prototype.addTrack = function(track,...rest) {
        probe.sent.push(track); return send.call(this,track,...rest);
    };
    RTCRtpSender.prototype.replaceTrack = function(track) {
        probe.sent.push(track); return replace.call(this,track);
    };
    const media = navigator.mediaDevices;
    media.getUserMedia = async () => { probe.userMedia++; throw Error('unexpected user media request'); };
    const select = media.getDisplayMedia.bind(media);
    media.getDisplayMedia = async options => {
        probe.constraints.push([!!options.video, options.audio === false]);
        if (probe.picker === 'missing') throw new DOMException('', 'NotFoundError');
        if (probe.picker === 'no-track') return new MediaStream();
        if (probe.picker === 'denied') throw new DOMException('', 'NotAllowedError');
        let stream;
        if (probe.picker === 'dark' || probe.picker === 'empty') {
            const canvas = document.createElement('canvas');
            canvas.width = 64; canvas.height = 36;
            const ctx = canvas.getContext('2d');
            stream = canvas.captureStream(0);
            // The empty fixture never paints. The dark fixture sends a real
            // black frame and can later publish our changing synthetic image.
            const track = stream.getVideoTracks()[0];
            probe.paint = color => {
                ctx.fillStyle = color;
                ctx.fillRect(0, 0, canvas.width, canvas.height);
                track.requestFrame();
            };
            if (probe.picker === 'dark') probe.paint('black');
        } else stream = await select(options);
        stream.getTracks().forEach(t => { probe.display.add(t); probe.tracks.add(t); });
        if (probe.picker === 'held') await new Promise(resolve => { probe.release = resolve; });
        return stream;
    };
    Object.defineProperty(navigator, 'getGamepads', {value: () => [{
        mapping:'standard', connected:true, index:0,
        buttons:Array.from({length:16},(_,i) => ({pressed:i===probe.pad}))
    }]});
    probe.released = () => [...probe.tracks].every(t => t.readyState === 'ended') &&
        probe.peers.every(pc => pc.connectionState === 'closed');
    probe.localOnly = () => !probe.userMedia && probe.peers.every(pc =>
        pc.getConfiguration().iceServers.length === 0 &&
        pc.getSenders().every(sender => !probe.display.has(sender.track))) &&
        probe.sent.every(track => !probe.display.has(track));
    probe.decoded = async () => {
        for (const pc of probe.peers) {
            if (pc.connectionState !== 'connected') continue;
            for (const stat of (await pc.getStats()).values()) {
                if (stat.type === 'inbound-rtp' && stat.kind === 'video' && stat.framesDecoded >= 5)
                    return true;
            }
        }
        return false;
    };
    probe.frame = () => {
        const video = document.querySelector('#remote');
        if (!video || video.readyState < 2) return null;
        const canvas = document.createElement('canvas');
        canvas.width = 32; canvas.height = 24;
        const ctx = canvas.getContext('2d');
        ctx.drawImage(video,0,0,32,24);
        const pixels = ctx.getImageData(0,0,32,24).data;
        let hash = 0;
        for (const component of pixels) hash = (Math.imul(hash,31) + component) | 0;
        return hash;
    };
"""


def eventually(page, predicate, description, seconds=12):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if page.evaluate(predicate):
            return
        page.wait_for_timeout(80)
    raise AssertionError(description)


def exercise(browser, url):
    ctx = browser.new_context(viewport={"width": 1280, "height": 720})
    requests = []
    errors = []

    def route_request(route):
        requests.append(route.request.url)
        if route.request.url.split("?", 1)[0] == url:
            route.continue_()
        else:
            route.abort()

    ctx.route("**/*", route_request)
    ctx.on("page", lambda p: p.on("pageerror", lambda error: errors.append(error.name)))
    page = ctx.new_page()
    page.add_init_script(OBSERVE)
    page.goto(url)
    start, choose = page.locator("#receive-start"), page.locator("#display-start")
    state = page.locator("#display-state")
    expect(state).to_be_visible()
    expect(state).to_have_text("No screen selected")
    for code, text in [("unsupported", "unsupported on this device"), ("completed", "reports capture support"), ("failed", "could not confirm")]:
        page.evaluate("(code) => chrome.webview.dispatchEvent(new MessageEvent('message', {data:'capture_support_' + code}))", code)
        expect(page.locator("#platform-capture")).to_contain_text(text)
    expect(page.locator("#preview")).to_be_hidden()
    # Native header/footer chrome reduces the WebView below full console size.
    # Both panels and their first actions must be discoverable on first entry.
    for width, height in [(960, 540), (864, 340), (704, 350), (576, 320), (480, 300)]:
        page.set_viewport_size({"width": width, "height": height})
        for item in [start, choose, state]:
            expect(item).to_be_in_viewport(ratio=1)
    page.set_viewport_size({"width": 360, "height": 640})
    page.locator("#receive-stop").focus()
    page.keyboard.press("Tab")
    expect(choose).to_be_focused()
    expect(choose).to_be_in_viewport(ratio=1)
    page.set_viewport_size({"width": 1280, "height": 720})
    start.focus()
    # A script-generated click and a raw Gamepad A polling edge must never
    # open the system picker, even if the button has focus.
    choose.evaluate("(b) => b.click()")
    choose.focus()
    page.wait_for_timeout(150)
    page.evaluate("probe.pad = 0")
    page.wait_for_timeout(220)
    page.evaluate("probe.pad = -1")
    assert page.evaluate("!probe.constraints.length && !probe.peers.length && !probe.tracks.size && reported.at(-1) === 'screen_input'")
    for mode in ["missing", "no-track"]:
        page.evaluate("mode => probe.picker = mode", mode)
        choose.click()
        expect(state).to_have_text("No screen source")
        assert page.evaluate("reported.at(-2) === 'screen_picker' && reported.at(-1) === 'screen_no_source'")
        assert page.evaluate("probe.released()")
    page.evaluate("probe.picker = 'normal'; probe.constraints.length = 0")
    start.click()
    eventually(page, "probe.decoded()", "no decoded inbound video frames")
    frame = page.evaluate("probe.frame()")
    assert frame is not None
    eventually(page, f"probe.frame() !== null && probe.frame() !== {frame}", "rendered video did not change")
    assert page.evaluate("probe.peers.length === 2 && probe.localOnly() && !probe.constraints.length")
    assert page.evaluate("document.querySelector('#remote').srcObject.getVideoTracks()[0] instanceof MediaStreamTrack")
    assert page.evaluate("document.querySelectorAll('video')[0].muted && !probe.display.size")

    # Desktop Chromium receives a native trusted Enter and returns a live synthetic display.
    choose.focus()
    page.keyboard.press("Enter")
    eventually(page, """document.querySelector('#preview').readyState >= 2 &&
        probe.display.has(document.querySelector('#preview').srcObject?.getVideoTracks()[0])""",
        "the fake desktop did not render in the local preview")
    assert page.evaluate("""probe.constraints.length === 1 && probe.constraints[0].every(Boolean) &&
        [...probe.display].every(t => t.kind === 'video' && t.readyState === 'live') && probe.localOnly()""")
    if os.environ.get("VIDEO_PROBE_SCREENSHOT"):
        page.screenshot(path=os.environ["VIDEO_PROBE_SCREENSHOT"], animations="disabled")
    page.locator("#display-stop").click()
    eventually(page, "[...probe.display].every(t => t.readyState === 'ended')", "display track remained live")
    assert page.evaluate("probe.peers.every(pc => pc.connectionState === 'connected')")
    choose.click()
    eventually(page, "probe.display.size === 2 && !!document.querySelector('#preview').srcObject", "second preview failed")
    page.evaluate("probe.pad = 1")
    eventually(page, "probe.released()", "controller B failed to stop both panels")
    page.evaluate("probe.pad = -1")
    assert page.evaluate("!document.querySelector('#remote').srcObject && !document.querySelector('#preview').srcObject")

    # A host can deny a grant or resolve it after Stop. Neither may leave a source running.
    page.evaluate("probe.picker = 'denied'")
    choose.click()
    expect(page.locator("#display-status")).to_contain_text("denied", ignore_case=True)
    page.evaluate("probe.picker = 'held'")
    choose.click()
    eventually(page, "typeof probe.release === 'function'", "fake display picker was never opened")
    page.keyboard.press("Escape")
    page.evaluate("probe.release()")
    eventually(page, "probe.released()", "late picker grant kept a track alive")
    assert page.evaluate("!document.querySelector('#preview').srcObject")

    # An unresolved picker must clear its state. A late grant cannot replace a
    # newer preview or leave a device running. Shorten only the picker timeout.
    page.evaluate("""const nativeTimeout = window.setTimeout.bind(window);
        window.setTimeout = (fn,ms,...args) => nativeTimeout(fn,ms === 45000 ? 600 : ms,...args);
        probe.release = null;""")
    choose.click()
    eventually(page, "typeof probe.release === 'function'", "timed picker never opened")
    expect(page.locator("#display-status")).to_contain_text("within 45 seconds")
    assert page.evaluate("reported.at(-1) === 'screen_timeout'")
    page.evaluate("probe.release()")
    eventually(page, "probe.released()", "timed out picker grant kept a track alive")

    page.evaluate("probe.picker = 'empty'")
    choose.click()
    expect(state).to_have_text("No preview frames", timeout=11000)
    assert page.evaluate("probe.released()")
    page.evaluate("probe.picker = 'dark'")
    choose.click()
    dark = page.evaluate("setInterval(() => probe.paint('black'), 120)")
    expect(state).to_have_text("Dark preview")
    page.evaluate(f"clearInterval({dark})")
    # Genuine local captured frames change from dark to light, then alternate.
    page.evaluate("""probe.paint('#cddcef'); let phase = 0;
        probe.draw = setInterval(() => probe.paint(++phase % 2 ? '#e38e7c' : '#659aa9'), 320)""")
    expect(page.locator("#display-status")).to_contain_text("visible and changing")
    expect(state).to_be_hidden()
    page.evaluate("clearInterval(probe.draw)")
    page.locator("#display-stop").click()
    assert page.evaluate("probe.released() && probe.localOnly()")
    expect(state).to_be_visible()
    expect(state).to_have_text("No screen selected")

    # Observe the real navigation after both panels are live. Retain booleans only
    # in the test tab across page teardown, when the renderer can drop console events.
    page.evaluate("probe.picker = 'normal'")
    start.click()
    choose.click()
    eventually(page, "!!document.querySelector('#preview').srcObject", "preview did not restart")
    eventually(page, "probe.decoded()", "no inbound frames after restart")
    page.evaluate("""window.addEventListener('pagehide', () => sessionStorage.setItem('video-test-result',
        JSON.stringify([probe.released(), probe.localOnly()])))""")
    page.goto(url + "?closed")
    assert page.evaluate("sessionStorage.getItem('video-test-result')") == "[true,true]"

    limited = ctx.new_page()
    limited.add_init_script("""
        Object.defineProperty(navigator.mediaDevices, 'getDisplayMedia', {value: undefined});
        Object.defineProperty(window, 'RTCPeerConnection', {value: undefined});
    """)
    limited.goto(url)
    expect(limited.locator("#display-state")).to_have_text("Screen picker unavailable")
    expect(limited.locator("#display-status")).to_contain_text("unavailable", ignore_case=True)
    expect(limited.locator("#receive-status")).to_contain_text("unavailable", ignore_case=True)
    assert set(requests) == {url, url + "?closed"} and not errors, errors
    ctx.close()


def run():
    server = ThreadingHTTPServer(("127.0.0.1", 0), Fixture)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        with sync_playwright() as pw:
            chromium = os.environ.get("CHROMIUM") or shutil.which("chromium") or shutil.which("google-chrome")
            browser = pw.chromium.launch(executable_path=chromium, args=[
                "--use-fake-device-for-media-stream", "--use-fake-ui-for-media-stream",
                "--auto-select-desktop-capture-source=Entire screen", "--no-proxy-server",
                "--allow-loopback-in-peer-connection",
            ])
            exercise(browser, f"http://127.0.0.1:{server.server_port}/video.html")
            browser.close()
    finally:
        server.shutdown()
        server.server_close()
    print("PASS: actual decoded/changing WebRTC receive frames, synthetic desktop preview, "
          "picker timeout, empty, dark and changing previews, controller stop, no transmission or camera use, cleanup")


if __name__ == "__main__":
    run()
