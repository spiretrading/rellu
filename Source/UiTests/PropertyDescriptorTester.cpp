#include <numbers>
#include <optional>
#include <string>
#include <variant>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Geometry/SvgPath.hpp"
#include "Rellu/Ui/PropertyDescriptor.hpp"
#include "TestDocument.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  QString get_text(
      const std::vector<PropertyDescriptor>& properties, const char* path) {
    auto property = find_property(properties, path);
    REQUIRE(property);
    return to_text(property->m_value);
  }

  bool is_read_only(
      const std::vector<PropertyDescriptor>& properties, const char* path) {
    auto property = find_property(properties, path);
    REQUIRE(property);
    return property->m_is_read_only;
  }

  std::vector<std::string> get_sections(
      const std::vector<PropertyDescriptor>& properties) {
    auto paths = std::vector<std::string>();
    for(auto& property : properties) {
      paths.push_back(property.m_path);
    }
    return paths;
  }

  NodeId add_shape(Document& document, const NodeId& parent,
      ShapeGeometry geometry) {
    auto shape = Shape();
    shape.m_geometry = std::move(geometry);
    auto transaction = Transaction(document);
    auto id = transaction.append(parent, make_header("Shape"), shape);
    transaction.commit();
    return id;
  }
}

TEST_SUITE("PropertyDescriptor") {
  TEST_CASE("artboard") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto properties = extract_properties(document, ids.m_artboard);
    REQUIRE(get_sections(properties) == std::vector<std::string>({"align",
      "boolean", "component", "transform", "layout", "scrolling", "appearance",
      "fill", "grid"}));
    REQUIRE(get_text(properties, "transform.x") == "100");
    REQUIRE(get_text(properties, "transform.y") == "50");
    REQUIRE(get_text(properties, "transform.width") == "375");
    REQUIRE(get_text(properties, "transform.height") == "812");
    REQUIRE(get_text(properties, "transform.orientation") == "Portrait");
    REQUIRE(!find_property(properties, "transform.rotation"));
    REQUIRE(get_text(properties, "layout.responsive") == "Yes");
    REQUIRE(get_text(properties, "scrolling.type") == "None");
    REQUIRE(!find_property(properties, "appearance.opacity"));
    REQUIRE(get_text(properties, "fill") == "Solid");
    REQUIRE(get_text(properties, "fill.color") == "#FFFFFF");
    REQUIRE(get_text(properties, "grid.visible") == "No");
    REQUIRE(get_text(properties, "grid.type") == "Layout");
  }

  TEST_CASE("orientation") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto resize = [&] (Rect frame, std::optional<double> viewport) {
      auto transaction = Transaction(document);
      auto artboard = *document.get(ids.m_artboard).get_artboard();
      artboard.m_frame = frame;
      artboard.m_viewport_height = viewport;
      transaction.replace_payload(ids.m_artboard, artboard);
      transaction.commit();
      return get_text(extract_properties(document, ids.m_artboard),
        "transform.orientation");
    };
    REQUIRE(resize(Rect(0, 0, 375, 2000), 300) == "Landscape");
    REQUIRE(resize(Rect(0, 0, 375, 2000), 812) == "Portrait");
    REQUIRE(resize(Rect(0, 0, 400, 400), std::nullopt) == "Square");
    REQUIRE(resize(Rect(0, 0, 500, 400), std::nullopt) == "Landscape");
  }

  TEST_CASE("common_transform") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto first = add_shape(
      document, ids.m_artboard, RectangleShape(Rect(0, 0, 40, 30)));
    auto second = add_shape(
      document, ids.m_artboard, RectangleShape(Rect(100, 50, 40.001, 20)));
    auto properties =
      extract_common_properties(document, std::vector{first, second});
    REQUIRE(get_text(properties, "transform.x") == "0");
    REQUIRE(get_text(properties, "transform.y") == "0");
    REQUIRE(!find_property(properties, "transform.x")->m_is_mixed);
    REQUIRE(get_text(properties, "transform.width") == "40");
    REQUIRE(std::get<double>(find_property(properties,
      "transform.width")->m_value) == doctest::Approx(40.001).epsilon(1e-9));
    REQUIRE(!find_property(properties, "transform.width")->m_is_mixed);
    REQUIRE(find_property(properties, "transform.height")->m_is_mixed);
    REQUIRE(!find_property(properties, "transform.rotation")->m_is_mixed);
  }

  TEST_CASE("common_values") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto add = [&] (CornerRadii radii, double opacity) {
      auto id = add_shape(document, ids.m_artboard,
        RectangleShape(Rect(0, 0, 40, 30), radii));
      auto transaction = Transaction(document);
      auto header = document.get(id).m_header;
      header.m_opacity = opacity;
      transaction.replace_header(header);
      transaction.commit();
      return id;
    };
    auto first = add(CornerRadii(1, 1, 2, 2), 0.501);
    auto second = add(CornerRadii(2, 2, 1, 1), 0.504);
    auto third = add(CornerRadii(1, 1.004, 1, 1), 0.125);
    auto fourth = add(CornerRadii(1, 1, 1, 1), 0.13);
    auto get_value = [] (const std::vector<PropertyDescriptor>& properties,
        const char* path) {
      return std::get<double>(find_property(properties, path)->m_value);
    };
    auto properties =
      extract_common_properties(document, std::vector{first, second});
    REQUIRE(!find_property(properties, "appearance.opacity")->m_is_mixed);
    REQUIRE(get_value(properties, "appearance.opacity") == 0.504);
    REQUIRE(get_text(properties, "geometry.radii") ==
      "Same radius for all corners");
    REQUIRE(find_property(properties, "geometry.radii.all")->m_is_mixed);
    properties =
      extract_common_properties(document, std::vector{second, third});
    REQUIRE(find_property(properties, "appearance.opacity")->m_is_mixed);
    REQUIRE(get_value(properties, "appearance.opacity") == 0.504);
    REQUIRE(get_text(properties, "geometry.radii") ==
      "Different radius for each corner");
    properties =
      extract_common_properties(document, std::vector{third, fourth});
    REQUIRE(!find_property(properties, "appearance.opacity")->m_is_mixed);
    REQUIRE(get_value(properties, "appearance.opacity") == 0.13);
    REQUIRE(!find_property(properties, "geometry.radii.top_right")->
      m_is_mixed);
    REQUIRE(get_value(properties, "geometry.radii.top_right") == 1);
    REQUIRE(get_text(properties, "geometry.radii") ==
      "Same radius for all corners");
    auto text = make_text(u"Larger");
    text.m_base_style.m_font.m_size = 14.004;
    text.m_runs.front().m_style = text.m_base_style;
    auto transaction = Transaction(document);
    auto larger = transaction.append(ids.m_artboard, make_header(""), text);
    transaction.commit();
    properties =
      extract_common_properties(document, std::vector{ids.m_label, larger});
    REQUIRE(!find_property(properties, "text.size")->m_is_mixed);
    REQUIRE(get_value(properties, "text.size") == 14);
  }

  TEST_CASE("group_default_stroke") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto set_strokes = [&] (bool is_enabled) {
      auto transaction = Transaction(document);
      auto shape = *document.get(ids.m_background).get_shape();
      shape.m_style.m_stroke = Stroke(make_color(0xDB, 0xDB, 0xDB), 1);
      shape.m_style.m_stroke->m_is_enabled = is_enabled;
      transaction.replace_payload(ids.m_background, shape);
      auto text = *document.get(ids.m_label).get_text();
      text.m_style.m_stroke = Stroke(make_color(0x20, 0x40, 0x60), 1);
      text.m_style.m_stroke->m_is_enabled = false;
      transaction.replace_payload(ids.m_label, text);
      transaction.commit();
    };
    set_strokes(false);
    auto properties = extract_properties(document, ids.m_card);
    auto color = find_property(properties, "stroke.color");
    REQUIRE(color);
    REQUIRE(!color->m_is_mixed);
    REQUIRE(color->m_value == PropertyValue(make_color(0x70, 0x70, 0x70)));
    set_strokes(true);
    properties = extract_properties(document, ids.m_card);
    REQUIRE(find_property(properties, "stroke.color")->m_is_mixed);
  }

  TEST_CASE("group") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto properties = extract_properties(document, ids.m_card);
    REQUIRE(get_sections(properties) == std::vector<std::string>({"align",
      "boolean", "component", "transform", "layout", "appearance", "fill",
      "stroke", "export"}));
    REQUIRE(find_property(properties, "component")->m_label == "Component");
    REQUIRE(get_text(properties, "transform.x") == "10");
    REQUIRE(get_text(properties, "transform.y") == "20");
    REQUIRE(get_text(properties, "transform.width") == "200");
    REQUIRE(get_text(properties, "transform.height") == "50");
    REQUIRE(get_text(properties, "transform.rotation") == "0");
    REQUIRE(get_text(properties, "transform.scroll") == "None");
    REQUIRE(get_text(properties, "appearance.opacity") == "1");
    REQUIRE(get_text(properties, "appearance.blend_mode") == "Pass Through");
    REQUIRE(find_property(properties, "fill")->m_is_mixed);
    REQUIRE(!is_read_only(properties, "fill.enabled"));
    REQUIRE(get_text(properties, "stroke.enabled") == "No");
    REQUIRE(get_text(properties, "export.marked") == "No");
  }

  TEST_CASE("scroll_group") {
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      auto group = *document.get(ids.m_card).get_group();
      group.m_scroll_group =
        ScrollGroup(ScrollDirection::VERTICAL, Size(0, 30), Point(0, 5));
      transaction.replace_payload(ids.m_card, group);
      transaction.commit();
    }
    auto properties = extract_properties(document, ids.m_card);
    REQUIRE(get_text(properties, "transform.x") == "10");
    REQUIRE(get_text(properties, "transform.y") == "25");
    REQUIRE(get_text(properties, "transform.width") == "200");
    REQUIRE(get_text(properties, "transform.height") == "30");
    REQUIRE(is_read_only(properties, "transform.width"));
    REQUIRE(!is_read_only(properties, "transform.height"));
    REQUIRE(is_read_only(properties, "transform.lock_aspect"));
    REQUIRE(get_text(properties, "transform.scroll") == "Vertical");
    REQUIRE(!find_property(properties, "layout.padding"));
    REQUIRE(!find_property(properties, "layout.stack"));
    properties = extract_common_properties(
      document, std::vector{ids.m_card, ids.m_ellipse});
    REQUIRE(get_text(properties, "transform.scroll") == "None");
    REQUIRE(is_read_only(properties, "transform.lock_aspect"));
    properties = extract_properties(document, ids.m_ellipse);
    REQUIRE(!is_read_only(properties, "transform.lock_aspect"));
  }

  TEST_CASE("component_instance") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto properties = extract_properties(document, ids.m_instance);
    REQUIRE(find_property(properties, "component")->m_label ==
      "Component (Instance)");
    REQUIRE(get_text(properties, "component.name") == "Button");
    REQUIRE(get_text(properties, "component.state") == "Default State");
    REQUIRE(get_text(properties, "transform.width") == "80");
    REQUIRE(get_text(properties, "fill.color") == "#0000FF");
  }

  TEST_CASE("shape") {
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      auto header = document.get(ids.m_background).m_header;
      header.m_opacity = 0.5;
      header.m_blend_mode = BlendMode::MULTIPLY;
      header.m_transform = make_translation(4, 6) * make_rotation(0.5) *
        make_scale(2, 3);
      transaction.replace_header(header);
      auto shape = *document.get(ids.m_background).get_shape();
      shape.m_style.m_effects.push_back(
        DropShadow(Point(0, 3), 6, make_color(0, 0, 0, 0.25)));
      shape.m_style.m_effects.push_back(Blur(8, 0, 1, true));
      transaction.replace_payload(ids.m_background, shape);
      transaction.commit();
    }
    auto properties = extract_properties(document, ids.m_background);
    REQUIRE(get_sections(properties) == std::vector<std::string>({"align",
      "boolean", "component", "transform", "layout", "appearance", "geometry",
      "fill", "stroke", "effects", "export"}));
    REQUIRE(get_text(properties, "transform.x") == "-57.91");
    REQUIRE(get_text(properties, "transform.y") == "26");
    REQUIRE(get_text(properties, "transform.width") == "100");
    REQUIRE(get_text(properties, "transform.rotation") == "28.65");
    REQUIRE(!find_property(properties, "transform.fixed_position"));
    REQUIRE(get_text(properties, "appearance.opacity") == "0.5");
    REQUIRE(get_text(properties, "appearance.blend_mode") == "Multiply");
    REQUIRE(get_text(properties, "geometry.radii") ==
      "Same radius for all corners");
    REQUIRE(get_text(properties, "geometry.radii.all") == "0");
    REQUIRE(get_text(properties, "fill") == "Solid");
    REQUIRE(get_text(properties, "fill.enabled") == "Yes");
    REQUIRE(get_text(properties, "fill.color") == "#FF0000");
    REQUIRE(get_text(properties, "stroke.enabled") == "No");
    REQUIRE(get_text(properties, "stroke.color") == "#707070");
    REQUIRE(get_text(properties, "stroke.width") == "1");
    REQUIRE(get_text(properties, "stroke.alignment") == "Center");
    REQUIRE(get_text(properties, "effects.inner_shadow") == "No");
    REQUIRE(!find_property(properties, "effects.inner_shadow.x"));
    REQUIRE(get_text(properties, "effects.drop_shadow") == "Yes");
    REQUIRE(get_text(properties, "effects.drop_shadow.x") == "0");
    REQUIRE(get_text(properties, "effects.drop_shadow.y") == "3");
    REQUIRE(get_text(properties, "effects.drop_shadow.blur") == "6");
    REQUIRE(get_text(properties, "effects.drop_shadow.color") ==
      "#000000 25%");
    REQUIRE(get_text(properties, "effects.blur") == "Yes");
    REQUIRE(get_text(properties, "effects.blur.type") == "Background Blur");
    REQUIRE(get_text(properties, "effects.blur.amount") == "8");
    REQUIRE(get_text(properties, "export.marked") == "No");
  }

  TEST_CASE("ellipse") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto properties = extract_properties(document, ids.m_ellipse);
    REQUIRE(get_sections(properties) == std::vector<std::string>({"align",
      "boolean", "component", "transform", "layout", "appearance", "fill",
      "stroke", "effects", "export"}));
    REQUIRE(get_text(properties, "transform.x") == "0");
    REQUIRE(get_text(properties, "transform.width") == "10");
    REQUIRE(get_text(properties, "transform.height") == "6");
    REQUIRE(get_text(properties, "fill") == "None");
    REQUIRE(get_text(properties, "fill.enabled") == "No");
    REQUIRE(!find_property(properties, "fill.color"));
  }

  TEST_CASE("line") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto line = add_shape(
      document, ids.m_artboard, LineShape(Point(0, 0), Point(200, 40)));
    auto properties = extract_properties(document, line);
    REQUIRE(get_sections(properties) == std::vector<std::string>({"align",
      "boolean", "component", "transform", "layout", "appearance", "stroke",
      "effects", "export"}));
    REQUIRE(is_read_only(properties, "stroke.alignment"));
    REQUIRE(is_read_only(properties, "stroke.join"));
    REQUIRE(!is_read_only(properties, "stroke.cap"));
    REQUIRE(!find_property(properties, "effects.inner_shadow"));
    REQUIRE(find_property(properties, "effects.drop_shadow"));
    auto mixed = extract_common_properties(document, {ids.m_background, line});
    REQUIRE(get_sections(mixed) == std::vector<std::string>({"align",
      "boolean", "component", "transform", "layout", "appearance", "fill",
      "stroke", "effects", "export"}));
    REQUIRE(get_text(mixed, "fill.paint") == "Solid");
    auto lines = extract_common_properties(document, {line, line});
    REQUIRE(!find_property(lines, "fill"));
  }

  TEST_CASE("polygon") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto polygon = PolygonShape();
    polygon.m_corner_count = 6;
    polygon.m_size = Size(80, 80);
    auto id = add_shape(document, ids.m_artboard, polygon);
    auto properties = extract_properties(document, id);
    REQUIRE(get_text(properties, "geometry.corners") == "6");
    REQUIRE(get_text(properties, "geometry.corner_radius") == "0");
    REQUIRE(get_text(properties, "geometry.star_ratio") == "1");
    REQUIRE(!is_read_only(properties, "geometry.star_ratio"));
    polygon.m_star_ratio = 40;
    auto star = add_shape(document, ids.m_artboard, polygon);
    REQUIRE(get_text(extract_properties(document, star),
      "geometry.star_ratio") == "0.4");
    REQUIRE(!find_property(properties, "geometry.radii"));
  }

  TEST_CASE("boolean_group") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto compound = CompoundShape();
    compound.m_operation = CompoundOperation::SUBTRACT;
    auto id = add_shape(document, ids.m_artboard, compound);
    auto properties = extract_properties(document, id);
    REQUIRE(get_text(properties, "boolean.operation") == "Subtract");
    REQUIRE(!find_property(properties, "geometry"));
  }

  TEST_CASE("text") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto properties = extract_properties(document, ids.m_label);
    REQUIRE(get_sections(properties) == std::vector<std::string>({"align",
      "boolean", "component", "transform", "layout", "text", "appearance",
      "fill", "stroke", "effects", "export"}));
    REQUIRE(get_text(properties, "text.family") == "Roboto");
    REQUIRE(get_text(properties, "text.style") == "Medium");
    REQUIRE(get_text(properties, "text.size") == "14");
    REQUIRE(get_text(properties, "text.line_height") == "17");
    REQUIRE(get_text(properties, "text.alignment") == "Left");
    REQUIRE(get_text(properties, "text.frame") == "Fixed Size");
    REQUIRE(get_text(properties, "text.transform") == "None");
    REQUIRE(get_text(properties, "text.underline") == "No");
    REQUIRE(get_text(properties, "transform.height") == "40");
    REQUIRE(!is_read_only(properties, "transform.width"));
    REQUIRE(find_property(properties, "stroke.enabled"));
    REQUIRE(!find_property(properties, "stroke.width"));
  }

  TEST_CASE("point_text") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto text = make_text(u"Point");
    text.m_frame = PositionedFrame();
    auto header = make_header("Point");
    header.m_transform = make_translation(20, 40);
    auto transaction = Transaction(document);
    auto id = transaction.append(ids.m_artboard, header, text);
    transaction.commit();
    auto properties = extract_properties(document, id);
    auto bounds = estimate_text_bounds(text);
    REQUIRE(std::get<double>(find_property(properties, "transform.y")->
      m_value) == 40 + bounds.m_y);
    REQUIRE(bounds.m_y < 0);
    REQUIRE(get_text(properties, "text.frame") == "Auto Width");
    REQUIRE(is_read_only(properties, "transform.width"));
    REQUIRE(is_read_only(properties, "transform.height"));
  }

  TEST_CASE("reference") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto properties = extract_properties(document, ids.m_reference);
    REQUIRE(get_sections(properties) == std::vector<std::string>({"align",
      "boolean", "component", "transform", "layout", "appearance", "geometry",
      "fill", "stroke", "effects", "export"}));
    REQUIRE(get_text(properties, "fill.color") == "#0000FF");
    REQUIRE(get_text(properties, "stroke.enabled") == "Yes");
    REQUIRE(get_text(properties, "stroke.width") == "2");
    REQUIRE(get_text(properties, "stroke.color") == "#000000");
    REQUIRE(get_text(properties, "transform.width") == "80");
  }

  TEST_CASE("nested_position") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(200, 100, 800, 600);
    auto board = transaction.append(NodeId(), make_header("G board"), artboard);
    auto add_group = [&] (const NodeId& parent, double x, double y) {
      auto header = make_header("Group");
      header.m_transform = make_translation(x, y);
      return transaction.append(parent, header, Group());
    };
    auto add = [&] (const NodeId& parent, const Matrix& transform,
        ShapeGeometry geometry) {
      auto header = make_header("Shape");
      header.m_transform = transform;
      auto shape = Shape();
      shape.m_geometry = std::move(geometry);
      return transaction.append(parent, header, shape);
    };
    auto first_group = add_group(board, 60, 80);
    auto first = add(first_group, make_translation(10, 20),
      RectangleShape(Rect(0, 0, 50, 40)));
    auto second = add(first_group, make_translation(80, 50),
      RectangleShape(Rect(0, 0, 40, 40)));
    auto outer = add_group(board, 220, 40);
    auto inner = add_group(outer, 30, 140);
    auto nested = add(inner, make_translation(60, 50),
      RectangleShape(Rect(0, 0, 30, 30)));
    auto loose_group = add_group(NodeId(), 900, 150);
    auto loose = add(loose_group, make_translation(70, 60),
      RectangleShape(Rect(0, 0, 20, 20)));
    auto rotation = make_rotation(std::numbers::pi / 6, Point(50, 25));
    auto rectangle = add(board, rotation, RectangleShape(Rect(0, 0, 100, 50)));
    auto ellipse =
      add(board, rotation, EllipseShape(Point(50, 25), 50, 25));
    auto path = add(board, rotation,
      PathShape(Shared(*parse_svg_path("M0 0 L100 0 L100 50"))));
    auto rotated_group = add_group(board, 100, 80);
    add(rotated_group, Matrix(), RectangleShape(Rect(0, 0, 10, 10)));
    auto rotated = add(rotated_group, make_translation(20, 30) * rotation,
      RectangleShape(Rect(0, 0, 100, 50)));
    transaction.commit();
    auto get_frame = [&] (const NodeId& id) {
      auto properties = extract_properties(document, id);
      return get_text(properties, "transform.x") + ", " +
        get_text(properties, "transform.y") + ", " +
        get_text(properties, "transform.width") + ", " +
        get_text(properties, "transform.height");
    };
    REQUIRE(get_frame(first_group) == "70, 100, 110, 70");
    REQUIRE(get_frame(first) == "70, 100, 50, 40");
    REQUIRE(get_frame(second) == "140, 130, 40, 40");
    REQUIRE(get_frame(nested) == "310, 230, 30, 30");
    REQUIRE(get_frame(loose) == "970, 210, 20, 20");
    REQUIRE(get_frame(rectangle) == "-5.8, -21.65, 100, 50");
    REQUIRE(get_frame(ellipse) == "-5.8, -21.65, 100, 50");
    REQUIRE(get_frame(path) == "-5.8, -21.65, 100, 50");
    REQUIRE(get_frame(rotated) == "114.2, 88.35, 100, 50");
    REQUIRE(get_frame(rotated_group) == "100, 80, 125.8, 101.65");
    REQUIRE(get_frame(board) == "200, 100, 800, 600");
    auto properties =
      extract_common_properties(document, std::vector{first, nested});
    REQUIRE(get_text(properties, "transform.x") == "70");
    REQUIRE(get_text(properties, "transform.y") == "100");
    properties =
      extract_common_properties(document, std::vector{first, loose});
    REQUIRE(get_text(properties, "transform.x") == "270");
    REQUIRE(get_text(properties, "transform.y") == "200");
  }

  TEST_CASE("axis_aligned_lines") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(100, 50, 800, 600);
    auto board = transaction.append(NodeId(), make_header("Board"), artboard);
    auto header = make_header("Rules");
    header.m_transform = make_translation(10, 100);
    auto group = transaction.append(board, header, Group());
    auto add = [&] (ShapeGeometry geometry) {
      auto shape = Shape();
      shape.m_geometry = std::move(geometry);
      return transaction.append(group, make_header("Shape"), shape);
    };
    auto horizontal = add(LineShape(Point(-20, 0), Point(60, 0)));
    add(RectangleShape(Rect(0, 10, 40, 20)));
    auto vertical = add(LineShape(Point(80, -10), Point(80, 50)));
    transaction.commit();
    auto get_frame = [] (const std::vector<PropertyDescriptor>& properties) {
      return get_text(properties, "transform.x") + ", " +
        get_text(properties, "transform.y") + ", " +
        get_text(properties, "transform.width") + ", " +
        get_text(properties, "transform.height");
    };
    REQUIRE(get_frame(extract_properties(document, group)) ==
      "-10, 90, 100, 60");
    auto properties =
      extract_common_properties(document, std::vector{horizontal, vertical});
    REQUIRE(get_text(properties, "transform.x") == "-10");
    REQUIRE(get_text(properties, "transform.y") == "90");
  }

  TEST_CASE("missing_node") {
    auto document = Document();
    build_test_document(document);
    REQUIRE(extract_properties(document, generate_node_id()).empty());
    REQUIRE(extract_properties(document, NodeId()).empty());
  }

  TEST_CASE("paths") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto properties = extract_properties(document, ids.m_card);
    auto x = find_property(properties, "transform.x");
    REQUIRE(x);
    REQUIRE(x->m_path == "transform.x");
    REQUIRE(x->m_label == "X");
    REQUIRE(std::get<double>(x->m_value) == 10);
    REQUIRE(!find_property(properties, "transform.z"));
    REQUIRE(!find_property(properties, "transform."));
    REQUIRE(!find_property(properties, "trans"));
  }

  TEST_CASE("blend_mode") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto properties = extract_properties(document, ids.m_background);
    auto choice = std::get<Choice>(
      find_property(properties, "appearance.blend_mode")->m_value);
    REQUIRE(choice.m_options.mid(0, 4) ==
      QStringList({"Normal", "Darken", "Multiply", "Color Burn"}));
    choice.m_index = 2;
    REQUIRE(get_blend_mode(choice) == BlendMode::MULTIPLY);
    choice.m_index = 15;
    REQUIRE(get_blend_mode(choice) == BlendMode::LUMINOSITY);
    choice.m_index = 16;
    REQUIRE(!get_blend_mode(choice));
    auto group = std::get<Choice>(find_property(
      extract_properties(document, ids.m_card),
      "appearance.blend_mode")->m_value);
    REQUIRE(get_blend_mode(group) == BlendMode::NORMAL);
    group.m_index = 3;
    REQUIRE(get_blend_mode(group) == BlendMode::MULTIPLY);
  }

  TEST_CASE("value_text") {
    REQUIRE(to_text(PropertyValue()) == "");
    REQUIRE(to_text(true) == "Yes");
    REQUIRE(to_text(false) == "No");
    REQUIRE(to_text(42) == "42");
    REQUIRE(to_text(1.5) == "1.5");
    REQUIRE(to_text(2.0) == "2");
    REQUIRE(to_text(-0.001) == "0");
    REQUIRE(to_text(1.0 / 3) == "0.33");
    REQUIRE(to_text(QString("text")) == "text");
    REQUIRE(to_text(make_color(255, 128, 0)) == "#FF8000");
    REQUIRE(to_text(make_color(255, 128, 0, 0.5)) == "#FF8000 50%");
    REQUIRE(to_text(Point(1, -2.5)) == "1, -2.5");
    REQUIRE(to_text(Size(3, 4)) == "3 x 4");
    REQUIRE(to_text(Choice(1, QStringList({"A", "B"}))) == "B");
    REQUIRE(to_text(Choice(5, QStringList({"A", "B"}))) == "5");
  }

  TEST_CASE("constraint_rules") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto background = extract_properties(document, ids.m_background);
    REQUIRE(get_text(background, "layout.responsive.mode") == "Auto");
    REQUIRE(!is_read_only(background, "layout.responsive"));
    REQUIRE(!is_read_only(background, "layout.responsive.mode"));
    REQUIRE(!find_property(background, "layout.responsive.left"));
    auto loose = extract_properties(document, ids.m_loose);
    REQUIRE(get_text(loose, "layout.responsive") == "Yes");
    REQUIRE(!find_property(loose, "layout.responsive.mode"));
    auto instance = extract_properties(document, ids.m_instance);
    REQUIRE(is_read_only(instance, "layout.responsive"));
    auto reference = extract_properties(document, ids.m_reference);
    REQUIRE(is_read_only(reference, "layout.responsive"));
    REQUIRE(is_read_only(reference, "layout.responsive.mode"));
    {
      auto transaction = Transaction(document);
      auto group = *document.get(ids.m_card).get_group();
      group.m_stack = Stack();
      group.m_stack->m_orientation = Orientation::HORIZONTAL;
      transaction.replace_payload(ids.m_card, group);
      for(auto id : {ids.m_background, ids.m_label}) {
        auto header = document.get(id).m_header;
        header.m_constraints.m_is_custom = true;
        header.m_constraints.m_left = true;
        header.m_constraints.m_top = true;
        transaction.replace_header(header);
      }
      auto text = *document.get(ids.m_label).get_text();
      text.m_frame = AutoHeightFrame(200);
      transaction.replace_payload(ids.m_label, text);
      transaction.commit();
    }
    auto cell = extract_properties(document, ids.m_background);
    REQUIRE(get_text(cell, "layout.responsive.left") == "No");
    REQUIRE(get_text(cell, "layout.responsive.width") == "Yes");
    REQUIRE(get_text(cell, "layout.responsive.top") == "Yes");
    REQUIRE(is_read_only(cell, "layout.responsive.left"));
    REQUIRE(is_read_only(cell, "layout.responsive.right"));
    REQUIRE(is_read_only(cell, "layout.responsive.width"));
    REQUIRE(!is_read_only(cell, "layout.responsive.top"));
    REQUIRE(!is_read_only(cell, "layout.responsive.height"));
    auto label = extract_properties(document, ids.m_label);
    REQUIRE(is_read_only(label, "layout.responsive.height"));
    {
      auto transaction = Transaction(document);
      auto group = *document.get(ids.m_card).get_group();
      group.m_stack->m_has_background = true;
      transaction.replace_payload(ids.m_card, group);
      transaction.commit();
    }
    auto items = extract_common_properties(
      document, {ids.m_background, ids.m_label});
    REQUIRE(!is_read_only(items, "layout.responsive.left"));
    REQUIRE(!is_read_only(items, "layout.responsive.width"));
    auto item = extract_properties(document, ids.m_label);
    REQUIRE(is_read_only(item, "layout.responsive.left"));
    REQUIRE(is_read_only(item, "layout.responsive.width"));
  }

  TEST_CASE("main_component_state_constraints") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto mirrored = NodeId();
    auto added = NodeId();
    {
      auto transaction = Transaction(document);
      auto tree = transaction.insert_root(make_header("Button"), Group());
      auto fill = transaction.append(
        tree, make_header("Fill"), make_rectangle_shape(80, 30));
      auto component =
        document.get_resources().m_components.at(ids.m_component);
      auto state = ComponentState();
      state.m_id = generate_node_id();
      state.m_name = "State 2";
      state.m_tree = tree;
      state.m_sync_map.emplace(fill, ids.m_master_shape);
      component.m_states.push_back(state);
      transaction.replace_component(component);
      mirrored = transaction.append(
        ids.m_instance, make_header("Fill"), make_rectangle_shape(80, 30));
      added = transaction.append(
        ids.m_instance, make_header("Added"), make_rectangle_shape(5, 5));
      auto group = *document.get(ids.m_instance).get_group();
      group.m_component_instance->m_is_main = true;
      group.m_component_instance->m_state = state.m_id;
      group.m_component_instance->m_sync_map.emplace(mirrored, fill);
      transaction.replace_payload(ids.m_instance, group);
      transaction.commit();
    }
    REQUIRE(!is_read_only(
      extract_properties(document, ids.m_instance), "layout.responsive"));
    REQUIRE(!is_read_only(
      extract_properties(document, mirrored), "layout.responsive"));
    REQUIRE(is_read_only(
      extract_properties(document, added), "layout.responsive"));
  }

  TEST_CASE("header_properties") {
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      auto header = document.get(ids.m_background).m_header;
      header.m_aspect_lock = Size(100, 50);
      header.m_is_fixed_position = true;
      header.m_constraints.m_is_enabled = true;
      header.m_constraints.m_is_custom = true;
      header.m_constraints.m_left = true;
      transaction.replace_header(header);
      transaction.commit();
    }
    auto properties = extract_properties(document, ids.m_background);
    REQUIRE(get_text(properties, "transform.lock_aspect") == "Yes");
    REQUIRE(!is_read_only(properties, "transform.lock_aspect"));
    REQUIRE(!find_property(properties, "transform.fixed_position"));
    REQUIRE(get_text(extract_properties(document, ids.m_ellipse),
      "transform.fixed_position") == "No");
    REQUIRE(get_text(properties, "layout.responsive.mode") == "Manual");
    REQUIRE(get_text(properties, "layout.responsive.left") == "Yes");
    REQUIRE(get_text(properties, "layout.responsive.right") == "No");
    REQUIRE(!is_read_only(properties, "layout.responsive.width"));
    REQUIRE(get_text(properties, "fill.paint") == "Solid");
    auto artboard = extract_properties(document, ids.m_artboard);
    REQUIRE(get_text(artboard, "transform.lock_aspect") == "No");
    REQUIRE(get_text(artboard, "layout.responsive") == "Yes");
    REQUIRE(!find_property(artboard, "layout.responsive.mode"));
    REQUIRE(to_text(Fill(GradientFill())) == "Gradient");
  }

  TEST_CASE("stack_size") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_stack = Stack(Orientation::HORIZONTAL);
    auto row = transaction.append(ids.m_artboard, make_header("Row"), group);
    auto first =
      transaction.append(row, make_header("First"), make_text(u"First"));
    auto last =
      transaction.append(row, make_header("Last"), make_text(u"Last"));
    group.m_stack = Stack(Orientation::VERTICAL);
    auto column =
      transaction.append(ids.m_artboard, make_header("Column"), group);
    transaction.append(column, make_header("Cell"), make_text(u"Cell"));
    transaction.commit();
    auto properties = extract_properties(document, row);
    REQUIRE(is_read_only(properties, "transform.width"));
    REQUIRE(!is_read_only(properties, "transform.height"));
    properties = extract_common_properties(document, std::vector{column});
    REQUIRE(!is_read_only(properties, "transform.width"));
    REQUIRE(is_read_only(properties, "transform.height"));
    properties = extract_properties(document, first);
    REQUIRE(!is_read_only(properties, "transform.width"));
    properties = extract_common_properties(document, std::vector{first, last});
    REQUIRE(is_read_only(properties, "transform.width"));
    REQUIRE(!is_read_only(properties, "transform.height"));
    properties = extract_common_properties(document, std::vector{row, column});
    REQUIRE(!is_read_only(properties, "transform.width"));
    REQUIRE(!is_read_only(properties, "transform.height"));
  }
}
