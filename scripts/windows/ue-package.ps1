# Packages the Windows game in build\package\Windows: a folder that runs by itself with
# Arela.exe.
#   -Config Development   with the console, the log, -dpcvars and ProfileGPU, that Shipping does not have
param([ValidateSet('Shipping', 'Development')][string]$Config = 'Shipping')
. "$PSScriptRoot\ue-env.ps1"
& "$PSScriptRoot\ue-build.ps1"
# The icon of the program. Build is not in git, it has things that Unreal makes.
New-Item -ItemType Directory -Force "$repo\unreal\Arela\Build\Windows" | Out-Null
Copy-Item "$repo\assets\logo\arela.ico" "$repo\unreal\Arela\Build\Windows\Application.ico"
$log = "$cache\package.log"
$code = Invoke-Logged $log "$ue\Build\BatchFiles\RunUAT.bat" @('BuildCookRun', "-project=`"$project`"", '-noP4', '-utf8output',
    '-unattended', '-platform=Win64', "-clientconfig=$Config", '-build', '-cook', '-stage', '-pak', '-iostore', '-package', '-prereqs',
    "-stagingdirectory=`"$cache\package`"", "-ubtargs=`"$compile`"")
if ($code) { Stop-Failed $log }
# The ground and all else that the game reads by itself: there is just what scripts/ue-package copies. With the dates.
$game = "$cache\package\Windows\Arela"
robocopy $derived "$game\Content\Derived" /MIR /NFL /NDL /NJH /NP
if ($LASTEXITCODE -ge 8) { throw 'robocopy could not copy the derived data' }
Copy-Item "$repo\unreal\Arela\Tuning.txt" $game
$size = (Get-ChildItem "$cache\package\Windows" -Recurse -File | Measure-Object Length -Sum).Sum
'{0:N1} GB in {1}' -f ($size / 1e9), "$cache\package\Windows"
exit 0
