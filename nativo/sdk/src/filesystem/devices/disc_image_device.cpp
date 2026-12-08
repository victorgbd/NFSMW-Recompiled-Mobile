/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2020 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 *
 * @modified    Tom Clay, 2026 - Adapted for ReXGlue runtime
 */

#include <rex/filesystem/devices/disc_image_device.h>
#include <rex/filesystem/devices/disc_image_entry.h>

#include <rex/literals.h>
#include <rex/logging.h>
#include <rex/math.h>
#include <rex/memory.h>

#if REX_PLATFORM_IOS
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <vector>
#elif REX_PLATFORM_UWP
#include <algorithm>
#include <vector>

#include <windows.h>

#include <rex/filesystem.h>  // OpenUwpFile
#endif

namespace rex::filesystem {

using namespace rex::literals;

const size_t kXESectorSize = 2_KiB;

DiscImageDevice::DiscImageDevice(const std::string_view mount_path,
                                 const std::filesystem::path& host_path)
    : Device(mount_path), name_("GDFX"), host_path_(host_path) {}

#if REX_DISC_IMAGE_READS
DiscImageDevice::~DiscImageDevice() {
#if REX_PLATFORM_IOS
  if (file_descriptor_ >= 0) {
    close(file_descriptor_);
  }
#else
  if (file_handle_) {
    CloseHandle(HANDLE(file_handle_));
  }
#endif
}

// PARCHE LOCAL - iOS
//
// Without the extended-virtual-addressing entitlement (a free Apple ID cannot get it), iOS gives an
// app a few GB of address space, and the guest memory reservation already takes 4.5 of them: a 7-8 GB
// image does not fit mapped. It is read with pread instead: the folder tables when mounting, and each
// file when the game reads it (DiscImageFile::ReadSync). DiscImageEntry::can_map() is false, so the
// xex loader reads default.xex into a buffer.
//
// PARCHE LOCAL - UWP: the same on the Xbox One, which refused to map the 7.3 GB image of a USB drive
// ("Disc image could not be mapped", the PC did map it). ReadFile on the handle OpenUwpFile gives.
bool DiscImageDevice::ReadAt(size_t offset, void* buffer, size_t length) const {
  auto* destino = static_cast<uint8_t*>(buffer);
#if REX_PLATFORM_UWP
  // PARCHE LOCAL - UWP: positional reads (OVERLAPPED offset), safe from several threads at once.
  while (length) {
    OVERLAPPED donde = {};
    donde.Offset = DWORD(offset);
    donde.OffsetHigh = DWORD(uint64_t(offset) >> 32);
    const DWORD pedir = DWORD(std::min<size_t>(length, 64u << 20));
    DWORD leidos = 0;
    if (!ReadFile(HANDLE(file_handle_), destino, pedir, &leidos, &donde) || leidos == 0) {
      return false;
    }
    destino += leidos;
    offset += leidos;
    length -= leidos;
  }
  return true;
#else
  while (length) {
    const ssize_t leidos = pread(file_descriptor_, destino, length, off_t(offset));
    if (leidos < 0 && errno == EINTR) {
      continue;
    }
    if (leidos <= 0) {
      return false;
    }
    destino += leidos;
    offset += size_t(leidos);
    length -= size_t(leidos);
  }
  return true;
#endif
}

bool DiscImageDevice::Initialize() {
#if REX_PLATFORM_IOS
  file_descriptor_ = open(host_path_.c_str(), O_RDONLY);
  if (file_descriptor_ < 0) {
    REXFS_ERROR("Disc image could not be opened ({})", errno);
    return false;
  }
  struct stat datos;
  if (fstat(file_descriptor_, &datos) != 0) {
    REXFS_ERROR("Disc image size unknown ({})", errno);
    return false;
  }
  host_size_ = size_t(datos.st_size);
#else
  // The same way the launcher checked it: through the broker, or the StorageFile it registered.
  file_handle_ = rex::filesystem::OpenUwpFile(host_path_, GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING);
  if (file_handle_ == INVALID_HANDLE_VALUE) {
    file_handle_ = nullptr;
    REXFS_ERROR("Disc image could not be opened ({})", GetLastError());
    return false;
  }
  LARGE_INTEGER tamano = {};
  if (!GetFileSizeEx(HANDLE(file_handle_), &tamano)) {
    REXFS_ERROR("Disc image size unknown ({})", GetLastError());
    return false;
  }
  host_size_ = size_t(tamano.QuadPart);
  REXFS_INFO("Disc image read from the file, not mapped ({} bytes)", host_size_);
#endif

  ParseState state = {};
  state.size = host_size_;
  auto result = Verify(&state);
  if (result != Error::kSuccess) {
    REXFS_ERROR("Failed to verify disc image header: {}", static_cast<int>(result));
    return false;
  }

  std::vector<uint8_t> raiz(rex::round_up(state.root_size, kXESectorSize));
  if (!ReadAt(state.root_offset, raiz.data(), raiz.size())) {
    REXFS_ERROR("Failed to read the GDFX root folder");
    return false;
  }
  result = ReadAllEntries(&state, raiz.data());
  if (result != Error::kSuccess) {
    REXFS_ERROR("Failed to read all GDFX entries: {}", static_cast<int>(result));
    return false;
  }

  return true;
}
#else
DiscImageDevice::~DiscImageDevice() = default;

bool DiscImageDevice::Initialize() {
  mmap_ = memory::MappedMemory::Open(host_path_, memory::MappedMemory::Mode::kRead);
  if (!mmap_) {
    REXFS_ERROR("Disc image could not be mapped");
    return false;
  }

  ParseState state = {};
  state.ptr = mmap_->data();
  state.size = mmap_->size();
  auto result = Verify(&state);
  if (result != Error::kSuccess) {
    REXFS_ERROR("Failed to verify disc image header: {}", static_cast<int>(result));
    return false;
  }

  result = ReadAllEntries(&state, state.ptr + state.root_offset);
  if (result != Error::kSuccess) {
    REXFS_ERROR("Failed to read all GDFX entries: {}", static_cast<int>(result));
    return false;
  }

  return true;
}
#endif  // REX_DISC_IMAGE_READS

void DiscImageDevice::Dump(string::StringBuffer* string_buffer) {
  auto global_lock = global_critical_region_.Acquire();
  string_buffer->AppendFormat(
      "{}: {} files, {} bytes (game_offset={:#x}, root_sector={}, root_size={}, host_size={})\n",
      mount_path(), file_count_, total_file_size_, disc_info_.game_offset, disc_info_.root_sector,
      disc_info_.root_size, disc_info_.host_size);
}

Entry* DiscImageDevice::ResolvePath(const std::string_view path) {
  // The filesystem will have stripped our prefix off already, so the path will
  // be in the form:
  // some\PATH.foo
  REXFS_DEBUG("DiscImageDevice::ResolvePath({})", path);
  return root_entry_->ResolvePath(path);
}

DiscImageDevice::Error DiscImageDevice::Verify(ParseState* state) {
  // Find sector 32 of the game partition - try at a few points.
  // PARCHE LOCAL: + 0x18300000 (XGD3), que la app (IsoXex.java) ya daba por
  // buena; las dos listas tienen que ser la misma.
  static const size_t likely_offsets[] = {
      0x00000000, 0x0000FB20, 0x00020600, 0x02080000, 0x0FD90000, 0x18300000,
  };
  bool magic_found = false;
  for (size_t n = 0; n < rex::countof(likely_offsets); n++) {
    state->game_offset = likely_offsets[n];
    if (VerifyMagic(state, state->game_offset + (32 * kXESectorSize))) {
      magic_found = true;
      break;
    }
  }
  if (!magic_found) {
    // File doesn't have the magic values - likely not a real GDFX source.
    return Error::kErrorFileMismatch;
  }

  // Read sector 32 to get FS state.
  if (state->size < state->game_offset + (32 * kXESectorSize)) {
    return Error::kErrorReadError;
  }
#if REX_DISC_IMAGE_READS
  uint8_t sector_fs[28];
  if (!ReadAt(state->game_offset + (32 * kXESectorSize), sector_fs, sizeof(sector_fs))) {
    return Error::kErrorReadError;
  }
  const uint8_t* fs_ptr = sector_fs;
#else
  uint8_t* fs_ptr = state->ptr + state->game_offset + (32 * kXESectorSize);
#endif
  state->root_sector = memory::load<uint32_t>(fs_ptr + 20);
  state->root_size = memory::load<uint32_t>(fs_ptr + 24);
  state->root_offset = state->game_offset + (state->root_sector * kXESectorSize);
  if (state->root_size < 13 || state->root_size > 32_MiB) {
    return Error::kErrorDamagedFile;
  }

  disc_info_.game_offset = state->game_offset;
  disc_info_.root_sector = state->root_sector;
  disc_info_.root_size = state->root_size;
  disc_info_.host_size = state->size;

  return Error::kSuccess;
}

bool DiscImageDevice::VerifyMagic(ParseState* state, size_t offset) {
  if (offset >= state->size) {
    return false;
  }

  // Simple check to see if the given offset contains the magic value.
#if REX_DISC_IMAGE_READS
  char magia[20];
  return ReadAt(offset, magia, sizeof(magia)) &&
         std::memcmp(magia, "MICROSOFT*XBOX*MEDIA", 20) == 0;
#else
  return std::memcmp(state->ptr + offset, "MICROSOFT*XBOX*MEDIA", 20) == 0;
#endif
}

DiscImageDevice::Error DiscImageDevice::ReadAllEntries(ParseState* state,
                                                       const uint8_t* root_buffer) {
  auto root_entry = new DiscImageEntry(this, nullptr, "", mmap_.get());
  root_entry->attributes_ = kFileAttributeDirectory;
  root_entry_ = std::unique_ptr<Entry>(root_entry);

  if (!ReadEntry(state, root_buffer, 0, root_entry)) {
    return Error::kErrorOutOfMemory;
  }

  return Error::kSuccess;
}

bool DiscImageDevice::ReadEntry(ParseState* state, const uint8_t* buffer, uint16_t entry_ordinal,
                                DiscImageEntry* parent) {
  const uint8_t* p = buffer + (entry_ordinal * 4);

  uint16_t node_l = memory::load<uint16_t>(p + 0);
  uint16_t node_r = memory::load<uint16_t>(p + 2);
  size_t sector = memory::load<uint32_t>(p + 4);
  size_t length = memory::load<uint32_t>(p + 8);
  uint8_t attributes = memory::load<uint8_t>(p + 12);
  uint8_t name_length = memory::load<uint8_t>(p + 13);
  auto name_buffer = reinterpret_cast<const char*>(p + 14);

  if (node_l && !ReadEntry(state, buffer, node_l, parent)) {
    return false;
  }

  auto name = std::string(name_buffer, name_length);

  auto entry = DiscImageEntry::Create(this, parent, name, mmap_.get());
  entry->attributes_ = attributes | kFileAttributeReadOnly;
  entry->size_ = length;
  entry->allocation_size_ = rex::round_up(length, bytes_per_sector());

  // Set to January 1, 1970 (UTC) in 100-nanosecond intervals
  entry->create_timestamp_ = 10000 * 11644473600000LL;
  entry->access_timestamp_ = 10000 * 11644473600000LL;
  entry->write_timestamp_ = 10000 * 11644473600000LL;

  if (attributes & kFileAttributeDirectory) {
    // Folder.
    entry->data_offset_ = 0;
    entry->data_size_ = 0;
    if (length) {
      // Not a leaf - read in children.
      if (state->size < state->game_offset + (sector * kXESectorSize)) {
        // Out of bounds read.
        return false;
      }
      // Read child list.
#if REX_DISC_IMAGE_READS
      // Whole sectors, as they sit in the image: the table ends where its last entry ends.
      std::vector<uint8_t> carpeta(rex::round_up(length, kXESectorSize));
      if (!ReadAt(state->game_offset + (sector * kXESectorSize), carpeta.data(), carpeta.size()) ||
          !ReadEntry(state, carpeta.data(), 0, entry.get())) {
        return false;
      }
#else
      uint8_t* folder_ptr = state->ptr + state->game_offset + (sector * kXESectorSize);
      if (!ReadEntry(state, folder_ptr, 0, entry.get())) {
        return false;
      }
#endif
    }
  } else {
    // File.
    entry->data_offset_ = state->game_offset + (sector * kXESectorSize);
    entry->data_size_ = length;
    ++file_count_;
    total_file_size_ += length;
  }

  // Add to parent.
  parent->children_.emplace_back(std::move(entry));

  // Read next file in the list.
  if (node_r && !ReadEntry(state, buffer, node_r, parent)) {
    return false;
  }

  return true;
}

}  // namespace rex::filesystem
