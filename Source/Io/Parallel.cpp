#include <algorithm>
#include <cstdlib>
#include "Rellu/Io/DiscardHold.hpp"
#include "Parallel.hpp"

using namespace Rellu;

namespace {
  class Discarder {
    public:
      static Discarder& get() {
        static auto discarder = [] {
          std::at_quick_exit([] {
            Discarder::get().stop();
          });
          return std::make_unique<Discarder>();
        }();
        return *discarder;
      }

      Discarder()
        : m_holds(0),
          m_epoch(0),
          m_is_stopping(false),
          m_thread([this] {
            serve();
          }) {}

      ~Discarder() {
        stop();
      }

      void add(std::shared_ptr<void> value) {
        {
          auto lock = std::lock_guard(m_mutex);
          m_values.push_back(std::move(value));
        }
        m_ready.notify_one();
      }

      std::uint64_t hold() {
        auto lock = std::lock_guard(m_mutex);
        ++m_holds;
        return m_epoch;
      }

      void release(std::uint64_t epoch) {
        {
          auto lock = std::lock_guard(m_mutex);
          if(epoch != m_epoch) {
            return;
          }
          --m_holds;
        }
        m_ready.notify_one();
      }

      void release_all() {
        {
          auto lock = std::lock_guard(m_mutex);
          m_holds = 0;
          ++m_epoch;
        }
        m_ready.notify_one();
      }

      void stop() {
        {
          auto lock = std::lock_guard(m_mutex);
          m_is_stopping = true;
        }
        m_ready.notify_one();
        if(m_thread.joinable()) {
          m_thread.join();
        }
      }

    private:
      std::mutex m_mutex;
      std::condition_variable m_ready;
      std::deque<std::shared_ptr<void>> m_values;
      std::size_t m_holds;
      std::uint64_t m_epoch;
      bool m_is_stopping;
      std::thread m_thread;

      void serve() {
        auto lock = std::unique_lock(m_mutex);
        while(true) {
          m_ready.wait(lock, [&] {
            return m_is_stopping || (!m_values.empty() && m_holds == 0);
          });
          if(m_values.empty()) {
            return;
          }
          auto value = std::move(m_values.front());
          m_values.pop_front();
          lock.unlock();
          value.reset();
          lock.lock();
        }
      }
  };
}

void Rellu::discard(std::shared_ptr<void> value) {
  Discarder::get().add(std::move(value));
}

void DiscardHold::release_all() {
  Discarder::get().release_all();
}

DiscardHold::DiscardHold()
  : m_epoch(Discarder::get().hold()),
    m_is_held(true) {}

DiscardHold::~DiscardHold() {
  release();
}

void DiscardHold::release() {
  if(m_is_held) {
    m_is_held = false;
    Discarder::get().release(m_epoch);
  }
}

WorkerPool& WorkerPool::get() {
  static auto pool = WorkerPool();
  return pool;
}

WorkerPool::WorkerPool()
    : m_is_stopping(false) {
  auto count = std::max(1U, std::thread::hardware_concurrency()) - 1;
  m_threads.reserve(count);
  for(auto i = 0U; i != count; ++i) {
    m_threads.emplace_back([this] {
      serve();
    });
  }
}

WorkerPool::~WorkerPool() {
  {
    auto lock = std::lock_guard(m_mutex);
    m_is_stopping = true;
  }
  m_ready.notify_all();
  for(auto& thread : m_threads) {
    thread.join();
  }
}

std::size_t WorkerPool::get_size() const {
  return m_threads.size();
}

void WorkerPool::run(std::size_t helpers, void (*work)(void*), void* context) {
  auto count = std::min(helpers, m_threads.size());
  auto job = Job(work, context, count, 0);
  if(count != 0) {
    {
      auto lock = std::lock_guard(m_mutex);
      m_jobs.push_back(&job);
    }
    if(count == 1) {
      m_ready.notify_one();
    } else {
      m_ready.notify_all();
    }
  }
  work(context);
  auto lock = std::unique_lock(m_mutex);
  if(job.m_unclaimed != 0) {
    job.m_unclaimed = 0;
    m_jobs.erase(std::find(m_jobs.begin(), m_jobs.end(), &job));
  }
  job.m_done.wait(lock, [&] {
    return job.m_running == 0;
  });
}

void WorkerPool::serve() {
  auto lock = std::unique_lock(m_mutex);
  while(true) {
    m_ready.wait(lock, [&] {
      return m_is_stopping || !m_jobs.empty();
    });
    if(m_is_stopping) {
      return;
    }
    auto job = m_jobs.front();
    --job->m_unclaimed;
    ++job->m_running;
    if(job->m_unclaimed == 0) {
      m_jobs.pop_front();
    }
    lock.unlock();
    job->m_work(job->m_context);
    lock.lock();
    --job->m_running;
    if(job->m_running == 0) {
      job->m_done.notify_all();
    }
  }
}
