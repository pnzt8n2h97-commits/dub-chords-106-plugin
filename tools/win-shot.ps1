# Full-screen screenshot at PHYSICAL pixels. Usage: win-shot.ps1 out.png
param([string]$Out = "shot.png")
Add-Type -TypeDefinition 'using System.Runtime.InteropServices; public static class Aw { [DllImport("user32.dll")] public static extern bool SetProcessDPIAware(); }'
[void][Aw]::SetProcessDPIAware()
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
$bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height
[System.Drawing.Graphics]::FromImage($bmp).CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
$bmp.Save($Out); "shot $Out $($b.Width)x$($b.Height)"
