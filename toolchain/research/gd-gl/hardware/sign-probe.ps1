# Assemble the isolated, already-activated UWP probe into a Developer Mode MSIX.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Build, [Parameter(Mandatory)][string]$Output)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
if ($env:RUNNER_ENVIRONMENT -ne 'github-hosted') { throw 'This signing test requires a disposable hosted runner.' }
$root = (Resolve-Path "$PSScriptRoot/../../../..").Path
$buildPath = (Resolve-Path -LiteralPath $Build).Path
$outputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
if (Test-Path -LiteralPath $outputPath) { throw 'Use a fresh output directory.' }
$layout = Join-Path $buildPath app
$packageId = 'NexiaPC.SoftpipeQualification'
$subject = 'CN=NexiaPC.Research'
$version = "1.0.$([uint16]$env:GITHUB_RUN_NUMBER).$([uint16]$env:GITHUB_RUN_ATTEMPT)"
$base = "Nexia-PC-OpenGL-Test-$version-x64"
$work = New-Item -ItemType Directory -Path ([IO.Path]::Combine([IO.Path]::GetTempPath(), [guid]::NewGuid()))
$cert = $null
$installed = $false
$trusted = $false
try {
    $stage = New-Item -ItemType Directory -Path "$work/payload"
    foreach ($file in 'probe.exe','opengl32.dll','osmesa.dll','Square150x150Logo.png','Square44x44Logo.png','StoreLogo.png') {
        Copy-Item -LiteralPath "$layout/$file" -Destination $stage
    }
    [xml]$manifest = Get-Content -Raw "$layout/AppxManifest.xml"
    $identity = $manifest.Package.Identity
    if ($identity.Name -ne $packageId -or $identity.Publisher -ne $subject -or $identity.ProcessorArchitecture -ne 'x64') { throw 'Unexpected test identity.' }
    $identity.SetAttribute('Version', $version)
    # The same signed package runs on the hosted test machine and the console.
    $desktop = $manifest.Package.Dependencies.TargetDeviceFamily
    $desktop.SetAttribute('Name', 'Windows.Desktop')
    $xbox = $desktop.CloneNode($true)
    $xbox.SetAttribute('Name', 'Windows.Xbox')
    $xbox.SetAttribute('MinVersion', '10.0.17763.0')
    $desktop.ParentNode.InsertAfter($xbox, $desktop) | Out-Null
    $manifest.Package.Properties.DisplayName = 'Nexia PC OpenGL Test'
    $manifest.Package.Applications.Application.VisualElements.SetAttribute('DisplayName', 'Nexia PC OpenGL Test')
    $manifest.Save("$stage/AppxManifest.xml")
    $notices = New-Item -ItemType Directory -Path "$stage/Notices"
    Copy-Item -LiteralPath "$root/LICENSE" -Destination "$notices/Nexia-PC-GPL.txt"
    Copy-Item -LiteralPath "$buildPath/mesa-24.3.4/licenses" -Destination "$notices/Mesa-licenses" -Recurse
    Copy-Item -LiteralPath "$buildPath/mesa-24.3.4/docs/license.rst" -Destination "$notices/Mesa-licensing.txt"
    Copy-Item -LiteralPath "$PSScriptRoot/README.md" -Destination "$notices/OpenGL-test.txt"
    $bin = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10/bin/10.0.26100.0/x64'
    & "$bin/makepri.exe" createconfig /cf "$work/priconfig.xml" /dq en-US
    & "$bin/makepri.exe" new /pr $stage /cf "$work/priconfig.xml" /mn "$stage/AppxManifest.xml" /of "$stage/resources.pri"
    if (!(Get-Item -LiteralPath "$stage/resources.pri").Length) { throw 'Missing package resource index.' }
    $result = New-Item -ItemType Directory -Path "$work/result"
    $msix = Join-Path $result "$base.msix"
    & "$bin/makeappx.exe" pack /d $stage /p $msix /h SHA256
    $cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject $subject -KeyAlgorithm RSA -KeyLength 3072 `
        -HashAlgorithm SHA256 -KeyExportPolicy NonExportable -CertStoreLocation Cert:\CurrentUser\My -NotAfter (Get-Date).AddDays(90)
    $publicCert = Join-Path $result "$base.cer"
    Export-Certificate -Cert $cert -FilePath $publicCert | Out-Null
    & "$bin/signtool.exe" sign /sha1 $cert.Thumbprint /fd SHA256 $msix
    Import-Certificate -FilePath $publicCert -CertStoreLocation Cert:\LocalMachine\Root | Out-Null
    $trusted = $true
    & "$bin/signtool.exe" verify /pa $msix
    $unpacked = Join-Path $work unpacked
    & "$bin/makeappx.exe" unpack /p $msix /d $unpacked
    foreach ($source in Get-ChildItem -LiteralPath $stage -Recurse -File) {
        $relative = [IO.Path]::GetRelativePath($stage.FullName, $source.FullName)
        $restored = Join-Path $unpacked $relative
        if ((Get-FileHash -LiteralPath $restored).Hash -ne (Get-FileHash -LiteralPath $source.FullName).Hash) {
            throw "Signed payload differs for $relative."
        }
    }
    # Install and launch the actual signed package. A prior loose layout made the same receipt.
    if (Get-AppxPackage -Name $packageId) { throw 'The earlier registration was not removed.' }
    Add-AppxPackage -Path $msix
    $installed = $true
    $package = Get-AppxPackage -Name $packageId
    if ($package.Version -ne $version -or $package.Publisher -ne $subject) { throw 'Unexpected installed package.' }
    $receipt = Join-Path $env:LOCALAPPDATA "Packages/$($package.PackageFamilyName)/LocalState/softpipe-result.txt"
    if (Test-Path -LiteralPath $receipt) { Remove-Item -LiteralPath $receipt }
    Start-Process explorer.exe "shell:AppsFolder\$($package.PackageFamilyName)!App"
    $timer = [Diagnostics.Stopwatch]::StartNew()
    do {
        Start-Sleep -Milliseconds 250
        if ((Test-Path -LiteralPath $receipt) -and (Get-Item -LiteralPath $receipt).Length) { break }
    } while ($timer.Elapsed.TotalSeconds -lt 60)
    if (!(Test-Path -LiteralPath $receipt)) { throw 'Signed package did not return a receipt.' }
    $status = Get-Content -LiteralPath $receipt -Raw
    if ($status -cne 'passed') { throw 'The installed signed package failed its renderer test.' }
    & "$PSScriptRoot/check-dxil.ps1" -LocalState (Split-Path $receipt)
    # Microsoft lists this Retail UWP framework for distribution with sideloaded apps.
    # Keep the original signed file outside our MSIX for Device Portal's dependency picker.
    $framework = Join-Path ${env:ProgramFiles(x86)} 'Microsoft SDKs/Windows Kits/10/ExtensionSDKs/Microsoft.VCLibs/14.0/AppX/Retail/x64/Microsoft.VCLibs.x64.14.00.appx'
    & "$bin/signtool.exe" verify /pa $framework
    Copy-Item -LiteralPath $framework -Destination $result
    Copy-Item "$PSScriptRoot/README.md" -Destination "$result/README.md"
    $revision = git -C $root rev-parse --verify HEAD
    if ($revision -cne $env:GITHUB_SHA) { throw 'Checkout revision does not match the workflow.' }
    git -C $root archive --format=zip "--output=$result/Nexia-PC-OpenGL-source.zip" $revision
    $revision | Set-Content "$result/SOURCE-COMMIT.txt" -Encoding ascii
    if ((Get-FileHash "$buildPath/mesa.tar.xz").Hash -ne 'e641ae27191d387599219694560d221b7feaa91c900bcec46bf444218ed66025') { throw 'Unexpected Mesa source.' }
    Copy-Item "$buildPath/mesa.tar.xz" -Destination "$result/Mesa-24.3.4-source.tar.xz"
    $hashes = Get-ChildItem $result -File | Sort-Object Name | ForEach-Object {
        "{0}  {1}" -f ((Get-FileHash $_.FullName).Hash.ToLowerInvariant()), $_.Name
    }
    $hashes | Set-Content "$result/SHA256SUMS.txt" -Encoding ascii
    Move-Item -LiteralPath $result.FullName -Destination $outputPath
} finally {
    try {
        if ($installed) { Get-AppxPackage -Name $packageId | Remove-AppxPackage }
    } finally {
        if ($trusted) { Remove-Item "Cert:\LocalMachine\Root\$($cert.Thumbprint)" }
        if ($cert) { Remove-Item "Cert:\CurrentUser\My\$($cert.Thumbprint)" -DeleteKey }
        Remove-Item -LiteralPath $work.FullName -Recurse -Force
    }
}
