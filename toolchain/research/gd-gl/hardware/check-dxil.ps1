param(
    [Parameter(Mandatory)]$Package,
    [Parameter(Mandatory)][ValidateSet('Run','Cancel','Stall')][string]$Scenario
)
$ErrorActionPreference = 'Stop'
if ($env:RUNNER_ENVIRONMENT -ne 'github-hosted') { throw 'This test requires a disposable hosted runner.' }
$state = Join-Path $env:LOCALAPPDATA "Packages/$($Package.PackageFamilyName)/LocalState"
[IO.Directory]::CreateDirectory($state) | Out-Null
$trace = Join-Path $state 'ui-result.txt'
$command = Join-Path $state 'ui-test-input.txt'
$position = 0

# Consume each entry once. The app appends a visible stage only after presenting
# its HUD. A previously saved GPU receipt alone cannot satisfy this test.
function Wait-Ui([string]$Expected, [int]$Timeout = 15) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    do {
        $lines = @()
        try {
            if ([IO.File]::Exists($trace)) { $lines = [IO.File]::ReadAllLines($trace) }
        } catch [IO.IOException] {} # writer is flushing a transition
        for ($i = $script:position; $i -lt $lines.Count; ++$i) {
            if ($lines[$i] -cmatch $Expected) {
                $script:position = $i + 1
                return $lines[$i]
            }
        }
        Start-Sleep -Milliseconds 75
    } while ($timer.Elapsed.TotalSeconds -lt $Timeout)
    $last = $lines | Where-Object { $_ -cmatch '^[a-z0-9:-]{1,64}$' } | Select-Object -Last 1
    throw "Timed out waiting for $Expected during $Scenario (last displayed stage $last)."
}

function Press([string]$Button) {
    [IO.File]::WriteAllText("$command.tmp", $Button)
    [IO.File]::Move("$command.tmp", $command)
}

$fixtureFiles = 'ui-test-input.txt','ui-test-input.txt.tmp','ui-test-enabled.txt','ui-test-stall.txt'
foreach ($name in $fixtureFiles + @('ui-result.txt','softpipe-result.txt','dxil-result.txt','gpu-stage.txt')) {
    [IO.File]::Delete((Join-Path $state $name))
}
try {
    [IO.File]::WriteAllText((Join-Path $state 'ui-test-enabled.txt'), '1')
    if ($Scenario -eq 'Stall') { [IO.File]::WriteAllText((Join-Path $state 'ui-test-stall.txt'), '1') }
    Start-Process explorer.exe "shell:AppsFolder\$($Package.PackageFamilyName)!App"
    $null = Wait-Ui '^ready-visible:close$' 60
    if ([IO.File]::ReadAllText((Join-Path $state 'softpipe-result.txt')) -cne 'passed') {
        throw 'The OpenGL scene failed before menu navigation.'
    }
    $executable = Join-Path $Package.InstallLocation 'probe.exe'
    $app = @(Get-Process -Name probe -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $executable })
    if ($app.Count -ne 1) { throw 'Could not identify the activated test process.' }
    Press 'down'
    $null = Wait-Ui '^ready-visible:run$'
    if ($Scenario -eq 'Cancel') {
        # B from the selected Run action must close and leave the GPU test untouched.
        Press 'b'
        $null = Wait-Ui '^closed$'
        if ([IO.File]::ReadAllText((Join-Path $state 'dxil-result.txt')) -cne 'not-run') {
            throw 'Backing out of the Run action started the optional GPU test.'
        }
    } else {
        Press 'up'
        $null = Wait-Ui '^ready-visible:close$'
        Press 'right'
        $null = Wait-Ui '^ready-visible:run$'
        Press 'a'
        $null = Wait-Ui '^running-visible$'
        $expected = if ($Scenario -eq 'Stall') {
            '^result-visible:worker-timeout$'
        } else {
            '^result-visible:(passed|pipeline-refused|root-signature)$'
        }
        $result = Wait-Ui $expected 24
        if ("result-visible:$([IO.File]::ReadAllText((Join-Path $state 'dxil-result.txt')))" -cne $result) {
            throw 'Displayed GPU result and saved GPU receipt disagree.'
        }
        Write-Host "GPU result displayed on this Windows adapter ($Scenario): $result"
        Press 'b'
        $null = Wait-Ui '^closed$'
    }
    if (!$app[0].WaitForExit(10000)) { throw 'The controller closed the HUD but the test process did not exit.' }
    Write-Host "PASS: fresh $Scenario activation, controller focus and B close."
} finally {
    foreach ($name in $fixtureFiles) { [IO.File]::Delete((Join-Path $state $name)) }
}
