#include <cmath>
#include <doctest/doctest.h>
#include "Rellu/Tools/ViewFit.hpp"
#include "Rellu/Tools/ZoomAnimation.hpp"

using namespace Rellu;

TEST_SUITE("ZoomAnimation") {
  TEST_CASE("wheel_factor") {
    REQUIRE(ZoomAnimation::get_wheel_factor(120) == doctest::Approx(1.3));
    REQUIRE(ZoomAnimation::get_wheel_factor(-120) ==
      doctest::Approx(1 / 1.3));
    REQUIRE(ZoomAnimation::get_wheel_factor(240) == doctest::Approx(1.69));
    REQUIRE(ZoomAnimation::get_wheel_factor(0) == 1);
  }

  TEST_CASE("steps") {
    auto animation = ZoomAnimation();
    REQUIRE(!animation.is_active());
    REQUIRE(animation.zoom(0.5, 1.3));
    REQUIRE(animation.is_active());
    REQUIRE(animation.get_target() == doctest::Approx(0.65));
    for(auto frame = 1; frame != ZoomAnimation::FRAMES; ++frame) {
      REQUIRE(animation.step(frame) == doctest::Approx(
        0.5 * std::pow(1.3, frame / 7.0)));
      REQUIRE(animation.is_active());
    }
    REQUIRE(animation.step(2.5) ==
      doctest::Approx(0.5 * std::pow(1.3, 2.5 / 7)));
    REQUIRE(animation.step(ZoomAnimation::FRAMES) == animation.get_target());
    REQUIRE(!animation.is_active());
    REQUIRE(animation.step(3) == animation.get_target());
  }

  TEST_CASE("retarget") {
    auto animation = ZoomAnimation();
    animation.zoom(1, 1.3);
    auto shown = animation.step(2);
    REQUIRE(shown == doctest::Approx(std::pow(1.3, 2 / 7.0)));
    REQUIRE(animation.zoom(shown, 1.3));
    REQUIRE(animation.get_target() == doctest::Approx(1.69));
    REQUIRE(animation.step(1) ==
      doctest::Approx(shown * std::pow(1.69 / shown, 1 / 7.0)));
    REQUIRE(animation.is_active());
    REQUIRE(animation.step(7.5) == animation.get_target());
    REQUIRE(!animation.is_active());
  }

  TEST_CASE("reversed_step") {
    auto animation = ZoomAnimation();
    REQUIRE(animation.zoom(0.127, 2));
    auto shown = animation.step(3);
    REQUIRE(animation.zoom(shown, 0.5));
    REQUIRE(animation.get_target() == 0.127);
    REQUIRE(animation.step(ZoomAnimation::FRAMES) == 0.127);
    REQUIRE(!animation.is_active());
  }

  TEST_CASE("presets") {
    REQUIRE(ZoomAnimation::get_next_preset(0.127) == 0.15);
    REQUIRE(ZoomAnimation::get_previous_preset(0.127) == 0.1);
    REQUIRE(ZoomAnimation::get_next_preset(1) == 1.5);
    REQUIRE(ZoomAnimation::get_previous_preset(1) == 0.75);
    REQUIRE(ZoomAnimation::get_next_preset(0.025) == 0.05);
    REQUIRE(ZoomAnimation::get_previous_preset(0.025) == 0.025);
    REQUIRE(ZoomAnimation::get_next_preset(64) == 64);
    REQUIRE(ZoomAnimation::get_previous_preset(64) == 32);
  }

  TEST_CASE("preset_steps") {
    auto animation = ZoomAnimation();
    REQUIRE(animation.zoom_in(0.127));
    REQUIRE(animation.get_target() == 0.15);
    auto shown = animation.step(3);
    REQUIRE(animation.zoom_in(shown));
    REQUIRE(animation.get_target() == 0.25);
    shown = animation.step(2);
    REQUIRE(animation.zoom_out(shown));
    REQUIRE(animation.get_target() == 0.15);
    REQUIRE(animation.step(ZoomAnimation::FRAMES) == 0.15);
    REQUIRE(!animation.is_active());
    REQUIRE(animation.zoom_out(0.15));
    REQUIRE(animation.get_target() == 0.1);
    animation.stop();
    REQUIRE(!animation.zoom_out(0.025));
    REQUIRE(!animation.zoom_in(64));
    REQUIRE(!animation.is_active());
  }

  TEST_CASE("limits") {
    auto animation = ZoomAnimation();
    REQUIRE(animation.zoom(MAXIMUM_ZOOM / 1.1, 1.3));
    REQUIRE(animation.get_target() == MAXIMUM_ZOOM);
    REQUIRE(!animation.zoom(MAXIMUM_ZOOM / 1.1, 1.3));
    animation.stop();
    REQUIRE(!animation.is_active());
    REQUIRE(!animation.zoom(MINIMUM_ZOOM, 1 / 1.3));
    REQUIRE(!animation.is_active());
  }
}
