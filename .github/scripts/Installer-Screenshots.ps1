# Runs the freshly built installer on a CI runner (a throwaway machine) and
# saves screenshots of its pages for review: Welcome, "OBS isn't installed"
# (runners have no OBS), Installing (twice) and All set.
param(
    [Parameter(Mandatory)] [string] $Setup,
    [Parameter(Mandatory)] [string] $Out
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
New-Item -ItemType Directory -Force -Path $Out | Out-Null

function Save-Screen([string] $Name) {
    $b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
    $bmp.Save((Join-Path $Out "$Name.png"), [System.Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose(); $bmp.Dispose()
}

$shell = New-Object -ComObject WScript.Shell
function Press([string] $Keys) {
    $null = $shell.AppActivate('Setup')
    Start-Sleep -Milliseconds 300
    [System.Windows.Forms.SendKeys]::SendWait($Keys)
}

$p = Start-Process -FilePath $Setup -PassThru
try {
    Start-Sleep -Seconds 6
    Save-Screen '1-welcome'
    Press '{ENTER}'            # Install
    Start-Sleep -Seconds 2
    Save-Screen '2-no-obs'
    Press '{ENTER}'            # Install anyway
    Start-Sleep -Milliseconds 1500
    Save-Screen '3-installing-early'
    Start-Sleep -Milliseconds 1700
    Save-Screen '4-installing-late'
    Start-Sleep -Seconds 4
    Save-Screen '5-all-set'
    Press '{ENTER}'            # Finish
    $p.WaitForExit(20000) | Out-Null
} finally {
    if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
    Get-Process | Where-Object { $_.ProcessName -like 'blufox-live-obs*' } | Stop-Process -Force -ErrorAction SilentlyContinue
}
