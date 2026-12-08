// nfsmw - the saves in the UWP build: see nfsmw_partidas_uwp.h.

#include "nfsmw_partidas_uwp.h"

#include "nfsmw_textos_uwp.h"

#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/system/xam/content_manager.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <cwctype>
#include <fstream>
#include <mutex>
#include <set>
#include <thread>

#include <windows.h>

#include <unknwn.h>  // before winrt/base.h: classic COM interfaces through as<>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.FileProperties.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Storage.h>

namespace nfsmw::partidas {

namespace fs = std::filesystem;
namespace wst = winrt::Windows::Storage;
namespace tx = nfsmw::textos;
using tx::Id;

namespace {

constexpr wchar_t kCarpetaUsb[] = L"NFSMW Recompiled";
constexpr wchar_t kEspejo[] = L"partidas.zip";
// Written first under this name and then renamed: a drive pulled out halfway leaves the previous copy whole.
constexpr wchar_t kTemporal[] = L"partidas_escribiendo.zip";
constexpr char kManifiesto[] = "nfsmw_partidas.txt";

// ----------------------------------------------------------------------------------------------------------
//  What goes in a copy
// ----------------------------------------------------------------------------------------------------------

bool EsHex(const std::wstring& s, size_t largo) {
  if (s.size() != largo) {
    return false;
  }
  for (wchar_t c : s) {
    if (!std::iswxdigit(c)) {
      return false;
    }
  }
  return true;
}

// The folders of LocalState that hold saves: <xuid> (16 hex digits), <title> (8: the game's profile) and the
// unlocked achievements. Not game_root (the game itself), cache, saves (content_backup_root) or the logs.
bool EsCarpetaDePartidas(const std::wstring& nombre) {
  return EsHex(nombre, 16) || EsHex(nombre, 8) || nombre == L"achievements";
}

int64_t UnixDe(const FILETIME& ft) {
  const uint64_t ticks = (uint64_t(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
  return ticks < 116444736000000000ull ? 0 : int64_t((ticks - 116444736000000000ull) / 10000000ull);
}

std::string Utf8(const fs::path& ruta) {
  return rex::path_to_utf8(ruta);
}

struct Fichero {
  fs::path ruta;
  std::string nombre;  // in the copy: relative to LocalState, with '/'
  bool carpeta = false;
  uint64_t bytes = 0;
  int64_t fecha = 0;
};

Fichero Describir(const fs::path& raiz, const fs::path& ruta, bool carpeta) {
  Fichero f;
  f.ruta = ruta;
  f.carpeta = carpeta;
  f.nombre = Utf8(ruta.lexically_relative(raiz));
  std::replace(f.nombre.begin(), f.nombre.end(), '\\', '/');
  WIN32_FILE_ATTRIBUTE_DATA datos = {};
  if (GetFileAttributesExW(ruta.c_str(), GetFileExInfoStandard, &datos)) {
    f.fecha = UnixDe(datos.ftLastWriteTime);
    if (!carpeta) {
      f.bytes = (uint64_t(datos.nFileSizeHigh) << 32) | datos.nFileSizeLow;
    }
  }
  return f;
}

std::vector<Fichero> ListarPartidas(const fs::path& raiz) {
  std::vector<Fichero> lista;
  std::error_code ec;
  for (const auto& arriba : fs::directory_iterator(raiz, ec)) {
    std::error_code ec2;
    if (!arriba.is_directory(ec2) || !EsCarpetaDePartidas(arriba.path().filename().wstring())) {
      continue;
    }
    lista.push_back(Describir(raiz, arriba.path(), true));
    for (auto it = fs::recursive_directory_iterator(arriba.path(), ec2); !ec2 && it != fs::recursive_directory_iterator();
         it.increment(ec2)) {
      std::error_code ec3;
      lista.push_back(Describir(raiz, it->path(), it->is_directory(ec3)));
    }
  }
  std::sort(lista.begin(), lista.end(), [](const Fichero& a, const Fichero& b) { return a.nombre < b.nombre; });
  return lista;
}

std::vector<std::string> Partes(const std::string& nombre) {
  std::vector<std::string> partes;
  size_t inicio = 0;
  while (inicio <= nombre.size()) {
    const size_t barra = nombre.find('/', inicio);
    const size_t fin = barra == std::string::npos ? nombre.size() : barra;
    partes.push_back(nombre.substr(inicio, fin - inicio));
    if (barra == std::string::npos) {
      break;
    }
    inicio = barra + 1;
  }
  return partes;
}

// <xuid>/<title>/<type>/<name>/...: the container is the first four parts (Headers is not one).
std::string ContenedorDe(const std::string& nombre) {
  const auto p = Partes(nombre);
  if (p.size() < 4 || !EsHex(rex::to_path(p[0]).wstring(), 16) || p[2] == "Headers" || p[3].empty()) {
    return {};
  }
  return p[0] + "/" + p[1] + "/" + p[2] + "/" + p[3];
}

Resumen ResumirLista(const std::vector<Fichero>& lista) {
  Resumen r;
  std::set<std::string> contenedores;
  for (const auto& f : lista) {
    const std::string contenedor = ContenedorDe(f.nombre);
    if (!contenedor.empty()) {
      contenedores.insert(contenedor);
    }
    if (f.carpeta) {
      continue;
    }
    ++r.ficheros;
    r.bytes += f.bytes;
    r.ultima = std::max(r.ultima, f.fecha);
  }
  r.partidas = uint32_t(contenedores.size());
  return r;
}

bool LeerFichero(const fs::path& ruta, std::vector<uint8_t>& datos) {
  std::ifstream f(ruta, std::ios::binary);
  if (!f) {
    return false;
  }
  f.seekg(0, std::ios::end);
  const std::streamoff largo = f.tellg();
  if (largo < 0) {
    return false;
  }
  f.seekg(0, std::ios::beg);
  datos.resize(size_t(largo));
  return largo == 0 || bool(f.read(reinterpret_cast<char*>(datos.data()), largo));
}

bool EscribirFichero(const fs::path& ruta, const uint8_t* datos, size_t bytes) {
  std::error_code ec;
  fs::create_directories(ruta.parent_path(), ec);
  std::ofstream f(ruta, std::ios::binary | std::ios::trunc);
  if (!f) {
    return false;
  }
  if (bytes) {
    f.write(reinterpret_cast<const char*>(datos), std::streamsize(bytes));
  }
  f.close();
  return !f.fail();
}

std::string SelloFecha() {
  const std::time_t ahora = std::time(nullptr);
  std::tm tm = {};
  localtime_s(&tm, &ahora);
  char texto[32];
  std::strftime(texto, sizeof(texto), "%Y-%m-%d_%H-%M-%S", &tm);
  return texto;
}

// ----------------------------------------------------------------------------------------------------------
//  ZIP, stored (method 0): the saves are a few hundred KB and there is no zlib in the build
// ----------------------------------------------------------------------------------------------------------

uint32_t Crc32(const uint8_t* datos, size_t bytes) {
  static const std::array<uint32_t, 256> tabla = [] {
    std::array<uint32_t, 256> t = {};
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) {
        c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      }
      t[i] = c;
    }
    return t;
  }();
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < bytes; ++i) {
    crc = tabla[(crc ^ datos[i]) & 0xFF] ^ (crc >> 8);
  }
  return ~crc;
}

void Dos(int64_t unix, uint16_t& hora, uint16_t& dia) {
  const std::time_t t = std::time_t(unix);
  std::tm tm = {};
  if (unix <= 0 || localtime_s(&tm, &t) != 0 || tm.tm_year < 80) {
    hora = 0;
    dia = (1 << 5) | 1;  // 1980-01-01
    return;
  }
  hora = uint16_t((tm.tm_hour << 11) | (tm.tm_min << 5) | (tm.tm_sec / 2));
  dia = uint16_t(((tm.tm_year - 80) << 9) | ((tm.tm_mon + 1) << 5) | tm.tm_mday);
}

class Zip {
 public:
  void Agregar(const std::string& nombre, const uint8_t* datos, size_t bytes, int64_t fecha, bool carpeta) {
    uint16_t hora = 0, dia = 0;
    Dos(fecha, hora, dia);
    const uint32_t crc = Crc32(datos, bytes);
    const uint32_t desplazamiento = uint32_t(datos_.size());
    // Local header.
    U32(datos_, 0x04034B50);
    U16(datos_, 20);      // version needed
    U16(datos_, 0x0800);  // names in UTF-8
    U16(datos_, 0);       // stored
    U16(datos_, hora);
    U16(datos_, dia);
    U32(datos_, crc);
    U32(datos_, uint32_t(bytes));
    U32(datos_, uint32_t(bytes));
    U16(datos_, uint16_t(nombre.size()));
    U16(datos_, 0);
    datos_.insert(datos_.end(), nombre.begin(), nombre.end());
    datos_.insert(datos_.end(), datos, datos + bytes);
    // Central directory entry.
    U32(central_, 0x02014B50);
    U16(central_, 20);  // made by: MS-DOS, 2.0
    U16(central_, 20);
    U16(central_, 0x0800);
    U16(central_, 0);
    U16(central_, hora);
    U16(central_, dia);
    U32(central_, crc);
    U32(central_, uint32_t(bytes));
    U32(central_, uint32_t(bytes));
    U16(central_, uint16_t(nombre.size()));
    U16(central_, 0);  // extra
    U16(central_, 0);  // comment
    U16(central_, 0);  // disk
    U16(central_, 0);  // internal attributes
    U32(central_, carpeta ? 0x10 : 0x20);  // MS-DOS directory / archive
    U32(central_, desplazamiento);
    central_.insert(central_.end(), nombre.begin(), nombre.end());
    ++entradas_;
  }

  std::vector<uint8_t> Terminar() {
    std::vector<uint8_t> salida = std::move(datos_);
    const uint32_t inicio_central = uint32_t(salida.size());
    salida.insert(salida.end(), central_.begin(), central_.end());
    U32(salida, 0x06054B50);
    U16(salida, 0);
    U16(salida, 0);
    U16(salida, entradas_);
    U16(salida, entradas_);
    U32(salida, uint32_t(central_.size()));
    U32(salida, inicio_central);
    U16(salida, 0);
    return salida;
  }

  size_t Bytes() const { return datos_.size() + central_.size(); }
  uint16_t Entradas() const { return entradas_; }

 private:
  static void U16(std::vector<uint8_t>& v, uint16_t x) {
    v.push_back(uint8_t(x));
    v.push_back(uint8_t(x >> 8));
  }
  static void U32(std::vector<uint8_t>& v, uint32_t x) {
    U16(v, uint16_t(x));
    U16(v, uint16_t(x >> 16));
  }

  std::vector<uint8_t> datos_;
  std::vector<uint8_t> central_;
  uint16_t entradas_ = 0;
};

struct EntradaZip {
  std::string nombre;  // without the trailing '/' of folders
  bool carpeta = false;
  const uint8_t* datos = nullptr;
  size_t bytes = 0;
};

uint16_t L16(const uint8_t* p) {
  return uint16_t(p[0] | (p[1] << 8));
}
uint32_t L32(const uint8_t* p) {
  return uint32_t(L16(p)) | (uint32_t(L16(p + 2)) << 16);
}

bool LeerZip(const std::vector<uint8_t>& zip, std::vector<EntradaZip>& entradas, std::string& error) {
  error = tx::Texto(Id::kZipNoValido);
  if (zip.size() < 22) {
    return false;
  }
  // End of the central directory: the last 22 bytes, unless there is a comment.
  size_t fin = std::string::npos;
  for (size_t i = zip.size() - 22;; --i) {
    if (L32(&zip[i]) == 0x06054B50) {
      fin = i;
      break;
    }
    if (i == 0 || zip.size() - i > 22 + 65535) {
      break;
    }
  }
  if (fin == std::string::npos) {
    return false;
  }
  const uint16_t total = L16(&zip[fin + 10]);
  size_t pos = L32(&zip[fin + 16]);
  for (uint16_t n = 0; n < total; ++n) {
    if (pos + 46 > zip.size() || L32(&zip[pos]) != 0x02014B50) {
      return false;
    }
    const uint16_t metodo = L16(&zip[pos + 10]);
    const uint32_t crc = L32(&zip[pos + 16]);
    const uint32_t comprimido = L32(&zip[pos + 20]);
    const uint32_t bytes = L32(&zip[pos + 24]);
    const uint16_t largo_nombre = L16(&zip[pos + 28]);
    const uint16_t largo_extra = L16(&zip[pos + 30]);
    const uint16_t largo_comentario = L16(&zip[pos + 32]);
    const uint32_t local = L32(&zip[pos + 42]);
    if (pos + 46 + largo_nombre > zip.size()) {
      return false;
    }
    EntradaZip e;
    e.nombre.assign(reinterpret_cast<const char*>(&zip[pos + 46]), largo_nombre);
    std::replace(e.nombre.begin(), e.nombre.end(), '\\', '/');
    e.carpeta = !e.nombre.empty() && e.nombre.back() == '/';
    if (e.carpeta) {
      e.nombre.pop_back();
    }
    if (!e.carpeta) {
      if (metodo != 0 || comprimido != bytes) {
        error = tx::Formato(Id::kZipComprimido, {e.nombre});
        return false;
      }
      if (size_t(local) + 30 > zip.size() || L32(&zip[local]) != 0x04034B50) {
        return false;
      }
      const size_t datos = size_t(local) + 30 + L16(&zip[local + 26]) + L16(&zip[local + 28]);
      if (datos + bytes > zip.size()) {
        return false;
      }
      e.datos = &zip[datos];
      e.bytes = bytes;
      if (Crc32(e.datos, e.bytes) != crc) {
        error = tx::Formato(Id::kZipDanado, {e.nombre});
        return false;
      }
    }
    entradas.push_back(std::move(e));
    pos += 46 + largo_nombre + largo_extra + largo_comentario;
  }
  error.clear();
  return true;
}

// A path inside a copy that may be written in LocalState: relative, with no "..", under a saves folder.
bool NombreValido(const std::string& nombre) {
  if (nombre.empty() || nombre.find(':') != std::string::npos || nombre.front() == '/') {
    return false;
  }
  const auto partes = Partes(nombre);
  for (const auto& p : partes) {
    if (p.empty() || p == "." || p == "..") {
      return false;
    }
  }
  return EsCarpetaDePartidas(rex::to_path(partes[0]).wstring());
}

int64_t UltimaDelManifiesto(const std::vector<EntradaZip>& entradas) {
  for (const auto& e : entradas) {
    if (e.nombre != kManifiesto || !e.datos) {
      continue;
    }
    const std::string texto(reinterpret_cast<const char*>(e.datos), e.bytes);
    const size_t pos = texto.find("ultima=");
    if (pos != std::string::npos) {
      return std::atoll(texto.c_str() + pos + 7);
    }
  }
  return 0;
}

// ----------------------------------------------------------------------------------------------------------
//  Making and restoring a copy
// ----------------------------------------------------------------------------------------------------------

struct Paquete {
  std::vector<uint8_t> zip;
  Resumen resumen;
};

bool Empaquetar(const fs::path& raiz, Paquete& paquete, std::string& error) {
  const auto lista = ListarPartidas(raiz);
  paquete.resumen = ResumirLista(lista);
  if (paquete.resumen.ficheros == 0) {
    error = tx::Texto(Id::kSinPartidas);
    return false;
  }
  Zip zip;
  char manifiesto[256];
  std::snprintf(manifiesto, sizeof(manifiesto),
                "NFSMW Recompiled - copia de partidas\r\nfecha=%lld\r\nultima=%lld\r\npartidas=%u\r\nficheros=%u\r\n",
                static_cast<long long>(std::time(nullptr)), static_cast<long long>(paquete.resumen.ultima),
                paquete.resumen.partidas, paquete.resumen.ficheros);
  zip.Agregar(kManifiesto, reinterpret_cast<const uint8_t*>(manifiesto), std::strlen(manifiesto),
              std::time(nullptr), false);
  std::vector<uint8_t> datos;
  for (const auto& f : lista) {
    if (zip.Entradas() >= 65000) {
      error = tx::Texto(Id::kDemasiadosFicheros);
      return false;
    }
    if (f.carpeta) {
      zip.Agregar(f.nombre + "/", nullptr, 0, f.fecha, true);
      continue;
    }
    if (!LeerFichero(f.ruta, datos)) {
      error = tx::Formato(Id::kNoSeLee, {f.nombre});
      return false;
    }
    zip.Agregar(f.nombre, datos.data(), datos.size(), f.fecha, false);
    if (zip.Bytes() > 0xF0000000u) {
      error = tx::Texto(Id::kCopiaGrande);
      return false;
    }
  }
  paquete.zip = zip.Terminar();
  return true;
}

Resultado RestaurarDesde(const fs::path& raiz, const std::vector<uint8_t>& zip, const std::string& de_donde) {
  std::vector<EntradaZip> entradas;
  std::string error;
  if (!LeerZip(zip, entradas, error)) {
    return {false, error};
  }
  uint32_t ficheros = 0;
  std::set<std::string> contenedores;
  for (const auto& e : entradas) {
    if (e.nombre == kManifiesto) {
      continue;
    }
    if (!NombreValido(e.nombre)) {
      return {false, tx::Formato(Id::kCopiaConIntruso, {e.nombre})};
    }
    if (!e.carpeta) {
      ++ficheros;
    }
    const std::string contenedor = ContenedorDe(e.nombre);
    if (!contenedor.empty()) {
      contenedores.insert(contenedor);
    }
  }
  if (ficheros == 0) {
    return {false, tx::Texto(Id::kCopiaVacia)};
  }
  // What there is now goes to LocalState\copias first: a restore can always be undone.
  std::string respaldo;
  Paquete actual;
  std::string sin_partidas;
  if (Empaquetar(raiz, actual, sin_partidas)) {
    const fs::path destino = raiz / "copias" / ("antes_de_restaurar_" + SelloFecha() + ".zip");
    if (!EscribirFichero(destino, actual.zip.data(), actual.zip.size())) {
      return {false, tx::Texto(Id::kSinRespaldo)};
    }
    respaldo = Utf8(destino.filename());
  }
  std::error_code ec;
  for (const auto& arriba : fs::directory_iterator(raiz, ec)) {
    std::error_code ec2;
    if (arriba.is_directory(ec2) && EsCarpetaDePartidas(arriba.path().filename().wstring())) {
      fs::remove_all(arriba.path(), ec2);
    }
  }
  for (const auto& e : entradas) {
    if (e.nombre == kManifiesto) {
      continue;
    }
    const fs::path destino = raiz / rex::to_path(e.nombre);
    if (e.carpeta) {
      fs::create_directories(destino, ec);
      continue;
    }
    if (!EscribirFichero(destino, e.datos, e.bytes)) {
      return {false, tx::Formato(Id::kNoSeEscribe, {e.nombre}) +
                         (respaldo.empty() ? std::string() : tx::Formato(Id::kAntesEstanEn, {respaldo}))};
    }
  }
  std::string mensaje = tx::Formato(Id::kRestaurado, {de_donde, tx::Partidas(uint32_t(contenedores.size()))});
  if (!respaldo.empty()) {
    mensaje += tx::Formato(Id::kAntesEstanEn, {respaldo});
  }
  return {true, mensaje};
}

// ----------------------------------------------------------------------------------------------------------
//  USB drives (WinRT: KnownFolders::RemovableDevices, removableStorage)
// ----------------------------------------------------------------------------------------------------------

std::wstring Clave(std::wstring s) {
  for (wchar_t& c : s) {
    c = wchar_t(std::towlower(c));
  }
  while (!s.empty() && (s.back() == L'\\' || s.back() == L'/')) {
    s.pop_back();
  }
  return s;
}

bool TerminaEnZip(const std::wstring& nombre) {
  return nombre.size() > 4 && Clave(nombre.substr(nombre.size() - 4)) == L".zip";
}

std::vector<wst::StorageFolder> Extraibles() {
  std::vector<wst::StorageFolder> unidades;
  for (const auto& carpeta : wst::KnownFolders::RemovableDevices().GetFoldersAsync().get()) {
    unidades.push_back(carpeta);
  }
  return unidades;
}

wst::StorageFolder BuscarUnidad(const std::wstring& ruta) {
  for (const auto& u : Extraibles()) {
    if (Clave(std::wstring(u.Path())) == Clave(ruta)) {
      return u;
    }
  }
  return nullptr;
}

// The "NFSMW Recompiled" folder of the drive. crear: if it cannot be made, the drive's root.
wst::StorageFolder CarpetaEnUnidad(const wst::StorageFolder& unidad, bool crear) {
  try {
    if (crear) {
      return unidad.CreateFolderAsync(kCarpetaUsb, wst::CreationCollisionOption::OpenIfExists).get();
    }
    const auto item = unidad.TryGetItemAsync(kCarpetaUsb).get();
    if (item && item.IsOfType(wst::StorageItemTypes::Folder)) {
      return item.as<wst::StorageFolder>();
    }
  } catch (const winrt::hresult_error& e) {
    REXLOG_WARN("[partidas] carpeta «NFSMW Recompiled» en {}: {:08X} {}", winrt::to_string(unidad.Path()),
                uint32_t(e.code()), winrt::to_string(e.message()));
  }
  return crear ? unidad : nullptr;
}

void EscribirEnCarpeta(const wst::StorageFolder& carpeta, const std::wstring& nombre, const std::vector<uint8_t>& datos) {
  const auto temporal = carpeta.CreateFileAsync(kTemporal, wst::CreationCollisionOption::ReplaceExisting).get();
  wst::FileIO::WriteBytesAsync(temporal, winrt::array_view<const uint8_t>(datos.data(), datos.data() + datos.size()))
      .get();
  temporal.RenameAsync(nombre, wst::NameCollisionOption::ReplaceExisting).get();
}

std::vector<uint8_t> LeerStorage(const wst::StorageFile& fichero) {
  const auto bufer = wst::FileIO::ReadBufferAsync(fichero).get();
  return std::vector<uint8_t>(bufer.data(), bufer.data() + bufer.Length());
}

std::string Error(const winrt::hresult_error& e) {
  char codigo[16];
  std::snprintf(codigo, sizeof(codigo), "%08X", uint32_t(e.code()));
  return tx::Formato(Id::kWindowsNoDeja, {codigo, winrt::to_string(e.message())});
}

// ----------------------------------------------------------------------------------------------------------
//  The operations, synchronous (on the worker threads)
// ----------------------------------------------------------------------------------------------------------

std::mutex& MutexOperaciones() {
  static std::mutex mutex;
  return mutex;
}

Resultado CopiarAhora(const fs::path& raiz, const Unidad& unidad, const std::wstring& nombre_fijo = {}) {
  Paquete paquete;
  std::string error;
  if (!Empaquetar(raiz, paquete, error)) {
    if (paquete.resumen.ficheros == 0 && !nombre_fijo.empty()) {
      // The saves "on the USB" before the first save: nothing to copy yet, and nothing wrong.
      return {true, tx::Texto(Id::kUsbAunSinPartidas)};
    }
    return {false, error};
  }
  const std::wstring nombre = nombre_fijo.empty() ? rex::to_path("partidas_" + SelloFecha() + ".zip").wstring() : nombre_fijo;
  const std::string partidas = tx::Partidas(paquete.resumen.partidas);
  const std::string tamano = Tamano(paquete.zip.size());
  if (unidad.ruta.empty()) {
    const fs::path destino = raiz / "copias" / nombre;
    if (!EscribirFichero(destino, paquete.zip.data(), paquete.zip.size())) {
      return {false, tx::Formato(Id::kNoSeEscribe, {Utf8(destino)})};
    }
    return {true, tx::Formato(Id::kCopiaHechaConsola, {Utf8(fs::path(nombre)), partidas, tamano})};
  }
  try {
    const auto u = BuscarUnidad(unidad.ruta);
    if (!u) {
      return {false, tx::Formato(Id::kNoSeEncuentraUsb, {unidad.nombre})};
    }
    const auto carpeta = CarpetaEnUnidad(u, true);
    EscribirEnCarpeta(carpeta, nombre, paquete.zip);
    return {true, tx::Formato(Id::kCopiaHechaEn, {winrt::to_string(carpeta.Path()) + "\\" + Utf8(fs::path(nombre)),
                                                 partidas, tamano})};
  } catch (const winrt::hresult_error& e) {
    return {false, tx::Formato(Id::kNoSeEscribeUsb, {Error(e)})};
  }
}

std::vector<Copia> ListarAhora(const fs::path& raiz) {
  std::vector<Copia> copias;
  std::error_code ec;
  for (const auto& f : fs::directory_iterator(raiz / "copias", ec)) {
    std::error_code ec2;
    if (!f.is_regular_file(ec2) || !TerminaEnZip(f.path().filename().wstring())) {
      continue;
    }
    const Fichero d = Describir(raiz, f.path(), false);
    Copia c;
    c.nombre = Utf8(f.path().filename());
    c.bytes = d.bytes;
    c.fecha = d.fecha;
    copias.push_back(std::move(c));
  }
  try {
    for (const auto& u : Extraibles()) {
      const std::string nombre_unidad = winrt::to_string(u.DisplayName());
      auto listar = [&](const wst::StorageFolder& carpeta, bool en_raiz) {
        for (const auto& f : carpeta.GetFilesAsync().get()) {
          const std::wstring nombre(f.Name());
          if (!TerminaEnZip(nombre) || Clave(nombre) == Clave(kTemporal) ||
              (en_raiz && Clave(nombre).rfind(L"partidas", 0) != 0)) {
            continue;
          }
          const auto propiedades = f.GetBasicPropertiesAsync().get();
          Copia c;
          c.nombre = winrt::to_string(f.Name());
          c.nombre_unidad = nombre_unidad;
          c.unidad = std::wstring(u.Path());
          c.en_raiz = en_raiz;
          c.bytes = propiedades.Size();
          c.fecha = int64_t(winrt::clock::to_time_t(propiedades.DateModified()));
          copias.push_back(std::move(c));
        }
      };
      try {
        if (const auto carpeta = CarpetaEnUnidad(u, false)) {
          listar(carpeta, false);
        }
        listar(u, true);
      } catch (const winrt::hresult_error& e) {
        REXLOG_WARN("[partidas] no se pudo listar {}: {:08X}", nombre_unidad, uint32_t(e.code()));
      }
    }
  } catch (const winrt::hresult_error& e) {
    REXLOG_WARN("[partidas] unidades extraibles: {:08X}", uint32_t(e.code()));
  }
  std::stable_sort(copias.begin(), copias.end(), [](const Copia& a, const Copia& b) { return a.fecha > b.fecha; });
  return copias;
}

Resultado RestaurarAhora(const fs::path& raiz, const Copia& copia) {
  std::vector<uint8_t> datos;
  if (copia.unidad.empty()) {
    if (!LeerFichero(raiz / "copias" / rex::to_path(copia.nombre), datos)) {
      return {false, tx::Formato(Id::kNoSeLee, {"copias\\" + copia.nombre})};
    }
    return RestaurarDesde(raiz, datos, "copias\\" + copia.nombre);
  }
  try {
    const auto u = BuscarUnidad(copia.unidad);
    if (!u) {
      return {false, tx::Texto(Id::kNoSeEncuentraUsbCopia)};
    }
    const auto carpeta = copia.en_raiz ? u : CarpetaEnUnidad(u, false);
    if (!carpeta) {
      return {false, tx::Texto(Id::kCopiaYaNoEsta)};
    }
    datos = LeerStorage(carpeta.GetFileAsync(rex::to_path(copia.nombre).wstring()).get());
  } catch (const winrt::hresult_error& e) {
    return {false, tx::Formato(Id::kNoSeLeeCopiaUsb, {Error(e)})};
  }
  return RestaurarDesde(raiz, datos, Donde(copia) + ": " + copia.nombre);
}

Resultado TraerAhora(const fs::path& raiz, const Unidad& unidad) {
  std::vector<uint8_t> datos;
  try {
    const auto u = BuscarUnidad(unidad.ruta);
    if (!u) {
      return {false, tx::Formato(Id::kNoEstaUsb, {unidad.nombre})};
    }
    const auto carpeta = CarpetaEnUnidad(u, false);
    const auto item = carpeta ? carpeta.TryGetItemAsync(kEspejo).get() : nullptr;
    if (!item) {
      return {true, tx::Texto(Id::kUsbSinPartidas)};
    }
    datos = LeerStorage(item.as<wst::StorageFile>());
  } catch (const winrt::hresult_error& e) {
    return {false, tx::Formato(Id::kNoSeLeenPartidasUsb, {Error(e)})};
  }
  std::vector<EntradaZip> entradas;
  std::string error;
  if (!LeerZip(datos, entradas, error)) {
    return {false, tx::Formato(Id::kEspejoUsb, {error})};
  }
  const int64_t ultima_usb = UltimaDelManifiesto(entradas);
  const Resumen local = Resumir(raiz);
  if (ultima_usb <= local.ultima + 2) {
    return {true, tx::Texto(Id::kAlDia)};
  }
  return RestaurarDesde(raiz, datos, tx::Formato(Id::kElUsb, {unidad.nombre}));
}

// ----------------------------------------------------------------------------------------------------------
//  Threads
// ----------------------------------------------------------------------------------------------------------

// WinRT on a thread of our own: its own multithreaded apartment, where .get() may wait.
class Apartamento {
 public:
  Apartamento() {
    try {
      winrt::init_apartment(winrt::apartment_type::multi_threaded);
      iniciado_ = true;
    } catch (const winrt::hresult_error&) {
    }
  }
  ~Apartamento() {
    if (iniciado_) {
      winrt::uninit_apartment();
    }
  }

 private:
  bool iniciado_ = false;
};

template <typename T, typename Trabajo>
void EnHilo(Trabajo trabajo, std::function<void(T)> fin) {
  std::thread([trabajo = std::move(trabajo), fin = std::move(fin)]() mutable {
    Apartamento apartamento;
    T resultado;
    {
      std::lock_guard<std::mutex> cerrojo(MutexOperaciones());
      try {
        resultado = trabajo();
      } catch (const winrt::hresult_error& e) {
        REXLOG_WARN("[partidas] {}", Error(e));
      } catch (const std::exception& e) {
        REXLOG_WARN("[partidas] {}", e.what());
      }
    }
    if (fin) {
      fin(std::move(resultado));
    }
  }).detach();
}

void Anotar(const Resultado& r) {
  if (r.bien) {
    REXLOG_INFO("[partidas] {}", r.mensaje);
  } else {
    REXLOG_WARN("[partidas] {}", r.mensaje);
  }
}

struct Automatica {
  std::mutex mutex;
  std::condition_variable cv;
  bool pendiente = false;
  bool arrancada = false;
  fs::path raiz;
  Unidad unidad;
};

Automatica& Auto() {
  static Automatica a;
  return a;
}

}  // namespace

Resumen Resumir(const fs::path& raiz) {
  return ResumirLista(ListarPartidas(raiz));
}

void ListarUnidades(std::function<void(std::vector<Unidad>)> fin) {
  EnHilo<std::vector<Unidad>>(
      [] {
        std::vector<Unidad> unidades;
        for (const auto& u : Extraibles()) {
          unidades.push_back({std::wstring(u.Path()), winrt::to_string(u.DisplayName())});
        }
        return unidades;
      },
      std::move(fin));
}

void CopiarA(fs::path raiz, Unidad unidad, std::function<void(Resultado)> fin) {
  EnHilo<Resultado>(
      [raiz, unidad] {
        Resultado r = CopiarAhora(raiz, unidad);
        Anotar(r);
        return r;
      },
      std::move(fin));
}

void ListarCopias(fs::path raiz, std::function<void(std::vector<Copia>)> fin) {
  EnHilo<std::vector<Copia>>([raiz] { return ListarAhora(raiz); }, std::move(fin));
}

void Restaurar(fs::path raiz, Copia copia, std::function<void(Resultado)> fin) {
  EnHilo<Resultado>(
      [raiz, copia] {
        Resultado r = RestaurarAhora(raiz, copia);
        Anotar(r);
        return r;
      },
      std::move(fin));
}

void TraerDelUsb(fs::path raiz, Unidad unidad, std::function<void(Resultado)> fin) {
  EnHilo<Resultado>(
      [raiz, unidad] {
        Resultado r = TraerAhora(raiz, unidad);
        Anotar(r);
        return r;
      },
      std::move(fin));
}

void EscribirEnUsb(fs::path raiz, Unidad unidad, std::function<void(Resultado)> fin) {
  EnHilo<Resultado>(
      [raiz, unidad] {
        Resultado r = CopiarAhora(raiz, unidad, kEspejo);
        Anotar(r);
        return r;
      },
      std::move(fin));
}

void ActivarCopiaAutomatica(fs::path raiz, Unidad unidad) {
  auto& a = Auto();
  {
    std::lock_guard<std::mutex> cerrojo(a.mutex);
    a.raiz = std::move(raiz);
    a.unidad = unidad;
    if (a.arrancada) {
      return;
    }
    a.arrancada = true;
  }
  rex::system::xam::SetContentClosedCallback([](std::string_view, const fs::path&) {
    auto& a = Auto();
    {
      std::lock_guard<std::mutex> cerrojo(a.mutex);
      a.pendiente = true;
    }
    a.cv.notify_one();
  });
  std::thread([] {
    Apartamento apartamento;
    auto& a = Auto();
    std::unique_lock<std::mutex> cerrojo(a.mutex);
    while (true) {
      a.cv.wait(cerrojo, [&a] { return a.pendiente; });
      // The game may close several containers in a row: it waits until three seconds pass without another one.
      do {
        a.pendiente = false;
      } while (a.cv.wait_for(cerrojo, std::chrono::seconds(3), [&a] { return a.pendiente; }));
      const fs::path raiz = a.raiz;
      const Unidad unidad = a.unidad;
      cerrojo.unlock();
      {
        std::lock_guard<std::mutex> operacion(MutexOperaciones());
        try {
          Anotar(CopiarAhora(raiz, unidad, kEspejo));
        } catch (const winrt::hresult_error& e) {
          REXLOG_WARN("[partidas] copia automatica: {}", Error(e));
        }
      }
      cerrojo.lock();
    }
  }).detach();
  REXLOG_INFO("[partidas] copia automatica en el USB «{}» ({}) cada vez que el juego guarde", unidad.nombre,
              rex::path_to_utf8(fs::path(unidad.ruta)));
}

std::string Donde(const Copia& copia) {
  return copia.unidad.empty() ? std::string(tx::Texto(Id::kDondeConsola)) : "USB " + copia.nombre_unidad;
}

// A no-break space between the number and the unit, so they never go to different lines.
std::string Tamano(uint64_t bytes) {
  if (bytes < 1024 * 1024) {
    return std::to_string((bytes + 1023) / 1024) + " " + tx::Texto(Id::kKB);
  }
  return tx::Decimal(double(bytes) / (1024.0 * 1024.0), 1) + " " + tx::Texto(Id::kMB);
}

std::string Fecha(int64_t unix) {
  if (unix <= 0) {
    return "-";
  }
  const std::time_t t = std::time_t(unix);
  std::tm tm = {};
  localtime_s(&tm, &t);
  char texto[32];
  std::strftime(texto, sizeof(texto), tx::PatronFecha(), &tm);
  return texto;
}

}  // namespace nfsmw::partidas
