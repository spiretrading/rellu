#include <optional>
#include <stdexcept>
#include <thread>
#include <vector>
#include <doctest/doctest.h>
#include "Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

TEST_SUITE("Bounds") {
  TEST_CASE("transforms") {
    auto document = Document();
    auto scene = build_scene(document);
    REQUIRE(get_transform(document, scene.m_artboard) ==
      make_translation(100, 50));
    REQUIRE(get_world_transform(document, scene.m_rectangle) ==
      make_translation(110, 60));
    REQUIRE(get_parent_transform(document, scene.m_rectangle) ==
      make_translation(100, 50));
    REQUIRE(get_parent_transform(document, scene.m_loose) == Matrix());
    REQUIRE(get_world_transform(document, NodeId()) == Matrix());
    require_near(get_world_transform(document, scene.m_ellipse),
      make_translation(300, 150) * make_rotation(std::numbers::pi / 6) *
        make_translation(5, 5));
    REQUIRE(get_world_transform(document, scene.m_reference) ==
      make_translation(400, 250));
  }

  TEST_CASE("reference_transform") {
    auto document = Document();
    auto scene = build_scene(document);
    {
      auto transaction = Transaction(document);
      auto reference = *document.get(scene.m_reference).get_reference();
      reference.m_transform = make_translation(5, 6);
      transaction.replace_payload(scene.m_reference, reference);
      transaction.commit();
    }
    REQUIRE(get_transform(document, scene.m_reference) ==
      make_translation(5, 6));
    REQUIRE(get_world_bounds(document, scene.m_reference) ==
      Rect(405, 256, 80, 30));
  }

  TEST_CASE("local_bounds") {
    auto document = Document();
    auto scene = build_scene(document);
    REQUIRE(get_local_bounds(document, scene.m_rectangle) ==
      Rect(0, 0, 40, 20));
    REQUIRE(get_local_bounds(document, scene.m_artboard) ==
      Rect(0, 0, 400, 300));
    REQUIRE(get_local_bounds(document, scene.m_text) == Rect(0, 0, 100, 40));
    REQUIRE(get_local_bounds(document, scene.m_mask) == Rect(0, 0, 20, 20));
    REQUIRE(!get_local_bounds(document, generate_node_id()));
    auto group = NodeId();
    {
      auto transaction = Transaction(document);
      group = transaction.append(NodeId(), make_header("Empty"), Group());
      transaction.commit();
    }
    REQUIRE(!get_local_bounds(document, group));
  }

  TEST_CASE("world_bounds") {
    auto document = Document();
    auto scene = build_scene(document);
    REQUIRE(get_world_bounds(document, scene.m_rectangle) ==
      Rect(110, 60, 40, 20));
    REQUIRE(get_world_bounds(document, scene.m_reference) ==
      Rect(400, 250, 80, 30));
    REQUIRE(get_world_bounds(document, scene.m_instance) ==
      Rect(400, 250, 80, 30));
    REQUIRE(get_world_bounds(document, scene.m_mask) ==
      Rect(150, 200, 20, 20));
    require_near(*get_world_bounds(document, scene.m_text),
      get_world_transform(document, scene.m_text).map(Rect(0, 0, 100, 40)));
    require_near(*get_world_bounds(document,
      std::vector{scene.m_rectangle, scene.m_reference}),
      Rect(110, 60, 370, 220));
  }

  TEST_CASE("hidden_descendants") {
    auto document = Document();
    auto scene = build_scene(document);
    {
      auto transaction = Transaction(document);
      auto header = document.get(scene.m_ellipse).m_header;
      header.m_is_visible = false;
      transaction.replace_header(header);
      transaction.commit();
    }
    require_near(*get_world_bounds(document, scene.m_group),
      *get_world_bounds(document, scene.m_text));
    REQUIRE(get_world_bounds(document, scene.m_ellipse));
  }

  TEST_CASE("has_local_bounds") {
    auto document = Document();
    auto scene = build_scene(document);
    auto empty = NodeId();
    auto hidden = NodeId();
    {
      auto transaction = Transaction(document);
      empty = transaction.append(scene.m_artboard, make_header("Empty"),
        Group());
      hidden = transaction.append(scene.m_artboard, make_header("Hidden"),
        Group());
      auto header = make_header("Invisible");
      header.m_is_visible = false;
      transaction.append(hidden, header, make_rectangle_shape(10, 10));
      transaction.commit();
    }
    for(auto& id : {scene.m_artboard, scene.m_group, scene.m_mask,
        scene.m_instance, scene.m_rectangle, empty, hidden}) {
      for(auto type :
          {BoundsType::GEOMETRY, BoundsType::VISUAL, BoundsType::DRAW}) {
        REQUIRE(has_local_bounds(document, id, type) ==
          get_local_bounds(document, id, type).has_value());
      }
    }
    REQUIRE(has_local_bounds(document, scene.m_group));
    REQUIRE(!has_local_bounds(document, empty));
    REQUIRE(!has_local_bounds(document, hidden));
  }

  TEST_CASE("stroke_alignment") {
    auto document = Document();
    auto scene = build_scene(document);
    REQUIRE(get_world_bounds(document, scene.m_rectangle,
      BoundsType::VISUAL) == Rect(108, 58, 44, 24));
    auto align = [&] (StrokeAlignment alignment) {
      auto transaction = Transaction(document);
      auto shape = *document.get(scene.m_rectangle).get_shape();
      shape.m_style.m_stroke->m_alignment = alignment;
      transaction.replace_payload(scene.m_rectangle, shape);
      transaction.commit();
    };
    align(StrokeAlignment::INSIDE);
    REQUIRE(get_world_bounds(document, scene.m_rectangle,
      BoundsType::VISUAL) == Rect(110, 60, 40, 20));
    align(StrokeAlignment::OUTSIDE);
    REQUIRE(get_world_bounds(document, scene.m_rectangle,
      BoundsType::VISUAL) == Rect(106, 56, 48, 28));
    REQUIRE(get_world_bounds(document, scene.m_rectangle) ==
      Rect(110, 60, 40, 20));
  }

  TEST_CASE("line") {
    auto document = Document();
    auto line = NodeId();
    {
      auto transaction = Transaction(document);
      auto shape = Shape();
      shape.m_geometry = LineShape(Point(0, 0), Point(50, 0));
      shape.m_style.m_stroke = Stroke(make_color(0, 0, 0), 2);
      line = transaction.append(NodeId(), make_header("Line"), shape);
      transaction.commit();
    }
    REQUIRE(get_world_bounds(document, line) == Rect(0, 0, 50, 0));
    REQUIRE(get_world_bounds(document, line, BoundsType::VISUAL) ==
      Rect(-1, -1, 52, 2));
  }

  TEST_CASE("scroll_group") {
    auto document = Document();
    auto outer = NodeId();
    auto scroll = NodeId();
    {
      auto transaction = Transaction(document);
      outer = transaction.append(NodeId(),
        make_header("Outer", make_translation(100, 100)), Group());
      auto group = Group();
      group.m_scroll_group =
        ScrollGroup(ScrollDirection::VERTICAL, Size(0, 50), Point(0, 10));
      scroll = transaction.append(outer, make_header("Scroll"), group);
      auto content = make_rectangle_shape(40, 200);
      content.m_style.m_stroke = Stroke(make_color(0, 0, 0), 4);
      transaction.append(scroll,
        make_header("Content", make_translation(5, 0)), content);
      transaction.commit();
    }
    REQUIRE(get_local_bounds(document, scroll) == Rect(5, 10, 40, 50));
    REQUIRE(get_world_bounds(document, scroll) == Rect(105, 110, 40, 50));
    REQUIRE(get_world_bounds(document, outer) == Rect(105, 110, 40, 50));
    REQUIRE(get_world_bounds(document, scroll, BoundsType::VISUAL) ==
      Rect(103, 110, 44, 50));
    REQUIRE(get_world_bounds(document, scroll, BoundsType::DRAW) ==
      Rect(103, 110, 44, 50));
    auto set_scroll = [&] (const ScrollGroup& role) {
      auto transaction = Transaction(document);
      auto group = *document.get(scroll).get_group();
      group.m_scroll_group = role;
      transaction.replace_payload(scroll, group);
      transaction.commit();
    };
    set_scroll(
      ScrollGroup(ScrollDirection::HORIZONTAL, Size(30, 0), Point(0, 0)));
    REQUIRE(get_local_bounds(document, scroll) == Rect(0, 0, 30, 200));
    set_scroll(
      ScrollGroup(ScrollDirection::PANNING, Size(20, 30), Point(2, 3)));
    REQUIRE(get_local_bounds(document, scroll) == Rect(2, 3, 20, 30));
    REQUIRE(get_scroll_frame(*document.get(scroll).get_group()->
      m_scroll_group, Rect(0, 0, 100, 100)) == Rect(2, 3, 20, 30));
  }

  TEST_CASE("repeat_grid") {
    auto document = Document();
    auto grid = NodeId();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      auto role = RepeatGrid();
      role.m_cell_size = Size(55, 20);
      role.m_row_count = 2;
      role.m_size = Size(48, 40);
      group.m_repeat_grid = role;
      grid = transaction.append(NodeId(),
        make_header("Grid", make_translation(100, 100)), group);
      for(auto y : {0, 20}) {
        transaction.append(grid, make_header("Cell", make_translation(0, y)),
          make_rectangle_shape(55, 20));
      }
      transaction.commit();
    }
    REQUIRE(get_local_bounds(document, grid) == Rect(0, 0, 48, 40));
    REQUIRE(get_world_bounds(document, grid, BoundsType::VISUAL) ==
      Rect(100, 100, 48, 40));
    REQUIRE(get_world_bounds(document, grid, BoundsType::DRAW) ==
      Rect(100, 100, 48, 40));
    {
      auto transaction = Transaction(document);
      auto group = *document.get(grid).get_group();
      group.m_repeat_grid->m_size = Size(70, 50);
      transaction.replace_payload(grid, std::move(group));
      transaction.commit();
    }
    REQUIRE(get_local_bounds(document, grid) == Rect(0, 0, 70, 50));
    REQUIRE(get_world_bounds(document, grid, BoundsType::VISUAL) ==
      Rect(100, 100, 70, 50));
    REQUIRE(get_world_bounds(document, grid, BoundsType::DRAW) ==
      Rect(100, 100, 55, 40));
  }

  TEST_CASE("text_measurer") {
    auto document = Document();
    auto scene = build_scene(document);
    auto measurer = [] (const Text&) {
      return Rect(0, 0, 10, 10);
    };
    REQUIRE(get_local_bounds(document, scene.m_text, BoundsType::GEOMETRY,
      measurer) == Rect(0, 0, 10, 10));
  }

  TEST_CASE("memo") {
    auto document = Document();
    auto scene = build_scene(document);
    auto count = 0;
    auto measurer = TextMeasurer([&] (const Text&) {
      ++count;
      return Rect(0, 0, 10, 10);
    });
    {
      auto memo = BoundsMemo(document);
      auto bounds = get_world_bounds(
        document, scene.m_text, BoundsType::GEOMETRY, measurer);
      REQUIRE(count == 1);
      REQUIRE(get_world_bounds(document, scene.m_text, BoundsType::GEOMETRY,
        measurer) == bounds);
      REQUIRE(count == 1);
      REQUIRE(get_local_bounds(document, scene.m_text, BoundsType::GEOMETRY,
        measurer) == Rect(0, 0, 10, 10));
      REQUIRE(count == 2);
      get_world_bounds(document, scene.m_text, BoundsType::VISUAL, measurer);
      REQUIRE(count == 3);
      auto transaction = Transaction(document);
      get_world_bounds(document, scene.m_text, BoundsType::GEOMETRY, measurer);
      REQUIRE(count == 3);
      auto header = document.get(scene.m_text).m_header;
      header.m_transform = make_translation(1, 2);
      transaction.replace_header(header);
      REQUIRE(get_world_bounds(document, scene.m_text, BoundsType::GEOMETRY,
        measurer) != bounds);
      REQUIRE(count == 4);
    }
    get_world_bounds(document, scene.m_text, BoundsType::GEOMETRY, measurer);
    REQUIRE(count == 5);
    auto other = Document();
    auto memo = BoundsMemo(other);
    get_world_bounds(document, scene.m_text, BoundsType::GEOMETRY, measurer);
    REQUIRE(count == 6);
  }

  TEST_CASE("cache") {
    auto document = Document();
    auto scene = build_scene(document);
    auto count = 0;
    auto measurer = TextMeasurer([&] (const Text&) {
      ++count;
      return Rect(0, 0, 10, 10);
    });
    auto cache = BoundsCache();
    auto measure = [&] {
      auto memo = BoundsMemo(document, cache);
      return get_world_bounds(
        document, scene.m_text, BoundsType::GEOMETRY, measurer);
    };
    auto bounds = measure();
    REQUIRE(measure() == bounds);
    REQUIRE(count == 1);
    {
      auto transaction = Transaction(document);
      auto header = document.get(scene.m_text).m_header;
      header.m_transform = make_translation(1, 2);
      transaction.replace_header(header);
      transaction.commit();
    }
    REQUIRE(measure() != bounds);
    REQUIRE(count == 2);
    document.undo();
    REQUIRE(measure() == bounds);
    REQUIRE(count == 3);
    cache.clear();
    measure();
    REQUIRE(count == 4);
  }

  TEST_CASE("cache_modifications") {
    auto document = Document();
    auto scene = build_scene(document);
    auto count = 0;
    auto measurer = TextMeasurer([&] (const Text&) {
      ++count;
      return Rect(0, 0, 10, 10);
    });
    auto cache = BoundsCache();
    auto measure = [&] (const NodeId& id) {
      auto memo = BoundsMemo(document, cache);
      return get_world_bounds(document, id, BoundsType::GEOMETRY, measurer);
    };
    auto translate = [&] (const NodeId& id, Point delta) {
      auto transaction = Transaction(document);
      auto header = document.get(id).m_header;
      header.m_transform =
        make_translation(delta.m_x, delta.m_y) * header.m_transform;
      transaction.replace_header(header);
      transaction.commit();
    };
    auto bounds = measure(scene.m_group);
    REQUIRE(count == 1);
    translate(scene.m_rectangle, Point(5, 0));
    REQUIRE(measure(scene.m_group) == bounds);
    REQUIRE(count == 1);
    translate(scene.m_ellipse, Point(-300, 0));
    bounds = measure(scene.m_group);
    REQUIRE(count == 2);
    REQUIRE(bounds == get_world_bounds(
      document, scene.m_group, BoundsType::GEOMETRY, measurer));
    REQUIRE(count == 3);
    translate(scene.m_ellipse, Point(0.1, 0.3));
    auto moved = measure(scene.m_group);
    REQUIRE(count == 3);
    REQUIRE(moved != bounds);
    REQUIRE(moved == get_world_bounds(
      document, scene.m_group, BoundsType::GEOMETRY, measurer));
  }

  TEST_CASE("cache_replayed_references") {
    auto document = Document();
    auto scene = build_scene(document);
    auto cache = BoundsCache();
    auto measure = [&] {
      auto memo = BoundsMemo(document, cache);
      return get_local_bounds(document, scene.m_instance,
        BoundsType::GEOMETRY, estimate_text_bounds);
    };
    auto resize = [&] (const NodeId& id, double width) {
      auto transaction = Transaction(document);
      transaction.replace_payload(id, make_rectangle_shape(width, 30));
      transaction.commit();
    };
    auto added = NodeId();
    {
      auto transaction = Transaction(document);
      added = transaction.append(scene.m_instance, make_header("Added"),
        make_rectangle_shape(10, 10));
      transaction.commit();
    }
    REQUIRE(measure() == Rect(0, 0, 80, 30));
    resize(added, 12);
    REQUIRE(measure() == Rect(0, 0, 80, 30));
    resize(scene.m_background, 120);
    resize(added, 14);
    REQUIRE(measure() == Rect(0, 0, 120, 30));
  }

  TEST_CASE("memo_strokes") {
    auto open = Path();
    open.move_to(Point(0, 0));
    open.line_to(Point(50, 0));
    open.line_to(Point(0, 20));
    auto closed = open;
    closed.close();
    auto moved = Path();
    moved.move_to(Point(0, 0));
    moved.line_to(Point(60, 0));
    moved.line_to(Point(0, 20));
    auto joined = open;
    joined.line_to(Point(70, 45));
    auto split = Path();
    split.move_to(Point(0, 0));
    split.line_to(Point(50, 0));
    split.move_to(Point(0, 20));
    split.line_to(Point(70, 45));
    auto document = Document();
    auto nodes = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      auto add = [&] (const Path& path, auto change) {
        auto shape = Shape();
        shape.m_geometry = PathShape(Shared(path));
        shape.m_style.m_stroke = Stroke(make_color(0, 0, 0), 4);
        change(*shape.m_style.m_stroke);
        nodes.push_back(
          transaction.append(NodeId(), make_header("Path"), shape));
      };
      add(open, [] (auto&) {});
      add(open, [] (auto& stroke) { stroke.m_width = 6; });
      add(open, [] (auto& stroke) { stroke.m_cap = StrokeCap::SQUARE; });
      add(open, [] (auto& stroke) { stroke.m_join = StrokeJoin::ROUND; });
      add(open, [] (auto& stroke) { stroke.m_miter_limit = 10; });
      add(moved, [] (auto&) {});
      add(joined, [] (auto&) {});
      add(split, [] (auto&) {});
      add(closed, [] (auto&) {});
      add(closed, [] (auto& stroke) {
        stroke.m_alignment = StrokeAlignment::OUTSIDE;
      });
      transaction.commit();
    }
    auto measure = [&] {
      auto bounds = std::vector<Rect>();
      for(auto& node : nodes) {
        bounds.push_back(
          *get_world_bounds(document, node, BoundsType::DRAW));
      }
      return bounds;
    };
    auto expected = measure();
    for(auto i = std::size_t(0); i != expected.size(); ++i) {
      for(auto j = std::size_t(0); j != i; ++j) {
        REQUIRE(expected[i] != expected[j]);
      }
    }
    auto memo = BoundsMemo(document);
    REQUIRE(measure() == expected);
    {
      auto transaction = Transaction(document);
      for(auto& node : nodes) {
        auto header = document.get(node).m_header;
        header.m_transform = make_translation(8, 16);
        transaction.replace_header(header);
      }
      transaction.commit();
    }
    for(auto& bounds : expected) {
      bounds.m_x += 8;
      bounds.m_y += 16;
    }
    auto bounds = measure();
    for(auto i = std::size_t(0); i != expected.size(); ++i) {
      require_near(bounds[i], expected[i]);
    }
  }

  TEST_CASE("cache_edited_strokes") {
    auto document = Document();
    auto scene = build_scene(document);
    auto cache = BoundsCache();
    auto measured = std::vector<Rect>();
    auto measure = [&] {
      auto bounds =
        *get_world_bounds(document, scene.m_rectangle, BoundsType::DRAW);
      auto memo = BoundsMemo(document, cache);
      REQUIRE(get_world_bounds(
        document, scene.m_rectangle, BoundsType::DRAW) == bounds);
      return bounds;
    };
    auto edit = [&] (auto change) {
      auto transaction = Transaction(document);
      auto shape = *document.get(scene.m_rectangle).get_shape();
      change(shape);
      transaction.replace_payload(scene.m_rectangle, shape);
      transaction.commit();
    };
    measured.push_back(measure());
    edit([] (auto& shape) { shape.m_style.m_stroke->m_width = 10; });
    measured.push_back(measure());
    edit([] (auto& shape) {
      shape.m_style.m_stroke->m_alignment = StrokeAlignment::OUTSIDE;
    });
    measured.push_back(measure());
    edit([] (auto& shape) {
      shape.m_geometry = RectangleShape(Rect(0, 0, 40, 25));
    });
    measured.push_back(measure());
    for(auto i = std::size_t(1); i != measured.size(); ++i) {
      REQUIRE(measured[i] != measured[i - 1]);
    }
    for(auto i = measured.size() - 1; i != 0; --i) {
      document.undo();
      REQUIRE(measure() == measured[i - 1]);
    }
  }

  TEST_CASE("cache_structure") {
    auto document = Document();
    auto scene = build_scene(document);
    auto cache = BoundsCache();
    auto measure = [&] (const NodeId& id) {
      auto memo = BoundsMemo(document, cache);
      return get_world_bounds(document, id);
    };
    auto group = measure(scene.m_group);
    auto transaction = Transaction(document);
    transaction.move(scene.m_ellipse, scene.m_artboard, 0);
    auto moved = measure(scene.m_group);
    REQUIRE(moved != group);
    REQUIRE(moved == get_world_bounds(document, scene.m_group));
    auto header = document.get(scene.m_text).m_header;
    header.m_transform = make_translation(20, 30);
    transaction.replace_header(header);
    REQUIRE(measure(scene.m_group) == get_world_bounds(document, scene.m_group));
    header.m_transform = make_translation(40, 50);
    transaction.replace_header(header);
    REQUIRE(measure(scene.m_group) == get_world_bounds(document, scene.m_group));
    transaction.remove(scene.m_text);
    REQUIRE(!measure(scene.m_group));
  }

  TEST_CASE("cache_references") {
    auto document = Document();
    auto scene = build_scene(document);
    auto cache = BoundsCache();
    auto measure = [&] (const NodeId& id) {
      auto memo = BoundsMemo(document, cache);
      return get_world_bounds(document, id);
    };
    auto bounds = measure(scene.m_instance);
    {
      auto transaction = Transaction(document);
      transaction.replace_payload(
        scene.m_background, make_rectangle_shape(120, 30));
      transaction.commit();
    }
    auto resized = measure(scene.m_instance);
    REQUIRE(resized != bounds);
    REQUIRE(resized == get_world_bounds(document, scene.m_instance));
    document.undo();
    REQUIRE(measure(scene.m_instance) == bounds);
  }

  TEST_CASE("cache_measurer") {
    auto document = Document();
    auto scene = build_scene(document);
    auto measurer = TextMeasurer([] (const Text&) {
      return Rect(0, 0, 10, 10);
    });
    auto other = TextMeasurer([] (const Text&) {
      return Rect(0, 0, 20, 20);
    });
    auto cache = BoundsCache();
    auto memo = BoundsMemo(document, cache, measurer);
    REQUIRE(get_local_bounds(document, scene.m_text, BoundsType::GEOMETRY,
      measurer) == Rect(0, 0, 10, 10));
    REQUIRE(get_local_bounds(document, scene.m_text, BoundsType::GEOMETRY,
      other) == Rect(0, 0, 20, 20));
    REQUIRE(get_local_bounds(document, scene.m_text, BoundsType::GEOMETRY,
      measurer) == Rect(0, 0, 10, 10));
  }

  TEST_CASE("node_measurements") {
    auto document = Document();
    auto nodes = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      for(auto i = 0; i != 100; ++i) {
        auto group = transaction.append(NodeId(),
          make_header("Group", make_translation(0, i)), Group());
        transaction.append(group, make_header("Shape"),
          make_rectangle_shape(10 + i, 20));
        if(i % 3 == 0) {
          transaction.append(group,
            make_header("Text", make_translation(0, 20)), Text());
        }
        nodes.push_back(group);
      }
      transaction.commit();
    }
    auto count = 0;
    auto thread = std::this_thread::get_id();
    auto is_same_thread = true;
    auto measurer = TextMeasurer([&] (const Text&) {
      ++count;
      is_same_thread =
        is_same_thread && std::this_thread::get_id() == thread;
      return Rect(0, 0, 5, 10);
    });
    auto cache = BoundsCache();
    auto memo = BoundsMemo(document, cache);
    auto measure = [&] {
      auto bounds = std::vector<std::optional<Rect>>(nodes.size());
      measure_nodes(document, nodes.size(), measurer,
        [&] (auto i, const auto& measurer) {
          bounds[i] = get_local_bounds(
            document, nodes[i], BoundsType::GEOMETRY, measurer);
        });
      return bounds;
    };
    auto bounds = measure();
    REQUIRE(count == 34);
    REQUIRE(is_same_thread);
    for(auto i = std::size_t(0); i != nodes.size(); ++i) {
      REQUIRE(bounds[i] == Rect(0, 0, 10.0 + i, i % 3 == 0 ? 30 : 20));
      REQUIRE(get_local_bounds(document, nodes[i], BoundsType::GEOMETRY,
        measurer) == bounds[i]);
    }
    REQUIRE(count == 68);
    REQUIRE(measure() == bounds);
    REQUIRE(count == 68);
    REQUIRE_THROWS_AS(measure_nodes(document, nodes.size(), measurer,
      [&] (auto i, const auto&) {
        document.get(i == 70 ? NodeId() : nodes[i]);
      }), std::out_of_range);
  }

  TEST_CASE("text_estimate") {
    auto text = make_text(u"Hello\nHi");
    REQUIRE(estimate_text_bounds(text) == Rect(0, 0, 100, 40));
    text.m_frame = AutoHeightFrame(80);
    require_near(estimate_text_bounds(text), Rect(0, 0, 80, 2 * 1.2 * 14));
    text.m_frame = PositionedFrame();
    require_near(estimate_text_bounds(text),
      Rect(0, -0.8 * 14, 5 * 0.5 * 14, 2 * 1.2 * 14));
    text.m_paragraph_style.m_alignment = TextAlignment::RIGHT;
    require_near(estimate_text_bounds(text),
      Rect(-5 * 0.5 * 14, -0.8 * 14, 5 * 0.5 * 14, 2 * 1.2 * 14));
  }

  TEST_CASE("rect_mapping") {
    REQUIRE(make_rect_mapping(Rect(0, 0, 10, 10), Rect(5, 5, 20, 40)) ==
      Matrix(2, 0, 0, 4, 5, 5));
    REQUIRE(make_rect_mapping(Rect(10, 0, 0, 10), Rect(20, 0, 0, 20)) ==
      Matrix(1, 0, 0, 2, 10, 0));
    REQUIRE(make_rect_mapping(Rect(10, 0, 1e-14, 10), Rect(20, 0, 1e-5, 20)) ==
      Matrix(1, 0, 0, 2, 10, 0));
  }
}
