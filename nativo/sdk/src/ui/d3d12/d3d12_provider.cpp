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

#include <cstdlib>
#include <string>
#include <atomic>
#include <algorithm>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/math.h>
#include <rex/ui/d3d12/d3d12_immediate_drawer.h>
#include <rex/ui/d3d12/d3d12_presenter.h>
#include <rex/ui/d3d12/d3d12_provider.h>

#include <malloc.h>

#if REX_PLATFORM_UWP
// PARCHE LOCAL - UWP: an app cannot LoadLibrary the system DLLs (d3d12.lib and dxgi.lib are imported instead,
// D3D12Provider::Initialize), and its own DLLs (dxcompiler.dll) come from the package through
// LoadPackagedLibrary.
#define REX_CARGAR_DLL(nombre) LoadPackagedLibrary(nombre, 0)
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#else
#define REX_CARGAR_DLL(nombre) LoadLibraryW(nombre)
#endif

REXCVAR_DEFINE_BOOL(d3d12_debug, false, "UI/D3D12", "Enable Direct3D 12 and DXGI debug layer")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

// PARCHE LOCAL - DRED without the debug layer: on the Xbox the device was lost with nothing in the log.
REXCVAR_DEFINE_BOOL(d3d12_dred, REX_PLATFORM_UWP ? true : false, "UI/D3D12",
                    "DRED (breadcrumbs and page fault of the GPU) to explain a device removal in the log")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REXCVAR_DEFINE_BOOL(d3d12_break_on_error, false, "UI/D3D12",
                    "Break on Direct3D 12 validation errors");

REXCVAR_DEFINE_BOOL(d3d12_break_on_warning, false, "UI/D3D12",
                    "Break on Direct3D 12 validation warnings");

REXCVAR_DEFINE_INT32(d3d12_adapter, -1, "UI/D3D12",
                     "Index of the DXGI adapter to use (-1 for any physical, -2 for WARP)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REXCVAR_DEFINE_INT32(d3d12_queue_priority, 1, "UI/D3D12",
                     "Graphics command queue priority (0=normal, 1=high, 2=realtime)")
    .range(0, 2);

namespace rex::ui::d3d12 {

bool D3D12Provider::IsD3D12APIAvailable() {
#if REX_PLATFORM_UWP
  return true;  // PARCHE LOCAL - UWP: imported (D3D12CreateDevice says whether there is a device)
#endif
  HMODULE library_d3d12 = LoadLibraryW(L"D3D12.dll");
  if (!library_d3d12) {
    return false;
  }
  FreeLibrary(library_d3d12);
  return true;
}

std::unique_ptr<D3D12Provider> D3D12Provider::Create() {
  std::unique_ptr<D3D12Provider> provider(new D3D12Provider);
  if (!provider->Initialize()) {
    rex::FatalError(
        "Unable to initialize Direct3D 12 graphics subsystem.\n"
        "\n"
        "Ensure that you have the latest drivers for your GPU and it supports "
        "Direct3D 12 with the feature level of at least 11_0.\n"
        "\n"
        "See https://xenia.jp/faq/ for more information and a list of "
        "supported GPUs.");
    return nullptr;
  }
  return provider;
}

D3D12Provider::~D3D12Provider() {
  // PARCHE LOCAL - stop the removal watcher before the device goes.
  if (removal_thread_.joinable()) {
    SetEvent(removal_stop_);
    removal_thread_.join();
  }
  if (removal_fence_ != nullptr) {
    removal_fence_->Release();
  }
  if (removal_event_ != nullptr) {
    CloseHandle(removal_event_);
  }
  if (removal_stop_ != nullptr) {
    CloseHandle(removal_stop_);
  }
  if (graphics_analysis_ != nullptr) {
    graphics_analysis_->Release();
  }
  if (direct_queue_ != nullptr) {
    direct_queue_->Release();
  }
  if (device_ != nullptr) {
    device_->Release();
  }
  if (dxgi_factory_ != nullptr) {
    dxgi_factory_->Release();
  }

  if (REXCVAR_GET(d3d12_debug) && pfn_dxgi_get_debug_interface1_) {
    Microsoft::WRL::ComPtr<IDXGIDebug> dxgi_debug;
    if (SUCCEEDED(pfn_dxgi_get_debug_interface1_(0, IID_PPV_ARGS(&dxgi_debug)))) {
      dxgi_debug->ReportLiveObjects(DXGI_DEBUG_ALL, DXGI_DEBUG_RLO_ALL);
    }
  }

  if (library_dxcompiler_ != nullptr) {
    FreeLibrary(library_dxcompiler_);
  }
  if (library_dxilconv_ != nullptr) {
    FreeLibrary(library_dxilconv_);
  }
  if (library_d3dcompiler_ != nullptr) {
    FreeLibrary(library_d3dcompiler_);
  }
  if (library_d3d12_ != nullptr) {
    FreeLibrary(library_d3d12_);
  }
  if (library_dxgi_ != nullptr) {
    FreeLibrary(library_dxgi_);
  }
}

bool D3D12Provider::EnableIncreaseBasePriorityPrivilege() {
#if REX_PLATFORM_UWP
  return false;  // PARCHE LOCAL - UWP: no process token privileges in an app container
#else
  TOKEN_PRIVILEGES privileges;
  privileges.PrivilegeCount = 1;
  privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
  if (!LookupPrivilegeValue(nullptr, SE_INC_BASE_PRIORITY_NAME, &privileges.Privileges[0].Luid)) {
    return false;
  }
  HANDLE token;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &token)) {
    return false;
  }
  bool enabled =
      AdjustTokenPrivileges(token, FALSE, &privileges, sizeof(privileges), nullptr, nullptr) &&
      GetLastError() != ERROR_NOT_ALL_ASSIGNED;
  CloseHandle(token);
  return enabled;
#endif
}

bool D3D12Provider::Initialize() {
  // Load the core libraries.
#if REX_PLATFORM_UWP
  // PARCHE LOCAL - UWP: imported.
  pfn_create_dxgi_factory2_ = PFNCreateDXGIFactory2(&CreateDXGIFactory2);
  pfn_dxgi_get_debug_interface1_ = PFNDXGIGetDebugInterface1(&DXGIGetDebugInterface1);
  pfn_d3d12_get_debug_interface_ = &D3D12GetDebugInterface;
  pfn_d3d12_create_device_ = &D3D12CreateDevice;
  pfn_d3d12_serialize_root_signature_ = &D3D12SerializeRootSignature;
  bool libraries_loaded = true;
#else
  library_dxgi_ = LoadLibraryW(L"dxgi.dll");
  library_d3d12_ = LoadLibraryW(L"D3D12.dll");
  if (!library_dxgi_ || !library_d3d12_) {
    REXLOG_ERROR("Failed to load dxgi.dll or D3D12.dll");
    return false;
  }
  bool libraries_loaded = true;
  libraries_loaded &= (pfn_create_dxgi_factory2_ = PFNCreateDXGIFactory2(
                           GetProcAddress(library_dxgi_, "CreateDXGIFactory2"))) != nullptr;
  libraries_loaded &= (pfn_dxgi_get_debug_interface1_ = PFNDXGIGetDebugInterface1(
                           GetProcAddress(library_dxgi_, "DXGIGetDebugInterface1"))) != nullptr;
  libraries_loaded &= (pfn_d3d12_get_debug_interface_ = PFN_D3D12_GET_DEBUG_INTERFACE(
                           GetProcAddress(library_d3d12_, "D3D12GetDebugInterface"))) != nullptr;
  libraries_loaded &= (pfn_d3d12_create_device_ = PFN_D3D12_CREATE_DEVICE(
                           GetProcAddress(library_d3d12_, "D3D12CreateDevice"))) != nullptr;
  libraries_loaded &=
      (pfn_d3d12_serialize_root_signature_ = PFN_D3D12_SERIALIZE_ROOT_SIGNATURE(
           GetProcAddress(library_d3d12_, "D3D12SerializeRootSignature"))) != nullptr;
#endif
  if (!libraries_loaded) {
    REXLOG_ERROR("Failed to get DXGI or Direct3D 12 functions");
    return false;
  }

  // Load optional D3DCompiler_47.dll.
  pfn_d3d_disassemble_ = nullptr;
  library_d3dcompiler_ = REX_CARGAR_DLL(L"D3DCompiler_47.dll");
  if (library_d3dcompiler_) {
    pfn_d3d_disassemble_ = pD3DDisassemble(GetProcAddress(library_d3dcompiler_, "D3DDisassemble"));
    if (pfn_d3d_disassemble_ == nullptr) {
      REXLOG_DEBUG(
          "Failed to get D3DDisassemble from D3DCompiler_47.dll, DXBC "
          "disassembly for debugging will be unavailable");
    }
  } else {
    REXLOG_DEBUG(
        "Failed to load D3DCompiler_47.dll, DXBC disassembly for debugging "
        "will be unavailable");
  }

  // Load optional dxilconv.dll.
  pfn_dxilconv_dxc_create_instance_ = nullptr;
  library_dxilconv_ = REX_CARGAR_DLL(L"dxilconv.dll");
  if (library_dxilconv_) {
    pfn_dxilconv_dxc_create_instance_ =
        DxcCreateInstanceProc(GetProcAddress(library_dxilconv_, "DxcCreateInstance"));
    if (pfn_dxilconv_dxc_create_instance_ == nullptr) {
      REXLOG_DEBUG(
          "Failed to get DxcCreateInstance from dxilconv.dll, converted DXIL "
          "disassembly for debugging will be unavailable");
    }
  } else {
    REXLOG_DEBUG(
        "Failed to load dxilconv.dll, converted DXIL disassembly for debugging "
        "will be unavailable - DXIL may be unsupported by your OS version");
  }

#if REX_PLATFORM_UWP
  // PARCHE LOCAL - UWP: dxcompiler.dll signs DXIL through dxil.dll, opened with its own LoadLibraryW, which in an
  // app may not look in the package (Xbox: unsigned DXIL, every pipeline refused). Loaded from the package
  // first, that call finds the module already loaded. Never unloaded.
  if (HMODULE dxil = LoadPackagedLibrary(L"dxil.dll", 0)) {
    REXLOG_INFO("D3D12 UWP: dxil.dll cargada del paquete (firma del DXIL)");
  } else {
    REXLOG_ERROR("D3D12 UWP: no se pudo cargar dxil.dll del paquete (error {}): el DXIL saldra sin firmar",
                 uint32_t(GetLastError()));
  }
#endif
  // Load optional dxcompiler.dll.
  pfn_dxcompiler_dxc_create_instance_ = nullptr;
  library_dxcompiler_ = REX_CARGAR_DLL(L"dxcompiler.dll");
  if (library_dxcompiler_) {
    pfn_dxcompiler_dxc_create_instance_ =
        DxcCreateInstanceProc(GetProcAddress(library_dxcompiler_, "DxcCreateInstance"));
    if (pfn_dxcompiler_dxc_create_instance_ == nullptr) {
      REXLOG_DEBUG(
          "Failed to get DxcCreateInstance from dxcompiler.dll, converted DXIL "
          "disassembly for debugging will be unavailable");
    }
  } else {
    REXLOG_DEBUG(
        "Failed to load dxcompiler.dll, converted DXIL disassembly for "
        "debugging will be unavailable - if needed, download the DirectX "
        "Shader Compiler from "
        "https://github.com/microsoft/DirectXShaderCompiler/releases and place "
        "the DLL in the Xenia directory");
  }

  // Configure the DXGI debug info queue.
  if (REXCVAR_GET(d3d12_break_on_error) || REXCVAR_GET(d3d12_break_on_warning)) {
    IDXGIInfoQueue* dxgi_info_queue;
    if (SUCCEEDED(pfn_dxgi_get_debug_interface1_(0, IID_PPV_ARGS(&dxgi_info_queue)))) {
      if (REXCVAR_GET(d3d12_break_on_error)) {
        dxgi_info_queue->SetBreakOnSeverity(DXGI_DEBUG_ALL,
                                            DXGI_INFO_QUEUE_MESSAGE_SEVERITY_CORRUPTION, TRUE);
        dxgi_info_queue->SetBreakOnSeverity(DXGI_DEBUG_ALL, DXGI_INFO_QUEUE_MESSAGE_SEVERITY_ERROR,
                                            TRUE);
      }
      if (REXCVAR_GET(d3d12_break_on_warning)) {
        dxgi_info_queue->SetBreakOnSeverity(DXGI_DEBUG_ALL,
                                            DXGI_INFO_QUEUE_MESSAGE_SEVERITY_WARNING, TRUE);
      }
      dxgi_info_queue->Release();
    }
  }

  // Enable the debug layer.
  bool debug = REXCVAR_GET(d3d12_debug);
  if (debug) {
    ID3D12Debug* debug_interface;
    if (SUCCEEDED(pfn_d3d12_get_debug_interface_(IID_PPV_ARGS(&debug_interface)))) {
      debug_interface->EnableDebugLayer();
      debug_interface->Release();
    } else {
      REXLOG_WARN("Failed to enable the Direct3D 12 debug layer");
      debug = false;
    }
  }
  // PARCHE LOCAL - DRED also without the debug layer (d3d12_dred).
  if (REXCVAR_GET(d3d12_debug) || REXCVAR_GET(d3d12_dred)) {
    // Enable DRED (Device Removed Extended Data) for diagnosing GPU crashes.
    {
      Microsoft::WRL::ComPtr<ID3D12DeviceRemovedExtendedDataSettings> dred_settings;
      if (SUCCEEDED(pfn_d3d12_get_debug_interface_(IID_PPV_ARGS(&dred_settings)))) {
        dred_settings->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
        dred_settings->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
        REXLOG_INFO("DRED (Device Removed Extended Data) enabled");
      } else {
        REXLOG_WARN(
            "Failed to enable DRED - device removal diagnostics will be "
            "limited");
      }
    }
  }
  // Create the DXGI factory.
  IDXGIFactory2* dxgi_factory;
  if (FAILED(pfn_create_dxgi_factory2_(debug ? DXGI_CREATE_FACTORY_DEBUG : 0,
                                       IID_PPV_ARGS(&dxgi_factory)))) {
    REXLOG_ERROR("Failed to create a DXGI factory");
    return false;
  }

  // Choose the adapter.
  uint32_t adapter_index = 0;
  IDXGIAdapter1* adapter = nullptr;
  while (dxgi_factory->EnumAdapters1(adapter_index, &adapter) == S_OK) {
    DXGI_ADAPTER_DESC1 adapter_desc;
    if (SUCCEEDED(adapter->GetDesc1(&adapter_desc))) {
      if (SUCCEEDED(pfn_d3d12_create_device_(adapter, D3D_FEATURE_LEVEL_11_0, _uuidof(ID3D12Device),
                                             nullptr))) {
        if (REXCVAR_GET(d3d12_adapter) >= 0) {
          if (adapter_index == REXCVAR_GET(d3d12_adapter)) {
            break;
          }
        } else if (REXCVAR_GET(d3d12_adapter) == -2) {
          if (adapter_desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) {
            break;
          }
        } else {
          if (!(adapter_desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
            break;
          }
        }
      }
    }
    adapter->Release();
    adapter = nullptr;
    ++adapter_index;
  }
#if REX_PLATFORM_UWP
  // PARCHE LOCAL - UWP: on the Xbox One the same package found "SraKmd" once and no adapter at all the
  // next time (perhaps app vs game mode). Every adapter and the reason it was turned down go to the log;
  // then the default adapter (D3D12CreateDevice with no adapter), a software one as a last resort, and
  // retries for 3 s in case the console has not handed the GPU to the app yet while it starts.
  if (adapter == nullptr) {
    auto buscar = [&](bool registrar) -> IDXGIAdapter1* {
      IDXGIAdapter1* software = nullptr;
      IDXGIAdapter1* candidato = nullptr;
      UINT i = 0;
      HRESULT hr_enum;
      while ((hr_enum = dxgi_factory->EnumAdapters1(i, &candidato)) == S_OK) {
        DXGI_ADAPTER_DESC1 d = {};
        candidato->GetDesc1(&d);
        const HRESULT hr = pfn_d3d12_create_device_(candidato, D3D_FEATURE_LEVEL_11_0,
                                                    _uuidof(ID3D12Device), nullptr);
        if (registrar) {
          char nombre[128] = {};
          WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, nombre, sizeof(nombre) - 1, nullptr, nullptr);
          REXLOG_INFO("D3D12 UWP: adaptador {} '{}' vendor 0x{:04X} device 0x{:04X} flags 0x{:X} memoria {} MB: "
                      "D3D12CreateDevice 11_0 -> {:08X}",
                      i, nombre, d.VendorId, d.DeviceId, d.Flags, d.DedicatedVideoMemory >> 20, uint32_t(hr));
        }
        if (SUCCEEDED(hr)) {
          if (!(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
            if (software) {
              software->Release();
            }
            return candidato;
          }
          if (!software) {
            software = candidato;
            candidato = nullptr;
          }
        }
        if (candidato) {
          candidato->Release();
          candidato = nullptr;
        }
        ++i;
      }
      if (registrar) {
        REXLOG_INFO("D3D12 UWP: {} adaptador(es) DXGI (EnumAdapters1 termino con {:08X})", i, uint32_t(hr_enum));
      }
      // The default adapter, which D3D12 picks itself.
      ID3D12Device* prueba = nullptr;
      const HRESULT hr_defecto =
          pfn_d3d12_create_device_(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&prueba));
      if (registrar) {
        REXLOG_INFO("D3D12 UWP: D3D12CreateDevice sin adaptador -> {:08X}", uint32_t(hr_defecto));
      }
      if (SUCCEEDED(hr_defecto) && prueba) {
        const LUID luid = prueba->GetAdapterLuid();
        prueba->Release();
        IDXGIFactory4* factory4 = nullptr;
        if (SUCCEEDED(dxgi_factory->QueryInterface(IID_PPV_ARGS(&factory4)))) {
          IDXGIAdapter1* por_luid = nullptr;
          const HRESULT hr_luid = factory4->EnumAdapterByLuid(luid, IID_PPV_ARGS(&por_luid));
          factory4->Release();
          if (SUCCEEDED(hr_luid) && por_luid) {
            if (software) {
              software->Release();
            }
            return por_luid;
          }
          if (registrar) {
            REXLOG_INFO("D3D12 UWP: EnumAdapterByLuid -> {:08X}", uint32_t(hr_luid));
          }
        }
      }
      // A software adapter is not used: the game would crawl and hide the real cause.
      if (software) {
        software->Release();
      }
      return nullptr;
    };
    for (int intento = 0; intento < 7 && !adapter; ++intento) {
      if (intento) {
        Sleep(500);
      }
      adapter = buscar(intento == 0 || intento == 6);
    }
    if (!adapter) {
      // What the Xbox gave when the app was left as "App" after an update (seen 2026-12-07).
      REXLOG_ERROR(
          "D3D12 UWP: sin GPU por hardware. En la Xbox: Dev Home, la app, boton Menu, View details, "
          "App type = Game (se vuelve a poner en App al instalar una version nueva)");
    }
  }
#endif
  if (adapter == nullptr) {
    REXLOG_ERROR(
        "Failed to get an adapter supporting Direct3D 12 with the feature "
        "level of at least 11_0");
    dxgi_factory->Release();
    return false;
  }
  DXGI_ADAPTER_DESC adapter_desc;
  if (FAILED(adapter->GetDesc(&adapter_desc))) {
    REXLOG_ERROR("Failed to get the DXGI adapter description");
    adapter->Release();
    dxgi_factory->Release();
    return false;
  }
  adapter_vendor_id_ = GpuVendorID(adapter_desc.VendorId);
  int adapter_name_mb_size =
      WideCharToMultiByte(CP_UTF8, 0, adapter_desc.Description, -1, nullptr, 0, nullptr, nullptr);
  if (adapter_name_mb_size != 0) {
    char* adapter_name_mb = reinterpret_cast<char*>(alloca(adapter_name_mb_size));
    if (WideCharToMultiByte(CP_UTF8, 0, adapter_desc.Description, -1, adapter_name_mb,
                            adapter_name_mb_size, nullptr, nullptr) != 0) {
      REXGPU_INFO("DXGI adapter: {} (vendor 0x{:04X}, device 0x{:04X})", adapter_name_mb,
                  adapter_desc.VendorId, adapter_desc.DeviceId);
    }
  }

  // Create the Direct3D 12 device.
  ID3D12Device* device;
  if (FAILED(pfn_d3d12_create_device_(adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) {
    REXLOG_ERROR("Failed to create a Direct3D 12 feature level 11_0 device");
    adapter->Release();
    dxgi_factory->Release();
    return false;
  }
  adapter->Release();

  // Configure the Direct3D 12 debug info queue.
  ID3D12InfoQueue* d3d12_info_queue;
  if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&d3d12_info_queue)))) {
    D3D12_MESSAGE_SEVERITY d3d12_info_queue_denied_severities[] = {
        D3D12_MESSAGE_SEVERITY_INFO,
    };
    D3D12_MESSAGE_ID d3d12_info_queue_denied_messages[] = {
        // Xbox 360 vertex fetch is explicit in shaders.
        D3D12_MESSAGE_ID_CREATEINPUTLAYOUT_EMPTY_LAYOUT,
        // Bug in the debug layer (fixed in some version of Windows) - gaps in
        // render target bindings must be represented with a fully typed RTV
        // descriptor and DXGI_FORMAT_UNKNOWN in the pipeline state, but older
        // debug layer versions give a format mismatch error in this case.
        D3D12_MESSAGE_ID_RENDER_TARGET_FORMAT_MISMATCH_PIPELINE_STATE,
        // Render targets and shader exports don't have to match on the Xbox
        // 360.
        D3D12_MESSAGE_ID_CREATEGRAPHICSPIPELINESTATE_RENDERTARGETVIEW_NOT_SET,
        // Arbitrary scissor can be specified by the guest, also it can be
        // explicitly used to disable drawing.
        D3D12_MESSAGE_ID_DRAW_EMPTY_SCISSOR_RECTANGLE,
        // Arbitrary clear values can be specified by the guest.
        D3D12_MESSAGE_ID_CLEARRENDERTARGETVIEW_MISMATCHINGCLEARVALUE,
        D3D12_MESSAGE_ID_CLEARDEPTHSTENCILVIEW_MISMATCHINGCLEARVALUE,
    };
    D3D12_INFO_QUEUE_FILTER d3d12_info_queue_filter = {};
    d3d12_info_queue_filter.DenyList.NumSeverities =
        UINT(rex::countof(d3d12_info_queue_denied_severities));
    d3d12_info_queue_filter.DenyList.pSeverityList = d3d12_info_queue_denied_severities;
    d3d12_info_queue_filter.DenyList.NumIDs = UINT(rex::countof(d3d12_info_queue_denied_messages));
    d3d12_info_queue_filter.DenyList.pIDList = d3d12_info_queue_denied_messages;
    d3d12_info_queue->PushStorageFilter(&d3d12_info_queue_filter);
    if (REXCVAR_GET(d3d12_break_on_error)) {
      d3d12_info_queue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, TRUE);
      d3d12_info_queue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, TRUE);
    }
    if (REXCVAR_GET(d3d12_break_on_warning)) {
      d3d12_info_queue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_WARNING, TRUE);
    }
    d3d12_info_queue->Release();
  }

  // Create the command queue for graphics.
  D3D12_COMMAND_QUEUE_DESC queue_desc;
  queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
  if (REXCVAR_GET(d3d12_queue_priority) >= 2) {
    queue_desc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_GLOBAL_REALTIME;
    if (!EnableIncreaseBasePriorityPrivilege()) {
      REXLOG_WARN(
          "Failed to enable SeIncreaseBasePriorityPrivilege for global "
          "realtime Direct3D 12 command queue priority, falling back to high "
          "priority, try launching Xenia as administrator");
      queue_desc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_HIGH;
    }
  } else if (REXCVAR_GET(d3d12_queue_priority) >= 1) {
    queue_desc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_HIGH;
  } else {
    queue_desc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
  }
  queue_desc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
  queue_desc.NodeMask = 0;
  ID3D12CommandQueue* direct_queue;
  if (FAILED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&direct_queue)))) {
    bool queue_created = false;
    if (queue_desc.Priority == D3D12_COMMAND_QUEUE_PRIORITY_GLOBAL_REALTIME) {
      REXLOG_WARN(
          "Failed to create a Direct3D 12 direct command queue with global "
          "realtime priority, falling back to high priority, try launching "
          "Xenia as administrator");
      queue_desc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_HIGH;
      queue_created =
          SUCCEEDED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&direct_queue)));
    }
    if (!queue_created) {
      REXLOG_ERROR("Failed to create a Direct3D 12 direct command queue");
      device->Release();
      dxgi_factory->Release();
      return false;
    }
  }

  direct_queue->SetName(L"directa");  // PARCHE LOCAL - name in the DRED breadcrumbs

  dxgi_factory_ = dxgi_factory;
  device_ = device;
  direct_queue_ = direct_queue;

  // Get descriptor sizes for each type.
  for (uint32_t i = 0; i < D3D12_DESCRIPTOR_HEAP_TYPE_NUM_TYPES; ++i) {
    descriptor_sizes_[i] = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE(i));
  }

  // Check if optional features are supported.
  // D3D12_HEAP_FLAG_CREATE_NOT_ZEROED requires Windows 10 2004 (indicated by
  // the availability of ID3D12Device8 or D3D12_FEATURE_D3D12_OPTIONS7).
  heap_flag_create_not_zeroed_ = D3D12_HEAP_FLAG_NONE;
  D3D12_FEATURE_DATA_D3D12_OPTIONS7 options7;
  if (SUCCEEDED(
          device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS7, &options7, sizeof(options7)))) {
    heap_flag_create_not_zeroed_ = D3D12_HEAP_FLAG_CREATE_NOT_ZEROED;
  }
  ps_specified_stencil_reference_supported_ = false;
  rasterizer_ordered_views_supported_ = false;
  resource_binding_tier_ = D3D12_RESOURCE_BINDING_TIER_1;
  tiled_resources_tier_ = D3D12_TILED_RESOURCES_TIER_NOT_SUPPORTED;
  unaligned_block_textures_supported_ = false;
  D3D12_FEATURE_DATA_D3D12_OPTIONS options;
  if (SUCCEEDED(
          device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options)))) {
    ps_specified_stencil_reference_supported_ = bool(options.PSSpecifiedStencilRefSupported);
    rasterizer_ordered_views_supported_ = bool(options.ROVsSupported);
    resource_binding_tier_ = options.ResourceBindingTier;
    tiled_resources_tier_ = options.TiledResourcesTier;
  }
  programmable_sample_positions_tier_ = D3D12_PROGRAMMABLE_SAMPLE_POSITIONS_TIER_NOT_SUPPORTED;
  D3D12_FEATURE_DATA_D3D12_OPTIONS2 options2;
  if (SUCCEEDED(
          device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS2, &options2, sizeof(options2)))) {
    programmable_sample_positions_tier_ = options2.ProgrammableSamplePositionsTier;
  }
  D3D12_FEATURE_DATA_D3D12_OPTIONS8 options8;
  if (SUCCEEDED(
          device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS8, &options8, sizeof(options8)))) {
    unaligned_block_textures_supported_ = bool(options8.UnalignedBlockTexturesSupported);
  }
  virtual_address_bits_per_resource_ = 0;
  D3D12_FEATURE_DATA_GPU_VIRTUAL_ADDRESS_SUPPORT virtual_address_support;
  if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_GPU_VIRTUAL_ADDRESS_SUPPORT,
                                            &virtual_address_support,
                                            sizeof(virtual_address_support)))) {
    virtual_address_bits_per_resource_ =
        virtual_address_support.MaxGPUVirtualAddressBitsPerResource;
  }
  REXGPU_INFO(
      "Direct3D 12 device and OS features:\n"
      "* Max GPU virtual address bits per resource: {}\n"
      "* Non-zeroed heap creation: {}\n"
      "* Pixel-shader-specified stencil reference: {}\n"
      "* Programmable sample positions: tier {}\n"
      "* Rasterizer-ordered views: {}\n"
      "* Resource binding: tier {}\n"
      "* Tiled resources: tier {}\n"
      "* Unaligned block-compressed textures: {}",
      virtual_address_bits_per_resource_,
      (heap_flag_create_not_zeroed_ & D3D12_HEAP_FLAG_CREATE_NOT_ZEROED) ? "yes" : "no",
      ps_specified_stencil_reference_supported_ ? "yes" : "no",
      uint32_t(programmable_sample_positions_tier_),
      rasterizer_ordered_views_supported_ ? "yes" : "no", uint32_t(resource_binding_tier_),
      uint32_t(tiled_resources_tier_), unaligned_block_textures_supported_ ? "yes" : "no");

  // Get the graphics analysis interface, will silently fail if PIX is not
  // attached.
  pfn_dxgi_get_debug_interface1_(0, IID_PPV_ARGS(&graphics_analysis_));

  // PARCHE LOCAL - what the driver accepts, for the console (DXIL needs SM 6.0).
  {
    D3D12_FEATURE_DATA_SHADER_MODEL shader_model = {D3D_SHADER_MODEL_6_6};
    while (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &shader_model, sizeof(shader_model))) &&
           shader_model.HighestShaderModel > D3D_SHADER_MODEL_5_1) {
      shader_model.HighestShaderModel = D3D_SHADER_MODEL(shader_model.HighestShaderModel - 1);
    }
    D3D12_FEATURE_DATA_ROOT_SIGNATURE root_signature = {D3D_ROOT_SIGNATURE_VERSION_1_1};
    if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_ROOT_SIGNATURE, &root_signature, sizeof(root_signature)))) {
      root_signature.HighestVersion = D3D_ROOT_SIGNATURE_VERSION_1_0;
    }
    REXLOG_INFO("D3D12: shader model {}.{} como mucho, firma raiz {}", (shader_model.HighestShaderModel >> 4) & 0xF,
                shader_model.HighestShaderModel & 0xF,
                root_signature.HighestVersion == D3D_ROOT_SIGNATURE_VERSION_1_1 ? "1.1" : "1.0");
  }

  StartRemovalWatcher();  // PARCHE LOCAL

  return true;
}

// PARCHE LOCAL - see the header.
void D3D12Provider::StartRemovalWatcher() {
  removal_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  removal_stop_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!removal_event_ || !removal_stop_ ||
      FAILED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&removal_fence_))) ||
      FAILED(removal_fence_->SetEventOnCompletion(UINT64_MAX, removal_event_))) {
    REXLOG_WARN("D3D12: no device removal watcher");
    return;
  }
  removal_thread_ = std::thread([this]() {
    const HANDLE events[2] = {removal_stop_, removal_event_};
    if (WaitForMultipleObjectsEx(2, events, FALSE, INFINITE, FALSE) == WAIT_OBJECT_0 + 1) {
      ReportDeviceRemoved("aviso del sistema, en el momento");
    }
  });
}

std::unique_ptr<Presenter> D3D12Provider::CreatePresenter(
    Presenter::HostGpuLossCallback host_gpu_loss_callback) {
  return D3D12Presenter::Create(host_gpu_loss_callback, *this);
}

std::unique_ptr<ImmediateDrawer> D3D12Provider::CreateImmediateDrawer() {
  return D3D12ImmediateDrawer::Create(*this);
}


// PARCHE LOCAL - Device removal in the log (see the header).
namespace {

const char* DeviceRemovedReasonName(HRESULT reason) {
  switch (reason) {
    case DXGI_ERROR_DEVICE_HUNG:
      return "DEVICE_HUNG (the GPU took too long: TDR)";
    case DXGI_ERROR_DEVICE_REMOVED:
      return "DEVICE_REMOVED (removed by the system or the driver)";
    case DXGI_ERROR_DEVICE_RESET:
      return "DEVICE_RESET (bad GPU command)";
    case DXGI_ERROR_DRIVER_INTERNAL_ERROR:
      return "DRIVER_INTERNAL_ERROR";
    case DXGI_ERROR_INVALID_CALL:
      return "INVALID_CALL (bad API use)";
    case E_OUTOFMEMORY:
      return "E_OUTOFMEMORY (out of video memory)";
    default:
      return "unknown";
  }
}

std::string WideName(const wchar_t* name) {
  std::string result;
  if (name) {
    for (; *name; ++name) {
      result.push_back(*name < 128 ? char(*name) : '?');
    }
  }
  return result;
}

const char* DredOpName(D3D12_AUTO_BREADCRUMB_OP op) {
  switch (op) {
    case D3D12_AUTO_BREADCRUMB_OP_SETMARKER: return "SetMarker";
    case D3D12_AUTO_BREADCRUMB_OP_BEGINEVENT: return "BeginEvent";
    case D3D12_AUTO_BREADCRUMB_OP_ENDEVENT: return "EndEvent";
    case D3D12_AUTO_BREADCRUMB_OP_DRAWINSTANCED: return "DrawInstanced";
    case D3D12_AUTO_BREADCRUMB_OP_DRAWINDEXEDINSTANCED: return "DrawIndexedInstanced";
    case D3D12_AUTO_BREADCRUMB_OP_EXECUTEINDIRECT: return "ExecuteIndirect";
    case D3D12_AUTO_BREADCRUMB_OP_DISPATCH: return "Dispatch";
    case D3D12_AUTO_BREADCRUMB_OP_COPYBUFFERREGION: return "CopyBufferRegion";
    case D3D12_AUTO_BREADCRUMB_OP_COPYTEXTUREREGION: return "CopyTextureRegion";
    case D3D12_AUTO_BREADCRUMB_OP_COPYRESOURCE: return "CopyResource";
    case D3D12_AUTO_BREADCRUMB_OP_COPYTILES: return "CopyTiles";
    case D3D12_AUTO_BREADCRUMB_OP_RESOLVESUBRESOURCE: return "ResolveSubresource";
    case D3D12_AUTO_BREADCRUMB_OP_CLEARRENDERTARGETVIEW: return "ClearRenderTargetView";
    case D3D12_AUTO_BREADCRUMB_OP_CLEARUNORDEREDACCESSVIEW: return "ClearUnorderedAccessView";
    case D3D12_AUTO_BREADCRUMB_OP_CLEARDEPTHSTENCILVIEW: return "ClearDepthStencilView";
    case D3D12_AUTO_BREADCRUMB_OP_RESOURCEBARRIER: return "ResourceBarrier";
    case D3D12_AUTO_BREADCRUMB_OP_EXECUTEBUNDLE: return "ExecuteBundle";
    case D3D12_AUTO_BREADCRUMB_OP_PRESENT: return "Present";
    case D3D12_AUTO_BREADCRUMB_OP_RESOLVEQUERYDATA: return "ResolveQueryData";
    case D3D12_AUTO_BREADCRUMB_OP_BEGINSUBMISSION: return "BeginSubmission";
    case D3D12_AUTO_BREADCRUMB_OP_ENDSUBMISSION: return "EndSubmission";
    default: return nullptr;
  }
}

void LogDredAllocations(const char* kind, const D3D12_DRED_ALLOCATION_NODE* node) {
  for (int i = 0; node && i < 8; node = node->pNext, ++i) {
    REXLOG_ERROR("D3D12 removed:   {} allocation '{}' (type {})", kind, WideName(node->ObjectNameW),
                 int(node->AllocationType));
  }
}

}  // namespace

bool D3D12Provider::ReportDeviceRemoved(const char* where) const {
  if (!device_) {
    return false;
  }
  const HRESULT reason = device_->GetDeviceRemovedReason();
  if (reason == S_OK) {
    return false;
  }
  static std::atomic<bool> reported{false};
  if (reported.exchange(true)) {
    return true;
  }
  REXLOG_ERROR("D3D12 removed (seen at {}): {:#010x} {}", where ? where : "?", uint32_t(reason),
               DeviceRemovedReasonName(reason));
  Microsoft::WRL::ComPtr<ID3D12DeviceRemovedExtendedData> dred;
  if (FAILED(device_->QueryInterface(IID_PPV_ARGS(&dred)))) {
    REXLOG_ERROR("D3D12 removed: no DRED on this system");
    return true;
  }
  D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT breadcrumbs = {};
  const HRESULT breadcrumbs_result = dred->GetAutoBreadcrumbsOutput(&breadcrumbs);
  if (FAILED(breadcrumbs_result)) {
    REXLOG_ERROR("D3D12 removed: no breadcrumbs ({:#x}; d3d12_dred off?)", uint32_t(breadcrumbs_result));
  } else {
    int lists = 0;
    for (const D3D12_AUTO_BREADCRUMB_NODE* node = breadcrumbs.pHeadAutoBreadcrumbNode; node && lists < 16;
         node = node->pNext) {
      if (!node->pLastBreadcrumbValue || !node->pCommandHistory) {
        continue;
      }
      const uint32_t done = *node->pLastBreadcrumbValue;
      if (done >= node->BreadcrumbCount) {
        continue;  // Finished: not the one that broke.
      }
      ++lists;
      REXLOG_ERROR("D3D12 removed: list '{}' on queue '{}' stopped after {} of {} ops",
                   WideName(node->pCommandListDebugNameW), WideName(node->pCommandQueueDebugNameW), done,
                   node->BreadcrumbCount);
      const uint32_t first = done > 4 ? done - 4 : 0;
      const uint32_t last = std::min(done + 2, node->BreadcrumbCount);
      for (uint32_t i = first; i < last; ++i) {
        const char* name = DredOpName(node->pCommandHistory[i]);
        REXLOG_ERROR("D3D12 removed:   [{}] {}{}", i,
                     name ? std::string(name) : fmt::format("op {}", int(node->pCommandHistory[i])),
                     i == done ? "  <-- here" : "");
      }
    }
    if (!lists) {
      REXLOG_ERROR("D3D12 removed: every recorded list had finished (the GPU did not stop inside one)");
    }
  }
  D3D12_DRED_PAGE_FAULT_OUTPUT page_fault = {};
  if (SUCCEEDED(dred->GetPageFaultAllocationOutput(&page_fault))) {
    if (page_fault.PageFaultVA) {
      REXLOG_ERROR("D3D12 removed: page fault at GPU VA {:#018x}", uint64_t(page_fault.PageFaultVA));
      LogDredAllocations("existing", page_fault.pHeadExistingAllocationNode);
      LogDredAllocations("recently freed", page_fault.pHeadRecentFreedAllocationNode);
    } else {
      REXLOG_ERROR("D3D12 removed: no page fault");
    }
  }
  return true;
}

}  // namespace rex::ui::d3d12
