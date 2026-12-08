/**
 * @file        rex/ui/windowed_app_context_uwp.h
 * @brief       PARCHE LOCAL - UWP: UI loop on the CoreWindow's dispatcher (Xbox One developer mode)
 *
 * @license     BSD 3-Clause License
 *              See LICENSE file in the project root for full license text.
 */

#pragma once

#include <memory>
#include <vector>

#include <rex/ui/windowed_app_context.h>

struct IUnknown;

namespace rex::ui {

class WindowUwp;

// The UI thread is the one IFrameworkView::Run is called on. It sleeps in CoreDispatcher::ProcessEvents until
// there is a window event or work: other threads wake it by queueing an empty call on the dispatcher.
class UwpWindowedAppContext final : public WindowedAppContext {
 public:
  UwpWindowedAppContext();
  ~UwpWindowedAppContext() override;

  // On the UI thread, from IFrameworkView::Run: takes the thread's CoreWindow and hooks its events. Must be
  // called, and succeed, before any other use.
  bool Initialize();

  void NotifyUILoopOfPendingFunctions() override;
  void PlatformQuitFromUIThread() override;

  int RunMainMessageLoop();

  // Any thread.
  void WakeUILoop() { NotifyUILoopOfPendingFunctions(); }

  // UI thread only.
  void RegisterWindow(WindowUwp* window);
  void UnregisterWindow(WindowUwp* window);
  // The CoreWindow as its ABI IUnknown (not AddRef'd: it lives as long as the app).
  IUnknown* core_window() const;
  // Size of the CoreWindow in physical pixels (its bounds in view pixels times RawPixelsPerViewPixel).
  void QuerySize(uint32_t& width_out, uint32_t& height_out) const;
  bool IsVisible() const { return visible_; }

 private:
  // Holds the WinRT types, which stay out of this header.
  struct Impl;

  enum class PointerKind { kPressed, kReleased, kMoved, kWheel };
  void HookInput();
  bool IsRegistered(const WindowUwp* window) const;
  void ProcessQuitRequest();

  std::unique_ptr<Impl> impl_;
  std::vector<WindowUwp*> windows_;
  bool size_changed_ = false;
  bool visibility_changed_ = false;
  bool visible_ = true;
  bool quit_requested_ = false;
};

}  // namespace rex::ui
