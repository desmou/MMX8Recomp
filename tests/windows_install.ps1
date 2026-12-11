param($Setup, $Archive, $Digest, $Root)
$ErrorActionPreference = 'Stop'
. $Setup -Archive $Archive -Digest $Digest

class InstallTestRegistry {
    [hashtable]$Values = @{}
    [object] OpenSubKey([string]$name) {
        if ($this.Values.Count) { return $this }
        return $null
    }
    [object] CreateSubKey([string]$name) { return $this }
    [object] GetValue([string]$name, $fallback) {
        if ($this.Values.ContainsKey($name)) { return $this.Values[$name] }
        return $fallback
    }
    [void] SetValue([string]$name, $value, $kind) { $this.Values[$name] = $value }
    [void] Dispose() {}
}
function Check($Ok, $Message) { if (!$Ok) { throw $Message } }
$registry = [InstallTestRegistry]::new()
$default = Join-Path $Root 'old default'
$menu = Join-Path $Root 'Start Menu'
$pocket = Join-Path $Root 'Portable copy'
$standard = Join-Path $Root 'Chosen games'
$link = Join-Path $menu 'Mega Man X8 Recomp.lnk'

$player = Install-Player $Archive $Digest 4 'Portable' $pocket $null $default $menu
Check ($player -eq (Join-Path $pocket 'Mega Man X8 Recomp.exe')) 'Portable executable misplaced'
Check (!(Test-Path -LiteralPath (Join-Path $pocket 'installed.txt')) -and !(Test-Path -LiteralPath $menu)) 'Portable desktop integration'
$card = Join-Path $pocket 'Data\Memory Cards\mmx8.ps2'
[void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($card))
[IO.File]::WriteAllText($card, 'portable save fixture')
[IO.File]::WriteAllText($player, 'previous launcher fixture')
$failed = $false
try { Install-Player $Archive 'bad hash' 5 'Portable' $pocket $null $default $menu } catch { $failed = $true }
Check ($failed -and [IO.File]::ReadAllText($player) -eq 'previous launcher fixture') 'Corrupt update altered existing files'
[void](Install-Player $Archive $Digest 5 'Portable' $pocket $null $default $menu)
Check ([IO.File]::ReadAllText($player) -eq 'player fixture' -and [IO.File]::ReadAllText($card) -eq 'portable save fixture') 'Portable update lost files'

$registry.Values['InstalledBuild'] = 2
$exe = Install-Player $Archive $Digest 4 'Standard' $standard $registry $default $menu
Check ($exe -eq (Join-Path $standard '4\Mega Man X8 Recomp.exe') -and [IO.File]::Exists($exe)) 'Standard destination ignored'
Check ([IO.File]::Exists((Join-Path $standard '4\installed.txt')) -and !(Test-Path -LiteralPath $default)) 'Unexpected default directory'
Check ($registry.Values['InstallDir'] -eq $standard -and $registry.Values['InstalledBuild'] -eq 4) 'Standard registration lost'
$shell = New-Object -ComObject WScript.Shell
Check ($shell.CreateShortcut($link).TargetPath -eq $exe) 'Shortcut points to another directory'

$oldData = Join-Path $standard 'Data\Installations'
[void][IO.Directory]::CreateDirectory($oldData)
$new = Join-Path $Root 'Another drive folder'
$latest = Install-Player $Archive $Digest 5 'Standard' $new $registry $default $menu
Check ([IO.File]::ReadAllText((Join-Path $new '5\installed.txt')) -eq $oldData) 'Update cannot find the previous game'
Check ((Get-RegisteredPlayer $registry $default).Folder -eq $new -and $shell.CreateShortcut($link).TargetPath -eq $latest) 'Custom update destination lost'
Check ((Install-Player $Archive $Digest 4 'Standard' $standard $registry $default $menu) -eq $latest) 'Newer installation downgraded'

# An older installer should work after a player has removed a newer standard copy.
$stale = [InstallTestRegistry]::new()
$stale.Values['InstalledBuild'] = 20
$stale.Values['InstallDir'] = Join-Path $Root 'Removed copy'
$reinstalled = Install-Player $Archive $Digest 6 'Standard' (Join-Path $Root 'Reinstall') $stale $default (Join-Path $Root 'Restart menu')
Check ([IO.File]::Exists($reinstalled) -and $stale.Values['InstalledBuild'] -eq 6) 'Stale registration blocked reinstall'

foreach ($case in @(@('Portable', $standard), @('Standard', $pocket))) {
    $failed = $false
    try { Install-Player $Archive $Digest 6 $case[0] $case[1] $registry $default $menu } catch { $failed = $true }
    Check $failed 'Overlapping modes were accepted'
}
Check ([IO.File]::ReadAllText($card) -eq 'portable save fixture') 'Standard install altered portable card'

# A standalone download carries a support ZIP without an executable. Both modes use the same installation code.
$support = Join-Path $Root 'support.zip'
[IO.File]::Copy($Archive, $support)
$zip = [IO.Compression.ZipFile]::Open($support, 'Update')
try { $zip.GetEntry('Mega Man X8 Recomp/Mega Man X8 Recomp.exe').Delete() } finally { $zip.Dispose() }
$pin = (Get-FileHash -LiteralPath $support).Hash
$download = Join-Path $Root 'downloaded player.exe'
[IO.File]::WriteAllText($download, 'standalone fixture')
foreach ($mode in @('Standard', 'Portable')) {
    $folder = Join-Path $Root "Standalone $mode"
    $exe = Install-Player $support $pin 7 $mode $folder $registry $default $menu $download
    $app = [IO.Path]::GetDirectoryName($exe)
    Check ([IO.File]::ReadAllText($exe) -eq 'standalone fixture') 'The downloaded executable was not installed'
    Check ([IO.File]::ReadAllText((Join-Path $app 'launcher-support.txt')) -ceq $pin.ToLowerInvariant()) 'The installed support version differs'
    $marker = if ($mode -eq 'Standard') { 'installed.txt' } else { 'portable.txt' }
    Check ([IO.File]::Exists((Join-Path $app $marker))) 'Installed launcher lost its storage mode'
    $existing = Get-ExistingPlayer $folder 8
    Check ($existing.Mode -eq $mode -and $existing.Folder -eq $folder) 'Existing folder selected the wrong layout'
    if ($mode -eq 'Standard') {
        Check ((Get-ExistingPlayer $app 8).Folder -eq $folder) 'Numbered Standard folder was not recognized'
    }
    $rejected = $false
    try { [void](Get-ExistingPlayer $folder 6) } catch { $rejected = $true }
    Check $rejected 'A newer installation could be downgraded'
}

$missing = Join-Path $Root 'never installed'
$rejected = $false
try { [void](Get-ExistingPlayer $missing 8) } catch { $rejected = $true }
Check ($rejected -and !(Test-Path -LiteralPath $missing)) 'An empty selection created an installation'

# A folder too deep for ordinary Windows paths installs where long paths are enabled. Elsewhere setup says why it stopped.
$deep = (Join-Path $Root 'Deep library\').PadRight(200, 'x')
$reason = ''
try { $exe = Install-Player $Archive $Digest 8 'Portable' $deep $null $default $menu } catch { $reason = $_.Exception.Message }
if ($reason) { Check ($reason -like '*too long for Windows*') "A deep folder failed without naming its path length: $reason" }
else { Check ([IO.File]::Exists($exe)) 'A deep folder lost its launcher' }
Check (!(Get-ChildItem -LiteralPath $deep -Force -Filter '.x8-*')) 'A deep install left its staging folder'
