#include <algorithm>
#include "Rellu/Rendering/DeviceRecovery.hpp"

using namespace Rellu;
using namespace std::chrono;

namespace {
  constexpr auto MAXIMUM_COUNT = 4;
  constexpr auto MINIMUM_PAUSE = milliseconds(1000);
  constexpr auto MEMORY = milliseconds(10000);
}

DeviceRecovery::DeviceRecovery() noexcept
  : m_count(0) {}

void DeviceRecovery::fail(TimePoint time) {
  if(time - m_failure > MEMORY) {
    m_count = 0;
  }
  m_count = std::min(m_count + 1, MAXIMUM_COUNT);
  m_failure = time;
}

milliseconds DeviceRecovery::get_delay(TimePoint time) const {
  if(m_count < 2) {
    return milliseconds(0);
  }
  auto pause = MINIMUM_PAUSE * (1 << (m_count - 2));
  return std::max(
    ceil<milliseconds>(m_failure + pause - time), milliseconds(0));
}
