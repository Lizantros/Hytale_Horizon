# Puts Hytale Horizon beside Hytale, or takes it away again. Hytale must be closed.
#
# The game's SDL3.dll is kept as SDL3_horizon.dll and the mod takes its place. Everything else of the
# mod lives in Client\.horizon, with the settings and the terrain you have seen.
param([string]$Client, [switch]$Uninstall)
$ErrorActionPreference = 'Stop'
$marker = 'HYTALE_HORIZON_PROXY_V1'

function Stop-Here([string]$why) { Write-Host $why -ForegroundColor Yellow; exit 1 }

function Test-Marker([string]$path, [string]$text) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { return $false }
    [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($path)).Contains($text)
}

# The names a DLL offers to the game.
function Get-Exports([string]$path) {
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
    $exports = & $where ([BitConverter]::ToUInt32($b, $pe + 24 + 112))
    $count = [BitConverter]::ToInt32($b, $exports + 24)
    $names = & $where ([BitConverter]::ToUInt32($b, $exports + 32))
    for ($i = 0; $i -lt $count; $i++) {
        $from = & $where ([BitConverter]::ToUInt32($b, $names + 4 * $i))
        [Text.Encoding]::ASCII.GetString($b, $from, [Array]::IndexOf($b, [byte]0, $from) - $from)
    }
}

# The new file is written completely before it takes the place of the old one.
function Copy-Over([string]$source, [string]$target) {
    $fresh = "$target.horizon-new"
    [IO.File]::Copy($source, $fresh, $true)
    if (Test-Path -LiteralPath $target) { [IO.File]::Replace($fresh, $target, [NullString]::Value) }
    else { [IO.File]::Move($fresh, $target) }
}

function Test-Client([string]$folder) {
    $folder -and (Test-Path -LiteralPath (Join-Path $folder 'HytaleClient.exe')) -and (Test-Path -LiteralPath (Join-Path $folder 'SDL3.dll'))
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
    $installed = Test-Marker $library $marker

    if ($Uninstall) {
        if ($installed) {
            if (-not (Test-Path -LiteralPath $original) -or (Test-Marker $original $marker)) { Stop-Here $repair }
            Copy-Over $original $library
        }
        if (Test-Path -LiteralPath $original) { Remove-Item -LiteralPath $original -Force }
        Write-Host "Hytale Horizon is removed. Your settings and terrain are kept in $folder"
        exit 0
    }

    $built = Join-Path $PSScriptRoot 'SDL3.dll'
    $files = Join-Path $PSScriptRoot 'files'
    if (-not (Test-Path -LiteralPath $built) -or -not (Test-Path -LiteralPath $files)) {
        Stop-Here 'Some files of Hytale Horizon are missing. Extract the whole zip file again. Nothing was changed.'
    }
    if (Test-Marker $library 'AURORA_SDL_PROXY_V1') {
        Stop-Here 'Aurora Shaders is installed. Both need the same place: uninstall it first. Nothing was changed.'
    }
    $source = if ($installed) { $original } else { $library }
    if (-not (Test-Path -LiteralPath $source) -or (Test-Marker $source $marker)) { Stop-Here $repair }
    $known = New-Object 'Collections.Generic.HashSet[string]'
    foreach ($name in Get-Exports $built) { [void]$known.Add($name) }
    $missing = @(Get-Exports $source | Where-Object { -not $known.Contains($_) })
    if ($missing.Count) {
        Stop-Here "This version of Hytale needs a newer Hytale Horizon ($($missing[0]) is not known). Nothing was changed."
    }

    [void](New-Item -ItemType Directory -Force -Path $folder)
    $old = Join-Path $folder 'files'
    if (Test-Path -LiteralPath $old) { Remove-Item -LiteralPath $old -Recurse -Force }
    Copy-Item -LiteralPath $files -Destination $old -Recurse
    if (-not $installed) { Copy-Over $library $original }
    Copy-Over $built $library
    Write-Host 'Hytale Horizon is installed.' -ForegroundColor Green
    Write-Host 'Start Hytale as usual. The Home key opens the menu. After an update of the game, install again.'
} catch {
    Stop-Here "It did not work: $_"
}
