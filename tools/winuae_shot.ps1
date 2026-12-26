# Startet das Originalspiel in WinUAE (A500, Kickstart 1.3) und speichert Fensterbilder.
# Aufruf: powershell -ExecutionPolicy Bypass -File tools\winuae_shot.ps1 -Times 32,44
# Arbeitet nur mit Kopien: Disketten und ROM kommen nach re\captures\winuae, original\ bleibt unberuehrt.
param([int[]]$Times = @(32, 44))
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$out = "$root\re\captures\winuae"
$exe = "$root\.tools\winuae"
New-Item -ItemType Directory -Force $out | Out-Null
$rom = @(Get-ChildItem "$root\original\bios\*.rom")[0]
Copy-Item -LiteralPath $rom.FullName "$out\kick13.rom" -Force
1..3 | ForEach-Object { Copy-Item "$root\original\adf\Black Crypt $_ of 3.adf" "$out\disk$_.adf" -Force }
if (!(Test-Path "$out\save.adf")) {
    Copy-Item "$root\original\adf\Black Crypt (Raven + Electronic Arts) savedisk.adf" "$out\save.adf"
}
if (!(Test-Path "$exe\winuae.ini")) { New-Item "$exe\winuae.ini" | Out-Null }  # Einstellungen nicht in die Registry
@"
use_gui=no
kickstart_rom_file=$out\kick13.rom
floppy0=$out\disk1.adf
floppy1=$out\disk2.adf
floppy2=$out\disk3.adf
floppy3=$out\save.adf
floppy2type=0
floppy3type=0
nr_floppies=4
floppy_speed=800
cpu_model=68000
cpu_speed=real
cpu_compatible=true
cycle_exact=true
chipset=ocs
chipset_compatible=A500
chipmem_size=1
bogomem_size=2
ntsc=false
gfx_width_windowed=720
gfx_height_windowed=568
"@ | Set-Content -Encoding ascii "$out\a500.uae"
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class BcWin {
  public struct Rect { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out Rect r);
}
"@
[void][BcWin]::SetProcessDPIAware()
# WinUAE stuerzt ab, wenn der Arbeitsordner nicht sein eigener ist
$p = Start-Process "$exe\winuae64.exe" -WorkingDirectory $exe -ArgumentList '-f', "`"$out\a500.uae`"" -PassThru
$start = Get-Date
try {
    foreach ($t in $Times) {
        while (((Get-Date) - $start).TotalSeconds -lt $t) { Start-Sleep -Milliseconds 100 }
        $p.Refresh()
        if ($p.HasExited) { throw "WinUAE ist beendet" }
        $r = New-Object BcWin+Rect
        [void][BcWin]::GetClientRect($p.MainWindowHandle, [ref]$r)
        $b = New-Object Drawing.Bitmap $r.R, $r.B
        $g = [Drawing.Graphics]::FromImage($b)
        $dc = $g.GetHdc()
        [void][BcWin]::PrintWindow($p.MainWindowHandle, $dc, 3)  # nur Inhalt, auch bei GPU-Ausgabe
        $g.ReleaseHdc($dc)
        $b.Save("$out\shot$t.png")
        "$out\shot$t.png  $($r.R)x$($r.B)"
    }
} finally { if (!$p.HasExited) { Stop-Process -Id $p.Id } }
