#ifndef RELLU_UI_TESTS_MANUAL_CLOCK_HPP
#define RELLU_UI_TESTS_MANUAL_CLOCK_HPP
#include <algorithm>
#include <chrono>
#include <memory>
#include <optional>
#include <utility>
#include <vector>
#include "Rellu/Ui/Timer.hpp"

namespace Rellu::Tests {
  class ManualClock {
    public:
      ManualClock()
        : m_now(0) {}

      TimerFactory get_timer_factory() {
        return [this] (auto interval, auto handler) -> std::unique_ptr<Timer> {
          return std::make_unique<ManualTimer>(
            *this, interval, std::move(handler));
        };
      }

      void advance(std::chrono::milliseconds duration) {
        auto end = m_now + duration;
        while(true) {
          auto next = static_cast<ManualTimer*>(nullptr);
          for(auto timer : m_timers) {
            if(timer->m_deadline && *timer->m_deadline <= end &&
                (!next || *timer->m_deadline < *next->m_deadline)) {
              next = timer;
            }
          }
          if(!next) {
            break;
          }
          m_now = *next->m_deadline;
          next->m_deadline = std::nullopt;
          next->m_handler();
        }
        m_now = end;
      }

    private:
      struct ManualTimer : Timer {
        ManualClock* m_clock;
        std::chrono::milliseconds m_interval;
        Handler m_handler;
        std::optional<std::chrono::milliseconds> m_deadline;

        ManualTimer(ManualClock& clock, std::chrono::milliseconds interval,
            Handler handler)
            : m_clock(&clock),
              m_interval(interval),
              m_handler(std::move(handler)) {
          m_clock->m_timers.push_back(this);
        }

        ~ManualTimer() override {
          std::erase(m_clock->m_timers, this);
        }

        void start() override {
          m_deadline = m_clock->m_now + m_interval;
        }

        void stop() override {
          m_deadline = std::nullopt;
        }

        bool is_active() const override {
          return m_deadline.has_value();
        }
      };
      std::chrono::milliseconds m_now;
      std::vector<ManualTimer*> m_timers;
  };
}

#endif
