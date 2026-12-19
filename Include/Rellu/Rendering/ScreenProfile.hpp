#ifndef RELLU_RENDERING_SCREEN_PROFILE_HPP
#define RELLU_RENDERING_SCREEN_PROFILE_HPP
#include <functional>
#include <optional>
#include <QScreen>
#include "Rellu/Rendering/DisplayProfile.hpp"

namespace Rellu {

  /** Reads the DisplayProfile of a screen, or none if it has none. */
  using ScreenProfileReader =
    std::function<std::optional<DisplayProfile> (const QScreen& screen)>;

  /**
   * Reads the DisplayProfile of the ICC profile that Windows assigns a
   * screen's monitor by default.
   * @param screen The screen.
   * @return The profile, or none if the screen is not a Windows monitor, or
   *         its monitor has no default profile that read_icc_profile reads.
   */
  std::optional<DisplayProfile> read_screen_profile(const QScreen& screen);
}

#endif
