#include <chrono>
#include <doctest/doctest.h>
#include "Rellu/Rendering/DeviceRecovery.hpp"

using namespace Rellu;
using namespace std::chrono;

TEST_SUITE("DeviceRecovery") {
  TEST_CASE("repeated_failures") {
    auto now = DeviceRecovery::TimePoint(hours(1));
    auto recovery = DeviceRecovery([&] { return now; });
    REQUIRE(recovery.get_delay() == milliseconds(0));
    recovery.fail();
    REQUIRE(recovery.get_delay() == milliseconds(0));
    recovery.fail();
    REQUIRE(recovery.get_delay() == milliseconds(1000));
    now += milliseconds(400);
    REQUIRE(recovery.get_delay() == milliseconds(600));
    now += milliseconds(1100);
    REQUIRE(recovery.get_delay() == milliseconds(0));
    recovery.fail();
    REQUIRE(recovery.get_delay() == milliseconds(2000));
    recovery.fail();
    REQUIRE(recovery.get_delay() == milliseconds(4000));
    recovery.fail();
    REQUIRE(recovery.get_delay() == milliseconds(4000));
    now += milliseconds(10001);
    recovery.fail();
    REQUIRE(recovery.get_delay() == milliseconds(0));
  }
}
