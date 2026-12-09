#include <utility>
#include <QTimer>
#include "Rellu/Ui/Timer.hpp"

using namespace Rellu;

namespace {
  class EventLoopTimer : public Timer {
    public:
      EventLoopTimer(std::chrono::milliseconds interval, Handler handler)
          : m_handler(std::move(handler)) {
        m_timer.setSingleShot(true);
        m_timer.setInterval(interval);
        QObject::connect(&m_timer, &QTimer::timeout, [this] {
          m_handler();
        });
      }

      void start() override {
        m_timer.start();
      }

      void stop() override {
        m_timer.stop();
      }

      bool is_active() const override {
        return m_timer.isActive();
      }

    private:
      Handler m_handler;
      QTimer m_timer;
  };
}

TimerFactory Rellu::make_event_loop_timer_factory() {
  return [] (auto interval, auto handler) -> std::unique_ptr<Timer> {
    return std::make_unique<EventLoopTimer>(interval, std::move(handler));
  };
}
