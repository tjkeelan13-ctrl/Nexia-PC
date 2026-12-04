# Nexia PC Browser Lab

This separate x64 UWP research package opens the official Discord web app using a foreground WebView2 in Xbox Developer Mode. The hub also opens two local media tests. It shares no package identity, storage or release workflow with the Nexia PC launcher. [Microsoft's WinUI 2 UWP sample at the inspected revision](https://github.com/MicrosoftEdge/WebView2Samples/tree/ded5c257ebcc650c74d753292b7790ee55428898/GettingStartedGuides/WinUI2_GettingStarted/MyUWPGetStartApp)

## Build

Use Visual Studio 2022 MSBuild on Windows with the UWP C# build tools, .NET Native and Windows SDK 10.0.22621.0. Restore the pinned UWP 6.2.14, Microsoft.UI.Xaml 2.8.6 and Microsoft.Web.WebView2 1.0.2849.39 packages. The host uses the browser runtime supplied by the device. The output requires signing for sideloading. Install matching x64 framework dependencies with the experimental package. [WinUI 2 and WebView2 guidance](https://learn.microsoft.com/en-us/microsoft-edge/webview2/get-started/winui2)

From the repository root in a Developer PowerShell:

```powershell
pwsh -NoProfile -File toolchain/research/discord-host/Test-Policy.ps1
msbuild toolchain/research/discord-host/Nexia.DiscordResearch.csproj /restore /t:Build /p:Configuration=Release /p:Platform=x64 /p:UapAppxPackageBuildMode=SideloadOnly /p:AppxBundle=Never /p:GenerateAppxPackageOnBuild=true /p:AppxPackageSigningEnabled=false
```

## On-device test

The player reports that the headset page and moving test pattern now appear on Series X. The display preview stayed black, and the official Discord page was white and unresponsive. [Console observations](../../../docs/development/discord.md#research-host-and-results)

1. Open **Headset check**. Press A to engage the web pointer, aim at **Start** with the left stick and press A. When the lab asks for microphone access, the left stick moves the ring and the D-pad selects a button. A confirms the highlighted choice. B declines. Test **Don’t allow** first, then start again and grant access. Speak to check the meter and select **Stop**. If an older runtime offers **Use browser prompt**, the browser handles the final choice and may remember it. **Clear Discord sign-in on this console** resets its site data. System microphone privacy settings also apply.
2. In **Video and screen sharing check**, the moving color pattern comes from a local test peer. **Choose screen** opens the runtime’s picker when one is available. After selecting a source, look for a visible picture and motion in the right panel. The status distinguishes an unavailable picker, no selected source, missing frames and a dark picture. The preview stays on this device. [Local fixture tests](../discord-webview/README.md)
3. Select **Open Discord**. A engages the system pointer, the left stick moves it and the right stick scrolls. Press the controller’s **Menu** button to reach native page options, including **Resume page**. If the page stays blank, **Retry Discord sign-in** opens the official sign-in page inside the lab and refreshes the browser cache. Saved sign-in data stays in place. If loading fails or no usable controls appear, the lab also offers **Open in system browser**. This opens a separate browser session if the console supports it.
4. B returns to the tests from an open browser. Closing or suspending the lab releases its browser and media session. **Clear Discord sign-in on this console** asks for confirmation before clearing the lab’s private browser data.

The two packaged test pages share a local HTTPS origin. The official client uses its own HTTPS origin. A startup check looks for a visible, hit-testable control on the Discord page and returns a single yes/no result. The check reads no page text, field values or account data. The host registers no web-message bridge. It blocks downloads and unapproved top-level destinations. An authentication flow that requires a new window may stop at that point. [Xbox controller pointer](https://learn.microsoft.com/en-us/windows/uwp/ui-input/gamepad-and-remote-interactions#mouse-mode)

A user-initiated microphone request must come from the local headset page or the active Discord origin. The native prompt starts on **Don’t allow**. Closing it or leaving the page cancels the request. Xbox screen selection depends on the browser exposing a usable capture source. A local preview alone cannot qualify Discord game sharing. [Xbox UWP API limitations](https://learn.microsoft.com/en-us/uwp/extension-sdks/uwp-limitations-on-xbox)

If startup stalls, the hub identifies the step that timed out. If the app closes while the UI is blocked, the next launch shows the last recorded startup step. A platform failure can also display a hexadecimal error code. Only the latest stage, outcome and optional numeric code are stored in this lab’s local settings. No Discord account details, URLs or media are included. B returns to the hub during startup.
