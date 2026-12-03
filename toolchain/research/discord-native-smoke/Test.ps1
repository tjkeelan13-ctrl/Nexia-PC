# Requires Windows PowerShell 5.1 x64 and a disposable interactive Windows test machine.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$ReleaseDirectory)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes
Add-Type -Path (Join-Path $PSScriptRoot 'Activate.cs')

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
    $hostPid = [NativeBrowserActivation]::Launch($appId)
    Write-Host "Native research host activated (PID $hostPid)."

    $root = [Windows.Automation.AutomationElement]::RootElement
    $name = [Windows.Automation.AutomationElement]::NameProperty
    $id = [Windows.Automation.AutomationElement]::AutomationIdProperty
    $children = [Windows.Automation.TreeScope]::Children
    $desc = [Windows.Automation.TreeScope]::Descendants
    $window = Wait-For 'the Browser Lab window' { Find-ByProperty $root $children $name 'Nexia PC Browser Lab' }
    $open = Wait-For 'the native Headset action' { Find-ByProperty $window $desc $id 'Headset' }
    Invoke-Button $open

    # Chromium accessibility providers can differ in how they map DOM IDs.
    # Read the actual accessible button names, present only in packaged HTML.
    try {
        foreach ($label in 'Start','Stop') {
            $control = Wait-For "HTML button '$label' from the local headset page" {
                Find-ByProperty $window $desc $name $label
            }
            if ($control.Current.ControlType -ne [Windows.Automation.ControlType]::Button) { throw "Unexpected HTML control type for '$label'." }
        }
    } catch {
        $notice = Find-ByProperty $window $desc $id 'Notice'
        if ($notice) {
            # Native status messages contain the test stage; never print a web page.
            Write-Host "Native status: $($notice.Current.Name)"
        }
        $all = $window.FindAll($desc,[Windows.Automation.Condition]::TrueCondition)
        $types = @($all | ForEach-Object { $_.Current.ControlType.ProgrammaticName } | Sort-Object -Unique)
        $known = @($all | ForEach-Object { $_.Current.Name } | Where-Object { $_ -in 'Headset check','Start','Stop','Browser capabilities','Ready.' } | Sort-Object -Unique)
        Write-Host "Accessible tree: $($all.Count) elements; types=$($types -join ','); local fixture labels=$($known -join ',')"
        $webProcesses = @(Get-Process msedgewebview2 -ErrorAction SilentlyContinue)
        Write-Host "WebView2 processes in this test session: $(@($webProcesses | Where-Object SessionId -eq $session).Count)"
        throw
    }
    $back = Wait-For 'the native return action' { Find-ByProperty $window $desc $id 'Back' }
    Invoke-Button $back
    $null = Wait-For 'the hub returning after native browser teardown' { Find-ByProperty $window $desc $id 'Headset' }
    Write-Host 'PASS: real UWP startup, packaged local HTML visible through WebView2, and Back to hub.'
} finally {
    if ($installed) { Get-AppxPackage -Name $family | Remove-AppxPackage }
    if (Test-Path -LiteralPath $layout) { Remove-Item -LiteralPath $layout -Recurse -Force }
}
