# Development aid: start the game (closing a running one), skip the intro movies and start a default skirmish
# match, driving the mod's command file. Returns when the match screen is up.
param([switch]$NoInstall, [string]$Race = '')   # -Race Orks / Eldar / Chaos ... (your slot's race; default as set)
$root = Split-Path $PSScriptRoot -Parent
$d = Join-Path $env:LOCALAPPDATA 'DoW Access'
$log = Join-Path $d 'dowaccess.log'
$p = Get-Process W40k -ErrorAction SilentlyContinue
if ($p) { Stop-Process -Id $p.Id -Force; Start-Sleep 3 }
if (-not $NoInstall) { & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $root 'install.ps1') | Out-Null }
Start-Process "steam://rungameid/3556750"
function WaitFor($pattern, $seconds) {
    for ($i = 0; $i -lt $seconds; $i++) { if ((Test-Path $log) -and (Select-String -Path $log -Pattern $pattern -Quiet)) { return $true }; Start-Sleep 1 }
    return $false
}
function Send($lines) { Set-Content -Path (Join-Path $d 'cmd.txt') -Value ($lines -join "`r`n") -Encoding ascii }
if (-not (WaitFor 'SCREENS MovieScreen' 90)) { throw 'The game did not start' }
Start-Sleep 3
for ($k = 0; $k -lt 10; $k++) { Send @('key escape'); Start-Sleep 2.5; if (Select-String -Path $log -Pattern 'SCREEN MainMenu' -Quiet) { break } }
Start-Sleep 1
$steps = @('focus skirmish', 'key enter', 'wait 1500', 'focus accept', 'key enter', 'wait 1500')
if ($Race) { $steps += @('focus cmbrace', 'key enter', "menupick $Race", 'key enter', 'wait 800') }
$steps += @('focus start game', 'key enter')
Send $steps
if (-not (WaitFor 'SCREEN GameLoadScreen' 120)) { throw 'The match did not load' }
Start-Sleep 1
Send @('key enter')
if (-not (WaitFor 'SCREENS GameScreen' 30)) { throw 'The match did not start' }
Start-Sleep 2
'Match started'
