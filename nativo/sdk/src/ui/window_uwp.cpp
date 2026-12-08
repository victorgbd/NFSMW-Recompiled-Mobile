/**
 * @file        ui/window_uwp.cpp
 * @brief       PARCHE LOCAL - UWP: the app's only window, its CoreWindow (always fullscreen)
 *
 * @license     BSD 3-Clause License
 *              See LICENSE file in the project root for full license text.
 */

#include <rex/ui/window_uwp.h>

#include <rex/logging.h>
#include <rex/ui/surface_uwp.h>
#include <rex/ui/windowed_app_context_uwp.h>

namespace rex::ui {

bool CoreWindowSurface::GetSizeImpl(uint32_t& width_out, uint32_t& height_out) const {
  width_out = owner_.GetActualPhysicalWidth();
  height_out = owner_.GetActualPhysicalHeight();
  return width_out && height_out;
}

std::unique_ptr<Window> Window::Create(WindowedAppContext& app_context, const std::string_view title,
                                       uint32_t desired_logical_width, uint32_t desired_logical_height) {
  return std::make_unique<WindowUwp>(app_context, title, desired_logical_width, desired_logical_height);
}

WindowUwp::WindowUwp(WindowedAppContext& app_context, const std::string_view title, uint32_t desired_logical_width,
                     uint32_t desired_logical_height)
    : Window(app_context, title, desired_logical_width, desired_logical_height) {}

WindowUwp::~WindowUwp() {
  EnterDestructor();
  if (open_) {
    uwp_app_context().UnregisterWindow(this);
    open_ = false;
  }
}

UwpWindowedAppContext& WindowUwp::uwp_app_context() const {
  return static_cast<UwpWindowedAppContext&>(app_context());
}

bool WindowUwp::OpenImpl() {
  // The app owns the whole screen: the desired size passed to Window::Create is ignored.
  if (!uwp_app_context().core_window()) {
    REXLOG_ERROR("WindowUwp: no CoreWindow");
    return false;
  }
  uwp_app_context().RegisterWindow(this);
  open_ = true;
  uint32_t width, height;
  uwp_app_context().QuerySize(width, height);
  REXLOG_INFO("WindowUwp: {}x{}", width, height);
  // Listener dispatch is handled by Window::Open after OpenImpl returns; these only record initial state.
  WindowDestructionReceiver destruction_receiver(this);
  OnActualSizeUpdate(width, height, destruction_receiver);
  if (destruction_receiver.IsWindowDestroyed()) {
    return true;
  }
  visible_ = uwp_app_context().IsVisible();
  if (visible_) {
    OnFocusUpdate(true, destruction_receiver);
  }
  return true;
}

void WindowUwp::RequestCloseImpl() {
  PerformClose();
}

void WindowUwp::PerformClose() {
  WindowDestructionReceiver destruction_receiver(this);
  OnBeforeClose(destruction_receiver);
  if (destruction_receiver.IsWindowDestroyed()) {
    return;
  }
  if (open_) {
    uwp_app_context().UnregisterWindow(this);
    open_ = false;
  }
  OnAfterClose();
}

std::unique_ptr<Surface> WindowUwp::CreateSurfaceImpl(Surface::TypeFlags allowed_types) {
  IUnknown* core_window = uwp_app_context().core_window();
  if (!open_ || !core_window || !(allowed_types & Surface::kTypeFlag_CoreWindow)) {
    return nullptr;
  }
  return std::make_unique<CoreWindowSurface>(core_window, *this);
}

void WindowUwp::RequestPaintImpl() {
  // Coalesce: at most one pending paint at a time.
  if (paint_pending_.exchange(true, std::memory_order_acq_rel)) {
    return;
  }
  uwp_app_context().WakeUILoop();
}

void WindowUwp::HandlePendingPaint() {
  if (!paint_pending_.exchange(false, std::memory_order_acq_rel)) {
    return;
  }
  // Hidden (suspending, another app in front): presenting is pointless and may block.
  if (visible_) {
    OnPaint();
  }
}

void WindowUwp::HandleSizeChange() {
  uint32_t width, height;
  uwp_app_context().QuerySize(width, height);
  if (width == GetActualPhysicalWidth() && height == GetActualPhysicalHeight()) {
    return;
  }
  REXLOG_INFO("WindowUwp: {}x{} -> {}x{}", GetActualPhysicalWidth(), GetActualPhysicalHeight(), width, height);
  WindowDestructionReceiver destruction_receiver(this);
  OnActualSizeUpdate(width, height, destruction_receiver);
}

void WindowUwp::HandleVisibilityChange(bool visible) {
  if (visible == visible_) {
    return;
  }
  visible_ = visible;
  WindowDestructionReceiver destruction_receiver(this);
  OnFocusUpdate(visible, destruction_receiver);
  if (visible && !destruction_receiver.IsWindowDestroyed()) {
    // Frames requested while hidden were dropped.
    OnPaint(true);
  }
}

void WindowUwp::HandleCloseRequest() {
  WindowDestructionReceiver destruction_receiver(this);
  if (SendCloseRequestToListeners(destruction_receiver) && !destruction_receiver.IsWindowDestroyed()) {
    PerformClose();
  }
}

void WindowUwp::HandleKey(uint16_t key, bool down, bool was_down, bool shift, bool ctrl, bool alt) {
  KeyEvent e(this, VirtualKey(key), 1, was_down, shift, ctrl, alt, false);
  WindowDestructionReceiver destruction_receiver(this);
  if (down) {
    OnKeyDown(e, destruction_receiver);
  } else {
    OnKeyUp(e, destruction_receiver);
  }
}

void WindowUwp::HandleCharacter(uint32_t code_point) {
  // Like WM_CHAR: the character in the virtual key slot. Control characters are not text.
  if (code_point < 0x20 || code_point == 0x7F) {
    return;
  }
  KeyEvent e(this, VirtualKey(code_point), 1, false, false, false, false, false);
  WindowDestructionReceiver destruction_receiver(this);
  OnKeyChar(e, destruction_receiver);
}

void WindowUwp::HandlePointer(PointerAction action, MouseEvent::Button button, int32_t x, int32_t y,
                              int32_t wheel_x, int32_t wheel_y) {
  WindowDestructionReceiver destruction_receiver(this);
  switch (action) {
    case PointerAction::kMove: {
      MouseEvent e(this, MouseEvent::Button::kNone, x, y);
      OnMouseMove(e, destruction_receiver);
      break;
    }
    case PointerAction::kDown: {
      MouseEvent e(this, button, x, y);
      OnMouseDown(e, destruction_receiver);
      break;
    }
    case PointerAction::kUp: {
      MouseEvent e(this, button, x, y);
      OnMouseUp(e, destruction_receiver);
      break;
    }
    case PointerAction::kWheel: {
      MouseEvent e(this, MouseEvent::Button::kNone, x, y, wheel_x, wheel_y);
      OnMouseWheel(e, destruction_receiver);
      break;
    }
  }
}

}  // namespace rex::ui
