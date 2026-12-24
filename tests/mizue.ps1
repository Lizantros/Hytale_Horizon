# Part of windows.ps1: Horizon and the shader mod Mizue in one game folder, in every order. Begins with Horizon
# installed and leaves it like that. build\windows\mizue.dll stands in for Mizue: it passes everything on to
# Mizzue_base.dll, and these functions keep the rules of its installer.
$base = Join-Path $client 'Mizzue_base.dll'
$receipt = Join-Path $client 'Mizzue.receipt'
$mizueFirst = [IO.File]::ReadAllBytes("$built\mizue.dll")
$mizueMarked = $mizueFirst + [Text.Encoding]::ASCII.GetBytes('MIZZUE_SDL_PROXY_V1, not AURORA_SDL_PROXY_V1') # as later versions are
function Mizue-Hash($path) { [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([IO.File]::ReadAllBytes($path))) }
function Add-Mizue([byte[]]$bytes) {
    foreach ($path in $base, $receipt) { if (Test-Path -LiteralPath $path) { throw "FAIL: $path is left over" } }
    $stage = "$client\Mizzue.pending"
    [IO.File]::WriteAllBytes($stage, $bytes)
    @((Mizue-Hash $stage), (Mizue-Hash $library)) | Set-Content -LiteralPath $receipt -Encoding ASCII
    [IO.File]::Replace($stage, $library, $base)
}
function Remove-Mizue {
    $lines = @(Get-Content -LiteralPath $receipt)
    Check ($lines.Count -eq 2 -and $lines[0] -eq (Mizue-Hash $library) -and $lines[1] -eq (Mizue-Hash $base)) 'Mizue finds its files as it knows them'
    [IO.File]::Replace($base, $library, [NullString]::Value)
    Remove-Item -LiteralPath $receipt
}
# What each file is: the game's, Horizon, an earlier Horizon, Mizue, or not there.
$kinds = @{ $sdlHash = 'game'; $modHash = 'horizon' }
function State {
    $names = foreach ($path in $library, $base, $original) {
        if (-not (Test-Path -LiteralPath $path)) { '-' } else {
            $bytes = [IO.File]::ReadAllBytes($path)
            $kind = $kinds[(Hash $path)]
            if ($kind) { $kind } elseif ($bytes.Length -in $mizueFirst.Length, $mizueMarked.Length) { 'mizue' } else { 'other' }
        }
    }
    $names -join ' '
}
function Expect([string]$state, [string]$what) { $now = State; Check ($now -eq $state) "$what ($now)" }
# Nothing at all may change when the installer stops.
function Refuse([string]$bat, [string]$why) {
    $before = @(foreach ($file in Get-ChildItem -LiteralPath $client -File | Sort-Object Name) { "$($file.Name) $(Hash $file.FullName)" }) -join '|'
    Check ((Run $bat 1) -match $why) "$bat stops: $why"
    $after = @(foreach ($file in Get-ChildItem -LiteralPath $client -File | Sort-Object Name) { "$($file.Name) $(Hash $file.FullName)" }) -join '|'
    Check ($before -eq $after) 'and changes nothing'
}

foreach ($mizue in $mizueFirst, $mizueMarked) {
    Expect 'horizon - game' 'Horizon alone'

    # Horizon first, then an update of it. An earlier version is one with other bytes at its end.
    [IO.File]::WriteAllBytes($library, [IO.File]::ReadAllBytes($library) + [byte[]](1, 2, 3))
    Add-Mizue $mizue
    Expect 'mizue other game' 'Mizue on top of an earlier Horizon'
    [void](Run 'Install.bat')
    Expect 'mizue horizon game' 'Horizon updated below Mizue'
    [void](Run 'Install.bat')
    Expect 'mizue horizon game' 'and again'
    Remove-Mizue
    Expect 'horizon - game' 'Mizue removed first'
    [void](Run 'Uninstall.bat')
    Expect 'game - -' 'then Horizon'

    # Mizue first.
    Add-Mizue $mizue
    Expect 'mizue game -' 'Mizue alone'
    Check ((Run 'Install.bat') -match 'together with Mizue') 'the installer tells of Mizue'
    Expect 'mizue horizon game' 'Horizon added below Mizue'
    [void](Run 'Uninstall.bat')
    Expect 'mizue game -' 'Horizon removed first'
    [void](Run 'Uninstall.bat')
    Expect 'mizue game -' 'Horizon removed twice'
    Remove-Mizue
    Expect 'game - -' 'then Mizue'
    [void](Run 'Install.bat')
}

# The stand-in for the game with both.
Add-Mizue $mizueMarked
Push-Location $client
try {
    $game = Start-Process .\HytaleClient.exe -PassThru -NoNewWindow -RedirectStandardOutput "$Out\mizue.txt" -ArgumentList 'SDL3.dll', '20', '--user-dir', "`"$(Join-Path $stage 'UserData')`""
    $null = $game.Handle
    if (-not $game.WaitForExit(180000)) { $game.Kill(); throw 'FAIL: the game with Mizue hangs' }
    Copy-Item .horizon\horizon.log "$Out\mizue.log"
    Get-Content "$Out\mizue.txt", "$Out\mizue.log"
    Check ($game.ExitCode -eq 0) 'distant terrain and menu below Mizue'
} finally { Pop-Location }

# An installation that was cut short before the receipt was written.
[IO.File]::WriteAllLines($receipt, [string[]]@((Mizue-Hash $library), 'an earlier one'))
[void](Run 'Install.bat')
Expect 'mizue horizon game' 'finished what was cut short'

# What does not fit together is left alone.
$good = [IO.File]::ReadAllBytes($receipt)
[IO.File]::WriteAllLines($receipt, [string[]]@('something else', (Mizue-Hash $base)))
Refuse 'Install.bat' 'not as its installer left them'
Refuse 'Uninstall.bat' 'not as its installer left them'
Remove-Item -LiteralPath $receipt
Refuse 'Install.bat' 'not as its installer left them'
[IO.File]::WriteAllBytes($library, $mizueFirst) # no marker and no receipt: some mod
Refuse 'Install.bat' 'of another mod'
Refuse 'Uninstall.bat' 'of another mod'
[IO.File]::WriteAllBytes($library, $mizueMarked)
[IO.File]::WriteAllBytes($receipt, $good)
$saved = [IO.File]::ReadAllBytes($original)
[IO.File]::WriteAllBytes($original, $mizueMarked) # as an earlier installer could leave it
Refuse 'Install.bat' 'Repair Hytale'
Refuse 'Uninstall.bat' 'Repair Hytale'
[IO.File]::WriteAllBytes($original, $saved)
Remove-Mizue
Expect 'horizon - game' 'back to Horizon alone'

# The game was updated over both, and Mizue installed again: Horizon only remains as the old copy of the game's file.
$update = [IO.File]::ReadAllBytes($Sdl) + [byte[]](4, 5, 6)
foreach ($bat in 'Install.bat', 'Uninstall.bat') {
    [IO.File]::WriteAllBytes($library, $update)
    $kinds[(Hash $library)] = 'updated'
    Add-Mizue $mizueMarked
    Expect 'mizue updated game' 'Mizue on an updated game'
    [void](Run $bat)
    if ($bat -eq 'Install.bat') {
        Expect 'mizue horizon updated' 'Horizon keeps the new file of the game'
        [void](Run 'Uninstall.bat')
    }
    Expect 'mizue updated -' 'the old one is gone'
    Remove-Mizue
    [IO.File]::WriteAllBytes($library, [IO.File]::ReadAllBytes($Sdl))
    [void](Run 'Install.bat')
}
Expect 'horizon - game' 'Horizon alone again'
