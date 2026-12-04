# Build, test-sign and verify the standalone research host on a disposable Windows machine.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidatePattern('^0\.1\.[0-9]+\.[0-9]+$')][string]$Version,
    [Parameter(Mandatory)][string]$Output,
    [switch]$DisposableTestMachine
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
if ($env:RUNNER_ENVIRONMENT -ne 'github-hosted' -and !$DisposableTestMachine) {
    throw 'Signing temporarily trusts a generated certificate on this machine. Use -DisposableTestMachine on a disposable Windows builder.'
}
if (([version]$Version).Build -gt 65535 -or ([version]$Version).Revision -gt 65535) { throw 'MSIX version component exceeds 65535.' }
$identity = 'NexiaPC.DiscordResearch'
$publisher = 'CN=NexiaPC.DiscordResearch'
$msPublisher = 'CN=Microsoft Corporation, O=Microsoft Corporation, L=Redmond, S=Washington, C=US'
$winUiUrl = 'https://github.com/microsoft/microsoft-ui-xaml/releases/download/v2.8.6/Microsoft.UI.Xaml.2.8.x64.appx'
$winUiHash = '249d2afb41cc009494841372bd6dd2df46f87386d535ddf8d9f32c97226d2e46'
$redistTerms = 'https://learn.microsoft.com/en-us/visualstudio/releases/2022/redistribution'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$Output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
if (Test-Path -LiteralPath $Output) { throw 'The output directory must be new.' }

function Read-Manifest([string]$Package) {
    $zip = [IO.Compression.ZipFile]::OpenRead($Package)
    try {
        $entry = $zip.GetEntry('AppxManifest.xml')
        if (!$entry -or $entry.Length -gt 4MB) { throw "Missing or oversized manifest in $Package" }
        $stream = $entry.Open()
        try {
            $doc = [xml]::new()
            $doc.XmlResolver = $null
            $doc.Load($stream)
            Write-Output -NoEnumerate $doc
        } finally { $stream.Dispose() }
    } finally { $zip.Dispose() }
}
function Hash([string]$File) { (Get-FileHash -LiteralPath $File -Algorithm SHA256).Hash.ToLowerInvariant() }

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$msbuild = & $vswhere -latest -version '[17.0,18.0)' -products '*' -requires Microsoft.Component.MSBuild Microsoft.Component.NetFX.Native Microsoft.VisualStudio.ComponentGroup.UWP.NetCoreAndStandard Microsoft.VisualStudio.Component.Windows11SDK.22621 -find 'MSBuild\Current\Bin\MSBuild.exe' | Select-Object -First 1
if (!$msbuild) { throw 'VS 2022 managed UWP, .NET Native and Windows SDK 22621 components are required.' }
$sdk = "${env:ProgramFiles(x86)}\Windows Kits\10"
$sdkVersion = '10.0.22621.0'
$toolDir = "$sdk\bin\$sdkVersion\x64"
foreach ($path in @("$sdk\Platforms\UAP\$sdkVersion\Platform.xml", "$toolDir\makeappx.exe", "$toolDir\signtool.exe")) {
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Required SDK component missing at $path" }
}
Write-Host "MSBuild $msbuild, SDK $sdkVersion, target $identity $Version x64"
$scratch = if ($env:RUNNER_TEMP) { $env:RUNNER_TEMP } else { [IO.Path]::GetTempPath() }
$work = (New-Item -ItemType Directory -Path (Join-Path $scratch ([guid]::NewGuid().ToString()))).FullName
$cert = $null
$trusted = $false
try {
    # Stamp only the private lab package. Preserve its app identity across console updates.
    $research = New-Item -ItemType Directory -Path "$work\toolchain\research"
    Copy-Item "$PSScriptRoot\discord-host" $research.FullName -Recurse
    Copy-Item "$PSScriptRoot\discord-webview" $research.FullName -Recurse
    $logos = New-Item -ItemType Directory -Path "$work\src\host\NexiaAssets"
    foreach ($logo in 'StoreLogo.png','Square150x150Logo.png','Square44x44Logo.png') {
        Copy-Item "$repo\src\host\NexiaAssets\$logo" $logos.FullName
    }
    foreach ($license in @('LICENSE', 'THIRD-PARTY-NOTICES.md')) { Copy-Item "$repo\$license" $work }
    $project = "$research\discord-host\Nexia.DiscordResearch.csproj"
    $manifestPath = "$research\discord-host\Package.appxmanifest"
    $source = [xml]::new()
    $source.PreserveWhitespace = $true
    $source.Load($manifestPath)
    if ($source.Package.Identity.Name -cne $identity -or $source.Package.Identity.Publisher -cne $publisher) { throw 'Unexpected source research identity.' }
    $source.Package.Identity.SetAttribute('Version', $Version)
    $source.Save($manifestPath)

    $packageDir = "$work\packages"
    $appxArg = '/p:AppxPackageDir=' + ($packageDir.Replace('\','/') + '/')
    & $msbuild $project /restore /t:Build /m:2 /verbosity:minimal /nologo /p:Configuration=Release /p:Platform=x64 "/p:TargetPlatformVersion=$sdkVersion" /p:UseDotNetNativeToolchain=true /p:AppxBundle=Never /p:UapAppxPackageBuildMode=SideloadOnly /p:GenerateAppxPackageOnBuild=true /p:AppxPackageSigningEnabled=false /p:AppxAutoIncrementPackageRevision=false $appxArg
    $built = @(Get-ChildItem $packageDir -Recurse -File | Where-Object {
        $_.Extension -in '.appx','.msix' -and $_.FullName -notmatch '[\\/]Dependencies[\\/]'
    })
    if ($built.Count -ne 1) { throw "Expected one x64 app package, found $($built.Count)." }
    $app = (Read-Manifest $built[0].FullName).Package
    if ($app.Identity.Name -cne $identity -or $app.Identity.Publisher -cne $publisher -or $app.Identity.Version -ne $Version -or $app.Identity.ProcessorArchitecture -ne 'x64') { throw 'Built package identity does not match the research build.' }
    if (!(@($app.Dependencies.TargetDeviceFamily.Name) -contains 'Windows.Universal' -or @($app.Dependencies.TargetDeviceFamily.Name) -contains 'Windows.Xbox')) { throw 'No compatible target device family declared.' }

    $result = (New-Item -ItemType Directory -Path "$work\result").FullName
    $deploy = (New-Item -ItemType Directory -Path "$work\deploy").FullName
    New-Item -ItemType Directory "$deploy\Dependencies" | Out-Null
    $base = "Nexia-PC-Discord-Research-$Version-x64"
    $msix = "$result\$base.msix"
    $public = "$result\$base.cer"
    Copy-Item -LiteralPath $built[0].FullName -Destination $msix
    $cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject $publisher -KeyAlgorithm RSA -KeyLength 3072 -HashAlgorithm SHA256 -KeyExportPolicy NonExportable -CertStoreLocation Cert:\CurrentUser\My -NotAfter (Get-Date).AddDays(90)
    Export-Certificate -Cert $cert -FilePath $public | Out-Null
    & "$toolDir\signtool.exe" sign /sha1 $cert.Thumbprint /fd SHA256 $msix
    Import-Certificate -FilePath $public -CertStoreLocation Cert:\LocalMachine\Root | Out-Null
    $trusted = $true
    & "$toolDir\signtool.exe" verify /pa /v $msix
    $zip = [IO.Compression.ZipFile]::OpenRead($msix)
    try {
        $stream = $zip.GetEntry('AppxSignature.p7x').Open()
        try {
            $buffer = [IO.MemoryStream]::new()
            try { $stream.CopyTo($buffer); $p7x = $buffer.ToArray() } finally { $buffer.Dispose() }
        } finally { $stream.Dispose() }
    } finally { $zip.Dispose() }
    if ([Text.Encoding]::ASCII.GetString($p7x, 0, 4) -cne 'PKCX') { throw 'Invalid MSIX signature header.' }
    $signature = [Security.Cryptography.Pkcs.SignedCms]::new()
    $signature.Decode([byte[]]$p7x[4..($p7x.Length-1)])
    if ($signature.SignerInfos.Count -ne 1 -or $signature.SignerInfos[0].Certificate.Thumbprint -ne $cert.Thumbprint) {
        throw 'Signed package and exported research certificate differ.'
    }

    $unpacked = "$work\unpacked"
    & "$toolDir\makeappx.exe" unpack /p $msix /d $unpacked
    $exe = [string]$app.Applications.Application.Executable
    if (!$exe -or $exe -match '[:/\\]|\.\.' -or !(Test-Path "$unpacked\$exe") -or !(Test-Path "$unpacked\resources.pri")) { throw 'App executable or compiled resource index missing.' }
    $nuget = if ($env:NUGET_PACKAGES) { $env:NUGET_PACKAGES } else { Join-Path $env:USERPROFILE '.nuget\packages' }
    # A desktop loader or a pre-Xbox SDK can package successfully on Windows.
    # Verify the actual signed payload against the pinned UWP projection and x64 loader.
    $webSdk = Join-Path $nuget 'microsoft.web.webview2/1.0.2849.39'
    foreach ($relative in @(
        'lib/Microsoft.Web.WebView2.Core.winmd',
        'runtimes/win-x64/native_uap/Microsoft.Web.WebView2.Core.dll',
        'runtimes/win-x64/native/WebView2Loader.dll'
    )) {
        $name = [IO.Path]::GetFileName($relative)
        if ((Hash (Join-Path $unpacked $name)) -ne (Hash (Join-Path $webSdk $relative))) {
            throw "Signed MSIX contains a different WebView2 SDK artifact: $name"
        }
    }
    $probe = "$unpacked\Assets\DiscordProbe"
    $pages = @('index.html','video.html')
    if (@(Get-ChildItem $probe -Recurse -File).Count -ne $pages.Count) { throw 'Unexpected number of web probe assets.' }
    foreach ($page in $pages) {
        if ((Hash "$probe\$page") -ne (Hash "$PSScriptRoot\discord-webview\$page")) { throw "Packaged page differs from source: $page" }
    }
    foreach ($script in @('DiscordControls.js','DiscordBoot.js')) {
        if ((Hash "$unpacked\Assets\Host\$script") -ne (Hash "$PSScriptRoot\discord-host\$script")) {
            throw "Packaged Discord host script differs from source: $script"
        }
    }
    foreach ($notice in @('LICENSE','THIRD-PARTY-NOTICES.md')) {
        if ((Hash "$unpacked\$notice") -ne (Hash "$repo\$notice")) { throw "Packaged attribution differs from source: $notice" }
    }
    Copy-Item $msix,$public $deploy
    Copy-Item "$repo\LICENSE","$repo\THIRD-PARTY-NOTICES.md" $deploy
    # Traverse actual manifests. Only stage unmodified Release x64 or neutral
    # frameworks emitted for sideloading by MSBuild. Never publish SDK/tool files.
    $candidateFiles = @(Get-ChildItem $packageDir -Recurse -File | Where-Object {
        $_.Extension -in '.appx','.msix' -and $_.FullName -match '[\\/]Dependencies[\\/]'
    })
    # Some UWP builds resolve a framework from the registered SDK or NuGet
    # without copying it to the unsigned app's Dependencies folder.
    $retailVC = "${env:ProgramFiles(x86)}\Microsoft SDKs\Windows Kits\10\ExtensionSDKs\Microsoft.VCLibs\14.0\AppX\Retail\x64\Microsoft.VCLibs.x64.14.00.appx"
    $retailDesktopVC = "${env:ProgramFiles(x86)}\Microsoft SDKs\Windows Kits\10\ExtensionSDKs\Microsoft.VCLibs.Desktop\14.0\AppX\Retail\x64\Microsoft.VCLibs.x64.14.00.Desktop.appx"
    $fallbacks = @(
        "$nuget\microsoft.ui.xaml\2.8.6\tools\AppX\x64\Release\Microsoft.UI.Xaml.2.8.appx",
        "$nuget\runtime.win10-x64.microsoft.net.native.compiler\2.2.12-rel-31116-00\tools\Runtime\x64\Microsoft.NET.Native.Runtime.2.2.appx",
        "$nuget\runtime.win10-x64.microsoft.net.native.sharedlibrary\2.2.8-rel-31116-00\tools\SharedLibrary\ret\Native\Microsoft.NET.Native.Framework.2.2.appx",
        $retailVC,
        $retailDesktopVC
    )
    foreach ($fallback in $fallbacks) {
        if (Test-Path -LiteralPath $fallback -PathType Leaf) { $candidateFiles += Get-Item -LiteralPath $fallback }
    }
    $candidates = foreach ($file in $candidateFiles) {
        $m = (Read-Manifest $file.FullName).Package
        if ($m.Properties.Framework -eq 'true' -and $m.Identity.ProcessorArchitecture -in 'x64','neutral') {
            [pscustomobject]@{File=$file.FullName; Id=$m.Identity; Manifest=$m}
        }
    }
    $pending = [Collections.Generic.Queue[object]]::new()
    foreach ($d in @($app.Dependencies.PackageDependency)) { if ($d) { $pending.Enqueue($d) } }
    $included = @{}
    $inventory = [Collections.Generic.List[string]]::new()
    while ($pending.Count) {
        $d = $pending.Dequeue()
        $name = [string]$d.Name
        if ($name -cnotin @('Microsoft.UI.Xaml.2.8','Microsoft.NET.Native.Framework.2.2','Microsoft.NET.Native.Runtime.2.2','Microsoft.VCLibs.140.00','Microsoft.VCLibs.140.00.UWPDesktop')) { throw "Unreviewed research framework dependency: $name" }
        $candidate = @($candidates | Where-Object {
            $_.Id.Name -ceq $name -and $_.Id.Publisher -ceq $msPublisher -and
            (!$d.Publisher -or $_.Id.Publisher -ceq $d.Publisher) -and ([version]$_.Id.Version -ge [version]$d.MinVersion)
        } | Sort-Object { [version]$_.Id.Version } -Descending) | Select-Object -First 1
        if (!$candidate -and $name -ceq 'Microsoft.VCLibs.140.00.UWPDesktop' -and [version]$d.MinVersion -le [version]'14.0.33321.0') {
            $desktopFile = "$work\Microsoft.VCLibs.x64.14.00.Desktop.appx"
            Invoke-WebRequest 'https://download.microsoft.com/download/4/7/c/47c6134b-d61f-4024-83bd-b9c9ea951c25/Microsoft.VCLibs.x64.14.00.Desktop.appx' -OutFile $desktopFile
            if ((Hash $desktopFile) -ne 'b56a9101f706f9d95f815f5b7fa6efbac972e86573d378b96a07cff5540c5961') { throw 'Desktop VC retail download differs from the pinned Microsoft package.' }
            $m = (Read-Manifest $desktopFile).Package
            if ($m.Properties.Framework -ne 'true' -or $m.Identity.Name -cne $name -or $m.Identity.Publisher -cne $msPublisher -or ($d.Publisher -and $d.Publisher -cne $msPublisher) -or $m.Identity.ProcessorArchitecture -ne 'x64' -or $m.Identity.Version -ne '14.0.33321.0') { throw 'Unexpected Microsoft Desktop VC retail identity.' }
            $candidate = [pscustomobject]@{File=$desktopFile; Id=$m.Identity; Manifest=$m}
        }
        if (!$candidate) { throw "Missing eligible signed framework: $name (minimum $($d.MinVersion))." }
        if ($name -ceq 'Microsoft.VCLibs.140.00.UWPDesktop' -and @($candidate.Manifest.Dependencies.TargetDeviceFamily.Name) -notcontains 'Windows.Universal' -and @($candidate.Manifest.Dependencies.TargetDeviceFamily.Name) -notcontains 'Windows.Xbox') { throw "Framework $name has no compatible device family." }
        if ($included.ContainsKey($name)) { continue }
        & "$toolDir\signtool.exe" verify /pa $candidate.File
        $hash = Hash $candidate.File
        $included[$name] = $true
        $fileName = "$name.$($candidate.Id.ProcessorArchitecture).appx"
        if ($name -ceq 'Microsoft.UI.Xaml.2.8') {
            if ($hash -ne $winUiHash -or $candidate.Id.Version -ne '8.2310.30001.0') { throw 'Built WinUI framework differs from the pinned Microsoft release.' }
            $from = "[Download directly from Microsoft]($winUiUrl)"
        } else {
            Copy-Item -LiteralPath $candidate.File -Destination "$result\$fileName"
            Copy-Item -LiteralPath $candidate.File -Destination "$deploy\Dependencies\$fileName"
            $from = "Dependencies/$fileName in the deployment ZIP"
        }
        $inventory.Add("| $name | $($candidate.Id.Version) | $from | $hash |")
        foreach ($child in @($candidate.Manifest.Dependencies.PackageDependency)) { if ($child) { $pending.Enqueue($child) } }
    }
    if (!$included.ContainsKey('Microsoft.UI.Xaml.2.8')) { throw 'The reviewed WinUI framework is missing from the built manifest.' }

    $sourceCommit = (git -C $repo rev-parse HEAD).Trim()
    $instructions = @(
        "# Nexia PC Discord Research $Version", '',
        'This standalone x64 UWP test opens the official Discord site and two local browser capability probes. Xbox sign-in, audio, video and screen capture require hardware testing.', '',
        '1. If an earlier Nexia PC Browser Lab is installed, update it in place with this MSIX. The package identity and WinUI framework are the same. The CER is the public test certificate for this build.',
        "2. For a fresh console, download the [WinUI x64 APPX from Microsoft]($winUiUrl). Extract the other APPX files listed below from the Dependencies directory in the private deployment ZIP.",
        '3. Open Xbox Device Portal in Developer Mode. Select the research MSIX in Add, then select the required APPX files as dependencies. Follow the normal test-package trust flow on the console. Launch Nexia PC Browser Lab from Dev Home.', '',
        '| Required framework | Package version | Download | SHA-256 |', '| --- | --- | --- | --- |'
    ) + $inventory.ToArray() + @('', "Source commit: $sourceCommit", '',
        "The included Microsoft framework packages are unmodified retail redistributables. [Microsoft distribution terms]($redistTerms). WebView2 uses the browser runtime supplied by the operating system.")
    $instructions | Set-Content "$result\INSTALL.md" -Encoding utf8NoBOM
    Copy-Item "$result\INSTALL.md" $deploy
    [IO.Compression.ZipFile]::CreateFromDirectory($deploy, "$result\$base-deploy.zip")
    $checksums = Get-ChildItem $result -File | Sort-Object Name | ForEach-Object { "$(Hash $_.FullName)  $($_.Name)" }
    $checksums | Set-Content "$result\SHA256SUMS.txt" -Encoding utf8NoBOM
    Move-Item $result $Output
} finally {
    if ($trusted) { Remove-Item -LiteralPath "Cert:\LocalMachine\Root\$($cert.Thumbprint)" }
    if ($cert) { Remove-Item -LiteralPath "Cert:\CurrentUser\My\$($cert.Thumbprint)" -DeleteKey }
    Remove-Item -LiteralPath $work -Force -Recurse
}
