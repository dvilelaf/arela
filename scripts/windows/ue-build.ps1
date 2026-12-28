# Compiles the editor target. Unlike scripts/ue-build it makes no content: that comes from the Linux PC (scripts/windows-send).
. "$PSScriptRoot\ue-env.ps1"
if (-not (Test-Path "$generated\M_Sea.uasset")) { throw 'there is no Content\Generated: send it with scripts/windows-send' }
$log = "$cache\build.log"
$code = Invoke-Logged $log "$ue\Build\BatchFiles\Build.bat" (@('ArelaEditor', 'Win64', 'Development', "-project=`"$project`"", '-WaitMutex') + $compile)
if ($code) { Stop-Failed $log }
