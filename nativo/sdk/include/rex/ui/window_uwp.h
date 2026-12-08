/**
 * @file        rex/ui/window_uwp.h
 * @brief       PARCHE LOCAL - UWP: the app's only window, its CoreWindow (always fullscreen)
 *
 * @license     BSD 3-Clause License
 *              See LICENSE file in the project root for full license text.
 */

#pragma once

#include <atomic>
#include <memory>
#include <string_view>

#include <rex/ui/window.h>

namespace rex::ui {

class UwpWindowedAppContext;

class WindowUwp final : public Window {
 public:
  WindowUwp(WindowedAppContext& app_context, const std::string_view title, uint32_t desired_logical_width,
            uint32_t desired_logical_height);
  ~WindowUwp() override;

  // Called by UwpWindowedAppContext on the UI thread.
  void HandleSizeChange();
  void HandleVisibilityChange(bool visible);
  void HandlePendingPaint();
  void HandleCloseRequest();
  // Input from the CoreWindow, in physical pixels. key is a Win32 virtual key (WinRT's VirtualKey has the same
  // values); gamepad keys arrive already translated to navigation keys (windowed_app_context_uwp.cpp).
  void HandleKey(uint16_t key, bool down, bool was_down, bool shift, bool ctrl, bool alt);
  void HandleCharacter(uint32_t code_point);
  enum class PointerAction { kMove, kDown, kUp, kWheel };
  void HandlePointer(PointerAction action, MouseEvent::Button button, int32_t x, int32_t y, int32_t wheel_x,
                     int32_t wheel_y);

 protected:
  bool OpenImpl() override;
  void RequestCloseImpl() override;

  std::unique_ptr<Surface> CreateSurfaceImpl(Surface::TypeFlags allowed_types) override;
  // May be called from non-UI threads.
  void RequestPaintImpl() override;

 private:
  UwpWindowedAppContext& uwp_app_context() const;
  void PerformClose();

  bool open_ = false;
  bool visible_ = false;
  std::atomic<bool> paint_pending_{false};
};

}  // namespace rex::ui
