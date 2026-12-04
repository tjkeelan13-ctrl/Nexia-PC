# Windows OCR operates entirely in memory. Callers only emit allowlisted labels.
Add-Type -AssemblyName System.Runtime.WindowsRuntime
$null = [Windows.Graphics.Imaging.BitmapDecoder,Windows.Graphics.Imaging,ContentType=WindowsRuntime]
$null = [Windows.Graphics.Imaging.SoftwareBitmap,Windows.Graphics.Imaging,ContentType=WindowsRuntime]
$null = [Windows.Media.Ocr.OcrEngine,Windows.Foundation,ContentType=WindowsRuntime]
$null = [Windows.Media.Ocr.OcrResult,Windows.Foundation,ContentType=WindowsRuntime]
$awaiter = [System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object {
    $_.Name -eq 'AsTask' -and $_.IsGenericMethod -and $_.GetParameters().Count -eq 1 -and
    $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1'
} | Select-Object -First 1
function Await-WinRT($operation, [type]$resultType) {
    $task = $awaiter.MakeGenericMethod($resultType).Invoke($null, @($operation))
    if (!$task.Wait(15000)) { throw 'Windows OCR timed out.' }
    $task.Result
}
$ocr = [Windows.Media.Ocr.OcrEngine]::TryCreateFromUserProfileLanguages()
if (!$ocr) { throw 'A Windows OCR language is required on the disposable test runner.' }

function Read-WindowText([Drawing.Bitmap]$bitmap) {
    $memory = [IO.MemoryStream]::new()
    try {
        $bitmap.Save($memory, [Drawing.Imaging.ImageFormat]::Png)
        $memory.Position = 0
        $stream = [System.IO.WindowsRuntimeStreamExtensions]::AsRandomAccessStream($memory)
        $decoder = Await-WinRT ([Windows.Graphics.Imaging.BitmapDecoder]::CreateAsync($stream)) ([Windows.Graphics.Imaging.BitmapDecoder])
        $pixels = Await-WinRT ($decoder.GetSoftwareBitmapAsync()) ([Windows.Graphics.Imaging.SoftwareBitmap])
        try { Await-WinRT ($ocr.RecognizeAsync($pixels)) ([Windows.Media.Ocr.OcrResult]) }
        finally { $pixels.Dispose() }
    } finally {
        if ($stream) { $stream.Dispose() }
        $memory.Dispose()
    }
}

function Measure-OfficialPage([IntPtr]$handle) {
    # Only labels from the disposable signed-out sign-in surface are recognized.
    # No text, image, field value or URL from the official site is recorded.
    $timer = [Diagnostics.Stopwatch]::StartNew()
    do {
        $image = [FixtureCapture]::ReadForeground($handle)
        try {
            $content = (Read-WindowText $image).Text
            if ($content -match 'password' -and $content -match 'email|phone number|welcome back') { return 'sign-in-form' }
            if ($content -match 'verify you are human|checking your browser|just a moment|access denied|you have been blocked') { return 'service-challenge' }
            $last = if ([FixtureCapture]::LooksWhite($image)) { 'white-surface' } else { 'unrecognized-surface' }
        } finally { $image.Dispose() }
        Start-Sleep -Seconds 2
    } while ($timer.ElapsedMilliseconds -lt 25000)
    $last
}
