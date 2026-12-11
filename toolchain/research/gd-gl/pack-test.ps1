param([Parameter(Mandatory=$true)][string]$Layout)
$ErrorActionPreference = 'Stop'
if ($env:RUNNER_ENVIRONMENT -ne 'github-hosted') { throw 'This registration test requires a disposable GitHub-hosted runner.' }
$name = 'NexiaPC.SoftpipeQualification'
if (Get-AppxPackage -Name $name) { throw 'Test package is already registered.' }
$layout = (Resolve-Path $Layout).Path
$logo = Join-Path $PSScriptRoot '../../../src/host/NexiaAssets'
Copy-Item "$logo/Square150x150Logo.png","$logo/Square44x44Logo.png","$logo/StoreLogo.png" $layout
@'
<Package xmlns="http://schemas.microsoft.com/appx/manifest/foundation/windows10" xmlns:uap="http://schemas.microsoft.com/appx/manifest/uap/windows10" IgnorableNamespaces="uap">
 <Identity Name="NexiaPC.SoftpipeQualification" Publisher="CN=NexiaPC.Research" Version="1.0.0.0" ProcessorArchitecture="x64"/>
 <Properties><DisplayName>Nexia Softpipe Probe</DisplayName><PublisherDisplayName>Nexia PC</PublisherDisplayName><Logo>StoreLogo.png</Logo></Properties>
 <Dependencies><TargetDeviceFamily Name="Windows.Universal" MinVersion="10.0.19041.0" MaxVersionTested="10.0.26100.0"/>
 <PackageDependency Name="Microsoft.VCLibs.140.00" MinVersion="14.0.0.0" Publisher="CN=Microsoft Corporation, O=Microsoft Corporation, L=Redmond, S=Washington, C=US"/></Dependencies>
 <Resources><Resource Language="en-us"/></Resources>
 <Applications><Application Id="App" Executable="probe.exe" EntryPoint="NexiaPC.SoftpipeQualification.App"><uap:VisualElements DisplayName="Nexia Softpipe Probe" Description="Synthetic offscreen renderer test" BackgroundColor="black" Square150x150Logo="Square150x150Logo.png" Square44x44Logo="Square44x44Logo.png"/></Application></Applications>
</Package>
'@ | Set-Content "$layout/AppxManifest.xml" -Encoding utf8
$key = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\AppModelUnlock'
New-Item -Path $key -Force | Out-Null
New-ItemProperty -Path $key -Name AllowDevelopmentWithoutDevLicense -PropertyType DWORD -Value 1 -Force | Out-Null
Add-AppxPackage -Register "$layout/AppxManifest.xml"
$package = Get-AppxPackage -Name $name
try {
    Start-Process explorer.exe "shell:AppsFolder\$($package.PackageFamilyName)!App"
    $result = Join-Path $env:LOCALAPPDATA "Packages\$($package.PackageFamilyName)\LocalState\softpipe-result.txt"
    $limit = [Diagnostics.Stopwatch]::StartNew()
    while (!(Test-Path $result) -and $limit.Elapsed.TotalSeconds -lt 50) { Start-Sleep -Milliseconds 250 }
    if (!(Test-Path $result)) { throw 'UWP produced no render result before deadline.' }
    $status = Get-Content $result -Raw
    if ($status -ne 'passed') {
        if ($status -notmatch '^[a-z0-9-]{1,48}$') { throw 'Unexpected probe result.' }
        throw "UWP desktop OpenGL probe failed at $status."
    }
    & "$PSScriptRoot/hardware/check-dxil.ps1" -LocalState (Split-Path $result)
    Write-Host 'PASS: Windows UWP rendered 240 checked desktop shader pixels and two changing 703-pixel frames through the packaged WGL DLL to a CoreWindow swapchain.'
} finally {
    Remove-AppxPackage $package.PackageFullName
}
