# Development aid: sends commands to the running mod (see "command file" in src\dowaccess.cpp) and prints
# what it said and did meanwhile.
#   tools\drive.ps1 "focus skirmish" "key enter" "wait 1500" -Seconds 4
param([Parameter(ValueFromRemainingArguments = $true)][string[]]$Commands, [double]$Seconds = 3, [switch]$All)
$d = Join-Path $env:LOCALAPPDATA 'DoW Access'
$log = Join-Path $d 'dowaccess.log'
$n0 = (Get-Content $log).Count
Set-Content -Path (Join-Path $d 'cmd.txt') -Value ($Commands -join "`r`n") -Encoding ascii
Start-Sleep -Milliseconds ([int]($Seconds * 1000))
$lines = Get-Content $log -Encoding UTF8 | Select-Object -Skip $n0
if ($All) { $lines } else { $lines | Where-Object { $_ -match '^\d+ (SPOKEN|SUBMENU|BACK|SCREEN|CLICK|LIST|SKIP|CRASH)' } }
