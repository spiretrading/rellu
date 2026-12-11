#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Tools/AutoPan.hpp"
#include "Rellu/Tools/PrototypeTool.hpp"
#include "Rellu/Tools/ToolManager.hpp"
#include "../CommandsTests/Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  using Tasks = std::vector<std::pair<int, std::function<void ()>>>;

  PointerEvent make_drag(Point position) {
    return PointerEvent(
      position, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
  }

  void run(Tasks& tasks) {
    auto pending = std::exchange(tasks, Tasks());
    for(auto& task : pending) {
      REQUIRE(task.first == AutoPan::INTERVAL);
      task.second();
    }
  }

  double get_left(const Document& document, const NodeId& id) {
    return get_world_bounds(document, id)->m_x;
  }
}

TEST_SUITE("AutoPan") {
  TEST_CASE("get_step") {
    auto size = Size(800, 600);
    auto step = [] (double depth) {
      return std::min(AutoPan::RATE * depth, AutoPan::MAXIMUM_SPEED) *
        AutoPan::INTERVAL / 1000;
    };
    REQUIRE(AutoPan::get_step(Point(400, 300), size) == Point(0, 0));
    REQUIRE(AutoPan::get_step(
      Point(800 - AutoPan::REACH - 1, 300), size) == Point(0, 0));
    REQUIRE(AutoPan::get_step(Point(790, 300), size) ==
      Point(-step(AutoPan::REACH - 10), 0));
    REQUIRE(AutoPan::get_step(Point(795, 300), size) ==
      Point(-step(AutoPan::REACH - 5), 0));
    REQUIRE(AutoPan::get_step(Point(799, 300), size) ==
      Point(-AutoPan::MAXIMUM_SPEED * AutoPan::INTERVAL / 1000, 0));
    REQUIRE(AutoPan::get_step(Point(900, 300), size) ==
      AutoPan::get_step(Point(1500, 300), size));
    REQUIRE(AutoPan::get_step(Point(5, 300), size) ==
      Point(step(AutoPan::REACH - 5), 0));
    REQUIRE(AutoPan::get_step(Point(-50, 300), size) ==
      Point(AutoPan::MAXIMUM_SPEED * AutoPan::INTERVAL / 1000, 0));
    REQUIRE(AutoPan::get_step(Point(400, 5), size) ==
      Point(0, step(AutoPan::REACH - 5)));
    REQUIRE(AutoPan::get_step(Point(400, 595), size) ==
      Point(0, -step(AutoPan::REACH - 5)));
    REQUIRE(AutoPan::get_step(Point(5, 595), size) ==
      Point(step(AutoPan::REACH - 5), -step(AutoPan::REACH - 5)));
  }

  TEST_CASE("gesture_follows_pan") {
    auto document = Document();
    auto rectangle = NodeId();
    {
      auto transaction = Transaction(document);
      rectangle = transaction.append(NodeId(), make_header("Rectangle",
        make_translation(100, 100)), make_rectangle_shape(50, 50));
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(800, 600));
    auto tasks = Tasks();
    tools.get_context().set_scheduler([&] (auto milliseconds, auto task) {
      tasks.emplace_back(milliseconds, std::move(task));
    });
    auto step =
      -AutoPan::get_step(Point(792, 125), Size(800, 600)).m_x;
    tools.press(PointerEvent(
      Point(125, 125), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    REQUIRE(tasks.empty());
    tools.move(make_drag(Point(400, 125)));
    tools.move(make_drag(Point(770, 125)));
    REQUIRE(tasks.empty());
    tools.move(make_drag(Point(790, 125)));
    REQUIRE(tasks.size() == 1);
    tools.move(make_drag(Point(792, 125)));
    REQUIRE(tasks.size() == 1);
    auto left = get_left(document, rectangle);
    REQUIRE(std::abs(left - 767) <= 1);
    for(auto i = 0; i != 10; ++i) {
      run(tasks);
      REQUIRE(tasks.size() == 1);
    }
    REQUIRE(tools.get_context().get_view().map(Point(0, 0)).m_x ==
      doctest::Approx(-10 * step));
    REQUIRE(std::abs(get_left(document, rectangle) - (left + 10 * step)) <=
      1);
    tools.move(make_drag(Point(400, 125)));
    run(tasks);
    REQUIRE(tasks.empty());
    REQUIRE(tools.get_context().get_view().map(Point(0, 0)).m_x ==
      doctest::Approx(-10 * step));
    tools.move(make_drag(Point(400, -40)));
    REQUIRE(tasks.size() == 1);
    tools.release(PointerEvent(
      Point(400, -40), Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    run(tasks);
    REQUIRE(tasks.empty());
    REQUIRE(tools.get_context().get_view().map(Point(0, 0)).m_y == 0);
  }

  TEST_CASE("guides_and_wires") {
    auto document = Document();
    auto rectangle = NodeId();
    {
      auto transaction = Transaction(document);
      auto artboard = Artboard();
      artboard.m_frame = Rect(100, 100, 400, 300);
      auto board =
        transaction.append(NodeId(), make_header("Board"), artboard);
      rectangle = transaction.append(board, make_header("Rectangle",
        make_translation(50, 50)), make_rectangle_shape(50, 50));
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(800, 600));
    auto tasks = Tasks();
    tools.get_context().set_scheduler([&] (auto milliseconds, auto task) {
      tasks.emplace_back(milliseconds, std::move(task));
    });
    tools.press(PointerEvent(
      Point(99, 250), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    tools.move(make_drag(Point(300, 250)));
    REQUIRE(tasks.empty());
    tools.move(make_drag(Point(795, 250)));
    REQUIRE(tasks.size() == 1);
    tools.release(PointerEvent(
      Point(795, 250), Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    run(tasks);
    REQUIRE(tasks.empty());
    tools.set_view(Matrix(), 1, Size(800, 600));
    tools.set_tool("prototype");
    editor.get_selection().select(rectangle);
    auto handle = dynamic_cast<PrototypeTool&>(
      tools.get_tool()).get_handle(tools.get_context());
    REQUIRE(handle);
    tools.press(PointerEvent(
      *handle, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    tools.move(make_drag(Point(500, 300)));
    REQUIRE(tasks.empty());
    tools.move(make_drag(Point(795, 300)));
    REQUIRE(tasks.size() == 1);
    tools.cancel();
    run(tasks);
    REQUIRE(tasks.empty());
  }
}
