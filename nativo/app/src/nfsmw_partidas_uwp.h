// nfsmw - the saves in the UWP build (Xbox One): copies on a USB drive, restoring them, and keeping them there.
//
// The game saves where the runtime puts its content: <LocalState>/<xuid>/<title>/<type>/<name> (content_manager.cpp),
// plus <LocalState>/<title>/profile and <LocalState>/achievements. LocalState is deleted when the app is uninstalled,
// and the game cannot save anywhere else: on the Xbox a UWP app only writes outside its own folders through WinRT,
// and on a USB drive (removableStorage) only the file types its manifest declares. So the saves travel packed in
// one .zip (stored, no compression: they are small, and a PC opens it as it is), declared in AppxManifest.xml:
//   <drive>\NFSMW Recompiled\partidas_<date>.zip   a copy made by hand
//   <drive>\NFSMW Recompiled\partidas.zip          the saves "on the USB": rewritten after every save
//   <LocalState>\copias\*.zip                      copies on the console, and the one made before every restore
// Inside, the same paths as in LocalState, and nfsmw_partidas.txt with the date of the newest file.
//
// Everything asynchronous runs on a thread of its own (one at a time) and calls fin there: the launcher passes it
// to its UI thread.

#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace nfsmw::partidas {

// What the save folder holds now.
struct Resumen {
  uint32_t partidas = 0;  // save containers (<xuid>/<title>/<type>/<name>)
  uint32_t ficheros = 0;
  uint64_t bytes = 0;
  int64_t ultima = 0;  // newest file, Unix seconds; 0 = there are none
};
Resumen Resumir(const std::filesystem::path& raiz);

// A removable drive (KnownFolders::RemovableDevices). Empty ruta: the copies folder in LocalState.
struct Unidad {
  std::wstring ruta;  // E:\ (what identifies it)
  std::string nombre;
};

// A copy found on a drive or in LocalState\copias.
struct Copia {
  std::string nombre;          // file name
  std::string nombre_unidad;   // the drive's name (DisplayName); empty: in LocalState\copias
  std::wstring unidad;  // empty: in LocalState\copias
  bool en_raiz = false;  // in the drive's root (when its folder could not be made), not in NFSMW Recompiled
  uint64_t bytes = 0;
  int64_t fecha = 0;  // the file's date, Unix seconds
};

struct Resultado {
  bool bien = false;
  std::string mensaje;
};

void ListarUnidades(std::function<void(std::vector<Unidad>)> fin);
// A dated copy on the drive (or in LocalState\copias).
void CopiarA(std::filesystem::path raiz, Unidad unidad, std::function<void(Resultado)> fin);
// The copies on every drive and in LocalState\copias, newest first.
void ListarCopias(std::filesystem::path raiz, std::function<void(std::vector<Copia>)> fin);
// Replaces the saves with the copy's. The ones there were go first to LocalState\copias.
void Restaurar(std::filesystem::path raiz, Copia copia, std::function<void(Resultado)> fin);

// The saves on the USB drive. Before the game starts: if the drive's partidas.zip is newer than the console's
// saves, it replaces them. Then ActivarCopiaAutomatica: every save the game closes is packed and left in
// partidas.zip again (a few seconds later, in the background).
void TraerDelUsb(std::filesystem::path raiz, Unidad unidad, std::function<void(Resultado)> fin);
void EscribirEnUsb(std::filesystem::path raiz, Unidad unidad, std::function<void(Resultado)> fin);
void ActivarCopiaAutomatica(std::filesystem::path raiz, Unidad unidad);

// The texts below and the messages of Resultado are in the launcher's language (nfsmw_textos_uwp.h).
// Where the copy is, for the list: "consola", "USB <name>".
std::string Donde(const Copia& copia);
// "12 KB", "1,4 MB".
std::string Tamano(uint64_t bytes);
// "08/12/2026 00:35" in local time.
std::string Fecha(int64_t unix);

}  // namespace nfsmw::partidas
