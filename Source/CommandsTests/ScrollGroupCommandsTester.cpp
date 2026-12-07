#include <stdexcept>
#include <doctest/doctest.h>
#include "Rellu/Commands/History.hpp"
#include "Rellu/Commands/ScrollGroupCommands.hpp"
#include "Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

TEST_SUITE("ScrollGroupCommands") {
  TEST_CASE("viewport") {
    auto document = Document();
    auto scroll = NodeId();
    auto face = NodeId();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_scroll_group =
        ScrollGroup(ScrollDirection::VERTICAL, Size(0, 26), Point(0, 2));
      scroll = transaction.append(NodeId(),
        make_header("Scroll", make_translation(300, 150)), group);
      face = transaction.append(
        scroll, make_header("Face"), make_rectangle_shape(30, 30));
      transaction.commit();
      document.clear_history();
    }
    REQUIRE(is_scroll_group(document, scroll));
    REQUIRE(!is_scroll_group(document, face));
    auto history = History(document);
    history.execute(std::make_unique<SetScrollViewportCommand>(
      scroll, Rect(5, 7, 50, 20)));
    REQUIRE(history.get_undo_label() == "Resize Scroll Group");
    REQUIRE(*document.get(scroll).get_group()->m_scroll_group ==
      ScrollGroup(ScrollDirection::VERTICAL, Size(0, 20), Point(0, 7)));
    REQUIRE(get_world_bounds(document, face) == Rect(300, 150, 30, 30));
    REQUIRE_THROWS_AS(history.execute(
      std::make_unique<SetScrollViewportCommand>(face, Rect(0, 0, 10, 10))),
      std::invalid_argument);
  }
}
