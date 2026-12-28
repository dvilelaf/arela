# Plays the packaged game. Double-click play.cmd.
#   play.cmd                 full screen
#   play.cmd -Windowed       in a window of 1600x900
#   play.cmd -Percent 60     the picture inside at 60 % of the lines of the screen, and the rest rebuilt
# Whatever else goes to the game.
param([switch]$Windowed, [int]$Percent)
$game = [IO.Path]::GetFullPath("$PSScriptRoot\..\..\build\package\Windows\Arela.exe")
# In real pixels: Windows Forms would give those of the scaled desktop.
$screen = Get-CimInstance Win32_VideoController | Where-Object CurrentHorizontalResolution | Select-Object -First 1
$wide, $high = $screen.CurrentHorizontalResolution, $screen.CurrentVerticalResolution
if ($Windowed) { $wide, $high = 1600, 900 }
# A first guess for a card of 6 GB, still to be measured (docs/building.md): 1080 lines inside at 4K, 720 in the others.
if (-not $Percent) { $Percent = if ($high -ge 2160) { 50 } else { [math]::Min(100, [math]::Round(72000 / $high)) } }
$arguments = @("-ResX=$wide", "-ResY=$high", '-nosplash', '-ArelaTelemetry',
    "-ArelaPercent=$Percent") + $args
$arguments += if ($Windowed) { '-windowed' } else { '-fullscreen' }
$text = $null
if (-not (Test-Path $game)) {
    $text = 'Arela no está empaquetado todavía: ejecuta antes ue-package.ps1.'
} else {
    $run = Start-Process $game $arguments -PassThru
    $null = $run.Handle
    $run.WaitForExit()
    if ($run.ExitCode) {
        $text = "Arela se ha cerrado con un error (código $($run.ExitCode))."
    }
}
if ($text) {
    Add-Type -AssemblyName System.Windows.Forms
    $null = [System.Windows.Forms.MessageBox]::Show($text, 'Arela')
    exit 1
}
