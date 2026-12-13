$ErrorActionPreference = 'Stop'
$asnoRoot = Split-Path -Parent $PSScriptRoot
$asnoSource = Join-Path $asnoRoot 'src\desktop-winui\Assets\asno-mark.jpg'
$asnoOutput = Join-Path $asnoRoot 'packaging\assets'
New-Item -ItemType Directory -Path $asnoOutput -Force | Out-Null
Add-Type -AssemblyName System.Drawing
$asnoImage = [System.Drawing.Image]::FromFile($asnoSource)
function New-AsnoPng([int]$Size) {
    $asnoBitmap = [System.Drawing.Bitmap]::new($Size, $Size, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $asnoGraphics = [System.Drawing.Graphics]::FromImage($asnoBitmap)
    $asnoStream = [System.IO.MemoryStream]::new()
    try {
        $asnoGraphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $asnoGraphics.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
        $asnoGraphics.DrawImage($asnoImage, [System.Drawing.Rectangle]::new(0, 0, $Size, $Size))
        $asnoBitmap.Save($asnoStream, [System.Drawing.Imaging.ImageFormat]::Png)
        return ,$asnoStream.ToArray()
    } finally { $asnoGraphics.Dispose(); $asnoBitmap.Dispose(); $asnoStream.Dispose() }
}
try {
    foreach ($asnoLogo in @(@('StoreLogo.png',50), @('Square150x150Logo.png',150), @('Square44x44Logo.png',44))) {
        [IO.File]::WriteAllBytes((Join-Path $asnoOutput $asnoLogo[0]), (New-AsnoPng $asnoLogo[1]))
    }
    $asnoSizes = @(16, 20, 24, 32, 40, 48, 64, 128, 256)
    $asnoFrames = [Collections.Generic.List[byte[]]]::new()
    foreach ($asnoSize in $asnoSizes) { $asnoFrames.Add((New-AsnoPng $asnoSize)) }
    $asnoIcon = [IO.MemoryStream]::new()
    $asnoWriter = [IO.BinaryWriter]::new($asnoIcon)
    try {
        $asnoWriter.Write([uint16]0); $asnoWriter.Write([uint16]1); $asnoWriter.Write([uint16]$asnoSizes.Count)
        $asnoOffset = 6 + 16 * $asnoSizes.Count
        for ($asnoIndex = 0; $asnoIndex -lt $asnoSizes.Count; $asnoIndex++) {
            $asnoDimension = if ($asnoSizes[$asnoIndex] -eq 256) { 0 } else { $asnoSizes[$asnoIndex] }
            $asnoWriter.Write([byte]$asnoDimension); $asnoWriter.Write([byte]$asnoDimension)
            $asnoWriter.Write([byte]0); $asnoWriter.Write([byte]0)
            $asnoWriter.Write([uint16]1); $asnoWriter.Write([uint16]32)
            $asnoWriter.Write([uint32]$asnoFrames[$asnoIndex].Length); $asnoWriter.Write([uint32]$asnoOffset)
            $asnoOffset += $asnoFrames[$asnoIndex].Length
        }
        foreach ($asnoFrame in $asnoFrames) { $asnoWriter.Write($asnoFrame) }
        $asnoWriter.Flush()
        [IO.File]::WriteAllBytes((Join-Path $asnoOutput 'asno.ico'), $asnoIcon.ToArray())
    } finally { $asnoWriter.Dispose(); $asnoIcon.Dispose() }
} finally { $asnoImage.Dispose() }
Write-Output 'Ícones e logos gerados a partir da imagem sem rédea, sem alterar o original.'
