#include <algorithm>
#include <utility>
#include "Rellu/Rendering/DeviceRecovery.hpp"

using namespace Rellu;
using namespace std::chrono;

namespace {
  constexpr auto MAXIMUM_COUNT = 4;
  constexpr auto MINIMUM_PAUSE = milliseconds(1000);
  constexpr auto MEMORY = milliseconds(10000);
}

DeviceRecovery::DeviceRecovery()
  : DeviceRecovery([] { return steady_clock::now(); }) {}

DeviceRecovery::DeviceRecovery(Clock clock) noexcept
  : m_clock(std::move(clock)),
    m_count(0) {}

void DeviceRecovery::fail() {
  auto time = m_clock();
  if(time - m_failure > MEMORY) {
    m_count = 0;
  }
  m_count = std::min(m_count + 1, MAXIMUM_COUNT);
  m_failure = time;
}

milliseconds DeviceRecovery::get_delay() const {
  if(m_count < 2) {
    return milliseconds(0);
  }
  auto pause = MINIMUM_PAUSE * (1 << (m_count - 2));
  return std::max(
    ceil<milliseconds>(m_failure + pause - m_clock()), milliseconds(0));
}
