#ifndef RELLU_UI_TIMER_HPP
#define RELLU_UI_TIMER_HPP
#include <chrono>
#include <functional>
#include <memory>

namespace Rellu {

  /** A single-shot timer calling a handler once its interval passes. */
  class Timer {
    public:

      /** The type of function called once the interval passes. */
      using Handler = std::function<void ()>;

      virtual ~Timer() = default;

      /** Starts the timer, restarting it if it is running. */
      virtual void start() = 0;

      /** Stops the timer. */
      virtual void stop() = 0;

      /** Returns <code>true</code> iff the timer is running. */
      virtual bool is_active() const = 0;
  };

  /** Makes a Timer from its interval and its handler. */
  using TimerFactory = std::function<std::unique_ptr<Timer> (
    std::chrono::milliseconds interval, Timer::Handler handler)>;

  /** Returns a TimerFactory making timers run by Qt's event loop. */
  TimerFactory make_event_loop_timer_factory();
}

#endif
