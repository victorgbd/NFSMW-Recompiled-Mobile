/**
 * @file        rex/ui/surface_uwp.h
 * @brief       PARCHE LOCAL - UWP: the CoreWindow of the app as a presentation surface
 *
 * @license     BSD 3-Clause License
 *              See LICENSE file in the project root for full license text.
 */

#pragma once

#include <rex/ui/surface.h>

// The CoreWindow goes around as its IUnknown (what CreateSwapChainForCoreWindow takes), so no WinRT header
// enters the UI headers.
struct IUnknown;

namespace rex::ui {

class Window;

class CoreWindowSurface final : public Surface {
 public:
  // `core_window` is the window's ABI IUnknown; the owning window keeps it alive while the surface exists.
  CoreWindowSurface(IUnknown* core_window, const Window& owner) : core_window_(core_window), owner_(owner) {}

  TypeIndex GetType() const override { return kTypeIndex_CoreWindow; }
  IUnknown* core_window() const { return core_window_; }

 protected:
  // The size the window tracks, in physical pixels.
  bool GetSizeImpl(uint32_t& width_out, uint32_t& height_out) const override;

 private:
  IUnknown* core_window_;
  const Window& owner_;
};

}  // namespace rex::ui
