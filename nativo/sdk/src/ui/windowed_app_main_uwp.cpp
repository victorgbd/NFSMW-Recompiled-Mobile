/**
 * @file        ui/windowed_app_main_uwp.cpp
 * @brief       PARCHE LOCAL - UWP: entry point (CoreApplication and an IFrameworkView) for the Xbox One in
 *              developer mode
 *
 * @license     BSD 3-Clause License
 *              See LICENSE file in the project root for full license text.
 *
 * A UWP app has no command line and can only write to its LocalState folder (the package folder is read-only),
 * so the arguments are built here:
 *   --user_data_root=<LocalState>  --cache_root=<LocalState>\cache  --log_file=<LocalState>\rex.log
 *   --game_data_root=<LocalState>\game_root   (if that folder exists)
 * followed by the lines of <LocalState>\argumentos.txt, one argument per line (blank lines and lines starting
 * with # are skipped), which come last and so win. LocalState can be reached from the Device Portal's file
 * explorer.
 */

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/ui/windowed_app.h>
#include <rex/ui/windowed_app_context_uwp.h>

#include <unknwn.h>
#include <winrt/Windows.ApplicationModel.Activation.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.ViewManagement.h>

namespace {

using namespace winrt::Windows::ApplicationModel;
using namespace winrt::Windows::ApplicationModel::Core;
using namespace winrt::Windows::UI::Core;

std::vector<std::string> BuildArguments() {
  std::vector<std::string> args = {"nfsmw.exe"};
  std::filesystem::path local;
  try {
    local = std::filesystem::path(std::wstring(winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path()));
  } catch (const winrt::hresult_error&) {
    return args;
  }
  const std::string raiz = rex::path_to_utf8(local);
  args.push_back("--user_data_root=" + raiz);
  args.push_back("--cache_root=" + rex::path_to_utf8(local / "cache"));
  args.push_back("--log_file=" + rex::path_to_utf8(local / "rex.log"));
  std::error_code error;
  if (std::filesystem::is_directory(local / "game_root", error)) {
    args.push_back("--game_data_root=" + rex::path_to_utf8(local / "game_root"));
  }
  std::ifstream archivo(local / "argumentos.txt");
  for (std::string linea; std::getline(archivo, linea);) {
    while (!linea.empty() && (linea.back() == '\r' || linea.back() == ' ' || linea.back() == '\t')) linea.pop_back();
    const size_t inicio = linea.find_first_not_of(" \t");
    if (inicio == std::string::npos || linea[inicio] == '#') continue;
    args.push_back(linea.substr(inicio));
  }
  return args;
}

int RunWindowedApp() {
  std::vector<std::string> args = BuildArguments();
  std::vector<char*> argv;
  for (std::string& a : args) argv.push_back(a.data());
  argv.push_back(nullptr);
  auto remaining = rex::cvar::Init(int(args.size()), argv.data());
  rex::cvar::ApplyEnvironment();
  rex::InitLoggingEarly();
  for (size_t i = 1; i < args.size(); ++i) {
    REXLOG_INFO("UWP: argumento {}", args[i]);
  }

  int result;
  {
    rex::ui::UwpWindowedAppContext app_context;
    if (!app_context.Initialize()) {
      return EXIT_FAILURE;
    }
    std::unique_ptr<rex::ui::WindowedApp> app = rex::ui::GetWindowedAppCreator()(app_context);

    // Match remaining positional args to the app's expected options.
    const auto& option_names = app->GetPositionalOptions();
    std::map<std::string, std::string> parsed;
    size_t count = std::min(remaining.size(), option_names.size());
    for (size_t i = 0; i < count; ++i) {
      parsed[option_names[i]] = remaining[i];
    }
    app->SetParsedArguments(std::move(parsed));

    const bool initialized = app->OnInitialize();
    if (!initialized) {
      REXLOG_ERROR("UWP: app initialization failed");
    }
    result = initialized ? app_context.RunMainMessageLoop() : EXIT_FAILURE;

    app->InvokeOnDestroy();
  }
  rex::FlushLogging();
  return result;
}

int g_result = EXIT_SUCCESS;

struct View : winrt::implements<View, IFrameworkViewSource, IFrameworkView> {
  IFrameworkView CreateView() { return *this; }

  void Initialize(const CoreApplicationView& view) {
    view.Activated([](const CoreApplicationView&, const Activation::IActivatedEventArgs&) {
      CoreWindow::GetForCurrentThread().Activate();
    });
    CoreApplication::Suspending([](auto&&, const SuspendingEventArgs&) {
      // The process may be terminated while suspended without any other notice: what matters is on disk
      // already (logs flushed here; caches as they are written).
      REXLOG_INFO("UWP: suspending");
      rex::FlushLogging();
    });
    CoreApplication::Resuming([](auto&&, auto&&) { REXLOG_INFO("UWP: resuming"); });
  }

  void Load(const winrt::hstring&) {}
  void Uninitialize() {}
  void SetWindow(const CoreWindow&) {}

  void Run() {
    try {
      // On the Xbox the TV-safe margins would shrink the window: the app draws its own.
      winrt::Windows::UI::ViewManagement::ApplicationView::GetForCurrentView().SetDesiredBoundsMode(
          winrt::Windows::UI::ViewManagement::ApplicationViewBoundsMode::UseCoreWindow);
    } catch (const winrt::hresult_error&) {
    }
    g_result = RunWindowedApp();
  }
};

}  // namespace

int __stdcall wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  CoreApplication::Run(winrt::make<View>());
  return g_result;
}
