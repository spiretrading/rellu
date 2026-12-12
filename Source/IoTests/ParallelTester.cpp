#include <chrono>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Io/DiscardHold.hpp"
#include "../Io/Parallel.hpp"

using namespace Rellu;

namespace {
  struct Recorder {
    std::mutex m_mutex;
    std::vector<int> m_order;
    std::vector<std::thread::id> m_threads;
  };

  struct Discarded {
    std::shared_ptr<Recorder> m_recorder;
    int m_index;

    ~Discarded() {
      auto lock = std::lock_guard(m_recorder->m_mutex);
      m_recorder->m_order.push_back(m_index);
      m_recorder->m_threads.push_back(std::this_thread::get_id());
    }
  };

  bool wait_for(Recorder& recorder, std::size_t count) {
    auto start = std::chrono::steady_clock::now();
    while(std::chrono::steady_clock::now() - start <
        std::chrono::seconds(30)) {
      {
        auto lock = std::lock_guard(recorder.m_mutex);
        if(recorder.m_order.size() == count) {
          return true;
        }
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
  }

  std::size_t count_after_pause(Recorder& recorder) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    auto lock = std::lock_guard(recorder.m_mutex);
    return recorder.m_order.size();
  }
}

TEST_SUITE("Parallel") {
  TEST_CASE("discard") {
    auto recorder = std::make_shared<Recorder>();
    for(auto i = 0; i != 3; ++i) {
      discard(std::make_shared<Discarded>(recorder, i));
    }
    REQUIRE(wait_for(*recorder, 3));
    REQUIRE(recorder->m_order == std::vector{0, 1, 2});
    for(auto& thread : recorder->m_threads) {
      REQUIRE(thread != std::this_thread::get_id());
    }
  }

  TEST_CASE("discard_hold") {
    auto recorder = std::make_shared<Recorder>();
    auto hold = DiscardHold();
    discard(std::make_shared<Discarded>(recorder, 0));
    REQUIRE(count_after_pause(*recorder) == 0);
    hold.release();
    REQUIRE(wait_for(*recorder, 1));
  }

  TEST_CASE("release_all") {
    auto recorder = std::make_shared<Recorder>();
    auto first = DiscardHold();
    discard(std::make_shared<Discarded>(recorder, 0));
    DiscardHold::release_all();
    REQUIRE(wait_for(*recorder, 1));
    auto second = DiscardHold();
    first.release();
    discard(std::make_shared<Discarded>(recorder, 1));
    REQUIRE(count_after_pause(*recorder) == 1);
    second.release();
    REQUIRE(wait_for(*recorder, 2));
  }
}
