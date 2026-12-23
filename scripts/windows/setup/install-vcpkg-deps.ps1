# Script para instalar dependencias de FTorrent usando vcpkg

param(
    [string]$VcpkgRoot = "C:\vcpkg"
)

# The vcpkg commit vcpkg.json pins as its builtin-baseline. Both have to name
# the same commit or the manifest cannot resolve its baseline.
$Baseline = "cdf9806d2285c3a1894247ee2f53172f75f315e8"

Write-Host "=== Instalador de Dependencias FTorrent ===" -ForegroundColor Cyan
Write-Host ""

# Verificar si vcpkg existe
if (-not (Test-Path $VcpkgRoot)) {
    Write-Host "vcpkg no encontrado en $VcpkgRoot. Instalando automáticamente..." -ForegroundColor Yellow
    
    Write-Host ""
    Write-Host "Clonando vcpkg..." -ForegroundColor Yellow
    
    $parentDir = Split-Path $VcpkgRoot -Parent
    if (-not (Test-Path $parentDir)) {
        New-Item -ItemType Directory -Force -Path $parentDir | Out-Null
    }
    
    Push-Location $parentDir
    
    git clone https://github.com/microsoft/vcpkg.git
    
    if ($LASTEXITCODE -ne 0) {
        Write-Host "ERROR: No se pudo clonar vcpkg" -ForegroundColor Red
        Pop-Location
        exit 1
    }
    
    Push-Location "vcpkg"
    
    Write-Host "Bootstrapping vcpkg..." -ForegroundColor Yellow
    .\bootstrap-vcpkg.bat
    
    if ($LASTEXITCODE -ne 0) {
        Write-Host "ERROR: Bootstrap falló" -ForegroundColor Red
        Pop-Location
        Pop-Location
        exit 1
    }
    
    Pop-Location
    Pop-Location
    
    Write-Host "vcpkg instalado correctamente!" -ForegroundColor Green
}

$VcpkgExe = Join-Path $VcpkgRoot "vcpkg.exe"

if (-not (Test-Path $VcpkgExe)) {
    Write-Host "ERROR: vcpkg.exe no encontrado" -ForegroundColor Red
    exit 1
}

Write-Host "Usando vcpkg desde: $VcpkgRoot" -ForegroundColor Green

# Pin the checkout to the manifest's baseline. Without this the baseline commit
# may not even exist in the local clone, and the port versions would drift.
if (Test-Path (Join-Path $VcpkgRoot ".git")) {
    Write-Host "Fijando vcpkg al commit del manifiesto ($Baseline)..." -ForegroundColor Yellow
    git -C $VcpkgRoot fetch --quiet origin $Baseline
    if ($LASTEXITCODE -ne 0) {
        Write-Host "ERROR: No se pudo descargar el commit $Baseline de vcpkg" -ForegroundColor Red
        exit 1
    }
    git -C $VcpkgRoot checkout --quiet $Baseline
    if ($LASTEXITCODE -ne 0) {
        Write-Host "ERROR: No se pudo cambiar vcpkg a $Baseline" -ForegroundColor Red
        exit 1
    }
}

Write-Host ""

# Integrar vcpkg con el sistema
Write-Host "Integrando vcpkg con Visual Studio..." -ForegroundColor Yellow
& $VcpkgExe integrate install

Write-Host ""
Write-Host "Las dependencias (FLTK, libtorrent sin webtorrent, libarchive, ...)" -ForegroundColor Cyan
Write-Host "estan declaradas en vcpkg.json con el baseline fijado." -ForegroundColor Cyan
Write-Host "CMake las instala en el primer configure, dentro de la carpeta de build." -ForegroundColor Cyan
Write-Host ""

Write-Host ""
Write-Host "=== Instalación completada ===" -ForegroundColor Green
Write-Host ""
Write-Host "Ahora puedes compilar el proyecto ejecutando:" -ForegroundColor Yellow
    Write-Host "  .\scripts\windows\compilation\compile.ps1" -ForegroundColor Gray
Write-Host ""
Write-Host "O manualmente:" -ForegroundColor Yellow
Write-Host "  mkdir build" -ForegroundColor Gray
Write-Host "  cd build" -ForegroundColor Gray
Write-Host "  cmake .. -DCMAKE_TOOLCHAIN_FILE=$VcpkgRoot\scripts\buildsystems\vcpkg.cmake" -ForegroundColor Gray
Write-Host "  cmake --build . --config Release" -ForegroundColor Gray
