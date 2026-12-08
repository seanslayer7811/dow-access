# Development aid: in a running match, read resources, open the HQ's menu, open the builder's menu and its
# build sub-menu, and print what was said.
$root = $PSScriptRoot
& "$root\drive.ps1" "ctrlkey f2" "ctrlkey pgdn" "wait 500" "key pgdn" "key enter" "wait 4500" "key escape" `
    "ctrlkey pgdn" "wait 500" "key pgdn" "key enter" "wait 4000" "menupick build" "key enter" "wait 4500" "key escape" `
    "ctrlkey pgup" "ctrlkey pgup" "wait 500" -Seconds 22 -All |
    Where-Object { $_ -match 'RESOURCES|SPOKEN!|SLOT|SELECTED|SCAR error|CRASH|PRESSED' } |
    ForEach-Object { $_.Substring(11, [Math]::Min(200, $_.Length - 11)) }
