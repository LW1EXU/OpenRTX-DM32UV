# SPDX-License-Identifier: GPL-3.0-or-later
#
# Instala OpenRTX en el DM-32UV por el cable de programacion (tools/flashear.py).
# Antes de escribir comprueba el respaldo del radio (huellas) y el firmware.
#
#   powershell -ExecutionPolicy Bypass -File tools\instalar-dm32uv.ps1
#       la ultima version de releases\ que no sea de prueba (o la compilacion de desarrollo si no hay ninguna)
#   ... -File tools\instalar-dm32uv.ps1 -Firmware releases\v0.1.0\openrtx-dm32uv-v0.1.0.bin
#   ... -File tools\instalar-dm32uv.ps1 -Original      vuelve al firmware de fabrica
#   ... -File tools\instalar-dm32uv.ps1 -Revisar       solo los controles, sin radio
#   -Puerto COMn si no: busca el cable CH340 (su COM cambia con el USB donde se enchufa)
param(
    [string]$Puerto = '',
    [string]$Firmware = '',
    [switch]$Original,
    [switch]$Revisar
)

$ErrorActionPreference = 'Stop'
$proyecto = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$respaldo = Join-Path $proyecto 'respaldo-radio'

function Write-Titulo($texto) {
    Write-Host ''
    Write-Host ('=' * 70) -ForegroundColor Cyan
    Write-Host $texto -ForegroundColor Cyan
    Write-Host ('=' * 70) -ForegroundColor Cyan
}

# Los puertos de los cables CH340 enchufados (el cable de programacion de Baofeng)
function Get-PuertosCable {
    $puertos = @()
    foreach ($d in Get-CimInstance Win32_PnPEntity) {
        if ($d.Name -match 'CH34' -and $d.Name -match '\((COM\d+)\)') { $puertos += $Matches[1] }
    }
    return $puertos
}

# Python con pyserial
$py = Join-Path $env:LOCALAPPDATA 'Programs\Python\Python312\python.exe'
if (-not (Test-Path $py)) { $py = (Get-Command py -ErrorAction SilentlyContinue).Source }
if (-not $py) { throw 'No encuentro Python (python.org, 3.12)' }
& $py -c 'import serial' 2>$null
if ($LASTEXITCODE -ne 0) { throw "Falta pyserial: $py -m pip install pyserial" }

# El respaldo tiene que estar y tener las huellas bien: es la unica forma de volver atras
Write-Titulo 'Respaldo del radio'
foreach ($nombre in 'program-1.bin', 'program-2.bin', 'data-1.bin', 'data-2.bin') {
    if (-not (Test-Path (Join-Path $respaldo $nombre))) {
        throw "Falta respaldo-radio\$nombre. Sin el respaldo de TU radio no se escribe nada: py tools\respaldar.py COMn (ver docs\instalar.md)"
    }
}
$sumas = Join-Path $respaldo 'huellas.txt'
if (-not (Test-Path $sumas)) { $sumas = Join-Path $respaldo 'SHA256SUMS.txt' }
if (-not (Test-Path $sumas)) { throw "Sin respaldo no se flashea (falta $sumas)" }
foreach ($linea in Get-Content $sumas) {
    $partes = $linea -split '\s+'
    if ($partes.Count -lt 2) { continue }
    $archivo = Join-Path $respaldo $partes[1]
    if (-not (Test-Path $archivo)) { throw "Falta $($partes[1]) del respaldo" }
    $h = (Get-FileHash $archivo -Algorithm SHA256).Hash
    if ($h -ne $partes[0].ToUpper()) { throw "$($partes[1]): la huella no coincide, el respaldo esta danado" }
    Write-Host "  OK  $($partes[1])" -ForegroundColor Green
}

# Que firmware
$argumentos = @()
if ($Original) {
    $argumentos += '--original'
} else {
    if (-not $Firmware) {
        $ultima = Get-ChildItem (Join-Path $proyecto 'releases') -Directory -Filter 'v*' -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -notmatch '-' } |
            Sort-Object { [version]($_.Name -replace '^v') } |
            Select-Object -Last 1
        if ($ultima) {
            $Firmware = Join-Path $ultima.FullName "openrtx-dm32uv-$($ultima.Name).bin"
            $sumasVersion = Join-Path $ultima.FullName 'SHA256SUMS.txt'
            $esperada = ((Get-Content $sumasVersion | Select-Object -First 1) -split '\s+')[0].ToUpper()
            if ((Get-FileHash $Firmware -Algorithm SHA256).Hash -ne $esperada) {
                throw "$Firmware no coincide con su SHA256SUMS.txt"
            }
        } else {
            $Firmware = Join-Path $proyecto 'build_dm32uv\openrtx_dm32uv.bin'
            Write-Host 'No hay versiones en releases\: se usa la compilacion de desarrollo.' -ForegroundColor Yellow
        }
    }
    if (-not (Test-Path $Firmware)) { throw "No esta el firmware: $Firmware" }
    $argumentos += (Resolve-Path $Firmware).Path
}

Write-Titulo 'Firmware'
$flashear = Join-Path $proyecto 'tools\flashear.py'
if ($Revisar) {
    & $py -u $flashear --revisar @argumentos
    exit $LASTEXITCODE
}
& $py -u $flashear --revisar @argumentos
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

if (-not $Puerto) {
    $cables = @(Get-PuertosCable)
    if ($cables.Count -eq 0) {
        Write-Host ''
        Write-Host 'Enchufa el cable de programacion a la PC y al radio (apagado). Espero hasta 10 minutos...' -ForegroundColor Yellow
        $fin = (Get-Date).AddMinutes(10)
        while ($cables.Count -eq 0) {
            if ((Get-Date) -gt $fin) { throw 'No aparecio ningun cable CH340. Con otro cable: -Puerto COMn' }
            Start-Sleep -Seconds 1
            $cables = @(Get-PuertosCable)
        }
        Start-Sleep -Seconds 2
    }
    if ($cables.Count -gt 1) { throw ('Hay mas de un cable CH340 (' + ($cables -join ', ') + '): elegi uno con -Puerto') }
    $Puerto = $cables[0]
}

Write-Titulo "Escritura por $Puerto"
Write-Host '1) APAGA el radio, con el cable enchufado hasta el fondo.' -ForegroundColor Yellow
Write-Host '2) Cuando lo pida, PRENDELO sin tocar ninguna tecla.' -ForegroundColor Yellow
Write-Host '   Pantalla negra y LED apagado mientras trabaja es normal (menos de un minuto).'
$r = Read-Host 'Escribi SI para empezar'
if ($r.Trim().ToUpper() -ne 'SI') { Write-Host 'Cancelado.'; exit 1 }

& $py -u $flashear $Puerto @argumentos --si
if ($LASTEXITCODE -ne 0) {
    Write-Host 'Fallo la escritura. El bootloader no se toco: apaga el radio y volve a correr esto.' -ForegroundColor Red
    exit $LASTEXITCODE
}
Write-Titulo 'LISTO. Apaga el radio y prendelo normalmente.'
