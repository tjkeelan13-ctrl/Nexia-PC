# Run on Windows with PowerShell 7.4+, Python 3 and a staged Nexia launcher.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Stage,
    [Parameter(Mandatory)][string]$Output,
    [Parameter(Mandatory)][string]$Version,
    [switch]$HostedRunnerTrust,
    [ValidateSet('baseline', 'steam-library')][string]$ProfileName = 'baseline'
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$trustStore = 'Cert:\CurrentUser\Root'
if ($HostedRunnerTrust) {
    if ($env:RUNNER_ENVIRONMENT -ne 'github-hosted') {
        throw 'Machine trust is reserved for disposable GitHub-hosted runners.'
    }
    # The current-user Root store can show a modal confirmation in an unattended job.
    $trustStore = 'Cert:\LocalMachine\Root'
}
$Stage = (Resolve-Path -LiteralPath $Stage).Path
$Output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
if (Test-Path -LiteralPath $Output) {
    throw 'Use a new output directory outside the stage.'
}
if ($Output.StartsWith("$Stage\", [StringComparison]::OrdinalIgnoreCase)) {
    throw 'The output directory must be outside the stage.'
}
# Check the staged identity before generating the resource index or signing.
& python "$PSScriptRoot/check-payload.py" $Stage $Version --profile $ProfileName

$work = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid()))
$cert = $null
$trusted = $false
try {
    $sdk = Join-Path $work sdk.zip
    $sdkUrl = 'https://api.nuget.org/v3-flatcontainer/microsoft.windows.sdk.buildtools/10.0.26100.6584/microsoft.windows.sdk.buildtools.10.0.26100.6584.nupkg'
    Invoke-WebRequest -Uri $sdkUrl -OutFile $sdk -MaximumRetryCount 3 -RetryIntervalSec 5
    if ((Get-FileHash -Algorithm SHA256 $sdk).Hash -ne '0fe1f6a5e83781e72a6506c94aed73f17897e0ac4421aedd13560baddd228586') {
        throw 'Windows SDK BuildTools checksum mismatch.'
    }
    Expand-Archive -LiteralPath $sdk -DestinationPath (Join-Path $work sdk)
    $bin = Join-Path $work 'sdk/bin/10.0.26100.0/x64'
    $payload = Join-Path $work payload
    Copy-Item -LiteralPath $Stage -Destination $payload -Recurse
    $config = Join-Path $work priconfig.xml
    & "$bin/makepri.exe" createconfig /cf $config /dq en-US
    & "$bin/makepri.exe" new /pr $payload /cf $config /mn "$payload/AppxManifest.xml" /of "$payload/resources.pri"

    $result = Join-Path $work result
    New-Item -ItemType Directory -Path $result | Out-Null
    $package = Join-Path $result "Nexia-PC-$Version-x64-test.msix"
    & "$bin/makeappx.exe" pack /d $payload /p $package /h SHA256

    $cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject 'CN=Greenhouse' `
        -KeyAlgorithm RSA -KeyLength 3072 -HashAlgorithm SHA256 -KeyExportPolicy NonExportable `
        -CertStoreLocation Cert:\CurrentUser\My -NotAfter (Get-Date).AddDays(90)
    $publicCert = Join-Path $result 'Nexia-PC-test.cer'
    Export-Certificate -Cert $cert -FilePath $publicCert | Out-Null
    & "$bin/signtool.exe" sign /sha1 $cert.Thumbprint /fd SHA256 $package
    Write-Host "Trusting the public test certificate in $trustStore"
    Import-Certificate -FilePath $publicCert -CertStoreLocation $trustStore | Out-Null
    $trusted = $true
    Write-Host 'Verifying the signed MSIX with SignTool'
    & "$bin/signtool.exe" verify /pa /v $package

    # Round-trip with Microsoft's unpacker before comparing the actual payload.
    $unpacked = Join-Path $work unpacked
    Write-Host 'Unpacking the signed MSIX and comparing its payload'
    & "$bin/makeappx.exe" unpack /p $package /d $unpacked
    & python "$PSScriptRoot/check-payload.py" $payload $Version --profile $ProfileName --compare $unpacked
    $hash = (Get-FileHash -Algorithm SHA256 $package).Hash.ToLowerInvariant()
    "$hash  $([IO.Path]::GetFileName($package))" | Set-Content (Join-Path $result SHA256SUMS.txt)
    Move-Item -LiteralPath $result -Destination $Output
} finally {
    if ($cert) {
        if ($trusted) {
            Remove-Item -LiteralPath (Join-Path $trustStore $cert.Thumbprint)
        }
        Remove-Item -LiteralPath "Cert:\CurrentUser\My\$($cert.Thumbprint)" -DeleteKey
    }
    Remove-Item -LiteralPath $work.FullName -Recurse -Force
}
