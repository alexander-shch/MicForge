param([string]$BuildDirectory = 'build')

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class TurdPolishIconResources {
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern IntPtr LoadLibraryExW(string file, IntPtr reserved, uint flags);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern IntPtr LoadImageW(IntPtr instance, string name, uint type, int width, int height, uint flags);
    [DllImport("user32.dll")] public static extern bool DestroyIcon(IntPtr icon);
    [DllImport("kernel32.dll")] public static extern bool FreeLibrary(IntPtr module);
}
'@
$exe = (Resolve-Path -LiteralPath (Join-Path $BuildDirectory 'TurdPolish_artefacts/Release/Standalone/TurdPolish.exe')).Path
$module = [TurdPolishIconResources]::LoadLibraryExW($exe, [IntPtr]::Zero, 2)
if ($module -eq [IntPtr]::Zero) { throw 'Could not open the standalone executable resources.' }
$icon = [IntPtr]::Zero
try {
    $icon = [TurdPolishIconResources]::LoadImageW($module, 'IDI_ICON1', 1, 16, 16, 0)
    if ($icon -eq [IntPtr]::Zero) { throw 'The native tray icon resource could not be loaded.' }
    $image = [System.Drawing.Icon]::FromHandle($icon).ToBitmap()
    try {
        $coloured = 0
        for ($y = 0; $y -lt $image.Height; $y++) {
            for ($x = 0; $x -lt $image.Width; $x++) {
                $pixel = $image.GetPixel($x, $y)
                if ($pixel.R -gt 110 -and $pixel.R -gt $pixel.B * 1.6) { $coloured++ }
            }
        }
        if ($coloured -lt 8) { throw 'The tray icon is missing its copper spiral.' }
    }
    finally { $image.Dispose() }
}
finally {
    if ($icon -ne [IntPtr]::Zero) { [TurdPolishIconResources]::DestroyIcon($icon) | Out-Null }
    [TurdPolishIconResources]::FreeLibrary($module) | Out-Null
}
Write-Host 'Native tray icon resource passed.'
