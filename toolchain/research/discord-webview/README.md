# Local WebView2 headset check

Open `index.html` in the experimental host before opening a service. It checks whether the browser exposes WebRTC and advertises an Opus audio receiver, without creating a peer connection. Start requests microphone access and shows a local RMS level. Stop, leaving the page or hiding the host stops the tracks and closes the audio graph. The analyser has no output connection. A Start press identifies the permission and meter-start phases separately. A microphone request times out after 30 seconds. A granted stream whose Web Audio meter does not start within eight seconds is released. The page makes no service requests, records no audio, and uses no storage. In the packaged host, the page supplies finite diagnostic status codes. These indicate a stage or error category and contain no audio, device name or microphone level.

For desktop testing from the repository root:

```sh
python3 -m http.server 8765 --bind 127.0.0.1 --directory toolchain/research/discord-webview
```

Open `http://127.0.0.1:8765/` **on that machine**. For a console WebView2 host, serve the same file from a trusted local origin in the host. Grant microphone access only after selecting Start. Allow permission, speak into a connected headset, check that the meter responds, then select Stop. A capability listing describes the local browser. A meter response verifies local capture on the device used.

The standalone headless test requires Python Playwright and Chromium on the test machine. Run it from the repository root:

```sh
python3 toolchain/research/discord-webview/test_probe.py
```

It uses loopback origins, an artificial audio tone and a simulated standard gamepad. Set `CHROMIUM` to a browser executable if required. Set `PROBE_SCREENSHOT` to a PNG path to capture the 1280 × 720 listening state. No part of this fixture is packaged with Nexia.

## Console headset check

**Test headset on console** opens a native controller-operable dialog directly from the lab hub. Select **Start microphone** to open the default communications input through Windows AudioGraph. A meter displays audio level after frames arrive and reports when it detects sound. Choose **Stop microphone** or **Close** to release the graph. Hiding or suspending the app releases active capture. This check uses no browser, output device node, audio file or service connection. A successful native meter and a failing WebView microphone test identify different stages in the path to a Discord call.

## Video reception and local screen preview

Open `/video.html` on the same local host. **Start test** sends a moving, canvas-generated pattern between two WebRTC peers inside this browser. The receiver decodes and displays the video. Both peers use empty ICE server lists and exchange signaling in the page. This takes no camera permission.

**Choose screen** opens the host’s display picker after a trusted click or keyboard activation. A controller can activate the focused button when the host maps A to a native activation. On Xbox, aim at **Choose screen** with the left stick and press A. The page acknowledges controller input separately from a trusted browser action that actually requested the picker. Windows reports its native capture support on the packaged test page. The browser cannot enumerate the system picker or add a capture source. If the list is empty, cancel to return. Cancelling a pending preview discards any track the picker later returns. The panel identifies an unavailable picker, an empty selection, a dark frame, or a visible picture. It waits up to 45 seconds for a source and eight seconds for the first frame. While the preview is open it samples 16 by 9 pixels twice per second in memory to distinguish dark frames from a changing picture. Stop releases the stream and its samples. A static or dark scene can look the same as a paused or restricted source. Change the selected scene to check motion. This track is never attached to either peer. **Stop preview**, **B**, **Escape** or leaving the page releases it. The two previews use no audio, account, service connection, recording or persistent storage.

Run the video smoke test with the same Chromium and Python Playwright setup:

```sh
python3 toolchain/research/discord-webview/test_video.py
```

The receive test exercises WebRTC across two local peers and needs a browser that can establish a local ICE connection. The page reports a blocked local path if the host supplies no ICE candidates. The display test uses Chromium’s synthetic capture device. A real Xbox capture picker, a game surface and a call with another person each need separate verification.

On a clean CI host, install the Python `playwright` test dependency and its matched Chromium using `python3 -m playwright install chromium` (use `--with-deps` on a minimal Linux runner). `CHROMIUM` can select a dedicated test executable instead of an installed system browser. A machine policy disabling local peer traffic can prevent this test from passing. Keep that policy in place and use an isolated test runner with a local network interface.
