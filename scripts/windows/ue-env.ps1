# Dot-sourced by the scripts of this folder: the paths shared by all of them, as in scripts/ue-env.
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path "$PSScriptRoot\..\..").Path
$project = "$repo\unreal\Arela\Arela.uproject"
$generated = "$repo\unreal\Arela\Content\Generated"
$derived = "$repo\unreal\Arela\Content\Derived" # the game looks there first (Source/Arela/Derived.h)
$cache = "$repo\build" # logs and the package

$root = $env:UE_ROOT
if (-not $root) {
    $key = 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9'
    $root = (Get-ItemProperty $key -ErrorAction SilentlyContinue).InstalledDirectory
}
if (-not $root) { $root = 'D:\Epic Games\UE_5.9' }
if (-not (Test-Path "$root\Engine\Binaries\Win64\UnrealEditor-Cmd.exe")) {
    throw "Unreal 5.9 is not in $root (set UE_ROOT to its folder)"
}
$ue = "$root\Engine"
# The engine leaves tens of GB in the system disk unless told otherwise: its cache, the data of its Zen server and the
# temporary files go with the project. Only for what these scripts start.
${env:UE-LocalDataCachePath} = "$cache\ddc"
${env:UE-ZenDataPath} = "$cache\ddc\Zen"
$env:TEMP = $env:TMP = "$cache\temp"
New-Item -ItemType Directory -Force ${env:UE-ZenDataPath}, $env:TEMP | Out-Null
# For 16 GB of memory. Without UBA, Epic's executor, that keeps up to 40 GB in C:\ProgramData.
$compile = '-MaxParallelActions=4', '-NoUBA', '-NoUBALocal'

# Runs a program with its output in a file and returns its exit code. The arguments go as they are: a path in them
# needs its own quotes. Through cmd /s, that takes off only the outer quotes: a .bat in a folder with spaces works.
# Not Start-Process -Wait: it would also wait for the servers that Unreal leaves running.
function Invoke-Logged([string]$Log, [string]$Program, [string[]]$Arguments) {
    $run = Start-Process cmd.exe "/d /s /c `"`"$Program`" $Arguments`"" -NoNewWindow -PassThru -RedirectStandardOutput $Log -RedirectStandardError "$Log.err"
    $null = $run.Handle # or there is no exit code later
    $run.WaitForExit()
    $run.ExitCode
}

# Shows the errors of a log and stops.
function Stop-Failed([string]$Log) {
    Select-String -Path $Log, "$Log.err" -Pattern 'error|not found' | Select-Object -First 20 | ForEach-Object { Write-Host $_.Line }
    throw "it failed: see $Log"
}
