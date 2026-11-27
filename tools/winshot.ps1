# winshot.ps1 - development helper: start Worms64.exe (not activated: the window in use keeps the focus), wait,
# save a picture of its window (or, after a system menu command, of the dialog with the given title), close it.
#   & .\tools\winshot.ps1 [-Seconds 30] [-Out out\win.png] [-ExtraArgs "--no-intro"]
#                         [-SysCommand 0x1080 -Dialog "About ..."]
param([int]$Seconds = 30, [string]$Out = "out\win.png", [string]$ExtraArgs = "--no-intro", [int]$SysCommand = 0,
      [string]$Dialog = "")
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class WinShot {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindowW(string c, string t);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}
"@
[void][WinShot]::SetProcessDPIAware()
$root = Split-Path -Parent $PSScriptRoot
$p = Start-Process -FilePath (Join-Path $root "build\Worms64.exe") -ArgumentList "--no-activate $ExtraArgs --log `"$root\out\win.log`"" -PassThru
Start-Sleep -Seconds $Seconds
$p.Refresh()
if ($p.HasExited) { Write-Output "the program ended early (exit code $($p.ExitCode))"; exit 1 }
$main = $p.MainWindowHandle
$h = $main
if ($SysCommand -ne 0) {
    [void][WinShot]::PostMessageW($main, 0x0112, [IntPtr]$SysCommand, [IntPtr]::Zero)
    Start-Sleep -Seconds 2
    if ($Dialog -ne "") {
        $h = [WinShot]::FindWindowW("#32770", $Dialog)
        if ($h -eq [IntPtr]::Zero) { Start-Sleep -Seconds 3; $h = [WinShot]::FindWindowW("#32770", $null) }
        if ($h -eq [IntPtr]::Zero) { Write-Output "the dialog was not found"; $h = $main }
    }
}
$r = New-Object WinShot+RECT
[void][WinShot]::GetWindowRect($h, [ref]$r)
$bmp = New-Object System.Drawing.Bitmap ($r.R - $r.L), ($r.B - $r.T)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$dc = $g.GetHdc()
[void][WinShot]::PrintWindow($h, $dc, 2)
$g.ReleaseHdc($dc)
$bmp.Save((Join-Path $root $Out), [System.Drawing.Imaging.ImageFormat]::Png)
Write-Output "window $($r.R - $r.L)x$($r.B - $r.T) saved to $Out"
if ($h -ne $main) { [void][WinShot]::PostMessageW($h, 0x0111, [IntPtr]1, [IntPtr]::Zero); Start-Sleep -Seconds 1 }
[void][WinShot]::PostMessageW($main, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)
if (-not $p.WaitForExit(6000)) { try { $p.Kill() } catch { }; Write-Output "had to be killed" }
