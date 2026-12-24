# On Windows: the menu, then the installer and the stand-in for the game in a made-up game folder.
# Needs build\windows (build-windows.sh, also with "tests"), the package, an official SDL3.dll, and a
# folder with Mesa's opengl32.dll for computers without a graphics card.
param([Parameter(Mandatory)][string]$Sdl, [string]$Mesa, [string]$Out = 'build\test')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$built = Join-Path $root 'build\windows'
$package = Join-Path $root 'build\release\Hytale-Horizon-Windows'
$name = "Lo$([char]0xEF)c $([char]0x41F)" # letters outside the code page, as a player's name may have
$stage = Join-Path ([IO.Path]::GetTempPath()) "$name $(Get-Random)"
$client = Join-Path $stage 'Client'
$logs = Join-Path $stage 'UserData\Logs'
$library = Join-Path $client 'SDL3.dll'
$original = Join-Path $client 'SDL3_horizon.dll'
$env:HORIZON_NO_PAUSE = '1'
$owner = '11111111-2222-3333-4444-555555555555'
[void](New-Item -ItemType Directory -Force $client, $logs, $Out)
$Out = (Resolve-Path $Out).ProviderPath
Copy-Item "$built\game.exe" "$client\HytaleClient.exe"
Copy-Item "$built\menu.exe", "$built\overlay.exe", "$built\crowded.exe" $client
Copy-Item $Sdl $library
if ($Mesa) { Copy-Item "$Mesa\*.dll" $client }
[IO.File]::WriteAllLines("$logs\2026-01-01_10-00-00_client.log", [string[]]@(
    '2026-01-01 10:00:00.0|INFO|HytaleClient.Application.AppStartup|Connecting to singleplayer world "Test/"... ',
    "2026-01-01 10:00:00.0|INFO|HytaleClient.Networking.SingleplayerServer|SERVER - [ServerAuthManager] Singleplayer mode, owner: Me ($owner) ",
    "2026-01-01 10:00:00.0|INFO|HytaleClient.Networking.SingleplayerServer|SERVER - [INFO] [World|default] Adding player 'x' to world 'default' at location null ($owner) ",
    '2026-01-01 10:00:00.0|INFO|HytaleClient.Networking.PacketHandler|Received JoinWorldPacket ',
    '2026-01-01 10:00:00.0|INFO|HytaleClient.Application.AppGameLoading|GameInstance.OnWorldJoined() '))
$world = Join-Path $stage 'UserData\Saves\Test\universe\worlds\default'
[void](New-Item -ItemType Directory -Force $world)
[IO.File]::WriteAllText("$world\config.json", '{"Version": 5, "UUID": {"$binary": "one==", "$type": "04"}}')

function Check($ok, [string]$what) { if (-not $ok) { throw "FAIL: $what" }; Write-Host "ok: $what" }
function Hash($path) { (Get-FileHash -LiteralPath $path).Hash }
function Run([string]$bat, [int]$expected = 0, [string]$folder = $client, [string[]]$more = @()) {
    $text = & "$package\$bat" -Client $folder @more | Out-String
    Write-Host $text.Trim()
    Check ($LASTEXITCODE -eq $expected) "$bat ends with $expected"
    $text
}
$sdlHash = Hash $Sdl
$version = [int][regex]::Match((Get-Content "$root\src\horizons\world.c" -Raw), '\bVERSION = (\d+)').Groups[1].Value # of the terrain's files
$record = 176 # bytes, of a Record in src/horizons/world.c
$modHash = Hash "$built\SDL3.dll"

# The log, crashes included, and files of the terrain that are damaged.
foreach ($one in 'log', 'world') {
    $folder = Join-Path ([IO.Path]::GetTempPath()) "horizon-$one-$(Get-Random)"
    [void](New-Item -ItemType Directory $folder)
    $text = & "$built\$one.exe" $folder | Select-Object -Last 5 | Out-String
    Check ($LASTEXITCODE -eq 0) "$one.exe: $($text.Trim())"
    Remove-Item -LiteralPath $folder -Recurse -Force
}

$part = Join-Path $client '.horizon\framegen'

[void](Run 'Install.bat' 1 $stage) # not the game's folder
[void](Run 'Install.bat')
Check ((Hash $library) -eq $modHash -and (Hash $original) -eq $sdlHash) 'installed'
[void](Run 'Install.bat')
Check ((Hash $library) -eq $modHash -and (Hash $original) -eq $sdlHash) 'installed again'
Check (-not (Test-Path -LiteralPath $part)) 'frame generation is left out unless asked for'
[void](Run 'Install.bat' 0 $client '-FrameGeneration')
Check ((Get-Item -LiteralPath "$part\nvngx_dlssg.dll").Length -eq 7506544) 'frame generation is added'
[void](Run 'Install.bat' 0 $client '-NoFrameGeneration')
Check (-not (Test-Path -LiteralPath $part)) 'frame generation is taken away'
[void](Run 'Install.bat' 0 $client '-FrameGeneration')
Check (-not ((Run 'Install.bat') -match 'Downloading')) 'frame generation is kept without another download'
Check (Test-Path -LiteralPath "$part\horizon-framegen.dll") 'frame generation is kept'

Push-Location $client
try {
    & .\menu.exe .horizon $Out
    Check ($LASTEXITCODE -eq 0) 'menu'
    Remove-Item .horizon\settings.txt -ErrorAction SilentlyContinue
    & .\overlay.exe
    Check ($LASTEXITCODE -eq 0) 'surface for generated pictures'
    foreach ($i in 1..3) {
        & .\crowded.exe ..\crowded # its arguments only take letters of the code page
        Check ($LASTEXITCODE -eq 0) 'the game does not wait for the worker'
    }
    foreach ($way in 'normal', 'gl41', 'clear') {
        if ($way -eq 'clear') {
            Check ([IO.File]::ReadAllBytes($old)[4] -eq $version) 'older terrain is brought up to date'
            $folders = @(Get-ChildItem .horizon\horizons -Directory -Filter 'solo-Test-default-*')
            Check ($folders.Count -eq 1) 'terrain has a folder for the world'
            [void](New-Item -ItemType Directory .horizon\horizons\solo-other)
            Set-Content .horizon\horizons\solo-other\v0.0.0.bin 'another world'
        }
        $env:CLEAR = if ($way -eq 'clear') { '1' } else { $null }
        if ($way -eq 'gl41') { # an empty file of an older version, which the start brings up to date
            $old = Join-Path (Get-ChildItem .horizon\horizons -Directory)[0].FullName 'v1.900.900.bin'
            [IO.File]::WriteAllBytes($old, [byte[]](@(0x56485541, 1, $record, 0) | ForEach-Object { [BitConverter]::GetBytes([int]$_) }))
        }
        $env:BLACK = '1'
        [IO.File]::WriteAllText("$client\.horizon\settings.txt", "check = 2`n")
        $env:HORIZON_GL41 = if ($way -eq 'gl41') { '1' } else { $null }
        $game = Start-Process .\HytaleClient.exe -PassThru -NoNewWindow -RedirectStandardOutput "$Out\$way.txt" -RedirectStandardError "$Out\$way-errors.txt" `
            -ArgumentList 'SDL3.dll', '20', '--user-dir', "`"$(Join-Path $stage 'UserData')`""
        $null = $game.Handle # or the exit code is lost
        if ($way -eq 'normal') { Start-Sleep 2; [void](Run 'Uninstall.bat' 1) } # refused while it runs
        if (-not $game.WaitForExit(180000)) { $game.Kill(); throw "FAIL: $way hangs" }
        Get-Content "$Out\$way.txt", "$Out\$way-errors.txt"
        Copy-Item .horizon\horizon.log "$Out\$way.log"
        Get-Content "$Out\$way.log"
        Check ($game.ExitCode -eq 0) "game, $way"
        Check ((Get-Content "$Out\$way.log" -Raw) -match 'framegen: not for this graphics card') "no frame generation without an NVIDIA card, $way"
        # A computer without a graphics card is slow, and that may be in the log. Nothing else may.
        $problems = @(Get-Content "$Out\$way.log" | Where-Object { $_ -match 'problem: ' -and $_ -notmatch 'held up the game' })
        Check (-not $problems.Count) "no problems in the log, $way $problems"
        Check ((Get-Content "$Out\$way.log" -Tail 1) -match 'ended, problems: ') "the log has its end, $way"
        Check ((Get-Content "$Out\$way.log" -Raw) -notmatch "$([regex]::Escape($stage))|solo-Test") "no names in the log, $way"
    }
    $env:HORIZON_GL41 = $env:CLEAR = $env:BLACK = $null
    Check (-not (Test-Path -LiteralPath $old)) 'the terrain is cleared from the menu'
    Check (Test-Path .horizon\horizons\solo-other\v0.0.0.bin) 'other worlds are not'
    $text = Get-Content "$Out\normal.log" -Raw
    Check ($text -match "the game's picture turns black" -and $text -match "the game's picture is back after 1 black frames" -and $text -match "the game's picture is back after 10 black frames") 'black pictures are in the log'
    Check ($text -notmatch 'check: .*OpenGL error') 'no OpenGL errors'
    Check ($text -notmatch 'the mod left OpenGL value') 'the state of the game is left as it was'
    # Each part turned off on its own.
    $env:NO_MENU = '1'
    # A window with several samples for each pixel is looked at all the same.
    $env:SAMPLES = $env:BLACK = '1'
    [IO.File]::WriteAllText("$client\.horizon\settings.txt", "check = 2`n")
    $game = Start-Process .\HytaleClient.exe -PassThru -NoNewWindow -RedirectStandardOutput "$Out\samples.txt" -ArgumentList 'SDL3.dll', '20', '--user-dir', "`"$(Join-Path $stage 'UserData')`""
    $null = $game.Handle
    if (-not $game.WaitForExit(180000)) { $game.Kill(); throw 'FAIL: samples hangs' }
    $env:SAMPLES = $env:BLACK = $null
    Copy-Item .horizon\horizon.log "$Out\samples.log"
    Get-Content "$Out\samples.txt", "$Out\samples.log"
    $text = Get-Content "$Out\samples.log" -Raw
    Check ($text -match 'the window has 4 samples, looking at pictures: yes' -and $text -match 'asked for a window with 4 samples') 'samples are in the log'
    Check ($text -match "the game's picture is back after 10 black frames" -and $text -notmatch 'check: .*OpenGL error') 'black pictures with samples'
    foreach ($one in 'hook 0', 'shaders 0', 'overlay 0', 'check 0', 'check 1', 'check 2', 'seams 2') {
        $switch, $value = $one -split ' '
        [IO.File]::WriteAllText("$client\.horizon\settings.txt", "$switch = $value`n")
        $game = Start-Process .\HytaleClient.exe -PassThru -NoNewWindow -RedirectStandardOutput "$Out\$switch.txt" -ArgumentList 'SDL3.dll', '6', '--user-dir', "`"$(Join-Path $stage 'UserData')`""
        $null = $game.Handle
        if (-not $game.WaitForExit(120000)) { $game.Kill(); throw "FAIL: $switch hangs" }
        Copy-Item .horizon\horizon.log "$Out\$switch.log"
        Get-Content "$Out\$switch.txt", "$Out\$switch.log"
        # The stand-in wants the menu and distant terrain, and says FAIL without them. It must get to its end.
        Check ((Get-Content "$Out\$switch.txt" -Raw) -match '\d+ frames, .* GL error 0\b') "$switch = $value"
        Check ((Get-Content "$Out\$switch.log" -Raw) -match "setting: $switch = $value") "$switch = $value is in the log"
        if ($one -eq 'check 1') { Check ((Get-Content "$Out\$switch.log" -Raw) -notmatch 'check: [1-9]\d* pictures looked at|OpenGL error') 'pictures are left alone unless asked for' }
        if ($switch -eq 'seams') { Check ((Get-Content "$Out\$switch.log" -Raw) -match 'block textures are read without') 'block shader changed' }
    }
    $env:NO_MENU = $null
    Remove-Item .horizon\settings.txt
} finally { Pop-Location }

. "$PSScriptRoot\mizue.ps1"

# An update of the game puts a new SDL3.dll there.
[IO.File]::WriteAllBytes($library, [IO.File]::ReadAllBytes($Sdl) + [byte[]](1, 2, 3))
$newer = Hash $library
[void](Run 'Install.bat')
Check ((Hash $library) -eq $modHash -and (Hash $original) -eq $newer) 'installed after an update'
[void](Run 'Uninstall.bat')
Check ((Hash $library) -eq $newer -and -not (Test-Path $original)) 'removed'
Check (Test-Path "$client\.horizon\horizons") 'terrain is kept'
[IO.File]::WriteAllText($library, 'AURORA_SDL_PROXY_V1')
Check ((Run 'Install.bat' 1) -match 'Aurora') 'another mod is left alone'
Remove-Item -LiteralPath $stage -Recurse -Force
Write-Host 'PASS: Windows'
