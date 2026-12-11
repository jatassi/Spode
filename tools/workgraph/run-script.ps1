# Runs one GhidraScript against the built project, headless, without re-analysis.
# The project is opened read-only unless -Write is given.
# Usage: pwsh -File run-script.ps1 -Script TextCoverage.java [-ScriptArgs <args...>] [-Write]
# Paths with spaces in GHIDRA_HOME or the script folders are untested.
# Needs: GHIDRA_HOME (a Ghidra 12 install), JAVA_HOME (JDK 21), SPODE_GHIDRA_PROJECT (the project
# folder, outside any repository), and for the ModAPI importer SPORE_MODAPI (a Spore-ModAPI checkout).
param(
    [Parameter(Mandatory)] [string]$Script,
    [string[]]$ScriptArgs = @(),
    [switch]$Write,
    [string]$ProjectDir  = $env:SPODE_GHIDRA_PROJECT,
    [string]$ProjectName = 'Spore',
    [string]$Program     = 'SporeApp.exe',
    [string]$MaxMem      = '8G'
)
$ErrorActionPreference = 'Stop'
foreach ($v in 'GHIDRA_HOME', 'JAVA_HOME') { if (-not (Test-Path "env:$v")) { throw "set $v" } }
if (-not $ProjectDir) { throw 'set SPODE_GHIDRA_PROJECT or pass -ProjectDir' }
$env:PATH = "$env:JAVA_HOME\bin;$env:PATH"
$env:GHIDRA_HEADLESS_MAXMEM = $MaxMem

# analyzeHeadless.bat splits unquoted arguments on ';', so the joined path carries its own quotes.
$paths = @(Join-Path $PSScriptRoot 'scripts')
if ($env:SPORE_MODAPI) { $paths += Join-Path $env:SPORE_MODAPI 'SDKtoGhidra\GhidraScript' }
$scriptDir = '"' + ($paths -join ';') + '"'
$logs = Join-Path $ProjectDir 'logs'
New-Item -ItemType Directory -Force $logs | Out-Null
$stem = [IO.Path]::GetFileNameWithoutExtension($Script)
Remove-Item -Force -ErrorAction SilentlyContinue (Join-Path $logs "$stem.log")

$argv = @($ProjectDir, $ProjectName, '-process', $Program, '-noanalysis',
          '-scriptPath', $scriptDir, '-postScript', $Script) + $ScriptArgs +
        @('-log', (Join-Path $logs "$stem.log"), '-scriptlog', (Join-Path $logs "$stem-script.log"))
if (-not $Write) { $argv += '-readOnly' }

$sw = [Diagnostics.Stopwatch]::StartNew()
& "$env:GHIDRA_HOME\support\analyzeHeadless.bat" @argv
$code = $LASTEXITCODE
# analyzeHeadless exits 0 when a script throws, so look for its error report in this run's log.
$log = Join-Path $logs "$stem.log"
if ($code -eq 0 -and (Test-Path $log) -and (Select-String -Path $log -Pattern 'REPORT SCRIPT ERROR|Script execution failed' -Quiet)) { $code = 1 }
"analyzeHeadless exit=$code elapsed=$($sw.Elapsed)"
exit $code
