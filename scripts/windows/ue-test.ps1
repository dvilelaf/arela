# Runs the Unreal automation tests of the game (Arela.*).
. "$PSScriptRoot\ue-env.ps1"
$log = "$cache\test.log"
$null = Invoke-Logged $log "$ue\Binaries\Win64\UnrealEditor-Cmd.exe" @("`"$project`"", '-game', '-RenderOffscreen',
    '-ExecCmds="Automation RunTests Arela.;Quit"', '-unattended', '-nullrhi', '-nosplash', '-nosound', '-stdout', '-FullStdOutLogOutput')
$results = Select-String -Path $log -Pattern 'Test Completed|LogAutomationController: Error'
if (-not $results) { throw "no test ran: $log" }
$results | ForEach-Object { $_.Line }
if ($results.Line -match 'Result=\{(Fail|Error)|LogAutomationController: Error') { exit 1 }
