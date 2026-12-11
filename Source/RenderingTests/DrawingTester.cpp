#include <algorithm>
#include <memory>
#include <utility>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Geometry/Shapes.hpp"
#include "Rellu/Rendering/Drawing.hpp"

using namespace Rellu;

namespace {
  auto share(Path path) {
    return std::make_shared<const Path>(std::move(path));
  }

  DrawCommand make_fill(const Rect& rect,
      std::optional<Rect> clip = std::nullopt) {
    return FillCommand(share(make_rectangle(rect)), Matrix(),
      SolidPaint(make_color(255, 0, 0)), clip);
  }

  BeginLayerCommand make_shadow(Point offset, double radius) {
    auto layer = BeginLayerCommand();
    layer.m_drop_shadows.push_back(
      Shadow(offset, radius, make_color(0, 0, 0, 0.5)));
    return layer;
  }

  auto make_list(std::vector<DrawCommand> commands) {
    return std::make_shared<const DrawList>(std::move(commands));
  }

  bool is_touching(const std::vector<DrawRegion>& regions, const Rect& rect) {
    return std::any_of(regions.begin(), regions.end(),
      [&] (const auto& region) {
        return region.m_minimum_scale <= 1 && region.m_maximum_scale >= 1 &&
          region.m_bounds.intersects(rect);
      });
  }
}

TEST_SUITE("Drawing") {
  TEST_CASE("huge_pixels") {
    auto region = DrawRegion(Rect(-1e12, -1e12, 2e12, 2e12), 4);
    auto pixels = to_pixels(region, make_scale(8, 8));
    REQUIRE(pixels.width() > 0);
    REQUIRE(pixels.height() > 0);
    auto frame = QRect(0, 0, 100, 100);
    REQUIRE((pixels & frame) == frame);
    REQUIRE(pixels.intersects(frame));
  }

  TEST_CASE("query") {
    auto first = make_list({make_fill(Rect(0, 0, 10, 10)),
      make_fill(Rect(100, 0, 10, 10)), make_shadow(Point(0, 40), 2),
      make_fill(Rect(200, 0, 10, 10)), EndLayerCommand()});
    auto second = make_list({make_fill(Rect(0, 100, 10, 10))});
    auto drawing = Drawing();
    drawing.set_lists({first, second});
    REQUIRE(drawing.get_lists().size() == 2);
    auto commands = DrawSequence();
    auto area = drawing.query(Rect(95, 0, 20, 20), 1, commands);
    REQUIRE(area == Rect(95, 0, 20, 20));
    REQUIRE(commands == DrawSequence({&(*first)[1]}));
    drawing.query(Rect(195, 35, 30, 20), 1, commands);
    REQUIRE(commands ==
      DrawSequence({&(*first)[2], &(*first)[3], &(*first)[4]}));
    drawing.query(Rect(0, 0, 300, 300), 1, commands);
    REQUIRE(commands == DrawSequence({&(*first)[0], &(*first)[1],
      &(*first)[2], &(*first)[3], &(*first)[4], &(*second)[0]}));
    drawing.query(Rect(500, 500, 1, 1), 1, commands);
    REQUIRE(commands.empty());
  }

  TEST_CASE("backdrop") {
    auto list = make_list({make_fill(Rect(0, 0, 100, 100)),
      make_fill(Rect(300, 0, 10, 10)), BackdropBlurCommand(
        share(make_rectangle(Rect(40, 40, 20, 20))), Matrix(), 4, 0,
        std::nullopt)});
    auto drawing = Drawing();
    drawing.set_lists({list});
    auto commands = DrawSequence();
    auto area = drawing.query(Rect(55, 55, 2, 2), 1, commands);
    REQUIRE(area.contains(Rect(28, 28, 44, 44)));
    REQUIRE(commands == DrawSequence({&(*list)[0], &(*list)[2]}));
  }

  TEST_CASE("backdrop_rounding") {
    auto list = make_list({make_fill(Rect(0, 0, 1000, 100)),
      BackdropBlurCommand(share(make_rectangle(
        Rect(93.31238252043201, 0, 8.85411955930974, 10))), Matrix(), 2, 0,
        std::nullopt)});
    auto drawing = Drawing();
    drawing.set_lists({list});
    auto commands = DrawSequence();
    auto area = drawing.query(
      Rect(-476.3902220238647, 0, 32.29432526689901, 10), 0.136183395,
      commands);
    REQUIRE(area.get_right() > 651.55);
    REQUIRE(area.get_left() == -476.3902220238647);
    REQUIRE(commands == DrawSequence({&(*list)[0], &(*list)[1]}));
  }

  TEST_CASE("readers") {
    auto blur = [] (const Rect& rect) {
      return BackdropBlurCommand(share(make_rectangle(rect)), Matrix(), 2, 0,
        std::nullopt);
    };
    auto first = make_list({make_fill(Rect(0, 0, 400, 100)),
      blur(Rect(0, 0, 50, 50)), blur(Rect(40, 0, 50, 50))});
    auto second = make_list({blur(Rect(300, 0, 50, 50)),
      make_shadow(Point(0, 0), 2), blur(Rect(150, 0, 50, 50)),
      EndLayerCommand()});
    auto drawing = Drawing();
    drawing.set_lists({first, second});
    auto readers = drawing.get_readers(
      {DrawRegion(Rect(10, 10, 5, 5), 0)}, 100);
    REQUIRE(readers.size() == 2);
    REQUIRE(is_touching(readers, Rect(0, 0, 50, 50)));
    REQUIRE(is_touching(readers, Rect(80, 0, 10, 50)));
    REQUIRE(!is_touching(readers, Rect(150, 0, 50, 50)));
    REQUIRE(!is_touching(readers, Rect(300, 0, 50, 50)));
    REQUIRE(drawing.get_readers(
      {DrawRegion(Rect(160, 10, 5, 5), 0)}, 100).empty());
    REQUIRE(drawing.get_readers(
      {DrawRegion(Rect(310, 10, 5, 5), 0)}, 100).size() == 1);
  }

  TEST_CASE("damage") {
    auto a = make_fill(Rect(0, 0, 10, 10));
    auto c = make_fill(Rect(0, 200, 10, 10));
    auto first = make_list({a, make_fill(Rect(100, 0, 10, 10))});
    auto second = make_list({c});
    auto drawing = Drawing();
    auto damage = drawing.set_lists({first, second});
    REQUIRE(is_touching(damage, Rect(0, 0, 10, 10)));
    REQUIRE(is_touching(damage, Rect(0, 200, 10, 10)));
    auto edited = make_list({a, make_fill(Rect(150, 0, 10, 10))});
    damage = drawing.set_lists({edited, second});
    REQUIRE(is_touching(damage, Rect(100, 0, 10, 10)));
    REQUIRE(is_touching(damage, Rect(150, 0, 10, 10)));
    REQUIRE(!is_touching(damage, Rect(0, 0, 10, 10)));
    REQUIRE(!is_touching(damage, Rect(0, 200, 10, 10)));
    damage = drawing.set_lists({second});
    REQUIRE(is_touching(damage, Rect(0, 0, 10, 10)));
    REQUIRE(!is_touching(damage, Rect(0, 200, 10, 10)));
    REQUIRE(drawing.set_lists({second}).empty());
    damage = drawing.set_lists({make_list({c}), second});
    REQUIRE(is_touching(damage, Rect(0, 200, 10, 10)));
  }

  TEST_CASE("subpath_damage") {
    auto make_rows = [] (double width) {
      auto path = Path();
      for(auto& rect : {Rect(0, 0, 40, 10), Rect(0, 100, width, 10),
          Rect(0, 200, 40, 10)}) {
        path.move_to(rect.get_top_left());
        path.line_to(Point(rect.get_right(), rect.get_top()));
        path.line_to(rect.get_bottom_right());
        path.line_to(Point(rect.get_left(), rect.get_bottom()));
        path.close();
      }
      return make_list({FillCommand(share(std::move(path)), Matrix(),
        SolidPaint(make_color(0, 0, 0)))});
    };
    auto drawing = Drawing();
    drawing.set_lists({make_rows(40)});
    auto damage = drawing.set_lists({make_rows(60)});
    REQUIRE(is_touching(damage, Rect(0, 100, 60, 10)));
    REQUIRE(!is_touching(damage, Rect(0, 0, 40, 10)));
    REQUIRE(!is_touching(damage, Rect(0, 200, 40, 10)));
    REQUIRE(drawing.set_lists({make_rows(60)}).empty());
    damage = drawing.set_lists({make_list({FillCommand(
      share(make_rectangle(Rect(0, 0, 40, 210))), Matrix(),
      SolidPaint(make_color(0, 0, 0)))})});
    REQUIRE(is_touching(damage, Rect(0, 0, 40, 10)));
    REQUIRE(is_touching(damage, Rect(0, 200, 40, 10)));
    auto make_layer = [&] (double width, double shadow) {
      auto layer = BeginLayerCommand();
      layer.m_opacity = 0.5;
      if(shadow != 0) {
        layer.m_drop_shadows.push_back(
          Shadow(Point(0, shadow), 2, make_color(0, 0, 0, 0.5)));
      }
      auto rows = make_rows(width);
      return make_list({layer, make_fill(Rect(300, 0, 10, 10)),
        rows->front(), EndLayerCommand()});
    };
    drawing.set_lists({make_layer(40, 0)});
    damage = drawing.set_lists({make_layer(60, 0)});
    REQUIRE(is_touching(damage, Rect(0, 100, 60, 10)));
    REQUIRE(!is_touching(damage, Rect(0, 0, 40, 10)));
    REQUIRE(!is_touching(damage, Rect(300, 0, 10, 10)));
    drawing.set_lists({make_layer(40, 50)});
    damage = drawing.set_lists({make_layer(60, 50)});
    REQUIRE(is_touching(damage, Rect(0, 100, 60, 10)));
    REQUIRE(is_touching(damage, Rect(0, 150, 60, 10)));
    REQUIRE(!is_touching(damage, Rect(0, 0, 40, 10)));
    REQUIRE(!is_touching(damage, Rect(300, 0, 10, 10)));
  }

  TEST_CASE("stroke_damage") {
    auto outline = share(make_rectangle(Rect(0, 49, 100, 2)));
    auto make_line = [] (bool is_dashed) {
      auto line = Path();
      line.move_to(Point(0, 50));
      if(is_dashed) {
        line.line_to(Point(40, 50));
        line.move_to(Point(60, 50));
      }
      line.line_to(Point(100, 50));
      return share(std::move(line));
    };
    auto solid = make_line(false);
    auto make_stroke = [&] (std::shared_ptr<const Path> line, double width) {
      return make_list({FillCommand(outline, Matrix(),
        SolidPaint(make_color(0, 0, 0)), std::nullopt,
        StrokeLine(std::move(line), width, StrokeCap::BUTT))});
    };
    auto drawing = Drawing();
    drawing.set_lists({make_stroke(solid, 1)});
    REQUIRE(drawing.set_lists({make_stroke(solid, 1)}).empty());
    auto damage = drawing.set_lists({make_stroke(solid, 0.5)});
    REQUIRE(is_touching(damage, Rect(0, 49, 100, 2)));
    damage = drawing.set_lists({make_stroke(make_line(true), 0.5)});
    REQUIRE(is_touching(damage, Rect(0, 49, 100, 2)));
  }

  TEST_CASE("clipped_stroke_damage") {
    auto make_border = [] (double top, bool is_stroke) {
      auto stroke = std::optional<StrokeLine>();
      if(is_stroke) {
        auto line = Path();
        line.move_to(Point(0, top + 0.5));
        line.line_to(Point(100, top + 0.5));
        stroke.emplace(share(std::move(line)), 1, StrokeCap::BUTT);
      }
      auto layer = BeginLayerCommand();
      layer.m_opacity = 0.5;
      return make_list({layer, FillCommand(
        share(make_rectangle(Rect(0, top, 100, 1))), Matrix(),
        SolidPaint(make_color(0, 0, 0)), Rect(0, 0, 100, 50), stroke),
        EndLayerCommand()});
    };
    auto edge = Rect(90, 49, 5, 2);
    auto drawing = Drawing();
    REQUIRE(is_touching(drawing.set_lists({make_border(50, true)}), edge));
    auto commands = DrawSequence();
    drawing.query(edge, 1, commands);
    REQUIRE(commands.size() == 3);
    drawing.query(Rect(0, 0, 100, 10), 1, commands);
    REQUIRE(commands.empty());
    REQUIRE(is_touching(drawing.set_lists({make_border(20, true)}), edge));
    drawing.set_lists({});
    REQUIRE(drawing.set_lists({make_border(50, false)}).empty());
  }

  TEST_CASE("bounds") {
    auto drawing = Drawing();
    REQUIRE(drawing.get_bounds().is_empty());
    drawing.set_lists({make_list({make_fill(Rect(0, 0, 10, 10), Rect(5, 5,
      100, 100)), make_shadow(Point(50, 50), 4),
      make_fill(Rect(20, 0, 10, 10)), EndLayerCommand()})});
    REQUIRE(drawing.get_bounds() == Rect(5, 0, 25, 10));
    REQUIRE(drawing.get_region(0).m_bounds.contains(Rect(70, 50, 10, 10)));
  }

  TEST_CASE("bounds_hint") {
    auto fill = FillCommand(share(make_rectangle(Rect(0, 0, 10, 10))),
      make_scale(2, 2), SolidPaint(make_color(255, 0, 0)), std::nullopt,
      std::nullopt, Rect(1, 2, 3, 4));
    auto drawing = Drawing();
    drawing.set_lists({make_list({fill})});
    REQUIRE(drawing.get_bounds() == Rect(2, 4, 6, 8));
    REQUIRE(drawing.get_region(0).m_bounds == Rect(2, 4, 6, 8));
  }

  TEST_CASE("pixels") {
    auto region = DrawRegion(Rect(1.5, 2.25, 3, 4), 2);
    REQUIRE(to_pixels(region, make_translation(1, 0) * make_scale(2, 2)) ==
      QRect(2, 2, 10, 13));
    REQUIRE(to_pixels(DrawRegion(Rect(0, 0, 0, 0), 2), Matrix()).isEmpty());
  }
}
