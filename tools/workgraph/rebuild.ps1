# Builds the Ghidra project from the executable and exports the work-graph database.
#   1. import, auto-analysis, and the Spore-ModAPI symbol map (ImportSporeSDK.java from the SDK)
#   2. CreateMissingFunctions.java  functions at symbol-map addresses that analysis missed
#   3. ImportSporeSDK.java again    names and signatures for those
#   4. DiscoverFunctions.java       functions that are only reached through pointers
#   5. TextCoverage.java            how much code is still outside functions
#   6. ExportTables.java            tab-separated tables
#   7. ExportRefs.java              what each function points at (strings, functions, tables)
#   8. build-db.py                  the SQLite file
#   9. tag-libraries.py             marks library functions in the SQLite file
#  10. tag-span.py                  finishes Havok's tags from where its functions sit
# Everything it writes goes under -ProjectDir, which must be outside any repository: the project,
# the tables and the database are derived from the game and are private.
# Usage: pwsh -File rebuild.ps1 -Exe <SporeApp.exe> [-ProjectDir <dir>]
# Needs: GHIDRA_HOME (Ghidra 12), JAVA_HOME (JDK 21), SPORE_MODAPI (a Spore-ModAPI checkout with
# the importer's calling-convention fix), python 3. About 12 minutes on a fast PC.
param(
    [Parameter(Mandatory)] [string]$Exe,
    [string]$ProjectDir  = $env:SPODE_GHIDRA_PROJECT,
    [string]$ProjectName = 'Spore',
    [string]$Family      = 'march2017',
    [string]$MaxMem      = '8G'
)
$ErrorActionPreference = 'Stop'
foreach ($v in 'GHIDRA_HOME', 'JAVA_HOME', 'SPORE_MODAPI') { if (-not (Test-Path "env:$v")) { throw "set $v" } }
if (-not $ProjectDir) { throw 'set SPODE_GHIDRA_PROJECT or pass -ProjectDir' }
if (Test-Path (Join-Path $ProjectDir "$ProjectName.gpr")) { throw "$ProjectDir already holds a project; move it away first" }
$xml = Join-Path $env:SPORE_MODAPI "SDKtoGhidra\SporeGhidra_$Family.xml"
if (-not (Test-Path $xml)) { throw "symbol map not found at $xml" }
$logs = Join-Path $ProjectDir 'logs'
$tables = Join-Path $ProjectDir 'tables'
New-Item -ItemType Directory -Force $ProjectDir, $logs | Out-Null
$env:PATH = "$env:JAVA_HOME\bin;$env:PATH"
$env:GHIDRA_HEADLESS_MAXMEM = $MaxMem
$run = Join-Path $PSScriptRoot 'run-script.ps1'
$common = @{ ProjectDir = $ProjectDir; ProjectName = $ProjectName; Program = (Split-Path -Leaf $Exe); MaxMem = $MaxMem }

function Step([string]$name, [scriptblock]$body) {
    $sw = [Diagnostics.Stopwatch]::StartNew()
    & $body
    if ($LASTEXITCODE -ne 0) { throw "$name failed with exit code $LASTEXITCODE" }
    "== {0,-24} {1}" -f $name, $sw.Elapsed.ToString('hh\:mm\:ss')
}

Step 'import and analyze' {
    & "$env:GHIDRA_HOME\support\analyzeHeadless.bat" $ProjectDir $ProjectName -import $Exe `
        -scriptPath (Join-Path $env:SPORE_MODAPI 'SDKtoGhidra\GhidraScript') -postScript ImportSporeSDK.java $xml `
        -log (Join-Path $logs 'import.log') -scriptlog (Join-Path $logs 'import-script.log') | Out-Null
}
Step 'create missing functions' { & $run @common -Script CreateMissingFunctions.java -ScriptArgs $xml -Write | Out-Null }
Step 'symbol map again'         { & $run @common -Script ImportSporeSDK.java -ScriptArgs $xml -Write | Out-Null }
Step 'discover functions'       { & $run @common -Script DiscoverFunctions.java -ScriptArgs (Join-Path $ProjectDir 'discovered.tsv') -Write | Out-Null }
Step 'coverage'                 { & $run @common -Script TextCoverage.java | Out-Null }
Step 'export tables'            { & $run @common -Script ExportTables.java -ScriptArgs @($tables, (Join-Path $ProjectDir "discovered.tsv")) | Out-Null }
Step 'export references'        { & $run @common -Script ExportRefs.java -ScriptArgs @($tables) | Out-Null }
Step 'build database'           { & python (Join-Path $PSScriptRoot 'build-db.py') $tables (Join-Path $ProjectDir 'spore-graph.sqlite') --exe $Exe }
Step 'tag libraries'            { & python (Join-Path $PSScriptRoot 'tag-libraries.py') (Join-Path $ProjectDir 'spore-graph.sqlite') $tables }
Step 'tag Havok by span'        { & python (Join-Path $PSScriptRoot 'tag-span.py') (Join-Path $ProjectDir 'spore-graph.sqlite') $Exe }
Select-String -Path (Join-Path $logs '*-script.log') -Pattern 'java> ' | ForEach-Object { $_.Line -replace '^.*INFO\s+', '' }
