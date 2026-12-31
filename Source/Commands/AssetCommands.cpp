#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include "Rellu/Commands/AssetCommands.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/CompositeCommand.hpp"
#include "Rellu/Commands/StyleCommands.hpp"
#include "Rellu/Commands/TextCommands.hpp"
#include "Rellu/Model/ReferenceResolution.hpp"

using namespace Rellu;

namespace {
  const auto FIRST_KEY = std::string("a");
  const auto LAST_KEY = std::string("{");
  const auto START_ORDER = std::string("n");
  const auto NEW_GROUP_NAME = std::string("New group");
  constexpr auto MAXIMUM_DEPTH = 256;

  class AddAssetsCommand : public Command {
    public:
      AddAssetsCommand(std::string label, std::vector<ColorSwatch> swatches,
        std::vector<CharacterStyle> styles) noexcept
        : m_label(std::move(label)),
          m_swatches(std::move(swatches)),
          m_styles(std::move(styles)) {}

      std::string get_label() const override {
        return m_label;
      }

      void apply(const Document& document, Transaction& transaction) override;
      bool is_selection_edit() const override;

    private:
      std::string m_label;
      std::vector<ColorSwatch> m_swatches;
      std::vector<CharacterStyle> m_styles;
  };

  std::string get_key(const std::string& key, const std::string& fallback) {
    return std::clamp(key.empty() ? fallback : key, FIRST_KEY, LAST_KEY);
  }

  std::string get_order_between(std::string lower, std::string upper) {
    lower = get_key(lower, FIRST_KEY);
    upper = get_key(upper, LAST_KEY);
    if(lower == upper) {
      return lower;
    } else if(upper < lower) {
      std::swap(lower, upper);
    }
    for(auto i = std::size_t(0); i != lower.size(); ++i) {
      auto high = i < upper.size() ? upper[i] : LAST_KEY.front();
      if(lower[i] < high) {
        auto middle = static_cast<char>(
          std::floor((lower[i] + high) / 2.0 + 0.5));
        if(middle == high) {
          return lower.substr(0, i + 1) +
            get_order_between(lower.substr(i + 1), std::string());
        }
        return lower.substr(0, i) + middle;
      }
    }
    return lower +
      get_order_between(FIRST_KEY, upper.substr(lower.size()));
  }

  const Component* find_master_component(
      const Resources& resources, const NodeId& master) {
    for(auto& component : resources.m_components) {
      if(component.second.m_master == master) {
        return &component.second;
      }
    }
    return nullptr;
  }

  const std::vector<AssetPlacement>* find_placements(
      const Resources& resources, const NodeId& asset) {
    for(auto& swatch : resources.m_swatches) {
      if(swatch.m_id == asset) {
        return &swatch.m_placements;
      }
    }
    for(auto& style : resources.m_character_styles) {
      if(style.m_id == asset) {
        return &style.m_placements;
      }
    }
    if(auto component = find_master_component(resources, asset)) {
      return &component->m_placements;
    }
    return nullptr;
  }

  const AssetGroup* find_group(
      const Resources& resources, const std::string& id) {
    for(auto& group : resources.m_asset_groups) {
      if(group.m_id == id) {
        return &group;
      }
    }
    return nullptr;
  }

  std::string find_root(const Resources& resources, std::string group) {
    for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
      auto entry = find_group(resources, group);
      if(!entry) {
        return group;
      }
      group = entry->m_parent;
    }
    return group;
  }

  std::optional<std::string> find_order(
      const std::vector<AssetPlacement>& placements, const std::string& group) {
    for(auto& placement : placements) {
      if(placement.m_group == group) {
        return placement.m_order;
      }
    }
    return std::nullopt;
  }

  std::vector<NodeId> get_section_assets(
      const Resources& resources, const std::string& section) {
    auto assets = std::vector<NodeId>();
    if(section == COLOR_SECTION) {
      for(auto& swatch : resources.m_swatches) {
        assets.push_back(swatch.m_id);
      }
    } else if(section == CHARACTER_STYLE_SECTION) {
      for(auto& style : resources.m_character_styles) {
        assets.push_back(style.m_id);
      }
    } else if(section == COMPONENT_SECTION) {
      for(auto& component : resources.m_components) {
        assets.push_back(component.second.m_master);
      }
    }
    return assets;
  }

  std::string find_first_order(const Resources& resources,
      const std::string& group, const std::vector<NodeId>& excluded) {
    auto first = START_ORDER;
    for(auto& entry : list_assets(resources, group)) {
      auto order = std::optional<std::string>();
      if(!entry.m_group.empty()) {
        order = find_group(resources, entry.m_group)->m_order;
      } else if(std::find(excluded.begin(), excluded.end(), entry.m_asset) ==
          excluded.end()) {
        order = find_order(*find_placements(resources, entry.m_asset), group);
      }
      if(order && *order < first) {
        first = *order;
      }
    }
    return first;
  }

  void set_placements(const Document& document, Transaction& transaction,
      const NodeId& asset, std::vector<AssetPlacement> placements) {
    auto& resources = document.get_resources();
    for(auto& swatch : resources.m_swatches) {
      if(swatch.m_id == asset) {
        auto replacement = swatch;
        replacement.m_placements = std::move(placements);
        if(replacement != swatch) {
          transaction.replace_swatch(std::move(replacement));
        }
        return;
      }
    }
    for(auto& style : resources.m_character_styles) {
      if(style.m_id == asset) {
        auto replacement = style;
        replacement.m_placements = std::move(placements);
        if(!(replacement == style)) {
          transaction.replace_character_style(std::move(replacement));
        }
        return;
      }
    }
    if(auto component = find_master_component(resources, asset)) {
      auto replacement = *component;
      replacement.m_placements = std::move(placements);
      if(!(replacement == *component)) {
        transaction.replace_component(std::move(replacement));
      }
    }
  }

  void order_new_assets(const Document& document, Transaction& transaction,
      const std::string& section) {
    auto& resources = document.get_resources();
    auto assets = std::vector<NodeId>();
    for(auto& asset : get_section_assets(resources, section)) {
      if(find_placements(resources, asset)->empty()) {
        assets.push_back(asset);
      }
    }
    if(assets.empty()) {
      return;
    }
    auto keys = make_orders_between(assets.size(), std::string(),
      find_first_order(resources, section, assets));
    for(auto i = std::size_t(0); i != assets.size(); ++i) {
      set_placements(document, transaction, assets[i],
        {AssetPlacement(section, keys[keys.size() - 1 - i])});
    }
  }

  void remove_from_groups(const Document& document, Transaction& transaction,
      const std::vector<NodeId>& assets) {
    auto groups = document.get_resources().m_asset_groups;
    for(auto& group : groups) {
      std::erase_if(group.m_elements, [&] (const auto& element) {
        return std::any_of(assets.begin(), assets.end(),
          [&] (const auto& asset) {
            return to_string(asset) == element;
          });
      });
    }
    if(groups != document.get_resources().m_asset_groups) {
      transaction.set_asset_groups(std::move(groups));
    }
  }

  std::string check_assets(
      const Resources& resources, const std::vector<NodeId>& assets) {
    if(assets.empty()) {
      throw std::invalid_argument("No assets.");
    }
    auto section = find_section(resources, assets.front());
    if(section.empty() || std::any_of(assets.begin(), assets.end(),
        [&] (const auto& asset) {
          return find_section(resources, asset) != section;
        })) {
      throw std::invalid_argument("Assets of different sections.");
    }
    return section;
  }

  void collect_visible(const Document& document, const NodeId& id,
      std::vector<const Node*>& nodes) {
    auto node = document.find(id);
    if(!node || !node->m_header.m_is_visible) {
      return;
    }
    nodes.push_back(node);
    for(auto& child : node->m_children) {
      collect_visible(document, child, nodes);
    }
  }

  std::vector<const Node*> get_visible_nodes(const Document& document) {
    auto nodes = std::vector<const Node*>();
    for(auto& id : document.get_canvas()) {
      collect_visible(document, id, nodes);
    }
    return nodes;
  }

  bool is_painted(const Fill& fill, const ColorSwatch& swatch) {
    if(auto solid = std::get_if<SolidFill>(&fill)) {
      return solid->m_swatch == swatch.m_id ||
        (swatch.m_gradient.empty() && solid->m_color == swatch.m_color);
    } else if(auto gradient = std::get_if<GradientFill>(&fill)) {
      return !swatch.m_gradient.empty() &&
        gradient->m_stops == swatch.m_gradient &&
        get_swatch_gradient(gradient->m_geometry) == swatch.m_gradient_kind;
    }
    return false;
  }

  bool is_painted(const Style& style, const ColorSwatch& swatch) {
    return is_painted(style.m_fill, swatch) || (swatch.m_gradient.empty() &&
      style.m_stroke && style.m_stroke->m_is_enabled &&
      style.m_stroke->m_color == swatch.m_color);
  }

  const ColorSwatch* find_swatch_by_id(
      const Document& document, const SwatchId& id) {
    auto& swatches = document.get_resources().m_swatches;
    auto swatch = std::find_if(swatches.begin(), swatches.end(),
      [&] (const auto& swatch) {
        return swatch.m_id == id;
      });
    if(swatch == swatches.end()) {
      return nullptr;
    }
    return &*swatch;
  }

  const CharacterStyle* find_style(
      const Document& document, const CharacterStyleId& id) {
    auto& styles = document.get_resources().m_character_styles;
    auto style = std::find_if(styles.begin(), styles.end(),
      [&] (const auto& style) {
        return style.m_id == id;
      });
    if(style == styles.end()) {
      return nullptr;
    }
    return &*style;
  }

  bool unlink(Fill& fill, const SwatchId& id) {
    auto solid = std::get_if<SolidFill>(&fill);
    if(!solid || solid->m_swatch != id) {
      return false;
    }
    solid->m_swatch = SwatchId();
    return true;
  }

  bool edit_layers(MaskShape& mask, const auto& edit) {
    auto nodes = mask.m_layers.get_nodes();
    auto is_changed = false;
    for(auto& node : nodes) {
      if(auto shape = std::get_if<Box<Shape>>(&node.m_payload)) {
        auto layer = **shape;
        if(edit(layer)) {
          node.m_payload = std::move(layer);
          is_changed = true;
        }
      } else if(auto text = std::get_if<Box<Text>>(&node.m_payload)) {
        auto layer = **text;
        if(edit(layer)) {
          node.m_payload = std::move(layer);
          is_changed = true;
        }
      }
    }
    if(is_changed) {
      mask.m_layers = MaskLayers(std::move(nodes));
    }
    return is_changed;
  }

  void unlink_fills(
      const Document& document, Transaction& transaction, const SwatchId& id) {
    auto changes = std::vector<std::pair<NodeId, Payload>>();
    document.get_nodes().for_each([&] (const Node& node) {
      if(auto shape = node.get_shape()) {
        auto payload = *shape;
        if(unlink(payload.m_style.m_fill, id)) {
          changes.emplace_back(node.get_id(), std::move(payload));
        }
      } else if(auto text = node.get_text()) {
        auto payload = *text;
        if(unlink(payload.m_style.m_fill, id)) {
          changes.emplace_back(node.get_id(), std::move(payload));
        }
      } else if(auto artboard = node.get_artboard()) {
        auto payload = *artboard;
        if(unlink(payload.m_background, id)) {
          changes.emplace_back(node.get_id(), std::move(payload));
        }
      } else if(auto group = node.get_group(); group && group->m_mask) {
        auto payload = *group;
        auto is_changed = false;
        for(auto& shape : payload.m_mask->m_shapes) {
          is_changed |= shape.m_style && unlink(shape.m_style->m_fill, id);
          is_changed |= edit_layers(shape, [&] (auto& layer) {
            return unlink(layer.m_style.m_fill, id);
          });
        }
        if(is_changed) {
          changes.emplace_back(node.get_id(), std::move(payload));
        }
      }
    });
    for(auto& change : changes) {
      transaction.replace_payload(change.first, std::move(change.second));
    }
  }

  bool is_same_value(const ColorSwatch& left, const ColorSwatch& right) {
    if(left.m_gradient.empty() || right.m_gradient.empty()) {
      return left.m_gradient.empty() && right.m_gradient.empty() &&
        left.m_color == right.m_color;
    }
    return left.m_gradient == right.m_gradient &&
      left.m_gradient_kind == right.m_gradient_kind;
  }

  bool is_recolored(const Fill& fill, const ColorSwatch& previous) {
    if(auto solid = std::get_if<SolidFill>(&fill)) {
      return solid->m_swatch == previous.m_id || solid->m_swatch.is_nil() &&
        previous.m_gradient.empty() && solid->m_color == previous.m_color;
    } else if(auto gradient = std::get_if<GradientFill>(&fill)) {
      return !previous.m_gradient.empty() &&
        gradient->m_stops == previous.m_gradient &&
        get_swatch_gradient(gradient->m_geometry) == previous.m_gradient_kind;
    }
    return false;
  }

  bool recolor(Fill& fill, const ColorSwatch& previous,
      const ColorSwatch& swatch, bool is_solid_only) {
    if(std::holds_alternative<NoFill>(fill)) {
      auto paint = enable_fill(fill);
      if(std::holds_alternative<NoFill>(paint) ||
          !recolor(paint, previous, swatch, is_solid_only)) {
        return false;
      }
      fill = disable_fill(paint);
      return true;
    }
    if(!is_recolored(fill, previous)) {
      return false;
    }
    if(swatch.m_gradient.empty()) {
      auto link = SwatchId();
      if(auto solid = std::get_if<SolidFill>(&fill)) {
        link = solid->m_swatch;
      }
      fill = SolidFill(swatch.m_color, link);
      return true;
    } else if(is_solid_only) {
      return false;
    }
    auto painted = make_swatch_fill(swatch);
    auto& gradient = std::get<GradientFill>(painted);
    if(auto current = std::get_if<GradientFill>(&fill); current &&
        get_swatch_gradient(current->m_geometry) == swatch.m_gradient_kind) {
      auto stops = std::move(gradient.m_stops);
      gradient = *current;
      gradient.m_stops = std::move(stops);
    }
    fill = std::move(painted);
    return true;
  }

  bool recolor(std::optional<Stroke>& stroke, const ColorSwatch& previous,
      const ColorSwatch& swatch) {
    if(!stroke || !previous.m_gradient.empty() ||
        !swatch.m_gradient.empty() || stroke->m_color != previous.m_color) {
      return false;
    }
    stroke->m_color = swatch.m_color;
    return true;
  }

  bool recolor(
      Text& text, const ColorSwatch& previous, const ColorSwatch& swatch) {
    auto solid = std::get_if<SolidFill>(&text.m_style.m_fill);
    auto is_linked = solid && solid->m_swatch == previous.m_id;
    auto is_changed = recolor(text.m_style.m_fill, previous, swatch, true);
    is_changed |= recolor(text.m_style.m_stroke, previous, swatch);
    if(!swatch.m_gradient.empty()) {
      return is_changed;
    }
    auto paint = [&] (Color& color) {
      if(is_linked || previous.m_gradient.empty() &&
          color == previous.m_color) {
        is_changed |= color != swatch.m_color;
        color = swatch.m_color;
      }
    };
    paint(text.m_base_style.m_color);
    for(auto& run : text.m_runs) {
      paint(run.m_style.m_color);
    }
    return is_changed;
  }

  bool recolor(
      Shape& shape, const ColorSwatch& previous, const ColorSwatch& swatch) {
    auto is_changed = recolor(shape.m_style.m_stroke, previous, swatch);
    if(!std::holds_alternative<LineShape>(shape.m_geometry)) {
      is_changed |= recolor(shape.m_style.m_fill, previous, swatch, false);
    }
    return is_changed;
  }

  void recolor_nodes(const Document& document, Transaction& transaction,
      const ColorSwatch& previous, const ColorSwatch& swatch) {
    auto changes = std::vector<std::pair<NodeId, Payload>>();
    document.get_nodes().for_each([&] (const Node& node) {
      if(auto shape = node.get_shape()) {
        auto payload = *shape;
        if(recolor(payload, previous, swatch) && payload != *shape) {
          changes.emplace_back(node.get_id(), std::move(payload));
        }
      } else if(auto text = node.get_text()) {
        auto payload = *text;
        if(recolor(payload, previous, swatch) && payload != *text) {
          changes.emplace_back(node.get_id(), std::move(payload));
        }
      } else if(auto artboard = node.get_artboard()) {
        auto payload = *artboard;
        if(recolor(payload.m_background, previous, swatch, false) &&
            payload != *artboard) {
          changes.emplace_back(node.get_id(), std::move(payload));
        }
      } else if(auto group = node.get_group(); group && group->m_mask) {
        auto payload = *group;
        for(auto& shape : payload.m_mask->m_shapes) {
          if(shape.m_style) {
            recolor(shape.m_style->m_stroke, previous, swatch);
            recolor(shape.m_style->m_fill, previous, swatch, false);
          }
          edit_layers(shape, [&] (auto& layer) {
            return recolor(layer, previous, swatch);
          });
        }
        if(payload != *group) {
          changes.emplace_back(node.get_id(), std::move(payload));
        }
      }
    });
    for(auto& change : changes) {
      transaction.replace_payload(change.first, std::move(change.second));
    }
  }

  TextStyleEdit make_edit(const TextStyle& style) {
    auto edit = TextStyleEdit();
    edit.m_family = style.m_font.m_family;
    edit.m_style = style.m_font.m_style;
    edit.m_postscript_name = style.m_font.m_postscript_name;
    edit.m_size = style.m_font.m_size;
    edit.m_letter_spacing = style.m_letter_spacing;
    edit.m_color = style.m_color;
    edit.m_is_underlined = style.m_is_underlined;
    edit.m_is_struck_through = style.m_is_struck_through;
    edit.m_transform = style.m_transform;
    edit.m_script = style.m_script;
    return edit;
  }

  Text restyle(const Text& text, const CharacterStyle& style,
      std::optional<TextRange> range = std::nullopt) {
    auto whole = TextRange(0, text.m_content->size());
    auto styled = range.value_or(whole);
    auto edit = make_edit(style.m_style);
    edit.m_character_style = style.m_id;
    auto payload = edit_text_style(text, styled, edit);
    auto paragraph = ParagraphStyleEdit();
    paragraph.m_line_height = style.m_line_height;
    paragraph.m_paragraph_spacing = style.m_paragraph_spacing;
    payload = edit_paragraph_style(payload, paragraph);
    if(payload.m_runs.empty()) {
      payload.m_runs = get_runs(payload);
    }
    auto start = std::size_t(0);
    for(auto& run : payload.m_runs) {
      if(start >= styled.m_start && start + run.m_length <= styled.m_end) {
        run.m_character_style = style.m_id;
      }
      start += run.m_length;
    }
    if(auto solid = std::get_if<SolidFill>(&payload.m_style.m_fill);
        solid && !range) {
      solid->m_color = style.m_style.m_color;
    }
    return payload;
  }

  void relink_text(const Document& document, Transaction& transaction,
      const CharacterStyleId& id, const CharacterStyle* style) {
    auto changes = std::vector<std::pair<NodeId, Text>>();
    document.get_nodes().for_each([&] (const Node& node) {
      auto text = node.get_text();
      if(!text) {
        return;
      }
      auto payload = *text;
      auto is_linked = false;
      for(auto& run : payload.m_runs) {
        if(run.m_character_style != id) {
          continue;
        }
        is_linked = true;
        if(style) {
          auto previous = run.m_style.m_font;
          run.m_style = style->m_style;
          auto& font = run.m_style.m_font;
          if(font.m_postscript_name.empty() &&
              font.m_family == previous.m_family &&
              font.m_style == previous.m_style) {
            font.m_postscript_name = previous.m_postscript_name;
          }
        } else {
          run.m_character_style = CharacterStyleId();
        }
      }
      if(!is_linked) {
        return;
      }
      if(style) {
        payload.m_paragraph_style.m_line_height = style->m_line_height;
        payload.m_paragraph_style.m_paragraph_spacing =
          style->m_paragraph_spacing;
      }
      if(payload != *text) {
        changes.emplace_back(node.get_id(), std::move(payload));
      }
    });
    for(auto& change : changes) {
      transaction.replace_payload(change.first, std::move(change.second));
    }
  }

  void collect_styled(const Document& document, const NodeId& id,
      std::unordered_set<NodeId>& visited, std::vector<const Node*>& leaves) {
    auto node = document.find(id);
    if(!node || !visited.insert(id).second) {
      return;
    }
    if(node->get_group()) {
      for(auto& child : node->m_children) {
        collect_styled(document, child, visited, leaves);
      }
    } else if(node->get_shape() || node->get_text() || node->get_artboard()) {
      leaves.push_back(node);
    }
  }

  void collect_styled(const Document& document,
      const std::vector<NodeId>& nodes, std::vector<const Node*>& leaves) {
    auto visited = std::unordered_set<NodeId>();
    for(auto& id : nodes) {
      collect_styled(document, id, visited, leaves);
    }
  }

  bool visit_sources(const Document& document, const NodeId& id,
      std::unordered_set<NodeId>& visited, auto& visitor) {
    auto node = document.find(id);
    if(!node || !visited.insert(id).second) {
      return true;
    }
    auto children = node;
    if(node->get_reference()) {
      auto resolution = resolve_reference(document.get_nodes(), id);
      if(!resolution) {
        return true;
      }
      node = document.find(resolution->m_source);
      children = document.find(resolution->m_child_source);
      if(!node || !children) {
        return true;
      }
    }
    if((node->get_shape() || node->get_text() || node->get_artboard()) &&
        !visitor(*node)) {
      return false;
    }
    if(node->get_group() || node->get_artboard()) {
      for(auto& child : children->m_children) {
        if(!visit_sources(document, child, visited, visitor)) {
          return false;
        }
      }
    }
    return true;
  }

  bool visit_sources(const Document& document,
      const std::vector<NodeId>& nodes, auto visitor) {
    auto visited = std::unordered_set<NodeId>();
    return std::all_of(nodes.begin(), nodes.end(), [&] (const auto& id) {
      return visit_sources(document, id, visited, visitor);
    });
  }

  std::vector<TextStyle> get_run_styles(const Text& text) {
    auto styles = std::vector<TextStyle>();
    for(auto& run : text.m_runs) {
      styles.push_back(run.m_style);
    }
    if(styles.empty()) {
      styles.push_back(text.m_base_style);
    }
    return styles;
  }

  bool is_same_style(const CharacterStyle& style, const Text& text) {
    auto described = make_character_style(text);
    return style.m_style == described.m_style &&
      style.m_line_height == described.m_line_height &&
      style.m_paragraph_spacing == described.m_paragraph_spacing;
  }
}

AddSwatchCommand::AddSwatchCommand(ColorSwatch swatch) noexcept
    : m_swatch(std::move(swatch)) {
  if(m_swatch.m_id.is_nil()) {
    m_swatch.m_id = generate_node_id();
  }
}

const SwatchId& AddSwatchCommand::get_id() const {
  return m_swatch.m_id;
}

std::string AddSwatchCommand::get_label() const {
  return "Add Color to Assets";
}

void AddSwatchCommand::apply(
    const Document& document, Transaction& transaction) {
  transaction.add_swatch(m_swatch);
  order_new_assets(document, transaction, COLOR_SECTION);
}

bool AddSwatchCommand::is_selection_edit() const {
  return false;
}

SetPickerSwatchesCommand::SetPickerSwatchesCommand(
  std::vector<Color> swatches) noexcept
  : m_swatches(std::move(swatches)) {}

std::string SetPickerSwatchesCommand::get_label() const {
  return "Color Swatch";
}

void SetPickerSwatchesCommand::apply(
    const Document& document, Transaction& transaction) {
  if(document.get_resources().m_picker_swatches != m_swatches) {
    transaction.set_picker_swatches(m_swatches);
  }
}

bool SetPickerSwatchesCommand::is_selection_edit() const {
  return false;
}

ReplaceSwatchCommand::ReplaceSwatchCommand(ColorSwatch swatch) noexcept
  : m_swatch(std::move(swatch)) {}

std::string ReplaceSwatchCommand::get_label() const {
  return "Edit Color";
}

void ReplaceSwatchCommand::apply(
    const Document& document, Transaction& transaction) {
  auto current = find_swatch_by_id(document, m_swatch.m_id);
  if(!current) {
    throw std::invalid_argument("Unknown swatch.");
  }
  if(*current == m_swatch) {
    return;
  }
  auto previous = *current;
  transaction.replace_swatch(m_swatch);
  if(is_same_value(previous, m_swatch)) {
    return;
  }
  recolor_nodes(document, transaction, previous, m_swatch);
  auto duplicates = std::vector<SwatchId>();
  for(auto& swatch : document.get_resources().m_swatches) {
    if(swatch.m_id != m_swatch.m_id && is_same_value(swatch, m_swatch)) {
      duplicates.push_back(swatch.m_id);
    }
  }
  if(duplicates.empty()) {
    return;
  }
  remove_from_groups(document, transaction, duplicates);
  for(auto& duplicate : duplicates) {
    unlink_fills(document, transaction, duplicate);
    transaction.remove_swatch(duplicate);
  }
}

bool ReplaceSwatchCommand::is_selection_edit() const {
  return false;
}

RenameSwatchCommand::RenameSwatchCommand(
  const SwatchId& id, std::string name) noexcept
  : m_id(id),
    m_name(std::move(name)) {}

std::string RenameSwatchCommand::get_label() const {
  return "Rename Color";
}

void RenameSwatchCommand::apply(
    const Document& document, Transaction& transaction) {
  auto current = find_swatch_by_id(document, m_id);
  if(!current) {
    throw std::invalid_argument("Unknown swatch.");
  }
  if(current->m_name == m_name) {
    return;
  }
  auto swatch = *current;
  swatch.m_name = m_name;
  transaction.replace_swatch(std::move(swatch));
}

bool RenameSwatchCommand::is_selection_edit() const {
  return false;
}

RemoveSwatchCommand::RemoveSwatchCommand(const SwatchId& id) noexcept
  : m_id(id) {}

std::string RemoveSwatchCommand::get_label() const {
  return "Delete Color";
}

void RemoveSwatchCommand::apply(
    const Document& document, Transaction& transaction) {
  if(!find_swatch_by_id(document, m_id)) {
    throw std::invalid_argument("Unknown swatch.");
  }
  unlink_fills(document, transaction, m_id);
  remove_from_groups(document, transaction, {m_id});
  transaction.remove_swatch(m_id);
}

bool RemoveSwatchCommand::is_selection_edit() const {
  return false;
}

AddCharacterStyleCommand::AddCharacterStyleCommand(
    CharacterStyle style) noexcept
    : m_style(std::move(style)) {
  if(m_style.m_id.is_nil()) {
    m_style.m_id = generate_node_id();
  }
}

const CharacterStyleId& AddCharacterStyleCommand::get_id() const {
  return m_style.m_id;
}

std::string AddCharacterStyleCommand::get_label() const {
  return "Add Character Style to Assets";
}

void AddCharacterStyleCommand::apply(
    const Document& document, Transaction& transaction) {
  transaction.add_character_style(m_style);
  order_new_assets(document, transaction, CHARACTER_STYLE_SECTION);
}

bool AddCharacterStyleCommand::is_selection_edit() const {
  return false;
}

ReplaceCharacterStyleCommand::ReplaceCharacterStyleCommand(
  CharacterStyle style) noexcept
  : m_style(std::move(style)) {}

std::string ReplaceCharacterStyleCommand::get_label() const {
  return "Edit Character Style";
}

void ReplaceCharacterStyleCommand::apply(
    const Document& document, Transaction& transaction) {
  auto current = find_style(document, m_style.m_id);
  if(!current) {
    throw std::invalid_argument("Unknown character style.");
  }
  if(*current == m_style) {
    return;
  }
  transaction.replace_character_style(m_style);
  relink_text(document, transaction, m_style.m_id, &m_style);
}

bool ReplaceCharacterStyleCommand::is_selection_edit() const {
  return false;
}

bool ReplaceCharacterStyleCommand::merge(const Command& command) {
  auto replace = dynamic_cast<const ReplaceCharacterStyleCommand*>(&command);
  if(!replace || replace->m_style.m_id != m_style.m_id) {
    return false;
  }
  m_style = replace->m_style;
  return true;
}

RenameCharacterStyleCommand::RenameCharacterStyleCommand(
  const CharacterStyleId& id, std::string name) noexcept
  : m_id(id),
    m_name(std::move(name)) {}

std::string RenameCharacterStyleCommand::get_label() const {
  return "Rename Character Style";
}

void RenameCharacterStyleCommand::apply(
    const Document& document, Transaction& transaction) {
  auto current = find_style(document, m_id);
  if(!current) {
    throw std::invalid_argument("Unknown character style.");
  }
  if(current->m_name == m_name) {
    return;
  }
  auto style = *current;
  style.m_name = m_name;
  transaction.replace_character_style(std::move(style));
}

bool RenameCharacterStyleCommand::is_selection_edit() const {
  return false;
}

RemoveCharacterStyleCommand::RemoveCharacterStyleCommand(
  const CharacterStyleId& id) noexcept
  : m_id(id) {}

std::string RemoveCharacterStyleCommand::get_label() const {
  return "Delete Character Style";
}

void RemoveCharacterStyleCommand::apply(
    const Document& document, Transaction& transaction) {
  if(!find_style(document, m_id)) {
    throw std::invalid_argument("Unknown character style.");
  }
  relink_text(document, transaction, m_id, nullptr);
  remove_from_groups(document, transaction, {m_id});
  transaction.remove_character_style(m_id);
}

bool RemoveCharacterStyleCommand::is_selection_edit() const {
  return false;
}

ApplyCharacterStyleCommand::ApplyCharacterStyleCommand(
  std::vector<NodeId> nodes, const CharacterStyleId& style,
  std::optional<TextRange> range) noexcept
  : m_nodes(std::move(nodes)),
    m_style(style),
    m_range(range) {}

std::string ApplyCharacterStyleCommand::get_label() const {
  return "Apply Character Style";
}

void ApplyCharacterStyleCommand::apply(
    const Document& document, Transaction& transaction) {
  auto style = find_style(document, m_style);
  if(!style) {
    throw std::invalid_argument("Unknown character style.");
  }
  auto visited = std::unordered_set<NodeId>();
  for(auto& id : m_nodes) {
    auto node = document.find(id);
    if(!node || !visited.insert(id).second) {
      continue;
    }
    if(auto text = node->get_text()) {
      auto payload = restyle(*text, *style, m_range);
      if(payload != *text) {
        transaction.replace_payload(id, std::move(payload));
      }
    }
  }
}

ApplySwatchCommand::ApplySwatchCommand(
  std::vector<NodeId> nodes, ColorSwatch swatch, bool is_border) noexcept
  : m_nodes(std::move(nodes)),
    m_swatch(std::move(swatch)),
    m_is_border(is_border) {}

std::string ApplySwatchCommand::get_label() const {
  if(m_swatch.m_gradient.empty()) {
    return "Apply Color";
  }
  return "Apply Gradient";
}

void ApplySwatchCommand::apply(
    const Document& document, Transaction& transaction) {
  auto visited = std::unordered_set<NodeId>();
  auto paint = [&] (const NodeId& id, bool is_selected, auto& self) -> void {
    auto node = document.find(id);
    if(!node || !visited.insert(id).second) {
      return;
    }
    if(node->get_group()) {
      for(auto& child : node->m_children) {
        self(child, false, self);
      }
      return;
    }
    auto shape = node->get_shape();
    auto text = node->get_text();
    auto style = shape ? &shape->m_style : text ? &text->m_style : nullptr;
    if(m_is_border) {
      if(!style || !is_selected &&
          !(style->m_stroke && style->m_stroke->m_is_enabled)) {
        return;
      }
      auto edit = StrokeEdit();
      edit.m_color = m_swatch.m_color;
      edit.m_is_enabled = true;
      SetStrokeCommand(std::vector{id}, std::move(edit)).apply(
        document, transaction);
      return;
    }
    auto fill = style ? &style->m_fill :
      node->get_artboard() ? &node->get_artboard()->m_background : nullptr;
    if(!fill || shape &&
        std::holds_alternative<LineShape>(shape->m_geometry) ||
        text && !m_swatch.m_gradient.empty() || !is_selected &&
        (std::holds_alternative<NoFill>(*fill) ||
          std::holds_alternative<ImageFill>(*fill))) {
      return;
    }
    auto painted = make_swatch_fill(m_swatch);
    if(auto gradient = std::get_if<GradientFill>(&painted)) {
      auto enabled = enable_fill(*fill);
      auto current = std::get_if<GradientFill>(&enabled);
      if(current && get_swatch_gradient(current->m_geometry) ==
          m_swatch.m_gradient_kind) {
        auto stops = std::move(gradient->m_stops);
        *gradient = *current;
        gradient->m_stops = std::move(stops);
      }
    }
    if(std::holds_alternative<NoFill>(*fill)) {
      painted = disable_fill(painted);
    }
    SetFillCommand(std::vector{id}, std::move(painted)).apply(
      document, transaction);
  };
  for(auto& id : m_nodes) {
    paint(id, true, paint);
  }
}

namespace {
  bool is_same_color(const ColorSwatch& left, const ColorSwatch& right) {
    return left.m_color == right.m_color &&
      left.m_gradient == right.m_gradient &&
      left.m_gradient_kind == right.m_gradient_kind;
  }

  bool is_same_style(const CharacterStyle& left, const CharacterStyle& right) {
    return left.m_style == right.m_style &&
      left.m_line_height == right.m_line_height &&
      left.m_paragraph_spacing == right.m_paragraph_spacing;
  }

  bool visit_new_colors(const Document& document,
      const std::vector<NodeId>& nodes, auto visitor) {
    auto& existing = document.get_resources().m_swatches;
    auto visit = [&] (ColorSwatch swatch) {
      return std::any_of(existing.begin(), existing.end(),
        [&] (const auto& other) {
          return is_same_color(other, swatch);
        }) || visitor(std::move(swatch));
    };
    auto visit_fill = [&] (const Fill& fill) {
      if(auto solid = std::get_if<SolidFill>(&fill)) {
        return visit(ColorSwatch(SwatchId(), std::string(), solid->m_color));
      } else if(auto gradient = std::get_if<GradientFill>(&fill); gradient &&
          !gradient->m_stops.empty() &&
          !std::holds_alternative<AngularGradient>(gradient->m_geometry)) {
        auto swatch = ColorSwatch(SwatchId(), std::string(),
          gradient->m_stops.front().m_color, gradient->m_stops);
        swatch.m_gradient_kind = get_swatch_gradient(gradient->m_geometry);
        return visit(std::move(swatch));
      }
      return true;
    };
    return visit_sources(document, nodes, [&] (const auto& leaf) {
      if(auto artboard = leaf.get_artboard()) {
        return visit_fill(artboard->m_background);
      }
      auto text = leaf.get_text();
      auto& style = text ? text->m_style : leaf.get_shape()->m_style;
      if(text) {
        for(auto& run : get_run_styles(*text)) {
          if(!visit(ColorSwatch(SwatchId(), std::string(), run.m_color))) {
            return false;
          }
        }
      } else if(!visit_fill(style.m_fill)) {
        return false;
      }
      return !style.m_stroke || !style.m_stroke->m_is_enabled ||
        visit(ColorSwatch(SwatchId(), std::string(), style.m_stroke->m_color));
    });
  }

  bool visit_new_styles(const Document& document,
      const std::vector<NodeId>& nodes, auto visitor) {
    auto& existing = document.get_resources().m_character_styles;
    return visit_sources(document, nodes, [&] (const auto& leaf) {
      auto text = leaf.get_text();
      if(!text) {
        return true;
      }
      for(auto& run : get_run_styles(*text)) {
        auto style = make_character_style(*text);
        style.m_style = run;
        if(std::none_of(existing.begin(), existing.end(),
            [&] (const auto& other) {
              return is_same_style(other, style);
            }) && !visitor(std::move(style))) {
          return false;
        }
      }
      return true;
    });
  }
}

std::unique_ptr<Command> Rellu::make_add_colors_command(
    const Document& document, const std::vector<NodeId>& nodes) {
  auto swatches = std::vector<ColorSwatch>();
  visit_new_colors(document, nodes, [&] (ColorSwatch swatch) {
    if(std::none_of(swatches.begin(), swatches.end(), [&] (const auto& other) {
        return is_same_color(other, swatch);
      })) {
      swatches.push_back(std::move(swatch));
    }
    return true;
  });
  if(swatches.empty()) {
    return nullptr;
  }
  auto label = swatches.size() == 1 ? std::string("Add Color to Assets") :
    std::string("Add Colors to Assets");
  for(auto& swatch : swatches) {
    swatch.m_id = generate_node_id();
  }
  return std::make_unique<AddAssetsCommand>(std::move(label),
    std::move(swatches), std::vector<CharacterStyle>());
}

std::unique_ptr<Command> Rellu::make_add_character_styles_command(
    const Document& document, const std::vector<NodeId>& nodes) {
  auto styles = std::vector<CharacterStyle>();
  visit_new_styles(document, nodes, [&] (CharacterStyle style) {
    if(std::none_of(styles.begin(), styles.end(), [&] (const auto& other) {
        return is_same_style(other, style);
      })) {
      styles.push_back(std::move(style));
    }
    return true;
  });
  if(styles.empty()) {
    return nullptr;
  }
  auto label = styles.size() == 1 ?
    std::string("Add Character Style to Assets") :
    std::string("Add Character Styles to Assets");
  for(auto& style : styles) {
    style.m_id = generate_node_id();
  }
  return std::make_unique<AddAssetsCommand>(std::move(label),
    std::vector<ColorSwatch>(), std::move(styles));
}

void AddAssetsCommand::apply(
    const Document& document, Transaction& transaction) {
  for(auto& swatch : m_swatches) {
    transaction.add_swatch(swatch);
  }
  for(auto& style : m_styles) {
    transaction.add_character_style(style);
  }
  if(!m_swatches.empty()) {
    order_new_assets(document, transaction, COLOR_SECTION);
  }
  if(!m_styles.empty()) {
    order_new_assets(document, transaction, CHARACTER_STYLE_SECTION);
  }
}

bool AddAssetsCommand::is_selection_edit() const {
  return false;
}

void Rellu::place_new_assets(const Document& document,
    Transaction& transaction, const std::string& section) {
  order_new_assets(document, transaction, section);
}

std::string Rellu::make_order_between(
    const std::string& lower, const std::string& upper) {
  return get_order_between(lower, upper);
}

std::vector<std::string> Rellu::make_orders_between(
    std::size_t count, const std::string& lower, const std::string& upper) {
  if(count == 0) {
    return {};
  }
  auto middle = get_order_between(lower, upper);
  auto left = count / 2;
  auto orders = make_orders_between(left, lower, middle);
  orders.push_back(middle);
  auto right = make_orders_between(count - left - 1, middle, upper);
  orders.insert(orders.end(), right.begin(), right.end());
  return orders;
}

std::string Rellu::find_section(
    const Resources& resources, const NodeId& asset) {
  for(auto& swatch : resources.m_swatches) {
    if(swatch.m_id == asset) {
      return COLOR_SECTION;
    }
  }
  for(auto& style : resources.m_character_styles) {
    if(style.m_id == asset) {
      return CHARACTER_STYLE_SECTION;
    }
  }
  if(find_master_component(resources, asset)) {
    return COMPONENT_SECTION;
  }
  return std::string();
}

std::vector<std::string> Rellu::get_group_path(
    const Resources& resources, const NodeId& asset) {
  auto path = std::vector<std::string>();
  auto group = find_group(resources, find_asset_group(resources, asset));
  for(auto depth = 0; group && depth != MAXIMUM_DEPTH; ++depth) {
    path.insert(path.begin(), group->m_name);
    group = find_group(resources, group->m_parent);
  }
  return path;
}

void Rellu::file_asset(const Document& document, Transaction& transaction,
    const NodeId& asset, const std::vector<std::string>& path) {
  auto section = find_section(document.get_resources(), asset);
  if(section.empty()) {
    throw std::invalid_argument("Unknown asset.");
  }
  auto group = section;
  for(auto& name : path) {
    auto& resources = document.get_resources();
    auto child = std::find_if(resources.m_asset_groups.begin(),
      resources.m_asset_groups.end(), [&] (const auto& candidate) {
        return candidate.m_parent == group && candidate.m_name == name;
      });
    if(child != resources.m_asset_groups.end()) {
      group = child->m_id;
      continue;
    }
    auto command = AddAssetGroupCommand(group, name);
    command.apply(document, transaction);
    group = command.get_group();
  }
  auto& resources = document.get_resources();
  auto current = find_asset_group(resources, asset);
  if(current == group) {
    return;
  }
  auto order = make_order_between(
    std::string(), find_first_order(resources, group, {asset}));
  auto groups = resources.m_asset_groups;
  auto element = to_string(asset);
  for(auto& entry : groups) {
    std::erase(entry.m_elements, element);
    if(entry.m_id == group) {
      entry.m_elements.push_back(element);
    }
  }
  for(auto empty = current; empty != section;) {
    auto entry = std::find_if(groups.begin(), groups.end(),
      [&] (const auto& candidate) {
        return candidate.m_id == empty;
      });
    if(entry == groups.end() || !entry->m_elements.empty() ||
        !entry->m_children.empty()) {
      break;
    }
    auto parent = entry->m_parent;
    groups.erase(entry);
    for(auto& other : groups) {
      std::erase(other.m_children, empty);
    }
    empty = parent;
  }
  if(groups != resources.m_asset_groups) {
    transaction.set_asset_groups(std::move(groups));
  }
  set_placements(document, transaction, asset, {AssetPlacement(group, order)});
}

std::string Rellu::find_asset_group(
    const Resources& resources, const NodeId& asset) {
  auto section = find_section(resources, asset);
  if(section.empty()) {
    return section;
  }
  for(auto& placement : *find_placements(resources, asset)) {
    if(placement.m_group == section ||
        find_group(resources, placement.m_group)) {
      return placement.m_group;
    }
  }
  return section;
}

std::vector<AssetEntry> Rellu::list_assets(
    const Resources& resources, const std::string& group) {
  struct Keyed {
    std::string m_order;
    AssetEntry m_entry;
  };
  auto keyed = std::vector<Keyed>();
  for(auto& entry : resources.m_asset_groups) {
    if(entry.m_parent == group) {
      keyed.push_back(Keyed(entry.m_order, AssetEntry(entry.m_id, NodeId())));
    }
  }
  auto entries = std::vector<AssetEntry>();
  for(auto& asset :
      get_section_assets(resources, find_root(resources, group))) {
    if(find_asset_group(resources, asset) != group) {
      continue;
    }
    if(auto order = find_order(*find_placements(resources, asset), group)) {
      keyed.push_back(Keyed(*order, AssetEntry(std::string(), asset)));
    } else {
      entries.insert(entries.begin(), AssetEntry(std::string(), asset));
    }
  }
  std::stable_sort(keyed.begin(), keyed.end(),
    [] (const auto& left, const auto& right) {
      return left.m_order < right.m_order;
    });
  for(auto& entry : keyed) {
    entries.push_back(std::move(entry.m_entry));
  }
  return entries;
}

std::vector<NodeId> Rellu::find_swatch_instances(
    const Document& document, const ColorSwatch& swatch) {
  auto instances = std::vector<NodeId>();
  for(auto node : get_visible_nodes(document)) {
    auto is_instance = false;
    if(auto shape = node->get_shape()) {
      is_instance = is_painted(shape->m_style, swatch);
    } else if(auto text = node->get_text()) {
      is_instance = is_painted(text->m_style, swatch) ||
        (swatch.m_gradient.empty() && std::any_of(text->m_runs.begin(),
          text->m_runs.end(), [&] (const auto& run) {
            return run.m_style.m_color == swatch.m_color;
          }));
    } else if(auto artboard = node->get_artboard()) {
      is_instance = is_painted(artboard->m_background, swatch);
    }
    if(is_instance) {
      instances.push_back(node->get_id());
    }
  }
  return instances;
}

std::vector<NodeId> Rellu::find_character_style_instances(
    const Document& document, const CharacterStyle& style) {
  auto instances = std::vector<NodeId>();
  for(auto node : get_visible_nodes(document)) {
    auto text = node->get_text();
    if(!text) {
      continue;
    }
    if(is_same_style(style, *text) || std::any_of(text->m_runs.begin(),
        text->m_runs.end(), [&] (const auto& run) {
          return run.m_character_style == style.m_id;
        })) {
      instances.push_back(node->get_id());
    }
  }
  return instances;
}

GroupAssetsCommand::GroupAssetsCommand(std::vector<NodeId> assets) noexcept
  : m_assets(std::move(assets)),
    m_group(to_string(generate_node_id())) {}

const std::string& GroupAssetsCommand::get_group() const {
  return m_group;
}

std::string GroupAssetsCommand::get_label() const {
  return "Create Asset Group";
}

void GroupAssetsCommand::apply(
    const Document& document, Transaction& transaction) {
  auto& resources = document.get_resources();
  check_assets(resources, m_assets);
  auto parent = find_asset_group(resources, m_assets.front());
  auto order = find_order(*find_placements(resources, m_assets.front()),
    parent).value_or(make_order_between(std::string(),
      find_first_order(resources, parent, {})));
  auto group = AssetGroup();
  group.m_id = m_group;
  group.m_name = NEW_GROUP_NAME;
  group.m_order = order;
  group.m_parent = parent;
  for(auto& asset : m_assets) {
    group.m_elements.push_back(to_string(asset));
  }
  auto groups = resources.m_asset_groups;
  for(auto& entry : groups) {
    std::erase_if(entry.m_elements, [&] (const auto& element) {
      return std::find(group.m_elements.begin(), group.m_elements.end(),
        element) != group.m_elements.end();
    });
    if(entry.m_id == parent) {
      entry.m_children.push_back(m_group);
    }
  }
  groups.push_back(std::move(group));
  transaction.set_asset_groups(std::move(groups));
  auto keys =
    make_orders_between(m_assets.size(), std::string(), std::string());
  for(auto i = std::size_t(0); i != m_assets.size(); ++i) {
    set_placements(document, transaction, m_assets[i],
      {AssetPlacement(m_group, keys[i])});
  }
}

bool GroupAssetsCommand::is_selection_edit() const {
  return false;
}

MoveAssetsCommand::MoveAssetsCommand(
  std::vector<NodeId> assets, std::string group) noexcept
  : m_assets(std::move(assets)),
    m_group(std::move(group)) {}

std::string MoveAssetsCommand::get_label() const {
  return "Set Order in Group";
}

void MoveAssetsCommand::apply(
    const Document& document, Transaction& transaction) {
  auto& resources = document.get_resources();
  auto section = check_assets(resources, m_assets);
  if(find_root(resources, m_group) != section) {
    throw std::invalid_argument("Group of another section.");
  }
  auto keys = make_orders_between(m_assets.size(), std::string(),
    find_first_order(resources, m_group, m_assets));
  auto groups = resources.m_asset_groups;
  for(auto& entry : groups) {
    std::erase_if(entry.m_elements, [&] (const auto& element) {
      return std::any_of(m_assets.begin(), m_assets.end(),
        [&] (const auto& asset) {
          return to_string(asset) == element;
        });
    });
    if(entry.m_id == m_group) {
      for(auto& asset : m_assets) {
        entry.m_elements.push_back(to_string(asset));
      }
    }
  }
  if(groups != resources.m_asset_groups) {
    transaction.set_asset_groups(std::move(groups));
  }
  for(auto i = std::size_t(0); i != m_assets.size(); ++i) {
    set_placements(document, transaction, m_assets[i],
      {AssetPlacement(m_group, keys[i])});
  }
}

bool MoveAssetsCommand::is_selection_edit() const {
  return false;
}

ReorderAssetsCommand::ReorderAssetsCommand(std::vector<NodeId> assets,
  std::string group, const NodeId& previous, const NodeId& next) noexcept
  : ReorderAssetsCommand(std::move(assets), std::move(group), previous, next,
      "Reorder in group") {}

ReorderAssetsCommand::ReorderAssetsCommand(std::vector<NodeId> assets,
  std::string group, const NodeId& previous, const NodeId& next,
  std::string label) noexcept
  : m_assets(std::move(assets)),
    m_group(std::move(group)),
    m_previous(previous),
    m_next(next),
    m_label(std::move(label)) {}

std::string ReorderAssetsCommand::get_label() const {
  return m_label;
}

void ReorderAssetsCommand::apply(
    const Document& document, Transaction& transaction) {
  auto& resources = document.get_resources();
  auto section = check_assets(resources, m_assets);
  if(find_root(resources, m_group) != section) {
    throw std::invalid_argument("Group of another section.");
  }
  auto get_order = [&] (const NodeId& asset) {
    if(asset.is_nil()) {
      return std::string();
    }
    auto placements = find_placements(resources, asset);
    if(!placements) {
      throw std::invalid_argument("Unknown asset.");
    }
    return find_order(*placements, m_group).value_or(std::string());
  };
  auto lower = get_order(m_previous);
  auto upper = get_order(m_next);
  if(m_previous.is_nil()) {
    upper = m_next.is_nil() ?
      find_first_order(resources, m_group, m_assets) : upper;
  }
  if(!upper.empty() && lower >= upper) {
    upper.clear();
  }
  auto keys = make_orders_between(m_assets.size(), lower, upper);
  auto groups = resources.m_asset_groups;
  for(auto& entry : groups) {
    std::erase_if(entry.m_elements, [&] (const auto& element) {
      return std::any_of(m_assets.begin(), m_assets.end(),
        [&] (const auto& asset) {
          return to_string(asset) == element;
        });
    });
    if(entry.m_id == m_group) {
      for(auto& asset : m_assets) {
        entry.m_elements.push_back(to_string(asset));
      }
    }
  }
  if(groups != resources.m_asset_groups) {
    transaction.set_asset_groups(std::move(groups));
  }
  for(auto i = std::size_t(0); i != m_assets.size(); ++i) {
    set_placements(document, transaction, m_assets[i],
      {AssetPlacement(m_group, keys[i])});
  }
}

bool ReorderAssetsCommand::is_selection_edit() const {
  return false;
}

AddAssetGroupCommand::AddAssetGroupCommand(std::string parent) noexcept
  : AddAssetGroupCommand(std::move(parent), NEW_GROUP_NAME) {}

AddAssetGroupCommand::AddAssetGroupCommand(
  std::string parent, std::string name) noexcept
  : m_parent(std::move(parent)),
    m_name(std::move(name)),
    m_group(to_string(generate_node_id())) {}

const std::string& AddAssetGroupCommand::get_group() const {
  return m_group;
}

std::string AddAssetGroupCommand::get_label() const {
  return "Create Asset Group";
}

void AddAssetGroupCommand::apply(
    const Document& document, Transaction& transaction) {
  auto& resources = document.get_resources();
  if(!find_group(resources, m_parent) && m_parent != COLOR_SECTION &&
      m_parent != CHARACTER_STYLE_SECTION && m_parent != COMPONENT_SECTION) {
    throw std::invalid_argument("Unknown asset group.");
  }
  auto groups = resources.m_asset_groups;
  auto group = AssetGroup();
  group.m_id = m_group;
  group.m_name = m_name;
  group.m_order = make_order_between(
    std::string(), find_first_order(resources, m_parent, {}));
  group.m_parent = m_parent;
  for(auto& entry : groups) {
    if(entry.m_id == m_parent) {
      entry.m_children.push_back(m_group);
    }
  }
  groups.push_back(std::move(group));
  transaction.set_asset_groups(std::move(groups));
}

bool AddAssetGroupCommand::is_selection_edit() const {
  return false;
}

RemoveAssetGroupCommand::RemoveAssetGroupCommand(
  std::string group, bool is_content_deleted) noexcept
  : m_group(std::move(group)),
    m_is_content_deleted(is_content_deleted) {}

RemoveAssetGroupCommand::RemoveAssetGroupCommand(
  std::string group, std::vector<NodeId> selection) noexcept
  : m_group(std::move(group)),
    m_is_content_deleted(true),
    m_selection(std::move(selection)) {}

std::optional<std::vector<NodeId>>
    RemoveAssetGroupCommand::get_selection() const {
  return m_remapped;
}

std::string RemoveAssetGroupCommand::get_label() const {
  return "Delete Asset Group";
}

void RemoveAssetGroupCommand::apply(
    const Document& document, Transaction& transaction) {
  auto& resources = document.get_resources();
  auto group = find_group(resources, m_group);
  if(!group) {
    throw std::invalid_argument("Unknown asset group.");
  }
  m_remapped = std::nullopt;
  auto replacements = std::unordered_map<NodeId, NodeId>();
  auto is_component_deleted = false;
  auto parent = group->m_parent;
  auto removed = std::vector<std::string>({m_group});
  if(m_is_content_deleted) {
    for(auto i = std::size_t(0); i != removed.size(); ++i) {
      for(auto& entry : resources.m_asset_groups) {
        if(entry.m_parent == removed[i]) {
          removed.push_back(entry.m_id);
        }
      }
    }
  }
  auto is_removed = [&] (const std::string& id) {
    return std::find(removed.begin(), removed.end(), id) != removed.end();
  };
  auto assets = std::vector<NodeId>();
  for(auto section :
      {COLOR_SECTION, CHARACTER_STYLE_SECTION, COMPONENT_SECTION}) {
    for(auto& asset : get_section_assets(resources, section)) {
      if(is_removed(find_asset_group(resources, asset))) {
        assets.push_back(asset);
      }
    }
  }
  auto groups = resources.m_asset_groups;
  std::erase_if(groups, [&] (const auto& entry) {
    return is_removed(entry.m_id);
  });
  for(auto& entry : groups) {
    std::erase_if(entry.m_children, is_removed);
    if(!m_is_content_deleted && entry.m_parent == m_group) {
      entry.m_parent = parent;
    }
  }
  if(!m_is_content_deleted) {
    for(auto& entry : groups) {
      if(entry.m_id != parent) {
        continue;
      }
      for(auto& child : group->m_children) {
        entry.m_children.push_back(child);
      }
      for(auto& element : group->m_elements) {
        entry.m_elements.push_back(element);
      }
    }
  }
  transaction.set_asset_groups(std::move(groups));
  for(auto& asset : assets) {
    if(m_is_content_deleted) {
      auto section = find_section(resources, asset);
      if(section == COMPONENT_SECTION) {
        auto id = find_master_component(resources, asset)->m_id;
        if(can_delete_component(document, id)) {
          delete_component(document, transaction, id, &replacements);
          is_component_deleted = true;
        }
      } else if(section == COLOR_SECTION) {
        unlink_fills(document, transaction, asset);
        transaction.remove_swatch(asset);
      } else {
        relink_text(document, transaction, asset, nullptr);
        transaction.remove_character_style(asset);
      }
      continue;
    }
    auto placements = *find_placements(resources, asset);
    for(auto& placement : placements) {
      if(placement.m_group == m_group) {
        placement.m_group = parent;
      }
    }
    set_placements(document, transaction, asset, std::move(placements));
  }
  if(is_component_deleted) {
    m_remapped = remap_selection(document, m_selection, replacements);
  }
}

bool RemoveAssetGroupCommand::is_selection_edit() const {
  return false;
}

RenameAssetGroupCommand::RenameAssetGroupCommand(
  std::string group, std::string name) noexcept
  : m_group(std::move(group)),
    m_name(std::move(name)) {}

std::string RenameAssetGroupCommand::get_label() const {
  return "Rename Asset Group";
}

void RenameAssetGroupCommand::apply(
    const Document& document, Transaction& transaction) {
  auto groups = document.get_resources().m_asset_groups;
  auto group = std::find_if(groups.begin(), groups.end(),
    [&] (const auto& group) {
      return group.m_id == m_group;
    });
  if(group == groups.end()) {
    throw std::invalid_argument("Unknown asset group.");
  }
  if(group->m_name == m_name) {
    return;
  }
  group->m_name = m_name;
  transaction.set_asset_groups(std::move(groups));
}

bool RenameAssetGroupCommand::is_selection_edit() const {
  return false;
}

bool Rellu::has_new_colors(
    const Document& document, const std::vector<NodeId>& nodes) {
  return !visit_new_colors(document, nodes, [] (const auto&) {
    return false;
  });
}

bool Rellu::has_new_character_styles(
    const Document& document, const std::vector<NodeId>& nodes) {
  return !visit_new_styles(document, nodes, [] (const auto&) {
    return false;
  });
}

void Rellu::add_asset_commands(CommandRegistry& registry) {
  registry.add("object.add_color", make_add_colors_command);
  registry.add(
    "object.add_character_style", make_add_character_styles_command);
}

Fill Rellu::make_swatch_fill(const ColorSwatch& swatch) {
  if(swatch.m_gradient.empty()) {
    return SolidFill(swatch.m_color, swatch.m_id);
  }
  auto gradient = GradientFill();
  if(swatch.m_gradient_kind == SwatchGradient::RADIAL) {
    gradient.m_geometry = RadialGradient();
  } else if(swatch.m_gradient_kind == SwatchGradient::ANGULAR) {
    gradient.m_geometry = AngularGradient();
  } else {
    gradient.m_geometry = LinearGradient(Point(0.5, 0), Point(0.5, 1));
  }
  gradient.m_stops = swatch.m_gradient;
  return gradient;
}

SwatchGradient Rellu::get_swatch_gradient(const GradientGeometry& geometry) {
  if(std::holds_alternative<RadialGradient>(geometry)) {
    return SwatchGradient::RADIAL;
  } else if(std::holds_alternative<AngularGradient>(geometry)) {
    return SwatchGradient::ANGULAR;
  }
  return SwatchGradient::LINEAR;
}

CharacterStyle Rellu::make_character_style(const Text& text) {
  auto style = CharacterStyle();
  style.m_style = get_style(text, TextRange(0, 0));
  style.m_line_height = text.m_paragraph_style.m_line_height;
  style.m_paragraph_spacing = text.m_paragraph_style.m_paragraph_spacing;
  return style;
}

const ColorSwatch* Rellu::find_swatch(
    const Resources& resources, const Fill& fill) {
  auto& swatches = resources.m_swatches;
  if(auto solid = std::get_if<SolidFill>(&fill)) {
    if(!solid->m_swatch.is_nil()) {
      for(auto& swatch : swatches) {
        if(swatch.m_id == solid->m_swatch) {
          return &swatch;
        }
      }
    }
    for(auto& swatch : swatches) {
      if(swatch.m_gradient.empty() && swatch.m_color == solid->m_color) {
        return &swatch;
      }
    }
  } else if(auto gradient = std::get_if<GradientFill>(&fill)) {
    for(auto& swatch : swatches) {
      if(!swatch.m_gradient.empty() &&
          swatch.m_gradient == gradient->m_stops &&
          swatch.m_gradient_kind ==
            get_swatch_gradient(gradient->m_geometry)) {
        return &swatch;
      }
    }
  }
  return nullptr;
}

const CharacterStyle* Rellu::find_character_style(
    const Resources& resources, const Text& text) {
  auto& styles = resources.m_character_styles;
  if(!text.m_runs.empty() && !text.m_runs.front().m_character_style.is_nil()) {
    for(auto& style : styles) {
      if(style.m_id == text.m_runs.front().m_character_style) {
        return &style;
      }
    }
  }
  for(auto& style : styles) {
    if(is_same_style(style, text)) {
      return &style;
    }
  }
  return nullptr;
}

std::vector<SwatchId> Rellu::find_used_swatches(
    const Document& document, const std::vector<NodeId>& nodes) {
  auto leaves = std::vector<const Node*>();
  collect_styled(document, nodes, leaves);
  auto& resources = document.get_resources();
  auto swatches = std::vector<SwatchId>();
  auto add = [&] (const Fill& fill) {
    if(auto swatch = find_swatch(resources, fill);
        swatch && !std::ranges::contains(swatches, swatch->m_id)) {
      swatches.push_back(swatch->m_id);
    }
  };
  for(auto leaf : leaves) {
    if(auto artboard = leaf->get_artboard()) {
      add(artboard->m_background);
    }
    auto style = leaf->get_shape() ? &leaf->get_shape()->m_style :
      leaf->get_text() ? &leaf->get_text()->m_style : nullptr;
    if(!style) {
      continue;
    }
    add(style->m_fill);
    if(style->m_stroke && style->m_stroke->m_is_enabled) {
      add(SolidFill(style->m_stroke->m_color));
    }
  }
  return swatches;
}

std::vector<CharacterStyleId> Rellu::find_used_character_styles(
    const Document& document, const std::vector<NodeId>& nodes) {
  auto leaves = std::vector<const Node*>();
  collect_styled(document, nodes, leaves);
  auto& resources = document.get_resources();
  auto styles = std::vector<CharacterStyleId>();
  for(auto leaf : leaves) {
    if(auto text = leaf->get_text()) {
      if(auto style = find_character_style(resources, *text);
          style && !std::ranges::contains(styles, style->m_id)) {
        styles.push_back(style->m_id);
      }
    }
  }
  return styles;
}
