#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdio>
#include <functional>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>
#include "Rellu/Commands/ArtboardCommands.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/Layouts.hpp"
#include "Rellu/Commands/TextCommands.hpp"
#include "Rellu/Geometry/Path.hpp"
#include "Rellu/Model/ReferenceResolution.hpp"
#include "Rellu/Ui/LayoutProperties.hpp"
#include "Rellu/Ui/NodeDescription.hpp"
#include "Rellu/Ui/PropertyDescriptor.hpp"
#include "Rellu/Ui/Translation.hpp"

using namespace Rellu;

namespace {
  const auto PASS_THROUGH = QString("Pass Through");
  const auto BLEND_MODE_ORDER = std::to_array({BlendMode::NORMAL,
    BlendMode::DARKEN, BlendMode::MULTIPLY, BlendMode::COLOR_BURN,
    BlendMode::LIGHTEN, BlendMode::SCREEN, BlendMode::COLOR_DODGE,
    BlendMode::OVERLAY, BlendMode::SOFT_LIGHT, BlendMode::HARD_LIGHT,
    BlendMode::DIFFERENCE, BlendMode::EXCLUSION, BlendMode::HUE,
    BlendMode::SATURATION, BlendMode::COLOR, BlendMode::LUMINOSITY});
  const auto BLEND_MODES = QStringList({"Normal", "Darken", "Multiply",
    "Color Burn", "Lighten", "Screen", "Color Dodge", "Overlay", "Soft Light",
    "Hard Light", "Difference", "Exclusion", "Hue", "Saturation", "Color",
    "Luminosity"});
  const auto FILL_TYPES = QStringList({"None", "Solid", "Gradient", "Image"});
  const auto STROKE_ALIGNMENTS = QStringList({"Center", "Inner", "Outer"});
  const auto STROKE_CAPS = QStringList({"Butt", "Round", "Projecting"});
  const auto STROKE_JOINS = QStringList({"Miter", "Round", "Bevel"});
  const auto TEXT_ALIGNMENTS = QStringList({"Left", "Center", "Right"});
  const auto TEXT_TRANSFORMS =
    QStringList({"None", "Uppercase", "Lowercase", "Title Case"});
  const auto TEXT_SCRIPTS = QStringList({"Normal", "Superscript", "Subscript"});
  const auto TEXT_FRAMES =
    QStringList({"Auto Width", "Auto Height", "Fixed Size"});
  const auto SCROLL_DIRECTIONS = QStringList(
    {"None", "Horizontal", "Vertical", "Horizontal & Vertical"});
  const auto ARTBOARD_SCROLLING = QStringList({"None", "Vertical"});
  const auto RESIZE_MODES = QStringList({"Auto", "Manual"});
  constexpr auto MAXIMUM_DEPTH = 256;
  const auto ORIENTATIONS = QStringList({"Portrait", "Landscape", "Square"});
  const auto GRID_TYPES = QStringList({"Layout", "Square"});
  const auto BOOLEAN_OPERATIONS =
    QStringList({"Add", "Subtract", "Intersect", "Exclude Overlap"});
  const auto CORNER_MODES = QStringList(
    {"Same radius for all corners", "Different radius for each corner"});
  const auto BLUR_TYPES = QStringList({"Background Blur", "Object Blur"});
  const auto DEFAULT_STROKE_COLOR = make_color(0x70, 0x70, 0x70);
  const auto DEFAULT_SHADOW_COLOR = make_color(0, 0, 0, 41 / 255.0);

  QString format_number(double value) {
    if(std::abs(value) < 0.005) {
      return "0";
    }
    auto text = QString::number(value, 'f', 2);
    while(text.endsWith('0')) {
      text.chop(1);
    }
    if(text.endsWith('.')) {
      text.chop(1);
    }
    return text;
  }

  std::string to_fixed(double value) {
    auto sign = std::string();
    if(value < 0) {
      sign = "-";
      value = -value;
    }
    auto buffer = std::array<char, 512>();
    if(value * 8 == std::floor(value * 8) &&
        value * 4 != std::floor(value * 4)) {
      auto hundredths = static_cast<long long>(std::ceil(value * 100));
      auto result = std::snprintf(buffer.data(), buffer.size(), "%lld.%02lld",
        hundredths / 100, hundredths % 100);
      return sign + std::string(buffer.data(), static_cast<std::size_t>(
        std::max(result, 0)));
    }
    auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(),
      value, std::chars_format::fixed, 2);
    return sign + std::string(buffer.data(), result.ptr);
  }

  bool is_ranged(std::string_view path) {
    return path == "text.size" || path == "text.letter_spacing";
  }

  Choice make_choice(auto value, const QStringList& options) {
    return Choice(static_cast<int>(value), options);
  }

  PropertyDescriptor make_property(
      std::string path, QString label, PropertyValue value = PropertyValue()) {
    return PropertyDescriptor(std::move(path), std::move(label),
      std::move(value), std::vector<PropertyDescriptor>());
  }

  PropertyDescriptor& add(PropertyDescriptor& parent, const std::string& name,
      QString label, PropertyValue value = PropertyValue()) {
    parent.m_children.push_back(make_property(
      parent.m_path + '.' + name, std::move(label), std::move(value)));
    return parent.m_children.back();
  }

  QString to_qstring(const std::string& value) {
    return QString::fromStdString(value);
  }

  void set_read_only(PropertyDescriptor& property) {
    property.m_is_read_only = true;
    for(auto& child : property.m_children) {
      set_read_only(child);
    }
  }

  struct Placement {
    const Node* m_node;
    Matrix m_transform;
  };

  std::optional<Placement> get_placement(
      const Document& document, const Node& node) {
    if(node.get_kind() != NodeKind::REFERENCE) {
      return Placement(&node, node.m_header.m_transform);
    }
    auto resolution = resolve_reference(document.get_nodes(), node.get_id());
    if(!resolution) {
      return std::nullopt;
    }
    auto source = document.find(resolution->m_source);
    if(!source) {
      return std::nullopt;
    }
    return Placement(source, resolution->m_transform);
  }

  void accumulate(std::optional<Rect>& bounds, const Rect& rect) {
    if(!bounds) {
      bounds = rect;
      return;
    }
    auto left = std::min(bounds->get_left(), rect.get_left());
    auto top = std::min(bounds->get_top(), rect.get_top());
    auto right = std::max(bounds->get_right(), rect.get_right());
    auto bottom = std::max(bounds->get_bottom(), rect.get_bottom());
    bounds = Rect(left, top, right - left, bottom - top);
  }

  std::optional<Rect> get_box(const Document& document, const Node& node,
      const TextMeasurer& measurer) {
    auto group = node.get_group();
    if(!group || group->m_mask || group->m_repeat_grid ||
        group->m_scroll_group) {
      return Rellu::get_local_bounds(
        document, node.get_id(), BoundsType::GEOMETRY, measurer);
    }
    auto box = std::optional<Rect>();
    for(auto& id : node.m_children) {
      auto child = document.find(id);
      if(!child || !child->m_header.m_is_visible) {
        continue;
      }
      if(auto bounds = get_box(document, *child, measurer)) {
        accumulate(box, get_transform(document, id).map(*bounds));
      }
    }
    return box;
  }

  std::optional<Rect> make_frame(
      const std::optional<Rect>& box, const Matrix& transform) {
    if(!box) {
      return std::nullopt;
    }
    auto origin = transform.map(box->get_top_left());
    return Rect(origin.m_x, origin.m_y, box->m_width, box->m_height);
  }

  std::optional<Rect> get_node_frame(
      const Document& document, const Node& node, const Matrix& transform,
      const TextMeasurer& measurer) {
    if(auto artboard = node.get_artboard()) {
      return artboard->m_frame;
    }
    return make_frame(get_box(document, node, measurer), transform);
  }

  Point get_artboard_origin(
      const Document& document, const std::vector<NodeId>& nodes) {
    if(nodes.empty()) {
      return Point(0, 0);
    }
    auto artboard = find_artboard(document, nodes.front());
    if(artboard.is_nil()) {
      return Point(0, 0);
    }
    for(auto& id : nodes) {
      if(id == artboard || find_artboard(document, id) != artboard) {
        return Point(0, 0);
      }
    }
    return document.get(artboard).get_artboard()->m_frame.get_top_left();
  }

  Point get_position(const Document& document, const NodeId& id,
      const std::optional<Rect>& box) {
    auto origin = get_artboard_origin(document, std::vector{id});
    if(!box) {
      return get_world_transform(document, id).map(Point(0, 0)) - origin;
    }
    auto bounds = get_world_transform(document, id).map(*box);
    return Point(bounds.m_x - origin.m_x, bounds.m_y - origin.m_y);
  }

  bool is_line(const Node& node) {
    auto shape = node.get_shape();
    return shape && std::holds_alternative<LineShape>(shape->m_geometry);
  }

  std::pair<bool, bool> get_fixed_dimensions(const Node& node) {
    if(auto text = node.get_text()) {
      if(std::holds_alternative<PositionedFrame>(text->m_frame)) {
        return std::pair(true, true);
      }
      return std::pair(
        false, std::holds_alternative<AutoHeightFrame>(text->m_frame));
    }
    auto group = node.get_group();
    if(!group) {
      return std::pair(false, false);
    }
    auto& scroll = group->m_scroll_group;
    if(!scroll) {
      return std::pair(false, false);
    }
    return std::pair(scroll->m_direction == ScrollDirection::VERTICAL,
      scroll->m_direction == ScrollDirection::HORIZONTAL);
  }

  PropertyDescriptor make_boolean(const Node& node) {
    auto section = make_property("boolean", "Boolean");
    if(auto shape = node.get_shape()) {
      if(auto compound = std::get_if<CompoundShape>(&shape->m_geometry)) {
        add(section, "operation", "Operation",
          make_choice(compound->m_operation, BOOLEAN_OPERATIONS));
      }
    }
    return section;
  }

  PropertyDescriptor make_component(
      const Document& document, const Node& node) {
    auto section = make_property("component", "Component");
    auto group = node.get_group();
    if(!group || !group->m_component_instance) {
      return section;
    }
    auto& instance = *group->m_component_instance;
    section.m_label = instance.m_is_main ? "Component (Main)" :
      "Component (Instance)";
    auto& components = document.get_resources().m_components;
    auto component = components.find(instance.m_component);
    if(component == components.end()) {
      add(section, "name", "Name", QString("Missing")).m_is_read_only = true;
      return section;
    }
    auto& definition = component->second;
    auto is_linked = static_cast<bool>(definition.m_link);
    add(section, "name", "Name", get_display_name(document, node));
    auto states = QStringList({translate("inspector", "Default State")});
    auto index = 0;
    for(auto& state : definition.m_states) {
      if(state.m_id == instance.m_state &&
          state.m_id != definition.m_default_state) {
        index = static_cast<int>(states.size());
      }
      states.push_back(to_qstring(state.m_name));
    }
    auto& state = add(section, "state", "State", Choice(index, states));
    if(!instance.m_is_main) {
      auto overridden = get_overridden_states(document, node.get_id());
      auto add_mark = [&] (const auto& id) {
        add(state, std::to_string(state.m_children.size()), "Overridden",
          std::ranges::contains(overridden, id));
      };
      add_mark(definition.m_default_state);
      for(auto& state : definition.m_states) {
        add_mark(state.m_id);
      }
    }
    if(instance.m_is_main) {
      add(section, "main", "Main Component", true).m_is_read_only = true;
    }
    if(is_linked) {
      add(section, "linked", "Linked", true).m_is_read_only = true;
    }
    return section;
  }

  PropertyDescriptor make_transform(const Document& document,
      const Node& node, const Node& displayed, const Placement& placement,
      const TextMeasurer& measurer) {
    auto section = make_property("transform", "Transform");
    auto& transform = placement.m_transform;
    auto box = node.get_artboard() ? std::optional<Rect>() :
      get_box(document, node, measurer);
    auto frame = node.get_artboard() ?
      std::optional(node.get_artboard()->m_frame) : make_frame(box, transform);
    if(frame && node.get_artboard()) {
      add(section, "width", "W", frame->m_width);
      add(section, "height", "H", frame->m_height);
      add(section, "lock_aspect", "Lock Aspect",
        static_cast<bool>(node.m_header.m_aspect_lock));
      add(section, "x", "X", frame->m_x);
      add(section, "y", "Y", frame->m_y);
      add(section, "orientation", "Orientation", make_choice(
        get_orientation(*node.get_artboard()), ORIENTATIONS));
      return section;
    }
    auto origin = get_position(document, node.get_id(), box);
    if(frame) {
      auto [is_width_fixed, is_height_fixed] =
        get_fixed_dimensions(displayed);
      auto size = get_shown_size(node, frame->get_size());
      add(section, "width", "W", size.m_width).m_is_read_only =
        is_width_fixed;
      add(section, "height", "H", size.m_height).m_is_read_only =
        is_height_fixed;
    }
    auto group = displayed.get_group();
    add(section, "lock_aspect", "Lock Aspect",
      static_cast<bool>(node.m_header.m_aspect_lock)).m_is_read_only =
      group && group->m_scroll_group;
    auto stack = get_stack_direction(document, node.get_id());
    add(section, "x", "X", origin.m_x).m_is_read_only =
      stack == Orientation::HORIZONTAL;
    add(section, "y", "Y", origin.m_y).m_is_read_only =
      stack == Orientation::VERTICAL;
    auto rotation = displayed.m_header.m_rotation;
    if(&displayed != &node) {
      rotation = fit_rotation(rotation, transform);
    }
    add(section, "rotation", "Rotation", rotation == 0 ? 0.0 : rotation);
    auto scroll = 0;
    if(group && group->m_scroll_group) {
      scroll = static_cast<int>(group->m_scroll_group->m_direction) + 1;
    }
    add(section, "scroll", "Scroll", Choice(scroll, SCROLL_DIRECTIONS));
    if(auto parent = document.find(node.m_parent);
        parent && parent->get_artboard()) {
      add(section, "fixed_position", "Fix Position When Scrolling",
        node.m_header.m_is_fixed_position);
    }
    return section;
  }

  const Node* find_default_state_node(const Document& document,
      const ComponentInstance& main, const NodeId& id) {
    auto& components = document.get_resources().m_components;
    auto component = components.find(main.m_component);
    if(component == components.end()) {
      return nullptr;
    }
    auto source = main.m_sync_map.find(id);
    if(source == main.m_sync_map.end()) {
      return nullptr;
    }
    for(auto& state : component->second.m_states) {
      if(state.m_id == main.m_state) {
        auto master = state.m_sync_map.find(source->second);
        if(master == state.m_sync_map.end()) {
          return nullptr;
        }
        return document.find(master->second);
      }
    }
    return nullptr;
  }

  bool is_default_state(
      const Document& document, const ComponentInstance& instance) {
    if(instance.m_state.is_nil()) {
      return true;
    }
    auto& components = document.get_resources().m_components;
    auto component = components.find(instance.m_component);
    return component == components.end() ||
      component->second.m_default_state == instance.m_state;
  }

  bool is_layout_locked(
      const Document& document, const Node& node, int depth = 0) {
    if(depth > MAXIMUM_DEPTH) {
      return false;
    }
    auto current = &node;
    for(auto level = 0; current && level != MAXIMUM_DEPTH; ++level) {
      if(auto role = get_instance_role(*current)) {
        if(role->m_is_main && !is_default_state(document, *role) &&
            current != &node) {
          auto source =
            find_default_state_node(document, *role, node.get_id());
          return !source || is_layout_locked(document, *source, depth + 1);
        }
        return !role->m_is_main;
      }
      auto parent = current->m_parent.is_nil() ? nullptr :
        document.find(current->m_parent);
      if(auto role = parent ? get_instance_role(*parent) : nullptr;
          role && std::find(role->m_overrides.m_added.begin(),
            role->m_overrides.m_added.end(), current->get_id()) !=
              role->m_overrides.m_added.end()) {
        return false;
      }
      current = parent;
    }
    return false;
  }

  std::optional<bool> find_component_grid(
      const Document& document, const Node& node) {
    auto is_in_grid = false;
    auto current = node.m_parent;
    for(auto depth = 0; !current.is_nil() && depth != MAXIMUM_DEPTH;
        ++depth) {
      auto ancestor = document.find(current);
      if(!ancestor) {
        break;
      }
      if(get_instance_role(*ancestor)) {
        return is_in_grid;
      }
      if(auto group = ancestor->get_group(); group && group->m_repeat_grid) {
        is_in_grid = true;
      }
      current = ancestor->m_parent;
    }
    return std::nullopt;
  }

  std::pair<bool, bool> get_enforced_sizes(
      const Node& node, bool is_in_component) {
    auto group = node.get_group();
    if(node.m_header.m_transform_3d ||
        group && group->m_repeat_grid && is_in_component) {
      return std::pair(true, true);
    } else if(group && group->m_scroll_group) {
      auto direction = group->m_scroll_group->m_direction;
      return std::pair(direction == ScrollDirection::VERTICAL,
        direction == ScrollDirection::HORIZONTAL);
    } else if(group && group->m_stack) {
      auto orientation = group->m_stack->m_orientation;
      return std::pair(orientation == Orientation::HORIZONTAL,
        orientation == Orientation::VERTICAL);
    } else if(auto text = node.get_text()) {
      return std::pair(
        false, std::holds_alternative<AutoHeightFrame>(text->m_frame));
    }
    return std::pair(false, false);
  }

  PropertyDescriptor make_layout(
      const Document& document, const Node& node, const Node& displayed) {
    auto section = make_property("layout", "Layout");
    auto& constraints = node.m_header.m_constraints;
    auto& responsive = add(section, "responsive", "Responsive Resize",
      constraints.m_is_enabled);
    responsive.m_is_read_only = is_layout_locked(document, node);
    if(constraints.m_is_enabled && !node.m_parent.is_nil()) {
      auto grid = find_component_grid(document, node);
      add(responsive, "mode", "Resize",
        Choice(constraints.m_is_custom ? 1 : 0, RESIZE_MODES)).
          m_is_read_only = grid && !*grid;
      if(constraints.m_is_custom) {
        auto [is_width_fixed, is_height_fixed] =
          get_enforced_sizes(displayed, static_cast<bool>(grid));
        auto stack = get_stack_direction(document, node.get_id());
        auto is_row = stack == Orientation::HORIZONTAL;
        auto is_column = stack == Orientation::VERTICAL;
        for(auto [name, label, value] : {
            std::tuple("top", "Pin Top Edge", constraints.m_top && !is_column),
            std::tuple("right", "Pin Right Edge",
              constraints.m_right && !is_row),
            std::tuple("bottom", "Pin Bottom Edge",
              constraints.m_bottom && !is_column),
            std::tuple("left", "Pin Left Edge",
              constraints.m_left && !is_row)}) {
          add(responsive, name, label, value);
        }
        add(responsive, "width", "Fix Width",
          constraints.m_width || is_row).m_is_read_only = is_width_fixed;
        add(responsive, "height", "Fix Height",
          constraints.m_height || is_column).m_is_read_only = is_height_fixed;
      }
    }
    add_layout_properties(displayed, section);
    return section;
  }

  PropertyDescriptor make_scrolling(const Artboard& artboard) {
    auto section = make_property("scrolling", "Scrolling");
    add(section, "type", "Scrolling",
      Choice(artboard.m_viewport_height ? 1 : 0, ARTBOARD_SCROLLING));
    if(artboard.m_viewport_height) {
      add(section, "viewport_height", "Viewport Height",
        *artboard.m_viewport_height);
    }
    return section;
  }

  bool is_same_font(const Font& left, const Font& right) {
    return left.m_family == right.m_family && left.m_style == right.m_style;
  }

  double get_natural_line_height(
      const TextStyle& style, const TextMeasurer& measurer) {
    auto line = Text();
    line.m_content = Shared(std::u16string());
    line.m_base_style = style;
    return std::round(measurer(line).m_height);
  }

  std::vector<TextRun> get_described_runs(
      const Text& text, const TextSelection* selection) {
    if(!selection) {
      return get_runs(text);
    }
    auto size = text.m_content->size();
    auto range = selection->get_range();
    range.m_start = std::min(range.m_start, size);
    range.m_end = std::min(range.m_end, size);
    if(range.m_start == range.m_end) {
      auto run = get_typing_run(text, range.m_start);
      if(auto& pending = selection->get_pending_style()) {
        run.m_style = *pending;
      }
      if(auto& hyperlink = selection->get_pending_hyperlink()) {
        run.m_hyperlink = *hyperlink;
      }
      return {run};
    }
    auto runs = std::vector<TextRun>();
    auto start = std::size_t(0);
    for(auto& run : get_runs(text)) {
      auto end = start + run.m_length;
      if(start < range.m_end && end > range.m_start) {
        runs.push_back(run);
      }
      start = end;
    }
    return runs;
  }

  PropertyDescriptor make_text(const Text& text, const TextMeasurer& measurer,
      const TextSelection* selection) {
    auto section = make_property("text", "Text");
    auto described = get_described_runs(text, selection);
    if(described.empty()) {
      described.push_back(TextRun(0, text.m_base_style));
    }
    auto& run = described.front();
    auto& style = run.m_style;
    auto is_run_mixed = [&] (auto compare) {
      return std::any_of(described.begin(), described.end(),
        [&] (const auto& other) {
          return !compare(other, run);
        });
    };
    auto is_mixed = [&] (auto compare) {
      return is_run_mixed([&] (const auto& left, const auto& right) {
        return compare(left.m_style, right.m_style);
      });
    };
    add(section, "family", "Font", to_qstring(style.m_font.m_family)).
      m_is_mixed = is_mixed([] (const auto& left, const auto& right) {
        return left.m_font.m_family == right.m_font.m_family;
      });
    add(section, "size", "Font Size", style.m_font.m_size).m_is_mixed =
      is_mixed([] (const auto& left, const auto& right) {
        return to_fixed(left.m_font.m_size) == to_fixed(right.m_font.m_size);
      });
    auto weight = style.m_font.m_style.empty() ? QString("Regular") :
      to_qstring(style.m_font.m_style);
    add(section, "style", "Font Style", weight).m_is_mixed =
      is_mixed([] (const auto& left, const auto& right) {
        return is_same_font(left.m_font, right.m_font);
      });
    add(section, "letter_spacing", "Character Spacing",
      style.m_letter_spacing).m_is_mixed = is_mixed(
        [] (const auto& left, const auto& right) {
          return to_fixed(left.m_letter_spacing) ==
            to_fixed(right.m_letter_spacing);
        });
    auto& paragraph = text.m_paragraph_style;
    auto line_height = paragraph.m_line_height.value_or(
      get_natural_line_height(style, measurer));
    add(section, "line_height", "Line Spacing", line_height);
    add(section, "paragraph_spacing", "Paragraph Spacing",
      paragraph.m_paragraph_spacing);
    add(section, "alignment", "Alignment",
      make_choice(paragraph.m_alignment, TEXT_ALIGNMENTS));
    auto frame = 0;
    if(std::holds_alternative<AutoHeightFrame>(text.m_frame)) {
      frame = 1;
    } else if(std::holds_alternative<AreaFrame>(text.m_frame)) {
      frame = 2;
    }
    add(section, "frame", "Frame", Choice(frame, TEXT_FRAMES));
    add(section, "transform", "Case",
      make_choice(style.m_transform, TEXT_TRANSFORMS)).m_is_mixed =
        is_mixed([] (const auto& left, const auto& right) {
          return left.m_transform == right.m_transform;
        });
    add(section, "script", "Script",
      make_choice(style.m_script, TEXT_SCRIPTS)).m_is_mixed =
        is_mixed([] (const auto& left, const auto& right) {
          return left.m_script == right.m_script;
        });
    add(section, "underline", "Underline", style.m_is_underlined).
      m_is_mixed = is_mixed([] (const auto& left, const auto& right) {
        return left.m_is_underlined == right.m_is_underlined;
      });
    add(section, "strikethrough", "Strikethrough",
      style.m_is_struck_through).m_is_mixed =
        is_mixed([] (const auto& left, const auto& right) {
          return left.m_is_struck_through == right.m_is_struck_through;
        });
    auto& hyperlink = add(section, "hyperlink", "Insert URL here",
      to_qstring(run.m_hyperlink));
    hyperlink.m_is_mixed =
      is_run_mixed([] (const auto& left, const auto& right) {
        return left.m_hyperlink == right.m_hyperlink;
      });
    return section;
  }

  PropertyDescriptor make_appearance(const Node& node) {
    auto section = make_property("appearance", "Appearance");
    if(node.get_artboard()) {
      return section;
    }
    add(section, "opacity", "Opacity", node.m_header.m_opacity);
    auto& header = node.m_header;
    auto index = static_cast<int>(std::find(BLEND_MODE_ORDER.begin(),
      BLEND_MODE_ORDER.end(), header.m_blend_mode) - BLEND_MODE_ORDER.begin());
    if(node.get_group()) {
      auto options = BLEND_MODES;
      options.prepend(PASS_THROUGH);
      if(header.m_blend_mode == BlendMode::NORMAL && !header.m_is_isolated) {
        index = 0;
      } else {
        ++index;
      }
      add(section, "blend_mode", "Blend Mode", Choice(index, options));
    } else {
      add(section, "blend_mode", "Blend Mode", Choice(index, BLEND_MODES));
    }
    return section;
  }

  std::optional<PropertyDescriptor> make_geometry(const Shape& shape) {
    auto section = make_property("geometry", "Geometry");
    if(auto rectangle = std::get_if<RectangleShape>(&shape.m_geometry)) {
      auto& radii = rectangle->m_radii;
      auto is_uniform = radii.m_top_left == radii.m_top_right &&
        radii.m_top_left == radii.m_bottom_right &&
        radii.m_top_left == radii.m_bottom_left;
      auto& corners = add(section, "radii", "Corner Radius",
        Choice(is_uniform ? 0 : 1, CORNER_MODES));
      add(corners, "all", "Corner Radius", radii.m_top_left);
      add(corners, "top_left", "Top Left Corner Radius", radii.m_top_left);
      add(corners, "top_right", "Top Right Corner Radius",
        radii.m_top_right);
      add(corners, "bottom_right", "Bottom Right Corner Radius",
        radii.m_bottom_right);
      add(corners, "bottom_left", "Bottom Left Corner Radius",
        radii.m_bottom_left);
      return section;
    } else if(auto polygon = std::get_if<PolygonShape>(&shape.m_geometry)) {
      add(section, "corners", "Corner Count", polygon->m_corner_count);
      add(section, "corner_radius", "Corner Radius", polygon->m_corner_radius);
      add(section, "star_ratio", "Star Ratio", polygon->m_star_ratio / 100);
      return section;
    }
    return std::nullopt;
  }

  PropertyDescriptor make_fill(const Fill& fill) {
    auto paint = enable_fill(fill);
    auto section =
      make_property("fill", "Fill", make_choice(paint.index(), FILL_TYPES));
    add(section, "enabled", "Apply Fill",
      !std::holds_alternative<NoFill>(fill));
    add(section, "paint", "Fill", paint);
    if(auto solid = std::get_if<SolidFill>(&paint)) {
      add(section, "color", "Color", solid->m_color);
    } else if(auto gradient = std::get_if<GradientFill>(&paint)) {
      auto& stops = add(section, "stops", "Stops",
        static_cast<int>(gradient->m_stops.size()));
      for(auto i = std::size_t(0); i != gradient->m_stops.size(); ++i) {
        auto& stop = gradient->m_stops[i];
        add(stops, std::to_string(i),
          QString("At %1").arg(format_number(stop.m_offset)), stop.m_color);
      }
    } else if(auto image = std::get_if<ImageFill>(&paint)) {
      add(section, "image", "Image", to_qstring(to_string(image->m_image)));
    }
    return section;
  }

  PropertyDescriptor make_stroke(
      const std::optional<Stroke>& stroke, const Node& node) {
    auto section = make_property("stroke", "Border");
    add(section, "enabled", "Apply Border",
      stroke && stroke->m_is_enabled);
    add(section, "color", "Color",
      stroke ? stroke->m_color : DEFAULT_STROKE_COLOR);
    if(node.get_text()) {
      return section;
    }
    add(section, "width", "Size", stroke ? stroke->m_width : 1.0);
    auto dash = 0.0;
    auto gap = 0.0;
    if(stroke && !stroke->m_dashes.empty()) {
      dash = stroke->m_dashes[0];
      gap = stroke->m_dashes.size() > 1 ? stroke->m_dashes[1] : dash;
    }
    add(section, "dash", "Dash", dash);
    add(section, "gap", "Gap", gap);
    add(section, "alignment", "Alignment",
      make_choice(stroke ? stroke->m_alignment : StrokeAlignment::CENTER,
        STROKE_ALIGNMENTS)).m_is_read_only = is_line(node);
    add(section, "cap", "Cap",
      make_choice(stroke ? stroke->m_cap : StrokeCap::BUTT, STROKE_CAPS));
    add(section, "join", "Join",
      make_choice(stroke ? stroke->m_join : StrokeJoin::MITER, STROKE_JOINS)).
        m_is_read_only = is_line(node);
    return section;
  }

  void add_shadow(PropertyDescriptor& section, const std::string& name,
      const QString& label, const auto* shadow) {
    auto& row = add(section, name, label,
      static_cast<bool>(shadow) && shadow->m_is_visible);
    add(row, "color", "Color", shadow ? shadow->m_color :
      DEFAULT_SHADOW_COLOR);
    if(shadow) {
      add(row, "x", "X", shadow->m_offset.m_x);
      add(row, "y", "Y", shadow->m_offset.m_y);
      add(row, "blur", "B", shadow->m_blur);
    }
  }

  PropertyDescriptor make_effects(
      const std::vector<Effect>& effects, const Node& node) {
    auto section = make_property("effects", "Effects");
    auto inner = static_cast<const InnerShadow*>(nullptr);
    auto drop = static_cast<const DropShadow*>(nullptr);
    auto blur = static_cast<const Blur*>(nullptr);
    for(auto& effect : effects) {
      if(auto shadow = std::get_if<InnerShadow>(&effect); shadow && !inner) {
        inner = shadow;
      } else if(auto shadow = std::get_if<DropShadow>(&effect);
          shadow && !drop) {
        drop = shadow;
      } else if(auto candidate = std::get_if<Blur>(&effect);
          candidate && !blur) {
        blur = candidate;
      }
    }
    if(!is_line(node)) {
      add_shadow(section, "inner_shadow", "Inner Shadow", inner);
    }
    add_shadow(section, "drop_shadow", "Drop Shadow", drop);
    auto& row = add(section, "blur", "Blur",
      static_cast<bool>(blur) && blur->m_is_visible);
    add(row, "type", "Type",
      Choice(!blur || blur->m_is_background ? 0 : 1, BLUR_TYPES));
    if(blur) {
      add(row, "amount", "Blur Amount", blur->m_amount);
      if(blur->m_is_background) {
        add(row, "brightness", "Brightness", blur->m_brightness);
        add(row, "opacity", "Effect Opacity", blur->m_fill_opacity);
      }
    }
    return section;
  }

  PropertyDescriptor make_grid(const Artboard& artboard) {
    auto section = make_property("grid", "Grid");
    auto& grid = artboard.m_layout_grid;
    add(section, "visible", "Show Grid", false);
    add(section, "type", "Grid Type", Choice(0, GRID_TYPES));
    if(!grid) {
      return section;
    }
    add(section, "size", "Size", grid->m_square_size.m_width);
    add(section, "color", "Color", grid->m_square_column_color);
    auto& margins = grid->m_margins;
    add(section, "columns", "Columns", grid->m_column_count);
    add(section, "column_color", "Column Color", grid->m_column_color);
    add(section, "gutter", "Gutter Width", grid->m_gutter);
    add(section, "column_width", "Column Width",
      get_column_width(*grid, artboard.m_frame.m_width));
    auto is_linked = margins.m_left == margins.m_right &&
      margins.m_top == margins.m_bottom;
    add(section, "linked_margins", "Linked Margins", is_linked);
    if(is_linked) {
      add(section, "margin_linked", "Margins", margins.m_left);
    }
    add(section, "margin_top", "Top Margin", margins.m_top);
    add(section, "margin_right", "Right Margin", margins.m_right);
    add(section, "margin_bottom", "Bottom Margin", margins.m_bottom);
    add(section, "margin_left", "Left Margin", margins.m_left);
    return section;
  }

  PropertyDescriptor make_export(const Node& node) {
    auto section = make_property("export", "Export");
    add(section, "marked", "Mark for Export",
      node.m_header.m_is_marked_for_export);
    return section;
  }

  void collect_leaves(const Document& document, const Node& node,
      std::vector<const Node*>& leaves) {
    for(auto& id : node.m_children) {
      auto child = document.find(id);
      if(!child) {
        continue;
      }
      auto displayed = get_displayed_node(document, *child);
      if(!displayed) {
        continue;
      }
      if(displayed->get_shape() || displayed->get_text()) {
        leaves.push_back(displayed);
      } else if(displayed->get_group()) {
        collect_leaves(document, *displayed, leaves);
      }
    }
  }

  bool is_shown_same(const PropertyValue& left, const PropertyValue& right) {
    auto left_number = std::get_if<double>(&left);
    auto right_number = std::get_if<double>(&right);
    if(left_number && right_number) {
      return to_fixed(*left_number) == to_fixed(*right_number);
    }
    return left == right;
  }

  void intersect_properties(std::vector<PropertyDescriptor>& properties,
      const std::vector<PropertyDescriptor>& others) {
    std::erase_if(properties, [&] (auto& property) {
      auto other = std::find_if(others.begin(), others.end(),
        [&] (const auto& other) {
          return other.m_path == property.m_path;
        });
      if(other == others.end()) {
        return true;
      }
      if(other->m_is_mixed ||
          !is_shown_same(property.m_value, other->m_value)) {
        property.m_is_mixed = true;
      }
      property.m_is_read_only |= other->m_is_read_only;
      intersect_properties(property.m_children, other->m_children);
      return false;
    });
  }

  void take_last(std::vector<PropertyDescriptor>& properties,
      const std::vector<PropertyDescriptor>& last) {
    for(auto& property : properties) {
      if(!property.m_is_mixed && !is_ranged(property.m_path) &&
          std::holds_alternative<double>(property.m_value)) {
        if(auto other = find_property(last, property.m_path)) {
          property.m_value = other->m_value;
        }
      }
      take_last(property.m_children, last);
    }
  }

  void set_padding_mode(PropertyDescriptor& layout) {
    for(auto& padding : layout.m_children) {
      if(padding.m_path != "layout.padding") {
        continue;
      }
      auto shown = std::vector<std::optional<PropertyValue>>();
      auto mode = static_cast<PropertyDescriptor*>(nullptr);
      for(auto& side : padding.m_children) {
        if(side.m_path == "layout.padding.mode") {
          mode = &side;
        } else if(side.m_path != "layout.padding.all") {
          shown.push_back(side.m_is_mixed ? std::nullopt :
            std::optional(side.m_value));
        }
      }
      auto choice = mode ? std::get_if<Choice>(&mode->m_value) : nullptr;
      if(!choice) {
        continue;
      }
      auto is_uniform = std::adjacent_find(shown.begin(), shown.end(),
        std::not_equal_to<>()) == shown.end();
      choice->m_index = is_uniform ? 0 : 1;
      mode->m_is_mixed = false;
    }
  }

  void set_corner_mode(PropertyDescriptor& geometry) {
    for(auto& radii : geometry.m_children) {
      auto choice = std::get_if<Choice>(&radii.m_value);
      if(radii.m_path != "geometry.radii" || !choice) {
        continue;
      }
      auto shown = std::vector<std::optional<PropertyValue>>();
      for(auto& corner : radii.m_children) {
        if(corner.m_path != "geometry.radii.all") {
          shown.push_back(corner.m_is_mixed ? std::nullopt :
            std::optional(corner.m_value));
        }
      }
      auto is_uniform = std::adjacent_find(shown.begin(), shown.end(),
        std::not_equal_to<>()) == shown.end();
      choice->m_index = is_uniform ? 0 : 1;
      radii.m_is_mixed = false;
    }
  }

  std::vector<PropertyDescriptor> combine_properties(
      const std::vector<std::vector<PropertyDescriptor>>& described) {
    auto properties = described.front();
    for(auto i = std::size_t(1); i != described.size(); ++i) {
      intersect_properties(properties, described[i]);
    }
    take_last(properties, described.back());
    return properties;
  }

  void add_line_fills(std::vector<PropertyDescriptor>& sections,
      const Document& document, const std::vector<NodeId>& nodes,
      const std::vector<std::vector<PropertyDescriptor>>& described) {
    auto is_fill = [] (const auto& section) {
      return section.m_path == "fill";
    };
    if(std::any_of(sections.begin(), sections.end(), is_fill)) {
      return;
    }
    auto fills = std::vector<std::vector<PropertyDescriptor>>();
    for(auto i = std::size_t(0); i != nodes.size(); ++i) {
      auto fill =
        std::find_if(described[i].begin(), described[i].end(), is_fill);
      if(fill != described[i].end()) {
        fills.push_back({*fill});
        continue;
      }
      auto node = document.find(nodes[i]);
      auto displayed = node ? get_displayed_node(document, *node) : nullptr;
      if(!displayed || !is_line(*displayed)) {
        return;
      }
    }
    if(fills.empty()) {
      return;
    }
    auto position = std::find_if(sections.begin(), sections.end(),
      [] (const auto& section) {
        return section.m_path == "stroke";
      });
    sections.insert(position, combine_properties(fills).front());
  }

  const Style& get_leaf_style(const Node& leaf) {
    if(auto shape = leaf.get_shape()) {
      return shape->m_style;
    }
    return leaf.get_text()->m_style;
  }

  std::vector<PropertyDescriptor> make_leaf_style(const Node& leaf) {
    auto sections = std::vector<PropertyDescriptor>();
    auto& style = get_leaf_style(leaf);
    sections.push_back(make_fill(style.m_fill));
    sections.push_back(make_stroke(style.m_stroke, leaf));
    return sections;
  }

  std::size_t hash_color(const Color& color) {
    auto hash = std::hash<double>()(color.m_red);
    for(auto component : {color.m_green, color.m_blue, color.m_alpha}) {
      hash = hash * 31 + std::hash<double>()(component);
    }
    return hash;
  }

  std::size_t hash_leaf_style(const Node& leaf) {
    auto& style = get_leaf_style(leaf);
    auto hash = style.m_fill.index() * 4 + (leaf.get_text() ? 2 : 0) +
      (is_line(leaf) ? 1 : 0);
    if(auto solid = std::get_if<SolidFill>(&style.m_fill)) {
      hash = hash * 31 + hash_color(solid->m_color);
    }
    if(auto& stroke = style.m_stroke) {
      hash = hash * 31 + hash_color(stroke->m_color);
      hash = hash * 31 + std::hash<double>()(stroke->m_width);
    }
    return hash;
  }

  bool is_same_leaf_style(const Node& left, const Node& right) {
    auto& left_style = get_leaf_style(left);
    auto& right_style = get_leaf_style(right);
    return !left.get_text() == !right.get_text() &&
      is_line(left) == is_line(right) &&
      left_style.m_fill == right_style.m_fill &&
      left_style.m_stroke == right_style.m_stroke;
  }

  void show_default_stroke(std::vector<PropertyDescriptor>& style) {
    for(auto& section : style) {
      if(section.m_path != "stroke") {
        continue;
      }
      auto enabled = std::find_if(section.m_children.begin(),
        section.m_children.end(), [] (const auto& property) {
          return property.m_path == "stroke.enabled";
        });
      auto color = std::find_if(section.m_children.begin(),
        section.m_children.end(), [] (const auto& property) {
          return property.m_path == "stroke.color";
        });
      if(enabled == section.m_children.end() ||
          color == section.m_children.end() || enabled->m_is_mixed ||
          enabled->m_value != PropertyValue(false) || !color->m_is_mixed) {
        continue;
      }
      color->m_value = DEFAULT_STROKE_COLOR;
      color->m_is_mixed = false;
    }
  }

  void add_group_style(const Document& document, const Node& group,
      std::vector<PropertyDescriptor>& sections, GroupStyles* styles) {
    if(styles) {
      if(auto cached = styles->find(group.get_id()); cached != styles->end()) {
        sections.insert(
          sections.end(), cached->second.begin(), cached->second.end());
        return;
      }
    }
    auto leaves = std::vector<const Node*>();
    collect_leaves(document, group, leaves);
    auto style = std::vector<PropertyDescriptor>();
    if(leaves.empty()) {
      style.push_back(make_fill(NoFill()));
      style.push_back(make_stroke(std::nullopt, group));
    } else {
      auto described = std::vector<std::vector<PropertyDescriptor>>();
      auto styles =
        std::unordered_map<std::size_t, std::vector<const Node*>>();
      for(auto& leaf : leaves) {
        auto& styled = styles[hash_leaf_style(*leaf)];
        if(std::none_of(styled.begin(), styled.end(), [&] (const auto& other) {
            return is_same_leaf_style(*leaf, *other);
          })) {
          described.push_back(make_leaf_style(*leaf));
          styled.push_back(leaf);
        }
      }
      style = combine_properties(described);
      show_default_stroke(style);
    }
    for(auto& section : style) {
      if(leaves.empty()) {
        set_read_only(section);
      }
    }
    if(styles) {
      styles->insert_or_assign(group.get_id(), style);
    }
    sections.insert(sections.end(), style.begin(), style.end());
  }

  void set_position(
      PropertyDescriptor& section, const std::optional<Rect>& frame) {
    std::erase_if(section.m_children, [&] (auto& property) {
      if(property.m_path != "transform.x" &&
          property.m_path != "transform.y") {
        return false;
      } else if(!frame) {
        return true;
      }
      property.m_value =
        property.m_path == "transform.x" ? frame->m_x : frame->m_y;
      property.m_is_mixed = false;
      return false;
    });
  }

  void clear_scroll(PropertyDescriptor& section) {
    for(auto& property : section.m_children) {
      if(property.m_path == "transform.scroll") {
        property.m_value = Choice(0, SCROLL_DIRECTIONS);
        property.m_is_mixed = false;
      }
    }
  }

  void limit_size(
      std::vector<PropertyDescriptor>& sections, const StackLimits& limits) {
    auto transform = std::find_if(sections.begin(), sections.end(),
      [] (const auto& section) {
        return section.m_path == "transform";
      });
    if(transform == sections.end()) {
      return;
    }
    for(auto& property : transform->m_children) {
      if(property.m_path == "transform.width") {
        property.m_is_read_only |= limits.m_is_width_fixed;
      } else if(property.m_path == "transform.height") {
        property.m_is_read_only |= limits.m_is_height_fixed;
      }
    }
  }

  bool is_content_background(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    auto parent = node && !node->m_parent.is_nil() ?
      document.find(node->m_parent) : nullptr;
    auto group = parent ? parent->get_group() : nullptr;
    if(!group || parent->m_children.empty() ||
        parent->m_children.front() != id) {
      return false;
    }
    if(group->m_stack) {
      return group->m_stack->m_has_background;
    }
    return group->m_padding && group->m_padding->m_has_background;
  }

  void limit_stack_pins(std::vector<PropertyDescriptor>& sections,
      const Document& document, const std::vector<NodeId>& nodes) {
    auto layout = std::find_if(sections.begin(), sections.end(),
      [] (const auto& section) {
        return section.m_path == "layout";
      });
    if(layout == sections.end() || std::any_of(nodes.begin(), nodes.end(),
        [&] (const auto& id) {
          return is_content_background(document, id);
        })) {
      return;
    }
    auto is_in_stack = [&] (Orientation orientation) {
      return std::any_of(nodes.begin(), nodes.end(), [&] (const auto& id) {
        return get_stack_direction(document, id) == orientation;
      });
    };
    auto limited = std::vector<std::string>();
    if(is_in_stack(Orientation::HORIZONTAL)) {
      limited = {"layout.responsive.width", "layout.responsive.left",
        "layout.responsive.right"};
    } else if(is_in_stack(Orientation::VERTICAL)) {
      limited = {"layout.responsive.height", "layout.responsive.top",
        "layout.responsive.bottom"};
    }
    for(auto& property : layout->m_children) {
      if(property.m_path != "layout.responsive") {
        continue;
      }
      for(auto& pin : property.m_children) {
        if(std::find(limited.begin(), limited.end(), pin.m_path) !=
            limited.end()) {
          pin.m_is_read_only = true;
        }
      }
    }
  }

  void add_item_spacing(std::vector<PropertyDescriptor>& sections,
      const Document& document, const std::vector<NodeId>& nodes,
      const TextMeasurer& measurer) {
    auto layout = std::find_if(sections.begin(), sections.end(),
      [] (const auto& section) {
        return section.m_path == "layout";
      });
    if(layout != sections.end()) {
      add_item_spacing_properties(document, nodes, measurer, *layout);
    }
  }

  std::vector<PropertyDescriptor> extract_node_properties(
      const Document& document, const NodeId& id,
      const TextMeasurer& measurer, const TextSelection* selection,
      GroupStyles* styles) {
    auto sections = std::vector<PropertyDescriptor>();
    auto node = document.find(id);
    if(!node) {
      return sections;
    }
    auto placement = get_placement(document, *node);
    auto& displayed = placement ? *placement->m_node : *node;
    auto artboard = displayed.get_artboard();
    auto shape = displayed.get_shape();
    auto text = displayed.get_text();
    auto group = displayed.get_group();
    sections.push_back(make_property("align", "Align"));
    sections.push_back(make_boolean(displayed));
    sections.push_back(make_component(document, displayed));
    if(placement) {
      sections.push_back(
        make_transform(document, *node, displayed, *placement, measurer));
    }
    sections.push_back(make_layout(document, *node, displayed));
    if(artboard) {
      sections.push_back(make_scrolling(*artboard));
    }
    if(text) {
      if(selection && (!selection->is_editing() ||
          selection->get_node() != id)) {
        selection = nullptr;
      }
      sections.push_back(make_text(*text, measurer, selection));
    }
    sections.push_back(make_appearance(displayed));
    if(shape) {
      if(auto geometry = make_geometry(*shape)) {
        sections.push_back(std::move(*geometry));
      }
      if(!is_line(displayed)) {
        sections.push_back(make_fill(shape->m_style.m_fill));
      }
      sections.push_back(make_stroke(shape->m_style.m_stroke, displayed));
      sections.push_back(make_effects(shape->m_style.m_effects, displayed));
    } else if(text) {
      sections.push_back(make_fill(text->m_style.m_fill));
      sections.push_back(make_stroke(text->m_style.m_stroke, displayed));
      sections.push_back(make_effects(text->m_style.m_effects, displayed));
    } else if(artboard) {
      sections.push_back(make_fill(artboard->m_background));
      sections.push_back(make_grid(*artboard));
      return sections;
    } else if(group) {
      add_group_style(document, displayed, sections, styles);
    }
    sections.push_back(make_export(displayed));
    return sections;
  }
}

std::vector<PropertyDescriptor> Rellu::extract_properties(
    const Document& document, const NodeId& id, const TextMeasurer& measurer,
    const TextSelection* selection) {
  return extract_common_properties(
    document, std::vector{id}, measurer, selection, nullptr);
}

std::vector<PropertyDescriptor> Rellu::extract_common_properties(
    const Document& document, const std::vector<NodeId>& nodes,
    const TextMeasurer& measurer, const TextSelection* selection,
    GroupStyles* styles) {
  if(nodes.empty()) {
    return {};
  } else if(nodes.size() == 1) {
    auto sections = extract_node_properties(
      document, nodes.front(), measurer, selection, styles);
    limit_size(sections, get_stack_limits(document, nodes));
    limit_stack_pins(sections, document, nodes);
    add_item_spacing(sections, document, nodes, measurer);
    return sections;
  }
  auto described = std::vector<std::vector<PropertyDescriptor>>();
  for(auto& id : nodes) {
    described.push_back(
      extract_node_properties(document, id, measurer, selection, styles));
  }
  auto sections = combine_properties(described);
  add_line_fills(sections, document, nodes, described);
  for(auto& section : sections) {
    if(section.m_path == "transform") {
      set_position(section, get_frame(document, nodes, measurer));
      clear_scroll(section);
    } else if(section.m_path == "geometry") {
      set_corner_mode(section);
    } else if(section.m_path == "layout") {
      set_padding_mode(section);
    } else if(section.m_path == "component") {
      section.m_label = "Component";
      section.m_children.clear();
    }
  }
  limit_size(sections, get_stack_limits(document, nodes));
  limit_stack_pins(sections, document, nodes);
  add_item_spacing(sections, document, nodes, measurer);
  return sections;
}

std::optional<Rect> Rellu::get_frame(const Document& document,
    const std::vector<NodeId>& nodes, const TextMeasurer& measurer) {
  auto node = nodes.size() == 1 ? document.find(nodes.front()) : nullptr;
  if(node && node->get_artboard()) {
    return node->get_artboard()->m_frame;
  }
  auto bounds = std::optional<Rect>();
  for(auto& id : nodes) {
    auto selected = document.find(id);
    if(!selected) {
      continue;
    }
    if(auto box = get_box(document, *selected, measurer)) {
      accumulate(bounds, get_world_transform(document, id).map(*box));
    }
  }
  if(!bounds) {
    return bounds;
  }
  auto origin = get_artboard_origin(document, nodes);
  bounds->m_x -= origin.m_x;
  bounds->m_y -= origin.m_y;
  if(node) {
    if(auto frame = get_node_frame(document, *node,
        get_transform(document, node->get_id()), measurer)) {
      bounds->m_width = frame->m_width;
      bounds->m_height = frame->m_height;
    }
  }
  return bounds;
}

Size Rellu::get_shown_size(const Node& node, Size content) {
  auto group = node.get_group();
  if(!group || !group->m_component_instance) {
    return content;
  }
  auto& size = group->m_component_instance->m_size;
  if(size.m_width > 0 && size.m_height > 0) {
    return size;
  }
  return content;
}

const PropertyDescriptor* Rellu::find_property(
    const std::vector<PropertyDescriptor>& properties, std::string_view path) {
  for(auto& property : properties) {
    if(property.m_path == path) {
      return &property;
    }
    if(path.starts_with(property.m_path) &&
        path.size() > property.m_path.size() &&
        path[property.m_path.size()] == '.') {
      return find_property(property.m_children, path);
    }
  }
  return nullptr;
}

QString Rellu::to_text(const PropertyValue& value) {
  return std::visit([] <typename T> (const T& value) -> QString {
    if constexpr(std::same_as<T, std::monostate>) {
      return QString();
    } else if constexpr(std::same_as<T, bool>) {
      return value ? "Yes" : "No";
    } else if constexpr(std::same_as<T, int>) {
      return QString::number(value);
    } else if constexpr(std::same_as<T, double>) {
      return format_number(value);
    } else if constexpr(std::same_as<T, QString>) {
      return value;
    } else if constexpr(std::same_as<T, Color>) {
      auto to_byte = [] (double component) {
        return std::clamp(
          static_cast<int>(std::lround(component * 255)), 0, 255);
      };
      auto text = QString("#%1%2%3").arg(to_byte(value.m_red), 2, 16,
        QChar('0')).arg(to_byte(value.m_green), 2, 16, QChar('0')).arg(
        to_byte(value.m_blue), 2, 16, QChar('0')).toUpper();
      if(value.m_alpha < 1) {
        text += QString(" %1%").arg(format_number(100 * value.m_alpha));
      }
      return text;
    } else if constexpr(std::same_as<T, Point>) {
      return QString("%1, %2").arg(
        format_number(value.m_x), format_number(value.m_y));
    } else if constexpr(std::same_as<T, Size>) {
      return QString("%1 x %2").arg(
        format_number(value.m_width), format_number(value.m_height));
    } else if constexpr(std::same_as<T, Fill>) {
      if(value.index() < static_cast<std::size_t>(FILL_TYPES.size())) {
        return FILL_TYPES[static_cast<int>(value.index())];
      }
      return QString();
    } else {
      if(value.m_index >= 0 && value.m_index < value.m_options.size()) {
        return value.m_options[value.m_index];
      }
      return QString::number(value.m_index);
    }
  }, value);
}

std::optional<BlendMode> Rellu::get_blend_mode(const Choice& choice) {
  if(choice.m_index < 0 || choice.m_index >= choice.m_options.size()) {
    return std::nullopt;
  }
  auto& name = choice.m_options[choice.m_index];
  if(name == PASS_THROUGH) {
    return BlendMode::NORMAL;
  }
  auto i = BLEND_MODES.indexOf(name);
  if(i < 0) {
    return std::nullopt;
  }
  return BLEND_MODE_ORDER[i];
}

std::optional<PaddingSide> Rellu::get_padding_side(std::string_view path) {
  if(path == "layout.padding.all") {
    return PaddingSide::ALL;
  } else if(path == "layout.padding.top") {
    return PaddingSide::TOP;
  } else if(path == "layout.padding.right") {
    return PaddingSide::RIGHT;
  } else if(path == "layout.padding.bottom") {
    return PaddingSide::BOTTOM;
  } else if(path == "layout.padding.left") {
    return PaddingSide::LEFT;
  }
  return std::nullopt;
}
