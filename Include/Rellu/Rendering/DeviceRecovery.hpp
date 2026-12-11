#ifndef RELLU_RENDERING_DEVICE_RECOVERY_HPP
#define RELLU_RENDERING_DEVICE_RECOVERY_HPP
#include <chrono>
#include <functional>

namespace Rellu {

  /**
   * Decides when to draw again after a graphics device fails: at once after
   * a lone failure, and after a growing pause when it keeps failing.
   */
  class DeviceRecovery {
    public:

      /** The type of a point in time. */
      using TimePoint = std::chrono::steady_clock::time_point;

      /** The type of function returning the current time. */
      using Clock = std::function<TimePoint ()>;

      /** Constructs a DeviceRecovery timed by the steady clock. */
      DeviceRecovery();

      /**
       * Constructs a DeviceRecovery.
       * @param clock The function returning the current time.
       */
      explicit DeviceRecovery(Clock clock) noexcept;

      /** Records that the device just failed. */
      void fail();

      /** Returns how long to wait before drawing, zero to draw now. */
      std::chrono::milliseconds get_delay() const;

    private:
      Clock m_clock;
      int m_count;
      TimePoint m_failure;
  };
}

#endif
