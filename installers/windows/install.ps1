# Puts Hytale Horizon beside Hytale, or takes it away again. Hytale must be closed.
#
# The game's SDL3.dll is kept as SDL3_horizon.dll and the mod takes its place. Everything else of the
# mod lives in Client\.horizon, with the settings and the terrain you have seen.
#
# The shader mod Mizue may be there as well, installed before or after. It always is SDL3.dll itself and
# keeps what was there as Mizzue_base.dll, so that is where Horizon goes then. Mizzue.receipt has the hashes
# of both, which its own installer compares.
#
# -FrameGeneration adds NVIDIA frame generation and Reflex, -NoFrameGeneration takes them away. Without
# either the earlier choice is kept, and those with a GeForce RTX card are asked.
param([string]$Client, [switch]$Uninstall, [switch]$FrameGeneration, [switch]$NoFrameGeneration)
$ErrorActionPreference = 'Stop'
$marker = 'HYTALE_HORIZON_PROXY_V1'

function Stop-Here([string]$why) { Write-Host $why -ForegroundColor Yellow; exit 1 }

function Test-Marker([string]$path, [string]$text) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { return $false }
    [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($path)).Contains($text)
}

# The names a DLL offers to the game, or with -Forwarded how many of them it only passes on to another one.
function Get-Exports([string]$path, [switch]$Forwarded) {
    $b = [IO.File]::ReadAllBytes($path)
    $pe = [BitConverter]::ToInt32($b, 0x3c)
    if ([BitConverter]::ToUInt16($b, $pe + 4) -ne 0x8664) { throw "$path is not for 64-bit Windows on x86" }
    $sections = [BitConverter]::ToUInt16($b, $pe + 6)
    $table = $pe + 24 + [BitConverter]::ToUInt16($b, $pe + 20)
    $where = {
        param([long]$address)
        for ($i = 0; $i -lt $sections; $i++) {
            $s = $table + 40 * $i
            $start = [BitConverter]::ToUInt32($b, $s + 12)
            if ($address -ge $start -and $address -lt $start + [BitConverter]::ToUInt32($b, $s + 16)) {
                return [int]($address - $start + [BitConverter]::ToUInt32($b, $s + 20))
            }
        }
        throw "$path cannot be read"
    }
    $first = [BitConverter]::ToUInt32($b, $pe + 24 + 112)
    $exports = & $where $first
    if ($Forwarded) { # these point to a name among the exports, and not to a function
        $last = $first + [BitConverter]::ToUInt32($b, $pe + 24 + 116)
        $functions = & $where ([BitConverter]::ToUInt32($b, $exports + 28))
        $passed = 0
        for ($i = 0; $i -lt [BitConverter]::ToInt32($b, $exports + 20); $i++) {
            $at = [BitConverter]::ToUInt32($b, $functions + 4 * $i)
            if ($at -ge $first -and $at -lt $last) { $passed++ }
        }
        return $passed
    }
    $count = [BitConverter]::ToInt32($b, $exports + 24)
    $names = & $where ([BitConverter]::ToUInt32($b, $exports + 32))
    for ($i = 0; $i -lt $count; $i++) {
        $from = & $where ([BitConverter]::ToUInt32($b, $names + 4 * $i))
        [Text.Encoding]::ASCII.GetString($b, $from, [Array]::IndexOf($b, [byte]0, $from) - $from)
    }
}

# SDL as it comes with the game does everything itself. Mods in its place pass most of it on.
function Test-Game([string]$path) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { return $false }
    try { return (Get-Exports $path -Forwarded) -eq 0 } catch { return $false }
}

# As the installer of Mizue writes it.
function Get-Receipt([string]$path) { [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([IO.File]::ReadAllBytes($path))) }

# The new file is written completely before it takes the place of the old one.
function Copy-Over([string]$source, [string]$target) {
    $fresh = "$target.horizon-new"
    [IO.File]::Copy($source, $fresh, $true)
    if (Test-Path -LiteralPath $target) { [IO.File]::Replace($fresh, $target, [NullString]::Value) }
    else { [IO.File]::Move($fresh, $target) }
}

# Else Mizue would not let itself be removed. Written at once, like the libraries.
function Set-Receipt {
    $fresh = "$receipt.horizon-new"
    [IO.File]::WriteAllLines($fresh, [string[]]@($lines[0], (Get-Receipt $library)))
    [IO.File]::Replace($fresh, $receipt, [NullString]::Value)
}

function Test-Client([string]$folder) {
    $folder -and (Test-Path -LiteralPath (Join-Path $folder 'HytaleClient.exe')) -and (Test-Path -LiteralPath (Join-Path $folder 'SDL3.dll'))
}

# NVIDIA's library comes from NVIDIA itself. This is the exact file the mod was written for.
$nvidia = 'https://raw.githubusercontent.com/NVIDIA/DLSS/9981c6350dc58c0ce21f024fd65e31e851c31689/lib/Windows_x86_64/rel/nvngx_dlssg.dll'
$builtPart = Join-Path $PSScriptRoot 'framegen'
$nvidiaHash = '8D59D49B36410DD6B62FEF2503A5871D347415BD85D943FA0848563A95DD50C7'

function Test-Wanted([bool]$before) {
    if ($FrameGeneration) { return $true }
    if ($NoFrameGeneration) { return $false }
    if ($env:HORIZON_NO_PAUSE) { return $before }
    $cards = @(Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue | Where-Object { $_.Name -match 'NVIDIA.*RTX' })
    if (-not $cards.Count) { return $before }
    Write-Host ''
    Write-Host 'Optional: NVIDIA frame generation and Reflex, for your graphics card.'
    Write-Host 'Nobody has tried them on Windows yet. This downloads a file of 7 MB from NVIDIA, which has its'
    Write-Host "own license: $(Join-Path $PSScriptRoot 'framegen\NVIDIA-DLSS-LICENSE.txt')"
    Write-Host 'Distant terrain works without them.'
    $answer = (Read-Host $(if ($before) { 'Keep them? [Y/n]' } else { 'Add them? [y/N]' })).Trim()
    if (-not $answer) { return $before }
    $answer -match '^(y|o)'
}

# A file with NVIDIA's library: the one installed before, or a new download.
function Get-Nvidia([string]$installed) {
    if ((Test-Path -LiteralPath $installed) -and (Get-FileHash -LiteralPath $installed).Hash -eq $nvidiaHash) { return $installed }
    Write-Host 'Downloading from NVIDIA...'
    $file = [IO.Path]::GetTempFileName()
    $ProgressPreference = 'SilentlyContinue' # drawing it takes longer than the download
    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
    try {
        Invoke-WebRequest -UseBasicParsing -Uri $nvidia -OutFile $file
        if ((Get-FileHash -LiteralPath $file).Hash -ne $nvidiaHash) { throw 'it is not the expected file' }
    } catch {
        Remove-Item -LiteralPath $file -Force
        Stop-Here "NVIDIA's file could not be downloaded: $_. Nothing was changed. Try again, or install without frame generation."
    }
    $file
}

try {
    $asked = [bool]$Client
    if (-not $asked) { $Client = Join-Path $env:APPDATA 'Hytale\install\release\package\game\latest\Client' }
    if (-not (Test-Client $Client) -and -not $asked) {
        Write-Host 'Hytale was not found in its usual place.'
        $Client = (Read-Host "Paste the path of Hytale's Client folder, the one with HytaleClient.exe").Trim().Trim('"')
    }
    if (-not (Test-Client $Client)) { Stop-Here 'That is not the Client folder of Hytale. Nothing was changed.' }
    $Client = (Resolve-Path -LiteralPath $Client).ProviderPath
    if (Get-Process -Name HytaleClient -ErrorAction SilentlyContinue) { Stop-Here 'Close Hytale first, then try again. Nothing was changed.' }

    $library = Join-Path $Client 'SDL3.dll'
    $original = Join-Path $Client 'SDL3_horizon.dll'
    $folder = Join-Path $Client '.horizon'
    $repair = "The game's own SDL3.dll is missing. Repair Hytale in its launcher, then try again."

    # What Mizue wrote about itself also tells its first version, which has no marker.
    $receipt = Join-Path $Client 'Mizzue.receipt'
    $lines = @(if (Test-Path -LiteralPath $receipt) { Get-Content -LiteralPath $receipt })
    $mizue = $lines.Count -eq 2 -and $lines[0] -eq (Get-Receipt $library)
    if ($mizue) { $library = Join-Path $Client 'Mizzue_base.dll' }
    elseif (Test-Marker $library 'MIZZUE_SDL_PROXY_V1') {
        Stop-Here "Mizue is installed, but its files are not as its installer left them. Remove Mizue, or repair Hytale in its launcher, then try again. Nothing was changed."
    } elseif (Test-Marker $library 'AURORA_SDL_PROXY_V1') {
        Stop-Here 'Aurora Shaders is installed. Both need the same place: uninstall it first. Nothing was changed.'
    }
    $installed = Test-Marker $library $marker
    # Else the game's own file would be lost, here or below what another mod passes on to.
    if ($installed) { if (-not (Test-Game $original)) { Stop-Here $repair } }
    elseif (-not (Test-Path -LiteralPath $library)) { Stop-Here $repair }
    elseif (-not (Test-Game $library)) {
        Stop-Here "$(Split-Path $library -Leaf) is not the game's own file but that of another mod. Remove that mod first. Nothing was changed."
    }

    if ($Uninstall) {
        if ($installed) {
            Copy-Over $original $library
            if ($mizue) { Set-Receipt }
        }
        if (Test-Path -LiteralPath $original) { Remove-Item -LiteralPath $original -Force }
        Write-Host "Hytale Horizon is removed. Your settings and terrain are kept in $folder"
        if ($mizue) { Write-Host 'Mizue is still installed.' }
        exit 0
    }

    $built = Join-Path $PSScriptRoot 'SDL3.dll'
    $files = Join-Path $PSScriptRoot 'files'
    if (-not (Test-Path -LiteralPath $built) -or -not (Test-Path -LiteralPath $files)) {
        Stop-Here 'Some files of Hytale Horizon are missing. Extract the whole zip file again. Nothing was changed.'
    }
    $source = if ($installed) { $original } else { $library }
    $known = New-Object 'Collections.Generic.HashSet[string]'
    foreach ($name in Get-Exports $built) { [void]$known.Add($name) }
    $missing = @(Get-Exports $source | Where-Object { -not $known.Contains($_) })
    if ($missing.Count) {
        Stop-Here "This version of Hytale needs a newer Hytale Horizon ($($missing[0]) is not known). Nothing was changed."
    }

    $part = Join-Path $folder 'framegen'
    $wanted = Test-Wanted (Test-Path -LiteralPath $part)
    if ($wanted) {
        if (-not (Test-Path -LiteralPath $builtPart)) {
            Stop-Here 'Some files of Hytale Horizon are missing. Extract the whole zip file again. Nothing was changed.'
        }
        $installedLibrary = Join-Path $part 'nvngx_dlssg.dll'
        $download = Get-Nvidia $installedLibrary
    }

    [void](New-Item -ItemType Directory -Force -Path $folder)
    if ($wanted) {
        [void](New-Item -ItemType Directory -Force -Path $part)
        Copy-Item -Path (Join-Path $builtPart '*') -Destination $part -Force
        if ($download -ne $installedLibrary) {
            Copy-Over $download $installedLibrary
            Remove-Item -LiteralPath $download -Force
        }
    } elseif (Test-Path -LiteralPath $part) { Remove-Item -LiteralPath $part -Recurse -Force }
    $old = Join-Path $folder 'files'
    if (Test-Path -LiteralPath $old) { Remove-Item -LiteralPath $old -Recurse -Force }
    Copy-Item -LiteralPath $files -Destination $old -Recurse
    if (-not $installed) { Copy-Over $library $original }
    Copy-Over $built $library
    if ($mizue) { Set-Receipt }
    Write-Host 'Hytale Horizon is installed.' -ForegroundColor Green
    if ($mizue) { Write-Host 'It works together with Mizue, which stays installed.' }
    if ($wanted) { Write-Host 'Frame generation and Reflex are added: turn them on in the menu. They are untested on Windows.' }
    Write-Host 'Start Hytale as usual. The Home key opens the menu. After an update of the game, install again.'
} catch {
    Stop-Here "It did not work: $_"
}
