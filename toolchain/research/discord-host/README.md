# Nexia PC Browser Lab

This separate x64 UWP research package opens the official Discord web app using a foreground WebView2 in Xbox Developer Mode. The hub also opens two local media tests. It shares no package identity, storage or release workflow with the Nexia PC launcher. [Microsoft's WinUI 2 UWP sample at the inspected revision](https://github.com/MicrosoftEdge/WebView2Samples/tree/ded5c257ebcc650c74d753292b7790ee55428898/GettingStartedGuides/WinUI2_GettingStarted/MyUWPGetStartApp)

## Build

Use Visual Studio 2022 MSBuild on Windows with the UWP C# build tools, .NET Native and Windows SDK 10.0.22621.0. Restore the pinned UWP 6.2.14, Microsoft.UI.Xaml 2.8.6 and Microsoft.Web.WebView2 1.0.2849.39 packages. The host uses the browser runtime supplied by the device. The output requires signing for sideloading. Install matching x64 framework dependencies with the experimental package. [WinUI 2 and WebView2 guidance](https://learn.microsoft.com/en-us/microsoft-edge/webview2/get-started/winui2)

Maintainers deliver standalone test builds directly to the project owner in their private chat. Public Discord functionality ships with a Nexia PC release. The public repository's Browser Lab checks build, sign, activate and test the lab on one disposable Windows runner. The runner discards its package after qualification.

For a private delivery, use an elevated PowerShell 7 session on a disposable Windows builder with the requirements above. Choose a four-part version higher than the owner's installed build and a new private output directory. The signing script temporarily trusts its generated test certificate on this builder, verifies the package and removes the certificate and signing key.

```powershell
./toolchain/research/discord-host/Test-Policy.ps1
./toolchain/research/discord-build.ps1 -Version $version -Output $privateDirectory -DisposableTestMachine
```

Verify the output against `SHA256SUMS.txt` and deliver the signed MSIX and deployment ZIP privately. The ZIP includes installation instructions, the public test certificate and the redistributable dependencies. The instructions link to the pinned WinUI framework hosted by Microsoft.

## On-device test

On the most recent Series X run, the player reported that the web headset test would not start, the screen picker offered zero sources, Page options could not be navigated and Discord stayed white. Earlier runs showed a working headset test and a local moving pattern. Xbox qualification of this update is pending. [Console observations](../../../docs/development/discord.md#research-host-and-results)

1. Select **Headset check**, aim at **Start** with the left stick and press **A**. On the microphone prompt, move the stick or D-pad and press **A** to confirm. **B** declines. Speak and watch for a changing level. **Test headset on console** checks the console input independently of the browser; it opens the microphone only after you select Start.
2. In **Video and screen sharing check**, **Choose screen** asks the browser for a source. The page acknowledges the press before the operating system opens its chooser. If the chooser is empty, dismiss it and return to the tests. The moving color pattern in the left panel tests a local video connection. A successful screen preview requires frames from a source you selected. [Media tests](../discord-webview/README.md)
3. In **Open Discord**, the left stick aims and **A** selects. **Menu** opens Page options. Use the D-pad or stick to highlight an action, **A** to select, and **B** to resume the page. If the initial page stays blank without interaction, the lab can try official sign-in once, preserving the browser profile. A second failure offers native recovery controls.
4. Press **B** to return to the hub, then select **Send lab report**. A matching receipt appears only after the private inbox confirms delivery. One report can cover Discord, headset and screen tests from the current build. If a send fails you can retry. [Private report intake](https://github.com/tjkeelan13-ctrl/Nexia-PC/pull/1)

The lab keeps up to twelve allowlisted stage and outcome records. It drops expired observations after 72 hours and sends them only when the player presses **Send lab report**. The receiver also expires reports after 72 hours. No text from Discord, addresses, URLs, device names, pointer coordinates, audio or video is uploaded. The local headset and video fixtures can send fixed status codes to the host. The official Discord surface has no web-message bridge. Its startup observer checks script errors, content paint and visible controls without reading account or message text.

Screen source availability depends on the console and WebView2. The app can report when a source request started, ended, timed out or returned frames. The system picker owns the source list. The app cannot inspect its contents. The system mouse mode and the lab’s focusable controls are independent of each other. [Xbox controller pointer](https://learn.microsoft.com/en-us/windows/uwp/ui-input/gamepad-and-remote-interactions#mouse-mode)
