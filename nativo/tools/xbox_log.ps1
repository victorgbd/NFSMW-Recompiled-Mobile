# Follows the game's rex.log on the Xbox from the PC, live, through the Device Portal REST API (the same portal
# used to install the .msix). The game flushes the log every second (log_flush_interval), so lines show up
# about two seconds late.
#
#   xbox_log.ps1 -Ip 192.168.1.50                       everything new, as it arrives
#   xbox_log.ps1 -Ip 192.168.1.50 -Filtro "carga|ERROR"  only lines matching a regular expression
#   xbox_log.ps1 -Ip 192.168.1.50 -Guardar rex_xbox.log  also keeps a full copy on the PC
#   xbox_log.ps1 -Ip ... -Usuario u -Clave c             if the portal asks for credentials (Dev Home)
#
# The load line ([carga], every nfsmw_log_carga_s = 10 s on the Xbox) gives fps, CPU, the busiest threads and GPU.
# It downloads the whole file each time (the API has no ranges): a few MB every couple of seconds on the LAN.
param(
  [Parameter(Mandatory = $true)][string]$Ip,
  [string]$Usuario = "",
  [string]$Clave = "",
  [string]$Filtro = "",
  [string]$Guardar = "",
  [string]$Fichero = "rex.log",
  [int]$Cada = 2,
  [string]$Paquete = "NFSMWRecompiled.Nativo_*"
)
$ErrorActionPreference = "Stop"

# The portal's certificate is self-signed.
if (-not ("SinComprobarCertificado" -as [type])) {
  Add-Type @"
using System.Net;
using System.Security.Cryptography.X509Certificates;
public class SinComprobarCertificado : ICertificatePolicy {
  public bool CheckValidationResult(ServicePoint s, X509Certificate c, WebRequest r, int p) { return true; }
}
"@
}
[System.Net.ServicePointManager]::CertificatePolicy = New-Object SinComprobarCertificado
[System.Net.ServicePointManager]::SecurityProtocol = [System.Net.SecurityProtocolType]::Tls12

$base = "https://${Ip}:11443"
$cabeceras = @{}
if ($Usuario) {
  $par = [Convert]::ToBase64String([Text.Encoding]::ASCII.GetBytes("${Usuario}:${Clave}"))
  $cabeceras["Authorization"] = "Basic $par"
}

function Get-Portal([string]$ruta) {
  Invoke-WebRequest -Uri "$base$ruta" -Headers $cabeceras -UseBasicParsing -TimeoutSec 15
}

# The package's full name carries the version, which changes with every .msix.
$paquetes = (Get-Portal "/api/app/packagemanager/packages").Content | ConvertFrom-Json
$pfn = ($paquetes.InstalledPackages | Where-Object { $_.PackageFullName -like $Paquete } |
        Select-Object -First 1).PackageFullName
if (-not $pfn) {
  throw "No hay ningun paquete $Paquete instalado en $Ip"
}
Write-Host "Paquete: $pfn" -ForegroundColor DarkGray

$consulta = "knownfolderid=LocalAppData&packagefullname=$([Uri]::EscapeDataString($pfn))" +
            "&path=$([Uri]::EscapeDataString('\LocalState'))&filename=$([Uri]::EscapeDataString($Fichero))"
$utf8 = New-Object System.Text.UTF8Encoding($false)
$visto = 0
$aviso = $false
while ($true) {
  try {
    $r = Get-Portal "/api/filesystem/apps/file?$consulta"
    $memoria = New-Object System.IO.MemoryStream
    $r.RawContentStream.CopyTo($memoria)
    $bytes = $memoria.ToArray()
    $aviso = $false
    if ($bytes.Length -lt $visto) {
      Write-Host "---- el registro empezo de nuevo (otro arranque) ----" -ForegroundColor Yellow
      $visto = 0
    }
    if ($bytes.Length -gt $visto) {
      # Only up to the last complete line: the rest comes next time.
      $fin = [Array]::LastIndexOf($bytes, [byte]10)
      if ($fin -ge $visto) {
        $nuevo = $utf8.GetString($bytes, $visto, $fin + 1 - $visto)
        $visto = $fin + 1
        if ($Guardar) { [System.IO.File]::AppendAllText($Guardar, $nuevo, $utf8) }
        foreach ($linea in $nuevo -split "`r?`n") {
          if (-not $linea) { continue }
          if ($Filtro -and $linea -notmatch $Filtro) { continue }
          $color = if ($linea -match "\[(error|critical)\]") { "Red" } elseif ($linea -match "\[warn") { "Yellow" }
                   elseif ($linea -match "\[carga\]") { "Cyan" } else { "Gray" }
          Write-Host $linea -ForegroundColor $color
        }
      }
    }
  } catch {
    if (-not $aviso) {
      Write-Host "Sin respuesta del portal o sin $Fichero todavia: $($_.Exception.Message)" -ForegroundColor DarkYellow
      $aviso = $true
    }
  }
  Start-Sleep -Seconds $Cada
}
