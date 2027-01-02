#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <deque>
#include <exception>
#include <execution>
#include <functional>
#include <map>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <numeric>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CompositeCommand.hpp"
#include "Rellu/Commands/CreationCommands.hpp"
#include "Rellu/Commands/HeaderCommands.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/InstanceIndex.hpp"
#include "Rellu/Commands/LabeledCommand.hpp"
#include "Rellu/Commands/Layouts.hpp"
#include "Rellu/Commands/NodeSelection.hpp"
#include "Rellu/Commands/PropertyCommands.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/ResponsiveResize.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Commands/TextCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Geometry/Equality.hpp"
#include "Rellu/Geometry/Path.hpp"
#include "Rellu/Model/IdMap.hpp"
#include "Rellu/Model/IdSet.hpp"
#include "Rellu/Model/ReferenceResolution.hpp"
#include "Rellu/Model/ShapeGeometry.hpp"

using namespace Rellu;

struct Rellu::ComponentTrees {
  std::unordered_map<NodeId, ComponentId> m_masters;
  std::unordered_map<NodeId, std::pair<ComponentId, StateId>> m_states;

  explicit ComponentTrees(const Document& document) {
    for(auto& entry : document.get_resources().m_components) {
      m_masters.emplace(entry.second.m_master, entry.first);
      for(auto& state : entry.second.m_states) {
        m_states.emplace(state.m_tree, std::pair(entry.first, state.m_id));
      }
    }
  }
};

namespace {
  constexpr auto MAXIMUM_DEPTH = 256;
  constexpr auto MAXIMUM_NESTING = 16;
  constexpr auto MARGIN_PROPERTY = std::string_view("contentStackMarginAfter");
  constexpr auto PADDING_PROPERTY = std::string_view("contentPadding");
  constexpr auto BACKGROUND_PROPERTY =
    std::string_view("hasContentBackground");
  constexpr auto PROPERTY_CHANGES = ChangeMask::NAME |
    ChangeMask::VISIBILITY | ChangeMask::LOCK | ChangeMask::TRANSFORM |
    ChangeMask::OPACITY | ChangeMask::BLEND_MODE | ChangeMask::ISOLATION |
    ChangeMask::CONSTRAINTS | ChangeMask::EXPORT | ChangeMask::GEOMETRY |
    ChangeMask::STYLE | ChangeMask::TEXT | ChangeMask::ROLES;
  constexpr auto HEADER_CHANGES = ChangeMask::NAME | ChangeMask::VISIBILITY |
    ChangeMask::LOCK | ChangeMask::TRANSFORM | ChangeMask::OPACITY |
    ChangeMask::BLEND_MODE | ChangeMask::ISOLATION | ChangeMask::CONSTRAINTS |
    ChangeMask::EXPORT;
  constexpr auto LAYOUT_CHANGES =
    ChangeMask::TRANSFORM | ChangeMask::GEOMETRY | ChangeMask::ROLES;
  constexpr auto CONTENT_CHANGES = ChangeMask::GEOMETRY |
    ChangeMask::STYLE | ChangeMask::TEXT | ChangeMask::CHILDREN |
    ChangeMask::ROLES | ChangeMask::REFERENCE;
  constexpr auto OWN_HEADER_CHANGES = ChangeMask::NAME |
    ChangeMask::VISIBILITY | ChangeMask::LOCK | ChangeMask::OPACITY |
    ChangeMask::BLEND_MODE | ChangeMask::ISOLATION | ChangeMask::CONSTRAINTS |
    ChangeMask::EXPORT;

  constexpr auto ROOT_PLACEMENT_CHANGES = LAYOUT_CHANGES | ChangeMask::TEXT |
    ChangeMask::CONSTRAINTS | ChangeMask::REFERENCE;
  constexpr auto PLACEMENT_CHANGES =
    ROOT_PLACEMENT_CHANGES | ChangeMask::CHILDREN;
  constexpr auto MAXIMUM_LAYOUT_PASSES = 8;
  constexpr auto LAYOUT_TOLERANCE = 0.05;
  constexpr auto PARALLEL_COUNT = std::size_t(1024);
  constexpr auto SIZE_TOLERANCE = 0.5;
  constexpr auto APART_TOLERANCE = 1.0;
  constexpr auto SIZE_CHANGES = ChangeMask::VISIBILITY | ChangeMask::TRANSFORM |
    ChangeMask::GEOMETRY | ChangeMask::TEXT | ChangeMask::CHILDREN |
    ChangeMask::ROLES | ChangeMask::REFERENCE;
  constexpr auto RESHAPING_CHANGES = ChangeMask::GEOMETRY | ChangeMask::TEXT |
    ChangeMask::CHILDREN | ChangeMask::ROLES;
  constexpr auto PARALLEL_SOURCES = std::size_t(32);
  constexpr auto PARALLEL_LOOKUPS = std::size_t(1024);
  constexpr auto PARALLEL_REFERENCES = std::size_t(16);
  constexpr auto CONFORMED_CHUNK = std::size_t(256);
  constexpr auto OVERFLOW_PRECISION = 1e-6;
  constexpr auto PLACE_PRECISION = 1e-9;
  constexpr auto PADDING_PROPERTIES = std::array<std::string_view, 3>({
    "contentPadding", "hasContentBackground", "isContentAware"});
  constexpr auto LAYOUT_PROPERTIES = std::array<std::string_view, 13>({
    "transform", "rotation", "width", "height", "radiusX", "radiusY",
    "startX", "startY", "endX", "endY", "pathData", "textFrame",
    "repeatGridStructure"});

  constexpr auto PLACED_PROPERTIES = std::array<std::string_view, 12>({
    "transform", "rotation", "width", "height", "radiusX", "radiusY",
    "startX", "startY", "endX", "endY", "pathData", "textFrame"});
  constexpr auto LINE_PROPERTIES = std::array<std::string_view, 6>({
    "transform", "rotation", "startX", "startY", "endX", "endY"});
  constexpr auto ARRANGED_PROPERTIES = std::array<std::string_view, 12>({
    "constraintsDisabled", "constraintLeft", "constraintRight",
    "constraintTop", "constraintBottom", "constraintWidth",
    "constraintHeight", "contentPadding", "isContentAware",
    "hasContentBackground", "contentStackType", "repeatGridStructure"});

  constexpr auto CONSTRAINT_PROPERTIES = std::array<std::string_view, 8>({
    "constraintsDisabled", "customConstraints", "constraintLeft",
    "constraintRight", "constraintTop", "constraintBottom",
    "constraintWidth", "constraintHeight"});
  constexpr auto STRUCTURE_PROPERTIES = std::array<std::string_view, 9>({
    "width", "height", "paddingX", "paddingY", "columns", "rows", "cellWidth",
    "cellHeight", "repeatGridStructure"});

  const auto JOINT_PROPERTIES =
    std::to_array<std::vector<std::string_view>>({
      {"name", "isCustomNameInherited"},
      {"transform", "rotation"},
      {"constraintsDisabled", "customConstraints", "constraintLeft",
        "constraintRight", "constraintTop", "constraintBottom",
        "constraintWidth", "constraintHeight"},
      {"fill", "fillEnabled"},
      {"shadow", "innerShadow", "blur"},
      {"width", "height", "topLeftCornerRadius", "topRightCornerRadius",
        "bottomRightCornerRadius", "bottomLeftCornerRadius", "radiusX",
        "radiusY", "startX", "startY", "endX", "endY", "pathData"},
      {"textAlign", "lineSpacing", "paragraphSpacing"},
      {"contentPadding", "hasContentBackground"}});

  using Names = std::vector<std::string>;

  bool contains(const std::vector<NodeId>& ids, const NodeId& id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
  }

  bool contains(const Names& names, std::string_view name) {
    return std::find(names.begin(), names.end(), name) != names.end();
  }

  bool has_any(const Names& names, const auto& properties) {
    return std::ranges::any_of(names, [&] (const auto& name) {
      return std::ranges::contains(properties, name);
    });
  }

  void add_name(Names& names, std::string_view name) {
    if(!contains(names, name)) {
      names.push_back(std::string(name));
    }
  }

  void fit_runs(std::vector<TextRun>& runs, std::size_t length) {
    auto total = std::size_t(0);
    for(auto i = std::size_t(0); i != runs.size(); ++i) {
      if(total >= length && i != 0) {
        runs.erase(runs.begin() + i, runs.end());
        break;
      }
      runs[i].m_length = std::min(runs[i].m_length, length - total);
      total += runs[i].m_length;
    }
    if(!runs.empty() && total < length) {
      runs.back().m_length += length - total;
    }
  }

  bool is_same(const auto& left, const auto& right) {
    if constexpr(std::is_floating_point_v<std::decay_t<decltype(left)>>) {
      return equals(left, right);
    } else {
      return left == right;
    }
  }

  struct Growth {
    Size m_size;
    Size m_overflow;
  };

  bool has_fitted_background(const Group& group) {
    if(group.m_stack) {
      return group.m_stack->m_has_background;
    }
    return group.m_padding && group.m_padding->m_has_background &&
      group.m_padding->m_is_content_aware;
  }

  Size subtract(Size left, Size right) {
    return Size(left.m_width - right.m_width, left.m_height - right.m_height);
  }

  bool is_known(Size size) {
    return size.m_width != 0 || size.m_height != 0;
  }

  Size get_total(const Margins& margins) {
    return Size(margins.m_left + margins.m_right,
      margins.m_top + margins.m_bottom);
  }

  bool is_near(double left, double right) {
    return std::abs(left - right) <= LAYOUT_TOLERANCE;
  }

  bool is_near(const Size& left, const Size& right) {
    return is_near(left.m_width, right.m_width) &&
      is_near(left.m_height, right.m_height);
  }

  bool is_near(const Margins& left, const Margins& right) {
    return is_near(left.m_top, right.m_top) &&
      is_near(left.m_right, right.m_right) &&
      is_near(left.m_bottom, right.m_bottom) &&
      is_near(left.m_left, right.m_left);
  }

  bool is_near(const Matrix& left, const Matrix& right) {
    constexpr auto SCALE = 100;
    return is_near(left.m_tx, right.m_tx) && is_near(left.m_ty, right.m_ty) &&
      is_near(SCALE * left.m_a, SCALE * right.m_a) &&
      is_near(SCALE * left.m_b, SCALE * right.m_b) &&
      is_near(SCALE * left.m_c, SCALE * right.m_c) &&
      is_near(SCALE * left.m_d, SCALE * right.m_d);
  }

  bool is_near(const Matrix& left, const Matrix& right, double tolerance) {
    auto is_close = [&] (double left, double right) {
      return std::abs(left - right) <= tolerance;
    };
    return is_close(left.m_a, right.m_a) && is_close(left.m_b, right.m_b) &&
      is_close(left.m_c, right.m_c) && is_close(left.m_d, right.m_d) &&
      is_close(left.m_tx, right.m_tx) && is_close(left.m_ty, right.m_ty);
  }

  bool is_near(const ShapeGeometry& left, const ShapeGeometry& right) {
    auto left_path = to_path(left);
    auto right_path = to_path(right);
    if(left_path.is_empty() || right_path.is_empty()) {
      return left == right;
    }
    auto a = get_bounds(left_path);
    auto b = get_bounds(right_path);
    return is_near(a.m_x, b.m_x) && is_near(a.m_y, b.m_y) &&
      is_near(a.get_size(), b.get_size());
  }

  const Style* get_style(const Node& node) {
    if(auto shape = node.get_shape()) {
      return &shape->m_style;
    } else if(auto text = node.get_text()) {
      return &text->m_style;
    }
    return nullptr;
  }

  std::optional<Margins> get_padding(const Group& group) {
    if(group.m_stack) {
      return group.m_stack->m_padding;
    } else if(group.m_padding) {
      return group.m_padding->m_padding;
    }
    return std::nullopt;
  }

  bool has_background(const Group& group) {
    if(group.m_stack) {
      return group.m_stack->m_has_background;
    } else if(group.m_padding) {
      return group.m_padding->m_has_background;
    }
    return false;
  }

  Shape* edit_shape(Node& node) {
    if(auto shape = std::get_if<Box<Shape>>(&node.m_payload)) {
      return &shape->edit();
    }
    return nullptr;
  }

  Text* edit_text(Node& node) {
    if(auto text = std::get_if<Box<Text>>(&node.m_payload)) {
      return &text->edit();
    }
    return nullptr;
  }

  Style* edit_style(Node& node) {
    if(auto shape = edit_shape(node)) {
      return &shape->m_style;
    } else if(auto text = edit_text(node)) {
      return &text->m_style;
    }
    return nullptr;
  }

  void copy_header(const NodeHeader& from, NodeHeader& to, ChangeMask mask) {
    if(is_set(mask, ChangeMask::NAME)) {
      to.m_name = from.m_name;
      to.m_has_custom_name = from.m_has_custom_name;
      to.m_has_external_name = from.m_has_external_name;
      to.m_is_naming_disabled = from.m_is_naming_disabled;
    }
    if(is_set(mask, ChangeMask::VISIBILITY)) {
      to.m_is_visible = from.m_is_visible;
    }
    if(is_set(mask, ChangeMask::LOCK)) {
      to.m_is_locked = from.m_is_locked;
    }
    if(is_set(mask, ChangeMask::OPACITY)) {
      to.m_opacity = from.m_opacity;
    }
    if(is_set(mask, ChangeMask::BLEND_MODE)) {
      to.m_blend_mode = from.m_blend_mode;
    }
    if(is_set(mask, ChangeMask::ISOLATION)) {
      to.m_is_isolated = from.m_is_isolated;
    }
    if(is_set(mask, ChangeMask::CONSTRAINTS)) {
      to.m_constraints = from.m_constraints;
      to.m_is_fixed_position = from.m_is_fixed_position;
      to.m_aspect_lock = from.m_aspect_lock;
    }
    if(is_set(mask, ChangeMask::EXPORT)) {
      to.m_is_marked_for_export = from.m_is_marked_for_export;
    }
  }

  using Comparison =
    std::function<void (const Node& node, const Node& source, Names& names)>;
  using Assignment = std::function<
    void (Node& node, const Node& source, const Names& overridden)>;

  struct Field {
    ChangeMask m_mask;
    std::vector<std::string_view> m_names;
    Comparison m_compare;
    Assignment m_assign;
  };

  std::optional<FillPaint> get_paint(const Fill& fill) {
    if(auto none = std::get_if<NoFill>(&fill)) {
      return none->m_paint;
    }
    return std::visit([] (const auto& paint) -> std::optional<FillPaint> {
      if constexpr(std::is_same_v<std::decay_t<decltype(paint)>, NoFill>) {
        return std::nullopt;
      } else {
        return FillPaint(paint);
      }
    }, fill);
  }

  Field make_header_field(ChangeMask mask, std::string_view name,
      auto member) {
    return Field(mask, {name},
      [=] (const Node& node, const Node& source, Names& names) {
        if(!is_same(member(node.m_header), member(source.m_header))) {
          add_name(names, name);
        }
      },
      [=] (Node& node, const Node& source, const Names&) {
        member(node.m_header) = member(source.m_header);
      });
  }

  Field make_constraint_field(std::string_view name, bool Constraints::*flag) {
    return make_header_field(ChangeMask::CONSTRAINTS, name,
      [=] (auto& header) -> auto& {
        return header.m_constraints.*flag;
      });
  }

  Field make_stroke_field(std::string_view name, auto member) {
    return Field(ChangeMask::STYLE, {name},
      [=] (const Node& node, const Node& source, Names& names) {
        auto style = get_style(node);
        auto source_style = get_style(source);
        if(!style || !source_style || !style->m_stroke) {
          return;
        }
        auto stroke = source_style->m_stroke.value_or(Stroke());
        if(!source_style->m_stroke) {
          stroke.m_is_enabled = false;
        }
        if(!is_same(member(*style->m_stroke), member(stroke))) {
          add_name(names, name);
        }
      },
      [=] (Node& node, const Node& source, const Names&) {
        auto source_style = get_style(source);
        if(!source_style || !source_style->m_stroke) {
          return;
        }
        auto style = get_style(node);
        if(!style || !style->m_stroke) {
          return;
        }
        auto edited = edit_style(node);
        member(*edited->m_stroke) = member(*source_style->m_stroke);
      });
  }

  bool is_effect(const Effect& effect, std::size_t kind) {
    return effect.index() == kind;
  }

  std::vector<Effect> get_effects(const Style& style, std::size_t kind) {
    auto effects = std::vector<Effect>();
    for(auto& effect : style.m_effects) {
      if(is_effect(effect, kind)) {
        effects.push_back(effect);
      }
    }
    return effects;
  }

  Field make_effect_field(std::string_view name, std::size_t kind) {
    return Field(ChangeMask::STYLE, {name},
      [=] (const Node& node, const Node& source, Names& names) {
        auto style = get_style(node);
        auto source_style = get_style(source);
        if(style && source_style &&
            get_effects(*style, kind) != get_effects(*source_style, kind)) {
          add_name(names, name);
        }
      },
      [=] (Node& node, const Node& source, const Names&) {
        auto source_style = get_style(source);
        if(!source_style || !get_style(node)) {
          return;
        }
        auto replacement = get_effects(*source_style, kind);
        auto& effects = edit_style(node)->m_effects;
        auto position = std::find_if(effects.begin(), effects.end(),
          [&] (const auto& effect) { return is_effect(effect, kind); });
        auto index = static_cast<std::size_t>(position - effects.begin());
        std::erase_if(effects, [&] (const auto& effect) {
          return is_effect(effect, kind);
        });
        index = std::min(index, effects.size());
        effects.insert(effects.begin() + static_cast<std::ptrdiff_t>(index),
          replacement.begin(), replacement.end());
      });
  }

  template<typename G>
  Field make_geometry_field(std::string_view name, auto member) {
    return Field(ChangeMask::GEOMETRY, {name},
      [=] (const Node& node, const Node& source, Names& names) {
        auto shape = node.get_shape();
        auto source_shape = source.get_shape();
        if(!shape || !source_shape) {
          return;
        }
        auto geometry = std::get_if<G>(&shape->m_geometry);
        auto source_geometry = std::get_if<G>(&source_shape->m_geometry);
        if(geometry && source_geometry &&
            !is_same(member(*geometry), member(*source_geometry))) {
          add_name(names, name);
        }
      },
      [=] (Node& node, const Node& source, const Names&) {
        auto source_shape = source.get_shape();
        if(!source_shape || !node.get_shape()) {
          return;
        }
        auto source_geometry = std::get_if<G>(&source_shape->m_geometry);
        if(!source_geometry ||
            !std::holds_alternative<G>(node.get_shape()->m_geometry)) {
          return;
        }
        member(std::get<G>(edit_shape(node)->m_geometry)) =
          member(*source_geometry);
      });
  }

  bool has_fine_geometry(const ShapeGeometry& geometry) {
    return std::holds_alternative<RectangleShape>(geometry) ||
      std::holds_alternative<EllipseShape>(geometry) ||
      std::holds_alternative<LineShape>(geometry);
  }

  Field make_text_style_field(std::string_view name, auto member,
      std::vector<std::string_view> names = {}) {
    names.insert(names.begin(), name);
    return Field(ChangeMask::TEXT, std::move(names),
      [=] (const Node& node, const Node& source, Names& names) {
        auto text = node.get_text();
        auto source_text = source.get_text();
        if(text && source_text && !is_same(member(text->m_base_style),
            member(source_text->m_base_style))) {
          add_name(names, name);
        }
      },
      [=] (Node& node, const Node& source, const Names& overridden) {
        auto source_text = source.get_text();
        if(!source_text || !node.get_text()) {
          return;
        }
        auto value = member(source_text->m_base_style);
        auto text = edit_text(node);
        member(text->m_base_style) = value;
        if(contains(overridden, "text") ||
            contains(overridden, "rangedStyles")) {
          for(auto& run : text->m_runs) {
            member(run.m_style) = value;
          }
        }
      });
  }

  Field make_paragraph_field(std::string_view name, auto member) {
    return Field(ChangeMask::TEXT, {name},
      [=] (const Node& node, const Node& source, Names& names) {
        auto text = node.get_text();
        auto source_text = source.get_text();
        if(text && source_text && !is_same(member(text->m_paragraph_style),
            member(source_text->m_paragraph_style))) {
          add_name(names, name);
        }
      },
      [=] (Node& node, const Node& source, const Names&) {
        auto source_text = source.get_text();
        if(!source_text || !node.get_text()) {
          return;
        }
        member(edit_text(node)->m_paragraph_style) =
          member(source_text->m_paragraph_style);
      });
  }

  std::vector<Field> make_fields() {
    auto fields = std::vector<Field>();
    fields.push_back(Field(ChangeMask::NAME, {"name"},
      [] (const Node& node, const Node& source, Names& names) {
        if(node.m_header.m_name != source.m_header.m_name) {
          add_name(names, "name");
        }
      },
      [] (Node& node, const Node& source, const Names&) {
        node.m_header.m_name = source.m_header.m_name;
        node.m_header.m_has_custom_name = source.m_header.m_has_custom_name;
      }));
    fields.push_back(make_header_field(ChangeMask::VISIBILITY, "visible",
      [] (auto& header) -> auto& { return header.m_is_visible; }));
    fields.push_back(make_header_field(ChangeMask::LOCK, "locked",
      [] (auto& header) -> auto& { return header.m_is_locked; }));
    fields.push_back(Field(ChangeMask::TRANSFORM, {"transform"},
      [] (const Node& node, const Node& source, Names& names) {
        if(node.m_header.m_transform != source.m_header.m_transform ||
            node.m_header.m_transform_3d != source.m_header.m_transform_3d) {
          add_name(names, "transform");
        }
      },
      [] (Node& node, const Node& source, const Names&) {
        node.m_header.m_transform = source.m_header.m_transform;
        node.m_header.m_transform_3d = source.m_header.m_transform_3d;
      }));
    fields.push_back(make_header_field(ChangeMask::TRANSFORM, "rotation",
      [] (auto& header) -> auto& { return header.m_rotation; }));
    fields.push_back(make_header_field(ChangeMask::CONSTRAINTS, "aspectLock",
      [] (auto& header) -> auto& { return header.m_aspect_lock; }));
    fields.push_back(make_header_field(ChangeMask::OPACITY, "opacity",
      [] (auto& header) -> auto& { return header.m_opacity; }));
    fields.push_back(Field(ChangeMask::BLEND_MODE | ChangeMask::ISOLATION,
      {"blendMode"},
      [] (const Node& node, const Node& source, Names& names) {
        if(node.m_header.m_blend_mode != source.m_header.m_blend_mode ||
            node.m_header.m_is_isolated != source.m_header.m_is_isolated) {
          add_name(names, "blendMode");
        }
      },
      [] (Node& node, const Node& source, const Names&) {
        node.m_header.m_blend_mode = source.m_header.m_blend_mode;
        node.m_header.m_is_isolated = source.m_header.m_is_isolated;
      }));
    fields.push_back(
      make_constraint_field("constraintsDisabled", &Constraints::m_is_enabled));
    fields.push_back(
      make_constraint_field("customConstraints", &Constraints::m_is_custom));
    fields.push_back(
      make_constraint_field("constraintLeft", &Constraints::m_left));
    fields.push_back(
      make_constraint_field("constraintRight", &Constraints::m_right));
    fields.push_back(
      make_constraint_field("constraintTop", &Constraints::m_top));
    fields.push_back(
      make_constraint_field("constraintBottom", &Constraints::m_bottom));
    fields.push_back(
      make_constraint_field("constraintWidth", &Constraints::m_width));
    fields.push_back(
      make_constraint_field("constraintHeight", &Constraints::m_height));
    fields.push_back(make_header_field(ChangeMask::EXPORT, "markedForExport",
      [] (auto& header) -> auto& { return header.m_is_marked_for_export; }));
    fields.push_back(Field(ChangeMask::STYLE, {"fillEnabled"},
      [] (const Node& node, const Node& source, Names& names) {
        auto style = get_style(node);
        auto source_style = get_style(source);
        if(style && source_style && get_paint(style->m_fill) &&
            get_paint(source_style->m_fill) &&
            std::holds_alternative<NoFill>(style->m_fill) !=
              std::holds_alternative<NoFill>(source_style->m_fill)) {
          add_name(names, "fillEnabled");
        }
      },
      [] (Node& node, const Node& source, const Names&) {
        auto source_style = get_style(source);
        auto style = get_style(node);
        if(!source_style || !style) {
          return;
        }
        auto is_on = !std::holds_alternative<NoFill>(source_style->m_fill);
        if(is_on == !std::holds_alternative<NoFill>(style->m_fill)) {
          return;
        }
        auto fill = is_on ? enable_fill(style->m_fill) :
          disable_fill(style->m_fill);
        if(is_on && std::holds_alternative<NoFill>(fill)) {
          fill = source_style->m_fill;
        }
        edit_style(node)->m_fill = std::move(fill);
      }));
    fields.push_back(Field(ChangeMask::STYLE, {"fill"},
      [] (const Node& node, const Node& source, Names& names) {
        auto style = get_style(node);
        auto source_style = get_style(source);
        if(style && source_style &&
            get_paint(style->m_fill) != get_paint(source_style->m_fill)) {
          add_name(names, "fill");
        }
      },
      [] (Node& node, const Node& source, const Names&) {
        auto source_style = get_style(source);
        if(!source_style || !get_style(node)) {
          return;
        }
        auto is_on = !std::holds_alternative<NoFill>(get_style(node)->m_fill);
        auto fill = is_on ? enable_fill(source_style->m_fill) :
          disable_fill(source_style->m_fill);
        edit_style(node)->m_fill = fill;
        if(auto solid = std::get_if<SolidFill>(&fill)) {
          if(auto text = edit_text(node)) {
            text->m_base_style.m_color = solid->m_color;
            for(auto& run : text->m_runs) {
              run.m_style.m_color = solid->m_color;
            }
          }
        }
      }));
    fields.push_back(Field(ChangeMask::STYLE, {"stroke"},
      [] (const Node& node, const Node& source, Names& names) {
        auto style = get_style(node);
        auto source_style = get_style(source);
        if(!style || !source_style) {
          return;
        }
        auto& stroke = style->m_stroke;
        auto& source_stroke = source_style->m_stroke;
        if(!stroke != !source_stroke || stroke && (
            stroke->m_color != source_stroke->m_color ||
            stroke->m_cap != source_stroke->m_cap ||
            stroke->m_join != source_stroke->m_join ||
            !equals(stroke->m_miter_limit, source_stroke->m_miter_limit))) {
          add_name(names, "stroke");
        }
      },
      [] (Node& node, const Node& source, const Names&) {
        auto source_style = get_style(source);
        if(!source_style || !get_style(node)) {
          return;
        }
        auto& stroke = edit_style(node)->m_stroke;
        auto& source_stroke = source_style->m_stroke;
        if(!stroke || !source_stroke) {
          stroke = source_stroke;
          return;
        }
        stroke->m_color = source_stroke->m_color;
        stroke->m_cap = source_stroke->m_cap;
        stroke->m_join = source_stroke->m_join;
        stroke->m_miter_limit = source_stroke->m_miter_limit;
      }));
    fields.push_back(make_stroke_field("strokeEnabled",
      [] (auto& stroke) -> auto& { return stroke.m_is_enabled; }));
    fields.push_back(make_stroke_field("strokeWidth",
      [] (auto& stroke) -> auto& { return stroke.m_width; }));
    fields.push_back(make_stroke_field("strokePosition",
      [] (auto& stroke) -> auto& { return stroke.m_alignment; }));
    fields.push_back(make_stroke_field("dashArray",
      [] (auto& stroke) -> auto& { return stroke.m_dashes; }));
    fields.push_back(make_effect_field("shadow", 0));
    fields.push_back(make_effect_field("innerShadow", 1));
    fields.push_back(make_effect_field("blur", 2));
    fields.push_back(make_geometry_field<RectangleShape>("width",
      [] (auto& rectangle) {
        return std::tie(rectangle.m_bounds.m_x, rectangle.m_bounds.m_width);
      }));
    fields.push_back(make_geometry_field<RectangleShape>("height",
      [] (auto& rectangle) {
        return std::tie(rectangle.m_bounds.m_y, rectangle.m_bounds.m_height);
      }));
    fields.push_back(make_geometry_field<RectangleShape>("topLeftCornerRadius",
      [] (auto& rectangle) -> auto& { return rectangle.m_radii.m_top_left; }));
    fields.push_back(make_geometry_field<RectangleShape>("topRightCornerRadius",
      [] (auto& rectangle) -> auto& { return rectangle.m_radii.m_top_right; }));
    fields.push_back(make_geometry_field<RectangleShape>(
      "bottomRightCornerRadius", [] (auto& rectangle) -> auto& {
        return rectangle.m_radii.m_bottom_right;
      }));
    fields.push_back(make_geometry_field<RectangleShape>(
      "bottomLeftCornerRadius", [] (auto& rectangle) -> auto& {
        return rectangle.m_radii.m_bottom_left;
      }));
    fields.push_back(make_geometry_field<EllipseShape>("radiusX",
      [] (auto& ellipse) {
        return std::tie(ellipse.m_center.m_x, ellipse.m_x_radius);
      }));
    fields.push_back(make_geometry_field<EllipseShape>("radiusY",
      [] (auto& ellipse) {
        return std::tie(ellipse.m_center.m_y, ellipse.m_y_radius);
      }));
    fields.push_back(make_geometry_field<LineShape>("startX",
      [] (auto& line) -> auto& { return line.m_start.m_x; }));
    fields.push_back(make_geometry_field<LineShape>("startY",
      [] (auto& line) -> auto& { return line.m_start.m_y; }));
    fields.push_back(make_geometry_field<LineShape>("endX",
      [] (auto& line) -> auto& { return line.m_end.m_x; }));
    fields.push_back(make_geometry_field<LineShape>("endY",
      [] (auto& line) -> auto& { return line.m_end.m_y; }));
    fields.push_back(Field(ChangeMask::GEOMETRY, {"pathData"},
      [] (const Node& node, const Node& source, Names& names) {
        auto shape = node.get_shape();
        auto source_shape = source.get_shape();
        if(!shape || !source_shape) {
          return;
        }
        if(shape->m_geometry.index() != source_shape->m_geometry.index() ||
            !has_fine_geometry(shape->m_geometry) &&
            shape->m_geometry != source_shape->m_geometry) {
          add_name(names, "pathData");
        }
      },
      [] (Node& node, const Node& source, const Names&) {
        auto source_shape = source.get_shape();
        if(!source_shape || !node.get_shape()) {
          return;
        }
        auto& geometry = node.get_shape()->m_geometry;
        if(geometry.index() != source_shape->m_geometry.index() ||
            !has_fine_geometry(geometry)) {
          edit_shape(node)->m_geometry = source_shape->m_geometry;
        }
      }));
    fields.push_back(Field(ChangeMask::GEOMETRY, {"textFrame"},
      [] (const Node& node, const Node& source, Names& names) {
        auto text = node.get_text();
        auto source_text = source.get_text();
        if(text && source_text && text->m_frame != source_text->m_frame) {
          add_name(names, "textFrame");
        }
      },
      [] (Node& node, const Node& source, const Names&) {
        auto source_text = source.get_text();
        if(source_text && node.get_text()) {
          edit_text(node)->m_frame = source_text->m_frame;
        }
      }));
    fields.push_back(Field(ChangeMask::TEXT, {"text"},
      [] (const Node& node, const Node& source, Names& names) {
        auto text = node.get_text();
        auto source_text = source.get_text();
        if(text && source_text &&
            *text->m_content != *source_text->m_content) {
          add_name(names, "text");
        }
      },
      [] (Node& node, const Node& source, const Names& overridden) {
        auto source_text = source.get_text();
        if(!source_text || !node.get_text()) {
          return;
        }
        auto text = edit_text(node);
        text->m_content = source_text->m_content;
        text->m_layout = std::nullopt;
        fit_runs(text->m_runs, text->m_content->size());
        if(!contains(overridden, "rangedStyles") &&
            text->m_runs == source_text->m_runs) {
          text->m_layout = source_text->m_layout;
        }
      }));
    fields.push_back(Field(ChangeMask::TEXT, {"rangedStyles"},
      [] (const Node& node, const Node& source, Names& names) {
        auto text = node.get_text();
        auto source_text = source.get_text();
        if(text && source_text && text->m_runs != source_text->m_runs) {
          add_name(names, "rangedStyles");
        }
      },
      [] (Node& node, const Node& source, const Names&) {
        auto source_text = source.get_text();
        if(!source_text || !node.get_text()) {
          return;
        }
        auto text = edit_text(node);
        text->m_runs = source_text->m_runs;
        fit_runs(text->m_runs, text->m_content->size());
        if(*text->m_content == *source_text->m_content) {
          text->m_layout = source_text->m_layout;
        } else {
          text->m_layout = std::nullopt;
        }
      }));
    fields.push_back(make_text_style_field("fontFamily",
      [] (auto& style) -> auto& { return style.m_font.m_family; }));
    fields.push_back(make_text_style_field("fontStyle",
      [] (auto& style) -> auto& { return style.m_font.m_style; }));
    fields.push_back(make_text_style_field("postscriptName",
      [] (auto& style) -> auto& { return style.m_font.m_postscript_name; },
      {"fontFamily", "fontStyle"}));
    fields.push_back(make_text_style_field("fontSize",
      [] (auto& style) -> auto& { return style.m_font.m_size; }));
    fields.push_back(make_text_style_field("charSpacing",
      [] (auto& style) -> auto& { return style.m_letter_spacing; }));
    fields.push_back(make_text_style_field("underline",
      [] (auto& style) -> auto& { return style.m_is_underlined; }));
    fields.push_back(make_text_style_field("strikethrough",
      [] (auto& style) -> auto& { return style.m_is_struck_through; }));
    fields.push_back(make_text_style_field("textTransform",
      [] (auto& style) -> auto& { return style.m_transform; }));
    fields.push_back(make_text_style_field("textScript",
      [] (auto& style) -> auto& { return style.m_script; }));
    fields.push_back(make_paragraph_field("textAlign",
      [] (auto& style) -> auto& { return style.m_alignment; }));
    fields.push_back(make_paragraph_field("lineSpacing",
      [] (auto& style) -> auto& { return style.m_line_height; }));
    fields.push_back(make_paragraph_field("paragraphSpacing",
      [] (auto& style) -> auto& { return style.m_paragraph_spacing; }));
    fields.push_back(Field(ChangeMask::ROLES, {"contentStackMarginAfter"},
      [] (const Node&, const Node&, Names&) {},
      [] (Node& node, const Node& source, const Names&) {
        auto group = std::get_if<Group>(&node.m_payload);
        auto source_group = source.get_group();
        if(!group || !source_group) {
          return;
        }
        auto stack = source_group->m_stack;
        if(stack) {
          auto spacing = std::map<NodeId, double>();
          for(auto& entry : stack->m_spacing) {
            auto position = std::find(source.m_children.begin(),
              source.m_children.end(), entry.first);
            auto index =
              static_cast<std::size_t>(position - source.m_children.begin());
            if(index < node.m_children.size()) {
              spacing.emplace(node.m_children[index], entry.second);
            }
          }
          stack->m_spacing = std::move(spacing);
          if(group->m_stack) {
            stack->m_padding = group->m_stack->m_padding;
            stack->m_has_background = group->m_stack->m_has_background;
          }
        }
        auto padding = source_group->m_padding;
        if(padding && group->m_padding) {
          padding->m_padding = group->m_padding->m_padding;
          padding->m_has_background = group->m_padding->m_has_background;
        }
        if(group->m_stack != stack) {
          group->m_stack = std::move(stack);
        }
        if(group->m_padding != padding) {
          group->m_padding = std::move(padding);
        }
      }));
    fields.push_back(Field(ChangeMask::ROLES, {"contentPadding"},
      [] (const Node& node, const Node& source, Names& names) {
        auto group = node.get_group();
        auto source_group = source.get_group();
        if(group && source_group &&
            get_padding(*group) != get_padding(*source_group)) {
          add_name(names, "contentPadding");
        }
      },
      [] (Node& node, const Node& source, const Names&) {
        auto group = std::get_if<Group>(&node.m_payload);
        auto source_group = source.get_group();
        if(!group || !source_group) {
          return;
        }
        if(group->m_stack && source_group->m_stack &&
            group->m_stack->m_padding != source_group->m_stack->m_padding) {
          group->m_stack->m_padding = source_group->m_stack->m_padding;
        }
        if(group->m_padding && source_group->m_padding &&
            group->m_padding->m_padding !=
              source_group->m_padding->m_padding) {
          group->m_padding->m_padding = source_group->m_padding->m_padding;
        }
      }));
    fields.push_back(Field(ChangeMask::ROLES, {"hasContentBackground"},
      [] (const Node& node, const Node& source, Names& names) {
        auto group = node.get_group();
        auto source_group = source.get_group();
        if(group && source_group &&
            has_background(*group) != has_background(*source_group)) {
          add_name(names, "hasContentBackground");
        }
      },
      [] (Node& node, const Node& source, const Names&) {
        auto group = std::get_if<Group>(&node.m_payload);
        auto source_group = source.get_group();
        if(!group || !source_group) {
          return;
        }
        if(group->m_stack && source_group->m_stack &&
            group->m_stack->m_has_background !=
              source_group->m_stack->m_has_background) {
          group->m_stack->m_has_background =
            source_group->m_stack->m_has_background;
        }
        if(group->m_padding && source_group->m_padding &&
            group->m_padding->m_has_background !=
              source_group->m_padding->m_has_background) {
          group->m_padding->m_has_background =
            source_group->m_padding->m_has_background;
        }
      }));
    fields.push_back(Field(ChangeMask::ROLES, {"repeatGridStructure"},
      [] (const Node& node, const Node& source, Names& names) {
        auto group = node.get_group();
        auto source_group = source.get_group();
        if(group && source_group &&
            group->m_repeat_grid != source_group->m_repeat_grid) {
          add_name(names, "repeatGridStructure");
        }
      },
      [] (Node& node, const Node& source, const Names&) {
        auto group = std::get_if<Group>(&node.m_payload);
        auto source_group = source.get_group();
        if(group && source_group &&
            group->m_repeat_grid != source_group->m_repeat_grid) {
          group->m_repeat_grid = source_group->m_repeat_grid;
        }
      }));
    fields.push_back(Field(ChangeMask::ROLES, {"width", "height"},
      [] (const Node& node, const Node& source, Names& names) {
        auto instance = get_instance_role(node);
        auto source_instance = get_instance_role(source);
        if(!instance || !source_instance) {
          return;
        }
        auto size = subtract(instance->m_size, get_total(instance->m_overflow));
        auto source_size = subtract(source_instance->m_size,
          get_total(source_instance->m_overflow));
        if(std::abs(size.m_width - source_size.m_width) > SIZE_TOLERANCE) {
          add_name(names, "width");
        }
        if(std::abs(size.m_height - source_size.m_height) > SIZE_TOLERANCE) {
          add_name(names, "height");
        }
      },
      [] (Node& node, const Node& source, const Names&) {
        auto source_instance = get_instance_role(source);
        if(!source_instance || !get_instance_role(node)) {
          return;
        }
        auto& instance =
          *std::get<Group>(node.m_payload).m_component_instance;
        instance.m_size = source_instance->m_size;
        instance.m_overflow = source_instance->m_overflow;
      }));
    fields.push_back(Field(ChangeMask::ROLES, {"stateId"},
      [] (const Node& node, const Node& source, Names& names) {
        auto instance = get_instance_role(node);
        auto source_instance = get_instance_role(source);
        if(instance && source_instance &&
            instance->m_state != source_instance->m_state) {
          add_name(names, "stateId");
        }
      },
      [] (Node&, const Node&, const Names&) {}));
    return fields;
  }

  const std::vector<Field>& get_fields() {
    static const auto fields = make_fields();
    return fields;
  }

  bool is_overridden(const Field& field, const Names& overridden) {
    return std::any_of(field.m_names.begin(), field.m_names.end(),
      [&] (auto name) { return contains(overridden, name); });
  }

  bool is_synced(const Field& field, ChangeMask mask, bool is_root) {
    return is_set(mask, field.m_mask) &&
      !(is_root && is_set(field.m_mask, HEADER_CHANGES));
  }

  Names compare(const Node& node, const Node& source, ChangeMask mask,
      bool is_root) {
    auto names = Names();
    for(auto& field : get_fields()) {
      if(is_synced(field, mask, is_root)) {
        field.m_compare(node, source, names);
      }
    }
    return names;
  }

  bool assign(Node& node, const Node& source, ChangeMask mask, bool is_root,
      const Names& overridden, bool is_override_copy) {
    auto header = node.m_header;
    auto payload = node.m_payload;
    if(!is_override_copy && node.get_text() && source.get_shape() &&
        is_set(mask, ChangeMask::GEOMETRY)) {
      auto own = node;
      node.m_payload = source.m_payload;
      for(auto& field : get_fields()) {
        if(is_overridden(field, overridden)) {
          field.m_assign(node, own, overridden);
        }
      }
    }
    for(auto& field : get_fields()) {
      if(!is_synced(field, mask, is_root)) {
        continue;
      }
      if(is_overridden(field, overridden) == is_override_copy) {
        field.m_assign(node, source, overridden);
      }
    }
    if(auto text = node.get_text(); text && !node.m_header.m_has_custom_name &&
        !node.m_header.m_is_naming_disabled &&
        is_set(mask, ChangeMask::NAME | ChangeMask::TEXT)) {
      node.m_header.m_name = make_text_name(*text->m_content);
    }
    return node.m_header != header || node.m_payload != payload;
  }

  bool has_own_end(const Node& node, const Names& overridden) {
    auto shape = node.get_shape();
    return shape && std::holds_alternative<LineShape>(shape->m_geometry) &&
      std::ranges::any_of(overridden, [] (const auto& name) {
        return name == "startX" || name == "startY" || name == "endX" ||
          name == "endY";
      });
  }

  void keep_run_styles(Node& node, const Node& before, const Node* original,
      const Node& source, const Node* previous) {
    auto after = node.get_text();
    auto text = before.get_text();
    auto source_text = source.get_text();
    if(!after || !text || !source_text) {
      return;
    }
    auto is_rewritten = *after->m_content != *text->m_content;
    if(is_rewritten && original && original->get_text()) {
      text = original->get_text();
    }
    auto runs = text->m_runs;
    fit_runs(runs, after->m_content->size());
    if(after->m_content->empty() || runs == after->m_runs) {
      return;
    }
    auto previous_text = previous ? previous->get_text() : nullptr;
    auto keep = [&] (auto member) {
      auto value = member(source_text->m_base_style);
      auto is_styled = [&] (const auto& run) {
        return is_same(member(run.m_style), value);
      };
      auto is_restyled = !is_rewritten && previous_text &&
        std::ranges::all_of(source_text->m_runs, is_styled) &&
        !std::ranges::all_of(previous_text->m_runs, is_styled);
      if(!is_restyled &&
          is_same(member(after->m_base_style), member(text->m_base_style))) {
        return;
      }
      for(auto i = std::size_t(0); i != runs.size(); ++i) {
        member(runs[i].m_style) = member(runs.size() == after->m_runs.size() ?
          after->m_runs[i].m_style : after->m_base_style);
      }
    };
    keep([] (auto& style) {
      return std::tie(style.m_font.m_family, style.m_font.m_style,
        style.m_font.m_postscript_name);
    });
    keep([] (auto& style) -> auto& { return style.m_font.m_size; });
    keep([] (auto& style) -> auto& { return style.m_letter_spacing; });
    keep([] (auto& style) -> auto& { return style.m_color; });
    keep([] (auto& style) -> auto& { return style.m_is_underlined; });
    keep([] (auto& style) -> auto& { return style.m_is_struck_through; });
    keep([] (auto& style) -> auto& { return style.m_transform; });
    keep([] (auto& style) -> auto& { return style.m_script; });
    if(runs != after->m_runs) {
      edit_text(node)->m_runs = std::move(runs);
    }
  }

  bool copy_mask(Node& node, const Node& source, const Node* previous,
      const Overrides* overrides) {
    auto group = std::get_if<Group>(&node.m_payload);
    auto source_group = source.get_group();
    if(!group || !group->m_mask || !source_group || !source_group->m_mask ||
        group->m_mask->m_shapes.size() !=
          source_group->m_mask->m_shapes.size()) {
      return false;
    }
    auto previous_group = previous ? previous->get_group() : nullptr;
    auto previous_mask = previous_group && previous_group->m_mask &&
      previous_group->m_mask->m_shapes.size() ==
        source_group->m_mask->m_shapes.size() ?
      &*previous_group->m_mask : nullptr;
    auto is_changed = false;
    for(auto i = std::size_t(0); i != group->m_mask->m_shapes.size(); ++i) {
      auto& shape = group->m_mask->m_shapes[i];
      auto& source_shape = source_group->m_mask->m_shapes[i];
      auto overridden = Names();
      if(overrides) {
        if(auto names = overrides->m_properties.find(shape.m_id);
            names != overrides->m_properties.end()) {
          overridden = names->second;
        }
      }
      if(!contains(overridden, "transform") &&
          shape.m_transform != source_shape.m_transform && (!previous_mask ||
            previous_mask->m_shapes[i].m_transform !=
              source_shape.m_transform)) {
        shape.m_transform = source_shape.m_transform;
        is_changed = true;
      }
      auto is_reshaped = std::ranges::any_of(PLACED_PROPERTIES,
        [&] (auto name) {
          return name != "transform" && name != "rotation" &&
            contains(overridden, name);
        });
      if(!is_reshaped && shape.m_geometry != source_shape.m_geometry &&
          (!previous_mask ||
            previous_mask->m_shapes[i].m_geometry != source_shape.m_geometry)) {
        shape.m_geometry = source_shape.m_geometry;
        if(shape.m_layers != source_shape.m_layers) {
          auto ids = get_ids(shape.m_layers);
          auto source_ids = get_ids(source_shape.m_layers);
          auto mapping = std::unordered_map<NodeId, NodeId>();
          if(ids.size() == source_ids.size()) {
            for(auto j = std::size_t(0); j != ids.size(); ++j) {
              mapping.emplace(source_ids[j], ids[j]);
            }
          }
          shape.m_layers = renew_ids(source_shape.m_layers, mapping);
        }
        is_changed = true;
      }
    }
    return is_changed;
  }

  std::optional<Node> resolve(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    if(!node) {
      return std::nullopt;
    }
    if(!node->get_reference()) {
      return *node;
    }
    auto resolution = resolve_reference(document.get_nodes(), id);
    if(!resolution) {
      return std::nullopt;
    }
    auto source = document.find(resolution->m_source);
    if(!source) {
      return std::nullopt;
    }
    auto resolved = *source;
    resolved.m_header.m_transform = resolution->m_transform;
    return resolved;
  }

  const std::vector<NodeId>* get_source_children(
      const Document& document, const NodeId& id) {
    auto node = document.find(id);
    if(!node) {
      return nullptr;
    }
    if(auto reference = node->get_reference();
        reference && !reference->m_has_children) {
      auto resolution = resolve_reference(document.get_nodes(), id);
      if(!resolution) {
        return nullptr;
      }
      if(auto source = document.find(resolution->m_child_source)) {
        return &source->m_children;
      }
      return nullptr;
    }
    return &node->m_children;
  }

  void write(const Document& document, Transaction& transaction,
      const NodeId& id, const Node& node) {
    auto& current = document.get(id);
    auto is_header_changed = current.m_header != node.m_header;
    auto is_payload_changed = current.m_payload != node.m_payload;
    if(is_header_changed) {
      transaction.replace_header(node.m_header);
    }
    if(is_payload_changed) {
      transaction.replace_payload(id, node.m_payload);
    }
  }

  void edit_role(const Document& document, Transaction& transaction,
      const NodeId& id, auto edit) {
    auto node = document.find(id);
    if(!node || !get_instance_role(*node)) {
      return;
    }
    auto& current = *node->get_group();
    auto group = current;
    edit(*group.m_component_instance);
    if(group.m_component_instance != current.m_component_instance) {
      transaction.replace_payload(id, std::move(group));
    }
  }

  void change_role(const Document& document, Transaction& transaction,
      const NodeId& id, auto edit) {
    auto node = document.find(id);
    if(node && get_instance_role(*node)) {
      transaction.edit_instance(id, edit);
    }
  }

  void edit_state(const Document& document, Transaction& transaction,
      const ComponentId& component, const StateId& state, auto edit) {
    auto& components = document.get_resources().m_components;
    auto entry = components.find(component);
    if(entry == components.end()) {
      return;
    }
    auto copy = entry->second;
    for(auto& candidate : copy.m_states) {
      if(candidate.m_id == state) {
        edit(candidate);
      }
    }
    if(copy != entry->second) {
      transaction.replace_component(std::move(copy));
    }
  }

  void change_state(const Document& document, Transaction& transaction,
      const ComponentId& component, const StateId& state, auto edit) {
    if(!document.get_resources().m_components.contains(component)) {
      return;
    }
    transaction.edit_component(component, [&] (auto& component) {
      for(auto& candidate : component.m_states) {
        if(candidate.m_id == state) {
          edit(candidate);
        }
      }
    });
  }

  void remap(NodeId& id, const std::unordered_map<NodeId, NodeId>& mapping) {
    if(auto entry = mapping.find(id); entry != mapping.end()) {
      id = entry->second;
    }
  }

  template<typename V>
  void remap_keys(std::map<NodeId, V>& map,
      const std::unordered_map<NodeId, NodeId>& mapping) {
    auto remapped = std::map<NodeId, V>();
    for(auto& entry : map) {
      auto key = entry.first;
      remap(key, mapping);
      remapped.emplace(key, std::move(entry.second));
    }
    map = std::move(remapped);
  }

  void remap(SyncMap& map, const std::unordered_map<NodeId, NodeId>& ids,
      const std::unordered_map<NodeId, NodeId>& sources) {
    auto remapped = SyncMap();
    for(auto [id, source] : map) {
      remap(id, ids);
      remap(source, sources);
      remapped.emplace(id, source);
    }
    map = std::move(remapped);
  }

  void remap_copy(Payload& payload,
      const std::unordered_map<NodeId, NodeId>& mapping) {
    auto group = std::get_if<Group>(&payload);
    if(!group) {
      return;
    }
    if(group->m_stack) {
      remap_keys(group->m_stack->m_spacing, mapping);
    }
    if(auto& role = group->m_component_instance) {
      remap(role->m_sync_map, mapping, {});
      remap_keys(role->m_overrides.m_properties, mapping);
      for(auto& added : role->m_overrides.m_added) {
        remap(added, mapping);
      }
      remap_keys(role->m_overrides.m_reordered, mapping);
      for(auto& entry : role->m_overrides.m_reordered) {
        remap(entry.second, mapping);
      }
      remap_keys(role->m_overrides.m_owners, mapping);
      for(auto& entry : role->m_overrides.m_owners) {
        remap(entry.second, mapping);
      }
      role->m_states.clear();
      role->m_is_main = false;
    }
  }

  void collect_subtree(const Document& document, const NodeId& id,
      std::vector<NodeId>& nodes) {
    nodes.push_back(id);
    for(auto& child : document.get(id).m_children) {
      collect_subtree(document, child, nodes);
    }
  }

  void collect_mask_ids(const Document& document, const NodeId& id,
      std::unordered_set<NodeId>& ids) {
    auto& node = document.get(id);
    if(auto group = node.get_group(); group && group->m_mask) {
      for(auto& shape : group->m_mask->m_shapes) {
        ids.insert(shape.m_id);
        ids.insert_range(get_ids(shape.m_layers));
      }
    }
    for(auto& child : node.m_children) {
      collect_mask_ids(document, child, ids);
    }
  }

  std::unordered_set<NodeId> find_mask_ids(
      const Document& document, const NodeId& root) {
    auto ids = std::unordered_set<NodeId>();
    collect_mask_ids(document, root, ids);
    return ids;
  }

  void collect_materialized(const Document& document, const NodeId& id,
      std::vector<NodeId>& nodes) {
    auto& node = document.get(id);
    if(!node.get_reference()) {
      nodes.push_back(id);
    }
    for(auto& child : node.m_children) {
      collect_materialized(document, child, nodes);
    }
  }

  void collect_synced(const Document& document, const NodeId& id,
      std::vector<NodeId>& nodes) {
    auto& node = document.get(id);
    auto reference = node.get_reference();
    if(!reference || reference->m_transform || reference->m_has_children &&
        std::ranges::any_of(node.m_children, [&] (const auto& child) {
          return !document.get(child).get_reference();
        })) {
      nodes.push_back(id);
    }
    for(auto& child : node.m_children) {
      collect_synced(document, child, nodes);
    }
  }
}

namespace {
  const auto NUMBER_SEPARATOR = std::string_view(" \xE2\x80\x93 ");

  std::optional<int> get_instance_number(
      std::string_view name, std::string_view base) {
    if(!name.starts_with(base)) {
      return std::nullopt;
    }
    name.remove_prefix(base.size());
    if(!name.starts_with(NUMBER_SEPARATOR)) {
      return std::nullopt;
    }
    name.remove_prefix(NUMBER_SEPARATOR.size());
    auto number = 0;
    auto result = std::from_chars(name.data(), name.data() + name.size(),
      number);
    if(result.ec != std::errc() || result.ptr != name.data() + name.size() ||
        number <= 0) {
      return std::nullopt;
    }
    return number;
  }

  struct Numbering {
    std::unordered_set<std::string> m_names;
    int m_highest = 0;

    void add(const NodeHeader& header, std::string_view base) {
      if(header.m_has_custom_name) {
        return;
      }
      if(auto number = get_instance_number(header.m_name, base)) {
        m_highest = std::max(m_highest, *number);
      }
    }
  };

  std::string make_numbered_name(const Document& document,
      const Component& component, const Numbering& numbering) {
    auto master = document.find(component.m_master);
    if(!master || master->m_header.m_has_custom_name) {
      return component.m_name;
    }
    return component.m_name + std::string(NUMBER_SEPARATOR) +
      std::to_string(numbering.m_highest + 1);
  }

  bool is_in_copy(const Document& document, const NodeId& id) {
    auto root = id;
    for(auto current = id; !current.is_nil();
        current = document.get(current).m_parent) {
      auto role = get_instance_role(document.get(current));
      if(role && !role->m_is_main) {
        return true;
      }
      root = current;
    }
    auto& components = document.get_resources().m_components;
    return !document.is_on_canvas(root) &&
      std::none_of(components.begin(), components.end(),
        [&] (const auto& component) {
          return component.second.m_master == root;
        });
  }

  NodeId clone(const Document& document, Transaction& transaction,
      const NodeId& id, const std::optional<std::pair<NodeId, std::size_t>>&
        position, std::unordered_map<NodeId, NodeId>& mapping) {
    auto nodes = std::vector<NodeId>();
    collect_subtree(document, id, nodes);
    for(auto& node : nodes) {
      mapping.emplace(node, generate_node_id());
    }
    auto copies = std::vector<std::pair<NodeHeader, Payload>>();
    auto parents = std::vector<NodeId>();
    for(auto& node : nodes) {
      auto& original = document.get(node);
      auto header = original.m_header;
      header.m_id = mapping.at(node);
      auto payload = original.m_payload;
      remap_copy(payload, mapping);
      copies.emplace_back(std::move(header), std::move(payload));
      parents.push_back(original.m_parent);
    }
    auto root = NodeId();
    for(auto i = std::size_t(0); i != nodes.size(); ++i) {
      auto& copy = copies[i];
      if(i == 0) {
        if(position) {
          if(!copy.first.m_stack_margin) {
            copy.first.m_stack_margin = get_item_margin(document, id);
          }
          root = transaction.insert(position->first, position->second,
            std::move(copy.first), std::move(copy.second));
        } else {
          root = transaction.insert_root(
            std::move(copy.first), std::move(copy.second));
        }
      } else {
        transaction.append(mapping.at(parents[i]), std::move(copy.first),
          std::move(copy.second));
      }
    }
    return root;
  }
}

NodeId Rellu::clone_subtree(const Document& document,
    Transaction& transaction, const NodeId& id, const NodeId& parent,
    std::size_t index, std::unordered_map<NodeId, NodeId>& mapping) {
  return clone(document, transaction, id, std::pair(parent, index), mapping);
}

NodeId Rellu::clone_tree(const Document& document, Transaction& transaction,
    const NodeId& id, std::unordered_map<NodeId, NodeId>& mapping) {
  return clone(document, transaction, id, std::nullopt, mapping);
}

const ComponentInstance* Rellu::get_instance_role(const Node& node) {
  if(auto group = node.get_group()) {
    if(auto& role = group->m_component_instance) {
      return &*role;
    }
  }
  return nullptr;
}

NodeId Rellu::find_instance(const Document& document, const NodeId& id) {
  auto current = id;
  for(auto depth = 0; depth != MAXIMUM_DEPTH && !current.is_nil(); ++depth) {
    auto node = document.find(current);
    if(!node) {
      return NodeId();
    }
    if(get_instance_role(*node)) {
      return current;
    }
    current = node->m_parent;
  }
  return NodeId();
}

NodeId Rellu::find_mirrored_node(const Document& document, const NodeId& id) {
  auto node = document.find(id);
  if(!node) {
    return NodeId();
  }
  auto owner = find_instance(document, node->m_parent);
  if(owner.is_nil()) {
    return NodeId();
  }
  auto role = get_instance_role(document.get(owner));
  if(role->m_is_main) {
    return NodeId();
  }
  if(auto entry = role->m_sync_map.find(id); entry != role->m_sync_map.end()) {
    return entry->second;
  }
  if(auto reference = node->get_reference()) {
    return reference->m_source;
  }
  return NodeId();
}

bool Rellu::is_property_overridden(
    const Document& document, const NodeId& id, std::string_view name) {
  auto node = document.find(id);
  if(!node) {
    return false;
  }
  auto owner = find_instance(document, node->m_parent);
  if(owner.is_nil()) {
    return false;
  }
  auto& properties =
    get_instance_role(document.get(owner))->m_overrides.m_properties;
  auto names = properties.find(id);
  return names != properties.end() && std::find(names->second.begin(),
    names->second.end(), name) != names->second.end();
}

std::vector<NodeId> Rellu::find_instances(
    const Document& document, const ComponentId& component) {
  auto instances = std::vector<NodeId>();
  document.get_nodes().for_each([&] (const Node& node) {
    if(auto role = get_instance_role(node);
        role && role->m_component == component) {
      instances.push_back(node.get_id());
    }
  });
  return instances;
}

NodeId Rellu::find_main_component(
    const Document& document, const ComponentId& component) {
  auto main = NodeId();
  document.get_nodes().for_each([&] (const Node& node) {
    if(auto role = get_instance_role(node); role && role->m_is_main &&
        role->m_component == component && main.is_nil()) {
      main = node.get_id();
    }
  });
  return main;
}

NodeId Rellu::get_source_tree(
    const Document& document, const ComponentInstance& instance) {
  auto& components = document.get_resources().m_components;
  auto component = components.find(instance.m_component);
  if(component == components.end()) {
    return NodeId();
  }
  if(!instance.m_state.is_nil() &&
      instance.m_state != component->second.m_default_state) {
    for(auto& state : component->second.m_states) {
      if(state.m_id == instance.m_state && document.find(state.m_tree)) {
        return state.m_tree;
      }
    }
  }
  return component->second.m_master;
}

bool Rellu::is_linked(const Document& document, const ComponentId& component) {
  auto& components = document.get_resources().m_components;
  auto entry = components.find(component);
  return entry != components.end() &&
    static_cast<bool>(entry->second.m_link);
}

bool Rellu::copy_properties(
    Node& node, const Node& source, const std::vector<std::string>& names) {
  return assign(node, source, PROPERTY_CHANGES, false, names, true);
}

bool Rellu::update_properties(Node& node, const Node& source, bool is_root,
    const std::vector<std::string>& names) {
  return assign(node, source, PROPERTY_CHANGES, is_root, names, false);
}

std::vector<std::string> Rellu::find_differences(
    const Document& document, const NodeId& node, const NodeId& source) {
  auto resolved = resolve(document, node);
  auto resolved_source = resolve(document, source);
  if(!resolved || !resolved_source) {
    return {};
  }
  return compare(*resolved, *resolved_source, PROPERTY_CHANGES, false);
}

MaskLayers Rellu::copy_mask_layers(
    const Document& document, const NodeId& id) {
  auto nodes = std::vector<Node>();
  auto copy = [&] (auto& copy, const NodeId& id, const NodeId& source,
      const NodeId& parent) -> void {
    auto node = resolve(document, source);
    if(!node) {
      return;
    }
    auto children = get_source_children(document, source);
    auto mapping = std::unordered_map<NodeId, NodeId>();
    if(children) {
      for(auto& child : *children) {
        mapping.emplace(child,
          id == source && document.get(child).m_parent == source ? child :
            generate_node_id());
      }
    }
    node->m_header.m_id = id;
    node->m_header.m_opaque = OpaqueData();
    node->m_parent = parent;
    node->m_children.clear();
    if(auto group = std::get_if<Group>(&node->m_payload);
        group && group->m_stack) {
      remap_keys(group->m_stack->m_spacing, mapping);
    }
    auto index = nodes.size();
    nodes.push_back(std::move(*node));
    if(!children) {
      return;
    }
    for(auto& child : *children) {
      auto count = nodes.size();
      copy(copy, mapping.at(child), child, id);
      if(nodes.size() != count) {
        nodes[index].m_children.push_back(mapping.at(child));
      }
    }
  };
  copy(copy, id, id, NodeId());
  if(nodes.empty()) {
    return MaskLayers();
  }
  nodes.erase(nodes.begin());
  for(auto& node : nodes) {
    if(node.m_parent == id) {
      node.m_parent = NodeId();
    }
  }
  return MaskLayers(std::move(nodes));
}

const Node* Rellu::find_rendered_node(
    const Document& document, const NodeId& id) {
  auto node = document.find(id);
  if(!node || !node->get_reference()) {
    return node;
  }
  if(auto resolution = resolve_reference(document.get_nodes(), id)) {
    return document.find(resolution->m_source);
  }
  return nullptr;
}

const NodeHeader* Rellu::find_rendered_header(
    const Document& document, const NodeId& id) {
  if(auto node = find_rendered_node(document, id)) {
    return &node->m_header;
  }
  return nullptr;
}

bool Rellu::edit_rendered_header(const Document& document,
    Transaction& transaction, const NodeId& id,
    const std::function<void (const Node&, NodeHeader&)>& edit) {
  auto node = document.find(id);
  if(!node) {
    return false;
  }
  if(!node->get_reference() ||
      find_instance(document, node->m_parent).is_nil()) {
    auto header = node->m_header;
    edit(*node, header);
    if(header == node->m_header) {
      return false;
    }
    transaction.replace_header(std::move(header));
    return true;
  }
  auto rendered = resolve(document, id);
  if(!rendered) {
    return false;
  }
  rendered->m_header.m_id = id;
  auto header = rendered->m_header;
  edit(*rendered, header);
  if(header == rendered->m_header) {
    return false;
  }
  materialize_reference(document, transaction, id);
  header.m_stack_margin = document.get(id).m_header.m_stack_margin;
  transaction.replace_header(std::move(header));
  return true;
}

namespace {
  NodeId find_root(const Document& document, const NodeId& id) {
    auto root = id;
    while(!document.get(root).m_parent.is_nil()) {
      root = document.get(root).m_parent;
    }
    return root;
  }

  struct Tree {
    NodeId m_root;
    NodeId m_owner;
    bool m_is_defined;
  };

  struct SourceRecord {
    NodeId m_instance;
    Tree m_tree;
    std::unordered_map<NodeId, NodeId> m_sources;
  };

  struct SourceRecords {
    std::map<NodeId, SourceRecord> m_entries;
    std::set<NodeId> m_pending;
  };

  bool is_definition(const Document& document, const NodeId& root) {
    if(document.is_on_canvas(root)) {
      return false;
    }
    auto& components = document.get_resources().m_components;
    return std::any_of(components.begin(), components.end(),
      [&] (const auto& component) {
        auto& states = component.second.m_states;
        return component.second.m_master == root ||
          std::any_of(states.begin(), states.end(),
            [&] (const auto& state) { return state.m_tree == root; });
      });
  }

  Tree find_tree(const Document& document, const NodeId& id) {
    auto tree = Tree(find_root(document, id), NodeId(), false);
    if(document.is_on_canvas(tree.m_root)) {
      return tree;
    }
    tree.m_is_defined = is_definition(document, tree.m_root);
    if(tree.m_is_defined) {
      return tree;
    }
    document.get_nodes().for_each([&] (const Node& node) {
      auto role = get_instance_role(node);
      if(role && std::ranges::any_of(role->m_states,
          [&] (const auto& state) { return state.m_tree == tree.m_root; })) {
        tree.m_owner = node.get_id();
      }
    });
    tree.m_is_defined = !tree.m_owner.is_nil() &&
      find_tree(document, tree.m_owner).m_is_defined;
    return tree;
  }

  void edit_tree(const Document& document, Transaction& transaction,
      const Tree& tree, auto edit) {
    auto edit_own = [&] (auto& states) {
      for(auto& state : states) {
        if(state.m_tree == tree.m_root) {
          edit(state);
        }
      }
    };
    if(!tree.m_owner.is_nil()) {
      edit_role(document, transaction, tree.m_owner, [&] (auto& role) {
        edit_own(role.m_states);
      });
      return;
    }
    for(auto& entry : document.get_resources().m_components) {
      for(auto& state : entry.second.m_states) {
        if(state.m_tree == tree.m_root) {
          edit_state(document, transaction, entry.first, state.m_id, edit);
          return;
        }
      }
    }
  }

  void record_sources(const Document& document, Transaction& transaction,
      SourceRecords& records) {
    for(auto& root : std::exchange(records.m_pending, std::set<NodeId>())) {
      auto& record = records.m_entries.at(root);
      auto edit = [&] (auto& sync_map) {
        for(auto& source : record.m_sources) {
          sync_map.insert_or_assign(source.first, source.second);
        }
      };
      if(record.m_instance.is_nil()) {
        edit_tree(document, transaction, record.m_tree, [&] (auto& state) {
          edit(state.m_sync_map);
        });
      } else {
        change_role(document, transaction, record.m_instance, [&] (auto& role) {
          edit(role.m_sync_map);
        });
      }
      record.m_sources.clear();
    }
  }

  SourceRecord& get_record(const Document& document, const NodeId& parent,
      const Tree& tree, SourceRecords& records) {
    auto instance = find_instance(document, parent);
    auto& root = instance.is_nil() ? tree.m_root : instance;
    return records.m_entries.try_emplace(
      root, instance, tree).first->second;
  }

  void add_source(SourceRecords& records, SourceRecord& record,
      const NodeId& id, const NodeId& source) {
    if(record.m_sources.empty()) {
      records.m_pending.insert(record.m_instance.is_nil() ?
        record.m_tree.m_root : record.m_instance);
    }
    record.m_sources.emplace(id, source);
  }

  void expand_references(const Document& document, Transaction& transaction,
    const NodeId& parent, const Tree& tree, const std::vector<NodeId>& ids);

  void expand_reference(const Document& document, Transaction& transaction,
      const NodeId& id, const Tree& tree,
      SourceRecord& record, SourceRecords& records) {
    auto node = document.find(id);
    if(!node || !node->get_reference()) {
      return;
    }
    auto resolution = resolve_reference(document.get_nodes(), id);
    if(!resolution) {
      return;
    }
    auto group = document.get(resolution->m_source).get_group();
    if(tree.m_is_defined || group &&
        (group->m_component_instance || group->m_mask)) {
      record_sources(document, transaction, records);
      materialize_reference(document, transaction, id);
      expand_references(
        document, transaction, id, tree, document.get(id).m_children);
      return;
    } else if(!node->get_reference()->m_has_children) {
      auto mirrored = document.get(resolution->m_child_source).m_children;
      if(mirrored.empty()) {
        return;
      }
      auto reference = *node->get_reference();
      reference.m_has_children = true;
      transaction.replace_payload(id, std::move(reference));
      for(auto& source : mirrored) {
        auto header = NodeHeader();
        header.m_id = generate_node_id();
        add_source(records, record, header.m_id, source);
        transaction.append(id, std::move(header), Reference(source));
      }
    }
    for(auto& child : std::vector<NodeId>(document.get(id).m_children)) {
      expand_reference(document, transaction, child, tree, record, records);
    }
  }

  void expand_references(const Document& document, Transaction& transaction,
      const NodeId& parent, const Tree& tree, const std::vector<NodeId>& ids,
      SourceRecords& records) {
    auto& record = get_record(document, parent, tree, records);
    for(auto& id : std::vector<NodeId>(ids)) {
      expand_reference(document, transaction, id, tree, record, records);
    }
  }

  void expand_references(const Document& document, Transaction& transaction,
      const NodeId& parent, const Tree& tree,
      const std::vector<NodeId>& ids) {
    auto records = SourceRecords();
    expand_references(document, transaction, parent, tree, ids, records);
    record_sources(document, transaction, records);
  }
}

std::vector<NodeId> Rellu::materialize_reference(
    const Document& document, Transaction& transaction, const NodeId& id) {
  auto node = document.find(id);
  if(!node || !node->get_reference()) {
    return {};
  }
  auto resolution = resolve_reference(document.get_nodes(), id);
  if(!resolution) {
    return {};
  }
  auto reference = *node->get_reference();
  auto own = reference.m_has_children ? node->m_children :
    std::vector<NodeId>();
  auto parent = node->m_parent;
  auto margin = get_item_margin(document, id);
  auto source = document.get(resolution->m_source);
  auto is_compound = source.get_shape() &&
    std::holds_alternative<CompoundShape>(source.get_shape()->m_geometry);
  if(is_compound) {
    for(auto& child : own) {
      materialize_reference(document, transaction, child);
    }
  }
  auto sources = std::vector<NodeId>();
  if(!reference.m_has_children) {
    if(auto child_source = document.find(resolution->m_child_source)) {
      sources = child_source->m_children;
    }
  }
  auto children = std::vector<NodeId>();
  for(auto i = std::size_t(0); i != sources.size(); ++i) {
    children.push_back(generate_node_id());
  }
  auto header = source.m_header;
  header.m_id = id;
  header.m_transform = resolution->m_transform;
  auto payload = source.m_payload;
  if(auto group = std::get_if<Group>(&payload)) {
    auto mapping = std::unordered_map<NodeId, NodeId>();
    for(auto i = std::size_t(0); i != sources.size(); ++i) {
      mapping.emplace(sources[i], children[i]);
    }
    if(group->m_stack) {
      remap_keys(group->m_stack->m_spacing, mapping);
    }
    if(auto& role = group->m_component_instance) {
      auto sync_map = SyncMap();
      for(auto i = std::size_t(0); i != sources.size(); ++i) {
        sync_map.emplace(children[i], sources[i]);
      }
      role->m_sync_map = std::move(sync_map);
      if(is_in_copy(document, parent)) {
        role->m_overrides.m_properties.clear();
      } else {
        remap_keys(role->m_overrides.m_properties, mapping);
      }
      role->m_overrides.m_added.clear();
      role->m_overrides.m_reordered.clear();
      role->m_states.clear();
      role->m_is_main = false;
    }
  }
  if(auto group = std::get_if<Group>(&payload);
      group && group->m_stack && reference.m_has_children) {
    auto is_in_main = false;
    for(auto scope = find_instance(document, parent);
        !scope.is_nil() && !is_in_main;
        scope = find_instance(document, document.get(scope).m_parent)) {
      is_in_main = get_instance_role(document.get(scope))->m_is_main;
    }
    auto& spacing = group->m_stack->m_spacing;
    spacing.clear();
    for(auto& child : own) {
      auto child_header = document.get(child).m_header;
      if(auto space = std::exchange(
          child_header.m_stack_margin, std::nullopt)) {
        spacing.emplace(child, *space);
        transaction.replace_header(std::move(child_header));
      } else if(is_in_main) {
        if(auto space = get_item_margin(document, child)) {
          spacing.emplace(child, *space);
        }
      }
    }
  }
  auto container = document.get(parent).get_group();
  auto is_stacked = container && container->m_stack;
  if(!margin && is_stacked) {
    margin = header.m_stack_margin;
  }
  if(margin && is_stacked && !container->m_stack->m_spacing.contains(id)) {
    auto stack = *container;
    stack.m_stack->m_spacing.emplace(id, *margin);
    transaction.replace_payload(parent, std::move(stack));
  } else if(margin && !container) {
    header.m_stack_margin = margin;
  }
  if(is_stacked) {
    header.m_stack_margin = std::nullopt;
  }
  transaction.replace_node(std::move(header), std::move(payload));
  auto mapping = std::unordered_map<NodeId, NodeId>();
  for(auto i = std::size_t(0); i != sources.size(); ++i) {
    if(is_compound) {
      auto copies = std::unordered_map<NodeId, NodeId>();
      children[i] =
        clone_subtree(document, transaction, sources[i], id, i, copies);
    } else {
      auto child_header = NodeHeader();
      child_header.m_id = children[i];
      transaction.append(id, std::move(child_header), Reference(sources[i]));
    }
    mapping.emplace(children[i], sources[i]);
  }
  if(!children.empty()) {
    auto tree = find_tree(document, id);
    auto records = SourceRecords();
    auto& record = get_record(document, id, tree, records);
    for(auto& entry : mapping) {
      add_source(records, record, entry.first, entry.second);
    }
    record_sources(document, transaction, records);
    expand_references(document, transaction, id, tree, children);
  }
  return children;
}

bool Rellu::set_property_overridden(const Document& document,
    Transaction& transaction, const NodeId& id, std::string_view name,
    bool is_overridden) {
  if(is_property_overridden(document, id, name) == is_overridden) {
    return false;
  }
  auto is_main = [&] (const NodeId& instance) {
    return get_instance_role(document.get(instance))->m_is_main;
  };
  auto owner = find_instance(document, document.get(id).m_parent);
  if(owner.is_nil() || is_main(owner)) {
    return false;
  }
  if(is_overridden) {
    materialize_reference(document, transaction, id);
  }
  auto edit = [&] (Overrides& overrides) {
    auto& properties = overrides.m_properties;
    if(is_overridden) {
      add_name(properties[id], name);
    } else if(auto names = properties.find(id); names != properties.end()) {
      std::erase(names->second, name);
      if(names->second.empty()) {
        properties.erase(names);
      }
    }
  };
  if(auto role = get_instance_role(document.get(id));
      role && !role->m_is_main) {
    edit_role(document, transaction, id, [&] (auto& role) {
      edit(role.m_overrides);
    });
  }
  while(!owner.is_nil() && !is_main(owner)) {
    edit_role(document, transaction, owner, [&] (auto& role) {
      edit(role.m_overrides);
    });
    owner = find_instance(document, document.get(owner).m_parent);
  }
  if(auto root = find_root(document, id); !document.is_on_canvas(root)) {
    edit_tree(document, transaction, find_tree(document, id),
      [&] (auto& state) {
        edit(state.m_overrides);
      });
  }
  return true;
}

void Rellu::materialize_references(const Document& document,
    Transaction& transaction, const std::vector<NodeId>& nodes) {
  auto pending = std::deque<NodeId>(nodes.begin(), nodes.end());
  auto visited = std::unordered_set<NodeId>();
  while(!pending.empty()) {
    auto id = pending.front();
    pending.pop_front();
    if(!visited.insert(id).second) {
      continue;
    }
    auto node = document.find(id);
    if(!node || node->get_artboard()) {
      continue;
    }
    if(node->get_reference() &&
        !find_instance(document, node->m_parent).is_nil()) {
      materialize_reference(document, transaction, id);
      node = document.find(id);
      if(!node) {
        continue;
      }
    }
    if(node->get_group() || node->get_reference()) {
      pending.insert(
        pending.end(), node->m_children.begin(), node->m_children.end());
    }
  }
}

void Rellu::detach_layer(
    const Document& document, Transaction& transaction, const NodeId& id) {
  if(document.get(id).get_reference()) {
    materialize_reference(document, transaction, id);
  }
  if(get_instance_role(document.get(id))) {
    return;
  }
  for(auto& child : std::vector<NodeId>(document.get(id).m_children)) {
    detach_layer(document, transaction, child);
  }
}

namespace {
  bool has_instance_references(const Document& document, const NodeId& id,
      bool is_inside, int depth) {
    auto node = document.find(id);
    if(!node || depth == MAXIMUM_DEPTH || node->get_artboard()) {
      return false;
    }
    if(node->get_reference() && is_inside) {
      return true;
    }
    if(!node->get_group() && !node->get_reference()) {
      return false;
    }
    is_inside = is_inside || get_instance_role(*node);
    return std::any_of(node->m_children.begin(), node->m_children.end(),
      [&] (const auto& child) {
        return has_instance_references(document, child, is_inside, depth + 1);
      });
  }

  bool handles_references(const Command& command) {
    if(auto composite = dynamic_cast<const CompositeCommand*>(&command)) {
      auto& commands = composite->get_commands();
      return std::all_of(commands.begin(), commands.end(),
        [] (const auto& child) { return handles_references(*child); });
    } else if(auto labeled = dynamic_cast<const LabeledCommand*>(&command)) {
      return handles_references(labeled->get_command());
    }
    return !command.is_selection_edit() ||
      dynamic_cast<const TranslateCommand*>(&command) ||
      dynamic_cast<const TransformCommand*>(&command) ||
      dynamic_cast<const ArrangeCommand*>(&command) ||
      dynamic_cast<const ReparentCommand*>(&command) ||
      dynamic_cast<const GroupCommand*>(&command) ||
      dynamic_cast<const UngroupCommand*>(&command) ||
      dynamic_cast<const UngroupGridCommand*>(&command) ||
      dynamic_cast<const DeleteCommand*>(&command) ||
      dynamic_cast<const DuplicateCommand*>(&command) ||
      dynamic_cast<const InsertNodeCommand*>(&command) ||
      dynamic_cast<const MakeComponentCommand*>(&command) ||
      dynamic_cast<const UngroupComponentCommand*>(&command) ||
      dynamic_cast<const UnlinkComponentCommand*>(&command) ||
      dynamic_cast<const ResetOverridesCommand*>(&command) ||
      dynamic_cast<const SetInstanceStateCommand*>(&command) ||
      dynamic_cast<const SwapComponentCommand*>(&command) ||
      dynamic_cast<const InsertInstanceCommand*>(&command) ||
      dynamic_cast<const RestoreMainComponentCommand*>(&command) ||
      dynamic_cast<const AddStateCommand*>(&command) ||
      dynamic_cast<const RemoveStateCommand*>(&command) ||
      dynamic_cast<const RenameStateCommand*>(&command) ||
      dynamic_cast<const RenameComponentCommand*>(&command) ||
      dynamic_cast<const MakeEditableCommand*>(&command) ||
      dynamic_cast<const SetOpacityCommand*>(&command) ||
      dynamic_cast<const SetBlendModeCommand*>(&command) ||
      dynamic_cast<const SetVisibilityCommand*>(&command) ||
      dynamic_cast<const SetLockCommand*>(&command) ||
      dynamic_cast<const RenameCommand*>(&command) ||
      dynamic_cast<const SetExportMarkCommand*>(&command) ||
      dynamic_cast<const SetFixedPositionCommand*>(&command) ||
      dynamic_cast<const SetAspectLockCommand*>(&command) ||
      dynamic_cast<const SetConstraintsCommand*>(&command);
  }

  class InstanceEditCommand : public Command {
    public:
      InstanceEditCommand(
          std::vector<NodeId> targets, std::unique_ptr<Command> command)
        : m_targets(std::move(targets)),
          m_command(std::move(command)) {}

      std::string get_label() const override {
        return m_command->get_label();
      }

      void apply(const Document& document, Transaction& transaction) override {
        materialize_references(document, transaction, m_targets);
        m_command->apply(document, transaction);
      }

      bool merge(const Command& command) override {
        if(auto edit = dynamic_cast<const InstanceEditCommand*>(&command)) {
          return m_command->merge(*edit->m_command);
        }
        return m_command->merge(command);
      }

      std::optional<std::vector<NodeId>> get_selection() const override {
        return m_command->get_selection();
      }

      bool is_selection_edit() const override {
        return m_command->is_selection_edit();
      }

      std::vector<NodeId> get_unedited_mains() const override {
        return m_command->get_unedited_mains();
      }

      std::vector<NodeId> get_edited() const override {
        return m_command->get_edited();
      }

      const Command& get_command() const {
        return *m_command;
      }

    private:
      std::vector<NodeId> m_targets;
      std::unique_ptr<Command> m_command;
  };
}

const Command* Rellu::get_edited_command(const Command* command) {
  if(auto edit = dynamic_cast<const InstanceEditCommand*>(command)) {
    return &edit->get_command();
  }
  return command;
}

bool Rellu::is_text_reference(const Document& document, const NodeId& id) {
  auto node = document.find(id);
  if(!node || !node->get_reference() ||
      find_instance(document, node->m_parent).is_nil()) {
    return false;
  }
  auto resolution = resolve_reference(document.get_nodes(), id);
  if(!resolution) {
    return false;
  }
  auto source = document.find(resolution->m_source);
  return source && source->get_text();
}

std::unique_ptr<Command> Rellu::make_instance_edit(const Document& document,
    const std::vector<NodeId>& targets, std::unique_ptr<Command> command) {
  if(!command || handles_references(*command)) {
    return command;
  }
  auto is_needed = std::any_of(targets.begin(), targets.end(),
    [&] (const auto& id) {
      auto node = document.find(id);
      return node && has_instance_references(document, id,
        !find_instance(document, node->m_parent).is_nil(), 0);
    });
  if(!is_needed) {
    return command;
  }
  return std::make_unique<InstanceEditCommand>(targets, std::move(command));
}

bool Rellu::has_dangling_reference(
    const Document& document, const NodeId& id) {
  auto& node = document.get(id);
  if(auto reference = node.get_reference();
      reference && !document.find(reference->m_source)) {
    return true;
  }
  if(auto role = get_instance_role(node);
      role && std::ranges::any_of(role->m_states, [&] (const auto& state) {
        return document.find(state.m_tree) &&
          has_dangling_reference(document, state.m_tree);
      })) {
    return true;
  }
  return std::ranges::any_of(node.m_children, [&] (const auto& child) {
    return has_dangling_reference(document, child);
  });
}

std::vector<NodeId> Rellu::find_kept_interiors(
    const Document& document, const std::vector<NodeId>& copies) {
  if(std::ranges::any_of(copies, [&] (const auto& copy) {
        return has_dangling_reference(document, copy);
      })) {
    return {};
  }
  auto kept = copies;
  auto pending = copies;
  auto visited = std::unordered_set<NodeId>();
  while(!pending.empty()) {
    auto id = pending.back();
    pending.pop_back();
    auto& node = document.get(id);
    if(auto role = get_instance_role(node)) {
      for(auto& state : role->m_states) {
        if(document.find(state.m_tree) &&
            visited.insert(state.m_tree).second) {
          kept.push_back(state.m_tree);
          pending.push_back(state.m_tree);
        }
      }
    }
    pending.insert(
      pending.end(), node.m_children.begin(), node.m_children.end());
  }
  return kept;
}

std::string Rellu::make_instance_name(
    const Document& document, const ComponentId& component) {
  auto& components = document.get_resources().m_components;
  auto entry = components.find(component);
  if(entry == components.end()) {
    return std::string();
  }
  auto numbering = Numbering();
  for(auto& instance : find_instances(document, component)) {
    numbering.add(document.get(instance).m_header, entry->second.m_name);
  }
  return make_numbered_name(document, entry->second, numbering);
}

NodeId Rellu::insert_instance(const Document& document,
    Transaction& transaction, const ComponentId& component,
    const NodeId& parent, std::size_t index, const Matrix& transform,
    const TextMeasurer& measurer) {
  auto& components = document.get_resources().m_components;
  auto entry = components.find(component);
  if(entry == components.end()) {
    throw std::invalid_argument("Unknown component.");
  }
  auto master = document.find(entry->second.m_master);
  if(!master) {
    throw std::invalid_argument("The component has no master.");
  }
  auto header = master->m_header;
  header.m_id = generate_node_id();
  header.m_name = make_instance_name(document, component);
  header.m_transform = transform;
  header.m_transform_3d = std::nullopt;
  header.m_opaque = OpaqueData();
  auto group = master->get_group() ? *master->get_group() : Group();
  auto sources = master->m_children;
  auto mapping = std::unordered_map<NodeId, NodeId>();
  auto role = ComponentInstance();
  role.m_component = component;
  if(auto bounds = get_local_bounds(
      document, master->get_id(), BoundsType::GEOMETRY, measurer)) {
    role.m_size = Size(bounds->m_width, bounds->m_height);
  }
  for(auto& source : sources) {
    auto child = generate_node_id();
    mapping.emplace(source, child);
    role.m_sync_map.emplace(child, source);
  }
  if(group.m_stack) {
    remap_keys(group.m_stack->m_spacing, mapping);
  }
  role.m_is_name_inherited = master->m_header.m_has_custom_name;
  group.m_component_instance = std::move(role);
  auto id = transaction.insert(
    parent, index, std::move(header), std::move(group));
  for(auto& source : sources) {
    auto child_header = NodeHeader();
    child_header.m_id = mapping.at(source);
    transaction.append(id, std::move(child_header), Reference(source));
  }
  return id;
}

namespace {
  enum class ContextKind : unsigned char {
    MASTER,
    STATE,
    MAIN,
    INSTANCE,
    COPY
  };

  struct Context {
    ContextKind m_kind;
    NodeId m_root;
    ComponentId m_component;
    StateId m_state;
  };

  struct Event {
    NodeId m_id;
    ChangeMask m_mask;
  };

  bool is_in_copied_cell(const Document& document, const NodeId& id) {
    auto is_repeated = false;
    auto node = document.find(id);
    if(auto layer = node ? node->get_group() : nullptr;
        layer && layer->m_repeat_grid) {
      return false;
    }
    for(node = node ? document.find(node->m_parent) : nullptr; node;
        node = document.find(node->m_parent)) {
      if(auto role = get_instance_role(*node)) {
        return is_repeated && !role->m_is_main;
      }
      auto group = node->get_group();
      is_repeated = is_repeated || group && group->m_repeat_grid;
    }
    return false;
  }

  struct Structure {
    NodeId m_id;
    std::vector<NodeId> m_added;
    std::vector<NodeId> m_removed;
    std::vector<NodeId> m_kept;
    std::vector<std::pair<NodeId, NodeId>> m_reordered;
  };

  struct Placement {
    bool m_is_whole = false;
    std::vector<NodeId> m_children;
    IdSet m_members;
  };

  struct Extent {
    Size m_size;
    Margins m_overflow;
  };

  using DirectSources = std::unordered_map<NodeId, std::vector<NodeId>>;

  struct ConformedNode {
    NodeId m_id;
    Context m_scope;
    std::vector<Context> m_outers;
    NodeId m_source;
    bool m_is_found = false;
  };

  struct CopiedSource {
    std::optional<Context> m_scope;
    NodeId m_source;
  };

  struct ConformedScope {
    std::optional<Context> m_context;
    const SyncMap* m_sync_map = nullptr;
    std::vector<std::pair<Context, const SyncMap*>> m_outers;
    NodeId m_tree;
    NodeId m_parent;
    bool m_is_plain = false;
  };

  class SourceTable {
    public:
      SourceTable() = default;

      explicit SourceTable(SyncMap sources)
        : m_sources(std::move(sources)) {}

      const NodeId* find(const NodeId& id) const {
        if(auto entry = m_changes.find(id); entry != m_changes.end()) {
          return entry->second ? &*entry->second : nullptr;
        }
        if(auto entry = m_sources.find(id); entry != m_sources.end()) {
          return &entry->second;
        }
        return nullptr;
      }

      void set(const NodeId& id, const NodeId& source) {
        m_changes.insert_or_assign(id, source);
      }

      void erase(const NodeId& id) {
        m_changes.insert_or_assign(id, std::nullopt);
      }

    private:
      SyncMap m_sources;
      std::unordered_map<NodeId, std::optional<NodeId>> m_changes;
  };

  using ChildrenBySource = std::unordered_map<NodeId, NodeId>;

  struct Counterparts {
    std::mutex m_mutex;
    std::unordered_map<NodeId, std::shared_ptr<const ChildrenBySource>>
      m_parents;
  };

  struct KnownSources {
    SourceTable m_sources;
    bool m_is_stable;
    bool m_is_mirrored;
  };

  struct Survey {
    const Context* m_context;
    NodeId m_tree;
    const SyncMap* m_sync_map;
    SourceTable* m_known;
    std::size_t m_count = 0;
    bool m_is_stable = true;
    bool m_is_mirrored = true;
  };

  struct Mirror {
    std::unordered_map<NodeId, IdMap<NodeId>> m_tables;
    std::size_t m_lookups = 0;
  };

  struct RecloningLayer {
    NodeId m_id;
    bool m_is_inside;
  };

  struct Arrangement {
    NodeId m_source;
    std::vector<NodeId> m_children;
    std::unordered_map<NodeId, std::size_t> m_ranks;
    std::unordered_set<NodeId> m_previous;
    bool m_is_order_kept = false;
  };

  struct MirroredChild {
    static constexpr auto NONE = std::numeric_limits<std::size_t>::max();
    NodeId m_source;
    bool m_is_known = false;
    std::size_t m_rank = NONE;
  };

  struct MirroredLayers {
    std::vector<NodeId> m_layers;
    std::vector<MirroredChild> m_mirrored;
    std::vector<std::size_t> m_copies;
  };

  struct ExpandedReference {
    bool m_is_expanded;
    bool m_is_listed;
  };

  struct FormerCells {
    const Node* m_former;
    std::vector<NodeId> m_cells;
    std::unordered_set<NodeId> m_index;
    std::size_t m_former_columns;
    std::size_t m_columns;
    bool m_is_resized;
    std::unordered_map<std::size_t, std::vector<std::size_t>> m_shown;
  };

  struct ClonedCell {
    std::unordered_map<NodeId, NodeId> m_layers;
    std::unordered_map<NodeId, NodeId> m_sources;
  };

  struct LayoutJob {
    const Context* m_context;
    std::pair<double, double> m_growth;
    Rect m_target;
    Point m_offset;
  };

  struct ShownSource {
    std::shared_ptr<const Node> m_record;
    bool m_is_shown = false;
  };

  struct FormerLayouts {
    NodeId m_tree;
    std::pair<double, double> m_growth;
    std::map<std::pair<double, double>, Document> m_layouts;
  };

  constexpr auto HIGH_SEED = 0xCBF29CE484222325ULL;
  constexpr auto LOW_SEED = 0x84222325CBF29CE4ULL;

  std::uint64_t hash_text(std::string_view text, std::uint64_t seed) {
    for(auto character : text) {
      seed ^= static_cast<unsigned char>(character);
      seed *= 0x100000001B3ULL;
    }
    return seed;
  }

  struct InheritanceSeed {
    std::uint64_t m_high;
    std::uint64_t m_low;
  };

  InheritanceSeed make_inheritance_seed(const InteractionId& source) {
    auto text = to_string(source);
    return InheritanceSeed(hash_text(text, HIGH_SEED) ^ 0x2F,
      hash_text(text, LOW_SEED) ^ 0x5D);
  }

  InteractionId derive_inherited_id(
      const InheritanceSeed& seed, std::string_view qualifier) {
    auto high = hash_text(qualifier, seed.m_high);
    auto low = hash_text(qualifier, seed.m_low);
    auto bytes = std::array<std::uint8_t, NodeId::SIZE>();
    for(auto i = std::size_t(0); i != 8; ++i) {
      bytes[i] = static_cast<std::uint8_t>(high >> (56 - 8 * i));
      bytes[i + 8] = static_cast<std::uint8_t>(low >> (56 - 8 * i));
    }
    bytes[6] = static_cast<std::uint8_t>((bytes[6] & 0x0F) | 0x80);
    bytes[8] = static_cast<std::uint8_t>((bytes[8] & 0x3F) | 0x80);
    return NodeId(bytes);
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

  void accumulate(std::vector<Rect>& parts, const Rect& rect) {
    parts.push_back(rect);
  }

  bool is_drawn_as(const Node& node, const Node& source) {
    if(node.m_header.m_is_visible != source.m_header.m_is_visible ||
        node.m_header.m_transform != source.m_header.m_transform) {
      return false;
    } else if(auto shape = node.get_shape()) {
      auto counterpart = source.get_shape();
      return counterpart && shape->m_geometry == counterpart->m_geometry;
    } else if(auto text = node.get_text()) {
      auto counterpart = source.get_text();
      return counterpart && *text == *counterpart;
    }
    auto group = node.get_group();
    auto counterpart = source.get_group();
    return group && counterpart && group->m_mask == counterpart->m_mask &&
      group->m_scroll_group == counterpart->m_scroll_group &&
      group->m_repeat_grid == counterpart->m_repeat_grid;
  }

  bool is_drawn_as(const NodeId& layer, const NodeId& source,
      const auto& find, auto& is_alike) {
    auto node = find(layer);
    auto reference = node ? node->get_reference() : nullptr;
    if(!node || reference && (reference->m_source != source ||
        reference->m_transform) || !is_alike(layer, source)) {
      return false;
    } else if(reference && !reference->m_has_children) {
      return true;
    }
    auto counterpart = find(source);
    if(!counterpart) {
      return false;
    } else if(!reference) {
      if(!is_drawn_as(*node, *counterpart)) {
        return false;
      }
    } else if(counterpart->get_reference() &&
        !counterpart->get_reference()->m_has_children) {
      return false;
    }
    return std::ranges::equal(node->m_children, counterpart->m_children,
      [&] (const auto& child, const auto& source) {
        return is_drawn_as(child, source, find, is_alike);
      });
  }

  struct SharedLayers {
    static constexpr auto NONE = std::numeric_limits<std::size_t>::max();
    std::vector<NodeId> m_layers;
    std::vector<std::vector<std::size_t>> m_instances;
  };

  SharedLayers find_shared_layers(const Document& document,
      const std::vector<NodeId>& instances, const auto& find,
      const auto& make_comparison) {
    auto trees = std::vector<NodeId>();
    auto counts = std::unordered_map<NodeId, std::size_t>();
    for(auto& id : instances) {
      auto node = find(id);
      auto group = node ? node->get_group() : nullptr;
      trees.push_back(group && group->m_component_instance &&
        !group->m_mask && !group->m_scroll_group && !group->m_repeat_grid ?
          get_source_tree(document, *group->m_component_instance) : NodeId());
      ++counts[trees.back()];
    }
    auto indexes = std::vector<std::size_t>(instances.size());
    std::iota(indexes.begin(), indexes.end(), std::size_t(0));
    auto shared = SharedLayers();
    shared.m_instances.resize(instances.size());
    std::for_each(std::execution::par, indexes.begin(), indexes.end(),
      [&] (auto index) {
        auto& tree = trees[index];
        auto source = tree.is_nil() || counts.at(tree) == 1 ?
          nullptr : find(tree);
        if(!source) {
          return;
        }
        auto is_alike = make_comparison();
        auto& layers = shared.m_instances[index];
        auto& children = find(instances[index])->m_children;
        for(auto i = std::size_t(0); i != children.size(); ++i) {
          layers.push_back(i < source->m_children.size() && is_drawn_as(
            children[i], source->m_children[i], find, is_alike) ?
              i : SharedLayers::NONE);
        }
      });
    auto users = std::map<std::pair<NodeId, std::size_t>,
      std::vector<std::size_t>>();
    for(auto i = std::size_t(0); i != instances.size(); ++i) {
      for(auto& layer : shared.m_instances[i]) {
        if(layer != SharedLayers::NONE) {
          users[std::pair(trees[i], layer)].push_back(i);
        }
      }
    }
    for(auto& entry : users) {
      auto layer = entry.first.second;
      auto is_shared = entry.second.size() != 1;
      if(is_shared) {
        shared.m_layers.push_back(
          find(instances[entry.second.front()])->m_children[layer]);
      }
      for(auto& user : entry.second) {
        shared.m_instances[user][layer] =
          is_shared ? shared.m_layers.size() - 1 : SharedLayers::NONE;
      }
    }
    return shared;
  }

  class Baseline {
    public:
      Baseline(const Document& document, const Transaction& transaction,
          const TextMeasurer& measurer)
          : m_document(&document),
            m_transaction(&transaction),
            m_count(0),
            m_originals(nullptr),
            m_measurement(&measurer, {}) {
        auto originals = std::unordered_map<ComponentId, const Component*>();
        for(auto& entry : document.get_original_components()) {
          originals.emplace(
            entry.first, entry.second ? &*entry.second : nullptr);
        }
        for(auto& entry : document.get_resources().m_components) {
          auto component = &entry.second;
          if(auto original = originals.find(entry.first);
              original != originals.end()) {
            component = original->second;
          }
          if(!component) {
            continue;
          }
          m_sizes.emplace(component->m_master, component->m_size);
          for(auto& state : component->m_states) {
            m_sizes.emplace(state.m_tree, state.m_size);
          }
        }
      }

      const Node* find(const NodeId& id) {
        synchronize();
        return lookup(id);
      }

      std::optional<Size> get_tree_size(const NodeId& tree) const {
        if(auto entry = m_sizes.find(tree); entry != m_sizes.end()) {
          return entry->second;
        }
        return std::nullopt;
      }

      std::optional<Size> get_role_size(const NodeId& id) {
        if(auto node = find(id)) {
          if(auto role = get_instance_role(*node)) {
            return role->m_size;
          }
        }
        return std::nullopt;
      }

      std::optional<Size> get_role_state_size(
          const NodeId& owner, const NodeId& tree) {
        if(auto node = find(owner)) {
          if(auto role = get_instance_role(*node)) {
            for(auto& state : role->m_states) {
              if(state.m_tree == tree) {
                return state.m_size;
              }
            }
          }
        }
        return std::nullopt;
      }

      void measure(const std::vector<NodeId>& nodes) {
        auto ids = std::vector<NodeId>();
        for(auto& id : nodes) {
          if(auto size = get_role_size(id); !size || is_known(*size)) {
            ids.push_back(id);
          }
        }
        synchronize();
        if(ids.size() < PARALLEL_COUNT) {
          for(auto& id : ids) {
            m_measured.insert_or_assign(id, measure(id, m_measurement));
          }
          return;
        }
        auto affected = std::vector<char>(ids.size());
        std::transform(std::execution::par, ids.begin(), ids.end(),
          affected.begin(), [&] (const auto& id) {
            auto measurement = Measurement(m_measurement.m_measurer, {});
            return lookup(id) && is_affected(id, 0, measurement);
          });
        auto changed = std::vector<NodeId>();
        for(auto i = std::size_t(0); i != ids.size(); ++i) {
          if(affected[i]) {
            changed.push_back(ids[i]);
          } else {
            m_measured.insert_or_assign(ids[i], Measured());
          }
        }
        auto shared = find_shared_layers(*m_document, changed,
          [&] (const auto& id) { return lookup(id); }, [&] {
            auto measurement = Measurement(m_measurement.m_measurer, {});
            return [this, measurement] (
                const auto& layer, const auto& source) mutable {
              return is_affected(layer, 0, measurement) ==
                is_affected(source, 0, measurement);
            };
          });
        auto parts = std::vector<std::vector<Rect>>(shared.m_layers.size());
        measure_nodes(*m_document, parts.size(), *m_measurement.m_measurer,
          [&] (auto i, const auto& measurer) {
            auto measurement = Measurement(&measurer, {});
            parts[i].clear();
            add_child(parts[i], shared.m_layers[i], Matrix(), 0, measurement);
          });
        auto measured = std::vector<Measured>(changed.size());
        measure_nodes(*m_document, changed.size(), *m_measurement.m_measurer,
          [&] (auto i, const auto& measurer) {
            auto measurement = Measurement(&measurer, {});
            auto& layers = shared.m_instances[i];
            measured[i] = layers.empty() ?
              measure(changed[i], measurement) :
              measure(changed[i], layers, parts, measurement);
          });
        for(auto i = std::size_t(0); i != changed.size(); ++i) {
          m_measured.insert_or_assign(changed[i], measured[i]);
        }
      }

      std::optional<Size> follow(const NodeId& id,
          const std::optional<Size>& size, const std::optional<Size>& start,
          bool is_edited_itself) {
        if(!size || !start || !is_known(*start)) {
          return size;
        } else if(!find(id)) {
          return size;
        }
        auto original = Measured();
        if(auto entry = m_measured.find(id); entry != m_measured.end()) {
          original = entry->second;
        } else {
          original = measure(id, m_measurement);
        }
        if(!original.m_is_affected) {
          return start;
        } else if(!original.m_size) {
          return size;
        }
        auto growth = subtract(*size, *original.m_size);
        if(std::abs(growth.m_width) <= OVERFLOW_PRECISION) {
          growth.m_width = 0;
        }
        if(std::abs(growth.m_height) <= OVERFLOW_PRECISION) {
          growth.m_height = 0;
        }
        if(growth == Size(0, 0) && !is_edited_itself) {
          return start;
        }
        auto difference = subtract(*original.m_size, *start);
        if((std::abs(difference.m_width) > SIZE_TOLERANCE ||
            std::abs(difference.m_height) > SIZE_TOLERANCE) && is_edited(id)) {
          return size;
        }
        return Size(start->m_width + growth.m_width,
          start->m_height + growth.m_height);
      }

      bool is_edited(const NodeId& id) {
        synchronize();
        auto record = lookup(id);
        auto node = m_document->find(id);
        auto original = record ? place(*record) : std::nullopt;
        if(!original || !node) {
          return false;
        }
        auto children = &node->m_children;
        if(auto resolution = resolve_reference(m_document->get_nodes(), id)) {
          children =
            &m_document->get(resolution->m_child_source).m_children;
        }
        return *children != *original->m_children ||
          std::ranges::any_of(*children, [&] (const auto& child) {
            return is_affected(child, 1, m_measurement);
          });
      }

      std::optional<Size> get_kept_size(const NodeId& id) {
        auto entry = m_measured.find(id);
        if(entry == m_measured.end() || entry->second.m_is_affected ||
            !lookup(id)) {
          return std::nullopt;
        }
        auto size = get_tree_size(id);
        if(!size) {
          size = get_role_size(id);
        }
        if(!size || !is_known(*size)) {
          return std::nullopt;
        }
        return size;
      }

      bool is_kept(const NodeId& id, const std::optional<Rect>& bounds) {
        auto entry = m_measured.find(id);
        if(entry == m_measured.end()) {
          return false;
        } else if(!entry->second.m_is_affected) {
          return true;
        }
        auto& original = entry->second;
        if(!original.m_size || !original.m_corner || !bounds) {
          return false;
        }
        auto growth = subtract(bounds->get_size(), *original.m_size);
        auto shift = bounds->get_top_left() - *original.m_corner;
        return std::abs(growth.m_width) <= OVERFLOW_PRECISION &&
          std::abs(growth.m_height) <= OVERFLOW_PRECISION &&
          std::abs(shift.m_x) <= OVERFLOW_PRECISION &&
          std::abs(shift.m_y) <= OVERFLOW_PRECISION;
      }

      Point follow_corner(const NodeId& id, const TextMeasurer& measurer) {
        synchronize();
        auto original = measure(id, m_measurement);
        auto bounds = get_local_bounds(
          *m_document, id, BoundsType::GEOMETRY, measurer);
        if(!original.m_corner || !bounds) {
          return Point();
        }
        return bounds->get_top_left() - *original.m_corner;
      }

    private:
      struct Placement {
        const Node* m_source;
        const std::vector<NodeId>* m_children;
        Matrix m_transform;
      };
      struct Measured {
        bool m_is_affected = false;
        std::optional<Size> m_size;
        std::optional<Point> m_corner;
      };
      struct Measurement {
        const TextMeasurer* m_measurer;
        IdMap<bool> m_affected;
      };
      const Document* m_document;
      const Transaction* m_transaction;
      std::size_t m_count;
      const IdMap<const Node*>* m_originals;
      IdMap<const Node*> m_records;
      std::unordered_map<NodeId, Size> m_sizes;
      IdSet m_changed;
      NodeId m_marked;
      std::unordered_map<NodeId, Measured> m_measured;
      Measurement m_measurement;

      const Node* lookup(const NodeId& id) const {
        if(auto record = find_record(id)) {
          return *record;
        }
        return m_document->find(id);
      }

      const Node* const* find_record(const NodeId& id) const {
        if(auto entry = m_originals->find(id); entry != m_originals->end()) {
          return &entry->second;
        }
        if(auto entry = m_records.find(id); entry != m_records.end()) {
          return &entry->second;
        }
        return nullptr;
      }

      Measured measure(const NodeId& id, Measurement& measurement) const {
        auto record = lookup(id);
        if(!record || !is_affected(id, 0, measurement)) {
          return Measured();
        }
        auto bounds = std::optional<Rect>();
        if(auto placement = place(*record)) {
          add_content(bounds, *placement->m_source, *placement->m_children,
            Matrix(), 0, measurement);
        }
        if(!bounds) {
          return Measured(true, std::nullopt, std::nullopt);
        }
        return Measured(true, Size(bounds->m_width, bounds->m_height),
          bounds->get_top_left());
      }

      Measured measure(const NodeId& id, const std::vector<std::size_t>& layers,
          const std::vector<std::vector<Rect>>& parts,
          Measurement& measurement) const {
        auto bounds = std::optional<Rect>();
        auto& children = lookup(id)->m_children;
        for(auto i = std::size_t(0); i != children.size(); ++i) {
          if(layers[i] == SharedLayers::NONE) {
            add_child(bounds, children[i], Matrix(), 0, measurement);
          } else {
            for(auto& part : parts[layers[i]]) {
              accumulate(bounds, part);
            }
          }
        }
        if(!bounds) {
          return Measured(true, std::nullopt, std::nullopt);
        }
        return Measured(true, Size(bounds->m_width, bounds->m_height),
          bounds->get_top_left());
      }

      void index() {
        auto& records = m_document->get_original_records();
        m_originals = &m_document->index_original_records();
        m_changed.reserve(records.size());
        for(auto& entry : records) {
          mark(entry.first, entry.second.get());
        }
      }

      void synchronize() {
        if(!m_originals) {
          index();
        }
        auto& records = m_transaction->get_original_records();
        if(m_count == records.size()) {
          return;
        }
        for(; m_count != records.size(); ++m_count) {
          auto& entry = records[m_count];
          if(!m_originals->contains(entry.first) && m_records.emplace(
              entry.first, entry.second.get()).second) {
            mark(entry.first, entry.second.get());
          }
        }
        m_measurement.m_affected = IdMap<bool>();
      }

      void mark(const NodeId& id) {
        if(id.is_nil() || id == m_marked) {
          return;
        } else if(!m_changed.contains(id)) {
          auto record = find_record(id);
          mark(id, record ? *record : nullptr);
        }
        m_marked = id;
      }

      void mark(const NodeId& id, const Node* record) {
        if(!m_changed.insert(id)) {
          return;
        }
        if(record) {
          mark(record->m_parent);
        }
        if(auto node = m_document->find(id);
            node && !(record && record->m_parent == node->m_parent)) {
          mark(node->m_parent);
        }
      }

      bool is_affected(
          const NodeId& id, int depth, Measurement& measurement) const {
        if(m_changed.contains(id)) {
          return true;
        } else if(depth > MAXIMUM_DEPTH) {
          return false;
        }
        auto node = m_document->find(id);
        if(!node || !node->get_reference() && node->m_children.empty()) {
          return false;
        }
        auto& affected = measurement.m_affected;
        if(auto entry = affected.find(id); entry != affected.end()) {
          return entry->second;
        }
        auto index = affected.size();
        affected.emplace(id, false);
        auto is_changed = false;
        auto children = &node->m_children;
        if(node->get_reference()) {
          auto source = node;
          for(auto length = 0; length <= MAXIMUM_DEPTH; ++length) {
            auto reference = source->get_reference();
            if(!reference) {
              break;
            } else if(m_changed.contains(reference->m_source)) {
              is_changed = true;
              break;
            }
            source = m_document->find(reference->m_source);
            if(!source) {
              break;
            }
          }
          if(!is_changed) {
            if(auto resolution =
                resolve_reference(m_document->get_nodes(), id)) {
              children = &m_document->get(resolution->m_child_source).
                m_children;
            }
          }
        }
        for(auto i = children->begin(); !is_changed && i != children->end();
            ++i) {
          is_changed = is_affected(*i, depth + 1, measurement);
        }
        if(is_changed) {
          (affected.begin() + index)->second = true;
        }
        return is_changed;
      }

      std::optional<Placement> place(const Node& record) const {
        if(record.get_reference()) {
          auto transform = static_cast<const Matrix*>(nullptr);
          auto child_source = static_cast<const Node*>(nullptr);
          auto node = &record;
          for(auto length = 0; length <= MAXIMUM_DEPTH; ++length) {
            auto reference = node->get_reference();
            if(!reference) {
              break;
            }
            if(!transform && reference->m_transform) {
              transform = &*reference->m_transform;
            }
            if(!child_source && reference->m_has_children) {
              child_source = node;
            }
            node = lookup(reference->m_source);
            if(!node) {
              return std::nullopt;
            }
          }
          if(node->get_reference()) {
            return std::nullopt;
          }
          return Placement(node,
            &(child_source ? child_source : node)->m_children,
            transform ? *transform : node->m_header.m_transform);
        } else if(auto artboard = record.get_artboard()) {
          return Placement(&record, &record.m_children,
            make_translation(artboard->m_frame.m_x, artboard->m_frame.m_y));
        }
        return Placement(&record, &record.m_children,
          record.m_header.m_transform);
      }

      void add_child(auto& bounds, const NodeId& id,
          const Matrix& parent, int depth, Measurement& measurement) const {
        if(depth > MAXIMUM_DEPTH) {
          return;
        }
        auto record = lookup(id);
        if(!record) {
          return;
        }
        auto placement = place(*record);
        if(!placement || !placement->m_source->m_header.m_is_visible) {
          return;
        }
        auto matrix = parent * placement->m_transform;
        if(!is_affected(id, 0, measurement)) {
          if(auto child = get_bounds(*m_document, id, matrix,
              BoundsType::GEOMETRY, *measurement.m_measurer)) {
            accumulate(bounds, *child);
          }
          return;
        }
        add_content(bounds, *placement->m_source, *placement->m_children,
          matrix, depth + 1, measurement);
      }

      void add_content(auto& bounds, const Node& source,
          const std::vector<NodeId>& children, const Matrix& matrix,
          int depth, Measurement& measurement) const {
        if(auto artboard = source.get_artboard()) {
          accumulate(bounds, matrix.map(
            Rect(0, 0, artboard->m_frame.m_width, artboard->m_frame.m_height)));
        } else if(auto shape = source.get_shape()) {
          auto path = to_path(shape->m_geometry);
          if(!path.is_empty()) {
            accumulate(bounds, get_bounds(path, matrix));
          }
        } else if(auto text = source.get_text()) {
          accumulate(bounds, matrix.map((*measurement.m_measurer)(*text)));
        } else if(auto group = source.get_group();
            group && group->m_mask && !group->m_mask->m_shapes.empty()) {
          for(auto& shape : group->m_mask->m_shapes) {
            auto path = to_path(shape.m_geometry);
            if(!path.is_empty()) {
              accumulate(
                bounds, get_bounds(path, matrix * shape.m_transform));
            }
          }
        } else if(auto group = source.get_group();
            group && group->m_scroll_group) {
          auto content = std::optional<Rect>();
          for(auto& child : children) {
            add_child(content, child, Matrix(), depth, measurement);
          }
          if(content) {
            accumulate(bounds, matrix.map(
              get_scroll_frame(*group->m_scroll_group, *content)));
          }
        } else if(auto group = source.get_group();
            group && group->m_repeat_grid) {
          auto content = std::optional<Rect>();
          for(auto i = children.begin(); !content && i != children.end();
              ++i) {
            add_child(content, *i, matrix, depth, measurement);
          }
          if(content) {
            auto& size = group->m_repeat_grid->m_size;
            accumulate(
              bounds, matrix.map(Rect(0, 0, size.m_width, size.m_height)));
          }
        } else {
          for(auto& child : children) {
            add_child(bounds, child, matrix, depth, measurement);
          }
        }
      }
  };

  class Inverse {
    public:
      using Copies = std::pmr::vector<NodeId>;

      Inverse() = default;

      explicit Inverse(std::size_t size)
          : m_storage(std::make_unique<Storage>()) {
        m_storage->m_copies.reserve(size);
      }

      const Copies& find(const NodeId& source) const {
        static const auto none = Copies();
        if(!m_storage) {
          return none;
        }
        auto copies = m_storage->m_copies.find(source);
        return copies == m_storage->m_copies.end() ? none : copies->second;
      }

      void append(const NodeId& source, const NodeId& copy) {
        m_storage->m_copies[source].push_back(copy);
      }

      bool insert(const NodeId& source, const NodeId& copy) {
        auto [copies, is_new] = m_storage->m_copies.try_emplace(source);
        if(is_new) {
          copies->second.push_back(copy);
        }
        return is_new;
      }

      bool remove(const NodeId& source, const NodeId& copy) {
        auto copies = m_storage->m_copies.find(source);
        if(copies == m_storage->m_copies.end() ||
            std::erase(copies->second, copy) == 0) {
          return false;
        }
        if(copies->second.empty()) {
          m_storage->m_copies.erase(copies);
        }
        return true;
      }

    private:
      struct Storage {
        std::pmr::monotonic_buffer_resource m_resource;
        std::pmr::unordered_map<NodeId, Copies> m_copies;

        Storage()
          : m_copies(&m_resource) {}
      };
      std::unique_ptr<Storage> m_storage;
  };

  class Refresh {
    public:
      Refresh(const Document& document, Transaction* transaction)
          : Refresh(document, transaction,
              std::make_shared<ComponentTrees>(document)) {}

      Refresh(const Document& document, Transaction* transaction,
          std::shared_ptr<const ComponentTrees> trees)
          : m_document(&document),
            m_transaction(transaction),
            m_trees(std::move(trees)),
            m_masters(m_trees->m_masters),
            m_states(m_trees->m_states),
            m_instance_index(InstanceMemo::find(document)) {
        if(!m_instance_index) {
          m_instance_index = &m_own_instance_index;
        }
      }

      const std::unordered_set<NodeId>& get_recloned() const {
        return m_recloned;
      }

      const std::unordered_set<NodeId>& get_reshaped() const {
        return m_reshaped;
      }

      const std::unordered_set<NodeId>& get_padded() const {
        return m_padded;
      }

      const std::unordered_set<NodeId>& get_fitted() const {
        return m_fitted;
      }

      bool has_own_layers(const NodeId& root) const {
        auto pending = std::vector<NodeId>(m_document->get(root).m_children);
        while(!pending.empty()) {
          auto& node = m_document->get(pending.back());
          pending.pop_back();
          auto reference = node.get_reference();
          if(!reference || reference->m_transform) {
            return true;
          }
          pending.insert(
            pending.end(), node.m_children.begin(), node.m_children.end());
        }
        return false;
      }

      bool is_placed_alike(const NodeId& copy, const NodeId& source) const {
        auto& placed = m_document->get(source);
        auto& node = m_document->get(copy);
        return !placed.get_reference() && !node.get_reference() &&
          node.m_header.m_transform ==
            place_along_stack(copy, source, placed.m_header.m_transform);
      }

      bool is_stacked_alike(const Context& context, const NodeId& copy,
          const NodeId& source) const {
        auto& children = m_document->get(copy).m_children;
        auto& sources = m_document->get(source).m_children;
        if(children.size() != sources.size()) {
          return false;
        }
        for(auto i = std::size_t(0); i != children.size(); ++i) {
          if(get_source(context, children[i]) != sources[i]) {
            return false;
          }
        }
        return true;
      }

      std::optional<Matrix> find_unchanged_place(const NodeId& id) const {
        auto node = lookup_unchanged(id);
        if(!node) {
          return get_transform(*m_document, id);
        }
        if(auto reference = node->get_reference()) {
          return reference->m_transform;
        }
        return node->m_header.m_transform;
      }

      bool is_inserted(const NodeId& id) const {
        auto is_absent = [&] (const auto& records) {
          auto entry = records.find(id);
          return entry != records.end() && !entry->second;
        };
        return is_absent(m_unchanged) || m_originals && is_absent(*m_originals);
      }

      bool was_placed_alike(const NodeId& copy, const NodeId& source) const {
        if(is_inserted(copy) || is_inserted(source)) {
          return true;
        }
        auto place = find_unchanged_place(copy);
        auto source_place = find_unchanged_place(source);
        return !place || !source_place || is_near(*place, *source_place);
      }

      Matrix place_along_stack(
          const NodeId& id, const NodeId& source, Matrix transform) const {
        auto axis = find_stack_axis(id);
        auto previous = lookup_unchanged(source);
        auto copy = lookup_unchanged(id);
        if(!copy) {
          copy = &m_document->get(id);
        }
        if(!axis || !previous || previous->get_reference()) {
          return transform;
        }
        auto kept = copy->m_header.m_transform;
        if(auto reference = copy->get_reference()) {
          if(!reference->m_transform) {
            return transform;
          }
          kept = *reference->m_transform;
        }
        auto& moved = previous->m_header.m_transform;
        if(*axis == Orientation::HORIZONTAL) {
          transform.m_tx = kept.m_tx + transform.m_tx - moved.m_tx;
        } else {
          transform.m_ty = kept.m_ty + transform.m_ty - moved.m_ty;
        }
        return transform;
      }

      void follow_placements(const std::vector<NodeId>& ids,
          const std::unordered_set<NodeId>& stacks) {
        m_is_placing = true;
        auto trees = std::vector<std::pair<NodeId, std::vector<NodeId>>>();
        auto indices = std::unordered_map<NodeId, std::size_t>();
        for(auto& id : ids) {
          if(!m_document->find(id)) {
            continue;
          }
          auto tree = find_tree(id);
          if(tree.is_nil()) {
            continue;
          }
          auto index = indices.try_emplace(tree, trees.size());
          if(index.second) {
            trees.emplace_back(tree, std::vector<NodeId>());
          }
          trees[index.first->second].second.push_back(id);
        }
        auto is_followed = false;
        for(auto& [tree, placed] : trees) {
          auto dependents = get_dependents(tree);
          for(auto& dependent : dependents) {
            if(dependent.m_kind == ContextKind::MAIN) {
              keep_shown_placements(dependent, placed);
            }
          }
          std::erase_if(dependents, [&] (const auto& dependent) {
            return dependent.m_kind == ContextKind::MAIN ||
              !has_own_layers(dependent.m_root);
          });
          if(dependents.empty() || placed.empty()) {
            continue;
          }
          is_followed = true;
          follow(dependents, placed, stacks);
        }
        fit_shifted_stacks(ids, stacks);
        if(!is_followed) {
          return;
        }
        while(!m_sources.empty()) {
          auto event = m_sources.front();
          m_sources.pop_front();
          propagate(event);
        }
        write_sync_maps();
      }

      bool is_left_behind(const NodeId& id, const NodeId& source) const {
        auto& node = m_document->get(id);
        auto parent = m_document->find(node.m_parent);
        auto previous = lookup_unchanged(source);
        if(!parent || !parent->get_reference() || !previous) {
          return false;
        }
        auto original = lookup_unchanged(id);
        if(!original) {
          original = &node;
        }
        auto reference = original->get_reference();
        auto place = reference ? reference->m_transform :
          std::optional(original->m_header.m_transform);
        return place && is_near(*place, previous->m_header.m_transform);
      }

      void keep_shown_placements(
          const Context& main, std::vector<NodeId>& placed) {
        auto indices = std::unordered_map<NodeId, std::size_t>();
        for(auto& id : placed) {
          indices.try_emplace(id, indices.size());
        }
        auto copies = find_placed_copies(main, indices);
        index_unchanged();
        for(auto& id : placed) {
          auto transform = m_document->get(id).m_header.m_transform;
          for(auto& copy : copies[indices.at(id)]) {
            if(is_left_behind(copy, id)) {
              follow_place(main, copy, transform);
            }
          }
        }
        std::erase_if(placed, [&] (const auto& id) {
          auto& node = m_document->get(id);
          return std::ranges::any_of(copies[indices.at(id)],
            [&] (const auto& copy) {
              auto shown = get_transform(*m_document, copy);
              return !is_near(shown, node.m_header.m_transform);
            });
        });
      }

      void follow(const std::vector<Context>& dependents,
          const std::vector<NodeId>& placed,
          const std::unordered_set<NodeId>& laid_out) {
        struct Job {
          const Context* m_context;
          std::vector<std::pair<NodeId, Node>> m_targets;
          std::vector<NodeId> m_fitted;
          std::exception_ptr m_error;
        };
        auto indices = std::unordered_map<NodeId, std::size_t>();
        for(auto& id : placed) {
          indices.try_emplace(id, indices.size());
        }
        index_unchanged();
        auto jobs = std::vector<Job>();
        for(auto& dependent : dependents) {
          jobs.push_back(Job(&dependent));
        }
        std::for_each(std::execution::par, jobs.begin(), jobs.end(),
          [&] (auto& job) {
            try {
              auto copies = find_placed_copies(*job.m_context, indices);
              auto stacks = std::unordered_map<NodeId, bool>();
              for(auto& id : placed) {
                for(auto& copy : copies[indices.at(id)]) {
                  auto parent = m_document->get(copy).m_parent;
                  auto stack = stacks.find(parent);
                  if(stack == stacks.end()) {
                    stack = stacks.emplace(parent,
                      !laid_out.contains(parent) && is_stacked_alike(
                        *job.m_context, parent,
                        m_document->get(id).m_parent)).first;
                  }
                  if(!stack->second) {
                    if(!laid_out.contains(parent) &&
                        is_moved_along_stack(copy, id)) {
                      job.m_fitted.push_back(parent);
                    }
                    continue;
                  }
                  if(is_placed_alike(copy, id) ||
                      is_padded(parent) && !was_placed_alike(copy, id)) {
                    continue;
                  }
                  if(is_kept_along_stack(*job.m_context, copy, id)) {
                    job.m_fitted.push_back(parent);
                  }
                  if(auto target = make_placed(*job.m_context, copy, id)) {
                    job.m_targets.emplace_back(copy, std::move(*target));
                  }
                }
              }
            } catch(...) {
              job.m_error = std::current_exception();
            }
          });
        for(auto& job : jobs) {
          if(job.m_error) {
            std::rethrow_exception(job.m_error);
          }
        }
        for(auto& job : jobs) {
          m_fitted.insert(job.m_fitted.begin(), job.m_fitted.end());
          for(auto& [id, target] : job.m_targets) {
            auto& current = m_document->get(id);
            if(current.m_header == target.m_header &&
                current.m_payload == target.m_payload) {
              continue;
            }
            note_previous(id, ChangeMask::TRANSFORM);
            write(*m_document, *m_transaction, id, target);
            if(job.m_context->m_kind == ContextKind::STATE) {
              m_sources.push_back(Event(id, ChangeMask::TRANSFORM));
            }
          }
        }
      }

      void fit_shifted_stacks(const std::vector<NodeId>& placed,
          const std::unordered_set<NodeId>& stacks) {
        index_unchanged();
        auto sources =
          std::unordered_set<NodeId>(placed.begin(), placed.end());
        for(auto& stack : stacks) {
          auto node = m_document->find(stack);
          if(!node) {
            continue;
          }
          auto shifted = std::ranges::find_if(node->m_children,
            [&] (const auto& child) {
              auto reference = m_document->get(child).get_reference();
              return reference && !reference->m_transform &&
                sources.contains(reference->m_source) &&
                is_moved_along_stack(child, reference->m_source);
            });
          if(shifted == node->m_children.end()) {
            continue;
          }
          auto& source = m_document->get(*shifted).get_reference()->m_source;
          auto context = find_context(stack);
          if(context && !is_stacked_alike(
              *context, stack, m_document->get(source).m_parent)) {
            m_fitted.insert(stack);
          }
        }
      }

      std::unordered_set<NodeId> find_extended(
          const std::unordered_set<NodeId>& stacks) {
        struct Job {
          Context m_context;
          std::vector<NodeId> m_extended;
        };
        auto trees = std::unordered_set<NodeId>();
        for(auto& stack : stacks) {
          auto node = m_document->find(stack);
          auto group = node ? node->get_group() : nullptr;
          if(group && group->m_stack) {
            if(auto tree = find_tree(stack); is_definition(tree)) {
              trees.insert(tree);
            }
          }
        }
        if(!trees.empty()) {
          index_unchanged();
        }
        auto jobs = std::vector<Job>();
        for(auto& tree : trees) {
          for(auto& dependent : get_dependents(tree)) {
            if(dependent.m_kind != ContextKind::MAIN) {
              jobs.push_back(Job(dependent, std::vector<NodeId>()));
            }
          }
        }
        std::for_each(std::execution::par, jobs.begin(), jobs.end(),
          [&] (auto& job) {
            auto nodes = std::vector<NodeId>();
            collect_synced(*m_document, job.m_context.m_root, nodes);
            std::ranges::copy_if(nodes, std::back_inserter(job.m_extended),
              [&] (const auto& id) {
                if(stacks.contains(id)) {
                  return false;
                }
                auto source = get_source(job.m_context, id);
                return stacks.contains(source) &&
                  (holds_own_item(job.m_context, id) ||
                    is_visible(id) && !is_visible(source) ||
                    has_displaced_item(job.m_context, id));
              });
          });
        auto extended = std::unordered_set<NodeId>();
        for(auto& job : jobs) {
          extended.insert(job.m_extended.begin(), job.m_extended.end());
        }
        return extended;
      }

      bool has_displaced_item(
          const Context& context, const NodeId& stack) const {
        return std::ranges::any_of(
          m_document->get(stack).m_children, [&] (const auto& child) {
            if(m_document->get(child).get_reference()) {
              return false;
            }
            auto source = get_source(context, child);
            return !source.is_nil() && !is_placed_alike(child, source) &&
              is_moved_along_stack(child, source);
          });
      }

      bool is_visible(const NodeId& id) const {
        auto node = resolve(*m_document, id);
        return node && node->m_header.m_is_visible;
      }

      bool holds_own_item(const Context& context, const NodeId& stack) const {
        auto& children = m_document->get(stack).m_children;
        return !children.empty() && std::any_of(
          children.begin(), children.end() - 1, [&] (const auto& child) {
            return !m_document->get(child).get_reference() &&
              get_source(context, child).is_nil();
          });
      }

      bool is_moved_along_stack(
          const NodeId& id, const NodeId& source) const {
        auto axis = find_stack_axis(id);
        auto previous = lookup_unchanged(source);
        if(!axis || !previous || previous->get_reference()) {
          return false;
        }
        auto& moved = previous->m_header.m_transform;
        auto place = get_transform(*m_document, source);
        return *axis == Orientation::HORIZONTAL ?
          !is_near(place.m_tx, moved.m_tx) : !is_near(place.m_ty, moved.m_ty);
      }

      bool is_kept_along_stack(const Context& context, const NodeId& id,
          const NodeId& source) const {
        auto reference = m_document->get(id).get_reference();
        if(reference && !reference->m_transform ||
            !is_moved_along_stack(id, source)) {
          return false;
        }
        return reference && !lookup_unchanged(id) ||
          has_own_layout(context, id, m_document->get(source));
      }

      bool was_own(const NodeId& id) const {
        auto node = lookup_unchanged(id);
        return !is_inserted(id) && (!node || !node->get_reference());
      }

      NodeId find_own_content(const Context& context, const NodeId& id,
          const NodeId& background) const {
        auto& children = m_document->get(id).m_children;
        if(children.empty() ||
            get_source(context, children.front()) != background) {
          return NodeId();
        }
        auto content = std::find_if(
          children.begin() + 1, children.end(), [&] (const auto& child) {
            auto& node = m_document->get(child);
            if(node.get_reference()) {
              return false;
            }
            auto source = get_source(context, child);
            auto values =
              source.is_nil() ? std::nullopt : resolve(*m_document, source);
            return !values || node.m_header.m_is_visible !=
              values->m_header.m_is_visible ||
              has_own_layout(context, child, *values);
          });
        return content == children.end() ? NodeId() : *content;
      }

      bool has_placed_layer(const Context& context, const NodeId& id) const {
        return std::ranges::any_of(
          m_document->get(id).m_children, [&] (const auto& child) {
            auto& node = m_document->get(child);
            auto source = node.get_reference() ? nullptr :
              m_document->find(get_source(context, child));
            if(source && has_own_layout(context, child, *source)) {
              return true;
            }
            auto rendered = find_rendered_node(*m_document, child);
            return rendered && !get_instance_role(*rendered) &&
              has_placed_layer(context, child);
          });
      }

      bool has_own_background(const Context& context, const NodeId& id,
          const NodeId& background) const {
        auto& children = m_document->get(id).m_children;
        return children.size() > 1 &&
          get_source(context, children.front()) == background &&
          !m_document->get(children.front()).get_reference() &&
          contains(get_overridden(context, id), "contentPadding") &&
          contains(get_overridden(context, children.front()), "transform");
      }

      std::unordered_set<NodeId> find_fitted(
          std::vector<NodeId> backgrounds) {
        index_unchanged();
        auto fitted = std::unordered_set<NodeId>();
        auto contexts = std::unordered_map<NodeId, std::vector<Context>>();
        while(!backgrounds.empty()) {
          auto background = backgrounds.back();
          backgrounds.pop_back();
          auto tree = find_tree(background);
          if(!is_definition(tree)) {
            continue;
          }
          auto entry = contexts.find(tree);
          if(entry == contexts.end()) {
            auto dependents = get_dependents(tree);
            std::erase_if(dependents, [&] (const auto& dependent) {
              return dependent.m_kind == ContextKind::MAIN ||
                !has_own_layers(dependent.m_root);
            });
            prepare_materialized_copies(dependents);
            entry = contexts.emplace(tree, std::move(dependents)).first;
          }
          auto& source = m_document->get(background);
          for(auto& dependent : entry->second) {
            for(auto& copy : get_materialized_copies(dependent, background)) {
              auto node = m_document->find(copy);
              if(node && !node->get_reference() && was_own(copy) &&
                  is_fitted(node->m_parent) &&
                  !has_own_layout(dependent, copy, source) &&
                  fitted.insert(node->m_parent).second) {
                backgrounds.push_back(copy);
              }
            }
            for(auto& group :
                get_materialized_copies(dependent, source.m_parent)) {
              if(find_own_content(dependent, group, background).is_nil() &&
                  !has_placed_layer(dependent, group) || !is_fitted(group)) {
                continue;
              }
              auto& copy = m_document->get(group).m_children.front();
              if(!has_own_layout(dependent, copy, source) &&
                  fitted.insert(group).second) {
                backgrounds.push_back(copy);
              }
            }
          }
        }
        return fitted;
      }

      std::vector<NodeId> find_converted(const ChangeSet& changes) const {
        auto converted = std::vector<NodeId>();
        for(auto& change : changes.m_modified) {
          if(is_set(change.m_mask, ChangeMask::GEOMETRY) &&
              is_converted(change.m_id) && !is_followed(change.m_id)) {
            converted.push_back(change.m_id);
          }
        }
        return converted;
      }

      void keep_own_paddings(bool is_kept) {
        m_is_padding_kept = is_kept;
      }

      void follow_layouts() {
        m_is_following_layouts = true;
      }

      void keep_backgrounds(const ChangeSet& changes, const ChangeSet& edits) {
        auto mask = ChangeMask::TRANSFORM | ChangeMask::GEOMETRY;
        auto changed = IdSet();
        for(auto& change : changes.m_modified) {
          if(is_set(change.m_mask, mask)) {
            changed.insert(change.m_id);
          }
        }
        auto backgrounds = std::unordered_map<NodeId, bool>();
        for(auto& edit : edits.m_modified) {
          if(!is_set(edit.m_mask, mask)) {
            continue;
          }
          auto background = find_background_around(edit.m_id);
          if(background.is_nil()) {
            continue;
          }
          if(!backgrounds.contains(background)) {
            auto mirrored = find_mirrored_cells(background);
            auto is_kept = !std::ranges::all_of(mirrored,
              [&] (const auto& id) {
                return has_changed_layer(id, changed);
              });
            for(auto& id : mirrored) {
              backgrounds.emplace(id, is_kept);
            }
          }
          if(!backgrounds.at(background)) {
            continue;
          }
          for(auto& dependent : get_dependents(find_tree(edit.m_id))) {
            for(auto& copy :
                get_materialized_copies(dependent, edit.m_id)) {
              if(changed.contains(copy) && is_in_own_padding(copy) &&
                  !has_same_place(edit.m_id, copy)) {
                m_kept_layers.insert(copy);
              }
            }
          }
        }
        m_materialized_inverses.clear();
      }

      void run(const ChangeSet& changes, const TextMeasurer& measurer,
          const std::unordered_set<NodeId>& unedited) {
        m_measurer = &measurer;
        m_removed.insert(changes.m_removed.begin(), changes.m_removed.end());
        demote_nested_mains(changes);
        deduplicate_mains(changes);
        renumber_copies(changes);
        keep_sources(changes);
        unlink_moved(changes);
        auto converted = unlink_converted(changes);
        detach_duplicates(changes);
        follow_states(changes);
        note_sources(changes);
        for(auto& change : changes.m_modified) {
          if(is_set(change.m_mask, OWN_HEADER_CHANGES)) {
            adopt_header(change.m_id, change.m_mask);
          }
        }
        auto edits = changes.m_modified;
        for(auto& parent : converted) {
          edits.emplace_back(parent, ChangeMask::CHILDREN);
        }
        std::ranges::stable_partition(edits, [&] (const auto& change) {
          return is_set(change.m_mask, ChangeMask::ROLES) &&
            was_resized(change.m_id);
        });
        m_is_deferring = true;
        for(auto& edit : edits) {
          handle_edit(edit.m_id, edit.m_mask, unedited);
        }
        m_is_deferring = false;
        write_structures();
        propagate_sources();
        settle_made_stacks();
        propagate_sources();
        note_resized_instances(measurer);
        place_created_grids(measurer);
        write_sync_maps();
        sync_interactions(changes);
      }

      void lay_out(const ChangeSet& changes, const TextMeasurer& measurer,
          std::unordered_set<NodeId> edited, bool is_merged) {
        m_baseline.emplace(*m_document, *m_transaction, measurer);
        for(auto& id : std::vector<NodeId>(edited.begin(), edited.end())) {
          auto current = id;
          for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
            auto context = find_context(current);
            if(!context) {
              break;
            }
            current = get_source(*context, current);
            if(current.is_nil() || !edited.insert(current).second) {
              break;
            }
          }
        }
        auto unplaced = IdSet();
        auto inserted =
          IdSet(changes.m_inserted.begin(), changes.m_inserted.end());
        auto parents = IdSet();
        auto placed = select_nodes(changes.m_inserted, [&] (const auto& id) {
          auto node = m_document->find(id);
          auto parent = node ? m_document->find(node->m_parent) : nullptr;
          if(!parent || parent->m_parent.is_nil() ||
              !inserted.contains(node->m_parent)) {
            return node != nullptr;
          }
          auto group = parent->get_group();
          return group && group->m_padding || node->get_group() &&
            !std::ranges::all_of(node->m_children, [&] (const auto& child) {
              return inserted.contains(child);
            });
        });
        for(auto& id : placed) {
          note_placement(id, unplaced);
          if(auto layer = m_document->find(id);
              layer && parents.insert(layer->m_parent)) {
            note_expanded(layer->m_parent, inserted, measurer, unplaced);
          }
          if(auto node = m_document->find(id);
              node && node->get_group() && is_plain(*node) &&
              std::ranges::any_of(node->m_children, [&] (const auto& child) {
                return !inserted.contains(child);
              })) {
            m_wrappers.insert(id);
          }
        }
        for(auto& id : changes.m_moved) {
          note_placement(id, unplaced);
        }
        for(auto& change : changes.m_modified) {
          auto placing_changes = is_definition(change.m_id) ?
            ROOT_PLACEMENT_CHANGES : PLACEMENT_CHANGES;
          if(is_set(change.m_mask, placing_changes) &&
              !is_fitted_background(change.m_id, edited) &&
              (is_merged || !is_layout_kept(
                change.m_id, change.m_mask & placing_changes))) {
            note_placement(change.m_id, unplaced);
          }
        }
        for(auto pass = 0; pass != MAXIMUM_LAYOUT_PASSES &&
            !m_placements.empty(); ++pass) {
          auto placements = std::exchange(m_placements, {});
          for(auto& placement : placements) {
            lay_out(placement.first, placement.second, measurer);
          }
          propagate_sources();
        }
        write_sync_maps();
      }

      bool is_layout_kept(const NodeId& id, ChangeMask changes) {
        auto node = m_document->find(id);
        if(changes != ChangeMask::ROLES || !node || node->m_parent.is_nil()) {
          return false;
        }
        auto role = get_instance_role(*node);
        auto original = role ? find_original(id) : nullptr;
        auto original_role = original ? get_instance_role(*original) : nullptr;
        if(!original_role) {
          return false;
        }
        auto group = *node->get_group();
        auto& target = *group.m_component_instance;
        target.m_sync_map = original_role->m_sync_map;
        target.m_overrides = original_role->m_overrides;
        return group == *original->get_group();
      }

      bool is_edited(
          NodeId id, const std::unordered_set<NodeId>& edited) const {
        for(auto depth = 0; !id.is_nil() && depth != MAXIMUM_DEPTH; ++depth) {
          if(edited.contains(id)) {
            return true;
          }
          auto context = find_context(id);
          if(!context) {
            return false;
          }
          id = get_source(*context, id);
        }
        return false;
      }

      bool is_fitted_background(
          const NodeId& id, const std::unordered_set<NodeId>& edited) const {
        auto node = m_document->find(id);
        if(!node) {
          return false;
        }
        auto is_fitted = [&] (const Node& holder) {
          auto group = holder.get_group();
          return group && group->m_padding &&
            group->m_padding->m_has_background &&
            group->m_padding->m_is_content_aware &&
            holder.m_children.size() > 1 &&
            is_edited(holder.m_children.front(), edited);
        };
        if(is_fitted(*node)) {
          return true;
        }
        auto parent = m_document->find(node->m_parent);
        return parent && parent->m_children.front() == id &&
          is_fitted(*parent);
      }

      void renew_masks(const std::vector<NodeId>& changed) {
        auto owners = std::unordered_map<NodeId, NodeId>();
        for(auto& id : m_document->get_nodes().find_if(
            [] (const Node& node) {
              auto group = node.get_group();
              return group && group->m_mask;
            })) {
          if(!std::ranges::contains(changed, id)) {
            for(auto& shape : m_document->get(id).get_group()->m_mask->
                m_shapes) {
              owners.emplace(shape.m_id, id);
              for(auto& layer : get_ids(shape.m_layers)) {
                owners.emplace(layer, id);
              }
            }
          }
        }
        auto renewals = std::vector<std::map<NodeId, NodeId>>();
        for(auto& id : changed) {
          auto group = *m_document->get(id).get_group();
          auto& shapes = group.m_mask->m_shapes;
          auto& renewed = renewals.emplace_back();
          for(auto& shape : shapes) {
            if(shape.m_id.is_nil() || !owners.emplace(shape.m_id, id).second) {
              auto previous = shape.m_id;
              shape.m_id = generate_node_id();
              owners.emplace(shape.m_id, id);
              renewed.emplace(previous, shape.m_id);
            }
            auto mapping = std::unordered_map<NodeId, NodeId>();
            auto layers = get_ids(shape.m_layers);
            for(auto& layer : layers) {
              if(!layer.is_nil() && owners.emplace(layer, id).second) {
                mapping.emplace(layer, layer);
              }
            }
            if(mapping.size() != layers.size()) {
              shape.m_layers = renew_ids(shape.m_layers, mapping);
              for(auto& entry : mapping) {
                if(entry.first != entry.second) {
                  owners.emplace(entry.second, id);
                  renewed.insert(entry);
                }
              }
            }
          }
          if(!renewed.empty()) {
            m_transaction->replace_payload(id, group);
          }
        }
        for(auto i = std::size_t(0); i != changed.size(); ++i) {
          auto shapes =
            m_document->get(changed[i]).get_group()->m_mask->m_shapes;
          map_masks(changed[i], shapes, renewals[i]);
        }
        write_sync_maps();
      }

      void map_masks(const NodeId& id, const std::vector<MaskShape>& shapes,
          const std::map<NodeId, NodeId>& renewed) {
        auto context = find_context(id);
        if(!context || context->m_kind == ContextKind::MASTER) {
          return;
        }
        auto source = m_document->find(get_source(*context, id));
        auto group = source ? source->get_group() : nullptr;
        if(!group || !group->m_mask ||
            group->m_mask->m_shapes.size() != shapes.size()) {
          return;
        }
        auto& source_shapes = group->m_mask->m_shapes;
        auto pairs = std::vector<std::pair<NodeId, NodeId>>();
        for(auto i = std::size_t(0); i != shapes.size(); ++i) {
          pairs.emplace_back(shapes[i].m_id, source_shapes[i].m_id);
          auto layers = get_ids(shapes[i].m_layers);
          auto source_layers = get_ids(source_shapes[i].m_layers);
          if(layers.size() == source_layers.size()) {
            for(auto j = std::size_t(0); j != layers.size(); ++j) {
              pairs.emplace_back(layers[j], source_layers[j]);
            }
          }
        }
        auto sync_map = get_sync_map(*context);
        auto is_mapped =
          sync_map && std::ranges::all_of(pairs, [&] (const auto& pair) {
            auto entry = sync_map->find(pair.first);
            return pair.second.is_nil() || entry != sync_map->end() &&
              entry->second == pair.second;
          });
        if(!sync_map || is_mapped && renewed.empty()) {
          return;
        }
        edit_sync_map(*context, [&] (auto& sync_map) {
          for(auto& entry : renewed) {
            sync_map.erase(entry.first);
          }
          erase_if(sync_map, [&] (const auto& entry) {
            return !m_document->find(entry.first) && std::ranges::any_of(
              pairs, [&] (const auto& pair) {
                return pair.second == entry.second;
              });
          });
          for(auto& pair : pairs) {
            if(!pair.second.is_nil()) {
              sync_map.insert_or_assign(pair.first, pair.second);
            }
          }
        });
      }

      std::vector<NodeId> drop_repeated(
          const ChangeSet& changes, ChangeSet& repeated) {
        auto modified = std::unordered_set<NodeId>();
        for(auto& change : repeated.m_modified) {
          modified.insert(change.m_id);
        }
        auto is_following = [&] (const NodeId& id) {
          for(auto context = find_context(id); context;
              context = find_outer_context(*context)) {
            if(context->m_kind != ContextKind::MASTER &&
                modified.contains(get_source(*context, id))) {
              return true;
            }
          }
          return false;
        };
        auto dropped = std::vector<NodeId>();
        for(auto& id : changes.m_inserted) {
          auto node = m_document->find(id);
          if(node && !node->m_parent.is_nil() &&
              is_following(node->m_parent)) {
            dropped.push_back(id);
          }
        }
        auto restructured = std::vector<NodeId>();
        std::erase_if(repeated.m_modified, [&] (const auto& change) {
          auto is_dropped = is_following(change.m_id);
          if(is_dropped && is_set(change.m_mask, ChangeMask::CHILDREN) &&
              is_in_copied_cell(*m_document, change.m_id)) {
            restructured.push_back(change.m_id);
          }
          return is_dropped;
        });
        auto inserted = std::unordered_set<NodeId>(
          changes.m_inserted.begin(), changes.m_inserted.end());
        for(auto& id : dropped) {
          if(!m_document->find(id)) {
            continue;
          }
          auto kept = std::vector<NodeId>();
          auto pending = std::vector<NodeId>({id});
          while(!pending.empty()) {
            auto current = pending.back();
            pending.pop_back();
            for(auto& child : m_document->get(current).m_children) {
              if(inserted.contains(child)) {
                pending.push_back(child);
              } else {
                kept.push_back(child);
              }
            }
          }
          auto parent = m_document->get(id).m_parent;
          for(auto& child : kept) {
            m_transaction->move(
              child, parent, m_document->get(parent).m_children.size());
          }
          m_transaction->remove(id);
        }
        return restructured;
      }

      void record_structures(const std::vector<NodeId>& ids) {
        m_is_deferring = true;
        for(auto& id : ids) {
          if(auto context = find_context(id);
              context && (context->m_kind == ContextKind::INSTANCE ||
                context->m_kind == ContextKind::COPY)) {
            record_override(*context, id, ChangeMask::CHILDREN);
          }
        }
        m_is_deferring = false;
        write_structures();
        write_sync_maps();
      }

      void unlink_moved_cells(const std::vector<NodeId>& moved) {
        auto is_moved = [&] (const NodeId& id) {
          auto node = m_document->find(id);
          auto original = find_original(id);
          return node && original && original->m_parent != node->m_parent;
        };
        auto unlinked = std::vector<NodeId>();
        for(auto& id : moved) {
          if(!is_moved(id) || is_followed(id) || is_moved_with_source(id)) {
            continue;
          }
          auto is_following = false;
          for(auto context = find_scope(id); context && !is_following;
              context = find_outer_context(*context)) {
            auto source = get_source(*context, id);
            is_following = is_moved(source) || std::ranges::any_of(
              find_shown_mains(*context), [&] (const auto& main) {
                return std::ranges::any_of(
                  get_copies(main, source), is_moved);
              });
          }
          if(!is_following) {
            unlinked.push_back(id);
          }
        }
        auto scopes = std::vector<Context>();
        auto instances = std::vector<std::vector<LocalInstance>>();
        auto ids = std::vector<std::vector<NodeId>>();
        auto indexes = std::unordered_map<NodeId, std::size_t>();
        for(auto& id : unlinked) {
          auto scope = find_scope(id);
          if(!scope) {
            continue;
          }
          auto index =
            indexes.try_emplace(scope->m_root, scopes.size()).first->second;
          if(index == scopes.size()) {
            scopes.push_back(*scope);
            instances.emplace_back();
            ids.emplace_back();
          }
          auto detached = detach(id);
          ids[index].insert(
            ids[index].end(), detached.begin(), detached.end());
          auto instance = find_original_instance(id);
          collect_local_instances(id, instance ?
            get_instance_role(*instance)->m_sync_map : SyncMap(),
            instances[index]);
        }
        for(auto i = std::size_t(0); i != scopes.size(); ++i) {
          unlink(scopes[i], instances[i], ids[i]);
        }
      }

      void conform(const ChangeSet& changes) {
        auto pending = std::vector<NodeId>();
        auto ids = std::vector<NodeId>();
        auto displaced = std::vector<std::pair<NodeId, NodeId>>();
        auto collected = std::unordered_set<NodeId>();
        auto instances = std::vector<NodeId>();
        auto add = [&] (const Node& node) {
          if(node.get_reference()) {
            pending.push_back(node.get_id());
          }
          if(get_instance_role(node) &&
              collected.insert(node.get_id()).second) {
            instances.push_back(node.get_id());
          }
        };
        for(auto& id : changes.m_inserted) {
          if(auto node = m_document->find(id)) {
            ids.push_back(id);
            add(*node);
          }
        }
        for(auto& id : changes.m_moved) {
          if(m_document->find(id)) {
            ids.push_back(id);
            auto original = find_original_instance(id);
            auto instance =
              original ? m_document->find(original->get_id()) : nullptr;
            if(instance && get_instance_role(*instance)) {
              if(collected.insert(instance->get_id()).second) {
                instances.push_back(instance->get_id());
              }
              drop_overrides(instance->get_id(), id);
            }
          }
        }
        for(auto& change : changes.m_modified) {
          auto node = m_document->find(change.m_id);
          if(!node) {
            continue;
          }
          if(is_set(change.m_mask, ChangeMask::ROLES | ChangeMask::CHILDREN)) {
            ids.push_back(change.m_id);
            add(*node);
          }
          auto is_switched = has_switched(*node);
          if(is_switched) {
            append_mapped(*node, ids);
          }
          if((is_switched || is_set(change.m_mask, ChangeMask::CHILDREN)) &&
              is_definition(change.m_id)) {
            auto dependents = get_dependents(find_tree(change.m_id));
            prepare_copies(dependents);
            for(auto& dependent : dependents) {
              for(auto& copy : get_copies(dependent, change.m_id)) {
                auto& node = m_document->get(copy);
                if(node.get_reference()) {
                  pending.push_back(copy);
                } else if(is_switched) {
                  append_mapped(node, ids);
                }
              }
            }
          }
        }
        collect_displaced(instances, displaced);
        for(auto& id : changes.m_components) {
          if(auto component = find_component(id)) {
            for(auto& state : component->m_states) {
              collect_displaced(state.m_tree, state.m_sync_map, displaced);
            }
          }
        }
        std::stable_partition(pending.begin(), pending.end(),
          [&] (const auto& id) { return is_defined(id); });
        auto records = SourceRecords();
        auto expanded = conform_references(pending, ids, records);
        record_sources(*m_document, *m_transaction, records);
        clear_inverses();
        for(auto& entry : displaced) {
          ids.push_back(entry.second);
        }
        conform_sync_maps(ids, expanded, displaced);
        drop_missing(changes);
        clear_inverses();
        remove_dangling(changes);
      }

      bool repair() {
        auto is_conformed = true;
        auto changes = ChangeSet();
        auto unresolved = std::vector<NodeId>();
        m_document->get_nodes().for_each([&] (const Node& node) {
          auto& id = node.get_id();
          if(auto role = get_instance_role(node)) {
            changes.m_inserted.push_back(id);
            is_conformed = is_conformed && !has_displaced(id, role->m_sync_map);
            for(auto& state : role->m_states) {
              is_conformed = is_conformed &&
                !has_displaced(state.m_tree, state.m_sync_map);
            }
          } else if(node.get_reference()) {
            changes.m_inserted.push_back(id);
            auto resolution =
              resolve_reference(m_document->get_nodes(), id);
            if(resolution) {
              is_conformed = is_conformed && is_conforming(node, *resolution);
            } else if(find_scope(id)) {
              unresolved.push_back(id);
            }
          }
        });
        for(auto& entry : m_document->get_resources().m_components) {
          changes.m_components.push_back(entry.first);
          for(auto& state : entry.second.m_states) {
            is_conformed =
              is_conformed && !has_displaced(state.m_tree, state.m_sync_map);
          }
        }
        if(!is_conformed) {
          conform(changes);
        }
        for(auto& id : unresolved) {
          if(m_document->find(id)) {
            edit_sync_map(*find_scope(id), [&] (auto& sync_map) {
              sync_map.erase(id);
            });
            m_transaction->remove(id);
          }
        }
        return !is_conformed || !unresolved.empty();
      }

      std::unordered_map<NodeId, NodeId> find_sources(
          const NodeId& instance, const std::vector<NodeId>& ids) const {
        auto sources = std::unordered_map<NodeId, NodeId>();
        if(auto context = find_context(instance)) {
          for(auto& id : ids) {
            auto source = get_source(*context, id);
            if(!source.is_nil()) {
              sources.emplace(id, source);
            }
          }
        }
        return sources;
      }

      std::unordered_map<NodeId, Names> find_overridden(
          const NodeId& instance, const std::vector<NodeId>& ids) const {
        auto overridden = std::unordered_map<NodeId, Names>();
        if(auto context = find_context(instance)) {
          for(auto& id : ids) {
            auto names = get_overridden(*context, id);
            if(!names.empty()) {
              overridden.emplace(id, std::move(names));
            }
          }
        }
        return overridden;
      }

    private:
      struct MainInstance {
        NodeId m_instance;
        NodeId m_tree;
        ComponentId m_component;
      };
      struct SyncMapEdit {
        Context m_context;
        std::map<NodeId, NodeId> m_entries;
        bool m_is_sourced;
        std::optional<std::vector<NodeId>> m_missing;
      };
      struct Adoption {
        Context m_context;
        NodeId m_group;
        NodeId m_source;
        Point m_shift;
      };
      struct StackedCopy {
        Context m_context;
        NodeId m_id;
        NodeId m_source;
      };
      struct LocalLayer {
        NodeId m_id;
        NodeId m_owner;
        NodeId m_source;
        Names m_overridden;
      };
      struct ReleasedMask {
        Node m_node;
        MaskLayers m_layers;
      };
      struct LocalInstance {
        NodeId m_root;
        std::vector<LocalLayer> m_layers;
      };
      struct InteractionIndex {
        std::unordered_map<InteractionId, std::size_t> m_positions;
        std::unordered_map<NodeId, std::vector<std::size_t>> m_owners;
        std::vector<std::size_t> m_removed;

        std::size_t get_index(std::size_t position) const {
          return position - static_cast<std::size_t>(std::ranges::lower_bound(
            m_removed, position) - m_removed.begin());
        }
      };
      const Document* m_document;
      Transaction* m_transaction;
      bool m_is_placing = false;
      std::shared_ptr<const ComponentTrees> m_trees;
      const std::unordered_map<NodeId, ComponentId>& m_masters;
      const std::unordered_map<NodeId, std::pair<ComponentId, StateId>>&
        m_states;
      std::map<NodeId, Placement> m_placements;
      InstanceIndex m_own_instance_index;
      InstanceIndex* m_instance_index;
      std::shared_ptr<const Instances> m_instances;
      std::unordered_map<NodeId, Inverse> m_inverses;
      std::unordered_map<NodeId, Mirror> m_mirrors;
      std::unordered_set<NodeId> m_mirrored;
      std::shared_ptr<const Arrangement> m_arrangement;
      std::shared_ptr<FormerCells> m_former_cells;
      MirroredLayers m_mirrored_layers;
      std::unordered_map<NodeId, Inverse> m_prepared_inverses;
      std::unordered_map<NodeId, Inverse> m_materialized_inverses;
      std::map<NodeId, SyncMapEdit> m_sync_map_edits;
      std::unordered_set<NodeId> m_stable_contexts;
      std::deque<Event> m_sources;
      const IdMap<const Node*>* m_originals = nullptr;
      std::optional<Baseline> m_baseline;
      FormerLayouts m_former_layouts;
      IdMap<const Node*> m_unchanged;
      std::size_t m_unchanged_count = 0;
      std::optional<InteractionIndex> m_index;
      std::optional<std::vector<MainInstance>> m_mains;
      std::unique_ptr<Counterparts> m_counterparts;
      mutable std::once_flag m_owners_flag;
      mutable std::shared_ptr<const Instances> m_owners;
      std::unordered_map<NodeId, SourceTable> m_known_sources;
      std::unordered_set<NodeId> m_noted_trees;
      std::unordered_map<NodeId, std::vector<NodeId>> m_previous_children;
      std::unordered_set<NodeId> m_adopting;
      std::unordered_set<NodeId> m_removed;
      bool m_is_padding_kept = false;
      bool m_is_following_layouts = false;
      std::unordered_set<NodeId> m_followed_paddings;
      std::unordered_set<NodeId> m_fitted;
      std::unordered_set<NodeId> m_padded;
      std::unordered_set<NodeId> m_adopted_frames;
      std::vector<Adoption> m_adoptions;
      std::vector<StackedCopy> m_stacked_copies;
      std::unordered_map<NodeId, Node> m_previous;
      std::unordered_set<NodeId> m_recloned;
      std::unordered_set<NodeId> m_reshaped;
      std::unordered_map<NodeId, bool> m_arranged_stacks;
      std::unordered_set<NodeId> m_changed_trees;
      std::unordered_set<NodeId> m_kept_places;
      IdSet m_kept_layers;
      std::unordered_map<NodeId, std::unordered_map<NodeId, Names>>
        m_recorded_cells;
      std::optional<Context> m_stored;
      bool m_is_deferring = false;
      const TextMeasurer* m_measurer = nullptr;
      std::map<NodeId, std::pair<Context, std::vector<Structure>>>
        m_structures;
      std::unordered_set<NodeId> m_created;
      std::unordered_set<NodeId> m_wrappers;
      std::unordered_map<
        const Document*, std::unordered_map<NodeId, ShownSource>>
        m_shown_sources;
      std::unordered_map<NodeId, Context> m_created_grids;
      std::unordered_map<NodeId, NodeId> m_pushed;

      NodeId find_removed_source(const NodeId& id) const {
        auto node = m_document->find(id);
        if(m_removed.empty() || !node || node->m_parent.is_nil()) {
          return NodeId();
        }
        for(auto context = find_context(node->m_parent); context;
            context = find_outer_context(*context)) {
          if(auto source = find_mapped_source(*context, id);
              m_removed.contains(source) && !m_document->find(source)) {
            return source;
          }
        }
        return NodeId();
      }

      std::vector<NodeId> detach(const NodeId& id) {
        auto detached = std::vector<NodeId>();
        detach(id, detached);
        return detached;
      }

      void detach(const NodeId& id, std::vector<NodeId>& detached) {
        detached.push_back(id);
        if(m_document->get(id).get_reference()) {
          materialize_reference(*m_document, *m_transaction, id);
        }
        if(get_instance_role(m_document->get(id))) {
          return;
        }
        for(auto& child : std::vector<NodeId>(m_document->get(id).m_children)) {
          detach(child, detached);
        }
      }

      void detach_duplicates(const ChangeSet& changes) {
        auto ids = std::vector<NodeId>();
        for(auto& id : changes.m_moved) {
          if(m_document->find(id)) {
            collect_subtree(*m_document, id, ids);
          }
        }
        ids.insert(
          ids.end(), changes.m_inserted.begin(), changes.m_inserted.end());
        std::erase_if(ids, [&] (const auto& id) {
          auto node = m_document->find(id);
          return !node || !node->get_reference();
        });
        auto inserted =
          std::unordered_set<NodeId>(ids.begin(), ids.end());
        auto copied = std::map<NodeId, std::unordered_set<NodeId>>();
        auto sources = std::unordered_map<NodeId, NodeId>();
        auto found = find_copied_sources(ids);
        auto is_found = true;
        auto looked_up = std::vector<NodeId>();
        for(auto i = std::size_t(0); i != ids.size(); ++i) {
          auto& id = ids[i];
          auto node = m_document->find(id);
          auto reference = node ? node->get_reference() : nullptr;
          auto scope = !reference ? std::nullopt :
            is_found ? found[i].m_scope : find_scope(id);
          if(!scope || scope->m_kind != ContextKind::INSTANCE) {
            continue;
          }
          auto entry = copied.find(scope->m_root);
          if(entry == copied.end()) {
            entry = copied.emplace(
              scope->m_root, std::unordered_set<NodeId>()).first;
            for(auto& mapped : *get_sync_map(*scope)) {
              if(m_document->find(mapped.first) &&
                  !inserted.contains(mapped.first)) {
                entry->second.insert(mapped.second);
              }
            }
          }
          auto source = NodeId();
          if(is_found) {
            source = found[i].m_source;
            looked_up.push_back(id);
          } else {
            source = find_conformed_source(id, sources);
          }
          if(!m_document->find(source)) {
            source = reference->m_source;
          }
          if(entry->second.insert(source).second) {
            continue;
          }
          if(is_found) {
            is_found = false;
            for(auto& looked : looked_up) {
              find_conformed_source(looked, sources);
            }
          }
          auto detached = detach(id);
          edit_sync_map(*scope, [&] (auto& sync_map) {
            for(auto& detached_id : detached) {
              sync_map.erase(detached_id);
            }
          });
        }
        if(!copied.empty()) {
          clear_inverses();
        }
      }

      KnownSources find_known_sources(const Context& context) const {
        auto sync_map = find_written_map(context);
        auto sources = SourceTable(sync_map ? *sync_map : SyncMap());
        auto survey =
          Survey(&context, get_tree(context), sync_map, &sources);
        this->survey(survey, m_document->get(context.m_root), survey.m_tree);
        if(sync_map && survey.m_count != sync_map->size()) {
          for(auto& entry : *sync_map) {
            if(entry.first == context.m_root || !m_document->find(
                entry.first) || !is_ancestor(
                  *m_document, context.m_root, entry.first)) {
              sources.erase(entry.first);
            }
          }
        }
        return KnownSources(
          std::move(sources), survey.m_is_stable, survey.m_is_mirrored);
      }

      const SyncMap* find_written_map(const Context& context) const {
        if(m_sync_map_edits.contains(context.m_root) ||
            m_known_sources.contains(context.m_root)) {
          return nullptr;
        }
        return get_sync_map(context);
      }

      bool is_mirrored(const Context& context) const {
        auto survey = Survey(&context, get_tree(context),
          find_written_map(context), nullptr);
        this->survey(survey, m_document->get(context.m_root), survey.m_tree);
        return survey.m_is_mirrored;
      }

      void survey(
          Survey& survey, const Node& node, const NodeId& source) const {
        static const auto none = std::vector<NodeId>();
        auto source_node = m_document->find(source);
        auto& siblings = source_node ? source_node->m_children : none;
        auto position = siblings.begin();
        for(auto& child : node.m_children) {
          auto mapped = static_cast<const NodeId*>(nullptr);
          if(survey.m_sync_map) {
            if(auto entry = survey.m_sync_map->find(child);
                entry != survey.m_sync_map->end()) {
              mapped = &entry->second;
            }
          }
          auto child_source = NodeId();
          auto is_in_tree = true;
          if(mapped && position != siblings.end() && *position == *mapped) {
            child_source = *mapped;
            ++position;
          } else {
            child_source = get_source(*survey.m_context, child);
            is_in_tree = !child_source.is_nil() &&
              find_tree(child_source) == survey.m_tree;
            if(survey.m_is_mirrored && m_document->find(child_source)) {
              position = std::find(position, siblings.end(), child_source);
              if(position == siblings.end()) {
                survey.m_is_mirrored = false;
              } else {
                ++position;
              }
            }
          }
          if(survey.m_known) {
            if(mapped) {
              ++survey.m_count;
            }
            if(child_source.is_nil()) {
              if(mapped) {
                survey.m_known->erase(child);
              }
              survey.m_is_stable = survey.m_is_stable &&
                !find_inner_context(*survey.m_context, child);
            } else if(!mapped || *mapped != child_source) {
              survey.m_known->set(child, child_source);
            }
          } else if(!survey.m_is_mirrored) {
            return;
          }
          if(auto& layer = m_document->get(child); !layer.m_children.empty()) {
            this->survey(
              survey, layer, is_in_tree ? child_source : NodeId());
          }
        }
      }

      void note_sources(const std::vector<Context>& contexts) {
        auto unknown = std::vector<const Context*>();
        for(auto& context : contexts) {
          if(!m_known_sources.contains(context.m_root)) {
            unknown.push_back(&context);
          }
        }
        auto found = std::vector<KnownSources>(unknown.size());
        std::transform(std::execution::par, unknown.begin(), unknown.end(),
          found.begin(), [&] (const auto& context) {
            return find_known_sources(*context);
          });
        for(auto i = std::size_t(0); i != unknown.size(); ++i) {
          auto& root = unknown[i]->m_root;
          if(m_known_sources.emplace(
              root, std::move(found[i].m_sources)).second &&
              found[i].m_is_stable) {
            m_stable_contexts.insert(root);
            if(found[i].m_is_mirrored) {
              m_mirrored.insert(root);
            }
          }
        }
      }

      void note_children(const NodeId& tree) {
        m_arrangement.reset();
        auto nodes = std::vector<NodeId>();
        collect_subtree(*m_document, tree, nodes);
        for(auto& id : nodes) {
          auto original = find_original(id);
          if(original) {
            m_previous_children.emplace(id, original->m_children);
          } else if(!m_originals->contains(id)) {
            m_previous_children.emplace(id, m_document->get(id).m_children);
          }
        }
      }

      void note_dependents(const NodeId& tree) {
        if(!m_noted_trees.insert(tree).second) {
          return;
        }
        if(m_document->find(tree)) {
          note_children(tree);
        }
        auto dependents = get_dependents(tree);
        note_sources(dependents);
        for(auto& dependent : dependents) {
          if(dependent.m_kind == ContextKind::STATE) {
            note_dependents(dependent.m_root);
          }
        }
      }

      void note_sources(const ChangeSet& changes) {
        for(auto& change : changes.m_modified) {
          if(!is_set(change.m_mask, ChangeMask::CHILDREN)) {
            continue;
          }
          for(auto context = find_context(change.m_id); context;
              context = find_outer_context(*context)) {
            if(context->m_kind == ContextKind::MAIN) {
              note_sources(std::vector{*context});
              note_dependents(get_tree(*context));
              break;
            } else if(context->m_kind == ContextKind::MASTER ||
                context->m_kind == ContextKind::STATE) {
              note_sources(std::vector{*context});
              note_dependents(context->m_root);
              break;
            }
          }
        }
      }

      NodeId find_owner(const NodeId& tree) const {
        std::call_once(m_owners_flag, [&] {
          m_owners = m_instance_index->get(*m_document);
        });
        auto& owners = m_owners->m_owners;
        if(auto owner = owners.find(tree); owner != owners.end()) {
          return owner->second;
        }
        return NodeId();
      }

      const ComponentState* find_copy(const NodeId& tree) const {
        if(auto role = get_nested_role(find_owner(tree))) {
          for(auto& state : role->m_states) {
            if(state.m_tree == tree) {
              return &state;
            }
          }
        }
        return nullptr;
      }

      NodeId get_state_tree(
          const ComponentId& component, const StateId& state) const {
        auto role = ComponentInstance();
        role.m_component = component;
        role.m_state = state;
        return get_source_tree(*m_document, role);
      }

      bool has_state(const Component& component, const StateId& state) const {
        return state.is_nil() || state == component.m_default_state ||
          std::any_of(component.m_states.begin(), component.m_states.end(),
            [&] (const auto& candidate) { return candidate.m_id == state; });
      }

      bool is_definition(const NodeId& id) const {
        auto tree = find_tree(id);
        return m_masters.contains(tree) || m_states.contains(tree);
      }

      bool is_defined(const NodeId& id) const {
        auto tree = find_tree(id);
        while(!tree.is_nil() && !m_document->is_on_canvas(tree)) {
          if(is_definition(tree)) {
            return true;
          }
          tree = find_tree(find_owner(tree));
        }
        return false;
      }

      std::optional<Context> find_scope(const NodeId& id) const {
        auto node = m_document->find(id);
        if(!node || node->m_parent.is_nil()) {
          return std::nullopt;
        }
        auto scope = find_context(node->m_parent);
        if(scope && scope->m_kind == ContextKind::MASTER) {
          return std::nullopt;
        }
        return scope;
      }

      bool is_followed(const NodeId& id) const {
        for(auto context = find_scope(id); context;
            context = find_outer_context(*context)) {
          if(context->m_kind == ContextKind::MAIN) {
            return true;
          }
        }
        return false;
      }

      bool is_conforming(const Node& reference,
          const ResolvedReference& resolution) const {
        auto& source = m_document->get(resolution.m_source);
        auto group = source.get_group();
        return !is_defined(reference.get_id()) &&
          (!group || !group->m_component_instance && !group->m_mask) &&
          (reference.get_reference()->m_has_children ||
            m_document->get(resolution.m_child_source).m_children.empty());
      }

      bool has_displaced(const NodeId& root,
          const SyncMap& sync_map) const {
        auto displaced = std::vector<std::pair<NodeId, NodeId>>();
        collect_displaced(root, sync_map, displaced);
        return !displaced.empty();
      }

      void collect_displaced(const NodeId& root,
          const SyncMap& sync_map,
          std::vector<std::pair<NodeId, NodeId>>& displaced) const {
        for(auto& entry : sync_map) {
          if(auto scope = find_scope(entry.first);
              scope && scope->m_root != root) {
            displaced.emplace_back(root, entry.first);
          }
        }
      }

      void collect_displaced(const std::vector<NodeId>& instances,
          std::vector<std::pair<NodeId, NodeId>>& displaced) const {
        auto found =
          std::vector<std::vector<std::pair<NodeId, NodeId>>>(instances.size());
        std::transform(std::execution::par, instances.begin(),
          instances.end(), found.begin(), [&] (const auto& id) {
            auto entries = std::vector<std::pair<NodeId, NodeId>>();
            auto& role = *get_instance_role(m_document->get(id));
            collect_displaced(id, role.m_sync_map, entries);
            for(auto& state : role.m_states) {
              collect_displaced(state.m_tree, state.m_sync_map, entries);
            }
            return entries;
          });
        for(auto& entries : found) {
          displaced.insert(displaced.end(), entries.begin(), entries.end());
        }
      }

      void drop_overrides(const NodeId& instance, const NodeId& id) {
        auto nodes = std::vector<NodeId>();
        collect_subtree(*m_document, id, nodes);
        for(auto context = find_context(instance);
            context && !is_ancestor(*m_document, context->m_root, id);
            context = find_outer_context(*context)) {
          auto overrides = get_overrides(*context);
          if(overrides && std::any_of(nodes.begin(), nodes.end(),
              [&] (const auto& node) {
                return overrides->m_properties.contains(node);
              })) {
            edit_overrides(*context, [&] (auto& overrides) {
              for(auto& node : nodes) {
                overrides.m_properties.erase(node);
              }
            }, true);
          }
        }
      }

      bool conform_reference(const NodeId& id, std::vector<NodeId>& ids,
          SourceRecords& records) {
        auto node = m_document->find(id);
        if(!node || !node->get_reference()) {
          return false;
        }
        auto tree =
          Tree(find_tree(id), find_owner(find_tree(id)), is_defined(id));
        if(!tree.m_is_defined) {
          auto unexpanded = std::vector<NodeId>();
          find_unexpanded(id, unexpanded);
          expand_references(
            *m_document, *m_transaction, id, tree, unexpanded, records);
          return true;
        }
        expand_references(*m_document, *m_transaction, id, tree, {id}, records);
        auto nodes = std::vector<NodeId>();
        collect_subtree(*m_document, id, nodes);
        ids.insert(ids.end(), nodes.begin(), nodes.end());
        return false;
      }

      void find_unexpanded(
          const NodeId& id, std::vector<NodeId>& unexpanded) const {
        auto node = m_document->find(id);
        auto reference = node ? node->get_reference() : nullptr;
        if(!reference) {
          return;
        }
        auto resolution = resolve_reference(m_document->get_nodes(), id);
        if(!resolution) {
          return;
        }
        auto group = m_document->get(resolution->m_source).get_group();
        if(group && (group->m_component_instance || group->m_mask) ||
            !reference->m_has_children && !m_document->get(
              resolution->m_child_source).m_children.empty()) {
          unexpanded.push_back(id);
          return;
        }
        auto& children = node->m_children;
        if(children.size() < PARALLEL_LOOKUPS) {
          for(auto& child : children) {
            find_unexpanded(child, unexpanded);
          }
          return;
        }
        auto found = std::vector<std::vector<NodeId>>(
          (children.size() + CONFORMED_CHUNK - 1) / CONFORMED_CHUNK);
        std::for_each(std::execution::par, found.begin(), found.end(),
          [&] (auto& ids) {
            auto start =
              static_cast<std::size_t>(&ids - found.data()) * CONFORMED_CHUNK;
            for(auto& child : std::span(children).subspan(start,
                std::min(CONFORMED_CHUNK, children.size() - start))) {
              find_unexpanded(child, ids);
            }
          });
        for(auto& ids : found) {
          unexpanded.insert(unexpanded.end(), ids.begin(), ids.end());
        }
      }

      bool is_expanded(const NodeId& id) const {
        auto unexpanded = std::vector<NodeId>();
        find_unexpanded(id, unexpanded);
        return unexpanded.empty();
      }

      void check_expanded(std::span<const NodeId> references,
          std::unordered_map<NodeId, ExpandedReference>& expanded) const {
        auto entries =
          std::vector<std::pair<const NodeId, ExpandedReference>*>();
        for(auto& id : references) {
          if(auto& entry = *expanded.find(id); entry.second.m_is_expanded) {
            entries.push_back(&entry);
          }
        }
        std::ranges::sort(entries);
        auto duplicates = std::ranges::unique(entries);
        entries.erase(duplicates.begin(), duplicates.end());
        std::for_each(std::execution::par, entries.begin(), entries.end(),
          [&] (auto& entry) {
            entry->second.m_is_expanded = is_expanded(entry->first);
          });
      }

      std::vector<NodeId> conform_references(
          const std::vector<NodeId>& references, std::vector<NodeId>& ids,
          SourceRecords& records) {
        auto expanded = std::unordered_map<NodeId, ExpandedReference>();
        for(auto& id : references) {
          expanded.emplace(id, ExpandedReference(false, false));
        }
        std::for_each(std::execution::par, expanded.begin(), expanded.end(),
          [&] (auto& entry) {
            auto& [id, reference] = entry;
            reference.m_is_expanded = !is_defined(id) && is_expanded(id);
          });
        auto listed = std::vector<NodeId>();
        auto count = m_document->get_modification_count();
        auto checked = references.size();
        auto batch = PARALLEL_REFERENCES;
        for(auto i = std::size_t(0); i != references.size(); ++i) {
          auto& id = references[i];
          auto& reference = expanded.at(id);
          auto is_changed = m_document->get_modification_count() != count;
          if(reference.m_is_expanded && (is_changed || i >= checked)) {
            batch = is_changed ? PARALLEL_REFERENCES : 2 * batch;
            count = m_document->get_modification_count();
            checked = std::min(i + batch, references.size());
            check_expanded(
              std::span(references).subspan(i, checked - i), expanded);
          }
          if((reference.m_is_expanded || conform_reference(id, ids, records)) &&
              !std::exchange(reference.m_is_listed, true)) {
            listed.push_back(id);
          }
        }
        return listed;
      }

      bool has_switched(const Node& node) {
        auto role = get_instance_role(node);
        auto original = role ? find_original(node.get_id()) : nullptr;
        auto previous = original ? get_instance_role(*original) : nullptr;
        return previous && (previous->m_state != role->m_state ||
          previous->m_component != role->m_component);
      }

      bool has_stored_state(const NodeId& id, const StateId& state) const {
        auto role = get_instance_role(m_document->get(id));
        auto component = find_component(role->m_component);
        if(!component) {
          return false;
        }
        auto target = state.is_nil() ? component->m_default_state : state;
        return std::ranges::any_of(role->m_states, [&] (const auto& stored) {
          return stored.m_id == target && m_document->find(stored.m_tree);
        });
      }

      bool shows_other_state(
          const NodeId& id, const ComponentInstance& instance) const {
        auto node = m_document->find(id);
        auto role = node ? get_instance_role(*node) : nullptr;
        return role && role->m_component == instance.m_component &&
          get_source_tree(*m_document, *role) !=
            get_source_tree(*m_document, instance);
      }

      std::optional<Context> find_main_context(const NodeId& id) const {
        auto context = find_context(id);
        for(auto depth = 0; depth != MAXIMUM_DEPTH && context &&
            context->m_kind == ContextKind::INSTANCE; ++depth) {
          context = find_context(m_document->get(context->m_root).m_parent);
        }
        if(context && context->m_kind == ContextKind::MAIN) {
          return context;
        }
        return std::nullopt;
      }

      void follow_states(const ChangeSet& changes) {
        for(auto& change : changes.m_modified) {
          auto node = m_document->find(change.m_id);
          if(!node || !is_set(change.m_mask, ChangeMask::ROLES) ||
              !has_switched(*node)) {
            continue;
          }
          auto role = *get_instance_role(*node);
          auto context = find_main_context(node->m_parent);
          if(context) {
            auto source = get_source(*context, change.m_id);
            if(shows_other_state(source, role)) {
              auto is_stored = has_stored_state(source, role.m_state);
              show_state(source, role);
              if(is_stored) {
                follow_instance_state(
                  *m_document, *m_transaction, change.m_id, source);
              }
            }
          } else if(is_definition(find_tree(change.m_id))) {
            show_state(change.m_id, role);
          }
        }
      }

      void show_state(const NodeId& id, const ComponentInstance& shown) {
        auto nodes = std::vector<NodeId>({id});
        auto canonicals = std::vector<NodeId>({NodeId()});
        for(auto i = std::size_t(0); i != nodes.size(); ++i) {
          auto node = nodes[i];
          for(auto& dependent : get_dependents(find_tree(node))) {
            for(auto& copy : get_copies(dependent, node)) {
              if(shows_other_state(copy, shown) && !contains(nodes, copy) &&
                  !contains(get_overridden(dependent, copy), "stateId")) {
                nodes.push_back(copy);
                canonicals.push_back(node);
              }
            }
          }
        }
        for(auto i = std::size_t(0); i != nodes.size(); ++i) {
          auto& node = nodes[i];
          if(!shows_other_state(node, shown)) {
            continue;
          }
          if(canonicals[i].is_nil()) {
            SetInstanceStateCommand(std::vector{node}, shown.m_state).apply(
              *m_document, *m_transaction);
          } else {
            follow_instance_state(
              *m_document, *m_transaction, node, canonicals[i]);
          }
          if(is_definition(find_tree(node))) {
            materialize_references(
              *m_document, *m_transaction, m_document->get(node).m_children);
          }
        }
        m_instances = nullptr;
        clear_inverses();
        for(auto& node : nodes) {
          if(is_definition(find_tree(node))) {
            auto layers = std::vector<NodeId>();
            collect_subtree(*m_document, node, layers);
            for(auto& layer : layers) {
              m_sources.push_back(Event(layer, PROPERTY_CHANGES));
            }
          }
        }
      }

      void append_mapped(const Node& node, std::vector<NodeId>& ids) const {
        if(auto role = get_instance_role(node)) {
          for(auto& entry : role->m_sync_map) {
            if(m_document->find(entry.first)) {
              ids.push_back(entry.first);
            }
          }
        }
      }

      void remove_dangling(const ChangeSet& changes) {
        auto removed = std::unordered_set<NodeId>();
        for(auto& id : changes.m_removed) {
          if(!m_document->find(id)) {
            removed.insert(id);
          }
        }
        if(removed.empty()) {
          return;
        }
        auto dangling =
          m_document->get_nodes().find_if([&] (const auto& node) {
            auto reference = node.get_reference();
            return reference && removed.contains(reference->m_source);
          });
        for(auto& id : dangling) {
          if(m_document->find(id)) {
            m_transaction->remove(id);
          }
        }
      }

      void drop_missing(const ChangeSet& changes) {
        auto contexts = std::map<NodeId, Context>();
        for(auto& change : changes.m_modified) {
          if(!is_set(change.m_mask, ChangeMask::CHILDREN)) {
            continue;
          }
          if(auto context = find_context(change.m_id)) {
            contexts.emplace(context->m_root, *context);
          }
        }
        auto incomplete = std::vector<Context>();
        for(auto& context : contexts) {
          incomplete.push_back(context.second);
        }
        auto is_complete = [&] (const auto& context) {
          auto sync_map = get_sync_map(context);
          return !sync_map || std::all_of(sync_map->begin(), sync_map->end(),
            [&] (const auto& entry) {
              return m_document->find(entry.first);
            });
        };
        incomplete.erase(std::remove_if(std::execution::par,
          incomplete.begin(), incomplete.end(), is_complete),
          incomplete.end());
        for(auto& context : incomplete) {
          auto sync_map = get_sync_map(context);
          auto masks = find_mask_ids(*m_document, context.m_root);
          auto is_missing = [&] (const auto& entry) {
            return !m_document->find(entry.first) &&
              !masks.contains(entry.first);
          };
          if(std::any_of(sync_map->begin(), sync_map->end(), is_missing)) {
            edit_sync_map(context, [&] (auto& sync_map) {
              erase_if(sync_map, is_missing);
            });
          }
        }
      }

      void conform_sync_maps(const std::vector<NodeId>& ids,
          const std::vector<NodeId>& expanded,
          const std::vector<std::pair<NodeId, NodeId>>& displaced) {
        struct Entries {
          Context m_context;
          std::vector<std::pair<NodeId, NodeId>> m_sources;
          std::unordered_set<NodeId> m_removed;
        };
        auto contexts = std::map<NodeId, Entries>();
        auto find_entries = [&] (const Context& context) -> auto& {
          return contexts.try_emplace(
            context.m_root, Entries(context, {}, {})).first->second;
        };
        auto references = std::unordered_map<NodeId, Reference>();
        for(auto& entry : displaced) {
          if(auto context = find_context(entry.first)) {
            find_entries(*context).m_removed.insert(entry.second);
          }
        }
        m_counterparts = std::make_unique<Counterparts>();
        auto nodes = find_unconformed_nodes(ids, expanded);
        m_counterparts.reset();
        for(auto& node : nodes) {
          auto& id = node.m_id;
          for(auto& outer : node.m_outers) {
            find_entries(outer).m_removed.insert(id);
          }
          auto& source = node.m_source;
          if(node.m_is_found) {
            find_entries(node.m_scope).m_sources.emplace_back(id, source);
            auto reference = m_document->get(id).get_reference();
            if(reference && reference->m_source != source) {
              auto payload = *reference;
              payload.m_source = source;
              references.insert_or_assign(id, std::move(payload));
            }
          }
        }
        for(auto& reference : references) {
          m_transaction->replace_payload(reference.first, reference.second);
        }
        auto changed = std::vector<const Entries*>();
        for(auto& context : contexts) {
          changed.push_back(&context.second);
        }
        auto is_conformed = [&] (const auto& entries) {
          auto sync_map = get_sync_map(entries->m_context);
          return !sync_map || std::ranges::all_of(entries->m_sources,
            [&] (const auto& source) {
              auto entry = sync_map->find(source.first);
              return entry != sync_map->end() &&
                entry->second == source.second;
            }) && std::ranges::none_of(entries->m_removed,
              [&] (const auto& id) { return sync_map->contains(id); });
        };
        changed.erase(std::remove_if(std::execution::par, changed.begin(),
          changed.end(), is_conformed), changed.end());
        for(auto& entries : changed) {
          edit_sync_map(entries->m_context, [&] (auto& sync_map) {
            for(auto& source : entries->m_sources) {
              sync_map.insert_or_assign(source.first, source.second);
            }
            for(auto& id : entries->m_removed) {
              sync_map.erase(id);
            }
          });
        }
        changed.erase(std::remove_if(std::execution::par, changed.begin(),
          changed.end(), [&] (const auto& entries) {
            return
              find_duplicates(entries->m_context, entries->m_sources).empty();
          }), changed.end());
        for(auto& entries : changed) {
          detach_duplicates(entries->m_context, entries->m_sources);
        }
      }

      std::unordered_map<NodeId, std::vector<NodeId>> find_duplicates(
          const Context& context,
          const std::vector<std::pair<NodeId, NodeId>>& recorded) const {
        auto layers = std::unordered_map<NodeId, std::vector<NodeId>>();
        auto sync_map = get_sync_map(context);
        if(!sync_map || recorded.empty() ||
            context.m_kind != ContextKind::INSTANCE &&
            context.m_kind != ContextKind::COPY) {
          return layers;
        }
        for(auto& entry : recorded) {
          layers.try_emplace(entry.second);
        }
        for(auto& entry : *sync_map) {
          if(auto layer = layers.find(entry.second);
              layer != layers.end() && m_document->find(entry.first)) {
            layer->second.push_back(entry.first);
          }
        }
        std::erase_if(layers, [] (const auto& entry) {
          return entry.second.size() < 2;
        });
        return layers;
      }

      void detach_duplicates(const Context& context,
          const std::vector<std::pair<NodeId, NodeId>>& recorded) {
        auto layers = find_duplicates(context, recorded);
        auto added = std::unordered_set<NodeId>();
        if(auto overrides = get_overrides(context)) {
          added.insert(overrides->m_added.begin(), overrides->m_added.end());
        }
        auto is_added = [&] (const NodeId& id) {
          for(auto node = m_document->find(id);
              node && node->get_id() != context.m_root;
              node = m_document->find(node->m_parent)) {
            if(added.contains(node->get_id())) {
              return true;
            }
          }
          return false;
        };
        auto detached = std::vector<NodeId>();
        for(auto& entry : recorded) {
          auto layer = layers.find(entry.second);
          if(layer == layers.end()) {
            continue;
          }
          auto& copies = layer->second;
          auto kept = std::ranges::find_if_not(copies, is_added);
          if(kept == copies.end()) {
            kept = copies.begin();
          }
          for(auto i = copies.begin(); i != copies.end(); ++i) {
            if(i != kept) {
              detach(*i, detached);
            }
          }
          layers.erase(layer);
        }
        edit_sync_map(context, [&] (auto& sync_map) {
          for(auto& id : detached) {
            sync_map.erase(id);
          }
        });
      }

      std::vector<CopiedSource> find_copied_sources(
          const std::vector<NodeId>& ids) const {
        auto found = std::vector<CopiedSource>(ids.size());
        auto starts = std::vector<std::size_t>();
        for(auto i = std::size_t(0); i < ids.size(); i += CONFORMED_CHUNK) {
          starts.push_back(i);
        }
        std::for_each(std::execution::par, starts.begin(), starts.end(),
          [&] (auto start) {
            auto sources = std::unordered_map<NodeId, NodeId>();
            auto end = std::min(start + CONFORMED_CHUNK, ids.size());
            for(auto i = start; i != end; ++i) {
              found[i].m_scope = find_scope(ids[i]);
              if(found[i].m_scope) {
                found[i].m_source = find_conformed_source(ids[i], sources);
              }
            }
          });
        return found;
      }

      std::vector<ConformedNode> find_unconformed_nodes(
          const std::vector<NodeId>& ids,
          const std::vector<NodeId>& expanded) const {
        struct Job {
          const NodeId* m_first;
          std::size_t m_count;
          bool m_is_expanded;
          std::vector<ConformedNode> m_nodes;
        };
        auto jobs = std::vector<Job>();
        auto add = [&] (const std::vector<NodeId>& nodes, bool is_expanded) {
          for(auto i = std::size_t(0); i < nodes.size();
              i += CONFORMED_CHUNK) {
            jobs.push_back(Job(nodes.data() + i,
              std::min(CONFORMED_CHUNK, nodes.size() - i), is_expanded, {}));
          }
        };
        add(ids, false);
        add(expanded, false);
        for(auto& id : expanded) {
          if(auto node = m_document->find(id)) {
            add(node->m_children, true);
          }
        }
        std::for_each(std::execution::par, jobs.begin(), jobs.end(),
          [&] (auto& job) {
            auto sources = std::unordered_map<NodeId, NodeId>();
            auto scope = ConformedScope();
            for(auto i = std::size_t(0); i != job.m_count; ++i) {
              auto node = m_document->find(job.m_first[i]);
              if(!node) {
                continue;
              }
              if(i == 0 || node->m_parent != scope.m_parent) {
                scope = find_conformed_scope(*node, sources);
              }
              check_conformed(
                *node, scope, job.m_is_expanded, sources, job.m_nodes);
            }
          });
        auto found = std::vector<ConformedNode>();
        for(auto& job : jobs) {
          std::ranges::move(job.m_nodes, std::back_inserter(found));
        }
        return found;
      }

      ConformedScope find_conformed_scope(const Node& node,
          std::unordered_map<NodeId, NodeId>& sources) const {
        auto scope = ConformedScope();
        scope.m_parent = node.m_parent;
        scope.m_context = find_scope(node.get_id());
        if(!scope.m_context) {
          return scope;
        }
        scope.m_sync_map = get_sync_map(*scope.m_context);
        for(auto outer = find_outer_context(*scope.m_context);
            outer && outer->m_kind != ContextKind::MASTER;
            outer = find_outer_context(*outer)) {
          if(auto sync_map = get_sync_map(*outer)) {
            scope.m_outers.emplace_back(*outer, sync_map);
          }
        }
        scope.m_tree = get_tree(*scope.m_context);
        scope.m_is_plain = scope.m_sync_map && !scope.m_tree.is_nil() &&
          m_sync_map_edits.empty() && m_known_sources.empty() &&
          scope.m_context->m_kind != ContextKind::COPY &&
          find_conformed_source(scope.m_context->m_root, sources).is_nil();
        return scope;
      }

      void check_conformed(const Node& node, const ConformedScope& scope,
          bool is_expanded, std::unordered_map<NodeId, NodeId>& sources,
          std::vector<ConformedNode>& nodes) const {
        auto& id = node.get_id();
        if(scope.m_context) {
          auto outers = std::vector<Context>();
          for(auto& [outer, sync_map] : scope.m_outers) {
            if(sync_map->contains(id)) {
              outers.push_back(outer);
            }
          }
          auto mapped = NodeId();
          if(scope.m_sync_map) {
            if(auto entry = scope.m_sync_map->find(id);
                entry != scope.m_sync_map->end()) {
              mapped = entry->second;
            }
          }
          auto source = scope.m_is_plain && !mapped.is_nil() &&
            find_tree(mapped) == scope.m_tree ? mapped :
              find_conformed_source(*scope.m_context, id, sources);
          auto reference = node.get_reference();
          auto is_found = m_document->find(source) != nullptr;
          if(!outers.empty() || is_found &&
              (scope.m_sync_map && mapped != source ||
                reference && reference->m_source != source)) {
            nodes.push_back(ConformedNode(
              id, *scope.m_context, std::move(outers), source, is_found));
          }
        }
        if(is_expanded && !node.m_children.empty()) {
          auto inner = std::optional<ConformedScope>();
          if(get_instance_role(node) || node.m_parent.is_nil()) {
            inner = find_conformed_scope(
              m_document->get(node.m_children.front()), sources);
          }
          for(auto& child : node.m_children) {
            check_conformed(m_document->get(child), inner ? *inner : scope,
              true, sources, nodes);
          }
        }
      }

      NodeId find_conformed_source(const NodeId& id,
          std::unordered_map<NodeId, NodeId>& sources) const {
        if(auto source = sources.find(id); source != sources.end()) {
          return source->second;
        }
        auto scope = find_scope(id);
        if(!scope) {
          return NodeId();
        }
        auto source = find_conformed_source(*scope, id, sources);
        sources.emplace(id, source);
        return source;
      }

      NodeId find_conformed_source(const Context& scope, const NodeId& id,
          std::unordered_map<NodeId, NodeId>& sources) const {
        if(scope.m_kind == ContextKind::COPY) {
          auto source = find_mapped_source(scope, id);
          if(m_document->find(source)) {
            return source;
          }
        } else if(auto owner =
            find_conformed_source(scope.m_root, sources); !owner.is_nil()) {
          auto source = mirrors_instance(scope.m_root, owner) ?
            find_owned_source(scope, owner, id) : NodeId();
          if(source.is_nil()) {
            source = find_copied_source(scope, id);
          }
          if(!source.is_nil()) {
            return source;
          }
        }
        return get_source(scope, id);
      }

      NodeId find_owned_source(const Context& scope, const NodeId& owner,
          const NodeId& id) const {
        auto tree = find_tree(owner);
        for(auto context = std::optional(scope); context;
            context = find_outer_context(*context)) {
          if(get_tree(*context) == tree) {
            auto source = get_source(*context, id);
            if(m_document->find(source) &&
                is_ancestor(*m_document, owner, source)) {
              return source;
            }
          }
        }
        auto source = get_source(scope, id);
        auto context = find_context(owner);
        if(source.is_nil() || !context) {
          return NodeId();
        }
        for(auto& entry : get_nested_role(owner)->m_sync_map) {
          if(m_document->find(entry.first) &&
              get_source(*context, entry.first) == source) {
            return entry.first;
          }
        }
        return NodeId();
      }

      NodeId find_copied_source(
          const Context& scope, const NodeId& id) const {
        if(scope.m_kind != ContextKind::INSTANCE) {
          return NodeId();
        }
        auto component = find_component(scope.m_component);
        if(!component) {
          return NodeId();
        }
        auto normalize = [&] (const StateId& state) {
          return state.is_nil() ? component->m_default_state : state;
        };
        auto found = NodeId();
        for(auto outer = find_outer_context(scope);
            outer && outer->m_kind != ContextKind::MASTER;
            outer = find_outer_context(*outer)) {
          auto role = get_nested_role(get_source(*outer, scope.m_root));
          if(!role || role->m_component != scope.m_component) {
            continue;
          }
          for(auto& state : role->m_states) {
            if(normalize(state.m_id) != normalize(scope.m_state)) {
              continue;
            }
            auto source = get_source(scope, id);
            for(auto& entry : state.m_sync_map) {
              if(entry.second == source && m_document->find(entry.first)) {
                found = entry.first;
              }
            }
          }
        }
        return found;
      }

      bool mirrors_instance(
          const NodeId& instance, const NodeId& owner) const {
        auto role = get_nested_role(instance);
        auto source = get_nested_role(owner);
        return role && source && role->m_component == source->m_component &&
          get_source_tree(*m_document, *role) ==
            get_source_tree(*m_document, *source);
      }

      const Node* find_original_instance(const NodeId& id) {
        auto find = [&] (const NodeId& id) {
          if(auto original = find_original(id)) {
            return original;
          }
          return m_document->find(id);
        };
        auto node = find(id);
        for(auto depth = 0; node && depth != MAXIMUM_DEPTH; ++depth) {
          node = find(node->m_parent);
          if(node && get_instance_role(*node)) {
            return node;
          }
        }
        return nullptr;
      }

      void keep_sources(const ChangeSet& changes) {
        auto ids = std::vector<NodeId>();
        for(auto& id : changes.m_moved) {
          auto instance = find_original_instance(id);
          if(m_document->find(id) && is_followed(id) && instance &&
              instance->get_id() !=
              find_instance(*m_document, m_document->get(id).m_parent)) {
            collect_subtree(*m_document, id, ids);
          }
        }
        for(auto& change : changes.m_modified) {
          if(!is_set(change.m_mask, ChangeMask::ROLES)) {
            continue;
          }
          auto node = m_document->find(change.m_id);
          auto original = find_original(change.m_id);
          if(node && original && !get_instance_role(*node) &&
              get_instance_role(*original) && is_followed(change.m_id)) {
            collect_subtree(*m_document, change.m_id, ids);
          }
        }
        for(auto& id : ids) {
          auto instance = find_original_instance(id);
          if(!instance) {
            continue;
          }
          auto& sync_map = get_instance_role(*instance)->m_sync_map;
          if(auto entry = sync_map.find(id); entry != sync_map.end() &&
              m_document->find(entry->second)) {
            keep_source(id, entry->second);
          }
        }
      }

      bool is_moved_with_source(const NodeId& id) const {
        auto context = find_context(id);
        auto source = context ? get_source(*context, id) : NodeId();
        auto node = source.is_nil() ? nullptr : m_document->find(source);
        return node && !node->m_parent.is_nil() && node->m_parent ==
          get_source(*context, m_document->get(id).m_parent);
      }

      void unlink_moved(const ChangeSet& changes) {
        for(auto& id : changes.m_moved) {
          auto node = m_document->find(id);
          auto original = find_original(id);
          if(!node || !original || original->m_parent == node->m_parent) {
            continue;
          } else if(is_moved_out(id)) {
            release(id);
            continue;
          } else if(is_followed(id) || is_moved_with_source(id)) {
            continue;
          }
          auto instance = find_original_instance(id);
          unlink(id, instance ? get_instance_role(*instance)->m_sync_map :
            SyncMap());
        }
        for(auto& change : changes.m_modified) {
          if(!is_set(change.m_mask, ChangeMask::ROLES)) {
            continue;
          }
          auto node = m_document->find(change.m_id);
          auto original = find_original(change.m_id);
          if(node && original && !get_instance_role(*node) &&
              get_instance_role(*original) && !is_followed(change.m_id)) {
            unlink(change.m_id, SyncMap());
          }
        }
      }

      bool is_converted(const NodeId& id) const {
        auto node = m_document->find(id);
        auto shape = node ? node->get_shape() : nullptr;
        if(!shape || !std::holds_alternative<PathShape>(shape->m_geometry)) {
          return false;
        }
        auto scope = find_scope(id);
        auto source = scope ? find_rendered_node(
          *m_document, get_source(*scope, id)) : nullptr;
        if(!source) {
          return false;
        }
        auto source_shape = source->get_shape();
        return source->get_text() || source_shape &&
          !std::holds_alternative<PathShape>(source_shape->m_geometry);
      }

      std::vector<NodeId> unlink_converted(const ChangeSet& changes) {
        auto parents = std::vector<NodeId>();
        for(auto& id : find_converted(changes)) {
          unlink(id, SyncMap());
          parents.push_back(m_document->get(id).m_parent);
        }
        return parents;
      }

      bool is_moved_out(const NodeId& id) {
        if((find_scope(id) || !m_document->is_on_canvas(find_tree(id))) &&
            !is_followed(id)) {
          return false;
        }
        auto instance = find_original_instance(id);
        if(!instance) {
          return false;
        }
        auto outermost = instance->get_id();
        while(auto outer = find_original_instance(outermost)) {
          outermost = outer->get_id();
        }
        return !is_ancestor(*m_document, outermost, id);
      }

      void release(const NodeId& id) {
        auto sources =
          get_instance_role(*find_original_instance(id))->m_sync_map;
        detach(id);
        make_local(id, sources);
        auto scope = find_scope(id);
        auto copy = scope ? get_source(*scope, id) : NodeId();
        if(!m_document->find(copy)) {
          return;
        }
        auto copied = SyncMap();
        for(auto& entry : get_sources(*scope, id)) {
          if(auto source = sources.find(entry.first);
              source != sources.end()) {
            copied.emplace(entry.second, source->second);
          }
        }
        make_local(copy, copied);
      }

      void make_local(const NodeId& id, const SyncMap& sources) {
        for(auto& instance : collect_local_instances(id, sources)) {
          make_local(instance);
        }
        clear_inverses();
      }

      void unlink(const NodeId& id, const SyncMap& sources) {
        if(auto scope = find_scope(id)) {
          auto ids = detach(id);
          unlink(*scope, collect_local_instances(id, sources), ids);
        }
      }

      void unlink(const Context& scope,
          const std::vector<LocalInstance>& instances,
          const std::vector<NodeId>& ids) {
        write_sync_map(scope.m_root);
        auto sync_map = get_sync_map(scope);
        auto is_mapped = sync_map && std::ranges::any_of(ids,
          [&] (const auto& id) { return sync_map->contains(id); });
        edit_sync_map(scope, [&] (auto& sync_map) {
          for(auto& id : ids) {
            sync_map.erase(id);
          }
        }, is_mapped);
        auto holder = find_scope(ids.front());
        for(auto context = std::optional(scope); context;
            context = find_outer_context(*context)) {
          if(auto known = m_known_sources.find(context->m_root);
              known != m_known_sources.end()) {
            for(auto& id : ids) {
              known->second.erase(id);
            }
          }
          auto overrides = get_overrides(*context);
          if(!overrides || holder && context->m_root == holder->m_root ||
              std::ranges::none_of(ids, [&] (const auto& id) {
                return overrides->m_properties.contains(id);
              })) {
            continue;
          }
          edit_overrides(*context, [&] (auto& overrides) {
            for(auto& id : ids) {
              overrides.m_properties.erase(id);
            }
          }, true);
        }
        for(auto& instance : instances) {
          make_local(instance);
        }
        clear_inverses();
      }

      std::vector<LocalInstance> collect_local_instances(const NodeId& id,
          const SyncMap& sources) const {
        auto instances = std::vector<LocalInstance>();
        collect_local_instances(id, sources, instances);
        return instances;
      }

      void collect_local_instances(const NodeId& id,
          const SyncMap& sources,
          std::vector<LocalInstance>& instances) const {
        auto& node = m_document->get(id);
        if(!get_instance_role(node)) {
          for(auto& child : node.m_children) {
            collect_local_instances(child, sources, instances);
          }
          return;
        }
        auto context = *find_context(id);
        auto source = NodeId();
        if(auto entry = sources.find(id); entry != sources.end()) {
          source = entry->second;
        }
        auto instance = LocalInstance(id, std::vector<LocalLayer>());
        auto nodes = std::vector<NodeId>();
        collect_subtree(*m_document, id, nodes);
        for(auto& layer : nodes) {
          auto overridden = get_overridden(context, layer);
          if(layer == id && m_document->find(source)) {
            inherit_overridden_from(source, get_tree(context), 0, overridden);
          } else if(layer != id && !is_nested(context)) {
            auto found = DirectSources();
            inherit_overridden(
              layer, get_tree(context), 0, overridden, found);
          }
          auto local_source = get_source(context, layer);
          if(m_document->find(local_source) &&
              find_tree(local_source) != get_tree(context)) {
            local_source = NodeId();
          }
          instance.m_layers.push_back(LocalLayer(layer,
            find_instance(*m_document, m_document->get(layer).m_parent),
            local_source, std::move(overridden)));
        }
        instances.push_back(std::move(instance));
      }

      void make_local(const LocalInstance& instance) {
        auto context = find_context(instance.m_root);
        if(!context) {
          return;
        }
        auto tree = get_tree(*context);
        for(auto& layer : instance.m_layers) {
          if(!m_document->find(layer.m_id)) {
            continue;
          }
          auto is_root = layer.m_id == instance.m_root;
          auto record = [&] (const NodeId& id) {
            auto role = get_nested_role(id);
            if(!role || layer.m_overridden.empty()) {
              return;
            }
            auto& properties = role->m_overrides.m_properties;
            if(auto recorded = properties.find(layer.m_id);
                recorded != properties.end() &&
                  recorded->second == layer.m_overridden) {
              return;
            }
            change_role(*m_document, *m_transaction, id, [&] (auto& role) {
              role.m_overrides.m_properties.insert_or_assign(
                layer.m_id, layer.m_overridden);
            });
          };
          if(get_nested_role(layer.m_id)) {
            record(layer.m_id);
            edit_role(*m_document, *m_transaction, layer.m_id,
              [&] (auto& role) {
                make_local(role, tree);
              });
          }
          if(is_root) {
            continue;
          }
          record(instance.m_root);
          record(layer.m_owner);
          if(auto role = get_nested_role(layer.m_owner)) {
            auto source = role->m_sync_map.find(layer.m_id);
            auto is_mapped = source != role->m_sync_map.end();
            if(layer.m_source.is_nil() ? is_mapped :
                !is_mapped || source->second != layer.m_source) {
              change_role(*m_document, *m_transaction, layer.m_owner,
                [&] (auto& role) {
                  if(layer.m_source.is_nil()) {
                    role.m_sync_map.erase(layer.m_id);
                  } else {
                    role.m_sync_map.insert_or_assign(
                      layer.m_id, layer.m_source);
                  }
                });
            }
          }
          auto reference = m_document->get(layer.m_id).get_reference();
          if(!reference) {
            continue;
          } else if(layer.m_source.is_nil() || !layer.m_overridden.empty()) {
            materialize_reference(*m_document, *m_transaction, layer.m_id);
          } else if(reference->m_source != layer.m_source) {
            auto payload = *reference;
            payload.m_source = layer.m_source;
            m_transaction->replace_payload(layer.m_id, std::move(payload));
          }
        }
        m_known_sources.erase(instance.m_root);
        clear_inverses();
        for(auto& layer : instance.m_layers) {
          auto node = m_document->find(layer.m_id);
          auto scope = node ? find_context(layer.m_id) : std::nullopt;
          if(scope && !layer.m_source.is_nil() && !node->get_reference()) {
            record_structure(*scope, layer.m_id, layer.m_source);
          }
        }
      }

      void make_local(ComponentInstance& role, const NodeId& tree) const {
        auto localize = [&] (const NodeId& id) {
          return find_tree(id) == tree ? id : trace_source(id, tree, 0);
        };
        auto& overrides = role.m_overrides;
        auto removed = std::vector<NodeId>();
        for(auto& id : overrides.m_removed) {
          if(auto local = localize(id); !local.is_nil()) {
            removed.push_back(local);
          }
        }
        overrides.m_removed = std::move(removed);
        auto reordered = std::map<NodeId, NodeId>();
        for(auto& entry : overrides.m_reordered) {
          if(auto local = localize(entry.first); !local.is_nil()) {
            reordered.emplace(local, entry.second);
          }
        }
        overrides.m_reordered = std::move(reordered);
        drop_owners(overrides);
      }

      std::vector<std::pair<NodeId, NodeId>> get_sources(
          const Context& context, const NodeId& id) const {
        auto nodes = std::vector<NodeId>();
        collect_subtree(*m_document, id, nodes);
        auto sources = std::vector<std::pair<NodeId, NodeId>>();
        for(auto& node : nodes) {
          if(auto source = get_source(context, node); !source.is_nil()) {
            sources.emplace_back(node, source);
          }
        }
        return sources;
      }

      void keep_source(const NodeId& id, const NodeId& source) {
        auto scope = find_scope(id);
        if(!scope) {
          return;
        }
        auto sync_map = get_sync_map(*scope);
        if(!sync_map || sync_map->contains(id)) {
          return;
        }
        if(scope->m_kind == ContextKind::INSTANCE && std::any_of(
            sync_map->begin(), sync_map->end(), [&] (const auto& entry) {
              return entry.second == source && m_document->find(entry.first);
            })) {
          return;
        }
        auto kept = source;
        auto tree = find_tree(source);
        auto context = scope;
        while(context && get_tree(*context) != tree) {
          context = find_outer_context(*context);
        }
        if(!context) {
          kept = trace_source(source, get_tree(*scope), 0);
        }
        if(!kept.is_nil()) {
          edit_sync_map(*scope, [&] (auto& sync_map) {
            sync_map.emplace(id, kept);
          });
        }
      }

      const Component* find_component(const ComponentId& id) const {
        auto& components = m_document->get_resources().m_components;
        auto entry = components.find(id);
        if(entry == components.end()) {
          return nullptr;
        }
        return &entry->second;
      }

      const ComponentState* find_state(const Context& context) const {
        auto component = find_component(context.m_component);
        if(!component) {
          return nullptr;
        }
        for(auto& state : component->m_states) {
          if(state.m_id == context.m_state) {
            return &state;
          }
        }
        return nullptr;
      }

      std::optional<Context> find_context(const NodeId& id) const {
        auto current = id;
        for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
          auto node = m_document->find(current);
          if(!node) {
            return std::nullopt;
          }
          if(auto role = get_instance_role(*node)) {
            return Context(role->m_is_main ? ContextKind::MAIN :
              ContextKind::INSTANCE, current, role->m_component,
              role->m_state);
          }
          if(node->m_parent.is_nil()) {
            if(m_document->is_on_canvas(current)) {
              return std::nullopt;
            }
            if(auto master = m_masters.find(current);
                master != m_masters.end()) {
              return Context(
                ContextKind::MASTER, current, master->second, StateId());
            }
            if(auto state = m_states.find(current); state != m_states.end()) {
              return Context(ContextKind::STATE, current, state->second.first,
                state->second.second);
            }
            if(auto copy = find_copy(current)) {
              auto& component =
                get_nested_role(find_owner(current))->m_component;
              if(auto entry = find_component(component);
                  entry && has_state(*entry, copy->m_id)) {
                return Context(
                  ContextKind::COPY, current, component, copy->m_id);
              }
            }
            return std::nullopt;
          }
          current = node->m_parent;
        }
        return std::nullopt;
      }

      std::optional<Context> find_outer_context(const Context& context) const {
        auto node = m_document->find(context.m_kind == ContextKind::COPY ?
          find_owner(context.m_root) : context.m_root);
        if(!node || node->m_parent.is_nil()) {
          return std::nullopt;
        }
        return find_context(node->m_parent);
      }

      NodeId get_tree(const Context& context) const {
        if(context.m_kind == ContextKind::STATE) {
          if(auto component = find_component(context.m_component)) {
            return component->m_master;
          }
          return NodeId();
        } else if(context.m_kind == ContextKind::MASTER) {
          return NodeId();
        } else if(context.m_kind == ContextKind::COPY) {
          return get_state_tree(context.m_component, context.m_state);
        }
        auto role = get_instance_role(m_document->get(context.m_root));
        return get_source_tree(*m_document, *role);
      }

      const SyncMap* get_sync_map(const Context& context) const {
        if(context.m_kind == ContextKind::STATE) {
          if(auto state = find_state(context)) {
            return &state->m_sync_map;
          }
          return nullptr;
        } else if(context.m_kind == ContextKind::MASTER) {
          return nullptr;
        } else if(context.m_kind == ContextKind::COPY) {
          if(auto copy = find_copy(context.m_root)) {
            return &copy->m_sync_map;
          }
          return nullptr;
        }
        return &get_instance_role(m_document->get(context.m_root))->
          m_sync_map;
      }

      const Overrides* get_overrides(const Context& context) const {
        if(context.m_kind == ContextKind::STATE) {
          if(auto state = find_state(context)) {
            return &state->m_overrides;
          }
          return nullptr;
        } else if(context.m_kind == ContextKind::COPY) {
          if(auto copy = find_copy(context.m_root)) {
            return &copy->m_overrides;
          }
        } else if(context.m_kind == ContextKind::INSTANCE) {
          return &get_instance_role(m_document->get(context.m_root))->
            m_overrides;
        }
        return nullptr;
      }

      Names get_recorded(const Context& context, const NodeId& id) const {
        auto overridden = Names();
        auto add = [&] (const Overrides* overrides) {
          if(!overrides) {
            return;
          }
          if(auto names = overrides->m_properties.find(id);
              names != overrides->m_properties.end()) {
            for(auto& name : names->second) {
              add_name(overridden, name);
            }
          }
        };
        add(get_overrides(context));
        if(m_stored) {
          add(get_overrides(*m_stored));
        }
        if(is_nested(context)) {
          auto found = DirectSources();
          inherit_overridden(id, get_tree(context), 0, overridden, found);
        }
        return overridden;
      }

      Names get_overridden(const Context& context, const NodeId& id) const {
        auto overridden = get_recorded(context, id);
        if(id == context.m_root) {
          return overridden;
        }
        if(auto role = get_nested_role(id)) {
          if(auto names = role->m_overrides.m_properties.find(id);
              names != role->m_overrides.m_properties.end()) {
            for(auto& name : names->second) {
              add_name(overridden, name);
            }
          }
        }
        return overridden;
      }

      const ComponentInstance* get_nested_role(const NodeId& id) const {
        if(auto node = m_document->find(id)) {
          return get_instance_role(*node);
        }
        return nullptr;
      }

      void index_originals() {
        if(!m_originals) {
          m_originals = &m_document->index_original_records();
        }
      }

      const Node* find_original(const NodeId& id) {
        index_originals();
        if(auto entry = m_originals->find(id); entry != m_originals->end()) {
          return entry->second;
        }
        return nullptr;
      }

      void adopt_header(const NodeId& id, ChangeMask mask) {
        auto node = m_document->find(id);
        if(!node || !node->get_reference() ||
            find_instance(*m_document, node->m_parent).is_nil()) {
          return;
        }
        auto original = find_original(id);
        if(!original || !original->get_reference()) {
          return;
        }
        auto changes = ChangeMask::NONE;
        for(auto flag : {ChangeMask::NAME, ChangeMask::VISIBILITY,
            ChangeMask::LOCK, ChangeMask::OPACITY, ChangeMask::BLEND_MODE,
            ChangeMask::ISOLATION, ChangeMask::CONSTRAINTS,
            ChangeMask::EXPORT}) {
          auto header = original->m_header;
          copy_header(node->m_header, header, flag & mask);
          if(header != original->m_header) {
            changes |= flag;
          }
        }
        if(changes == ChangeMask::NONE) {
          return;
        }
        auto rendered = resolve(*m_document, id);
        if(!rendered) {
          return;
        }
        auto edited = node->m_header;
        auto header = rendered->m_header;
        header.m_id = id;
        auto unchanged = header;
        copy_header(edited, header, changes);
        if(header == unchanged) {
          auto restored = edited;
          copy_header(original->m_header, restored, changes);
          if(restored != edited) {
            m_transaction->replace_header(std::move(restored));
          }
          return;
        }
        materialize_reference(*m_document, *m_transaction, id);
        header.m_stack_margin = m_document->get(id).m_header.m_stack_margin;
        m_transaction->replace_header(std::move(header));
        clear_inverses();
      }

      NodeId get_source(const Context& context, const NodeId& id) const {
        if(id == context.m_root) {
          return get_tree(context);
        }
        if(auto known = m_known_sources.find(context.m_root);
            known != m_known_sources.end()) {
          if(auto source = known->second.find(id)) {
            return *source;
          }
        }
        auto source = find_mapped_source(context, id);
        auto tree = get_tree(context);
        if(m_document->find(source) ? find_tree(source) == tree :
            m_removed.contains(source)) {
          return source;
        }
        if(auto traced = trace_source(id, tree, 0); !traced.is_nil()) {
          return traced;
        }
        if(find_inner_context(context, id)) {
          auto counterpart = find_counterpart(context, id);
          if(counterpart.is_nil()) {
            return find_removed_source(id);
          }
          return counterpart;
        } else if(!m_document->find(source)) {
          return NodeId();
        }
        return source;
      }

      std::optional<Context> find_inner_context(
          const Context& context, const NodeId& id) const {
        auto node = m_document->find(id);
        if(!node || node->m_parent.is_nil()) {
          return std::nullopt;
        }
        auto inner = find_context(node->m_parent);
        if(inner && (inner->m_root == context.m_root ||
            inner->m_kind != ContextKind::INSTANCE)) {
          return std::nullopt;
        }
        return inner;
      }

      NodeId find_counterpart(
          const Context& context, const NodeId& id) const {
        auto inner = find_inner_context(context, id);
        if(!inner) {
          return NodeId();
        }
        auto source = get_source(*inner, id);
        if(source.is_nil()) {
          return NodeId();
        }
        auto parent = m_document->find(
          get_source(context, m_document->get(id).m_parent));
        if(!parent) {
          return NodeId();
        }
        auto host = find_context(parent->get_id());
        if(!host) {
          return NodeId();
        }
        if(m_counterparts && parent->m_children.size() >= PARALLEL_SOURCES) {
          auto children = find_children_by_source(*host, *parent);
          auto child = children->find(source);
          return child == children->end() ? NodeId() : child->second;
        }
        for(auto& child : parent->m_children) {
          if(get_source(*host, child) == source) {
            return child;
          }
        }
        return NodeId();
      }

      std::shared_ptr<const ChildrenBySource> find_children_by_source(
          const Context& host, const Node& parent) const {
        {
          auto lock = std::lock_guard(m_counterparts->m_mutex);
          if(auto entry = m_counterparts->m_parents.find(parent.get_id());
              entry != m_counterparts->m_parents.end()) {
            return entry->second;
          }
        }
        auto children = std::make_shared<ChildrenBySource>();
        children->reserve(parent.m_children.size());
        for(auto& child : parent.m_children) {
          children->emplace(get_source(host, child), child);
        }
        auto lock = std::lock_guard(m_counterparts->m_mutex);
        return m_counterparts->m_parents.emplace(
          parent.get_id(), std::move(children)).first->second;
      }

      NodeId reveal_source(const Context& context, const NodeId& id) {
        auto source = get_source(context, id);
        if(!source.is_nil() || !find_inner_context(context, id)) {
          return source;
        }
        auto parent = reveal_source(context, m_document->get(id).m_parent);
        auto node = m_document->find(parent);
        if(!node || !node->get_reference()) {
          return NodeId();
        }
        editable(parent);
        return get_source(context, id);
      }

      NodeId find_mapped_source(
          const Context& context, const NodeId& id) const {
        if(auto edit = m_sync_map_edits.find(context.m_root);
            edit != m_sync_map_edits.end()) {
          auto& entries = edit->second.m_entries;
          if(auto entry = entries.find(id); entry != entries.end()) {
            return entry->second;
          }
        }
        if(auto sync_map = get_sync_map(context)) {
          if(auto entry = sync_map->find(id); entry != sync_map->end()) {
            return entry->second;
          }
        }
        if(auto node = m_document->find(id)) {
          if(auto reference = node->get_reference()) {
            return reference->m_source;
          }
        }
        return NodeId();
      }

      bool is_nested(const Context& context) const {
        return (context.m_kind == ContextKind::INSTANCE ||
          context.m_kind == ContextKind::MAIN ||
          context.m_kind == ContextKind::COPY) &&
          find_outer_context(context).has_value();
      }

      std::vector<NodeId> get_direct_sources(const NodeId& id) const {
        auto sources = std::vector<NodeId>();
        auto node = m_document->find(id);
        if(!node) {
          return sources;
        }
        auto add = [&] (const Context& context) {
          auto source = find_mapped_source(context, id);
          if(m_document->find(source) && std::find(sources.begin(),
              sources.end(), source) == sources.end()) {
            sources.push_back(source);
          }
        };
        auto context = std::optional<Context>();
        if(!node->m_parent.is_nil()) {
          context = find_context(node->m_parent);
        }
        while(context) {
          add(*context);
          context = find_outer_context(*context);
        }
        return sources;
      }

      const std::vector<NodeId>& get_direct_sources(
          const NodeId& id, DirectSources& found) const {
        auto entry = found.find(id);
        if(entry == found.end()) {
          entry = found.emplace(id, get_direct_sources(id)).first;
        }
        return entry->second;
      }

      NodeId trace_source(
          const NodeId& id, const NodeId& tree, int depth) const {
        auto found = DirectSources();
        return trace_source(id, tree, depth, found);
      }

      NodeId trace_source(const NodeId& id, const NodeId& tree, int depth,
          DirectSources& found) const {
        if(tree.is_nil() || depth == MAXIMUM_NESTING) {
          return NodeId();
        }
        auto& sources = get_direct_sources(id, found);
        for(auto& source : sources) {
          if(find_tree(source) == tree) {
            return source;
          }
        }
        for(auto& source : sources) {
          auto traced = trace_source(source, tree, depth + 1, found);
          if(!traced.is_nil()) {
            return traced;
          }
        }
        return NodeId();
      }

      void inherit_overridden(const NodeId& id, const NodeId& tree,
          int depth, Names& overridden, DirectSources& found) const {
        if(depth == MAXIMUM_NESTING) {
          return;
        }
        for(auto& source : get_direct_sources(id, found)) {
          inherit_overridden_from(source, tree, depth, overridden, found);
        }
      }

      void inherit_overridden_from(const NodeId& source, const NodeId& tree,
          int depth, Names& overridden) const {
        auto found = DirectSources();
        inherit_overridden_from(source, tree, depth, overridden, found);
      }

      void inherit_overridden_from(const NodeId& source, const NodeId& tree,
          int depth, Names& overridden, DirectSources& found) const {
        if(find_tree(source) == tree ||
            trace_source(source, tree, 0, found).is_nil()) {
          return;
        }
        auto parent = m_document->get(source).m_parent;
        auto add = [&] (const Overrides* overrides) {
          if(!overrides) {
            return;
          }
          if(auto names = overrides->m_properties.find(source);
              names != overrides->m_properties.end()) {
            for(auto& name : names->second) {
              add_name(overridden, name);
            }
          }
        };
        if(!parent.is_nil()) {
          if(auto context = find_context(parent)) {
            add(get_overrides(*context));
          }
        }
        if(auto role = get_nested_role(source)) {
          add(&role->m_overrides);
        }
        inherit_overridden(source, tree, depth + 1, overridden, found);
      }

      void edit_instance(const NodeId& id, bool is_changing, auto edit) {
        if(is_changing) {
          change_role(*m_document, *m_transaction, id, edit);
        } else {
          edit_role(*m_document, *m_transaction, id, edit);
        }
      }

      void edit_state(const Context& context, bool is_changing, auto edit) {
        if(is_changing) {
          change_state(*m_document, *m_transaction, context.m_component,
            context.m_state, edit);
        } else {
          ::edit_state(*m_document, *m_transaction, context.m_component,
            context.m_state, edit);
        }
      }

      void edit_copy(const Context& context, bool is_changing, auto edit) {
        auto owner = find_owner(context.m_root);
        edit_instance(owner, is_changing, [&] (auto& role) {
          for(auto& state : role.m_states) {
            if(state.m_tree == context.m_root) {
              edit(state);
            }
          }
        });
      }

      void edit_overrides(
          const Context& context, auto edit, bool is_changing = false) {
        if(context.m_kind == ContextKind::STATE) {
          edit_state(context, is_changing, [&] (auto& state) {
            edit(state.m_overrides);
          });
        } else if(context.m_kind == ContextKind::COPY) {
          edit_copy(context, is_changing, [&] (auto& state) {
            edit(state.m_overrides);
          });
        } else if(context.m_kind == ContextKind::INSTANCE) {
          edit_instance(context.m_root, is_changing, [&] (auto& role) {
            edit(role.m_overrides);
          });
        }
      }

      void clear_inverses() {
        m_inverses.clear();
        m_mirrors.clear();
        m_mirrored.clear();
        m_prepared_inverses.clear();
        m_materialized_inverses.clear();
        m_stable_contexts.clear();
      }

      void invalidate(const Context& context) {
        for(auto current = std::optional(context); current;
            current = find_outer_context(*current)) {
          m_inverses.erase(current->m_root);
          m_mirrors.erase(current->m_root);
          m_mirrored.erase(current->m_root);
          m_prepared_inverses.erase(current->m_root);
          m_materialized_inverses.erase(current->m_root);
          m_stable_contexts.erase(current->m_root);
        }
      }

      void invalidate_mirrors(const NodeId& source) {
        auto is_unstable = [&] (const auto& entry) {
          return !m_stable_contexts.contains(entry.first);
        };
        std::erase_if(m_inverses, is_unstable);
        std::erase_if(m_mirrors, is_unstable);
        std::erase_if(m_mirrored, [&] (const auto& root) {
          return !m_stable_contexts.contains(root);
        });
        m_materialized_inverses.clear();
        if(auto context = find_context(source)) {
          invalidate(*context);
        }
      }

      void remove_copy(const Context& context, const NodeId& id) {
        auto nodes = std::vector<NodeId>();
        collect_subtree(*m_document, id, nodes);
        for(auto current = std::optional(context); current;
            current = find_outer_context(*current)) {
          m_materialized_inverses.erase(current->m_root);
          if(auto mirror = m_mirrors.find(current->m_root);
              mirror != m_mirrors.end()) {
            auto& tables = mirror->second.m_tables;
            if(auto table = tables.find(m_document->get(id).m_parent);
                table != tables.end()) {
              table->second.erase(get_source(*current, id));
            }
            continue;
          }
          auto inverse = m_inverses.find(current->m_root);
          if(inverse == m_inverses.end()) {
            continue;
          }
          auto is_removed = std::ranges::all_of(nodes,
            [&] (const auto& node) {
              auto source = get_source(*current, node);
              return source.is_nil() || inverse->second.remove(source, node);
            });
          if(!is_removed) {
            m_inverses.erase(inverse);
          }
        }
        drop_records(m_document->get(id).m_parent, nodes);
        m_transaction->remove(id);
      }

      void drop_records(
          const NodeId& parent, const std::vector<NodeId>& layers) {
        for(auto scope = find_context(parent); scope;
            scope = find_outer_context(*scope)) {
          auto overrides = get_overrides(*scope);
          if(!overrides || overrides->m_added.empty() &&
              overrides->m_removed.empty()) {
            continue;
          }
          auto kept = *overrides;
          auto count = std::erase_if(kept.m_added, [&] (const auto& layer) {
            return contains(layers, layer);
          });
          count += std::erase_if(kept.m_removed, [&] (const auto& layer) {
            auto owner = kept.m_owners.find(layer);
            return owner != kept.m_owners.end() &&
              contains(layers, owner->second);
          });
          if(count != 0) {
            drop_owners(kept);
            edit_overrides(*scope, [&] (auto& overrides) {
              overrides = std::move(kept);
            });
          }
        }
      }

      void reorder_copies(const Context& context, const NodeId& id) {
        if(auto outer = find_outer_context(context)) {
          invalidate(*outer);
        }
        m_materialized_inverses.erase(context.m_root);
        invert_mirror(context);
        auto inverse = m_inverses.find(context.m_root);
        if(inverse == m_inverses.end()) {
          return;
        }
        auto nodes = std::vector<NodeId>();
        collect_subtree(*m_document, id, nodes);
        auto is_ordered = std::ranges::all_of(nodes, [&] (const auto& node) {
          auto source = get_source(context, node);
          auto& copies = inverse->second.find(source);
          return source.is_nil() ||
            copies.size() == 1 && copies.front() == node;
        });
        if(!is_ordered) {
          m_inverses.erase(inverse);
        }
      }

      void map_copies(const Context& context,
          const std::map<NodeId, NodeId>& sources) {
        invert_mirror(context);
        if(auto inverse = m_inverses.find(context.m_root);
            inverse != m_inverses.end()) {
          auto is_removed = std::ranges::all_of(sources,
            [&] (const auto& entry) {
              auto source = get_source(context, entry.first);
              return source.is_nil() ||
                inverse->second.remove(source, entry.first);
            });
          if(!is_removed) {
            m_inverses.erase(inverse);
          }
        }
        update_sync_map(context, sources, false);
        for(auto& entry : sources) {
          add_copy(context, entry.first, entry.second);
        }
      }

      void add_copy(const Context& context, const NodeId& id,
          const NodeId& source) {
        if(auto outer = find_outer_context(context)) {
          invalidate(*outer);
        }
        m_materialized_inverses.erase(context.m_root);
        m_mirrored.erase(context.m_root);
        if(m_mirrors.contains(context.m_root)) {
          add_mirrored(context, id, source);
        } else if(auto inverse = m_inverses.find(context.m_root);
            inverse != m_inverses.end() &&
              !inverse->second.insert(source, id)) {
          m_inverses.erase(inverse);
        }
      }

      void add_mirrored(const Context& context, const NodeId& id,
          const NodeId& source) {
        auto copies = get_copies(context, source);
        if(copies.size() == 1 && copies.front() == id) {
          return;
        } else if(!copies.empty()) {
          m_mirrors.erase(context.m_root);
          m_inverses.erase(context.m_root);
          return;
        }
        auto mirror = m_mirrors.find(context.m_root);
        if(mirror == m_mirrors.end()) {
          m_inverses.erase(context.m_root);
          return;
        }
        auto& parent = m_document->get(id).m_parent;
        auto node = m_document->find(source);
        auto parent_source = parent == context.m_root ?
          get_tree(context) : get_source(context, parent);
        if(!node || node->m_parent != parent_source) {
          invert_mirror(context);
          return;
        }
        auto& tables = mirror->second.m_tables;
        if(auto table = tables.find(parent); table != tables.end()) {
          table->second.emplace(source, id);
        }
      }

      void update_sync_map(const Context& context,
          const std::map<NodeId, NodeId>& entries, bool is_sourced) {
        auto known = m_known_sources.find(context.m_root);
        auto edit = m_sync_map_edits.try_emplace(
          context.m_root, context, std::map<NodeId, NodeId>(), false).first;
        edit->second.m_is_sourced |= is_sourced;
        for(auto& entry : entries) {
          edit->second.m_entries.insert_or_assign(entry.first, entry.second);
          if(known != m_known_sources.end()) {
            known->second.set(entry.first, entry.second);
          }
        }
        if(known == m_known_sources.end()) {
          write_sync_map(context.m_root);
        }
      }

      void write_sync_map(const NodeId& root) {
        if(auto edit = m_sync_map_edits.extract(root);
            !edit.empty() && m_document->find(root)) {
          edit_sync_map(edit.mapped().m_context, [&] (auto& sync_map) {
            apply(edit.mapped(), sync_map);
          });
        }
      }

      void write_sync_maps() {
        auto edits = std::vector<SyncMapEdit*>();
        for(auto& edit : m_sync_map_edits) {
          edits.push_back(&edit.second);
        }
        std::for_each(std::execution::par, edits.begin(), edits.end(),
          [&] (auto& edit) { find_missing(*edit); });
        while(!m_sync_map_edits.empty()) {
          write_sync_map(m_sync_map_edits.begin()->first);
        }
      }

      void write_sync_maps(const NodeId& ancestor) {
        auto roots = std::vector<NodeId>();
        for(auto& edit : m_sync_map_edits) {
          if(edit.first == ancestor ||
              is_ancestor(*m_document, ancestor, edit.first)) {
            roots.push_back(edit.first);
          }
        }
        for(auto& root : roots) {
          write_sync_map(root);
        }
      }

      void apply(const SyncMapEdit& edit, SyncMap& sync_map) const {
        auto masks = std::optional<std::unordered_set<NodeId>>();
        for(auto& entry : edit.m_entries) {
          if(!edit.m_missing || !is_missing(edit, entry, masks)) {
            sync_map.insert_or_assign(entry.first, entry.second);
          } else {
            sync_map.erase(entry.first);
          }
        }
        if(!edit.m_missing) {
          erase_if(sync_map, [&] (const auto& entry) {
            return is_missing(edit, entry, masks);
          });
          return;
        }
        for(auto& id : *edit.m_missing) {
          if(!edit.m_entries.contains(id)) {
            sync_map.erase(id);
          }
        }
      }

      bool is_missing(const SyncMapEdit& edit, const auto& entry,
          std::optional<std::unordered_set<NodeId>>& masks) const {
        if(m_document->find(entry.first)) {
          return edit.m_is_sourced && !m_document->find(entry.second);
        } else if(!masks) {
          masks = find_mask_ids(*m_document, edit.m_context.m_root);
        }
        return !masks->contains(entry.first);
      }

      void find_missing(SyncMapEdit& edit) const {
        edit.m_missing.emplace();
        if(!m_document->find(edit.m_context.m_root)) {
          return;
        }
        if(auto sync_map = get_sync_map(edit.m_context)) {
          auto masks = std::optional<std::unordered_set<NodeId>>();
          for(auto& entry : *sync_map) {
            if(is_missing(edit, entry, masks)) {
              edit.m_missing->push_back(entry.first);
            }
          }
        }
      }

      void edit_sync_map(
          const Context& context, auto edit, bool is_changing = false) {
        write_sync_map(context.m_root);
        auto known = m_known_sources.find(context.m_root);
        auto previous = SyncMap();
        if(known != m_known_sources.end()) {
          if(auto sync_map = get_sync_map(context)) {
            previous = *sync_map;
          }
        }
        if(context.m_kind == ContextKind::STATE) {
          edit_state(context, is_changing, [&] (auto& state) {
            edit(state.m_sync_map);
          });
        } else if(context.m_kind == ContextKind::COPY) {
          edit_copy(context, is_changing, [&] (auto& state) {
            edit(state.m_sync_map);
          });
        } else if(context.m_kind != ContextKind::MASTER) {
          edit_instance(context.m_root, is_changing, [&] (auto& role) {
            edit(role.m_sync_map);
          });
        }
        if(known != m_known_sources.end()) {
          if(auto sync_map = get_sync_map(context)) {
            sync_map->for_each_change(previous, [&] (const auto& entry) {
              known->second.set(entry.first, entry.second);
            });
          }
        }
        invalidate(context);
      }

      void demote_nested_mains(const ChangeSet& changes) {
        auto roots = std::vector<NodeId>(
          changes.m_inserted.begin(), changes.m_inserted.end());
        roots.insert(
          roots.end(), changes.m_moved.begin(), changes.m_moved.end());
        for(auto& change : changes.m_modified) {
          if(is_set(change.m_mask, ChangeMask::ROLES)) {
            roots.push_back(change.m_id);
          }
        }
        if(!has_main(roots)) {
          return;
        }
        auto visited = std::unordered_set<NodeId>();
        for(auto& root : roots) {
          auto pending = std::vector<NodeId>({root});
          while(!pending.empty()) {
            auto id = pending.back();
            pending.pop_back();
            auto node = m_document->find(id);
            if(!node || !visited.insert(id).second) {
              continue;
            }
            auto role = get_instance_role(*node);
            if(role && role->m_is_main && is_nested_main(id)) {
              edit_role(*m_document, *m_transaction, id, [] (auto& role) {
                role.m_is_main = false;
              });
              m_instances = nullptr;
            }
            pending.insert(
              pending.end(), node->m_children.begin(), node->m_children.end());
          }
        }
      }

      bool has_main(const std::vector<NodeId>& roots) const {
        return std::any_of(std::execution::par, roots.begin(), roots.end(),
          [&] (const auto& root) {
            auto pending = std::vector<NodeId>({root});
            while(!pending.empty()) {
              auto node = m_document->find(pending.back());
              pending.pop_back();
              if(!node) {
                continue;
              }
              if(auto role = get_instance_role(*node); role && role->m_is_main) {
                return true;
              }
              pending.insert(pending.end(), node->m_children.begin(),
                node->m_children.end());
            }
            return false;
          });
      }

      bool is_nested_main(const NodeId& id) const {
        auto current = m_document->get(id).m_parent;
        for(auto depth = 0; !current.is_nil() && depth != MAXIMUM_DEPTH;
            ++depth) {
          auto node = m_document->find(current);
          if(!node) {
            return false;
          }
          auto group = node->get_group();
          if(group && (group->m_component_instance || group->m_repeat_grid)) {
            return true;
          }
          current = node->m_parent;
        }
        return false;
      }

      void deduplicate_mains(const ChangeSet& changes) {
        if(std::none_of(std::execution::par, changes.m_inserted.begin(),
            changes.m_inserted.end(), [&] (const auto& id) {
              auto node = m_document->find(id);
              auto role = node ? get_instance_role(*node) : nullptr;
              return role && role->m_is_main;
            })) {
          return;
        }
        auto inserted = std::unordered_set<NodeId>(
          changes.m_inserted.begin(), changes.m_inserted.end());
        auto kept = std::unordered_set<ComponentId>();
        for(auto& id : changes.m_inserted) {
          auto node = m_document->find(id);
          if(!node) {
            continue;
          }
          auto role = get_instance_role(*node);
          if(!role || !role->m_is_main) {
            continue;
          }
          auto component = role->m_component;
          auto is_duplicate = kept.contains(component);
          if(!is_duplicate) {
            for(auto& instance : get_instances(component)) {
              auto other = get_instance_role(m_document->get(instance));
              if(instance != id && other->m_is_main &&
                  !inserted.contains(instance)) {
                is_duplicate = true;
                break;
              }
            }
          }
          if(is_duplicate) {
            edit_role(*m_document, *m_transaction, id, [] (auto& role) {
              role.m_is_main = false;
            });
            clear_inherited(id);
          } else {
            kept.insert(component);
          }
        }
      }

      void clear_inherited(const NodeId& id) {
        auto nodes = std::vector<NodeId>();
        collect_subtree(*m_document, id, nodes);
        for(auto& node : nodes) {
          auto role = get_instance_role(m_document->get(node));
          if(node == id || !role || role->m_overrides.m_added.empty() &&
              role->m_overrides.m_reordered.empty()) {
            continue;
          }
          edit_role(*m_document, *m_transaction, node, [&] (auto& role) {
            role.m_overrides.m_added.clear();
            role.m_overrides.m_reordered.clear();
            drop_owners(role.m_overrides);
          });
        }
      }

      bool is_in_copied_artboard(
          const Node& node, const std::unordered_set<NodeId>& inserted) const {
        auto parent = node.m_parent;
        for(auto depth = 0; !parent.is_nil() && depth != 512; ++depth) {
          auto current = m_document->find(parent);
          if(!current) {
            return false;
          }
          if(current->get_artboard()) {
            return inserted.contains(parent);
          }
          parent = current->m_parent;
        }
        return false;
      }

      void renumber_copies(const ChangeSet& changes) {
        if(std::none_of(std::execution::par, changes.m_inserted.begin(),
            changes.m_inserted.end(), [&] (const auto& id) {
              auto node = m_document->find(id);
              auto role = node ? get_instance_role(*node) : nullptr;
              auto component =
                role ? find_component(role->m_component) : nullptr;
              return component && !role->m_is_main && get_instance_number(
                node->m_header.m_name, component->m_name);
            })) {
          return;
        }
        auto inserted = std::unordered_set<NodeId>(
          changes.m_inserted.begin(), changes.m_inserted.end());
        auto numberings = std::unordered_map<ComponentId, Numbering>();
        m_document->get_nodes().for_each([&] (const auto& node) {
          auto role = get_instance_role(node);
          auto component = role ? find_component(role->m_component) : nullptr;
          if(!component) {
            return;
          }
          auto& numbering = numberings[role->m_component];
          numbering.add(node.m_header, component->m_name);
          if(!inserted.contains(node.get_id())) {
            numbering.m_names.insert(node.m_header.m_name);
          }
        });
        for(auto& id : changes.m_inserted) {
          auto node = m_document->find(id);
          auto role = node ? get_instance_role(*node) : nullptr;
          auto component = role ? find_component(role->m_component) : nullptr;
          if(!component || role->m_is_main || !get_instance_number(
              node->m_header.m_name, component->m_name) ||
              is_in_copied_artboard(*node, inserted)) {
            continue;
          }
          auto& numbering = numberings[role->m_component];
          if(numbering.m_names.contains(node->m_header.m_name)) {
            auto header = node->m_header;
            header.m_name =
              make_numbered_name(*m_document, *component, numbering);
            numbering.add(header, component->m_name);
            m_transaction->replace_header(std::move(header));
          }
        }
      }

      const std::vector<NodeId>& get_instances(const ComponentId& component) {
        if(!m_instances) {
          m_instances = m_instance_index->get(*m_document);
        }
        static const auto none = std::vector<NodeId>();
        auto entry = m_instances->m_users.find(component);
        if(entry == m_instances->m_users.end()) {
          return none;
        }
        return entry->second;
      }

      std::optional<Node> find_shown_original(const NodeId& id, auto find) {
        auto shown = find(id);
        auto transform = std::optional<Matrix>();
        for(auto depth = 0; shown && shown->get_reference() &&
            depth != MAXIMUM_DEPTH; ++depth) {
          auto& reference = *shown->get_reference();
          if(!transform) {
            transform = reference.m_transform;
          }
          shown = find(reference.m_source);
          if(!shown) {
            shown = m_document->find(reference.m_source);
          }
        }
        if(!shown) {
          return std::nullopt;
        }
        auto original = *shown;
        if(transform) {
          original.m_header.m_transform = *transform;
        }
        return original;
      }

      std::optional<ChangeMask> find_shown_changes(const NodeId& id) {
        auto node = m_document->find(id);
        auto original = find_original(id);
        if(!node || !original ||
            !node->get_reference() == !original->get_reference()) {
          return std::nullopt;
        }
        auto shown = node->get_reference() ?
          resolve(*m_document, id) : find_shown_original(
            id, [&] (const auto& id) { return find_original(id); });
        if(!shown) {
          return std::nullopt;
        }
        auto previous = *node;
        auto current = *node;
        if(node->get_reference()) {
          previous.m_header = original->m_header;
          current.m_header = std::move(shown->m_header);
        } else {
          previous.m_header = std::move(shown->m_header);
        }
        return find_changes(previous, current);
      }

      void handle_edit(const NodeId& id, ChangeMask mask,
          const std::unordered_set<NodeId>& unedited) {
        auto context = find_context(id);
        if(!context) {
          return;
        }
        if(is_set(mask, ChangeMask::TRANSFORM) &&
            m_document->get(id).get_reference() && is_followed(id)) {
          editable(id);
        }
        if(auto changes = find_shown_changes(id)) {
          mask = mask & CONTENT_CHANGES | *changes;
        }
        auto properties = mask & PROPERTY_CHANGES;
        if(is_layout_kept(id, mask & ChangeMask::ROLES)) {
          properties = properties & HEADER_CHANGES;
        }
        auto recorded = mask & ChangeMask::CHILDREN | properties;
        auto copies = std::vector<Context>();
        while(context && (context->m_kind == ContextKind::INSTANCE ||
            context->m_kind == ContextKind::COPY)) {
          record_override(*context, id, recorded);
          copies.push_back(*context);
          recorded = properties;
          context = find_outer_context(*context);
        }
        if(!context) {
          return;
        }
        if(context->m_kind == ContextKind::MAIN) {
          if(unedited.contains(context->m_root)) {
            for(auto& copy : copies) {
              unlink_outside(copy);
            }
            unlink_outside(*context);
            return;
          }
          write_structures();
          push_main(*context, id, mask);
        } else if(context->m_kind == ContextKind::MASTER) {
          m_sources.push_back(Event(id, mask));
        } else if(context->m_kind == ContextKind::STATE) {
          record_override(*context, id, recorded, false);
          m_sources.push_back(Event(id, mask));
        }
      }

      void record_override(const Context& context, const NodeId& id,
          ChangeMask mask, bool is_shared = true) {
        auto source = get_source(context, id);
        auto node = m_document->find(id);
        if(source.is_nil() || !node) {
          return;
        }
        if(is_set(mask, PROPERTY_CHANGES) && !node->get_reference()) {
          auto resolved = resolve(*m_document, id);
          auto resolved_source = resolve(*m_document, source);
          if(resolved && resolved_source) {
            auto names = compare(*resolved, *resolved_source,
              mask & PROPERTY_CHANGES, id == context.m_root);
            drop_resized(context, id, names);
            if(!names.empty()) {
              drop_inherited(context, id, *resolved, mask, names);
            }
            if(auto name = std::find(names.begin(), names.end(), "name");
                name != names.end() && id != context.m_root &&
                  get_instance_role(*node)) {
              names.insert(name, "isCustomNameInherited");
            }
            if(!names.empty()) {
              auto record = [&] (auto& overrides) {
                auto& recorded = overrides.m_properties[id];
                for(auto& name : names) {
                  add_name(recorded, name);
                }
              };
              if(!is_recorded(get_overrides(context), id, names)) {
                edit_overrides(context, record, true);
              }
              auto role = get_instance_role(*node);
              if(id != context.m_root && role &&
                  !is_recorded(&role->m_overrides, id, names)) {
                edit_instance(id, true, [&] (auto& role) {
                  record(role.m_overrides);
                });
              }
              if(is_shared) {
                record_cells(context, id, *resolved, std::move(names));
              }
            }
          }
        }
        if(is_set(mask, ChangeMask::ROLES)) {
          record_margins(context, id);
        }
        if(is_set(mask, ChangeMask::CHILDREN)) {
          record_structure(context, id, source);
        }
      }

      static bool is_recorded(
          const Overrides* overrides, const NodeId& id, const Names& names) {
        if(!overrides) {
          return false;
        }
        auto recorded = overrides->m_properties.find(id);
        return recorded != overrides->m_properties.end() &&
          std::ranges::all_of(names, [&] (const auto& name) {
            return contains(recorded->second, name);
          });
      }

      Names drop_unshared(
          const NodeId& id, const Node& node, Names& names) {
        auto parent = find_rendered_node(
          *m_document, m_document->get(id).m_parent);
        auto group = parent ? parent->get_group() : nullptr;
        auto is_cell = group && group->m_repeat_grid;
        auto is_instance = get_instance_role(node) != nullptr;
        std::erase_if(names, [&] (const auto& name) {
          return name == "aspectLock" ||
            is_cell && std::ranges::contains(PLACED_PROPERTIES, name) ||
            is_instance && (name == "width" || name == "height" ||
              name == "contentPadding" || name == "hasContentBackground" ||
              name == "stateId");
        });
        index_unchanged();
        auto original = find_shown_original(
          id, [&] (const auto& id) { return find_former(id); });
        if(names.empty() || !original ||
            original->get_kind() != node.get_kind()) {
          return Names();
        }
        auto changed = compare(node, *original, PROPERTY_CHANGES, false);
        std::erase_if(names, [&] (const auto& name) {
          auto joint = std::ranges::find_if(JOINT_PROPERTIES,
            [&] (const auto& names) {
              return std::ranges::contains(names, name);
            });
          return !contains(changed, name) && (joint == JOINT_PROPERTIES.end() ||
            std::ranges::none_of(*joint, [&] (const auto& name) {
              return contains(changed, name);
            }));
        });
        auto unshared = Names();
        std::ranges::copy_if(names, std::back_inserter(unshared),
          [&] (const auto& name) {
            return !is_shared_by_cells(*original, node, name);
          });
        if(!node.get_text()) {
          std::erase_if(names, [&] (const auto& name) {
            return contains(unshared, name);
          });
          unshared.clear();
        }
        return unshared;
      }

      bool is_in_matching_cell(const NodeId& id, const NodeId& other) const {
        auto find_cell = [&] (const NodeId& id) {
          auto node = m_document->find(id);
          for(auto depth = 0; node && depth != MAXIMUM_DEPTH; ++depth) {
            auto parent = find_rendered_node(*m_document, node->m_parent);
            auto group = parent ? parent->get_group() : nullptr;
            if(group && group->m_repeat_grid) {
              return node;
            }
            node = m_document->find(node->m_parent);
          }
          return static_cast<const Node*>(nullptr);
        };
        auto cell = find_cell(id);
        auto other_cell = find_cell(other);
        if(!cell || !other_cell || cell->m_parent == other_cell->m_parent) {
          return false;
        }
        auto get_index = [&] (const Node& cell) {
          auto& cells = m_document->get(cell.m_parent).m_children;
          return std::ranges::find(cells, cell.get_id()) - cells.begin();
        };
        return get_index(*cell) == get_index(*other_cell);
      }

      void record_cells(const Context& context, const NodeId& id,
          const Node& node, Names names) {
        if(id == context.m_root) {
          return;
        }
        auto unshared = drop_unshared(id, node, names);
        auto& cells = m_recorded_cells[context.m_root];
        auto known = cells.find(id);
        if(names.empty() || known != cells.end() &&
            std::ranges::all_of(names, [&] (const auto& name) {
              return contains(known->second, name);
            })) {
          return;
        }
        auto recorded = std::vector<std::pair<NodeId, Names>>();
        for(auto& counterpart : find_cell_counterparts(*m_document, id)) {
          auto target = resolve(*m_document, counterpart);
          if(!target || target->get_kind() != node.get_kind()) {
            continue;
          }
          auto& covered = cells[counterpart];
          for(auto& name : names) {
            add_name(covered, name);
          }
          auto kept = names;
          if(!unshared.empty() && !is_in_matching_cell(id, counterpart)) {
            std::erase_if(kept, [&] (const auto& name) {
              return contains(unshared, name);
            });
          }
          auto shape = target->get_shape();
          if(shape && !shape->m_repeat_fills.empty()) {
            std::erase(kept, "fill");
          }
          if(!kept.empty() &&
              !is_recorded(get_overrides(context), counterpart, kept)) {
            recorded.emplace_back(counterpart, std::move(kept));
          }
        }
        if(recorded.empty()) {
          return;
        }
        edit_overrides(context, [&] (auto& overrides) {
          for(auto& entry : recorded) {
            for(auto& name : entry.second) {
              add_name(overrides.m_properties[entry.first], name);
            }
          }
        }, true);
      }

      bool was_resized(const NodeId& id) {
        auto node = m_document->find(id);
        auto role = node ? get_instance_role(*node) : nullptr;
        auto original = role ? find_previous(id) : nullptr;
        for(auto depth = 0; original && original->get_reference() &&
            depth != MAXIMUM_DEPTH; ++depth) {
          original = m_document->find(original->get_reference()->m_source);
        }
        auto original_role =
          original ? get_instance_role(*original) : nullptr;
        return original_role &&
          role->m_component == original_role->m_component &&
          role->m_state == original_role->m_state &&
          !is_near(role->m_size, original_role->m_size);
      }

      void drop_resized(
          const Context& context, const NodeId& id, Names& names) {
        if(names.empty()) {
          return;
        }
        if(get_instance_role(m_document->get(id)) && !was_resized(id)) {
          std::erase(names, "width");
          std::erase(names, "height");
        }
        for(auto node = m_document->find(id); node &&
            node->get_id() != context.m_root;
            node = m_document->find(node->m_parent)) {
          if(was_resized(node->m_parent)) {
            std::erase_if(names, [] (const auto& name) {
              return std::ranges::contains(PLACED_PROPERTIES, name);
            });
            return;
          }
        }
      }

      void drop_inherited(const Context& context, const NodeId& id,
          const Node& resolved, ChangeMask mask, Names& names) const {
        auto sources = std::unordered_map<NodeId, NodeId>();
        auto source = find_conformed_source(id, sources);
        if(!m_document->find(source) ||
            find_tree(source) == get_tree(context)) {
          return;
        }
        if(auto inherited = resolve(*m_document, source)) {
          auto changed =
            compare(resolved, *inherited, mask & PROPERTY_CHANGES, false);
          std::erase_if(names, [&] (const auto& name) {
            return !contains(changed, name);
          });
        }
      }

      void record_margins(const Context& context, const NodeId& id) {
        auto node = m_document->find(id);
        auto group = node ? node->get_group() : nullptr;
        if(!group || !group->m_stack) {
          return;
        }
        auto changed = std::vector<NodeId>();
        for(auto& child : node->m_children) {
          auto source = get_source(context, child);
          if(!source.is_nil() && !contains(
              get_recorded(context, child), MARGIN_PROPERTY) &&
              get_item_margin(*m_document, child) !=
                get_item_margin(*m_document, source)) {
            changed.push_back(child);
          }
        }
        record_property(context, changed, MARGIN_PROPERTY);
      }

      void record_property(const Context& context,
          const std::vector<NodeId>& ids, std::string_view name) {
        if(ids.empty()) {
          return;
        }
        edit_overrides(context, [&] (auto& overrides) {
          for(auto& id : ids) {
            add_name(overrides.m_properties[id], name);
          }
        });
        for(auto& id : ids) {
          materialize_reference(*m_document, *m_transaction, id);
          if(get_instance_role(m_document->get(id))) {
            edit_role(*m_document, *m_transaction, id, [&] (auto& role) {
              add_name(role.m_overrides.m_properties[id], name);
            });
          }
        }
        clear_inverses();
      }

      void record_structure(
          const Context& context, const NodeId& id, const NodeId& source) {
        if(auto reference = m_document->get(id).get_reference();
            reference && !reference->m_has_children) {
          return;
        }
        auto children = m_document->get(id).m_children;
        auto owner = find_mirrored_owner(context);
        auto mirrored_source = get_source(owner, id);
        if(!m_document->find(mirrored_source)) {
          owner = context;
          mirrored_source = source;
        }
        auto source_children = std::vector<NodeId>();
        if(auto list = get_source_children(*m_document, mirrored_source)) {
          source_children = *list;
        }
        auto mapped = std::unordered_set<NodeId>();
        auto added = std::vector<NodeId>();
        auto mirrored = std::vector<NodeId>();
        for(auto& child : children) {
          auto child_source = get_source(owner, child);
          if(child_source.is_nil() ||
              is_moved(id, child, child_source, mirrored_source)) {
            added.push_back(child);
          }
          if(!child_source.is_nil()) {
            mapped.insert(child_source);
          }
          mirrored.push_back(child_source);
        }
        if(mirrored != source_children) {
          editable(id);
        }
        auto ordered = source_children;
        if(auto overrides = get_overrides(context)) {
          std::erase_if(ordered, [&] (const auto& child) {
            return overrides->m_reordered.contains(child);
          });
        }
        auto structure = Structure();
        structure.m_id = id;
        structure.m_added = std::move(added);
        for(auto& index : find_reordered(mirrored, ordered)) {
          structure.m_reordered.emplace_back(mirrored[index], children[index]);
        }
        for(auto& child : source_children) {
          if(mapped.contains(child)) {
            structure.m_kept.push_back(child);
          } else {
            structure.m_removed.push_back(child);
          }
        }
        if(m_is_deferring) {
          auto& structures = m_structures.try_emplace(
            context.m_root, context, std::vector<Structure>()).first->second;
          structures.second.push_back(std::move(structure));
        } else {
          write_structures(context, std::vector{std::move(structure)});
        }
      }

      void write_structures() {
        for(auto& entry : std::exchange(m_structures, {})) {
          write_structures(entry.second.first, entry.second.second);
        }
      }

      void write_structures(const Context& context,
          const std::vector<Structure>& structures) {
        auto parents = std::unordered_set<NodeId>();
        auto kept = std::unordered_set<NodeId>();
        for(auto& structure : structures) {
          parents.insert(structure.m_id);
          kept.insert(structure.m_kept.begin(), structure.m_kept.end());
        }
        edit_overrides(context, [&] (auto& overrides) {
          std::erase_if(overrides.m_added, [&] (const auto& child) {
            auto node = m_document->find(child);
            if(!node) {
              return true;
            }
            auto recorder = find_recorder(context, overrides, child);
            return node->m_parent != recorder && parents.contains(recorder);
          });
          auto added = std::unordered_set<NodeId>(
            overrides.m_added.begin(), overrides.m_added.end());
          auto removed = std::unordered_set<NodeId>(
            overrides.m_removed.begin(), overrides.m_removed.end());
          for(auto& structure : structures) {
            auto record_owner = [&] (const NodeId& child) {
              if(structure.m_id == context.m_root) {
                overrides.m_owners.erase(child);
              } else {
                overrides.m_owners.insert_or_assign(child, structure.m_id);
              }
            };
            for(auto& child : structure.m_added) {
              if(added.insert(child).second) {
                overrides.m_added.push_back(child);
                record_owner(child);
              }
            }
            for(auto& child : structure.m_removed) {
              if(removed.insert(child).second) {
                overrides.m_removed.push_back(child);
                record_owner(child);
              }
            }
            for(auto& entry : structure.m_reordered) {
              overrides.m_reordered.insert_or_assign(
                entry.first, entry.second);
              record_owner(entry.first);
            }
          }
          std::erase_if(overrides.m_removed, [&] (const auto& child) {
            return kept.contains(child);
          });
          drop_owners(overrides);
        });
      }

      bool is_moved(const NodeId& parent, const NodeId& id,
          const NodeId& source, const NodeId& parent_source) {
        auto node = m_document->find(source);
        auto original = find_original(parent);
        return node && node->m_parent != parent_source && original &&
          !contains(original->m_children, id);
      }

      NodeId find_recorder(const Context& context,
          const Overrides& overrides, const NodeId& id) const {
        auto owner = overrides.m_owners.find(id);
        return owner == overrides.m_owners.end() ?
          context.m_root : owner->second;
      }

      Context find_mirrored_owner(const Context& context) const {
        auto owner = context;
        for(auto outer = find_outer_context(context); outer &&
            outer->m_kind != ContextKind::MASTER &&
            outer->m_kind != ContextKind::MAIN;
            outer = find_outer_context(*outer)) {
          auto source = get_source(*outer, context.m_root);
          if(m_document->find(source) &&
              mirrors_instance(context.m_root, source)) {
            owner = *outer;
          }
        }
        return owner;
      }

      std::vector<std::size_t> find_reordered(
          const std::vector<NodeId>& mirrored,
          const std::vector<NodeId>& source_children) const {
        auto positions = std::unordered_map<NodeId, std::size_t>();
        for(auto i = std::size_t(0); i != source_children.size(); ++i) {
          positions.emplace(source_children[i], i);
        }
        auto ends = std::vector<std::size_t>();
        auto previous = std::vector<std::optional<std::size_t>>(
          mirrored.size());
        for(auto i = std::size_t(0); i != mirrored.size(); ++i) {
          auto position = positions.find(mirrored[i]);
          if(position == positions.end()) {
            continue;
          }
          auto end = std::lower_bound(ends.begin(), ends.end(),
            position->second, [&] (const auto& index, const auto& value) {
              return positions.at(mirrored[index]) < value;
            });
          if(end != ends.begin()) {
            previous[i] = *(end - 1);
          }
          if(end == ends.end()) {
            ends.push_back(i);
          } else {
            *end = i;
          }
        }
        auto kept = std::unordered_set<std::size_t>();
        if(!ends.empty()) {
          for(auto i = std::optional(ends.back()); i; i = previous[*i]) {
            kept.insert(*i);
          }
        }
        auto reordered = std::vector<std::size_t>();
        for(auto i = std::size_t(0); i != mirrored.size(); ++i) {
          if(positions.contains(mirrored[i]) && !kept.contains(i)) {
            reordered.push_back(i);
          }
        }
        return reordered;
      }

      NodeId editable(const NodeId& id) {
        auto node = m_document->find(id);
        if(node && node->get_reference()) {
          materialize_reference(*m_document, *m_transaction, id);
          clear_inverses();
        }
        return id;
      }

      void push_margins(
          const Context& context, const Node& values, Node& target) const {
        auto group = values.get_group();
        auto target_group = std::get_if<Group>(&target.m_payload);
        if(!group || !group->m_stack || !target_group ||
            !target_group->m_stack) {
          return;
        }
        auto children = std::unordered_set<NodeId>(
          target.m_children.begin(), target.m_children.end());
        auto spacing = std::map<NodeId, double>();
        for(auto& entry : group->m_stack->m_spacing) {
          auto source = get_source(context, entry.first);
          if(children.contains(source)) {
            spacing.emplace(source, entry.second);
          }
        }
        target_group->m_stack->m_spacing = std::move(spacing);
      }

      void unlink_outside(const Context& context) {
        edit_sync_map(context, [&] (auto& sync_map) {
          erase_if(sync_map, [&] (const auto& entry) {
            return m_document->find(entry.first) &&
              !is_ancestor(*m_document, context.m_root, entry.first);
          });
        });
      }

      void push_main(const Context& context, const NodeId& id,
          ChangeMask mask) {
        auto source = reveal_source(context, id);
        if(source.is_nil() || !m_document->find(source) ||
            is_linked(*m_document, context.m_component)) {
          return;
        }
        auto is_root = id == context.m_root;
        if(is_root && is_set(mask, ChangeMask::NAME)) {
          rename(context);
        }
        auto is_emptied = is_set(mask, ChangeMask::CHILDREN) &&
          m_document->get(id).m_children.empty();
        if(is_emptied) {
          push_structure(context, id, source);
        }
        if(is_set(mask, PROPERTY_CHANGES) &&
            !m_document->get(id).get_reference()) {
          auto values = resolve(*m_document, id);
          editable(source);
          auto target = m_document->get(source);
          auto is_assigned = values && assign(target, *values,
            mask & PROPERTY_CHANGES, is_root, Names(), false);
          if(values && is_set(mask, ChangeMask::TRANSFORM)) {
            index_unchanged();
            if(auto place = follow_plain(context, id, source,
                values->m_header.m_transform, true)) {
              target.m_header.m_transform = *place;
              is_assigned = is_assigned ||
                *place != m_document->get(source).m_header.m_transform;
            }
          }
          if(values && is_set(mask, ChangeMask::ROLES) &&
              copy_mask(target, *values, find_unchanged(id), nullptr)) {
            is_assigned = true;
          }
          if(is_assigned && is_set(mask, ChangeMask::ROLES) &&
              is_set(mask, ChangeMask::CHILDREN)) {
            push_margins(context, *values, target);
          }
          if(is_assigned) {
            auto changes = find_changes(m_document->get(source), target) &
              mask & PROPERTY_CHANGES;
            note_previous(source, changes);
            auto previous = is_set(changes, ChangeMask::ROLES) ?
              std::optional(m_document->get(source)) : std::nullopt;
            write(*m_document, *m_transaction, source, target);
            if(previous) {
              carry_margins(*previous);
            }
            m_sources.push_back(Event(source, changes));
            record_nested(source, changes);
          }
        }
        if(is_set(mask, ChangeMask::CHILDREN) && !is_emptied) {
          push_structure(context, id, source);
        }
      }

      void rename(const Context& context) {
        auto name = m_document->get(context.m_root).m_header.m_name;
        auto component = find_component(context.m_component);
        if(!component || component->m_name == name) {
          return;
        }
        auto copy = *component;
        copy.m_name = name;
        auto master = copy.m_master;
        m_transaction->replace_component(std::move(copy));
        if(auto node = m_document->find(master)) {
          auto header = node->m_header;
          header.m_name = name;
          header.m_has_custom_name =
            m_document->get(context.m_root).m_header.m_has_custom_name;
          m_transaction->replace_header(std::move(header));
        }
      }

      void record_nested(const NodeId& id, ChangeMask mask) {
        for(auto context = find_context(id);
            context && (context->m_kind == ContextKind::INSTANCE ||
              context->m_kind == ContextKind::STATE);
            context = find_outer_context(*context)) {
          record_override(*context, id, mask);
          mask = mask & PROPERTY_CHANGES;
        }
      }

      bool has_mirrored_descendant(
          const Context& context, const NodeId& id, const NodeId& tree) {
        auto nodes = std::vector<NodeId>();
        collect_subtree(*m_document, id, nodes);
        for(auto i = std::size_t(1); i < nodes.size(); ++i) {
          auto source = get_source(context, nodes[i]);
          if(!source.is_nil() && m_document->find(source) &&
              find_tree(source) == tree) {
            return true;
          }
        }
        return false;
      }

      Node make_node(const MaskShape& shape) const {
        auto node = Node();
        node.m_header.m_id = shape.m_id;
        node.m_header.m_transform = shape.m_transform;
        node.m_payload =
          Shape(shape.m_geometry, shape.m_style.value_or(Style()));
        return node;
      }

      void adopt_masks(const Context& context, Payload& payload) const {
        auto group = std::get_if<Group>(&payload);
        if(!group || !group->m_mask) {
          return;
        }
        for(auto& shape : group->m_mask->m_shapes) {
          auto source =
            m_document->find(find_mapped_source(context, shape.m_id));
          if(source && source->get_shape()) {
            shape.m_id = source->get_id();
          }
          auto mapping = std::unordered_map<NodeId, NodeId>();
          for(auto& layer : get_ids(shape.m_layers)) {
            auto mapped = find_mapped_source(context, layer);
            if(m_document->find(mapped)) {
              mapping.emplace(layer, mapped);
            }
          }
          shape.m_layers = renew_ids(shape.m_layers, mapping);
        }
      }

      bool push_boolean_mask(const Context& context, const NodeId& id,
          const NodeId& source, const NodeId& parent, std::size_t index) {
        auto nodes = std::vector<NodeId>();
        collect_subtree(*m_document, id, nodes);
        auto mapping = std::unordered_map<NodeId, NodeId>();
        for(auto& node : nodes) {
          auto& layer = m_document->get(node);
          if(layer.get_reference() || get_instance_role(layer)) {
            return false;
          }
          auto mapped = find_mapped_source(context, node);
          if(mapped.is_nil() || m_document->find(mapped)) {
            mapped = generate_node_id();
          }
          mapping.emplace(node, mapped);
        }
        for(auto& node : nodes) {
          auto layer = m_document->get(node);
          layer.m_header.m_id = mapping.at(node);
          remap_copy(layer.m_payload, mapping);
          if(node == id) {
            m_transaction->insert(parent, index, std::move(layer.m_header),
              std::move(layer.m_payload));
          } else {
            m_transaction->append(mapping.at(layer.m_parent),
              std::move(layer.m_header), std::move(layer.m_payload));
          }
        }
        map_copies(context,
          std::map<NodeId, NodeId>(mapping.begin(), mapping.end()));
        return true;
      }

      bool push_mask(const Context& context, const NodeId& id,
          const NodeId& parent, std::size_t index) {
        auto& node = m_document->get(id);
        auto source = find_mapped_source(context, id);
        if(!node.get_shape() || source.is_nil() || m_document->find(source)) {
          return false;
        } else if(!node.m_children.empty()) {
          return push_boolean_mask(context, id, source, parent, index);
        }
        auto header = node.m_header;
        header.m_id = source;
        auto payload = node.m_payload;
        m_transaction->insert(
          parent, index, std::move(header), std::move(payload));
        map_copies(context, {{id, source}});
        return true;
      }

      void push_copy(const Context& context, const NodeId& id,
          const NodeId& parent, std::size_t index) {
        if(push_mask(context, id, parent, index)) {
          return;
        }
        auto& node = m_document->get(id);
        if(get_instance_role(node) || node.get_reference() ||
            !has_mirrored_descendant(context, id, find_tree(parent))) {
          auto mapping = std::unordered_map<NodeId, NodeId>();
          write_sync_maps(id);
          clone_subtree(*m_document, *m_transaction, id, parent, index,
            mapping);
          map_copies(context,
            std::map<NodeId, NodeId>(mapping.begin(), mapping.end()));
          return;
        }
        auto header = node.m_header;
        header.m_id = generate_node_id();
        if(!header.m_stack_margin) {
          header.m_stack_margin = get_item_margin(*m_document, id);
        }
        auto payload = node.m_payload;
        adopt_masks(context, payload);
        auto copy = m_transaction->insert(
          parent, index, std::move(header), std::move(payload));
        m_pushed.emplace(copy, id);
        if(has_own_frame(m_document->get(copy))) {
          m_created_grids.emplace(copy, context);
        }
        map_copies(context, {{id, copy}});
        push_structure(context, id, copy);
        auto mapping = std::unordered_map<NodeId, NodeId>();
        for(auto& child : m_document->get(id).m_children) {
          auto child_source = get_source(context, child);
          if(!child_source.is_nil()) {
            mapping.emplace(child, child_source);
          }
        }
        auto remapped = m_document->get(copy).m_payload;
        remap_copy(remapped, mapping);
        if(remapped != m_document->get(copy).m_payload) {
          m_transaction->replace_payload(copy, std::move(remapped));
        }
      }

      bool is_duplicate(const Context& context, const NodeId& id,
          const Node& source, const NodeId& parent) {
        if(source.m_parent == parent ||
            find_tree(source.get_id()) != find_tree(parent)) {
          return false;
        }
        auto copies = get_copies(context, source.get_id());
        return std::any_of(copies.begin(), copies.end(),
          [&] (const auto& copy) {
            return copy != id && m_document->find(copy) &&
              get_source(context, m_document->get(copy).m_parent) ==
                source.m_parent;
          });
      }

      void push_duplicate(const Context& context, const NodeId& id,
          const NodeId& source, const NodeId& parent) {
        auto mapping = std::unordered_map<NodeId, NodeId>();
        clone_subtree(*m_document, *m_transaction, source, parent,
          m_document->get(parent).m_children.size(), mapping);
        auto mapped = std::unordered_map<NodeId, NodeId>();
        auto pending = std::vector<std::pair<NodeId, NodeId>>();
        pending.emplace_back(id, source);
        while(!pending.empty()) {
          auto [node, original] = pending.back();
          pending.pop_back();
          auto children = m_document->get(node).m_children;
          auto originals = m_document->get(original).m_children;
          for(auto i = std::size_t(0); i != children.size(); ++i) {
            auto child_source = get_source(context, children[i]);
            if(!mapping.contains(child_source) &&
                children.size() == originals.size()) {
              child_source = originals[i];
            }
            if(mapping.contains(child_source)) {
              pending.emplace_back(children[i], child_source);
            }
          }
          auto copy = mapping.find(original);
          mapped.emplace(node, copy->second);
          if(auto reference = m_document->get(node).get_reference()) {
            auto retargeted = *reference;
            retargeted.m_source = copy->second;
            m_transaction->replace_payload(node, std::move(retargeted));
          } else {
            auto target = m_document->get(copy->second);
            if(assign(target, m_document->get(node), PROPERTY_CHANGES,
                false, Names(), false)) {
              write(*m_document, *m_transaction, copy->second, target);
            }
          }
        }
        edit_sync_map(context, [&] (auto& sync_map) {
          for(auto& entry : mapped) {
            sync_map.insert_or_assign(entry.first, entry.second);
          }
        });
      }

      std::optional<double> get_own_margin(const NodeId& id) const {
        auto& node = m_document->get(id);
        auto parent = m_document->find(node.m_parent);
        auto group = parent ? parent->get_group() : nullptr;
        if(group && group->m_stack) {
          auto& spacing = group->m_stack->m_spacing;
          if(auto entry = spacing.find(id); entry != spacing.end()) {
            return entry->second;
          }
        }
        return node.m_header.m_stack_margin;
      }

      void push_structure(const Context& context, const NodeId& id,
          const NodeId& source) {
        if(auto reference = m_document->get(id).get_reference();
            reference && !reference->m_has_children) {
          return;
        }
        editable(source);
        auto children = m_document->get(id).m_children;
        auto is_changed = false;
        auto left = std::vector<NodeId>();
        auto is_left = std::unordered_set<NodeId>();
        auto claimed = std::unordered_set<NodeId>();
        for(auto& child : children) {
          auto child_source = get_source(context, child);
          auto source_node = child_source.is_nil() ? nullptr :
            m_document->find(child_source);
          if(source_node && m_document->get(child).get_reference()) {
            auto component = find_tree_component(find_tree(child_source));
            if(component && *component != context.m_component) {
              source_node = nullptr;
            }
          }
          if(source_node && (!claimed.insert(child_source).second ||
              is_duplicate(context, child, *source_node, source))) {
            if(m_document->get(child).get_reference()) {
              push_duplicate(context, child, child_source, source);
            } else {
              push_copy(context, child, source,
                m_document->get(source).m_children.size());
            }
            is_changed = true;
          } else if(!source_node) {
            push_copy(context, child, source,
              m_document->get(source).m_children.size());
            is_changed = true;
          } else if(source_node->m_parent != source &&
              find_tree(child_source) == find_tree(source) &&
              !is_ancestor(*m_document, child_source, source)) {
            auto scope = find_scope(child_source);
            auto parent = source_node->m_parent;
            auto instances = std::vector<LocalInstance>();
            auto ids = std::vector<NodeId>();
            if(scope) {
              ids = detach(child_source);
              instances = collect_local_instances(
                child_source, *get_sync_map(*scope));
            }
            note_previous(child_source, ChangeMask::TRANSFORM);
            m_transaction->move(child_source, source,
              m_document->get(source).m_children.size());
            if(auto margin = get_own_margin(child)) {
              auto header = m_document->get(child_source).m_header;
              header.m_stack_margin = margin;
              m_transaction->replace_header(std::move(header));
            }
            if(scope) {
              unlink(*scope, instances, ids);
            }
            record_nested(parent, ChangeMask::CHILDREN);
            if(is_left.insert(parent).second) {
              left.push_back(parent);
            }
            is_changed = true;
          }
        }
        if(is_changed) {
          invalidate_mirrors(source);
        }
        for(auto& child : std::vector<NodeId>(
            m_document->get(source).m_children)) {
          if(get_copies(context, child).empty()) {
            m_transaction->remove(child);
            is_changed = true;
          }
        }
        auto order = std::vector<NodeId>();
        auto ordered = std::unordered_set<NodeId>();
        for(auto& child : m_document->get(id).m_children) {
          auto child_source = get_source(context, child);
          if(auto node = m_document->find(child_source);
              node && node->m_parent == source &&
                ordered.insert(child_source).second) {
            order.push_back(child_source);
          }
        }
        for(auto i = std::size_t(0); i != order.size(); ++i) {
          if(m_document->get(source).m_children[i] != order[i]) {
            m_transaction->move(order[i], source, i);
            is_changed = true;
          }
        }
        update_sync_map(context, {}, true);
        if(is_changed) {
          invalidate_mirrors(source);
          m_sources.push_back(Event(source, ChangeMask::CHILDREN));
          record_nested(source, ChangeMask::CHILDREN);
          for(auto& parent : left) {
            m_sources.push_back(Event(parent, ChangeMask::CHILDREN));
          }
        }
      }

      std::vector<Context> get_dependents(const NodeId& tree) {
        auto dependents = std::vector<Context>();
        auto component = ComponentId();
        if(auto master = m_masters.find(tree); master != m_masters.end()) {
          component = master->second;
          if(auto entry = find_component(component)) {
            for(auto& state : entry->m_states) {
              if(m_document->find(state.m_tree)) {
                dependents.push_back(Context(ContextKind::STATE, state.m_tree,
                  component, state.m_id));
              }
            }
          }
        } else if(auto state = m_states.find(tree); state != m_states.end()) {
          component = state->second.first;
        } else {
          return dependents;
        }
        for(auto& instance : get_instances(component)) {
          auto node = m_document->find(instance);
          if(!node) {
            continue;
          }
          auto role = get_instance_role(*node);
          if(get_source_tree(*m_document, *role) == tree) {
            dependents.push_back(Context(role->m_is_main ? ContextKind::MAIN :
              ContextKind::INSTANCE, instance, component, role->m_state));
          }
          for(auto& state : role->m_states) {
            if(m_document->find(state.m_tree) &&
                has_state(*find_component(component), state.m_id) &&
                get_state_tree(component, state.m_id) == tree) {
              dependents.push_back(Context(
                ContextKind::COPY, state.m_tree, component, state.m_id));
            }
          }
        }
        return dependents;
      }

      std::vector<NodeId> get_copies(
          const Context& context, const NodeId& source) {
        auto entry = m_inverses.find(context.m_root);
        if(entry == m_inverses.end()) {
          auto mirror = m_mirrors.find(context.m_root);
          if(mirror == m_mirrors.end()) {
            if(auto prepared = m_prepared_inverses.extract(context.m_root)) {
              entry = m_inverses.insert(std::move(prepared)).position;
            } else if(m_mirrored.contains(context.m_root) ||
                is_mirrored(context)) {
              mirror = m_mirrors.try_emplace(context.m_root).first;
            } else {
              entry = m_inverses.emplace(
                context.m_root, make_inverse(context)).first;
            }
          }
          if(mirror != m_mirrors.end()) {
            if(++mirror->second.m_lookups < PARALLEL_LOOKUPS) {
              if(auto copies =
                  find_mirrored_copies(context, mirror->second, source)) {
                return std::move(*copies);
              }
            }
            invert_mirror(context);
            entry = m_inverses.find(context.m_root);
          }
        }
        auto& copies = entry->second.find(source);
        return std::vector<NodeId>(copies.begin(), copies.end());
      }

      Inverse make_inverse(const Context& context) const {
        auto nodes = std::vector<NodeId>();
        collect_subtree(*m_document, context.m_root, nodes);
        return invert(context, nodes);
      }

      void index_copies(const Context& context) {
        if(!m_inverses.contains(context.m_root)) {
          get_copies(context, get_tree(context));
          invert_mirror(context);
        }
      }

      void invert_mirror(const Context& context) {
        m_mirrored.erase(context.m_root);
        if(m_mirrors.erase(context.m_root) != 0) {
          m_inverses.emplace(context.m_root, make_inverse(context));
        }
      }

      std::optional<std::vector<NodeId>> find_mirrored_copies(
          const Context& context, Mirror& mirror, const NodeId& source) {
        index_unchanged();
        auto find_missing = [&] () -> std::optional<std::vector<NodeId>> {
          if(auto entry = m_unchanged.find(source);
              entry != m_unchanged.end() && !entry->second) {
            return std::vector<NodeId>();
          }
          return std::nullopt;
        };
        auto tree = get_tree(context);
        auto path = std::vector<NodeId>();
        for(auto current = source; current != tree;) {
          auto node = m_document->find(current);
          if(!node || path.size() == MAXIMUM_DEPTH) {
            return find_missing();
          }
          path.push_back(current);
          current = node->m_parent;
        }
        auto copy = context.m_root;
        while(!path.empty()) {
          copy = find_mirrored_child(context, mirror, copy, path.back());
          if(copy.is_nil()) {
            return find_missing();
          }
          path.pop_back();
        }
        return std::vector<NodeId>({copy});
      }

      NodeId find_mirrored_child(const Context& context, Mirror& mirror,
          const NodeId& parent, const NodeId& source) const {
        auto& children = m_document->get(parent).m_children;
        if(children.size() < PARALLEL_SOURCES) {
          for(auto& child : children) {
            if(get_source(context, child) == source) {
              return child;
            }
          }
          return NodeId();
        }
        auto [table, is_new] = mirror.m_tables.try_emplace(parent);
        if(is_new) {
          auto sources = get_sources(context, children);
          table->second.reserve(children.size());
          for(auto i = std::size_t(0); i != children.size(); ++i) {
            table->second.emplace(sources[i], children[i]);
          }
        }
        auto child = table->second.find(source);
        return child == table->second.end() ? NodeId() : child->second;
      }

      void prepare_copies(const std::vector<Context>& contexts) {
        auto unprepared = std::vector<const Context*>();
        auto count = std::size_t(0);
        for(auto& context : contexts) {
          if(!m_inverses.contains(context.m_root) &&
              !m_mirrors.contains(context.m_root) &&
              !m_prepared_inverses.contains(context.m_root)) {
            unprepared.push_back(&context);
            if(auto sync_map = get_sync_map(context)) {
              count += sync_map->size();
            }
          }
        }
        if(count < PARALLEL_LOOKUPS) {
          return;
        }
        auto inverses =
          std::vector<std::optional<Inverse>>(unprepared.size());
        std::transform(std::execution::par, unprepared.begin(),
          unprepared.end(), inverses.begin(), [&] (const auto& context) {
            return m_mirrored.contains(context->m_root) ||
              is_mirrored(*context) ? std::nullopt :
              std::optional(make_inverse(*context));
          });
        for(auto i = std::size_t(0); i != unprepared.size(); ++i) {
          if(inverses[i]) {
            m_inverses.emplace(
              unprepared[i]->m_root, std::move(*inverses[i]));
          } else {
            m_mirrors.try_emplace(unprepared[i]->m_root);
          }
        }
      }

      std::vector<NodeId> get_materialized_copies(
          const Context& context, const NodeId& source) {
        if(m_inverses.contains(context.m_root) ||
            m_mirrors.contains(context.m_root)) {
          return get_copies(context, source);
        }
        auto entry = m_materialized_inverses.find(context.m_root);
        if(entry == m_materialized_inverses.end()) {
          prepare_materialized_copies({context});
          entry = m_materialized_inverses.find(context.m_root);
        }
        auto& copies = entry->second.find(source);
        return std::vector<NodeId>(copies.begin(), copies.end());
      }

      std::vector<std::vector<NodeId>> find_placed_copies(
          const Context& context,
          const std::unordered_map<NodeId, std::size_t>& indices) const {
        auto copies = std::vector<std::vector<NodeId>>(indices.size());
        auto inverse = static_cast<const Inverse*>(nullptr);
        if(auto entry = m_inverses.find(context.m_root);
            entry != m_inverses.end()) {
          inverse = &entry->second;
        } else if(auto entry = m_materialized_inverses.find(context.m_root);
            entry != m_materialized_inverses.end()) {
          inverse = &entry->second;
        }
        if(inverse) {
          for(auto& [source, index] : indices) {
            auto& found = inverse->find(source);
            copies[index].assign(found.begin(), found.end());
          }
          return copies;
        }
        auto nodes = std::vector<NodeId>();
        if(m_mirrors.contains(context.m_root)) {
          collect_subtree(*m_document, context.m_root, nodes);
        } else {
          collect_synced(*m_document, context.m_root, nodes);
        }
        auto sources = get_sources(context, nodes);
        for(auto i = std::size_t(0); i != nodes.size(); ++i) {
          if(auto index = indices.find(sources[i]); index != indices.end()) {
            copies[index->second].push_back(nodes[i]);
          }
        }
        return copies;
      }

      void prepare_materialized_copies(const std::vector<Context>& contexts) {
        struct Job {
          const Context* m_context;
          Inverse m_inverse;
        };
        auto jobs = std::vector<Job>();
        for(auto& context : contexts) {
          if(!m_inverses.contains(context.m_root) &&
              !m_mirrors.contains(context.m_root) &&
              !m_materialized_inverses.contains(context.m_root)) {
            jobs.push_back(Job(&context, Inverse()));
          }
        }
        std::for_each(std::execution::par, jobs.begin(), jobs.end(),
          [&] (auto& job) {
            auto nodes = std::vector<NodeId>();
            collect_synced(*m_document, job.m_context->m_root, nodes);
            job.m_inverse = invert(*job.m_context, nodes);
          });
        for(auto& job : jobs) {
          m_materialized_inverses.emplace(
            job.m_context->m_root, std::move(job.m_inverse));
        }
      }

      std::vector<NodeId> get_sources(
          const Context& context, const std::vector<NodeId>& nodes) const {
        auto sources = std::vector<NodeId>(nodes.size());
        auto get = [&] (const auto& id) {
          return get_source(context, id);
        };
        if(nodes.size() < PARALLEL_SOURCES) {
          std::transform(nodes.begin(), nodes.end(), sources.begin(), get);
        } else {
          std::transform(std::execution::par, nodes.begin(), nodes.end(),
            sources.begin(), get);
        }
        return sources;
      }

      Inverse invert(
          const Context& context, const std::vector<NodeId>& nodes) const {
        auto sources = get_sources(context, nodes);
        auto inverse = Inverse(nodes.size());
        for(auto i = std::size_t(0); i != nodes.size(); ++i) {
          if(!sources[i].is_nil()) {
            inverse.append(sources[i], nodes[i]);
          }
        }
        return inverse;
      }

      NodeId find_tree(const NodeId& id) const {
        auto current = id;
        for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
          auto node = m_document->find(current);
          if(!node) {
            return NodeId();
          }
          if(node->m_parent.is_nil()) {
            return current;
          }
          current = node->m_parent;
        }
        return NodeId();
      }

      struct Host {
        NodeId m_instance;
        NodeId m_tree;
        NodeId m_source;
      };

      std::vector<Host> find_hosts(const NodeId& id) const {
        auto hosts = std::vector<Host>();
        for(auto instance =
              find_instance(*m_document, m_document->get(id).m_parent);
            !instance.is_nil(); instance = find_instance(
              *m_document, m_document->get(instance).m_parent)) {
          if(auto context = find_context(instance)) {
            auto source = get_source(*context, id);
            hosts.push_back(Host(instance, get_source_tree(*m_document,
              *get_instance_role(m_document->get(instance))),
              source.is_nil() ? id : source));
          }
        }
        return hosts;
      }

      void sync_stored(const Context& context, const std::vector<Host>& hosts,
          const Event& event) {
        for(auto& host : hosts) {
          auto instances = get_materialized_copies(context, host.m_instance);
          for(auto& instance : instances) {
            auto role = get_nested_role(instance);
            if(!role || role->m_states.empty() ||
                get_source_tree(*m_document, *role) == host.m_tree) {
              continue;
            }
            auto component = role->m_component;
            auto states = role->m_states;
            for(auto& state : states) {
              if(!m_document->find(state.m_tree) ||
                  get_state_tree(component, state.m_id) != host.m_tree) {
                continue;
              }
              auto stored = Context(
                ContextKind::COPY, state.m_tree, component, state.m_id);
              auto copies = get_materialized_copies(stored, host.m_source);
              m_stored = stored;
              for(auto& copy : copies) {
                sync_copy(context, copy, event.m_id, event.m_mask);
              }
              m_stored = std::nullopt;
            }
          }
        }
      }

      struct StoredCopy {
        Context m_host;
        Context m_context;
      };

      std::vector<StoredCopy> find_stored_copies(
          const std::vector<Context>& contexts, const NodeId& id) {
        auto stored = std::vector<StoredCopy>();
        if(contexts.empty()) {
          return stored;
        }
        for(auto host = find_instance(*m_document, id); !host.is_nil();
            host = find_instance(
              *m_document, m_document->get(host).m_parent)) {
          auto host_context = *find_context(host);
          auto tree = get_tree(host_context);
          for(auto& context : contexts) {
            for(auto& instance : get_copies(context, host)) {
              auto role = get_nested_role(instance);
              if(!role || get_source_tree(*m_document, *role) == tree) {
                continue;
              }
              for(auto& state : role->m_states) {
                if(m_document->find(state.m_tree) &&
                    get_state_tree(role->m_component, state.m_id) == tree) {
                  stored.push_back(StoredCopy(host_context,
                    Context(ContextKind::COPY, state.m_tree,
                      role->m_component, state.m_id)));
                }
              }
            }
          }
        }
        return stored;
      }

      NodeId find_stored_layer(const StoredCopy& stored, const NodeId& id) {
        auto copies = get_copies(stored.m_context, id);
        if(copies.empty()) {
          if(auto source = get_source(stored.m_host, id); !source.is_nil()) {
            copies = get_copies(stored.m_context, source);
          }
        }
        if(copies.size() != 1) {
          return NodeId();
        }
        return copies.front();
      }

      bool has_stored_layer(const StoredCopy& stored, const NodeId& id) {
        return std::ranges::any_of(m_document->get(id).m_children,
          [&] (const auto& child) {
            return !find_stored_layer(stored, child).is_nil() ||
              has_stored_layer(stored, child);
          });
      }

      void insert_stored(const StoredCopy& stored, const NodeId& id,
          const NodeId& parent, std::size_t index) {
        auto& context = stored.m_context;
        auto& node = m_document->get(id);
        auto header = NodeHeader();
        if(node.get_group() && !get_instance_role(node) &&
            has_stored_layer(stored, id)) {
          header = node.m_header;
          header.m_id = generate_node_id();
          auto payload = node.m_payload;
          auto copy = m_transaction->insert(
            parent, index, std::move(header), std::move(payload));
          edit_sync_map(context, [&] (auto& sync_map) {
            sync_map.insert_or_assign(copy, id);
          });
          auto mapping = std::unordered_map<NodeId, NodeId>();
          auto children = m_document->get(id).m_children;
          for(auto i = std::size_t(0); i != children.size(); ++i) {
            put_stored(stored, children[i], copy, i);
            mapping.emplace(children[i], m_document->get(copy).m_children[i]);
          }
          auto remapped = m_document->get(copy).m_payload;
          remap_copy(remapped, mapping);
          if(remapped != m_document->get(copy).m_payload) {
            m_transaction->replace_payload(copy, std::move(remapped));
          }
          return;
        }
        header.m_id = generate_node_id();
        auto copy = m_transaction->insert(
          parent, index, std::move(header), Reference(id));
        edit_sync_map(context, [&] (auto& sync_map) {
          sync_map.insert_or_assign(copy, id);
        });
        if(auto rendered = find_rendered_node(*m_document, copy);
            rendered && get_instance_role(*rendered)) {
          editable(copy);
        }
        invalidate(context);
      }

      void put_stored(const StoredCopy& stored, const NodeId& id,
          const NodeId& parent, std::size_t index) {
        if(auto copy = find_stored_layer(stored, id); !copy.is_nil() &&
            !is_ancestor(*m_document, copy, parent) && copy != parent) {
          m_transaction->move(copy, parent, index);
          invalidate(stored.m_context);
        } else {
          insert_stored(stored, id, parent, index);
        }
      }

      void sync_stored_structure(
          const StoredCopy& stored, const NodeId& source) {
        auto previous = m_previous_children.find(source);
        if(previous == m_previous_children.end()) {
          return;
        }
        auto id = find_stored_layer(stored, source);
        if(id.is_nil()) {
          return;
        }
        id = editable(id);
        auto children = m_document->get(source).m_children;
        auto index = std::size_t(0);
        for(auto& child : children) {
          auto copy = find_stored_layer(stored, child);
          if(contains(previous->second, child)) {
            if(!copy.is_nil() && m_document->get(copy).m_parent == id) {
              index = get_index(*m_document, copy) + 1;
            }
          } else {
            put_stored(stored, child, id, index);
            ++index;
          }
        }
        if(std::ranges::all_of(previous->second, [&] (const auto& child) {
              return contains(children, child);
            })) {
          return;
        }
        auto overrides = get_overrides(stored.m_context);
        auto added = overrides ? overrides->m_added : std::vector<NodeId>();
        auto layers = m_document->get(id).m_children;
        for(auto& layer : layers) {
          auto layer_source = find_mapped_source(stored.m_context, layer);
          if(!contains(added, layer) && !layer_source.is_nil() &&
              !(m_document->find(layer_source) && is_ancestor(
                *m_document, stored.m_host.m_root, layer_source)) &&
              get_copies(stored.m_host, layer_source).empty()) {
            remove_copy(stored.m_context, layer);
            invalidate(stored.m_context);
          }
        }
        edit_sync_map(stored.m_context, [&] (auto& sync_map) {
          erase_if(sync_map, [&] (const auto& entry) {
            return !m_document->find(entry.first);
          });
        });
      }

      void propagate(const Event& event) {
        auto tree = find_tree(event.m_id);
        if(tree.is_nil()) {
          return;
        }
        auto is_structural = is_set(event.m_mask, ChangeMask::CHILDREN);
        auto dependents = get_dependents(tree);
        auto stored = std::vector<StoredCopy>();
        if(is_structural) {
          m_materialized_inverses.clear();
          prepare_copies(dependents);
          stored = find_stored_copies(dependents, event.m_id);
        } else {
          prepare_materialized_copies(dependents);
        }
        for(auto& dependent : dependents) {
          auto copies = is_structural ? get_copies(dependent, event.m_id) :
            get_materialized_copies(dependent, event.m_id);
          for(auto& copy : copies) {
            sync_copy(dependent, copy, event.m_id, event.m_mask);
          }
        }
        for(auto& copy : stored) {
          sync_stored_structure(copy, event.m_id);
        }
        if(is_set(event.m_mask, RESHAPING_CHANGES | ChangeMask::TRANSFORM)) {
          m_changed_trees.insert(tree);
          note_reshaped(dependents, event.m_id, event.m_mask);
        }
        if(is_set(event.m_mask, RESHAPING_CHANGES | ChangeMask::TRANSFORM |
            ChangeMask::VISIBILITY)) {
          note_own_content(dependents, event.m_id);
        }
        if(!is_structural && !dependents.empty()) {
          if(auto hosts = find_hosts(event.m_id); !hosts.empty()) {
            for(auto& dependent : dependents) {
              sync_stored(dependent, hosts, event);
            }
          }
        }
        if(m_is_following_layouts &&
            is_set(event.m_mask, LAYOUT_CHANGES | ChangeMask::TEXT)) {
          note_padded(event.m_id);
        }
      }

      void note_resized_instances(const TextMeasurer& measurer) {
        for(auto& tree : m_changed_trees) {
          auto extent = get_tree_extent(tree);
          if(!extent || !is_known(extent->m_size) || !m_document->find(tree)) {
            continue;
          }
          auto bounds = get_local_bounds(
            *m_document, tree, BoundsType::GEOMETRY, measurer);
          if(!bounds || is_near(bounds->m_width, extent->m_size.m_width) &&
              is_near(bounds->m_height, extent->m_size.m_height)) {
            continue;
          }
          for(auto& dependent : get_dependents(tree)) {
            if(dependent.m_kind == ContextKind::INSTANCE &&
                is_in_stack(dependent.m_root)) {
              m_reshaped.insert(dependent.m_root);
            }
          }
        }
      }

      bool is_in_stack(const NodeId& id) const {
        auto node = m_document->find(id);
        for(auto depth = 0; node && depth != MAXIMUM_DEPTH; ++depth) {
          node = m_document->find(node->m_parent);
          auto group = node ? node->get_group() : nullptr;
          if(group && group->m_stack) {
            return true;
          }
        }
        return false;
      }

      void note_reshaped(const std::vector<Context>& dependents,
          const NodeId& source, ChangeMask mask) {
        auto item = source;
        for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
          auto node = m_document->find(item);
          auto parent = node ? m_document->find(node->m_parent) : nullptr;
          if(!parent) {
            return;
          }
          auto& id = parent->get_id();
          if(auto group = parent->get_group(); group && group->m_stack &&
              (item != source || is_set(mask, RESHAPING_CHANGES))) {
            for(auto& dependent : dependents) {
              if(dependent.m_kind == ContextKind::MAIN) {
                continue;
              }
              if(parent->m_parent.is_nil()) {
                note_reshaped(dependent, dependent.m_root, id, item);
                continue;
              }
              for(auto& copy : get_materialized_copies(dependent, id)) {
                note_reshaped(dependent, copy, id, item);
              }
            }
          }
          item = id;
        }
      }

      void note_own_content(
          const std::vector<Context>& dependents, const NodeId& source) {
        auto item = source;
        for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
          auto node = m_document->find(item);
          auto parent = node ? m_document->find(node->m_parent) : nullptr;
          if(!parent) {
            return;
          }
          auto& id = parent->get_id();
          auto& background = parent->m_children.front();
          if(is_padded(id) && item != background) {
            index_unchanged();
            auto is_moved = !is_near(find_former_transform(background),
              get_transform(*m_document, background));
            for(auto& dependent : dependents) {
              if(dependent.m_kind == ContextKind::MAIN) {
                continue;
              }
              auto copies = parent->m_parent.is_nil() ?
                std::vector{dependent.m_root} :
                get_materialized_copies(dependent, id);
              for(auto& copy : copies) {
                auto content = find_own_content(dependent, copy, background);
                if(!content.is_nil()) {
                  m_reshaped.insert(content);
                } else if(is_moved &&
                    has_own_background(dependent, copy, background)) {
                  m_reshaped.insert(m_document->get(copy).m_children[1]);
                }
              }
            }
          }
          item = id;
        }
      }

      void note_reshaped(const Context& context, const NodeId& copy,
          const NodeId& stack, const NodeId& item) {
        auto node = m_document->find(copy);
        if(!node || !node->get_group() || !node->get_group()->m_stack) {
          return;
        }
        auto entry = m_arranged_stacks.find(copy);
        if(entry == m_arranged_stacks.end()) {
          entry = m_arranged_stacks.emplace(
            copy, !is_stacked_alike(context, copy, stack)).first;
        }
        if(!entry->second) {
          return;
        }
        if(node->m_children.empty()) {
          return;
        }
        auto child = std::ranges::find_if(
          node->m_children, [&] (const auto& child) {
            return get_source(context, child) == item;
          });
        m_reshaped.insert(
          child == node->m_children.end() ? node->m_children.front() : *child);
      }

      void index_unchanged() {
        index_originals();
        if(m_transaction) {
          auto& records = m_transaction->get_original_records();
          for(; m_unchanged_count != records.size(); ++m_unchanged_count) {
            m_unchanged.emplace(records[m_unchanged_count].first,
              records[m_unchanged_count].second.get());
          }
        }
      }

      const Node* lookup_unchanged(const NodeId& id) const {
        if(auto entry = m_unchanged.find(id); entry != m_unchanged.end()) {
          return entry->second;
        }
        if(m_originals) {
          if(auto entry = m_originals->find(id); entry != m_originals->end()) {
            return entry->second;
          }
        }
        return nullptr;
      }

      const Node* find_unchanged(const NodeId& id) {
        index_unchanged();
        return lookup_unchanged(id);
      }

      std::optional<Node> make_followed(const Context& context,
          const NodeId& id, const NodeId& source) const {
        auto& node = m_document->get(id);
        auto values = resolve(*m_document, source);
        if(!values || contains(get_overridden(context, id), "transform")) {
          return std::nullopt;
        }
        auto reference = *node.get_reference();
        auto previous = lookup_unchanged(source);
        auto is_rotated = [] (const Matrix& transform) {
          return transform.m_b != 0 || transform.m_c != 0;
        };
        if(is_background(source) && (is_rotated(values->m_header.m_transform) ||
            previous && is_rotated(previous->m_header.m_transform))) {
          auto is_framed = is_in_other_frame(context, id, source);
          if(is_resized(context, id) || has_own_bounds(context) &&
              has_own_layout(context, id, *values) ||
              is_framed && !is_in_padding(id)) {
            return std::nullopt;
          }
          auto followed = is_framed ?
            follow_framed(id, source, values->m_header.m_transform) :
            follow_stacked(id, source, values->m_header.m_transform);
          if(!followed) {
            return std::nullopt;
          }
          auto transform = *followed;
          if(reference.m_transform == transform) {
            return std::nullopt;
          }
          if(transform == values->m_header.m_transform) {
            reference.m_transform = std::nullopt;
          } else {
            reference.m_transform = transform;
          }
          auto target = node;
          target.m_payload = reference;
          return target;
        }
        if(is_background(source) && reference.m_transform &&
            (!m_is_placing && !m_is_following_layouts ||
              has_sources_in_place(id))) {
          if(*reference.m_transform == values->m_header.m_transform) {
            return std::nullopt;
          }
          reference.m_transform = std::nullopt;
          auto target = node;
          target.m_payload = reference;
          return target;
        }
        auto followed = std::optional<Matrix>();
        if(is_resized(context, id)) {
          followed =
            follow_nested(context, id, source, values->m_header.m_transform);
          if(!followed) {
            return std::nullopt;
          }
        } else if(has_own_bounds(context) &&
            has_own_layout(context, id, *values)) {
          return std::nullopt;
        } else {
          followed =
            follow_plain(context, id, source, values->m_header.m_transform);
        }
        if(!followed) {
          followed = is_in_padding(id) &&
              (is_in_other_frame(context, id, source) ||
                contains(get_overridden(context, node.m_parent),
                  "contentPadding")) ?
            follow_framed(id, source, values->m_header.m_transform) :
            follow_stacked(id, source, keep_frame(
              context, id, source, values->m_header.m_transform));
        }
        if(!followed) {
          return std::nullopt;
        }
        auto transform = *followed;
        if(reference.m_transform == transform) {
          return std::nullopt;
        }
        if(transform == values->m_header.m_transform) {
          reference.m_transform = std::nullopt;
        } else {
          reference.m_transform = transform;
        }
        auto target = node;
        target.m_payload = reference;
        return target;
      }

      bool follow_transform(const Context& context, const NodeId& id,
          const NodeId& source, ChangeMask mask) {
        index_unchanged();
        auto target = make_followed(context, id, source);
        if(!target) {
          return false;
        }
        note_previous(id, mask);
        write(*m_document, *m_transaction, id, *target);
        return true;
      }

      bool has_own_padding(const NodeId& id, const NodeId& source) {
        auto copy = find_unchanged(id);
        if(!copy) {
          copy = m_document->find(id);
        }
        auto original = find_unchanged(source);
        if(!original) {
          original = m_document->find(source);
        }
        auto group = copy ? copy->get_group() : nullptr;
        auto source_group = original ? original->get_group() : nullptr;
        if(!group || !source_group || !group->m_padding ||
            !source_group->m_padding) {
          return false;
        }
        auto& left = group->m_padding->m_padding;
        auto& right = source_group->m_padding->m_padding;
        return !is_near(left.m_top, right.m_top) ||
          !is_near(left.m_right, right.m_right) ||
          !is_near(left.m_bottom, right.m_bottom) ||
          !is_near(left.m_left, right.m_left);
      }

      std::optional<Node> make_synced(const Context& context,
          const NodeId& id, const NodeId& source, ChangeMask mask) {
        auto& node = m_document->get(id);
        auto values = resolve(*m_document, source);
        auto target = node;
        auto kept = get_overridden(context, id);
        auto is_moved = false;
        auto is_laid_out = false;
        if(m_is_padding_kept && is_set(mask, ChangeMask::ROLES) &&
            has_own_padding(id, source)) {
          for(auto& name : PADDING_PROPERTIES) {
            add_name(kept, name);
          }
        }
        if(is_set(mask, LAYOUT_CHANGES) && has_own_bounds(context) &&
            values && has_own_layout(context, id, *values)) {
          auto is_structured = has_own_structure(context, id, source, mask);
          for(auto& name : LAYOUT_PROPERTIES) {
            if(is_structured || name != "repeatGridStructure") {
              add_name(kept, name);
            }
          }
          is_laid_out = true;
        } else if(is_set(mask, LAYOUT_CHANGES) && is_resized(context, id)) {
          auto own = find_own_layout(id, source, mask);
          is_moved = !contains(kept, "transform") &&
            contains(own, "transform") && follow_parent(target, source);
          if(!is_moved && values && contains(own, "transform") &&
              !contains(kept, "transform")) {
            index_unchanged();
            if(auto place = follow_nested(
                context, id, source, values->m_header.m_transform)) {
              target.m_header.m_transform = *place;
              is_moved = true;
            }
          }
          for(auto& name : own) {
            add_name(kept, name);
          }
          is_laid_out = has_own_mask(id, source);
        }
        if(is_set(mask, ChangeMask::GEOMETRY) && has_own_end(node, kept)) {
          for(auto& name : LINE_PROPERTIES) {
            add_name(kept, name);
          }
        }
        auto is_assigned = values && assign(target, *values,
          mask & PROPERTY_CHANGES, id == context.m_root, kept, false);
        if(is_assigned && contains(kept, "rangedStyles")) {
          keep_run_styles(target, node, find_original(id), *values,
            find_unchanged(source));
        }
        if(values && is_set(mask, ChangeMask::TRANSFORM) &&
            !contains(kept, "transform")) {
          index_unchanged();
          if(auto place = follow_plain(
              context, id, source, values->m_header.m_transform)) {
            target.m_header.m_transform = *place;
            is_assigned = is_assigned || *place != node.m_header.m_transform;
          }
        }
        if(is_assigned && is_set(mask, ChangeMask::TRANSFORM) &&
            m_is_following_layouts && !m_is_placing &&
            !node.get_reference() && is_background(source) &&
            is_in_padding(id) && is_in_other_frame(context, id, source) &&
            target.m_header.m_transform != node.m_header.m_transform) {
          if(auto framed = follow_framed_copy(id, source,
              target.m_header.m_transform)) {
            target.m_header.m_transform = *framed;
          }
        }
        if(values && !is_laid_out &&
            is_set(mask, ChangeMask::ROLES | ChangeMask::GEOMETRY) &&
            copy_mask(target, *values, find_unchanged(source),
              get_overrides(context))) {
          is_assigned = true;
        }
        if(!is_assigned && !is_moved) {
          return std::nullopt;
        }
        if(values && is_set(mask, ChangeMask::ROLES) &&
            !contains(kept, MARGIN_PROPERTY)) {
          follow_margins(context, source, node, target);
        }
        if(std::any_of(node.m_children.begin(), node.m_children.end(),
            [&] (const auto& child) {
              return !can_contain(target.m_payload,
                m_document->get(child).get_kind());
            })) {
          target.m_payload = node.m_payload;
        }
        if(target.m_header == node.m_header &&
            target.m_payload == node.m_payload) {
          return std::nullopt;
        }
        return target;
      }

      std::optional<Node> make_placed(const Context& context,
          const NodeId& id, const NodeId& source) {
        auto node = m_document->find(id);
        if(!node || !m_document->find(source)) {
          return std::nullopt;
        } else if(auto reference = node->get_reference()) {
          if(!reference->m_transform) {
            return std::nullopt;
          }
          return make_followed(context, id, source);
        }
        auto target = make_synced(context, id, source, ChangeMask::TRANSFORM);
        auto& placed = m_document->get(source).m_header.m_transform;
        if(!target || target->m_header.m_transform != placed ||
            target->m_header.m_transform == node->m_header.m_transform) {
          return target;
        }
        if(is_background(source) && is_in_padding(id) &&
            is_in_other_frame(context, id, source) &&
            !has_sources_in_place(id)) {
          target->m_header.m_transform = node->m_header.m_transform;
        } else {
          target->m_header.m_transform = place_along_stack(id, source, placed);
        }
        if(target->m_header == node->m_header &&
            target->m_payload == node->m_payload) {
          return std::nullopt;
        }
        return target;
      }

      bool is_padded(const NodeId& id) const {
        auto resolution = resolve_reference(m_document->get_nodes(), id);
        auto source =
          m_document->find(resolution ? resolution->m_source : id);
        auto group = source ? source->get_group() : nullptr;
        return group && !group->m_stack && group->m_padding &&
          group->m_padding->m_has_background &&
          group->m_padding->m_is_content_aware;
      }

      bool is_fitted(const NodeId& id) const {
        auto resolution = resolve_reference(m_document->get_nodes(), id);
        auto source =
          m_document->find(resolution ? resolution->m_source : id);
        auto group = source ? source->get_group() : nullptr;
        return group && has_fitted_background(*group);
      }

      template<typename F>
      void for_each_padded(const NodeId& id, F&& f) const {
        auto current = id;
        for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
          auto node = m_document->find(current);
          if(!node) {
            return;
          }
          if(is_padded(current)) {
            f(current);
          }
          current = node->m_parent;
        }
      }

      void note_padded(const NodeId& id) {
        auto pending = std::vector<NodeId>();
        for_each_padded(id, [&] (const auto& padded) {
          pending.push_back(padded);
        });
        while(!pending.empty()) {
          auto padded = pending.back();
          pending.pop_back();
          auto tree = find_tree(padded);
          if(!m_followed_paddings.insert(padded).second ||
              !is_definition(tree)) {
            continue;
          }
          for(auto& dependent : get_dependents(tree)) {
            if(dependent.m_kind == ContextKind::MAIN) {
              continue;
            }
            for(auto& child : m_document->get(padded).m_children) {
              for(auto& copy : get_materialized_copies(dependent, child)) {
                auto node = m_document->find(copy);
                if(node && is_padded(node->m_parent) &&
                    m_padded.insert(node->m_parent).second) {
                  pending.push_back(node->m_parent);
                }
              }
            }
          }
        }
      }

      bool adopt_frame(const Context& context, const NodeId& id,
          const NodeId& source, ChangeMask mask) {
        if(context.m_kind == ContextKind::MAIN ||
            !is_set(mask, LAYOUT_CHANGES) || !m_document->find(id) ||
            !is_in_other_frame(context, id, source)) {
          return false;
        }
        auto group = m_document->get(id).m_parent;
        auto frame = m_document->get(source).m_parent;
        if(!is_padded(group) || get_source(context, group) != frame ||
            contains(get_overridden(context, group), "transform") ||
            is_resized(context, group)) {
          return false;
        }
        auto background = m_document->get(group).m_children.front();
        auto content = std::vector<NodeId>(
          m_document->get(group).m_children.begin() + 1,
          m_document->get(group).m_children.end());
        if(std::ranges::all_of(content, [&] (const auto& child) {
              return m_document->get(child).get_reference() != nullptr;
            })) {
          return false;
        }
        index_unchanged();
        auto shift = find_parent_shift(context, group, frame);
        auto is_adopted = true;
        for(auto& child : content) {
          is_adopted = adopt_place(context, child) && is_adopted;
        }
        auto background_source = get_source(context, background);
        if(is_adopted) {
          adopt_place(context, background);
        } else if(id == background &&
            !m_document->get(background).get_reference()) {
          if(auto place = follow_framed_copy(background, background_source,
              get_transform(*m_document, background_source))) {
            follow_place(context, background, *place);
          }
        }
        follow_place(context, group, make_translation(shift.m_x, shift.m_y) *
          get_transform(*m_document, frame));
        m_adopted_frames.insert(group);
        m_adoptions.push_back(Adoption(context, group, frame, shift));
        return true;
      }

      void settle_adopted() {
        for(auto& [context, group, source, shift] :
            std::exchange(m_adoptions, {})) {
          auto node = m_document->find(group);
          if(!node || node->m_children.empty() ||
              !m_document->find(source)) {
            continue;
          }
          auto& children = node->m_children;
          for(auto& child :
              std::vector<NodeId>(children.begin() + 1, children.end())) {
            if(!m_document->get(child).m_children.empty()) {
              adopt_place(context, child);
            }
          }
          if(!m_adopted_frames.contains(m_document->get(group).m_parent)) {
            follow_place(context, group,
              make_translation(shift.m_x, shift.m_y) *
                get_transform(*m_document, source));
          }
        }
      }

      void propagate_sources() {
        while(!m_sources.empty() || !m_adoptions.empty()) {
          while(!m_sources.empty()) {
            auto event = m_sources.front();
            m_sources.pop_front();
            propagate(event);
          }
          settle_adopted();
        }
      }

      Point find_parent_shift(const Context& context, const NodeId& id,
          const NodeId& source) const {
        auto offset = find_frame_offset(context, id, true, 0);
        if(!offset || has_adopted_frame(context, id, source)) {
          return Point();
        }
        auto place = find_former_transform(id) *
          make_translation(offset->m_x, offset->m_y);
        auto source_place = find_former_transform(source);
        auto shift = Point(
          place.m_tx - source_place.m_tx, place.m_ty - source_place.m_ty);
        auto rest = make_translation(shift.m_x, shift.m_y);
        if(is_near(rest, Matrix())) {
          return Point();
        }
        auto parent = m_document->get(id).m_parent;
        auto source_parent = m_document->get(source).m_parent;
        for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
          if(parent.is_nil() || parent == context.m_root ||
              source_parent.is_nil()) {
            break;
          }
          auto inverse =
            Rellu::invert(find_former_transform(source_parent));
          if(!inverse) {
            break;
          }
          rest = *inverse * find_former_transform(parent) * rest;
          if(is_near(rest, Matrix())) {
            return shift;
          }
          parent = m_document->get(parent).m_parent;
          source_parent = m_document->get(source_parent).m_parent;
        }
        return Point();
      }

      bool has_adopted_frame(const Context& context, const NodeId& id,
          const NodeId& source) const {
        auto& parent = m_document->get(id).m_parent;
        auto& source_parent = m_document->get(source).m_parent;
        if(parent.is_nil() || parent == context.m_root ||
            source_parent.is_nil()) {
          return true;
        }
        return is_near(get_transform(*m_document, parent),
            get_transform(*m_document, source_parent)) &&
          !is_near(find_former_transform(parent),
            find_former_transform(source_parent));
      }

      bool adopt_place(const Context& context, const NodeId& id) {
        auto source = get_source(context, id);
        auto values =
          source.is_nil() ? std::nullopt : resolve(*m_document, source);
        if(!values || has_own_layout(context, id, *values)) {
          return false;
        }
        index_unchanged();
        auto offset = find_frame_offset(context, id, false, 0);
        if(!offset) {
          offset = find_frame_offset(context, id, true, 0);
        }
        if(!offset) {
          offset = find_former_offset(context, id, source);
        }
        follow_place(context, id, get_transform(*m_document, source) *
          make_translation(-offset->m_x, -offset->m_y));
        return true;
      }

      Matrix find_place(const NodeId& id, bool is_former) const {
        return is_former ?
          find_former_transform(id) : get_transform(*m_document, id);
      }

      NodeId find_first_item(const NodeId& id, bool is_former) const {
        auto rendered = find_rendered_node(*m_document, id);
        auto group = rendered ? rendered->get_group() : nullptr;
        if(!group || !group->m_stack) {
          return NodeId();
        }
        auto is_horizontal =
          group->m_stack->m_orientation == Orientation::HORIZONTAL;
        auto item = NodeId();
        auto start = 0.0;
        auto& children = m_document->get(id).m_children;
        for(auto i = std::size_t(has_background(*group) ? 1 : 0);
            i < children.size(); ++i) {
          auto child = find_rendered_node(*m_document, children[i]);
          if(!child || !child->m_header.m_is_visible) {
            continue;
          }
          auto place = find_place(children[i], is_former);
          auto position = is_horizontal ? place.m_tx : place.m_ty;
          if(item.is_nil() || position < start) {
            item = children[i];
            start = position;
          }
        }
        return item;
      }

      std::optional<Point> find_frame_offset(const Context& context,
          const NodeId& id, bool is_former, int depth) const {
        auto rendered = find_rendered_node(*m_document, id);
        auto group = rendered ? rendered->get_group() : nullptr;
        auto& children = m_document->get(id).m_children;
        if(!group || children.empty() || depth == MAXIMUM_DEPTH) {
          return Point();
        }
        auto layers = std::vector<NodeId>();
        if(group->m_stack) {
          auto item = find_first_item(id, is_former);
          if(item.is_nil() || get_source(context, item) !=
              find_first_item(get_source(context, id), is_former)) {
            return std::nullopt;
          }
          layers.push_back(item);
        } else {
          layers.assign(
            children.begin() + (has_background(*group) ? 1 : 0),
            children.end());
          if(group->m_repeat_grid && layers.size() > 1) {
            layers.resize(1);
          }
        }
        auto offset = std::optional<Point>();
        for(auto& layer : layers) {
          auto source = get_source(context, layer);
          auto values =
            source.is_nil() ? std::nullopt : resolve(*m_document, source);
          if(!values || has_own_layout(context, layer, *values)) {
            continue;
          }
          auto inner =
            find_frame_offset(context, layer, is_former, depth + 1);
          if(!inner) {
            continue;
          }
          auto place = find_place(layer, is_former) *
            make_translation(inner->m_x, inner->m_y);
          auto source_place = find_place(source, is_former);
          auto shift = Point(place.m_tx - source_place.m_tx,
            place.m_ty - source_place.m_ty);
          if(!offset) {
            offset = shift;
          } else if(!is_near(shift.m_x, offset->m_x) ||
              !is_near(shift.m_y, offset->m_y)) {
            return std::nullopt;
          }
        }
        return offset;
      }

      Point find_former_offset(const Context& context, const NodeId& id,
          const NodeId& source) const {
        auto inverse = Rellu::invert(find_former_transform(id));
        if(!inverse) {
          return Point();
        }
        auto offset = *inverse * find_former_frame(
          context, m_document->get(id).m_parent,
          m_document->get(source).m_parent) * find_former_transform(source);
        return Point(offset.m_tx, offset.m_ty);
      }

      Matrix find_former_frame(const Context& context, const NodeId& group,
          const NodeId& source) const {
        if(auto offset = find_frame_offset(context, group, true, 0)) {
          return make_translation(offset->m_x, offset->m_y);
        }
        auto inverse = Rellu::invert(find_former_transform(group));
        if(!inverse) {
          return Matrix();
        }
        auto frame = *inverse * find_former_transform(source);
        if(auto axis = find_stack_axis(group)) {
          auto place = find_former_transform(
            m_document->get(group).m_children.front());
          auto source_place = find_former_transform(
            m_document->get(source).m_children.front());
          if(*axis == Orientation::HORIZONTAL) {
            frame.m_tx = place.m_tx - source_place.m_tx;
          } else {
            frame.m_ty = place.m_ty - source_place.m_ty;
          }
        }
        return frame;
      }

      void follow_place(
          const Context& context, const NodeId& id, const Matrix& transform) {
        if(get_transform(*m_document, id) == transform) {
          return;
        }
        note_previous(id, ChangeMask::TRANSFORM);
        set_place(id, transform);
        if(context.m_kind == ContextKind::STATE) {
          m_sources.push_back(Event(id, ChangeMask::TRANSFORM));
        }
      }

      void sync_copy(const Context& context, const NodeId& id,
          const NodeId& source, ChangeMask mask) {
        auto node = m_document->find(id);
        if(!node || !m_document->find(source)) {
          return;
        }
        if(m_kept_places.contains(id)) {
          mask = mask & static_cast<ChangeMask>(
            ~static_cast<std::uint32_t>(ChangeMask::TRANSFORM));
        }
        if(m_kept_layers.contains(id)) {
          mask = mask & static_cast<ChangeMask>(
            ~static_cast<std::uint32_t>(
              ChangeMask::TRANSFORM | ChangeMask::GEOMETRY));
        }
        if(is_set(mask, ChangeMask::ROLES)) {
          resize_unlinked(context, id, source);
          node = m_document->find(id);
        }
        auto is_changed = false;
        auto previous =
          is_set(mask, ChangeMask::CHILDREN | ChangeMask::ROLES) ?
          m_document->get_nodes().get_record(id) : nullptr;
        auto is_emptied = is_set(mask, ChangeMask::CHILDREN) &&
          m_document->get(source).m_children.empty();
        if(is_emptied) {
          is_changed = sync_structure(context, id, source);
          node = m_document->find(id);
        }
        if(is_set(mask, ChangeMask::TRANSFORM) && node->get_reference() &&
            node->get_reference()->m_transform) {
          is_changed = follow_transform(context, id, source, mask) ||
            is_changed;
        }
        if(is_set(mask, PROPERTY_CHANGES) && !node->get_reference()) {
          if(auto target = make_synced(context, id, source, mask)) {
            note_previous(id, mask);
            write(*m_document, *m_transaction, id, *target);
            is_changed = true;
          }
        }
        if(!is_changed && is_set(mask, ChangeMask::TRANSFORM)) {
          note_kept(id, source);
        }
        if(is_set(mask, ChangeMask::ROLES) && !is_emptied) {
          is_changed = follow_grid(context, id, source) || is_changed;
        }
        if(is_set(mask, ChangeMask::CHILDREN) && !is_emptied) {
          is_changed = sync_structure(context, id, source) || is_changed;
        }
        if(previous) {
          is_changed =
            settle_margins(context, source, *previous) || is_changed;
        }
        if(is_set(mask, ChangeMask::ROLES) && is_made_stack(source)) {
          m_stacked_copies.push_back(StackedCopy(context, id, source));
        }
        is_changed = adopt_frame(context, id, source, mask) || is_changed;
        if(is_changed && m_is_following_layouts &&
            context.m_kind != ContextKind::MAIN &&
            is_set(mask, LAYOUT_CHANGES | ChangeMask::TEXT)) {
          for_each_padded(id, [&] (const auto& padded) {
            m_padded.insert(padded);
          });
          note_padded(id);
        }
        if(is_changed && context.m_kind == ContextKind::STATE) {
          m_sources.push_back(Event(id, mask));
        }
      }

      bool holds_own_layout(const Context& context, const NodeId& id) const {
        auto source = get_source(context, id);
        auto values =
          source.is_nil() ? std::nullopt : resolve(*m_document, source);
        return !values || has_own_layout(context, id, *values) ||
          std::ranges::any_of(
            m_document->get(id).m_children, [&] (const auto& child) {
              return holds_own_layout(context, child);
            });
      }

      bool is_arranged_alike(const Context& context, const NodeId& id,
          const NodeId& source) const {
        auto original = m_document->find(get_source(context, id));
        return original && original->m_parent == source;
      }

      std::optional<Rect> measure_item(const NodeId& id) const {
        return get_bounds(*m_document, id, get_transform(*m_document, id),
          BoundsType::LAYOUT, *m_measurer);
      }

      std::optional<Margins> measure_padding(const NodeId& id) const {
        auto& children = m_document->get(id).m_children;
        auto background = measure_item(children.front());
        auto content = std::optional<Rect>();
        for(auto& child : children | std::views::drop(1)) {
          auto shown = resolve(*m_document, child);
          auto bounds = measure_item(child);
          if(!bounds || !shown || !shown->m_header.m_is_visible) {
            continue;
          }
          if(!background || !background->intersects(*bounds)) {
            return std::nullopt;
          }
          accumulate(content, *bounds);
        }
        if(!content) {
          return std::nullopt;
        }
        return Margins(content->get_top() - background->get_top(),
          background->get_right() - content->get_right(),
          background->get_bottom() - content->get_bottom(),
          content->get_left() - background->get_left());
      }

      std::map<NodeId, double> measure_margins(
          const NodeId& id, const Stack& stack) const {
        auto is_vertical = stack.m_orientation == Orientation::VERTICAL;
        auto margins = std::map<NodeId, double>();
        auto previous = NodeId();
        auto end = 0.0;
        for(auto& child : m_document->get(id).m_children |
            std::views::drop(stack.m_has_background ? 1 : 0) |
            std::views::reverse) {
          auto shown = resolve(*m_document, child);
          auto bounds = measure_item(child);
          if(!bounds || !shown || !shown->m_header.m_is_visible) {
            continue;
          }
          if(!previous.is_nil()) {
            auto start = is_vertical ? bounds->get_top() : bounds->get_left();
            auto current = get_item_margin(*m_document, previous);
            if(!current || !is_near(*current, start - end)) {
              margins.emplace(previous, start - end);
            }
          }
          previous = child;
          end = is_vertical ? bounds->get_bottom() : bounds->get_right();
        }
        return margins;
      }

      bool order_own_items(const Context& context, const NodeId& id,
          const NodeId& source, const Stack& stack) {
        auto is_vertical = stack.m_orientation == Orientation::VERTICAL;
        auto items = std::vector(m_document->get(id).m_children);
        if(stack.m_has_background && !items.empty()) {
          items.erase(items.begin());
        }
        std::ranges::reverse(items);
        auto intervals =
          std::unordered_map<NodeId, std::pair<double, double>>();
        for(auto& item : items) {
          auto shown = resolve(*m_document, item);
          auto bounds = measure_item(item);
          if(bounds && shown && shown->m_header.m_is_visible) {
            intervals.emplace(item, is_vertical ?
              std::pair(bounds->get_top(), bounds->get_bottom()) :
              std::pair(bounds->get_left(), bounds->get_right()));
          }
        }
        auto is_before = [&] (const auto& left, const auto& right) {
          return left.second < right.first ||
            is_near(left.second, right.first);
        };
        auto count = m_document->get(id).m_children.size();
        auto is_changed = false;
        for(auto& item : std::vector(items) | std::views::reverse) {
          auto interval = intervals.find(item);
          if(interval == intervals.end() ||
              is_arranged_alike(context, item, source)) {
            continue;
          }
          auto index = static_cast<std::size_t>(
            std::ranges::find(items, item) - items.begin());
          auto position = index;
          for(auto i = index + 1; i != items.size(); ++i) {
            auto next = intervals.find(items[i]);
            if(next == intervals.end()) {
              continue;
            } else if(!is_before(next->second, interval->second)) {
              break;
            }
            position = i;
          }
          if(position == index) {
            continue;
          }
          std::rotate(items.begin() + index, items.begin() + index + 1,
            items.begin() + position + 1);
          m_transaction->move(item, id, count - position - 1);
          is_changed = true;
        }
        return is_changed;
      }

      bool is_made_stack(const NodeId& source) {
        auto former = find_unchanged(source);
        auto former_group = former ? former->get_group() : nullptr;
        auto group = m_document->get(source).get_group();
        return former_group && !former_group->m_stack && group &&
          group->m_stack;
      }

      void drop_deleted_items(
          const Context& context, const NodeId& id, const NodeId& source) {
        auto former = find_unchanged(source);
        auto former_copy = find_unchanged(id);
        if(!former || !former_copy) {
          return;
        }
        auto reference = former_copy->get_reference();
        if(reference && !reference->m_has_children) {
          return;
        }
        auto deleted = std::unordered_set<NodeId>(
          former->m_children.begin(), former->m_children.end());
        for(auto& child : former_copy->m_children) {
          deleted.erase(get_source(context, child));
        }
        if(deleted.empty()) {
          return;
        }
        for(auto& item : std::vector(m_document->get(id).m_children)) {
          auto item_source = get_source(context, item);
          if(!m_document->find(item_source) || find_unchanged(item_source)) {
            continue;
          }
          auto is_dropped = false;
          for(auto& child : std::vector(m_document->get(item).m_children)) {
            if(deleted.contains(get_source(context, child)) &&
                !find_unchanged(child)) {
              remove_copy(context, child);
              is_dropped = true;
            }
          }
          if(is_dropped) {
            record_structure(context, item, item_source);
            m_sources.push_back(Event(item, ChangeMask::CHILDREN));
          }
        }
      }

      bool is_background_kept(const Context& context, const NodeId& id,
          const NodeId& source) const {
        auto& children = m_document->get(id).m_children;
        auto& sources = m_document->get(source).m_children;
        return !children.empty() && !sources.empty() &&
          get_source(context, children.front()) == sources.front();
      }

      bool has_own_arrangement(const Context& context, const NodeId& id,
          const NodeId& source, const Stack& stack) const {
        auto& children = m_document->get(id).m_children;
        return std::ranges::any_of(children, [&] (const auto& child) {
          return !is_arranged_alike(context, child, source);
        }) || stack.m_has_background && !children.empty() &&
          (!is_background_kept(context, id, source) ||
            holds_own_layout(context, children.front()));
      }

      void settle_made_stacks() {
        for(auto& copy : std::exchange(m_stacked_copies, {})) {
          if(m_document->find(copy.m_id) && m_document->find(copy.m_source)) {
            settle_made_stack(copy.m_context, copy.m_id, copy.m_source);
          }
        }
      }

      void settle_made_stack(
          const Context& context, const NodeId& id, const NodeId& source) {
        drop_deleted_items(context, id, source);
        auto resolved = resolve(*m_document, id);
        auto group = resolved ? resolved->get_group() : nullptr;
        if(!group || !group->m_stack ||
            !has_own_arrangement(context, id, source, *group->m_stack)) {
          return;
        }
        auto stack = *group->m_stack;
        auto properties = std::vector<std::string_view>();
        if(stack.m_has_background) {
          auto shown =
            resolve(*m_document, m_document->get(id).m_children.front());
          auto padding = shown && can_be_background(*shown) ?
            measure_padding(id) : std::nullopt;
          if(padding && !is_near(stack.m_padding, *padding)) {
            stack.m_padding = *padding;
            properties.push_back(PADDING_PROPERTY);
          } else if(!padding && !is_background_kept(context, id, source)) {
            stack.m_has_background = false;
            properties.push_back(BACKGROUND_PROPERTY);
          }
        }
        if(order_own_items(context, id, source, stack)) {
          m_sources.push_back(Event(id, ChangeMask::CHILDREN));
        }
        auto margins = measure_margins(id, stack);
        if(properties.empty() && margins.empty()) {
          return;
        }
        materialize_reference(*m_document, *m_transaction, id);
        for(auto& property : properties) {
          record_property(context, {id}, property);
        }
        auto spaced = std::vector<NodeId>();
        for(auto& entry : margins) {
          if(m_document->find(get_source(context, entry.first))) {
            spaced.push_back(entry.first);
          }
        }
        record_property(context, spaced, MARGIN_PROPERTY);
        auto payload = *m_document->get(id).get_group();
        payload.m_stack->m_has_background = stack.m_has_background;
        payload.m_stack->m_padding = stack.m_padding;
        for(auto& entry : margins) {
          payload.m_stack->m_spacing.insert_or_assign(
            entry.first, entry.second);
        }
        m_transaction->replace_payload(id, std::move(payload));
        m_sources.push_back(Event(id, ChangeMask::ROLES));
      }

      void note_kept(const NodeId& id, const NodeId& source) {
        auto& parent = m_document->get(id).m_parent;
        if(!m_document->find(parent) || !is_padded(parent)) {
          return;
        }
        auto& background = m_document->get(parent).m_children.front();
        auto reference = m_document->get(background).get_reference();
        if(id == background || !reference || reference->m_transform) {
          return;
        }
        index_unchanged();
        auto is_moved = [&] (const NodeId& id) {
          return m_document->find(id) && !is_near(
            find_former_transform(id), get_transform(*m_document, id));
        };
        if(is_moved(source) && is_moved(reference->m_source)) {
          m_reshaped.insert(id);
        }
      }

      void note_placement(const NodeId& id) {
        auto unplaced = IdSet();
        note_placement(id, unplaced);
      }

      void note_placement(const NodeId& id, IdSet& unplaced) {
        auto child = NodeId();
        auto current = id;
        for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
          if(unplaced.contains(current)) {
            return;
          }
          auto node = m_document->find(current);
          if(!node) {
            return;
          }
          if(node->m_parent.is_nil()) {
            break;
          }
          if(current != id && get_instance_role(*node)) {
            return;
          }
          child = current;
          current = node->m_parent;
        }
        if(!is_definition(current)) {
          for(auto node = m_document->find(id);
              node && unplaced.insert(node->get_id());) {
            node = m_document->find(node->m_parent);
          }
          return;
        }
        auto& placement = m_placements[current];
        if(child.is_nil()) {
          placement.m_is_whole = true;
        } else if(placement.m_members.insert(child)) {
          placement.m_children.push_back(child);
        }
      }

      void note_expanded(const NodeId& root, const IdSet& inserted,
          const TextMeasurer& measurer, IdSet& unplaced) {
        auto node = m_document->find(root);
        auto group = node ? node->get_group() : nullptr;
        if(!group || !group->m_padding || !group->m_padding->m_has_background ||
            !group->m_padding->m_is_content_aware || !is_definition(root)) {
          return;
        }
        auto layers = std::vector<NodeId>();
        auto bounds = std::optional<Rect>();
        auto expanded = std::optional<Rect>();
        for(auto& child : node->m_children | std::views::drop(1)) {
          auto extent = get_bounds(*m_document, child,
            get_transform(*m_document, child), BoundsType::GEOMETRY, measurer);
          if(extent) {
            accumulate(expanded, *extent);
          }
          if(inserted.contains(child)) {
            continue;
          }
          layers.push_back(child);
          if(extent) {
            accumulate(bounds, *extent);
          }
        }
        if(bounds && expanded &&
            !is_near(bounds->get_size(), expanded->get_size())) {
          for(auto& layer : layers) {
            note_placement(layer, unplaced);
          }
        }
      }

      std::optional<Extent> get_tree_extent(const NodeId& tree) const {
        if(auto master = m_masters.find(tree); master != m_masters.end()) {
          if(auto component = find_component(master->second)) {
            return Extent(component->m_size, Margins());
          }
        } else if(auto entry = m_states.find(tree);
            entry != m_states.end()) {
          if(auto state = find_state(Context(ContextKind::STATE, tree,
              entry->second.first, entry->second.second))) {
            return Extent(state->m_size, state->m_overflow);
          }
        }
        return std::nullopt;
      }

      std::optional<Extent> get_extent(const Context& context) const {
        if(context.m_kind == ContextKind::STATE) {
          return get_tree_extent(context.m_root);
        } else if(context.m_kind == ContextKind::COPY) {
          if(auto copy = find_copy(context.m_root)) {
            return Extent(copy->m_size, copy->m_overflow);
          }
        } else if(auto role = get_instance_role(
            m_document->get(context.m_root))) {
          return Extent(role->m_size, role->m_overflow);
        }
        return std::nullopt;
      }

      void lay_out(const NodeId& tree, const Placement& placement,
          const TextMeasurer& measurer) {
        auto original = get_tree_extent(tree);
        if(!original || !m_document->find(tree)) {
          return;
        }
        auto dependents = get_dependents(tree);
        auto bounds = std::optional<Rect>();
        auto layouts = std::map<std::pair<double, double>, Document>();
        auto caches = std::map<std::pair<double, double>, BoundsCache>();
        auto jobs = std::vector<LayoutJob>();
        for(auto& dependent : dependents) {
          auto extent = get_extent(dependent);
          if(dependent.m_kind == ContextKind::MAIN || !extent ||
              has_same_layout(*extent, *original)) {
            continue;
          }
          auto growth = subtract(subtract(extent->m_size, original->m_size),
            subtract(get_total(extent->m_overflow),
              get_total(original->m_overflow)));
          if(std::abs(growth.m_width) <= SIZE_TOLERANCE) {
            growth.m_width = 0;
          }
          if(std::abs(growth.m_height) <= SIZE_TOLERANCE) {
            growth.m_height = 0;
          }
          auto offset = Point(
            extent->m_overflow.m_left - original->m_overflow.m_left,
            extent->m_overflow.m_top - original->m_overflow.m_top);
          if(!bounds) {
            bounds = get_local_bounds(
              *m_document, tree, BoundsType::GEOMETRY, measurer);
            if(!bounds) {
              return;
            }
          }
          auto target = Rect(bounds->m_x, bounds->m_y,
            bounds->m_width + growth.m_width,
            bounds->m_height + growth.m_height);
          if(target.m_width <= 0 || target.m_height <= 0) {
            continue;
          }
          jobs.push_back(LayoutJob(&dependent,
            std::pair(growth.m_width, growth.m_height), target, offset));
        }
        if(jobs.empty()) {
          return;
        }
        prepare_inverses(jobs);
        m_former_layouts = FormerLayouts(tree);
        m_shown_sources.clear();
        auto measurements = std::unordered_map<
          std::size_t, std::vector<std::pair<Text, Rect>>>();
        auto cached_measurer = TextMeasurer([&] (const auto& text) {
          auto& entries = measurements[
            std::hash<std::u16string_view>()(*text.m_content)];
          for(auto& entry : entries) {
            if(entry.first == text) {
              return entry.second;
            }
          }
          auto measured = measurer(text);
          entries.emplace_back(text, measured);
          return measured;
        });
        for(auto& job : jobs) {
          auto [layout, is_new] = layouts.try_emplace(job.m_growth);
          if(is_new) {
            make_layout(layout->second, tree, *bounds, job.m_target,
              cached_measurer);
          }
          m_former_layouts.m_growth = job.m_growth;
          auto memo = BoundsMemo(layout->second, caches[job.m_growth]);
          auto children = placement.m_is_whole ?
            m_document->get(tree).m_children : placement.m_children;
          for(auto& child : children) {
            place_copies(*job.m_context, layout->second, child, job.m_offset,
              cached_measurer, 0);
          }
        }
        m_prepared_inverses.clear();
        m_former_layouts = FormerLayouts();
        m_shown_sources.clear();
      }

      const Document* find_former_layout(const TextMeasurer& measurer) {
        auto& tree = m_former_layouts.m_tree;
        auto former = tree.is_nil() ? nullptr : find_former(tree);
        if(!former && !tree.is_nil() && !is_inserted(tree)) {
          former = m_document->find(tree);
        }
        if(!former) {
          return nullptr;
        }
        auto [layout, is_new] =
          m_former_layouts.m_layouts.try_emplace(m_former_layouts.m_growth);
        if(is_new) {
          auto header = NodeHeader();
          header.m_id = tree;
          auto payload =
            former->get_group() ? *former->get_group() : Group();
          payload.m_component_instance = ComponentInstance();
          auto transaction = Transaction(layout->second);
          transaction.append(NodeId(), std::move(header), std::move(payload));
          copy_former_children(transaction, *former, tree, 0);
          auto bounds = get_local_bounds(
            layout->second, tree, BoundsType::GEOMETRY, measurer);
          if(bounds) {
            auto& growth = m_former_layouts.m_growth;
            auto target = Rect(bounds->m_x, bounds->m_y,
              bounds->m_width + growth.first, bounds->m_height + growth.second);
            if(target.m_width > 0 && target.m_height > 0) {
              resize_nodes(layout->second, transaction, {tree},
                make_rect_mapping(*bounds, target), ResizeRule::RESPONSIVE,
                false, measurer);
            }
          }
          transaction.commit();
        }
        return &layout->second;
      }

      void copy_former_children(Transaction& transaction, const Node& node,
          const NodeId& copy, int depth) const {
        if(depth == MAXIMUM_DEPTH) {
          return;
        }
        for(auto& child : node.m_children) {
          auto former = find_former(child);
          if(!former) {
            former = m_document->find(child);
          }
          if(!former) {
            continue;
          } else if(!former->get_reference()) {
            auto header = former->m_header;
            transaction.append(copy, std::move(header), former->m_payload);
            copy_former_children(transaction, *former, child, depth + 1);
          } else if(auto resolved = resolve(*m_document, child)) {
            auto header = resolved->m_header;
            header.m_id = child;
            header.m_transform = find_former_transform(child);
            transaction.append(
              copy, std::move(header), std::move(resolved->m_payload));
            copy_children(transaction, child, child, false, depth + 1);
          }
        }
      }

      Matrix keep_apart(const NodeId& id, const NodeId& source,
          const Matrix& transform, const TextMeasurer& measurer) {
        index_unchanged();
        auto current = get_transform(*m_document, id);
        auto place = get_transform(*m_document, source);
        if(is_near(transform, current) || find_stack_axis(id) ||
            is_inserted(id) || is_inserted(source) ||
            find_former_parent(id) != m_document->get(id).m_parent ||
            find_former_parent(source) != m_document->get(source).m_parent ||
            !is_near(find_former_transform(id), current) ||
            !is_near(find_former_transform(source), place)) {
          return transform;
        }
        auto layout = find_former_layout(measurer);
        auto former = layout ? layout->find(source) : nullptr;
        if(!former) {
          return transform;
        }
        auto& former_place = former->m_header.m_transform;
        auto kept = transform;
        if(std::abs(former_place.m_tx - current.m_tx) >
            APART_TOLERANCE) {
          kept.m_tx += current.m_tx - former_place.m_tx;
        }
        if(std::abs(former_place.m_ty - current.m_ty) >
            APART_TOLERANCE) {
          kept.m_ty += current.m_ty - former_place.m_ty;
        }
        return kept;
      }

      std::vector<Inverse> make_inverses(
          const std::vector<const Context*>& contexts) const {
        auto inverses = std::vector<Inverse>(contexts.size());
        std::transform(std::execution::par, contexts.begin(), contexts.end(),
          inverses.begin(), [&] (const auto& context) {
            return make_inverse(*context);
          });
        return inverses;
      }

      void prepare_inverses(const std::vector<LayoutJob>& jobs) {
        auto contexts = std::vector<const Context*>();
        for(auto& job : jobs) {
          if(!m_inverses.contains(job.m_context->m_root) &&
              !m_mirrors.contains(job.m_context->m_root)) {
            contexts.push_back(job.m_context);
          }
        }
        auto inverses = make_inverses(contexts);
        for(auto i = std::size_t(0); i != contexts.size(); ++i) {
          m_prepared_inverses.emplace(
            contexts[i]->m_root, std::move(inverses[i]));
        }
      }

      void make_layout(Document& layout, const NodeId& tree,
          const Rect& bounds, const Rect& target,
          const TextMeasurer& measurer) const {
        auto& node = m_document->get(tree);
        auto header = NodeHeader();
        header.m_id = tree;
        auto payload = node.get_group() ? *node.get_group() : Group();
        payload.m_component_instance = ComponentInstance();
        auto transaction = Transaction(layout);
        transaction.append(NodeId(), std::move(header), std::move(payload));
        copy_children(transaction, tree, tree, true, 0);
        resize_nodes(layout, transaction, {tree},
          make_rect_mapping(bounds, target), ResizeRule::RESPONSIVE, false,
          measurer);
        transaction.commit();
      }

      void copy_children(Transaction& transaction, const NodeId& id,
          const NodeId& copy, bool is_own, int depth) const {
        auto children = get_source_children(*m_document, id);
        if(!children || depth == MAXIMUM_DEPTH) {
          return;
        }
        for(auto& child : *children) {
          auto resolved = resolve(*m_document, child);
          if(!resolved) {
            continue;
          }
          auto is_kept = is_own && m_document->get(child).m_parent == id;
          auto header = resolved->m_header;
          header.m_id = is_kept ? child : generate_node_id();
          auto inserted = header.m_id;
          transaction.append(
            copy, std::move(header), std::move(resolved->m_payload));
          copy_children(transaction, child, inserted, is_kept, depth + 1);
        }
      }

      bool has_mirrored_layer(const NodeId& id) const {
        return std::ranges::any_of(m_document->get(id).m_children,
          [&] (const auto& child) {
            auto reference = m_document->get(child).get_reference();
            return reference && !reference->m_transform;
          });
      }

      Point find_shift(const NodeId& id, Point corner, Point overflow,
          const TextMeasurer& measurer) const {
        if(is_near(corner.m_x, 0) && is_near(corner.m_y, 0) ||
            is_padded(id) && has_mirrored_layer(id)) {
          return Point(0, 0);
        }
        auto bounds =
          get_local_bounds(*m_document, id, BoundsType::GEOMETRY, measurer);
        if(!bounds) {
          return Point(0, 0);
        }
        auto find = [] (double corner, double overflow, double start) {
          auto distance = std::abs(start);
          return distance < std::abs(start - corner) &&
            distance <= std::abs(start - corner + overflow) + SIZE_TOLERANCE ?
              -corner : 0;
        };
        return Point(find(corner.m_x, overflow.m_x, bounds->m_x),
          find(corner.m_y, overflow.m_y, bounds->m_y));
      }

      bool has_moved_content(
          const Context& context, const NodeId& copy, const NodeId& source) {
        if(!is_padded(copy) ||
            !contains(get_overridden(context, copy), "contentPadding")) {
          return false;
        }
        index_unchanged();
        return std::ranges::any_of(m_document->get(source).m_children |
          std::views::drop(1), [&] (const auto& child) {
            auto original = resolve(*m_document, child);
            return original && !is_inserted(child) && !is_near(
              find_former_transform(child), original->m_header.m_transform);
          });
      }

      Point find_kept_shift(const Context& context, const NodeId& source,
          const Document& layout, Point shift) {
        if(std::abs(shift.m_x) <= SIZE_TOLERANCE &&
            std::abs(shift.m_y) <= SIZE_TOLERANCE) {
          return shift;
        }
        index_unchanged();
        auto has_kept_layers = false;
        auto is_kept_horizontally = std::abs(shift.m_x) > SIZE_TOLERANCE;
        auto is_kept_vertically = std::abs(shift.m_y) > SIZE_TOLERANCE;
        for(auto& child : m_document->get(source).m_children) {
          auto former = find_former(child);
          auto placed = layout.find(child);
          auto original = resolve(*m_document, child);
          auto copies = get_copies(context, child);
          if(is_inserted(child) || former && former->m_parent != source ||
              !placed || !original || copies.empty() ||
              !is_near(find_former_transform(child),
                original->m_header.m_transform) ||
              has_own_layout(context, copies.front(), *original)) {
            continue;
          }
          auto& target = placed->m_header.m_transform;
          auto current = get_transform(*m_document, copies.front());
          has_kept_layers = true;
          is_kept_horizontally &= is_near(target.m_tx, current.m_tx);
          is_kept_vertically &= is_near(target.m_ty, current.m_ty);
        }
        if(has_kept_layers && is_kept_horizontally) {
          shift.m_x = 0;
        }
        if(has_kept_layers && is_kept_vertically) {
          shift.m_y = 0;
        }
        return shift;
      }

      void place_copies(const Context& context, const Document& layout,
          const NodeId& source, Point offset, const TextMeasurer& measurer,
          int depth) {
        auto placed = layout.find(source);
        if(!placed || !m_document->find(source) || depth == MAXIMUM_DEPTH) {
          return;
        }
        auto copies = get_copies(context, source);
        auto shift = Point(0, 0);
        auto is_shown = true;
        if(!copies.empty() && is_plain(*placed)) {
          if(auto bounds = get_local_bounds(
              layout, source, BoundsType::GEOMETRY, measurer)) {
            if(placed->get_shape()) {
              is_shown = place_compound(context, copies, source, layout,
                offset, *bounds, measurer);
            } else if(!has_moved_content(context, copies.front(), source)) {
              auto overflow = depth == 0 ? offset : Point(0, 0);
              shift = find_shift(copies.front(), find_kept_corner(context,
                copies.front(), source, layout, bounds->get_top_left(),
                measurer), overflow, measurer);
            }
          }
        }
        if(!is_shown) {
          return;
        }
        auto is_placed = false;
        for(auto& copy : copies) {
          if(place(context, copy, source, layout, offset, shift, measurer)) {
            is_placed = true;
          } else {
            is_shown = false;
          }
        }
        if(!is_placed) {
          shift = find_kept_shift(context, source, layout, shift);
        }
        if(placed->get_shape() && !is_shown || get_instance_role(*placed)) {
          return;
        }
        auto children = m_document->get(source).m_children;
        for(auto& child : children) {
          place_copies(
            context, layout, child, shift, measurer, depth + 1);
        }
      }

      Point find_kept_corner(const Context& context, const NodeId& copy,
          const NodeId& source, const Document& layout, Point corner,
          const TextMeasurer& measurer) const {
        auto& copied = m_document->get(copy).m_children;
        auto group = layout.get(source).get_group();
        if(copied.empty() || group && group->m_mask) {
          return corner;
        }
        auto sources = std::unordered_set<NodeId>();
        for(auto& child : copied) {
          sources.insert(get_source(context, child));
        }
        auto is_missing = false;
        auto kept = std::optional<Rect>();
        for(auto& child : m_document->get(source).m_children) {
          auto placed = layout.find(child);
          if(!placed || !placed->m_header.m_is_visible) {
            continue;
          } else if(!sources.contains(child)) {
            is_missing = true;
          } else if(auto extent = get_bounds(layout, child,
              placed->m_header.m_transform, BoundsType::GEOMETRY, measurer)) {
            accumulate(kept, *extent);
          }
        }
        auto original = is_missing && kept ? get_local_bounds(
          *m_document, source, BoundsType::GEOMETRY, measurer) : std::nullopt;
        if(!original) {
          return corner;
        }
        auto find = [] (double start, double corner, double kept) {
          return std::abs(kept - start) < std::abs(corner - start) ?
            kept : corner;
        };
        return Point(find(original->m_x, corner.m_x, kept->m_x),
          find(original->m_y, corner.m_y, kept->m_y));
      }

      static bool has_own_frame(const Node& node) {
        auto group = node.get_group();
        return group && (group->m_repeat_grid || group->m_scroll_group);
      }

      static bool is_plain(const Node& node) {
        if(auto group = node.get_group()) {
          return !group->m_component_instance && !group->m_repeat_grid &&
            !group->m_scroll_group;
        }
        auto shape = node.get_shape();
        return shape &&
          std::holds_alternative<CompoundShape>(shape->m_geometry);
      }

      bool place_compound(const Context& context,
          const std::vector<NodeId>& copies, const NodeId& source,
          const Document& layout, Point offset, const Rect& bounds,
          const TextMeasurer& measurer) {
        auto original = resolve(*m_document, source);
        auto& placed = layout.get(source);
        for(auto& copy : copies) {
          auto current = get_local_bounds(
            *m_document, copy, BoundsType::GEOMETRY, measurer);
          if(!original || !current ||
              !is_near(current->get_size(), bounds.get_size())) {
            return true;
          }
        }
        for(auto& copy : copies) {
          if(has_own_layout(context, copy, *original)) {
            continue;
          }
          auto corner = get_local_bounds(*m_document, copy,
            BoundsType::GEOMETRY, measurer)->get_top_left();
          move(copy, make_translation(offset.m_x, offset.m_y) *
            placed.m_header.m_transform * make_translation(
              bounds.m_x - corner.m_x, bounds.m_y - corner.m_y));
        }
        return false;
      }

      void move(const NodeId& id, Matrix transform) {
        transform = keep_stacked(id, transform);
        if(!is_near(transform, get_transform(*m_document, id))) {
          set_transform(*m_document, *m_transaction, id, transform);
          note_placed(id);
        }
      }

      bool has_own_layout(const Context& context, const NodeId& id,
          const Node& original) const {
        if(std::ranges::any_of(get_overridden(context, id),
            [] (const auto& name) {
              return std::ranges::contains(PLACED_PROPERTIES, name) ||
                std::ranges::contains(ARRANGED_PROPERTIES, name);
            })) {
          return true;
        }
        auto role = get_instance_role(m_document->get(id));
        auto original_role = get_instance_role(original);
        return role && original_role &&
          role->m_overflow != original_role->m_overflow;
      }

      bool has_own_structure(const Context& context, const NodeId& id,
          const NodeId& source, ChangeMask mask) {
        auto group = m_document->get(id).get_group();
        return !group || !group->m_repeat_grid ||
          std::ranges::any_of(get_overridden(context, id),
            [] (const auto& name) {
              return std::ranges::contains(STRUCTURE_PROPERTIES, name);
            }) ||
          contains(find_own_layout(id, source, mask), "repeatGridStructure");
      }

      static Payload place_content(
          const Node& node, const Node& placed, Point shift) {
        static const auto names =
          Names(PLACED_PROPERTIES.begin(), PLACED_PROPERTIES.end());
        static const auto fields = [] {
          auto fields = std::vector<const Field*>();
          for(auto& field : get_fields()) {
            if(is_synced(field, PROPERTY_CHANGES, false) &&
                is_overridden(field, names)) {
              fields.push_back(&field);
            }
          }
          return fields;
        }();
        if(get_instance_role(node)) {
          return node.m_payload;
        }
        auto target = node;
        for(auto& field : fields) {
          field->m_assign(target, placed, names);
        }
        auto shape = node.get_shape();
        if(shape && is_near(
            shape->m_geometry, target.get_shape()->m_geometry)) {
          return node.m_payload;
        }
        auto text = node.get_text();
        if(text && text->m_frame != target.get_text()->m_frame) {
          edit_text(target)->m_layout = std::nullopt;
        }
        auto group = std::get_if<Group>(&target.m_payload);
        auto placed_group = placed.get_group();
        if(!group || !placed_group) {
          return target.m_payload;
        }
        if(group->m_mask && placed_group->m_mask) {
          auto& shapes = group->m_mask->m_shapes;
          auto& placed_shapes = placed_group->m_mask->m_shapes;
          for(auto i = std::size_t(0); i != shapes.size() &&
              shapes.size() == placed_shapes.size(); ++i) {
            shapes[i].m_transform = make_translation(
              shift.m_x, shift.m_y) * placed_shapes[i].m_transform;
            shapes[i].m_geometry = placed_shapes[i].m_geometry;
          }
        }
        if(group->m_scroll_group && placed_group->m_scroll_group) {
          group->m_scroll_group->m_viewport =
            placed_group->m_scroll_group->m_viewport;
        }
        return target.m_payload;
      }

      bool is_shown_as_placed(const Node& original, const Node& placed) const {
        auto role = get_instance_role(original);
        auto placed_role = get_instance_role(placed);
        return place_content(original, placed, Point(0, 0)) ==
            original.m_payload &&
          (!role || !placed_role ||
            is_near(role->m_size, placed_role->m_size));
      }

      bool is_source_shown_as_placed(const NodeId& source,
          const Node& original, const Document& layout) {
        auto& placed = layout.get(source);
        auto record = m_document->get_nodes().get_record(source);
        if(record->get_reference()) {
          return is_shown_as_placed(original, placed);
        }
        auto& shown = m_shown_sources[&layout][source];
        if(shown.m_record != record) {
          shown =
            ShownSource(std::move(record), is_shown_as_placed(original, placed));
        }
        return shown.m_is_shown;
      }

      bool are_shown_as_placed(const std::vector<NodeId>& sources,
          const Document& layout, int depth) const {
        return depth == MAXIMUM_DEPTH ||
          std::ranges::all_of(sources, [&] (const auto& id) {
            auto placed = layout.find(id);
            auto original = resolve(*m_document, id);
            return !placed || !original || is_near(
              original->m_header.m_transform, placed->m_header.m_transform) &&
              is_shown_as_placed(*original, *placed) &&
              (get_instance_role(*placed) || are_shown_as_placed(
                m_document->get(id).m_children, layout, depth + 1));
          });
      }

      bool is_in_other_frame(const Context& context, const NodeId& id,
          const NodeId& source) const {
        auto& parent = m_document->get(id).m_parent;
        auto& source_parent = m_document->get(source).m_parent;
        return parent != context.m_root && !parent.is_nil() &&
          !source_parent.is_nil() && !m_adopted_frames.contains(parent) &&
          get_transform(*m_document, parent) !=
            get_transform(*m_document, source_parent);
      }

      std::optional<Orientation> find_stack_axis(const NodeId& id) const {
        auto parent = m_document->find(m_document->get(id).m_parent);
        auto resolved =
          parent ? resolve(*m_document, parent->get_id()) : std::nullopt;
        auto group = resolved ? resolved->get_group() : nullptr;
        if(!group || !group->m_stack || group->m_stack->m_has_background &&
            parent->m_children.front() == id) {
          return std::nullopt;
        }
        return group->m_stack->m_orientation;
      }

      Matrix keep_frame(const Context& context, const NodeId& id,
          const NodeId& source, const Matrix& transform) const {
        if(!find_stack_axis(id) || is_inserted(id) || is_inserted(source)) {
          return transform;
        }
        auto offset = find_content_offset(context, id);
        if(is_near(offset.m_x, 0) && is_near(offset.m_y, 0)) {
          return transform;
        }
        return transform * make_translation(-offset.m_x, -offset.m_y);
      }

      Matrix follow_stacked(
          const NodeId& id, const NodeId& source, Matrix transform) const {
        auto axis = find_stack_axis(id);
        if(!axis) {
          return transform;
        }
        auto previous = lookup_unchanged(source);
        auto copy = lookup_unchanged(id);
        auto reference = copy ? copy->get_reference() : nullptr;
        if(!previous || previous->get_reference() || !reference ||
            !reference->m_transform) {
          return keep_stacked(id, transform);
        }
        auto& moved = previous->m_header.m_transform;
        auto& kept = *reference->m_transform;
        if(*axis == Orientation::HORIZONTAL) {
          transform.m_tx = kept.m_tx + transform.m_tx - moved.m_tx;
        } else {
          transform.m_ty = kept.m_ty + transform.m_ty - moved.m_ty;
        }
        return transform;
      }

      bool is_in_plain_group(const NodeId& id) const {
        auto parent =
          find_rendered_node(*m_document, m_document->get(id).m_parent);
        return parent && is_plain_group(*parent);
      }

      static bool is_plain_group(const Node& node) {
        auto group = node.get_group();
        return group && !group->m_stack && !group->m_repeat_grid && (
          !group->m_padding || !group->m_padding->m_is_content_aware);
      }

      NodeId find_former_parent(const NodeId& id) const {
        auto former = find_former(id);
        return (former ? former : &m_document->get(id))->m_parent;
      }

      bool is_alike(const Context& context, const NodeId& id,
          const Point& offset) const {
        auto current = id;
        auto place = find_former_transform(id) *
          make_translation(offset.m_x, offset.m_y);
        auto source = get_source(context, id);
        auto source_place = find_former_transform(source);
        while(!is_near(place, source_place)) {
          auto values = resolve(*m_document, source);
          if(!values) {
            return false;
          } else if(has_own_layout(context, current, *values)) {
            return true;
          }
          current = m_document->get(current).m_parent;
          source = m_document->get(source).m_parent;
          if(current == context.m_root || current.is_nil() ||
              get_source(context, current) != source) {
            return false;
          }
          place = find_former_transform(current) * place;
          source_place = find_former_transform(source) * source_place;
        }
        return true;
      }

      Point find_content_offset(
          const Context& context, const NodeId& id) const {
        auto source = get_source(context, id);
        auto rendered = find_rendered_node(*m_document, id);
        if(id == context.m_root || !m_document->find(source) || !rendered ||
            !is_plain_group(*rendered) || get_instance_role(*rendered)) {
          return Point();
        }
        auto& children = m_document->get(id).m_children;
        if(children.empty()) {
          return Point();
        }
        auto layer = get_source(context, children.front());
        if(m_document->find(layer) && is_near(
            find_former_transform(id), find_former_transform(source)) &&
            is_near(find_former_transform(children.front()),
              find_former_transform(layer))) {
          return Point();
        }
        auto offset = find_frame_offset(context, id, true, 0);
        if(!offset || !is_alike(context, id, *offset)) {
          return Point();
        }
        return *offset;
      }

      std::optional<Matrix> follow_plain(const Context& context,
          const NodeId& id, const NodeId& source, const Matrix& transform,
          bool is_pushed = false) const {
        if(id == context.m_root || !is_in_plain_group(id) ||
            is_inserted(id) || is_inserted(source)) {
          return std::nullopt;
        }
        auto parent = m_document->get(id).m_parent;
        auto source_parent = m_document->get(source).m_parent;
        if(get_source(context, parent) != source_parent ||
            find_former_parent(id) != parent ||
            find_former_parent(source) != source_parent) {
          return std::nullopt;
        }
        auto outer = find_content_offset(context, parent);
        auto inner = find_content_offset(context, id);
        if(is_near(outer.m_x, 0) && is_near(outer.m_y, 0) &&
            is_near(inner.m_x, 0) && is_near(inner.m_y, 0)) {
          return std::nullopt;
        }
        if(is_pushed) {
          outer = -outer;
          inner = -inner;
        }
        auto place = make_translation(outer.m_x, outer.m_y) * transform *
          make_translation(-inner.m_x, -inner.m_y);
        auto current = get_transform(*m_document, is_pushed ? source : id);
        return is_near(place, current, PLACE_PRECISION) ? current : place;
      }

      bool is_background(const NodeId& id) const {
        auto parent = m_document->find(m_document->get(id).m_parent);
        auto resolved =
          parent ? resolve(*m_document, parent->get_id()) : std::nullopt;
        auto group = resolved ? resolved->get_group() : nullptr;
        return group && group->m_padding &&
          group->m_padding->m_is_content_aware &&
          group->m_padding->m_has_background &&
          parent->m_children.size() > 1 && parent->m_children.front() == id;
      }

      NodeId find_background_around(const NodeId& id) const {
        auto node = m_document->find(id);
        for(auto depth = 0; node && depth != MAXIMUM_DEPTH; ++depth) {
          node = m_document->find(node->m_parent);
          if(!node || !node->get_group() ||
              node->get_group()->m_repeat_grid) {
            return NodeId();
          }
          if(is_background(node->get_id())) {
            return node->get_id();
          }
        }
        return NodeId();
      }

      std::vector<NodeId> find_mirrored_cells(const NodeId& id) const {
        auto path = std::vector<std::optional<std::size_t>>();
        auto length = std::size_t(0);
        auto root = id;
        auto node = m_document->find(id);
        for(auto depth = 0; node && depth != MAXIMUM_DEPTH; ++depth) {
          auto parent = m_document->find(node->m_parent);
          if(!parent) {
            break;
          }
          auto group = parent->get_group();
          if(group && group->m_repeat_grid) {
            path.push_back(std::nullopt);
            length = path.size();
            root = parent->get_id();
          } else {
            path.push_back(
              std::ranges::find(parent->m_children, node->get_id()) -
                parent->m_children.begin());
          }
          node = parent;
        }
        path.resize(length);
        auto mirrored = std::vector{root};
        for(auto& index : path | std::views::reverse) {
          auto layers = std::vector<NodeId>();
          for(auto& layer : mirrored) {
            auto& children = m_document->get(layer).m_children;
            if(!index) {
              layers.insert(layers.end(), children.begin(), children.end());
            } else if(*index < children.size()) {
              layers.push_back(children[*index]);
            }
          }
          mirrored = std::move(layers);
        }
        return mirrored;
      }

      bool has_changed_layer(const NodeId& id, const IdSet& changed) const {
        return changed.contains(id) || std::ranges::any_of(
          m_document->get(id).m_children, [&] (const auto& child) {
            return has_changed_layer(child, changed);
          });
      }

      bool is_in_own_padding(const NodeId& id) const {
        auto background = find_background_around(id);
        return !background.is_nil() && !m_document->get(
          m_document->get(background).m_parent).get_reference();
      }

      bool has_same_place(const NodeId& left, const NodeId& right) const {
        auto first = resolve(*m_document, left);
        auto second = resolve(*m_document, right);
        if(!first || !second || get_transform(*m_document, left) !=
            get_transform(*m_document, right)) {
          return false;
        }
        auto shape = first->get_shape();
        auto other = second->get_shape();
        return !shape || !other || shape->m_geometry == other->m_geometry;
      }

      bool was_background(const NodeId& id) {
        index_unchanged();
        auto find = [&] (const auto& id) {
          auto former = find_former(id);
          return former ? former : m_document->find(id);
        };
        auto parent = find(find(id)->m_parent);
        if(!parent || parent->m_children.size() < 2 ||
            parent->m_children.front() != id) {
          return false;
        }
        for(auto depth = 0; parent && parent->get_reference() &&
            depth != MAXIMUM_DEPTH; ++depth) {
          parent = find(parent->get_reference()->m_source);
        }
        auto group = parent ? parent->get_group() : nullptr;
        return group && has_fitted_background(*group);
      }

      bool has_sources_in_place(const NodeId& id) const {
        auto& parent = m_document->get(m_document->get(id).m_parent);
        return std::ranges::all_of(parent.m_children,
          [&] (const auto& sibling) {
            auto reference = m_document->get(sibling).get_reference();
            return sibling == id || !reference ||
              !m_document->find(reference->m_source) ||
              is_near(get_transform(*m_document, sibling),
                get_transform(*m_document, reference->m_source));
          });
      }

      bool is_in_padding(const NodeId& id) const {
        auto parent = m_document->find(m_document->get(id).m_parent);
        auto resolved =
          parent ? resolve(*m_document, parent->get_id()) : std::nullopt;
        auto group = resolved ? resolved->get_group() : nullptr;
        return group && group->m_padding &&
          group->m_padding->m_is_content_aware;
      }

      Matrix find_padding_offset(const Context& context, const NodeId& id,
          const NodeId& source) const {
        auto& parent = m_document->get(id).m_parent;
        if(!is_in_padding(id) || is_background(id) ||
            !contains(get_overridden(context, parent), "contentPadding")) {
          return Matrix();
        }
        auto original =
          resolve(*m_document, m_document->get(source).m_parent);
        auto group = original ? original->get_group() : nullptr;
        if(!group || !group->m_padding) {
          return Matrix();
        }
        auto resolved = resolve(*m_document, parent);
        auto& own = resolved->get_group()->m_padding->m_padding;
        auto& padding = group->m_padding->m_padding;
        return make_translation(
          own.m_left - padding.m_left, own.m_top - padding.m_top);
      }

      std::optional<Matrix> follow_framed(const NodeId& id,
          const NodeId& source, const Matrix& transform) const {
        auto previous = lookup_unchanged(source);
        auto copy = lookup_unchanged(id);
        auto reference = copy ? copy->get_reference() :
          m_document->get(id).get_reference();
        if(!previous || previous->get_reference() || !reference ||
            !reference->m_transform) {
          return std::nullopt;
        }
        auto inverse = Rellu::invert(previous->m_header.m_transform);
        if(!inverse) {
          return std::nullopt;
        }
        return *reference->m_transform * *inverse * transform;
      }

      std::optional<Matrix> follow_nested(const Context& context,
          const NodeId& id, const NodeId& source,
          const Matrix& transform) const {
        if(m_baseline || m_is_following_layouts || m_is_placing) {
          return std::nullopt;
        }
        auto is_nested = false;
        auto is_same = true;
        auto copy = id;
        auto layer = source;
        for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
          copy = m_document->get(copy).m_parent;
          layer = m_document->get(layer).m_parent;
          if(copy.is_nil() || copy == context.m_root || layer.is_nil() ||
              get_source(context, copy) != layer) {
            break;
          }
          auto role = get_instance_role(m_document->get(copy));
          auto layer_role = get_instance_role(m_document->get(layer));
          if(!role && !layer_role) {
            continue;
          }
          auto former = find_former(layer);
          auto former_role =
            former ? get_instance_role(*former) : layer_role;
          if(!role || !layer_role || !former_role ||
              !has_same_layout(
                Extent(layer_role->m_size, layer_role->m_overflow),
                Extent(former_role->m_size, former_role->m_overflow))) {
            return std::nullopt;
          }
          is_nested = true;
          is_same = is_same && has_same_layout(
            Extent(role->m_size, role->m_overflow),
            Extent(layer_role->m_size, layer_role->m_overflow));
        }
        if(!is_nested) {
          return std::nullopt;
        } else if(is_same) {
          return follow_stacked(id, source, transform);
        }
        auto inverse = Rellu::invert(find_former_transform(source));
        if(!inverse) {
          return std::nullopt;
        }
        return find_former_transform(id) * *inverse * transform;
      }

      std::optional<Matrix> follow_framed_copy(const NodeId& id,
          const NodeId& source, const Matrix& transform) const {
        auto previous = lookup_unchanged(source);
        auto copy = lookup_unchanged(id);
        if(!copy) {
          copy = m_document->find(id);
        }
        if(!previous || previous->get_reference() || !copy ||
            copy->get_reference()) {
          return std::nullopt;
        }
        auto inverse = Rellu::invert(previous->m_header.m_transform);
        if(!inverse) {
          return std::nullopt;
        }
        return copy->m_header.m_transform * *inverse * transform;
      }

      Matrix keep_stacked(const NodeId& id, Matrix transform) const {
        auto axis = find_stack_axis(id);
        if(!axis || is_inserted(id)) {
          return transform;
        }
        auto current = get_transform(*m_document, id);
        if(*axis == Orientation::HORIZONTAL) {
          transform.m_tx = current.m_tx;
        } else {
          transform.m_ty = current.m_ty;
        }
        return transform;
      }

      bool place(const Context& context, const NodeId& id,
          const NodeId& source, const Document& layout, Point offset,
          Point shift, const TextMeasurer& measurer) {
        auto original = resolve(*m_document, source);
        if(!original || has_own_layout(context, id, *original)) {
          return false;
        }
        auto& placed = layout.get(source);
        auto shape = m_document->get(id).get_shape();
        if(shape && (!placed.get_shape() || shape->m_geometry.index() !=
            placed.get_shape()->m_geometry.index())) {
          return false;
        }
        if(auto reference = m_document->get(id).get_reference()) {
          if(!is_source_shown_as_placed(source, *original, layout) ||
              !reference->m_has_children && !get_instance_role(placed) &&
                !are_shown_as_placed(
                  m_document->get(source).m_children, layout, 0)) {
            materialize_reference(*m_document, *m_transaction, id);
            invalidate(context);
          }
        }
        auto transform = keep_stacked(id,
          make_translation(offset.m_x, offset.m_y) *
            placed.m_header.m_transform *
            make_translation(-shift.m_x, -shift.m_y));
        if(is_near(offset.m_x, 0) && is_near(offset.m_y, 0) &&
            is_near(shift.m_x, 0) && is_near(shift.m_y, 0)) {
          transform = keep_apart(id, source, transform, measurer);
        }
        auto current = get_transform(*m_document, id);
        if(is_near(transform, current) ||
            is_near(find_padding_offset(context, id, source) * transform,
              current)) {
          transform = current;
        }
        auto target = m_document->get(id);
        if(auto reference = std::get_if<Reference>(&target.m_payload)) {
          if(transform != current) {
            reference->m_transform = transform;
          }
        } else {
          target.m_payload = place_content(target, placed, shift);
          target.m_header.m_transform = transform;
          target.m_header.m_rotation = placed.m_header.m_rotation;
        }
        auto is_changed = target.m_header != m_document->get(id).m_header ||
          target.m_payload != m_document->get(id).m_payload;
        if(is_changed) {
          write(*m_document, *m_transaction, id, target);
          note_placed(id);
          keep_wrapped(context, id, current);
        }
        fit_nested(id, placed, measurer);
        return true;
      }

      void keep_wrapped(
          const Context& context, const NodeId& id, const Matrix& previous) {
        if(!m_wrappers.contains(id)) {
          return;
        }
        auto inverse = Rellu::invert(get_transform(*m_document, id));
        if(!inverse) {
          return;
        }
        auto shift = *inverse * previous;
        if(is_near(shift, Matrix())) {
          return;
        }
        auto children = m_document->get(id).m_children;
        for(auto& child : children) {
          auto source = get_source(context, child);
          auto original =
            source.is_nil() ? std::nullopt : resolve(*m_document, source);
          if(original && has_own_layout(context, child, *original)) {
            set_place(child, shift * get_transform(*m_document, child));
            note_placed(child);
          }
        }
      }

      void note_placed(const NodeId& id) {
        if(is_definition(find_tree(id))) {
          note_placement(id);
          m_sources.push_back(
            Event(id, ChangeMask::TRANSFORM | ChangeMask::GEOMETRY));
        }
      }

      void fit_nested(const NodeId& id, const Node& placed,
          const TextMeasurer& measurer) {
        auto role = get_instance_role(m_document->get(id));
        auto placed_role = get_instance_role(placed);
        if(!role || !placed_role) {
          return;
        }
        auto growth = subtract(placed_role->m_size, role->m_size);
        if(std::abs(growth.m_width) <= SIZE_TOLERANCE &&
            std::abs(growth.m_height) <= SIZE_TOLERANCE) {
          return;
        }
        auto bounds = get_local_bounds(
          *m_document, id, BoundsType::GEOMETRY, measurer);
        auto world = get_world_transform(*m_document, id);
        auto inverse = Rellu::invert(world);
        if(!bounds || !inverse) {
          return;
        }
        auto target = Rect(bounds->m_x, bounds->m_y,
          bounds->m_width + growth.m_width,
          bounds->m_height + growth.m_height);
        if(target.m_width <= 0 || target.m_height <= 0) {
          return;
        }
        resize_nodes(*m_document, *m_transaction, {id},
          world * make_rect_mapping(*bounds, target) * *inverse,
          ResizeRule::RESPONSIVE, false, measurer);
        clear_inverses();
        auto nodes = std::vector<NodeId>();
        collect_subtree(*m_document, id, nodes);
        for(auto& node : nodes) {
          note_placed(node);
        }
      }

      void resize_unlinked(const Context& context, const NodeId& id,
          const NodeId& source) {
        auto& node = m_document->get(id);
        if(!m_measurer || id == context.m_root || node.get_reference() ||
            node.m_children.empty() || !get_instance_role(node) ||
            !was_resized(source) || std::ranges::any_of(node.m_children,
              [&] (const auto& child) {
                return m_document->find(get_source(context, child));
              })) {
          return;
        }
        auto values = resolve(*m_document, source);
        if(values && !has_own_layout(context, id, *values)) {
          fit_nested(id, *values, *m_measurer);
        }
      }

      static bool has_same_layout(const Extent& left, const Extent& right) {
        if(!is_known(left.m_size) || !is_known(right.m_size)) {
          return true;
        }
        auto difference = subtract(
          subtract(left.m_size, get_total(left.m_overflow)),
          subtract(right.m_size, get_total(right.m_overflow)));
        return std::abs(difference.m_width) <= SIZE_TOLERANCE &&
          std::abs(difference.m_height) <= SIZE_TOLERANCE &&
          is_near(left.m_overflow.m_left, right.m_overflow.m_left) &&
          is_near(left.m_overflow.m_top, right.m_overflow.m_top);
      }

      bool has_own_bounds(const Context& context) const {
        auto extent = get_extent(context);
        auto source = get_tree_extent(get_tree(context));
        return extent && source && (!has_same_layout(*extent, *source) ||
          !is_near(get_total(extent->m_overflow),
            get_total(source->m_overflow)));
      }

      bool is_resized(const Context& context, const NodeId& id) const {
        auto extent = get_extent(context);
        auto source_extent = get_tree_extent(get_tree(context));
        if(extent && source_extent &&
            !has_same_layout(*extent, *source_extent)) {
          return true;
        }
        for(auto current = id; !current.is_nil() &&
            current != context.m_root;
            current = m_document->get(current).m_parent) {
          auto role = get_instance_role(m_document->get(current));
          auto source = role ? m_document->find(
            get_source(context, current)) : nullptr;
          auto source_role = source ? get_instance_role(*source) : nullptr;
          if(source_role && !has_same_layout(
              Extent(role->m_size, role->m_overflow),
              Extent(source_role->m_size, source_role->m_overflow))) {
            return true;
          }
        }
        return false;
      }

      void note_previous(const NodeId& id, ChangeMask mask) {
        if(is_set(mask, LAYOUT_CHANGES)) {
          m_previous.try_emplace(id, m_document->get(id));
        }
      }

      const Node* find_previous(const NodeId& id) {
        if(auto original = find_original(id)) {
          return original;
        } else if(auto previous = m_previous.find(id);
            previous != m_previous.end()) {
          return &previous->second;
        }
        return m_document->find(id);
      }

      bool follow_parent(Node& copy, const NodeId& source) {
        auto previous = find_previous(source);
        auto& current = m_document->get(source);
        if(previous->m_parent == current.m_parent) {
          return false;
        }
        auto inverse = Rellu::invert(previous->m_header.m_transform);
        if(!inverse) {
          return false;
        }
        index_unchanged();
        copy.m_header.m_transform = current.m_header.m_transform * *inverse *
          find_former_transform(copy.get_id());
        return true;
      }

      Names find_own_layout(
          const NodeId& id, const NodeId& source, ChangeMask mask) {
        auto copy = find_previous(id);
        auto original = find_previous(source);
        if(!copy || !original || copy->get_kind() != original->get_kind()) {
          return Names();
        }
        auto& node = *copy;
        auto names = compare(node, *original, mask & LAYOUT_CHANGES, false);
        std::erase_if(names, [&] (const auto& name) {
          return std::ranges::find(LAYOUT_PROPERTIES, name) ==
            LAYOUT_PROPERTIES.end();
        });
        auto is_placed = is_near(
          node.m_header.m_transform, original->m_header.m_transform);
        auto is_sized = !node.get_shape() || is_near(
          node.get_shape()->m_geometry, original->get_shape()->m_geometry);
        std::erase_if(names, [&] (const auto& name) {
          auto is_place = name == "transform" || name == "rotation";
          return is_place && is_placed ||
            !is_place && node.get_shape() && is_sized;
        });
        return names;
      }

      bool has_own_mask(const NodeId& id, const NodeId& source) {
        auto copy = find_unchanged(id);
        if(!copy) {
          copy = m_document->find(id);
        }
        auto original = find_unchanged(source);
        if(!original) {
          original = m_document->find(source);
        }
        auto group = copy ? copy->get_group() : nullptr;
        auto source_group = original ? original->get_group() : nullptr;
        return !group || !group->m_mask || !source_group ||
          !source_group->m_mask || !std::ranges::equal(
            group->m_mask->m_shapes, source_group->m_mask->m_shapes,
            [] (const auto& shape, const auto& source_shape) {
              return is_near(shape.m_transform, source_shape.m_transform) &&
                is_near(shape.m_geometry, source_shape.m_geometry);
            });
      }

      std::unordered_set<NodeId> find_siblings(const NodeId& source) const {
        auto children = get_source_children(*m_document, source);
        if(!children) {
          return std::unordered_set<NodeId>();
        }
        return std::unordered_set<NodeId>(children->begin(), children->end());
      }

      bool is_margin_followed(const Context& context, const NodeId& id,
          const std::unordered_set<NodeId>& siblings) const {
        return siblings.contains(get_source(context, id)) &&
          !contains(get_overridden(context, id), MARGIN_PROPERTY);
      }

      void follow_margins(const Context& context, const NodeId& source,
          const Node& node, Node& target) const {
        auto target_group = std::get_if<Group>(&target.m_payload);
        if(!target_group || !target_group->m_stack) {
          return;
        }
        auto group = node.get_group();
        auto siblings = find_siblings(source);
        auto spacing = std::map<NodeId, double>();
        for(auto& child : target.m_children) {
          auto margin = std::optional<double>();
          if(is_margin_followed(context, child, siblings)) {
            margin = get_item_margin(*m_document, get_source(context, child));
          } else if(group && group->m_stack) {
            auto& own = group->m_stack->m_spacing;
            if(auto entry = own.find(child); entry != own.end()) {
              margin = entry->second;
            }
          } else {
            margin = m_document->get(child).m_header.m_stack_margin;
          }
          if(margin) {
            spacing.emplace(child, *margin);
          }
        }
        target_group->m_stack->m_spacing = std::move(spacing);
      }

      bool set_margin(const NodeId& id, std::optional<double> margin) {
        auto header = m_document->get(id).m_header;
        if(header.m_stack_margin == margin) {
          return false;
        }
        header.m_stack_margin = margin;
        m_transaction->replace_header(std::move(header));
        return true;
      }

      bool carry_margins(const Node& previous) {
        auto node = m_document->find(previous.get_id());
        auto group = node ? node->get_group() : nullptr;
        auto previous_group = previous.get_group();
        if(!group || !previous_group ||
            !group->m_stack == !previous_group->m_stack) {
          return false;
        }
        auto margins = std::map<NodeId, std::optional<double>>();
        for(auto& child : node->m_children) {
          margins.emplace(child, std::nullopt);
        }
        if(previous_group->m_stack) {
          for(auto& entry : previous_group->m_stack->m_spacing) {
            if(auto margin = margins.find(entry.first);
                margin != margins.end() &&
                !m_document->get(entry.first).get_reference()) {
              margin->second = entry.second;
            }
          }
        }
        auto is_changed = false;
        for(auto& entry : margins) {
          is_changed = set_margin(entry.first, entry.second) || is_changed;
        }
        return is_changed;
      }

      void for_each_own(const std::vector<NodeId>& children, auto f) const {
        auto is_own = [&] (const auto& child) {
          return !m_document->get(child).get_reference();
        };
        if(children.size() < PARALLEL_LOOKUPS) {
          std::ranges::for_each(children | std::views::filter(is_own), f);
          return;
        }
        auto owned = std::vector<char>(children.size());
        std::transform(std::execution::par, children.begin(), children.end(),
          owned.begin(), is_own);
        for(auto i = std::size_t(0); i != children.size(); ++i) {
          if(owned[i]) {
            f(children[i]);
          }
        }
      }

      bool settle_margins(const Context& context, const NodeId& source,
          const Node& previous) {
        auto id = previous.get_id();
        auto is_changed = carry_margins(previous);
        auto node = m_document->find(id);
        if(!node) {
          return is_changed;
        }
        auto group = node->get_group();
        if(!group && !node->get_reference() || group && !group->m_stack) {
          return is_changed;
        }
        auto arrived = std::vector<NodeId>();
        for_each_own(node->m_children, [&] (const auto& child) {
          arrived.push_back(child);
        });
        if(group && !arrived.empty()) {
          auto known = std::unordered_set<NodeId>(
            previous.m_children.begin(), previous.m_children.end());
          std::erase_if(arrived, [&] (const auto& child) {
            return known.contains(child);
          });
        }
        auto margins = std::map<NodeId, std::optional<double>>();
        if(!arrived.empty()) {
          auto siblings = find_siblings(source);
          for(auto& child : arrived) {
            if(is_margin_followed(context, child, siblings)) {
              margins.emplace(child, get_item_margin(
                *m_document, get_source(context, child)));
            } else {
              margins.emplace(
                child, m_document->get(child).m_header.m_stack_margin);
            }
          }
        }
        if(!group) {
          for(auto& entry : margins) {
            is_changed = set_margin(entry.first, entry.second) || is_changed;
          }
          return is_changed;
        }
        auto children = std::unordered_set<NodeId>(
          node->m_children.begin(), node->m_children.end());
        auto payload = *group;
        auto& spacing = payload.m_stack->m_spacing;
        std::erase_if(spacing, [&] (const auto& entry) {
          return !children.contains(entry.first);
        });
        for(auto& entry : margins) {
          if(entry.second) {
            spacing.insert_or_assign(entry.first, *entry.second);
          }
        }
        if(payload == *group) {
          return is_changed;
        }
        m_transaction->replace_payload(id, std::move(payload));
        return true;
      }

      NodeId find_host(const Context& context, const NodeId& source,
          bool is_kept) {
        auto copies = get_copies(context, source);
        if(copies.size() != 1) {
          return NodeId();
        }
        auto reference = m_document->get(copies.front()).get_reference();
        if(reference && !is_kept) {
          return NodeId();
        }
        return copies.front();
      }

      void adopt(const Context& context, const NodeId& host,
          const NodeId& child, const NodeId& source) {
        if(auto reference = m_document->get(host).get_reference();
            reference && !reference->m_has_children) {
          auto host_source = get_source(context, host);
          materialize_reference(*m_document, *m_transaction, host);
          invalidate(context);
          keep_source(host, host_source);
        }
        auto children = m_document->get(host).m_children;
        auto index = std::min(get_index(*m_document, source), children.size());
        for(auto i = std::size_t(0); i != children.size(); ++i) {
          if(children[i] != child &&
              get_source(context, children[i]) == source) {
            m_transaction->remove(children[i]);
            index = i;
            break;
          }
        }
        auto sources = get_sources(context, child);
        m_transaction->move(child, host, index);
        m_adopting.insert(host);
        for(auto& entry : sources) {
          keep_source(entry.first, entry.second);
        }
      }

      bool has_copied_descendant(
          const Context& context, const NodeId& source) {
        auto nodes = std::vector<NodeId>();
        collect_subtree(*m_document, source, nodes);
        for(auto i = std::size_t(1); i < nodes.size(); ++i) {
          if(!get_copies(context, nodes[i]).empty()) {
            return true;
          }
        }
        return false;
      }

      std::size_t find_added_index(const NodeId& parent,
          const std::unordered_set<NodeId>& leaving,
          std::size_t position) const {
        auto& children = m_document->get(parent).m_children;
        if(leaving.empty()) {
          return std::min(position, children.size());
        }
        auto count = std::size_t(0);
        for(auto i = std::size_t(0); i != children.size(); ++i) {
          if(leaving.contains(children[i])) {
            continue;
          }
          if(count == position) {
            return i;
          }
          ++count;
        }
        return children.size();
      }

      std::vector<Context> find_shown_mains(const Context& context) {
        auto tree = get_tree(context);
        auto mains = std::vector<Context>();
        for(auto& instance : get_instances(context.m_component)) {
          auto role = get_instance_role(m_document->get(instance));
          if(role && role->m_is_main &&
              get_source_tree(*m_document, *role) == tree) {
            mains.push_back(Context(ContextKind::MAIN, instance,
              role->m_component, role->m_state));
          }
        }
        return mains;
      }

      Matrix find_main_place(const std::vector<Context>& mains,
          const NodeId& source, const Matrix& transform) {
        for(auto& main : mains) {
          auto copies = get_copies(main, source);
          if(copies.size() == 1) {
            return get_transform(*m_document, copies.front());
          }
        }
        return transform;
      }

      bool is_place_inherited(const Context& context,
          const std::vector<Context>& mains, const NodeId& id) {
        auto reference = m_document->get(id).get_reference();
        if(!reference || reference->m_transform) {
          return false;
        }
        auto source = get_source(context, id);
        if(source.is_nil() || !m_document->find(source)) {
          return true;
        }
        auto transform = get_transform(*m_document, source);
        return find_main_place(mains, source, transform) == transform;
      }

      void resync(const Context& context, const NodeId& id) {
        if(context.m_kind == ContextKind::STATE) {
          keep_own_place(context, id);
          return;
        } else if(context.m_kind != ContextKind::INSTANCE &&
            context.m_kind != ContextKind::COPY) {
          return;
        }
        if(auto source = get_source(context, id); was_cell(source)) {
          auto values = resolve(*m_document, source);
          if(values && has_own_layout(context, id, *values)) {
            hold_place(context, id, source);
            m_kept_places.insert(id);
          } else if(values) {
            set_place(id, find_main_place(find_shown_mains(context), source,
              values->m_header.m_transform));
          }
          return;
        }
        auto top = id;
        for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
          auto& parent = m_document->get(top).m_parent;
          if(parent.is_nil() || parent == context.m_root) {
            break;
          }
          top = parent;
        }
        m_recloned.insert(id);
        auto extent = get_extent(context);
        auto original = get_tree_extent(get_tree(context));
        auto mains = find_shown_mains(context);
        if(extent && original && !has_same_layout(*extent, *original)) {
          resync(context, mains, id, id);
          return;
        }
        resync(context, mains, top, id);
      }

      void resync(const Context& context, const std::vector<Context>& mains,
          const NodeId& id, const NodeId& moved) {
        auto layers = std::vector<RecloningLayer>();
        collect_recloned(id, moved, false, 0, layers);
        auto is_followed = [&] (const auto& layer) {
          return layer.m_id == moved ||
            !is_place_inherited(context, mains, layer.m_id);
        };
        if(layers.size() < PARALLEL_LOOKUPS) {
          std::erase_if(layers, std::not_fn(is_followed));
        } else {
          for(auto& main : mains) {
            index_copies(main);
          }
          layers.erase(std::remove_if(std::execution::par, layers.begin(),
            layers.end(), std::not_fn(is_followed)), layers.end());
        }
        for(auto& layer : layers) {
          follow_main_place(
            context, mains, layer.m_id, moved, layer.m_is_inside);
        }
      }

      void collect_recloned(const NodeId& id, const NodeId& moved,
          bool is_inside, int depth,
          std::vector<RecloningLayer>& layers) const {
        if(depth == MAXIMUM_DEPTH) {
          return;
        }
        layers.push_back(RecloningLayer(id, is_inside));
        auto& current = m_document->get(id);
        auto reference = current.get_reference();
        if(get_instance_role(current) && id != moved ||
            reference && !reference->m_has_children) {
          return;
        }
        for(auto& child : current.m_children) {
          collect_recloned(
            child, moved, is_inside || id == moved, depth + 1, layers);
        }
      }

      Matrix find_former_frame(
          const Context& context, const NodeId& parent) const {
        auto frame = Matrix();
        auto current = parent;
        for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
          auto former = find_former(current);
          if(!former) {
            former = m_document->find(current);
          }
          if(!former || current == context.m_root) {
            break;
          }
          frame = find_former_transform(current) * frame;
          current = former->m_parent;
        }
        return frame;
      }

      void hold_place(
          const Context& context, const NodeId& id, const NodeId& source) {
        index_unchanged();
        auto former = find_former(id);
        auto former_source = find_former(source);
        auto parent = m_document->get(id).m_parent;
        if(!former || !former_source ||
            !find_former(m_document->get(source).m_parent) ||
            parent != context.m_root && !find_former(parent)) {
          return;
        }
        auto inverse = Rellu::invert(find_former_frame(context, parent));
        if(inverse) {
          set_place(id, *inverse * find_former_frame(context,
            former->m_parent) * find_former_transform(id));
        }
      }

      void keep_own_place(const Context& context, const NodeId& id) {
        auto source = get_source(context, id);
        if(source.is_nil()) {
          return;
        }
        auto overridden = get_overridden(context, id);
        if(contains(overridden, "transform") ||
            contains(overridden, "rotation")) {
          hold_place(context, id, source);
          m_kept_places.insert(id);
        }
      }

      void follow_main_place(const Context& context,
          const std::vector<Context>& mains, const NodeId& id,
          const NodeId& moved, bool is_inside) {
        auto& node = m_document->get(id);
        auto source = get_source(context, id);
        auto values =
          source.is_nil() ? std::nullopt : resolve(*m_document, source);
        auto overridden = values ? get_overridden(context, id) : Names();
        auto is_placed = (!is_inside ||
          context.m_kind == ContextKind::INSTANCE) &&
            (contains(overridden, "transform") ||
              contains(overridden, "rotation")) ||
          !is_inside && values && !(id == moved && find_stack_axis(id)) &&
            has_own_layout(context, id, *values);
        if(id == moved && is_placed) {
          hold_place(context, id, source);
          m_kept_places.insert(id);
        }
        if(values && !is_placed) {
          auto place =
            find_main_place(mains, source, values->m_header.m_transform);
          if(auto reference = node.get_reference()) {
            auto target = *reference;
            if(place == values->m_header.m_transform) {
              target.m_transform = std::nullopt;
            } else {
              target.m_transform = place;
            }
            if(target != *reference) {
              m_transaction->replace_payload(id, std::move(target));
            }
          } else {
            auto target = node;
            target.m_header.m_transform = place;
            if(!has_own_layout(context, id, *values)) {
              target.m_payload = place_content(node, *values, Point(0, 0));
            }
            if(target.m_header != node.m_header ||
                target.m_payload != node.m_payload) {
              write(*m_document, *m_transaction, id, target);
            }
          }
        }
      }

      void keep_masks(const Context& context, const NodeId& id,
          const Matrix& transform, Payload& payload) {
        auto group = std::get_if<Group>(&payload);
        if(!group || !group->m_mask) {
          return;
        }
        for(auto& shape : group->m_mask->m_shapes) {
          auto copies = get_copies(context, shape.m_id);
          if(copies.size() != 1) {
            continue;
          }
          auto own = resolve(*m_document, copies.front());
          if(!own || !own->get_shape()) {
            continue;
          }
          shape.m_id = copies.front();
          if(!shape.m_layers.is_empty()) {
            shape.m_geometry = own->get_shape()->m_geometry;
            shape.m_layers = copy_mask_layers(*m_document, shape.m_id);
          }
          auto overridden = get_overridden(context, shape.m_id);
          auto frame =
            Rellu::invert(get_world_transform(*m_document, id) * transform);
          if(overridden.empty() || !frame) {
            continue;
          }
          own->m_header.m_transform =
            *frame * get_world_transform(*m_document, shape.m_id);
          auto target = make_node(shape);
          assign(target, *own, PROPERTY_CHANGES, false, overridden, true);
          shape.m_transform = target.m_header.m_transform;
          shape.m_geometry = target.get_shape()->m_geometry;
          shape.m_style = target.get_shape()->m_style;
        }
      }

      std::vector<NodeId> find_masks(const NodeId& id) const {
        auto masks = std::vector<NodeId>();
        for(auto& child : m_document->get(id).m_children) {
          auto group = m_document->get(child).get_group();
          if(group && group->m_mask) {
            masks.push_back(child);
          }
        }
        return masks;
      }

      std::optional<ReleasedMask> find_released_mask(const Context& context,
          const std::vector<NodeId>& masks, const NodeId& source) const {
        for(auto& mask : masks) {
          auto& node = m_document->get(mask);
          for(auto& shape : node.get_group()->m_mask->m_shapes) {
            if(!m_document->find(shape.m_id) &&
                find_mapped_source(context, shape.m_id) == source) {
              auto released = make_node(shape);
              released.m_header.m_transform =
                node.m_header.m_transform * shape.m_transform;
              return ReleasedMask(std::move(released), shape.m_layers);
            }
          }
        }
        return std::nullopt;
      }

      void keep_released(
          const Context& context, const NodeId& id, const Node& released) {
        auto overridden = get_overridden(context, id);
        if(overridden.empty()) {
          return;
        }
        materialize_reference(*m_document, *m_transaction, id);
        auto target = m_document->get(id);
        assign(target, released, PROPERTY_CHANGES, false, overridden, true);
        write(*m_document, *m_transaction, id, target);
      }

      void keep_released_layers(const Context& context, const NodeId& id,
          const MaskLayers& layers) {
        for(auto& layer : layers.get_nodes()) {
          auto overridden = get_overridden(context, layer.get_id());
          if(overridden.empty()) {
            continue;
          }
          auto source = find_mapped_source(context, layer.get_id());
          auto path = std::vector<NodeId>();
          for(auto node = m_document->find(source);
              node && node->get_id() != get_source(context, id);
              node = m_document->find(node->m_parent)) {
            path.push_back(node->get_id());
          }
          auto holder = id;
          while(!path.empty() && !holder.is_nil()) {
            materialize_reference(*m_document, *m_transaction, holder);
            invalidate(context);
            auto& children = m_document->get(holder).m_children;
            auto child = std::ranges::find_if(
              children, [&] (const auto& child) {
                auto reference = m_document->get(child).get_reference();
                return reference && reference->m_source == path.back() ||
                  get_source(context, child) == path.back();
              });
            holder = child == children.end() ? NodeId() : *child;
            path.pop_back();
          }
          if(holder.is_nil() || holder == id) {
            continue;
          }
          edit_overrides(context, [&] (auto& overrides) {
            overrides.m_properties.erase(layer.get_id());
            overrides.m_properties.insert_or_assign(holder, overridden);
          });
          keep_released(context, holder, layer);
        }
      }

      NodeId relocate(const Context& context, const NodeId& id,
          const NodeId& source, std::size_t index) {
        auto copies = get_copies(context, source);
        if(copies.size() == 1) {
          auto copy = copies.front();
          if(copy == id || copy == context.m_root ||
              is_ancestor(*m_document, copy, id)) {
            return NodeId();
          }
          auto sources = get_sources(context, copy);
          m_transaction->move(copy, id, index);
          for(auto& entry : sources) {
            keep_source(entry.first, entry.second);
          }
          reorder_copies(context, copy);
          return copy;
        } else if(!copies.empty()) {
          return NodeId();
        }
        auto& node = m_document->get(source);
        if(!node.get_group() || get_instance_role(node) ||
            !has_copied_descendant(context, source)) {
          return NodeId();
        }
        auto header = node.m_header;
        header.m_id = generate_node_id();
        auto payload = node.m_payload;
        keep_masks(context, id, header.m_transform, payload);
        auto copy = m_transaction->insert(
          id, index, std::move(header), std::move(payload));
        m_created.insert(copy);
        if(has_own_frame(m_document->get(copy))) {
          m_created_grids.emplace(copy, context);
        }
        map_copies(context, {{copy, source}});
        sync_structure(context, copy, source);
        auto mapping = std::unordered_map<NodeId, NodeId>();
        for(auto& child : m_document->get(copy).m_children) {
          auto child_source = get_source(context, child);
          if(!child_source.is_nil()) {
            mapping.emplace(child_source, child);
          }
        }
        auto remapped = m_document->get(copy).m_payload;
        remap_copy(remapped, mapping);
        if(remapped != m_document->get(copy).m_payload) {
          m_transaction->replace_payload(copy, std::move(remapped));
        }
        return copy;
      }

      const Node* find_former(const NodeId& id) const {
        if(auto entry = m_originals->find(id); entry != m_originals->end()) {
          return entry->second;
        }
        return lookup_unchanged(id);
      }

      Matrix find_former_transform(const NodeId& id) const {
        auto current = id;
        for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
          auto node = find_former(current);
          if(!node) {
            node = m_document->find(current);
          }
          if(!node) {
            break;
          }
          auto reference = node->get_reference();
          if(!reference) {
            return node->m_header.m_transform;
          } else if(reference->m_transform) {
            return *reference->m_transform;
          }
          current = reference->m_source;
        }
        return Matrix();
      }

      Matrix find_corner(const NodeId& id, const NodeId& source,
          const TextMeasurer& measurer) const {
        auto resolved = resolve(*m_document, id);
        if(!resolved) {
          return Matrix();
        }
        auto group = resolved->get_group();
        if(!group || !group->m_padding || !group->m_padding->m_has_background) {
          return find_layer_corner(id, source, measurer);
        }
        auto children = get_source_children(*m_document, id);
        if(!children || children->empty()) {
          return Matrix();
        }
        return get_transform(*m_document, children->front());
      }

      std::pair<Matrix, Matrix> find_corners(const Context& context,
          const NodeId& id, const NodeId& source,
          const TextMeasurer& measurer) const {
        auto resolved = resolve(*m_document, source);
        auto group = resolved ? resolved->get_group() : nullptr;
        if(group && (!group->m_padding ||
            !group->m_padding->m_has_background)) {
          if(auto offset = find_frame_offset(context, id, true, 0)) {
            return std::pair(
              make_translation(offset->m_x, offset->m_y), Matrix());
          }
        }
        return std::pair(find_corner(id, source, measurer),
          find_corner(source, source, measurer));
      }

      Matrix find_layer_corner(const NodeId& id, const NodeId& source,
          const TextMeasurer& measurer) const {
        auto original = resolve(*m_document, source);
        auto bounds =
          get_local_bounds(*m_document, id, BoundsType::GEOMETRY, measurer);
        if(!original || !bounds) {
          return Matrix();
        }
        if(auto text = original->get_text()) {
          auto alignment = text->m_paragraph_style.m_alignment;
          auto x = bounds->m_x;
          if(alignment == TextAlignment::CENTER) {
            x += bounds->m_width / 2;
          } else if(alignment == TextAlignment::RIGHT) {
            x += bounds->m_width;
          }
          return make_translation(x, bounds->m_y);
        }
        auto axes = original->m_header.m_transform;
        axes.m_tx = 0;
        axes.m_ty = 0;
        auto inverse = Rellu::invert(axes);
        if(!inverse) {
          return Matrix();
        }
        auto corner = inverse->map(axes.map(*bounds).get_top_left());
        return make_translation(corner.m_x, corner.m_y);
      }

      Matrix find_frame(const NodeId& id, const NodeId& ancestor) const {
        auto frame = Matrix();
        for(auto parent = m_document->get(id).m_parent; parent != ancestor;
            parent = m_document->get(parent).m_parent) {
          frame = get_transform(*m_document, parent) * frame;
        }
        return frame;
      }

      void collect_wrapped(
          const NodeId& id, std::vector<NodeId>& wrapped) const {
        for(auto& child : m_document->get(id).m_children) {
          if(m_created.contains(child) || m_pushed.contains(child)) {
            collect_wrapped(child, wrapped);
          } else {
            wrapped.push_back(child);
          }
        }
      }

      NodeId find_pushed(const Context& context, const NodeId& source,
          const NodeId& ancestor) {
        auto copies = get_copies(context, source);
        auto copy = std::find_if(copies.begin(), copies.end(),
          [&] (const auto& copy) {
            return is_ancestor(*m_document, ancestor, copy);
          });
        return copy == copies.end() ? NodeId() : *copy;
      }

      void place_created_grids(const TextMeasurer& measurer) {
        if(m_created_grids.empty()) {
          return;
        }
        index_unchanged();
        while(!m_created_grids.empty()) {
          place_created_grid(m_created_grids.begin()->first, measurer);
        }
      }

      void place_grid_around(
          const NodeId& layer, const TextMeasurer& measurer) {
        auto current = layer;
        for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
          auto node = m_document->find(current);
          if(!node) {
            return;
          }
          if(m_created_grids.contains(current)) {
            place_created_grid(current, measurer);
            return;
          }
          current = node->m_parent;
        }
      }

      void place_created_grid(NodeId id, const TextMeasurer& measurer) {
        auto context = m_created_grids.extract(id).mapped();
        if(!m_document->find(id)) {
          return;
        }
        auto is_pushed = m_pushed.contains(id);
        auto source = is_pushed ? m_pushed.at(id) : get_source(context, id);
        if(source.is_nil() || !m_document->find(source)) {
          return;
        }
        place_grid_around(source, measurer);
        auto wrapped = std::vector<NodeId>();
        collect_wrapped(id, wrapped);
        for(auto& layer : wrapped) {
          if(auto reference = m_document->get(layer).get_reference()) {
            place_grid_around(reference->m_source, measurer);
          }
        }
        auto anchor = std::ranges::find_if(wrapped, [&] (const auto& layer) {
          return !has_any(get_recorded(context, layer), PLACED_PROPERTIES);
        });
        if(anchor != wrapped.end()) {
          std::rotate(wrapped.begin(), anchor, anchor + 1);
        }
        auto grid = get_transform(*m_document, source);
        auto is_placed = false;
        for(auto& layer : wrapped) {
          auto layer_source = is_pushed ? find_pushed(context, layer, source) :
            get_source(context, layer);
          auto former = find_former(layer);
          auto former_source = find_former(layer_source);
          if(!former || !former_source ||
              former->m_parent != m_document->get(id).m_parent ||
              former_source->m_parent != m_document->get(source).m_parent ||
              !is_ancestor(*m_document, source, layer_source)) {
            continue;
          }
          auto place = get_transform(*m_document, layer_source);
          auto is_first = !is_placed;
          if(!is_placed) {
            auto corners = find_corners(context, layer, layer_source, measurer);
            auto corner = Rellu::invert(grid *
              find_frame(layer_source, source) * place * corners.second);
            if(!corner) {
              return;
            }
            auto shift =
              find_former_transform(layer) * corners.first * *corner;
            if(!is_near(shift, Matrix())) {
              grid = shift * grid;
            }
            set_place(id, grid);
            is_placed = true;
          }
          auto inverse = Rellu::invert(grid * find_frame(layer, id));
          if(!inverse) {
            continue;
          }
          auto kept = *inverse * find_former_transform(layer);
          auto is_in_place = is_near(kept, place);
          set_place(layer, is_in_place ? place : kept);
          if(is_first) {
            hand_over_place(
              context, layer, layer_source, id, source, is_in_place);
          }
        }
      }

      void hand_over_place(const Context& context, const NodeId& layer,
          const NodeId& layer_source, const NodeId& grid,
          const NodeId& grid_source, bool is_in_place) {
        auto overrides = get_overrides(context);
        if(!overrides) {
          return;
        }
        auto recorded = overrides->m_properties.find(layer);
        if(recorded == overrides->m_properties.end()) {
          return;
        }
        auto names = recorded->second;
        auto original = resolve(*m_document, grid_source);
        if(!original) {
          return;
        }
        auto handed = Names();
        if(has_any(names, CONSTRAINT_PROPERTIES)) {
          handed = hand_over_constraints(context, layer, grid, *original);
        }
        auto is_moved = contains(names, "transform");
        if(is_moved || has_any(names, PLACED_PROPERTIES) &&
            !is_near(get_transform(*m_document, grid),
              get_transform(*m_document, grid_source))) {
          add_name(handed, "transform");
        }
        if(handed.empty()) {
          return;
        }
        auto is_released = is_moved && is_in_place &&
          std::ranges::none_of(names, [] (const auto& name) {
            return name != "transform" &&
              std::ranges::contains(PLACED_PROPERTIES, name);
          }) && has_same_geometry(layer, layer_source);
        edit_overrides(context, [&] (auto& overrides) {
          for(auto& name : handed) {
            add_name(overrides.m_properties[grid], name);
          }
          if(is_released) {
            auto& names = overrides.m_properties[layer];
            std::erase(names, "transform");
            if(names.empty()) {
              overrides.m_properties.erase(layer);
            }
          }
        });
      }

      Names hand_over_constraints(const Context& context, const NodeId& layer,
          const NodeId& grid, const Node& original) {
        auto held = resolve(*m_document, layer);
        if(!held) {
          return Names();
        }
        if(m_document->get(grid).get_reference()) {
          materialize_reference(*m_document, *m_transaction, grid);
          invalidate(context);
        }
        auto target = m_document->get(grid);
        target.m_header.m_constraints = held->m_header.m_constraints;
        write(*m_document, *m_transaction, grid, target);
        return compare(target, original, ChangeMask::CONSTRAINTS, false);
      }

      bool has_same_geometry(const NodeId& id, const NodeId& source) const {
        auto node = resolve(*m_document, id);
        auto original = resolve(*m_document, source);
        if(!node || !original) {
          return false;
        }
        auto text = node->get_text();
        auto original_text = original->get_text();
        if(text && original_text) {
          return text->m_frame == original_text->m_frame;
        }
        auto shape = node->get_shape();
        auto original_shape = original->get_shape();
        return !shape || !original_shape ||
          is_near(shape->m_geometry, original_shape->m_geometry);
      }

      bool was_grid(NodeId id) {
        index_unchanged();
        for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
          auto former = find_former(id);
          if(!former) {
            return false;
          }
          auto reference = former->get_reference();
          if(!reference) {
            return has_own_frame(*former);
          }
          id = reference->m_source;
        }
        return false;
      }

      bool was_cell(const NodeId& id) {
        if(!m_document->find(id)) {
          return false;
        }
        index_unchanged();
        auto former = find_former(id);
        return former && former->m_parent != m_document->get(id).m_parent &&
          !m_document->find(former->m_parent) && was_grid(former->m_parent);
      }

      struct HandedPlace {
        Matrix m_transform;
        bool m_is_moved;
      };

      std::optional<HandedPlace> find_handed_place(const Context& context,
          const NodeId& id, const NodeId& source) {
        auto copies = get_copies(context, source);
        if(copies.size() != 1 ||
            !is_ancestor(*m_document, id, copies.front())) {
          return std::nullopt;
        }
        auto wrappers = std::vector<NodeId>();
        auto is_handed = false;
        auto is_moved = false;
        for(auto parent = m_document->get(copies.front()).m_parent;
            parent != id; parent = m_document->get(parent).m_parent) {
          auto wrapper = get_source(context, parent);
          if(wrapper.is_nil() || m_document->find(wrapper)) {
            return std::nullopt;
          }
          auto names = get_recorded(context, parent);
          auto has_place = contains(names, "transform");
          if((has_place || has_any(names, CONSTRAINT_PROPERTIES)) &&
              was_grid(wrapper)) {
            is_handed = true;
            is_moved = is_moved || has_place;
          }
          wrappers.push_back(parent);
        }
        if(!is_handed) {
          return std::nullopt;
        }
        auto place = find_former_transform(copies.front());
        for(auto& wrapper : wrappers) {
          place = find_former_transform(wrapper) * place;
        }
        return HandedPlace(place, is_moved &&
          !has_any(get_recorded(context, copies.front()), PLACED_PROPERTIES));
      }

      void set_place(const NodeId& id, const Matrix& transform) {
        auto target = m_document->get(id);
        if(auto reference = std::get_if<Reference>(&target.m_payload)) {
          if(transform == get_transform(*m_document, reference->m_source)) {
            reference->m_transform = std::nullopt;
          } else {
            reference->m_transform = transform;
          }
        } else {
          target.m_header.m_transform = transform;
        }
        write(*m_document, *m_transaction, id, target);
      }

      void mark_mirrored(std::unordered_set<NodeId>& removed,
          const std::vector<NodeId>& sources) const {
        for(auto& id : std::vector<NodeId>(removed.begin(), removed.end())) {
          if(!m_document->find(id)) {
            continue;
          }
          for(auto& source : sources) {
            if(trace_source(source, find_tree(id), 0) == id ||
                trace_source(id, find_tree(source), 0) == source) {
              removed.insert(source);
            }
          }
        }
      }

      bool shows_another_state(const Context& context, const NodeId& id,
          const NodeId& source) const {
        auto scope = find_context(id);
        auto source_scope = find_context(source);
        return scope && source_scope && scope->m_root != context.m_root &&
          scope->m_kind == ContextKind::INSTANCE &&
          (source_scope->m_kind == ContextKind::INSTANCE ||
            source_scope->m_kind == ContextKind::MAIN) &&
          get_tree(*scope) != get_tree(*source_scope);
      }

      void drop_owners(Overrides& overrides) const {
        if(overrides.m_owners.empty()) {
          return;
        }
        auto recorded = std::unordered_set<NodeId>(
          overrides.m_added.begin(), overrides.m_added.end());
        recorded.insert(
          overrides.m_removed.begin(), overrides.m_removed.end());
        std::erase_if(overrides.m_owners, [&] (const auto& entry) {
          return !recorded.contains(entry.first) &&
            !overrides.m_reordered.contains(entry.first);
        });
      }

      void clear_removed(const Context& context, const NodeId& id,
          const NodeId& source) {
        auto children = get_source_children(*m_document, source);
        if(!children || children->empty()) {
          return;
        }
        auto list = *children;
        auto is_cleared = [&] (const Context& scope,
            const Overrides& overrides, const NodeId& child) {
          if(find_recorder(scope, overrides, child) != id) {
            return false;
          }
          auto removed = std::unordered_set<NodeId>({child});
          mark_mirrored(removed, list);
          return std::any_of(list.begin(), list.end(),
            [&] (const auto& child) { return removed.contains(child); });
        };
        for(auto scope = find_context(id); scope;
            scope = find_outer_context(*scope)) {
          if(auto overrides = get_overrides(*scope); overrides &&
              std::ranges::any_of(overrides->m_removed,
                [&] (const auto& child) {
                  return is_cleared(*scope, *overrides, child);
                })) {
            edit_overrides(*scope, [&] (auto& overrides) {
              std::erase_if(overrides.m_removed, [&] (const auto& child) {
                return is_cleared(*scope, overrides, child);
              });
              drop_owners(overrides);
            });
          }
          if(scope->m_root == context.m_root) {
            break;
          }
        }
      }

      void clear_shown(const Context& context, const NodeId& id,
          const NodeId& source) {
        auto tree = find_tree(source);
        auto shown = std::vector<NodeId>();
        auto layers = std::unordered_set<NodeId>();
        auto is_shown = [&] (const NodeId& layer) {
          if(shown.empty()) {
            shown.push_back(source);
            for(auto i = std::size_t(0); i != shown.size(); ++i) {
              if(auto children = get_source_children(*m_document, shown[i])) {
                shown.insert(shown.end(), children->begin(), children->end());
              }
            }
            layers.insert(shown.begin(), shown.end());
          }
          if(layers.contains(layer)) {
            return true;
          }
          if(!m_document->find(layer) || find_tree(layer) == tree) {
            return false;
          }
          auto removed = std::unordered_set<NodeId>({layer});
          mark_mirrored(removed, shown);
          return removed.size() != 1;
        };
        for(auto scope = find_context(id); scope;
            scope = find_outer_context(*scope)) {
          if(auto overrides = get_overrides(*scope);
              overrides && !overrides->m_removed.empty()) {
            auto cleared = std::unordered_set<NodeId>();
            for(auto& layer : overrides->m_removed) {
              if(find_recorder(*scope, *overrides, layer) == id &&
                  is_shown(layer)) {
                cleared.insert(layer);
              }
            }
            if(!cleared.empty()) {
              edit_overrides(*scope, [&] (auto& overrides) {
                std::erase_if(overrides.m_removed, [&] (const auto& layer) {
                  return cleared.contains(layer);
                });
                drop_owners(overrides);
              });
            }
          }
          if(scope->m_root == context.m_root) {
            break;
          }
        }
      }

      std::shared_ptr<FormerCells> find_former_cells(
          const NodeId& source) {
        auto group = m_document->get(source).get_group();
        if(!group || !group->m_repeat_grid) {
          return nullptr;
        }
        index_unchanged();
        auto former = find_former(source);
        auto former_group = former ? former->get_group() : nullptr;
        if(!former_group || !former_group->m_repeat_grid ||
            former->m_children.empty()) {
          return nullptr;
        }
        if(!m_former_cells || m_former_cells->m_former != former) {
          m_former_cells = std::make_shared<FormerCells>();
          m_former_cells->m_former = former;
          m_former_cells->m_cells = former->m_children;
          m_former_cells->m_index.insert(
            former->m_children.begin(), former->m_children.end());
        }
        auto& cells = *m_former_cells;
        cells.m_shown.clear();
        cells.m_former_columns = static_cast<std::size_t>(
          std::max(former_group->m_repeat_grid->m_column_count, 1));
        cells.m_columns = static_cast<std::size_t>(
          std::max(group->m_repeat_grid->m_column_count, 1));
        cells.m_is_resized = former_group->m_repeat_grid->m_column_count !=
          group->m_repeat_grid->m_column_count ||
          former_group->m_repeat_grid->m_row_count !=
            group->m_repeat_grid->m_row_count;
        return m_former_cells;
      }

      bool follow_grid(
          const Context& context, const NodeId& id, const NodeId& source) {
        auto group = m_document->get(id).get_group();
        auto source_group = m_document->get(source).get_group();
        if(!group || !group->m_repeat_grid || group->m_repeat_grid == (
            source_group ? source_group->m_repeat_grid : std::nullopt) ||
            m_document->get(id).m_children.empty() ||
            !has_any(get_overridden(context, id), STRUCTURE_PROPERTIES)) {
          return false;
        }
        auto cells = find_former_cells(source);
        if(!cells) {
          return false;
        }
        auto& former = *cells->m_former->get_group()->m_repeat_grid;
        auto& current = *source_group->m_repeat_grid;
        auto grid = *group->m_repeat_grid;
        if(grid.m_cell_size != former.m_cell_size ||
            grid.m_cell_size != current.m_cell_size) {
          return false;
        }
        if(grid.m_column_count == former.m_column_count &&
            is_near(grid.m_column_spacing, former.m_column_spacing) &&
            is_near(grid.m_size.m_width, former.m_size.m_width)) {
          grid.m_column_spacing = current.m_column_spacing;
          grid.m_size.m_width = current.m_size.m_width;
        }
        if(grid.m_row_count == former.m_row_count &&
            is_near(grid.m_row_spacing, former.m_row_spacing) &&
            is_near(grid.m_size.m_height, former.m_size.m_height)) {
          grid.m_row_spacing = current.m_row_spacing;
          grid.m_size.m_height = current.m_size.m_height;
        }
        auto count =
          static_cast<int>(m_document->get(id).m_children.size());
        auto is_incomplete = m_is_following_layouts &&
          count < grid.m_column_count * grid.m_row_count;
        if(grid == *group->m_repeat_grid && !is_incomplete) {
          return false;
        }
        auto payload = *group;
        auto size = grid.m_size;
        if(is_incomplete && grid.m_column_count == current.m_column_count &&
            count == former.m_column_count * grid.m_row_count) {
          payload.m_repeat_grid->m_column_count = former.m_column_count;
        }
        payload.m_repeat_grid->m_column_spacing = grid.m_column_spacing;
        payload.m_repeat_grid->m_row_spacing = grid.m_row_spacing;
        m_transaction->replace_payload(id, std::move(payload));
        ResizeRepeatGridCommand(id, size).apply(*m_document, *m_transaction);
        invalidate(context);
        record_structure(context, id, source);
        return true;
      }

      std::size_t find_own_capacity(const Context& context, const NodeId& id,
          const NodeId& source) {
        auto group = m_document->get(id).get_group();
        if(!group || !group->m_repeat_grid ||
            !has_any(get_overridden(context, id), STRUCTURE_PROPERTIES)) {
          return std::numeric_limits<std::size_t>::max();
        }
        auto cells = find_former_cells(source);
        if(!cells || !cells->m_is_resized) {
          return std::numeric_limits<std::size_t>::max();
        }
        auto& grid = *group->m_repeat_grid;
        auto& former = *cells->m_former->get_group()->m_repeat_grid;
        if(grid.m_column_count == former.m_column_count &&
            grid.m_row_count == former.m_row_count) {
          return std::numeric_limits<std::size_t>::max();
        }
        return static_cast<std::size_t>(std::max(grid.m_column_count, 1)) *
          std::max(grid.m_row_count, 1);
      }

      bool refill_grid(const NodeId& id,
          const std::vector<std::size_t>& vacated, std::size_t capacity) {
        if(capacity == std::numeric_limits<std::size_t>::max()) {
          return false;
        }
        auto is_refilled = false;
        for(auto& index : vacated) {
          auto& cells = m_document->get(id).m_children;
          if(cells.empty() || cells.size() >= capacity) {
            break;
          }
          auto place = std::min(index, cells.size());
          auto cell = cells[std::min(place, cells.size() - 1)];
          auto layers = std::unordered_map<NodeId, NodeId>();
          auto copy = clone_subtree(
            *m_document, *m_transaction, cell, id, place, layers);
          unlink(copy, SyncMap());
          is_refilled = true;
        }
        return is_refilled;
      }

      std::size_t hash_shown(const NodeId& id) const {
        auto hash = std::size_t(0);
        auto add = [&] (std::size_t value) {
          hash = hash * 1099511628211ull + value + 1;
        };
        auto node = find_rendered_node(*m_document, id);
        if(!node) {
          return hash;
        }
        add(static_cast<std::size_t>(node->get_kind()));
        add(node->m_header.m_is_visible);
        if(auto text = node->get_text()) {
          add(std::hash<std::u16string_view>()(*text->m_content));
        }
        if(auto children = get_source_children(*m_document, id)) {
          for(auto& child : *children) {
            add(hash_shown(child));
          }
        }
        return hash;
      }

      bool is_shown_alike(const NodeId& id, const NodeId& other) const {
        auto node = find_rendered_node(*m_document, id);
        auto counterpart = find_rendered_node(*m_document, other);
        auto children = get_source_children(*m_document, id);
        auto counterparts = get_source_children(*m_document, other);
        if(!node || !counterpart || !children || !counterparts ||
            node->get_kind() != counterpart->get_kind() ||
            node->m_header.m_is_visible != counterpart->m_header.m_is_visible ||
            node->m_header.m_opacity != counterpart->m_header.m_opacity ||
            children->size() != counterparts->size()) {
          return false;
        }
        auto role = get_instance_role(*node);
        auto other_role = get_instance_role(*counterpart);
        if(!role != !other_role || role &&
            (role->m_component != other_role->m_component ||
              role->m_state != other_role->m_state) ||
            !node->get_group() && node->m_payload != counterpart->m_payload) {
          return false;
        }
        for(auto i = std::size_t(0); i != children->size(); ++i) {
          auto& child = (*children)[i];
          auto& match = (*counterparts)[i];
          if(!is_near(get_transform(*m_document, child),
              get_transform(*m_document, match)) ||
              !is_shown_alike(child, match)) {
            return false;
          }
        }
        return true;
      }

      NodeId find_repeated_cell(FormerCells& cells,
          const std::vector<NodeId>& children, std::size_t position) const {
        if(cells.m_shown.empty()) {
          for(auto i = std::size_t(0); i != children.size(); ++i) {
            if(cells.m_index.contains(children[i])) {
              cells.m_shown[hash_shown(children[i])].push_back(i);
            }
          }
        }
        auto entry = cells.m_shown.find(hash_shown(children[position]));
        if(entry == cells.m_shown.end()) {
          return NodeId();
        }
        auto& candidates = entry->second;
        auto next = std::ranges::lower_bound(candidates, position);
        for(auto i = next; i != candidates.begin(); --i) {
          auto& cell = children[*std::prev(i)];
          if(is_shown_alike(cell, children[position])) {
            return cell;
          }
        }
        for(auto i = next; i != candidates.end(); ++i) {
          if(is_shown_alike(children[*i], children[position])) {
            return children[*i];
          }
        }
        return NodeId();
      }

      NodeId find_former_cell(FormerCells& cells,
          const std::vector<NodeId>& children, std::size_t position) const {
        if(cells.m_index.contains(children[position])) {
          return NodeId();
        }
        if(!cells.m_is_resized) {
          return find_repeated_cell(cells, children, position);
        }
        auto count = cells.m_cells.size();
        auto rows =
          (count + cells.m_former_columns - 1) / cells.m_former_columns;
        auto row = std::min(position / cells.m_columns, rows - 1);
        auto column =
          std::min(position % cells.m_columns, cells.m_former_columns - 1);
        return cells.m_cells[
          std::min(row * cells.m_former_columns + column, count - 1)];
      }

      bool is_shown_as_source(const NodeId& id) const {
        auto& node = m_document->get(id);
        auto reference = node.get_reference();
        return reference && !reference->m_transform && std::ranges::all_of(
          node.m_children, [&] (const auto& child) {
            return is_shown_as_source(child);
          });
      }

      bool match_layers(const NodeId& id, const NodeId& other,
          std::unordered_map<NodeId, NodeId>& matches) const {
        auto node = find_rendered_node(*m_document, id);
        auto counterpart = find_rendered_node(*m_document, other);
        auto children = get_source_children(*m_document, id);
        auto counterparts = get_source_children(*m_document, other);
        if(!node || !counterpart || !children || !counterparts ||
            node->get_kind() != counterpart->get_kind() ||
            children->size() != counterparts->size()) {
          return false;
        }
        matches.emplace(id, other);
        for(auto i = std::size_t(0); i != children->size(); ++i) {
          if(!match_layers((*children)[i], (*counterparts)[i], matches)) {
            return false;
          }
        }
        return true;
      }

      NodeId clone_cell(const Context& context, const NodeId& id,
          std::size_t index, const NodeId& cell, const NodeId& cell_source,
          const NodeId& source, std::vector<ClonedCell>& cloned,
          std::map<NodeId, NodeId>& inserted) {
        if(is_shown_as_source(cell)) {
          return NodeId();
        }
        auto clone = ClonedCell();
        if(!match_layers(cell_source, source, clone.m_sources)) {
          return NodeId();
        }
        auto former_transform = get_transform(*m_document, cell_source);
        auto inverse = Rellu::invert(former_transform);
        if(!inverse) {
          return NodeId();
        }
        auto offset = get_transform(*m_document, source) * *inverse;
        auto sources = get_sources(context, cell);
        for(auto& entry : sources) {
          if(get_nested_role(entry.first)) {
            write_sync_map(entry.first);
          }
        }
        auto copy = clone_subtree(
          *m_document, *m_transaction, cell, id, index, clone.m_layers);
        for(auto& entry : sources) {
          auto match = clone.m_sources.find(entry.second);
          if(match == clone.m_sources.end()) {
            continue;
          }
          auto& layer = clone.m_layers.at(entry.first);
          if(auto reference = m_document->get(layer).get_reference()) {
            auto target = *reference;
            target.m_source = match->second;
            m_transaction->replace_payload(layer, std::move(target));
          }
          auto owner = find_instance(
            *m_document, m_document->get(layer).m_parent);
          if(owner.is_nil() || !is_ancestor(*m_document, copy, owner)) {
            inserted.emplace(layer, match->second);
            add_copy(context, layer, match->second);
          }
        }
        for(auto& entry : clone.m_layers) {
          if(get_nested_role(entry.second)) {
            edit_role(*m_document, *m_transaction, entry.second,
              [&] (auto& role) {
                remap(role.m_sync_map, {}, clone.m_sources);
                remap_sources(role.m_overrides, clone.m_sources);
              });
          }
        }
        set_place(copy, offset * get_transform(*m_document, cell));
        cloned.push_back(std::move(clone));
        return copy;
      }

      void remap_sources(Overrides& overrides,
          const std::unordered_map<NodeId, NodeId>& sources) const {
        for(auto& id : overrides.m_removed) {
          remap(id, sources);
        }
        remap_keys(overrides.m_reordered, sources);
        remap_keys(overrides.m_owners, sources);
      }

      void keep_cloned_overrides(
          const NodeId& id, const std::vector<ClonedCell>& cloned) {
        if(cloned.empty()) {
          return;
        }
        for(auto scope = find_context(id); scope;
            scope = find_outer_context(*scope)) {
          auto overrides = get_overrides(*scope);
          if(!overrides) {
            continue;
          }
          auto copied = *overrides;
          auto added = std::unordered_set<NodeId>(
            overrides->m_added.begin(), overrides->m_added.end());
          auto removed = std::unordered_set<NodeId>(
            overrides->m_removed.begin(), overrides->m_removed.end());
          for(auto& cell : cloned) {
            auto copy_entries = [&] (const auto& entries, auto& copies,
                const NodeId& layer, const NodeId& copy) {
              if(auto entry = entries.find(layer); entry != entries.end()) {
                auto match = entry->second;
                remap(match, cell.m_layers);
                remap(match, cell.m_sources);
                copies.insert_or_assign(copy, match);
              }
            };
            for(auto& [layer, copy] : cell.m_layers) {
              if(auto names = overrides->m_properties.find(layer);
                  names != overrides->m_properties.end()) {
                copied.m_properties.insert_or_assign(copy, names->second);
              }
              if(added.contains(layer)) {
                copied.m_added.push_back(copy);
              }
            }
            for(auto& [layer, copy] : cell.m_sources) {
              if(removed.contains(layer)) {
                copied.m_removed.push_back(copy);
              }
            }
            for(auto layers : {&cell.m_layers, &cell.m_sources}) {
              for(auto& [layer, copy] : *layers) {
                copy_entries(
                  overrides->m_reordered, copied.m_reordered, layer, copy);
                copy_entries(
                  overrides->m_owners, copied.m_owners, layer, copy);
              }
            }
          }
          if(copied != *overrides) {
            edit_overrides(*scope, [&] (auto& overrides) {
              overrides = copied;
            });
          }
        }
      }

      std::optional<Matrix> find_framed_place(const Context& context,
          const NodeId& id, const NodeId& source, const NodeId& layer) const {
        auto& node = m_document->get(id);
        auto& children = node.m_children;
        auto& source_children = m_document->get(source).m_children;
        if(node.get_reference() || children.empty() ||
            source_children.empty() || source_children.front() == layer ||
            get_source(context, children.front()) != source_children.front() ||
            !is_padded(id) || !is_padded(source)) {
          return std::nullopt;
        }
        auto find_corner = [&] (const NodeId& id) {
          auto& padding = find_rendered_node(*m_document, id)->get_group()->
            m_padding->m_padding;
          return get_transform(
            *m_document, m_document->get(id).m_children.front()) *
              make_translation(padding.m_left, padding.m_top);
        };
        auto inverse = Rellu::invert(find_corner(source));
        if(!inverse) {
          return std::nullopt;
        }
        auto offset = find_corner(id) * *inverse;
        auto is_framed = std::any_of(
          children.begin() + 1, children.end(), [&] (const auto& child) {
            auto child_source = get_source(context, child);
            return m_document->find(child_source) &&
              is_near(get_transform(*m_document, child),
                offset * get_transform(*m_document, child_source));
          });
        if(!is_framed || is_near(offset, Matrix())) {
          return std::nullopt;
        }
        return offset * get_transform(*m_document, layer);
      }

      bool sync_structure(const Context& context, const NodeId& id,
          const NodeId& source) {
        auto node = m_document->find(id);
        if(!node) {
          return false;
        }
        if(auto reference = node->get_reference();
            reference && !reference->m_has_children) {
          return false;
        }
        auto list = get_source_children(*m_document, source);
        if(!list) {
          return false;
        }
        auto arrangement = arrange(source, *list);
        auto& source_children = arrangement->m_children;
        auto is_switched = shows_another_state(context, id, source);
        auto removed = std::unordered_set<NodeId>();
        auto added = std::unordered_set<NodeId>();
        auto reordered = std::unordered_set<NodeId>();
        for(auto scope = find_context(id); scope;
            scope = find_outer_context(*scope)) {
          if(auto overrides = get_overrides(*scope)) {
            removed.insert(
              overrides->m_removed.begin(), overrides->m_removed.end());
            added.insert(overrides->m_added.begin(), overrides->m_added.end());
            for(auto& entry : overrides->m_reordered) {
              reordered.insert(entry.second);
            }
          }
          if(scope->m_root == context.m_root) {
            break;
          }
        }
        auto previous_children = m_previous_children.find(source);
        if(previous_children == m_previous_children.end()) {
          mark_mirrored(removed, source_children);
        }
        auto is_changed = false;
        auto inherited = std::unordered_set<NodeId>();
        if(!added.empty() && previous_children != m_previous_children.end()) {
          inherited.insert(previous_children->second.begin(),
            previous_children->second.end());
        }
        auto tree = find_tree(source);
        auto buffer = std::exchange(m_mirrored_layers, MirroredLayers());
        auto& [layers, mirrored, copies] = buffer;
        layers = m_document->get(id).m_children;
        find_mirrored_children(context, layers, *arrangement, mirrored);
        copies.assign(source_children.size(), MirroredChild::NONE);
        for(auto i = std::size_t(0); i != layers.size(); ++i) {
          if(auto rank = mirrored[i].m_rank; rank != MirroredChild::NONE &&
              copies[rank] == MirroredChild::NONE) {
            copies[rank] = i;
          }
        }
        auto is_kept = [&] (const NodeId& id, const MirroredChild& child) {
          return child.m_source.is_nil() ||
            child.m_rank != MirroredChild::NONE ||
            added.contains(id) && !inherited.contains(child.m_source);
        };
        auto group = m_document->get(id).get_group();
        auto is_indexed = previous_children != m_previous_children.end() &&
          !(group && group->m_repeat_grid);
        auto leaving = std::optional<std::unordered_set<NodeId>>();
        auto find_leaving = [&] () -> const std::unordered_set<NodeId>& {
          if(leaving) {
            return *leaving;
          }
          leaving.emplace();
          for(auto i = std::size_t(0); i != layers.size(); ++i) {
            auto& child_source = mirrored[i].m_source;
            if(!is_kept(layers[i], mirrored[i]) && (
                !m_document->find(child_source) ||
                find_tree(child_source) == tree)) {
              leaving->insert(layers[i]);
            }
          }
          return *leaving;
        };
        auto inserted = std::map<NodeId, NodeId>();
        auto former_cells = std::shared_ptr<FormerCells>();
        auto is_sought = false;
        auto cloned = std::vector<ClonedCell>();
        auto masks = std::optional<std::vector<NodeId>>();
        auto previous = NodeId();
        auto position = std::size_t(0);
        auto is_shifted = false;
        auto is_filled = false;
        auto capacity = std::optional<std::size_t>();
        for(auto i = std::size_t(0); i != source_children.size(); ++i) {
          auto& child = source_children[i];
          if(copies[i] != MirroredChild::NONE) {
            previous = layers[copies[i]];
            position = copies[i];
            is_shifted = true;
            continue;
          }
          if(is_switched || (previous_children == m_previous_children.end() ?
              removed.contains(child) :
              arrangement->m_previous.contains(child))) {
            continue;
          }
          auto& children = m_document->get(id).m_children;
          auto index = std::size_t(0);
          if(is_indexed) {
            index = find_added_index(id, find_leaving(), i);
          } else if(!previous.is_nil()) {
            auto shift = is_shifted && children.size() > layers.size() ?
              children.size() - layers.size() : 0;
            index = find_index(children, previous, position + shift) + 1;
          }
          if(!capacity) {
            capacity = find_own_capacity(context, id, source);
          }
          if(children.size() >= *capacity) {
            is_filled = true;
            continue;
          }
          clear_removed(context, id, child);
          auto moved = get_copies(context, child);
          auto is_moved = moved.size() == 1;
          auto is_released = is_moved && was_background(moved.front());
          auto handed_place = find_handed_place(context, id, child);
          auto copy = relocate(context, id, child, index);
          auto is_referenced = false;
          if(handed_place && !copy.is_nil()) {
            set_place(copy, handed_place->m_transform);
            if(handed_place->m_is_moved) {
              edit_overrides(context, [&] (auto& overrides) {
                add_name(overrides.m_properties[copy], "transform");
              });
            }
          }
          auto is_cloned = false;
          if(copy.is_nil() && !std::exchange(is_sought, true)) {
            former_cells = find_former_cells(source);
          }
          if(copy.is_nil() && former_cells) {
            auto former =
              find_former_cell(*former_cells, source_children, i);
            auto cell = MirroredChild::NONE;
            if(auto rank = arrangement->m_ranks.find(former);
                rank != arrangement->m_ranks.end()) {
              cell = copies[rank->second];
            } else if(!former.is_nil()) {
              cell = static_cast<std::size_t>(std::ranges::find(
                mirrored, former, &MirroredChild::m_source) -
                mirrored.begin());
            }
            if(cell < layers.size()) {
              copy = clone_cell(context, id, index, layers[cell], former,
                child, cloned, inserted);
              is_cloned = !copy.is_nil();
              if(is_cloned && former_cells->m_is_resized) {
                continue_series(*m_document, *m_transaction, copy, i);
              }
            }
          }
          if(copy.is_nil()) {
            clear_shown(context, id, child);
            if(can_contain(
                m_document->get(id).m_payload, NodeKind::REFERENCE)) {
              if(!masks) {
                masks = find_masks(id);
              }
              auto released = find_released_mask(context, *masks, child);
              auto header = NodeHeader();
              header.m_id =
                released ? released->m_node.get_id() : generate_node_id();
              auto reference = Reference(child);
              if(!released) {
                reference.m_transform =
                  find_framed_place(context, id, source, child);
              }
              copy = m_transaction->insert(
                id, index, std::move(header), std::move(reference));
              add_copy(context, copy, child);
              if(released) {
                keep_released(context, copy, released->m_node);
                keep_released_layers(context, copy, released->m_layers);
              } else {
                is_referenced = !is_moved;
              }
            } else {
              auto mapping = std::unordered_map<NodeId, NodeId>();
              write_sync_maps(child);
              copy = clone_subtree(
                *m_document, *m_transaction, child, id, index, mapping);
              invalidate(context);
            }
            inserted.emplace(copy, child);
          }
          if(is_moved && !is_cloned && !m_created.contains(copy)) {
            if(!m_created.contains(id)) {
              resync(context, copy);
            } else if(is_released && has_own_frame(m_document->get(id))) {
              resync(context, find_shown_mains(context), copy, copy);
            }
          }
          if(!is_referenced) {
            masks = std::nullopt;
          }
          previous = copy;
          position = index;
          is_shifted = false;
          is_changed = true;
        }
        if(is_changed) {
          layers = m_document->get(id).m_children;
          find_mirrored_children(context, layers, *arrangement, mirrored);
        }
        auto count = m_document->get_modification_count();
        auto is_adopted = false;
        auto vacated = std::vector<std::size_t>();
        for(auto i = std::size_t(0); i != layers.size(); ++i) {
          auto& child = layers[i];
          if(is_adopted || !mirrored[i].m_is_known &&
              m_document->get_modification_count() != count) {
            mirrored[i] =
              find_mirrored_child(context, child, *arrangement);
          }
          auto child_source = mirrored[i].m_source;
          if(is_kept(child, mirrored[i])) {
            continue;
          }
          auto moved = m_document->find(child_source);
          if(moved && (is_switched || find_tree(child_source) != tree)) {
            continue;
          }
          auto kept = std::vector<NodeId>();
          collect_materialized(*m_document, child, kept);
          auto host = moved ?
            find_host(context, moved->m_parent, !kept.empty()) : NodeId();
          if(!host.is_nil() && host != id && host != child &&
              !is_ancestor(*m_document, child, host)) {
            adopt(context, host, child, child_source);
            is_adopted = true;
            if(!m_created.contains(host)) {
              resync(context, child);
            }
            invalidate(context);
          } else {
            remove_copy(context, child);
            vacated.push_back(i);
          }
          is_changed = true;
        }
        if(!vacated.empty() && refill_grid(id, vacated, capacity ?
            *capacity : find_own_capacity(context, id, source))) {
          is_filled = true;
        }
        if(!inserted.empty() || is_changed) {
          update_sync_map(context, inserted, false);
        }
        keep_cloned_overrides(id, cloned);
        if(is_filled) {
          record_structure(context, id, source);
        }
        auto& children = m_document->get(id).m_children;
        auto is_ordered = previous_children != m_previous_children.end() &&
          !m_adopting.contains(id) && arrangement->m_is_order_kept ||
          !is_adopted && is_arranged(mirrored);
        m_mirrored_layers = std::move(buffer);
        if(!is_ordered && !is_switched && (reordered.empty() || std::none_of(
            children.begin(), children.end(),
            [&] (const auto& child) { return reordered.contains(child); })) &&
            !is_reordered_by_source(context, id) &&
            reorder(context, id, *arrangement)) {
          invalidate(context);
          is_changed = true;
        }
        return is_changed;
      }

      std::shared_ptr<const Arrangement> arrange(
          const NodeId& source, const std::vector<NodeId>& children) {
        if(m_arrangement && m_arrangement->m_source == source &&
            m_arrangement->m_children == children) {
          return m_arrangement;
        }
        auto arrangement = std::make_shared<Arrangement>();
        arrangement->m_source = source;
        arrangement->m_children = children;
        arrangement->m_ranks.reserve(children.size());
        for(auto i = std::size_t(0); i != children.size(); ++i) {
          arrangement->m_ranks.emplace(children[i], i);
        }
        if(auto previous = m_previous_children.find(source);
            previous != m_previous_children.end()) {
          arrangement->m_previous.insert(
            previous->second.begin(), previous->second.end());
          arrangement->m_is_order_kept =
            has_same_order(previous->second, *arrangement);
        }
        m_arrangement = arrangement;
        return arrangement;
      }

      MirroredChild find_mirrored_child(const Context& context,
          const NodeId& id, const Arrangement& arrangement) const {
        auto child = MirroredChild();
        auto known = m_known_sources.find(context.m_root);
        auto source = known == m_known_sources.end() ||
          id == context.m_root ? nullptr : known->second.find(id);
        child.m_is_known = source != nullptr;
        child.m_source = source ? *source : get_source(context, id);
        if(auto rank = arrangement.m_ranks.find(child.m_source);
            rank != arrangement.m_ranks.end()) {
          child.m_rank = rank->second;
        }
        return child;
      }

      static bool is_arranged(const std::vector<MirroredChild>& children) {
        auto rank = std::size_t(0);
        for(auto& child : children) {
          if(child.m_rank == MirroredChild::NONE) {
            continue;
          } else if(!child.m_is_known || child.m_rank < rank) {
            return false;
          }
          rank = child.m_rank;
        }
        return true;
      }

      static bool has_same_order(
          const std::vector<NodeId>& former, const Arrangement& arrangement) {
        auto last = std::size_t(0);
        for(auto& child : former) {
          auto rank = arrangement.m_ranks.find(child);
          if(rank == arrangement.m_ranks.end()) {
            continue;
          }
          if(rank->second < last) {
            return false;
          }
          last = rank->second;
        }
        return true;
      }

      void find_mirrored_children(const Context& context,
          const std::vector<NodeId>& children, const Arrangement& arrangement,
          std::vector<MirroredChild>& found) const {
        found.resize(children.size());
        auto find = [&] (const auto& id) {
          return find_mirrored_child(context, id, arrangement);
        };
        if(children.size() < PARALLEL_SOURCES) {
          std::ranges::transform(children, found.begin(), find);
        } else {
          std::transform(std::execution::par, children.begin(),
            children.end(), found.begin(), find);
        }
      }

      static std::size_t find_index(const std::vector<NodeId>& children,
          const NodeId& id, std::size_t position) {
        if(position < children.size() && children[position] == id) {
          return position;
        }
        return static_cast<std::size_t>(
          std::ranges::find(children, id) - children.begin());
      }

      bool is_reordered_by_source(
          const Context& context, const NodeId& id) const {
        auto& children = m_document->get(id).m_children;
        for(auto outer = find_outer_context(context); outer;
            outer = find_outer_context(*outer)) {
          auto source = m_document->find(get_source(*outer, context.m_root));
          auto role = source ? get_instance_role(*source) : nullptr;
          if(role && !role->m_overrides.m_reordered.empty() &&
              std::ranges::any_of(children, [&] (const auto& child) {
                return role->m_overrides.m_reordered.contains(
                  get_source(context, child));
              })) {
            return true;
          }
        }
        return false;
      }

      bool reorder(const Context& context, const NodeId& id,
          const Arrangement& arrangement) {
        auto children = m_document->get(id).m_children;
        auto mirrored = std::vector<MirroredChild>();
        find_mirrored_children(context, children, arrangement, mirrored);
        auto slots = std::vector<std::size_t>();
        auto mapped = std::vector<std::pair<std::size_t, NodeId>>();
        for(auto i = std::size_t(0); i != children.size(); ++i) {
          if(auto rank = mirrored[i].m_rank; rank != MirroredChild::NONE) {
            slots.push_back(i);
            mapped.emplace_back(rank, children[i]);
          }
        }
        auto is_before = [] (const auto& left, const auto& right) {
          return left.first < right.first;
        };
        if(std::ranges::is_sorted(mapped, is_before)) {
          return false;
        }
        std::ranges::stable_sort(mapped, is_before);
        auto order = children;
        for(auto i = std::size_t(0); i != slots.size(); ++i) {
          order[slots[i]] = mapped[i].second;
        }
        for(auto i = std::size_t(0); i != order.size(); ++i) {
          if(m_document->get(id).m_children[i] != order[i]) {
            m_transaction->move(order[i], id, i);
          }
        }
        return true;
      }

      std::vector<NodeId> get_trees(const ComponentId& id) const {
        auto trees = std::vector<NodeId>();
        if(auto component = find_component(id)) {
          trees.push_back(component->m_master);
          for(auto& state : component->m_states) {
            trees.push_back(state.m_tree);
          }
        }
        return trees;
      }

      std::optional<ComponentId> find_tree_component(
          const NodeId& root) const {
        if(auto master = m_masters.find(root); master != m_masters.end()) {
          return master->second;
        } else if(auto state = m_states.find(root); state != m_states.end()) {
          return state->second.first;
        }
        return std::nullopt;
      }

      std::vector<Interaction> get_owned(const NodeId& owner) const {
        auto& interactions = m_document->get_prototype().m_interactions;
        auto owned = std::vector<Interaction>();
        if(m_index) {
          if(auto positions = m_index->m_owners.find(owner);
              positions != m_index->m_owners.end()) {
            for(auto position : positions->second) {
              owned.push_back(interactions[m_index->get_index(position)]);
            }
          }
          return owned;
        }
        for(auto& interaction : interactions) {
          if(interaction.m_owner == owner) {
            owned.push_back(interaction);
          }
        }
        return owned;
      }

      const Interaction* find_interaction(const InteractionId& id) const {
        auto& interactions = m_document->get_prototype().m_interactions;
        if(m_index) {
          if(auto position = m_index->m_positions.find(id);
              position != m_index->m_positions.end()) {
            return &interactions[m_index->get_index(position->second)];
          }
          return nullptr;
        }
        for(auto& interaction : interactions) {
          if(interaction.m_id == id) {
            return &interaction;
          }
        }
        return nullptr;
      }

      void index_interactions() {
        auto& interactions = m_document->get_prototype().m_interactions;
        m_index.emplace();
        for(auto i = std::size_t(0); i != interactions.size(); ++i) {
          m_index->m_positions.emplace(interactions[i].m_id, i);
          m_index->m_owners[interactions[i].m_owner].push_back(i);
        }
      }

      void add_interaction(Interaction interaction) {
        auto id = interaction.m_id;
        auto owner = interaction.m_owner;
        m_transaction->add_interaction(std::move(interaction));
        if(m_index) {
          auto position = m_index->m_removed.size() +
            m_document->get_prototype().m_interactions.size() - 1;
          m_index->m_positions.emplace(id, position);
          m_index->m_owners[owner].push_back(position);
        }
      }

      void replace_interaction(Interaction interaction) {
        m_transaction->replace_interaction(std::move(interaction));
      }

      void remove_interaction(const InteractionId& id) {
        if(m_index) {
          auto entry = m_index->m_positions.find(id);
          if(entry != m_index->m_positions.end()) {
            auto position = entry->second;
            std::erase(
              m_index->m_owners[find_interaction(id)->m_owner], position);
            m_index->m_positions.erase(entry);
            m_index->m_removed.insert(std::ranges::lower_bound(
              m_index->m_removed, position), position);
          }
        }
        m_transaction->remove_interaction(id);
      }

      bool push_main_interaction(const InteractionId& id,
          std::unordered_set<ComponentId>& components) {
        auto interaction = find_interaction(id);
        if(!interaction) {
          return false;
        }
        auto copy = *interaction;
        auto node = m_document->find(copy.m_owner);
        auto role = node ? get_instance_role(*node) : nullptr;
        if(!role || !role->m_is_main ||
            is_linked(*m_document, role->m_component)) {
          return false;
        }
        auto tree = get_source_tree(*m_document, *role);
        if(tree.is_nil() || !m_document->find(tree)) {
          return false;
        }
        components.insert(role->m_component);
        for(auto& source : get_owned(tree)) {
          if(derive_inherited_id(source.m_id, copy.m_owner) != copy.m_id) {
            continue;
          }
          if(source.m_trigger != copy.m_trigger ||
              source.m_action != copy.m_action) {
            source.m_trigger = copy.m_trigger;
            source.m_action = copy.m_action;
            replace_interaction(std::move(source));
          }
          return true;
        }
        for(auto& other : get_trees(role->m_component)) {
          for(auto& source : get_owned(other)) {
            if(derive_inherited_id(source.m_id, copy.m_owner) == copy.m_id) {
              return true;
            }
          }
        }
        auto source = copy;
        source.m_id = generate_node_id();
        source.m_owner = tree;
        remove_interaction(copy.m_id);
        add_interaction(std::move(source));
        return true;
      }

      std::optional<InteractionId> remove_main_interaction(
          const InteractionId& id,
          std::unordered_set<ComponentId>& components) {
        if(!m_mains) {
          m_mains.emplace();
          for(auto& entry : m_instances->m_users) {
            for(auto& instance : entry.second) {
              auto node = m_document->find(instance);
              auto role = node ? get_instance_role(*node) : nullptr;
              if(role && role->m_is_main &&
                  !is_linked(*m_document, role->m_component)) {
                m_mains->push_back(MainInstance(instance,
                  get_source_tree(*m_document, *role), role->m_component));
              }
            }
          }
        }
        for(auto& main : *m_mains) {
          for(auto& source : get_owned(main.m_tree)) {
            if(derive_inherited_id(source.m_id, main.m_instance) == id) {
              remove_interaction(source.m_id);
              components.insert(main.m_component);
              return source.m_id;
            }
          }
        }
        return std::nullopt;
      }

      void inherit_interactions(const NodeId& instance) {
        auto node = m_document->find(instance);
        auto role = node ? get_instance_role(*node) : nullptr;
        if(!role) {
          return;
        }
        auto tree = get_source_tree(*m_document, *role);
        auto kept = std::unordered_set<InteractionId>();
        auto qualifier = to_string(instance);
        for(auto& source : get_owned(tree)) {
          auto copy = source;
          copy.m_id = derive_inherited_id(
            make_inheritance_seed(source.m_id), qualifier);
          copy.m_owner = instance;
          kept.insert(copy.m_id);
          if(auto existing = find_interaction(copy.m_id)) {
            copy.m_is_enabled = existing->m_is_enabled;
            if(*existing != copy) {
              replace_interaction(std::move(copy));
            }
          } else {
            add_interaction(std::move(copy));
          }
        }
        for(auto& other : get_trees(role->m_component)) {
          if(other == tree) {
            continue;
          }
          for(auto& source : get_owned(other)) {
            auto id = derive_inherited_id(
              make_inheritance_seed(source.m_id), qualifier);
            if(!kept.contains(id) && find_interaction(id)) {
              remove_interaction(id);
            }
          }
        }
      }

      void sync_interactions(const ChangeSet& changes) {
        auto components = std::unordered_set<ComponentId>();
        auto instances = std::vector<NodeId>();
        for(auto& id : changes.m_inserted) {
          if(auto node = m_document->find(id);
              node && get_instance_role(*node)) {
            instances.push_back(id);
          }
        }
        for(auto& change : changes.m_modified) {
          if(is_set(change.m_mask, ChangeMask::ROLES)) {
            if(auto node = m_document->find(change.m_id);
                node && get_instance_role(*node)) {
              instances.push_back(change.m_id);
            }
          }
        }
        if(changes.m_interactions.empty() && instances.empty()) {
          return;
        }
        get_instances(ComponentId());
        index_interactions();
        auto removed = std::vector<InteractionId>();
        for(auto& id : changes.m_interactions) {
          if(find_interaction(id)) {
            if(!push_main_interaction(id, components)) {
              if(auto interaction = find_interaction(id)) {
                if(auto component =
                    find_tree_component(interaction->m_owner)) {
                  components.insert(*component);
                }
              }
            }
          } else {
            removed.push_back(id);
            if(auto source = remove_main_interaction(id, components)) {
              removed.push_back(*source);
            }
          }
        }
        if(!removed.empty()) {
          auto seeds = std::vector<InheritanceSeed>();
          for(auto& id : removed) {
            seeds.push_back(make_inheritance_seed(id));
          }
          auto all = std::unordered_set<NodeId>();
          for(auto& entry : m_instances->m_users) {
            all.insert(entry.second.begin(), entry.second.end());
          }
          auto owners = std::vector<NodeId>();
          for(auto& entry : m_index->m_owners) {
            if(all.contains(entry.first)) {
              owners.push_back(entry.first);
            }
          }
          for(auto& owner : owners) {
            auto qualifier = to_string(owner);
            for(auto& seed : seeds) {
              auto copy = derive_inherited_id(seed, qualifier);
              if(find_interaction(copy)) {
                remove_interaction(copy);
              }
            }
          }
        }
        for(auto& component : components) {
          auto& list = get_instances(component);
          instances.insert(instances.end(), list.begin(), list.end());
        }
        auto visited = std::unordered_set<NodeId>();
        for(auto& instance : instances) {
          if(visited.insert(instance).second) {
            inherit_interactions(instance);
          }
        }
        m_index.reset();
        m_mains.reset();
      }
  };

  std::unordered_set<ComponentId> find_nested_components(
      const Document& document, const ComponentId& component) {
    auto& components = document.get_resources().m_components;
    auto nested = std::unordered_set<ComponentId>({component});
    auto pending = std::vector<ComponentId>({component});
    while(!pending.empty()) {
      auto entry = components.find(pending.back());
      pending.pop_back();
      if(entry == components.end()) {
        continue;
      }
      auto nodes = std::vector<NodeId>({entry->second.m_master});
      for(auto& state : entry->second.m_states) {
        nodes.push_back(state.m_tree);
      }
      while(!nodes.empty()) {
        auto node = document.find(nodes.back());
        nodes.pop_back();
        if(!node) {
          continue;
        }
        if(auto role = get_instance_role(*node)) {
          if(nested.insert(role->m_component).second) {
            pending.push_back(role->m_component);
          }
        }
        nodes.insert(
          nodes.end(), node->m_children.begin(), node->m_children.end());
      }
    }
    return nested;
  }

  std::vector<NodeId> find_recursive_instances(
      const Document& document, const ChangeSet& changes) {
    auto pending = std::vector<NodeId>();
    for(auto nodes : {&changes.m_inserted, &changes.m_moved}) {
      for(auto& id : *nodes) {
        auto node = document.find(id);
        if(node && !find_instance(document, node->m_parent).is_nil()) {
          pending.push_back(id);
        }
      }
    }
    auto instances = std::vector<NodeId>();
    auto visited = std::unordered_set<NodeId>();
    auto nested =
      std::unordered_map<ComponentId, std::unordered_set<ComponentId>>();
    while(!pending.empty()) {
      auto id = pending.back();
      pending.pop_back();
      if(!visited.insert(id).second) {
        continue;
      }
      auto& node = document.get(id);
      if(auto role = get_instance_role(node)) {
        auto entry = nested.find(role->m_component);
        if(entry == nested.end()) {
          entry = nested.emplace(role->m_component,
            find_nested_components(document, role->m_component)).first;
        }
        auto is_recursive = false;
        for(auto owner = find_instance(document, node.m_parent);
            !owner.is_nil() && !is_recursive;
            owner = find_instance(document, document.get(owner).m_parent)) {
          is_recursive = entry->second.contains(
            get_instance_role(document.get(owner))->m_component);
        }
        if(is_recursive) {
          instances.push_back(id);
          continue;
        }
      }
      pending.insert(
        pending.end(), node.m_children.begin(), node.m_children.end());
    }
    return instances;
  }

  bool is_in_own_component(const Document& document, const NodeId& id) {
    auto& node = document.get(id);
    auto nested = find_nested_components(
      document, get_instance_role(node)->m_component);
    for(auto owner = find_instance(document, node.m_parent); !owner.is_nil();
        owner = find_instance(document, document.get(owner).m_parent)) {
      if(nested.contains(
          get_instance_role(document.get(owner))->m_component)) {
        return true;
      }
    }
    return false;
  }

  void detach_instance(
      const Document& document, Transaction& transaction, const NodeId& id) {
    materialize_references(document, transaction, std::vector{id});
    auto pending = std::vector<NodeId>({id});
    while(!pending.empty()) {
      auto current = pending.back();
      pending.pop_back();
      auto node = document.get(current);
      if(auto role = get_instance_role(node);
          role && is_in_own_component(document, current)) {
        for(auto& state : role->m_states) {
          if(document.find(state.m_tree)) {
            transaction.remove(state.m_tree);
          }
        }
        auto header = node.m_header;
        header.m_opaque = OpaqueData();
        transaction.replace_header(std::move(header));
        auto group = *node.get_group();
        group.m_component_instance = std::nullopt;
        transaction.replace_payload(current, std::move(group));
      }
      pending.insert(
        pending.end(), node.m_children.begin(), node.m_children.end());
    }
  }

  bool is_arranged(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    auto group = node ? node->get_group() : nullptr;
    return group && (group->m_stack || group->m_padding);
  }

  bool is_in_main(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    for(node = node ? document.find(node->m_parent) : nullptr; node;
        node = document.find(node->m_parent)) {
      if(auto role = get_instance_role(*node)) {
        return role->m_is_main;
      }
    }
    return false;
  }

  bool is_nested_role_change(
      const Document& document, const NodeChange& change) {
    if(!is_set(change.m_mask, ChangeMask::ROLES) ||
        !is_arranged(document, change.m_id)) {
      return false;
    }
    auto role = get_instance_role(document.get(change.m_id));
    return role && !role->m_is_main && is_in_main(document, change.m_id);
  }

  bool is_layer_edited(const Document& document, const NodeId& id,
      const std::unordered_set<NodeId>& edited) {
    if(edited.contains(id)) {
      return true;
    }
    return std::ranges::any_of(edited, [&] (const auto& layer) {
      auto node = document.find(layer);
      if(!node) {
        return false;
      }
      auto owner = find_instance(document, node->m_parent);
      if(owner.is_nil()) {
        return false;
      }
      auto& role = *get_instance_role(document.get(owner));
      auto source = role.m_sync_map.find(layer);
      return role.m_is_main && source != role.m_sync_map.end() &&
        source->second == id;
    });
  }

  bool is_background_edited(const Document& document, const Node& node,
      const std::unordered_set<NodeId>& edited) {
    if(!node.m_children.empty() &&
        is_layer_edited(document, node.m_children.front(), edited)) {
      return true;
    }
    auto& records = document.get_original_records();
    auto record = std::find_if(records.begin(), records.end(),
      [&] (const auto& entry) {
        return entry.first == node.get_id();
      });
    return record != records.end() && record->second &&
      !record->second->m_children.empty() &&
      is_layer_edited(document, record->second->m_children.front(), edited) &&
      !document.find(record->second->m_children.front());
  }

  bool is_main_padding_change(const Document& document,
      const NodeChange& change, const std::unordered_set<NodeId>& edited) {
    if(!is_set(change.m_mask, ChangeMask::ROLES)) {
      return false;
    }
    auto node = document.find(change.m_id);
    auto group = node ? node->get_group() : nullptr;
    if(!group || !group->m_padding ||
        !is_background_edited(document, *node, edited)) {
      return false;
    } else if(group->m_component_instance) {
      return group->m_component_instance->m_is_main;
    }
    return is_in_main(document, change.m_id) ||
      is_definition(document, find_root(document, change.m_id));
  }

  bool is_own_padding_change(const Document& document,
      const NodeChange& change, const std::unordered_set<NodeId>& edited) {
    if(!is_set(change.m_mask, ChangeMask::ROLES)) {
      return false;
    }
    auto node = document.find(change.m_id);
    auto group = node ? node->get_group() : nullptr;
    if(!group || !group->m_padding ||
        find_instance(document, change.m_id).is_nil()) {
      return false;
    }
    return is_background_edited(document, *node, edited);
  }

  bool is_arranged_placement(
      const Document& document, const NodeChange& change) {
    if(!is_set(change.m_mask, ChangeMask::TRANSFORM)) {
      return false;
    }
    auto node = document.find(change.m_id);
    return node && is_arranged(document, node->m_parent) &&
      is_definition(document, find_root(document, change.m_id));
  }

  bool is_fitted_background(
      const Document& document, const NodeChange& change) {
    if(!is_set(
        change.m_mask, ChangeMask::TRANSFORM | ChangeMask::GEOMETRY)) {
      return false;
    }
    auto node = document.find(change.m_id);
    auto parent = node ? document.find(node->m_parent) : nullptr;
    auto group = parent ? parent->get_group() : nullptr;
    return group && has_fitted_background(*group) &&
      parent->m_children.front() == change.m_id &&
      is_definition(document, find_root(document, change.m_id));
  }

  std::unordered_set<NodeId> find_edited_sources(
      const Document& document, const std::unordered_set<NodeId>& edited) {
    auto sources = edited;
    for(auto& id : edited) {
      auto node = document.find(id);
      auto owner = node ? find_instance(document, node->m_parent) : NodeId();
      if(owner.is_nil()) {
        continue;
      }
      auto& role = *get_instance_role(document.get(owner));
      auto source = role.m_sync_map.find(id);
      if(role.m_is_main && source != role.m_sync_map.end()) {
        sources.insert(source->second);
      }
    }
    return sources;
  }

  bool is_in_component_grid(const Document& document, const NodeId& id) {
    auto is_repeated = false;
    auto node = document.find(id);
    while(node && !node->m_parent.is_nil()) {
      node = document.find(node->m_parent);
      if(node) {
        auto group = node->get_group();
        is_repeated = is_repeated || group && group->m_repeat_grid;
      }
    }
    return node && is_repeated && is_definition(document, node->get_id());
  }

  NodeId get_state_tree(const Document& document,
      const ComponentInstance& role, const StateId& state) {
    auto shown = ComponentInstance();
    shown.m_component = role.m_component;
    shown.m_state = state;
    return get_source_tree(document, shown);
  }

  void add_overflow(double& overflow, double growth) {
    overflow += growth;
    if(std::abs(overflow) < OVERFLOW_PRECISION) {
      overflow = 0;
    }
  }

  bool fit(double& length, double& overflow, std::optional<double> measured,
      double growth, double overflow_growth) {
    auto expected = length + growth;
    auto fitted = expected;
    auto excess = overflow_growth;
    if(measured && std::abs(*measured - expected) > SIZE_TOLERANCE) {
      fitted = *measured;
      excess += fitted - expected;
    }
    if(fitted == length && excess == 0) {
      return false;
    }
    length = fitted;
    add_overflow(overflow, excess);
    return true;
  }

  bool fit(Size& size, Margins& overflow,
      const std::optional<Size>& measured, const Growth& growth) {
    auto width = std::optional<double>();
    auto height = std::optional<double>();
    if(measured) {
      width = measured->m_width;
      height = measured->m_height;
    }
    auto is_width_changed = fit(size.m_width, overflow.m_right, width,
      growth.m_size.m_width, growth.m_overflow.m_width);
    return fit(size.m_height, overflow.m_bottom, height,
      growth.m_size.m_height, growth.m_overflow.m_height) ||
      is_width_changed;
  }

  std::optional<ChangeSet> amend(
      Document& document, const auto& change) {
    auto captured = std::optional<ChangeSet>();
    auto transaction = Transaction(document, TransactionPurpose::AMEND);
    change(transaction);
    auto subscription = document.subscribe([&] (const ChangeSet& published) {
      captured = published;
    });
    transaction.amend();
    return captured;
  }

  bool append(ChangeSet& changes, const std::optional<ChangeSet>& captured) {
    if(!captured || captured->is_empty()) {
      return false;
    }
    changes.m_inserted.insert(changes.m_inserted.end(),
      captured->m_inserted.begin(), captured->m_inserted.end());
    changes.m_removed.insert(changes.m_removed.end(),
      captured->m_removed.begin(), captured->m_removed.end());
    changes.m_moved.insert(changes.m_moved.end(), captured->m_moved.begin(),
      captured->m_moved.end());
    changes.m_modified.insert(changes.m_modified.end(),
      captured->m_modified.begin(), captured->m_modified.end());
    changes.m_components.insert(changes.m_components.end(),
      captured->m_components.begin(), captured->m_components.end());
    changes.m_interactions.insert(changes.m_interactions.end(),
      captured->m_interactions.begin(), captured->m_interactions.end());
    return true;
  }

  bool is_switched(const Node& instance, const Node* original) {
    auto before = original ? get_instance_role(*original) : nullptr;
    auto after = get_instance_role(instance);
    return !before || before->m_component != after->m_component ||
      before->m_state != after->m_state;
  }

  std::vector<NodeId> find_edited_grids(
      const Document& document, const ChangeSet& changes) {
    auto find_original = [&] (const NodeId& id) {
      auto& originals = document.index_original_records();
      auto entry = originals.find(id);
      return entry != originals.end() ? entry->second : document.find(id);
    };
    auto visited = std::unordered_set<NodeId>();
    auto grids = std::vector<NodeId>();
    auto found = std::unordered_set<NodeId>();
    for(auto& change : changes.m_modified) {
      auto node = document.find(change.m_id);
      if(!node) {
        continue;
      }
      auto candidates = std::vector<NodeId>();
      auto parent = document.find(node->m_parent);
      while(parent && !get_instance_role(*parent) &&
          !visited.contains(parent->get_id())) {
        if(parent->get_reference()) {
          auto rendered = find_rendered_node(document, parent->get_id());
          auto group = rendered ? rendered->get_group() : nullptr;
          if(group && group->m_repeat_grid) {
            candidates.push_back(parent->get_id());
          }
        }
        parent = document.find(parent->m_parent);
      }
      if(candidates.empty()) {
        for(auto current = document.find(node->m_parent); current != parent;
            current = document.find(current->m_parent)) {
          visited.insert(current->get_id());
        }
        continue;
      }
      auto original = find_original(change.m_id);
      if(!original || node->get_reference() && (!original->get_reference() ||
          !original->get_reference()->m_has_children &&
            node->get_reference()->m_has_children)) {
        continue;
      }
      auto instance = find_instance(document, node->m_parent);
      if(instance.is_nil() || is_switched(
          document.get(instance), find_original(instance))) {
        continue;
      }
      for(auto& grid : candidates) {
        if(found.insert(grid).second) {
          grids.push_back(grid);
        }
      }
    }
    return grids;
  }
}

std::unordered_map<NodeId, NodeId> Rellu::find_sources(
    const Document& document, const NodeId& instance,
    const std::vector<NodeId>& ids) {
  return SourceFinder(document).find(instance, ids);
}

SourceFinder::SourceFinder(const Document& document)
  : m_document(&document),
    m_trees(std::make_shared<ComponentTrees>(document)) {}

std::unordered_map<NodeId, NodeId> SourceFinder::find(
    const NodeId& instance, const std::vector<NodeId>& ids) const {
  return Refresh(*m_document, nullptr, m_trees).find_sources(instance, ids);
}

bool Rellu::repair_components(
    const Document& document, Transaction& transaction) {
  return Refresh(document, &transaction).repair();
}

std::unordered_map<NodeId, std::vector<std::string>> Rellu::find_overridden(
    const Document& document, const NodeId& instance,
    const std::vector<NodeId>& ids) {
  return Refresh(document, nullptr).find_overridden(instance, ids);
}

InteractionId Rellu::derive_inherited_id(
    const InteractionId& source, const NodeId& owner) {
  return ::derive_inherited_id(
    make_inheritance_seed(source), to_string(owner));
}

std::vector<NodeId> Rellu::find_cell_counterparts(
    const Document& document, const NodeId& id) {
  auto layers = std::vector<NodeId>({id});
  auto paths = std::vector<std::vector<std::size_t>>(1);
  auto cell = id;
  for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
    auto node = document.find(cell);
    auto parent = node ? document.find(node->m_parent) : nullptr;
    auto rendered =
      parent ? find_rendered_node(document, parent->get_id()) : nullptr;
    if(!rendered || get_instance_role(*rendered)) {
      break;
    }
    auto& siblings = parent->m_children;
    auto index = static_cast<std::size_t>(
      std::ranges::find(siblings, cell) - siblings.begin());
    if(auto group = rendered->get_group(); group && group->m_repeat_grid) {
      auto count = layers.size();
      for(auto i = std::size_t(0); i != siblings.size(); ++i) {
        for(auto j = std::size_t(0); i != index && j != count; ++j) {
          auto layer = document.find(siblings[i]);
          for(auto k = paths[j].size(); layer && k != 0; --k) {
            auto child = paths[j][k - 1];
            layer = child < layer->m_children.size() ?
              document.find(layer->m_children[child]) : nullptr;
          }
          if(layer) {
            layers.push_back(layer->get_id());
            paths.push_back(paths[j]);
            paths.back().push_back(i);
          }
        }
      }
      for(auto j = std::size_t(0); j != count; ++j) {
        paths[j].push_back(index);
      }
    } else {
      for(auto& path : paths) {
        path.push_back(index);
      }
    }
    cell = parent->get_id();
  }
  layers.erase(layers.begin());
  return layers;
}

std::unordered_set<ComponentId> Rellu::find_edited_components(
    const Document& document, const ChangeSet& changes) {
  auto components = std::unordered_set<ComponentId>();
  if(document.get_resources().m_components.empty()) {
    return components;
  }
  auto visited = std::unordered_set<NodeId>();
  auto visit = [&] (NodeId id) {
    for(auto node = document.find(id); node && visited.insert(id).second;
        node = document.find(id)) {
      if(auto role = get_instance_role(*node); role && role->m_is_main) {
        components.insert(role->m_component);
      }
      id = node->m_parent;
    }
  };
  for(auto& change : changes.m_modified) {
    visit(change.m_id);
  }
  for(auto& id : changes.m_inserted) {
    visit(id);
  }
  for(auto& id : changes.m_moved) {
    visit(id);
  }
  return components;
}

bool Rellu::refresh_components(Document& document, ChangeSet& changes,
    const TextMeasurer& measurer, const std::unordered_set<NodeId>& unedited,
    std::unordered_set<NodeId>& recloned,
    std::unordered_set<NodeId>& reshaped) {
  if(document.get_resources().m_components.empty() ||
      changes.m_modified.empty() && changes.m_inserted.empty() &&
        changes.m_interactions.empty() && changes.m_moved.empty()) {
    return false;
  }
  auto is_changed = false;
  if(auto grids = find_edited_grids(document, changes); !grids.empty()) {
    is_changed = append(changes, amend(document, [&] (auto& transaction) {
      for(auto& grid : grids) {
        materialize_reference(document, transaction, grid);
      }
    }));
  }
  if(auto instances = find_recursive_instances(document, changes);
      !instances.empty()) {
    is_changed |= append(changes, amend(document, [&] (auto& transaction) {
      for(auto& instance : instances) {
        detach_instance(document, transaction, instance);
      }
    }));
  }
  if(changes.m_modified.empty() && changes.m_inserted.empty() &&
      changes.m_interactions.empty()) {
    return is_changed;
  }
  is_changed |= append(changes, amend(document, [&] (auto& transaction) {
    auto refresh = Refresh(document, &transaction);
    refresh.run(changes, measurer, unedited);
    recloned.insert(
      refresh.get_recloned().begin(), refresh.get_recloned().end());
    reshaped = refresh.get_reshaped();
  }));
  return append(changes, amend(document, [&] (auto& transaction) {
    Refresh(document, &transaction).conform(changes);
  })) || is_changed;
}

bool Rellu::refresh_component_layouts(Document& document, ChangeSet& changes,
    const TextMeasurer& measurer, const std::unordered_set<NodeId>& edited,
    const std::unordered_set<NodeId>& stacks,
    std::unordered_set<NodeId>& padded, std::unordered_set<NodeId>& fitted) {
  if(document.get_resources().m_components.empty()) {
    return false;
  }
  auto is_unlinked = !changes.m_moved.empty() &&
    append(changes, amend(document, [&] (auto& transaction) {
      Refresh(document, &transaction).unlink_moved_cells(changes.m_moved);
    }));
  auto repeated = ChangeSet();
  auto is_repeated = [&] (const NodeId& id) {
    return is_in_component_grid(document, id);
  };
  std::copy_if(changes.m_inserted.begin(), changes.m_inserted.end(),
    std::back_inserter(repeated.m_inserted), is_repeated);
  std::copy_if(changes.m_moved.begin(), changes.m_moved.end(),
    std::back_inserter(repeated.m_moved), is_repeated);
  auto followed = std::vector<NodeChange>();
  auto placements = std::vector<NodeId>();
  auto backgrounds = std::vector<NodeId>();
  auto is_padding_followed = false;
  auto is_reshaped = false;
  for(auto& change : changes.m_modified) {
    if(is_set(change.m_mask, ChangeMask::GEOMETRY)) {
      is_reshaped = true;
    }
    if(is_repeated(change.m_id)) {
      repeated.m_modified.push_back(change);
    } else if(is_set(change.m_mask, ChangeMask::CHILDREN) &&
        (is_arranged(document, change.m_id) ||
          is_in_copied_cell(document, change.m_id))) {
      repeated.m_modified.push_back(
        NodeChange(change.m_id, ChangeMask::CHILDREN));
    } else if(is_nested_role_change(document, change)) {
      followed.push_back(NodeChange(change.m_id, ChangeMask::ROLES));
    } else if(is_main_padding_change(document, change, edited)) {
      is_padding_followed = true;
      followed.push_back(NodeChange(change.m_id, ChangeMask::ROLES));
    } else if(is_arranged_placement(document, change)) {
      placements.push_back(change.m_id);
    } else if(is_own_padding_change(document, change, edited)) {
      followed.push_back(NodeChange(change.m_id, ChangeMask::ROLES));
    }
    if(is_fitted_background(document, change) && !is_repeated(change.m_id)) {
      backgrounds.push_back(change.m_id);
    }
  }
  if(is_reshaped) {
    for(auto& id : Refresh(document, nullptr).find_converted(changes)) {
      if(!is_repeated(id)) {
        repeated.m_modified.push_back(NodeChange(id, ChangeMask::GEOMETRY));
      }
    }
  }
  if(!backgrounds.empty()) {
    auto sources = find_edited_sources(document, edited);
    std::erase_if(backgrounds, [&] (const auto& id) {
      return sources.contains(id);
    });
  }
  auto is_placed = !placements.empty() &&
    append(changes, amend(document, [&] (auto& transaction) {
      auto refresh = Refresh(document, &transaction);
      refresh.follow_placements(placements, stacks);
      fitted = refresh.get_fitted();
    }));
  if(std::ranges::any_of(stacks, [&] (const auto& id) {
        return document.find(id) &&
          is_definition(document, find_root(document, id));
      })) {
    fitted.merge(Refresh(document, nullptr).find_extended(stacks));
  }
  if(!backgrounds.empty()) {
    fitted.merge(
      Refresh(document, nullptr).find_fitted(std::move(backgrounds)));
  }
  if(repeated.m_modified.empty() && followed.empty()) {
    return is_placed || is_unlinked;
  }
  repeated.m_removed = changes.m_removed;
  auto restructured = std::vector<NodeId>();
  append(changes, amend(document, [&] (auto& transaction) {
    restructured =
      Refresh(document, &transaction).drop_repeated(changes, repeated);
  }));
  repeated.m_modified.insert(
    repeated.m_modified.end(), followed.begin(), followed.end());
  auto is_followed = append(changes, amend(document, [&] (auto& transaction) {
    auto refresh = Refresh(document, &transaction);
    refresh.keep_own_paddings(is_padding_followed);
    refresh.follow_layouts();
    refresh.keep_backgrounds(changes, repeated);
    refresh.run(repeated, measurer, std::unordered_set<NodeId>());
    padded.insert(refresh.get_padded().begin(), refresh.get_padded().end());
    refresh.record_structures(restructured);
  }));
  if(!is_followed && changes.m_removed.empty()) {
    return is_placed || is_unlinked;
  }
  append(changes, amend(document, [&] (auto& transaction) {
    Refresh(document, &transaction).conform(changes);
  }));
  return true;
}

bool Rellu::refresh_sync_maps(Document& document, ChangeSet& changes) {
  if(changes.m_inserted.empty() && changes.m_moved.empty()) {
    return false;
  }
  return append(changes, amend(document, [&] (auto& transaction) {
    Refresh(document, &transaction).conform(changes);
  }));
}

bool Rellu::refresh_resized_instances(Document& document, ChangeSet& changes,
    const TextMeasurer& measurer, const std::unordered_set<NodeId>& edited,
    bool is_merged) {
  auto& components = document.get_resources().m_components;
  if(components.empty() || changes.m_inserted.empty() &&
      changes.m_moved.empty() && changes.m_modified.empty()) {
    return false;
  }
  return append(changes, amend(document, [&] (auto& transaction) {
    Refresh(document, &transaction).lay_out(
      changes, measurer, edited, is_merged);
  }));
}

bool Rellu::refresh_mask_ids(Document& document, const ChangeSet& changes) {
  auto has_mask = [&] (const NodeId& id) {
    auto node = document.find(id);
    auto group = node ? node->get_group() : nullptr;
    return group && group->m_mask && !group->m_mask->m_shapes.empty();
  };
  auto changed = std::vector<NodeId>();
  for(auto& id : changes.m_inserted) {
    if(has_mask(id)) {
      changed.push_back(id);
    }
  }
  for(auto& change : changes.m_modified) {
    if(is_set(change.m_mask, ChangeMask::REFERENCE) &&
        has_mask(change.m_id) &&
        !std::ranges::contains(changed, change.m_id)) {
      changed.push_back(change.m_id);
    }
  }
  if(changed.empty()) {
    return false;
  }
  auto transaction = Transaction(document, TransactionPurpose::AMEND);
  Refresh(document, &transaction).renew_masks(changed);
  return transaction.amend();
}

namespace {
  std::optional<Size> measure_size(const Document& document,
      const NodeId& id, const TextMeasurer& measurer) {
    if(auto bounds =
        get_local_bounds(document, id, BoundsType::GEOMETRY, measurer)) {
      return bounds->get_size();
    }
    return std::nullopt;
  }

  std::optional<Rect> measure_bounds(const Document& document,
      const NodeId& id, const std::vector<std::size_t>& layers,
      const std::vector<std::vector<Rect>>& parts,
      const TextMeasurer& measurer) {
    if(layers.empty()) {
      return get_local_bounds(document, id, BoundsType::GEOMETRY, measurer);
    }
    auto bounds = std::optional<Rect>();
    auto& children = document.get(id).m_children;
    for(auto i = std::size_t(0); i != children.size(); ++i) {
      if(layers[i] == SharedLayers::NONE) {
        for(auto& part : get_part_bounds(document, children[i], Matrix(),
            BoundsType::GEOMETRY, measurer)) {
          accumulate(bounds, part);
        }
      } else {
        for(auto& part : parts[layers[i]]) {
          accumulate(bounds, part);
        }
      }
    }
    return bounds;
  }

  bool is_drawn_as_source(
      const Document& document, const NodeId& copy, const NodeId& source) {
    auto original = document.find(source);
    auto find = [&] (const auto& id) { return document.find(id); };
    auto is_alike = [] (const auto&, const auto&) { return true; };
    return original && std::ranges::equal(document.get(copy).m_children,
      original->m_children, [&] (const auto& child, const auto& layer) {
        return is_drawn_as(child, layer, find, is_alike);
      });
  }

  void move_origins(const Document& document, Transaction& transaction,
      std::vector<std::pair<NodeId, Point>> shifts) {
    auto shifted = std::unordered_set<NodeId>();
    auto sources = std::unordered_map<NodeId, Point>();
    for(auto& [id, shift] : shifts) {
      shifted.insert(id);
      if(!document.is_on_canvas(find_root(document, id))) {
        sources.emplace(id, shift);
      }
    }
    if(!sources.empty()) {
      auto mirrored = std::unordered_map<NodeId, std::vector<NodeId>>();
      auto index = InstanceIndex();
      auto memo = InstanceMemo::find(document);
      auto instances = (memo ? *memo : index).get(document);
      for(auto& id : instances->m_ids) {
        if(auto source = find_mirrored_node(document, id); !source.is_nil()) {
          mirrored[source].push_back(id);
        }
        for(auto& state : get_instance_role(document.get(id))->m_states) {
          for(auto& entry : state.m_sync_map) {
            auto node = document.find(entry.first);
            if(node && get_instance_role(*node)) {
              mirrored[entry.second].push_back(entry.first);
            }
          }
        }
      }
      auto pending =
        std::vector<std::pair<NodeId, Point>>(sources.begin(), sources.end());
      while(!pending.empty()) {
        auto [source, shift] = pending.back();
        pending.pop_back();
        for(auto& copy : mirrored[source]) {
          if(shifted.insert(copy).second) {
            shifts.emplace_back(copy, shift);
            pending.emplace_back(copy, shift);
          }
        }
      }
      std::ranges::stable_partition(shifts, [&] (const auto& shift) {
        return sources.contains(shift.first);
      });
    }
    auto places = std::vector<std::pair<NodeId, Matrix>>();
    for(auto& [id, shift] : shifts) {
      places.emplace_back(id, get_transform(document, id) *
        make_translation(shift.m_x, shift.m_y));
      for(auto& child : document.get(id).m_children) {
        places.emplace_back(child, make_translation(-shift.m_x, -shift.m_y) *
          get_transform(document, child));
      }
    }
    for(auto& [id, place] : places) {
      if(!is_near(get_transform(document, id), place)) {
        set_transform(document, transaction, id, place);
      }
    }
  }

  bool is_surrounded(const Document& document, const NodeId& id) {
    auto current = id;
    while(true) {
      auto parent = document.get(current).m_parent;
      if(parent.is_nil()) {
        return !document.is_on_canvas(current);
      } else if(get_instance_role(document.get(parent))) {
        return true;
      }
      current = parent;
    }
  }

  std::vector<std::optional<Rect>> measure_bounds(
      const Document& document, const std::vector<NodeId>& nodes,
      const TextMeasurer& measurer) {
    auto shared = find_shared_layers(document, nodes,
      [&] (const auto& id) { return document.find(id); }, [] {
        return [] (const auto&, const auto&) { return true; };
      });
    auto parts = std::vector<std::vector<Rect>>(shared.m_layers.size());
    auto measure_each = [&] (std::size_t count, const auto& measure) {
      if(nodes.size() >= PARALLEL_COUNT) {
        measure_nodes(document, count, measurer, measure);
        return;
      }
      for(auto i = std::size_t(0); i != count; ++i) {
        measure(i, measurer);
      }
    };
    measure_each(parts.size(), [&] (auto i, const auto& measurer) {
      parts[i] = get_part_bounds(document, shared.m_layers[i], Matrix(),
        BoundsType::GEOMETRY, measurer);
    });
    auto bounds = std::vector<std::optional<Rect>>(nodes.size());
    measure_each(nodes.size(), [&] (auto i, const auto& measurer) {
      bounds[i] = measure_bounds(
        document, nodes[i], shared.m_instances[i], parts, measurer);
    });
    return bounds;
  }
}

bool Rellu::refresh_component_sizes(Document& document,
    const ChangeSet& changes, const TextMeasurer& measurer) {
  auto& components = document.get_resources().m_components;
  if(components.empty()) {
    return false;
  }
  auto masters = std::unordered_map<NodeId, ComponentId>();
  auto states = std::unordered_map<NodeId, ComponentId>();
  for(auto& entry : components) {
    masters.emplace(entry.second.m_master, entry.first);
    for(auto& state : entry.second.m_states) {
      states.emplace(state.m_tree, entry.first);
    }
  }
  auto inserted =
    IdSet(changes.m_inserted.begin(), changes.m_inserted.end());
  auto touched = select_nodes(changes.m_inserted, [&] (const auto& id) {
    auto node = document.find(id);
    return node &&
      (get_instance_role(*node) || !inserted.contains(node->m_parent));
  });
  touched.insert(touched.end(), changes.m_moved.begin(), changes.m_moved.end());
  for(auto& change : changes.m_modified) {
    if(is_set(change.m_mask, SIZE_CHANGES)) {
      touched.push_back(change.m_id);
    }
  }
  auto visited = IdSet();
  visited.reserve(touched.size());
  auto instances = std::vector<NodeId>();
  auto roots = std::vector<NodeId>();
  auto trees = std::vector<NodeId>();
  auto add = [&] (const NodeId& id) {
    auto node = document.find(id);
    if(!node || !visited.insert(id)) {
      return false;
    }
    auto is_root = node->m_parent.is_nil() && !document.is_on_canvas(id);
    auto is_instance = get_instance_role(*node) != nullptr;
    if(is_instance) {
      instances.push_back(id);
    }
    if(is_root) {
      if(masters.contains(id)) {
        roots.push_back(id);
      } else {
        trees.push_back(id);
      }
    }
    return !is_root && !is_instance;
  };
  auto climb = [&] (const NodeId& id) {
    auto node = document.find(id);
    while(node && !node->m_parent.is_nil() && add(node->m_parent)) {
      node = document.find(node->m_parent);
    }
  };
  for(auto& id : touched) {
    add(id);
    climb(id);
  }
  auto touched_owners = IdSet();
  for(auto& id : touched) {
    auto node = document.find(id);
    auto role = node ? get_instance_role(*node) : nullptr;
    if(role) {
      touched_owners.insert(id);
    }
    if(!role || !visited.contains(get_source_tree(document, *role))) {
      while(node && !node->m_parent.is_nil()) {
        node = document.find(node->m_parent);
        if(node && get_instance_role(*node)) {
          break;
        }
      }
      if(node) {
        touched_owners.insert(node->get_id());
      }
    }
  }
  auto is_edited_itself = [&] (const NodeId& id) {
    auto role = get_instance_role(document.get(id));
    return touched_owners.contains(id) ||
      role && touched_owners.contains(get_source_tree(document, *role));
  };
  auto pending = std::vector<NodeId>(
    changes.m_moved.begin(), changes.m_moved.end());
  while(!pending.empty()) {
    auto id = pending.back();
    pending.pop_back();
    auto node = document.find(id);
    if(!node) {
      continue;
    }
    if(get_instance_role(*node) && visited.insert(id)) {
      instances.push_back(id);
    }
    pending.insert(
      pending.end(), node->m_children.begin(), node->m_children.end());
  }
  if(instances.empty() && roots.empty() && trees.empty()) {
    return false;
  }
  auto touched_count = instances.size();
  auto is_changed = false;
  auto transaction = Transaction(document, TransactionPurpose::AMEND);
  auto baseline = Baseline(document, transaction, measurer);
  auto measured = std::unordered_map<NodeId, std::optional<Size>>();
  auto kept = IdSet();
  auto moved = IdSet();
  auto owners = std::unordered_map<NodeId, NodeId>();
  auto find_stored_sizes = [&] (const std::vector<NodeId>& nodes) {
    auto sizes = std::unordered_map<NodeId, Size>();
    auto others = IdSet();
    for(auto& id : nodes) {
      auto& node = document.get(id);
      auto role = get_instance_role(node);
      if(role && !is_surrounded(document, id)) {
        sizes.emplace(id, role->m_size);
      } else if(node.m_parent.is_nil() && !masters.contains(id) &&
          !states.contains(id)) {
        others.insert(id);
      }
    }
    if(others.get_size() == 0) {
      return sizes;
    }
    for(auto& owner : document.get_nodes().find_if([&] (const Node& node) {
          auto role = get_instance_role(node);
          return role && std::ranges::any_of(role->m_states,
            [&] (const auto& state) { return others.contains(state.m_tree); });
        })) {
      for(auto& state : get_instance_role(document.get(owner))->m_states) {
        if(others.contains(state.m_tree)) {
          owners.emplace(state.m_tree, owner);
          if(!get_instance_role(document.get(state.m_tree))) {
            sizes.emplace(state.m_tree, state.m_size);
          }
        }
      }
    }
    return sizes;
  };
  auto fitted = IdSet();
  auto settle = [&] (std::vector<NodeId> nodes) {
    std::erase_if(nodes, [&] (const auto& id) { return !document.find(id); });
    auto stored = find_stored_sizes(nodes);
    auto candidates = std::vector<NodeId>();
    std::ranges::copy_if(nodes, std::back_inserter(candidates),
      [&] (const auto& id) {
        auto size = stored.find(id);
        return size != stored.end() && is_known(size->second);
      });
    auto found = std::unordered_map<NodeId, Rect>();
    auto places = measure_bounds(document, candidates, measurer);
    for(auto i = std::size_t(0); i != candidates.size(); ++i) {
      auto& id = candidates[i];
      if(!places[i]) {
        continue;
      }
      auto size = places[i]->get_size();
      auto growth = subtract(size, stored.at(id));
      if(std::abs(growth.m_width) <= OVERFLOW_PRECISION &&
          std::abs(growth.m_height) <= OVERFLOW_PRECISION) {
        measured.emplace(id, stored.at(id));
        fitted.insert(id);
      } else if(is_edited_itself(id) && baseline.find(id) &&
          baseline.is_edited(id)) {
        measured.emplace(id, size);
        fitted.insert(id);
      } else {
        found.emplace(id, *places[i]);
      }
    }
    std::erase_if(nodes, [&] (const auto& id) { return fitted.contains(id); });
    baseline.measure(nodes);
    std::erase_if(nodes, [&] (const auto& id) {
      auto size = baseline.get_kept_size(id);
      if(size) {
        measured.emplace(id, size);
        kept.insert(id);
      }
      return size;
    });
    auto missing = std::vector<NodeId>();
    std::ranges::copy_if(nodes, std::back_inserter(missing),
      [&] (const auto& id) { return !found.contains(id); });
    places = measure_bounds(document, missing, measurer);
    for(auto i = std::size_t(0); i != missing.size(); ++i) {
      if(places[i]) {
        found.emplace(missing[i], *places[i]);
      }
    }
    for(auto& id : nodes) {
      auto entry = found.find(id);
      auto bounds =
        entry == found.end() ? std::nullopt : std::optional(entry->second);
      auto size = bounds ? std::optional(bounds->get_size()) : std::nullopt;
      measured.emplace(id, size);
      if(!baseline.is_kept(id, bounds)) {
        moved.insert(id);
      } else if(auto start = baseline.get_tree_size(id);
          start && baseline.follow(
            id, size, start, is_edited_itself(id)) == start) {
        kept.insert(id);
      }
    }
  };
  auto follow = [&] (const NodeId& id, const std::optional<Size>& size,
      const std::optional<Size>& start) {
    return fitted.contains(id) ? size :
      baseline.follow(id, size, start, is_edited_itself(id));
  };
  struct Reach {
    bool m_is_reached = false;
    bool m_is_following = false;
    bool m_is_mirroring = false;
    bool m_is_moved = false;
    bool m_has_states = false;
  };
  auto following = std::vector<char>(instances.size());
  auto indexes = std::unordered_map<NodeId, std::size_t>();
  for(auto i = std::size_t(0); i != instances.size(); ++i) {
    indexes.emplace(instances[i], i);
  }
  auto mirroring = instances;
  auto settled_count = std::size_t(0);
  auto instance_count = std::size_t(0);
  auto root_count = std::size_t(0);
  auto tree_count = std::size_t(0);
  while(instance_count != instances.size() || root_count != roots.size() ||
      tree_count != trees.size()) {
    auto sources = std::vector<NodeId>(
      roots.begin() + root_count, roots.end());
    for(auto& root : sources) {
      for(auto& state : components.at(masters.at(root)).m_states) {
        add(state.m_tree);
      }
    }
    sources.insert(sources.end(), trees.begin() + tree_count, trees.end());
    auto origins = IdSet(sources.begin(), sources.end());
    auto mirrored = IdSet();
    auto hidden = select_nodes(
      std::exchange(mirroring, {}), [&] (const auto& id) {
        return !document.is_on_canvas(find_root(document, id));
      });
    for(auto& id : hidden) {
      mirrored.insert(id);
    }
    instance_count = instances.size();
    root_count = roots.size();
    tree_count = trees.size();
    settle(std::move(sources));
    auto is_reached_state = [&] (const ComponentInstance& role,
        const ComponentState& state) {
      return origins.contains(get_state_tree(document, role, state.m_id));
    };
    auto get_reach = [&] (const NodeId& id) {
      auto& role = *get_instance_role(document.get(id));
      auto reach = Reach();
      reach.m_has_states = std::ranges::any_of(role.m_states,
        [&] (const auto& state) { return is_reached_state(role, state); });
      auto tree = get_source_tree(document, role);
      auto is_source = origins.contains(tree);
      auto is_mirroring = mirrored.get_size() != 0 &&
        mirrored.contains(find_mirrored_node(document, id));
      if(!is_source && !is_mirroring) {
        return reach;
      }
      reach.m_is_mirroring = is_mirroring;
      reach.m_is_following = is_source && !is_mirroring && !role.m_is_main &&
        is_known(role.m_size) && role.m_overflow == Margins() &&
        baseline.get_role_size(id) == baseline.get_tree_size(tree) &&
        is_drawn_as_source(document, id, tree);
      reach.m_is_reached = !reach.m_is_following || !kept.contains(tree);
      reach.m_is_moved = reach.m_is_following && moved.contains(tree);
      return reach;
    };
    auto copies = std::vector<NodeId>();
    if(origins.get_size() != 0 || mirrored.get_size() != 0) {
      copies = document.get_nodes().find_if([&] (const Node& node) {
        auto role = get_instance_role(node);
        return role && (origins.contains(get_source_tree(document, *role)) ||
          mirrored.get_size() != 0 && mirrored.contains(
            find_mirrored_node(document, node.get_id())) ||
          std::ranges::any_of(role->m_states, [&] (const auto& state) {
            return is_reached_state(*role, state);
          }));
      });
    }
    auto reaches = std::vector<Reach>(copies.size());
    std::transform(std::execution::par, copies.begin(), copies.end(),
      reaches.begin(), get_reach);
    for(auto i = std::size_t(0); i != copies.size(); ++i) {
      auto& id = copies[i];
      auto& reach = reaches[i];
      if(reach.m_is_following) {
        if(auto entry = indexes.find(id); entry != indexes.end()) {
          following[entry->second] = true;
        }
      }
      if(reach.m_is_reached && visited.insert(id)) {
        if(reach.m_is_mirroring) {
          mirroring.push_back(id);
        }
        instances.push_back(id);
        following.resize(instances.size());
        following.back() = reach.m_is_following;
      }
      if(reach.m_is_moved) {
        climb(id);
      }
      if(reach.m_has_states) {
        auto& role = *get_instance_role(document.get(id));
        for(auto& state : role.m_states) {
          if(is_reached_state(role, state)) {
            add(state.m_tree);
          }
        }
      }
    }
    following.resize(instances.size());
    auto wanted = std::vector<NodeId>();
    for(; settled_count != instances.size(); ++settled_count) {
      if(!following[settled_count]) {
        wanted.push_back(instances[settled_count]);
      }
    }
    settle(wanted);
    for(auto& id : wanted) {
      if(moved.contains(id)) {
        climb(id);
      }
    }
    following.resize(instances.size());
  }
  auto measure = [&] (const NodeId& id) {
    if(auto entry = measured.find(id); entry != measured.end()) {
      return entry->second;
    }
    if(auto size = baseline.get_kept_size(id)) {
      return size;
    }
    return measure_size(document, id, measurer);
  };
  auto masks = std::unordered_map<NodeId, std::unordered_set<NodeId>>();
  auto is_property_missing = [&] (const NodeId& root, const auto& entry) {
    if(document.find(entry.first)) {
      return false;
    }
    auto ids = masks.find(root);
    if(ids == masks.end()) {
      ids = masks.emplace(root, find_mask_ids(document, root)).first;
    }
    return !ids->second.contains(entry.first);
  };
  auto is_owner_missing = [&] (const auto& entry) {
    return !document.find(entry.second);
  };
  auto has_missing = [&] (const NodeId& root, const Overrides& overrides) {
    return std::ranges::any_of(overrides.m_properties,
      [&] (const auto& entry) { return is_property_missing(root, entry); }) ||
      std::ranges::any_of(overrides.m_owners, is_owner_missing);
  };
  auto drop_missing = [&] (const NodeId& root, Overrides& overrides) {
    std::erase_if(overrides.m_properties,
      [&] (const auto& entry) { return is_property_missing(root, entry); });
    std::erase_if(overrides.m_owners, is_owner_missing);
  };
  auto has_new_padding = [&] (const NodeId& id) {
    auto& node = document.get(id);
    auto original = baseline.find(id);
    auto group = original ? original->get_group() : nullptr;
    if(!group || !group->m_padding || !node.get_group()->m_padding ||
        visited.contains(
          get_source_tree(document, *get_instance_role(node)))) {
      return false;
    }
    auto& start = group->m_padding->m_padding;
    auto& padding = node.get_group()->m_padding->m_padding;
    return std::abs(padding.m_left + padding.m_right - start.m_left -
        start.m_right) > OVERFLOW_PRECISION ||
      std::abs(padding.m_top + padding.m_bottom - start.m_top -
        start.m_bottom) > OVERFLOW_PRECISION;
  };
  auto growths = std::unordered_map<NodeId, Growth>();
  auto get_growth = [&] (const NodeId& tree) {
    if(auto growth = growths.find(tree); growth != growths.end()) {
      return growth->second;
    }
    return Growth(Size(0, 0), Size(0, 0));
  };
  for(auto& id : roots) {
    auto size = follow(id, measure(id), baseline.get_tree_size(id));
    auto& current = components.at(masters.at(id));
    if(!size || *size == current.m_size) {
      continue;
    }
    auto component = current;
    if(is_known(component.m_size)) {
      growths.emplace(
        id, Growth(subtract(*size, component.m_size), Size(0, 0)));
    }
    component.m_size = *size;
    transaction.replace_component(std::move(component));
    is_changed = true;
  }
  auto fit_state = [&] (const auto& candidates, const NodeId& id,
      const Growth& growth, const std::optional<Size>& start, auto edit) {
    for(auto i = std::size_t(0); i != candidates.size(); ++i) {
      auto& state = candidates[i];
      if(state.m_tree != id) {
        continue;
      }
      auto is_edited = false;
      auto size = state.m_size;
      auto overflow = state.m_overflow;
      if(!is_known(size)) {
        if(auto measured = measure(id); measured && *measured != size) {
          size = *measured;
          is_edited = true;
        }
      } else if(fit(size, overflow,
          follow(id, measure(id), start), growth)) {
        growths.emplace(id, Growth(subtract(size, state.m_size),
          subtract(get_total(overflow), get_total(state.m_overflow))));
        is_edited = true;
      }
      if(is_edited || has_missing(id, state.m_overrides)) {
        edit([&] (auto& states) {
          states[i].m_size = size;
          states[i].m_overflow = overflow;
          drop_missing(id, states[i].m_overrides);
        });
        is_changed = true;
        return;
      }
    }
  };
  std::erase_if(trees, [&] (const auto& id) {
    auto entry = states.find(id);
    if(entry == states.end()) {
      return false;
    }
    auto& component = components.at(entry->second);
    fit_state(component.m_states, id, get_growth(component.m_master),
      baseline.get_tree_size(id), [&] (auto edit) {
        auto edited = component;
        edit(edited.m_states);
        transaction.replace_component(std::move(edited));
      });
    return true;
  });
  auto shifts = std::vector<std::pair<NodeId, Point>>();
  for(auto i = std::size_t(0); i != instances.size(); ++i) {
    auto& id = instances[i];
    auto& role = *get_instance_role(document.get(id));
    auto is_edited =
      i < touched_count && has_missing(id, role.m_overrides);
    auto role_size = role.m_size;
    auto overflow = role.m_overflow;
    if(role.m_is_main || !is_known(role.m_size)) {
      auto size =
        follow(id, measure(id), baseline.get_role_size(id));
      if(size && *size != role.m_size || role.m_overflow != Margins()) {
        role_size = size.value_or(role.m_size);
        overflow = Margins();
        is_edited = true;
      }
    } else {
      auto growth = get_growth(get_source_tree(document, role));
      auto size = following[i] ? std::nullopt :
        follow(id, measure(id), baseline.get_role_size(id));
      is_edited |= fit(role_size, overflow, size, growth);
      if(has_new_padding(id)) {
        auto shift = baseline.follow_corner(id, measurer);
        if(std::abs(shift.m_x) > OVERFLOW_PRECISION ||
            std::abs(shift.m_y) > OVERFLOW_PRECISION) {
          add_overflow(overflow.m_left, -shift.m_x);
          add_overflow(overflow.m_right, shift.m_x);
          add_overflow(overflow.m_top, -shift.m_y);
          add_overflow(overflow.m_bottom, shift.m_y);
          shifts.emplace_back(id, shift);
          is_edited = true;
        }
      }
    }
    if(is_edited) {
      auto group = *document.get(id).get_group();
      auto& edited = *group.m_component_instance;
      edited.m_size = role_size;
      edited.m_overflow = overflow;
      drop_missing(id, edited.m_overrides);
      transaction.replace_payload(id, std::move(group));
      is_changed = true;
    }
  }
  move_origins(document, transaction, std::move(shifts));
  for(auto& id : trees) {
    auto entry = owners.find(id);
    if(entry == owners.end()) {
      continue;
    }
    auto& owner = entry->second;
    auto& role = *get_instance_role(document.get(owner));
    auto growth = Growth(Size(0, 0), Size(0, 0));
    for(auto& state : role.m_states) {
      if(state.m_tree == id) {
        growth = get_growth(get_state_tree(document, role, state.m_id));
      }
    }
    fit_state(role.m_states, id, growth,
      baseline.get_role_state_size(owner, id), [&] (auto edit) {
        auto group = *document.get(owner).get_group();
        edit(group.m_component_instance->m_states);
        transaction.replace_payload(owner, std::move(group));
      });
  }
  if(is_changed) {
    transaction.amend();
  }
  return is_changed;
}
