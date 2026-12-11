param([Parameter(Mandatory)][string]$LocalState)
# The hosted Windows fixture automatically exercises the button's compute test.
$receipt = Join-Path $LocalState 'dxil-result.txt'
$timer = [Diagnostics.Stopwatch]::StartNew()
do {
    $value = if (Test-Path -LiteralPath $receipt) { Get-Content -LiteralPath $receipt -Raw }
    if ($value -and $value -notin 'not-run','started') { break }
    Start-Sleep -Milliseconds 100
} while ($timer.Elapsed.TotalSeconds -lt 20)
if ($value -cnotin 'passed','pipeline-refused','root-signature') {
    throw 'The optional GPU test produced no valid adapter result on the Windows runner.'
}
Write-Host "Signed-bytecode SM6 compute result on this Windows adapter: $value"
