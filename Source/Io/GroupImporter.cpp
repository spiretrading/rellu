#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>
#include "Rellu/Io/XdImporters.hpp"
#include "Rellu/Io/XdValues.hpp"

using namespace Qt::StringLiterals;
using namespace Rellu;

namespace {
  Group* get_group(XdNode& node) {
    if(!node.m_payload) {
      return nullptr;
    }
    return std::get_if<Group>(&*node.m_payload);
  }

  struct ReferencedMasks {
    std::vector<NodeId> m_groups;

    ReferencedMasks fork() const {
      return ReferencedMasks();
    }

    void merge(ReferencedMasks fork) {
      m_groups.insert(
        m_groups.end(), fork.m_groups.begin(), fork.m_groups.end());
    }
  };

  using LayerSources = std::unordered_map<NodeId, const Node*>;

  NodeId derive_id(const NodeId& owner, const NodeId& source) {
    auto bytes = owner.get_bytes();
    auto& source_bytes = source.get_bytes();
    for(auto i = std::size_t(0); i != bytes.size(); ++i) {
      bytes[i] = static_cast<std::uint8_t>(31 * bytes[i] + source_bytes[i]);
    }
    return NodeId(bytes);
  }

  bool resolve_layer(const LayerSources& sources, const Document& document,
      const NodeId& source, const NodeId& id, const NodeId& parent, int depth,
      std::vector<Node>& nodes) {
    auto find = [&] (const NodeId& id) {
      auto entry = sources.find(id);
      return entry == sources.end() ? document.find(id) : entry->second;
    };
    auto node = find(source);
    auto holder = static_cast<const Node*>(nullptr);
    auto transform = std::optional<Matrix>();
    while(node && depth < 64 && node->get_reference()) {
      auto& reference = *node->get_reference();
      if(!transform) {
        transform = reference.m_transform;
      }
      if(!holder && reference.m_has_children) {
        holder = node;
      }
      node = find(reference.m_source);
      ++depth;
    }
    if(!node || depth >= 64 ||
        node->get_group() && node->get_group()->m_component_instance) {
      return false;
    }
    if(!holder) {
      holder = node;
    }
    auto resolved = *node;
    resolved.m_header.m_id = id;
    resolved.m_header.m_opaque = OpaqueData();
    if(transform) {
      resolved.m_header.m_transform = *transform;
    }
    resolved.m_parent = parent;
    resolved.m_children.clear();
    auto spacing = std::map<NodeId, double>();
    auto group = std::get_if<Group>(&resolved.m_payload);
    for(auto& child : holder->m_children) {
      auto child_id = holder->get_id() == id ? child : derive_id(id, child);
      resolved.m_children.push_back(child_id);
      if(group && group->m_stack) {
        if(auto entry = group->m_stack->m_spacing.find(child);
            entry != group->m_stack->m_spacing.end()) {
          spacing.emplace(child_id, entry->second);
        }
      }
    }
    if(group && group->m_stack) {
      group->m_stack->m_spacing = std::move(spacing);
    }
    auto children = resolved.m_children;
    nodes.push_back(std::move(resolved));
    for(auto i = std::size_t(0); i != children.size(); ++i) {
      if(!resolve_layer(sources, document, holder->m_children[i], children[i],
          id, depth + 1, nodes)) {
        return false;
      }
    }
    return true;
  }

  bool has_references(const MaskLayers& layers) {
    return std::ranges::any_of(layers.get_nodes(), [] (const auto& node) {
      return node.get_reference() != nullptr;
    });
  }

  void resolve_masks(XdImport& import) {
    auto masks = import.get_states().find<ReferencedMasks>();
    if(!masks || masks->m_groups.empty()) {
      return;
    }
    auto& document = import.get_document();
    auto sources = LayerSources();
    document.get_nodes().for_each([&] (const Node& node) {
      if(auto group = node.get_group(); group && group->m_mask) {
        for(auto& shape : group->m_mask->m_shapes) {
          for(auto& layer : shape.m_layers.get_nodes()) {
            sources.emplace(layer.get_id(), &layer);
          }
        }
      }
    });
    auto resolved = std::vector<std::pair<NodeId, Group>>();
    for(auto& id : masks->m_groups) {
      auto node = document.find(id);
      if(!node || !node->get_group() || !node->get_group()->m_mask) {
        continue;
      }
      auto group = *node->get_group();
      for(auto& shape : group.m_mask->m_shapes) {
        if(!has_references(shape.m_layers)) {
          continue;
        }
        auto nodes = std::vector<Node>();
        for(auto& layer : shape.m_layers.get_nodes()) {
          if(layer.m_parent.is_nil() && !resolve_layer(sources, document,
              layer.get_id(), layer.get_id(), NodeId(), 0, nodes)) {
            import.warn("Unresolved mask layer");
            nodes.clear();
            break;
          }
        }
        shape.m_layers = MaskLayers(std::move(nodes));
      }
      resolved.emplace_back(id, std::move(group));
    }
    for(auto& entry : resolved) {
      import.replace_payload(entry.first, std::move(entry.second));
    }
  }

  std::optional<MaskShape> read_mask_shape(XdObject& json, XdImport& import) {
    if(json.get_json().value("type"_L1).toString() != "shape"_L1) {
      return std::nullopt;
    }
    auto shape_json = json.get_object("shape"_L1);
    if(!shape_json) {
      return std::nullopt;
    }
    auto geometry = read_geometry(*shape_json, import);
    if(!geometry) {
      return std::nullopt;
    }
    auto shape = MaskShape();
    shape.m_geometry = std::move(*geometry);
    if(auto transform = json.get_object("transform"_L1)) {
      if(auto matrix = read_matrix(*transform)) {
        shape.m_transform = *matrix;
      }
    }
    if(std::holds_alternative<CompoundShape>(shape.m_geometry)) {
      if(auto children = shape_json->get_array("children"_L1)) {
        shape.m_layers = import.import_layers(children->get_json());
      }
    }
    auto& object = json.get_json();
    if(auto id = object.value("id"_L1).toString(); !id.isEmpty()) {
      shape.m_id = to_node_id(id);
    }
    shape.m_name = object.value("name"_L1).toString().toStdString();
    shape.m_has_custom_name = object.value("meta"_L1).toObject().value(
      "ux"_L1).toObject().value("hasCustomName"_L1).toBool();
    if(auto ux = get_ux(json)) {
      shape.m_constraints = read_constraints(*ux);
      shape.m_aspect_lock = read_aspect_lock(*ux);
      ux->consume_all();
    }
    if(auto style = json.get_object("style"_L1)) {
      read_style(*style, shape.m_style.emplace(), import);
      style->consume_all();
    }
    json.consume("type"_L1);
    json.ignore({"id"_L1, "name"_L1, "meta"_L1, "visualBounds"_L1});
    return shape;
  }

  std::optional<ScrollGroup> read_scroll_group(const QJsonObject& ux) {
    auto type = ux.value("scrollingType"_L1).toString();
    auto scroll = ScrollGroup();
    if(type == "horizontal"_L1) {
      scroll.m_direction = ScrollDirection::HORIZONTAL;
    } else if(type == "vertical"_L1) {
      scroll.m_direction = ScrollDirection::VERTICAL;
    } else if(type == "panning"_L1) {
      scroll.m_direction = ScrollDirection::PANNING;
    } else {
      return std::nullopt;
    }
    scroll.m_viewport = Size(ux.value("viewportWidth"_L1).toDouble(),
      ux.value("viewportHeight"_L1).toDouble());
    scroll.m_offset = Point(ux.value("offsetX"_L1).toDouble(),
      ux.value("offsetY"_L1).toDouble());
    return scroll;
  }

  std::optional<ScrollGroup> find_scroll_group(
      XdImport& import, const NodeId& id) {
    auto node = import.find_node(id);
    for(auto depth = 0; node && node->get_reference() && depth != 64;
        ++depth) {
      node = import.find_node(node->get_reference()->m_source);
    }
    if(!node || !node->get_group() || !node->get_group()->m_scroll_group) {
      return std::nullopt;
    }
    return *node->get_group()->m_scroll_group;
  }

  Margins read_margins(XdObject& margins) {
    return Margins(margins.get_number("top"_L1, 0),
      margins.get_number("right"_L1, 0), margins.get_number("bottom"_L1, 0),
      margins.get_number("left"_L1, 0));
  }

  std::map<NodeId, double> read_spacing(const XdArray* children) {
    auto spacing = std::map<NodeId, double>();
    if(!children) {
      return spacing;
    }
    for(auto child : children->get_json()) {
      auto json = child.toObject();
      auto ux = json.value("meta"_L1).toObject().value("ux"_L1).toObject();
      auto margin = ux.value("contentStackMarginAfter"_L1);
      if(!margin.isDouble()) {
        continue;
      }
      auto id = json.value("id"_L1);
      if(!id.isString()) {
        id = json.value("guid"_L1);
      }
      spacing.emplace(to_node_id(id.toString()), margin.toDouble());
    }
    return spacing;
  }
}

void Rellu::add_group_importer(XdImporter& importer) {
  importer.set_node_importer("group"_L1, [] (XdNode& node) {
    if(auto group = node.m_json->get_object("group"_L1)) {
      node.m_children = group->get_array("children"_L1);
    }
    node.m_payload = Group();
  });
}

void Rellu::add_mask_importer(XdImporter& importer) {
  importer.add_property_importer([] (XdNode& node) {
    auto group = get_group(node);
    if(!group) {
      return;
    }
    auto ux = get_ux(*node.m_json);
    if(!ux) {
      return;
    }
    auto clip = ux->get_object("clipPathResources"_L1);
    if(!clip) {
      return;
    }
    auto& import = *node.m_import;
    if(clip->get_json().value("type"_L1).toString() == "clipPath"_L1) {
      clip->consume("type"_L1);
    }
    auto mask = Mask();
    if(auto children = clip->get_array("children"_L1)) {
      for(auto child : children->get_json()) {
        if(!child.isObject()) {
          continue;
        }
        auto json = import.make_node_json(child.toObject());
        if(auto shape = read_mask_shape(*json, import)) {
          mask.m_shapes.push_back(std::move(*shape));
        } else {
          import.warn("Unsupported mask shape");
        }
      }
    }
    if(std::ranges::any_of(mask.m_shapes, [] (const auto& shape) {
        return has_references(shape.m_layers);
      })) {
      import.get_states().get<ReferencedMasks>().m_groups.push_back(
        node.m_header.m_id);
    }
    group->m_mask = std::move(mask);
  });
  importer.add_document_importer(XdPhase::LINKS, resolve_masks);
}

void Rellu::add_repeat_grid_importer(XdImporter& importer) {
  importer.add_property_importer([] (XdNode& node) {
    auto group = get_group(node);
    if(!group) {
      return;
    }
    auto ux = get_ux(*node.m_json);
    if(!ux) {
      return;
    }
    auto json = ux->get_object("repeatGrid"_L1);
    if(!json) {
      return;
    }
    auto grid = RepeatGrid();
    grid.m_cell_size = Size(json->get_number("cellWidth"_L1, 0),
      json->get_number("cellHeight"_L1, 0));
    grid.m_column_spacing = json->get_number("paddingX"_L1, 0);
    grid.m_row_spacing = json->get_number("paddingY"_L1, 0);
    grid.m_column_count = static_cast<int>(json->get_number("columns"_L1, 1));
    grid.m_row_count = static_cast<int>(json->get_number("rows"_L1, 1));
    grid.m_size =
      Size(json->get_number("width"_L1, 0), json->get_number("height"_L1, 0));
    group->m_repeat_grid = grid;
  });
  importer.add_property_importer([] (XdNode& node) {
    auto text = node.m_payload ?
      std::get_if<Box<Text>>(&*node.m_payload) : nullptr;
    if(!text) {
      return;
    }
    auto ux = get_ux(*node.m_json);
    if(!ux) {
      return;
    }
    auto list = ux->get_array("repeatOverrides"_L1);
    if(!list) {
      return;
    }
    auto data = std::vector<std::u16string>();
    for(auto i = std::size_t(0); i != list->get_size(); ++i) {
      auto entry = list->get_object(i);
      if(!entry || entry->get_json().value("overrideType"_L1).toString() !=
          "text"_L1) {
        return;
      }
      auto value = entry->get_string("data"_L1);
      if(!value) {
        return;
      }
      entry->consume("overrideType"_L1);
      entry->ignore({"type"_L1});
      data.push_back(value->toStdU16String());
    }
    text->edit().m_repeat_data = std::move(data);
  });
  importer.add_property_importer([] (XdNode& node) {
    auto shape = node.m_payload ?
      std::get_if<Box<Shape>>(&*node.m_payload) : nullptr;
    if(!shape) {
      return;
    }
    auto ux = get_ux(*node.m_json);
    if(!ux) {
      return;
    }
    auto list = ux->get_array("repeatOverrides"_L1);
    if(!list) {
      return;
    }
    auto fills = std::vector<Fill>();
    for(auto i = std::size_t(0); i != list->get_size(); ++i) {
      auto entry = list->get_object(i);
      if(!entry || entry->get_json().value("overrideType"_L1).toString() !=
          "image"_L1) {
        return;
      }
      auto data = entry->get_object("data"_L1);
      if(!data) {
        return;
      }
      auto fill = read_fill(*data, *node.m_import);
      if(!fill) {
        return;
      }
      entry->consume("overrideType"_L1);
      entry->ignore({"type"_L1});
      fills.push_back(std::move(*fill));
    }
    shape->edit().m_repeat_fills = std::move(fills);
  });
}

void Rellu::add_scroll_group_importer(XdImporter& importer) {
  importer.add_property_importer([] (XdNode& node) {
    if(!node.m_payload) {
      return;
    }
    auto group = std::get_if<Group>(&*node.m_payload);
    auto reference = std::get_if<Reference>(&*node.m_payload);
    if(!group && !reference) {
      return;
    }
    auto ux = get_ux(*node.m_json);
    if(!ux) {
      return;
    }
    auto scroll = read_scroll_group(ux->get_json());
    if(!scroll) {
      return;
    }
    if(group) {
      group->m_scroll_group = *scroll;
    } else if(find_scroll_group(*node.m_import, reference->m_source) !=
        scroll) {
      return;
    }
    ux->ignore({"scrollingType"_L1, "viewportWidth"_L1, "viewportHeight"_L1,
      "offsetX"_L1, "offsetY"_L1});
  });
}

void Rellu::add_layout_importer(XdImporter& importer) {
  importer.add_property_importer([] (XdNode& node) {
    auto ux = get_ux(*node.m_json);
    if(!ux) {
      return;
    }
    if(auto margin = ux->get_json().value("contentStackMarginAfter"_L1);
        margin.isDouble()) {
      auto parent_type = QString();
      if(node.m_parent) {
        if(auto parent_ux = get_ux(*node.m_parent->m_json)) {
          parent_type = parent_ux->get_json().value(
            "contentStackType"_L1).toString();
        }
      }
      if(parent_type != "horizontal"_L1 && parent_type != "vertical"_L1) {
        node.m_header.m_stack_margin = margin.toDouble();
      }
      ux->consume("contentStackMarginAfter"_L1);
    }
    auto group = get_group(node);
    if(!group) {
      return;
    }
    auto& json = ux->get_json();
    auto type = json.value("contentStackType"_L1).toString();
    auto padding_json = ux->get_object("contentPadding"_L1);
    auto has_background = ux->get_bool("hasContentBackground"_L1, false);
    auto is_content_aware = ux->get_bool("isContentAware"_L1, false);
    if(type == "horizontal"_L1 || type == "vertical"_L1) {
      ux->consume("contentStackType"_L1);
      auto stack = Stack();
      if(type == "horizontal"_L1) {
        stack.m_orientation = Orientation::HORIZONTAL;
      }
      stack.m_spacing = read_spacing(node.m_children);
      if(padding_json) {
        stack.m_padding = read_margins(*padding_json);
      }
      stack.m_has_background = has_background;
      group->m_stack = std::move(stack);
    } else if(padding_json || is_content_aware) {
      group->m_padding = Padding(padding_json ? read_margins(*padding_json) :
        Margins(), is_content_aware, has_background);
    }
  });
}
