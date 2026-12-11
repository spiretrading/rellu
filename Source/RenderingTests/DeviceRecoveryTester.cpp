#include <chrono>
#include <doctest/doctest.h>
#include "Rellu/Rendering/DeviceRecovery.hpp"

using namespace Rellu;
using namespace std::chrono;

TEST_SUITE("DeviceRecovery") {
  TEST_CASE("repeated_failures") {
    auto start = DeviceRecovery::TimePoint(hours(1));
    auto recovery = DeviceRecovery();
    REQUIRE(recovery.get_delay(start) == milliseconds(0));
    recovery.fail(start);
    REQUIRE(recovery.get_delay(start) == milliseconds(0));
    recovery.fail(start);
    REQUIRE(recovery.get_delay(start) == milliseconds(1000));
    REQUIRE(
      recovery.get_delay(start + milliseconds(400)) == milliseconds(600));
    REQUIRE(
      recovery.get_delay(start + milliseconds(1500)) == milliseconds(0));
    recovery.fail(start);
    REQUIRE(recovery.get_delay(start) == milliseconds(2000));
    recovery.fail(start);
    REQUIRE(recovery.get_delay(start) == milliseconds(4000));
    recovery.fail(start);
    REQUIRE(recovery.get_delay(start) == milliseconds(4000));
    auto later = start + milliseconds(10001);
    recovery.fail(later);
    REQUIRE(recovery.get_delay(later) == milliseconds(0));
  }
}
