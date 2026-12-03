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

The original 0.1.3.1 package stalled at browser loading on one player’s Series X. The shared startup path and SDK have changed. This version requires a new console check.

1. Open **Nexia PC Browser Lab**. Use the D-pad and A to start **Headset check**. Seeing **Microphone level** with a **Start** button confirms that the browser drew the packaged page. Try declining microphone access, then allow it for a separate test and check the meter and Stop action. Press B with focus inside the page to return to the hub.
2. Open **Video and screen sharing check**. Try receiving the generated video and check that the frame counter moves. Try the browser display picker, cancel once, then start and stop only a surface you choose to share. The local preview sends no captured frames to Discord. [Local fixtures and test procedure](../discord-webview/README.md)
3. Select **Open Discord**. Press A with the page focused to engage the Xbox system pointer. Try the left stick to move, A to select and the right stick to scroll. The hub and the local fixtures keep their focus-based controls. If the official service accepts the embedded browser, sign in through its own page, navigate a server and open a DM. Test Back and re-entry. With a consenting participant, separately test voice, viewing their moving webcam, and microphone mute. This package has no camera capability.
4. B returns to the hub from the browser. Closing or suspending releases the browser control and ends its media surface. The service may keep a sign-in within the app-private browser profile. **Clear Discord sign-in on this console** requires confirmation and clears this lab’s browser data. The service’s own sign-out is also available if it loads.

The local pages use an isolated HTTPS virtual host exposing exactly the two packaged HTML files. Discord receives its own HTTPS origin. Top-level navigations allow the Discord application and invite origins. Third-party destinations, new windows and downloads show a notice. An authentication flow requiring an external popup may stop at that point. This host registers no web-message bridge, injects no scripts and writes no chat or account logs. Controller mapping follows Microsoft’s documented UWP pointer mode. Its behavior inside the official web client needs verification on Xbox. [Gamepad and remote control interactions](https://learn.microsoft.com/en-us/windows/uwp/ui-input/gamepad-and-remote-interactions#mouse-mode)

A user-initiated microphone request from the active Discord origin or local headset check can reach the normal browser permission flow. The host has no permission-granting path. On supporting runtimes it asks the browser to avoid remembering the decision. Older runtimes can retain consent according to their own prompt. Screen selection depends on the runtime providing its own browser picker. Public browser compatibility guidance alone cannot verify embedded sign-in, Discord voice, a usable Xbox capture source, or Discord interaction over a running game. [Microsoft’s Xbox WebView2 guidance](https://learn.microsoft.com/en-us/microsoft-edge/webview2/how-to/remote-debugging-xbox)


If startup stalls, the hub identifies the step that timed out. If the app closes while the UI is blocked, the next launch shows the last recorded startup step. A platform failure can also display a hexadecimal error code. Only the latest stage, outcome and optional numeric code are stored in this lab’s local settings. No Discord account details, URLs or media are included. B returns to the hub during startup.
