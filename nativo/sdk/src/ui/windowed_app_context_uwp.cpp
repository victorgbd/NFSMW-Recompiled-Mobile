/**
 * @file        ui/windowed_app_context_uwp.cpp
 * @brief       PARCHE LOCAL - UWP: UI loop on the CoreWindow's dispatcher (Xbox One developer mode)
 *
 * @license     BSD 3-Clause License
 *              See LICENSE file in the project root for full license text.
 */

#include <rex/ui/windowed_app_context_uwp.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>

#include <rex/logging.h>
#include <rex/ui/window_uwp.h>

#include <unknwn.h>  // before winrt/base.h: enables winrt::get_unknown
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Display.h>
#include <winrt/Windows.Devices.Input.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Input.h>

namespace rex::ui {

namespace wuc = winrt::Windows::UI::Core;

struct UwpWindowedAppContext::Impl {
  wuc::CoreWindow window{nullptr};
  wuc::CoreDispatcher dispatcher{nullptr};
  // A wake-up call is already queued on the dispatcher: the rest are not needed.
  std::atomic<bool> wake_queued{false};
  winrt::event_token size_token{};
  winrt::event_token visibility_token{};
  winrt::event_token closed_token{};
  // Input. The pointer events carry the mouse and touch (as the left button); the key events, the keyboard and,
  // on Xbox, the gamepad (VirtualKey::GamepadA...), which is translated to navigation keys for the menus.
  winrt::event_token pointer_pressed_token{};
  winrt::event_token pointer_released_token{};
  winrt::event_token pointer_moved_token{};
  winrt::event_token pointer_wheel_token{};
  winrt::event_token key_down_token{};
  winrt::event_token key_up_token{};
  winrt::event_token character_token{};
  winrt::event_token back_token{};
  // View pixels -> physical pixels, refreshed in QuerySize (UI thread).
  double scale = 1.0;
  bool view_held = false;
};

namespace {

namespace ws = winrt::Windows::System;

// Gamepad keys (Xbox) to the keys the ImGui menus navigate with. 0 = ignore.
uint16_t TraducirTeclaMando(ws::VirtualKey key) {
  switch (key) {
    case ws::VirtualKey::GamepadDPadUp:
    case ws::VirtualKey::GamepadLeftThumbstickUp:
      return uint16_t(ws::VirtualKey::Up);
    case ws::VirtualKey::GamepadDPadDown:
    case ws::VirtualKey::GamepadLeftThumbstickDown:
      return uint16_t(ws::VirtualKey::Down);
    case ws::VirtualKey::GamepadDPadLeft:
    case ws::VirtualKey::GamepadLeftThumbstickLeft:
      return uint16_t(ws::VirtualKey::Left);
    case ws::VirtualKey::GamepadDPadRight:
    case ws::VirtualKey::GamepadLeftThumbstickRight:
      return uint16_t(ws::VirtualKey::Right);
    case ws::VirtualKey::GamepadA:
      return uint16_t(ws::VirtualKey::Space);  // ImGui: activate
    case ws::VirtualKey::GamepadB:
      return uint16_t(ws::VirtualKey::Escape);  // ImGui: cancel / close the popup
    case ws::VirtualKey::GamepadLeftShoulder:
      return uint16_t(ws::VirtualKey::PageUp);
    case ws::VirtualKey::GamepadRightShoulder:
      return uint16_t(ws::VirtualKey::PageDown);
    default:
      return 0;
  }
}

bool EsTeclaMando(ws::VirtualKey key) {
  const auto k = uint32_t(key);
  return k >= uint32_t(ws::VirtualKey::GamepadA) && k <= uint32_t(ws::VirtualKey::GamepadRightThumbstickLeft);
}

}  // namespace

UwpWindowedAppContext::UwpWindowedAppContext() : impl_(std::make_unique<Impl>()) {}

UwpWindowedAppContext::~UwpWindowedAppContext() {
  // Execute leftover pending functions before the loop machinery goes away, mirroring the shutdown contract
  // documented in WindowedAppContext.
  ExecutePendingFunctionsFromUIThread();
  if (impl_->window) {
    impl_->window.SizeChanged(impl_->size_token);
    impl_->window.VisibilityChanged(impl_->visibility_token);
    impl_->window.Closed(impl_->closed_token);
    impl_->window.PointerPressed(impl_->pointer_pressed_token);
    impl_->window.PointerReleased(impl_->pointer_released_token);
    impl_->window.PointerMoved(impl_->pointer_moved_token);
    impl_->window.PointerWheelChanged(impl_->pointer_wheel_token);
    impl_->window.KeyDown(impl_->key_down_token);
    impl_->window.KeyUp(impl_->key_up_token);
    impl_->window.CharacterReceived(impl_->character_token);
  }
}

bool UwpWindowedAppContext::Initialize() {
  impl_->window = wuc::CoreWindow::GetForCurrentThread();
  if (!impl_->window) {
    REXLOG_ERROR("UWP: no CoreWindow on the UI thread");
    return false;
  }
  impl_->dispatcher = impl_->window.Dispatcher();
  impl_->size_token = impl_->window.SizeChanged([this](auto&&, auto&&) { size_changed_ = true; });
  impl_->visibility_token =
      impl_->window.VisibilityChanged([this](auto&&, const wuc::VisibilityChangedEventArgs& args) {
        visible_ = args.Visible();
        visibility_changed_ = true;
      });
  impl_->closed_token = impl_->window.Closed([this](auto&&, auto&&) { ProcessQuitRequest(); });
  HookInput();
  visible_ = impl_->window.Visible();
  uint32_t width = 0, height = 0;
  QuerySize(width, height);
  REXLOG_INFO("UWP: CoreWindow {}x{}, {}", width, height, visible_ ? "visible" : "hidden");
  return true;
}

void UwpWindowedAppContext::HookInput() {
  auto& window = impl_->window;
  auto pointer = [this](PointerKind kind) {
    return [this, kind](const wuc::CoreWindow&, const wuc::PointerEventArgs& args) {
      const auto point = args.CurrentPoint();
      const auto position = point.Position();
      const auto properties = point.Properties();
      const int32_t x = int32_t(std::lround(double(position.X) * impl_->scale));
      const int32_t y = int32_t(std::lround(double(position.Y) * impl_->scale));
      MouseEvent::Button button = MouseEvent::Button::kLeft;
      using Kind = winrt::Windows::UI::Input::PointerUpdateKind;
      switch (properties.PointerUpdateKind()) {
        case Kind::RightButtonPressed:
        case Kind::RightButtonReleased:
          button = MouseEvent::Button::kRight;
          break;
        case Kind::MiddleButtonPressed:
        case Kind::MiddleButtonReleased:
          button = MouseEvent::Button::kMiddle;
          break;
        case Kind::XButton1Pressed:
        case Kind::XButton1Released:
          button = MouseEvent::Button::kX1;
          break;
        case Kind::XButton2Pressed:
        case Kind::XButton2Released:
          button = MouseEvent::Button::kX2;
          break;
        default:
          break;
      }
      WindowUwp::PointerAction action = WindowUwp::PointerAction::kMove;
      int32_t wheel_x = 0, wheel_y = 0;
      switch (kind) {
        case PointerKind::kPressed:
          action = WindowUwp::PointerAction::kDown;
          break;
        case PointerKind::kReleased:
          action = WindowUwp::PointerAction::kUp;
          break;
        case PointerKind::kMoved:
          action = WindowUwp::PointerAction::kMove;
          break;
        case PointerKind::kWheel:
          action = WindowUwp::PointerAction::kWheel;
          // 120 per detent, like WHEEL_DELTA; positive is away from the user.
          (properties.IsHorizontalMouseWheel() ? wheel_x : wheel_y) = properties.MouseWheelDelta();
          break;
      }
      const std::vector<WindowUwp*> windows = windows_;
      for (WindowUwp* w : windows) {
        if (IsRegistered(w)) w->HandlePointer(action, button, x, y, wheel_x, wheel_y);
      }
      args.Handled(true);
    };
  };
  impl_->pointer_pressed_token = window.PointerPressed(pointer(PointerKind::kPressed));
  impl_->pointer_released_token = window.PointerReleased(pointer(PointerKind::kReleased));
  impl_->pointer_moved_token = window.PointerMoved(pointer(PointerKind::kMoved));
  impl_->pointer_wheel_token = window.PointerWheelChanged(pointer(PointerKind::kWheel));

  auto key = [this](bool down) {
    return [this, down](const wuc::CoreWindow& sender, const wuc::KeyEventArgs& args) {
      const ws::VirtualKey original = args.VirtualKey();
      uint16_t vk = uint16_t(original);
      const bool was_down = args.KeyStatus().WasKeyDown;
      if (EsTeclaMando(original)) {
        // View + Menu (the two small buttons) opens and closes the settings menu, as F4 does on PC.
        // View + X, the app's F2 (nfsmw: the fps/frametime marker). View + Y, F6 (nfsmw: CPU profile).
        if (original == ws::VirtualKey::GamepadView) {
          impl_->view_held = down;
        }
        if (original == ws::VirtualKey::GamepadMenu && impl_->view_held) {
          vk = uint16_t(ws::VirtualKey::F4);
        } else if (original == ws::VirtualKey::GamepadX && impl_->view_held) {
          vk = uint16_t(ws::VirtualKey::F2);
        } else if (original == ws::VirtualKey::GamepadY && impl_->view_held) {
          vk = uint16_t(ws::VirtualKey::F6);
        } else {
          vk = TraducirTeclaMando(original);
        }
        if (!vk) {
          args.Handled(true);
          return;
        }
      }
      auto pressed = [&sender](ws::VirtualKey k) {
        return (sender.GetKeyState(k) & wuc::CoreVirtualKeyStates::Down) == wuc::CoreVirtualKeyStates::Down;
      };
      const bool shift = pressed(ws::VirtualKey::Shift);
      const bool ctrl = pressed(ws::VirtualKey::Control);
      const bool alt = pressed(ws::VirtualKey::Menu);
      const std::vector<WindowUwp*> windows = windows_;
      for (WindowUwp* w : windows) {
        if (IsRegistered(w)) w->HandleKey(vk, down, was_down, shift, ctrl, alt);
      }
      args.Handled(true);
    };
  };
  impl_->key_down_token = window.KeyDown(key(true));
  impl_->key_up_token = window.KeyUp(key(false));
  impl_->character_token =
      window.CharacterReceived([this](const wuc::CoreWindow&, const wuc::CharacterReceivedEventArgs& args) {
        const uint32_t code_point = args.KeyCode();
        const std::vector<WindowUwp*> windows = windows_;
        for (WindowUwp* w : windows) {
          if (IsRegistered(w)) w->HandleCharacter(code_point);
        }
        args.Handled(true);
      });
  // B on Xbox (and Back elsewhere) asks the system to navigate back; unhandled, the shell may take the app to
  // the background. The menus get B as Escape through KeyDown.
  try {
    impl_->back_token = wuc::SystemNavigationManager::GetForCurrentView().BackRequested(
        [](const auto&, const wuc::BackRequestedEventArgs& args) { args.Handled(true); });
  } catch (const winrt::hresult_error&) {
  }
}

IUnknown* UwpWindowedAppContext::core_window() const {
  return impl_->window ? static_cast<IUnknown*>(winrt::get_unknown(impl_->window)) : nullptr;
}

void UwpWindowedAppContext::QuerySize(uint32_t& width_out, uint32_t& height_out) const {
  width_out = height_out = 0;
  if (!impl_->window) {
    return;
  }
  const winrt::Windows::Foundation::Rect bounds = impl_->window.Bounds();
  double scale = 1.0;
  try {
    scale = winrt::Windows::Graphics::Display::DisplayInformation::GetForCurrentView().RawPixelsPerViewPixel();
    impl_->scale = scale;
  } catch (const winrt::hresult_error&) {
    // Only on the UI thread: elsewhere the view pixels are taken as they are.
  }
  width_out = uint32_t(std::lround(double(bounds.Width) * scale));
  height_out = uint32_t(std::lround(double(bounds.Height) * scale));
}

void UwpWindowedAppContext::NotifyUILoopOfPendingFunctions() {
  if (!impl_->dispatcher || impl_->wake_queued.exchange(true, std::memory_order_acq_rel)) {
    // Before Initialize, RunMainMessageLoop executes what is pending on its first pass anyway.
    return;
  }
  // The dispatcher is agile: RunAsync can be called from any thread, and an empty call is enough to return
  // ProcessEvents.
  impl_->dispatcher.RunAsync(wuc::CoreDispatcherPriority::Normal,
                             [this]() { impl_->wake_queued.store(false, std::memory_order_release); });
}

void UwpWindowedAppContext::PlatformQuitFromUIThread() {
  // RunMainMessageLoop re-checks HasQuitFromUIThread after every wakeup.
  NotifyUILoopOfPendingFunctions();
}

void UwpWindowedAppContext::RegisterWindow(WindowUwp* window) {
  if (!IsRegistered(window)) {
    windows_.push_back(window);
  }
}

void UwpWindowedAppContext::UnregisterWindow(WindowUwp* window) {
  windows_.erase(std::remove(windows_.begin(), windows_.end(), window), windows_.end());
}

bool UwpWindowedAppContext::IsRegistered(const WindowUwp* window) const {
  return std::find(windows_.begin(), windows_.end(), window) != windows_.end();
}

void UwpWindowedAppContext::ProcessQuitRequest() {
  // Use the normal close-request path rather than terminating the loop directly: window listeners use
  // OnClosing to stop guest, audio and GPU threads.
  if (quit_requested_) {
    return;
  }
  quit_requested_ = true;
  REXLOG_INFO("UWP: the window is closing");
  const std::vector<WindowUwp*> windows = windows_;
  for (WindowUwp* window : windows) {
    if (IsRegistered(window)) {
      window->HandleCloseRequest();
    }
  }
  if (windows_.empty() && !HasQuitFromUIThread()) {
    QuitFromUIThread();
  }
}

int UwpWindowedAppContext::RunMainMessageLoop() {
  if (!impl_->dispatcher) {
    return EXIT_FAILURE;
  }
  ExecutePendingFunctionsFromUIThread();
  while (!HasQuitFromUIThread()) {
    // Window events, and the wake-up calls of NotifyUILoopOfPendingFunctions; sleeps if there is none.
    impl_->dispatcher.ProcessEvents(wuc::CoreProcessEventsOption::ProcessOneAndAllPending);

    ExecutePendingFunctionsFromUIThread();
    if (HasQuitFromUIThread()) {
      break;
    }

    const std::vector<WindowUwp*> windows = windows_;
    if (size_changed_) {
      size_changed_ = false;
      for (WindowUwp* window : windows) {
        if (IsRegistered(window)) window->HandleSizeChange();
      }
    }
    if (visibility_changed_) {
      visibility_changed_ = false;
      REXLOG_INFO("UWP: window {}", visible_ ? "visible" : "hidden");
      for (WindowUwp* window : windows) {
        if (IsRegistered(window)) window->HandleVisibilityChange(visible_);
      }
    }
    for (WindowUwp* window : windows) {
      if (IsRegistered(window)) window->HandlePendingPaint();
    }
  }
  return EXIT_SUCCESS;
}

}  // namespace rex::ui
