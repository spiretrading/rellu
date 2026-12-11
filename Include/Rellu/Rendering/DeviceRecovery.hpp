#ifndef RELLU_RENDERING_DEVICE_RECOVERY_HPP
#define RELLU_RENDERING_DEVICE_RECOVERY_HPP
#include <chrono>

namespace Rellu {

  /**
   * Decides when to draw again after a graphics device fails: at once after
   * a lone failure, and after a growing pause when it keeps failing.
   */
  class DeviceRecovery {
    public:

      /** The type of a point in time. */
      using TimePoint = std::chrono::steady_clock::time_point;

      /** Constructs a DeviceRecovery without any failure. */
      DeviceRecovery() noexcept;

      /**
       * Records a failure.
       * @param time When the device failed.
       */
      void fail(TimePoint time);

      /**
       * Returns how long to wait before drawing, zero to draw now.
       * @param time The current time.
       */
      std::chrono::milliseconds get_delay(TimePoint time) const;

    private:
      int m_count;
      TimePoint m_failure;
  };
}

#endif
