# Requires Windows PowerShell 5.1 x64 and a disposable interactive Windows test machine.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$ReleaseDirectory,
    [Parameter(Mandatory)][string]$LocalFixtureEvidenceDirectory,
    [switch]$CheckOfficialPage,
    [switch]$CheckPermissionPrompt,
    [switch]$CheckControllerNavigation,
    [switch]$ProbeScreenPickerOnly
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes
Add-Type -Path (Join-Path $PSScriptRoot 'Activate.cs')
Add-Type -Path (Join-Path $PSScriptRoot 'FixtureCapture.cs') -ReferencedAssemblies System.Drawing
. (Join-Path $PSScriptRoot 'Read-Window.ps1')

function Find-ByProperty($root, $scope, $property, [string]$value) {
    $condition = [Windows.Automation.PropertyCondition]::new($property, $value)
    return $root.FindFirst($scope, $condition)
}

function Wait-For([string]$description, [scriptblock]$test, [int]$seconds = 60) {
    $watch = [Diagnostics.Stopwatch]::StartNew()
    do {
        try {
            $found = & $test
            if ($null -ne $found) { return $found }
        } catch [Windows.Automation.ElementNotAvailableException] {
            # The XAML tree can be replaced during navigation.
        }
        Start-Sleep -Milliseconds 300
    } while ($watch.Elapsed.TotalSeconds -lt $seconds)
    throw "Timed out waiting for $description."
}

function Invoke-Button($button) {
    $button.GetCurrentPattern([Windows.Automation.InvokePattern]::Pattern).Invoke()
}

function Get-FrameworkIdentity([string]$path) {
    $zip = [IO.Compression.ZipFile]::OpenRead($path)
    try {
        $reader = [IO.StreamReader]::new($zip.GetEntry('AppxManifest.xml').Open())
        try { $doc = [xml]$reader.ReadToEnd(); return $doc.Package.Identity } finally { $reader.Dispose() }
    } finally { $zip.Dispose() }
}

$family = 'NexiaPC.DiscordResearch.DesktopSmoke'
if (Get-AppxPackage -Name $family) { throw 'A desktop smoke package is already registered on this machine.' }
$source = @(Get-ChildItem -LiteralPath $ReleaseDirectory -Filter 'Nexia-PC-Discord-Research-*-x64.msix' -File)
if ($source.Count -ne 1) { throw 'Expected exactly one signed research MSIX.' }
$session = (Get-Process -Id $PID).SessionId
Write-Host "Desktop Windows build $([Environment]::OSVersion.Version), interactive=$([Environment]::UserInteractive), session=$session"
if (!$session -or ![Environment]::UserInteractive) { throw 'An interactive Windows session is required to qualify the packaged UWP UI.' }

$layout = Join-Path ([IO.Path]::GetTempPath()) ('NexiaBrowserSmoke-' + [guid]::NewGuid().ToString('N'))
$installed = $false
try {
    [IO.Compression.ZipFile]::ExtractToDirectory($source[0].FullName, $layout)
    $manifestPath = Join-Path $layout 'AppxManifest.xml'
    $manifest = [xml](Get-Content -LiteralPath $manifestPath -Raw)
    if ($manifest.Package.Identity.Name -cne 'NexiaPC.DiscordResearch' -or
        $manifest.Package.Dependencies.TargetDeviceFamily.Name -cne 'Windows.Xbox') { throw 'Unexpected input app identity or family.' }

    foreach ($file in Get-ChildItem -LiteralPath $ReleaseDirectory -Filter '*.appx' -File) {
        $id = Get-FrameworkIdentity $file.FullName
        if ($id.Publisher -cne 'CN=Microsoft Corporation, O=Microsoft Corporation, L=Redmond, S=Washington, C=US') {
            throw 'Unexpected framework publisher.'
        }
        $available = @(Get-AppxPackage -Name $id.Name | Where-Object {
            $_.Publisher -ceq $id.Publisher -and $_.Architecture -in 'X64','Neutral' -and [version]$_.Version -ge [version]$id.Version
        })
        if (!$available.Count) { Add-AppxPackage -Path $file.FullName }
    }
    # Keep the executable, XBF/PRI and browser assets byte-identical to the
    # Xbox build. Register only this disposable copy with a desktop identity.
    $manifest.Package.Identity.SetAttribute('Name', $family)
    $manifest.Package.Dependencies.TargetDeviceFamily.SetAttribute('Name', 'Windows.Universal')
    $manifest.Save($manifestPath)
    foreach ($artifact in 'AppxSignature.p7x','AppxBlockMap.xml','[Content_Types].xml','AppxMetadata\CodeIntegrity.cat') {
        $f = Join-Path $layout $artifact
        if (Test-Path -LiteralPath $f) { Remove-Item -LiteralPath $f -Force }
    }
    if ($env:RUNNER_ENVIRONMENT -eq 'github-hosted') {
        $key = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\AppModelUnlock'
        New-Item -Path $key -Force | Out-Null
        New-ItemProperty -Path $key -Name AllowDevelopmentWithoutDevLicense -PropertyType DWORD -Value 1 -Force | Out-Null
    }
    Add-AppxPackage -Register $manifestPath
    $installed = $true
    $package = Get-AppxPackage -Name $family
    $appId = $package.PackageFamilyName + '!' + $manifest.Package.Applications.Application.Id
    $enhanced = [version]$manifest.Package.Identity.Version -gt [version]'0.1.5.1'
    # Candidates run the native controller contract even if an asset was accidentally omitted.
    # Older published binaries can still be checked with their original UI expectations.
    $controllerNavigation = $CheckControllerNavigation -or $env:CANDIDATE -or
        (Test-Path -LiteralPath (Join-Path $layout 'Assets\Host\DiscordBoot.js'))
    if ($CheckPermissionPrompt -and $enhanced -and $env:RUNNER_ENVIRONMENT -eq 'github-hosted') {
        # Synthetic audio device only. The normal permission prompt remains in force.
        $browserArgsKey = 'HKCU:\Software\Policies\Microsoft\Edge\WebView2\AdditionalBrowserArguments'
        New-Item -Path $browserArgsKey -Force | Out-Null
        $argumentName = $manifest.Package.Applications.Application.Executable
        $previousArgs = (Get-Item $browserArgsKey).GetValue($argumentName)
        if ($null -ne $previousArgs) { throw 'A browser test policy for this disposable app already exists.' }
        New-ItemProperty -Path $browserArgsKey -Name $argumentName -PropertyType String -Value '--use-fake-device-for-media-stream' | Out-Null
        $installedAudioPolicy = $true
    }
    $hostPid = [NativeBrowserActivation]::Launch($appId)
    Write-Host "Native research host activated (PID $hostPid)."

    $root = [Windows.Automation.AutomationElement]::RootElement
    $name = [Windows.Automation.AutomationElement]::NameProperty
    $id = [Windows.Automation.AutomationElement]::AutomationIdProperty
    $children = [Windows.Automation.TreeScope]::Children
    $desc = [Windows.Automation.TreeScope]::Descendants
    $window = Wait-For 'the Browser Lab window' { Find-ByProperty $root $children $name 'Nexia PC Browser Lab' }
    $windowState = $window.GetCurrentPattern([Windows.Automation.WindowPattern]::Pattern)
    if ($windowState.Current.CanMaximize) { $windowState.SetWindowVisualState([Windows.Automation.WindowVisualState]::Maximized) }
    $handle = [IntPtr]$window.Current.NativeWindowHandle
    function Open-Test([string]$target) {
        $open = Wait-For "the native $target action" { Find-ByProperty $window $desc $id $target }
        Invoke-Button $open
    }
    function Get-NativeAction([string]$target) {
        $button = Find-ByProperty $window $desc $id $target
        if ($button -and !$button.Current.IsOffscreen -and $button.Current.IsEnabled) { return $button }
    }
    function Get-HostPageState {
        # Read the lab's native status element only. Emit an enum, never its
        # text or anything from inside the WebView's accessibility subtree.
        $status = Find-ByProperty $window $desc $id 'Notice'
        if (!$status -or $status.Current.IsOffscreen) { return 'no-status' }
        $message = $status.Current.Name
        if ($message -match '^Left stick to point' -and $message -match 'A to select') { return 'pointer-ready' }
        if ($message -match '^Use the D-pad and A') { return 'page-options' }
        if ($message -match '^Waiting for Discord controls') { return 'checking-controls' }
        if ($message -match 'Retry sign-in here or open the system browser') { return 'recovery' }
        return 'other-native-status'
    }
    function Wait-ChoiceFocus([string]$target) {
        $null = Wait-For "$target to receive native focus" {
            $button = Get-NativeAction $target
            if ($button -and $button.Current.HasKeyboardFocus) { return $true }
        } 5
    }
    function Test-PageOptions {
        Add-Type -AssemblyName System.Windows.Forms
        # Recovery may already have selected Retry. Resume once to put the
        # menu in a known starting state. No web controls receive input here.
        $null = Wait-For 'the native live-page or recovery toolbar' {
            if ((Get-NativeAction 'DiscordOptions') -or (Get-NativeAction 'DiscordResume')) { return $true }
        } 20
        $resume = Get-NativeAction 'DiscordResume'
        if ($resume) { Invoke-Button $resume }
        $null = Wait-For 'the native page menu to accept activation' {
            if (Get-NativeAction 'DiscordResume') { return $true }
            $open = Get-NativeAction 'DiscordOptions'
            if ($open) { Invoke-Button $open }
        } 10
        Wait-ChoiceFocus 'DiscordResume'
        foreach ($step in @(
            @{ Key = '{RIGHT}'; Target = 'DiscordRetry' },
            @{ Key = '{DOWN}'; Target = 'SystemBrowser' },
            @{ Key = '{RIGHT}'; Target = 'SystemBrowser' },
            @{ Key = '{LEFT}'; Target = 'DiscordRetry' },
            @{ Key = '{UP}'; Target = 'DiscordResume' }
        )) {
            [Windows.Forms.SendKeys]::SendWait($step.Key)
            Wait-ChoiceFocus $step.Target
        }
        [Windows.Forms.SendKeys]::SendWait('{ESC}')
        $null = Wait-For 'Escape to resume the current page' {
            if ((Get-NativeAction 'DiscordOptions') -and !(Get-NativeAction 'DiscordResume')) { return $true }
        } 5
        Write-Host 'PASS: desktop arrow keys selected all three native actions, stopped at the edge and Escape resumed the same page.'
    }
    function Get-LocalPage {
        $capture = [FixtureCapture]::ReadForeground($handle)
        try { Read-WindowText $capture } finally { $capture.Dispose() }
    }
    function Click-MicFixtureButton([string]$label) {
        if ($label -notin 'Start','Stop') { throw 'Unknown fixture control.' }
        $bounds = Wait-For "the local microphone $label button" {
            $page = Get-LocalPage
            foreach ($line in $page.Lines) {
                # Exclude "Select Start, then speak ..." and other instructions.
                if ($line.Text -notmatch '^(?:Start|Stop)(?:\s+Stop)?$') { continue }
                $word = $line.Words | Where-Object Text -eq $label | Select-Object -First 1
                if ($word) { return $word.BoundingRect }
            }
        } 20
        [FixtureCapture]::ClickFixture($handle, [int]($bounds.X + $bounds.Width/2), [int]($bounds.Y + $bounds.Height/2))
    }
    function Test-MicrophonePrompt {
        Add-Type -AssemblyName System.Windows.Forms
        Click-MicFixtureButton 'Start'
        $deny = Wait-For 'the native microphone consent controls' {
            $found = Find-ByProperty $window $desc $id 'MicrophoneDeny'
            if ($found -and !$found.Current.IsOffscreen) { return $found }
            $state = (Get-LocalPage).Text
            if ($state -match 'No microphone|device not found|device unavailable|not available in this host|could not start|unavailable in this host|permission denied|access was denied') {
                throw 'The clean Windows fixture did not reach the host permission prompt (device, policy or user-gesture path).'
            }
        } 40
        $allow = Wait-For 'the separate allow-once choice' { Find-ByProperty $window $desc $id 'MicrophoneAllow' }
        if (!$allow.Current.IsEnabled -or !$deny.Current.IsEnabled) { throw 'The microphone choices must both be operable.' }
        $null = Wait-For 'Deny to receive initial focus' { if ($deny.Current.HasKeyboardFocus) { return $true } } 5
        [Windows.Forms.SendKeys]::SendWait('{RIGHT}')
        $null = Wait-For 'Right to focus Allow once' { if ($allow.Current.HasKeyboardFocus) { return $true } } 5
        [Windows.Forms.SendKeys]::SendWait('{LEFT}')
        $null = Wait-For 'Left to focus Deny' { if ($deny.Current.HasKeyboardFocus) { return $true } } 5
        [Windows.Forms.SendKeys]::SendWait('{ENTER}')
        $null = Wait-For 'the local page to observe the chosen denial' {
            if ((Get-LocalPage).Text -match 'microphone (?:permission denied|access was denied)') { return $true }
        } 20
        Write-Host 'PASS: a real local Start action displayed the native Allow once and Deny prompt, and the page observed Deny after Right, Left and Enter.'
        Click-MicFixtureButton 'Start'
        $allow = Wait-For 'Allow once on a fresh microphone request' {
            $choice = Find-ByProperty $window $desc $id 'MicrophoneAllow'
            if ($choice -and !$choice.Current.IsOffscreen -and $choice.Current.Name -eq 'Allow once') { return $choice }
        } 20
        Invoke-Button $allow
        $outcome = Wait-For 'the local capture result after Allow once' {
            $state = (Get-LocalPage).Text
            if ($state -match 'listening to the default microphone') { return 'capturing' }
            if ($state -match 'no microphone available') { return 'device-unavailable' }
            if ($state -match 'microphone (?:permission denied|access was denied)') { return 'platform-denied' }
            if ($state -match 'audio capture could not start') { return 'capture-error' }
        } 30
        if ($outcome -ne 'capturing') { throw "Allow once completed with local fixture result $outcome." }
        Click-MicFixtureButton 'Stop'
        $null = Wait-For 'local capture to stop after Stop' {
            if ((Get-LocalPage).Text -match '\bstopped\b') { return $true }
        } 15
        Write-Host 'PASS: new request reached Allow once, started the test microphone and stopped from the local page.'
    }
    function Close-Test {
        $back = Wait-For 'the native return action' { Find-ByProperty $window $desc $id 'Back' }
        Invoke-Button $back
        $null = Wait-For 'the hub returning after native browser teardown' { Find-ByProperty $window $desc $id 'Headset' }
    }
    if ($ProbeScreenPickerOnly) {
        # A fresh test registration which opens only the packaged video fixture.
        # Stop at Cancel. Never select or approve any source, capture a picker
        # image, or inspect its list of offered screens/windows.
        Open-Test 'Video'
        $choose = Wait-For 'Choose screen on the local page' {
            $page = Get-LocalPage
            if ($page.Text -match 'screen picker unavailable') { return 'unavailable' }
            foreach ($line in $page.Lines) {
                if ($line.Text -notmatch '\bChoose screen\b' -or $line.Text -match 'select|pointer|press|aim') { continue }
                $word = $line.Words | Where-Object Text -eq 'Choose' | Select-Object -First 1
                if ($word) { return $word.BoundingRect }
            }
            if ($page.Text -match 'receive video|screen preview') {
                [FixtureCapture]::ScrollLocalFixture($handle)
            }
        } 40
        if ($choose -is [string]) {
            Write-Host 'Screen picker result: capture API unavailable on this runtime.'
            return
        }
        [FixtureCapture]::ClickFixture($handle, [int]($choose.X + $choose.Width/2), [int]($choose.Y + $choose.Height/2))
        $result = 'system chooser not identified on this runner'
        $timer = [Diagnostics.Stopwatch]::StartNew()
        while ($timer.Elapsed.TotalSeconds -lt 12) {
            # Compare only known accessibility labels. Never read the chooser's
            # thumbnails, available windows, process names, or selected items.
            $dialog = [Windows.Automation.AutomationElement]::FromHandle([FixtureCapture]::ForegroundHandle())
            $cancel = Find-ByProperty $dialog $desc $name 'Cancel'
            $share = Find-ByProperty $dialog $desc $name 'Share'
            if ($cancel -and $share -and !$cancel.Current.IsOffscreen -and $cancel.Current.IsEnabled) {
                Invoke-Button $cancel
                $null = Wait-For 'the screen chooser to dismiss after Cancel' {
                    $activeWindow = [Windows.Automation.AutomationElement]::FromHandle([FixtureCapture]::ForegroundHandle())
                    $visibleCancel = Find-ByProperty $activeWindow $desc $name 'Cancel'
                    if (!$visibleCancel -or $visibleCancel.Current.IsOffscreen) { return $true }
                } 8
                $result = 'system chooser opened and Cancel returned without sharing'
                break
            }
            Start-Sleep -Milliseconds 250
        }
        Write-Host "Screen picker result: $result."
        return
    }
    # Only packaged fixture pixels are ever written as evidence.
    if (Test-Path -LiteralPath $LocalFixtureEvidenceDirectory) { throw 'The local fixture evidence directory must be new.' }
    $failures = @()
    foreach ($target in 'Headset','Video') {
        Open-Test $target
        $expected = if ($target -eq 'Headset') { 'microphone level|browser capabilities' } else { 'receive video|screen preview' }
        $null = Wait-For "$target local HTML to become visible" {
            if ((Get-LocalPage).Text -match $expected) { return $true }
        } 75
        if ($controllerNavigation) {
            $null = Wait-For "$target to enable direct controller pointing" {
                if ((Get-HostPageState) -eq 'pointer-ready') { return $true }
            } 10
        }
        if ($enhanced -and $target -eq 'Video') {
            $label = 'no\s*screen\s*selected|screen\s*picker\s*unavailable'
            $found = $false
            for ($pass = 0; $pass -lt 4; $pass++) {
                $page = Get-LocalPage
                if ($page.Text -match $label) { $found = $true; break }
                if ($pass -lt 3) { [FixtureCapture]::ScrollLocalFixture($handle); Start-Sleep -Milliseconds 400 }
            }
            if ($found) { Write-Host "PASS: the screen preview message is visible ($pass scrolls)." }
            else {
                $keys = @('screen preview','choose screen','receive video','browser capabilities') | Where-Object { $page.Text -match $_ }
                Write-Host "Fixture-specific markers visible: $($keys -join ', ')."
                $failures += 'The expected screen preview message was absent after scrolling the local page.'
            }
        }
        [FixtureCapture]::Save($handle, $LocalFixtureEvidenceDirectory, $target)
        Close-Test
        Write-Host "PASS: packaged $target navigation completed and the native Back action returned to the hub."
    }
    if ($controllerNavigation) {
        Open-Test 'Discord'
        Test-PageOptions
        Close-Test
    }
    if ($CheckOfficialPage) {
        Open-Test 'Discord'
        try {
            $visible = Measure-OfficialPage $handle
            if ($controllerNavigation) {
                $nativeState = Get-HostPageState
                Write-Host "Official surface class: $visible. Native controller state: $nativeState."
                if ($visible -eq 'sign-in-form') {
                    try {
                        $null = Wait-For 'the native host to acknowledge on-page controls' {
                            if ((Get-HostPageState) -eq 'pointer-ready') { return $true }
                        } 12
                    } catch {
                        $nativeState = Get-HostPageState
                        if (!$env:CANDIDATE) { $failures += "Discord form detected; controller state: $nativeState." }
                        else { Write-Host "Optional live sign-in controller state: $nativeState." }
                    }
                }
            }
            if ($enhanced -and $visible -eq 'sign-in-form') {
                $options = Wait-For 'native Discord page options' { Find-ByProperty $window $desc $id 'DiscordOptions' }
                Invoke-Button $options
                foreach ($choice in 'DiscordResume','DiscordRetry','SystemBrowser') {
                    $null = Wait-For "the native $choice action" {
                        $button = Find-ByProperty $window $desc $id $choice
                        if ($button -and !$button.Current.IsOffscreen -and $button.Current.IsEnabled) { return $true }
                    } 10
                }
                Invoke-Button (Find-ByProperty $window $desc $id 'DiscordResume')
                $afterResume = Measure-OfficialPage $handle
                if ($afterResume -eq 'sign-in-form') {
                    Write-Host 'PASS: native page options exposed Retry and system browser, and Resume returned to sign-in.'
                } elseif (!$env:CANDIDATE) { $failures += "Official sign-in surface after Resume: $afterResume." }
                else { Write-Host "Optional live surface after Resume: $afterResume." }
            }
            Write-Host "Official signed-out page result: $visible (no account or media tested)."
            if ($visible -ne 'sign-in-form' -and !$env:CANDIDATE) {
                $failures += "Official sign-in form not observed: $visible."
            }
        } catch {
            if (!$env:CANDIDATE) { throw }
            Write-Warning 'Optional Discord service check could not complete on the candidate runner.'
        } finally { Close-Test }
    }

    if ($CheckPermissionPrompt -and $enhanced) {
        Open-Test 'Headset'
        $mediaFlagQuery = "SELECT ProcessId FROM Win32_Process WHERE Name='msedgewebview2.exe' AND CommandLine LIKE '%--use-fake-device-for-media-stream%'"
        $syntheticAudio = @(Get-CimInstance -Query $mediaFlagQuery).Count -gt 0
        Write-Host "Synthetic audio input switch seen on disposable Windows runner: $syntheticAudio"
        try { Test-MicrophonePrompt }
        catch { $failures += $_.Exception.Message }
    }
    if ($failures.Count -gt 0) { throw ($failures -join ' ') }

} finally {
    if ($installedAudioPolicy) { Remove-ItemProperty -Path $browserArgsKey -Name $argumentName }
    if ($installed) { Get-AppxPackage -Name $family | Remove-AppxPackage }
    if (Test-Path -LiteralPath $layout) { Remove-Item -LiteralPath $layout -Recurse -Force }
}
