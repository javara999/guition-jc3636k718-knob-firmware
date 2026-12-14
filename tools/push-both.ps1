# Push a checked, clean local main to both owner repositories; never force-push.
# Usage: powershell -NoProfile -ExecutionPolicy Bypass -File tools\push-both.ps1
# -VerifyOnly checks SHA equality without pushing.
param([switch]$VerifyOnly)
$ErrorActionPreference = 'Continue'  # Native git prints progress on stderr.
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Set-Location $root
$git = 'C:\Program Files\Git\cmd\git.exe'
if (-not (Test-Path $git)) { throw 'Git for Windows is required' }
# Windows task runners can operate under a different account from the repo owner.
$safe = @('-c', ('safe.directory=' + $root.Replace([char]92, [char]47)))
$remotes = @(
    @{Name='github'; Url='https://github.com/javara999/guition-jc3636k718-knob-firmware.git'},
    @{Name='gitea'; Url='https://gitea.derekkoo.win/javara999/guition-jc3636k718-knob-usb-audio.git'}
)
$branch = (& $git @safe branch --show-current).Trim()
if ($LASTEXITCODE -ne 0 -or $branch -ne 'main') { throw 'Run from main branch only' }
$dirty = (& $git @safe status --porcelain | Out-String).Trim()
if ($LASTEXITCODE -ne 0 -or $dirty) { throw "Commit all changes first: $dirty" }
$head = (& $git @safe rev-parse HEAD).Trim()
if ($LASTEXITCODE -ne 0) { throw 'Unable to determine local HEAD' }
foreach ($r in $remotes) {
    $name = $r.Name
    $url = (& $git @safe remote get-url $name).Trim()
    if ($LASTEXITCODE -ne 0 -or $url -ne $r.Url) {
        throw "Unexpected remote $name : $url"
    }
    & $git @safe fetch --no-tags $name main
    if ($LASTEXITCODE -ne 0) { throw "Unable to fetch $name" }
    $remoteHead = (& $git @safe rev-parse FETCH_HEAD).Trim()
    if ($LASTEXITCODE -ne 0) { throw "No remote main on $name" }
    & $git @safe merge-base --is-ancestor $remoteHead $head
    if ($LASTEXITCODE -ne 0) {
        throw "Divergent $name/main at $remoteHead; merge before pushing"
    }
    Write-Output "Validated $name/main: $remoteHead"
}
if (-not $VerifyOnly) {
    foreach ($r in $remotes) {
        & $git @safe push $r.Name 'HEAD:refs/heads/main'
        if ($LASTEXITCODE -ne 0) {
            throw "Push to $($r.Name) failed; check the other remote before retrying"
        }
    }
}
foreach ($r in $remotes) {
    $line = & $git @safe ls-remote $r.Name refs/heads/main
    if ($LASTEXITCODE -ne 0 -or -not $line) { throw "Cannot verify $($r.Name)" }
    $sha = ($line -split '\s+')[0].Trim()
    if ($sha -ne $head) { throw "$($r.Name)/main mismatch: $sha, expected $head" }
    Write-Output "VERIFIED $($r.Name)/main $sha"
}
Write-Output "Both remotes identical at $head"