# Package the existing transparent dial on a theme-specific circular Windows backing.
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$root=(Resolve-Path "$PSScriptRoot\..").Path
$src=[Drawing.Bitmap]::FromFile("$root\resources\dial.png")
$sizes=16,20,24,28,32,36,40,44,48,60,64,72,80,96,128,256
$header="#pragma once`nnamespace safari {`n"
foreach($mode in @("Light","Dark")){
    $data=@{}
    $name=if($mode -eq "Light"){"app"}else{"app-dark"}
    $tile=[Drawing.Bitmap]::new(1024,1024,[Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g=[Drawing.Graphics]::FromImage($tile)
    $g.SmoothingMode='AntiAlias'
    $g.InterpolationMode='HighQualityBicubic'
    $g.PixelOffsetMode='HighQuality'
    $outer=if($mode -eq "Light"){"#ffffff"}else{"#e7ebf3"}
    $inner=if($mode -eq "Light"){"#f7f9ff"}else{"#9aacbf"}
    $ring=[Drawing.Drawing2D.LinearGradientBrush]::new([Drawing.Rectangle]::new(0,0,1024,1024),[Drawing.ColorTranslator]::FromHtml($outer),[Drawing.ColorTranslator]::FromHtml($inner),90.0)
    $g.FillEllipse($ring,13,13,998,998)
    $edge=[Drawing.Pen]::new([Drawing.Color]::FromArgb(60,85,104,134),4.0)
    $g.DrawEllipse($edge,14,14,996,996)
    $g.DrawImage($src,0,0,1024,1024)
    $pivot=[Drawing.Pen]::new([Drawing.Color]::White,7.0)
    $g.DrawEllipse($pivot,475,475,74,74)
    $pivot.Dispose()
    $ring.Dispose()
    $edge.Dispose()
    $g.Dispose()
    foreach($size in $sizes){
        $bmp=[Drawing.Bitmap]::new($size,$size,[Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $g=[Drawing.Graphics]::FromImage($bmp)
        $g.InterpolationMode='HighQualityBicubic'
        $g.PixelOffsetMode='HighQuality'
        $g.DrawImage($tile,0,0,$size,$size)
        $g.Dispose()
        $stream=[IO.MemoryStream]::new()
        $bmp.Save($stream,[Drawing.Imaging.ImageFormat]::Png)
        $data[$size]=$stream.ToArray()
        $bmp.Dispose()
        $stream.Dispose()
    }
    $tile.Dispose()
$buffer=[IO.MemoryStream]::new()
$writer=[IO.BinaryWriter]::new($buffer)
$writer.Write([uint16]0)
$writer.Write([uint16]1)
$writer.Write([uint16]$sizes.Count)
$offset=6+16*$sizes.Count
foreach($size in $sizes){
    $writer.Write([byte]($size%256))
    $writer.Write([byte]($size%256))
    $writer.Write([uint16]0)
    $writer.Write([uint16]1)
    $writer.Write([uint16]32)
    $writer.Write([int]$data[$size].Length)
    $writer.Write([int]$offset)
    $offset+=$data[$size].Length
}
foreach($size in $sizes){$writer.Write([byte[]]$data[$size])}
$writer.Flush()
[IO.File]::WriteAllBytes("$root\resources\$name.ico",$buffer.ToArray())
$writer.Dispose()
$buffer.Dispose()

    $base=[Convert]::ToBase64String($data[128])
    if($base.Length -ge 65535){throw 'Application logo exceeds the compiler string limit'}
    $lines=[regex]::Matches($base,'.{1,120}') | ForEach-Object {'    "'+$_.Value+'"'}
    $header+="inline const char* compass$mode() { return`n"+($lines -join "`n")+"; }`n"
    if ($mode -eq 'Light') {
        [IO.File]::WriteAllBytes("$root\resources\logo.png",$data[256])
        [IO.File]::WriteAllText("$root\resources\logo_base64.txt",$base)
    } else {
        [IO.File]::WriteAllBytes("$root\resources\logo-dark.png",$data[256])
    }
}
$src.Dispose()
[IO.File]::WriteAllText("$root\src\logo_data.h",$header+"}`n")
