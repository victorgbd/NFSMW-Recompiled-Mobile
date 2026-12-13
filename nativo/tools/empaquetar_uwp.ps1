# Empaqueta la compilación UWP (tools/compilar_uwp.bat) para la Xbox One en modo desarrollador.
#
#   empaquetar_uwp.ps1                 deja la carpeta del paquete en out/uwp/paquete
#   empaquetar_uwp.ps1 -Registrar      además la registra en este PC sin empaquetar (hace falta el modo
#                                      desarrollador de Windows); se arranca desde el menú Inicio
#   empaquetar_uwp.ps1 -Firmar         además crea out/uwp/nfsmw.msix firmado con un certificado propio
#                                      (out/uwp/nfsmw.cer), para instalarlo en la consola con el Device Portal
#
# El paquete no lleva el juego: la ISO (USB o "Examinar") o la carpeta extraída en LocalState\game_root (ver
# sdk/src/ui/windowed_app_main_uwp.cpp). Argumentos extra en LocalState\argumentos.txt, uno por línea.
#
# Sí lleva nfsmw_shaders.nfsp junto a nfsmw.exe, donde el renderizador nativo la busca primero
# (nfsmw_nativo_sistema.cpp): así en la consola no hay que subirla a LocalState. Sale de los datos del juego, como
# en el APK: el .msix es para tu consola, no para repartirlo. -SinBiblioteca la deja fuera.
#
# También lleva out/uwp/nfsmw_d3d12_semilla.bin, si existe, como nfsmw_d3d12_semilla.bin: los shaders ya compilados
# a DXBC en el PC, para que la consola no los compile con FXC (CacheDxil::Iniciar la lee junto a nfsmw.exe, sin
# escribirla). Se rellena en el PC: borrar LocalState\cache\nfsmw_d3d12_dxil.bin, arrancar con
# --nfsmw_d3d12_dxbc=true, recorrer menús y una carrera, y copiar ese fichero a out/uwp/nfsmw_d3d12_semilla.bin.
# Las claves llevan el HLSL: si cambia el conversor o la biblioteca, hay que rellenarla otra vez. -SinSemilla la
# deja fuera. Sale de los shaders del juego: como la biblioteca, solo para tu consola.
#
# Versión: por defecto 0.1.<días desde 2026>.<minuto del día>, siempre creciente. Windows no deja volver a registrar
# la misma versión si cambia el manifiesto, y desinstalar borraría LocalState (con el juego copiado).
param([switch]$Registrar, [switch]$Firmar, [switch]$SinBiblioteca, [switch]$SinSemilla, [string]$Version = "", [string]$Salida = "")
if (-not $Version) {
  $ahora = Get-Date
  $dias = [int]($ahora.Date - (Get-Date -Year 2026 -Month 1 -Day 1).Date).TotalDays
  $Version = "0.1.$dias.$([int][math]::Floor($ahora.TimeOfDay.TotalMinutes))"
}

$ErrorActionPreference = "Stop"
$nativo = Split-Path $PSScriptRoot -Parent
# -Salida: otra carpeta de compilacion (out\uwp_pgo, la instrumentada de PGO); el certificado sigue siendo el de out\uwp.
$salida = if ($Salida) { (Resolve-Path $Salida).Path } else { Join-Path $nativo "out\uwp" }
$paquete = Join-Path $salida "paquete"
$kits = "C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64"

if (-not (Test-Path (Join-Path $salida "nfsmw.exe"))) { throw "Falta out\uwp\nfsmw.exe: compila antes con tools\compilar_uwp.bat" }
New-Item -ItemType Directory -Force (Join-Path $paquete "Assets") | Out-Null

# Binarios. dxcompiler.dll y dxil.dll (redistribuibles del Windows SDK) compilan los shaders en la consola.
Copy-Item (Join-Path $salida "nfsmw.exe"), (Join-Path $salida "rexruntime.dll") $paquete -Force
foreach ($dll in "dxcompiler.dll", "dxil.dll") {
  $origen = Join-Path $nativo "out\win\$dll"
  if (-not (Test-Path $origen)) { $origen = Join-Path $kits $dll }
  Copy-Item $origen $paquete -Force
}
# d3dcompiler_47.dll (FXC): la Xbox One en UWP no pasa del shader model 5.1 y su driver no acepta DXIL, asi que
# allí los shaders se compilan a DXBC con D3DCompile (ContextoD3D12::dxbc).
$fxc = "C:\Program Files (x86)\Windows Kits\10\Redist\D3D\x64\d3dcompiler_47.dll"
if (-not (Test-Path $fxc)) { throw "Falta $fxc (Windows SDK, Redist\D3D)" }
Copy-Item $fxc $paquete -Force
# Semilla de la cache de shaders (DXBC compilado en el PC).
$semilla = Join-Path $paquete "nfsmw_d3d12_semilla.bin"
$origenSemilla = Join-Path $nativo "out\uwp\nfsmw_d3d12_semilla.bin"
if ($SinSemilla -or -not (Test-Path $origenSemilla)) {
  Remove-Item $semilla -ErrorAction SilentlyContinue
  if (-not $SinSemilla) { Write-Warning "Sin $origenSemilla : la consola compilara los shaders con FXC la primera vez" }
} else {
  Copy-Item $origenSemilla $semilla -Force
  Write-Host ("Semilla de shaders: {0} ({1} KB)" -f $origenSemilla, [int]((Get-Item $origenSemilla).Length / 1KB))
}
# Biblioteca de shaders: la de la compilación Win32, que es la que genera el código que compila la UWP.
$biblioteca = Join-Path $paquete "nfsmw_shaders.nfsp"
if ($SinBiblioteca) {
  Remove-Item $biblioteca -ErrorAction SilentlyContinue
} else {
  $origen = @((Join-Path $nativo "out\win\nfsmw_shaders.nfsp"), (Join-Path $nativo "out\nfsmw_shaders.nfsp")) |
    Where-Object { Test-Path $_ } | Select-Object -First 1
  if ($origen) {
    Copy-Item $origen $biblioteca -Force
    Write-Host "Biblioteca de shaders: $origen"
  } else {
    Remove-Item $biblioteca -ErrorAction SilentlyContinue
    Write-Warning "Sin nfsmw_shaders.nfsp en out\win ni en out: el paquete va sin ella (habría que subirla a LocalState)"
  }
}
# Importaciones fuera de lo que deja UWP. El enlazador las acepta (con cabeceras de escritorio, una
# biblioteca por defecto como user32.lib las resuelve), pero en la Xbox la DLL no cargaría. Se comprueba
# que cada función importada por nombre esté en WindowsApp.lib. Los ordinales solo valen de las DLL que el
# propio WindowsApp.lib importa por ordinal.
$llvm = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Tools\Llvm\x64\bin"
$windowsApp = "C:\Program Files (x86)\Windows Kits\10\Lib\10.0.26100.0\um\x64\WindowsApp.lib"
if ((Test-Path "$llvm\llvm-readobj.exe") -and (Test-Path $windowsApp)) {
  $permitidas = New-Object 'System.Collections.Generic.HashSet[string]'
  foreach ($linea in (& "$llvm\llvm-nm.exe" $windowsApp 2>$null)) {
    if ($linea -match '__imp_(\S+)$') { [void]$permitidas.Add($Matches[1]) }
  }
  $porOrdinal = @("WS2_32.dll", "OLEAUT32.dll")
  $sinMirar = '^(MSVCP|VCRUNTIME|api-ms-win-crt-|rexruntime\.dll|d3d12\.dll|dxgi\.dll|XINPUTUAP\.dll|xaudio2)'
  $fuera = @()
  foreach ($bin in "nfsmw.exe", "rexruntime.dll") {
    $dll = ""
    foreach ($linea in (& "$llvm\llvm-readobj.exe" --coff-imports (Join-Path $salida $bin))) {
      if ($linea -match '^\s*Name: (\S+)') { $dll = $Matches[1] }
      elseif ($linea -match '^\s*Symbol: (\S+)') {
        $simbolo = $Matches[1]
        if ($dll -match $sinMirar) { continue }
        if ($simbolo -match '^\(\d+\)$') { if ($porOrdinal -notcontains $dll) { $fuera += "$bin -> $dll $simbolo" } }
        elseif (-not $permitidas.Contains($simbolo)) { $fuera += "$bin -> $dll $simbolo" }
      }
    }
  }
  if ($fuera.Count) { throw "Importaciones que UWP no tiene (la Xbox no cargaria el binario):`n  $($fuera -join "`n  ")" }
  Write-Host "Importaciones: todas dentro de WindowsApp.lib"
} else {
  Write-Warning "Sin llvm-readobj o WindowsApp.lib: no se comprueban las importaciones"
}

(Get-Content (Join-Path $nativo "uwp\AppxManifest.xml") -Raw).Replace("@VERSION@", $Version) |
  Set-Content (Join-Path $paquete "AppxManifest.xml") -Encoding utf8

# Tiles, splash screen and the launcher background: uwp/Assets, made by tools/recursos_uwp.py from the Android icon
# (tiles and splash screen) and a frame of the title screen (uwp/arte: the launcher background). Like the shader
# library, the background carries the game's images: the .msix is for your console, not for handing out. Neither
# folder is in git (.gitignore): after a fresh clone they are made here, which needs Python with Pillow; without
# uwp/arte the launcher has no background picture.
$recursos = Join-Path $nativo "uwp\Assets"
if (-not (Test-Path (Join-Path $recursos "SplashScreen.png"))) {
  & python (Join-Path $nativo "tools\recursos_uwp.py")
  if ($LASTEXITCODE -ne 0) { throw "tools\recursos_uwp.py ha fallado (hace falta Python con Pillow)" }
}
Get-ChildItem (Join-Path $paquete "Assets") -File | Remove-Item -Force
Copy-Item (Join-Path $recursos "*") (Join-Path $paquete "Assets") -Force
Write-Host "Paquete en $paquete"

if ($Registrar) {
  Add-AppxPackage -Register (Join-Path $paquete "AppxManifest.xml") -ForceApplicationShutdown
  $local = Join-Path $env:LOCALAPPDATA "Packages\$((Get-AppxPackage NFSMWRecompiled.Nativo).PackageFamilyName)\LocalState"
  Write-Host "Registrado. LocalState: $local"
}

if ($Firmar) {
  $msix = Join-Path $salida "nfsmw.msix"
  & (Join-Path $kits "makeappx.exe") pack /o /d $paquete /p $msix | Out-Host
  if ($LASTEXITCODE -ne 0) { throw "makeappx fallo" }
  $pfx = Join-Path $nativo "out\uwp\nfsmw.pfx"
  $cer = Join-Path $nativo "out\uwp\nfsmw.cer"
  if (-not (Test-Path $pfx)) {
    # El sujeto tiene que ser el Publisher del manifiesto.
    $cert = New-SelfSignedCertificate -Type Custom -Subject "CN=NFSMW-Recompiled" -KeyUsage DigitalSignature `
      -FriendlyName "NFSMW-Recompiled UWP" -CertStoreLocation "Cert:\CurrentUser\My" `
      -TextExtension @("2.5.29.37={text}1.3.6.1.5.5.7.3.3", "2.5.29.19={text}")
    $clave = ConvertTo-SecureString -String "nfsmw" -Force -AsPlainText
    Export-PfxCertificate -Cert $cert -FilePath $pfx -Password $clave | Out-Null
    Export-Certificate -Cert $cert -FilePath $cer | Out-Null
  }
  & (Join-Path $kits "signtool.exe") sign /fd SHA256 /a /f $pfx /p nfsmw $msix | Out-Host
  if ($LASTEXITCODE -ne 0) { throw "signtool fallo" }
  Write-Host "Firmado: $msix (certificado $cer)"
}
