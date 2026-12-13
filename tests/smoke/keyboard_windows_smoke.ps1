<#
.SYNOPSIS
    Drive the NaxUI keyboard probe on an interactive Windows desktop.

.DESCRIPTION
    Verifies keydown/keyup, autorepeat, Ctrl+A shortcut dispatch, and the
    Win/Meta modifier on a real Win32 window. This script must run in the
    active Session 1 desktop; CI service sessions cannot provide this runtime
    evidence.
#>
param(
    [string]$Exe,
    [string]$OutDir,
    [int]$TimeoutSeconds = 30
)

$ErrorActionPreference = 'Stop'
$Root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
. (Join-Path $PSScriptRoot 'windows_gui_helpers.ps1')

Assert-InteractiveDesktop
if (-not $Exe) {
    $Exe = Join-Path $Root 'build-win\keyboard_probe.exe'
}
if (-not $OutDir) {
    $OutDir = Join-Path $Root 'build-win\smoke\keyboard'
}
$Exe = Require-File $Exe 'keyboard probe executable'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$OutDir = (Resolve-Path -LiteralPath $OutDir).Path

$stdout = Join-Path $OutDir 'probe.stdout.txt'
$stderr = Join-Path $OutDir 'probe.stderr.txt'
$summary = Join-Path $OutDir 'summary.txt'
Remove-Item -LiteralPath $stdout -ErrorAction SilentlyContinue
Remove-Item -LiteralPath $stderr -ErrorAction SilentlyContinue
Remove-Item -LiteralPath $summary -ErrorAction SilentlyContinue

$TitlePrefix = 'NaxUI Keyboard Probe'
$process = $null
$script:hwnd = [IntPtr]::Zero

function Get-KeyboardEventCount {
    return @(Get-MatchingLines $stdout 'keyboard-probe ').Count
}

function Wait-KeyboardEvent([string]$Pattern, [int]$AfterCount, [int]$TimeoutMs) {
    $deadline = [DateTime]::UtcNow.AddMilliseconds($TimeoutMs)
    while ([DateTime]::UtcNow -lt $deadline) {
        $lines = @(Get-MatchingLines $stdout 'keyboard-probe ')
        if ($lines.Count -gt $AfterCount) {
            $line = $lines[$AfterCount]
            if ($line -notmatch $Pattern) {
                Fail-Assertion "keyboard event did not match /$Pattern/: $line"
            }
            return $line
        }
        Start-Sleep -Milliseconds 100
    }
    Fail-Assertion "timed out waiting for keyboard event matching /$Pattern/"
}

function Assert-Field([string]$Line, [string]$Name, [string]$Expected) {
    $actual = Get-LineField $Line $Name
    if ($actual -ne $Expected) {
        Fail-Assertion "keyboard field $Name=$actual, expected $Expected in: $Line"
    }
}

function Assert-KeyboardEvent(
    [string]$Line,
    [int]$Downs,
    [int]$Ups,
    [string]$Last,
    [string]$Direction,
    [string]$Ctrl,
    [string]$Meta,
    [string]$Repeat
) {
    Assert-Field $Line 'down' "$Downs"
    Assert-Field $Line 'ups' "$Ups"
    Assert-Field $Line 'clicks' '0'
    Assert-Field $Line 'last' $Last
    Assert-Field $Line 'direction' $Direction
    Assert-Field $Line 'shift' '0'
    Assert-Field $Line 'ctrl' $Ctrl
    Assert-Field $Line 'alt' '0'
    Assert-Field $Line 'meta' $Meta
    Assert-Field $Line 'repeat' $Repeat
}

function Assert-Shot([string]$Name, [string]$Label) {
    $path = Join-Path $OutDir $Name
    [void](Save-ClientShot $script:hwnd $path)
    $stats = Assert-CompleteShot $path $Label 400 450 20
    Write-Host "PASS $Label shot=$path size=$($stats.W)x$($stats.H) colors=$($stats.Unique) hash=$($stats.Hash)"
}

try {
    $process = Start-Process -FilePath $Exe -WorkingDirectory $OutDir -PassThru `
        -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    $window = Wait-AppWindow $process.Id $TitlePrefix ($TimeoutSeconds * 1000)
    if (-not $window) {
        Fail-Assertion "NaxUIWin32 window '$TitlePrefix' never appeared"
    }
    $script:hwnd = [IntPtr]$window.Handle
    Focus-AppWindow $script:hwnd
    Start-Sleep -Milliseconds 500

    Assert-Shot 'initial.png' 'initial keyboard window'

    Send-VkKey $script:hwnd 0x09
    Start-Sleep -Milliseconds 300

    $count = Get-KeyboardEventCount
    Send-VkDown $script:hwnd 0x27
    $line = Wait-KeyboardEvent 'last=1002 direction=down .*ctrl=0 .*meta=0 repeat=0' $count 15000
    Assert-KeyboardEvent $line 1 0 '1002' 'down' '0' '0' '0'
    Write-Host "PASS Right down $line"

    $count = Get-KeyboardEventCount
    Send-VkUp $script:hwnd 0x27
    $line = Wait-KeyboardEvent 'last=1002 direction=up .*ctrl=0 .*meta=0 repeat=0' $count 15000
    Assert-KeyboardEvent $line 1 1 '1002' 'up' '0' '0' '0'
    Write-Host "PASS Right up $line"

    $count = Get-KeyboardEventCount
    Send-VkDown $script:hwnd 0x27 -Repeat
    $line = Wait-KeyboardEvent 'last=1002 direction=down .*ctrl=0 .*meta=0 repeat=1' $count 15000
    Assert-KeyboardEvent $line 2 1 '1002' 'down' '0' '0' '1'
    Write-Host "PASS autorepeat down $line"

    $count = Get-KeyboardEventCount
    Send-VkUp $script:hwnd 0x27
    $line = Wait-KeyboardEvent 'last=1002 direction=up .*ctrl=0 .*meta=0 repeat=0' $count 15000
    Assert-KeyboardEvent $line 2 2 '1002' 'up' '0' '0' '0'
    Write-Host "PASS autorepeat up $line"

    $count = Get-KeyboardEventCount
    Send-VkDown $script:hwnd 0x11
    Send-VkDown $script:hwnd 0x41
    $line = Wait-KeyboardEvent 'last=1010 direction=down .*ctrl=1 .*meta=0 repeat=0' $count 15000
    Assert-KeyboardEvent $line 3 2 '1010' 'down' '1' '0' '0'
    Write-Host "PASS Ctrl+A down $line"

    $count = Get-KeyboardEventCount
    Send-VkUp $script:hwnd 0x41
    $line = Wait-KeyboardEvent 'last=1010 direction=up .*ctrl=1 .*meta=0 repeat=0' $count 15000
    Assert-KeyboardEvent $line 3 3 '1010' 'up' '1' '0' '0'
    Send-VkUp $script:hwnd 0x11
    Write-Host "PASS Ctrl+A up $line"

    $count = Get-KeyboardEventCount
    Send-VkDown $script:hwnd 0x5B
    Send-VkDown $script:hwnd 0x27
    $line = Wait-KeyboardEvent 'last=1002 direction=down .*ctrl=0 .*meta=1 repeat=0' $count 15000
    Assert-KeyboardEvent $line 4 3 '1002' 'down' '0' '1' '0'
    Write-Host "PASS Win modifier down $line"

    $count = Get-KeyboardEventCount
    Send-VkUp $script:hwnd 0x27
    $line = Wait-KeyboardEvent 'last=1002 direction=up .*ctrl=0 .*meta=1 repeat=0' $count 15000
    Assert-KeyboardEvent $line 4 4 '1002' 'up' '0' '1' '0'
    Send-VkUp $script:hwnd 0x5B
    Write-Host "PASS Win modifier up $line"

    $count = Get-KeyboardEventCount
    Send-VkDown $script:hwnd 0x27
    $line = Wait-KeyboardEvent 'last=1002 direction=down .*ctrl=0 .*meta=0 repeat=0' $count 15000
    Assert-KeyboardEvent $line 5 4 '1002' 'down' '0' '0' '0'
    $count = Get-KeyboardEventCount
    Send-VkUp $script:hwnd 0x27
    $line = Wait-KeyboardEvent 'last=1002 direction=up .*ctrl=0 .*meta=0 repeat=0' $count 15000
    Assert-KeyboardEvent $line 5 5 '1002' 'up' '0' '0' '0'
    Write-Host "PASS Meta release $line"

    Assert-Shot 'final.png' 'final keyboard window'

    [void](Set-Content -LiteralPath $summary -Encoding ASCII -Value @(
        'PASS Windows keyboard smoke',
        'right-down/up=1002',
        'repeat=1 then up repeat=0',
        'ctrl+a=1010 ctrl=1',
        'win+right meta=1 then release meta=0',
        'clicks=0'
    ))
    Write-Host 'keyboard-windows-smoke PASS'
} catch {
    [Console]::Error.WriteLine($_.Exception.Message)
    throw
} finally {
    if ($process -and -not $process.HasExited -and $script:hwnd -ne [IntPtr]::Zero) {
        Send-WmClose $script:hwnd
        if (-not (Wait-ProcessExit $process 5000)) {
            try { $process.Kill() } catch { }
        }
    } elseif ($process -and -not $process.HasExited) {
        try { $process.Kill() } catch { }
    }
}
