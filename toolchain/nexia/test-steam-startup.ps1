# Exercise the verified Linux-staged DLL on the native Windows signing runner.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Stage, [string]$TransferZlibArchive)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$repo = (Resolve-Path "$PSScriptRoot/../..").Path
$dll = (Resolve-Path -LiteralPath (Join-Path $Stage 'addons/steam/addon.dll')).Path
$bridge = (Resolve-Path -LiteralPath (Join-Path $Stage 'addons/steam/steam_api64.dll')).Path
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'The native Steam startup smoke test needs the x64 MSVC toolchain.' }
& "$vs\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation

$id = [guid]::NewGuid().ToString()
$work = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) $id)
Push-Location $work.FullName
try {
    & cl.exe /nologo /std:c++20 /utf-8 /EHsc /MT /O1 "/I$repo/src/loader" `
        "$repo/toolchain/test_gh_art_cache_win.cpp" /Fe:offline-art.exe /link `
        ole32.lib uuid.lib windowscodecs.lib d2d1.lib dwrite.lib winhttp.lib bcrypt.lib
    & .\offline-art.exe
    # Process-local copies only. Never add test framework DLLs to the MSIX.
    foreach ($file in @('nexiagl.dll','osmesa.dll','opengl32.dll')) {
        Copy-Item -LiteralPath (Join-Path $Stage "guest/$file") -Destination .
    }
    & python "$repo/toolchain/nexia/mesa_payload.py" --test-framework
    & cl.exe /nologo /std:c++20 /utf-8 /EHsc /MT /O1 "/I$repo/src/loader" `
        "$repo/toolchain/test_gh_mesa_guest_win.cpp" /Fe:opengl.exe
    & .\opengl.exe
    & .\opengl.exe --upload
    & cl.exe /nologo /std:c++20 /utf-8 /EHsc /MT /O1 "/I$repo/src/loader" "/I$repo/corpus/downloader" `
        "$repo/toolchain/test_gh_steam_startup.cpp" /Fe:startup.exe
    $exe = (Resolve-Path startup.exe).Path
    # Even a regression that ignores the synthetic B press must not contact Steam.
    $rule = New-NetFirewallRule -Name "nexia-smoke-$id" -DisplayName 'Nexia offline startup test' `
        -Direction Outbound -Action Block -Program $exe -Profile Any
    try {
        $start = [Diagnostics.ProcessStartInfo]::new($exe)
        $start.UseShellExecute = $false
        $start.ArgumentList.Add($dll)
        $start.ArgumentList.Add((Join-Path $work.FullName 'empty-state'))
        $probe = [Diagnostics.Process]::Start($start)
        try {
            if (-not $probe.WaitForExit(30000)) {
                $probe.Kill($true)
                $probe.WaitForExit()
                throw 'The Steam add-on did not return after the synthetic B press.'
            }
            if ($probe.ExitCode -ne 0) { throw "Steam startup smoke test exited with $($probe.ExitCode)." }
        } finally {
            $probe.Dispose()
        }
    } finally {
        $rule | Remove-NetFirewallRule
    }
    # The server browser fixture only loads the bridge and supplies an in-process directory.
    & cl.exe /nologo /std:c++20 /EHsc /MT /O1 "$repo/toolchain/test_gh_steam_server_browser.cpp" /Fe:server-browser.exe
    & .\server-browser.exe $bridge
    $runtimeTest = Join-Path $work.FullName 'runtime-cache.exe'
    & cl.exe /nologo /std:c++20 /EHsc /MT /O1 "/I$repo/src/loader" "$repo/toolchain/test_gh_steam_runtime_cache.cpp" "/Fe$runtimeTest" /link bcrypt.lib winhttp.lib
    & $runtimeTest (Join-Path $work.FullName 'runtime-fixture') $bridge
    & cl.exe /nologo /std:c++20 /utf-8 /EHsc /MT /O1 "/I$repo/src/loader" `
        "$repo/toolchain/test_gh_console_signin.cpp" /Fe:console-signin.exe /link windowsapp.lib advapi32.lib bcrypt.lib
    $run = [Diagnostics.ProcessStartInfo]::new((Resolve-Path console-signin.exe).Path)
    $run.UseShellExecute = $false
    $run.ArgumentList.Add((Join-Path $work.FullName 'synthetic-recovery'))
    $vault = [Diagnostics.Process]::Start($run)
    try {
        if (-not $vault.WaitForExit(45000)) {
            $vault.Kill($true)
            $vault.WaitForExit()
            throw 'Console-local sign-in fixture timed out.'
        }
        if ($vault.ExitCode -ne 0) { throw "Console-local sign-in fixture exited with $($vault.ExitCode)." }
    } finally { $vault.Dispose() }
    if ($TransferZlibArchive) {
        & python "$PSScriptRoot/test-steam-transfer.py" --build-msvc $TransferZlibArchive
    }
} finally {
    Pop-Location
    Remove-Item -LiteralPath $work.FullName -Recurse -Force
}
