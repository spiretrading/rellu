#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <numbers>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Commands/AlignCommands.hpp"
#include "Rellu/Commands/AssetCommands.hpp"
#include "Rellu/Commands/CommandRegistry.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CompositeCommand.hpp"
#include "Rellu/Commands/CreationCommands.hpp"
#include "Rellu/Commands/HeaderCommands.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/Layouts.hpp"
#include "Rellu/Commands/PathCommands.hpp"
#include "Rellu/Commands/PropertyCommands.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/ScrollGroupCommands.hpp"
#include "Rellu/Commands/StackCommands.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Commands/StyleCommands.hpp"
#include "Rellu/Commands/TextCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Model/ReferenceResolution.hpp"
#include "Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  struct Parts {
    NodeId m_artboard;
    NodeId m_group;
    NodeId m_rectangle;
    NodeId m_label;
  };

  Parts build_parts(Document& document) {
    auto parts = Parts();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(0, 0, 400, 300);
    parts.m_artboard =
      transaction.append(NodeId(), make_header("Artboard"), artboard);
    parts.m_group = transaction.append(parts.m_artboard,
      make_header("Button", make_translation(20, 20)), Group());
    parts.m_rectangle = transaction.append(parts.m_group,
      make_header("Background"), make_rectangle_shape(80, 30));
    parts.m_label = transaction.append(parts.m_group,
      make_header("Label", make_translation(10, 5)), make_text(u"OK"));
    transaction.commit();
    document.clear_history();
    return parts;
  }

  const ComponentInstance& get_role(const Document& document,
      const NodeId& id) {
    return *get_instance_role(document.get(id));
  }

  ComponentId make_component(History& history, NodeId& group) {
    auto command = history.execute(
      std::make_unique<MakeComponentCommand>(std::vector{group}));
    auto& made = static_cast<const MakeComponentCommand&>(*command);
    group = made.get_main();
    return made.get_component();
  }

  NodeId add_instance(History& history, const ComponentId& component,
      const NodeId& parent, double x, double y) {
    auto command = history.execute(std::make_unique<InsertInstanceCommand>(
      component, parent, make_translation(x, y)));
    return static_cast<const InsertInstanceCommand*>(command)->get_instance();
  }

  struct Nest {
    ComponentId m_inner;
    StateId m_hover;
    StateId m_pressed;
    NodeId m_main;
    NodeId m_master;
    NodeId m_copy;
    NodeId m_other;
  };

  Nest build_nest(Document& document, History& history, int depth) {
    auto nest = Nest();
    auto artboard = NodeId();
    auto group = NodeId();
    {
      auto artboard_payload = Artboard();
      artboard_payload.m_frame = Rect(0, 0, 800, 600);
      auto transaction = Transaction(document);
      artboard =
        transaction.append(NodeId(), make_header("Artboard"), artboard_payload);
      group = transaction.append(
        artboard, make_header("Inner", make_translation(10, 10)), Group());
      transaction.append(group, make_header("Fill"),
        make_rectangle_shape(20, 10));
      transaction.commit();
    }
    nest.m_inner = make_component(history, group);
    auto add_state = [&] (std::string name, StateKind kind) {
      auto command = history.execute(std::make_unique<AddStateCommand>(
        nest.m_inner, std::move(name), kind));
      return static_cast<const AddStateCommand&>(*command).get_state();
    };
    nest.m_hover = add_state("Hover", StateKind::HOVER);
    nest.m_pressed = add_state("Pressed", StateKind::NEW);
    auto component = nest.m_inner;
    for(auto level = 0; level != depth; ++level) {
      {
        auto transaction = Transaction(document);
        group = transaction.append(artboard, make_header("Level",
          make_translation(10, 100 + 100 * level)), Group());
        transaction.commit();
      }
      add_instance(history, component, group, 5, 5);
      component = make_component(history, group);
    }
    nest.m_main = group;
    nest.m_master =
      document.get_resources().m_components.at(component).m_master;
    nest.m_copy = add_instance(history, component, artboard, 400, 100);
    nest.m_other = add_instance(history, component, artboard, 400, 300);
    return nest;
  }

  NodeId find_nested(
      const Document& document, const NodeId& root, const ComponentId& id) {
    auto pending = std::vector{root};
    while(!pending.empty()) {
      auto current = pending.back();
      pending.pop_back();
      if(auto role = get_instance_role(document.get(current));
          role && role->m_component == id) {
        return current;
      }
      auto& children = document.get(current).m_children;
      pending.insert(pending.end(), children.begin(), children.end());
    }
    return NodeId();
  }

  struct PanelParts {
    NodeId m_artboard;
    NodeId m_panel;
    NodeId m_list;
    NodeId m_item;
  };

  PanelParts build_panel(Document& document) {
    auto parts = PanelParts();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(0, 0, 800, 300);
    parts.m_artboard =
      transaction.append(NodeId(), make_header("Artboard"), artboard);
    auto padded = Group();
    padded.m_padding = Padding();
    padded.m_padding->m_is_content_aware = true;
    padded.m_padding->m_has_background = true;
    parts.m_panel = transaction.append(parts.m_artboard,
      make_header("Panel", make_translation(20, 20)), padded);
    transaction.append(
      parts.m_panel, make_header("Backdrop"), make_rectangle_shape(102, 40));
    auto body = Group();
    body.m_stack = Stack(Orientation::VERTICAL);
    body.m_stack->m_has_background = true;
    body.m_stack->m_padding = Margins(6, 6, 6, 6);
    auto content =
      transaction.append(parts.m_panel, make_header("Body"), body);
    transaction.append(
      content, make_header("Surface"), make_rectangle_shape(102, 40));
    auto bar = Group();
    bar.m_stack = Stack(Orientation::HORIZONTAL);
    parts.m_list = transaction.append(
      content, make_header("Bar", make_translation(6, 6)), bar);
    transaction.append(parts.m_list,
      make_header("Item", make_translation(65, 0)),
      make_rectangle_shape(25, 28));
    parts.m_item = transaction.append(parts.m_list,
      make_header("Item", make_translation(30, 0)),
      make_rectangle_shape(30, 28));
    auto first = transaction.append(
      parts.m_list, make_header("Item"), make_rectangle_shape(25, 28));
    bar.m_stack->m_spacing = {{first, 5}, {parts.m_item, 5}};
    transaction.replace_payload(parts.m_list, bar);
    transaction.commit();
    document.clear_history();
    return parts;
  }

  NodeId find_copy(const Document& document, const NodeId& instance,
      const NodeId& source) {
    for(auto& entry : get_role(document, instance).m_sync_map) {
      if(entry.second == source) {
        return entry.first;
      }
    }
    return NodeId();
  }

  NodeId get_master_node(const Document& document, const NodeId& main,
      const NodeId& id) {
    return get_role(document, main).m_sync_map.at(id);
  }

  const Node& resolve_node(const Document& document, const NodeId& id) {
    if(auto resolution = resolve_reference(document.get_nodes(), id)) {
      return document.get(resolution->m_source);
    }
    return document.get(id);
  }

  std::multiset<std::pair<std::string, std::vector<std::string>>>
      get_named_overrides(const Document& document, const NodeId& id) {
    auto overrides =
      std::multiset<std::pair<std::string, std::vector<std::string>>>();
    for(auto& [layer, names] :
        get_role(document, id).m_overrides.m_properties) {
      overrides.emplace(
        resolve_node(document, layer).m_header.m_name, names);
    }
    return overrides;
  }

  Color get_fill(const Document& document, const NodeId& id) {
    auto& fill = resolve_node(document, id).get_shape()->m_style.m_fill;
    return std::get<SolidFill>(fill).m_color;
  }

  const Command* edit(History& history, const NodeId& id,
      std::unique_ptr<Command> command) {
    return history.execute(make_instance_edit(
      history.get_document(), std::vector{id}, std::move(command)));
  }

  void require_alike(
      const Document& document, const NodeId& main, const NodeId& copy) {
    auto& source = document.get(main);
    auto& target = document.get(copy);
    REQUIRE(get_transform(document, main) == get_transform(document, copy));
    auto source_group = source.get_group();
    auto target_group = target.get_group();
    REQUIRE(static_cast<bool>(source_group) ==
      static_cast<bool>(target_group));
    if(source_group && source_group->m_stack) {
      REQUIRE(target_group->m_stack);
      REQUIRE(source_group->m_stack->m_has_background ==
        target_group->m_stack->m_has_background);
      REQUIRE(source_group->m_stack->m_padding ==
        target_group->m_stack->m_padding);
    }
    REQUIRE(source.m_children.size() == target.m_children.size());
    for(auto i = std::size_t(0); i != source.m_children.size(); ++i) {
      require_alike(document, source.m_children[i], target.m_children[i]);
    }
  }

  std::unique_ptr<Command> make_fill(const NodeId& id, const Color& color) {
    return std::make_unique<SetFillCommand>(
      std::vector{id}, Fill(SolidFill(color)));
  }

  std::vector<std::string> get_overridden(const Document& document,
      const NodeId& instance, const NodeId& id) {
    auto& properties = get_role(document, instance).m_overrides.m_properties;
    if(auto entry = properties.find(id); entry != properties.end()) {
      return entry->second;
    }
    return std::vector<std::string>();
  }

  NodeId find_scope(const Document& document, const NodeId& id) {
    auto scope = find_instance(document, document.get(id).m_parent);
    if(!scope.is_nil()) {
      return scope;
    }
    scope = id;
    while(!document.get(scope).m_parent.is_nil()) {
      scope = document.get(scope).m_parent;
    }
    return scope;
  }

  void refer(Document& document, const NodeId& id) {
    auto parent = document.get(id).m_parent;
    auto index = get_index(document, id);
    auto header = NodeHeader();
    header.m_id = id;
    auto reference = Reference(
      get_role(document, find_scope(document, id)).m_sync_map.at(id));
    auto transaction = Transaction(document);
    transaction.remove(id);
    transaction.insert(parent, index, std::move(header), reference);
    transaction.commit();
  }

  void refer_with_layers(Document& document, const NodeId& id) {
    if(auto reference = document.get(id).get_reference();
        reference && reference->m_has_children) {
      return;
    }
    auto parent = document.get(id).m_parent;
    auto index = get_index(document, id);
    auto children = document.get(id).m_children;
    auto& stack = document.get(id).get_group()->m_stack;
    auto spacing = stack ? stack->m_spacing : std::map<NodeId, double>();
    auto header = NodeHeader();
    header.m_id = id;
    auto reference = Reference(
      get_role(document, find_scope(document, id)).m_sync_map.at(id));
    reference.m_has_children = true;
    auto transaction = Transaction(document);
    for(auto& child : children) {
      transaction.move(child, parent, 0);
    }
    transaction.remove(id);
    transaction.insert(
      parent, get_index(document, children.front()), header, reference);
    for(auto& child : children) {
      transaction.move(child, id, document.get(id).m_children.size());
      if(auto entry = spacing.find(child); entry != spacing.end()) {
        auto header = document.get(child).m_header;
        header.m_stack_margin = entry->second;
        transaction.replace_header(std::move(header));
      }
    }
    transaction.move(id, parent, index);
    transaction.commit();
  }

  void require_xd_form(const Document& document) {
    auto trees = std::vector<NodeId>();
    auto maps = std::map<NodeId, SyncMap>();
    for(auto& entry : document.get_resources().m_components) {
      trees.push_back(entry.second.m_master);
      for(auto& state : entry.second.m_states) {
        trees.push_back(state.m_tree);
        maps.emplace(state.m_tree, state.m_sync_map);
      }
    }
    document.get_nodes().for_each([&] (const auto& node) {
      if(auto role = get_instance_role(node)) {
        maps.emplace(node.get_id(), role->m_sync_map);
        for(auto& state : role->m_states) {
          maps.emplace(state.m_tree, state.m_sync_map);
        }
      }
    });
    auto masks = std::set<NodeId>();
    document.get_nodes().for_each([&] (const auto& node) {
      if(auto group = node.get_group(); group && group->m_mask) {
        for(auto& shape : group->m_mask->m_shapes) {
          masks.insert(shape.m_id);
        }
      }
    });
    for(auto& map : maps) {
      auto masters = std::set<NodeId>();
      for(auto& entry : map.second) {
        REQUIRE(masters.insert(entry.second).second);
        if(masks.contains(entry.first)) {
          continue;
        }
        REQUIRE(find_scope(document, entry.first) == map.first);
        REQUIRE(document.find(entry.second));
      }
    }
    document.get_nodes().for_each([&] (const auto& node) {
      auto reference = node.get_reference();
      if(!reference) {
        return;
      }
      auto root = node.get_id();
      while(!document.get(root).m_parent.is_nil()) {
        root = document.get(root).m_parent;
      }
      REQUIRE(std::find(trees.begin(), trees.end(), root) == trees.end());
      auto resolution =
        resolve_reference(document.get_nodes(), node.get_id());
      REQUIRE(resolution);
      auto& source = document.get(resolution->m_source);
      REQUIRE(!get_instance_role(source));
      REQUIRE(node.m_children.size() == source.m_children.size());
      REQUIRE(maps.at(find_scope(document, node.get_id())).at(
        node.get_id()) == reference->m_source);
    });
  }

  class MaterializeCommand : public Command {
    public:
      explicit MaterializeCommand(NodeId id)
        : m_id(id) {}

      std::string get_label() const override {
        return "Materialize";
      }

      void apply(
          const Document& document, Transaction& transaction) override {
        materialize_reference(document, transaction, m_id);
      }

    private:
      NodeId m_id;
  };

  class EditInteractionsCommand : public Command {
    public:
      explicit EditInteractionsCommand(std::function<void (Transaction&)> edit)
        : m_edit(std::move(edit)) {}

      std::string get_label() const override {
        return "Edit Interactions";
      }

      void apply(const Document&, Transaction& transaction) override {
        m_edit(transaction);
      }

    private:
      std::function<void (Transaction&)> m_edit;
  };

  class InsertReferencesCommand : public Command {
    public:
      InsertReferencesCommand(NodeId parent, NodeId source)
        : m_parent(parent),
          m_source(source) {}

      std::string get_label() const override {
        return "Insert References";
      }

      void apply(
          const Document& document, Transaction& transaction) override {
        if(document.get(m_parent).get_reference()) {
          materialize_reference(document, transaction, m_parent);
        }
        auto group = transaction.append(
          m_parent, make_header("Pasted"), Group());
        auto header = NodeHeader();
        header.m_id = generate_node_id();
        transaction.append(group, std::move(header), Reference(m_source));
      }

    private:
      NodeId m_parent;
      NodeId m_source;
  };

  NodeId build_row(Document& document) {
    auto parts = build_parts(document);
    auto transaction = Transaction(document);
    auto row = transaction.append(parts.m_artboard,
      make_header("Row", make_translation(20, 100)), Group());
    transaction.append(
      row, make_header("Plate"), make_rectangle_shape(400, 90));
    auto cell = transaction.append(row, make_header("Cell"), Group());
    transaction.append(cell, make_header("Dot"), make_rectangle_shape(8, 8));
    transaction.append(cell, make_header("Mark", make_translation(0, 20)),
      make_rectangle_shape(6, 4));
    transaction.append(cell, make_header("Label", make_translation(0, 40)),
      make_text(u"One"));
    transaction.commit();
    document.clear_history();
    return row;
  }

  struct GridCopy {
    Document m_document;
    NodeId m_main;
    History m_history;
    NodeId m_copy;
    ComponentId m_component;

    explicit GridCopy(bool is_nested, std::size_t layer = 0)
        : m_main(build_row(m_document)),
          m_history(m_document) {
      auto cell = m_document.get(m_main).m_children.back();
      if(is_nested) {
        repeat(m_document.get(cell).m_children[layer],
          layer == 0 ? Size(40, 8) : Size(90, 20));
      }
      repeat(cell, Size(350, 80));
      m_component = make_component(m_history, m_main);
      auto artboard = m_document.get(m_main).m_parent;
      m_copy = add_instance(m_history, m_component, artboard, 20, 300);
    }

    void repeat(const NodeId& id, Size size) {
      auto& made = dynamic_cast<const RepeatGridCommand&>(*m_history.execute(
        std::make_unique<RepeatGridCommand>(std::vector{id})));
      m_history.execute(
        std::make_unique<ResizeRepeatGridCommand>(made.get_grid(), size));
    }

    void collect(const NodeId& id, std::vector<NodeId>& leaves) const {
      auto& children = m_document.get(id).m_children;
      if(children.empty()) {
        leaves.push_back(id);
      }
      for(auto& child : children) {
        collect(child, leaves);
      }
    }

    std::vector<NodeId> get_layers(
        const NodeId& root, std::size_t index) const {
      auto layers = std::vector<NodeId>();
      auto grid = m_document.get(root).m_children.back();
      for(auto& cell : m_document.get(grid).m_children) {
        collect(m_document.get(cell).m_children[index], layers);
      }
      REQUIRE(layers.size() >= 3);
      return layers;
    }
  };

  struct FramedCopy {
    Document m_document;
    int m_depth;
    NodeId m_bar;
    History m_history;
    NodeId m_copy;

    FramedCopy(Group payload, const std::vector<Rect>& dots, int depth)
        : m_depth(depth),
          m_bar(build(std::move(payload), dots)),
          m_history(m_document) {
      auto component = make_component(m_history, m_bar);
      m_copy = add_instance(m_history, component,
        m_document.get(m_bar).m_parent, 20, 300);
      auto transaction = Transaction(m_document);
      auto place = [&] (const NodeId& id, double x, double y) {
        materialize_reference(m_document, transaction, id);
        auto header = m_document.get(id).m_header;
        header.m_transform = make_translation(x, y);
        transaction.replace_header(header);
      };
      auto core = m_document.get(m_copy).m_children.front();
      place(core, 0, 0);
      place(get_plate(m_copy), 0, 0);
      place(get_tag(m_copy), 6, 6);
      auto badge = m_document.get(core).m_children.back();
      place(badge, 6, 0);
      if(m_depth == 2) {
        place(m_document.get(badge).m_children.front(), -30, 0);
      }
      for(auto i = std::size_t(0); i != dots.size(); ++i) {
        place(get_dots(m_copy)[i],
          dots[i].m_x - (m_depth == 2 ? -24 : 6), dots[i].m_y);
      }
      transaction.commit();
      m_document.clear_history();
      for(auto& root : {m_bar, m_copy}) {
        require_near(get_bounds(root, get_plate(root)), Rect(0, 0, 52, 30));
        require_near(get_bounds(root, get_tag(root)), Rect(6, 6, 40, 18));
        for(auto i = std::size_t(0); i != dots.size(); ++i) {
          require_near(get_bounds(root, get_dots(root)[i]), dots[i]);
        }
      }
    }

    NodeId build(Group payload, const std::vector<Rect>& dots) {
      auto parts = build_parts(m_document);
      auto transaction = Transaction(m_document);
      auto bar = transaction.append(parts.m_artboard,
        make_header("Bar", make_translation(20, 100)), Group());
      auto padded = Group();
      padded.m_padding = Padding(Margins(6, 6, 6, 6), true, true);
      auto core = transaction.append(
        bar, make_header("Core", make_translation(-12, 0)), padded);
      transaction.append(core, make_header("Plate", make_translation(12, 0)),
        make_rectangle_shape(52, 30));
      transaction.append(core, make_header("Tag", make_translation(18, 6)),
        make_rectangle_shape(40, 18));
      auto header = make_header("Badge", make_translation(-282, 0));
      auto badge = transaction.append(
        core, header, m_depth == 2 ? Group() : payload);
      if(m_depth == 2) {
        badge = transaction.append(
          badge, make_header("Inner", make_translation(-50, 0)), payload);
      }
      for(auto& dot : dots) {
        auto id = transaction.append(badge, make_header("Dot",
          make_translation(dot.m_x + (m_depth == 2 ? 344 : 294), dot.m_y)),
          make_rectangle_shape(dot.m_width, dot.m_height));
        if(payload.m_stack && &dot != &dots.front()) {
          payload.m_stack->m_spacing.emplace(id, 4);
        }
      }
      transaction.replace_payload(badge, payload);
      transaction.commit();
      m_document.clear_history();
      return bar;
    }

    NodeId get_plate(const NodeId& root) const {
      auto& core = m_document.get(root).m_children.front();
      return m_document.get(core).m_children[0];
    }

    NodeId get_tag(const NodeId& root) const {
      auto& core = m_document.get(root).m_children.front();
      return m_document.get(core).m_children[1];
    }

    std::vector<NodeId> get_dots(const NodeId& root) const {
      auto& core = m_document.get(root).m_children.front();
      auto badge = m_document.get(core).m_children.back();
      if(m_depth == 2) {
        badge = m_document.get(badge).m_children.front();
      }
      return m_document.get(badge).m_children;
    }

    Rect get_bounds(const NodeId& root, const NodeId& id) const {
      auto frame = get_world_transform(m_document, root);
      auto bounds = *get_world_bounds(m_document, id);
      return Rect(bounds.m_x - frame.m_tx, bounds.m_y - frame.m_ty,
        bounds.m_width, bounds.m_height);
    }

    void require_followed() {
      auto collect = [&] (const NodeId& root) {
        auto bounds = std::vector{get_bounds(root, get_plate(root)),
          get_bounds(root, get_tag(root))};
        for(auto& dot : get_dots(root)) {
          bounds.push_back(get_bounds(root, dot));
        }
        return bounds;
      };
      auto before = std::vector{collect(m_bar), collect(m_copy)};
      auto require_shift = [&] (double shift) {
        for(auto i = std::size_t(0); i != before.size(); ++i) {
          CAPTURE(i);
          auto expected = before[i];
          expected[1].m_x += shift;
          auto content = expected[1];
          auto& root = i == 0 ? m_bar : m_copy;
          for(auto& dot : get_dots(root)) {
            if(resolve_node(m_document, dot).m_header.m_is_visible) {
              content = unite(content, get_bounds(root, dot));
            }
          }
          expected[0] = inflate(content, 6);
          auto bounds = collect(root);
          REQUIRE(bounds.size() == expected.size());
          for(auto j = std::size_t(0); j != bounds.size(); ++j) {
            CAPTURE(j);
            require_near(bounds[j], expected[j]);
          }
        }
        require_xd_form(m_document);
      };
      auto tag = get_tag(m_bar);
      for(auto shift : {5, 10}) {
        m_history.execute(std::make_unique<TranslateCommand>(
          std::vector{tag}, Point(5, 0)));
        require_shift(shift);
      }
      for(auto shift : {5, 0}) {
        REQUIRE(m_history.undo());
        require_shift(shift);
      }
      for(auto shift : {5, 10}) {
        REQUIRE(m_history.redo());
        require_shift(shift);
      }
    }
  };

  struct OwnChange {
    std::size_t m_layer;
    std::function<void (GridCopy&, const NodeId&, bool)> m_apply;
    std::function<bool (const Document&, const NodeId&)> m_is_own;
  };

  struct MainGridCopy : GridCopy {
    NodeId m_edited;
    NodeId m_master;
    NodeId m_outer;

    explicit MainGridCopy(int depth)
        : GridCopy(false),
          m_edited(m_copy) {
      auto artboard = m_document.get(m_main).m_parent;
      auto component = m_component;
      for(auto level = 0; level != depth; ++level) {
        auto transaction = Transaction(m_document);
        auto main = transaction.append(artboard,
          make_header("Room", make_translation(20, 600 + 300 * level)),
          Group());
        transaction.append(
          main, make_header("Floor"), make_rectangle_shape(600, 200));
        transaction.commit();
        m_edited = add_instance(m_history, component, main, 10, 10);
        component = make_component(m_history, main);
        m_master =
          m_document.get_resources().m_components.at(component).m_master;
      }
      m_outer = add_instance(m_history, component, artboard, 700, 300);
    }

    std::vector<NodeId> get_roots() const {
      auto roots = std::vector({m_edited, m_outer});
      if(!m_master.is_nil()) {
        roots.push_back(m_master);
      }
      return roots;
    }

    NodeId get_row(NodeId root) const {
      while(resolve_node(m_document, root).m_header.m_name != "Row") {
        root = m_document.get(root).m_children.back();
      }
      return root;
    }

    std::vector<Node> get_nodes(
        const NodeId& root, std::size_t layer) const {
      auto nodes = std::vector<Node>();
      for(auto& id : get_layers(get_row(root), layer)) {
        nodes.push_back(resolve_node(m_document, id));
      }
      return nodes;
    }

    std::vector<bool> get_records(const NodeId& root, std::size_t layer,
        const std::string& property) const {
      auto row = get_row(root);
      auto records = std::vector<bool>();
      for(auto& id : get_layers(row, layer)) {
        records.push_back(std::ranges::contains(
          get_overridden(m_document, row, id), property));
      }
      return records;
    }
  };

  std::vector<ImageId> add_images(Document& document) {
    auto images = std::vector<ImageId>();
    auto transaction = Transaction(document);
    for(auto value : {1, 2, 3}) {
      auto image = ImageResource();
      image.m_id = generate_node_id();
      image.m_media_type = "image/png";
      image.m_data = Shared(std::vector<std::byte>{std::byte(value)});
      images.push_back(transaction.add_image(std::move(image)));
    }
    transaction.commit();
    return images;
  }

  struct CellChange {
    std::string m_property;
    std::size_t m_layer;
    std::function<void (GridCopy&, const NodeId&, bool)> m_apply;
    std::function<bool (const Node&, const Node&)> m_is_same;
  };

  std::vector<CellChange> make_cell_changes(
      const std::vector<ImageId>& images) {
    auto apply = [] (auto make) {
      return [=] (auto& grid, const auto& id, auto is_own) {
        edit(grid.m_history, id, make(grid.m_document, id, is_own));
      };
    };
    auto fill = [=] (const auto&, const auto& id, auto is_own) {
      auto image = ImageFill();
      image.m_image = images[is_own ? 1 : 2];
      image.m_size = Size(10, 10);
      return std::make_unique<SetFillCommand>(std::vector{id}, Fill(image));
    };
    auto has_same_fill = [] (const auto& left, const auto& right) {
      return left.get_shape()->m_style.m_fill ==
        right.get_shape()->m_style.m_fill;
    };
    auto changes = std::vector<CellChange>();
    changes.emplace_back("name", 2,
      apply([] (const auto&, const auto& id, auto is_own) {
        return std::make_unique<RenameCommand>(id, is_own ? "Own" : "New");
      }), [] (const auto& left, const auto& right) {
        return left.m_header.m_name == right.m_header.m_name;
      });
    changes.emplace_back("text", 2,
      apply([] (const auto& document, const auto& id, auto is_own) {
        auto text = *resolve_node(document, id).get_text();
        text.m_content = Shared<std::u16string>(is_own ? u"Own" : u"New");
        return std::make_unique<EditTextCommand>(id, text);
      }), [] (const auto& left, const auto& right) {
        return *left.get_text()->m_content == *right.get_text()->m_content;
      });
    changes.emplace_back("rangedStyles", 2,
      apply([] (const auto&, const auto& id, auto is_own) {
        auto style = TextStyleEdit();
        style.m_size = is_own ? 20 : 11;
        return std::make_unique<SetTextStyleCommand>(
          id, TextRange(0, 1), style);
      }), [] (const auto& left, const auto& right) {
        return left.get_text()->m_runs == right.get_text()->m_runs;
      });
    changes.emplace_back("textFrame", 2,
      apply([] (const auto&, const auto& id, auto is_own) {
        return std::make_unique<SetTextFrameCommand>(std::vector{id},
          is_own ? TextFrameKind::AUTO_HEIGHT : TextFrameKind::AUTO_WIDTH,
          estimate_text_bounds);
      }), [] (const auto& left, const auto& right) {
        return left.get_text()->m_frame == right.get_text()->m_frame;
      });
    changes.emplace_back("aspectLock", 0,
      apply([] (const auto&, const auto& id, auto) {
        return std::make_unique<SetAspectLockCommand>(std::vector{id}, true);
      }), [] (const auto& left, const auto& right) {
        return left.m_header.m_aspect_lock == right.m_header.m_aspect_lock;
      });
    changes.emplace_back("fill", 0, apply(fill), has_same_fill);
    changes.emplace_back("fill", 0,
      [=] (auto& grid, const auto& id, auto is_own) {
        apply(fill)(grid, id, is_own);
        if(is_own) {
          auto stroke = StrokeEdit();
          stroke.m_width = 3;
          edit(grid.m_history, id, std::make_unique<SetStrokeCommand>(
            std::vector{id}, stroke));
        }
      }, has_same_fill);
    changes.emplace_back("fill", 0,
      apply([] (const auto&, const auto& id, auto is_own) {
        return std::make_unique<SetFillCommand>(std::vector{id},
          Fill(SolidFill(
            is_own ? make_color(0, 0, 255) : make_color(0, 255, 0))));
      }), has_same_fill);
    changes.emplace_back("text", 2,
      apply([] (const auto&, const auto& id, auto is_own) {
        return std::make_unique<EditTextCommand>(
          id, make_text(is_own ? u"Longer" : u"Changed"));
      }), [] (const auto& left, const auto& right) {
        return *left.get_text()->m_content == *right.get_text()->m_content;
      });
    changes.emplace_back("rangedStyles", 2,
      apply([] (const auto&, const auto& id, auto is_own) {
        auto style = TextStyleEdit();
        style.m_size = is_own ? 20 : 11;
        return std::make_unique<SetTextStyleCommand>(
          std::vector{id}, style);
      }), [] (const auto& left, const auto& right) {
        return left.get_text()->m_runs == right.get_text()->m_runs;
      });
    return changes;
  }

  std::vector<OwnChange> make_own_changes() {
    auto changes = std::vector<OwnChange>();
    changes.emplace_back(0,
      [] (auto& grid, const auto& id, auto is_own) {
        edit(grid.m_history, id, std::make_unique<TranslateCommand>(
          std::vector{id}, is_own ? Point(3, 2) : Point(1, 0)));
      }, [] (const auto& document, const auto& id) {
        return get_transform(document, id) == make_translation(3, 2);
      });
    changes.emplace_back(0,
      [] (auto& grid, const auto& id, auto is_own) {
        edit(grid.m_history, id, make_fill(id,
          is_own ? make_color(0, 255, 0) : make_color(0, 0, 255)));
      }, [] (const auto& document, const auto& id) {
        return resolve_node(document, id).get_shape()->m_style.m_fill ==
          Fill(SolidFill(make_color(0, 255, 0)));
      });
    changes.emplace_back(0,
      [] (auto& grid, const auto& id, auto is_own) {
        auto& document = grid.m_document;
        auto place = get_world_transform(document, id);
        auto size = is_own ? Size(5, 6) : Size(9, 7);
        edit(grid.m_history, id, make_bounds_command(document, id,
          Rect(place.m_tx, place.m_ty, size.m_width, size.m_height),
          estimate_text_bounds));
      }, [] (const auto& document, const auto& id) {
        return get_bounds(document, id, Matrix())->get_size() == Size(5, 6);
      });
    changes.emplace_back(0,
      [] (auto& grid, const auto& id, auto is_own) {
        edit(grid.m_history, id,
          std::make_unique<SetVisibilityCommand>(std::vector{id}, false));
        if(!is_own) {
          edit(grid.m_history, id,
            std::make_unique<SetVisibilityCommand>(std::vector{id}, true));
        }
      }, [] (const auto& document, const auto& id) {
        return !resolve_node(document, id).m_header.m_is_visible;
      });
    changes.emplace_back(2,
      [] (auto& grid, const auto& id, auto is_own) {
        auto style = TextStyleEdit();
        style.m_size = is_own ? 20 : 11;
        edit(grid.m_history, id,
          std::make_unique<SetTextStyleCommand>(std::vector{id}, style));
      }, [] (const auto& document, const auto& id) {
        return resolve_node(document, id).get_text()->m_runs.front().
          m_style.m_font.m_size == 20;
      });
    return changes;
  }

  void require_own(const GridCopy& grid, const NodeId& root,
      const OwnChange& change, bool is_own) {
    for(auto& id : grid.get_layers(root, change.m_layer)) {
      REQUIRE(change.m_is_own(grid.m_document, id) == is_own);
    }
  }

  void require_kept(GridCopy& grid, const NodeId& root,
      const OwnChange& change, std::size_t layer, std::size_t cell) {
    auto& history = grid.m_history;
    auto count = grid.m_document.get_undo_count();
    auto id = grid.get_layers(grid.m_main, layer)[cell];
    if(layer == change.m_layer) {
      change.m_apply(grid, id, false);
    } else {
      edit(history, id, std::make_unique<TranslateCommand>(
        std::vector{id}, Point(1, 0)));
    }
    require_own(grid, root, change, true);
    require_own(grid, grid.m_main, change, false);
    require_xd_form(grid.m_document);
    while(grid.m_document.get_undo_count() != count) {
      REQUIRE(history.undo());
    }
    require_own(grid, root, change, true);
  }

  struct MergedEdit {
    std::string m_name;
    std::size_t m_layer;
    std::function<std::unique_ptr<Command> (
      const Document&, const NodeId&, double)> m_make;
  };

  std::vector<MergedEdit> make_merged_edits() {
    auto edits = std::vector<MergedEdit>();
    edits.emplace_back("place", 0,
      [last = 0.0] (const auto& document, const auto& id, auto value) mutable {
        auto distance = value - std::exchange(last, value);
        return std::make_unique<TranslateCommand>(
          std::vector{id}, Point(distance, 0));
      });
    edits.emplace_back("size", 0,
      [] (const auto& document, const auto& id, auto value) {
        return make_bounds_command(
          document, id, Rect(0, 0, 8 + value, 8), estimate_text_bounds);
      });
    edits.emplace_back("rotation", 0,
      [last = 0.0] (const auto& document, const auto& id, auto value) mutable {
        auto angle = (value - std::exchange(last, value)) / 10;
        auto place = get_world_transform(document, id) * make_translation(4, 4);
        return std::make_unique<TransformCommand>(std::vector{id},
          make_rotation(angle, Point(place.m_tx, place.m_ty)), "Rotate",
          TransformMode::ROTATE);
      });
    edits.emplace_back("opacity", 0,
      [] (const auto& document, const auto& id, auto value) {
        return std::make_unique<SetOpacityCommand>(
          std::vector{id}, 1 - value / 10);
      });
    edits.emplace_back("fill", 0,
      [] (const auto& document, const auto& id, auto value) {
        return make_fill(id, make_color(255, static_cast<int>(20 * value), 0));
      });
    edits.emplace_back("stroke", 0,
      [] (const auto& document, const auto& id, auto value) {
        auto edit = StrokeEdit();
        edit.m_width = 1 + value;
        return std::make_unique<SetStrokeCommand>(std::vector{id}, edit);
      });
    edits.emplace_back("spacing", 1,
      [] (const auto& document, const auto& id, auto value) {
        return std::make_unique<SetStackSpacingCommand>(
          std::vector{id}, 2 + value, estimate_text_bounds);
      });
    edits.emplace_back("margin", 1,
      [] (const auto& document, const auto& id, auto value) {
        return std::make_unique<SetStackSpacingCommand>(id,
          document.get(id).m_children[1], 2 + value,
          estimate_text_bounds);
      });
    edits.emplace_back("padding", 2,
      [] (const auto& document, const auto& id, auto value) {
        return std::make_unique<SetPaddingValueCommand>(std::vector{id},
          PaddingSide::LEFT, 5 + value, estimate_text_bounds);
      });
    edits.emplace_back("text size", 3,
      [] (const auto& document, const auto& id, auto value) {
        auto style = TextStyleEdit();
        style.m_size = 14 + value;
        return std::make_unique<SetTextStyleCommand>(std::vector{id}, style);
      });
    edits.emplace_back("inner grid", 4,
      [] (const auto& document, const auto& id, auto value) {
        return std::make_unique<ResizeRepeatGridCommand>(
          id, Size(6 + 5 * value, 4 + 3 * value));
      });
    edits.emplace_back("inner spacing", 4,
      [] (const auto& document, const auto& id, auto value) {
        return std::make_unique<SetRepeatGridSpacingCommand>(
          std::vector{id}, Orientation::HORIZONTAL, 20 + value);
      });
    return edits;
  }

  std::vector<NodeId> build_tiles(Document& document) {
    auto parts = build_parts(document);
    auto transaction = Transaction(document);
    auto row = transaction.append(parts.m_artboard,
      make_header("Row", make_translation(20, 100)), Group());
    auto cell = transaction.append(row, make_header("Cell"), Group());
    transaction.append(cell, make_header("Plate"),
      make_rectangle_shape(120, 160));
    transaction.append(cell, make_header("Dot", make_translation(5, 5)),
      make_rectangle_shape(8, 8));
    auto stack = transaction.append(cell, make_header("Stack"), Group());
    for(auto x : {0, 8, 16}) {
      transaction.append(stack, make_header("Item", make_translation(x, 30)),
        make_rectangle_shape(6, 6));
    }
    auto pill = transaction.append(cell, make_header("Pill"), Group());
    transaction.append(pill, make_header("Background",
      make_translation(5, 50)), make_rectangle_shape(30, 20));
    transaction.append(pill, make_header("Content", make_translation(10, 55)),
      make_rectangle_shape(20, 10));
    transaction.append(cell, make_header("Label", make_translation(5, 75)),
      make_text(u"One"));
    auto mark = transaction.append(cell,
      make_header("Mark", make_translation(5, 120)),
      make_rectangle_shape(6, 4));
    transaction.commit();
    document.clear_history();
    return std::vector{row, cell, stack, pill, mark};
  }

  struct Appearance {
    Matrix m_transform;
    double m_opacity;
    std::optional<Shape> m_shape;
    std::optional<std::vector<TextRun>> m_runs;
    OptionalBox<Padding> m_padding;
    std::vector<std::optional<double>> m_margins;
    OptionalBox<RepeatGrid> m_grid;

    bool operator ==(const Appearance&) const = default;
  };

  double round_appearance(double value) {
    return std::round(value * 1000000) / 1000000;
  }

  void collect_appearances(const Document& document, const NodeId& id,
      std::vector<Appearance>& appearances) {
    auto node = resolve_node(document, id);
    auto appearance = Appearance();
    auto transform = get_transform(document, id);
    appearance.m_transform = Matrix(round_appearance(transform.m_a),
      round_appearance(transform.m_b), round_appearance(transform.m_c),
      round_appearance(transform.m_d), round_appearance(transform.m_tx),
      round_appearance(transform.m_ty));
    appearance.m_opacity = node.m_header.m_opacity;
    if(auto shape = node.get_shape()) {
      appearance.m_shape = *shape;
    } else if(auto text = node.get_text()) {
      appearance.m_runs = text->m_runs;
    } else if(auto group = node.get_group()) {
      appearance.m_padding = group->m_padding;
      if(appearance.m_padding) {
        auto& margins = appearance.m_padding->m_padding;
        margins = Margins(
          round_appearance(margins.m_top), round_appearance(margins.m_right),
          round_appearance(margins.m_bottom), round_appearance(margins.m_left));
      }
      appearance.m_grid = group->m_repeat_grid;
      for(auto& child : document.get(id).m_children) {
        if(group->m_stack) {
          appearance.m_margins.push_back(get_item_margin(document, child));
        }
      }
    }
    appearances.push_back(std::move(appearance));
    for(auto& child : document.get(id).m_children) {
      collect_appearances(document, child, appearances);
    }
  }
}

TEST_SUITE("ComponentCommands") {
  TEST_CASE("duplicated_instances") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instances = std::vector<NodeId>();
    for(auto i = 0; i != 300; ++i) {
      instances.push_back(
        add_instance(history, component, parts.m_artboard, 200 + i, 20));
    }
    auto get_sources = [&] (const NodeId& id) {
      auto sources = std::vector<NodeId>();
      for(auto& entry : get_role(document, id).m_sync_map) {
        sources.push_back(entry.second);
      }
      std::ranges::sort(sources);
      return sources;
    };
    auto sources = get_sources(instances.front());
    REQUIRE(!sources.empty());
    history.execute(std::make_unique<DuplicateCommand>(instances));
    auto copies = std::vector<NodeId>();
    document.get_nodes().for_each([&] (const Node& node) {
      auto role = get_instance_role(node);
      if(role && role->m_component == component && !role->m_is_main &&
          !std::ranges::contains(instances, node.get_id())) {
        copies.push_back(node.get_id());
      }
    });
    REQUIRE(copies.size() == instances.size());
    for(auto& copy : copies) {
      REQUIRE(get_sources(copy) == sources);
      for(auto& entry : get_role(document, copy).m_sync_map) {
        REQUIRE(document.get(entry.first).m_parent == copy);
      }
    }
  }

  TEST_CASE("duplicated_instance_names") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instances = std::vector<NodeId>();
    auto numbers = std::vector<int>({4, 9, 2});
    for(auto& number : numbers) {
      instances.push_back(add_instance(
        history, component, parts.m_artboard, 200 + 10 * number, 20));
    }
    auto base =
      document.get_resources().m_components.at(component).m_name +
      " \xE2\x80\x93 ";
    {
      auto transaction = Transaction(document);
      for(auto i = std::size_t(0); i != instances.size(); ++i) {
        auto header = document.get(instances[i]).m_header;
        header.m_name = base + std::to_string(numbers[i]);
        header.m_has_custom_name = false;
        transaction.replace_header(std::move(header));
      }
      transaction.commit();
    }
    auto command =
      history.execute(std::make_unique<DuplicateCommand>(instances));
    auto copies = static_cast<const DuplicateCommand&>(*command).get_copies();
    REQUIRE(copies.size() == 3);
    for(auto i = std::size_t(0); i != copies.size(); ++i) {
      REQUIRE(document.get(copies[i]).m_header.m_name ==
        base + std::to_string(10 + i));
    }
  }

  TEST_CASE("wider_repeat_grid_of_copy_when_main_grid_widens") {
    for(auto columns : {3, 7}) {
      CAPTURE(columns);
      auto document = Document();
      auto parts = build_parts(document);
      auto board = NodeId();
      auto card = NodeId();
      {
        auto transaction = Transaction(document);
        board = transaction.append(parts.m_artboard,
          make_header("Board", make_translation(20, 100)), Group());
        card = transaction.append(board, make_header("Card"), Group());
        transaction.append(
          card, make_header("Box"), make_rectangle_shape(50, 30));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
        std::make_unique<RepeatGridCommand>(std::vector{card})));
      auto grid = made.get_grid();
      auto resize = [&] (const NodeId& grid, int columns) {
        auto& repeat =
          *resolve_node(document, grid).get_group()->m_repeat_grid;
        return std::make_unique<ResizeRepeatGridCommand>(grid, Size(
          columns * (repeat.m_cell_size.m_width + repeat.m_column_spacing) -
            repeat.m_column_spacing, repeat.m_cell_size.m_height));
      };
      history.execute(resize(grid, 2));
      auto component = make_component(history, board);
      auto copy = add_instance(history, component, parts.m_artboard, 20, 300);
      auto wide = document.get(copy).m_children.front();
      edit(history, wide, resize(wide, 5));
      wide = document.get(copy).m_children.front();
      auto box = document.get(
        document.get(wide).m_children.back()).m_children.front();
      edit(history, box, make_fill(box, Color(255, 0, 0)));
      auto require_kept = [&] (const std::vector<NodeId>& cells) {
        auto& repeat =
          *resolve_node(document, wide).get_group()->m_repeat_grid;
        REQUIRE(repeat.m_column_count == 5);
        REQUIRE(repeat.m_row_count == 1);
        REQUIRE(document.get(wide).m_children == cells);
        auto pitch = repeat.m_cell_size.m_width + repeat.m_column_spacing;
        auto left = get_world_transform(document, cells.front()).m_tx;
        for(auto i = std::size_t(0); i != cells.size(); ++i) {
          auto place = get_world_transform(document, cells[i]);
          REQUIRE(place.m_tx == doctest::Approx(left + i * pitch));
        }
      };
      auto cells = document.get(wide).m_children;
      REQUIRE(cells.size() == 5);
      require_kept(cells);
      history.execute(resize(grid, columns));
      REQUIRE(static_cast<int>(
        document.get(grid).m_children.size()) == columns);
      require_kept(cells);
      auto source = document.get(
        document.get(grid).m_children.front()).m_children.front();
      edit(history, source, make_fill(source, Color(0, 0, 255)));
      require_kept(cells);
      REQUIRE(history.undo());
      REQUIRE(history.undo());
      REQUIRE(document.get(grid).m_children.size() == 2);
      require_kept(cells);
      REQUIRE(history.redo());
      require_kept(cells);
      history.execute(std::make_unique<ResetOverridesCommand>(
        std::vector{copy}));
      auto shown = document.get(copy).m_children.front();
      auto reset = resolve_node(document, shown).get_group()->m_repeat_grid;
      REQUIRE(reset->m_column_count == columns);
    }
  }

  TEST_CASE("grouped_background_in_nested_copy_stretched_once") {
    auto document = Document();
    auto parts = build_parts(document);
    auto panel = NodeId();
    {
      auto transaction = Transaction(document);
      auto payload = Group();
      payload.m_padding = Padding(Margins(4, 6, 8, 6), true, true);
      panel = transaction.append(parts.m_artboard,
        make_header("Panel", make_translation(20, 100)), payload);
      transaction.append(
        panel, make_header("Plate"), make_rectangle_shape(72, 32));
      auto rows = transaction.append(
        panel, make_header("Rows", make_translation(6, 4)), Group());
      transaction.append(
        rows, make_header("Row"), make_rectangle_shape(60, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, panel);
    auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
    auto list = static_cast<const GroupCommand&>(*history.execute(
      std::make_unique<GroupCommand>(std::vector{copy}))).get_group();
    make_component(history, list);
    auto layers = document.get(copy).m_children;
    REQUIRE(layers.size() == 2);
    auto grouped = static_cast<const GroupCommand&>(*history.execute(
      make_instance_edit(document, layers,
        std::make_unique<GroupCommand>(layers)))).get_group();
    require_undoable(history, make_instance_edit(document,
      std::vector{grouped},
      std::make_unique<DuplicateCommand>(std::vector{grouped})));
    auto& children = document.get(copy).m_children;
    REQUIRE(children.size() == 2);
    REQUIRE(children.front() == grouped);
    auto background = *get_world_bounds(document, grouped);
    auto content = *get_world_bounds(document, children.back());
    REQUIRE(content.get_size() == Size(72, 32));
    REQUIRE(background.m_width == doctest::Approx(84));
    REQUIRE(background.m_height == doctest::Approx(44));
    REQUIRE(background.m_x == doctest::Approx(content.m_x - 6));
    REQUIRE(background.m_y == doctest::Approx(content.m_y - 4));
  }

  TEST_CASE("wider_repeat_grid_of_copy_when_main_grid_narrows") {
    for(auto width : {5, 3}) {
      CAPTURE(width);
      auto document = Document();
      auto parts = build_parts(document);
      auto board = NodeId();
      auto card = NodeId();
      {
        auto transaction = Transaction(document);
        board = transaction.append(parts.m_artboard,
          make_header("Board", make_translation(20, 100)), Group());
        card = transaction.append(board, make_header("Card"), Group());
        transaction.append(
          card, make_header("Box"), make_rectangle_shape(50, 30));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
        std::make_unique<RepeatGridCommand>(std::vector{card})));
      auto grid = made.get_grid();
      auto resize = [&] (const NodeId& grid, int columns) {
        auto& repeat =
          *resolve_node(document, grid).get_group()->m_repeat_grid;
        return std::make_unique<ResizeRepeatGridCommand>(grid, Size(
          columns * (repeat.m_cell_size.m_width + repeat.m_column_spacing) -
            repeat.m_column_spacing, repeat.m_cell_size.m_height));
      };
      history.execute(resize(grid, 4));
      auto component = make_component(history, board);
      auto copy = add_instance(history, component, parts.m_artboard, 20, 300);
      auto wide = document.get(copy).m_children.front();
      edit(history, wide, resize(wide, width));
      wide = document.get(copy).m_children.front();
      auto require_kept = [&] {
        auto& repeat =
          *resolve_node(document, wide).get_group()->m_repeat_grid;
        REQUIRE(repeat.m_column_count == width);
        REQUIRE(repeat.m_row_count == 1);
        auto& cells = document.get(wide).m_children;
        REQUIRE(static_cast<int>(cells.size()) == width);
        auto pitch = repeat.m_cell_size.m_width + repeat.m_column_spacing;
        auto left = get_world_transform(document, cells.front()).m_tx;
        for(auto i = std::size_t(0); i != cells.size(); ++i) {
          auto place = get_world_transform(document, cells[i]);
          REQUIRE(place.m_tx == doctest::Approx(left + i * pitch));
          auto& children = document.get(cells[i]).m_children;
          REQUIRE(children.size() == 1);
          REQUIRE(get_bounds(document, children.front(), Matrix())->
            get_size() == Size(50, 30));
        }
      };
      auto cells = document.get(wide).m_children;
      require_kept();
      history.execute(resize(grid, 1));
      REQUIRE(document.get(grid).m_children.size() == 1);
      require_kept();
      auto narrowed = document.get(wide).m_children;
      REQUIRE(narrowed.front() == cells.front());
      REQUIRE(history.undo());
      REQUIRE(document.get(grid).m_children.size() == 4);
      REQUIRE(document.get(wide).m_children == cells);
      require_kept();
      REQUIRE(history.redo());
      REQUIRE(document.get(wide).m_children == narrowed);
      require_kept();
      history.execute(resize(grid, 2));
      REQUIRE(document.get(grid).m_children.size() == 2);
      require_kept();
      history.execute(std::make_unique<ResetOverridesCommand>(
        std::vector{copy}));
      auto shown = document.get(copy).m_children.front();
      auto reset = resolve_node(document, shown).get_group()->m_repeat_grid;
      REQUIRE(reset->m_column_count == 2);
    }
  }

  TEST_CASE("height_of_repeat_grid_of_own_width_follows_main") {
    for(auto& [width, is_named] : {std::pair(2, false), std::pair(5, false),
        std::pair(2, true), std::pair(5, true)}) {
      CAPTURE(width);
      CAPTURE(is_named);
      auto document = Document();
      auto parts = build_parts(document);
      auto board = NodeId();
      auto card = NodeId();
      {
        auto transaction = Transaction(document);
        board = transaction.append(parts.m_artboard,
          make_header("Board", make_translation(20, 100)), Group());
        card = transaction.append(board, make_header("Card"), Group());
        transaction.append(
          card, make_header("Box"), make_rectangle_shape(50, 30));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
        std::make_unique<RepeatGridCommand>(std::vector{card})));
      auto grid = made.get_grid();
      auto resize = [&] (const NodeId& grid, int columns, int rows) {
        auto& repeat =
          *resolve_node(document, grid).get_group()->m_repeat_grid;
        return std::make_unique<ResizeRepeatGridCommand>(grid, Size(
          columns * (repeat.m_cell_size.m_width + repeat.m_column_spacing) -
            repeat.m_column_spacing,
          rows * (repeat.m_cell_size.m_height + repeat.m_row_spacing) -
            repeat.m_row_spacing));
      };
      history.execute(resize(grid, 3, 1));
      auto component = make_component(history, board);
      auto copy = add_instance(history, component, parts.m_artboard, 20, 300);
      auto own = document.get(copy).m_children.front();
      edit(history, own, resize(own, width, 1));
      own = document.get(copy).m_children.front();
      if(is_named) {
        auto transaction = Transaction(document);
        auto payload = *document.get(copy).get_group();
        payload.m_component_instance->m_overrides.m_properties[own] =
          {"columns", "width"};
        transaction.replace_payload(copy, payload);
        transaction.commit();
        document.clear_history();
      }
      auto require_cells = [&] (int rows) {
        auto& repeat = *document.get(own).get_group()->m_repeat_grid;
        auto& main = *document.get(grid).get_group()->m_repeat_grid;
        REQUIRE(repeat.m_column_count == width);
        REQUIRE(repeat.m_row_count == rows);
        REQUIRE(repeat.m_size.m_height == main.m_size.m_height);
        auto& cells = document.get(own).m_children;
        REQUIRE(static_cast<int>(cells.size()) == width * rows);
        auto origin = *get_world_bounds(document, cells.front());
        for(auto i = 0; i != width * rows; ++i) {
          auto bounds = *get_world_bounds(document, cells[i]);
          REQUIRE(bounds.m_x == doctest::Approx(origin.m_x + i % width *
            (repeat.m_cell_size.m_width + repeat.m_column_spacing)));
          REQUIRE(bounds.m_y == doctest::Approx(origin.m_y + i / width *
            (repeat.m_cell_size.m_height + repeat.m_row_spacing)));
          REQUIRE(bounds.get_size() == Size(50, 30));
        }
      };
      require_cells(1);
      history.execute(resize(grid, 3, 3));
      require_cells(3);
      history.execute(resize(grid, 4, 3));
      require_cells(3);
      REQUIRE(history.undo());
      REQUIRE(history.undo());
      require_cells(1);
      REQUIRE(history.redo());
      require_cells(3);
      history.execute(resize(grid, 3, 2));
      require_cells(2);
      history.execute(std::make_unique<SetRepeatGridSpacingCommand>(
        std::vector{grid}, Orientation::VERTICAL, 7));
      require_cells(2);
      REQUIRE(
        document.get(own).get_group()->m_repeat_grid->m_row_spacing == 7);
    }
  }

  TEST_CASE("inner_repeat_grid_of_own_size_when_main_grid_widens") {
    struct Dimensions {
      int m_columns;
      int m_rows;
    };
    for(auto& [former, own, current, expected] : {
        std::tuple(Dimensions(1, 2), Dimensions(2, 2), Dimensions(2, 3),
          Dimensions(2, 3)),
        std::tuple(Dimensions(1, 2), Dimensions(5, 7), Dimensions(3, 1),
          Dimensions(5, 7)),
        std::tuple(Dimensions(2, 1), Dimensions(2, 2), Dimensions(3, 1),
          Dimensions(3, 2))}) {
      CAPTURE(own.m_columns);
      CAPTURE(current.m_columns);
      auto document = Document();
      auto parts = build_parts(document);
      auto board = NodeId();
      auto card = NodeId();
      {
        auto transaction = Transaction(document);
        board = transaction.append(parts.m_artboard,
          make_header("Board", make_translation(20, 100)), Group());
        card = transaction.append(board, make_header("Card"), Group());
        transaction.append(
          card, make_header("Box"), make_rectangle_shape(50, 30));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto make_grid = [&] (const NodeId& layer) {
        return dynamic_cast<const RepeatGridCommand&>(*history.execute(
          std::make_unique<RepeatGridCommand>(
            std::vector{layer}))).get_grid();
      };
      auto resize = [&] (const NodeId& grid, const Dimensions& dimensions) {
        auto& repeat =
          *resolve_node(document, grid).get_group()->m_repeat_grid;
        return std::make_unique<ResizeRepeatGridCommand>(grid, Size(
          dimensions.m_columns * (repeat.m_cell_size.m_width +
            repeat.m_column_spacing) - repeat.m_column_spacing,
          dimensions.m_rows * (repeat.m_cell_size.m_height +
            repeat.m_row_spacing) - repeat.m_row_spacing));
      };
      auto grid = make_grid(card);
      history.execute(resize(grid, former));
      auto outer = make_grid(grid);
      history.execute(resize(outer, Dimensions(2, 1)));
      auto component = make_component(history, board);
      auto copy = add_instance(history, component, parts.m_artboard, 20, 900);
      auto get_grids = [&] {
        auto grids = std::vector<NodeId>();
        for(auto& cell : document.get(
            document.get(copy).m_children.front()).m_children) {
          grids.push_back(is_shown_as_repeat_grid(document, cell) ?
            cell : document.get(cell).m_children.front());
        }
        return grids;
      };
      auto wide = get_grids().front();
      edit(history, wide, resize(wide, own));
      auto require_cells = [&] (const Dimensions& dimensions) {
        auto grids = get_grids();
        REQUIRE(grids.size() == 2);
        for(auto& grid : grids) {
          auto& repeat =
            *resolve_node(document, grid).get_group()->m_repeat_grid;
          REQUIRE(repeat.m_column_count == dimensions.m_columns);
          REQUIRE(repeat.m_row_count == dimensions.m_rows);
          auto& cells = document.get(grid).m_children;
          REQUIRE(static_cast<int>(cells.size()) ==
            dimensions.m_columns * dimensions.m_rows);
          auto origin = *get_world_bounds(document, cells.front());
          for(auto i = 0; i != static_cast<int>(cells.size()); ++i) {
            auto bounds = *get_world_bounds(document, cells[i]);
            REQUIRE(bounds.m_x == doctest::Approx(origin.m_x +
              i % dimensions.m_columns * (repeat.m_cell_size.m_width +
                repeat.m_column_spacing)));
            REQUIRE(bounds.m_y == doctest::Approx(origin.m_y +
              i / dimensions.m_columns * (repeat.m_cell_size.m_height +
                repeat.m_row_spacing)));
            REQUIRE(bounds.get_size() == Size(50, 30));
          }
        }
      };
      require_cells(own);
      history.execute(resize(grid, current));
      require_cells(expected);
      REQUIRE(history.undo());
      require_cells(own);
      REQUIRE(history.redo());
      require_cells(expected);
    }
  }

  TEST_CASE("make_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto command = require_undoable(history,
      std::make_unique<MakeComponentCommand>(std::vector{parts.m_group}));
    REQUIRE(history.get_undo_label() == "Make Component");
    auto& made = static_cast<const MakeComponentCommand&>(*command);
    REQUIRE(made.get_main() != parts.m_group);
    REQUIRE(!document.find(parts.m_group));
    REQUIRE(made.get_selection() == std::vector{made.get_main()});
    auto& main = document.get(made.get_main());
    REQUIRE(main.m_parent == parts.m_artboard);
    REQUIRE(main.m_header.m_name == "Button");
    REQUIRE(main.m_header.m_transform == make_translation(20, 20));
    REQUIRE(main.m_children == std::vector{parts.m_rectangle, parts.m_label});
    auto& role = get_role(document, made.get_main());
    REQUIRE(role.m_is_main);
    REQUIRE(role.m_component == made.get_component());
    REQUIRE(role.m_sync_map.size() == 2);
    auto& component =
      document.get_resources().m_components.at(made.get_component());
    REQUIRE(component.m_name == "Button");
    auto& master = document.get(component.m_master);
    REQUIRE(master.m_parent.is_nil());
    REQUIRE(!document.is_on_canvas(component.m_master));
    REQUIRE(master.m_children.size() == 2);
    REQUIRE(master.m_children.front() == role.m_sync_map.at(parts.m_rectangle));
    REQUIRE(get_fill(document, master.m_children.front()) ==
      make_color(255, 0, 0));
    REQUIRE(component.m_size == role.m_size);
    REQUIRE(component.m_size.m_width > 0);
    REQUIRE(find_main_component(document, made.get_component()) ==
      made.get_main());
  }

  TEST_CASE("recorded_sizes") {
    auto document = Document();
    auto parts = build_parts(document);
    {
      auto transaction = Transaction(document);
      transaction.remove(parts.m_label);
      parts.m_label = transaction.append(parts.m_group,
        make_header("Dot", make_translation(10, 10)),
        make_rectangle_shape(10, 10));
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    {
      auto transaction = Transaction(document);
      auto entry = document.get_resources().m_components.at(component);
      entry.m_size.m_height += 12;
      transaction.replace_component(entry);
      for(auto& id : {parts.m_group, instance}) {
        auto group = *document.get(id).get_group();
        group.m_component_instance->m_size.m_height += 12;
        transaction.replace_payload(id, std::move(group));
      }
      transaction.commit();
    }
    auto get_sizes = [&] {
      return std::vector({
        document.get_resources().m_components.at(component).m_size,
        get_role(document, parts.m_group).m_size,
        get_role(document, instance).m_size});
    };
    auto sizes = std::vector<Size>(3, Size(80, 42));
    REQUIRE(get_sizes() == sizes);
    auto count = history.get_undo_count();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{instance}, Point(5, 5)));
    REQUIRE(get_sizes() == sizes);
    history.seal();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{parts.m_label}, Point(2, 1)));
    auto fitted = std::vector<Size>(3, Size(80, 30));
    REQUIRE(get_sizes() == fitted);
    history.merge(std::make_unique<TranslateCommand>(
      std::vector{parts.m_label}, Point(0, -30)));
    auto bounds = *get_local_bounds(document, parts.m_group);
    REQUIRE(bounds.m_height > 30);
    REQUIRE(get_sizes() == std::vector<Size>(3, Size(80, bounds.m_height)));
    history.merge(std::make_unique<TranslateCommand>(
      std::vector{parts.m_label}, Point(0, 30)));
    REQUIRE(get_sizes() == fitted);
    while(history.get_undo_count() != count) {
      history.undo();
    }
    REQUIRE(get_sizes() == sizes);
  }

  TEST_CASE("nested_sizes_of_copies") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      for(auto& size : {Size(50, 9), Size(20, 9)}) {
        transaction.append(icon, make_header("Bar"),
          make_rectangle_shape(size.m_width, size.m_height));
      }
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, icon);
    auto nested = add_instance(history, inner, parts.m_group, 2, 2);
    auto outer = make_component(history, parts.m_group);
    auto plain = add_instance(history, outer, parts.m_artboard, 200, 0);
    auto own = add_instance(history, outer, parts.m_artboard, 200, 60);
    auto wide = add_instance(history, outer, parts.m_artboard, 200, 120);
    auto get_nested = [&] (const NodeId& root) {
      return document.get(root).m_children.back();
    };
    auto make_editable = [&] (const NodeId& root) {
      history.execute(std::make_unique<MakeEditableCommand>(
        std::vector{get_nested(root)}, "Edit"));
      return document.get(get_nested(root)).m_children;
    };
    auto resize = [&] (const NodeId& id, double width) {
      auto bounds = *get_world_bounds(document, id);
      edit(history, id, std::make_unique<TransformCommand>(std::vector{id},
        make_rect_mapping(bounds,
          Rect(bounds.m_x, bounds.m_y, width, bounds.m_height)), "Resize",
        TransformMode::RESIZE, ResizeRule::RESPONSIVE, estimate_text_bounds));
    };
    auto dot = make_editable(own).back();
    edit(history, dot, make_fill(dot, make_color(1, 2, 3)));
    resize(make_editable(wide).back(), 80);
    auto master = document.get_resources().m_components.at(outer).m_master;
    auto bar = make_editable(parts.m_group).front();
    auto before = take_snapshot(document);
    for(auto width : {66.0, 30.0}) {
      resize(bar, width);
      for(auto& root : {parts.m_group, master, plain, own, wide}) {
        auto id = get_nested(root);
        auto& role = get_role(document, id);
        auto expected = root == wide ? 80 : width;
        REQUIRE(role.m_size == Size(expected, 9));
        REQUIRE(role.m_overflow == Margins(0, expected - 50, 0, 0));
        REQUIRE(get_local_bounds(document, id,
          BoundsType::GEOMETRY, estimate_text_bounds)->m_width == expected);
      }
      REQUIRE(history.undo());
      REQUIRE(take_snapshot(document) == before);
    }
  }

  TEST_CASE("sizes_around_edited_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    auto bar = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      bar = transaction.append(
        icon, make_header("Bar"), make_rectangle_shape(50, 9));
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, icon);
    add_instance(history, inner, parts.m_group, 2, 2);
    auto outer = make_component(history, parts.m_group);
    auto copies = std::vector<NodeId>();
    for(auto i = 0; i != 3; ++i) {
      copies.push_back(
        add_instance(history, outer, parts.m_artboard, 200, 60 * i));
    }
    auto label = document.get(copies[1]).m_children[1];
    edit(history, label, std::make_unique<TranslateCommand>(
      std::vector{label}, Point(150, 0)));
    auto wrong = copies[2];
    {
      auto transaction = Transaction(document);
      auto group = *document.get(wrong).get_group();
      group.m_component_instance->m_size.m_height += 12;
      transaction.replace_payload(wrong, std::move(group));
      transaction.commit();
    }
    auto get_content = [&] (const NodeId& id) {
      auto bounds = *get_local_bounds(
        document, id, BoundsType::GEOMETRY, estimate_text_bounds);
      return Size(bounds.m_width, bounds.m_height);
    };
    auto stale = get_role(document, wrong).m_size;
    REQUIRE(stale != get_content(wrong));
    edit(history, wrong, std::make_unique<TranslateCommand>(
      std::vector{wrong}, Point(3, 3)));
    auto other = document.get(copies[0]).m_children[1];
    edit(history, other, std::make_unique<TranslateCommand>(
      std::vector{other}, Point(0, 90)));
    REQUIRE(get_role(document, wrong).m_size == stale);
    auto before = take_snapshot(document);
    auto resize = [&] (double width) {
      auto bounds = *get_world_bounds(document, bar);
      edit(history, bar, std::make_unique<TransformCommand>(std::vector{bar},
        make_rect_mapping(bounds,
          Rect(bounds.m_x, bounds.m_y, width, bounds.m_height)), "Resize",
        TransformMode::RESIZE, ResizeRule::RESPONSIVE, estimate_text_bounds));
    };
    for(auto width : {170.0, 30.0}) {
      resize(width);
      auto& component = document.get_resources().m_components.at(outer);
      REQUIRE(component.m_size == get_content(component.m_master));
      REQUIRE(get_role(document, parts.m_group).m_size == component.m_size);
      for(auto& copy : copies) {
        REQUIRE(get_role(document, copy).m_size == get_content(copy));
        auto nested = document.get(copy).m_children.back();
        REQUIRE(get_role(document, nested).m_size == Size(width, 9));
      }
    }
    REQUIRE(history.undo());
    REQUIRE(history.undo());
    REQUIRE(take_snapshot(document) == before);
  }

  TEST_CASE("kept_sizes_around_edited_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    auto bar = NodeId();
    auto dot = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      bar = transaction.append(
        icon, make_header("Bar"), make_rectangle_shape(20, 9));
      dot = transaction.append(
        icon, make_header("Dot", make_translation(2, 2)),
        make_rectangle_shape(5, 5));
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, icon);
    add_instance(history, inner, parts.m_group, 2, 2);
    auto outer = make_component(history, parts.m_group);
    auto copies = std::vector<NodeId>();
    for(auto i = 0; i != 2; ++i) {
      copies.push_back(
        add_instance(history, outer, parts.m_artboard, 200, 60 * i));
    }
    {
      auto transaction = Transaction(document);
      auto component = document.get_resources().m_components.at(outer);
      component.m_size.m_height += 2;
      transaction.replace_component(component);
      for(auto& id : {parts.m_group, copies[0], copies[1]}) {
        auto group = *document.get(id).get_group();
        group.m_component_instance->m_size.m_height += 2;
        transaction.replace_payload(id, std::move(group));
      }
      auto group = *document.get(copies[1]).get_group();
      group.m_component_instance->m_size.m_height += 40;
      group.m_component_instance->m_overflow.m_bottom = 40;
      transaction.replace_payload(copies[1], std::move(group));
      transaction.commit();
    }
    auto get_sizes = [&] {
      auto sizes = std::vector({std::pair(
        document.get_resources().m_components.at(outer).m_size, Margins())});
      for(auto& id : {parts.m_group, copies[0], copies[1]}) {
        auto& role = get_role(document, id);
        sizes.emplace_back(role.m_size, role.m_overflow);
      }
      return sizes;
    };
    auto sizes = get_sizes();
    edit(history, bar, std::make_unique<TranslateCommand>(
      std::vector{bar}, Point(4, 3)));
    REQUIRE(get_role(document, icon).m_size == Size(22, 10));
    REQUIRE(get_sizes() == sizes);
    edit(history, dot, std::make_unique<DeleteCommand>(std::vector{dot}));
    REQUIRE(get_role(document, icon).m_size == Size(20, 9));
    REQUIRE(get_sizes() == sizes);
  }

  TEST_CASE("constraints_of_grid_made_in_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto outer = NodeId();
    auto inner = NodeId();
    auto base = NodeId();
    {
      auto transaction = Transaction(document);
      outer = transaction.append(
        parts.m_artboard, make_header("Outer"), Group());
      inner = transaction.append(outer, make_header("Inner"), Group());
      transaction.append(
        inner, make_header("Left"), make_rectangle_shape(30, 30));
      transaction.append(
        inner, make_header("Right", make_translation(40, 0)),
        make_rectangle_shape(30, 30));
      base = transaction.append(outer, make_header("Base",
        make_translation(0, 50)), make_rectangle_shape(70, 20));
      transaction.commit();
    }
    auto history = History(document);
    auto get_constraints = [&] (const NodeId& id) {
      return resolve_node(document, id).m_header.m_constraints;
    };
    auto repeat = [&] (const NodeId& id) {
      return static_cast<const RepeatGridCommand&>(*history.execute(
        std::make_unique<RepeatGridCommand>(std::vector{id}))).get_grid();
    };
    REQUIRE(get_constraints(repeat(parts.m_group)) == Constraints());
    auto component = make_component(history, outer);
    auto copy =
      add_instance(history, component, parts.m_artboard, 200, 100);
    auto before = take_snapshot(document);
    auto cell_constraints = get_constraints(inner);
    auto grid = repeat(inner);
    auto fixed = Constraints();
    fixed.m_is_custom = true;
    fixed.m_width = true;
    fixed.m_height = true;
    fixed.m_top = true;
    REQUIRE(get_constraints(grid) == fixed);
    REQUIRE(get_constraints(document.get(copy).m_children[0]) == fixed);
    auto stretched = Constraints();
    stretched.m_is_custom = true;
    stretched.m_left = true;
    stretched.m_right = true;
    stretched.m_height = true;
    stretched.m_bottom = true;
    REQUIRE(get_constraints(base) == stretched);
    REQUIRE(get_constraints(document.get(copy).m_children[1]) == stretched);
    auto cell = document.get(grid).m_children.front();
    REQUIRE(get_constraints(cell) == cell_constraints);
    auto nested = repeat(document.get(cell).m_children.front());
    REQUIRE(get_constraints(nested) == Constraints());
    REQUIRE(history.undo());
    REQUIRE(history.undo());
    REQUIRE(take_snapshot(document) == before);
  }

  TEST_CASE("constraints_of_layers_added_to_component") {
    struct Board {
      NodeId m_artboard;
      NodeId m_main;
      NodeId m_mark;
      NodeId m_tag;
      NodeId m_badge;
      NodeId m_loose;
      NodeId m_copy;
      ComponentId m_other;
    };
    using Edit = std::function<std::unique_ptr<Command> (const Board& board)>;
    auto edits = std::vector<Edit>();
    edits.push_back([] (const auto& board) {
      return std::make_unique<InsertNodeCommand>("Draw", board.m_main,
        make_header("Drawn", make_translation(70, 46)),
        make_rectangle_shape(40, 20));
    });
    edits.push_back([] (const auto& board) {
      return std::make_unique<DuplicateCommand>(std::vector{board.m_tag});
    });
    edits.push_back([] (const auto& board) {
      return std::make_unique<ReparentCommand>(
        std::vector{board.m_loose}, board.m_main, 2);
    });
    edits.push_back([] (const auto& board) {
      return std::make_unique<GroupCommand>(
        std::vector{board.m_tag, board.m_badge});
    });
    edits.push_back([] (const auto& board) {
      return std::make_unique<MaskCommand>(
        std::vector{board.m_tag, board.m_badge}, board.m_badge);
    });
    edits.push_back([] (const auto& board) {
      return std::make_unique<BooleanCommand>(
        std::vector{board.m_tag, board.m_badge}, CompoundOperation::UNION);
    });
    edits.push_back([] (const auto& board) {
      return std::make_unique<InsertInstanceCommand>(
        board.m_other, board.m_main, make_translation(80, 40));
    });
    auto pinned = Constraints();
    pinned.m_is_custom = true;
    pinned.m_left = true;
    pinned.m_top = true;
    pinned.m_width = true;
    pinned.m_height = true;
    for(auto& edit : edits) {
      auto document = Document();
      auto board = Board();
      board.m_artboard = build_parts(document).m_artboard;
      auto other = document.get(board.m_artboard).m_children.front();
      {
        auto transaction = Transaction(document);
        board.m_main = transaction.append(board.m_artboard,
          make_header("Main", make_translation(20, 100)), Group());
        transaction.append(
          board.m_main, make_header("Bed"), make_rectangle_shape(200, 100));
        board.m_mark = transaction.append(board.m_main,
          make_header("Mark", make_translation(10, 10)),
          make_rectangle_shape(40, 30));
        board.m_tag = transaction.append(board.m_main,
          make_header("Tag", make_translation(140, 10)),
          make_rectangle_shape(40, 20));
        board.m_badge = transaction.append(board.m_main,
          make_header("Badge", make_translation(160, 20)),
          make_rectangle_shape(30, 20));
        board.m_loose = transaction.append(board.m_artboard,
          make_header("Loose", make_translation(100, 140)),
          make_rectangle_shape(40, 20));
        transaction.commit();
      }
      auto history = History(document);
      board.m_other = make_component(history, other);
      auto component = make_component(history, board.m_main);
      auto get_constraints = [&] (const NodeId& id) {
        return resolve_node(document, id).m_header.m_constraints;
      };
      auto get_layers = [&] (const NodeId& root) {
        auto layers = std::vector<NodeId>();
        document.get_nodes().for_each([&] (const auto& node) {
          if(node.get_id() != root &&
              is_ancestor(document, root, node.get_id())) {
            layers.push_back(node.get_id());
          }
        });
        return layers;
      };
      REQUIRE(get_constraints(board.m_mark) == pinned);
      auto master = document.get_resources().m_components.at(
        component).m_master;
      REQUIRE(get_constraints(document.get(master).m_children[1]) == pinned);
      {
        auto transaction = Transaction(document);
        for(auto& id : get_layers(board.m_artboard)) {
          auto header = document.get(id).m_header;
          header.m_constraints = Constraints();
          transaction.replace_header(header);
        }
        for(auto& id : get_layers(master)) {
          auto header = document.get(id).m_header;
          header.m_constraints = Constraints();
          transaction.replace_header(header);
        }
        transaction.commit();
      }
      board.m_copy =
        add_instance(history, component, board.m_artboard, 200, 200);
      auto before = take_snapshot(document);
      history.execute(edit(board));
      REQUIRE(get_constraints(board.m_mark) == pinned);
      REQUIRE(get_constraints(
        document.get(board.m_copy).m_children[1]) == pinned);
      for(auto& id : get_layers(board.m_main)) {
        REQUIRE(get_constraints(id).m_is_custom);
      }
      auto after = take_snapshot(document);
      REQUIRE(history.undo());
      REQUIRE(take_snapshot(document) == before);
      REQUIRE(history.redo());
      REQUIRE(take_snapshot(document) == after);
    }
  }

  TEST_CASE("undone_gesture_sizes") {
    auto document = Document();
    auto parts = build_parts(document);
    auto instance = NodeId();
    {
      auto history = History(document);
      auto component = make_component(history, parts.m_group);
      instance = add_instance(history, component, parts.m_artboard, 0, 100);
    }
    auto loose = NodeId();
    {
      auto transaction = Transaction(document);
      loose = transaction.append(parts.m_artboard, make_header("Loose"),
        make_rectangle_shape(10, 10));
      auto group = *document.get(instance).get_group();
      group.m_component_instance->m_size = Size(0, 0);
      transaction.replace_payload(instance, group);
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{loose}, Point(0, 1)));
    history.seal();
    REQUIRE(get_role(document, instance).m_size == Size(0, 0));
    history.hold_settling();
    history.merge(std::make_unique<TranslateCommand>(
      std::vector{instance}, Point(-100, 0)));
    REQUIRE(history.get_undo_count() == 2);
    history.merge(std::make_unique<TranslateCommand>(
      std::vector{instance}, Point(100, 0)));
    REQUIRE(history.get_undo_count() == 1);
    history.release_settling();
    REQUIRE(history.get_undo_count() == 1);
    REQUIRE(get_role(document, instance).m_size == Size(0, 0));
  }

  TEST_CASE("held_sizes_of_large_copies") {
    auto document = Document();
    auto group = NodeId();
    auto layer = NodeId();
    {
      auto transaction = Transaction(document);
      auto artboard = Artboard();
      artboard.m_frame = Rect(0, 0, 4000, 4000);
      auto board =
        transaction.append(NodeId(), make_header("Board"), artboard);
      group = transaction.append(board, make_header("Group"), Group());
      for(auto i = 0; i != 2100; ++i) {
        layer = transaction.append(group,
          make_header("Layer", make_translation(i % 50, i / 50)),
          make_rectangle_shape(10, 10));
      }
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto main = static_cast<const MakeComponentCommand&>(*history.execute(
      std::make_unique<MakeComponentCommand>(std::vector{group}))).get_main();
    auto instances = std::vector{main};
    for(auto i = 0; i != 3; ++i) {
      auto copies = static_cast<const DuplicateCommand&>(*history.execute(
        std::make_unique<DuplicateCommand>(instances, Point(0, 100 << i)))).
          get_copies();
      instances.insert(instances.end(), copies.begin(), copies.end());
    }
    history.seal();
    auto size = get_role(document, main).m_size;
    auto before = take_snapshot(document);
    history.hold_settling();
    history.merge(std::make_unique<TranslateCommand>(
      std::vector{layer}, Point(300, 0)));
    history.merge(std::make_unique<TranslateCommand>(
      std::vector{layer}, Point(200, 0)));
    history.release_settling();
    REQUIRE(get_role(document, main).m_size.m_width == size.m_width + 500);
    for(auto& instance : instances) {
      REQUIRE(get_role(document, instance).m_size ==
        get_role(document, main).m_size);
    }
    REQUIRE(history.undo());
    REQUIRE(take_snapshot(document) == before);
  }

  TEST_CASE("sizes_of_copies_with_own_layers") {
    auto document = Document();
    auto group = NodeId();
    auto board = NodeId();
    {
      auto transaction = Transaction(document);
      auto artboard = Artboard();
      artboard.m_frame = Rect(0, 0, 4000, 4000);
      board = transaction.append(NodeId(), make_header("Board"), artboard);
      group = transaction.append(board, make_header("Group"), Group());
      transaction.append(
        group, make_header("Base"), make_rectangle_shape(40, 20));
      auto inner = transaction.append(group, make_header("Inner"), Group());
      transaction.append(inner, make_header("Dot", make_translation(20, 5)),
        make_rectangle_shape(10, 10));
      transaction.append(
        group, make_header("Tag"), make_rectangle_shape(90, 4));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, group);
    auto copies = std::vector<NodeId>();
    for(auto i = 0; i != 10; ++i) {
      copies.push_back(add_instance(history, component, board, 0, 100 * i));
    }
    auto get_layer = [&] (const NodeId& instance, int index) {
      return document.get(instance).m_children[index];
    };
    for(auto i : {2, 3}) {
      auto layer = get_layer(copies[i], 2);
      edit(history, layer, make_fill(layer, make_color(0, 255, 0)));
    }
    auto hidden = get_layer(copies[4], 2);
    edit(history, hidden, std::make_unique<SetVisibilityCommand>(
      std::vector{hidden}, false));
    auto moved = get_layer(copies[5], 2);
    edit(history, moved, std::make_unique<TranslateCommand>(
      std::vector{moved}, Point(60, 0)));
    history.execute(std::make_unique<DeleteCommand>(
      std::vector{get_layer(copies[6], 2)}));
    history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
      copies[7], make_header("Mark", make_translation(0, 70)),
      make_rectangle_shape(10, 10)));
    history.seal();
    auto require_sizes = [&] {
      for(auto& copy : copies) {
        auto bounds = *get_local_bounds(
          document, copy, BoundsType::GEOMETRY, estimate_text_bounds);
        REQUIRE(get_role(document, copy).m_size ==
          Size(bounds.m_width, bounds.m_height));
      }
    };
    require_sizes();
    auto before = take_snapshot(document);
    auto dot = document.get(get_layer(group, 1)).m_children.front();
    for(auto& offset : {Point(200, 0), Point(-150, 40), Point(-30, -40)}) {
      history.execute(std::make_unique<TranslateCommand>(
        std::vector{dot}, offset));
      history.seal();
      require_sizes();
    }
    auto after = take_snapshot(document);
    for(auto i = 0; i != 3; ++i) {
      REQUIRE(history.undo());
    }
    REQUIRE(take_snapshot(document) == before);
    for(auto i = 0; i != 3; ++i) {
      REQUIRE(history.redo());
    }
    REQUIRE(take_snapshot(document) == after);
  }

  TEST_CASE("open_step_held_sizes") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto command = require_undoable(history,
      std::make_unique<MakeComponentCommand>(std::vector{parts.m_group}));
    auto& made = static_cast<const MakeComponentCommand&>(*command);
    auto main = made.get_main();
    auto loose = NodeId();
    {
      auto transaction = Transaction(document);
      loose = transaction.append(parts.m_artboard, make_header("Loose"),
        make_rectangle_shape(10, 10));
      transaction.commit();
    }
    history.seal();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{parts.m_rectangle}, Point(-1, 0)));
    auto count = history.get_undo_count();
    history.hold_settling();
    history.merge(std::make_unique<TranslateCommand>(
      std::vector{parts.m_rectangle}, Point(-100, 0)));
    REQUIRE(history.get_undo_count() == count);
    history.merge(std::make_unique<TranslateCommand>(
      std::vector{loose}, Point(0, 5)));
    REQUIRE(history.get_undo_count() == count + 1);
    history.merge(std::make_unique<TranslateCommand>(
      std::vector{loose}, Point(0, -5)));
    REQUIRE(history.get_undo_count() == count);
    history.release_settling();
    auto bounds = *get_local_bounds(document, main, BoundsType::GEOMETRY);
    REQUIRE(get_role(document, main).m_size ==
      Size(bounds.m_width, bounds.m_height));
  }

  TEST_CASE("held_sizes") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto command = require_undoable(history,
      std::make_unique<MakeComponentCommand>(std::vector{parts.m_group}));
    auto& made = static_cast<const MakeComponentCommand&>(*command);
    auto main = made.get_main();
    auto component = made.get_component();
    auto get_sizes = [&] {
      return std::vector({get_role(document, main).m_size,
        document.get_resources().m_components.at(component).m_size});
    };
    auto sizes = get_sizes();
    auto count = history.get_undo_count();
    history.hold_settling();
    for(auto i = 0; i != 2; ++i) {
      history.merge(std::make_unique<TranslateCommand>(
        std::vector{parts.m_rectangle}, Point(-100, 0)));
      REQUIRE(get_sizes() == sizes);
    }
    history.release_settling();
    REQUIRE(history.get_undo_count() == count + 1);
    auto measure = [&] {
      auto bounds = get_local_bounds(document, main, BoundsType::GEOMETRY);
      return Size(bounds->m_width, bounds->m_height);
    };
    auto size = measure();
    REQUIRE(size != sizes.front());
    REQUIRE(get_sizes() == std::vector({size, size}));
    history.hold_settling();
    history.merge(std::make_unique<TranslateCommand>(
      std::vector{parts.m_rectangle}, Point(-100, 0)));
    history.release_settling();
    REQUIRE(history.get_undo_count() == count + 1);
    REQUIRE(measure() != size);
    size = measure();
    REQUIRE(get_sizes() == std::vector({size, size}));
    history.undo();
    REQUIRE(get_sizes() == sizes);
    history.redo();
    REQUIRE(get_sizes() == std::vector({size, size}));
  }

  TEST_CASE("make_component_from_nodes") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto command = history.execute(std::make_unique<MakeComponentCommand>(
      std::vector{parts.m_rectangle, parts.m_label}));
    auto& made = static_cast<const MakeComponentCommand&>(*command);
    auto& main = document.get(made.get_main());
    REQUIRE(main.m_header.m_name == "Component 1 \xE2\x80\x93 1");
    REQUIRE(document.get_resources().m_components.at(made.get_component()).
      m_name == "Component 1");
    REQUIRE(main.m_parent == parts.m_group);
    REQUIRE(main.m_children == std::vector{parts.m_rectangle, parts.m_label});
    REQUIRE(get_role(document, made.get_main()).m_is_main);
    REQUIRE_THROWS_AS(history.execute(std::make_unique<MakeComponentCommand>(
      std::vector{parts.m_artboard})), std::invalid_argument);
  }

  TEST_CASE("make_component_names") {
    auto document = Document();
    auto parts = build_parts(document);
    {
      auto transaction = Transaction(document);
      auto header = document.get(parts.m_rectangle).m_header;
      header.m_name = "Forms / Logo";
      header.m_constraints.m_is_custom = true;
      transaction.replace_header(header);
      header = document.get(parts.m_group).m_header;
      header.m_transform = make_rotation(0.5);
      transaction.replace_header(header);
      transaction.commit();
    }
    auto history = History(document);
    auto command = require_undoable(history,
      std::make_unique<MakeComponentCommand>(std::vector{parts.m_rectangle}));
    auto& made = static_cast<const MakeComponentCommand&>(*command);
    auto& main = document.get(made.get_main());
    REQUIRE(main.m_header.m_name == "Logo");
    REQUIRE(main.m_header.m_has_custom_name);
    REQUIRE(main.m_header.m_constraints.m_is_custom);
    auto stretched = Constraints();
    stretched.m_is_custom = true;
    stretched.m_left = true;
    stretched.m_right = true;
    stretched.m_top = true;
    stretched.m_bottom = true;
    REQUIRE(document.get(parts.m_rectangle).m_header.m_constraints ==
      stretched);
    REQUIRE(get_role(document, made.get_main()).m_is_name_inherited);
    auto& component =
      document.get_resources().m_components.at(made.get_component());
    REQUIRE(component.m_name == "Logo");
    REQUIRE(document.get(component.m_master).m_header.m_name == "Logo");
    REQUIRE(get_group_path(document.get_resources(), component.m_master) ==
      std::vector<std::string>({"Forms"}));
    REQUIRE(document.get(parts.m_rectangle).m_header.m_name ==
      "Forms / Logo");
    command = history.execute(
      std::make_unique<MakeComponentCommand>(std::vector{parts.m_group}));
    auto& wrapped = static_cast<const MakeComponentCommand&>(*command);
    REQUIRE(document.find(parts.m_group));
    REQUIRE(document.get(parts.m_group).m_parent == wrapped.get_main());
    REQUIRE(document.get(wrapped.get_main()).m_header.m_name == "Button");
    auto faded = NodeId();
    {
      auto transaction = Transaction(document);
      auto header = make_header("Group 1");
      header.m_has_custom_name = false;
      header.m_opacity = 0.5;
      faded = transaction.append(parts.m_artboard, header, Group());
      transaction.append(faded, make_header("Dot"),
        make_rectangle_shape(4, 4));
      transaction.commit();
    }
    command = history.execute(
      std::make_unique<MakeComponentCommand>(std::vector{faded}));
    auto faded_main =
      static_cast<const MakeComponentCommand&>(*command).get_main();
    REQUIRE(document.get(faded_main).m_header.m_name ==
      "Component 1 \xE2\x80\x93 1");
    REQUIRE(document.get(faded_main).m_header.m_opacity == 1);
    REQUIRE(document.get(faded).m_parent == faded_main);
    REQUIRE(document.get(faded).m_header.m_name == "Group 1");
    REQUIRE(document.get(faded).m_header.m_opacity == 0.5);
  }

  TEST_CASE("insert_instance") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto& master = document.get_resources().m_components.at(component).
      m_master;
    auto command = require_undoable(history,
      std::make_unique<InsertInstanceCommand>(
        component, parts.m_artboard, make_translation(200, 100)));
    REQUIRE(history.get_undo_label() == "Add Component");
    auto instance =
      static_cast<const InsertInstanceCommand&>(*command).get_instance();
    auto& node = document.get(instance);
    REQUIRE(node.m_header.m_name == "Button");
    REQUIRE(node.m_header.m_transform == make_translation(200, 100));
    REQUIRE(node.m_children.size() == 2);
    auto& role = get_role(document, instance);
    REQUIRE(!role.m_is_main);
    REQUIRE(role.m_size.m_width > 0);
    for(auto i = std::size_t(0); i != 2; ++i) {
      auto& child = document.get(node.m_children[i]);
      REQUIRE(child.get_reference());
      REQUIRE(child.get_reference()->m_source ==
        document.get(master).m_children[i]);
      REQUIRE(role.m_sync_map.at(node.m_children[i]) ==
        document.get(master).m_children[i]);
    }
  }

  TEST_CASE("main_propagation") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto plain = add_instance(history, component, parts.m_artboard, 200, 20);
    auto edited = add_instance(history, component, parts.m_artboard, 200, 100);
    auto master_rectangle =
      get_master_node(document, parts.m_group, parts.m_rectangle);
    auto copy = find_copy(document, edited, master_rectangle);
    edit(history, copy, std::make_unique<SetOpacityCommand>(
      std::vector{copy}, 0.5));
    REQUIRE(!document.get(copy).get_reference());
    REQUIRE(get_overridden(document, edited, copy) ==
      std::vector<std::string>{"opacity"});
    require_undoable(
      history, make_fill(parts.m_rectangle, make_color(0, 0, 255)));
    REQUIRE(get_fill(document, master_rectangle) == make_color(0, 0, 255));
    REQUIRE(get_fill(document, find_copy(document, plain, master_rectangle)) ==
      make_color(0, 0, 255));
    REQUIRE(get_fill(document, copy) == make_color(0, 0, 255));
    require_undoable(history, std::make_unique<SetOpacityCommand>(
      std::vector{parts.m_rectangle}, 0.25));
    REQUIRE(document.get(master_rectangle).m_header.m_opacity == 0.25);
    REQUIRE(document.get(copy).m_header.m_opacity == 0.5);
    REQUIRE(get_overridden(document, edited, copy) ==
      std::vector<std::string>{"opacity"});
  }

  TEST_CASE("instance_override") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto plain = add_instance(history, component, parts.m_artboard, 200, 20);
    auto edited = add_instance(history, component, parts.m_artboard, 200, 100);
    auto master_rectangle =
      get_master_node(document, parts.m_group, parts.m_rectangle);
    auto copy = find_copy(document, edited, master_rectangle);
    auto& before = document.get(copy);
    REQUIRE(before.get_reference());
    edit(history, copy, make_fill(copy, make_color(0, 255, 0)));
    REQUIRE(history.get_undo_label() == "Change Fill");
    REQUIRE(get_overridden(document, edited, copy) ==
      std::vector<std::string>{"fill"});
    REQUIRE(get_fill(document, copy) == make_color(0, 255, 0));
    REQUIRE(get_fill(document, master_rectangle) == make_color(255, 0, 0));
    REQUIRE(get_fill(document, parts.m_rectangle) == make_color(255, 0, 0));
    REQUIRE(get_fill(document, find_copy(document, plain, master_rectangle)) ==
      make_color(255, 0, 0));
    history.execute(make_fill(parts.m_rectangle, make_color(0, 0, 255)));
    REQUIRE(get_fill(document, copy) == make_color(0, 255, 0));
    history.execute(std::make_unique<SetStrokeCommand>(
      std::vector{parts.m_rectangle}, StrokeEdit(make_color(1, 2, 3), 6.0)));
    REQUIRE(resolve_node(document, copy).get_shape()->m_style.m_stroke->
      m_width == 6);
    REQUIRE(history.undo());
    REQUIRE(history.undo());
    REQUIRE(history.undo());
    REQUIRE(document.get(copy).get_reference());
    REQUIRE(get_role(document, edited).m_overrides == Overrides());
  }

  TEST_CASE("editable_reference_interactions") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto master_rectangle =
      get_master_node(document, parts.m_group, parts.m_rectangle);
    auto copy = find_copy(document, instance, master_rectangle);
    REQUIRE(document.get(copy).get_reference());
    auto interaction = Interaction();
    interaction.m_id = generate_node_id();
    interaction.m_owner = copy;
    interaction.m_trigger = TapTrigger();
    interaction.m_action = ArtboardTransition();
    std::get<ArtboardTransition>(interaction.m_action).m_destination =
      parts.m_artboard;
    auto id = interaction.m_id;
    {
      auto transaction = Transaction(document);
      transaction.add_interaction(interaction);
      transaction.commit();
    }
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{copy}, "Edit"));
    REQUIRE(!document.get(copy).get_reference());
    auto& interactions = document.get_prototype().m_interactions;
    REQUIRE(std::ranges::any_of(interactions, [&] (const auto& interaction) {
      return interaction.m_id == id && interaction.m_owner == copy;
    }));
  }

  TEST_CASE("styled_text") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto master_label =
      get_master_node(document, parts.m_group, parts.m_label);
    auto copy = find_copy(document, instance, master_label);
    auto styled = *resolve_node(document, copy).get_text();
    styled.m_runs.front().m_style.m_color = make_color(0, 255, 0);
    styled.m_layout = std::nullopt;
    edit(history, copy, std::make_unique<EditTextCommand>(copy, styled));
    auto overridden = get_overridden(document, instance, copy);
    REQUIRE(std::ranges::contains(overridden, "rangedStyles"));
    REQUIRE(!std::ranges::contains(overridden, "text"));
    auto require_text = [&] (std::u16string_view content) {
      auto& label = *document.get(copy).get_text();
      REQUIRE(*label.m_content == content);
      auto length = std::size_t(0);
      for(auto& run : label.m_runs) {
        REQUIRE(run.m_style.m_color == make_color(0, 255, 0));
        length += run.m_length;
      }
      REQUIRE(length == content.size());
    };
    auto text = *document.get(parts.m_label).get_text();
    text.m_content = Shared(std::u16string(u"Okay"));
    text.m_runs.front().m_length = 4;
    text.m_layout = std::nullopt;
    history.execute(
      std::make_unique<EditTextCommand>(parts.m_label, text));
    require_text(u"Okay");
    text.m_content = Shared(std::u16string(u"No"));
    text.m_runs.front().m_length = 2;
    history.execute(
      std::make_unique<EditTextCommand>(parts.m_label, text));
    require_text(u"No");
  }

  TEST_CASE("reset_in_nested_main") {
    for(auto is_deep : {false, true}) {
      for(auto i = std::size_t(0); i != 5; ++i) {
        CAPTURE(is_deep);
        CAPTURE(i);
        auto document = Document();
        auto parts = build_parts(document);
        auto transaction = Transaction(document);
        transaction.append(parts.m_group,
          make_header("Dot", make_translation(60, 5)),
          make_rectangle_shape(8, 8));
        transaction.commit();
        auto history = History(document);
        auto icon = make_component(history, parts.m_group);
        auto wrap = [&] (NodeId id) {
          history.execute(make_instance_edit(document, std::vector{id},
            std::make_unique<GroupCommand>(std::vector{id})));
          id = document.get(id).m_parent;
          auto component = make_component(history, id);
          return std::pair(component, id);
        };
        auto button = wrap(
          add_instance(history, icon, parts.m_artboard, 200, 20));
        auto card = wrap(
          add_instance(history, button.first, parts.m_artboard, 20, 100));
        auto plain =
          add_instance(history, button.first, parts.m_artboard, 20, 180);
        auto outer =
          add_instance(history, card.first, parts.m_artboard, 200, 100);
        auto master =
          document.get_resources().m_components.at(card.first).m_master;
        auto get_inner = [&] (const NodeId& root) {
          return document.get(root).m_children.front();
        };
        auto get_icon = [&] (const NodeId& root) {
          return get_inner(get_inner(root));
        };
        auto get_layers = [&] (const NodeId& icon) {
          auto layers = std::vector<Node>();
          for(auto& child : document.get(icon).m_children) {
            auto layer = resolve_node(document, child);
            layer.m_header.m_id = NodeId();
            layer.m_parent = NodeId();
            layers.push_back(std::move(layer));
          }
          return layers;
        };
        auto run = [&] (const NodeId& id, std::unique_ptr<Command> command) {
          history.execute(
            make_instance_edit(document, std::vector{id}, std::move(command)));
        };
        auto change = [&] (const NodeId& icon) {
          auto& children = document.get(icon).m_children;
          auto id = children[i == 2 ? 1 : i > 2 ? 2 : 0];
          if(i == 0) {
            run(id, make_fill(id, make_color(0, 0, 255)));
          } else if(i == 1) {
            run(id,
              std::make_unique<SetOpacityCommand>(std::vector{id}, 0.5));
          } else if(i == 2) {
            run(id, std::make_unique<EditTextCommand>(id, make_text(u"Own")));
          } else if(i == 3) {
            run(id, std::make_unique<DeleteCommand>(std::vector{id}));
          } else {
            run(id, std::make_unique<ArrangeCommand>(
              std::vector{id}, Arrangement::SEND_TO_BACK));
          }
        };
        auto start = get_layers(parts.m_group);
        for(auto layer : {0, 1}) {
          auto id = document.get(get_icon(outer)).m_children[layer];
          run(id, std::make_unique<SetOpacityCommand>(std::vector{id}, 0.25));
        }
        auto own = get_layers(get_icon(outer));
        REQUIRE(own != start);
        change(get_icon(card.second));
        auto edited = get_layers(get_icon(card.second));
        auto edited_own = get_layers(get_icon(outer));
        REQUIRE(edited != start);
        auto require_layers = [&] (const auto& layers, const auto& own) {
          REQUIRE(get_layers(get_icon(card.second)) == layers);
          REQUIRE(get_layers(get_icon(master)) == layers);
          REQUIRE(get_layers(get_icon(outer)) == own);
          require_xd_form(document);
        };
        require_layers(edited, edited_own);
        auto target =
          is_deep ? get_icon(card.second) : get_inner(card.second);
        run(target,
          std::make_unique<ResetOverridesCommand>(std::vector{target}));
        require_layers(start, own);
        REQUIRE(history.undo());
        require_layers(edited, edited_own);
        REQUIRE(history.redo());
        require_layers(start, own);
        change(get_inner(plain));
        REQUIRE(get_layers(get_inner(plain)) == edited);
        auto resources = document.get_resources();
        run(plain,
          std::make_unique<ResetOverridesCommand>(std::vector{plain}));
        REQUIRE(get_layers(get_inner(plain)) == start);
        REQUIRE(document.get_resources().m_components ==
          resources.m_components);
        require_layers(start, own);
        auto shape = document.get(parts.m_group).m_children.front();
        run(shape, make_fill(shape, make_color(0, 255, 0)));
        REQUIRE(get_fill(document, document.get(
          get_icon(card.second)).m_children.front()) == make_color(0, 255, 0));
        REQUIRE(get_fill(document, document.get(
          get_icon(outer)).m_children.front()) == make_color(0, 255, 0));
      }
    }
  }

  TEST_CASE("reset_in_nested_main_keeps_own_layers_of_groups") {
    for(auto i = 0; i != 4; ++i) {
      CAPTURE(i);
      auto is_deep = i % 2 == 1;
      auto is_repeated = i >= 2;
      auto document = Document();
      auto parts = build_parts(document);
      auto transaction = Transaction(document);
      auto cluster =
        transaction.append(parts.m_group, make_header("Cluster"), Group());
      for(auto x : {60, 70}) {
        transaction.append(cluster,
          make_header("Dot", make_translation(x, 5)),
          make_rectangle_shape(8, 8));
      }
      transaction.commit();
      auto history = History(document);
      if(is_repeated) {
        auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
          std::make_unique<RepeatGridCommand>(std::vector{cluster})));
        history.execute(std::make_unique<ResizeRepeatGridCommand>(
          made.get_grid(), Size(90, 8)));
      }
      auto icon = make_component(history, parts.m_group);
      auto run = [&] (const NodeId& id, std::unique_ptr<Command> command) {
        history.execute(
          make_instance_edit(document, std::vector{id}, std::move(command)));
      };
      auto wrap = [&] (NodeId id) {
        run(id, std::make_unique<GroupCommand>(std::vector{id}));
        id = document.get(id).m_parent;
        auto component = make_component(history, id);
        return std::pair(component, id);
      };
      auto button =
        wrap(add_instance(history, icon, parts.m_artboard, 200, 20));
      auto card = wrap(
        add_instance(history, button.first, parts.m_artboard, 20, 100));
      auto outer =
        add_instance(history, card.first, parts.m_artboard, 200, 100);
      auto get_button = [&] (const NodeId& root) {
        return document.get(root).m_children.front();
      };
      auto get_icon = [&] (const NodeId& root) {
        return document.get(get_button(root)).m_children.front();
      };
      auto get_dot = [&] (const NodeId& icon) {
        auto group = document.get(icon).m_children.back();
        if(is_repeated) {
          REQUIRE(document.get(group).m_children.size() >= 2);
          group = document.get(group).m_children[1];
        }
        return document.get(group).m_children.front();
      };
      auto start = resolve_node(document, get_dot(get_icon(card.second))).
        get_shape()->m_style.m_fill;
      auto edited = Fill(SolidFill(make_color(0, 0, 255)));
      auto dot = get_dot(get_icon(card.second));
      run(dot, make_fill(dot, make_color(0, 0, 255)));
      dot = get_dot(get_icon(outer));
      run(dot, std::make_unique<SetOpacityCommand>(std::vector{dot}, 0.25));
      auto require_dots = [&] (const Fill& fill) {
        for(auto& root : {card.second, outer}) {
          auto dot = resolve_node(document, get_dot(get_icon(root)));
          REQUIRE(dot.get_shape()->m_style.m_fill == fill);
          REQUIRE(dot.m_header.m_opacity == (root == outer ? 0.25 : 1));
        }
        require_xd_form(document);
      };
      require_dots(edited);
      auto target =
        is_deep ? get_icon(card.second) : get_button(card.second);
      run(target,
        std::make_unique<ResetOverridesCommand>(std::vector{target}));
      require_dots(start);
      REQUIRE(history.undo());
      require_dots(edited);
      REQUIRE(history.redo());
      require_dots(start);
      auto source = get_dot(parts.m_group);
      run(source, make_fill(source, make_color(0, 255, 0)));
      require_dots(Fill(SolidFill(make_color(0, 255, 0))));
      run(source, make_fill(source, make_color(0, 0, 255)));
      require_dots(edited);
    }
  }

  TEST_CASE("reset_in_nested_main_keeps_own_texts") {
    for(auto i = std::size_t(0); i != 16; ++i) {
      auto is_doubled = i % 2 == 1;
      auto is_changed = i / 2 % 2 == 1;
      auto is_entry_doubled = i / 4 % 2 == 1;
      auto is_missing = i / 8 == 1;
      CAPTURE(is_doubled);
      CAPTURE(is_changed);
      CAPTURE(is_entry_doubled);
      CAPTURE(is_missing);
      auto document = Document();
      auto parts = build_parts(document);
      if(is_missing) {
        auto transaction = Transaction(document);
        auto header = make_header("Extra", make_translation(60, 5));
        header.m_is_visible = false;
        transaction.append(parts.m_group, header, make_text(u"Extra"));
        transaction.commit();
      }
      auto history = History(document);
      auto tag = make_component(history, parts.m_group);
      auto run = [&] (const NodeId& id, std::unique_ptr<Command> command) {
        history.execute(
          make_instance_edit(document, std::vector{id}, std::move(command)));
      };
      auto wrap = [&] (const std::vector<NodeId>& ids) {
        history.execute(make_instance_edit(
          document, ids, std::make_unique<GroupCommand>(ids)));
        return document.get(ids.front()).m_parent;
      };
      auto set_text = [&] (const NodeId& id, const std::u16string& content) {
        run(id, std::make_unique<EditTextCommand>(id, make_text(content)));
      };
      auto get_child = [&] (NodeId id, const std::vector<std::size_t>& path) {
        for(auto index : path) {
          id = document.get(id).m_children[index];
        }
        return id;
      };
      auto count = std::size_t(is_doubled ? 3 : 1);
      auto tags = std::vector<NodeId>();
      for(auto j = std::size_t(0); j != count; ++j) {
        tags.push_back(wrap(
          {add_instance(history, tag, parts.m_artboard, 20, 100 + 50 * j)}));
      }
      auto row = wrap(tags);
      auto row_component = make_component(history, row);
      if(is_changed) {
        set_text(get_child(row, {0, 0, 1}), u"Row");
      }
      auto rows = std::vector<NodeId>();
      for(auto y : {100, 200}) {
        if(rows.empty() || is_entry_doubled) {
          rows.push_back(
            add_instance(history, row_component, parts.m_artboard, 150, y));
        }
      }
      auto entry = wrap(rows);
      auto entry_component = make_component(history, entry);
      auto card = wrap({wrap(
        {add_instance(history, entry_component, parts.m_artboard, 250, 100)})});
      auto card_component = make_component(history, card);
      auto copy =
        add_instance(history, card_component, parts.m_artboard, 20, 300);
      auto get_row = [&] (const NodeId& root) {
        return get_child(root, {0, 0, 0});
      };
      auto get_label = [&] (const NodeId& root, std::size_t index) {
        return get_child(get_row(root), {index, 0, 1});
      };
      auto get_texts = [&] (const NodeId& root) {
        auto texts = std::vector<std::u16string>();
        for(auto j = std::size_t(0); j != count; ++j) {
          texts.push_back(*resolve_node(
            document, get_label(root, j)).get_text()->m_content);
        }
        return texts;
      };
      if(is_missing) {
        auto extra = get_child(get_row(card), {0, 0, 2});
        run(extra, std::make_unique<DeleteCommand>(std::vector{extra}));
        REQUIRE(document.get(
          get_child(get_row(card), {0, 0})).m_children.size() == 2);
        REQUIRE(document.get(
          get_child(get_row(copy), {0, 0})).m_children.size() == 2);
      }
      auto get_records = [&] {
        auto records = std::vector<std::vector<std::string>>();
        for(auto j = std::size_t(0); j != count; ++j) {
          auto label = get_label(copy, j);
          for(auto id = document.get(label).m_parent; !id.is_nil();
              id = document.get(id).m_parent) {
            if(get_instance_role(document.get(id))) {
              records.push_back(get_overridden(document, id, label));
            }
          }
        }
        return records;
      };
      auto records = get_records();
      set_text(get_label(copy, 0), u"First");
      if(is_doubled) {
        set_text(get_label(copy, 1), u"Second");
      }
      REQUIRE(get_records() != records);
      records = get_records();
      auto main_texts = get_texts(card);
      auto own_texts = get_texts(copy);
      REQUIRE(own_texts != main_texts);
      auto require_texts = [&] {
        REQUIRE(get_texts(card) == main_texts);
        REQUIRE(get_texts(copy) == own_texts);
        REQUIRE(get_records() == records);
        require_xd_form(document);
      };
      auto shape = get_child(get_row(card), {0, 0, 0});
      auto fill = get_fill(document, shape);
      run(shape, make_fill(shape, make_color(0, 0, 255)));
      require_texts();
      auto target = get_row(card);
      run(target,
        std::make_unique<ResetOverridesCommand>(std::vector{target}));
      REQUIRE(get_fill(
        document, get_child(get_row(card), {0, 0, 0})) == fill);
      require_texts();
      REQUIRE(history.undo());
      REQUIRE(get_fill(document, get_child(get_row(card), {0, 0, 0})) ==
        make_color(0, 0, 255));
      require_texts();
      REQUIRE(history.redo());
      REQUIRE(get_fill(
        document, get_child(get_row(card), {0, 0, 0})) == fill);
      require_texts();
      set_text(parts.m_label, u"Later");
      for(auto texts : {&main_texts, &own_texts}) {
        std::ranges::replace(
          *texts, std::u16string(u"OK"), std::u16string(u"Later"));
      }
      require_texts();
      run(parts.m_rectangle,
        make_fill(parts.m_rectangle, make_color(0, 255, 0)));
      for(auto& root : {card, copy}) {
        REQUIRE(get_fill(document, get_child(get_row(root), {0, 0, 0})) ==
          make_color(0, 255, 0));
      }
    }
  }

  TEST_CASE("reset_removes_own_fill_in_nested_copy") {
    for(auto depth : {1, 2, 3}) {
      CAPTURE(depth);
      auto document = Document();
      auto parts = build_parts(document);
      auto history = History(document);
      auto component = make_component(history, parts.m_group);
      auto run = [&] (const NodeId& id, std::unique_ptr<Command> command) {
        history.execute(
          make_instance_edit(document, std::vector{id}, std::move(command)));
      };
      auto root = NodeId();
      for(auto i = 0; i != depth; ++i) {
        auto instance =
          add_instance(history, component, parts.m_artboard, 100 + 50 * i, 20);
        run(instance,
          std::make_unique<GroupCommand>(std::vector{instance}));
        root = document.get(instance).m_parent;
        component = make_component(history, root);
      }
      auto copy = add_instance(history, component, parts.m_artboard, 20, 300);
      auto find_shape = [&] (NodeId id) {
        while(!document.get_children(id).empty()) {
          id = document.get_children(id).front();
        }
        return id;
      };
      auto get_records = [&] {
        auto records = std::vector<std::vector<std::string>>();
        for(auto start : {root, copy}) {
          auto shape = find_shape(start);
          for(auto id = document.get(shape).m_parent; !id.is_nil();
              id = document.get(id).m_parent) {
            if(get_instance_role(document.get(id))) {
              records.push_back(get_overridden(document, id, shape));
            }
          }
        }
        return records;
      };
      auto records = get_records();
      auto shape = find_shape(root);
      auto fill = get_fill(document, shape);
      run(shape, make_fill(shape, make_color(0, 0, 255)));
      auto changed_records = get_records();
      REQUIRE(changed_records != records);
      auto target = document.get(shape).m_parent;
      while(!get_instance_role(document.get(target))) {
        target = document.get(target).m_parent;
      }
      run(target,
        std::make_unique<ResetOverridesCommand>(std::vector{target}));
      REQUIRE(get_fill(document, find_shape(root)) == fill);
      REQUIRE(get_records() == records);
      REQUIRE(history.undo());
      REQUIRE(get_records() == changed_records);
      REQUIRE(history.redo());
      REQUIRE(get_records() == records);
      require_xd_form(document);
    }
  }

  TEST_CASE("reset_in_main_with_unlinked_counterparts") {
    for(auto is_unlinked : {false, true}) {
      CAPTURE(is_unlinked);
      auto document = Document();
      auto parts = build_parts(document);
      auto history = History(document);
      auto tag = make_component(history, parts.m_group);
      auto run = [&] (const NodeId& id, std::unique_ptr<Command> command) {
        history.execute(
          make_instance_edit(document, std::vector{id}, std::move(command)));
      };
      auto row = add_instance(history, tag, parts.m_artboard, 20, 100);
      run(row, std::make_unique<GroupCommand>(std::vector{row}));
      row = document.get(row).m_parent;
      auto component = make_component(history, row);
      auto get_tag = [&] (const NodeId& root) {
        return document.get(root).m_children.front();
      };
      auto get_label = [&] (const NodeId& root) {
        return document.get(get_tag(root)).m_children.back();
      };
      auto get_rectangle = [&] (const NodeId& root) {
        return document.get(get_tag(root)).m_children.front();
      };
      auto set_text = [&] (const NodeId& root, const std::u16string& content) {
        auto label = get_label(root);
        run(label,
          std::make_unique<EditTextCommand>(label, make_text(content)));
      };
      auto get_text = [&] (const NodeId& root) {
        return *resolve_node(document, get_label(root)).get_text()->m_content;
      };
      set_text(row, u"Changed");
      history.execute(std::make_unique<AddStateCommand>(
        component, "Hover State", StateKind::HOVER));
      set_text(row, u"Hover");
      auto rectangle = get_rectangle(row);
      run(rectangle, make_fill(rectangle, make_color(0, 126, 0)));
      run(row, std::make_unique<SetInstanceStateCommand>(
        std::vector{row}, StateId()));
      auto hover = document.get_resources().m_components.at(component).
        m_states.front().m_tree;
      auto copy = add_instance(history, component, parts.m_artboard, 20, 200);
      auto other = add_instance(history, component, parts.m_artboard, 20, 300);
      set_text(copy, u"Own");
      {
        auto transaction = Transaction(document);
        for(auto& root : {hover, copy}) {
          materialize_references(
            document, transaction, std::vector{get_tag(root)});
          auto group = *document.get(get_tag(root)).get_group();
          if(is_unlinked) {
            auto sync_map = SyncMap();
            for(auto& entry : group.m_component_instance->m_sync_map) {
              sync_map.emplace(entry.first, generate_node_id());
            }
            group.m_component_instance->m_sync_map = std::move(sync_map);
          }
          if(is_unlinked && root == hover) {
            auto& names = group.m_component_instance->m_overrides.
              m_properties.at(get_label(root));
            REQUIRE(std::erase_if(names, [] (const auto& name) {
              return name.starts_with("text");
            }) != 0);
          }
          transaction.replace_payload(get_tag(root), std::move(group));
        }
        transaction.commit();
      }
      auto get_color = [&] (const NodeId& root) {
        return get_fill(document, get_rectangle(root));
      };
      auto color = get_color(hover);
      REQUIRE(color != get_color(row));
      auto before = take_snapshot(document);
      REQUIRE(get_text(hover) == u"Hover");
      auto target = get_tag(row);
      run(target,
        std::make_unique<ResetOverridesCommand>(std::vector{target}));
      auto require_reset = [&] {
        REQUIRE(get_text(row) == u"OK");
        REQUIRE(get_text(other) == u"OK");
        REQUIRE(get_text(hover) == (is_unlinked ? u"OK" : u"Hover"));
        REQUIRE(get_text(copy) == u"Own");
        REQUIRE(get_color(hover) == color);
        REQUIRE(get_color(copy) == get_color(row));
      };
      require_reset();
      require_xd_form(document);
      REQUIRE(history.undo());
      REQUIRE(take_snapshot(document) == before);
      REQUIRE(history.redo());
      require_reset();
    }
  }

  TEST_CASE("partly_styled_text") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto copy = find_copy(document, instance,
      get_master_node(document, parts.m_group, parts.m_label));
    auto style = TextStyleEdit();
    style.m_size = 20;
    style.m_color = make_color(0, 255, 0);
    edit(history, copy,
      std::make_unique<SetTextStyleCommand>(copy, TextRange(0, 1), style));
    auto get_runs = [&] {
      return document.get(copy).get_text()->m_runs;
    };
    auto runs = get_runs();
    REQUIRE(runs.size() == 2);
    REQUIRE(runs[0].m_style.m_font.m_size == 20);
    REQUIRE(runs[0].m_style.m_color == make_color(0, 255, 0));
    auto require_changed =
      [&] (std::unique_ptr<Command> command, const auto& change) {
        auto before = runs;
        history.execute(std::move(command));
        for(auto& run : runs) {
          change(run.m_style);
        }
        REQUIRE(get_runs() == runs);
        REQUIRE(history.undo());
        REQUIRE(get_runs() == before);
        REQUIRE(history.redo());
        REQUIRE(get_runs() == runs);
        require_xd_form(document);
      };
    auto apply = [&] (auto edit) {
      return std::make_unique<SetTextStyleCommand>(
        std::vector{parts.m_label}, edit);
    };
    auto underline = TextStyleEdit();
    underline.m_is_underlined = true;
    require_changed(apply(underline), [] (auto& style) {
      style.m_is_underlined = true;
    });
    auto paragraph = ParagraphStyleEdit();
    paragraph.m_line_height = 30.0;
    require_changed(std::make_unique<SetParagraphStyleCommand>(
      std::vector{parts.m_label}, paragraph), [] (auto&) {});
    auto stroke = StrokeEdit();
    stroke.m_width = 2;
    require_changed(std::make_unique<SetStrokeCommand>(
      std::vector{parts.m_label}, stroke), [] (auto&) {});
    require_changed(
      make_fill(parts.m_label, make_color(0, 0, 255)), [] (auto& style) {
        style.m_color = make_color(0, 0, 255);
      });
    auto size =
      document.get(parts.m_label).get_text()->m_base_style.m_font.m_size;
    auto part = TextStyleEdit();
    part.m_size = 30;
    require_changed(std::make_unique<SetTextStyleCommand>(
      parts.m_label, TextRange(1, 2), part), [] (auto&) {});
    part.m_size = size;
    require_changed(apply(part), [&] (auto& style) {
      style.m_font.m_size = size;
    });
    edit(history, copy,
      std::make_unique<SetTextStyleCommand>(copy, TextRange(0, 1), style));
    runs = get_runs();
    auto rewrite = [&] (const std::u16string& content) {
      auto text = *document.get(parts.m_label).get_text();
      text.m_content = Shared(content);
      text.m_runs = std::vector{TextRun(content.size(), text.m_base_style)};
      return std::make_unique<EditTextCommand>(parts.m_label, text);
    };
    auto require_length = [&] (std::size_t length) {
      runs[1].m_length = length;
      REQUIRE(get_runs() == runs);
      require_xd_form(document);
    };
    history.execute(rewrite(u"Cancel"));
    require_length(5);
    REQUIRE(history.undo());
    require_length(1);
    REQUIRE(history.redo());
    require_length(5);
    history.seal();
    history.execute(rewrite(u"B"));
    REQUIRE(get_runs() == std::vector{runs[0]});
    require_xd_form(document);
    history.merge(rewrite(u"Back"));
    require_length(3);
    REQUIRE(history.undo());
    require_length(5);
    REQUIRE(history.redo());
    require_length(3);
    history.seal();
    history.execute(rewrite(u"B"));
    REQUIRE(get_runs() == std::vector{runs[0]});
    REQUIRE(history.undo());
    require_length(3);
    REQUIRE(history.redo());
    REQUIRE(get_runs() == std::vector{runs[0]});
  }

  TEST_CASE("partly_styled_text_in_repeat_grid") {
    auto grid = GridCopy(false);
    auto& document = grid.m_document;
    auto labels = grid.get_layers(grid.m_copy, 2);
    auto style = TextStyleEdit();
    style.m_size = 20;
    edit(grid.m_history, labels[1],
      std::make_unique<SetTextStyleCommand>(labels[1], TextRange(0, 1), style));
    labels = grid.get_layers(grid.m_copy, 2);
    auto main = grid.get_layers(grid.m_main, 2)[1];
    auto collect_own = [&] {
      auto own = std::vector<std::pair<bool, std::vector<std::string>>>();
      for(auto& id : labels) {
        own.emplace_back(!document.get(id).get_reference(),
          get_overridden(document, grid.m_copy, id));
      }
      return own;
    };
    auto own = collect_own();
    auto require_runs = [&] {
      REQUIRE(grid.get_layers(grid.m_copy, 2) == labels);
      REQUIRE(collect_own() == own);
      auto mains = grid.get_layers(grid.m_main, 2);
      for(auto i = std::size_t(0); i != labels.size(); ++i) {
        CAPTURE(i);
        auto text = *resolve_node(document, labels[i]).get_text();
        auto main_text = *resolve_node(document, mains[i]).get_text();
        REQUIRE(*text.m_content == *main_text.m_content);
        REQUIRE(text.m_base_style == main_text.m_base_style);
        REQUIRE(text.m_paragraph_style == main_text.m_paragraph_style);
        if(i != 1) {
          REQUIRE(text.m_runs == main_text.m_runs);
          continue;
        }
        REQUIRE(text.m_runs.size() == 2);
        REQUIRE(text.m_runs[0].m_length == 1);
        REQUIRE(text.m_runs[1].m_length == text.m_content->size() - 1);
        auto expected = main_text.m_base_style;
        REQUIRE(text.m_runs[1].m_style == expected);
        expected.m_font.m_size = 20;
        REQUIRE(text.m_runs[0].m_style == expected);
      }
      require_xd_form(document);
    };
    require_runs();
    auto paragraph = ParagraphStyleEdit();
    paragraph.m_line_height = 30.0;
    auto commands = std::vector<std::unique_ptr<Command>>();
    commands.push_back(make_fill(main, make_color(0, 0, 255)));
    commands.push_back(std::make_unique<SetParagraphStyleCommand>(
      std::vector{main}, paragraph));
    auto text = *resolve_node(document, main).get_text();
    text.m_content = Shared<std::u16string>(u"Longer");
    text.m_base_style.m_color = make_color(0, 0, 255);
    text.m_style.m_fill = SolidFill(text.m_base_style.m_color);
    text.m_paragraph_style.m_line_height = 30.0;
    text.m_runs.clear();
    commands.push_back(std::make_unique<EditTextCommand>(main, text));
    for(auto& command : commands) {
      edit(grid.m_history, main, std::move(command));
      require_runs();
      REQUIRE(grid.m_history.undo());
      require_runs();
      REQUIRE(grid.m_history.redo());
      require_runs();
    }
  }

  TEST_CASE("text_override") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto master_label =
      get_master_node(document, parts.m_group, parts.m_label);
    auto copy = find_copy(document, instance, master_label);
    auto text = make_text(u"Cancel");
    edit(history, copy, std::make_unique<EditTextCommand>(copy, text));
    auto overridden = get_overridden(document, instance, copy);
    REQUIRE(std::find(overridden.begin(), overridden.end(), "text") !=
      overridden.end());
    history.execute(make_fill(parts.m_label, make_color(0, 0, 255)));
    auto& label = *document.get(copy).get_text();
    REQUIRE(*label.m_content == u"Cancel");
    REQUIRE(label.m_runs.front().m_style.m_color == make_color(0, 0, 255));
    REQUIRE(*resolve_node(document, master_label).get_text()->m_content ==
      u"OK");
  }

  TEST_CASE("referenced_background_covers_own_text") {
    for(auto is_hidden : {false, true}) {
      auto document = Document();
      auto view = NodeId();
      auto label = NodeId();
      {
        auto transaction = Transaction(document);
        view = transaction.append(NodeId(), make_header("View"), Group());
        transaction.append(view, make_header("Base",
          make_translation(0, 200)), make_rectangle_shape(300, 20));
        auto group = Group();
        group.m_padding = Padding(Margins(9, 8, 9, 8), true, true);
        label = transaction.append(
          view, make_header("Label", make_translation(30, 40)), group);
        transaction.append(label, make_header("Container"),
          make_rectangle_shape(116, 58));
        transaction.append(label, make_header("Text", make_translation(8, 9)),
          make_text(u"10"));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      make_component(history, label);
      auto component = make_component(history, view);
      auto copy = add_instance(history, component, NodeId(), 0, 300);
      auto nested = document.get_children(copy)[1];
      auto own = document.get_children(nested)[1];
      auto text = *resolve_node(document, own).get_text();
      edit(history, copy, make_bounds_command(document, copy,
        Rect(0, 300, 400, 220), estimate_text_bounds));
      for(auto width : {90, 100}) {
        text.m_frame = AreaFrame(Size(width, 40));
        edit(history, own, std::make_unique<EditTextCommand>(own, text));
      }
      if(is_hidden) {
        edit(history, nested, std::make_unique<SetVisibilityCommand>(
          std::vector{nested}, false));
      }
      refer(document, document.get_children(nested).front());
      auto measure = [&] {
        auto bounds = std::vector<Rect>();
        for(auto& layer : document.get_children(nested)) {
          bounds.push_back(*get_world_bounds(document, layer));
        }
        return bounds;
      };
      auto before = measure();
      auto layers = document.get_children(label);
      edit(history, layers.front(),
        std::make_unique<TranslateCommand>(layers, Point(-60, -90)));
      REQUIRE(measure() == before);
      history.undo();
      REQUIRE(measure() == before);
      history.redo();
      REQUIRE(measure() == before);
    }
  }

  TEST_CASE("main_structure") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto& master = document.get_resources().m_components.at(component).
      m_master;
    auto command = require_undoable(history,
      std::make_unique<InsertNodeCommand>("Rectangle", parts.m_group,
        make_header("Dot"), make_rectangle_shape(4, 4)));
    auto dot = static_cast<const InsertNodeCommand&>(*command).get_node();
    REQUIRE(document.get(master).m_children.size() == 3);
    auto master_dot = get_master_node(document, parts.m_group, dot);
    REQUIRE(document.get(master).m_children.back() == master_dot);
    auto& children = document.get(instance).m_children;
    REQUIRE(children.size() == 3);
    REQUIRE(document.get(children.back()).get_reference()->m_source ==
      master_dot);
    require_undoable(
      history, std::make_unique<DeleteCommand>(std::vector{dot}));
    REQUIRE(document.get(master).m_children.size() == 2);
    REQUIRE(!document.find(master_dot));
    REQUIRE(document.get(instance).m_children.size() == 2);
  }

  TEST_CASE("instance_structure") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto master_rectangle =
      get_master_node(document, parts.m_group, parts.m_rectangle);
    auto copy = find_copy(document, instance, master_rectangle);
    edit(history, copy, make_fill(copy, make_color(0, 255, 0)));
    REQUIRE(get_role(document, instance).m_overrides.m_properties.contains(
      copy));
    history.execute(std::make_unique<DeleteCommand>(std::vector{copy}));
    auto& overrides = get_role(document, instance).m_overrides;
    REQUIRE(overrides.m_removed == std::vector{master_rectangle});
    REQUIRE(!overrides.m_properties.contains(copy));
    auto command = history.execute(std::make_unique<InsertNodeCommand>(
      "Rectangle", instance, make_header("Extra"),
      make_rectangle_shape(4, 4)));
    auto extra = static_cast<const InsertNodeCommand&>(*command).get_node();
    REQUIRE(get_role(document, instance).m_overrides.m_added ==
      std::vector{extra});
    history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
      parts.m_group, make_header("Dot"), make_rectangle_shape(4, 4)));
    auto& children = document.get(instance).m_children;
    REQUIRE(children.size() == 3);
    REQUIRE(std::find(children.begin(), children.end(), extra) !=
      children.end());
    history.execute(make_fill(parts.m_rectangle, make_color(0, 0, 255)));
    REQUIRE(find_copy(document, instance, master_rectangle).is_nil());
  }

  TEST_CASE("ungroup_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto commands = CommandRegistry();
    add_standard_commands(commands);
    add_component_commands(commands);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto other = add_instance(history, component, parts.m_artboard, 200, 100);
    REQUIRE(commands.make("object.ungroup", document,
      std::vector{instance, other})->get_label() == "Ungroup Components");
    auto command = commands.make("object.ungroup", document,
      std::vector{instance});
    REQUIRE(command);
    REQUIRE(command->get_label() == "Ungroup Component");
    auto children = document.get(instance).m_children;
    auto recorded = require_undoable(history, std::move(command));
    REQUIRE(recorded->get_selection() == children);
    REQUIRE(!document.find(instance));
    for(auto& child : children) {
      auto& node = document.get(child);
      REQUIRE(node.m_parent == parts.m_artboard);
      REQUIRE(!node.get_reference());
    }
    REQUIRE(get_fill(document, children.front()) == make_color(255, 0, 0));
    REQUIRE(document.get(children.front()).m_header.m_transform ==
      make_translation(200, 20));
    REQUIRE(document.get(children.back()).m_header.m_transform ==
      make_translation(210, 25));
    REQUIRE(!commands.make("object.ungroup_component", document, children));
  }

  TEST_CASE("ungroup_layers") {
    enum class Kind {
      GROUP,
      MASK,
      COMPOUND,
      GRID,
      INSTANCE
    };
    for(auto kind : {Kind::GROUP, Kind::MASK, Kind::COMPOUND, Kind::GRID,
        Kind::INSTANCE}) {
      CAPTURE(static_cast<int>(kind));
      auto document = Document();
      auto parts = build_parts(document);
      auto history = History(document);
      auto commands = CommandRegistry();
      add_standard_commands(commands);
      add_component_commands(commands);
      auto nodes = std::vector{parts.m_rectangle, parts.m_label};
      auto inner = NodeId();
      auto label = std::string("Ungroup");
      if(kind == Kind::COMPOUND) {
        auto dot = history.execute(std::make_unique<InsertNodeCommand>(
          "Rectangle", parts.m_group, make_header("Dot"),
          make_rectangle_shape(90, 10)));
        auto made = history.execute(std::make_unique<BooleanCommand>(
          std::vector{parts.m_rectangle,
            static_cast<const InsertNodeCommand&>(*dot).get_node()},
          CompoundOperation::UNION));
        inner = made->get_selection()->front();
      } else if(kind == Kind::GRID) {
        inner = history.execute(std::make_unique<RepeatGridCommand>(nodes))->
          get_selection()->front();
        label = "Ungroup Grid";
      } else {
        inner = history.execute(std::make_unique<GroupCommand>(nodes))->
          get_selection()->front();
      }
      if(kind == Kind::MASK) {
        auto transaction = Transaction(document);
        auto group = Group();
        auto mask = MaskShape();
        mask.m_id = generate_node_id();
        mask.m_geometry = make_rectangle_shape(60, 20).m_geometry;
        group.m_mask = Mask(std::vector{mask});
        transaction.replace_payload(inner, group);
        transaction.commit();
        label = "Ungroup Mask";
      } else if(kind == Kind::INSTANCE) {
        auto nested = inner;
        make_component(history, nested);
        inner = nested;
        label = "Ungroup Component";
      }
      auto component = make_component(history, parts.m_group);
      auto first = add_instance(history, component, parts.m_artboard, 200, 20);
      auto second =
        add_instance(history, component, parts.m_artboard, 200, 100);
      auto get_bounds = [&] (const NodeId& id) {
        return *get_world_bounds(document, id);
      };
      auto bounds = std::vector{get_bounds(parts.m_group),
        get_bounds(first), get_bounds(second)};
      auto count = document.get(first).m_children.size();
      auto ungroup = [&] (const NodeId& instance) {
        auto& children = document.get(instance).m_children;
        auto child = *std::find_if(children.begin(), children.end(),
          [&] (const auto& id) {
            auto& node = resolve_node(document, id);
            return node.get_group() || node.get_shape() &&
              std::holds_alternative<CompoundShape>(
                node.get_shape()->m_geometry);
          });
        auto command = commands.make(
          "object.ungroup", document, std::vector{child});
        REQUIRE(command);
        REQUIRE(command->get_label() == label);
        REQUIRE(require_undoable(history, std::move(command)));
      };
      auto is_ungrouped = [&] (const NodeId& instance) {
        auto& children = document.get(instance).m_children;
        if(kind == Kind::GRID) {
          auto& node = resolve_node(document, children.front());
          return !node.get_group()->m_repeat_grid;
        }
        return children.size() > count;
      };
      auto require_bounds = [&] {
        REQUIRE(get_bounds(parts.m_group) == bounds[0]);
        REQUIRE(get_bounds(first) == bounds[1]);
        REQUIRE(get_bounds(second) == bounds[2]);
      };
      ungroup(first);
      REQUIRE(is_ungrouped(first));
      REQUIRE(!is_ungrouped(second));
      REQUIRE(!is_ungrouped(parts.m_group));
      if(kind != Kind::MASK) {
        require_bounds();
      }
      history.undo();
      ungroup(parts.m_group);
      REQUIRE(is_ungrouped(parts.m_group));
      REQUIRE(is_ungrouped(first));
      REQUIRE(is_ungrouped(second));
      if(kind != Kind::MASK) {
        require_bounds();
      }
    }
  }

  TEST_CASE("ungroup_stack_item") {
    for(auto is_root : {false, true}) {
      CAPTURE(is_root);
      for(auto position : {0, 1, 2}) {
        CAPTURE(position);
        auto document = Document();
        auto parts = build_parts(document);
        auto history = History(document);
        auto list = NodeId();
        {
          auto transaction = Transaction(document);
          auto stack = Group();
          stack.m_stack = Stack();
          list = transaction.append(parts.m_group, make_header("List"), stack);
          for(auto i = 0; i != 3; ++i) {
            auto header =
              make_header("Item", make_translation(0, 100 - 50 * i));
            auto item = NodeId();
            if(i == position) {
              item = transaction.append(list, header, Group());
              transaction.append(
                item, make_header("Box"), make_rectangle_shape(40, 20));
              transaction.append(item, make_header("Mark",
                make_translation(8, 25)), make_rectangle_shape(10, 15));
            } else {
              item =
                transaction.append(list, header, make_rectangle_shape(40, 40));
            }
            if(i != 0) {
              stack.m_stack->m_spacing.emplace(item, 10);
            }
          }
          transaction.replace_payload(list, stack);
          transaction.commit();
        }
        auto group = is_root ? list : parts.m_group;
        auto component = make_component(history, group);
        history.execute(
          std::make_unique<DeleteCommand>(std::vector{group}));
        history.execute(std::make_unique<RestoreMainComponentCommand>(
          component, make_translation(20, 20)));
        auto main = find_main_component(document, component);
        auto find_list = [&] (const NodeId& root) {
          return is_root ? root : document.get(root).m_children.back();
        };
        list = find_list(main);
        REQUIRE((is_root || document.get(list).get_reference()));
        auto item = document.get(list).m_children[position];
        REQUIRE(document.get(item).get_reference());
        history.execute(
          std::make_unique<UngroupCommand>(std::vector{item}));
        auto get_places = [&] (const NodeId& root) {
          auto places = std::vector<Rect>();
          for(auto& child : document.get(find_list(root)).m_children) {
            auto bounds = *get_local_bounds(document, child);
            places.push_back(get_transform(document, child).map(bounds));
          }
          return places;
        };
        auto places = get_places(main);
        REQUIRE(places.size() == 4);
        REQUIRE(places[position] == Rect(8, 125 - 50 * position, 10, 15));
        REQUIRE(places[position + 1] ==
          Rect(0, 100 - 50 * position, 40, 20));
        REQUIRE(places == get_places(
          document.get_resources().m_components.at(component).m_master));
      }
    }
  }

  TEST_CASE("delete_emptied_group") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto inner = history.execute(std::make_unique<GroupCommand>(
      std::vector{parts.m_label}))->get_selection()->front();
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto count = document.get(instance).m_children.size();
    require_undoable(history,
      std::make_unique<DeleteCommand>(std::vector{parts.m_label}, true));
    REQUIRE(!document.find(inner));
    REQUIRE(document.get(instance).m_children.size() == count - 1);
    history.undo();
    auto copy = find_copy(
      document, instance, get_master_node(document, parts.m_group, inner));
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{copy}, "Edit"));
    auto label = document.get(copy).m_children.front();
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{label}, true));
    REQUIRE(!document.find(copy));
    REQUIRE(document.find(inner));
    REQUIRE(document.get(instance).m_children.size() == count - 1);
    REQUIRE(!get_role(document, instance).m_overrides.m_removed.empty());
    history.undo();
    REQUIRE(document.find(copy));
  }

  TEST_CASE("delete_emptied_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto layers = document.get(parts.m_group).m_children;
    require_undoable(history,
      std::make_unique<DeleteCommand>(layers, true));
    REQUIRE(!document.find(parts.m_group));
    REQUIRE(!document.find(instance));
    REQUIRE(!document.get_resources().m_components.contains(component));
    REQUIRE(document.find(parts.m_artboard));
    history.undo();
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{parts.m_group}, state));
    layers = document.get(parts.m_group).m_children;
    require_undoable(history,
      std::make_unique<DeleteCommand>(layers, true));
    REQUIRE(!document.find(parts.m_group));
    REQUIRE(document.find(instance));
    REQUIRE(document.get_resources().m_components.at(component).
      m_states.empty());
  }

  TEST_CASE("background_moved_out_of_group_with_references") {
    for(auto [is_stack, is_referenced] : {std::pair(false, false),
        std::pair(false, true), std::pair(true, false),
        std::pair(true, true)}) {
      auto before = std::vector{Rect(0, 0, 88, 32), Rect(8, 10, 72, 11),
        Rect(11, 9, 3, 3), Rect(37, 20, 3, 3)};
      auto after = std::vector{
        Rect(0, 1, 72, 11), Rect(3, 0, 3, 3), Rect(29, 11, 3, 3)};
      if(is_stack) {
        before = std::vector{Rect(0, 0, 88, 35), Rect(8, 15, 72, 11),
          Rect(11, 12, 3, 3), Rect(37, 9, 3, 3)};
        after = std::vector{
          Rect(0, 6, 72, 11), Rect(3, 3, 3, 3), Rect(29, 0, 3, 3)};
      }
      auto document = Document();
      auto view = NodeId();
      auto chart = NodeId();
      {
        auto transaction = Transaction(document);
        view = transaction.append(NodeId(), make_header("View"), Group());
        auto group = Group();
        if(is_stack) {
          group.m_stack = Stack(Orientation::VERTICAL);
          group.m_stack->m_padding = Margins(9, 8, 9, 8);
          group.m_stack->m_has_background = true;
        } else {
          group.m_padding = Padding(Margins(9, 8, 9, 8), true, true);
        }
        chart = transaction.append(
          view, make_header("Chart", make_translation(30, 40)), group);
        for(auto& box : before) {
          transaction.append(chart,
            make_header("Layer", make_translation(box.m_x, box.m_y)),
            make_rectangle_shape(box.m_width, box.m_height));
        }
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, view);
      auto copy = add_instance(history, component, NodeId(), 0, 300);
      auto nested = document.get_children(copy).front();
      auto line = document.get_children(nested)[1];
      auto stroke = StrokeEdit();
      stroke.m_width = 1;
      edit(history, line, std::make_unique<SetStrokeCommand>(
        std::vector{line}, stroke));
      if(is_referenced) {
        for(auto& layer : std::vector(document.get_children(chart))) {
          refer(document, layer);
        }
        refer_with_layers(document, chart);
      }
      auto measure = [&] (const NodeId& id) {
        auto bounds = std::vector<Rect>();
        auto frame = *get_world_bounds(document, id);
        for(auto& layer : document.get_children(id)) {
          auto box = *get_world_bounds(document, layer);
          bounds.push_back(Rect(box.m_x - frame.m_x, box.m_y - frame.m_y,
            box.m_width, box.m_height));
        }
        return bounds;
      };
      REQUIRE(measure(chart) == before);
      REQUIRE(measure(nested) == before);
      auto background = document.get_children(chart).front();
      edit(history, background, std::make_unique<ReparentCommand>(
        std::vector{background}, view, 0));
      REQUIRE(measure(chart) == after);
      REQUIRE(measure(document.get_children(copy).back()) == after);
      history.undo();
      REQUIRE(measure(chart) == before);
      REQUIRE(measure(nested) == before);
      history.redo();
      REQUIRE(measure(chart) == after);
      REQUIRE(measure(document.get_children(copy).back()) == after);
    }
  }

  TEST_CASE("own_padding_kept_when_main_background_and_content_move") {
    for(auto [is_placed, is_overflowing, is_framed] : {
        std::tuple(false, false, false), std::tuple(true, false, false),
        std::tuple(true, true, false), std::tuple(false, true, true)}) {
      CAPTURE(is_placed);
      CAPTURE(is_overflowing);
      auto document = Document();
      auto view = NodeId();
      auto button = NodeId();
      {
        auto transaction = Transaction(document);
        view = transaction.append(NodeId(), make_header("View"), Group());
        transaction.append(view, make_header("Panel",
          make_translation(0, 70)), make_rectangle_shape(280, 148));
        auto group = Group();
        group.m_padding = Padding(Margins(8, 70, 14, 70), true, true);
        button = transaction.append(view, make_header("Button"), group);
        transaction.append(button, make_header("Box"),
          make_rectangle_shape(280, 70));
        auto content = transaction.append(
          button, make_header("Content", make_translation(70, 8)), Group());
        transaction.append(
          content, make_header("Icon"), make_rectangle_shape(120, 48));
        transaction.append(content, make_header("Arrow",
          make_translation(129, 23)), make_rectangle_shape(11, 7));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, view);
      auto copy = add_instance(history, component, NodeId(), 0, 300);
      auto nested = document.get_children(copy).back();
      auto content = document.get_children(nested).back();
      auto arrow = document.get_children(content).back();
      edit(history, arrow, std::make_unique<SetVisibilityCommand>(
        std::vector{arrow}, false));
      for(auto side : {PaddingSide::LEFT, PaddingSide::RIGHT}) {
        edit(history, nested, std::make_unique<SetPaddingValueCommand>(
          std::vector{nested}, side, 80, estimate_text_bounds));
      }
      if(is_overflowing) {
        auto panel = document.get_children(copy).front();
        edit(history, panel, std::make_unique<SetVisibilityCommand>(
          std::vector{panel}, false));
        edit(history, panel, std::make_unique<TranslateCommand>(
          std::vector{panel}, Point(10, 0)));
        auto role = get_role(document, copy);
        role.m_overflow = Margins(0, -10, -148, 10);
        role.m_size = Size(280, 70);
        auto group = *document.get(copy).get_group();
        group.m_component_instance = role;
        auto transaction = Transaction(document);
        transaction.replace_payload(copy, group);
        transaction.commit();
      }
      if(is_placed) {
        refer_with_layers(document, content);
        auto transaction = Transaction(document);
        auto reference = *document.get(content).get_reference();
        reference.m_transform = make_translation(80, 8);
        transaction.replace_payload(content, reference);
        auto header =
          document.get(document.get_children(nested).front()).m_header;
        header.m_transform = Matrix();
        transaction.replace_header(header);
        transaction.commit();
      }
      if(is_framed) {
        refer_with_layers(document, content);
        auto transaction = Transaction(document);
        auto reference = *document.get(content).get_reference();
        reference.m_transform = std::nullopt;
        transaction.replace_payload(content, reference);
        for(auto& id : {nested, document.get_children(nested).front()}) {
          auto header = document.get(id).m_header;
          header.m_transform = make_translation(id == nested ? 10 : -10, 0);
          transaction.replace_header(header);
        }
        transaction.commit();
      }
      auto measure = [&] {
        auto bounds = std::vector<Rect>();
        for(auto& layer : document.get_children(nested)) {
          bounds.push_back(*get_world_bounds(document, layer));
        }
        return bounds;
      };
      auto left = is_placed || is_framed ? 0 : -10;
      auto before = std::vector{
        Rect(left, 300, 280, 70), Rect(left + 80, 308, 120, 48)};
      auto after = std::vector{
        Rect(left + 7, 303, 280, 70), Rect(left + 87, 311, 120, 48)};
      REQUIRE(measure() == before);
      if(is_overflowing && !is_framed) {
        after = {Rect(left - 3, 303, 280, 70), Rect(left + 77, 311, 120, 48)};
      }
      auto layers = document.get_children(button);
      edit(history, layers.front(),
        std::make_unique<TranslateCommand>(layers, Point(7, 3)));
      REQUIRE(measure() == after);
      auto& padding = resolve_node(document, nested).get_group()->m_padding;
      REQUIRE(padding->m_padding == Margins(8, 80, 14, 80));
      history.undo();
      REQUIRE(measure() == before);
      history.redo();
      REQUIRE(measure() == after);
    }
  }

  TEST_CASE("nested_background_moved_out") {
    auto document = Document();
    auto artboard = NodeId();
    auto split = NodeId();
    auto panel = NodeId();
    auto tags = NodeId();
    {
      auto transaction = Transaction(document);
      auto board = Artboard();
      board.m_frame = Rect(0, 0, 600, 400);
      artboard = transaction.append(NodeId(), make_header("Artboard"), board);
      auto button = Group();
      button.m_stack = Stack(Orientation::HORIZONTAL);
      button.m_stack->m_padding = Margins(0, 5, 0, 5);
      button.m_stack->m_has_background = true;
      split = transaction.append(artboard,
        make_header("Split", make_translation(10, 300)), button);
      transaction.append(split, make_header("Container"),
        make_rectangle_shape(50, 18));
      transaction.append(split, make_header("Label",
        make_translation(5, 0)), make_rectangle_shape(40, 18));
      panel = transaction.append(artboard,
        make_header("Panel", make_translation(10, 10)), Group());
      auto row = Group();
      row.m_stack = Stack(Orientation::HORIZONTAL);
      tags = transaction.append(panel, make_header("Tags"), row);
      transaction.append(tags, make_header("End",
        make_translation(60, 0)), make_rectangle_shape(20, 18));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto inner = make_component(history, split);
    auto instance = add_instance(history, inner, tags, 0, 0);
    {
      auto transaction = Transaction(document);
      transaction.move(instance, tags, 1);
      auto payload = *document.get(tags).get_group();
      payload.m_stack->m_spacing.emplace(instance, 10);
      transaction.replace_payload(tags, payload);
      transaction.commit();
    }
    auto outer = make_component(history, panel);
    auto master = document.get_resources().m_components.at(outer).m_master;
    auto copy = get_master_node(document, panel, instance);
    auto end = document.get(tags).m_children.front();
    auto background = document.get(instance).m_children.front();
    edit(history, background, std::make_unique<ReparentCommand>(
      std::vector{background}, panel, 0));
    auto master_end = get_master_node(document, panel, end);
    REQUIRE(!document.get(copy).get_group()->m_stack->m_has_background);
    REQUIRE(document.find(master));
    REQUIRE(get_transform(document, master_end) ==
      get_transform(document, end));
    REQUIRE(get_transform(document, copy) ==
      get_transform(document, instance));
  }

  TEST_CASE("nested_background_grouped") {
    auto document = Document();
    auto artboard = NodeId();
    auto split = NodeId();
    auto panel = NodeId();
    auto tags = NodeId();
    {
      auto transaction = Transaction(document);
      auto board = Artboard();
      board.m_frame = Rect(0, 0, 600, 400);
      artboard = transaction.append(NodeId(), make_header("Artboard"), board);
      auto button = Group();
      button.m_stack = Stack(Orientation::HORIZONTAL);
      button.m_stack->m_padding = Margins(0, 5, 0, 5);
      button.m_stack->m_has_background = true;
      split = transaction.append(artboard,
        make_header("Split", make_translation(10, 300)), button);
      transaction.append(split, make_header("Container"),
        make_rectangle_shape(64, 18));
      transaction.append(split, make_header("Delete",
        make_translation(44, 0)), make_rectangle_shape(20, 18));
      transaction.append(split, make_header("Label",
        make_translation(5, 0)), make_rectangle_shape(40, 18));
      panel = transaction.append(artboard,
        make_header("Panel", make_translation(10, 10)), Group());
      auto row = Group();
      row.m_stack = Stack(Orientation::HORIZONTAL);
      tags = transaction.append(panel, make_header("Tags"), row);
      transaction.append(tags, make_header("End",
        make_translation(70, 0)), make_rectangle_shape(20, 18));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto inner = make_component(history, split);
    auto instance = add_instance(history, inner, tags, 0, 0);
    {
      auto transaction = Transaction(document);
      transaction.move(instance, tags, 1);
      auto payload = *document.get(tags).get_group();
      payload.m_stack->m_spacing.emplace(instance, 10);
      transaction.replace_payload(tags, payload);
      transaction.commit();
    }
    auto outer = make_component(history, panel);
    auto other = add_instance(history, outer, artboard, 10, 200);
    auto children = document.get(instance).m_children;
    edit(history, children[0], std::make_unique<GroupCommand>(
      std::vector{children[0], children[1]}));
    auto copy = find_copy(
      document, other, get_master_node(document, panel, instance));
    REQUIRE(document.find(copy));
    require_alike(document, instance, copy);
  }

  TEST_CASE("missing_override_layers") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    history.execute(std::make_unique<GroupCommand>(
      std::vector{parts.m_rectangle, parts.m_label}));
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto group = document.get(instance).m_children.front();
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{group}, "Edit"));
    auto children = document.get(group).m_children;
    edit(history, children[0], make_fill(children[0], make_color(0, 0, 255)));
    REQUIRE(!get_overridden(document, instance, children[0]).empty());
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{children[1]}));
    REQUIRE(get_role(document, instance).m_overrides.m_owners.size() == 1);
    history.execute(std::make_unique<ReparentCommand>(
      std::vector{children[0]}, parts.m_artboard, 0));
    REQUIRE(get_overridden(document, instance, children[0]).empty());
    history.undo();
    REQUIRE(!get_overridden(document, instance, children[0]).empty());
    history.execute(std::make_unique<UngroupCommand>(std::vector{
      document.get(parts.m_group).m_children.front()}));
    REQUIRE(!document.find(group));
    REQUIRE(get_role(document, instance).m_overrides.m_owners.empty());
  }

  TEST_CASE("duplicate_main_reference") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{parts.m_group}, component));
    REQUIRE(document.get(parts.m_rectangle).get_reference());
    auto master = document.get_resources().m_components.at(component).
      m_master;
    require_undoable(history,
      std::make_unique<DuplicateCommand>(std::vector{parts.m_rectangle}));
    REQUIRE(document.get(parts.m_group).m_children.size() == 3);
    REQUIRE(document.get(master).m_children.size() == 3);
  }

  TEST_CASE("many_ungrouped_layers") {
    constexpr auto COUNT = 1200;
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto group = NodeId();
    {
      auto transaction = Transaction(document);
      group = transaction.append(parts.m_group,
        make_header("Dots", make_translation(5, 5)), Group());
      for(auto i = 0; i != COUNT; ++i) {
        transaction.append(group, make_header("Dot",
          make_translation(i % 40, i / 40)), make_rectangle_shape(1, 1));
      }
      transaction.commit();
    }
    auto component = make_component(history, parts.m_group);
    auto plain = add_instance(history, component, parts.m_artboard, 200, 20);
    auto moved = add_instance(history, component, parts.m_artboard, 200, 100);
    auto get_dots = [&] (const NodeId& instance) {
      return document.get(document.get(instance).m_children.back()).m_children;
    };
    auto own = get_dots(moved)[7];
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{own}, Point(3, 50)));
    auto get_places = [&] (const std::vector<NodeId>& layers) {
      auto places = std::vector<Rect>();
      for(auto& layer : layers) {
        places.push_back(*get_world_bounds(document, layer));
      }
      return places;
    };
    auto main_places = get_places(get_dots(parts.m_group));
    auto plain_places = get_places(get_dots(plain));
    auto moved_places = get_places(get_dots(moved));
    require_undoable(
      history, std::make_unique<UngroupCommand>(std::vector{group}));
    auto get_layers = [&] (const NodeId& instance) {
      auto layers = document.get(instance).m_children;
      REQUIRE(layers.size() == COUNT + 2);
      layers.erase(layers.begin(), layers.begin() + 2);
      return layers;
    };
    REQUIRE(get_places(get_layers(parts.m_group)) == main_places);
    REQUIRE(get_places(get_layers(plain)) == plain_places);
    REQUIRE(get_layers(moved)[7] == own);
    auto places = get_places(get_layers(moved));
    places.erase(places.begin() + 7);
    moved_places.erase(moved_places.begin() + 7);
    REQUIRE(places == moved_places);
  }

  TEST_CASE("many_layers_edited_in_state") {
    constexpr auto COUNT = 50;
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    {
      auto transaction = Transaction(document);
      for(auto i = 0; i != COUNT; ++i) {
        transaction.append(parts.m_group, make_header("Dot",
          make_translation(i, 5)), make_rectangle_shape(1, 1));
      }
      transaction.commit();
    }
    auto component = make_component(history, parts.m_group);
    history.execute(std::make_unique<AddStateCommand>(
      component, "Active", StateKind::NEW));
    auto get_dots = [&] {
      auto dots = document.get(parts.m_group).m_children;
      dots.erase(dots.begin(), dots.begin() + 2);
      return dots;
    };
    auto get_fills = [&] {
      auto fills = std::vector<Color>();
      for(auto& dot : get_dots()) {
        fills.push_back(get_fill(document, dot));
      }
      return fills;
    };
    auto fills = get_fills();
    auto blue = std::vector<Color>(COUNT, make_color(0, 0, 255));
    REQUIRE(fills.size() == COUNT);
    REQUIRE(fills != blue);
    {
      auto commands = std::vector<std::unique_ptr<Command>>();
      for(auto& dot : get_dots()) {
        commands.push_back(make_fill(dot, make_color(0, 0, 255)));
      }
      require_undoable(history,
        std::make_unique<CompositeCommand>("Fill", std::move(commands)));
    }
    REQUIRE(get_fills() == blue);
    auto& state =
      document.get_resources().m_components.at(component).m_states.front();
    auto count = std::ranges::count_if(state.m_overrides.m_properties,
      [] (const auto& entry) {
        return entry.second == std::vector<std::string>{"fill"};
      });
    REQUIRE(count == COUNT);
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{parts.m_group}, StateId()));
    REQUIRE(get_fills() == fills);
  }

  TEST_CASE("ungroup_component_states") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    REQUIRE(document.find(scene.m_state_tree));
    require_undoable(history, std::make_unique<UngroupComponentCommand>(
      std::vector{scene.m_instance}));
    REQUIRE(!document.find(scene.m_instance));
    REQUIRE(!document.find(scene.m_state_tree));
  }

  TEST_CASE("reset_in_nested_main_reaches_states") {
    for(auto i = 0; i != 4; ++i) {
      auto is_padded = i % 2 == 1;
      auto is_changed = i / 2 == 1;
      CAPTURE(is_padded);
      CAPTURE(is_changed);
      auto document = Document();
      auto parts = build_parts(document);
      {
        auto transaction = Transaction(document);
        auto group = Group();
        if(is_padded) {
          group.m_padding = Padding();
          group.m_padding->m_is_content_aware = true;
          group.m_padding->m_has_background = true;
          group.m_padding->m_padding = Margins(5, 5, 5, 5);
        }
        auto layer = make_header("Icon", make_translation(-70, -30));
        layer.m_is_isolated = true;
        auto icon =
          transaction.append(parts.m_group, std::move(layer), group);
        transaction.append(icon, make_header("Plate",
          make_translation(70, 30)), make_rectangle_shape(16, 16));
        transaction.append(icon, make_header("Cross",
          make_translation(75, 35)), make_rectangle_shape(6, 6));
        auto header = make_header("Mark", make_translation(60, 5));
        header.m_is_visible = false;
        header.m_is_locked = true;
        header.m_opacity = 0.5;
        header.m_blend_mode = BlendMode::MULTIPLY;
        header.m_is_marked_for_export = true;
        header.m_aspect_lock = Size(8, 8);
        transaction.append(
          parts.m_group, std::move(header), make_rectangle_shape(8, 8));
        auto note = make_header("Note", make_translation(10, 20));
        note.m_is_visible = false;
        transaction.append(parts.m_group, std::move(note), make_text(u"Old"));
        transaction.commit();
      }
      auto history = History(document);
      auto run = [&] (const NodeId& id, std::unique_ptr<Command> command) {
        history.execute(
          make_instance_edit(document, std::vector{id}, std::move(command)));
      };
      auto cell = make_component(history, parts.m_group);
      auto row = add_instance(history, cell, parts.m_artboard, 200, 20);
      run(row, std::make_unique<GroupCommand>(std::vector{row}));
      row = document.get(row).m_parent;
      auto component = make_component(history, row);
      auto get_layers = [&] (const NodeId& root) {
        auto cell = document.get(root).m_children.front();
        auto icon = document.get(cell).m_children[2];
        return std::vector{icon, document.get(icon).m_children[0],
          document.get(icon).m_children[1], document.get(cell).m_children[3],
          document.get(cell).m_children[4]};
      };
      auto start = get_layers(row);
      run(start[0], std::make_unique<TranslateCommand>(
        std::vector{start[0]}, Point(70, 30), "Move"));
      auto inside = std::vector{start[1], start[2]};
      history.execute(make_instance_edit(document, inside,
        std::make_unique<TranslateCommand>(inside, Point(-70, -30), "Move")));
      run(start[0], std::make_unique<SetBlendModeCommand>(
        std::vector{start[0]}, BlendMode::NORMAL, false));
      auto mark = std::vector{start[3]};
      run(mark[0], std::make_unique<SetVisibilityCommand>(mark, true));
      run(mark[0], std::make_unique<SetLockCommand>(mark, false));
      run(mark[0], std::make_unique<SetOpacityCommand>(mark, 1));
      run(mark[0],
        std::make_unique<SetBlendModeCommand>(mark, BlendMode::NORMAL));
      run(mark[0], std::make_unique<SetExportMarkCommand>(mark, false));
      run(mark[0], std::make_unique<SetAspectLockCommand>(mark, false));
      auto note = std::vector{start[4]};
      run(note[0], std::make_unique<SetVisibilityCommand>(note, true));
      run(note[0],
        std::make_unique<EditTextCommand>(note[0], make_text(u"New")));
      auto state = static_cast<const AddStateCommand&>(*history.execute(
        std::make_unique<AddStateCommand>(
          component, "Hover", StateKind::HOVER))).get_state();
      if(is_changed) {
        history.execute(std::make_unique<SetInstanceStateCommand>(
          std::vector{row}, state));
        for(auto index : {2, 3}) {
          auto id = get_layers(row)[index];
          run(id, std::make_unique<SetOpacityCommand>(std::vector{id}, 0.25));
        }
      }
      history.execute(std::make_unique<SetInstanceStateCommand>(
        std::vector{row}, StateId()));
      auto page = add_instance(history, component, parts.m_artboard, 20, 250);
      run(page, std::make_unique<GroupCommand>(std::vector{page}));
      page = document.get(page).m_parent;
      auto pages = make_component(history, page);
      auto& components = document.get_resources().m_components;
      auto master = components.at(component).m_master;
      auto tree = components.at(component).m_states.front().m_tree;
      auto held =
        document.get(components.at(pages).m_master).m_children.front();
      {
        auto transaction = Transaction(document);
        materialize_references(
          document, transaction, std::vector{master, tree, held});
        transaction.commit();
      }
      auto plain = add_instance(history, component, parts.m_artboard, 20, 100);
      auto hovered =
        add_instance(history, component, parts.m_artboard, 20, 200);
      history.execute(std::make_unique<SetInstanceStateCommand>(
        std::vector{hovered}, state));
      auto require_layers = [&] (bool is_reset) {
        for(auto& root : {row, master, tree, plain, hovered, held,
            document.get(page).m_children.front()}) {
          CAPTURE(is_reset);
          CAPTURE(document.get(root).m_header.m_name);
          auto layers = get_layers(root);
          auto is_own = is_changed && (root == tree || root == hovered);
          auto offset = is_reset ? Point(70, 30) : Point(0, 0);
          REQUIRE(get_transform(document, layers[0]) ==
            make_translation(-offset.m_x, -offset.m_y));
          REQUIRE(resolve_node(document, layers[0]).m_header.m_is_isolated ==
            is_reset);
          REQUIRE(get_transform(document, layers[1]) ==
            make_translation(offset.m_x, offset.m_y));
          REQUIRE(get_transform(document, layers[2]) ==
            make_translation(offset.m_x + 5, offset.m_y + 5));
          REQUIRE(resolve_node(document, layers[2]).m_header.m_opacity ==
            (is_own ? 0.25 : 1));
          auto& header = resolve_node(document, layers[3]).m_header;
          REQUIRE(header.m_is_visible == !is_reset);
          REQUIRE(header.m_is_locked == is_reset);
          REQUIRE(header.m_opacity == (is_own ? 0.25 : is_reset ? 0.5 : 1));
          REQUIRE(header.m_blend_mode ==
            (is_reset ? BlendMode::MULTIPLY : BlendMode::NORMAL));
          REQUIRE(header.m_is_marked_for_export == is_reset);
          REQUIRE(!header.m_aspect_lock == !is_reset);
          auto& note = resolve_node(document, layers[4]);
          REQUIRE(note.m_header.m_is_visible == !is_reset);
          REQUIRE(
            *note.get_text()->m_content == (is_reset ? u"Old" : u"New"));
        }
        require_xd_form(document);
      };
      require_layers(false);
      auto target = document.get(row).m_children.front();
      run(target,
        std::make_unique<ResetOverridesCommand>(std::vector{target}));
      require_layers(true);
      REQUIRE(history.undo());
      require_layers(false);
      REQUIRE(history.redo());
      require_layers(true);
    }
  }

  TEST_CASE("reset_overrides") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto commands = CommandRegistry();
    add_component_commands(commands);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    REQUIRE(!commands.make("object.reset_main_state", document,
      std::vector{instance}));
    history.execute(
      std::make_unique<SetOpacityCommand>(std::vector{instance}, 0.5));
    REQUIRE(get_role(document, instance).m_is_name_inherited);
    history.execute(std::make_unique<RenameCommand>(instance, "Renamed"));
    REQUIRE(document.get(instance).m_header.m_has_custom_name);
    REQUIRE(!get_role(document, instance).m_is_name_inherited);
    REQUIRE(!commands.make("object.reset_main_state", document,
      std::vector{instance}));
    auto master_rectangle =
      get_master_node(document, parts.m_group, parts.m_rectangle);
    auto copy = find_copy(document, instance, master_rectangle);
    edit(history, copy, make_fill(copy, make_color(0, 255, 0)));
    REQUIRE(!commands.make("object.reset_main_state", document,
      std::vector{instance, parts.m_group}));
    auto command = commands.make("object.reset_main_state", document,
      std::vector{instance});
    REQUIRE(command);
    require_undoable(history, std::move(command));
    REQUIRE(history.get_undo_label() == "Reset to Main State");
    REQUIRE(get_role(document, instance).m_overrides == Overrides());
    REQUIRE(document.get(instance).m_header.m_opacity == 0.5);
    REQUIRE(document.get(instance).m_header.m_name == "Button");
    REQUIRE(document.get(instance).m_header.m_has_custom_name);
    REQUIRE(get_role(document, instance).m_is_name_inherited);
    REQUIRE(document.get(copy).get_reference());
    REQUIRE(get_fill(document, copy) == make_color(255, 0, 0));
    REQUIRE(!commands.make("object.reset_main_state", document,
      std::vector{parts.m_group}));
  }

  TEST_CASE("default_instance_names") {
    auto document = Document();
    auto parts = build_parts(document);
    {
      auto transaction = Transaction(document);
      auto header = document.get(parts.m_group).m_header;
      header.m_name = "Group 1";
      header.m_has_custom_name = false;
      transaction.replace_header(header);
      transaction.commit();
    }
    auto history = History(document);
    auto commands = CommandRegistry();
    add_component_commands(commands);
    auto component = make_component(history, parts.m_group);
    auto get_name = [&] (const NodeId& id) {
      return document.get(id).m_header.m_name;
    };
    REQUIRE(get_name(parts.m_group) == "Component 1 \xE2\x80\x93 1");
    auto second = add_instance(history, component, parts.m_artboard, 200, 20);
    REQUIRE(get_name(second) == "Component 1 \xE2\x80\x93 2");
    REQUIRE(!document.get(second).m_header.m_has_custom_name);
    history.execute(std::make_unique<RenameCommand>(second, "Renamed"));
    auto third = add_instance(history, component, parts.m_artboard, 200, 60);
    REQUIRE(get_name(third) == "Component 1 \xE2\x80\x93 2");
    auto master_rectangle =
      get_master_node(document, parts.m_group, parts.m_rectangle);
    auto copy = find_copy(document, second, master_rectangle);
    edit(history, copy, make_fill(copy, make_color(0, 255, 0)));
    history.execute(commands.make("object.reset_main_state", document,
      std::vector{second}));
    REQUIRE(get_name(second) == "Component 1 \xE2\x80\x93 3");
    REQUIRE(!document.get(second).m_header.m_has_custom_name);
  }

  TEST_CASE("reset_nested_in_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto commands = CommandRegistry();
    add_component_commands(commands);
    auto inner = make_component(history, parts.m_group);
    auto nested = add_instance(history, inner, parts.m_artboard, 200, 20);
    auto outer = nested;
    make_component(history, outer);
    auto owner = get_master_node(document, outer, nested);
    REQUIRE(get_role(document, owner).m_component == inner);
    auto override_opacity = [&] (const NodeId& id, bool is_overridden) {
      auto transaction = Transaction(document);
      auto group = *document.get(id).get_group();
      auto& properties = group.m_component_instance->m_overrides.m_properties;
      properties.clear();
      if(is_overridden) {
        properties.emplace(document.get(id).m_children.front(),
          std::vector<std::string>{"opacity"});
      }
      transaction.replace_payload(id, group);
      transaction.commit();
    };
    REQUIRE(!commands.make("object.reset_main_state", document,
      std::vector{nested}));
    override_opacity(nested, true);
    REQUIRE(!commands.make("object.reset_main_state", document,
      std::vector{nested}));
    override_opacity(nested, false);
    override_opacity(owner, true);
    REQUIRE(commands.make("object.reset_main_state", document,
      std::vector{nested}));
  }

  TEST_CASE("states") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto command = require_undoable(history, std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    auto& definition = document.get_resources().m_components.at(component);
    REQUIRE(definition.m_default_state == component);
    REQUIRE(definition.m_states.size() == 1);
    auto& added = definition.m_states.front();
    REQUIRE(added.m_id == state);
    REQUIRE(added.m_name == "Hover State");
    REQUIRE(added.m_size == definition.m_size);
    REQUIRE(document.get(added.m_tree).m_header.m_name == "Hover State");
    REQUIRE(added.m_sync_map.size() == 2);
    auto& interactions = document.get_prototype().m_interactions;
    REQUIRE(std::any_of(interactions.begin(), interactions.end(),
      [&] (const auto& interaction) {
        auto transition = std::get_if<StateTransition>(&interaction.m_action);
        return interaction.m_owner == definition.m_master && transition &&
          transition->m_state == state &&
          std::holds_alternative<HoverTrigger>(interaction.m_trigger);
      }));
    REQUIRE(get_role(document, parts.m_group).m_state == state);
    auto state_rectangle = document.get(added.m_tree).m_children.front();
    auto main_rectangle = find_copy(document, parts.m_group, state_rectangle);
    REQUIRE(document.get(main_rectangle).get_reference());
    edit(history, main_rectangle,
      make_fill(main_rectangle, make_color(0, 0, 255)));
    auto& hover = document.get_resources().m_components.at(component).
      m_states.front();
    REQUIRE(get_fill(document, state_rectangle) == make_color(0, 0, 255));
    REQUIRE(hover.m_overrides.m_properties.at(state_rectangle) ==
      std::vector<std::string>{"fill"});
    auto master_rectangle = hover.m_sync_map.at(state_rectangle);
    REQUIRE(get_fill(document, master_rectangle) == make_color(255, 0, 0));
    REQUIRE(get_fill(document, document.get(instance).m_children.front()) ==
      make_color(255, 0, 0));
    require_undoable(history, std::make_unique<SetInstanceStateCommand>(
      std::vector{instance}, state));
    REQUIRE(history.get_undo_label() == "Change State");
    REQUIRE(get_role(document, instance).m_state == state);
    REQUIRE(get_fill(document, document.get(instance).m_children.front()) ==
      make_color(0, 0, 255));
    require_undoable(history, std::make_unique<SetInstanceStateCommand>(
      std::vector{instance}, component));
    REQUIRE(get_role(document, instance).m_state.is_nil());
    REQUIRE(get_fill(document, document.get(instance).m_children.front()) ==
      make_color(255, 0, 0));
    require_undoable(history, std::make_unique<RenameStateCommand>(
      component, state, "Pressed"));
    REQUIRE(document.get_resources().m_components.at(component).m_states.
      front().m_name == "Pressed");
    auto tree = document.get_resources().m_components.at(component).m_states.
      front().m_tree;
    require_undoable(
      history, std::make_unique<RemoveStateCommand>(component, state));
    REQUIRE(document.get_resources().m_components.at(component).m_states.
      empty());
    REQUIRE(!document.find(tree));
    REQUIRE(get_role(document, parts.m_group).m_state.is_nil());
    REQUIRE(std::none_of(interactions.begin(), interactions.end(),
      [&] (const auto& interaction) {
        auto transition = std::get_if<StateTransition>(&interaction.m_action);
        return transition && transition->m_state == state;
      }));
  }

  TEST_CASE("reorder_state") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto states = std::vector<StateId>();
    for(auto name : {"Hover State", "Pressed", "Busy"}) {
      states.push_back(static_cast<const AddStateCommand&>(
        *history.execute(std::make_unique<AddStateCommand>(
          component, name, StateKind::NEW))).get_state());
    }
    auto get_states = [&] {
      auto ids = std::vector<StateId>();
      for(auto& state :
          document.get_resources().m_components.at(component).m_states) {
        ids.push_back(state.m_id);
      }
      return ids;
    };
    require_undoable(history, std::make_unique<ReorderStateCommand>(
      component, states[0], 1));
    REQUIRE(history.get_undo_label() == "Reorder Component State");
    REQUIRE(get_states() == std::vector{states[1], states[0], states[2]});
    require_undoable(history, std::make_unique<ReorderStateCommand>(
      component, states[2], 0));
    REQUIRE(get_states() == std::vector{states[2], states[1], states[0]});
    require_undoable(history, std::make_unique<ReorderStateCommand>(
      component, states[2], 9));
    REQUIRE(get_states() == std::vector{states[1], states[0], states[2]});
    REQUIRE(get_role(document, parts.m_group).m_state == states[2]);
    REQUIRE_THROWS_AS(history.execute(std::make_unique<ReorderStateCommand>(
      component, component, 1)), std::invalid_argument);
  }

  TEST_CASE("state_overrides_of_removed_layers") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    REQUIRE(command);
    auto tree = document.get_resources().m_components.at(component).
      m_states.front().m_tree;
    auto state_rectangle = document.get(tree).m_children.front();
    auto main_rectangle = find_copy(document, parts.m_group, state_rectangle);
    edit(history, main_rectangle,
      make_fill(main_rectangle, make_color(0, 0, 255)));
    REQUIRE(document.get_resources().m_components.at(component).m_states.
      front().m_overrides.m_properties.contains(state_rectangle));
    main_rectangle = find_copy(document, parts.m_group, state_rectangle);
    edit(history, main_rectangle,
      std::make_unique<DeleteCommand>(std::vector{main_rectangle}));
    REQUIRE(!document.find(state_rectangle));
    REQUIRE(!document.get_resources().m_components.at(component).m_states.
      front().m_overrides.m_properties.contains(state_rectangle));
  }

  TEST_CASE("remove_state_of_instances") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto tree = document.get_resources().m_components.at(component).
      m_states.front().m_tree;
    auto own = NodeId();
    {
      auto transaction = Transaction(document);
      own = transaction.append(NodeId(), make_header("Hover State"), Group());
      transaction.append(own, make_header(""),
        Reference(document.get(tree).m_children.front()));
      auto group = *document.get(instance).get_group();
      auto copy = ComponentState();
      copy.m_id = state;
      copy.m_name = "Hover State";
      copy.m_tree = own;
      group.m_component_instance->m_states.push_back(copy);
      transaction.replace_payload(instance, group);
      transaction.commit();
    }
    history.execute(std::make_unique<RemoveStateCommand>(component, state));
    REQUIRE(get_role(document, instance).m_states.empty());
    REQUIRE(!document.find(own));
    document.get_nodes().for_each([&] (const Node& node) {
      if(auto reference = node.get_reference()) {
        REQUIRE(document.find(reference->m_source));
      }
    });
  }

  TEST_CASE("states_of_instances") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto tree = document.get_resources().m_components.at(component).
      m_states.front().m_tree;
    auto own = NodeId();
    {
      auto transaction = Transaction(document);
      own = transaction.append(NodeId(), make_header("Hover State"), Group());
      auto group = *document.get(instance).get_group();
      auto copy = ComponentState();
      copy.m_id = state;
      copy.m_name = "Hover State";
      copy.m_tree = own;
      for(auto& child : document.get(tree).m_children) {
        copy.m_sync_map.emplace(
          transaction.append(own, make_header(""), Reference(child)), child);
      }
      group.m_component_instance->m_states.push_back(copy);
      transaction.replace_payload(instance, group);
      transaction.commit();
    }
    auto require_copied = [&] {
      auto& children = document.get(tree).m_children;
      auto& copies = document.get(own).m_children;
      REQUIRE(copies.size() == children.size());
      auto& sync_map =
        get_role(document, instance).m_states.front().m_sync_map;
      for(auto i = std::size_t(0); i != copies.size(); ++i) {
        REQUIRE(document.get(copies[i]).get_reference()->m_source ==
          children[i]);
        REQUIRE(sync_map.at(copies[i]) == children[i]);
      }
    };
    require_copied();
    auto kept = document.get(own).m_children.back();
    history.execute(std::make_unique<DeleteCommand>(
      std::vector{document.get(parts.m_group).m_children.front()}));
    REQUIRE(document.get(tree).m_children.size() == 1);
    require_copied();
    REQUIRE(document.get(own).m_children.front() == kept);
    history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
      parts.m_group, make_header("Dot"), make_rectangle_shape(4, 4)));
    REQUIRE(document.get(tree).m_children.size() == 2);
    require_copied();
    REQUIRE(history.undo());
    require_copied();
  }

  TEST_CASE("states_of_nested_instances") {
    auto document = Document();
    auto parts = build_parts(document);
    auto outer_main = NodeId();
    {
      auto transaction = Transaction(document);
      outer_main =
        transaction.append(parts.m_artboard, make_header("Card"), Group());
      transaction.append(
        outer_main, make_header("Back"), make_rectangle_shape(9, 9));
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    add_instance(history, component, outer_main, 20, 20);
    auto outer = make_component(history, outer_main);
    auto& components = document.get_resources().m_components;
    auto nested =
      document.get(components.at(outer).m_master).m_children.back();
    auto tree = components.at(component).m_states.front().m_tree;
    auto own = NodeId();
    {
      auto transaction = Transaction(document);
      own = transaction.insert_root(make_header("Hover State"), Group());
      auto group = *document.get(nested).get_group();
      auto copy = ComponentState();
      copy.m_id = state;
      copy.m_name = "Hover State";
      copy.m_tree = own;
      for(auto& child : document.get(tree).m_children) {
        auto id = transaction.append(
          own, make_header("Copy"), make_rectangle_shape(9, 9));
        copy.m_sync_map.emplace(id, child);
      }
      group.m_component_instance->m_states.push_back(copy);
      transaction.replace_payload(nested, group);
      transaction.commit();
    }
    history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
      parts.m_group, make_header("Dot"), make_rectangle_shape(4, 4)));
    auto& children = document.get(own).m_children;
    auto& sync_map = get_role(document, nested).m_states.front().m_sync_map;
    REQUIRE(children.size() == document.get(tree).m_children.size());
    REQUIRE(document.get(children.back()).get_shape());
    REQUIRE(
      sync_map.at(children.back()) == document.get(tree).m_children.back());
  }

  TEST_CASE("references_of_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto inner_main = NodeId();
    {
      auto transaction = Transaction(document);
      auto group =
        transaction.append(parts.m_group, make_header("Frame"), Group());
      transaction.append(group, make_header("Edge", make_translation(30, 40)),
        make_rectangle_shape(9, 5));
      inner_main = transaction.append(
        parts.m_artboard, make_header("Icon"), Group());
      transaction.append(inner_main,
        make_header("Dot", make_translation(50, 60)),
        make_rectangle_shape(6, 4));
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, inner_main);
    auto nested = add_instance(history, inner, parts.m_group, 70, 10);
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{nested}, "Edit"));
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto& children = document.get(parts.m_group).m_children;
    auto frame = children[2];
    auto layers = std::vector{children[0], children[1],
      document.get(frame).m_children[0],
      document.get(children[3]).m_children[0]};
    for(auto& id : layers) {
      refer(document, id);
    }
    auto round = [] (double value) {
      return std::round(1000 * value);
    };
    auto collect = [&] (const NodeId& id) {
      auto bounds = std::vector<Rect>();
      auto origin = get_world_bounds(document, id)->get_top_left();
      auto& children = document.get(id).m_children;
      for(auto& layer : {children[0], children[1],
          document.get(children[2]).m_children[0],
          document.get(children[3]).m_children[0]}) {
        auto frame = *get_world_bounds(document, layer);
        bounds.push_back(Rect(round(frame.m_x - origin.m_x),
          round(frame.m_y - origin.m_y), round(frame.m_width),
          round(frame.m_height)));
      }
      return bounds;
    };
    auto original = collect(instance);
    REQUIRE(collect(parts.m_group) == original);
    auto master = document.get_resources().m_components.at(component).m_master;
    auto require_followed = [&] (std::unique_ptr<Command> command) {
      REQUIRE(command);
      REQUIRE(history.execute(make_instance_edit(
        document, layers, std::move(command))));
      auto expected = collect(parts.m_group);
      REQUIRE(expected != original);
      REQUIRE(collect(master) == expected);
      REQUIRE(collect(instance) == expected);
      REQUIRE(history.undo());
      REQUIRE(collect(parts.m_group) == original);
      REQUIRE(collect(instance) == original);
    };
    for(auto i = std::size_t(0); i != layers.size(); ++i) {
      auto nodes = std::vector{layers[i]};
      require_followed(
        std::make_unique<TranslateCommand>(nodes, Point(3, 4)));
      require_followed(make_nudge_command(nodes, Point(1, 0)));
      auto center = get_world_bounds(document, layers[i])->get_center();
      auto rotate = std::make_unique<TransformCommand>(nodes,
        make_rotation(std::numbers::pi / 2, center), "Rotate", TransformMode::ROTATE);
      require_followed(std::move(rotate));
      auto bounds = *get_world_bounds(document, layers[i]);
      auto target = Rect(
        bounds.m_x, bounds.m_y, 2 * bounds.m_width, 3 * bounds.m_height);
      for(auto mode : {TransformMode::RESIZE, TransformMode::DRAG}) {
        require_followed(std::make_unique<TransformCommand>(nodes,
          make_rect_mapping(bounds, target), "Resize", mode,
          ResizeRule::RESPONSIVE, estimate_text_bounds));
      }
    }
    require_followed(std::make_unique<AlignCommand>(
      std::vector{layers[0], layers[1]}, ObjectAlignment::RIGHT,
      estimate_text_bounds));
    require_followed(std::make_unique<DistributeCommand>(
      std::vector{layers[0], layers[2], layers[1]},
      DistributionAxis::HORIZONTAL, estimate_text_bounds));
    require_followed(
      make_flip_command(document, {layers[0], layers[1], frame}, true));
    auto bounds = *get_world_bounds(document, frame);
    auto target = Rect(
      bounds.m_x, bounds.m_y, 2 * bounds.m_width, 3 * bounds.m_height);
    require_followed(std::make_unique<TransformCommand>(std::vector{frame},
      make_rect_mapping(bounds, target), "Resize", TransformMode::DRAG,
      ResizeRule::RESPONSIVE, estimate_text_bounds));
  }

  TEST_CASE("held_resized_instance") {
    auto run = [] (bool is_held) {
      auto document = Document();
      auto parts = build_parts(document);
      {
        auto transaction = Transaction(document);
        transaction.remove(parts.m_label);
        auto header = make_header("Icon", make_translation(60, 10));
        header.m_constraints.m_is_custom = true;
        header.m_constraints.m_right = true;
        header.m_constraints.m_width = true;
        header.m_constraints.m_top = true;
        header.m_constraints.m_height = true;
        transaction.append(
          parts.m_group, header, make_rectangle_shape(10, 10));
        transaction.commit();
      }
      auto history = History(document);
      auto component = make_component(history, parts.m_group);
      auto wide = add_instance(history, component, parts.m_artboard, 200, 100);
      auto same = add_instance(history, component, parts.m_artboard, 200, 0);
      auto resize = [&] (const NodeId& id, const Size& size, bool is_merged) {
        auto bounds = *get_world_bounds(document, id);
        auto target =
          Rect(bounds.m_x, bounds.m_y, size.m_width, size.m_height);
        auto command = std::make_unique<TransformCommand>(std::vector{id},
          make_rect_mapping(bounds, target), "Resize", TransformMode::RESIZE,
          ResizeRule::RESPONSIVE, estimate_text_bounds);
        if(is_merged) {
          history.merge(std::move(command));
        } else {
          edit(history, id, std::move(command));
        }
      };
      resize(wide, Size(120, 40), false);
      auto background = document.get(parts.m_group).m_children[0];
      history.seal();
      if(is_held) {
        history.hold_settling();
      }
      resize(background, Size(85, 32), true);
      resize(background, Size(90, 35), true);
      if(is_held) {
        history.release_settling();
      }
      auto result = std::vector<Rect>();
      for(auto& root : {wide, same}) {
        for(auto& id : document.get(root).m_children) {
          result.push_back(
            *get_bounds(document, id, get_transform(document, id)));
        }
        auto& role = get_role(document, root);
        result.push_back(Rect(0, 0, role.m_size.m_width,
          role.m_size.m_height));
      }
      auto& size =
        document.get_resources().m_components.at(component).m_size;
      result.push_back(Rect(0, 0, size.m_width, size.m_height));
      return result;
    };
    auto direct = run(false);
    REQUIRE(direct[2] == Rect(0, 0, 130, 45));
    REQUIRE(run(true) == direct);
  }

  TEST_CASE("resized_instance") {
    auto document = Document();
    auto parts = build_parts(document);
    {
      auto transaction = Transaction(document);
      transaction.remove(parts.m_label);
      auto header = make_header("Icon", make_translation(60, 10));
      header.m_constraints.m_is_custom = true;
      header.m_constraints.m_right = true;
      header.m_constraints.m_width = true;
      header.m_constraints.m_top = true;
      header.m_constraints.m_height = true;
      transaction.append(
        parts.m_group, header, make_rectangle_shape(10, 10));
      transaction.commit();
    }
    auto frame = NodeId();
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto main = parts.m_group;
    auto master = document.get_resources().m_components.at(component).m_master;
    {
      auto transaction = Transaction(document);
      frame =
        transaction.append(parts.m_artboard, make_header("Frame"), Group());
      transaction.append(
        frame, make_header("Edge"), make_rectangle_shape(9, 9));
      transaction.commit();
    }
    auto inner = add_instance(history, component, frame, 0, 100);
    auto outer = make_component(history, frame);
    auto holder = add_instance(history, outer, parts.m_artboard, 0, 200);
    auto same = add_instance(history, component, parts.m_artboard, 200, 0);
    auto wide = add_instance(history, component, parts.m_artboard, 200, 100);
    auto deep = document.get(holder).m_children.back();
    auto resize = [&] (const NodeId& id, const Size& size) {
      auto bounds = *get_world_bounds(document, id);
      auto target =
        Rect(bounds.m_x, bounds.m_y, size.m_width, size.m_height);
      edit(history, id, std::make_unique<TransformCommand>(std::vector{id},
        make_rect_mapping(bounds, target), "Resize", TransformMode::RESIZE,
        ResizeRule::RESPONSIVE, estimate_text_bounds));
    };
    auto collect = [&] (const NodeId& root) {
      auto bounds = std::vector<Rect>();
      for(auto& id : document.get(root).m_children) {
        bounds.push_back(
          *get_bounds(document, id, get_transform(document, id)));
      }
      return bounds;
    };
    auto require_layout = [&] (const std::vector<NodeId>& roots,
        const Rect& background, const Rect& icon) {
      for(auto& root : roots) {
        auto bounds = collect(root);
        REQUIRE(bounds[0] == background);
        REQUIRE(bounds[1] == icon);
      }
    };
    resize(wide, Size(120, 40));
    require_layout({wide}, Rect(0, 0, 120, 40), Rect(100, 10, 10, 10));
    REQUIRE(get_role(document, wide).m_size == Size(120, 40));
    REQUIRE(get_role(document, wide).m_overflow == Margins());
    for(auto& child : document.get(wide).m_children) {
      REQUIRE(get_overridden(document, wide, child).empty());
    }
    auto layers = document.get(main).m_children;
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{layers[1]}, Point(-5, 3)));
    require_layout(
      {main, master, same, deep}, Rect(0, 0, 80, 30), Rect(55, 13, 10, 10));
    require_layout({wide}, Rect(0, 0, 120, 40), Rect(95, 13, 10, 10));
    resize(layers[0], Size(90, 35));
    require_layout(
      {main, master, same, deep}, Rect(0, 0, 90, 35), Rect(55, 13, 10, 10));
    require_layout({wide}, Rect(0, 0, 130, 45), Rect(95, 13, 10, 10));
    REQUIRE(get_role(document, same).m_size == Size(90, 35));
    REQUIRE(get_role(document, wide).m_size == Size(130, 45));
    REQUIRE(history.undo());
    require_layout({same, deep}, Rect(0, 0, 80, 30), Rect(55, 13, 10, 10));
    require_layout({wide}, Rect(0, 0, 120, 40), Rect(95, 13, 10, 10));
    REQUIRE(history.redo());
    require_layout({wide}, Rect(0, 0, 130, 45), Rect(95, 13, 10, 10));
    resize(inner, Size(120, 35));
    require_layout({inner, deep}, Rect(0, 0, 120, 35), Rect(85, 13, 10, 10));
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{layers[1]}, Point(15, 0)));
    require_layout({same}, Rect(0, 0, 90, 35), Rect(70, 13, 10, 10));
    require_layout({inner, deep}, Rect(0, 0, 120, 35), Rect(100, 13, 10, 10));
    require_layout({wide}, Rect(0, 0, 130, 45), Rect(110, 13, 10, 10));
    edit(history, layers[0], make_fill(layers[0], make_color(9, 8, 7)));
    for(auto& instance : {same, wide, deep}) {
      auto& children = document.get(instance).m_children;
      REQUIRE(get_fill(document, children[0]) == make_color(9, 8, 7));
    }
    require_layout({wide}, Rect(0, 0, 130, 45), Rect(110, 13, 10, 10));
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{inner}, Point(0, 5)));
    auto stretched = add_instance(history, outer, parts.m_artboard, 0, 400);
    resize(stretched, Size(180, 140));
    auto stretched_deep = document.get(stretched).m_children.back();
    require_layout(
      {stretched_deep}, Rect(0, 0, 180, 35), Rect(160, 13, 10, 10));
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{layers[1]}, Point(-4, 1)));
    require_layout(
      {stretched_deep}, Rect(0, 0, 180, 35), Rect(156, 14, 10, 10));
    resize(inner, Size(130, 35));
    require_layout({inner, deep}, Rect(0, 0, 130, 35), Rect(106, 14, 10, 10));
    require_layout(
      {stretched_deep}, Rect(0, 0, 190, 35), Rect(166, 14, 10, 10));
    REQUIRE(get_role(document, stretched_deep).m_size == Size(190, 35));
    resize(inner, Size(120, 35));
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{layers[1]}, Point(4, -1)));
    auto icon = document.get(wide).m_children[1];
    edit(history, icon, std::make_unique<TranslateCommand>(
      std::vector{icon}, Point(-20, 0)));
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{layers[1]}, Point(5, 0)));
    require_layout({same}, Rect(0, 0, 90, 35), Rect(75, 13, 10, 10));
    require_layout({wide}, Rect(0, 0, 130, 45), Rect(90, 13, 10, 10));
    resize(layers[0], Size(100, 35));
    require_layout({wide}, Rect(0, 0, 140, 45), Rect(90, 13, 10, 10));
    auto places = std::vector<Rect>();
    auto icons = std::vector<NodeId>();
    for(auto& instance : {wide, deep}) {
      icons.push_back(document.get(instance).m_children[1]);
      places.push_back(*get_world_bounds(document, icons.back()));
    }
    history.execute(
      std::make_unique<GroupCommand>(std::vector{layers[0], layers[1]}));
    for(auto i = std::size_t(0); i != icons.size(); ++i) {
      REQUIRE(*get_world_bounds(document, icons[i]) == places[i]);
    }
  }

  TEST_CASE("copied_masks") {
    auto document = Document();
    auto parts = build_parts(document);
    auto mask = generate_node_id();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      auto shape = MaskShape();
      shape.m_id = mask;
      shape.m_geometry = make_rectangle_shape(60, 20).m_geometry;
      group.m_mask = Mask(std::vector{shape});
      auto clip = transaction.append(parts.m_group, make_header("Clip"), group);
      transaction.append(clip, make_header("Dot"), make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto first = add_instance(history, component, parts.m_artboard, 200, 20);
    history.execute(std::make_unique<DuplicateCommand>(std::vector{first}));
    auto ids = std::vector<NodeId>();
    document.get_nodes().for_each([&] (const Node& node) {
      if(auto group = node.get_group(); group && group->m_mask) {
        for(auto& shape : group->m_mask->m_shapes) {
          REQUIRE(!shape.m_id.is_nil());
          ids.push_back(shape.m_id);
        }
      }
    });
    REQUIRE(ids.size() == 4);
    REQUIRE(std::set(ids.begin(), ids.end()).size() == ids.size());
    REQUIRE(std::ranges::contains(ids, mask));
    auto master = document.get_resources().m_components.at(component).m_master;
    auto& source =
      *document.get(document.get(master).m_children.back()).get_group();
    auto source_mask = source.m_mask->m_shapes.front().m_id;
    document.get_nodes().for_each([&] (const Node& node) {
      auto role = get_instance_role(node);
      if(!role || role->m_is_main) {
        return;
      }
      auto clip = document.get(node.m_children.back()).get_group();
      auto copy_mask = clip->m_mask->m_shapes.front().m_id;
      REQUIRE(role->m_sync_map.at(copy_mask) == source_mask);
    });
    history.execute(std::make_unique<SetOpacityCommand>(
      std::vector{parts.m_rectangle}, 0.5));
    document.get_nodes().for_each([&] (const Node& node) {
      if(auto role = get_instance_role(node); role && !role->m_is_main) {
        REQUIRE(role->m_sync_map.size() == 5);
      }
    });
  }

  TEST_CASE("renewed_masks_linked_to_source") {
    auto document = Document();
    auto parts = build_parts(document);
    auto clip = NodeId();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      auto shape = MaskShape();
      shape.m_id = generate_node_id();
      shape.m_geometry = make_rectangle_shape(60, 20).m_geometry;
      group.m_mask = Mask(std::vector{shape});
      clip = transaction.append(parts.m_group, make_header("Clip"), group);
      transaction.append(clip, make_header("Dot"), make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto history = History(document);
    make_component(history, parts.m_group);
    auto source =
      get_role(document, parts.m_group).m_sync_map.at(clip);
    auto get_mask = [&] (const NodeId& id) {
      return document.get(id).get_group()->m_mask->m_shapes.front().m_id;
    };
    {
      auto transaction = Transaction(document);
      transaction.replace_payload(source, *document.get(clip).get_group());
      transaction.commit();
    }
    REQUIRE(get_mask(source) == get_mask(clip));
    auto changes = ChangeSet();
    changes.m_inserted = {clip, source};
    REQUIRE(refresh_mask_ids(document, changes));
    REQUIRE(get_mask(source) != get_mask(clip));
    REQUIRE(get_role(document, parts.m_group).m_sync_map.at(
      get_mask(clip)) == get_mask(source));
  }

  TEST_CASE("moved_layer_kept_as_boolean_becomes_mask_in_main") {
    auto document = Document();
    auto card = NodeId();
    auto layers = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      card = transaction.append(NodeId(), make_header("Card"), Group());
      transaction.append(
        card, make_header("Plate"), make_rectangle_shape(300, 300));
      layers.push_back(transaction.append(card,
        make_header("Content", make_translation(60, 60)),
        make_rectangle_shape(100, 100)));
      layers.push_back(transaction.append(card,
        make_header("Left", make_translation(50, 50)),
        make_rectangle_shape(100, 100)));
      layers.push_back(transaction.append(card,
        make_header("Right", make_translation(100, 100)),
        make_rectangle_shape(100, 100)));
      transaction.commit();
    }
    auto history = History(document);
    auto made = history.execute(std::make_unique<BooleanCommand>(
      std::vector{layers[1], layers[2]}, CompoundOperation::UNION));
    auto compound = made->get_selection()->front();
    auto component = make_component(history, card);
    auto moved = add_instance(history, component, NodeId(), 400, 0);
    auto plain = add_instance(history, component, NodeId(), 800, 0);
    auto outline = document.get(moved).m_children[2];
    auto left = document.get(outline).m_children.front();
    edit(history, left, std::make_unique<TranslateCommand>(
      std::vector{left}, Point(0, -40)));
    REQUIRE(get_world_bounds(document, outline) == Rect(450, 10, 150, 190));
    auto get_bounds = [&] (const NodeId& id) {
      auto& mask =
        *document.get(document.get(id).m_children[1]).get_group()->m_mask;
      auto& shape = mask.m_shapes.front();
      return Rellu::get_bounds(to_path(shape.m_geometry), get_world_transform(
        document, document.get(id).m_children[1]) * shape.m_transform);
    };
    require_undoable(history,
      make_mask_command(document, std::vector{layers[0], compound}));
    REQUIRE(get_bounds(card) == Rect(50, 50, 150, 150));
    REQUIRE(get_bounds(plain) == Rect(850, 50, 150, 150));
    REQUIRE(get_bounds(moved) == Rect(450, 10, 150, 190));
    require_undoable(history, make_flip_command(document,
      std::vector{document.get(card).m_children[1]}, true));
    REQUIRE(get_bounds(moved).m_height == 190);
    require_undoable(history, std::make_unique<UngroupCommand>(
      std::vector{document.get(card).m_children[1]}));
    REQUIRE(get_world_bounds(document,
      document.get(plain).m_children.back())->m_height == 150);
    REQUIRE(get_world_bounds(document,
      document.get(moved).m_children.back())->m_height == 190);
    require_xd_form(document);
  }

  TEST_CASE("group_ungrouped_among_many_layers_in_main") {
    auto find_places = [&] (int count) {
      auto document = Document();
      auto parts = build_parts(document);
      auto pair = NodeId();
      {
        auto transaction = Transaction(document);
        auto frame = transaction.append(
          parts.m_group, make_header("Frame", make_translation(3, 4)), Group());
        for(auto i = 0; i != count; ++i) {
          transaction.append(frame,
            make_header("Dot", make_translation(i, 30)),
            make_rectangle_shape(1, 1));
        }
        pair = transaction.append(
          frame, make_header("Pair", make_translation(10, 5)), Group());
        transaction.append(pair, make_header("Left"),
          make_rectangle_shape(4, 4));
        transaction.append(pair, make_header("Right", make_translation(6, 0)),
          make_rectangle_shape(4, 4));
        transaction.commit();
      }
      auto history = History(document);
      auto component = make_component(history, parts.m_group);
      auto plain =
        add_instance(history, component, parts.m_artboard, 200, 20);
      auto moved =
        add_instance(history, component, parts.m_artboard, 200, 120);
      auto get_frame = [&] (const NodeId& id) {
        return document.get(document.get(id).m_children.back());
      };
      auto layer = document.get(get_frame(moved).m_children.back()).
        m_children.back();
      edit(history, layer, std::make_unique<TranslateCommand>(
        std::vector{layer}, Point(0, 9)));
      require_undoable(
        history, std::make_unique<UngroupCommand>(std::vector{pair}));
      auto places = std::vector<std::pair<std::string, Matrix>>();
      for(auto& root : {parts.m_group, plain, moved}) {
        auto frame = get_frame(root);
        REQUIRE(frame.m_children.size() == count + 2);
        for(auto i = 0; i != count; ++i) {
          auto& dot = resolve_node(document, frame.m_children[i]);
          REQUIRE(dot.m_header.m_transform == make_translation(i, 30));
        }
        for(auto i = count; i != count + 2; ++i) {
          auto& header = resolve_node(document, frame.m_children[i]).m_header;
          places.emplace_back(header.m_name, header.m_transform);
        }
      }
      require_xd_form(document);
      return places;
    };
    auto places = find_places(3);
    REQUIRE(places[0] == std::pair(std::string("Left"),
      make_translation(10, 5)));
    REQUIRE(places[1] == std::pair(std::string("Right"),
      make_translation(16, 5)));
    REQUIRE(places[2] == places[0]);
    REQUIRE(places[3] == places[1]);
    REQUIRE(places[4] == places[0]);
    REQUIRE(find_places(1100) == places);
  }

  TEST_CASE("masks_ungrouped_together_in_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto clips = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      for(auto i = 0; i != 3; ++i) {
        auto shape = MaskShape();
        shape.m_id = generate_node_id();
        shape.m_name = "Window " + std::to_string(i);
        shape.m_geometry = make_rectangle_shape(30, 20).m_geometry;
        auto group = Group();
        group.m_mask = Mask(std::vector{shape});
        clips.push_back(transaction.append(parts.m_group,
          make_header("Clip", make_translation(40 * i, 5)), group));
        transaction.append(clips.back(),
          make_header("Dot " + std::to_string(i)), make_rectangle_shape(4, 4));
      }
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto copies = std::vector{
      add_instance(history, component, parts.m_artboard, 200, 20),
      add_instance(history, component, parts.m_artboard, 200, 120)};
    history.seal();
    auto start = take_snapshot(document);
    history.execute(std::make_unique<UngroupCommand>(
      std::vector{clips[0], clips[1]}, "Ungroup Mask", estimate_text_bounds));
    auto get_layers = [&] (const NodeId& id) {
      auto layers = std::vector<std::pair<std::string, Matrix>>();
      for(auto& child : document.get(id).m_children) {
        auto& layer = resolve_node(document, child);
        layers.emplace_back(
          layer.m_header.m_name, layer.m_header.m_transform);
      }
      return layers;
    };
    auto layers = get_layers(parts.m_group);
    REQUIRE(layers.size() == 7);
    auto& masters = get_role(document, parts.m_group).m_sync_map;
    for(auto& copy : copies) {
      REQUIRE(get_layers(copy) == layers);
      auto& children = document.get(copy).m_children;
      auto& mains = document.get(parts.m_group).m_children;
      for(auto i = std::size_t(0); i != children.size(); ++i) {
        REQUIRE(get_role(document, copy).m_sync_map.at(children[i]) ==
          masters.at(mains[i]));
      }
    }
    require_xd_form(document);
    auto end = take_snapshot(document);
    REQUIRE(history.undo());
    REQUIRE(take_snapshot(document) == start);
    REQUIRE(history.redo());
    REQUIRE(take_snapshot(document) == end);
  }

  TEST_CASE("strayed_layer_in_resized_copy_kept_as_another_changes") {
    for(auto& change : std::vector<std::string>{"group", "delete", "move"}) {
      CAPTURE(change);
      auto document = Document();
      auto card = NodeId();
      {
        auto transaction = Transaction(document);
        card = transaction.append(NodeId(), make_header("Card"), Group());
        transaction.append(
          card, make_header("Plate"), make_rectangle_shape(80, 40));
        transaction.append(card, make_header("Dot", make_translation(10, 15)),
          make_rectangle_shape(10, 10));
        transaction.append(card, make_header("Pin", make_translation(60, 15)),
          make_rectangle_shape(10, 10));
        transaction.commit();
      }
      auto history = History(document);
      auto component = make_component(history, card);
      auto copy = add_instance(history, component, NodeId(), 200, 0);
      auto bounds = *get_world_bounds(document, copy);
      edit(history, copy, std::make_unique<TransformCommand>(
        std::vector{copy}, make_rect_mapping(bounds,
          Rect(bounds.m_x, bounds.m_y, 160, 40)), "Resize",
        TransformMode::RESIZE, ResizeRule::RESPONSIVE, estimate_text_bounds));
      auto pin = document.get(copy).m_children[2];
      {
        auto transaction = Transaction(document);
        materialize_reference(document, transaction, pin);
        auto header = document.get(pin).m_header;
        header.m_transform = make_translation(3, 5);
        transaction.replace_header(std::move(header));
        transaction.commit();
      }
      auto expected = *get_world_bounds(document, pin);
      auto layer = std::vector{document.get(card).m_children[1]};
      if(change == "group") {
        require_undoable(history, std::make_unique<GroupCommand>(layer));
        REQUIRE(document.get(copy).m_children.size() == 3);
      } else if(change == "delete") {
        require_undoable(history, std::make_unique<DeleteCommand>(layer));
        REQUIRE(document.get(copy).m_children.size() == 2);
      } else {
        require_undoable(history,
          std::make_unique<TranslateCommand>(layer, Point(75, 0)));
        REQUIRE(get_world_bounds(document, card)->m_width == 95);
      }
      REQUIRE(*get_world_bounds(document, pin) == expected);
      require_undoable(history, std::make_unique<TranslateCommand>(
        std::vector{document.get(card).m_children.back()}, Point(0, 2)));
      REQUIRE(get_world_bounds(document, pin)->m_y == 17);
    }
  }

  TEST_CASE("strayed_layer_in_resized_copy_kept_as_nested_instance_changes") {
    auto document = Document();
    auto tag = NodeId();
    auto card = NodeId();
    auto row = NodeId();
    {
      auto transaction = Transaction(document);
      tag = transaction.append(NodeId(), make_header("Tag"), Group());
      transaction.append(
        tag, make_header("Plate"), make_rectangle_shape(40, 20));
      transaction.append(tag, make_header("Dot", make_translation(10, 5)),
        make_rectangle_shape(10, 10));
      card = transaction.append(
        NodeId(), make_header("Card", make_translation(0, 100)), Group());
      transaction.append(
        card, make_header("Base"), make_rectangle_shape(200, 40));
      row = transaction.append(
        card, make_header("Row", make_translation(20, 10)), Group());
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, tag);
    auto item = add_instance(history, component, row, 0, 0);
    auto outer = make_component(history, card);
    auto copy = add_instance(history, outer, NodeId(), 300, 100);
    edit(history, copy, make_bounds_command(
      document, copy, Rect(300, 100, 260, 40), estimate_text_bounds));
    auto strayed = document.get(copy).m_children[1];
    {
      auto transaction = Transaction(document);
      materialize_reference(document, transaction, strayed);
      auto header = document.get(strayed).m_header;
      header.m_transform = make_translation(90, 10);
      transaction.replace_header(std::move(header));
      transaction.commit();
    }
    require_undoable(history, std::make_unique<TranslateCommand>(
      std::vector{document.get(item).m_children[1]}, Point(5, 0)));
    REQUIRE(get_transform(document, strayed).m_tx == 90);
    auto& layers =
      document.get(document.get(strayed).m_children[0]).m_children;
    REQUIRE(get_transform(document, layers[1]).m_tx == 15);
    require_xd_form(document);
  }

  TEST_CASE("resized_mask") {
    auto document = Document();
    auto parts = build_parts(document);
    auto clip = NodeId();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      auto shape = MaskShape();
      shape.m_id = generate_node_id();
      shape.m_geometry = make_rectangle_shape(16, 16).m_geometry;
      group.m_mask = Mask(std::vector{shape});
      clip = transaction.append(parts.m_group,
        make_header("Clip", make_translation(5, 5)), group);
      transaction.append(clip, make_header("Icon"),
        make_rectangle_shape(20, 10));
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto copy = document.get(instance).m_children.back();
    auto get_mask = [&] (const NodeId& id) {
      return resolve_node(document, id).get_group()->m_mask->m_shapes.front();
    };
    REQUIRE(get_mask(copy).m_transform == Matrix());
    history.execute(make_bounds_command(
      document, clip, Rect(0, 0, 20, 20), estimate_text_bounds));
    auto mask = get_mask(clip);
    REQUIRE(mask.m_transform != Matrix());
    REQUIRE(get_mask(copy).m_transform == mask.m_transform);
    REQUIRE(get_mask(copy).m_geometry == mask.m_geometry);
    REQUIRE(get_mask(copy).m_id != mask.m_id);
    REQUIRE(history.undo());
    REQUIRE(get_mask(copy).m_transform == Matrix());
  }

  TEST_CASE("mask_of_nested_copy_resized_in_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      auto button = Group();
      button.m_padding = Padding(Margins(5, 5, 5, 5), true, true);
      icon =
        transaction.append(parts.m_artboard, make_header("Icon"), button);
      auto make_pinned = [] (std::string name, double offset) {
        auto header =
          make_header(std::move(name), make_translation(offset, offset));
        header.m_constraints = Constraints();
        header.m_constraints.m_is_custom = true;
        header.m_constraints.m_left = true;
        header.m_constraints.m_right = true;
        return header;
      };
      transaction.append(
        icon, make_pinned("Box", 0), make_rectangle_shape(26, 26));
      auto holder = transaction.append(icon, make_pinned("Holder", 5), Group());
      auto shape = MaskShape();
      shape.m_id = generate_node_id();
      shape.m_geometry = make_rectangle_shape(16, 16).m_geometry;
      auto group = Group();
      group.m_mask = Mask(std::vector{shape});
      auto clip = transaction.append(holder, make_pinned("Clip", 0), group);
      transaction.append(
        clip, make_header("Sign"), make_rectangle_shape(16, 8));
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, icon);
    auto nested = add_instance(history, inner, parts.m_group, 70, 5);
    {
      auto transaction = Transaction(document);
      auto header = document.get(nested).m_header;
      header.m_constraints.m_is_custom = true;
      header.m_constraints.m_right = true;
      header.m_constraints.m_width = true;
      transaction.replace_header(header);
      transaction.commit();
    }
    auto outer = make_component(history, parts.m_group);
    auto copy = add_instance(history, outer, parts.m_artboard, 200, 0);
    auto wide = add_instance(history, outer, parts.m_artboard, 200, 60);
    auto resize = [&] (const NodeId& id, double width) {
      auto bounds = *get_world_bounds(document, id);
      edit(history, id, std::make_unique<TransformCommand>(std::vector{id},
        make_rect_mapping(bounds,
          Rect(bounds.m_x, bounds.m_y, width, bounds.m_height)), "Resize",
        TransformMode::RESIZE, ResizeRule::RESPONSIVE, estimate_text_bounds));
    };
    resize(copy, 150);
    auto added = history.execute(std::make_unique<AddStateCommand>(
      outer, "Open", StateKind::NEW));
    auto state = static_cast<const AddStateCommand&>(*added).get_state();
    auto open = add_instance(history, outer, parts.m_artboard, 200, 120);
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{open}, state));
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{parts.m_group}, StateId()));
    auto tree = document.get_resources().m_components.at(outer).
      m_states.front().m_tree;
    auto find_clip = [&] (const NodeId& root) {
      auto button = find_nested(document, root, inner);
      return document.get(
        document.get(button).m_children.back()).m_children.front();
    };
    for(auto& root : {copy, tree, open}) {
      auto transaction = Transaction(document);
      auto id = find_clip(root);
      auto payload = *resolve_node(document, id).get_group();
      payload.m_mask->m_shapes.front().m_id = generate_node_id();
      auto header = document.get(id).m_header;
      transaction.replace_node(header, payload);
      transaction.commit();
    }
    {
      auto transaction = Transaction(document);
      auto button = find_nested(document, tree, inner);
      auto payload = *document.get(button).get_group();
      auto& sync_map = payload.m_component_instance->m_sync_map;
      auto pending = document.get(button).m_children;
      while(!pending.empty()) {
        auto node = resolve_node(document, pending.back());
        node.m_header.m_id = pending.back();
        pending.pop_back();
        transaction.replace_node(node.m_header, node.m_payload);
        sync_map.insert_or_assign(node.m_header.m_id, generate_node_id());
        auto& children = document.get(node.m_header.m_id).m_children;
        pending.insert(pending.end(), children.begin(), children.end());
      }
      transaction.replace_payload(button, payload);
      transaction.edit_component(outer, [&] (auto& component) {
        for(auto& entry : sync_map) {
          component.m_states.front().m_sync_map.erase(entry.first);
        }
      });
      transaction.commit();
    }
    auto get_width = [&] (const NodeId& root) {
      return get_local_bounds(document, find_clip(root), BoundsType::GEOMETRY,
        estimate_text_bounds)->m_width;
    };
    resize(find_nested(document, wide, inner), 50);
    REQUIRE(get_width(wide) == doctest::Approx(40));
    auto before = take_snapshot(document);
    resize(find_nested(document, parts.m_group, inner), 39);
    auto master = document.get_resources().m_components.at(outer).m_master;
    for(auto& root : {parts.m_group, master, copy, tree, open}) {
      REQUIRE(get_width(root) == doctest::Approx(29));
    }
    REQUIRE(get_width(wide) == doctest::Approx(40));
    REQUIRE(history.undo());
    REQUIRE(take_snapshot(document) == before);
  }

  TEST_CASE("overflowing_instance") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto main = parts.m_group;
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto layers = document.get(main).m_children;
    auto size = get_role(document, main).m_size;
    auto move = [&] (const NodeId& id, double x, double y) {
      edit(history, id, std::make_unique<TranslateCommand>(
        std::vector{id}, Point(x, y)));
    };
    auto label = document.get(instance).m_children[1];
    move(label, 30, 4);
    REQUIRE(get_role(document, instance).m_size ==
      Size(size.m_width + 30, size.m_height + 4));
    REQUIRE(get_role(document, instance).m_overflow == Margins(0, 30, 4, 0));
    move(layers[1], 20, 0);
    REQUIRE(get_transform(document, document.get(instance).m_children[1]) ==
      make_translation(40, 9));
    REQUIRE(get_role(document, main).m_size ==
      Size(size.m_width + 20, size.m_height));
    REQUIRE(get_role(document, instance).m_size ==
      Size(size.m_width + 30, size.m_height + 4));
    REQUIRE(get_role(document, instance).m_overflow == Margins(0, 10, 4, 0));
    move(label, -10, -4);
    REQUIRE(get_role(document, instance).m_size ==
      get_role(document, main).m_size);
    REQUIRE(get_role(document, instance).m_overflow == Margins());
    auto other = add_instance(history, component, parts.m_artboard, 0, 100);
    move(layers[1], 10, 0);
    REQUIRE(get_role(document, other).m_size ==
      get_role(document, main).m_size);
    REQUIRE(get_role(document, other).m_overflow == Margins());
  }

  TEST_CASE("references_edited_to_defaults") {
    auto document = Document();
    auto parts = build_parts(document);
    auto layer = NodeId();
    {
      auto transaction = Transaction(document);
      auto header = make_header("Hidden", make_translation(30, 40));
      header.m_is_visible = false;
      header.m_is_marked_for_export = true;
      header.m_opacity = 0.5;
      header.m_blend_mode = BlendMode::MULTIPLY;
      layer = transaction.append(
        parts.m_group, header, make_rectangle_shape(9, 5));
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    layer = document.get(parts.m_group).m_children.back();
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto master = document.get_resources().m_components.at(component).m_master;
    auto source = document.get(master).m_children.back();
    refer(document, layer);
    auto require_followed = [&] (std::unique_ptr<Command> command) {
      REQUIRE(command);
      history.execute(
        make_instance_edit(document, {layer}, std::move(command)));
      auto copy = document.get(instance).m_children.back();
      for(auto& id : {source, copy}) {
        auto& header = resolve_node(document, id).m_header;
        auto& expected = document.get(layer).m_header;
        REQUIRE(get_transform(document, id) == expected.m_transform);
        REQUIRE(header.m_is_visible == expected.m_is_visible);
        REQUIRE(header.m_is_marked_for_export ==
          expected.m_is_marked_for_export);
        REQUIRE(header.m_opacity == expected.m_opacity);
        REQUIRE(header.m_blend_mode == expected.m_blend_mode);
      }
      REQUIRE(history.undo());
      REQUIRE(document.get(layer).get_reference());
    };
    auto nodes = std::vector{layer};
    require_followed(
      std::make_unique<TranslateCommand>(nodes, Point(-30, -40)));
    require_followed(std::make_unique<SetVisibilityCommand>(nodes, true));
    require_followed(std::make_unique<SetExportMarkCommand>(nodes, false));
    require_followed(std::make_unique<SetOpacityCommand>(nodes, 1));
    require_followed(
      std::make_unique<SetBlendModeCommand>(nodes, BlendMode::NORMAL));
    {
      auto transaction = Transaction(document);
      auto reference = *document.get(layer).get_reference();
      reference.m_transform = make_translation(1, 2);
      transaction.replace_payload(layer, reference);
      transaction.commit();
    }
    edit(history, layer, std::make_unique<SetOpacityCommand>(nodes, 0.75));
    REQUIRE(document.get(layer).m_header.m_transform ==
      make_translation(1, 2));
    REQUIRE(document.get(source).m_header.m_transform ==
      make_translation(30, 40));
    REQUIRE(document.get(source).m_header.m_opacity == 0.75);
  }

  TEST_CASE("moved_stack_item_of_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto list = NodeId();
    {
      auto transaction = Transaction(document);
      list = transaction.append(
        parts.m_group, make_header("List", make_translation(0, 50)), Group());
      for(auto x : {120, 60, 0}) {
        transaction.append(list, make_header("Item", make_translation(x, 0)),
          make_rectangle_shape(40, 20));
      }
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{list}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto component = make_component(history, parts.m_group);
    list = document.get(parts.m_group).m_children.back();
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto master = document.get_resources().m_components.at(component).m_master;
    auto items = document.get(list).m_children;
    auto collect = [&] (const NodeId& root) {
      auto transforms = std::vector<Matrix>();
      for(auto& id :
          document.get(document.get(root).m_children.back()).m_children) {
        transforms.push_back(get_transform(document, id));
      }
      return transforms;
    };
    auto original = collect(parts.m_group);
    auto move = [&] {
      history.execute(std::make_unique<TranslateCommand>(
        std::vector{items[1]}, Point(7, 3)));
      auto expected = collect(parts.m_group);
      REQUIRE(collect(master) == expected);
      REQUIRE(collect(instance) == expected);
      REQUIRE(history.undo());
      REQUIRE(collect(instance) == original);
      return expected;
    };
    auto expected = move();
    REQUIRE(expected != original);
    for(auto& id : items) {
      refer(document, id);
    }
    REQUIRE(move() == expected);
  }

  TEST_CASE("dissolved_group_of_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto row = NodeId();
    {
      auto transaction = Transaction(document);
      auto rows = transaction.append(
        parts.m_group, make_header("Rows", make_translation(0, 40)), Group());
      row = transaction.append(rows, make_header("Row"), Group());
      for(auto x : {50, 25, 0}) {
        transaction.append(row, make_header("Item", make_translation(x, 0)),
          make_rectangle_shape(20, 10));
      }
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{row}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto component = make_component(history, parts.m_group);
    auto rows = document.get(parts.m_group).m_children.back();
    row = document.get(rows).m_children.front();
    auto items = document.get(row).m_children;
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto copy = find_copy(document, instance,
      get_master_node(document, parts.m_group, row));
    auto command = history.execute(std::make_unique<InsertNodeCommand>(
      "Rectangle", copy, make_header("Extra"), make_rectangle_shape(27, 10)));
    auto extra = static_cast<const InsertNodeCommand&>(*command).get_node();
    auto place = get_transform(document, extra);
    auto shifted = find_copy(document, instance,
      get_master_node(document, parts.m_group, items.front()));
    edit(history, shifted, std::make_unique<TranslateCommand>(
      std::vector{shifted}, Point(0, 3)));
    auto own_place = get_transform(document, shifted);
    history.execute(std::make_unique<UngroupCommand>(std::vector{rows}));
    REQUIRE(get_transform(document, shifted) == own_place);
    copy = find_copy(document, instance,
      get_master_node(document, parts.m_group, row));
    REQUIRE(document.get(extra).m_parent == copy);
    REQUIRE(get_transform(document, extra) == place);
    auto expected = std::vector<double>();
    for(auto& item : items) {
      if(item != items.front()) {
        expected.push_back(get_transform(document, item).m_tx);
      }
    }
    auto placed = std::vector<double>();
    for(auto& child : document.get(copy).m_children) {
      if(child != extra && child != shifted) {
        placed.push_back(get_transform(document, child).m_tx);
      }
    }
    std::ranges::sort(expected);
    std::ranges::sort(placed);
    REQUIRE(placed == expected);
  }

  TEST_CASE("dissolved_group_of_stored_state") {
    auto document = Document();
    auto parts = build_parts(document);
    {
      auto transaction = Transaction(document);
      auto rows = transaction.append(
        parts.m_group, make_header("Rows", make_translation(0, 40)), Group());
      auto row = transaction.append(rows, make_header("Row"), Group());
      transaction.append(
        row, make_header("Item"), make_rectangle_shape(20, 10));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto rows = document.get(parts.m_group).m_children.back();
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    auto tree = document.get_resources().m_components.at(component).
      m_states.front().m_tree;
    auto state_rows = document.get(tree).m_children.back();
    REQUIRE(!document.get(state_rows).m_children.empty());
    auto state_row = document.get(state_rows).m_children.front();
    auto kept = NodeId();
    auto item = NodeId();
    {
      auto transaction = Transaction(document);
      auto own = transaction.insert_root(make_header("Button"), Group());
      auto group = *document.get(instance).get_group();
      auto record = ComponentState();
      record.m_id = state;
      record.m_name = "Button";
      record.m_tree = own;
      for(auto& child : document.get(tree).m_children) {
        if(child != state_rows) {
          record.m_sync_map.emplace(
            transaction.append(own, make_header(""), Reference(child)), child);
        }
      }
      auto own_rows = transaction.append(own,
        make_header("Rows", make_translation(0, 40)), Group());
      record.m_sync_map.emplace(own_rows, state_rows);
      kept = transaction.append(own_rows, make_header("Row"), Group());
      record.m_sync_map.emplace(kept, state_row);
      for(auto& child : document.get(state_row).m_children) {
        auto reference = Reference(child);
        reference.m_transform = make_translation(0, 3);
        item = transaction.append(kept, make_header(""), reference);
        record.m_sync_map.emplace(item, child);
        record.m_overrides.m_properties.emplace(
          item, std::vector<std::string>{"transform"});
      }
      record.m_overrides.m_properties.emplace(
        kept, std::vector<std::string>{"constraintTop"});
      record.m_size = get_role(document, instance).m_size;
      group.m_component_instance->m_states.push_back(record);
      transaction.replace_payload(instance, group);
      transaction.commit();
    }
    history.execute(std::make_unique<UngroupCommand>(std::vector{rows}));
    auto& record = get_role(document, instance).m_states.front();
    REQUIRE(document.get(kept).m_parent == record.m_tree);
    REQUIRE(get_transform(document, kept) == make_translation(0, 40));
    REQUIRE(get_transform(document, item) == Matrix());
  }

  TEST_CASE("duplicate_beside_main_placed_apart") {
    auto document = Document();
    auto parts = build_parts(document);
    {
      auto transaction = Transaction(document);
      transaction.remove(parts.m_label);
      transaction.remove(parts.m_rectangle);
      auto cell = transaction.append(parts.m_group, make_header("Cell"),
        Group());
      transaction.append(
        cell, make_header("Background"), make_rectangle_shape(80, 30));
      transaction.append(cell, make_header("Icon", make_translation(10, 5)),
        make_rectangle_shape(10, 10));
      auto wrap = transaction.append(cell, make_header("Wrap"), Group());
      transaction.append(
        wrap, make_header("Dot", make_translation(40, 5)),
        make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto cell = document.get(parts.m_group).m_children.front();
    auto background = document.get(cell).m_children[0];
    auto icon = document.get(cell).m_children[1];
    auto wrap = document.get(cell).m_children[2];
    auto instance = add_instance(history, component, parts.m_artboard, 0, 100);
    auto source = get_master_node(document, parts.m_group, icon);
    auto copy = find_copy(document, instance, source);
    {
      auto transaction = Transaction(document);
      auto header = document.get(source).m_header;
      header.m_transform = make_translation(-90, -40);
      transaction.replace_header(header);
      for(auto& id : {copy, icon}) {
        if(auto reference = document.get(id).get_reference()) {
          auto placed = *reference;
          placed.m_transform = make_translation(10, 5);
          transaction.replace_payload(id, placed);
        }
      }
      transaction.commit();
      document.clear_history();
    }
    REQUIRE(get_transform(document, icon) == make_translation(10, 5));
    REQUIRE(get_transform(document, copy) == make_translation(10, 5));
    history.execute(
      std::make_unique<DuplicateCommand>(std::vector{background}));
    REQUIRE(get_transform(document, copy) == make_translation(10, 5));
    history.execute(std::make_unique<UngroupCommand>(std::vector{wrap}));
    REQUIRE(get_transform(document, copy) == make_translation(10, 5));
  }

  TEST_CASE("aligned_stack_items_of_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto list = NodeId();
    {
      auto transaction = Transaction(document);
      list = transaction.append(
        parts.m_group, make_header("List", make_translation(0, 50)), Group());
      for(auto x : {120, 60, 0}) {
        transaction.append(list, make_header("Item", make_translation(x, 0)),
          make_rectangle_shape(40, 20));
      }
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{list}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto component = make_component(history, parts.m_group);
    list = document.get(parts.m_group).m_children.back();
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto copy_list = document.get(instance).m_children.back();
    auto items = document.get(list).m_children;
    history.execute(std::make_unique<AlignCommand>(
      std::vector{items.front(), items.back()}, ObjectAlignment::RIGHT,
      estimate_text_bounds));
    REQUIRE(document.get(list).m_children != items);
    auto& sync_map = get_role(document, instance).m_sync_map;
    auto& copies = document.get(copy_list).m_children;
    REQUIRE(copies.size() == document.get(list).m_children.size());
    for(auto i = std::size_t(0); i != copies.size(); ++i) {
      auto& item = document.get(list).m_children[i];
      REQUIRE(get_master_node(document, parts.m_group, item) ==
        sync_map.at(copies[i]));
      REQUIRE(get_transform(document, copies[i]) ==
        get_transform(document, item));
    }
  }

  TEST_CASE("resized_layer_moved_into_stack_of_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto list = NodeId();
    {
      auto transaction = Transaction(document);
      transaction.remove(parts.m_label);
      transaction.remove(parts.m_rectangle);
      transaction.append(parts.m_group, make_header("Plate"),
        make_rectangle_shape(220, 20));
      list = transaction.append(parts.m_group,
        make_header("List", make_translation(-300, -18)), Group());
      for(auto x : {480, 420, 360, 300}) {
        transaction.append(list, make_header("Item", make_translation(x, 18)),
          make_rectangle_shape(40, 20));
      }
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{list}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto component = make_component(history, parts.m_group);
    auto plate = document.get(parts.m_group).m_children.front();
    list = document.get(parts.m_group).m_children.back();
    auto instance = add_instance(history, component, parts.m_artboard, 0, 100);
    auto copy_plate = document.get(instance).m_children.front();
    auto copy_list = document.get(instance).m_children.back();
    auto resize = [&] (const NodeId& id, double width) {
      edit(history, id, make_bounds_command(
        document, id, Rect(0, 0, width, 20), estimate_text_bounds));
    };
    resize(document.get(copy_list).m_children.back(), 25);
    resize(copy_plate, 205);
    REQUIRE(get_transform(document,
      document.get(copy_list).m_children.front()) == make_translation(465, 18));
    history.execute(std::make_unique<ReparentCommand>(
      std::vector{plate}, list, 1));
    auto& children = document.get(list).m_children;
    REQUIRE(children[1] == plate);
    auto& copies = document.get(copy_list).m_children;
    REQUIRE(copies.size() == children.size());
    REQUIRE(copies[1] == copy_plate);
    auto& sync_map = get_role(document, instance).m_sync_map;
    for(auto i = std::size_t(0); i != copies.size(); ++i) {
      REQUIRE(get_master_node(document, parts.m_group, children[i]) ==
        sync_map.at(copies[i]));
      auto place = get_transform(document, children[i]);
      auto shift = i == 4 ? 0 : i == 0 ? -30 : -15;
      REQUIRE(get_transform(document, copies[i]) ==
        place * make_translation(shift, 0));
    }
  }

  TEST_CASE("layouts_shown_by_references") {
    for(auto is_stack : {false, true}) {
      auto document = Document();
      auto parts = build_parts(document);
      {
        auto transaction = Transaction(document);
        auto group = Group();
        if(is_stack) {
          group.m_stack = Stack(Orientation::HORIZONTAL);
        } else {
          group.m_padding = Padding(Margins(5, 10, 5, 10));
          group.m_padding->m_has_background = true;
        }
        auto button = transaction.append(parts.m_group,
          make_header("Button", make_translation(0, 50)), group);
        auto right = transaction.append(button,
          make_header("Right", make_translation(is_stack ? 30 : 0, 0)),
          make_rectangle_shape(40, 20));
        auto left = transaction.append(button,
          make_header("Left", make_translation(is_stack ? 0 : 10, 5)),
          make_rectangle_shape(20, 10));
        if(is_stack) {
          group.m_stack->m_spacing.emplace(left, 10);
          transaction.replace_payload(button, group);
        }
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, parts.m_group);
      auto instance =
        add_instance(history, component, parts.m_artboard, 200, 0);
      auto other = add_instance(history, component, parts.m_artboard, 0, 200);
      auto master =
        document.get_resources().m_components.at(component).m_master;
      auto get_button = [&] (const NodeId& root) {
        return document.get(root).m_children.back();
      };
      auto collect = [&] (const NodeId& root) {
        auto bounds = std::vector<Rect>();
        for(auto& id : document.get(get_button(root)).m_children) {
          bounds.push_back(
            *get_bounds(document, id, get_transform(document, id)));
        }
        return bounds;
      };
      auto original = collect(instance);
      auto expected = std::vector{Rect(0, 0, 80, 20), Rect(10, 5, 60, 10)};
      if(is_stack) {
        expected = std::vector{Rect(70, 0, 40, 20), Rect(0, 5, 60, 10)};
      }
      auto widen = [&] (const NodeId& root) {
        auto left = document.get(get_button(root)).m_children.back();
        auto bounds = *get_world_bounds(document, left);
        auto target = Rect(bounds.m_x, bounds.m_y, 60, 10);
        edit(history, left, std::make_unique<TransformCommand>(
          std::vector{left}, make_rect_mapping(bounds, target), "Resize",
          TransformMode::RESIZE, ResizeRule::RESPONSIVE,
          estimate_text_bounds));
      };
      widen(instance);
      REQUIRE(collect(instance) == expected);
      for(auto& id : document.get(get_button(instance)).m_children) {
        auto transform = get_transform(document, id);
        REQUIRE(transform == make_translation(transform.m_tx, transform.m_ty));
      }
      REQUIRE(collect(other) == original);
      REQUIRE(history.undo());
      REQUIRE(collect(instance) == original);
      REQUIRE(document.get(get_button(instance)).get_reference());
      auto left = document.get(get_button(instance)).m_children.back();
      history.execute(
        std::make_unique<MakeEditableCommand>(std::vector{left}, "Edit"));
      REQUIRE(document.get(get_button(instance)).get_reference());
      REQUIRE(history.undo());
      if(is_stack) {
        auto button = get_button(instance);
        edit(history, button, std::make_unique<SetStackSpacingCommand>(
          std::vector{button}, 25, estimate_text_bounds));
        REQUIRE(collect(instance) ==
          std::vector{Rect(45, 0, 40, 20), original.back()});
        REQUIRE(history.undo());
      }
      auto main = parts.m_group;
      for(auto& id : std::vector<NodeId>(
          document.get(get_button(main)).m_children)) {
        refer(document, id);
      }
      widen(main);
      for(auto& root : {main, master, instance, other}) {
        REQUIRE(collect(root) == expected);
      }
      history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
        get_button(main), make_header("Added"), make_rectangle_shape(4, 4)));
      REQUIRE(document.get(get_button(instance)).get_reference());
    }
  }

  TEST_CASE("nested_property_override") {
    auto document = Document();
    auto parts = build_parts(document);
    auto frame = NodeId();
    {
      auto transaction = Transaction(document);
      frame =
        transaction.append(parts.m_artboard, make_header("Frame"), Group());
      transaction.append(
        frame, make_header("Edge"), make_rectangle_shape(9, 9));
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    add_instance(history, component, frame, 0, 100);
    auto outer = make_component(history, frame);
    history.execute(std::make_unique<AddStateCommand>(
      outer, "Hover State", StateKind::HOVER));
    auto get_state = [&] () -> const ComponentState& {
      return document.get_resources().m_components.at(outer).
        m_states.front();
    };
    auto instance = add_instance(history, outer, parts.m_artboard, 0, 200);
    auto set = [&] (const NodeId& id, bool is_overridden) {
      auto transaction = Transaction(document);
      REQUIRE(set_property_overridden(
        document, transaction, id, "opacity", is_overridden));
      transaction.commit();
    };
    auto names = std::vector<std::string>{"opacity"};
    auto nested = document.get(instance).m_children.back();
    auto layer = document.get(nested).m_children.front();
    set(layer, true);
    REQUIRE(get_overridden(document, nested, layer) == names);
    REQUIRE(get_overridden(document, instance, layer) == names);
    set(layer, false);
    REQUIRE(get_overridden(document, nested, layer).empty());
    REQUIRE(get_overridden(document, instance, layer).empty());
    nested = document.get(get_state().m_tree).m_children.back();
    layer = document.get(nested).m_children.front();
    set(layer, true);
    REQUIRE(get_overridden(document, nested, layer) == names);
    REQUIRE(get_state().m_overrides.m_properties.at(layer) == names);
    set(layer, false);
    REQUIRE(!get_state().m_overrides.m_properties.contains(layer));
  }

  TEST_CASE("moved_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto copy = document.get(instance).m_children.front();
    auto transform = get_transform(document, copy);
    auto require_moved = [&] (const std::vector<std::string>& names) {
      REQUIRE(!document.get(copy).get_reference());
      REQUIRE(get_overridden(document, instance, copy) == names);
      REQUIRE(get_role(document, instance).m_sync_map.contains(copy));
    };
    edit(history, copy,
      std::make_unique<TranslateCommand>(std::vector{copy}, Point(3, 4)));
    require_moved({"transform"});
    auto main = document.get(parts.m_group).m_children.front();
    history.execute(
      std::make_unique<TranslateCommand>(std::vector{main}, Point(7, 0)));
    REQUIRE(get_transform(document, copy) ==
      make_translation(3, 4) * transform);
    REQUIRE(history.undo());
    REQUIRE(history.undo());
    REQUIRE(document.get(copy).get_reference());
    REQUIRE(get_transform(document, copy) == transform);
    edit(history, copy, std::make_unique<TransformCommand>(
      std::vector{copy}, Matrix(0, 1, -1, 0, 5, 6), "Rotate"));
    require_moved({"transform", "rotation"});
    REQUIRE(document.get(copy).m_header.m_rotation == 90);
  }

  TEST_CASE("state_copies_shown_state") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto hover = static_cast<const AddStateCommand&>(*command).get_state();
    auto hover_tree = document.get_resources().m_components.at(component).
      m_states.front().m_tree;
    auto hover_rectangle = document.get(hover_tree).m_children.front();
    auto main_rectangle = find_copy(document, parts.m_group, hover_rectangle);
    edit(history, main_rectangle,
      make_fill(main_rectangle, make_color(0, 0, 255)));
    REQUIRE(get_role(document, parts.m_group).m_state == hover);
    auto added = history.execute(std::make_unique<AddStateCommand>(
      component, "State 3", StateKind::NEW));
    auto state = static_cast<const AddStateCommand&>(*added).get_state();
    auto& definition = document.get_resources().m_components.at(component);
    REQUIRE(definition.m_states.size() == 2);
    auto& copy = definition.m_states.back();
    REQUIRE(copy.m_id == state);
    auto copy_rectangle = document.get(copy.m_tree).m_children.front();
    REQUIRE(get_fill(document, copy_rectangle) == make_color(0, 0, 255));
    REQUIRE(copy.m_sync_map.at(copy_rectangle) ==
      definition.m_states.front().m_sync_map.at(hover_rectangle));
    REQUIRE(copy.m_overrides.m_properties.at(copy_rectangle) ==
      std::vector<std::string>{"fill"});
    REQUIRE(get_role(document, parts.m_group).m_state == state);
    REQUIRE(get_fill(document, find_copy(document, parts.m_group,
      copy_rectangle)) == make_color(0, 0, 255));
  }

  TEST_CASE("grouped_state_override") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    auto& components = document.get_resources().m_components;
    auto state_rectangle = document.get(
      components.at(component).m_states.front().m_tree).m_children.front();
    auto main_rectangle = find_copy(document, parts.m_group, state_rectangle);
    edit(history, main_rectangle,
      make_fill(main_rectangle, make_color(0, 0, 255)));
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{parts.m_group}, component));
    auto master_rectangle =
      get_master_node(document, parts.m_group, parts.m_rectangle);
    require_undoable(history,
      std::make_unique<GroupCommand>(std::vector{parts.m_rectangle}));
    auto& master = components.at(component).m_master;
    REQUIRE(document.get(master).m_children.size() == 2);
    auto master_group = document.get(master).m_children.front();
    REQUIRE(document.get(master_group).m_children ==
      std::vector{master_rectangle});
    auto& hover = components.at(component).m_states.front();
    REQUIRE(document.get(hover.m_tree).m_children.size() == 2);
    auto state_group = document.get(hover.m_tree).m_children.front();
    REQUIRE(hover.m_sync_map.at(state_group) == master_group);
    REQUIRE(document.get(state_group).m_children ==
      std::vector{state_rectangle});
    REQUIRE(hover.m_sync_map.at(state_rectangle) == master_rectangle);
    REQUIRE(hover.m_overrides.m_properties.at(state_rectangle) ==
      std::vector<std::string>{"fill"});
    REQUIRE(get_fill(document, state_rectangle) == make_color(0, 0, 255));
    REQUIRE(get_fill(document, master_rectangle) == make_color(255, 0, 0));
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{instance}, state));
    auto& children = document.get(instance).m_children;
    REQUIRE(children.size() == 2);
    auto& group = resolve_node(document, children.front());
    REQUIRE(group.m_children.size() == 1);
    REQUIRE(get_fill(document, group.m_children.front()) ==
      make_color(0, 0, 255));
  }

  TEST_CASE("ungrouped_state_override") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    history.execute(
      std::make_unique<GroupCommand>(std::vector{parts.m_rectangle}));
    history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto& components = document.get_resources().m_components;
    auto state_group = document.get(
      components.at(component).m_states.front().m_tree).m_children.front();
    REQUIRE(document.get(state_group).m_children.size() == 1);
    auto state_rectangle = document.get(state_group).m_children.front();
    history.execute(make_fill(state_rectangle, make_color(0, 0, 255)));
    auto& hover = components.at(component).m_states.front();
    auto master_group = hover.m_sync_map.at(state_group);
    auto master_rectangle = hover.m_sync_map.at(state_rectangle);
    REQUIRE(hover.m_overrides.m_properties.at(state_rectangle) ==
      std::vector<std::string>{"fill"});
    require_undoable(history,
      std::make_unique<UngroupCommand>(std::vector{master_group}));
    auto& master = components.at(component).m_master;
    REQUIRE(document.get(master).m_children.size() == 2);
    REQUIRE(document.get(master).m_children.front() == master_rectangle);
    auto& state = components.at(component).m_states.front();
    auto& children = document.get(state.m_tree).m_children;
    REQUIRE(children.size() == 2);
    REQUIRE(children.front() == state_rectangle);
    REQUIRE(state.m_sync_map.at(state_rectangle) == master_rectangle);
    REQUIRE(state.m_overrides.m_properties.at(state_rectangle) ==
      std::vector<std::string>{"fill"});
    REQUIRE(get_fill(document, state_rectangle) == make_color(0, 0, 255));
  }

  TEST_CASE("reparented_state_override") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto& components = document.get_resources().m_components;
    auto state_rectangle = document.get(
      components.at(component).m_states.front().m_tree).m_children.front();
    history.execute(make_fill(state_rectangle, make_color(0, 0, 255)));
    auto master = components.at(component).m_master;
    auto master_rectangle = document.get(master).m_children.front();
    auto group_command = history.execute(std::make_unique<InsertNodeCommand>(
      "Group", master, make_header("Frame"), Group()));
    auto group = static_cast<const InsertNodeCommand&>(*group_command).
      get_node();
    history.execute(std::make_unique<InsertNodeCommand>("Rectangle", group,
      make_header("Dot"), make_rectangle_shape(4, 4)));
    auto& hover = components.at(component).m_states.front();
    auto state_group = document.get(hover.m_tree).m_children.back();
    REQUIRE(!document.get(state_group).get_reference());
    require_undoable(history, std::make_unique<ReparentCommand>(
      std::vector{master_rectangle}, group, 0));
    auto& state = components.at(component).m_states.front();
    auto& frame = document.get(document.get(state.m_tree).m_children.back());
    REQUIRE(!frame.get_reference());
    REQUIRE(frame.m_children.size() == 2);
    REQUIRE(frame.m_children.front() == state_rectangle);
    REQUIRE(state.m_overrides.m_properties.at(state_rectangle) ==
      std::vector<std::string>{"fill"});
    REQUIRE(get_fill(document, state_rectangle) == make_color(0, 0, 255));
  }

  TEST_CASE("emptied_state_override") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      transaction.append(icon, make_header("Dot"), make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto component = make_component(history, icon);
    history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto& components = document.get_resources().m_components;
    auto dot = document.get(
      components.at(component).m_states.front().m_tree).m_children.front();
    history.execute(make_fill(dot, make_color(0, 0, 255)));
    REQUIRE(!components.at(component).m_states.front().m_overrides.
      m_properties.empty());
    auto master = components.at(component).m_master;
    auto master_dot = document.get(master).m_children.front();
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{master_dot}));
    REQUIRE(!document.find(dot));
    REQUIRE(components.at(component).m_states.front().m_overrides.
      m_properties.empty());
  }

  TEST_CASE("removed_state_override") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto& components = document.get_resources().m_components;
    auto state_rectangle = document.get(
      components.at(component).m_states.front().m_tree).m_children.front();
    history.execute(make_fill(state_rectangle, make_color(0, 0, 255)));
    REQUIRE(components.at(component).m_states.front().m_overrides.
      m_properties.contains(state_rectangle));
    auto master = components.at(component).m_master;
    auto master_rectangle = document.get(master).m_children.front();
    require_undoable(history,
      std::make_unique<DeleteCommand>(std::vector{master_rectangle}));
    REQUIRE(!document.find(state_rectangle));
    REQUIRE(!components.at(component).m_states.front().m_overrides.
      m_properties.contains(state_rectangle));
  }

  TEST_CASE("moved_instance_override") {
    auto document = Document();
    auto parts = build_parts(document);
    auto component = ComponentId();
    auto instance = NodeId();
    auto holder = NodeId();
    {
      auto history = History(document);
      component = make_component(history, parts.m_group);
      auto transaction = Transaction(document);
      holder = transaction.append(parts.m_artboard,
        make_header("Holder", make_translation(200, 20)), Group());
      transaction.commit();
      instance = add_instance(history, component, holder, 0, 0);
    }
    auto transaction = Transaction(document);
    auto loose = transaction.append(parts.m_artboard,
      make_header("Loose", make_translation(10, 200)),
      make_rectangle_shape(10, 10));
    auto target = transaction.append(parts.m_artboard,
      make_header("Target", make_translation(300, 200)), Group());
    auto payload = *document.get(instance).get_group();
    payload.m_component_instance->m_overrides.m_properties[loose] =
      {"fill"};
    transaction.replace_payload(instance, payload);
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    auto commands = std::vector<std::unique_ptr<Command>>();
    commands.push_back(
      std::make_unique<DeleteCommand>(std::vector{loose}));
    commands.push_back(
      std::make_unique<ReparentCommand>(std::vector{holder}, target, 0));
    history.execute(
      std::make_unique<CompositeCommand>("Edit", std::move(commands)));
    REQUIRE(document.get(holder).m_parent == target);
    REQUIRE(!get_role(document, instance).m_overrides.m_properties.contains(
      loose));
  }

  TEST_CASE("own_text_left_in_other_state") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto master_label =
      get_master_node(document, parts.m_group, parts.m_label);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "Toggle State", StateKind::TOGGLE));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    auto copy = find_copy(document, instance, master_label);
    edit(history, copy, std::make_unique<EditTextCommand>(
      copy, make_text(u"Cancel")));
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{instance}, state));
    auto& role = get_role(document, instance);
    auto& tree = document.get_resources().m_components.at(component).m_states.
      front();
    auto state_label = document.get(tree.m_tree).m_children.back();
    auto label = find_copy(document, instance, state_label);
    REQUIRE(*resolve_node(document, label).get_text()->m_content == u"OK");
    REQUIRE(role.m_overrides.m_properties.empty());
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{instance}, StateId()));
    REQUIRE(find_copy(document, instance, master_label) == copy);
    REQUIRE(*document.get(copy).get_text()->m_content == u"Cancel");
    REQUIRE(get_role(document, instance).m_overrides.m_properties.contains(
      copy));
  }

  TEST_CASE("nested_own_changes_in_another_state") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto rows = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      auto dot = make_header("Dot", make_translation(60, 5));
      transaction.append(parts.m_group, dot, make_rectangle_shape(6, 6));
      for(auto i : {1, 2}) {
        auto row = transaction.append(parts.m_artboard,
          make_header("Row", make_translation(20, 80 * i)), Group());
        transaction.append(row, make_header("Edge", make_translation(0, 40)),
          make_rectangle_shape(90, 2));
        rows.push_back(row);
      }
      transaction.commit();
    }
    auto component = make_component(history, parts.m_group);
    for(auto& row : rows) {
      add_instance(history, component, row, 0, 0);
      component = make_component(history, row);
    }
    auto main = rows.back();
    auto& added = static_cast<const AddStateCommand&>(*history.execute(
      std::make_unique<AddStateCommand>(component, "On", StateKind::NEW)));
    auto state = added.get_state();
    auto get_layers = [&] (const NodeId& root) {
      auto button = document.get(document.get(root).m_children.back()).
        m_children.back();
      return document.get(button).m_children;
    };
    auto shown_dot = get_layers(main)[2];
    edit(history, shown_dot, make_fill(shown_dot, make_color(1, 2, 3)));
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{main}, StateId()));
    auto copy =
      add_instance(history, component, parts.m_artboard, 200, 20);
    auto rectangle = get_layers(copy)[0];
    edit(history, rectangle,
      make_fill(rectangle, make_color(0, 255, 0)));
    edit(history, rectangle, make_bounds_command(
      document, rectangle, Rect(0, 0, 50, 20), estimate_text_bounds));
    auto label = get_layers(copy)[1];
    edit(history, label,
      std::make_unique<EditTextCommand>(label, make_text(u"Cancel")));
    auto format = TextStyleEdit();
    format.m_color = Color(1, 0, 0, 1);
    edit(history, label, std::make_unique<SetTextStyleCommand>(
      std::vector{label}, format));
    edit(history, label, std::make_unique<TranslateCommand>(
      std::vector{label}, Point(7, 3), "Move"));
    edit(history, label,
      std::make_unique<SetVisibilityCommand>(std::vector{label}, false));
    auto grid = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{copy}))).get_grid();
    auto settings = *document.get(grid).get_group()->m_repeat_grid;
    history.execute(std::make_unique<ResizeRepeatGridCommand>(grid,
      Size(2 * settings.m_cell_size.m_width + settings.m_column_spacing,
        settings.m_cell_size.m_height)));
    auto get_copies = [&] {
      auto copies = std::vector<NodeId>();
      for(auto& cell : document.get(grid).m_children) {
        copies.push_back(find_nested(document, cell, component));
      }
      REQUIRE(copies.size() == 2);
      return copies;
    };
    auto get_names = [&] {
      auto names =
        std::vector<decltype(get_named_overrides(document, NodeId()))>();
      for(auto& copy : get_copies()) {
        auto row = document.get(copy).m_children.back();
        for(auto& instance :
            {copy, row, document.get(row).m_children.back()}) {
          names.push_back(get_named_overrides(document, instance));
        }
      }
      return names;
    };
    auto require_own_changes = [&] (const Color& dot) {
      for(auto& copy : get_copies()) {
        auto layers = get_layers(copy);
        REQUIRE(get_fill(document, layers[0]) == make_color(0, 255, 0));
        REQUIRE(get_bounds(document, layers[0], Matrix())->get_size() ==
          Size(50, 20));
        auto& label = resolve_node(document, layers[1]);
        REQUIRE(*label.get_text()->m_content == u"Cancel");
        REQUIRE(label.get_text()->m_runs.front().m_style.m_color ==
          Color(1, 0, 0, 1));
        REQUIRE(!label.m_header.m_is_visible);
        REQUIRE(get_transform(document, layers[1]) ==
          make_translation(17, 8));
        REQUIRE(get_fill(document, layers[2]) == dot);
      }
    };
    auto require_state = [&] (const Color& fill, const Size& size,
        const std::u16string& content, const Matrix& place) {
      for(auto& copy : get_copies()) {
        auto layers = get_layers(copy);
        REQUIRE(get_fill(document, layers[0]) == fill);
        REQUIRE(
          get_bounds(document, layers[0], Matrix())->get_size() == size);
        auto& label = resolve_node(document, layers[1]);
        REQUIRE(*label.get_text()->m_content == content);
        REQUIRE(label.m_header.m_is_visible);
        REQUIRE(get_transform(document, layers[1]) == place);
        REQUIRE(get_fill(document, layers[2]) == make_color(1, 2, 3));
      }
      for(auto& entry : get_names()) {
        REQUIRE(entry.empty());
      }
    };
    auto names = get_names();
    for(auto& entry : names) {
      REQUIRE(entry.size() == 2);
    }
    auto black = get_fill(document, get_layers(get_copies()[0])[2]);
    require_own_changes(black);
    require_undoable(history, std::make_unique<SetInstanceStateCommand>(
      std::vector{get_copies()[1]}, state));
    require_state(
      make_color(255, 0, 0), Size(80, 30), u"OK", make_translation(10, 5));
    auto main_layers = document.get(parts.m_group).m_children;
    history.execute(make_fill(main_layers[0], make_color(0, 0, 255)));
    history.execute(make_bounds_command(
      document, main_layers[0], Rect(0, 0, 70, 35), estimate_text_bounds));
    history.execute(std::make_unique<EditTextCommand>(
      main_layers[1], make_text(u"Apply")));
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{main_layers[1]}, Point(1, 1), "Move"));
    require_state(make_color(0, 0, 255), Size(70, 35), u"Apply",
      make_translation(11, 6));
    require_undoable(history, std::make_unique<SetInstanceStateCommand>(
      std::vector{get_copies()[0]}, StateId()));
    REQUIRE(get_names() == names);
    require_own_changes(black);
    history.execute(std::make_unique<ResetOverridesCommand>(get_copies()));
    for(auto& entry : get_names()) {
      REQUIRE(entry.empty());
    }
    for(auto& copy : get_copies()) {
      auto layers = get_layers(copy);
      REQUIRE(get_fill(document, layers[0]) == make_color(0, 0, 255));
      REQUIRE(*resolve_node(document, layers[1]).get_text()->m_content ==
        u"Apply");
    }
    require_xd_form(document);
  }

  TEST_CASE("unchanged_layers_in_another_state") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto row = NodeId();
    auto panel = NodeId();
    {
      auto transaction = Transaction(document);
      auto stack = Group();
      stack.m_stack = Stack(Orientation::HORIZONTAL);
      row = transaction.append(parts.m_artboard,
        make_header("Row", make_translation(20, 100)), stack);
      panel = transaction.append(parts.m_artboard,
        make_header("Panel", make_translation(20, 200)), Group());
      transaction.append(panel, make_header("Edge", make_translation(0, 60)),
        make_rectangle_shape(90, 2));
      transaction.commit();
    }
    auto button = make_component(history, parts.m_group);
    for(auto i : {0, 1, 2}) {
      add_instance(history, button, row, 100 * i, 0);
    }
    history.execute(std::make_unique<SetStackSpacingCommand>(
      std::vector{row}, 10, estimate_text_bounds));
    add_instance(history, make_component(history, row), panel, 0, 0);
    auto component = make_component(history, panel);
    auto get_buttons = [&] (const NodeId& root) {
      return document.get(document.get(root).m_children.back()).m_children;
    };
    auto get_label = [&] (const NodeId& root, std::size_t index) {
      return document.get(get_buttons(root)[index]).m_children.back();
    };
    auto get_content = [&] (const NodeId& root, std::size_t index) {
      return *resolve_node(
        document, get_label(root, index)).get_text()->m_content;
    };
    auto write = [&] (const NodeId& root, std::size_t index,
        const std::u16string& content) {
      auto label = get_label(root, index);
      edit(history, label,
        std::make_unique<EditTextCommand>(label, make_text(content)));
    };
    auto space = [&] (const NodeId& root, std::size_t index, double spacing) {
      auto item = get_buttons(root)[index];
      edit(history, item, std::make_unique<SetStackSpacingCommand>(
        document.get(item).m_parent, item, spacing, estimate_text_bounds));
    };
    write(panel, 1, u"Own");
    auto& added = static_cast<const AddStateCommand&>(*history.execute(
      std::make_unique<AddStateCommand>(component, "On", StateKind::NEW)));
    auto state = added.get_state();
    write(panel, 0, u"On");
    space(panel, 1, 25);
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{panel}, StateId()));
    auto copies = std::vector<NodeId>();
    for(auto i : {0, 1}) {
      copies.push_back(add_instance(
        history, component, parts.m_artboard, 200, 20 + 100 * i));
      write(copies.back(), 2, u"Cancel");
    }
    space(copies[1], 2, 4);
    auto get_names = [&] {
      auto names =
        std::vector<decltype(get_named_overrides(document, NodeId()))>();
      for(auto& copy : copies) {
        auto instances = get_buttons(copy);
        instances.push_back(document.get(copy).m_children.back());
        instances.push_back(copy);
        for(auto& instance : instances) {
          names.push_back(get_named_overrides(document, instance));
        }
      }
      return names;
    };
    auto require_margins = [&] (double first, double second) {
      for(auto& copy : copies) {
        auto buttons = get_buttons(copy);
        REQUIRE(get_item_margin(document, buttons[2]) ==
          (copy == copies[0] ? first : 4));
        REQUIRE(get_item_margin(document, buttons[1]) == second);
        REQUIRE(get_content(copy, 2) == u"Cancel");
      }
    };
    auto require_state = [&] (double first, double second,
        const std::u16string& content) {
      for(auto& copy : copies) {
        auto buttons = get_buttons(copy);
        REQUIRE(get_item_margin(document, buttons[2]) == first);
        REQUIRE(get_item_margin(document, buttons[1]) == second);
        REQUIRE(get_content(copy, 2) == content);
      }
      for(auto& entry : get_names()) {
        REQUIRE(entry.empty());
      }
    };
    auto names = get_names();
    REQUIRE(names[0].empty());
    REQUIRE(names[1].empty());
    for(auto i : {2, 3, 4}) {
      REQUIRE(names[i].size() == 1);
    }
    require_margins(10, 10);
    require_undoable(
      history, std::make_unique<SetInstanceStateCommand>(copies, state));
    require_state(10, 25, u"OK");
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{panel}, state));
    write(panel, 0, u"Later");
    write(panel, 2, u"Other");
    space(panel, 2, 12);
    space(panel, 1, 30);
    require_state(12, 30, u"Other");
    auto label = document.get(parts.m_group).m_children.back();
    history.execute(
      std::make_unique<EditTextCommand>(label, make_text(u"Base")));
    REQUIRE(get_content(panel, 1) == u"Own");
    for(auto& copy : copies) {
      REQUIRE(get_content(copy, 0) == u"Later");
      REQUIRE(get_content(copy, 1) == u"Own");
    }
    history.execute(
      std::make_unique<SetInstanceStateCommand>(copies, StateId()));
    REQUIRE(get_names() == names);
    require_margins(10, 10);
    history.execute(std::make_unique<ResetOverridesCommand>(copies));
    for(auto& entry : get_names()) {
      REQUIRE(entry.empty());
    }
    require_xd_form(document);
  }

  TEST_CASE("nested_overrides_of_switched_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto panel = NodeId();
    {
      auto transaction = Transaction(document);
      panel = transaction.append(parts.m_artboard,
        make_header("Panel", make_translation(20, 200)), Group());
      transaction.append(panel, make_header("Edge", make_translation(0, 60)),
        make_rectangle_shape(90, 2));
      transaction.commit();
    }
    auto button = make_component(history, parts.m_group);
    auto nested = add_instance(history, button, panel, 0, 0);
    auto component = make_component(history, panel);
    auto label = document.get(nested).m_children.back();
    edit(history, label,
      std::make_unique<EditTextCommand>(label, make_text(u"Own")));
    auto& added = static_cast<const AddStateCommand&>(*history.execute(
      std::make_unique<AddStateCommand>(component, "On", StateKind::NEW)));
    auto state = added.get_state();
    auto require_own_text = [&] {
      nested = document.get(panel).m_children.back();
      label = document.get(nested).m_children.back();
      REQUIRE(*resolve_node(document, label).get_text()->m_content == u"Own");
    };
    auto main_label = document.get(parts.m_group).m_children.back();
    for(auto& shown : {StateId(), state, StateId()}) {
      require_undoable(history, std::make_unique<SetInstanceStateCommand>(
        std::vector{panel}, shown));
      require_own_text();
      auto master =
        document.get_resources().m_components.at(component).m_master;
      auto master_nested = document.get(master).m_children.back();
      auto master_label = document.get(master_nested).m_children.back();
      auto names = std::vector<std::string>();
      if(shown.is_nil()) {
        names = get_overridden(document, master_nested, master_label);
      }
      REQUIRE(get_overridden(document, nested, label) == names);
      history.execute(std::make_unique<EditTextCommand>(
        main_label, make_text(u"Base")));
      require_own_text();
      REQUIRE(history.undo());
    }
  }

  TEST_CASE("interactions_in_another_state") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "On", StateKind::NEW));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{parts.m_group}, state));
    history.execute(std::make_unique<DeleteCommand>(
      std::vector{document.get(parts.m_group).m_children.back()}));
    command = history.execute(std::make_unique<InsertNodeCommand>(
      "Rectangle", instance, make_header("Extra"),
      make_rectangle_shape(4, 4)));
    auto extra = static_cast<const InsertNodeCommand&>(*command).get_node();
    auto children = document.get(instance).m_children;
    REQUIRE(children.size() == 3);
    auto added = std::vector<Interaction>();
    {
      auto transaction = Transaction(document);
      for(auto& owner : {parts.m_artboard, children[0], extra, instance,
          children[1], children[0]}) {
        auto action = ArtboardTransition();
        action.m_destination = parts.m_artboard;
        added.push_back(Interaction(
          generate_node_id(), owner, TapTrigger(), action));
        transaction.add_interaction(added.back());
      }
      transaction.commit();
    }
    auto get_added = [&] {
      auto interactions = std::vector<Interaction>();
      for(auto& interaction : document.get_prototype().m_interactions) {
        if(std::ranges::contains(
            added, interaction.m_id, &Interaction::m_id)) {
          interactions.push_back(interaction);
        }
      }
      return interactions;
    };
    REQUIRE(get_added() == added);
    require_undoable(history, std::make_unique<SetInstanceStateCommand>(
      std::vector{instance}, state));
    auto shown = document.get(instance).m_children;
    REQUIRE(shown.size() == 1);
    auto& interactions = document.get_prototype().m_interactions;
    REQUIRE(
      std::ranges::count(interactions, shown[0], &Interaction::m_owner) == 0);
    require_undoable(history, std::make_unique<SetInstanceStateCommand>(
      std::vector{instance}, StateId()));
    REQUIRE(document.get(instance).m_children == children);
    REQUIRE(get_added() == std::vector{
      added[0], added[3], added[1], added[2], added[4], added[5]});
  }

  TEST_CASE("interactions_of_several_instances_in_another_state") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instances = std::vector<NodeId>();
    for(auto i = 1; i != 4; ++i) {
      instances.push_back(
        add_instance(history, component, parts.m_artboard, 200, 50 * i));
    }
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "On", StateKind::NEW));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    auto added = std::vector<Interaction>();
    {
      auto transaction = Transaction(document);
      auto add = [&] (const NodeId& owner) {
        auto action = ArtboardTransition();
        action.m_destination = parts.m_artboard;
        added.push_back(Interaction(
          generate_node_id(), owner, TapTrigger(), action));
        transaction.add_interaction(added.back());
      };
      for(auto i = std::size_t(0); i != 2; ++i) {
        add(parts.m_artboard);
        for(auto& instance : instances) {
          add(document.get(instance).m_children[i]);
          add(instance);
        }
      }
      transaction.commit();
    }
    auto get_added = [&] {
      auto interactions = std::vector<Interaction>();
      for(auto& interaction : document.get_prototype().m_interactions) {
        if(std::ranges::contains(
            added, interaction.m_id, &Interaction::m_id)) {
          interactions.push_back(interaction);
        }
      }
      return interactions;
    };
    REQUIRE(get_added() == added);
    auto expected = std::vector{added[0], added[2], added[3], added[4],
      added[6], added[7], added[9], added[10], added[11], added[13],
      added[5], added[12], added[1], added[8]};
    auto switched = std::vector{instances[2], instances[0]};
    require_undoable(history,
      std::make_unique<SetInstanceStateCommand>(switched, state));
    REQUIRE(get_added() == expected);
    for(auto& instance : switched) {
      REQUIRE(get_role(document, instance).m_states.size() == 1);
    }
    require_undoable(history,
      std::make_unique<SetInstanceStateCommand>(switched, StateId()));
    REQUIRE(get_added() == expected);
    require_undoable(history,
      std::make_unique<SetInstanceStateCommand>(switched, state));
    REQUIRE(get_added() == expected);
  }

  TEST_CASE("stored_state") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    auto rectangle = document.get(instance).m_children.front();
    edit(history, rectangle, make_fill(rectangle, make_color(0, 0, 255)));
    auto tree = document.get_resources().m_components.at(component).
      m_states.front().m_tree;
    auto own = NodeId();
    auto tip = NodeId();
    {
      auto transaction = Transaction(document);
      own = transaction.insert_root(make_header("Button"), Group());
      auto group = *document.get(instance).get_group();
      auto record = ComponentState();
      record.m_id = state;
      record.m_name = "Button";
      record.m_tree = own;
      for(auto& child : document.get(tree).m_children) {
        record.m_sync_map.emplace(
          transaction.append(own, make_header(""), Reference(child)), child);
      }
      tip = transaction.append(own, make_header("Tip",
        make_translation(0, 30)), make_rectangle_shape(120, 20));
      record.m_overrides.m_added.push_back(tip);
      record.m_size = Size(120, 50);
      record.m_overflow = Margins(2, 36, 18, 4);
      group.m_component_instance->m_states.push_back(record);
      transaction.replace_payload(instance, group);
      for(auto& owner : {rectangle, tip, instance}) {
        auto action = ArtboardTransition();
        action.m_destination = parts.m_artboard;
        transaction.add_interaction(Interaction(
          generate_node_id(), owner, TapTrigger(), action));
      }
      transaction.commit();
    }
    auto count_interactions = [&] (const NodeId& owner) {
      return std::ranges::count(document.get_prototype().m_interactions,
        owner, &Interaction::m_owner);
    };
    auto shown = document.get(instance).m_children;
    auto size = get_role(document, instance).m_size;
    auto transform = get_transform(document, instance);
    require_undoable(history, std::make_unique<SetInstanceStateCommand>(
      std::vector{instance}, state));
    auto& role = get_role(document, instance);
    REQUIRE(role.m_state == state);
    REQUIRE(role.m_size == Size(120, 50));
    REQUIRE(role.m_overflow == Margins(2, 36, 18, 4));
    auto shown_tip = document.get(instance).m_children.back();
    REQUIRE(document.get(shown_tip).m_header.m_name == "Tip");
    REQUIRE(role.m_overrides.m_added == std::vector{shown_tip});
    REQUIRE(count_interactions(shown_tip) == 1);
    REQUIRE(count_interactions(rectangle) == 1);
    REQUIRE(count_interactions(instance) == 1);
    REQUIRE(get_transform(document, instance) ==
      transform * make_translation(-4, -2));
    REQUIRE(role.m_states.size() == 1);
    REQUIRE(role.m_states.front().m_id == component);
    REQUIRE(role.m_states.front().m_tree == own);
    REQUIRE(role.m_states.front().m_size == size);
    REQUIRE(document.get(own).m_children.size() == shown.size());
    require_undoable(history, std::make_unique<SetInstanceStateCommand>(
      std::vector{instance}, component));
    auto& restored = get_role(document, instance);
    REQUIRE(restored.m_state.is_nil());
    REQUIRE(restored.m_size == size);
    REQUIRE(document.get(instance).m_children.size() == shown.size());
    auto restored_rectangle = document.get(instance).m_children.front();
    REQUIRE(get_fill(document, restored_rectangle) == make_color(0, 0, 255));
    REQUIRE(restored.m_overrides.m_properties.contains(restored_rectangle));
    REQUIRE(get_transform(document, instance) == transform);
    REQUIRE(restored.m_states.size() == 1);
    REQUIRE(restored.m_states.front().m_id == state);
    REQUIRE(restored.m_states.front().m_tree == own);
    REQUIRE(count_interactions(restored_rectangle) == 1);
    REQUIRE(count_interactions(tip) == 1);
    REQUIRE(count_interactions(instance) == 2);
    REQUIRE(document.get(document.get(own).m_children.back()).
      m_header.m_name == "Tip");
  }

  TEST_CASE("overridden_states") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    auto change = [&] {
      auto rectangle = document.get(instance).m_children.front();
      edit(history, rectangle, make_fill(rectangle, make_color(0, 0, 255)));
    };
    auto show = [&] (const StateId& state) {
      history.execute(std::make_unique<SetInstanceStateCommand>(
        std::vector{instance}, state));
    };
    REQUIRE(get_overridden_states(document, instance).empty());
    history.execute(
      std::make_unique<SetOpacityCommand>(std::vector{instance}, 0.5));
    REQUIRE(get_overridden_states(document, instance).empty());
    show(state);
    REQUIRE(get_overridden_states(document, instance).empty());
    show(component);
    change();
    REQUIRE(get_overridden_states(document, instance) ==
      std::vector{component});
    show(state);
    REQUIRE(get_overridden_states(document, instance) ==
      std::vector{component});
    change();
    REQUIRE(get_overridden_states(document, instance) ==
      std::vector{state, component});
    history.execute(
      std::make_unique<ResetOverridesCommand>(std::vector{instance}));
    REQUIRE(get_overridden_states(document, instance) ==
      std::vector{component});
    show(component);
    REQUIRE(get_overridden_states(document, instance) ==
      std::vector{component});
    history.execute(
      std::make_unique<ResetOverridesCommand>(std::vector{instance}));
    REQUIRE(get_overridden_states(document, instance).empty());
    edit(history, document.get(parts.m_group).m_children.front(),
      make_fill(document.get(parts.m_group).m_children.front(),
        make_color(0, 255, 0)));
    REQUIRE(get_overridden_states(document, parts.m_group).empty());
    REQUIRE(get_overridden_states(document, parts.m_artboard).empty());
  }

  TEST_CASE("stored_state_with_background") {
    auto document = Document();
    auto parts = build_parts(document);
    {
      auto transaction = Transaction(document);
      auto group = *document.get(parts.m_group).get_group();
      auto stack = Stack();
      stack.m_orientation = Orientation::HORIZONTAL;
      stack.m_has_background = true;
      group.m_stack = stack;
      transaction.replace_payload(parts.m_group, group);
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    auto rectangle = document.get(instance).m_children.front();
    edit(history, rectangle, make_fill(rectangle, make_color(0, 0, 255)));
    auto tree = document.get_resources().m_components.at(component).
      m_states.front().m_tree;
    {
      auto transaction = Transaction(document);
      auto own = transaction.insert_root(
        make_header("Button"), *document.get(instance).get_group());
      auto payload = *document.get(own).get_group();
      payload.m_component_instance = std::nullopt;
      transaction.replace_payload(own, payload);
      auto group = *document.get(instance).get_group();
      auto record = ComponentState();
      record.m_id = state;
      record.m_name = "Button";
      record.m_tree = own;
      for(auto& child : document.get(tree).m_children) {
        record.m_sync_map.emplace(
          transaction.append(own, make_header(""), Reference(child)), child);
      }
      record.m_size = get_role(document, instance).m_size;
      group.m_component_instance->m_states.push_back(record);
      transaction.replace_payload(instance, group);
      transaction.commit();
    }
    REQUIRE(document.get(instance).get_group()->m_stack->m_has_background);
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{instance}, state));
    REQUIRE(get_role(document, instance).m_state == state);
    REQUIRE(document.get(instance).get_group()->m_stack->m_has_background);
    auto& stored = get_role(document, instance).m_states.front();
    REQUIRE(document.get(stored.m_tree).get_group()->m_stack->
      m_has_background);
  }

  TEST_CASE("copies_of_switched_nested_instance") {
    auto document = Document();
    auto parts = build_parts(document);
    auto outer_main = NodeId();
    {
      auto transaction = Transaction(document);
      outer_main =
        transaction.append(parts.m_artboard, make_header("Card"), Group());
      transaction.append(
        outer_main, make_header("Back"), make_rectangle_shape(9, 9));
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    add_instance(history, component, outer_main, 20, 20);
    auto outer = make_component(history, outer_main);
    auto instance = add_instance(history, outer, parts.m_artboard, 200, 150);
    auto& components = document.get_resources().m_components;
    auto nested =
      document.get(components.at(outer).m_master).m_children.back();
    auto copy = document.get(instance).m_children.back();
    REQUIRE(get_instance_role(document.get(copy)));
    auto tree = components.at(component).m_states.front().m_tree;
    auto own = NodeId();
    auto tip = NodeId();
    {
      auto transaction = Transaction(document);
      own = transaction.insert_root(make_header("Button"), Group());
      auto group = *document.get(nested).get_group();
      auto record = ComponentState();
      record.m_id = state;
      record.m_name = "Button";
      record.m_tree = own;
      for(auto& child : document.get(tree).m_children) {
        record.m_sync_map.emplace(
          transaction.append(own, make_header(""), Reference(child)), child);
      }
      tip = transaction.append(own, make_header("Tip",
        make_translation(0, 30)), make_rectangle_shape(120, 20));
      record.m_overrides.m_added.push_back(tip);
      record.m_size = Size(120, 50);
      record.m_overflow = Margins(0, 40, 20, 0);
      group.m_component_instance->m_states.push_back(record);
      transaction.replace_payload(nested, group);
      transaction.commit();
    }
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{nested}, state));
    REQUIRE(get_role(document, nested).m_size == Size(120, 50));
    auto shown_tip = document.get(nested).m_children.back();
    REQUIRE(document.get(shown_tip).m_header.m_name == "Tip");
    auto& role = get_role(document, copy);
    REQUIRE(role.m_state == state);
    REQUIRE(role.m_size == Size(120, 50));
    REQUIRE(role.m_overflow == Margins(0, 40, 20, 0));
    auto& children = document.get(copy).m_children;
    REQUIRE(children.size() == document.get(nested).m_children.size());
    REQUIRE(role.m_sync_map.at(children.back()) == shown_tip);
    REQUIRE(resolve_node(document, children.back()).get_shape());
  }

  TEST_CASE("swap_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto first = make_component(history, parts.m_group);
    auto loose = NodeId();
    {
      auto transaction = Transaction(document);
      loose = transaction.append(NodeId(), make_header("Loose"),
        make_rectangle_shape(10, 10));
      transaction.commit();
    }
    auto second = make_component(history, loose);
    auto instance = add_instance(history, first, parts.m_artboard, 200, 20);
    history.execute(
      std::make_unique<SetOpacityCommand>(std::vector{instance}, 0.5));
    history.execute(
      std::make_unique<SetVisibilityCommand>(std::vector{instance}, false));
    history.execute(std::make_unique<RenameCommand>(instance, "Custom"));
    auto command = require_undoable(history,
      std::make_unique<SwapComponentCommand>(std::vector{instance}, second));
    REQUIRE(history.get_undo_label() == "Replace Component");
    auto swapped = command->get_selection()->front();
    REQUIRE(!document.find(instance));
    REQUIRE(get_role(document, swapped).m_component == second);
    auto& node = document.get(swapped);
    REQUIRE(node.m_parent == parts.m_artboard);
    REQUIRE(node.m_header.m_transform == make_translation(200, 20));
    REQUIRE(node.m_header.m_opacity == 0.5);
    REQUIRE(!node.m_header.m_is_visible);
    REQUIRE(node.m_header.m_name == "Custom");
    REQUIRE(node.m_header.m_has_custom_name);
    REQUIRE(get_role(document, swapped).m_is_name_inherited);
  }

  TEST_CASE("swap_main_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto first = make_component(history, parts.m_group);
    auto loose = NodeId();
    {
      auto transaction = Transaction(document);
      loose = transaction.append(NodeId(), make_header("Loose"),
        make_rectangle_shape(10, 10));
      transaction.commit();
    }
    auto second = make_component(history, loose);
    auto instance = add_instance(history, first, parts.m_artboard, 200, 20);
    auto command = history.execute(std::make_unique<SwapComponentCommand>(
      std::vector{parts.m_group}, second));
    REQUIRE(command->get_selection()->size() == 1);
    REQUIRE(!document.find(parts.m_group));
    REQUIRE(!document.find(instance));
    REQUIRE(find_instances(document, first).empty());
    REQUIRE(find_instances(document, second).size() == 3);
  }

  TEST_CASE("root_override") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    require_undoable(history,
      std::make_unique<SetOpacityCommand>(std::vector{instance}, 0.5));
    REQUIRE(get_role(document, instance).m_overrides == Overrides());
    require_undoable(history, std::make_unique<SetVisibilityCommand>(
      std::vector{parts.m_group}, false));
    auto master = document.get_resources().m_components.at(component).
      m_master;
    REQUIRE(document.get(master).m_header.m_is_visible);
    REQUIRE(document.get(instance).m_header.m_is_visible);
    REQUIRE(document.get(instance).m_header.m_opacity == 0.5);
  }

  TEST_CASE("state_sizes") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    history.execute(std::make_unique<AddStateCommand>(
      component, "Hover", StateKind::HOVER));
    history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
      parts.m_group, make_header("Dot", make_translation(100, 100)),
      make_rectangle_shape(50, 50)));
    auto& definition = document.get_resources().m_components.at(component);
    REQUIRE(definition.m_states.front().m_size == Size(150, 150));
    REQUIRE(definition.m_size != Size(150, 150));
  }

  TEST_CASE("duplicate_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto command = history.execute(
      std::make_unique<DuplicateCommand>(std::vector{parts.m_group}));
    auto copy = command->get_selection()->front();
    REQUIRE(!get_role(document, copy).m_is_main);
    REQUIRE(get_role(document, parts.m_group).m_is_main);
    REQUIRE(find_main_component(document, component) == parts.m_group);
  }

  TEST_CASE("rename_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto plain = add_instance(history, component, parts.m_artboard, 200, 20);
    auto custom = add_instance(history, component, parts.m_artboard, 200, 60);
    history.execute(std::make_unique<RenameCommand>(custom, "Custom"));
    auto nested = add_instance(history, component, parts.m_artboard, 0, 150);
    auto outer_main = nested;
    auto outer = make_component(history, outer_main);
    auto outer_instance =
      add_instance(history, outer, parts.m_artboard, 0, 250);
    history.execute(
      std::make_unique<AddStateCommand>(outer, "Pressed", StateKind::NEW));
    auto& outer_definition = document.get_resources().m_components.at(outer);
    auto outer_master = outer_definition.m_master;
    auto state_tree = outer_definition.m_states.front().m_tree;
    require_undoable(
      history, std::make_unique<RenameComponentCommand>(component, "Primary"));
    REQUIRE(history.get_undo_label() == "Rename Component");
    auto get_name = [&] (const NodeId& id) {
      return find_rendered_header(document, id)->m_name;
    };
    auto& definition = document.get_resources().m_components.at(component);
    REQUIRE(definition.m_name == "Primary");
    REQUIRE(document.get(definition.m_master).m_header.m_name == "Primary");
    REQUIRE(document.get(definition.m_master).m_header.m_has_custom_name);
    for(auto& id : {parts.m_group, plain}) {
      REQUIRE(get_name(id) == "Primary");
      REQUIRE(document.get(id).m_header.m_has_custom_name);
      REQUIRE(get_role(document, id).m_is_name_inherited);
    }
    REQUIRE(get_name(nested) == "Primary");
    REQUIRE(get_name(custom) == "Custom");
    REQUIRE(!get_role(document, custom).m_is_name_inherited);
    REQUIRE(get_name(document.get(outer_master).m_children.front()) ==
      "Primary");
    REQUIRE(get_name(document.get(outer_instance).m_children.front()) ==
      "Primary");
    REQUIRE(get_name(document.get(state_tree).m_children.front()) ==
      "Primary");
    REQUIRE(get_overridden(document, outer_instance,
      document.get(outer_instance).m_children.front()).empty());
    REQUIRE(get_name(outer_main) != "Primary");
    REQUIRE(history.undo());
    REQUIRE(get_name(plain) == "Button");
    REQUIRE(get_name(nested) == "Button");
    REQUIRE(document.get_resources().m_components.at(component).m_name ==
      "Button");
  }

  TEST_CASE("rename_main_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    require_undoable(history,
      std::make_unique<RenameCommand>(parts.m_group, " Forms / Secondary "));
    REQUIRE(history.get_undo_label() == "Rename");
    REQUIRE(document.get_resources().m_components.at(component).m_name ==
      "Secondary");
    for(auto& id : {parts.m_group, instance}) {
      REQUIRE(document.get(id).m_header.m_name == "Secondary");
      REQUIRE(get_role(document, id).m_is_name_inherited);
    }
    auto& resources = document.get_resources();
    auto master = resources.m_components.at(component).m_master;
    REQUIRE(get_group_path(resources, master) ==
      std::vector<std::string>({"Forms"}));
    REQUIRE(!history.execute(std::make_unique<RenameCommand>(
      parts.m_group, "Forms/Secondary")));
    REQUIRE(!history.execute(
      std::make_unique<RenameCommand>(parts.m_group, " / ")));
    require_undoable(history,
      std::make_unique<RenameCommand>(parts.m_group, "Secondary"));
    REQUIRE(get_group_path(resources, master).empty());
    REQUIRE(resources.m_asset_groups.empty());
    REQUIRE(document.get(parts.m_group).m_header.m_name == "Secondary");
  }

  TEST_CASE("rename_instance") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    require_undoable(history,
      std::make_unique<RenameCommand>(instance, "Forms /Label "));
    auto& header = document.get(instance).m_header;
    REQUIRE(header.m_name == "Label");
    REQUIRE(header.m_has_custom_name);
    REQUIRE(!get_role(document, instance).m_is_name_inherited);
    REQUIRE(document.get_resources().m_components.at(component).m_name ==
      "Button");
    REQUIRE(!history.execute(std::make_unique<RenameCommand>(instance, "")));
    history.execute(
      std::make_unique<RenameComponentCommand>(component, "Primary"));
    REQUIRE(document.get(instance).m_header.m_name == "Label");
  }

  TEST_CASE("reset_overrides_name") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto command = history.execute(std::make_unique<MakeComponentCommand>(
      std::vector{parts.m_rectangle, parts.m_label}));
    auto component =
      static_cast<const MakeComponentCommand&>(*command).get_component();
    add_instance(history, component, parts.m_artboard, 200, 20);
    auto instance = add_instance(history, component, parts.m_artboard, 0, 150);
    REQUIRE(document.get(instance).m_header.m_name ==
      "Component 1 \xE2\x80\x93 3");
    history.execute(std::make_unique<RenameCommand>(instance, "Renamed"));
    require_undoable(history,
      std::make_unique<ResetOverridesCommand>(std::vector{instance}));
    auto& header = document.get(instance).m_header;
    REQUIRE(header.m_name == "Component 1 \xE2\x80\x93 3");
    REQUIRE(!header.m_has_custom_name);
    REQUIRE(!get_role(document, instance).m_is_name_inherited);
  }

  TEST_CASE("delete_components") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto plain = add_instance(history, component, parts.m_artboard, 200, 20);
    auto nested = add_instance(history, component, parts.m_artboard, 0, 150);
    auto outer_main = nested;
    auto outer = make_component(history, outer_main);
    auto outer_instance =
      add_instance(history, outer, parts.m_artboard, 0, 250);
    auto add = history.execute(std::make_unique<AddStateCommand>(
      component, "Hover", StateKind::HOVER));
    auto hover = static_cast<const AddStateCommand&>(*add).get_state();
    history.execute(std::make_unique<AddStateCommand>(
      outer, "Pressed", StateKind::NEW));
    auto& resources = document.get_resources();
    auto master = resources.m_components.at(component).m_master;
    auto outer_master = resources.m_components.at(outer).m_master;
    auto state_tree = resources.m_components.at(outer).m_states.front().m_tree;
    auto nested_master = document.get(outer_master).m_children.front();
    REQUIRE(can_delete_component(document, component));
    auto recorded = require_undoable(history,
      std::make_unique<DeleteComponentsCommand>(std::vector{component},
        std::vector{plain, parts.m_artboard, parts.m_group}));
    REQUIRE(history.get_undo_label() == "Delete Components");
    REQUIRE(!resources.m_components.contains(component));
    REQUIRE(resources.m_components.contains(outer));
    REQUIRE(!document.find(master));
    auto selection = *recorded->get_selection();
    REQUIRE(selection.size() == 3);
    REQUIRE(selection[1] == parts.m_artboard);
    auto nested_group = document.get(outer_master).m_children.front();
    for(auto& id : {selection[0], selection[2], nested_group}) {
      auto& node = document.get(id);
      REQUIRE(!get_instance_role(node));
      REQUIRE(node.m_header.m_name == "Button");
      REQUIRE(node.m_children.size() == 2);
      for(auto& child : node.m_children) {
        REQUIRE(!document.get(child).get_reference());
      }
    }
    for(auto& id : {plain, parts.m_group, nested_master}) {
      REQUIRE(!document.find(id));
    }
    auto state_copy = document.get(state_tree).m_children.front();
    REQUIRE(!get_instance_role(document.get(state_copy)));
    REQUIRE(resources.m_components.at(outer).m_states.front().
      m_sync_map.at(state_copy) == nested_group);
    auto instance_copy = document.get(outer_instance).m_children.front();
    REQUIRE(!get_instance_role(document.get(instance_copy)));
    REQUIRE(get_role(document, outer_instance).m_sync_map.at(instance_copy) ==
      nested_group);
    REQUIRE(std::none_of(document.get_prototype().m_interactions.begin(),
      document.get_prototype().m_interactions.end(),
      [&] (const auto& interaction) {
        auto transition =
          std::get_if<StateTransition>(&interaction.m_action);
        return transition && transition->m_state == hover;
      }));
    for(auto& interaction : document.get_prototype().m_interactions) {
      REQUIRE(document.find(interaction.m_owner));
    }
    REQUIRE_THROWS_AS(history.execute(std::make_unique<DeleteComponentsCommand>(
      std::vector{component})), std::invalid_argument);
    REQUIRE(history.undo());
    REQUIRE(get_role(document, plain).m_component == component);
    REQUIRE(get_role(document, nested_master).m_component == component);
    REQUIRE(!document.find(selection[0]));
  }

  TEST_CASE("delete_single_group_component") {
    auto document = Document();
    auto parts = build_parts(document);
    {
      auto transaction = Transaction(document);
      auto header = document.get(parts.m_group).m_header;
      header.m_opacity = 0.5;
      transaction.replace_header(header);
      transaction.commit();
    }
    auto history = History(document);
    auto command = history.execute(
      std::make_unique<MakeComponentCommand>(std::vector{parts.m_group}));
    auto& made = static_cast<const MakeComponentCommand&>(*command);
    auto main = made.get_main();
    auto component = made.get_component();
    REQUIRE(document.get(parts.m_group).m_parent == main);
    auto transform = document.get(main).m_header.m_transform *
      document.get(parts.m_group).m_header.m_transform;
    require_undoable(history, std::make_unique<DeleteComponentsCommand>(
      std::vector{component}));
    REQUIRE(!document.find(main));
    auto& group = document.get(parts.m_group);
    REQUIRE(group.m_parent == parts.m_artboard);
    REQUIRE(group.m_header.m_opacity == 0.5);
    require_near(group.m_header.m_transform, transform);
    REQUIRE(group.m_header.m_name == "Button");
  }

  TEST_CASE("delete_linked_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    {
      auto transaction = Transaction(document);
      auto definition = document.get_resources().m_components.at(component);
      definition.m_link = ComponentLink("cloud-asset://library", "Library");
      transaction.replace_component(definition);
      transaction.commit();
    }
    REQUIRE(!can_delete_component(document, component));
    REQUIRE_THROWS_AS(history.execute(std::make_unique<DeleteComponentsCommand>(
      std::vector{component})), std::invalid_argument);
  }

  TEST_CASE("xd_naming") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto commands = CommandRegistry();
    add_component_commands(commands);
    auto command = history.execute(std::make_unique<MakeComponentCommand>(
      std::vector{parts.m_rectangle}));
    auto& made = static_cast<const MakeComponentCommand&>(*command);
    auto main = made.get_main();
    REQUIRE(document.get(main).m_header.m_name == "Background");
    REQUIRE(document.get(parts.m_rectangle).m_header.m_name == "Background");
    auto duplicate = [&] (const NodeId& id) {
      return history.execute(std::make_unique<DuplicateCommand>(
        std::vector{id}))->get_selection()->front();
    };
    auto first = duplicate(main);
    auto second = duplicate(main);
    REQUIRE(document.get(first).m_header.m_name == "Background");
    REQUIRE(document.get(second).m_header.m_name == "Background");
    history.execute(std::make_unique<RenameCommand>(main, "Card"));
    REQUIRE(document.get(first).m_header.m_name == "Card");
    REQUIRE(document.get(second).m_header.m_name == "Card");
    history.execute(std::make_unique<RenameCommand>(first, "Custom"));
    history.execute(std::make_unique<RenameCommand>(main, "Panel"));
    REQUIRE(document.get(first).m_header.m_name == "Custom");
    REQUIRE(document.get(second).m_header.m_name == "Panel");
    REQUIRE(!commands.make(
      "object.reset_main_state", document, std::vector{first}));
    auto copy = document.get(first).m_children.front();
    edit(history, copy, make_fill(copy, make_color(0, 255, 0)));
    auto reset = commands.make(
      "object.reset_main_state", document, std::vector{first});
    REQUIRE(reset);
    history.execute(std::move(reset));
    REQUIRE(document.get(first).m_header.m_name == "Panel");
    auto unnamed = NodeId();
    {
      auto transaction = Transaction(document);
      auto header = make_header("Rectangle 3");
      header.m_has_custom_name = false;
      unnamed = transaction.append(
        parts.m_artboard, header, make_rectangle_shape(10, 10));
      transaction.commit();
    }
    command = history.execute(
      std::make_unique<MakeComponentCommand>(std::vector{unnamed}));
    auto default_main =
      static_cast<const MakeComponentCommand&>(*command).get_main();
    REQUIRE(document.get(default_main).m_header.m_name ==
      "Component 1 \xE2\x80\x93 1");
    auto instance = duplicate(default_main);
    REQUIRE(document.get(instance).m_header.m_name ==
      "Component 1 \xE2\x80\x93 2");
    history.execute(std::make_unique<RenameCommand>(instance, "Foo"));
    REQUIRE(!commands.make(
      "object.reset_main_state", document, std::vector{instance}));
    copy = document.get(instance).m_children.front();
    edit(history, copy, make_fill(copy, make_color(0, 255, 0)));
    reset = commands.make(
      "object.reset_main_state", document, std::vector{instance});
    REQUIRE(reset);
    history.execute(std::move(reset));
    REQUIRE(document.get(instance).m_header.m_name ==
      "Component 1 \xE2\x80\x93 2");
  }

  TEST_CASE("restore_main_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{parts.m_group}));
    REQUIRE(find_main_component(document, component).is_nil());
    auto command = require_undoable(history,
      std::make_unique<RestoreMainComponentCommand>(
        component, make_translation(500, 0)));
    auto main =
      static_cast<const RestoreMainComponentCommand&>(*command).get_main();
    REQUIRE(document.is_on_canvas(main));
    REQUIRE(get_role(document, main).m_is_main);
    REQUIRE(find_main_component(document, component) == main);
    REQUIRE_THROWS_AS(history.execute(
      std::make_unique<RestoreMainComponentCommand>(component, Matrix())),
      std::invalid_argument);
  }

  TEST_CASE("edit_restored_main_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto rectangle = document.get(instance).m_children.front();
    edit(history, rectangle,
      std::make_unique<SetOpacityCommand>(std::vector{rectangle}, 0.5));
    {
      auto transaction = Transaction(document);
      auto shape = *document.get(rectangle).get_shape();
      shape.m_style.m_fill = SolidFill(make_color(0, 0, 255));
      transaction.replace_payload(rectangle, std::move(shape));
      auto header = document.get(rectangle).m_header;
      header.m_is_locked = true;
      transaction.replace_header(std::move(header));
      transaction.commit();
    }
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{parts.m_group}));
    auto command = history.execute(
      std::make_unique<RestoreMainComponentCommand>(
        component, make_translation(500, 0)));
    auto main =
      static_cast<const RestoreMainComponentCommand&>(*command).get_main();
    auto main_rectangle = document.get(main).m_children.front();
    REQUIRE(document.get(main_rectangle).get_reference());
    edit(history, main_rectangle, std::make_unique<SetVisibilityCommand>(
      std::vector{main_rectangle}, false));
    auto& header = document.get(rectangle).m_header;
    REQUIRE(!header.m_is_visible);
    REQUIRE(header.m_is_locked);
    REQUIRE(header.m_opacity == 0.5);
    REQUIRE(get_fill(document, rectangle) == make_color(0, 0, 255));
  }

  TEST_CASE("move_in_restored_main_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto inner = NodeId();
    auto dot = NodeId();
    {
      auto transaction = Transaction(document);
      inner = transaction.append(parts.m_group,
        make_header("Inner", make_translation(40, 5)), Group());
      dot = transaction.append(inner,
        make_header("Dot", make_translation(2, 3)), make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{parts.m_group}));
    auto command = history.execute(
      std::make_unique<RestoreMainComponentCommand>(
        component, make_translation(500, 0)));
    auto main =
      static_cast<const RestoreMainComponentCommand&>(*command).get_main();
    auto main_dot = document.get(document.get(main).m_children.back()).
      m_children.front();
    auto copy = document.get(document.get(instance).m_children.back()).
      m_children.front();
    REQUIRE(get_transform(document, copy) == make_translation(2, 3));
    edit(history, main_dot, std::make_unique<TranslateCommand>(
      std::vector{main_dot}, Point(7, 3)));
    REQUIRE(get_transform(document, main_dot) == make_translation(9, 6));
    REQUIRE(get_transform(document, copy) == make_translation(9, 6));
  }

  TEST_CASE("follow_main_transform_with_own_transform") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto copy = document.get(instance).m_children.back();
    {
      auto transaction = Transaction(document);
      auto reference = *document.get(copy).get_reference();
      reference.m_transform = make_translation(10.1, 5);
      transaction.replace_payload(copy, reference);
      transaction.commit();
    }
    auto count = history.get_undo_count();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{parts.m_label}, Point(7, 3)));
    REQUIRE(get_transform(document, parts.m_label) ==
      make_translation(17, 8));
    REQUIRE(get_transform(document, copy) == make_translation(17, 8));
    history.hold_settling();
    for(auto i = 0; i != 2; ++i) {
      history.merge(std::make_unique<TranslateCommand>(
        std::vector{parts.m_label}, Point(1, 0)));
    }
    history.release_settling();
    REQUIRE(get_transform(document, copy) == make_translation(19, 8));
    while(history.get_undo_count() != count) {
      history.undo();
    }
    REQUIRE(get_transform(document, copy) ==
      make_translation(10.1, 5));
  }

  TEST_CASE("padding_background_with_own_transform") {
    auto document = Document();
    auto parts = build_parts(document);
    auto tab = NodeId();
    auto box = NodeId();
    auto background = NodeId();
    {
      auto transaction = Transaction(document);
      tab = transaction.append(parts.m_artboard,
        make_header("Tab", make_translation(20, 100)), Group());
      box = transaction.append(tab, make_header("Box"), Group());
      background = transaction.append(box, make_header("Background"),
        make_rectangle_shape(50, 28));
      transaction.append(box, make_header("Mark", make_translation(8, 7)),
        make_rectangle_shape(34, 14));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{box}, true, estimate_text_bounds));
    auto component = make_component(history, tab);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto copy_box = document.get(instance).m_children.front();
    auto copy = document.get(copy_box).m_children.front();
    REQUIRE(document.get(copy).get_reference());
    {
      auto transaction = Transaction(document);
      auto reference = *document.get(copy).get_reference();
      reference.m_transform = make_translation(0, 0);
      transaction.replace_payload(copy, reference);
      auto outer = *document.get(copy_box).get_reference();
      outer.m_transform = make_translation(15, 0);
      transaction.replace_payload(copy_box, outer);
      transaction.commit();
    }
    history.execute(std::make_unique<SetPaddingValueCommand>(
      std::vector{box}, PaddingSide::ALL, 13, estimate_text_bounds));
    REQUIRE(get_transform(document, background) == make_translation(-5, -6));
    REQUIRE(get_transform(document, copy) == make_translation(-5, -6));
  }

  TEST_CASE("padding_background_in_main_frame") {
    auto document = Document();
    auto parts = build_parts(document);
    auto tab = NodeId();
    auto box = NodeId();
    auto background = NodeId();
    {
      auto transaction = Transaction(document);
      tab = transaction.append(parts.m_artboard,
        make_header("Tab", make_translation(20, 100)), Group());
      box = transaction.append(tab, make_header("Box"), Group());
      background = transaction.append(box,
        make_header("Background", make_translation(0, 10)),
        make_rectangle_shape(50, 28));
      transaction.append(box, make_header("Mark", make_translation(8, 7)),
        make_rectangle_shape(34, 14));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, tab);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto copy_box = document.get(instance).m_children.front();
    auto copy = document.get(copy_box).m_children.front();
    {
      auto transaction = Transaction(document);
      auto reference = *document.get(copy).get_reference();
      reference.m_transform = make_translation(0, 10);
      transaction.replace_payload(copy, reference);
      transaction.commit();
    }
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{box}, true, estimate_text_bounds));
    REQUIRE(get_transform(document, background) == make_translation(0, 10));
    REQUIRE(get_transform(document, copy) == make_translation(0, 10));
    history.execute(std::make_unique<SetPaddingValueCommand>(
      std::vector{box}, PaddingSide::TOP, 5, estimate_text_bounds));
    auto moved = get_transform(document, background);
    REQUIRE(moved != make_translation(0, 10));
    REQUIRE(get_transform(document, copy) == moved);
  }

  TEST_CASE("rotated_background_in_own_frame") {
    auto document = Document();
    auto parts = build_parts(document);
    auto tab = NodeId();
    auto box = NodeId();
    auto background = NodeId();
    auto line = NodeId();
    {
      auto transaction = Transaction(document);
      tab = transaction.append(parts.m_artboard,
        make_header("Tab", make_translation(20, 100)), Group());
      box = transaction.append(tab, make_header("Box"), Group());
      background = transaction.append(box, make_header("Background"),
        make_rectangle_shape(50, 28));
      line = transaction.append(box,
        make_header("Line", make_translation(8, 26)),
        make_rectangle_shape(34, 2));
      transaction.append(box, make_header("Label", make_translation(8, 7)),
        make_rectangle_shape(34, 14));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto get_padding = [&] (const NodeId& id) {
      return document.get(id).get_group()->m_padding->m_padding;
    };
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{box}, true, estimate_text_bounds));
    auto component = make_component(history, tab);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto filled = add_instance(history, component, parts.m_artboard, 400, 0);
    auto fill = document.get(document.get(filled).m_children.front()).
      m_children.front();
    edit(history, fill, make_fill(fill, make_color(255, 0, 0)));
    auto copy_box = document.get(instance).m_children.front();
    auto copies = document.get(copy_box).m_children;
    {
      auto transaction = Transaction(document);
      auto outer = *document.get(copy_box).get_reference();
      outer.m_transform = make_translation(15, 0);
      transaction.replace_payload(copy_box, outer);
      auto places = std::vector{make_translation(-15, 0),
        make_translation(-7, 26), make_translation(-7, 7)};
      for(auto i = std::size_t(0); i != copies.size(); ++i) {
        auto reference = *document.get(copies[i]).get_reference();
        reference.m_transform = places[i];
        transaction.replace_payload(copies[i], reference);
      }
      transaction.commit();
    }
    auto bounds = *get_world_bounds(document, background);
    require_undoable(history, std::make_unique<TransformCommand>(
      std::vector{background}, make_rotation(std::numbers::pi / 8,
        bounds.get_center()), "Rotate", TransformMode::DRAG,
      ResizeRule::RESPONSIVE, estimate_text_bounds));
    REQUIRE(get_transform(document, background).m_b != 0);
    auto& sources = document.get(box).m_children;
    for(auto& root : {instance, filled}) {
      CAPTURE(root == filled);
      auto offset = get_world_transform(document, root) *
        *invert(get_world_transform(document, tab));
      auto& layers =
        document.get(document.get(root).m_children.front()).m_children;
      REQUIRE(get_transform(document, layers.front()).m_b != 0);
      for(auto i = std::size_t(0); i != layers.size(); ++i) {
        CAPTURE(i);
        auto source =
          offset.map(*get_world_bounds(document, sources[i]));
        auto copy = *get_world_bounds(document, layers[i]);
        REQUIRE(copy.m_x == doctest::Approx(source.m_x));
        REQUIRE(copy.m_y == doctest::Approx(source.m_y));
        REQUIRE(copy.m_width == doctest::Approx(source.m_width));
        REQUIRE(copy.m_height == doctest::Approx(source.m_height));
      }
    }
  }

  TEST_CASE("moved_background_in_own_frame") {
    auto document = Document();
    auto parts = build_parts(document);
    auto tab = NodeId();
    auto box = NodeId();
    auto background = NodeId();
    auto line = NodeId();
    {
      auto transaction = Transaction(document);
      tab = transaction.append(parts.m_artboard,
        make_header("Tab", make_translation(20, 100)), Group());
      box = transaction.append(tab, make_header("Box"), Group());
      background = transaction.append(box, make_header("Background"),
        make_rectangle_shape(50, 28));
      line = transaction.append(box,
        make_header("Line", make_translation(8, 26)),
        make_rectangle_shape(34, 2));
      transaction.append(box, make_header("Label", make_translation(8, 7)),
        make_rectangle_shape(34, 14));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto get_padding = [&] (const NodeId& id) {
      return document.get(id).get_group()->m_padding->m_padding;
    };
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{box}, true, estimate_text_bounds));
    auto component = make_component(history, tab);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto copy_box = document.get(instance).m_children.front();
    auto copies = document.get(copy_box).m_children;
    {
      auto transaction = Transaction(document);
      auto outer = *document.get(copy_box).get_reference();
      outer.m_transform = make_translation(15, 0);
      transaction.replace_payload(copy_box, outer);
      auto places = std::vector{make_translation(-15, 0),
        make_translation(-7, 26), make_translation(-7, 7)};
      for(auto i = std::size_t(0); i != copies.size(); ++i) {
        auto reference = *document.get(copies[i]).get_reference();
        reference.m_transform = places[i];
        transaction.replace_payload(copies[i], reference);
      }
      transaction.commit();
    }
    history.execute(
      std::make_unique<TranslateCommand>(std::vector{background}, Point(5, 0)));
    REQUIRE(get_padding(box) == Margins(7, 13, 0, 3));
    REQUIRE(get_transform(document, copies[0]).m_tx == doctest::Approx(-10));
    REQUIRE(get_transform(document, copies[1]) == make_translation(-7, 26));
    REQUIRE(get_transform(document, copies[2]) == make_translation(-7, 7));
    history.undo();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{background, line}, Point(5, 0)));
    REQUIRE(get_padding(box) == Margins(7, 8, 0, 3));
    REQUIRE(get_transform(document, copies[0]).m_tx == doctest::Approx(-10));
    REQUIRE(get_transform(document, copies[1]) == make_translation(-2, 26));
    REQUIRE(get_transform(document, copies[2]) == make_translation(-7, 7));
    history.undo();
    auto bounds = *get_world_bounds(document, line);
    history.execute(std::make_unique<TransformCommand>(std::vector{line},
      make_rotation(std::numbers::pi / 8, Point(bounds.m_x + bounds.m_width / 2,
        bounds.m_y + bounds.m_height / 2)), "Rotate", TransformMode::DRAG,
      ResizeRule::RESPONSIVE, estimate_text_bounds));
    auto origin = get_world_transform(document, tab);
    auto placed = get_world_transform(document, instance);
    auto rotated = *get_world_bounds(document, line);
    auto copy = *get_world_bounds(document, copies[1]);
    REQUIRE(copy.m_x - placed.m_tx ==
      doctest::Approx(rotated.m_x - origin.m_tx));
    REQUIRE(copy.m_y - placed.m_ty ==
      doctest::Approx(rotated.m_y - origin.m_ty));
  }

  TEST_CASE("moved_content_in_offset_frame") {
    auto document = Document();
    auto parts = build_parts(document);
    auto row = NodeId();
    auto label = NodeId();
    auto text = NodeId();
    {
      auto transaction = Transaction(document);
      row = transaction.append(parts.m_artboard,
        make_header("Row", make_translation(20, 100)), Group());
      label = transaction.append(row,
        make_header("Label", make_translation(-310, 0)), Group());
      transaction.append(label,
        make_header("Background", make_translation(310, 0)),
        make_rectangle_shape(120, 32));
      text = transaction.append(label,
        make_header("Text", make_translation(318, 9)),
        make_rectangle_shape(104, 14));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{label}, true, estimate_text_bounds));
    auto component = make_component(history, row);
    auto instance = add_instance(history, component, parts.m_artboard, 0, 200);
    auto copy_label = document.get(instance).m_children.front();
    auto copies = document.get(copy_label).m_children;
    {
      auto transaction = Transaction(document);
      auto frame = *document.get(copy_label).get_reference();
      frame.m_transform = make_translation(0, 0);
      transaction.replace_payload(copy_label, frame);
      auto places =
        std::vector{make_translation(0, 0), make_translation(8, 9)};
      for(auto i = std::size_t(0); i != copies.size(); ++i) {
        auto reference = *document.get(copies[i]).get_reference();
        reference.m_transform = places[i];
        transaction.replace_payload(copies[i], reference);
      }
      transaction.commit();
    }
    history.execute(
      std::make_unique<TranslateCommand>(std::vector{text}, Point(7, 3)));
    REQUIRE(get_transform(document, copies[1]) == make_translation(15, 12));
    REQUIRE(get_transform(document, copies[0]) == make_translation(7, 3));
  }

  TEST_CASE("padded_main_root") {
    auto document = Document();
    auto parts = build_parts(document);
    auto key = NodeId();
    auto background = NodeId();
    {
      auto transaction = Transaction(document);
      key = transaction.append(parts.m_artboard,
        make_header("Key", make_translation(20, 100)), Group());
      background = transaction.append(key, make_header("Background"),
        make_rectangle_shape(50, 28));
      transaction.append(key, make_header("Mark", make_translation(8, 7)),
        make_rectangle_shape(34, 14));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{key}, true, estimate_text_bounds));
    auto component = make_component(history, key);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{document.get(key).m_children.front()}, Point(5, 0)));
    REQUIRE(document.get(key).get_group()->m_padding->m_padding ==
      Margins(7, 13, 7, 3));
    REQUIRE(document.get(instance).get_group()->m_padding->m_padding ==
      Margins(7, 13, 7, 3));
    REQUIRE(get_transform(document, document.get(instance).m_children.front())
      == make_translation(5, 0));
  }

  TEST_CASE("layer_expanding_padded_main_with_resized_instance") {
    auto document = Document();
    auto parts = build_parts(document);
    auto tag = NodeId();
    {
      auto transaction = Transaction(document);
      tag = transaction.append(parts.m_artboard,
        make_header("Tag", make_translation(40, 100)), Group());
      auto text = make_text(u"OK");
      text.m_frame = AreaFrame(Size(22, 19));
      auto label = transaction.append(
        tag, make_header("Label", make_translation(10, 2)), text);
      auto bounds = *get_local_bounds(document, label);
      transaction.insert(tag, 0, make_header("Background"),
        make_rectangle_shape(bounds.m_width + 28, bounds.m_height + 5));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{tag}, true, estimate_text_bounds));
    auto component = make_component(history, tag);
    auto plain = add_instance(history, component, parts.m_artboard, 100, 0);
    auto wide = add_instance(history, component, parts.m_artboard, 200, 0);
    {
      auto transaction = Transaction(document);
      auto group = *document.get(wide).get_group();
      group.m_component_instance->m_overflow.m_right = -70;
      transaction.replace_payload(wide, group);
      transaction.commit();
    }
    auto before = take_snapshot(document);
    history.execute(std::make_unique<InsertNodeCommand>("Rectangle", tag,
      make_header("Chip", make_translation(0, 100)),
      make_rectangle_shape(40, 20)));
    auto after = take_snapshot(document);
    auto get_offset = [&] (const NodeId& id) {
      auto& layers = document.get_children(id);
      return get_world_bounds(document, layers[1])->m_x -
        get_world_bounds(document, layers[2])->m_x;
    };
    auto get_width = [&] (const NodeId& id, int index) {
      return get_world_bounds(
        document, document.get_children(id)[index])->m_width;
    };
    for(auto& id : {tag, plain, wide}) {
      REQUIRE(get_offset(id) == doctest::Approx(10));
    }
    REQUIRE(get_width(wide, 0) == doctest::Approx(get_width(tag, 0) + 70));
    REQUIRE(get_width(wide, 1) == doctest::Approx(get_width(tag, 1) + 70));
    require_xd_form(document);
    history.undo();
    REQUIRE(take_snapshot(document) == before);
    history.redo();
    REQUIRE(take_snapshot(document) == after);
  }

  TEST_CASE("moved_background_in_resized_instance") {
    auto document = Document();
    auto parts = build_parts(document);
    auto key = NodeId();
    {
      auto transaction = Transaction(document);
      key = transaction.append(parts.m_artboard,
        make_header("Key", make_translation(20, 100)), Group());
      transaction.append(key, make_header("Background"),
        make_rectangle_shape(50, 28));
      transaction.append(key, make_header("Mark", make_translation(8, 7)),
        make_rectangle_shape(34, 14));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{key}, true, estimate_text_bounds));
    auto component = make_component(history, key);
    auto wide = add_instance(history, component, parts.m_artboard, 200, 0);
    auto bounds = *get_world_bounds(document, wide);
    edit(history, wide, std::make_unique<TransformCommand>(std::vector{wide},
      make_rect_mapping(bounds,
        Rect(bounds.m_x, bounds.m_y, 150, bounds.m_height)),
      "Resize", TransformMode::RESIZE, ResizeRule::RESPONSIVE,
      estimate_text_bounds));
    auto outer = make_component(history, wide);
    auto copy = add_instance(history, outer, parts.m_artboard, 400, 0);
    auto find_mark = [&] {
      auto found = NodeId();
      auto walk = [&] (const NodeId& id, auto& self) -> void {
        for(auto& child : document.get(id).m_children) {
          auto name = find_rendered_header(document, child)->m_name;
          if(name == "Mark") {
            found = child;
          }
          self(child, self);
        }
      };
      walk(copy, walk);
      return found;
    };
    auto mark = *get_world_bounds(document, find_mark());
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{document.get(key).m_children.front()}, Point(5, 0)));
    auto moved = *get_world_bounds(document, find_mark());
    REQUIRE(moved.m_x == doctest::Approx(mark.m_x));
    REQUIRE(moved.m_y == doctest::Approx(mark.m_y));
  }

  TEST_CASE("moved_layer_in_own_frame") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    auto row = NodeId();
    auto item = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), Group());
      row = transaction.append(card, make_header("Row"), Group());
      item = transaction.append(row, make_header("Item"),
        make_rectangle_shape(20, 10));
      transaction.append(row, make_header("Other", make_translation(30, 0)),
        make_rectangle_shape(20, 10));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto copy_row = document.get(instance).m_children.front();
    auto copy = document.get(copy_row).m_children.front();
    {
      auto transaction = Transaction(document);
      auto outer = *document.get(copy_row).get_reference();
      outer.m_transform = make_translation(0, 10);
      transaction.replace_payload(copy_row, outer);
      auto reference = *document.get(copy).get_reference();
      reference.m_transform = make_translation(0, -10);
      transaction.replace_payload(copy, reference);
      transaction.commit();
    }
    history.execute(
      std::make_unique<TranslateCommand>(std::vector{item}, Point(5, 3)));
    REQUIRE(get_transform(document, copy) == make_translation(5, 3));
  }

  TEST_CASE("layer_moved_out_of_group_beside_overflowing_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto row = NodeId();
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      row = transaction.append(parts.m_artboard,
        make_header("Row", make_translation(20, 100)), Group());
      transaction.append(row, make_header("Background"),
        make_rectangle_shape(120, 32));
      auto content = transaction.append(row,
        make_header("Content", make_translation(4, 6)), Group());
      icon = transaction.append(content, make_header("Icon"), Group());
      transaction.append(
        icon, make_header("Dot"), make_rectangle_shape(20, 20));
      transaction.append(content, make_header("Name", make_translation(26, 3)),
        make_rectangle_shape(82, 14));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{row}, true, estimate_text_bounds));
    auto component = make_component(history, row);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto content = document.get(instance).m_children[1];
    auto copy = document.get(content).m_children.front();
    auto dot = document.get(copy).m_children.front();
    edit(history, dot, make_fill(dot, make_color(0, 0, 255)));
    {
      auto transaction = Transaction(document);
      auto group = *document.get(instance).get_group();
      group.m_component_instance->m_overflow.m_right = 1;
      transaction.replace_payload(instance, std::move(group));
      transaction.commit();
    }
    auto frame = instance;
    auto outer = make_component(history, frame);
    auto nested = add_instance(history, outer, parts.m_artboard, 400, 0);
    auto get_icon = [&] (const NodeId& id) {
      auto shown = NodeId();
      auto find = [&] (const NodeId& id, const auto& self) -> void {
        for(auto& child : document.get(id).m_children) {
          if(find_rendered_header(document, child)->m_name == "Icon") {
            shown = child;
          }
          self(child, self);
        }
      };
      find(id, find);
      return *get_world_bounds(document, shown);
    };
    auto place = *get_world_bounds(document, copy);
    auto nested_place = get_icon(nested);
    history.execute(std::make_unique<DeleteCommand>(std::vector{row}));
    auto command = history.execute(
      std::make_unique<RestoreMainComponentCommand>(
        component, make_translation(20, 100)));
    row = static_cast<const RestoreMainComponentCommand&>(
      *command).get_main();
    icon = document.get(document.get(row).m_children[1]).m_children.front();
    edit(history, icon,
      std::make_unique<ReparentCommand>(std::vector{icon}, row, 2));
    REQUIRE(document.get(copy).m_parent == instance);
    REQUIRE(*get_world_bounds(document, copy) == place);
    REQUIRE(get_icon(nested) == nested_place);
    REQUIRE(
      get_world_bounds(document, nested)->get_size() == Size(119.5, 32));
  }

  TEST_CASE("duplicated_layer_keeps_record_of_own_changes") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto rectangle = document.get(instance).m_children.front();
    auto blue = make_color(0, 0, 255);
    edit(history, rectangle, make_fill(rectangle, blue));
    auto command = require_undoable(
      history, std::make_unique<DuplicateCommand>(std::vector{rectangle}));
    auto copy =
      static_cast<const DuplicateCommand&>(*command).get_copies().front();
    {
      auto& role = get_role(document, instance);
      REQUIRE(role.m_overrides.m_properties.at(copy) ==
        std::vector<std::string>{"fill"});
      REQUIRE(role.m_overrides.m_added == std::vector{copy});
      REQUIRE(!role.m_sync_map.contains(copy));
    }
    auto expected = document.get(copy);
    edit(history, parts.m_rectangle,
      make_fill(parts.m_rectangle, make_color(0, 255, 0)));
    edit(history, parts.m_rectangle, std::make_unique<TranslateCommand>(
      std::vector{parts.m_rectangle}, Point(5, 3)));
    REQUIRE(document.get(copy) == expected);
    REQUIRE(get_fill(document, rectangle) == blue);
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{parts.m_rectangle}));
    REQUIRE(document.get(copy) == expected);
    history.undo();
    history.execute(
      std::make_unique<ResetOverridesCommand>(std::vector{copy}));
    REQUIRE(document.get(copy) == expected);
    history.execute(
      std::make_unique<ResetOverridesCommand>(std::vector{instance}));
    REQUIRE(!document.find(copy));
    REQUIRE(document.get(instance).m_children.size() ==
      document.get(parts.m_group).m_children.size());
    REQUIRE(!get_role(document, instance).m_overrides.m_properties.contains(
      copy));
  }

  TEST_CASE("duplicate_keeps_following_padding") {
    auto document = Document();
    auto parts = build_parts(document);
    auto box = NodeId();
    {
      auto transaction = Transaction(document);
      box = transaction.append(
        parts.m_artboard, make_header("Box"), Group());
      transaction.append(box, make_header("Background"),
        make_rectangle_shape(50, 28));
      transaction.append(box, make_header("Mark", make_translation(8, 7)),
        make_rectangle_shape(34, 14));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{box}, true, estimate_text_bounds));
    auto component = make_component(history, box);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto mark = document.get(instance).m_children.back();
    edit(history, mark, make_fill(mark, make_color(0, 0, 255)));
    {
      auto transaction = Transaction(document);
      auto group = *document.get(instance).get_group();
      group.m_padding->m_padding.m_left += 1e-9;
      transaction.replace_payload(instance, std::move(group));
      transaction.commit();
      document.clear_history();
    }
    auto editing = History(document);
    edit(editing, mark,
      std::make_unique<DuplicateCommand>(std::vector{mark}));
    REQUIRE(!get_role(document, instance).m_overrides.m_properties.contains(
      instance));
    edit(editing, box, std::make_unique<SetPaddingValueCommand>(
      std::vector{box}, PaddingSide::ALL, 13, estimate_text_bounds));
    REQUIRE(document.get(instance).get_group()->m_padding->m_padding ==
      Margins(13, 13, 13, 13));
  }

  TEST_CASE("derived_padding_in_instance") {
    auto document = Document();
    auto parts = build_parts(document);
    auto tab = NodeId();
    auto box = NodeId();
    {
      auto transaction = Transaction(document);
      tab = transaction.append(parts.m_artboard,
        make_header("Tab", make_translation(20, 100)), Group());
      box = transaction.append(tab, make_header("Box"), Group());
      transaction.append(box, make_header("Background"),
        make_rectangle_shape(50, 28));
      transaction.append(box, make_header("Mark", make_translation(8, 7)),
        make_rectangle_shape(34, 14));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{box}, true, estimate_text_bounds));
    auto component = make_component(history, tab);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto copy_box = document.get(instance).m_children.front();
    auto copy = document.get(copy_box).m_children.front();
    edit(history, copy,
      std::make_unique<TranslateCommand>(std::vector{copy}, Point(5, 0)));
    copy_box = document.get(instance).m_children.front();
    REQUIRE(document.get(copy_box).get_group()->m_padding->m_padding ==
      Margins(7, 13, 7, 3));
    REQUIRE(is_property_overridden(document, copy_box, "contentPadding"));
    REQUIRE(document.get(box).get_group()->m_padding->m_padding ==
      Margins(7, 8, 7, 8));
    history.undo();
    copy_box = document.get(instance).m_children.front();
    copy = document.get(copy_box).m_children.front();
    edit(history, copy, std::make_unique<DeleteCommand>(std::vector{copy}));
    copy_box = document.get(instance).m_children.front();
    REQUIRE(!document.get(copy_box).get_group()->m_padding->m_has_background);
    REQUIRE(
      is_property_overridden(document, copy_box, "hasContentBackground"));
  }

  TEST_CASE("background_in_nested_instance") {
    auto document = Document();
    auto parts = build_parts(document);
    auto key = NodeId();
    {
      auto transaction = Transaction(document);
      key = transaction.append(parts.m_artboard,
        make_header("Key", make_translation(20, 100)), Group());
      transaction.append(key, make_header("Background"),
        make_rectangle_shape(50, 28));
      transaction.append(key, make_header("Mark", make_translation(8, 7)),
        make_rectangle_shape(34, 14));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{key}, true, estimate_text_bounds));
    auto inner = make_component(history, key);
    auto nested = add_instance(history, inner, parts.m_artboard, 200, 0);
    auto bar = make_component(history, nested);
    auto copy = add_instance(history, bar, parts.m_artboard, 400, 0);
    auto first = [&] (const NodeId& id) {
      return document.get(document.get(id).m_children.front()).m_children.
        front();
    };
    auto background = first(nested);
    edit(history, background,
      std::make_unique<TranslateCommand>(std::vector{background}, Point(5, 0)));
    REQUIRE(get_transform(document, first(nested)) == make_translation(5, 0));
    REQUIRE(get_transform(document, first(copy)) == make_translation(5, 0));
    auto padding = [&] (const NodeId& id) {
      return document.get(document.get(id).m_children.front()).get_group()->
        m_padding->m_padding;
    };
    REQUIRE(padding(nested) == Margins(7, 13, 7, 3));
    REQUIRE(padding(copy) == Margins(7, 13, 7, 3));
  }

  TEST_CASE("followed_background_in_hidden_stack") {
    auto document = Document();
    auto parts = build_parts(document);
    auto key = NodeId();
    auto bar = NodeId();
    {
      auto transaction = Transaction(document);
      key = transaction.append(parts.m_artboard,
        make_header("Key", make_translation(20, 100)), Group());
      transaction.append(key, make_header("Background"),
        make_rectangle_shape(50, 28));
      transaction.append(key, make_header("Mark", make_translation(8, 7)),
        make_rectangle_shape(34, 14));
      bar = transaction.append(parts.m_artboard,
        make_header("Bar", make_translation(200, 0)), Group());
      transaction.append(bar, make_header("Next", make_translation(60, 0)),
        make_rectangle_shape(20, 28));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{key}, true, estimate_text_bounds));
    auto inner = make_component(history, key);
    add_instance(history, inner, bar, 0, 0);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{bar}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto outer = make_component(history, bar);
    auto copy = add_instance(history, outer, parts.m_artboard, 400, 0);
    auto find = [&] (const NodeId& root, const std::string& name) {
      auto found = NodeId();
      auto walk = [&] (const NodeId& id, auto& self) -> void {
        for(auto& child : document.get(id).m_children) {
          auto resolution = resolve_reference(document.get_nodes(), child);
          auto& node = document.get(resolution ? resolution->m_source : child);
          if(found.is_nil() && node.m_header.m_name == name) {
            found = child;
          }
          self(child, self);
        }
      };
      walk(root, walk);
      return found;
    };
    history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{bar, copy}, false));
    auto mark = *get_world_bounds(document, find(copy, "Mark"));
    auto next = *get_world_bounds(document, find(copy, "Next"));
    auto background = document.get(key).m_children.front();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{background}, Point(7, 5)));
    REQUIRE(*get_world_bounds(document, find(copy, "Mark")) == mark);
    REQUIRE(*get_world_bounds(document, find(copy, "Next")) == next);
    REQUIRE(*get_world_bounds(document, find(copy, "Background")) ==
      Rect(mark.m_x - 1, mark.m_y - 2, 50, 28));
  }

  TEST_CASE("moved_background_in_resized_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto row = NodeId();
    auto cell = NodeId();
    {
      auto transaction = Transaction(document);
      row = transaction.append(parts.m_artboard,
        make_header("Row", make_translation(20, 100)), Group());
      cell = transaction.append(row, make_header("Cell"), Group());
      transaction.append(cell, make_header("Background",
        make_translation(0, 1)), make_rectangle_shape(50, 28));
      transaction.append(cell, make_header("Label", make_translation(8, 8)),
        make_rectangle_shape(34, 14));
      transaction.append(row, make_header("Next", make_translation(60, 0)),
        make_rectangle_shape(20, 30));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{cell}, true, estimate_text_bounds));
    auto component = make_component(history, row);
    cell = document.get(row).m_children.front();
    auto copy = add_instance(history, component, parts.m_artboard, 200, 0);
    history.execute(make_bounds_command(
      document, copy, Rect(200, 0, 120, 30), estimate_text_bounds));
    auto copy_background =
      document.get(document.get(copy).m_children.front()).m_children.front();
    {
      auto transaction = Transaction(document);
      auto reference = *document.get(copy_background).get_reference();
      reference.m_transform = Matrix();
      transaction.replace_payload(copy_background, reference);
      transaction.commit();
    }
    auto background = document.get(cell).m_children.front();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{background}, Point(7, 3)));
    auto transform = get_transform(document, copy_background);
    REQUIRE(transform.m_tx == doctest::Approx(7));
    REQUIRE(transform.m_ty == doctest::Approx(4));
  }

  TEST_CASE("followed_background_deep_in_hidden_stack") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    auto data = NodeId();
    auto box = NodeId();
    auto bar = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), Group());
      data = transaction.append(card, make_header("Data"), Group());
      box = transaction.append(data, make_header("Box"), Group());
      transaction.append(box, make_header("Background"),
        make_rectangle_shape(50, 28));
      transaction.append(box, make_header("Mark", make_translation(8, 7)),
        make_rectangle_shape(34, 14));
      transaction.append(data, make_header("Other",
        make_translation(60, 0)), make_rectangle_shape(30, 28));
      bar = transaction.append(parts.m_artboard,
        make_header("Bar", make_translation(200, 0)), Group());
      transaction.append(bar, make_header("Next", make_translation(0, 60)),
        make_rectangle_shape(20, 28));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{box}, true, estimate_text_bounds));
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{data}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto component = make_component(history, card);
    auto copy = add_instance(history, component, bar, 0, 0);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{bar}, Orientation::VERTICAL, estimate_text_bounds));

    auto materialize = [&] (const NodeId& id, auto& self) -> void {
      if(document.get(id).get_reference()) {
        auto transaction = Transaction(document);
        materialize_reference(document, transaction, id);
        transaction.commit();
      }
      auto children = document.get(id).m_children;
      for(auto& child : children) {
        self(child, self);
      }
    };
    materialize(copy, materialize);
    auto next_of = [&] {
      for(auto& child : document.get(bar).m_children) {
        if(document.get(child).m_header.m_name == "Next") {
          return *get_world_bounds(document, child);
        }
      }
      return Rect();
    };
    history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{bar}, false));
    auto next = next_of();
    data = document.get(card).m_children.front();
    for(auto& child : document.get(data).m_children) {
      if(document.get(child).m_header.m_name == "Box") {
        box = child;
      }
    }
    auto background = document.get(box).m_children.front();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{background}, Point(0, 5)));
    REQUIRE(next_of() == next);
  }

  TEST_CASE("followed_background_of_restored_main_in_hidden_stack") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    auto data = NodeId();
    auto box = NodeId();
    auto bar = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), Group());
      data = transaction.append(card, make_header("Data"), Group());
      box = transaction.append(data, make_header("Box"), Group());
      transaction.append(box, make_header("Background"),
        make_rectangle_shape(50, 28));
      transaction.append(box, make_header("Mark", make_translation(8, 7)),
        make_rectangle_shape(34, 14));
      transaction.append(data, make_header("Other",
        make_translation(60, 0)), make_rectangle_shape(30, 28));
      bar = transaction.append(parts.m_artboard,
        make_header("Bar", make_translation(200, 0)), Group());
      transaction.append(bar, make_header("Next", make_translation(0, 60)),
        make_rectangle_shape(20, 28));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{box}, true, estimate_text_bounds));
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{data}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto component = make_component(history, card);
    auto copy = add_instance(history, component, bar, 0, 0);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{bar}, Orientation::VERTICAL, estimate_text_bounds));

    auto materialize = [&] (const NodeId& id, auto& self) -> void {
      if(document.get(id).get_reference()) {
        auto transaction = Transaction(document);
        materialize_reference(document, transaction, id);
        transaction.commit();
      }
      auto children = document.get(id).m_children;
      for(auto& child : children) {
        self(child, self);
      }
    };
    materialize(copy, materialize);
    auto next_of = [&] {
      for(auto& child : document.get(bar).m_children) {
        if(document.get(child).m_header.m_name == "Next") {
          return *get_world_bounds(document, child);
        }
      }
      return Rect();
    };
    history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{bar}, false));
    auto next = next_of();
    history.execute(std::make_unique<DeleteCommand>(std::vector{card}));
    card = static_cast<const RestoreMainComponentCommand&>(*history.execute(
      std::make_unique<RestoreMainComponentCommand>(component,
        make_translation(20, 300)))).get_main();
    next = next_of();
    data = document.get(card).m_children.front();
    for(auto& child : document.get(data).m_children) {
      auto resolution = resolve_reference(document.get_nodes(), child);
      if(document.get(resolution ? resolution->m_source : child).
          m_header.m_name == "Box") {
        box = child;
      }
    }
    auto background = document.get(box).m_children.front();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{background}, Point(0, 5)));
    REQUIRE(next_of() == next);
  }

  TEST_CASE("own_background_copy_in_hidden_stack") {
    auto document = Document();
    auto parts = build_parts(document);
    auto key = NodeId();
    auto bar = NodeId();
    {
      auto transaction = Transaction(document);
      key = transaction.append(parts.m_artboard,
        make_header("Key", make_translation(20, 100)), Group());
      transaction.append(key, make_header("Background"),
        make_rectangle_shape(58, 28));
      transaction.append(key, make_header("Mark", make_translation(2, 7)),
        make_rectangle_shape(34, 14));
      bar = transaction.append(parts.m_artboard,
        make_header("Bar", make_translation(200, 0)), Group());
      transaction.append(bar, make_header("Next", make_translation(70, 0)),
        make_rectangle_shape(20, 28));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{key}, true, estimate_text_bounds));
    auto component = make_component(history, key);
    auto copy = add_instance(history, component, bar, 0, 0);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{bar}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto materialize = [&] (const NodeId& id, auto& self) -> void {
      if(document.get(id).get_reference()) {
        auto transaction = Transaction(document);
        materialize_reference(document, transaction, id);
        transaction.commit();
      }
      auto children = document.get(id).m_children;
      for(auto& child : children) {
        self(child, self);
      }
    };
    materialize(copy, materialize);
    {
      auto transaction = Transaction(document);
      transaction.remove(document.get(copy).m_children.front());
      transaction.insert(copy, 0, make_header("Own"),
        make_rectangle_shape(58, 28));
      transaction.commit();
    }
    auto next_of = [&] {
      for(auto& child : document.get(bar).m_children) {
        if(document.get(child).m_header.m_name == "Next") {
          return *get_world_bounds(document, child);
        }
      }
      return Rect();
    };
    history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{bar}, false));
    auto next = next_of();
    auto background = document.get(key).m_children.front();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{background}, Point(5, 0)));
    REQUIRE(next_of() == next);
  }

  TEST_CASE("grown_background_in_other_stack") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    auto row = NodeId();
    auto lists = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      auto add_background = [&] (const NodeId& parent) {
        transaction.append(parent, make_header("Background"),
          make_rectangle_shape(120, 40));
        transaction.append(parent, make_header("Label",
          make_translation(10, 10)), make_rectangle_shape(60, 20));
      };
      row = transaction.append(parts.m_artboard,
        make_header("Row", make_translation(40, 40)), Group());
      add_background(row);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(40, 100)), Group());
      add_background(
        transaction.append(card, make_header("Panel"), Group()));
      transaction.append(card, make_header("Foot", make_translation(130, 0)),
        make_rectangle_shape(10, 10));
      for(auto i = 0; i != 3; ++i) {
        auto list = transaction.append(parts.m_artboard,
          make_header("List", make_translation(40 + 200 * i, 200)), Group());
        transaction.append(list, make_header("First",
          make_translation(0, 50)), make_rectangle_shape(100, 20));
        transaction.append(list, make_header("Second",
          make_translation(0, 80)), make_rectangle_shape(100, 20));
        lists.push_back(list);
      }
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(std::vector{
      row, document.get(card).m_children.front()}, true,
      estimate_text_bounds));
    auto row_component = make_component(history, row);
    auto card_component = make_component(history, card);
    add_instance(history, row_component, lists[0], 0, 0);
    add_instance(history, row_component, lists[1], 0, 0);
    add_instance(history, card_component, lists[2], 0, 0);
    history.execute(std::make_unique<SetStackCommand>(
      lists, Orientation::VERTICAL, estimate_text_bounds));
    auto list_component = make_component(history, lists[1]);
    auto deep_component = make_component(history, lists[2]);
    lists.push_back(add_instance(
      history, list_component, parts.m_artboard, 640, 200));
    lists.push_back(add_instance(
      history, deep_component, parts.m_artboard, 840, 200));
    auto get_places = [&] {
      auto places = std::vector<double>();
      for(auto& list : lists) {
        auto& children = document.get(list).m_children;
        places.push_back(get_world_bounds(document, children[1])->m_y);
        places.push_back(get_world_bounds(document, children[0])->m_y);
      }
      return places;
    };
    auto grow = [&] (const NodeId& id) {
      history.execute(make_bounds_command(
        document, id, Rect(0, 0, 120, 50), estimate_text_bounds));
    };
    auto initial = get_places();
    REQUIRE(initial ==
      std::vector<double>({250, 280, 250, 280, 250, 280, 250, 280, 250, 280}));
    grow(document.get(row).m_children.front());
    auto pushed = get_places();
    REQUIRE(pushed ==
      std::vector<double>({260, 290, 260, 290, 250, 280, 260, 290, 250, 280}));
    grow(document.get(document.get(card).m_children.front()).
      m_children.front());
    REQUIRE(get_places() ==
      std::vector<double>({260, 290, 260, 290, 260, 290, 260, 290, 260, 290}));
    REQUIRE(history.undo());
    REQUIRE(get_places() == pushed);
    REQUIRE(history.undo());
    REQUIRE(get_places() == initial);
    REQUIRE(history.redo());
    REQUIRE(get_places() == pushed);
  }

  TEST_CASE("deleted_background_copy_in_other_stack") {
    auto document = Document();
    auto parts = build_parts(document);
    auto key = NodeId();
    auto bar = NodeId();
    {
      auto transaction = Transaction(document);
      key = transaction.append(parts.m_artboard,
        make_header("Key", make_translation(20, 100)), Group());
      transaction.append(key, make_header("Background"),
        make_rectangle_shape(58, 28));
      transaction.append(key, make_header("Mark", make_translation(2, 7)),
        make_rectangle_shape(34, 14));
      bar = transaction.append(parts.m_artboard,
        make_header("Bar", make_translation(200, 0)), Group());
      transaction.append(bar, make_header("Next", make_translation(70, 0)),
        make_rectangle_shape(20, 28));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{key}, true, estimate_text_bounds));
    auto component = make_component(history, key);
    auto copy = add_instance(history, component, bar, 0, 0);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{bar}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto materialize = [&] (const NodeId& id, auto& self) -> void {
      if(document.get(id).get_reference()) {
        auto transaction = Transaction(document);
        materialize_reference(document, transaction, id);
        transaction.commit();
      }
      auto children = document.get(id).m_children;
      for(auto& child : children) {
        self(child, self);
      }
    };
    materialize(copy, materialize);
    {
      auto transaction = Transaction(document);
      transaction.remove(document.get(copy).m_children.front());
      transaction.insert(copy, 0, make_header("Own"),
        make_rectangle_shape(58, 28));
      transaction.commit();
    }
    auto next_of = [&] {
      for(auto& child : document.get(bar).m_children) {
        if(document.get(child).m_header.m_name == "Next") {
          return *get_world_bounds(document, child);
        }
      }
      return Rect();
    };
    auto next = next_of();
    auto background = document.get(key).m_children.front();
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{background}));
    REQUIRE(next_of() == next);
    REQUIRE(history.undo());
    REQUIRE(next_of() == next);
    REQUIRE(document.get(key).m_children.size() == 2);
  }

  TEST_CASE("grown_layer_in_other_stack") {
    auto document = Document();
    auto parts = build_parts(document);
    auto button = NodeId();
    auto shape = NodeId();
    auto bar = NodeId();
    {
      auto transaction = Transaction(document);
      button = transaction.append(parts.m_artboard,
        make_header("Button", make_translation(20, 100)), Group());
      shape = transaction.append(button, make_header("Shape"),
        make_rectangle_shape(20, 10));
      transaction.append(button, make_header("Label",
        make_translation(2, 2)), make_rectangle_shape(10, 6));
      bar = transaction.append(parts.m_artboard,
        make_header("Bar", make_translation(200, 0)), Group());
      transaction.append(bar, make_header("Next", make_translation(30, 0)),
        make_rectangle_shape(20, 10));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto inner = make_component(history, button);
    add_instance(history, inner, bar, 0, 0);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{bar}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto outer = make_component(history, bar);
    auto copy = add_instance(history, outer, parts.m_artboard, 400, 0);
    auto next_of = [&] {
      for(auto& child : document.get(copy).m_children) {
        auto resolution = resolve_reference(document.get_nodes(), child);
        auto& node = document.get(resolution ? resolution->m_source : child);
        if(node.m_header.m_name == "Next") {
          return *get_world_bounds(document, child);
        }
      }
      return Rect();
    };
    auto next = next_of();
    shape = document.get(button).m_children.front();
    history.execute(make_bounds_command(
      document, shape, Rect(0, 0, 40, 10), estimate_text_bounds));
    REQUIRE(next_of().m_x == doctest::Approx(next.m_x + 20));
  }

  TEST_CASE("moved_content_of_padded_copies_in_stack") {
    auto document = Document();
    auto parts = build_parts(document);
    auto key = NodeId();
    auto keys = NodeId();
    {
      auto transaction = Transaction(document);
      key = transaction.append(parts.m_artboard,
        make_header("Key", make_translation(40, 40)), Group());
      transaction.append(key, make_header("Background"),
        make_rectangle_shape(80, 40));
      transaction.append(key, make_header("Label",
        make_translation(10, 10)), make_rectangle_shape(60, 20));
      keys = transaction.append(parts.m_artboard,
        make_header("Keys", make_translation(40, 140)), Group());
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{key}, true, estimate_text_bounds));
    auto component = make_component(history, key);
    add_instance(history, component, keys, 0, 0);
    {
      auto transaction = Transaction(document);
      transaction.append(keys, make_header("Plus", make_translation(90, 10)),
        make_rectangle_shape(20, 20));
      transaction.commit();
    }
    add_instance(history, component, keys, 120, 0);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{keys}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto keys_component = make_component(history, keys);
    auto lists = std::vector{keys};
    for(auto i = 1; i != 7; ++i) {
      lists.push_back(add_instance(history, keys_component, parts.m_artboard,
        40, 140 + 100 * i));
    }
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{document.get(key).m_children.back()}, Point(30, 0)));
    for(auto& list : lists) {
      auto& children = document.get(list).m_children;
      REQUIRE(get_world_bounds(document, list)->m_width ==
        doctest::Approx(200));
      auto places = std::vector<double>();
      for(auto& child : children) {
        places.push_back(get_world_bounds(document, child)->m_x);
      }
      REQUIRE(places == std::vector<double>({190, 160, 70}));
    }
  }

  TEST_CASE("resized_content_of_padded_main_beside_copies_in_stack") {
    for(auto orientation :
        {Orientation::HORIZONTAL, Orientation::VERTICAL}) {
      CAPTURE(orientation);
      auto is_horizontal = orientation == Orientation::HORIZONTAL;
      auto document = Document();
      auto parts = build_parts(document);
      auto row = NodeId();
      auto key = NodeId();
      auto label = NodeId();
      {
        auto transaction = Transaction(document);
        row = transaction.append(parts.m_artboard,
          make_header("Row", make_translation(40, 40)), Group());
        key = transaction.append(row, make_header("Key"), Group());
        transaction.append(
          key, make_header("Background"), make_rectangle_shape(60, 60));
        label = transaction.append(key, make_header("Label",
          make_translation(10, 10)), make_rectangle_shape(40, 40));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      history.execute(std::make_unique<SetPaddingCommand>(
        std::vector{key}, true, estimate_text_bounds));
      auto component = make_component(history, key);
      auto keys = std::vector{key};
      for(auto i = 1; i != 3; ++i) {
        auto place = is_horizontal ? Point(80 * i, 0) : Point(0, 80 * i);
        keys.push_back(
          add_instance(history, component, row, place.m_x, place.m_y));
      }
      edit(history, row, std::make_unique<SetStackCommand>(
        std::vector{row}, orientation, estimate_text_bounds));
      auto require_places = [&] (double extent) {
        for(auto i = std::size_t(0); i != keys.size(); ++i) {
          auto start = 40 + i * (extent + 20);
          REQUIRE(*get_world_bounds(document, keys[i]) == (is_horizontal ?
            Rect(start, 40, extent, 60) : Rect(40, start, 60, extent)));
        }
      };
      require_places(60);
      edit(history, label, make_bounds_command(document, label,
        is_horizontal ? Rect(0, 0, 70, 40) : Rect(0, 0, 40, 70)));
      require_places(90);
      REQUIRE(history.undo());
      require_places(60);
      REQUIRE(history.redo());
      require_places(90);
    }
  }

  TEST_CASE("emptied_copy_in_stack") {
    auto document = Document();
    auto parts = build_parts(document);
    auto tag = NodeId();
    auto list = NodeId();
    auto last = NodeId();
    {
      auto transaction = Transaction(document);
      tag = transaction.append(parts.m_artboard,
        make_header("Tag", make_translation(200, 0)), Group());
      for(auto offset : {0, 30}) {
        transaction.append(tag, make_header("Mark",
          make_translation(offset, 0)), make_rectangle_shape(20, 20));
      }
      list = transaction.append(parts.m_artboard,
        make_header("List", make_translation(20, 100)), Group());
      last = transaction.append(list,
        make_header("Last", make_translation(0, 70)),
        make_rectangle_shape(50, 20));
      transaction.append(
        list, make_header("First"), make_rectangle_shape(50, 30));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, tag);
    auto copy = add_instance(history, component, list, 0, 40);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{list}, Orientation::VERTICAL, estimate_text_bounds));
    REQUIRE(get_transform(document, last) == make_translation(0, 70));
    auto marks = document.get(copy).m_children;
    history.execute(
      std::make_unique<SetVisibilityCommand>(marks, false));
    REQUIRE(get_transform(document, last) == make_translation(0, 50));
    history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{marks.front()}, true));
    REQUIRE(get_transform(document, last) == make_translation(0, 70));
    REQUIRE(history.undo());
    REQUIRE(history.undo());
    REQUIRE(get_transform(document, last) == make_translation(0, 70));
  }

  TEST_CASE("changed_copies_in_stack") {
    auto document = Document();
    auto parts = build_parts(document);
    auto add_mark = [&] (const NodeId& parent, const Rect& bounds) {
      auto transaction = Transaction(document);
      auto mark = transaction.append(parent,
        make_header("Mark", make_translation(bounds.m_x, bounds.m_y)),
        make_rectangle_shape(bounds.m_width, bounds.m_height));
      transaction.commit();
      return mark;
    };
    auto add_group = [&] (const char* name, double x, double y) {
      auto transaction = Transaction(document);
      auto group = transaction.append(
        parts.m_artboard, make_header(name, make_translation(x, y)), Group());
      transaction.commit();
      return group;
    };
    auto history = History(document);
    auto key = add_group("Key", 40, 40);
    add_mark(key, Rect(0, 0, 80, 40));
    auto label = add_mark(key, Rect(10, 10, 60, 20));
    auto tag = add_group("Tag", 40, 260);
    auto top = add_mark(tag, Rect(0, 0, 40, 30));
    add_mark(tag, Rect(0, 50, 40, 30));
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{key}, true, estimate_text_bounds));
    auto key_component = make_component(history, key);
    auto tag_component = make_component(history, tag);
    auto make_stacks = [&] (NodeId group, Orientation orientation) {
      history.execute(std::make_unique<SetStackCommand>(
        std::vector{group}, orientation, estimate_text_bounds));
      auto component = make_component(history, group);
      auto origin = get_transform(document, group);
      auto is_vertical = orientation == Orientation::VERTICAL;
      auto stacks = std::vector{group};
      for(auto offset : {300, 600}) {
        stacks.push_back(add_instance(history, component, parts.m_artboard,
          origin.m_tx + (is_vertical ? offset : 0),
          origin.m_ty + (is_vertical ? 0 : offset)));
      }
      return stacks;
    };
    auto row = add_group("Row", 40, 140);
    add_mark(row, Rect(0, 10, 20, 20));
    add_instance(history, key_component, row, 30, 0);
    add_mark(row, Rect(120, 10, 20, 20));
    auto rows = make_stacks(row, Orientation::HORIZONTAL);
    auto column = add_group("Column", 1040, 440);
    add_mark(column, Rect(0, 0, 40, 20));
    add_instance(history, tag_component, column, 0, 30);
    add_mark(column, Rect(0, 130, 40, 20));
    auto columns = make_stacks(column, Orientation::VERTICAL);
    auto list = add_group("List", 1040, 680);
    add_instance(history, tag_component, list, 0, 0);
    add_mark(list, Rect(0, 100, 40, 20));
    auto lists = make_stacks(list, Orientation::VERTICAL);
    auto pair = add_group("Pair", 1040, 900);
    add_mark(pair, Rect(0, 0, 40, 20));
    add_instance(history, tag_component, pair, 0, 30);
    add_instance(history, tag_component, pair, 0, 120);
    add_mark(pair, Rect(0, 210, 40, 20));
    auto pairs = make_stacks(pair, Orientation::VERTICAL);
    auto require_places = [&] (const std::vector<NodeId>& stacks,
        const std::vector<double>& expected) {
      auto& stack = *document.get(stacks.front()).get_group()->m_stack;
      for(auto& id : stacks) {
        auto places = std::vector<double>();
        for(auto& child : document.get(id).m_children) {
          auto bounds = *get_world_bounds(document, child);
          places.push_back(stack.m_orientation == Orientation::VERTICAL ?
            bounds.m_y : bounds.m_x);
        }
        std::ranges::sort(places);
        REQUIRE(places == expected);
      }
    };
    auto require_initial_places = [&] {
      require_places(rows, {40, 70, 160});
      require_places(columns, {440, 470, 570});
      require_places(lists, {680, 780});
      require_places(pairs, {900, 930, 1020, 1110});
    };
    require_initial_places();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{label}, Point(30, 0)));
    require_places(rows, {70, 100, 190});
    REQUIRE(history.undo());
    require_initial_places();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{top}, Point(0, -20)));
    require_places(columns, {420, 450, 570});
    require_places(lists, {660, 780});
    require_places(pairs, {880, 910, 1020, 1130});
    REQUIRE(history.undo());
    require_initial_places();
  }

  TEST_CASE("places_in_stack_kept_when_start_of_later_copy_moves") {
    auto document = Document();
    auto parts = build_parts(document);
    auto button = NodeId();
    auto dot = NodeId();
    auto row = NodeId();
    {
      auto transaction = Transaction(document);
      row = transaction.append(
        parts.m_artboard, make_header("Row", make_translation(40, 40)),
        Group());
      button = transaction.append(row, make_header("Button"), Group());
      transaction.append(
        button, make_header("Box"), make_rectangle_shape(100, 20));
      dot = transaction.append(button,
        make_header("Dot", make_translation(20, 5)),
        make_rectangle_shape(10, 10));
      transaction.append(button,
        make_header("Mark", make_translation(40, 5)),
        make_rectangle_shape(10, 10));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, button);
    auto last = add_instance(history, component, row, 200, 0);
    {
      auto transaction = Transaction(document);
      transaction.move(last, row, 0);
      transaction.commit();
    }
    auto box = document.get(last).m_children.front();
    edit(history, box,
      std::make_unique<SetVisibilityCommand>(std::vector{box}, false));
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{row}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto main_place = *get_world_bounds(document, button);
    auto last_place = *get_world_bounds(document, last);
    REQUIRE(last_place.m_width == 30);
    require_undoable(history,
      std::make_unique<TranslateCommand>(std::vector{dot}, Point(5, 0)));
    REQUIRE(*get_world_bounds(document, button) == main_place);
    REQUIRE(*get_world_bounds(document, last) ==
      Rect(last_place.m_x, last_place.m_y, 25, 10));
    REQUIRE(history.undo());
    require_undoable(
      history, std::make_unique<DeleteCommand>(std::vector{dot}));
    REQUIRE(*get_world_bounds(document, button) == main_place);
    REQUIRE(*get_world_bounds(document, last) ==
      Rect(last_place.m_x, last_place.m_y, 10, 10));
  }

  TEST_CASE("gap_kept_by_grid_before_hidden_last_item") {
    auto document = Document();
    auto parts = build_parts(document);
    auto row = NodeId();
    auto middle = NodeId();
    auto last = NodeId();
    {
      auto transaction = Transaction(document);
      row = transaction.append(parts.m_artboard,
        make_header("Row", make_translation(40, 40)), Group());
      last = transaction.append(row,
        make_header("Last", make_translation(53, 0)),
        make_rectangle_shape(20, 20));
      middle = transaction.append(row,
        make_header("Middle", make_translation(30, 0)),
        make_rectangle_shape(20, 20));
      transaction.append(row, make_header("First"),
        make_rectangle_shape(20, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{row}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto component = make_component(history, row);
    auto copy = add_instance(history, component, parts.m_artboard, 200, 40);
    history.execute(
      std::make_unique<SetVisibilityCommand>(std::vector{last}, false));
    require_undoable(
      history, std::make_unique<RepeatGridCommand>(std::vector{middle}));
    edit(history, last,
      std::make_unique<SetVisibilityCommand>(std::vector{last}, true));
    for(auto& stack : {row, copy}) {
      auto start = get_world_bounds(document, stack)->m_x;
      auto& children = document.get(stack).m_children;
      REQUIRE(children.size() == 3);
      REQUIRE(
        get_world_bounds(document, children[1])->m_x == start + 30);
      REQUIRE(
        get_world_bounds(document, children[0])->m_x == start + 53);
    }
  }

  TEST_CASE("nested_copy_keeps_padding") {
    auto document = Document();
    auto parts = build_parts(document);
    auto item = NodeId();
    auto data = NodeId();
    auto moved = NodeId();
    auto panel = NodeId();
    {
      auto transaction = Transaction(document);
      item = transaction.append(parts.m_artboard,
        make_header("Item", make_translation(20, 100)), Group());
      transaction.append(item, make_header("Background"),
        make_rectangle_shape(100, 30));
      data = transaction.append(item,
        make_header("Data", make_translation(10, 5)), Group());
      moved = transaction.append(data, make_header("A"),
        make_rectangle_shape(20, 20));
      transaction.append(data, make_header("B", make_translation(30, 0)),
        make_rectangle_shape(20, 20));
      panel = transaction.append(parts.m_artboard,
        make_header("Panel", make_translation(20, 200)), Group());
      transaction.append(panel, make_header("Frame"),
        make_rectangle_shape(150, 60));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(std::vector{data},
      Orientation::HORIZONTAL, estimate_text_bounds));
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{item}, true, estimate_text_bounds));
    auto inner = make_component(history, item);
    add_instance(history, inner, panel, 10, 10);
    make_component(history, panel);
    auto copy = document.get(panel).m_children.back();
    auto get_padding = [&] (const NodeId& id) {
      return document.get(id).get_group()->m_padding->m_padding;
    };
    {
      auto transaction = Transaction(document);
      for(auto& id : {item, copy}) {
        auto group = *document.get(id).get_group();
        group.m_padding->m_padding = Margins(0, 0, 0, 0);
        group.m_padding->m_has_background = false;
        transaction.replace_payload(id, group);
      }
      transaction.commit();
    }
    history.execute(std::make_unique<ReparentCommand>(
      std::vector{moved}, item, 2));
    REQUIRE(document.get(item).get_group()->m_padding->m_has_background);
    REQUIRE(get_padding(item) != Margins(0, 0, 0, 0));
    REQUIRE(get_padding(copy) == Margins(0, 0, 0, 0));
  }

  TEST_CASE("state_takes_derived_padding") {
    auto document = Document();
    auto parts = build_parts(document);
    auto tab = NodeId();
    auto box = NodeId();
    auto background = NodeId();
    {
      auto transaction = Transaction(document);
      tab = transaction.append(parts.m_artboard,
        make_header("Tab", make_translation(20, 100)), Group());
      box = transaction.append(tab, make_header("Box"), Group());
      background = transaction.append(box, make_header("Background"),
        make_rectangle_shape(50, 28));
      transaction.append(box, make_header("Mark", make_translation(8, 7)),
        make_rectangle_shape(34, 14));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto get_padding = [&] (const NodeId& id) {
      return document.get(id).get_group()->m_padding->m_padding;
    };
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{box}, true, estimate_text_bounds));
    auto component = make_component(history, tab);
    history.execute(std::make_unique<AddStateCommand>(
      component, "Active State", StateKind::NEW));
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{tab}, component));
    box = document.get(tab).m_children.front();
    background = document.get(box).m_children.front();
    auto tree = document.get_resources().m_components.at(component).
      m_states.front().m_tree;
    auto state_box = document.get(tree).m_children.front();
    history.execute(make_bounds_command(
      document, background, Rect(0, 0, 60, 28), estimate_text_bounds));
    REQUIRE(get_padding(box) == Margins(7, 18, 7, 8));
    REQUIRE(get_padding(state_box) == Margins(7, 18, 7, 8));
  }

  TEST_CASE("state_keeps_own_padding") {
    auto document = Document();
    auto parts = build_parts(document);
    auto tab = NodeId();
    auto box = NodeId();
    auto background = NodeId();
    {
      auto transaction = Transaction(document);
      tab = transaction.append(parts.m_artboard,
        make_header("Tab", make_translation(20, 100)), Group());
      box = transaction.append(tab, make_header("Box"), Group());
      background = transaction.append(box, make_header("Background"),
        make_rectangle_shape(50, 28));
      transaction.append(box, make_header("Mark", make_translation(8, 7)),
        make_rectangle_shape(34, 14));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto get_padding = [&] (const NodeId& id) {
      return resolve_node(document, id).get_group()->m_padding->m_padding;
    };
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{box}, true, estimate_text_bounds));
    auto component = make_component(history, tab);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "Other State", StateKind::NEW));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{tab}, component));
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{instance}, state));
    box = document.get(tab).m_children.front();
    background = document.get(box).m_children.front();
    auto tree = NodeId();
    for(auto& entry :
        document.get_resources().m_components.at(component).m_states) {
      if(entry.m_id == state) {
        tree = entry.m_tree;
      }
    }
    auto state_box = document.get(tree).m_children.front();
    auto own = Margins(11, 11, 11, 11);
    {
      auto transaction = Transaction(document);
      auto payload = *document.get(state_box).get_group();
      payload.m_padding->m_padding = own;
      transaction.replace_payload(state_box, payload);
      auto state_background = document.get(state_box).m_children.front();
      auto header = document.get(state_background).m_header;
      header.m_transform = make_translation(-3, -4);
      transaction.replace_header(header);
      transaction.replace_payload(
        state_background, make_rectangle_shape(56, 36));
      transaction.commit();
    }
    auto copy_box = document.get(instance).m_children.front();
    auto copy_background = document.get(copy_box).m_children.front();
    REQUIRE(get_padding(copy_box) == own);
    auto before = get_bounds(document, copy_background,
      get_world_transform(document, copy_background));
    history.execute(make_bounds_command(
      document, background, Rect(0, 0, 60, 28), estimate_text_bounds));
    REQUIRE(get_padding(box) == Margins(7, 18, 7, 8));
    REQUIRE(get_padding(state_box) == own);
    REQUIRE(get_padding(copy_box) == own);
    REQUIRE(get_bounds(document, copy_background,
      get_world_transform(document, copy_background)) == before);
  }

  TEST_CASE("linked_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    {
      auto transaction = Transaction(document);
      auto definition = document.get_resources().m_components.at(component);
      definition.m_link = ComponentLink("cloud-asset://library", "Library");
      transaction.replace_component(definition);
      transaction.commit();
    }
    REQUIRE(is_linked(document, component));
    REQUIRE_THROWS_AS(history.execute(std::make_unique<AddStateCommand>(
      component, "New State", StateKind::NEW)), std::invalid_argument);
  }

  TEST_CASE("unlink_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto commands = CommandRegistry();
    add_standard_commands(commands);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    {
      auto transaction = Transaction(document);
      auto definition = document.get_resources().m_components.at(component);
      definition.m_link = ComponentLink("cloud-asset://library", "Library");
      transaction.replace_component(definition);
      transaction.commit();
    }
    auto command = commands.make("object.ungroup", document,
      std::vector{instance});
    REQUIRE(command->get_label() == "Unlink Component");
    auto recorded = require_undoable(history, std::move(command));
    auto unlinked = recorded->get_selection()->front();
    REQUIRE(!document.find(instance));
    auto& node = document.get(unlinked);
    REQUIRE(node.m_parent == parts.m_artboard);
    REQUIRE(!get_instance_role(node));
    REQUIRE(node.m_header.m_transform == make_translation(200, 20));
    REQUIRE(node.m_children.size() == 2);
    REQUIRE(!document.get(node.m_children.front()).get_reference());
    REQUIRE(get_fill(document, node.m_children.front()) ==
      make_color(255, 0, 0));
    auto other = add_instance(history, component, parts.m_artboard, 0, 0);
    REQUIRE(make_unlink_component(document,
      std::vector{other, parts.m_group})->get_label() == "Unlink Components");
    REQUIRE(!make_unlink_component(document,
      std::vector{other, parts.m_artboard}));
  }

  TEST_CASE("nested_make_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto commands = CommandRegistry();
    add_component_commands(commands);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    REQUIRE(!commands.make("object.make_component", document,
      std::vector{instance}));
    auto master_rectangle =
      get_master_node(document, parts.m_group, parts.m_rectangle);
    auto copy = find_copy(document, instance, master_rectangle);
    auto command = commands.make("object.make_component", document,
      std::vector{copy});
    REQUIRE(command);
    auto recorded = require_undoable(history, std::move(command));
    auto main = static_cast<const MakeComponentCommand&>(*recorded).get_main();
    REQUIRE(document.get(main).m_parent == instance);
    REQUIRE(!get_role(document, main).m_is_main);
    REQUIRE(document.get(main).m_children == std::vector{copy});
    REQUIRE(!document.get(copy).get_reference());
    auto& role = get_role(document, instance);
    REQUIRE(!role.m_sync_map.contains(copy));
    REQUIRE(role.m_overrides.m_added == std::vector{main});
    REQUIRE(role.m_overrides.m_removed == std::vector{master_rectangle});
  }

  TEST_CASE("registry") {
    auto document = Document();
    auto parts = build_parts(document);
    auto commands = CommandRegistry();
    add_component_commands(commands);
    REQUIRE(commands.contains("object.make_component"));
    REQUIRE(commands.contains("object.ungroup_component"));
    REQUIRE(commands.contains("object.reset_main_state"));
    REQUIRE(commands.make(
      "object.make_component", document, std::vector{parts.m_rectangle}));
    REQUIRE(!commands.make(
      "object.make_component", document, std::vector{parts.m_artboard}));
    REQUIRE(!commands.make(
      "object.make_component", document, std::vector<NodeId>()));
    REQUIRE(!commands.make(
      "object.ungroup_component", document, std::vector{parts.m_group}));
  }

  TEST_CASE("inherited_interactions") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    auto& master =
      document.get_resources().m_components.at(component).m_master;
    auto source = InteractionId();
    for(auto& interaction : document.get_prototype().m_interactions) {
      if(interaction.m_owner == master) {
        source = interaction.m_id;
      }
    }
    REQUIRE(!source.is_nil());
    auto find = [&] (const InteractionId& id) -> const Interaction* {
      for(auto& interaction : document.get_prototype().m_interactions) {
        if(interaction.m_id == id) {
          return &interaction;
        }
      }
      return nullptr;
    };
    auto copy = find(derive_inherited_id(source, instance));
    REQUIRE(copy);
    REQUIRE(copy->m_owner == instance);
    REQUIRE(copy->m_trigger == Trigger(HoverTrigger()));
    REQUIRE(std::get<StateTransition>(copy->m_action).m_state == state);
    REQUIRE(!find(derive_inherited_id(source, parts.m_group)));
    auto added = add_instance(history, component, parts.m_artboard, 200, 100);
    REQUIRE(find(derive_inherited_id(source, added)));
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{added}, state));
    REQUIRE(!find(derive_inherited_id(source, added)));
    history.execute(
      std::make_unique<RemoveStateCommand>(component, state));
    REQUIRE(!find(derive_inherited_id(source, instance)));
    REQUIRE(history.undo());
    REQUIRE(find(derive_inherited_id(source, instance)));
  }

  TEST_CASE("removed_inherited_interactions") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instances = std::vector<NodeId>({parts.m_group});
    for(auto i : {0, 1, 2, 3}) {
      instances.push_back(add_instance(
        history, component, parts.m_artboard, 200, 20 + 50 * i));
    }
    history.execute(std::make_unique<EditInteractionsCommand>(
      [&] (auto& transaction) {
        for(auto& trigger : {Trigger(TapTrigger()), Trigger(DragTrigger())}) {
          transaction.add_interaction(Interaction(
            NodeId(), parts.m_group, trigger, PreviousArtboard()));
        }
      }));
    auto find_all = [&] (const NodeId& owner) {
      auto interactions = std::vector<Interaction>();
      for(auto& interaction : document.get_prototype().m_interactions) {
        if(interaction.m_owner == owner) {
          interactions.push_back(interaction);
        }
      }
      return interactions;
    };
    auto expected = std::vector<Interaction>();
    history.execute(std::make_unique<EditInteractionsCommand>(
      [&] (auto& transaction) {
        for(auto& instance : instances) {
          auto interactions = find_all(instance);
          REQUIRE(interactions.size() == 2);
          auto& kept = *std::ranges::find(interactions,
            Trigger(DragTrigger()), &Interaction::m_trigger);
          kept.m_is_enabled = expected.size() % 2 == 0;
          transaction.replace_interaction(kept);
          expected.push_back(kept);
        }
      }));
    history.execute(std::make_unique<EditInteractionsCommand>(
      [&] (auto& transaction) {
        auto interactions = find_all(parts.m_group);
        transaction.remove_interaction(std::ranges::find(interactions,
          Trigger(TapTrigger()), &Interaction::m_trigger)->m_id);
      }));
    for(auto i = std::size_t(0); i != instances.size(); ++i) {
      REQUIRE(find_all(instances[i]) == std::vector{expected[i]});
    }
    REQUIRE(history.undo());
    for(auto& instance : instances) {
      REQUIRE(find_all(instance).size() == 2);
    }
  }

  TEST_CASE("nested_override") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto inner = make_component(history, parts.m_group);
    auto nested = add_instance(history, inner, parts.m_artboard, 200, 20);
    auto outer_main = nested;
    auto outer = make_component(history, outer_main);
    auto instance = add_instance(history, outer, parts.m_artboard, 0, 150);
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{instance}, "Edit"));
    auto copy = document.get(instance).m_children.front();
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{copy}, "Edit"));
    REQUIRE(get_instance_role(document.get(copy)));
    auto rectangle = document.get(copy).m_children.front();
    edit(history, rectangle, make_fill(rectangle, make_color(0, 255, 0)));
    REQUIRE(get_overridden(document, copy, rectangle) ==
      std::vector<std::string>{"fill"});
    REQUIRE(get_overridden(document, instance, rectangle) ==
      std::vector<std::string>{"fill"});
    history.execute(make_fill(parts.m_rectangle, make_color(0, 0, 255)));
    REQUIRE(get_fill(document, rectangle) == make_color(0, 255, 0));
    auto main_rectangle = document.get(nested).m_children.front();
    edit(history, main_rectangle,
      make_fill(main_rectangle, make_color(9, 9, 9)));
    REQUIRE(get_fill(document, rectangle) == make_color(0, 255, 0));
  }

  TEST_CASE("doubly_nested_override") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto inner = make_component(history, parts.m_group);
    auto middle_main = add_instance(history, inner, parts.m_artboard, 200, 20);
    auto middle = make_component(history, middle_main);
    auto outer_main =
      add_instance(history, middle, parts.m_artboard, 0, 150);
    auto outer = make_component(history, outer_main);
    auto instance = add_instance(history, outer, parts.m_artboard, 0, 250);
    auto layer = instance;
    for(auto i = 0; i != 3; ++i) {
      history.execute(std::make_unique<MakeEditableCommand>(
        std::vector{layer}, "Edit"));
      layer = document.get(layer).m_children.front();
    }
    edit(history, layer, make_fill(layer, make_color(0, 255, 0)));
    REQUIRE(get_overridden(document, instance, layer) ==
      std::vector<std::string>{"fill"});
    history.execute(make_fill(parts.m_rectangle, make_color(0, 0, 255)));
    REQUIRE(get_fill(document, layer) == make_color(0, 255, 0));
    auto main_rectangle = document.get(middle_main).m_children.front();
    edit(history, main_rectangle,
      make_fill(main_rectangle, make_color(9, 9, 9)));
    REQUIRE(get_fill(document, layer) == make_color(0, 255, 0));
  }

  TEST_CASE("own_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto inner = make_component(history, parts.m_group);
    auto copy = add_instance(history, inner, parts.m_group, 5, 5);
    REQUIRE(document.get(copy).get_group());
    REQUIRE(!get_instance_role(document.get(copy)));
    REQUIRE(!document.get(copy).m_children.empty());
    for(auto& child : document.get(copy).m_children) {
      REQUIRE(!document.get(child).get_reference());
    }
    REQUIRE(history.undo());
    auto nested = add_instance(history, inner, parts.m_artboard, 200, 20);
    auto outer = make_component(history, nested);
    auto instance = add_instance(history, outer, parts.m_group, 5, 5);
    REQUIRE(!get_instance_role(document.get(instance)));
    for(auto& child : document.get(instance).m_children) {
      REQUIRE(!get_instance_role(document.get(child)));
    }
    REQUIRE(get_world_bounds(document, parts.m_group));
    REQUIRE(get_instance_role(document.get(
      add_instance(history, outer, parts.m_artboard, 0, 150))));
  }

  TEST_CASE("nested_in_own_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto make = [&] (NodeId& group) {
      {
        auto transaction = Transaction(document);
        group = transaction.append(
          parts.m_artboard, make_header("Icon"), Group());
        transaction.append(
          group, make_header("Dot"), make_rectangle_shape(4, 4));
        transaction.commit();
      }
      return make_component(history, group);
    };
    auto inner_main = NodeId();
    auto inner = make(inner_main);
    auto other_main = NodeId();
    auto other = make(other_main);
    auto outer = make_component(history, parts.m_group);
    add_instance(history, inner, parts.m_group, 0, 0);
    add_instance(history, other, parts.m_group, 0, 0);
    auto placed = add_instance(history, outer, inner_main, 0, 0);
    REQUIRE(!get_instance_role(document.get(placed)));
    auto children = document.get(placed).m_children;
    REQUIRE(children.size() == 4);
    REQUIRE(!get_instance_role(document.get(children[2])));
    REQUIRE(get_instance_role(document.get(children[3])));
    REQUIRE(get_role(document, children[3]).m_component == other);
    auto dot = document.get(other_main).m_children.front();
    edit(history, dot, make_fill(dot, make_color(0, 255, 0)));
    REQUIRE(get_fill(document, document.get(children[3]).
      m_children.front()) == make_color(0, 255, 0));
  }

  TEST_CASE("layout_roles") {
    auto document = Document();
    auto parts = build_parts(document);
    {
      auto transaction = Transaction(document);
      transaction.append(parts.m_group,
        make_header("Note", make_translation(0, 60)),
        make_rectangle_shape(80, 20));
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    history.execute(std::make_unique<SetStackCommand>(std::vector{
      parts.m_group}, Orientation::VERTICAL, estimate_text_bounds));
    auto& master =
      document.get_resources().m_components.at(component).m_master;
    REQUIRE(document.get(master).get_group()->m_stack);
    auto& stack = document.get(instance).get_group()->m_stack;
    REQUIRE(stack);
    REQUIRE(stack->m_orientation == Orientation::VERTICAL);
    history.execute(std::make_unique<SetStackSpacingCommand>(
      std::vector{parts.m_group}, 12, estimate_text_bounds));
    auto& spacing =
      document.get(instance).get_group()->m_stack->m_spacing;
    REQUIRE(spacing.size() == 1);
    REQUIRE(spacing.begin()->second == 12);
    REQUIRE(std::ranges::contains(
      document.get(instance).m_children, spacing.begin()->first));
  }

  TEST_CASE("stack_of_overlapping_layers_in_copies") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    auto list = NodeId();
    auto items = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), Group());
      list = transaction.append(card, make_header("List"), Group());
      for(auto& [name, bounds] : std::vector{
          std::pair("Plate", Rect(0, 0, 120, 26)),
          std::pair("Right", Rect(116, 0, 4, 26)),
          std::pair("Left", Rect(0, 0, 4, 26)),
          std::pair("Handle", Rect(118, 6, 1, 14)),
          std::pair("Line", Rect(8, 24, 18, 2)),
          std::pair("Label", Rect(8, 6, 40, 14))}) {
        items.push_back(transaction.append(list,
          make_header(name, make_translation(bounds.m_x, bounds.m_y)),
          make_rectangle_shape(bounds.m_width, bounds.m_height)));
      }
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
    auto resized = add_instance(history, component, parts.m_artboard, 200, 300);
    auto find_item = [&] (std::size_t index, const NodeId& root) {
      return find_copy(document, root,
        get_master_node(document, card, items[index]));
    };
    edit(history, copy, make_bounds_command(document, find_item(0, copy),
      Rect(0, 0, 80, 26), estimate_text_bounds));
    edit(history, copy, std::make_unique<TranslateCommand>(
      std::vector{find_item(1, copy), find_item(3, copy)}, Point(-40, 0)));
    edit(history, resized, make_bounds_command(document, resized,
      Rect(0, 0, 80, 26), estimate_text_bounds));
    auto get_places = [&] (const NodeId& root) {
      auto places = std::vector<Rect>();
      for(auto i = std::size_t(0); i != items.size(); ++i) {
        places.push_back(*get_world_bounds(document, find_item(i, root)));
      }
      return places;
    };
    auto original = get_places(copy);
    REQUIRE(original[0] == Rect(200, 100, 80, 26));
    REQUIRE(original[1] == Rect(276, 100, 4, 26));
    auto narrow = get_places(resized);
    REQUIRE(narrow[0].m_width == 80);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{list}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto get_offsets = [&] (const NodeId& root) {
      auto places = get_places(root);
      auto origin = places[0].get_top_left();
      for(auto& place : places) {
        place = Rect(place.m_x - origin.m_x, place.m_y - origin.m_y,
          place.m_width, place.m_height);
      }
      return places;
    };
    auto stacked = get_offsets(card);
    REQUIRE(stacked[0] == Rect(0, 0, 120, 26));
    REQUIRE(get_places(copy) == original);
    REQUIRE(get_offsets(resized) == stacked);
    REQUIRE(history.undo());
    REQUIRE(get_places(copy) == original);
    REQUIRE(get_places(resized) == narrow);
    REQUIRE(history.redo());
    REQUIRE(get_places(copy) == original);
    REQUIRE(get_offsets(resized) == stacked);
  }

  TEST_CASE("stack_of_overlapping_layers_in_copy_of_own_frame") {
    for(auto orientation :
        {Orientation::HORIZONTAL, Orientation::VERTICAL}) {
      CAPTURE(orientation);
      auto is_horizontal = orientation == Orientation::HORIZONTAL;
      auto document = Document();
      auto parts = build_parts(document);
      auto card = NodeId();
      auto button = NodeId();
      auto first = NodeId();
      auto second = NodeId();
      {
        auto transaction = Transaction(document);
        card = transaction.append(parts.m_artboard,
          make_header("Card", make_translation(20, 100)), Group());
        button = transaction.append(
          card, make_header("Button", make_translation(-30, -40)), Group());
        transaction.append(button, make_header("Plate",
          make_translation(30, 40)), make_rectangle_shape(100, 40));
        first = transaction.append(button, make_header("First",
          is_horizontal ? make_translation(40, 44) : make_translation(34, 50)),
          make_rectangle_shape(20, 8));
        second = transaction.append(button, make_header("Second",
          is_horizontal ? make_translation(45, 68) :
            make_translation(106, 54)), make_rectangle_shape(20, 8));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, card);
      auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
      history.execute(
        make_bounds_command(document, copy,
          is_horizontal ? Rect(0, 0, 100, 60) : Rect(0, 0, 160, 40)));
      auto find_item = [&] (const NodeId& id) {
        return find_copy(document, copy, get_master_node(document, card, id));
      };
      {
        auto transaction = Transaction(document);
        auto offset = [&] (const NodeId& id, double x, double y) {
          auto transform =
            make_translation(x, y) * get_transform(document, id);
          if(auto source = document.get(id).get_reference()) {
            auto reference = *source;
            reference.m_transform = transform;
            transaction.replace_payload(id, reference);
          } else {
            auto header = document.get(id).m_header;
            header.m_transform = transform;
            transaction.replace_header(header);
          }
        };
        auto group = find_item(button);
        offset(group, 30, 40);
        for(auto& layer : document.get(group).m_children) {
          offset(layer, -30, -40);
        }
        transaction.commit();
      }
      auto measure = [&] {
        return std::vector{*get_world_bounds(document, copy),
          *get_world_bounds(document, find_item(button)),
          *get_world_bounds(document, find_item(first)),
          *get_world_bounds(document, find_item(second))};
      };
      auto places = measure();
      edit(history, card, std::make_unique<SetStackCommand>(
        std::vector{button}, orientation, estimate_text_bounds));
      REQUIRE(document.get(button).m_children.size() == 2);
      REQUIRE(measure() == places);
      REQUIRE(history.undo());
      REQUIRE(measure() == places);
      REQUIRE(history.redo());
      REQUIRE(measure() == places);
    }
  }

  TEST_CASE("stack_of_hidden_layers_shown_in_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    auto controls = NodeId();
    auto icon = NodeId();
    auto filter = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), Group());
      controls = transaction.append(
        card, make_header("Controls", make_translation(10, 5)), Group());
      icon = transaction.append(
        controls, make_header("Icon"), make_rectangle_shape(16, 16));
      auto header = make_header("Filter", make_translation(9, 2));
      header.m_is_visible = false;
      filter =
        transaction.append(controls, header, make_rectangle_shape(16, 12));
      header = make_header("Close", make_translation(0, 2));
      header.m_is_visible = false;
      transaction.append(controls, header, make_rectangle_shape(16, 12));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
    auto find_item = [&] (const NodeId& id) {
      return find_copy(document, copy, get_master_node(document, card, id));
    };
    edit(history, copy, std::make_unique<SetVisibilityCommand>(
      std::vector{find_item(filter)}, true));
    auto require_places = [&] {
      REQUIRE(get_world_bounds(document, icon) == Rect(30, 105, 16, 16));
      REQUIRE(get_world_bounds(document, find_item(icon)) ==
        Rect(210, 105, 16, 16));
      REQUIRE(get_world_bounds(document, find_item(filter)) ==
        Rect(219, 107, 16, 12));
    };
    require_places();
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{controls}, Orientation::HORIZONTAL, estimate_text_bounds));
    require_places();
    auto require_background = [&] (const NodeId& id) {
      auto group = find_rendered_node(document, id)->get_group();
      REQUIRE(group->m_stack);
      REQUIRE(!group->m_stack->m_has_background);
    };
    require_background(controls);
    require_background(find_item(controls));
    REQUIRE(history.undo());
    require_places();
    REQUIRE(history.redo());
    require_places();
  }

  TEST_CASE("stack_of_layer_added_in_copy") {
    for(auto has_background : {true, false}) {
      CAPTURE(has_background);
      auto document = Document();
      auto parts = build_parts(document);
      auto card = NodeId();
      auto row = NodeId();
      auto label = NodeId();
      {
        auto transaction = Transaction(document);
        card = transaction.append(parts.m_artboard,
          make_header("Card", make_translation(20, 100)), Group());
        row = transaction.append(
          card, make_header("Row", make_translation(8, 5)), Group());
        if(has_background) {
          transaction.append(
            row, make_header("Plate"), make_rectangle_shape(185, 16));
        }
        transaction.append(row, make_header("Check",
          make_translation(169, 0)), make_rectangle_shape(16, 16));
        label = transaction.append(row, make_header("Label",
          make_translation(0, 2)), make_rectangle_shape(50, 14));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, card);
      auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
      auto find_item = [&] (const NodeId& id) {
        return find_copy(document, copy, get_master_node(document, card, id));
      };
      auto command = history.execute(std::make_unique<InsertNodeCommand>(
        "Insert", find_item(row),
        make_header("Delete", make_translation(169, 0)),
        make_rectangle_shape(16, 16)));
      auto added = static_cast<const InsertNodeCommand&>(*command).get_node();
      auto require_places = [&] {
        REQUIRE(get_world_bounds(document, row) == Rect(28, 105, 185, 16));
        REQUIRE(get_world_bounds(document, find_item(row)) ==
          Rect(208, 105, 185, 16));
        REQUIRE(get_world_bounds(document, find_item(label)) ==
          Rect(208, 107, 50, 14));
        REQUIRE(get_world_bounds(document, added) ==
          Rect(377, 105, 16, 16));
      };
      require_places();
      history.execute(std::make_unique<SetStackCommand>(
        std::vector{row}, Orientation::VERTICAL, estimate_text_bounds));
      require_places();
      REQUIRE(history.undo());
      require_places();
      REQUIRE(history.redo());
      require_places();
      edit(history, row, std::make_unique<SetFillCommand>(
        std::vector{label}, Fill(SolidFill(make_color(255, 0, 0)))));
      require_places();
    }
  }

  TEST_CASE("stack_of_layer_added_beside_last_in_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    auto row = NodeId();
    auto title = NodeId();
    auto label = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), Group());
      row = transaction.append(
        card, make_header("Row", make_translation(8, 5)), Group());
      title = transaction.append(
        row, make_header("Title"), make_rectangle_shape(40, 24));
      label = transaction.append(row, make_header("Label",
        make_translation(0, 40)), make_rectangle_shape(185, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
    auto find_item = [&] (const NodeId& id) {
      return find_copy(document, copy, get_master_node(document, card, id));
    };
    auto command = history.execute(std::make_unique<InsertNodeCommand>(
      "Insert", find_item(row), make_header("Tag", make_translation(134, 40)),
      make_rectangle_shape(21, 21)));
    auto tag = static_cast<const InsertNodeCommand&>(*command).get_node();
    auto require_places = [&] {
      REQUIRE(get_world_bounds(document, title) == Rect(28, 105, 40, 24));
      REQUIRE(get_world_bounds(document, label) == Rect(28, 145, 185, 20));
      REQUIRE(get_world_bounds(document, find_item(title)) ==
        Rect(208, 105, 40, 24));
      REQUIRE(get_world_bounds(document, find_item(label)) ==
        Rect(208, 145, 185, 20));
      REQUIRE(get_world_bounds(document, tag) == Rect(342, 145, 21, 21));
    };
    require_places();
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{row}, Orientation::VERTICAL, estimate_text_bounds));
    require_places();
    edit(history, copy, std::make_unique<SetFillCommand>(
      std::vector{tag}, Fill(SolidFill(make_color(255, 0, 0)))));
    require_places();
    edit(history, row, std::make_unique<TransformCommand>(
      std::vector{title},
      make_rect_mapping(Rect(28, 105, 40, 24), Rect(28, 105, 50, 24)),
      "Resize", TransformMode::RESIZE, ResizeRule::RESPONSIVE,
      estimate_text_bounds));
    REQUIRE(get_world_bounds(document, find_item(title)) ==
      Rect(208, 105, 50, 24));
    REQUIRE(get_world_bounds(document, find_item(label)) ==
      Rect(208, 145, 185, 20));
    REQUIRE(get_world_bounds(document, tag) == Rect(342, 145, 21, 21));
  }

  TEST_CASE("stack_of_layer_replaced_in_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    auto icon = NodeId();
    auto plate = NodeId();
    auto symbol = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), Group());
      icon = transaction.append(
        card, make_header("Icon", make_translation(8, 5)), Group());
      plate = transaction.append(
        icon, make_header("Plate"), make_rectangle_shape(20, 20));
      symbol = transaction.append(icon, make_header("Symbol",
        make_translation(4, 5)), make_rectangle_shape(12, 9));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
    auto find_item = [&] (const NodeId& id) {
      return find_copy(document, copy, get_master_node(document, card, id));
    };
    auto command = history.execute(std::make_unique<InsertNodeCommand>(
      "Insert", find_item(icon),
      make_header("Clock", make_translation(5, 3)),
      make_rectangle_shape(10, 14)));
    auto clock = static_cast<const InsertNodeCommand&>(*command).get_node();
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{find_item(symbol)}));
    auto require_places = [&] {
      REQUIRE(get_world_bounds(document, plate) == Rect(28, 105, 20, 20));
      REQUIRE(get_world_bounds(document, symbol) == Rect(32, 110, 12, 9));
      REQUIRE(get_world_bounds(document, find_item(plate)) ==
        Rect(208, 105, 20, 20));
      REQUIRE(get_world_bounds(document, clock) == Rect(213, 108, 10, 14));
    };
    require_places();
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{icon}, Orientation::VERTICAL, estimate_text_bounds));
    require_places();
    REQUIRE(history.undo());
    require_places();
    REQUIRE(history.redo());
    require_places();
  }

  TEST_CASE("stack_of_padded_group_beside_layer_added_in_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    auto row = NodeId();
    auto dot = NodeId();
    auto label = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), Group());
      row = transaction.append(
        card, make_header("Row", make_translation(8, 5)), Group());
      transaction.append(
        row, make_header("Plate"), make_rectangle_shape(100, 100));
      auto padded = Group();
      padded.m_padding = Padding(Margins(4, 4, 4, 4), true, true);
      auto chip = transaction.append(
        row, make_header("Chip", make_translation(10, 30)), padded);
      auto header = make_header("Edge");
      header.m_is_visible = false;
      transaction.append(chip, header, make_rectangle_shape(20, 20));
      dot = transaction.append(chip, make_header("Dot",
        make_translation(4, 4)), make_rectangle_shape(12, 12));
      label = transaction.append(row, make_header("Label",
        make_translation(10, 60)), make_rectangle_shape(60, 10));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
    auto find_item = [&] (const NodeId& id) {
      return find_copy(document, copy, get_master_node(document, card, id));
    };
    auto command = history.execute(std::make_unique<InsertNodeCommand>(
      "Insert", find_item(row), make_header("Own", make_translation(10, 10)),
      make_rectangle_shape(60, 10)));
    auto added = static_cast<const InsertNodeCommand&>(*command).get_node();
    auto require_places = [&] (double growth) {
      CAPTURE(growth);
      REQUIRE(*get_world_bounds(document, dot) ==
        Rect(42, 139, 12, 12 + growth));
      REQUIRE(*get_world_bounds(document, label) ==
        Rect(38, 165 + growth, 60, 10));
      REQUIRE(*get_world_bounds(document, find_item(row)) ==
        Rect(208, 105, 100, 100 + growth));
      REQUIRE(*get_world_bounds(document, find_item(dot)) ==
        Rect(222, 139, 12, 12 + growth));
      REQUIRE(*get_world_bounds(document, find_item(label)) ==
        Rect(218, 165 + growth, 60, 10));
      REQUIRE(*get_world_bounds(document, added) ==
        Rect(218, 115, 60, 10));
    };
    require_places(0);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{row}, Orientation::VERTICAL, estimate_text_bounds));
    require_places(0);
    REQUIRE(resolve_node(document, find_item(row)).get_group()->
      m_stack->m_padding == Margins(10, 30, 30, 10));
    edit(history, row, make_bounds_command(document, dot,
      Rect(0, 0, 12, 24)));
    require_places(12);
    REQUIRE(history.undo());
    require_places(0);
    REQUIRE(history.redo());
    require_places(12);
  }

  TEST_CASE("stack_made_in_main_of_longer_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    auto plate = NodeId();
    auto first = NodeId();
    auto second = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(40, 200)), Group());
      plate = transaction.append(
        card, make_header("Plate"), make_rectangle_shape(100, 40));
      first = transaction.append(card,
        make_header("First", make_translation(10, 6)),
        make_rectangle_shape(20, 8));
      second = transaction.append(card,
        make_header("Second", make_translation(15, 22)),
        make_rectangle_shape(20, 8));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto copy = add_instance(history, component, parts.m_artboard, 440, 200);
    history.execute(
      make_bounds_command(document, copy, Rect(0, 0, 100, 60)));
    auto measure = [&] {
      auto places = std::vector<Rect>();
      for(auto& layer : {plate, first, second}) {
        places.push_back(*get_world_bounds(document, find_copy(
          document, copy, get_master_node(document, card, layer))));
      }
      return places;
    };
    auto former = measure();
    REQUIRE(former.front() == Rect(440, 200, 100, 60));
    auto places = std::vector{Rect(440, 200, 100, 40),
      Rect(450, 206, 20, 8), Rect(455, 222, 20, 8)};
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{card}, Orientation::VERTICAL, estimate_text_bounds));
    REQUIRE(*get_world_bounds(document, plate) == Rect(40, 200, 100, 40));
    REQUIRE(measure() == places);
    REQUIRE(history.undo());
    REQUIRE(measure() == former);
    REQUIRE(history.redo());
    REQUIRE(measure() == places);
  }

  TEST_CASE("stack_beside_layers_added_in_copy") {
    for(auto orientation :
        {Orientation::HORIZONTAL, Orientation::VERTICAL}) {
      CAPTURE(orientation);
      auto is_horizontal = orientation == Orientation::HORIZONTAL;
      auto place = [&] (double position, double length) {
        return is_horizontal ? Rect(position, 0, length, 10) :
          Rect(0, position, 10, length);
      };
      auto make_place = [&] (std::string name, double position) {
        auto bounds = place(position, 20);
        return make_header(std::move(name),
          make_translation(bounds.get_left(), bounds.get_top()));
      };
      auto make_shape = [&] {
        return is_horizontal ? make_rectangle_shape(20, 10) :
          make_rectangle_shape(10, 20);
      };
      auto document = Document();
      auto parts = build_parts(document);
      auto card = NodeId();
      auto row = NodeId();
      auto first = NodeId();
      auto second = NodeId();
      {
        auto transaction = Transaction(document);
        card = transaction.append(parts.m_artboard,
          make_header("Card", make_translation(20, 100)), Group());
        row = transaction.append(card, make_header("Row"), Group());
        first = transaction.append(
          row, make_place("First", 0), make_shape());
        second = transaction.append(
          row, make_place("Second", 60), make_shape());
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, card);
      auto copy =
        add_instance(history, component, parts.m_artboard, 200, 300);
      auto find_item = [&] (const NodeId& id) {
        return find_copy(document, copy, get_master_node(document, card, id));
      };
      auto add = [&] (std::string name, double position) {
        auto command = history.execute(std::make_unique<InsertNodeCommand>(
          "Insert", find_item(row), make_place(std::move(name), position),
          make_shape()));
        return static_cast<const InsertNodeCommand&>(*command).get_node();
      };
      auto last = add("Last", 90);
      auto middle = add("Middle", 30);
      auto require_places = [&] (double growth) {
        CAPTURE(growth);
        auto require_place = [&] (
            const NodeId& id, double position, double length) {
          REQUIRE(*get_world_bounds(document, id) == (is_horizontal ?
            Rect(200 + position, 300, length, 10) :
            Rect(200, 300 + position, 10, length)));
        };
        require_place(find_item(first), 0, 20 + growth);
        require_place(middle, 30 + growth, 20);
        require_place(find_item(second), 60 + growth, 20);
        require_place(last, 90 + growth, 20);
      };
      require_places(0);
      history.execute(std::make_unique<SetStackCommand>(
        std::vector{row}, orientation, estimate_text_bounds));
      require_places(0);
      edit(history, row,
        make_bounds_command(document, first, place(0, 32)));
      require_places(12);
      REQUIRE(history.undo());
      require_places(0);
      REQUIRE(history.undo());
      require_places(0);
      REQUIRE(history.redo());
      REQUIRE(history.redo());
      require_places(12);
    }
  }

  TEST_CASE("stack_of_background_deleted_in_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    auto plate = NodeId();
    auto first = NodeId();
    auto second = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), Group());
      plate = transaction.append(
        card, make_header("Plate"), make_rectangle_shape(100, 50));
      first = transaction.append(card, make_header("First",
        make_translation(10, 5)), make_rectangle_shape(60, 10));
      second = transaction.append(card, make_header("Second",
        make_translation(10, 25)), make_rectangle_shape(40, 10));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
    auto find_item = [&] (const NodeId& id) {
      return find_copy(document, copy, get_master_node(document, card, id));
    };
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{find_item(plate)}));
    auto first_place = get_world_bounds(document, find_item(first));
    auto second_place = get_world_bounds(document, find_item(second));
    auto require_places = [&] {
      REQUIRE(get_world_bounds(document, find_item(first)) == first_place);
      REQUIRE(get_world_bounds(document, find_item(second)) == second_place);
    };
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{card}, Orientation::VERTICAL, estimate_text_bounds));
    require_places();
    REQUIRE(document.get(card).get_group()->m_stack->m_has_background);
    REQUIRE(!resolve_node(document, copy).get_group()->
      m_stack->m_has_background);
    REQUIRE(history.undo());
    require_places();
    REQUIRE(history.redo());
    require_places();
  }

  TEST_CASE("stack_removed_from_main_of_wider_copies") {
    for(auto orientation :
        {Orientation::HORIZONTAL, Orientation::VERTICAL}) {
      CAPTURE(orientation);
      auto is_horizontal = orientation == Orientation::HORIZONTAL;
      auto get_place = [&] (double along) {
        return is_horizontal ? Point(along, 0) : Point(0, along);
      };
      auto document = Document();
      auto parts = build_parts(document);
      auto card = NodeId();
      auto row = NodeId();
      auto tag = NodeId();
      auto value = NodeId();
      {
        auto transaction = Transaction(document);
        card = transaction.append(parts.m_artboard,
          make_header("Card", make_translation(20, 100)), Group());
        transaction.append(
          card, make_header("Plate"), make_rectangle_shape(100, 100));
        row = transaction.append(
          card, make_header("Row", make_translation(10, 10)), Group());
        tag = transaction.append(
          row, make_header("Tag"), make_rectangle_shape(30, 30));
        auto place = get_place(40);
        value = transaction.append(row, make_header("Value",
          make_translation(place.m_x, place.m_y)),
          make_rectangle_shape(20, 20));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      history.execute(std::make_unique<SetStackCommand>(
        std::vector{row}, orientation, estimate_text_bounds));
      history.execute(
        std::make_unique<SetVisibilityCommand>(std::vector{tag}, false));
      auto component = make_component(history, card);
      auto find_item = [&] (const NodeId& copy, const NodeId& id) {
        return find_copy(document, copy, get_master_node(document, card, id));
      };
      auto shown =
        add_instance(history, component, parts.m_artboard, 200, 100);
      history.execute(std::make_unique<SetVisibilityCommand>(
        std::vector{find_item(shown, tag)}, true));
      auto changed =
        add_instance(history, component, parts.m_artboard, 400, 100);
      history.execute(std::make_unique<DeleteCommand>(
        std::vector{find_item(changed, tag)}));
      auto place = get_place(-40);
      history.execute(std::make_unique<InsertNodeCommand>(
        "Insert", find_item(changed, row),
        make_header("Own", make_translation(place.m_x, place.m_y)),
        make_rectangle_shape(30, 30)));
      for(auto& copy : {shown, changed}) {
        auto bounds = *get_world_bounds(document, copy);
        history.execute(make_bounds_command(document, copy,
          Rect(bounds.m_x, bounds.m_y, 150, 150)));
      }
      auto measure = [&] (const NodeId& copy) {
        auto layer = find_item(copy, value);
        auto bounds = *get_world_bounds(document, layer);
        auto start = *get_world_bounds(document, copy);
        return Rect(bounds.m_x - start.m_x, bounds.m_y - start.m_y,
          bounds.m_width, bounds.m_height);
      };
      auto require_places = [&] (double along, double width) {
        auto place = get_place(along);
        for(auto& copy : {shown, changed}) {
          REQUIRE(measure(copy) ==
            Rect(10 + place.m_x, 10 + place.m_y, width, 20));
        }
      };
      require_places(40, 20);
      history.execute(std::make_unique<SetStackCommand>(
        std::vector{row}, std::nullopt, estimate_text_bounds));
      require_places(40, 20);
      REQUIRE(history.undo());
      require_places(40, 20);
      REQUIRE(history.redo());
      require_places(40, 20);
      edit(history, card,
        make_bounds_command(document, value, Rect(0, 0, 16, 20)));
      require_places(40, 16);
      edit(history, card, std::make_unique<SetFillCommand>(
        std::vector{value}, Fill(SolidFill(make_color(255, 0, 0)))));
      require_places(40, 16);
    }
  }

  TEST_CASE("layer_moved_into_scroll_group_in_shorter_copy") {
    for(auto start : {0, 40}) {
      CAPTURE(start);
      auto document = Document();
      auto parts = build_parts(document);
      auto card = NodeId();
      auto page = NodeId();
      auto bar = NodeId();
      auto list = NodeId();
      {
        auto transaction = Transaction(document);
        card = transaction.append(parts.m_artboard,
          make_header("Card", make_translation(20, 100)), Group());
        transaction.append(
          card, make_header("Plate"), make_rectangle_shape(110, 300));
        page = transaction.append(card, make_header("Page",
          make_translation(-start, -start)), Group());
        auto header = make_header("List",
          make_translation(start + 50, start + 20));
        header.m_constraints.m_is_custom = true;
        header.m_constraints.m_left = true;
        header.m_constraints.m_top = true;
        header.m_constraints.m_width = true;
        header.m_constraints.m_height = true;
        list = transaction.append(page, header, make_rectangle_shape(50, 200));
        bar = transaction.append(
          page, make_header("Bar", make_translation(start, start)),
          make_rectangle_shape(40, 300));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, card);
      auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
      auto find_item = [&] (const NodeId& id) {
        return find_copy(document, copy, get_master_node(document, card, id));
      };
      history.execute(
        make_bounds_command(document, copy, Rect(0, 0, 110, 100)));
      auto copied_list = find_item(list);
      auto command = history.execute(std::make_unique<ScrollGroupCommand>(
        std::vector{copied_list}, ScrollDirection::VERTICAL));
      auto scroll =
        static_cast<const ScrollGroupCommand&>(*command).get_group();
      history.execute(std::make_unique<SetScrollViewportCommand>(
        scroll, Rect(0, 60, 50, 80)));
      auto require_places = [&] (double width) {
        REQUIRE(*get_world_bounds(document, copy) == Rect(200, 100, 110, 100));
        REQUIRE(*get_world_bounds(document, find_item(page)) ==
          Rect(200, 100, 100, 100));
        REQUIRE(*get_world_bounds(document, find_item(bar)) ==
          Rect(200, 100, width, 100));
        REQUIRE(*get_world_bounds(document, scroll) == Rect(250, 110, 50, 80));
        REQUIRE(*get_world_bounds(document, copied_list) ==
          Rect(250, 50, 50, 200));
      };
      require_places(40);
      edit(history, card,
        make_bounds_command(document, bar, Rect(0, 0, 38, 300)));
      require_places(38);
      REQUIRE(history.undo());
      require_places(40);
      REQUIRE(history.redo());
      require_places(38);
    }
  }

  TEST_CASE("top_layer_grouped_in_shorter_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    auto page = NodeId();
    auto head = NodeId();
    auto bar = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), Group());
      transaction.append(
        card, make_header("Plate"), make_rectangle_shape(110, 300));
      page = transaction.append(card, make_header("Page"), Group());
      head = transaction.append(
        page, make_header("Head"), make_rectangle_shape(50, 20));
      bar = transaction.append(page, make_header("Bar",
        make_translation(0, 30)), make_rectangle_shape(40, 270));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
    auto find_item = [&] (const NodeId& id) {
      return find_copy(document, copy, get_master_node(document, card, id));
    };
    history.execute(
      make_bounds_command(document, copy, Rect(0, 0, 110, 200)));
    auto copied_head = find_item(head);
    history.execute(
      std::make_unique<GroupCommand>(std::vector{copied_head}));
    auto measure = [&] {
      return std::vector{*get_world_bounds(document, copy),
        *get_world_bounds(document, find_item(page)),
        *get_world_bounds(document, copied_head)};
    };
    auto places = measure();
    auto start = get_world_bounds(document, find_item(bar))->m_y;
    edit(history, card,
      make_bounds_command(document, bar, Rect(0, 0, 38, 270)));
    REQUIRE(measure() == places);
    REQUIRE(get_world_bounds(document, find_item(bar))->m_y == start);
    REQUIRE(history.undo());
    REQUIRE(measure() == places);
    REQUIRE(history.redo());
    REQUIRE(measure() == places);
  }

  TEST_CASE("stack_of_layer_replaced_in_state") {
    auto document = Document();
    auto parts = build_parts(document);
    auto cell = NodeId();
    auto controls = NodeId();
    {
      auto transaction = Transaction(document);
      cell = transaction.append(parts.m_artboard,
        make_header("Cell", make_translation(20, 100)), Group());
      transaction.append(
        cell, make_header("Plate"), make_rectangle_shape(120, 26));
      transaction.append(cell, make_header("Handle",
        make_translation(116, 0)), make_rectangle_shape(4, 26));
      controls = transaction.append(cell, make_header("Controls",
        make_translation(89, 5)), make_rectangle_shape(25, 16));
      transaction.append(cell, make_header("Label",
        make_translation(5, 6)), make_rectangle_shape(44, 14));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, cell);
    history.execute(std::make_unique<AddStateCommand>(
      component, "Filter", StateKind::HOVER));
    auto state =
      document.get_resources().m_components.at(component).m_states.front().m_id;
    edit(history, cell,
      std::make_unique<DeleteCommand>(std::vector{controls}));
    history.execute(std::make_unique<InsertNodeCommand>("Insert", cell,
      make_header("Filter", make_translation(89, 5)),
      make_rectangle_shape(25, 16)));
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{cell}, component));
    auto narrow = add_instance(history, component, parts.m_artboard, 200, 100);
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{narrow}, state));
    history.execute(std::make_unique<TransformCommand>(std::vector{narrow},
      make_rect_mapping(
        Rect(200, 100, 120, 26), Rect(200, 100, 90, 26)), "Resize",
      TransformMode::RESIZE, ResizeRule::RESPONSIVE, estimate_text_bounds));
    auto next = add_instance(history, component, parts.m_artboard, 290, 100);
    auto grouping = history.execute(std::make_unique<GroupCommand>(
      std::vector{narrow, next}));
    auto row = static_cast<const GroupCommand&>(*grouping).get_group();
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{row}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto find_named = [&] (const NodeId& root, const std::string& name) {
      auto layers = std::vector<NodeId>();
      auto visit = [&] (this auto& self, const NodeId& id) -> void {
        if(resolve_node(document, id).m_header.m_name == name) {
          layers.push_back(id);
        }
        for(auto& child : document.get(id).m_children) {
          self(child);
        }
      };
      visit(root);
      return layers;
    };
    auto filter = *get_world_bounds(
      document, find_named(narrow, "Filter").front());
    REQUIRE(filter.get_right() <= 290);
    auto require_places = [&] {
      REQUIRE(get_world_bounds(document, narrow) == Rect(200, 100, 90, 26));
      REQUIRE(get_world_bounds(document, next) == Rect(290, 100, 120, 26));
      REQUIRE(find_named(narrow, "Controls").empty());
      REQUIRE(find_named(next, "Controls").size() == 1);
      REQUIRE(find_named(narrow, "Filter").size() == 1);
      REQUIRE(get_world_bounds(document,
        find_named(narrow, "Filter").front()) == filter);
    };
    require_places();
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{cell}, Orientation::VERTICAL, estimate_text_bounds));
    require_places();
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{narrow}, component));
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{narrow}, state));
    require_places();
    REQUIRE(history.undo());
    REQUIRE(history.undo());
    REQUIRE(history.undo());
    require_places();
    REQUIRE(history.redo());
    require_places();
  }

  TEST_CASE("layer_of_own_place_in_state_moved_out_of_group") {
    auto document = Document();
    auto parts = build_parts(document);
    auto tab = NodeId();
    {
      auto transaction = Transaction(document);
      tab = transaction.append(parts.m_artboard,
        make_header("Tab", make_translation(20, 100)), Group());
      transaction.append(tab, make_header("Plate"),
        make_rectangle_shape(240, 80));
      auto box = transaction.append(
        tab, make_header("Box", make_translation(30, 20)), Group());
      transaction.append(box, make_header("Case"),
        make_rectangle_shape(160, 50));
      transaction.append(box,
        make_header("Label", make_translation(10, 5)),
        make_rectangle_shape(40, 20));
      transaction.append(box,
        make_header("Line", make_translation(90, 5)),
        make_rectangle_shape(40, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, tab);
    auto copy = add_instance(history, component, parts.m_artboard, 20, 200);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    auto set_state = [&] (const auto& instance, const auto& state) {
      history.execute(std::make_unique<SetInstanceStateCommand>(
        std::vector{instance}, state));
    };
    set_state(tab, state);
    auto find_layer = [&] (const auto& instance, const std::string& name) {
      auto visit = [&] (this auto& self, const NodeId& id) -> NodeId {
        if(find_rendered_node(document, id)->m_header.m_name == name) {
          return id;
        }
        for(auto& child : document.get_children(id)) {
          if(auto layer = self(child); !layer.is_nil()) {
            return layer;
          }
        }
        return NodeId();
      };
      return visit(instance);
    };
    auto own_label = find_layer(tab, "Label");
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{own_label}, Point(12, 6), "Move"));
    auto own_line = find_layer(tab, "Line");
    history.execute(make_bounds_command(
      document, own_line, Rect(0, 0, 55, 20), estimate_text_bounds));
    auto hover = add_instance(history, component, parts.m_artboard, 20, 300);
    set_state(hover, state);
    set_state(tab, StateId());
    auto get_place = [&] (const auto& instance, const auto& name) {
      return *get_world_bounds(document, find_layer(instance, name));
    };
    auto require_places = [&] {
      REQUIRE(get_place(tab, "Label") == Rect(60, 125, 40, 20));
      REQUIRE(get_place(tab, "Line") == Rect(140, 125, 40, 20));
      REQUIRE(get_place(copy, "Label") == Rect(60, 225, 40, 20));
      REQUIRE(get_place(copy, "Line") == Rect(140, 225, 40, 20));
      REQUIRE(get_place(hover, "Label") == Rect(72, 331, 40, 20));
      REQUIRE(get_place(hover, "Line") == Rect(140, 325, 55, 20));
    };
    require_places();
    auto transform =
      get_transform(document, find_layer(hover, "Label"));
    history.execute(std::make_unique<ReparentCommand>(
      std::vector{find_layer(tab, "Label")}, tab, 2));
    history.execute(std::make_unique<ReparentCommand>(
      std::vector{find_layer(tab, "Line")}, tab, 2));
    REQUIRE(document.get(find_layer(hover, "Label")).m_parent == hover);
    require_places();
    set_state(tab, state);
    REQUIRE(get_place(tab, "Label") == Rect(72, 131, 40, 20));
    REQUIRE(history.undo());
    REQUIRE(history.undo());
    REQUIRE(history.undo());
    require_places();
    REQUIRE(get_transform(document, find_layer(hover, "Label")) == transform);
  }

  TEST_CASE("layer_of_own_width_moved_out_of_group") {
    for(auto offset : {0, 7}) {
      CAPTURE(offset);
      auto document = Document();
      auto parts = build_parts(document);
      auto tab = NodeId();
      auto holder = NodeId();
      auto box = NodeId();
      auto line = NodeId();
      {
        auto transaction = Transaction(document);
        tab = transaction.append(parts.m_artboard,
          make_header("Tab", make_translation(20, 100)), Group());
        holder = transaction.append(
          tab, make_header("Holder", make_translation(-20, 0)), Group());
        box = transaction.append(
          holder, make_header("Box", make_translation(5, 0)), Group());
        transaction.append(box, make_header("Plate", make_translation(15, 0)),
          make_rectangle_shape(50, 28));
        line = transaction.append(box,
          make_header("Line", make_translation(23, 26)),
          make_rectangle_shape(34, 2));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, tab);
      auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
      auto find_item = [&] {
        return find_copy(
          document, copy, get_master_node(document, tab, line));
      };
      if(offset != 0) {
        auto group = find_copy(
          document, copy, get_master_node(document, tab, holder));
        edit(history, group, std::make_unique<TransformCommand>(
          std::vector{group}, make_translation(offset, 0), "Move"));
      }
      edit(history, find_item(), make_bounds_command(document, find_item(),
        Rect(0, 0, 42, 2), estimate_text_bounds));
      auto require_place = [&] {
        auto place = *get_world_bounds(document, find_item());
        REQUIRE(place.m_x == doctest::Approx(208 + offset));
        REQUIRE(place.m_y == doctest::Approx(126));
        REQUIRE(place.m_width == doctest::Approx(42));
        REQUIRE(place.m_height == doctest::Approx(2));
      };
      require_place();
      auto transform = get_transform(document, find_item());
      history.execute(
        std::make_unique<ReparentCommand>(std::vector{line}, tab, 1));
      REQUIRE(document.get(find_item()).m_parent == copy);
      require_place();
      REQUIRE(history.undo());
      require_place();
      REQUIRE(get_transform(document, find_item()) == transform);
    }
  }

  TEST_CASE("layer_of_own_place_ungrouped_in_main") {
    enum class Kind { GROUP, MASK, SCROLL_GROUP, GRID };
    auto ungroup = [] (Kind kind, int offset) {
      CAPTURE(static_cast<int>(kind));
      CAPTURE(offset);
      auto document = Document();
      auto parts = build_parts(document);
      auto panel = NodeId();
      auto box = NodeId();
      auto layer = NodeId();
      {
        auto transaction = Transaction(document);
        panel = transaction.append(parts.m_artboard,
          make_header("Panel", make_translation(20, 200)), Group());
        transaction.append(
          panel, make_header("Plate"), make_rectangle_shape(150, 80));
        auto group = Group();
        if(kind == Kind::MASK) {
          auto shape = MaskShape();
          shape.m_id = generate_node_id();
          shape.m_name = "Window";
          shape.m_geometry = make_rectangle_shape(90, 60).m_geometry;
          group.m_mask = Mask(std::vector{shape});
        } else if(kind == Kind::SCROLL_GROUP) {
          group.m_scroll_group =
            ScrollGroup(ScrollDirection::VERTICAL, Size(90, 60));
        }
        box = transaction.append(
          panel, make_header("Box", make_translation(30, 10)), group);
        transaction.append(box, make_header("First"),
          make_rectangle_shape(20, 10));
        layer = transaction.append(box,
          make_header("Second", make_translation(40, 5)),
          make_rectangle_shape(20, 10));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      if(kind == Kind::GRID) {
        auto command = history.execute(std::make_unique<RepeatGridCommand>(
          std::vector{layer}, estimate_text_bounds));
        box = static_cast<const RepeatGridCommand&>(*command).get_grid();
      }
      auto component = make_component(history, panel);
      auto plain =
        add_instance(history, component, parts.m_artboard, 200, 200);
      auto copy = add_instance(history, component, parts.m_artboard, 200, 400);
      auto find_item = [&] (const NodeId& root, const NodeId& id) {
        return find_copy(
          document, root, get_master_node(document, panel, id));
      };
      if(offset != 0) {
        auto group = find_item(copy, box);
        edit(history, group, std::make_unique<TranslateCommand>(
          std::vector{group}, Point(offset, 0)));
      }
      auto item = find_item(copy, layer);
      edit(history, item, std::make_unique<TranslateCommand>(
        std::vector{item}, Point(0, 9)));
      auto require_places = [&] {
        auto require_place = [&] (const auto& root, double x, double y) {
          auto place = *get_world_bounds(document, find_item(root, layer));
          REQUIRE(place.m_x == doctest::Approx(x));
          REQUIRE(place.m_y == doctest::Approx(y));
          REQUIRE(place.m_width == doctest::Approx(20));
          REQUIRE(place.m_height == doctest::Approx(10));
        };
        require_place(plain, 270, 215);
        require_place(copy, 270 + offset, 424);
      };
      require_places();
      auto parent = document.get(box).m_parent;
      if(kind == Kind::GRID) {
        require_undoable(history, make_ungroup_grid_command(
          document, std::vector{box}, estimate_text_bounds));
      } else {
        require_undoable(history,
          std::make_unique<UngroupCommand>(std::vector{box}));
      }
      REQUIRE(document.get(layer).m_parent == parent);
      require_places();
      require_xd_form(document);
    };
    for(auto kind :
        {Kind::GROUP, Kind::MASK, Kind::SCROLL_GROUP, Kind::GRID}) {
      ungroup(kind, 0);
      ungroup(kind, 7);
    }
  }

  TEST_CASE("duplicated_background_in_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto menu = NodeId();
    auto background = NodeId();
    auto list = NodeId();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_padding = Padding(Margins(10, 10, 10, 10), true, true);
      menu = transaction.append(parts.m_artboard,
        make_header("Menu", make_translation(40, 240)), group);
      background = transaction.append(
        menu, make_header("Panel"), make_rectangle_shape(140, 80));
      list = transaction.append(menu,
        make_header("List", make_translation(10, 10)),
        make_rectangle_shape(120, 60));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, menu);
    auto copy = add_instance(history, component, parts.m_artboard, 300, 240);
    auto padded = add_instance(history, component, parts.m_artboard, 600, 240);
    edit(history, padded, std::make_unique<SetPaddingValueCommand>(
      std::vector{padded}, PaddingSide::ALL, 20, estimate_text_bounds));
    auto require_places = [&] (const Rect& main_place, const Rect& copy_place,
        const Rect& padded_place) {
      auto require_place = [&] (
          const NodeId& root, const Rect& place, double padding, double left) {
        auto find_layer = [&] (const NodeId& id) {
          return root == menu ? id : find_copy(
            document, root, get_master_node(document, menu, id));
        };
        REQUIRE(
          *get_world_bounds(document, find_layer(background)) == place);
        REQUIRE(*get_world_bounds(document, find_layer(list)) ==
          Rect(left, 250, 120, 60));
        REQUIRE(
          resolve_node(document, root).get_group()->m_padding->m_padding ==
            Margins(padding, padding, padding, padding));
      };
      require_place(menu, main_place, 10, 50);
      require_place(copy, copy_place, 10, 310);
      require_place(padded, padded_place, 20, 610);
    };
    require_places(Rect(40, 240, 140, 80), Rect(300, 240, 140, 80),
      Rect(590, 230, 160, 100));
    auto duplicate = history.execute(std::make_unique<DuplicateCommand>(
      std::vector{background}))->get_selection()->front();
    REQUIRE(
      *get_world_bounds(document, duplicate) == Rect(40, 240, 140, 80));
    REQUIRE(document.get(menu).m_children.front() == background);
    REQUIRE(document.get(copy).m_children.size() == 3);
    require_places(Rect(30, 230, 160, 100), Rect(290, 230, 160, 100),
      Rect(580, 220, 180, 120));
    REQUIRE(history.undo());
    require_places(Rect(40, 240, 140, 80), Rect(300, 240, 140, 80),
      Rect(590, 230, 160, 100));
    REQUIRE(history.redo());
    require_places(Rect(30, 230, 160, 100), Rect(290, 230, 160, 100),
      Rect(580, 220, 180, 120));
  }

  TEST_CASE("grouped_background_in_main_with_state") {
    auto document = Document();
    auto parts = build_parts(document);
    auto menu = NodeId();
    auto item = NodeId();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_padding = Padding(Margins(5, 1, 5, 1), true, true);
      menu = transaction.append(parts.m_artboard,
        make_header("Menu", make_translation(20, 100)), group);
      auto background = transaction.append(menu, make_header("Panel"), Group());
      transaction.append(
        background, make_header("Box"), make_rectangle_shape(128, 244));
      item = transaction.append(menu,
        make_header("Item", make_translation(1, 5)),
        make_rectangle_shape(126, 234));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, menu);
    auto copy = add_instance(history, component, parts.m_artboard, 400, 100);
    history.execute(std::make_unique<AddStateCommand>(
      component, "Open", StateKind::NEW));
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{menu}, StateId()));
    auto require_width = [&] (double width) {
      auto get_child = [&] (const NodeId& id) {
        return document.get_children(id).front();
      };
      for(auto& instance : {menu, copy}) {
        auto place = *get_world_bounds(document, instance);
        REQUIRE(*get_world_bounds(document, get_child(instance)) == place);
        REQUIRE(*get_world_bounds(
          document, get_child(get_child(instance))) == place);
        REQUIRE(place.m_width == doctest::Approx(width));
        REQUIRE(place.m_height == doctest::Approx(244));
      }
    };
    require_width(128);
    edit(history, item, make_bounds_command(
      document, item, Rect(1, 5, 156, 234), estimate_text_bounds));
    require_width(158);
    REQUIRE(history.undo());
    require_width(128);
    REQUIRE(history.redo());
    require_width(158);
  }

  TEST_CASE("margin_overrides") {
    auto document = Document();
    auto group = NodeId();
    auto a = NodeId();
    auto b = NodeId();
    auto c = NodeId();
    auto artboard = NodeId();
    {
      auto transaction = Transaction(document);
      auto frame = Artboard();
      frame.m_frame = Rect(0, 0, 400, 300);
      artboard = transaction.append(NodeId(), make_header("Artboard"), frame);
      group = transaction.append(artboard,
        make_header("List", make_translation(20, 20)), Group());
      a = transaction.append(group, make_header("A"),
        make_rectangle_shape(80, 20));
      b = transaction.append(group,
        make_header("B", make_translation(0, 30)),
        make_rectangle_shape(80, 20));
      c = transaction.append(group,
        make_header("C", make_translation(0, 60)),
        make_rectangle_shape(80, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{group}, Orientation::VERTICAL, estimate_text_bounds));
    auto component = make_component(history, group);
    auto instance = add_instance(history, component, artboard, 200, 20);
    auto copy_a = find_copy(
      document, instance, get_master_node(document, group, a));
    auto copy_b = find_copy(
      document, instance, get_master_node(document, group, b));
    auto copy_c = find_copy(
      document, instance, get_master_node(document, group, c));
    edit(history, copy_b, std::make_unique<SetStackSpacingCommand>(
      instance, copy_b, 25, estimate_text_bounds));
    REQUIRE(get_overridden(document, instance, copy_b) ==
      std::vector<std::string>{"contentStackMarginAfter"});
    REQUIRE(get_overridden(document, instance, copy_a).empty());
    REQUIRE(!document.get(copy_b).get_reference());
    REQUIRE(document.get(copy_a).get_reference());
    history.execute(std::make_unique<SetStackSpacingCommand>(
      std::vector{group}, 30, estimate_text_bounds));
    REQUIRE(get_item_margin(document, copy_a) == 30);
    REQUIRE(get_item_margin(document, copy_b) == 25);
    edit(history, copy_b, std::make_unique<ArrangeCommand>(
      std::vector{copy_b}, Arrangement::SEND_TO_BACK));
    REQUIRE(get_item_margin(document, copy_c) == 25);
    REQUIRE(!get_item_margin(document, copy_b));
    REQUIRE(get_overridden(document, instance, copy_c) ==
      std::vector<std::string>{"contentStackMarginAfter"});
    REQUIRE(get_overridden(document, instance, copy_b).empty());
  }

  TEST_CASE("nested_instance_margin_overrides") {
    auto document = Document();
    auto artboard = NodeId();
    auto chip = NodeId();
    auto list = NodeId();
    {
      auto transaction = Transaction(document);
      auto frame = Artboard();
      frame.m_frame = Rect(0, 0, 400, 300);
      artboard = transaction.append(NodeId(), make_header("Artboard"), frame);
      chip = transaction.append(artboard,
        make_header("Chip", make_translation(300, 200)), Group());
      transaction.append(chip, make_header("Body"),
        make_rectangle_shape(80, 20));
      list = transaction.append(artboard,
        make_header("List", make_translation(20, 20)), Group());
      transaction.append(list, make_header("A"),
        make_rectangle_shape(80, 20));
      transaction.append(list, make_header("C", make_translation(0, 60)),
        make_rectangle_shape(80, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto inner = make_component(history, chip);
    auto item = add_instance(history, inner, list, 0, 30);
    history.execute(std::make_unique<ArrangeCommand>(
      std::vector{item}, Arrangement::SEND_BACKWARD));
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{list}, Orientation::VERTICAL, estimate_text_bounds));
    auto outer = make_component(history, list);
    auto instance = add_instance(history, outer, artboard, 200, 20);
    auto copy = find_copy(
      document, instance, get_master_node(document, list, item));
    edit(history, copy, std::make_unique<SetStackSpacingCommand>(
      instance, copy, 25, estimate_text_bounds));
    REQUIRE(get_instance_role(document.get(copy)));
    REQUIRE(get_overridden(document, instance, copy) ==
      std::vector<std::string>{"contentStackMarginAfter"});
    REQUIRE(get_overridden(document, copy, copy) ==
      std::vector<std::string>{"contentStackMarginAfter"});
    auto other = add_instance(history, outer, artboard, 200, 150);
    auto other_copy = find_copy(
      document, other, get_master_node(document, list, item));
    for(auto is_overridden : {true, false}) {
      auto transaction = Transaction(document);
      REQUIRE(set_property_overridden(document, transaction, other_copy,
        "contentStackMarginAfter", is_overridden));
      transaction.commit();
      auto names = std::vector<std::string>();
      if(is_overridden) {
        names.push_back("contentStackMarginAfter");
      }
      REQUIRE(get_overridden(document, other, other_copy) == names);
      REQUIRE(get_overridden(document, other_copy, other_copy) == names);
    }
  }

  TEST_CASE("hidden_stack_in_main") {
    auto document = Document();
    auto artboard = NodeId();
    auto card = NodeId();
    auto controls = NodeId();
    auto button = NodeId();
    auto indicator = NodeId();
    {
      auto transaction = Transaction(document);
      auto frame = Artboard();
      frame.m_frame = Rect(0, 0, 400, 300);
      artboard = transaction.append(NodeId(), make_header("Artboard"), frame);
      card = transaction.append(artboard,
        make_header("Card", make_translation(20, 20)), Group());
      transaction.append(card, make_header("Background"),
        make_rectangle_shape(120, 26));
      controls = transaction.append(card,
        make_header("Controls", make_translation(89, 5)), Group());
      button = transaction.append(controls,
        make_header("Button", make_translation(9, 0)),
        make_rectangle_shape(16, 16));
      indicator = transaction.append(controls,
        make_header("Indicator", make_translation(0, 5)),
        make_rectangle_shape(5, 6));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{controls}, Orientation::HORIZONTAL, estimate_text_bounds));
    history.execute(std::make_unique<SetStackSpacingCommand>(
      controls, indicator, 4, estimate_text_bounds));
    REQUIRE(get_transform(document, button) == make_translation(9, 0));
    auto component = make_component(history, card);
    add_instance(history, component, artboard, 200, 20);
    history.execute(std::make_unique<DeleteCommand>(std::vector{card}));
    auto command = history.execute(
      std::make_unique<RestoreMainComponentCommand>(
        component, make_translation(500, 0)));
    auto main =
      static_cast<const RestoreMainComponentCommand&>(*command).get_main();
    auto find = [&] (const NodeId& parent, const std::string& name) {
      for(auto& child : document.get(parent).m_children) {
        if(resolve_node(document, child).m_header.m_name == name) {
          return child;
        }
      }
      return NodeId();
    };
    auto main_controls = find(main, "Controls");
    history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{main_controls}, false));
    REQUIRE(get_transform(document, find(main_controls, "Button")) ==
      make_translation(9, 0));
    REQUIRE(get_item_margin(document, find(main_controls, "Indicator")) == 4);
  }

  TEST_CASE("stack_item_with_margin_override") {
    auto document = Document();
    auto artboard = NodeId();
    auto card = NodeId();
    auto list = NodeId();
    {
      auto transaction = Transaction(document);
      auto frame = Artboard();
      frame.m_frame = Rect(0, 0, 400, 300);
      artboard = transaction.append(NodeId(), make_header("Artboard"), frame);
      card = transaction.append(artboard,
        make_header("Card", make_translation(20, 20)), Group());
      list = transaction.append(card, make_header("List"), Group());
      transaction.append(list, make_header("A"), make_rectangle_shape(20, 20));
      auto button = transaction.append(list,
        make_header("B", make_translation(30, 0)), Group());
      transaction.append(button, make_header("Wide"),
        make_rectangle_shape(30, 20));
      transaction.append(button, make_header("Icon"),
        make_rectangle_shape(20, 20));
      transaction.append(list, make_header("C", make_translation(70, 0)),
        make_rectangle_shape(20, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{list}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto component = make_component(history, card);
    auto instance = add_instance(history, component, artboard, 200, 20);
    history.execute(std::make_unique<DeleteCommand>(std::vector{card}));
    auto command = history.execute(
      std::make_unique<RestoreMainComponentCommand>(
        component, make_translation(500, 0)));
    auto main =
      static_cast<const RestoreMainComponentCommand&>(*command).get_main();
    auto find = [&] (const NodeId& parent, const std::string& name) {
      for(auto& child : document.get(parent).m_children) {
        if(resolve_node(document, child).m_header.m_name == name) {
          return child;
        }
      }
      return NodeId();
    };
    auto item = find(find(main, "List"), "C");
    auto copy = find(find(instance, "List"), "C");
    edit(history, copy, std::make_unique<SetStackSpacingCommand>(
      instance, copy, 10, estimate_text_bounds));
    copy = find(find(instance, "List"), "C");
    REQUIRE(!document.get(copy).get_reference());
    REQUIRE(get_transform(document, copy) == get_transform(document, item));
    auto wide = find(find(find(main, "List"), "B"), "Wide");
    history.execute(std::make_unique<DeleteCommand>(std::vector{wide}));
    REQUIRE(get_transform(document, item) == make_translation(60, 0));
    REQUIRE(get_transform(document, copy) == make_translation(60, 0));
  }

  TEST_CASE("stack_copy_with_extra_item") {
    auto document = Document();
    auto artboard = NodeId();
    auto card = NodeId();
    auto list = NodeId();
    {
      auto transaction = Transaction(document);
      auto frame = Artboard();
      frame.m_frame = Rect(0, 0, 400, 300);
      artboard = transaction.append(NodeId(), make_header("Artboard"), frame);
      card = transaction.append(artboard,
        make_header("Card", make_translation(20, 20)), Group());
      list = transaction.append(card, make_header("List"), Group());
      transaction.append(list, make_header("A"), make_rectangle_shape(20, 20));
      auto button = transaction.append(list,
        make_header("B", make_translation(30, 0)), Group());
      transaction.append(button, make_header("Wide"),
        make_rectangle_shape(30, 20));
      transaction.append(button, make_header("Icon"),
        make_rectangle_shape(20, 20));
      transaction.append(list, make_header("C", make_translation(70, 0)),
        make_rectangle_shape(20, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{list}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto component = make_component(history, card);
    auto instance = add_instance(history, component, artboard, 200, 20);
    history.execute(std::make_unique<DeleteCommand>(std::vector{card}));
    auto command = history.execute(
      std::make_unique<RestoreMainComponentCommand>(
        component, make_translation(500, 0)));
    auto main =
      static_cast<const RestoreMainComponentCommand&>(*command).get_main();
    auto find = [&] (const NodeId& parent, const std::string& name) {
      for(auto& child : document.get(parent).m_children) {
        if(resolve_node(document, child).m_header.m_name == name) {
          return child;
        }
      }
      return NodeId();
    };
    auto copy = find(find(instance, "List"), "C");
    edit(history, copy, std::make_unique<SetStackSpacingCommand>(
      instance, copy, 10, estimate_text_bounds));
    history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
      find(instance, "List"), make_header("Extra"),
      make_rectangle_shape(20, 20)));
    auto item = find(find(main, "List"), "C");
    copy = find(find(instance, "List"), "C");
    REQUIRE(!document.get(copy).get_reference());
    auto offset = get_transform(document, copy).m_tx -
      get_transform(document, item).m_tx;
    REQUIRE(offset != 0);
    auto wide = find(find(find(main, "List"), "B"), "Wide");
    history.execute(std::make_unique<DeleteCommand>(std::vector{wide}));
    REQUIRE(get_transform(document, item) == make_translation(60, 0));
    REQUIRE(get_transform(document, copy) ==
      make_translation(60 + offset, 0));
  }

  TEST_CASE("stack_items_removed_in_main") {
    auto document = Document();
    auto artboard = NodeId();
    auto card = NodeId();
    auto list = NodeId();
    auto offset = 0.0;
    SUBCASE("without_background") {}
    SUBCASE("with_background") {
      offset = 5;
    }
    {
      auto transaction = Transaction(document);
      auto frame = Artboard();
      frame.m_frame = Rect(0, 0, 400, 300);
      artboard = transaction.append(NodeId(), make_header("Artboard"), frame);
      card = transaction.append(artboard,
        make_header("Card", make_translation(20, 20)), Group());
      auto group = Group();
      group.m_stack = Stack(Orientation::VERTICAL);
      if(offset != 0) {
        group.m_stack->m_has_background = true;
        group.m_stack->m_padding = Margins(offset, offset, offset, offset);
      }
      list = transaction.append(card, make_header("List"), group);
      if(offset != 0) {
        transaction.append(
          list, make_header("Backdrop"), make_rectangle_shape(40, 102));
      }
      for(auto& place : {std::pair(72, 0), {47, 5}, {24, 3}, {0, 4}}) {
        auto item = transaction.append(list, make_header(
          "Item", make_translation(offset, offset + place.first)),
          make_rectangle_shape(30, 20));
        if(place.second != 0) {
          group.m_stack->m_spacing.emplace(item, place.second);
        }
      }
      auto payload = *document.get(list).get_group();
      payload.m_stack = group.m_stack;
      transaction.replace_payload(list, payload);
      transaction.append(card, make_header("Loose", make_translation(0, 120)),
        make_rectangle_shape(30, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto master = document.get_resources().m_components.at(component).m_master;
    auto instance = add_instance(history, component, artboard, 100, 20);
    auto changed = add_instance(history, component, artboard, 200, 20);
    auto recolored = document.get(
      document.get(changed).m_children.front()).m_children[1];
    edit(history, recolored, make_fill(recolored, make_color(0, 0, 255)));
    SUBCASE("original_main") {}
    SUBCASE("restored_main") {
      history.execute(
        std::make_unique<DeleteCommand>(std::vector{card}));
      history.execute(std::make_unique<RestoreMainComponentCommand>(
        component, make_translation(20, 150)));
      card = find_main_component(document, component);
      list = document.get(card).m_children.front();
    }
    auto get_items = [&] (const NodeId& root) {
      auto children =
        document.get(document.get(root).m_children.front()).m_children;
      if(offset != 0) {
        children.erase(children.begin());
      }
      std::ranges::reverse(children);
      return children;
    };
    using Margin = std::optional<double>;
    auto require_layout = [&] (const std::vector<double>& places,
        const std::vector<Margin>& margins) {
      for(auto& root : {card, master, instance, changed}) {
        auto actual_places = std::vector<double>();
        auto actual_margins = std::vector<Margin>();
        for(auto& item : get_items(root)) {
          actual_places.push_back(get_transform(document, item).m_ty - offset);
          actual_margins.push_back(get_item_margin(document, item));
        }
        REQUIRE(actual_places == places);
        REQUIRE(actual_margins == margins);
        if(offset != 0) {
          auto backdrop = document.get(
            document.get(root).m_children.front()).m_children.front();
          auto bounds = *get_local_bounds(document, backdrop);
          REQUIRE(bounds.m_height == places.back() + 20 + 2 * offset);
          REQUIRE(get_transform(document, backdrop).m_ty == 0);
        }
      }
    };
    auto places = std::vector<double>({0, 24, 47, 72});
    auto margins = std::vector<Margin>({4, 3, 5, std::nullopt});
    require_layout(places, margins);
    auto execute = [&] (std::unique_ptr<Command> command,
        const std::vector<double>& edited_places,
        const std::vector<Margin>& edited_margins) {
      edit(history, list, std::move(command));
      require_layout(edited_places, edited_margins);
      REQUIRE(history.undo());
      require_layout(places, margins);
      REQUIRE(history.redo());
      require_layout(edited_places, edited_margins);
    };
    auto items = get_items(card);
    auto remove = [&] (std::vector<NodeId> items) {
      return std::make_unique<DeleteCommand>(std::move(items));
    };
    SUBCASE("first_item") {
      execute(remove({items[0]}), {0, 23, 48}, {3, 5, std::nullopt});
    }
    SUBCASE("middle_item") {
      execute(remove({items[1]}), {0, 24, 49}, {4, 5, std::nullopt});
    }
    SUBCASE("last_item") {
      execute(remove({items[3]}), {0, 24, 47}, {4, 3, std::nullopt});
    }
    SUBCASE("all_but_last_item") {
      execute(remove({items[0], items[1], items[2]}), {0}, {std::nullopt});
    }
    SUBCASE("moved_out") {
      execute(std::make_unique<ReparentCommand>(
        std::vector{items[0]}, card, 1), {0, 23, 48}, {3, 5, std::nullopt});
    }
    SUBCASE("moved_in") {
      execute(std::make_unique<ReparentCommand>(
        std::vector{document.get(card).m_children.back()}, list,
        document.get(list).m_children.size()), {0, 24, 48, 71, 96},
        {4, 4, 3, 5, std::nullopt});
    }
    SUBCASE("removed_and_spaced") {
      auto commands = std::vector<std::unique_ptr<Command>>();
      commands.push_back(remove({items[1]}));
      commands.push_back(std::make_unique<SetStackSpacingCommand>(
        list, items[0], 30, estimate_text_bounds));
      execute(std::make_unique<CompositeCommand>("Edit", std::move(commands)),
        {0, 50, 75}, {30, 5, std::nullopt});
    }
  }

  TEST_CASE("group_laid_out_after_its_source_on_canvas") {
    auto document = Document();
    auto item = NodeId();
    auto marker = NodeId();
    auto surface = NodeId();
    auto backdrop = NodeId();
    {
      auto transaction = Transaction(document);
      auto stack = Group();
      stack.m_stack = Stack(Orientation::HORIZONTAL);
      stack.m_stack->m_has_background = true;
      stack.m_stack->m_padding = Margins(6, 6, 6, 6);
      auto body = transaction.append(NodeId(), make_header("Body"), stack);
      surface = transaction.append(
        body, make_header("Surface"), make_rectangle_shape(107, 40));
      transaction.append(body, make_header("Item", make_translation(6, 6)),
        make_rectangle_shape(60, 28));
      item = transaction.append(body,
        make_header("Item", make_translation(66, 6)),
        make_rectangle_shape(35, 28));
      auto holder =
        transaction.append(NodeId(), make_header("Holder"), Group());
      auto padded = Group();
      padded.m_padding = Padding();
      padded.m_padding->m_is_content_aware = true;
      padded.m_padding->m_has_background = true;
      auto panel = transaction.append(
        holder, make_header("Panel", make_translation(320, 20)), padded);
      backdrop = transaction.append(
        panel, make_header("Backdrop"), make_rectangle_shape(107, 40));
      transaction.append(panel, make_header("Body"), Reference(body));
      marker = transaction.append(
        panel, make_header("Marker"), make_rectangle_shape(10, 10));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto require_width = [&] (double width) {
      REQUIRE(get_local_bounds(document, surface)->m_width == width);
      REQUIRE(get_local_bounds(document, backdrop)->m_width == width);
    };
    require_width(107);
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{item, marker}));
    require_width(72);
    REQUIRE(history.undo());
    require_width(107);
  }

  TEST_CASE("instance_laid_out_after_its_source") {
    auto is_first = false;
    auto is_last = false;
    while(!is_first || !is_last) {
      auto document = Document();
      auto parts = build_panel(document);
      auto history = History(document);
      auto component = make_component(history, parts.m_panel);
      auto master =
        document.get_resources().m_components.at(component).m_master;
      auto instance =
        add_instance(history, component, parts.m_artboard, 300, 20);
      auto copy = find_copy(document, instance,
        get_master_node(document, parts.m_panel, parts.m_item));
      edit(history, copy, make_fill(copy, make_color(0, 0, 255)));
      (instance < document.get(master).m_children.back() ?
        is_first : is_last) = true;
      auto require_width = [&] (double width) {
        for(auto& root : {parts.m_panel, master, instance}) {
          auto backdrop = document.get(root).m_children.front();
          REQUIRE(get_local_bounds(document, backdrop)->m_width == width);
          auto surface = document.get(
            document.get(root).m_children.back()).m_children.front();
          REQUIRE(get_local_bounds(document, surface)->m_width == width);
        }
      };
      require_width(102);
      history.execute(
        std::make_unique<DuplicateCommand>(std::vector{parts.m_item}));
      require_width(137);
      REQUIRE(history.undo());
      require_width(102);
      REQUIRE(history.redo());
      require_width(137);
    }
  }

  TEST_CASE("stack_items_widened_by_their_source") {
    auto require_places = [&] (auto is_shared, auto second, auto third) {
      auto document = Document();
      auto card = NodeId();
      auto dot = NodeId();
      {
        auto transaction = Transaction(document);
        card = transaction.append(NodeId(), make_header("Card"), Group());
        dot = transaction.append(
          card, make_header("Dot"), make_rectangle_shape(40, 20));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      make_component(history, card);
      auto source = get_master_node(document, card, dot);
      auto items = std::vector<NodeId>();
      auto mark = NodeId();
      {
        auto transaction = Transaction(document);
        auto group = Group();
        group.m_stack = Stack(Orientation::HORIZONTAL);
        auto row = transaction.append(NodeId(), make_header("Row"), group);
        for(auto x : {100, 50, 0}) {
          items.push_back(transaction.append(
            row, make_header("Item", make_translation(x, 0)), Group()));
        }
        transaction.append(
          items[0], make_header("Own"), make_rectangle_shape(40, 20));
        if(is_shared) {
          transaction.append(items[1], make_header(""), Reference(source));
        } else {
          transaction.append(
            items[1], make_header("Own"), make_rectangle_shape(40, 20));
        }
        transaction.append(items[2], make_header(""), Reference(source));
        mark = transaction.append(
          items[2], make_header("Mark"), make_rectangle_shape(5, 5));
        group.m_stack->m_spacing = {{items[1], 10}, {items[2], 10}};
        transaction.replace_payload(row, group);
        transaction.commit();
      }
      auto changes = ChangeSet();
      {
        auto transaction = Transaction(document);
        transaction.replace_payload(source, make_rectangle_shape(50, 20));
        transaction.replace_payload(mark, make_rectangle_shape(6, 6));
        transaction.commit();
      }
      changes.m_modified.push_back(NodeChange(mark, ChangeMask::GEOMETRY));
      refresh_layouts(document, changes, LayoutOptions());
      REQUIRE(get_transform(document, items[2]).m_tx == 0);
      REQUIRE(get_transform(document, items[1]).m_tx == second);
      REQUIRE(get_transform(document, items[0]).m_tx == third);
    };
    require_places(false, 60, 110);
    require_places(true, 50, 100);
  }

  TEST_CASE("background_stretched_once_with_its_source") {
    auto group = Group();
    SUBCASE("padded") {
      group.m_padding = Padding(Margins(5, 10, 5, 10), true, true);
    }
    SUBCASE("stacked") {
      group.m_stack = Stack(Orientation::VERTICAL);
      group.m_stack->m_has_background = true;
      group.m_stack->m_padding = Margins(5, 10, 5, 10);
    }
    auto require_followed = [&] (const auto& transform, const auto& start) {
      auto is_first = false;
      auto is_last = false;
      while(!is_first || !is_last) {
        auto document = Document();
        auto card = NodeId();
        auto box = NodeId();
        {
          auto transaction = Transaction(document);
          card = transaction.append(NodeId(), make_header("Card"), Group());
          box = transaction.append(card, make_header("Box"), group);
          transaction.append(
            box, make_header("Backdrop"), make_rectangle_shape(60, 30));
          transaction.append(box, make_header("Dot", make_translation(10, 5)),
            make_rectangle_shape(40, 20));
          transaction.commit();
          document.clear_history();
        }
        auto history = History(document);
        auto component = make_component(history, card);
        auto source = get_master_node(document, card, box);
        history.execute(std::make_unique<AddStateCommand>(
          component, "Hover", StateKind::HOVER));
        auto& state =
          document.get_resources().m_components.at(component).m_states.front();
        auto copy = document.get(state.m_tree).m_children.front();
        {
          auto transaction = Transaction(document);
          transaction.remove(document.get(copy).m_children.front());
          auto backdrop = transaction.append(copy, make_header(""),
            Reference(document.get(source).m_children.front(), transform));
          transaction.move(backdrop, copy, 0);
          transaction.commit();
        }
        (copy < source ? is_first : is_last) = true;
        auto widen = [&] (auto amount, auto purpose) {
          auto changes = ChangeSet();
          auto transaction = Transaction(document, purpose);
          for(auto& id : {source, copy}) {
            auto dot = document.get(id).m_children.back();
            transaction.replace_payload(
              dot, make_rectangle_shape(40 + amount, 20));
            changes.m_modified.push_back(NodeChange(dot, ChangeMask::GEOMETRY));
          }
          if(purpose == TransactionPurpose::AMEND) {
            transaction.amend();
          } else {
            transaction.commit();
          }
          refresh_layouts(document, changes, LayoutOptions());
          REQUIRE(
            get_local_bounds(document, source) == Rect(0, 0, 60 + amount, 30));
          auto bounds = get_local_bounds(document, copy);
          REQUIRE(bounds);
          REQUIRE(bounds->m_x == doctest::Approx(start.m_x));
          REQUIRE(bounds->m_width == doctest::Approx(start.m_width + amount));
          REQUIRE(bounds->m_height == doctest::Approx(30));
        };
        widen(20, TransactionPurpose::ANY);
        widen(10, TransactionPurpose::AMEND);
      }
    };
    require_followed(std::nullopt, Rect(0, 0, 60, 30));
    require_followed(make_translation(-6, 0) * make_scale(1.5, 1),
      Rect(-6, 0, 90, 30));
  }

  TEST_CASE("layers_changed_in_stack_of_reference_with_own_layers") {
    auto document = Document();
    auto parts = build_panel(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_panel);
    auto master = document.get_resources().m_components.at(component).m_master;
    auto instance =
      add_instance(history, component, parts.m_artboard, 300, 20);
    auto list = find_copy(document, instance,
      get_master_node(document, parts.m_panel, parts.m_list));
    history.execute(
      std::make_unique<MakeEditableCommand>(std::vector{list}, "Edit"));
    edit(history, list, std::make_unique<InsertNodeCommand>("Rectangle", list,
      make_header("Own", make_translation(95, 0)),
      make_rectangle_shape(40, 28)));
    auto body = document.get(instance).m_children.back();
    refer_with_layers(document, body);
    refer_with_layers(document, list);
    auto get_width = [&] (const NodeId& id) {
      return get_local_bounds(
        document, document.get(id).m_children.front())->m_width;
    };
    auto width = get_width(body);
    REQUIRE(width > 102);
    REQUIRE(get_width(instance) == width);
    auto require_change = [&] (double change) {
      REQUIRE(get_width(parts.m_panel) == 102 + change);
      REQUIRE(get_width(document.get(instance).m_children.back()) ==
        width + change);
      REQUIRE(get_width(instance) == width + change);
    };
    auto require_edit = [&] (std::unique_ptr<Command> command, double change) {
      history.execute(std::move(command));
      require_change(change);
      REQUIRE(history.undo());
      require_change(0);
      REQUIRE(history.redo());
      require_change(change);
      REQUIRE(history.undo());
    };
    auto item = std::vector{parts.m_item};
    require_edit(std::make_unique<DuplicateCommand>(item), 35);
    require_edit(std::make_unique<DeleteCommand>(item), -35);
    auto bounds = *get_world_bounds(document, parts.m_item);
    auto target = Rect(bounds.m_x, bounds.m_y, 50, 28);
    require_edit(std::make_unique<TransformCommand>(item,
      make_rect_mapping(bounds, target), "Resize", TransformMode::RESIZE,
      ResizeRule::RESPONSIVE, estimate_text_bounds), 20);
    require_edit(std::make_unique<SetOpacityCommand>(item, 0.5), 0);
  }

  TEST_CASE("nested_instance_beside_resized_stack_item") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto tag = make_component(history, parts.m_group);
    auto card = NodeId();
    auto row = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(10, 100)), Group());
      row = transaction.append(
        card, make_header("Row", make_translation(5, 5)), Group());
      transaction.commit();
    }
    auto add_cell = [&] (double x) {
      auto transaction = Transaction(document);
      auto cell = transaction.append(
        row, make_header("Cell", make_translation(x, 0)), Group());
      transaction.append(cell, make_header("Body"),
        make_rectangle_shape(40, 30));
      transaction.append(cell, make_header("Edge", make_translation(40, 0)),
        make_rectangle_shape(20, 30));
      transaction.commit();
      return cell;
    };
    auto right = add_cell(200);
    auto label = add_instance(history, tag, row, 70, 0);
    auto left = add_cell(0);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{row}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto component = make_component(history, card);
    auto master = document.get_resources().m_components.at(component).m_master;
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{label}, Point(0, 6)));
    auto copy = add_instance(history, component, parts.m_artboard, 10, 200);
    auto other = add_instance(history, component, parts.m_artboard, 10, 250);
    auto refer_layers = [&] (const NodeId& id, auto& self) -> void {
      if(document.get(id).get_reference() ||
          get_instance_role(document.get(id))) {
        return;
      }
      auto children = document.get(id).m_children;
      if(children.empty()) {
        refer(document, id);
        return;
      }
      for(auto& child : children) {
        self(child, self);
      }
      refer_with_layers(document, id);
    };
    for(auto& root : {card, copy, other}) {
      refer_layers(document.get(root).m_children.front(), refer_layers);
    }
    {
      auto offset = document.get(other).m_children.front();
      auto transaction = Transaction(document);
      auto reference = *document.get(offset).get_reference();
      reference.m_transform = make_translation(12, 9);
      transaction.replace_payload(offset, reference);
      transaction.commit();
    }
    auto require_places = [&] (double middle, double last) {
      for(auto& root : {card, master, copy, other}) {
        auto& items =
          document.get(document.get(root).m_children.front()).m_children;
        REQUIRE(get_transform(document, items[2]) == Matrix());
        REQUIRE(
          get_transform(document, items[1]) == make_translation(middle, 6));
        REQUIRE(get_transform(document, items[0]) == make_translation(last, 0));
      }
    };
    auto require_edit = [&] (std::unique_ptr<Command> command, double change,
        const NodeId& cell) {
      auto middle = 70 + (cell == left ? change : 0);
      REQUIRE(document.get(row).get_reference());
      require_places(70, 200);
      history.execute(std::move(command));
      REQUIRE(get_local_bounds(document, cell)->m_width == 60 + change);
      require_places(middle, middle + 130);
      REQUIRE(history.undo());
      require_places(70, 200);
      REQUIRE(history.redo());
      require_places(middle, middle + 130);
      REQUIRE(history.undo());
    };
    for(auto& cell : {left, right}) {
      auto edge = std::vector{document.get(cell).m_children.back()};
      auto bounds = *get_world_bounds(document, edge.front());
      auto make_resize = [&] (double width) {
        return std::make_unique<TransformCommand>(edge,
          make_rect_mapping(
            bounds, Rect(bounds.m_x, bounds.m_y, width, bounds.m_height)),
          "Resize", TransformMode::RESIZE, ResizeRule::RESPONSIVE,
          estimate_text_bounds);
      };
      require_edit(std::make_unique<DeleteCommand>(edge), -20, cell);
      require_edit(make_resize(35), 15, cell);
      require_edit(make_resize(5), -15, cell);
      require_edit(std::make_unique<InsertNodeCommand>("Rectangle", cell,
        make_header("Added", make_translation(60, 0)),
        make_rectangle_shape(15, 30)), 15, cell);
    }
  }

  TEST_CASE("stack_item_removed_from_nested_instance") {
    auto document = Document();
    auto artboard = NodeId();
    auto row = NodeId();
    auto table = NodeId();
    {
      auto transaction = Transaction(document);
      auto frame = Artboard();
      frame.m_frame = Rect(0, 0, 600, 300);
      artboard = transaction.append(NodeId(), make_header("Artboard"), frame);
      auto stack = Group();
      stack.m_stack = Stack(Orientation::HORIZONTAL);
      row = transaction.append(artboard, make_header("Row"), stack);
      for(auto x : {90, 40, 0}) {
        auto item = transaction.append(row,
          make_header("Item", make_translation(x, 0)),
          make_rectangle_shape(x == 40 ? 50 : 40, 20));
        if(x != 90) {
          stack.m_stack->m_spacing.emplace(item, 0);
        }
      }
      transaction.replace_payload(row, stack);
      table = transaction.append(
        artboard, make_header("Table", make_translation(0, 50)), Group());
      transaction.append(
        table, make_header("Rule"), make_rectangle_shape(130, 1));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto inner = make_component(history, row);
    add_instance(history, inner, table, 0, 10);
    auto outer = make_component(history, table);
    auto master = document.get_resources().m_components.at(outer).m_master;
    auto copy = add_instance(history, outer, artboard, 300, 50);
    auto get_places = [&] (const NodeId& root) {
      auto places = std::vector<double>();
      for(auto& item :
          document.get(document.get(root).m_children.back()).m_children) {
        places.push_back(get_transform(document, item).m_tx);
      }
      return places;
    };
    auto require_places = [&] (const std::vector<double>& places) {
      for(auto& root : {table, master, copy}) {
        REQUIRE(get_places(root) == places);
      }
    };
    require_places({90, 40, 0});
    auto first =
      document.get(document.get(table).m_children.back()).m_children.back();
    edit(history, first, std::make_unique<DeleteCommand>(std::vector{first}));
    require_places({50, 0});
    REQUIRE(history.undo());
    require_places({90, 40, 0});
    REQUIRE(history.redo());
    require_places({50, 0});
  }

  TEST_CASE("stack_margins_of_changed_copy") {
    auto document = Document();
    auto artboard = NodeId();
    auto card = NodeId();
    auto list = NodeId();
    auto items = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      auto frame = Artboard();
      frame.m_frame = Rect(0, 0, 400, 300);
      artboard = transaction.append(NodeId(), make_header("Artboard"), frame);
      card = transaction.append(artboard,
        make_header("Card", make_translation(20, 20)), Group());
      list = transaction.append(card, make_header("List"), Group());
      for(auto y : {99, 72, 47, 24, 0}) {
        items.push_back(transaction.append(list,
          make_header("Item", make_translation(0, y)),
          make_rectangle_shape(30, 20)));
      }
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{list}, Orientation::VERTICAL, estimate_text_bounds));
    auto component = make_component(history, card);
    auto instance = add_instance(history, component, artboard, 200, 20);
    auto find = [&] (const NodeId& id) {
      return find_copy(
        document, instance, get_master_node(document, card, id));
    };
    auto get_margins = [&] {
      auto margins = std::vector<std::optional<double>>();
      auto& children =
        document.get(document.get(instance).m_children.front()).m_children;
      for(auto i = children.rbegin(); i != children.rend(); ++i) {
        margins.push_back(get_item_margin(document, *i));
      }
      return margins;
    };
    SUBCASE("deleted_item") {
      auto dropped = find(items[3]);
      edit(history, dropped,
        std::make_unique<DeleteCommand>(std::vector{dropped}));
      REQUIRE(get_margins() ==
        std::vector<std::optional<double>>({4, 5, 7, std::nullopt}));
      history.execute(std::make_unique<SetStackSpacingCommand>(
        list, items[1], 40, estimate_text_bounds));
      REQUIRE(get_margins() ==
        std::vector<std::optional<double>>({4, 5, 40, std::nullopt}));
      REQUIRE(get_transform(document, find(items[2])).m_ty == 24);
      REQUIRE(get_transform(document, find(items[1])).m_ty == 49);
      REQUIRE(get_transform(document, find(items[0])).m_ty == 109);
    }
    SUBCASE("duplicated_item") {
      edit(history, find(items[4]),
        make_fill(find(items[4]), make_color(0, 0, 255)));
      auto stack = document.get(find(items[4])).m_parent;
      edit(history, stack, std::make_unique<SetStackSpacingCommand>(
        stack, find(items[4]), 6, estimate_text_bounds));
      history.execute(std::make_unique<DuplicateCommand>(
        std::vector{items[1]}));
      auto& sources = document.get(list).m_children;
      auto& copies = document.get(find(items[1])).m_parent;
      REQUIRE(document.get(copies).m_children.size() == sources.size());
      REQUIRE(get_margins() ==
        std::vector<std::optional<double>>({6, 3, 5, 7, 7, std::nullopt}));
      REQUIRE(get_transform(document, find(items[0])).m_ty == 128);
    }
    SUBCASE("own_margin") {
      auto stack = document.get(find(items[2])).m_parent;
      edit(history, stack, std::make_unique<SetStackSpacingCommand>(
        stack, find(items[2]), 15, estimate_text_bounds));
      auto margins =
        std::vector<std::optional<double>>({4, 3, 15, 7, std::nullopt});
      REQUIRE(get_margins() == margins);
      history.execute(std::make_unique<SetStackCommand>(
        std::vector{list}, std::nullopt, estimate_text_bounds));
      REQUIRE(get_margins() == margins);
      REQUIRE(get_item_margin(document,
        get_master_node(document, card, items[2])) == 5);
      history.execute(std::make_unique<SetStackCommand>(
        std::vector{list}, Orientation::VERTICAL, estimate_text_bounds));
      REQUIRE(get_margins() == margins);
      REQUIRE(!document.get(find(items[2])).m_header.m_stack_margin);
      REQUIRE(get_transform(document, find(items[1])).m_ty == 82);
      history.execute(std::make_unique<GroupCommand>(
        std::vector{items[3], items[4]}));
      REQUIRE(get_margins() ==
        std::vector<std::optional<double>>({3, 15, 7, std::nullopt}));
      history.execute(std::make_unique<UngroupCommand>(
        std::vector{document.get(items[3]).m_parent}));
      REQUIRE(get_margins() == margins);
      REQUIRE(get_transform(document, find(items[0])).m_ty == 109);
      history.execute(std::make_unique<ArrangeCommand>(
        std::vector{items[2]}, Arrangement::BRING_TO_FRONT));
      REQUIRE(get_margins() ==
        std::vector<std::optional<double>>({15, 4, 3, 7, std::nullopt}));
    }
    SUBCASE("changed_item") {
      edit(history, find(items[2]),
        make_fill(find(items[2]), make_color(0, 0, 255)));
      history.execute(std::make_unique<SetStackSpacingCommand>(
        list, items[2], 40, estimate_text_bounds));
      REQUIRE(get_margins() ==
        std::vector<std::optional<double>>({4, 3, 40, 7, std::nullopt}));
    }
  }

  TEST_CASE("editable_stack") {
    auto document = Document();
    auto artboard = NodeId();
    auto card = NodeId();
    auto list = NodeId();
    auto items = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      auto frame = Artboard();
      frame.m_frame = Rect(0, 0, 400, 300);
      artboard = transaction.append(NodeId(), make_header("Artboard"), frame);
      card = transaction.append(
        artboard, make_header("Card", make_translation(20, 20)), Group());
      list = transaction.append(card, make_header("List"), Group());
      for(auto y : {0, 30, 60}) {
        items.push_back(transaction.append(list,
          make_header("Item", make_translation(0, y)),
          make_rectangle_shape(80, 20)));
      }
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{list}, Orientation::VERTICAL, estimate_text_bounds));
    history.execute(std::make_unique<SetStackSpacingCommand>(
      list, items[0], 25, estimate_text_bounds));
    auto component = make_component(history, card);
    auto instance = add_instance(history, component, artboard, 200, 20);
    auto copies = std::vector<NodeId>();
    auto expected = std::vector<Rect>();
    for(auto& item : items) {
      copies.push_back(find_copy(
        document, instance, get_master_node(document, card, item)));
      expected.push_back(*get_world_bounds(document, copies.back()));
    }
    auto list_copy = document.get(instance).m_children[0];
    edit(history, copies[0],
      std::make_unique<SetOpacityCommand>(std::vector{copies[0]}, 0.5));
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{list_copy}, "Edit"));
    for(auto i = std::size_t(0); i != copies.size(); ++i) {
      REQUIRE(*get_world_bounds(document, copies[i]) == expected[i]);
    }
    REQUIRE(get_item_margin(document, copies[0]) == 25);
    REQUIRE(get_item_margin(document, copies[1]) == 10);
  }

  TEST_CASE("edits_keeping_layout") {
    auto document = Document();
    auto artboard = NodeId();
    auto card = NodeId();
    {
      auto transaction = Transaction(document);
      auto frame = Artboard();
      frame.m_frame = Rect(0, 0, 400, 300);
      artboard = transaction.append(NodeId(), make_header("Artboard"), frame);
      auto padded = Group();
      padded.m_padding = Padding(Margins(10, 10, 10, 10));
      padded.m_padding->m_has_background = true;
      card = transaction.append(
        artboard, make_header("Card", make_translation(20, 20)), padded);
      transaction.append(
        card, make_header("Background"), make_rectangle_shape(100, 80));
      auto row = transaction.append(
        card, make_header("Row", make_translation(10, 10)), Group());
      auto cell = transaction.append(row, make_header("Cell"), Group());
      transaction.append(
        cell, make_header("Left"), make_rectangle_shape(20, 20));
      transaction.append(row, make_header("Right", make_translation(30, 0)),
        make_rectangle_shape(20, 20));
      transaction.append(card, make_header("Item", make_translation(10, 50)),
        make_rectangle_shape(80, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto instance = add_instance(history, component, artboard, 200, 20);
    auto background = document.get(instance).m_children[0];
    auto row = document.get(instance).m_children[1];
    auto item = document.get(instance).m_children[2];
    auto widen = [&] (const NodeId& background) {
      edit(history, background, std::make_unique<SetOpacityCommand>(
        std::vector{background}, 0.5));
      auto transaction = Transaction(document);
      auto shape = *document.get(background).get_shape();
      std::get<RectangleShape>(shape.m_geometry).m_bounds =
        Rect(0, 0, 110, 90);
      transaction.replace_payload(background, std::move(shape));
      transaction.commit();
      return *get_world_bounds(document, background);
    };
    auto expected = widen(background);
    REQUIRE(expected.m_width == 110);
    edit(history, background, std::make_unique<SetLockCommand>(
      std::vector{background}, true));
    REQUIRE(*get_world_bounds(document, background) == expected);
    edit(history, row,
      std::make_unique<SetOpacityCommand>(std::vector{row}, 0.5));
    REQUIRE(!document.get(row).get_reference());
    REQUIRE(*get_world_bounds(document, background) == expected);
    auto cell = document.get(row).m_children[0];
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{cell}, "Edit"));
    REQUIRE(!document.get(cell).get_reference());
    REQUIRE(*get_world_bounds(document, background) == expected);
    edit(history, item, std::make_unique<TranslateCommand>(
      std::vector{item}, Point(0, 30)));
    REQUIRE(*get_world_bounds(document, background) != expected);
    auto outer = std::vector{add_instance(
      history, component, artboard, 20, 150)};
    auto group = std::make_unique<GroupCommand>(outer);
    auto& command = *group;
    history.execute(std::move(group));
    auto outer_main = command.get_group();
    auto nested = document.get(add_instance(history,
      make_component(history, outer_main), artboard, 200, 150)).
        m_children[0];
    background = document.get(nested).m_children[0];
    expected = widen(background);
    edit(history, nested,
      std::make_unique<SetOpacityCommand>(std::vector{nested}, 0.5));
    REQUIRE(*get_world_bounds(document, background) == expected);
    background = document.get(outer.front()).m_children[0];
    expected = *get_world_bounds(document, background);
    auto transform = get_transform(document, background);
    edit(history, background, std::make_unique<TranslateCommand>(
      std::vector{background}, Point(7, 3)));
    REQUIRE(get_transform(document, background) == transform);
    REQUIRE(history.undo());
    edit(history, background, std::make_unique<TransformCommand>(
      std::vector{background}, make_rotation(0.4, expected.get_center()),
      "Rotate", TransformMode::ROTATE));
    REQUIRE(get_transform(document, background) == transform);
  }

  TEST_CASE("edits_keeping_stack") {
    auto document = Document();
    auto artboard = NodeId();
    auto card = NodeId();
    auto list = NodeId();
    auto background = NodeId();
    auto row = NodeId();
    auto left = NodeId();
    auto right = NodeId();
    auto label = NodeId();
    auto item = NodeId();
    {
      auto transaction = Transaction(document);
      auto frame = Artboard();
      frame.m_frame = Rect(0, 0, 400, 300);
      artboard = transaction.append(NodeId(), make_header("Artboard"), frame);
      card = transaction.append(
        artboard, make_header("Card", make_translation(20, 20)), Group());
      list = transaction.append(card, make_header("List"), Group());
      auto stack = Group();
      stack.m_stack = Stack(Orientation::HORIZONTAL);
      row = transaction.append(list, make_header("Row"), stack);
      right = transaction.append(row,
        make_header("Right", make_translation(40, 0)),
        make_rectangle_shape(20, 20));
      auto cell = transaction.append(row, make_header("Cell"), Group());
      left = transaction.append(
        cell, make_header("Left"), make_rectangle_shape(20, 20));
      auto text = make_text(u"A");
      text.m_frame = AreaFrame(Size(10, 10));
      label = transaction.append(
        cell, make_header("Label", make_translation(2, 14)), text);
      stack.m_stack->m_spacing.emplace(cell, 15);
      transaction.replace_payload(row, stack);
      item = transaction.append(list, make_header("Item",
        make_translation(0, 30)), make_rectangle_shape(80, 20));
      transaction.append(list, make_header("Last",
        make_translation(0, 75)), make_rectangle_shape(80, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{list}, Orientation::VERTICAL, estimate_text_bounds));
    {
      auto transaction = Transaction(document);
      auto group = *document.get(list).get_group();
      group.m_stack->m_padding = Margins(10, 10, 10, 10);
      group.m_stack->m_has_background = true;
      transaction.replace_payload(list, std::move(group));
      background = transaction.insert(list, 0,
        make_header("Background", make_translation(-10, -10)),
        make_rectangle_shape(110, 130));
      transaction.commit();
    }
    auto component = make_component(history, card);
    auto instance = add_instance(history, component, artboard, 200, 20);
    auto find = [&] (const NodeId& id) {
      return find_copy(
        document, instance, get_master_node(document, card, id));
    };
    auto list_copy = find(list);
    edit(history, list_copy,
      std::make_unique<SetOpacityCommand>(std::vector{list_copy}, 0.5));
    auto background_copy = find(background);
    auto row_copy = find(row);
    auto item_copy = find(item);
    edit(history, background_copy, std::make_unique<SetOpacityCommand>(
      std::vector{background_copy}, 0.5));
    {
      auto transaction = Transaction(document);
      auto shape = *document.get(background_copy).get_shape();
      std::get<RectangleShape>(shape.m_geometry).m_bounds =
        Rect(0, 0, 120, 140);
      transaction.replace_payload(background_copy, std::move(shape));
      transaction.commit();
    }
    auto expected = *get_world_bounds(document, background_copy);
    REQUIRE(expected.m_height == 140);
    auto left_copy = find(left);
    edit(history, left_copy, std::make_unique<SetOpacityCommand>(
      std::vector{left_copy}, 0.5));
    REQUIRE(document.get(row_copy).get_reference());
    REQUIRE(*get_world_bounds(document, background_copy) == expected);
    auto right_copy = find(right);
    auto right_transform = make_translation(40, 0);
    REQUIRE(get_transform(document, right_copy) == right_transform);
    {
      auto transaction = Transaction(document);
      auto master = get_master_node(document, card, list);
      auto group = *document.get(master).get_group();
      group.m_stack->m_spacing[get_master_node(document, card, row)] = 4;
      transaction.replace_payload(master, std::move(group));
      group = *document.get(list_copy).get_group();
      group.m_stack->m_spacing.erase(row_copy);
      transaction.replace_payload(list_copy, std::move(group));
      transaction.commit();
    }
    auto item_bounds = *get_world_bounds(document, item_copy);
    auto label_copy = find(label);
    auto color = TextStyleEdit();
    color.m_color = Color(1, 0, 0, 1);
    edit(history, label_copy, std::make_unique<SetTextStyleCommand>(
      std::vector{label_copy}, color));
    REQUIRE(*get_world_bounds(document, item_copy) == item_bounds);
    REQUIRE(history.undo());
    edit(history, row_copy,
      std::make_unique<SetOpacityCommand>(std::vector{row_copy}, 0.5));
    REQUIRE(!document.get(row_copy).get_reference());
    REQUIRE(*get_world_bounds(document, background_copy) == expected);
    REQUIRE(get_transform(document, right_copy) == right_transform);
    REQUIRE(history.undo());
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{row_copy}, "Edit"));
    REQUIRE(!document.get(row_copy).get_reference());
    REQUIRE(*get_world_bounds(document, background_copy) == expected);
    REQUIRE(get_transform(document, right_copy) == right_transform);
    edit(history, item_copy,
      std::make_unique<SetOpacityCommand>(std::vector{item_copy}, 0.5));
    REQUIRE(*get_world_bounds(document, background_copy) == expected);
    edit(history, item_copy,
      std::make_unique<DeleteCommand>(std::vector{item_copy}));
    REQUIRE(*get_world_bounds(document, background_copy) != expected);
  }

  TEST_CASE("sizes") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
      parts.m_group, make_header("Dot", make_translation(100, 100)),
      make_rectangle_shape(50, 50)));
    REQUIRE(document.get_resources().m_components.at(component).m_size ==
      Size(150, 150));
    REQUIRE(get_role(document, parts.m_group).m_size == Size(150, 150));
    REQUIRE(get_role(document, instance).m_size == Size(150, 150));
  }

  TEST_CASE("instance_names") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto command = history.execute(std::make_unique<MakeComponentCommand>(
      std::vector{parts.m_rectangle, parts.m_label}));
    auto component =
      static_cast<const MakeComponentCommand&>(*command).get_component();
    auto first = add_instance(history, component, parts.m_artboard, 200, 20);
    REQUIRE(document.get(first).m_header.m_name ==
      "Component 1 \xE2\x80\x93 2");
    auto duplicate =
      history.execute(std::make_unique<DuplicateCommand>(std::vector{first}));
    REQUIRE(document.get(duplicate->get_selection()->front()).m_header.
      m_name == "Component 1 \xE2\x80\x93 3");
  }

  TEST_CASE("copied_artboard_names") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto command = history.execute(std::make_unique<MakeComponentCommand>(
      std::vector{parts.m_rectangle, parts.m_label}));
    auto component =
      static_cast<const MakeComponentCommand&>(*command).get_component();
    add_instance(history, component, parts.m_artboard, 200, 20);
    auto duplicate = history.execute(
      std::make_unique<DuplicateCommand>(std::vector{parts.m_artboard}));
    auto copy = duplicate->get_selection()->front();
    auto names = std::vector<std::string>();
    for(auto& instance : find_instances(document, component)) {
      if(find_artboard(document, instance) == copy) {
        names.push_back(document.get(instance).m_header.m_name);
      }
    }
    std::ranges::sort(names);
    REQUIRE(names == std::vector<std::string>({"Component 1 \xE2\x80\x93 3",
      "Component 1 \xE2\x80\x93 4"}));
  }

  TEST_CASE("auto_named_group") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    {
      auto transaction = Transaction(document);
      auto header = document.get(parts.m_group).m_header;
      header.m_name = "Group 2";
      header.m_has_custom_name = false;
      transaction.replace_header(std::move(header));
      transaction.commit();
    }
    auto component = make_component(history, parts.m_group);
    auto& main = document.get(parts.m_group);
    REQUIRE(main.m_header.m_name == "Component 1 \xE2\x80\x93 1");
    auto& made = document.get_resources().m_components.at(component);
    REQUIRE(made.m_name == "Component 1");
    REQUIRE(document.get(made.m_master).m_header.m_name == "Component 1");
    auto duplicate = history.execute(
      std::make_unique<DuplicateCommand>(std::vector{parts.m_group}));
    auto copy = duplicate->get_selection()->front();
    REQUIRE(document.get(copy).m_header.m_name ==
      "Component 1 \xE2\x80\x93 2");
    duplicate =
      history.execute(std::make_unique<DuplicateCommand>(std::vector{copy}));
    REQUIRE(document.get(duplicate->get_selection()->front()).m_header.
      m_name == "Component 1 \xE2\x80\x93 3");
  }

  TEST_CASE("custom_named_group") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    REQUIRE(document.get_resources().m_components.at(component).m_name ==
      "Button");
    auto duplicate = history.execute(
      std::make_unique<DuplicateCommand>(std::vector{parts.m_group}));
    auto& copy = document.get(duplicate->get_selection()->front());
    REQUIRE(copy.m_header.m_name == "Button");
    REQUIRE(copy.m_header.m_has_custom_name);
    REQUIRE(get_role(document, copy.get_id()).m_is_name_inherited);
  }

  TEST_CASE("stack_item") {
    auto document = Document();
    auto artboard = NodeId();
    auto stack = NodeId();
    auto items = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      auto board = Artboard();
      board.m_frame = Rect(0, 0, 400, 300);
      artboard = transaction.append(NodeId(), make_header("Artboard"), board);
      stack = transaction.append(artboard, make_header("Group 1"), Group());
      for(auto i = 0; i != 3; ++i) {
        items.push_back(transaction.append(stack, make_header(
          "Rectangle " + std::to_string(i + 1), make_translation(0, i * 92)),
          make_rectangle_shape(50, 30)));
      }
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{stack}, Orientation::VERTICAL, estimate_text_bounds));
    auto command = history.execute(std::make_unique<MakeComponentCommand>(
      std::vector{items[1]}));
    auto& made = static_cast<const MakeComponentCommand&>(*command);
    auto& spacing = document.get(stack).get_group()->m_stack->m_spacing;
    REQUIRE(spacing.size() == 2);
    REQUIRE(spacing.at(made.get_main()) == 62);
    REQUIRE(spacing.at(items[0]) == 62);
    REQUIRE(!spacing.contains(items[2]));
  }

  TEST_CASE("add_state_nested_overrides") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      transaction.append(icon, make_header("Dot"), make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto nested_component = make_component(history, icon);
    auto component = make_component(history, parts.m_group);
    auto nested = add_instance(history, nested_component, parts.m_group, 2, 2);
    auto dot = document.get(nested).m_children.front();
    edit(history, dot, make_fill(dot, make_color(0, 255, 0)));
    history.execute(std::make_unique<AddStateCommand>(
      component, "State 2", StateKind::NEW));
    auto& state = document.get_resources().m_components.at(component).
      m_states.back();
    REQUIRE(state.m_overrides.m_properties.empty());
    auto copy = document.get(state.m_tree).m_children.back();
    REQUIRE(get_role(document, copy).m_overrides.m_properties.empty());
    auto copied_dot = document.get(copy).m_children.front();
    REQUIRE(get_fill(document, copied_dot) == make_color(0, 255, 0));
    auto master =
      document.get_resources().m_components.at(component).m_master;
    nested = document.get(master).m_children.back();
    dot = document.get(nested).m_children.front();
    edit(history, dot, make_fill(dot, make_color(0, 0, 255)));
    REQUIRE(get_fill(document, copied_dot) == make_color(0, 0, 255));
    history.execute(std::make_unique<SetFillCommand>(
      std::vector{dot, copied_dot}, Fill(SolidFill(make_color(7, 7, 7)))));
    REQUIRE(get_fill(document, copied_dot) == make_color(7, 7, 7));
    REQUIRE(get_overridden(document, nested, dot) ==
      std::vector<std::string>{"fill"});
    REQUIRE(get_role(document, copy).m_overrides.m_properties.empty());
    REQUIRE(document.get_resources().m_components.at(component).
      m_states.back().m_overrides.m_properties.empty());
    history.execute(make_fill(copied_dot, make_color(8, 8, 8)));
    REQUIRE(get_overridden(document, copy, copied_dot) ==
      std::vector<std::string>{"fill"});
    REQUIRE(history.undo());
    dot = document.get(icon).m_children.front();
    edit(history, dot, make_fill(dot, make_color(9, 9, 9)));
    REQUIRE(get_fill(document, copied_dot) == make_color(7, 7, 7));
    auto shown = document.get(document.get(parts.m_group).m_children.back()).
      m_children.front();
    edit(history, shown, make_fill(shown, make_color(5, 5, 5)));
    REQUIRE(get_fill(document, copied_dot) == make_color(5, 5, 5));
    REQUIRE(document.get_resources().m_components.at(component).m_states.
      back().m_overrides.m_properties.at(copied_dot) ==
        std::vector<std::string>{"fill"});
    dot = document.get(nested).m_children.front();
    edit(history, dot, make_fill(dot, make_color(4, 4, 4)));
    REQUIRE(get_fill(document, dot) == make_color(4, 4, 4));
    REQUIRE(get_fill(document, copied_dot) == make_color(5, 5, 5));
  }

  TEST_CASE("nested_layer_of_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      auto glyphs = transaction.append(icon, make_header("Glyphs"), Group());
      transaction.append(
        glyphs, make_header("Dot"), make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto history = History(document);
    auto nested_component = make_component(history, icon);
    auto component = make_component(history, parts.m_group);
    auto instance =
      add_instance(history, component, parts.m_artboard, 200, 100);
    auto nested = add_instance(history, nested_component, parts.m_group, 2, 2);
    auto glyphs = document.get(nested).m_children.front();
    history.execute(std::make_unique<MaterializeCommand>(glyphs));
    auto dot = document.get(glyphs).m_children.front();
    edit(history, dot, make_fill(dot, make_color(0, 255, 0)));
    auto copy = document.get(instance).m_children.back();
    auto get_layer = [&] (const NodeId& id) {
      auto resolution = resolve_reference(document.get_nodes(), id);
      return document.get(resolution ? resolution->m_child_source : id).
        m_children.front();
    };
    REQUIRE(get_fill(document, get_layer(get_layer(copy))) ==
      make_color(0, 255, 0));
    auto source = document.get(document.get(icon).m_children.front()).
      m_children.front();
    REQUIRE(get_fill(document, source) == make_color(255, 0, 0));
  }

  TEST_CASE("xd_form") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      auto glyphs = transaction.append(icon, make_header("Glyphs"), Group());
      transaction.append(
        glyphs, make_header("Dot"), make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, icon);
    require_xd_form(document);
    auto outer = make_component(history, parts.m_group);
    auto instance = add_instance(history, outer, parts.m_artboard, 200, 0);
    auto nested = add_instance(history, inner, parts.m_group, 2, 2);
    require_xd_form(document);
    auto second = add_instance(history, outer, parts.m_artboard, 200, 100);
    require_xd_form(document);
    auto copy = document.get(second).m_children.back();
    REQUIRE(get_instance_role(document.get(copy)));
    auto glyphs = document.get(copy).m_children.front();
    edit(history, glyphs, std::make_unique<SetOpacityCommand>(
      std::vector{glyphs}, 0.5));
    auto dot = document.get(glyphs).m_children.front();
    edit(history, dot, make_fill(dot, make_color(0, 255, 0)));
    require_xd_form(document);
    auto master_dot = document.get(document.get(icon).m_children.front()).
      m_children.front();
    edit(history, master_dot, make_fill(master_dot, make_color(0, 0, 255)));
    require_xd_form(document);
    REQUIRE(get_fill(document, dot) == make_color(0, 255, 0));
    history.execute(std::make_unique<AddStateCommand>(
      outer, "State 2", StateKind::NEW));
    require_xd_form(document);
    auto state = document.get_resources().m_components.at(outer).
      m_states.front().m_id;
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{instance, second}, state));
    require_xd_form(document);
    REQUIRE(get_fill(document, dot) == make_color(0, 255, 0));
    history.execute(std::make_unique<AddStateCommand>(
      inner, "State 3", StateKind::NEW));
    require_xd_form(document);
    auto inner_state = document.get_resources().m_components.at(inner).
      m_states.front().m_id;
    copy = document.get(instance).m_children.back();
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{copy}, inner_state));
    require_xd_form(document);
    auto shape = NodeId();
    {
      auto transaction = Transaction(document);
      shape = transaction.append(
        icon, make_header("Added"), make_rectangle_shape(4, 4));
      transaction.commit();
    }
    history.execute(std::make_unique<GroupCommand>(std::vector{
      shape, document.get(icon).m_children.front()}));
    require_xd_form(document);
    history.execute(std::make_unique<MakeComponentCommand>(
      std::vector{instance}));
    require_xd_form(document);
    while(history.undo()) {}
    while(history.redo()) {
      require_xd_form(document);
    }
  }

  TEST_CASE("ungroup_nested_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      auto glyphs = transaction.append(icon, make_header("Glyphs"), Group());
      transaction.append(
        glyphs, make_header("Dot"), make_rectangle_shape(4, 4));
      transaction.append(icon, make_header("Dot"), make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, icon);
    auto outer = make_component(history, parts.m_group);
    auto nested = add_instance(history, inner, parts.m_group, 2, 2);
    history.execute(std::make_unique<AddStateCommand>(
      outer, "State 2", StateKind::NEW));
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{parts.m_group},
      document.get_resources().m_components.at(outer).m_default_state));
    auto instance = add_instance(history, outer, parts.m_artboard, 200, 0);
    auto copy = document.get(instance).m_children.back();
    auto dot = document.get(copy).m_children.back();
    edit(history, dot, make_fill(dot, make_color(0, 255, 0)));
    auto group = document.get(copy).m_children.front();
    auto& component = document.get_resources().m_components.at(outer);
    auto tree = component.m_states.front().m_tree;
    auto state_children = document.get(
      document.get(tree).m_children.back()).m_children;
    nested = document.get(parts.m_group).m_children.back();
    auto main_children = document.get(nested).m_children;
    auto master_children = document.get(document.get(
      component.m_master).m_children.back()).m_children;
    require_xd_form(document);
    auto require_last = [&] (const auto& parent, const auto& children) {
      auto nodes = document.get(parent).m_children;
      REQUIRE(std::vector(nodes.end() - 2, nodes.end()) == children);
    };
    history.execute(std::make_unique<UngroupComponentCommand>(
      std::vector{nested}));
    require_last(parts.m_group, main_children);
    require_last(component.m_master, master_children);
    require_last(tree, state_children);
    require_last(instance, std::vector{group, dot});
    REQUIRE(get_fill(document, dot) == make_color(0, 255, 0));
    require_xd_form(document);
    auto master_dot = master_children.back();
    auto& sync_map = get_role(document, instance).m_sync_map;
    REQUIRE(sync_map.at(dot) == master_dot);
    REQUIRE(sync_map.at(group) == master_children.front());
    REQUIRE(document.get_resources().m_components.at(outer).m_states.front().
      m_sync_map.at(state_children.back()) == master_dot);
  }

  TEST_CASE("delete_in_nested_component") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      transaction.append(icon, make_header("Dot"), make_rectangle_shape(4, 4));
      auto group = transaction.append(icon, make_header("Dots"), Group());
      transaction.append(
        group, make_header("Dot 2"), make_rectangle_shape(4, 4));
      transaction.append(
        group, make_header("Dot 3"), make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto inner = make_component(history, icon);
    auto outer = make_component(history, parts.m_group);
    auto nested = add_instance(history, inner, parts.m_group, 2, 2);
    history.execute(std::make_unique<AddStateCommand>(
      outer, "State 2", StateKind::NEW));
    auto& component = document.get_resources().m_components.at(outer);
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{parts.m_group}, component.m_default_state));
    auto instance = add_instance(history, outer, parts.m_artboard, 200, 0);
    nested = document.get(parts.m_group).m_children.back();
    auto trees = std::vector<NodeId>({parts.m_group, component.m_master,
      component.m_states.front().m_tree, instance});
    auto require_children = [&] (std::size_t count, std::size_t group_count) {
      for(auto& tree : trees) {
        auto& copy = document.get(document.get(tree).m_children.back());
        REQUIRE(get_instance_role(copy));
        REQUIRE(copy.m_children.size() == count);
        REQUIRE(document.get(copy.m_children.back()).m_children.size() ==
          group_count);
      }
      require_xd_form(document);
    };
    require_children(2, 2);
    auto remove = [&] (const NodeId& id) {
      edit(history, id,
        std::make_unique<DeleteCommand>(std::vector{id}));
    };
    remove(document.get(document.get(nested).m_children.back()).
      m_children.front());
    require_children(2, 1);
    remove(document.get(nested).m_children.front());
    require_children(1, 1);
  }

  TEST_CASE("edit_layers_within_reference") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    {
      auto transaction = Transaction(document);
      auto group =
        transaction.append(parts.m_group, make_header("Dots"), Group());
      transaction.append(
        group, make_header("Dot 1"), make_rectangle_shape(4, 4));
      transaction.append(
        group, make_header("Dot 2"), make_rectangle_shape(4, 4));
      transaction.append(
        group, make_header("Dot 3"), make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{parts.m_group}));
    auto command = history.execute(
      std::make_unique<RestoreMainComponentCommand>(
        component, make_translation(0, 200)));
    auto main =
      static_cast<const RestoreMainComponentCommand&>(*command).get_main();
    auto group = document.get(main).m_children.back();
    REQUIRE(document.get(group).get_reference());
    auto dot = document.get(group).m_children.front();
    auto dots = document.get(document.get(document.get_resources().
      m_components.at(component).m_master).m_children.back()).m_children;
    auto copies = document.get(document.get(instance).m_children.back()).
      m_children;
    history.execute(std::make_unique<ArrangeCommand>(
      std::vector{dot}, Arrangement::BRING_TO_FRONT));
    REQUIRE(document.get(group).m_children.back() == dot);
    REQUIRE(document.get(document.get(document.get_resources().
      m_components.at(component).m_master).m_children.back()).m_children ==
        std::vector{dots[1], dots[2], dots[0]});
    REQUIRE(document.get(document.get(instance).m_children.back()).
      m_children == std::vector{copies[1], copies[2], copies[0]});
    require_xd_form(document);
    auto pad = [&] (const NodeId& id, bool has_background) {
      auto transaction = Transaction(document);
      auto payload = *document.get(id).get_group();
      payload.m_padding = Padding();
      payload.m_padding->m_has_background = has_background;
      transaction.replace_payload(id, payload);
      transaction.commit();
    };
    auto master = document.get(document.get_resources().m_components.at(
      component).m_master).m_children.back();
    pad(master, true);
    auto order = document.get(master).m_children;
    auto shown = document.get(group).m_children;
    history.execute(std::make_unique<ArrangeCommand>(
      std::vector{shown.front()}, Arrangement::BRING_TO_FRONT));
    history.execute(std::make_unique<ArrangeCommand>(
      std::vector{shown.back()}, Arrangement::SEND_TO_BACK));
    REQUIRE(document.get(group).m_children ==
      std::vector{shown[0], shown[2], shown[1]});
    REQUIRE(document.get(master).m_children ==
      std::vector{order[0], order[2], order[1]});
  }

  TEST_CASE("duplicate_in_instance") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      transaction.append(icon, make_header("Dot"), make_rectangle_shape(4, 4));
      auto group =
        transaction.append(parts.m_group, make_header("Dots"), Group());
      transaction.append(group, make_header("Dot"),
        make_rectangle_shape(4, 4));
      transaction.append(group, make_header("Dot"),
        make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto inner = make_component(history, icon);
    auto outer = make_component(history, parts.m_group);
    auto group = document.get(parts.m_group).m_children.back();
    add_instance(history, inner, group, 2, 2);
    auto instance = add_instance(history, outer, parts.m_artboard, 200, 0);
    group = document.get(instance).m_children.back();
    auto children = document.get(group).m_children;
    REQUIRE(children.size() == 3);
    auto require_added = [&] (const NodeId& parent, const NodeId& added) {
      auto& role = get_role(document, instance);
      REQUIRE(document.get(added).m_parent == parent);
      REQUIRE(std::find(role.m_overrides.m_added.begin(),
        role.m_overrides.m_added.end(), added) !=
          role.m_overrides.m_added.end());
      REQUIRE(!document.get(added).get_reference());
      auto sources = std::vector<NodeId>();
      for(auto& entry : role.m_sync_map) {
        sources.push_back(entry.second);
      }
      std::sort(sources.begin(), sources.end());
      REQUIRE(std::unique(sources.begin(), sources.end()) == sources.end());
      require_xd_form(document);
    };
    for(auto& child : {children[0], children[2], group}) {
      edit(history, child,
        std::make_unique<DuplicateCommand>(std::vector{child}));
      auto& siblings = document.get(document.get(child).m_parent).m_children;
      require_added(document.get(child).m_parent,
        *(std::find(siblings.begin(), siblings.end(), child) + 1));
      REQUIRE(history.undo());
    }
    edit(history, group,
      std::make_unique<DuplicateCommand>(std::vector{group}));
    auto copy = document.get(instance).m_children.back();
    auto dot = document.get(parts.m_group).m_children.back();
    dot = document.get(dot).m_children.front();
    edit(history, dot, make_fill(dot, make_color(0, 255, 0)));
    REQUIRE(get_fill(document, document.get(copy).m_children.front()) !=
      make_color(0, 255, 0));
    auto icon_dot = document.get(icon).m_children.front();
    edit(history, icon_dot, make_fill(icon_dot, make_color(0, 0, 255)));
    auto nested = document.get(copy).m_children.back();
    REQUIRE(get_instance_role(document.get(nested)));
    auto rendered = find_rendered_node(
      document, document.get(nested).m_children.front());
    REQUIRE(rendered);
    REQUIRE(get_fill(document, rendered->get_id()) == make_color(0, 0, 255));
  }

  TEST_CASE("missing_source") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto layer = document.get(instance).m_children.front();
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{layer}, "Edit"));
    {
      auto transaction = Transaction(document);
      auto group = *document.get(instance).get_group();
      group.m_component_instance->m_sync_map.insert_or_assign(
        layer, generate_node_id());
      transaction.replace_payload(instance, group);
      transaction.commit();
    }
    history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
      parts.m_group, make_header("Added"), make_rectangle_shape(4, 4)));
    REQUIRE(document.get(instance).m_children.size() == 3);
    REQUIRE(document.get(instance).m_children.front() == layer);
    auto label = document.get(parts.m_group).m_children[1];
    history.execute(std::make_unique<DeleteCommand>(std::vector{label}));
    REQUIRE(document.get(instance).m_children.size() == 2);
    REQUIRE(document.get(instance).m_children.front() == layer);
  }

  TEST_CASE("unrecorded_order") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto children = document.get(instance).m_children;
    std::reverse(children.begin(), children.end());
    {
      auto transaction = Transaction(document);
      transaction.move(children.front(), instance, 0);
      transaction.commit();
    }
    REQUIRE(document.get(instance).m_children == children);
    auto remove = std::make_unique<DeleteCommand>(std::vector{parts.m_group});
    history.execute(std::move(remove));
    auto command = history.execute(
      std::make_unique<RestoreMainComponentCommand>(
        component, make_translation(0, 200)));
    auto main =
      static_cast<const RestoreMainComponentCommand&>(*command).get_main();
    auto layer = document.get(main).m_children.front();
    REQUIRE(document.get(layer).get_reference());
    edit(history, layer,
      std::make_unique<SetOpacityCommand>(std::vector{layer}, 0.5));
    REQUIRE(document.get(instance).m_children == children);
    history.execute(std::make_unique<ArrangeCommand>(
      std::vector{layer}, Arrangement::BRING_TO_FRONT));
    REQUIRE(document.get(instance).m_children == children);
    history.execute(std::make_unique<ArrangeCommand>(
      std::vector{layer}, Arrangement::SEND_TO_BACK));
    std::reverse(children.begin(), children.end());
    REQUIRE(document.get(instance).m_children == children);
  }

  TEST_CASE("stack_order") {
    auto document = Document();
    auto parts = build_parts(document);
    auto stack = NodeId();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_stack = Stack();
      group.m_stack->m_orientation = Orientation::VERTICAL;
      stack = transaction.append(
        parts.m_artboard, make_header("Stack"), group);
      for(auto y : {60, 30, 0}) {
        transaction.append(stack, make_header("Item", make_translation(0, y)),
          make_rectangle_shape(20, 20));
      }
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, stack);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto master = document.get_resources().m_components.at(component).m_master;
    auto masters = document.get(master).m_children;
    auto copies = document.get(instance).m_children;
    auto move = [&] (const NodeId& id, double distance) {
      edit(history, id, std::make_unique<TranslateCommand>(
        std::vector{id}, Point(0, distance)));
    };
    move(copies[2], 100);
    auto order = std::vector{copies[2], copies[0], copies[1]};
    REQUIRE(document.get(instance).m_children == order);
    REQUIRE(get_role(document, instance).m_overrides.m_reordered ==
      std::map<NodeId, NodeId>{{masters[2], copies[2]}});
    auto shown = document.get(stack).m_children;
    move(shown[1], -100);
    REQUIRE(document.get(stack).m_children ==
      std::vector{shown[0], shown[2], shown[1]});
    REQUIRE(document.get(master).m_children ==
      std::vector{masters[0], masters[2], masters[1]});
    REQUIRE(document.get(instance).m_children == order);
  }

  TEST_CASE("kept_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    history.execute(std::make_unique<DuplicateCommand>(std::vector{instance}));
    REQUIRE(get_role(document, parts.m_group).m_is_main);
    auto mains = 0;
    document.get_nodes().for_each([&] (const Node& node) {
      if(auto role = get_instance_role(node); role && role->m_is_main) {
        ++mains;
      }
    });
    REQUIRE(mains == 1);
  }

  TEST_CASE("duplicated_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    history.execute(
      std::make_unique<DuplicateCommand>(std::vector{parts.m_group}));
    auto mains = std::vector<NodeId>();
    auto instances = 0;
    document.get_nodes().for_each([&] (const Node& node) {
      if(auto role = get_instance_role(node);
          role && role->m_component == component) {
        if(role->m_is_main) {
          mains.push_back(node.get_id());
        } else {
          ++instances;
        }
      }
    });
    REQUIRE(mains == std::vector{parts.m_group});
    REQUIRE(instances == 1);
  }

  TEST_CASE("renumbered_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto name = std::string("Button \xE2\x80\x93 1");
    {
      auto transaction = Transaction(document);
      auto header = document.get(instance).m_header;
      header.m_name = name;
      transaction.replace_header(header);
      transaction.commit();
    }
    history.execute(std::make_unique<DuplicateCommand>(std::vector{instance}));
    auto names = std::vector<std::string>();
    document.get_nodes().for_each([&] (const Node& node) {
      if(auto role = get_instance_role(node); role && !role->m_is_main) {
        names.push_back(node.m_header.m_name);
      }
    });
    REQUIRE(names.size() == 2);
    REQUIRE(std::ranges::count(names, name) == 1);
    REQUIRE(names[0].starts_with("Button"));
    REQUIRE(names[1].starts_with("Button"));
  }

  TEST_CASE("renumbered_copies") {
    auto document = Document();
    auto parts = build_parts(document);
    auto shapes = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      for(auto i = 0; i != 2; ++i) {
        shapes.push_back(transaction.append(parts.m_artboard,
          make_header("Shape"), make_rectangle_shape(10, 10)));
      }
      transaction.commit();
    }
    auto history = History(document);
    auto make = [&] (std::vector<NodeId> layers) {
      auto command = history.execute(
        std::make_unique<MakeComponentCommand>(std::move(layers)));
      return static_cast<const MakeComponentCommand&>(*command).
        get_component();
    };
    auto first = make({parts.m_rectangle, parts.m_label});
    auto second = make(shapes);
    auto instances = std::vector<NodeId>();
    for(auto& component : {first, first, first, second}) {
      instances.push_back(
        add_instance(history, component, parts.m_artboard, 200, 20));
    }
    auto get_names = [&] (const std::vector<NodeId>& nodes) {
      auto names = std::string();
      for(auto& node : nodes) {
        names += document.get(node).m_header.m_name + "\n";
      }
      return names;
    };
    history.execute(std::make_unique<RenameCommand>(
      instances[1], "Component 1 \xE2\x80\x93 2"));
    history.execute(std::make_unique<RenameCommand>(
      instances[2], "Component 1 \xE2\x80\x93 9"));
    auto originals = get_names(instances);
    auto copies = *history.execute(
      std::make_unique<DuplicateCommand>(instances))->get_selection();
    auto names = get_names(copies);
    REQUIRE(names ==
      "Component 1 \xE2\x80\x93 10\nComponent 1 \xE2\x80\x93 11\n"
      "Component 1 \xE2\x80\x93 11\nComponent 2 \xE2\x80\x93 3\n");
    REQUIRE(get_names(instances) == originals);
    history.undo();
    REQUIRE(!document.find(copies.front()));
    REQUIRE(get_names(instances) == originals);
    history.redo();
    REQUIRE(get_names(copies) == names);
    auto others = *history.execute(
      std::make_unique<DuplicateCommand>(copies))->get_selection();
    REQUIRE(get_names(others) ==
      "Component 1 \xE2\x80\x93 12\nComponent 1 \xE2\x80\x93 13\n"
      "Component 1 \xE2\x80\x93 13\nComponent 2 \xE2\x80\x93 4\n");
  }

  TEST_CASE("nested_mains") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      transaction.append(icon, make_header("Dot"), make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto history = History(document);
    make_component(history, icon);
    auto component = make_component(history, parts.m_group);
    auto main = parts.m_group;
    auto instance = add_instance(history, component, parts.m_artboard, 0, 100);
    auto is_main = [&] (const NodeId& id) {
      auto role = get_instance_role(document.get(id));
      return role && role->m_is_main;
    };
    auto label = document.get(instance).m_children.back();
    auto made = edit(history, label,
      std::make_unique<MakeComponentCommand>(std::vector{label}));
    auto nested =
      static_cast<const MakeComponentCommand&>(*made).get_main();
    REQUIRE(get_instance_role(document.get(nested)));
    REQUIRE(!is_main(nested));
    history.execute(std::make_unique<ReparentCommand>(
      std::vector{icon}, main, document.get(main).m_children.size()));
    REQUIRE(!is_main(icon));
    REQUIRE(history.undo());
    REQUIRE(is_main(icon));
    REQUIRE(history.redo());
    REQUIRE(!is_main(icon));
    require_xd_form(document);
  }

  TEST_CASE("skewed_shape_in_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto group = NodeId();
    auto rectangle = NodeId();
    {
      auto transaction = Transaction(document);
      group = transaction.append(parts.m_group, make_header("Shapes"), Group());
      rectangle = transaction.append(group, make_header("Tilted",
        make_translation(20, 20) * make_rotation(std::numbers::pi / 6)),
        make_rectangle_shape(20, 10));
      transaction.append(group, make_header("Square",
        make_translation(60, 40)), make_rectangle_shape(10, 10));
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 0, 200);
    group = document.get(parts.m_group).m_children.back();
    rectangle = document.get(group).m_children.front();
    auto bounds = *get_world_bounds(document, group);
    auto target =
      Rect(bounds.m_x, bounds.m_y, 2 * bounds.m_width, bounds.m_height);
    history.execute(std::make_unique<TransformCommand>(std::vector{group},
      make_rect_mapping(bounds, target), "Resize", TransformMode::RESIZE,
      ResizeRule::PROPORTIONAL, estimate_text_bounds));
    REQUIRE(std::holds_alternative<PathShape>(
      document.get(rectangle).get_shape()->m_geometry));
    auto copy = document.get(document.get(instance).m_children.back()).
      m_children.front();
    auto& shown = resolve_node(document, copy);
    REQUIRE(std::holds_alternative<PathShape>(
      shown.get_shape()->m_geometry));
    REQUIRE(get_rotation(get_transform(document, copy)) ==
      doctest::Approx(30));
    require_xd_form(document);
  }

  TEST_CASE("restyled_main_sizes") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto main = parts.m_group;
    auto instance = add_instance(history, component, parts.m_artboard, 0, 100);
    edit(history, document.get(instance).m_children.front(),
      make_fill(document.get(instance).m_children.front(),
        make_color(0, 0, 255)));
    auto recorded = Size(112, 47);
    {
      auto transaction = Transaction(document);
      auto definition = document.get_resources().m_components.at(component);
      definition.m_size = recorded;
      transaction.replace_component(definition);
      for(auto& id : {main, instance}) {
        auto group = *document.get(id).get_group();
        group.m_component_instance->m_size = recorded;
        transaction.replace_payload(id, group);
      }
      transaction.commit();
    }
    history.execute(std::make_unique<SetOpacityCommand>(
      std::vector{document.get(main).m_children.back()}, 0.5));
    REQUIRE(document.get_resources().m_components.at(component).m_size ==
      recorded);
    REQUIRE(get_role(document, instance).m_size == recorded);
    REQUIRE(get_role(document, instance).m_overflow == Margins());
  }

  TEST_CASE("structure_overrides") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      for(auto i = 0; i != 3; ++i) {
        transaction.append(
          icon, make_header("Dot"), make_rectangle_shape(4, 4));
      }
      auto group =
        transaction.append(parts.m_group, make_header("Dots"), Group());
      for(auto i = 0; i != 4; ++i) {
        transaction.append(
          group, make_header("Dot"), make_rectangle_shape(4, 4));
      }
      transaction.commit();
    }
    auto inner = make_component(history, icon);
    auto outer = make_component(history, parts.m_group);
    auto main = document.get(parts.m_group).m_children.back();
    auto nested_main = add_instance(history, inner, parts.m_group, 2, 2);
    auto instance = add_instance(history, outer, parts.m_artboard, 200, 0);
    auto nested = document.get(instance).m_children.back();
    auto group = *(document.get(instance).m_children.end() - 2);
    auto dots = document.get(group).m_children;
    auto nested_dots = document.get(nested).m_children;
    auto get_master = [&] (std::size_t index) {
      return *(document.get(document.get_resources().m_components.at(outer).
        m_master).m_children.end() - index);
    };
    auto master_dots = document.get(get_master(2)).m_children;
    auto nested_master_dots = document.get(get_master(1)).m_children;
    edit(history, dots[0], std::make_unique<ArrangeCommand>(
      std::vector{dots[0]}, Arrangement::BRING_TO_FRONT));
    edit(history, dots[1],
      std::make_unique<DeleteCommand>(std::vector{dots[1]}));
    edit(history, nested_dots[0], std::make_unique<ArrangeCommand>(
      std::vector{nested_dots[0]}, Arrangement::BRING_TO_FRONT));
    edit(history, nested_dots[1],
      std::make_unique<DeleteCommand>(std::vector{nested_dots[1]}));
    auto& overrides = get_role(document, instance).m_overrides;
    REQUIRE(overrides.m_reordered ==
      std::map<NodeId, NodeId>{{master_dots[0], dots[0]}});
    REQUIRE(overrides.m_removed == std::vector{master_dots[1]});
    REQUIRE(overrides.m_owners == std::map<NodeId, NodeId>{
      {master_dots[0], group}, {master_dots[1], group}});
    auto& nested_overrides = get_role(document, nested).m_overrides;
    REQUIRE(nested_overrides.m_reordered ==
      std::map<NodeId, NodeId>{{nested_master_dots[0], nested_dots[0]}});
    REQUIRE(nested_overrides.m_removed == std::vector{nested_master_dots[1]});
    REQUIRE(nested_overrides.m_owners.empty());
    require_xd_form(document);
    auto require_kept = [&] (std::size_t added) {
      auto require_order = [&] (const auto& id, const auto& order) {
        auto children = document.get(id).m_children;
        REQUIRE(children.size() == order.size() + added);
        std::erase_if(children, [&] (const auto& child) {
          return std::find(order.begin(), order.end(), child) == order.end();
        });
        REQUIRE(children == order);
      };
      require_order(group, std::vector{dots[2], dots[3], dots[0]});
      require_order(nested, std::vector{nested_dots[2], nested_dots[0]});
      require_xd_form(document);
    };
    auto insert = [&] (const NodeId& parent) {
      history.execute(std::make_unique<InsertNodeCommand>("Rectangle", parent,
        make_header("Added"), make_rectangle_shape(4, 4)));
    };
    require_kept(0);
    insert(main);
    insert(icon);
    require_kept(1);
    insert(main);
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{nested_main}, "Edit"));
    edit(history, nested_main, std::make_unique<InsertNodeCommand>(
      "Rectangle", nested_main, make_header("Added"),
      make_rectangle_shape(4, 4)));
    require_kept(2);
  }

  TEST_CASE("repeat_grid_made_in_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto tag = NodeId();
    {
      auto transaction = Transaction(document);
      tag = transaction.append(parts.m_group,
        make_header("Tag", make_translation(0, 40)), Group());
      transaction.append(tag, make_header("Box"), make_rectangle_shape(8, 11));
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto tag_copy = document.get(instance).m_children.back();
    auto box_copy = document.get(tag_copy).m_children.front();
    edit(history, box_copy, make_bounds_command(
      document, box_copy, Rect(0, 0, 18, 14), estimate_text_bounds));
    auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{tag})));
    auto get_grid = [&] (const NodeId& id) {
      return *resolve_node(document, id).get_group()->m_repeat_grid;
    };
    auto grid = get_grid(made.get_grid());
    REQUIRE(grid.m_cell_size == Size(8, 11));
    auto copy = document.get(instance).m_children.back();
    REQUIRE(resolve_node(document, copy).get_group()->m_repeat_grid);
    REQUIRE(get_grid(copy) == grid);
  }

  TEST_CASE("repeat_grid_made_in_instance_stack") {
    auto document = Document();
    auto artboard = NodeId();
    auto card = NodeId();
    auto list = NodeId();
    auto first = NodeId();
    auto second = NodeId();
    {
      auto transaction = Transaction(document);
      auto frame = Artboard();
      frame.m_frame = Rect(0, 0, 400, 300);
      artboard = transaction.append(NodeId(), make_header("Artboard"), frame);
      card = transaction.append(artboard,
        make_header("Card", make_translation(20, 20)), Group());
      list = transaction.append(card, make_header("List"), Group());
      first = transaction.append(list, make_header("First"), Group());
      transaction.append(first, make_header("Box"),
        make_rectangle_shape(26, 22));
      second = transaction.append(list,
        make_header("Second", make_translation(26, 0)),
        make_rectangle_shape(26, 22));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{list}, Orientation::HORIZONTAL, estimate_text_bounds));
    history.execute(std::make_unique<SetStackSpacingCommand>(
      list, first, 0, estimate_text_bounds));
    auto component = make_component(history, card);
    auto instance = add_instance(history, component, artboard, 200, 20);
    auto find = [&] (const NodeId& id) {
      return find_copy(
        document, instance, get_master_node(document, card, id));
    };
    auto first_copy = find(first);
    auto second_copy = find(second);
    auto place = get_transform(document, second_copy);
    edit(history, first_copy,
      std::make_unique<RepeatGridCommand>(std::vector{first_copy}));
    REQUIRE(get_transform(document, second_copy) == place);
  }

  TEST_CASE("repeat_grid_made_in_main_stack") {
    auto document = Document();
    auto artboard = NodeId();
    auto card = NodeId();
    auto list = NodeId();
    auto first = NodeId();
    auto second = NodeId();
    {
      auto transaction = Transaction(document);
      auto frame = Artboard();
      frame.m_frame = Rect(0, 0, 400, 300);
      artboard = transaction.append(NodeId(), make_header("Artboard"), frame);
      card = transaction.append(artboard,
        make_header("Card", make_translation(20, 20)), Group());
      list = transaction.append(card, make_header("List"), Group());
      first = transaction.append(list, make_header("First"), Group());
      transaction.append(first, make_header("Box"),
        make_rectangle_shape(26, 22));
      second = transaction.append(list,
        make_header("Second", make_translation(26, 0)),
        make_rectangle_shape(26, 22));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{list}, Orientation::HORIZONTAL, estimate_text_bounds));
    history.execute(std::make_unique<SetStackSpacingCommand>(
      list, first, 0, estimate_text_bounds));
    auto component = make_component(history, card);
    auto instance = add_instance(history, component, artboard, 200, 20);
    auto find = [&] (const NodeId& id) {
      return find_copy(
        document, instance, get_master_node(document, card, id));
    };
    auto first_copy = find(first);
    auto second_copy = find(second);
    auto place = get_transform(document, second);
    auto copied_place = get_transform(document, second_copy);
    edit(history, first,
      std::make_unique<RepeatGridCommand>(std::vector{first}));
    REQUIRE(get_transform(document, second) == place);
    REQUIRE(get_transform(document, second_copy) == copied_place);
    auto master_second = get_master_node(document, card, second);
    REQUIRE(get_transform(document, master_second) == place);
  }

  TEST_CASE("repeat_grid_made_in_nested_stack") {
    auto document = Document();
    auto artboard = NodeId();
    auto bar = NodeId();
    auto buttons = NodeId();
    auto card = NodeId();
    auto items = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      auto frame = Artboard();
      frame.m_frame = Rect(0, 0, 600, 300);
      artboard = transaction.append(NodeId(), make_header("Artboard"), frame);
      bar = transaction.append(artboard,
        make_header("Bar", make_translation(20, 200)), Group());
      auto actions = transaction.append(bar, make_header("Actions"), Group());
      buttons = transaction.append(actions, make_header("Buttons"), Group());
      for(auto name : {"A", "B", "C"}) {
        auto x = items.empty() ? 0.0 : items.size() == 1 ? 26.0 : 60.0;
        items.push_back(transaction.append(buttons,
          make_header(name, make_translation(x, 0)), Group()));
        transaction.append(items.back(), make_header("Box"),
          make_rectangle_shape(26, 22));
      }
      card = transaction.append(artboard,
        make_header("Card", make_translation(20, 20)), Group());
      transaction.append(card, make_header("Background"),
        make_rectangle_shape(200, 40));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{buttons}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto bar_component = make_component(history, bar);
    auto nested = add_instance(history, bar_component, card, 10, 10);
    auto component = make_component(history, card);
    add_instance(history, component, artboard, 300, 20);
    history.execute(std::make_unique<DeleteCommand>(std::vector{card}));
    auto command = history.execute(
      std::make_unique<RestoreMainComponentCommand>(
        component, make_translation(0, 100)));
    auto main =
      static_cast<const RestoreMainComponentCommand&>(*command).get_main();
    auto find = [&] (const NodeId& parent, const std::string& name) {
      for(auto& child : document.get(parent).m_children) {
        if(resolve_node(document, child).m_header.m_name == name) {
          return child;
        }
      }
      return NodeId();
    };
    auto find_bar = [&] (const NodeId& root) {
      for(auto& child : document.get(root).m_children) {
        if(get_instance_role(resolve_node(document, child))) {
          return child;
        }
      }
      return NodeId();
    };
    auto main_bar = find(find(find_bar(main), "Actions"), "Buttons");
    auto item = find(main_bar, "B");
    edit(history, item,
      std::make_unique<RepeatGridCommand>(std::vector{item}));
    auto master = document.get_resources().m_components.at(component).m_master;
    auto master_bar = find(find(find_bar(master), "Actions"), "Buttons");
    REQUIRE(get_item_margin(document, find(main_bar, "B")) == 8);
    REQUIRE(get_item_margin(document, find(master_bar, "B")) == 8);
  }

  TEST_CASE("padded_stack_item_placed_in_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto cells = std::vector<NodeId>();
    auto row = NodeId();
    {
      auto transaction = Transaction(document);
      row = transaction.append(
        parts.m_group, make_header("Row", make_translation(0, 50)), Group());
      for(auto x : {60, 0}) {
        auto payload = Group();
        payload.m_padding = Padding(Margins(5, 5, 5, 5), true, true);
        auto cell = transaction.append(
          row, make_header("Cell", make_translation(x, 0)), payload);
        transaction.append(
          cell, make_header("Back"), make_rectangle_shape(30, 20));
        transaction.append(cell, make_header("Dot", make_translation(5, 5)),
          make_rectangle_shape(20, 10));
        cells.push_back(cell);
      }
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{row}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto component = make_component(history, parts.m_group);
    row = document.get(parts.m_group).m_children.back();
    cells = document.get(row).m_children;
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto copy_row = document.get(instance).m_children.back();
    auto copy = document.get(copy_row).m_children.back();
    REQUIRE(document.get(copy).get_reference());
    REQUIRE(document.get(copy).m_children.size() == 2);
    auto own = get_transform(document, copy) * make_translation(30, 0);
    {
      auto transaction = Transaction(document);
      auto reference = *document.get(copy).get_reference();
      reference.m_transform = own;
      transaction.replace_payload(copy, reference);
      auto dot = document.get(copy).m_children.back();
      auto moved = *document.get(dot).get_reference();
      moved.m_transform = get_transform(document, dot) * make_translation(1, 0);
      transaction.replace_payload(dot, moved);
      transaction.commit();
    }
    auto main = cells.back();
    auto before = get_transform(document, main);
    history.execute(std::make_unique<InsertNodeCommand>("Paste", main,
      make_header("Back"), make_rectangle_shape(30, 20)));
    auto moved = get_transform(document, main);
    REQUIRE(moved != before);
    auto background = document.get(main).m_children.front();
    REQUIRE((moved * get_transform(document, background)).m_tx == before.m_tx);
    auto placed = get_transform(document, copy);
    background = document.get(copy).m_children.front();
    REQUIRE((placed * get_transform(document, background)).m_tx == own.m_tx);
  }

  TEST_CASE("mirrored_background_within_tolerance") {
    auto document = Document();
    auto parts = build_parts(document);
    auto panel = NodeId();
    {
      auto transaction = Transaction(document);
      auto payload = Group();
      payload.m_padding = Padding(Margins(5, 5, 5, 5), true, true);
      panel = transaction.append(
        parts.m_group, make_header("Panel", make_translation(0, 50)), payload);
      transaction.append(
        panel, make_header("Back"), make_rectangle_shape(30, 20));
      transaction.append(panel, make_header("Dot", make_translation(5, 5)),
        make_rectangle_shape(20, 10));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto copy = document.get(instance).m_children.back();
    {
      auto transaction = Transaction(document);
      materialize_reference(document, transaction, copy);
      transaction.commit();
    }
    auto back = document.get(copy).m_children.front();
    auto dot = document.get(copy).m_children.back();
    REQUIRE(document.get(back).get_reference());
    edit(history, dot, std::make_unique<TranslateCommand>(
      std::vector{dot}, Point(0, 0.001)));
    REQUIRE(document.get(back).get_reference());
    edit(history, dot, std::make_unique<TranslateCommand>(
      std::vector{dot}, Point(0, 1)));
    REQUIRE(!document.get(back).get_reference());
  }

  TEST_CASE("nested_copy_background_follows_moved_main_background") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    auto list = NodeId();
    {
      auto transaction = Transaction(document);
      auto payload = Group();
      payload.m_padding = Padding(Margins(5, 10, 5, 10), true, true);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), payload);
      transaction.append(
        card, make_header("Background"), make_rectangle_shape(60, 30));
      transaction.append(card, make_header("Dot", make_translation(10, 5)),
        make_rectangle_shape(40, 20));
      list = transaction.append(parts.m_artboard,
        make_header("List", make_translation(20, 200)), Group());
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto item = make_component(history, card);
    add_instance(history, item, list, 0, 0);
    auto outer = make_component(history, list);
    auto shown = get_instance_role(document.get(list))->m_state;
    auto command = history.execute(std::make_unique<AddStateCommand>(
      outer, "Hover", StateKind::HOVER));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{list}, shown));
    auto tree = NodeId();
    for(auto& entry :
        document.get_resources().m_components.at(outer).m_states) {
      if(entry.m_id == state) {
        tree = entry.m_tree;
      }
    }
    auto copy = find_nested(document, tree, item);
    auto copy_background = document.get(copy).m_children.front();
    {
      auto transaction = Transaction(document);
      materialize_reference(document, transaction, copy);
      transaction.commit();
    }
    copy_background = document.get(copy).m_children.front();
    {
      auto transaction = Transaction(document);
      materialize_reference(document, transaction, copy_background);
      transaction.commit();
    }
    {
      auto transaction = Transaction(document);
      auto dot = document.get(copy).m_children.back();
      materialize_reference(document, transaction, dot);
      transaction.commit();
    }
    {
      auto transaction = Transaction(document);
      transaction.replace_payload(
        document.get(copy).m_children.back(), make_rectangle_shape(30, 20));
      transaction.replace_payload(
        copy_background, make_rectangle_shape(50, 30));
      auto group = *document.get(copy).get_group();
      group.m_component_instance->m_size = Size(50, 30);
      transaction.replace_payload(copy, group);
      transaction.commit();
    }
    REQUIRE(!document.get(copy).get_reference());
    REQUIRE(!document.get(copy_background).get_reference());
    auto background = document.get(card).m_children.front();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{background}, Point(3, 2)));
    auto& main = *document.get(card).get_group()->m_padding;
    REQUIRE(get_transform(document, background) == make_translation(3, 2));
    REQUIRE(get_transform(document, copy_background) ==
      make_translation(3, 2));
    REQUIRE(document.get(copy).get_group()->m_padding->m_padding ==
      main.m_padding);
  }

  TEST_CASE("followed_rotated_background") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    {
      auto transaction = Transaction(document);
      auto payload = Group();
      payload.m_padding = Padding(Margins(5, 10, 5, 10), true, true);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), payload);
      transaction.append(
        card, make_header("Background"), make_rectangle_shape(60, 30));
      transaction.append(card, make_header("Dot", make_translation(10, 5)),
        make_rectangle_shape(40, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto copy = document.get(instance).m_children.front();
    {
      auto transaction = Transaction(document);
      materialize_reference(document, transaction, copy);
      transaction.commit();
    }
    auto background = document.get(card).m_children.front();
    auto changes = ChangeSet();
    {
      auto transaction = Transaction(document);
      for(auto& id : {background, copy}) {
        auto header = document.get(id).m_header;
        header.m_transform = make_rotation(0.4);
        transaction.replace_header(header);
        changes.m_modified.push_back(NodeChange(id, ChangeMask::TRANSFORM));
      }
      transaction.commit();
    }
    auto options = LayoutOptions();
    options.m_edited.insert(background);
    refresh_layouts(document, changes, options);
    REQUIRE(get_transform(document, copy) ==
      get_transform(document, background));
  }

  TEST_CASE("followed_background_around_own_content") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    {
      auto transaction = Transaction(document);
      auto payload = Group();
      payload.m_padding = Padding(Margins(5, 10, 5, 10), true, true);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), payload);
      transaction.append(
        card, make_header("Background"), make_rectangle_shape(60, 30));
      transaction.append(card, make_header("Dot", make_translation(10, 5)),
        make_rectangle_shape(40, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto copy = document.get(instance).m_children.front();
    auto dot = document.get(instance).m_children.back();
    {
      auto transaction = Transaction(document);
      materialize_reference(document, transaction, copy);
      materialize_reference(document, transaction, dot);
      transaction.commit();
    }
    {
      auto transaction = Transaction(document);
      transaction.replace_payload(dot, make_rectangle_shape(50, 20));
      transaction.commit();
    }
    auto background = document.get(card).m_children.front();
    auto changes = ChangeSet();
    {
      auto transaction = Transaction(document);
      for(auto& id : {background, copy}) {
        auto header = document.get(id).m_header;
        header.m_transform = make_translation(3, 2);
        transaction.replace_header(header);
        changes.m_modified.push_back(NodeChange(id, ChangeMask::TRANSFORM));
      }
      transaction.commit();
    }
    auto options = LayoutOptions();
    options.m_edited.insert(background);
    refresh_layouts(document, changes, options);
    REQUIRE(document.get(instance).get_group()->m_padding->m_padding ==
      Margins(3, 13, 7, 7));
    REQUIRE(get_transform(document, copy) == make_translation(3, 2));
    REQUIRE(get_local_bounds(document, copy) == Rect(0, 0, 70, 30));
  }

  TEST_CASE("followed_background_with_previous_padding") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    {
      auto transaction = Transaction(document);
      auto payload = Group();
      payload.m_padding = Padding(Margins(5, 10, 5, 10), true, true);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), payload);
      transaction.append(
        card, make_header("Background"), make_rectangle_shape(60, 30));
      transaction.append(card, make_header("Dot", make_translation(10, 5)),
        make_rectangle_shape(40, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto copy = document.get(instance).m_children.front();
    {
      auto transaction = Transaction(document);
      materialize_reference(document, transaction, copy);
      transaction.commit();
    }
    auto background = document.get(card).m_children.front();
    auto changes = ChangeSet();
    {
      auto transaction = Transaction(document);
      for(auto& id : {background, copy}) {
        auto header = document.get(id).m_header;
        header.m_transform = make_translation(3, 2);
        transaction.replace_header(header);
        changes.m_modified.push_back(NodeChange(id, ChangeMask::TRANSFORM));
      }
      transaction.commit();
    }
    auto options = LayoutOptions();
    options.m_edited.insert(background);
    refresh_layouts(document, changes, options);
    REQUIRE(get_transform(document, copy) == make_translation(3, 2));
    REQUIRE(document.get(instance).get_group()->m_padding->m_padding ==
      Margins(3, 13, 7, 7));
  }

  TEST_CASE("padded_background_switch_and_restore") {
    auto document = Document();
    auto parts = build_parts(document);
    {
      auto transaction = Transaction(document);
      auto group = *document.get(parts.m_group).get_group();
      group.m_padding = Padding(Margins(5, 10, 5, 10), true, true);
      transaction.replace_payload(parts.m_group, group);
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 20);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    auto require_followed = [&] {
      document.get_nodes().for_each([&] (const Node& node) {
        if(get_instance_role(node)) {
          REQUIRE(!is_property_overridden(
            document, node.get_id(), "contentPadding"));
        }
      });
    };
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{instance}, state));
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{parts.m_group}, state));
    require_followed();
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{parts.m_group}));
    history.execute(std::make_unique<RestoreMainComponentCommand>(
      component, make_translation(500, 0)));
    require_followed();
  }

  TEST_CASE("group_referenced_grid_cell") {
    auto document = Document();
    auto parts = build_parts(document);
    auto cell = NodeId();
    {
      auto transaction = Transaction(document);
      cell = transaction.append(parts.m_group, make_header("Cell"), Group());
      transaction.append(
        cell, make_header("Dot"), make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto history = History(document);
    auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{cell})));
    history.execute(std::make_unique<ResizeRepeatGridCommand>(
      made.get_grid(), Size(4, 60)));
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto grid = document.get(instance).m_children.back();
    REQUIRE(document.get(grid).get_reference());
    auto cells = document.get(grid).m_children;
    REQUIRE(cells.size() == 3);
    auto positions = std::vector<Matrix>();
    for(auto& id : cells) {
      positions.push_back(get_world_transform(document, id));
    }
    auto group = static_cast<const GroupCommand&>(*history.execute(
      std::make_unique<GroupCommand>(std::vector{cells[1]}))).get_group();
    REQUIRE(document.get(cells[1]).m_parent == group);
    for(auto i = std::size_t(0); i != cells.size(); ++i) {
      REQUIRE(get_world_transform(document, cells[i]) == positions[i]);
    }
    history.undo();
    history.execute(
      std::make_unique<GroupCommand>(std::vector{cells[1], cells[2]}));
    for(auto i = std::size_t(0); i != cells.size(); ++i) {
      REQUIRE(get_world_transform(document, cells[i]) == positions[i]);
    }
  }

  TEST_CASE("repeat_grid_cells_of_state") {
    auto document = Document();
    auto parts = build_parts(document);
    auto cell = NodeId();
    {
      auto transaction = Transaction(document);
      cell = transaction.append(parts.m_group, make_header("Cell"), Group());
      transaction.append(
        cell, make_header("Dot 1"), make_rectangle_shape(4, 4));
      transaction.append(
        cell, make_header("Dot 2"), make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto history = History(document);
    auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{cell})));
    history.execute(std::make_unique<ResizeRepeatGridCommand>(
      made.get_grid(), Size(100, 4)));
    auto component = make_component(history, parts.m_group);
    history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{parts.m_group}, component));
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto get_component = [&] () -> const Component& {
      return document.get_resources().m_components.at(component);
    };
    auto tree = get_component().m_states.front().m_tree;
    auto get_dots = [&] (const NodeId& root) {
      auto dots = std::vector<std::vector<NodeId>>();
      auto& grid = document.get(document.get(root).m_children.back());
      for(auto& cell : grid.m_children) {
        auto node = cell;
        while(document.get(node).m_children.size() == 1) {
          node = document.get(node).m_children.front();
        }
        dots.push_back(document.get(node).m_children);
      }
      return dots;
    };
    auto require_dots = [&] (std::size_t count, double opacity) {
      for(auto& root :
          {parts.m_group, get_component().m_master, tree, instance}) {
        auto dots = get_dots(root);
        REQUIRE(dots.size() == 5);
        for(auto& cell : dots) {
          REQUIRE(cell.size() == count);
          REQUIRE(resolve_node(document, cell.back()).m_header.m_opacity ==
            opacity);
        }
      }
      auto& state = get_component().m_states.front();
      for(auto& cell : get_dots(tree)) {
        for(auto& dot : cell) {
          REQUIRE(state.m_sync_map.contains(dot));
        }
      }
      REQUIRE(state.m_overrides.m_added.empty());
      REQUIRE(state.m_overrides.m_removed.empty());
      require_xd_form(document);
    };
    require_dots(2, 1);
    auto dot = get_dots(parts.m_group)[1].back();
    history.execute(
      std::make_unique<DuplicateCommand>(std::vector{dot}));
    require_dots(3, 1);
    dot = get_dots(parts.m_group)[1].back();
    edit(history, dot,
      std::make_unique<SetOpacityCommand>(std::vector{dot}, 0.5));
    require_dots(3, 0.5);
  }

  TEST_CASE("resized_large_repeat_grid_in_copies") {
    auto document = Document();
    auto parts = build_parts(document);
    auto cell = NodeId();
    {
      auto transaction = Transaction(document);
      cell = transaction.append(parts.m_group, make_header("Cell"), Group());
      transaction.append(cell, make_header("Dot"), make_rectangle_shape(4, 4));
      transaction.append(cell, make_header("Ring", make_translation(1, 1)),
        make_rectangle_shape(2, 2));
      transaction.commit();
    }
    auto history = History(document);
    auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{cell})));
    auto grid = made.get_grid();
    auto& repeated = *document.get(grid).get_group()->m_repeat_grid;
    auto pitch = Point(
      repeated.m_cell_size.m_width + repeated.m_column_spacing,
      repeated.m_cell_size.m_height + repeated.m_row_spacing);
    auto resize = [&] (int columns, int rows) {
      history.merge(std::make_unique<ResizeRepeatGridCommand>(grid,
        Size(columns * pitch.m_x - 1, rows * pitch.m_y - 1)));
    };
    resize(12, 6);
    history.seal();
    auto component = make_component(history, parts.m_group);
    auto copies = std::vector<NodeId>();
    for(auto i = 1; i != 5; ++i) {
      copies.push_back(
        add_instance(history, component, parts.m_artboard, 300 * i, 0));
    }
    auto get_cells = [&] (const NodeId& tree) -> auto& {
      return document.get(document.get(tree).m_children.back()).m_children;
    };
    auto require_mirrored = [&] (int count) {
      auto& cells = get_cells(parts.m_group);
      REQUIRE(static_cast<int>(cells.size()) == count);
      auto& masters = get_role(document, parts.m_group).m_sync_map;
      for(auto& copy : copies) {
        auto& sources = get_role(document, copy).m_sync_map;
        auto& copied = get_cells(copy);
        REQUIRE(copied.size() == cells.size());
        for(auto i = std::size_t(0); i != cells.size(); ++i) {
          REQUIRE(sources.at(copied[i]) == masters.at(cells[i]));
        }
        for(auto& entry : sources) {
          REQUIRE(document.find(entry.first));
          REQUIRE(document.find(entry.second));
        }
      }
      require_xd_form(document);
    };
    require_mirrored(72);
    auto own = document.get(get_cells(copies[1])[40]).m_children.front();
    edit(history, own, make_fill(own, make_color(0, 255, 0)));
    own = get_cells(copies[2])[41];
    history.execute(std::make_unique<DeleteCommand>(
      std::vector{document.get(own).m_children.back()}));
    history.seal();
    auto start = take_snapshot(document);
    resize(12, 5);
    require_mirrored(60);
    resize(9, 5);
    require_mirrored(45);
    history.seal();
    auto shrunk = take_snapshot(document);
    history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
      get_cells(parts.m_group)[3], make_header("Mark"),
      make_rectangle_shape(1, 1)));
    require_mirrored(45);
    history.seal();
    auto marked = take_snapshot(document);
    resize(10, 7);
    require_mirrored(70);
    resize(7, 6);
    require_mirrored(42);
    history.seal();
    auto end = take_snapshot(document);
    REQUIRE(history.undo());
    REQUIRE(take_snapshot(document) == marked);
    require_mirrored(45);
    REQUIRE(history.undo());
    REQUIRE(take_snapshot(document) == shrunk);
    resize(8, 5);
    require_mirrored(40);
    history.seal();
    REQUIRE(history.undo());
    REQUIRE(history.undo());
    REQUIRE(take_snapshot(document) == start);
    REQUIRE(history.redo());
    REQUIRE(take_snapshot(document) == shrunk);
    REQUIRE(history.redo());
    require_mirrored(40);
    REQUIRE(end != start);
  }

  TEST_CASE("repeat_grid_cells") {
    auto document = Document();
    auto parts = build_parts(document);
    auto cell = NodeId();
    {
      auto transaction = Transaction(document);
      cell = transaction.append(parts.m_group, make_header("Cell"), Group());
      transaction.append(cell, make_header("Dot 1"),
        make_rectangle_shape(4, 4));
      transaction.append(cell, make_header("Dot 2"),
        make_rectangle_shape(4, 4));
      transaction.append(cell, make_header("Dot 3"),
        make_rectangle_shape(4, 4));
      transaction.append(cell, make_header("Dot 4"),
        make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto history = History(document);
    auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{cell})));
    history.execute(std::make_unique<ResizeRepeatGridCommand>(
      made.get_grid(), Size(100, 4)));
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto trees = std::vector<NodeId>({parts.m_group, document.get_resources().
      m_components.at(component).m_master, instance});
    auto get_dots = [&] (const NodeId& tree) {
      auto dots = std::vector<std::vector<NodeId>>();
      auto& grid = document.get(document.get(tree).m_children.back());
      for(auto& cell : grid.m_children) {
        auto node = cell;
        while(document.get(node).m_children.size() == 1) {
          node = document.get(node).m_children.front();
        }
        dots.push_back(document.get(node).m_children);
      }
      return dots;
    };
    auto require_dots = [&] (std::size_t count, double opacity) {
      for(auto& tree : trees) {
        auto dots = get_dots(tree);
        REQUIRE(dots.size() == 5);
        for(auto& cell : dots) {
          REQUIRE(cell.size() == count);
          auto resolution =
            resolve_reference(document.get_nodes(), cell.front());
          REQUIRE(document.get(resolution ? resolution->m_source :
            cell.front()).m_header.m_opacity == opacity);
        }
      }
      require_xd_form(document);
    };
    require_dots(4, 1);
    edit(history, get_dots(instance)[2].front(),
      make_fill(get_dots(instance)[2].front(), make_color(0, 255, 0)));
    auto edited = get_dots(instance)[2].front();
    history.execute(std::make_unique<DeleteCommand>(
      std::vector{get_dots(parts.m_group)[1].back()}));
    require_dots(3, 1);
    auto dot = get_dots(parts.m_group)[1].front();
    edit(history, dot,
      std::make_unique<SetOpacityCommand>(std::vector{dot}, 0.5));
    require_dots(3, 0.5);
    REQUIRE(get_dots(instance)[2].front() == edited);
    REQUIRE(get_fill(document, edited) == make_color(0, 255, 0));
    history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
      document.get(dot).m_parent, make_header("Added"),
      make_rectangle_shape(4, 4)));
    require_dots(4, 0.5);
    REQUIRE(history.undo());
    auto grid = document.get(instance).m_children.back();
    edit(history, grid,
      std::make_unique<SetOpacityCommand>(std::vector{grid}, 0.75));
    history.execute(std::make_unique<GroupCommand>(std::vector{dot}));
    REQUIRE(document.find(edited));
    REQUIRE(get_fill(document, edited) == make_color(0, 255, 0));
    REQUIRE(document.get(document.get(edited).m_parent).m_children ==
      std::vector{edited});
    require_xd_form(document);
    REQUIRE(history.undo());
    REQUIRE(history.undo());
    require_dots(3, 0.5);
    auto frame = NodeId();
    {
      auto transaction = Transaction(document);
      frame = transaction.append(
        parts.m_artboard, make_header("Frame"), Group());
      transaction.append(
        frame, make_header("Base"), make_rectangle_shape(9, 9));
      transaction.commit();
    }
    auto nested = add_instance(history, component, frame, 0, 0);
    auto outer = make_component(history, frame);
    auto outer_instance =
      add_instance(history, outer, parts.m_artboard, 0, 200);
    nested = document.get(frame).m_children.back();
    dot = get_dots(nested)[1].back();
    edit(history, dot, std::make_unique<DeleteCommand>(std::vector{dot}));
    auto outer_master =
      document.get_resources().m_components.at(outer).m_master;
    for(auto& tree : {frame, outer_master, outer_instance}) {
      for(auto& cell : get_dots(document.get(tree).m_children.back())) {
        REQUIRE(cell.size() == 2);
      }
    }
    require_xd_form(document);
    auto parent = document.get(get_dots(parts.m_group)[1].front()).m_parent;
    history.execute(std::make_unique<InsertNodeCommand>("Rectangle", parent,
      make_header("Added"), make_rectangle_shape(4, 4)));
    require_dots(4, 0.5);
    for(auto& tree : {frame, outer_master, outer_instance}) {
      for(auto& cell : get_dots(document.get(tree).m_children.back())) {
        REQUIRE(cell.size() == 3);
      }
    }
    require_xd_form(document);
    require_xd_form(document);
  }

  TEST_CASE("repeat_grid_stack_items_grouped_in_main") {
    auto document = Document();
    auto artboard = NodeId();
    auto card = NodeId();
    auto list = NodeId();
    {
      auto transaction = Transaction(document);
      auto frame = Artboard();
      frame.m_frame = Rect(0, 0, 600, 300);
      artboard = transaction.append(NodeId(), make_header("Artboard"), frame);
      card = transaction.append(artboard,
        make_header("Card", make_translation(20, 20)), Group());
      list = transaction.append(card, make_header("List"), Group());
      for(auto x : {124, 97, 72, 49, 0}) {
        auto item = transaction.append(list,
          make_header("Item", make_translation(x, 0)), Group());
        transaction.append(
          item, make_header("Box"), make_rectangle_shape(20, 20));
      }
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{list}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto grid = dynamic_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{list}))).get_grid();
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(144, 100)));
    auto component = make_component(history, card);
    auto instance = add_instance(history, component, artboard, 300, 20);
    auto master = document.get_resources().m_components.at(component).m_master;
    auto get_stacks = [&] (const NodeId& root) {
      auto stacks = std::vector<NodeId>();
      for(auto& cell :
          document.get(document.get(root).m_children.front()).m_children) {
        auto stack = cell;
        while(document.get(stack).m_children.size() == 1) {
          stack = document.get(stack).m_children.front();
        }
        stacks.push_back(stack);
      }
      return stacks;
    };
    for(auto& stack : get_stacks(instance)) {
      auto box = document.get(
        document.get(stack).m_children.front()).m_children.front();
      edit(history, box, make_fill(box, make_color(0, 255, 0)));
    }
    auto count = get_stacks(card).size();
    REQUIRE(count > 2);
    auto items = document.get(get_stacks(card)[1]).m_children;
    history.execute(
      std::make_unique<GroupCommand>(std::vector{items[1], items[2]}));
    for(auto& root : {card, master, instance}) {
      auto stacks = get_stacks(root);
      REQUIRE(stacks.size() == count);
      for(auto& stack : stacks) {
        auto& children = document.get(stack).m_children;
        REQUIRE(children.size() == 4);
        REQUIRE(get_item_margin(document, children[1]) == 7);
        REQUIRE(get_item_margin(document, children[2]) == 3);
        REQUIRE(get_item_margin(document, children[3]) == 29);
        if(auto group = document.get(stack).get_group()) {
          for(auto& entry : group->m_stack->m_spacing) {
            REQUIRE(std::ranges::contains(children, entry.first));
          }
        }
      }
    }
  }

  TEST_CASE("repeat_grid_shown_by_instance") {
    auto document = Document();
    auto parts = build_parts(document);
    auto row = NodeId();
    {
      auto transaction = Transaction(document);
      row = transaction.append(parts.m_artboard,
        make_header("Row", make_translation(20, 100)), Group());
      auto cell = transaction.append(row, make_header("Cell"), Group());
      transaction.append(cell, make_header("Dot"), make_rectangle_shape(8, 8));
      auto inner = transaction.append(
        cell, make_header("Inner", make_translation(0, 10)), Group());
      transaction.append(
        inner, make_header("Mark"), make_rectangle_shape(6, 4));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto make_grid = [&] (const NodeId& id, Size size) {
      auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
        std::make_unique<RepeatGridCommand>(std::vector{id})));
      auto grid = made.get_grid();
      history.execute(std::make_unique<ResizeRepeatGridCommand>(grid, size));
      return grid;
    };
    auto cell = document.get(row).m_children.front();
    make_grid(document.get(cell).m_children.back(), Size(6, 40));
    auto grid = make_grid(cell, Size(70, 50));
    auto component = make_component(history, row);
    auto instance = add_instance(history, component, parts.m_artboard, 20, 200);
    auto other = add_instance(history, component, parts.m_artboard, 20, 300);
    auto get_cells = [&] (const NodeId& root) {
      return document.get(document.get(root).m_children.front()).m_children;
    };
    auto get_dots = [&] (const NodeId& root) {
      auto dots = std::vector<NodeId>();
      for(auto& cell : get_cells(root)) {
        dots.push_back(document.get(cell).m_children.front());
      }
      return dots;
    };
    auto get_marks = [&] (const NodeId& root) {
      auto marks = std::vector<NodeId>();
      for(auto& cell : get_cells(root)) {
        auto inner = document.get(cell).m_children.back();
        for(auto& inner_cell : document.get(inner).m_children) {
          auto node = inner_cell;
          while(!document.get(node).m_children.empty()) {
            node = document.get(node).m_children.front();
          }
          marks.push_back(node);
        }
      }
      return marks;
    };
    auto require_layers = [&] (auto get_layers, auto test) {
      REQUIRE(get_layers(instance).size() >= 3);
      for(auto& id : get_layers(instance)) {
        REQUIRE(test(id));
      }
      for(auto& root : {row, other}) {
        for(auto& id : get_layers(root)) {
          REQUIRE(!test(id));
        }
      }
      require_xd_form(document);
      REQUIRE(history.undo());
      for(auto& id : get_layers(instance)) {
        REQUIRE(!test(id));
      }
      REQUIRE(history.redo());
    };
    REQUIRE(document.get(document.get(instance).m_children.front()).
      get_reference());
    auto dot = get_dots(instance)[1];
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{dot}, Point(3, 2)));
    require_layers(get_dots, [&] (const auto& id) {
      return get_transform(document, id) == make_translation(3, 2);
    });
    REQUIRE(document.get(get_dots(instance)[2]).get_reference());
    edit(history, get_dots(instance)[2], std::make_unique<SetVisibilityCommand>(
      std::vector{get_dots(instance)[2]}, false));
    require_layers(get_dots, [&] (const auto& id) {
      return !resolve_node(document, id).m_header.m_is_visible;
    });
    edit(history, get_dots(instance)[0],
      make_bounds_command(document, get_dots(instance)[0], Rect(0, 0, 5, 6),
        estimate_text_bounds));
    require_layers(get_dots, [&] (const auto& id) {
      return get_bounds(document, id, Matrix())->get_size() == Size(5, 6);
    });
    for(auto& id : get_dots(instance)) {
      REQUIRE(get_transform(document, id) == make_translation(3, 2));
      REQUIRE(!resolve_node(document, id).m_header.m_is_visible);
    }
    REQUIRE(get_marks(instance).size() == 2 * get_cells(instance).size());
    auto mark = get_marks(instance)[3];
    edit(history, mark,
      std::make_unique<SetOpacityCommand>(std::vector{mark}, 0.5));
    require_layers(get_marks, [&] (const auto& id) {
      return resolve_node(document, id).m_header.m_opacity == 0.5;
    });
  }

  TEST_CASE("repeat_grid_own_changes_in_copy") {
    for(auto is_nested : {false, true}) {
      for(auto& change : make_own_changes()) {
        auto grid = GridCopy(is_nested);
        auto& document = grid.m_document;
        auto& history = grid.m_history;
        auto cells = grid.get_layers(grid.m_main, change.m_layer).size();
        change.m_apply(
          grid, grid.get_layers(grid.m_copy, change.m_layer)[1], true);
        require_own(grid, grid.m_copy, change, true);
        require_own(grid, grid.m_main, change, false);
        for(auto i = std::size_t(0); i != cells; ++i) {
          require_kept(grid, grid.m_copy, change, change.m_layer, i);
        }
        require_kept(grid, grid.m_copy, change, 1, 0);
        history.execute(make_bounds_command(document, grid.m_copy,
          Rect(20, 300, 400, 110), estimate_text_bounds));
        require_own(grid, grid.m_copy, change, true);
        require_kept(grid, grid.m_copy, change, change.m_layer, 0);
        require_kept(grid, grid.m_copy, change, 1, 0);
        history.execute(std::make_unique<ResetOverridesCommand>(
          std::vector{grid.m_copy}));
        require_own(grid, grid.m_copy, change, false);
        require_xd_form(document);
        change.m_apply(
          grid, grid.get_layers(grid.m_main, change.m_layer)[1], true);
        require_own(grid, grid.m_copy, change, true);
        REQUIRE(history.undo());
        REQUIRE(history.undo());
        require_own(grid, grid.m_copy, change, true);
      }
    }
  }

  TEST_CASE("repeat_grid_own_changes_in_new_cells") {
    for(auto is_nested : {false, true}) {
      for(auto& change : make_own_changes()) {
        auto grid = GridCopy(is_nested);
        auto& document = grid.m_document;
        auto& history = grid.m_history;
        auto get_count = [&] {
          auto count = grid.get_layers(grid.m_main, change.m_layer).size();
          REQUIRE(
            grid.get_layers(grid.m_copy, change.m_layer).size() == count);
          return count;
        };
        auto resize = [&] (const NodeId& id, Size size) {
          auto count = get_count();
          require_undoable(
            history, std::make_unique<ResizeRepeatGridCommand>(id, size));
          REQUIRE(get_count() > count);
          require_xd_form(document);
        };
        change.m_apply(
          grid, grid.get_layers(grid.m_copy, change.m_layer)[1], true);
        auto outer = document.get(grid.m_main).m_children.back();
        resize(outer, Size(700, 80));
        require_own(grid, grid.m_copy, change, true);
        require_own(grid, grid.m_main, change, false);
        if(is_nested && change.m_layer == 0) {
          auto cell = document.get(outer).m_children.front();
          resize(document.get(cell).m_children.front(), Size(80, 8));
          require_own(grid, grid.m_copy, change, true);
          require_own(grid, grid.m_main, change, false);
        }
        auto count = get_count();
        for(auto i = std::size_t(0); i != count; ++i) {
          require_kept(grid, grid.m_copy, change, change.m_layer, i);
        }
        require_kept(grid, grid.m_copy, change, 1, 0);
        history.execute(std::make_unique<ResetOverridesCommand>(
          std::vector{grid.m_copy}));
        require_own(grid, grid.m_copy, change, false);
        require_xd_form(document);
        change.m_apply(
          grid, grid.get_layers(grid.m_main, change.m_layer)[1], true);
        require_own(grid, grid.m_copy, change, true);
      }
    }
  }

  TEST_CASE("repeat_grid_own_changes_in_state") {
    for(auto& change : make_own_changes()) {
      auto grid = GridCopy(false);
      auto& document = grid.m_document;
      auto& history = grid.m_history;
      change.m_apply(
        grid, grid.get_layers(grid.m_copy, change.m_layer)[1], true);
      history.execute(std::make_unique<AddStateCommand>(
        grid.m_component, "Hover State", StateKind::HOVER));
      auto& state = document.get_resources().m_components.at(
        grid.m_component).m_states.front();
      auto id = state.m_id;
      auto tree = state.m_tree;
      auto show = [&] (const NodeId& instance, const StateId& state) {
        history.execute(std::make_unique<SetInstanceStateCommand>(
          std::vector{instance}, state));
      };
      show(grid.m_copy, id);
      show(grid.m_copy, grid.m_component);
      require_own(grid, grid.m_copy, change, true);
      for(auto i : {0, 1, 2}) {
        require_kept(grid, grid.m_copy, change, change.m_layer, i);
      }
      show(grid.m_main, id);
      change.m_apply(
        grid, grid.get_layers(grid.m_main, change.m_layer)[1], true);
      require_own(grid, tree, change, true);
      show(grid.m_main, grid.m_component);
      require_own(grid, grid.m_main, change, false);
      for(auto i : {0, 1, 2}) {
        require_kept(grid, tree, change, change.m_layer, i);
      }
    }
  }

  TEST_CASE("repeat_grid_own_text_in_copy") {
    auto grid = GridCopy(false);
    auto& document = grid.m_document;
    auto set_text = [&] (const NodeId& id, const std::u16string& content) {
      edit(grid.m_history, id,
        std::make_unique<EditTextCommand>(id, make_text(content)));
    };
    auto require_texts = [&] (const std::vector<std::u16string>& expected) {
      auto contents = std::vector<std::u16string>();
      for(auto& id : grid.get_layers(grid.m_copy, 2)) {
        contents.push_back(*resolve_node(document, id).get_text()->m_content);
      }
      REQUIRE(contents == expected);
    };
    set_text(grid.get_layers(grid.m_copy, 2)[1], u"Two");
    require_texts({u"One", u"Two", u"One"});
    set_text(grid.get_layers(grid.m_main, 2)[0], u"Three");
    require_texts({u"Three", u"Two", u"One"});
    set_text(grid.get_layers(grid.m_main, 2)[1], u"Four");
    require_texts({u"Three", u"Two", u"One"});
    grid.m_history.execute(std::make_unique<ResetOverridesCommand>(
      std::vector{grid.m_copy}));
    require_texts({u"Three", u"Four", u"One"});
  }

  TEST_CASE("own_text_of_cells_when_component_is_made_in_one") {
    for(auto is_in_main : {false, true}) {
      auto document = Document();
      auto row = build_row(document);
      auto cell = document.get(row).m_children.back();
      auto history = History(document);
      auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
        std::make_unique<RepeatGridCommand>(std::vector{cell})));
      history.execute(std::make_unique<ResizeRepeatGridCommand>(
        made.get_grid(), Size(350, 80)));
      auto get_labels = [&] (const NodeId& root) {
        auto labels = std::vector<NodeId>();
        auto grid = document.get(root).m_children.back();
        for(auto label : document.get(grid).m_children) {
          while(!document.get(label).m_children.empty()) {
            label = document.get(label).m_children.back();
          }
          labels.push_back(label);
        }
        return labels;
      };
      auto roots = std::vector<NodeId>();
      auto labels = get_labels(row);
      REQUIRE(labels.size() >= 3);
      for(auto i = std::size_t(1); i != labels.size(); ++i) {
        auto content = i == 1 ? std::u16string(u"Second") : u"Last";
        history.execute(
          std::make_unique<EditTextCommand>(labels[i], make_text(content)));
      }
      if(is_in_main) {
        auto component = make_component(history, row);
        roots.push_back(document.get_resources().m_components.at(
          component).m_master);
        roots.push_back(add_instance(
          history, component, document.get(row).m_parent, 20, 300));
      }
      roots.push_back(row);
      auto require_texts = [&] {
        for(auto& root : roots) {
          auto labels = get_labels(root);
          for(auto i = std::size_t(0); i != labels.size(); ++i) {
            REQUIRE(*resolve_node(document, labels[i]).get_text()->m_content ==
              (i == 0 ? u"One" : i == 1 ? u"Second" : u"Last"));
          }
        }
      };
      require_texts();
      auto first = document.get(document.get(
        get_labels(row).front()).m_parent).m_children;
      history.execute(make_instance_edit(document, first,
        std::make_unique<MakeComponentCommand>(first)));
      require_texts();
      require_xd_form(document);
      for(auto& root : roots) {
        for(auto& label : get_labels(root)) {
          REQUIRE(!find_instance(document, label).is_nil());
        }
      }
      REQUIRE(history.undo());
      require_texts();
      REQUIRE(history.redo());
      require_texts();
    }
  }

  TEST_CASE("repeat_grid_structure_in_copy") {
    using Make =
      std::function<std::unique_ptr<Command> (const std::vector<NodeId>&)>;
    auto edits = std::vector<Make>();
    edits.push_back([] (const auto& layers) {
      return std::make_unique<DeleteCommand>(std::vector{layers[1]});
    });
    edits.push_back([] (const auto& layers) {
      return std::make_unique<DeleteCommand>(std::vector{layers[1], layers[2]});
    });
    edits.push_back([] (const auto& layers) {
      return std::make_unique<InsertNodeCommand>("Rectangle", layers[0],
        make_header("Star", make_translation(9, 30)),
        make_rectangle_shape(4, 4));
    });
    edits.push_back([] (const auto& layers) {
      return std::make_unique<DuplicateCommand>(std::vector{layers[1]});
    });
    edits.push_back([] (const auto& layers) {
      return std::make_unique<ArrangeCommand>(
        std::vector{layers[1]}, Arrangement::BRING_TO_FRONT);
    });
    edits.push_back([] (const auto& layers) {
      return std::make_unique<GroupCommand>(
        std::vector{layers[1], layers[2]});
    });
    for(auto is_nested : {false, true}) {
      for(auto& make : edits) {
        auto grid = GridCopy(is_nested);
        auto& document = grid.m_document;
        auto& history = grid.m_history;
        auto get_cells = [&] (const NodeId& root) {
          auto cells =
            document.get(document.get(root).m_children.back()).m_children;
          REQUIRE(cells.size() == 3);
          return cells;
        };
        auto describe = [&] (auto& self, const NodeId& id) -> std::string {
          auto text = resolve_node(document, id).m_header.m_name + "(";
          for(auto& child : document.get(id).m_children) {
            text += self(self, child) + " ";
          }
          return text + ")";
        };
        auto require_cells = [&] (
            const NodeId& root, const std::string& expected) {
          for(auto& cell : get_cells(root)) {
            REQUIRE(describe(describe, cell) == expected);
          }
          require_xd_form(document);
        };
        auto before = describe(describe, get_cells(grid.m_main)[0]);
        require_cells(grid.m_copy, before);
        auto cell = get_cells(grid.m_copy)[1];
        auto& children = document.get(cell).m_children;
        auto layers = std::vector{cell, children[1], children[2]};
        history.execute(make_instance_edit(document,
          std::vector{layers[1], layers[2]}, make(layers)));
        auto after = describe(describe, get_cells(grid.m_copy)[1]);
        REQUIRE(after != before);
        require_cells(grid.m_copy, after);
        require_cells(grid.m_main, before);
        auto overrides = get_role(document, grid.m_copy).m_overrides;
        for(auto count : {overrides.m_added.size(),
            overrides.m_removed.size(), overrides.m_reordered.size()}) {
          REQUIRE(count % 3 == 0);
        }
        REQUIRE(!(overrides.m_added.empty() && overrides.m_removed.empty() &&
          overrides.m_reordered.empty()));
        for(auto& main_cell : get_cells(grid.m_main)) {
          auto dot = grid.get_layers(grid.m_main, 0)[0];
          edit(history, dot, std::make_unique<TranslateCommand>(
            std::vector{dot}, Point(1, 1)));
          history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
            main_cell, make_header("Late", make_translation(20, 20)),
            make_rectangle_shape(2, 2)));
          auto extended = describe(describe, get_cells(grid.m_copy)[0]);
          require_cells(grid.m_copy, extended);
          extended.erase(extended.find("Late() "), 7);
          REQUIRE(extended == after);
          REQUIRE(history.undo());
          require_cells(grid.m_copy, after);
          REQUIRE(history.undo());
        }
        history.execute(std::make_unique<ResetOverridesCommand>(
          std::vector{grid.m_copy}));
        require_cells(grid.m_copy, before);
        auto& reset = get_role(document, grid.m_copy).m_overrides;
        REQUIRE(reset.m_added.empty());
        REQUIRE(reset.m_removed.empty());
        REQUIRE(reset.m_reordered.empty());
        REQUIRE(history.undo());
        require_cells(grid.m_copy, after);
        REQUIRE(history.undo());
        require_cells(grid.m_copy, before);
      }
    }
  }

  TEST_CASE("repeat_grid_ungrouped_in_nested_main") {
    auto grid = GridCopy(false);
    auto& document = grid.m_document;
    auto& history = grid.m_history;
    auto get_cells = [&] (const NodeId& root) {
      return document.get(document.get(root).m_children.back()).m_children;
    };
    auto layers = document.get(get_cells(grid.m_main)[1]).m_children;
    auto pair = std::vector{layers[1], layers[2]};
    history.execute(make_instance_edit(
      document, pair, std::make_unique<GroupCommand>(pair)));
    auto artboard = document.get(grid.m_main).m_parent;
    history.execute(make_instance_edit(document, std::vector{grid.m_copy},
      std::make_unique<GroupCommand>(std::vector{grid.m_copy})));
    auto around = document.get(grid.m_copy).m_parent;
    auto component = make_component(history, around);
    auto inner = document.get(around).m_children.front();
    auto outer = add_instance(history, component, artboard, 20, 900);
    auto dot = document.get(get_cells(inner)[1]).m_children.front();
    edit(history, dot, make_fill(dot, make_color(0, 255, 0)));
    auto group = document.get(pair.front()).m_parent;
    edit(history, group,
      std::make_unique<UngroupCommand>(std::vector{group}));
    auto master =
      document.get_resources().m_components.at(component).m_master;
    for(auto& root : {grid.m_main, inner,
        document.get(outer).m_children.front(),
        document.get(master).m_children.front()}) {
      auto cells = get_cells(root);
      REQUIRE(cells.size() == 3);
      for(auto& cell : cells) {
        REQUIRE(document.get(cell).m_children.size() == layers.size());
      }
    }
    require_xd_form(document);
  }

  TEST_CASE("repeat_grid_restacked_in_cells") {
    auto grid = GridCopy(false);
    auto& document = grid.m_document;
    auto get_names = [&] (const NodeId& root) {
      auto names = std::vector<std::vector<std::string>>();
      auto& children = document.get(root).m_children;
      for(auto& cell : document.get(children.back()).m_children) {
        names.emplace_back();
        for(auto& child : document.get(cell).m_children) {
          names.back().push_back(
            resolve_node(document, child).m_header.m_name);
        }
      }
      return names;
    };
    using Cells = std::vector<std::size_t>;
    for(auto& root : {grid.m_main, grid.m_copy}) {
      for(auto& cells : {Cells{0, 1, 2}, Cells{0, 1}, Cells{0, 2},
          Cells{1, 2}, Cells{1}}) {
        for(auto arrangement : {Arrangement::BRING_TO_FRONT,
            Arrangement::SEND_BACKWARD, Arrangement::BRING_FORWARD,
            Arrangement::SEND_TO_BACK}) {
          auto is_raised = arrangement == Arrangement::BRING_TO_FRONT ||
            arrangement == Arrangement::BRING_FORWARD;
          auto layers = std::vector<NodeId>();
          auto& children = document.get(root).m_children;
          for(auto cell : cells) {
            auto& items = document.get(
              document.get(children.back()).m_children[cell]).m_children;
            layers.push_back(is_raised ? items.front() : items.back());
          }
          auto before = get_names(root);
          auto names = before.front();
          if(arrangement == Arrangement::BRING_TO_FRONT) {
            std::rotate(names.begin(), names.begin() + 1, names.end());
          } else if(arrangement == Arrangement::SEND_TO_BACK) {
            std::rotate(names.begin(), names.end() - 1, names.end());
          } else if(arrangement == Arrangement::BRING_FORWARD) {
            std::swap(names[0], names[1]);
          } else {
            std::swap(names[1], names[2]);
          }
          grid.m_history.execute(make_instance_edit(document, layers,
            std::make_unique<ArrangeCommand>(layers, arrangement)));
          auto after = std::vector(3, names);
          REQUIRE(get_names(root) == after);
          require_xd_form(document);
          REQUIRE(grid.m_history.undo());
          REQUIRE(get_names(root) == before);
          REQUIRE(grid.m_history.redo());
          REQUIRE(get_names(root) == after);
        }
      }
    }
  }

  TEST_CASE("repeat_grid_restacked_in_instances") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 20, 200);
    auto grid = dynamic_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{instance}))).get_grid();
    auto size = get_bounds(document, instance, Matrix())->get_size();
    history.execute(std::make_unique<ResizeRepeatGridCommand>(
      grid, Size(4 * size.m_width, size.m_height)));
    auto get_instances = [&] {
      auto instances = std::vector<NodeId>();
      for(auto& cell : document.get(grid).m_children) {
        instances.push_back(cell);
        while(!get_instance_role(document.get(instances.back()))) {
          instances.back() =
            document.get(instances.back()).m_children.front();
        }
      }
      return instances;
    };
    auto get_names = [&] {
      auto names = std::vector<std::vector<std::string>>();
      for(auto& id : get_instances()) {
        names.emplace_back();
        for(auto& child : document.get(id).m_children) {
          names.back().push_back(
            resolve_node(document, child).m_header.m_name);
        }
      }
      return names;
    };
    auto before = get_names();
    REQUIRE(before.size() >= 3);
    auto layers = std::vector<NodeId>();
    for(auto cell : {0, 2}) {
      layers.push_back(
        document.get(get_instances()[cell]).m_children.front());
    }
    history.execute(make_instance_edit(document, layers,
      std::make_unique<ArrangeCommand>(layers, Arrangement::BRING_TO_FRONT)));
    auto after = before;
    for(auto cell : {0, 2}) {
      std::ranges::rotate(after[cell], after[cell].begin() + 1);
    }
    REQUIRE(after != before);
    REQUIRE(get_names() == after);
    require_xd_form(document);
    REQUIRE(history.undo());
    REQUIRE(get_names() == before);
    REQUIRE(history.redo());
    REQUIRE(get_names() == after);
  }

  TEST_CASE("hidden_repeat_grid_cell_of_nested_copy") {
    for(auto is_nested : {false, true}) {
      CAPTURE(is_nested);
      auto document = Document();
      auto parts = build_parts(document);
      auto board = NodeId();
      auto card = NodeId();
      {
        auto transaction = Transaction(document);
        board = transaction.append(parts.m_artboard,
          make_header("Board", make_translation(20, 100)), Group());
        card = transaction.append(board, make_header("Card"), Group());
        transaction.append(
          card, make_header("Icon"), make_rectangle_shape(20, 20));
        transaction.append(card, make_header("Label", make_translation(28, 0)),
          make_rectangle_shape(40, 20));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      history.execute(std::make_unique<SetStackCommand>(
        std::vector{card}, Orientation::HORIZONTAL, estimate_text_bounds));
      auto grid = dynamic_cast<const RepeatGridCommand&>(*history.execute(
        std::make_unique<RepeatGridCommand>(std::vector{card}))).get_grid();
      auto& repeat = *document.get(grid).get_group()->m_repeat_grid;
      history.execute(std::make_unique<ResizeRepeatGridCommand>(grid, Size(
        3 * (repeat.m_cell_size.m_width + repeat.m_column_spacing) -
          repeat.m_column_spacing, repeat.m_cell_size.m_height)));
      REQUIRE(document.get(grid).m_children.size() == 3);
      auto component = make_component(history, board);
      auto copy = add_instance(history, component, parts.m_artboard, 20, 300);
      if(is_nested) {
        auto group = static_cast<const GroupCommand&>(*history.execute(
          std::make_unique<GroupCommand>(std::vector{copy}))).get_group();
        make_component(history, group);
        copy = document.get(group).m_children.front();
      }
      auto get_children = [&] (const NodeId& id) {
        auto& node = document.get(id);
        return node.m_children.empty() ?
          find_rendered_node(document, id)->m_children : node.m_children;
      };
      auto get_places = [&] {
        auto places = std::vector<double>();
        auto pending = std::vector<NodeId>({copy});
        while(!pending.empty()) {
          auto id = pending.back();
          pending.pop_back();
          auto rendered = find_rendered_node(document, id);
          if(rendered->m_header.m_name == "Label") {
            places.push_back(get_transform(document, id).m_tx);
          }
          auto children = get_children(id);
          pending.insert(pending.end(), children.begin(), children.end());
        }
        return places;
      };
      auto before = get_places();
      REQUIRE(before == std::vector<double>({28, 28, 28}));
      auto shown = document.get(copy).m_children.front();
      auto cell = document.get(shown).m_children[1];
      edit(history, cell, std::make_unique<SetVisibilityCommand>(
        std::vector{cell}, false));
      REQUIRE(get_places() == before);
      REQUIRE(history.undo());
      REQUIRE(get_places() == before);
      REQUIRE(history.redo());
      REQUIRE(get_places() == before);
    }
  }

  TEST_CASE("repeat_grid_reset_in_nested_main") {
    for(auto [height, is_reordered] : {std::pair(80, false),
        std::pair(80, true), std::pair(1200, false), std::pair(1200, true)}) {
      CAPTURE(height);
      CAPTURE(is_reordered);
      auto grid = GridCopy(false);
      auto& document = grid.m_document;
      auto& history = grid.m_history;
      history.execute(std::make_unique<ResizeRepeatGridCommand>(
        document.get(grid.m_main).m_children.back(), Size(350, height)));
      auto get_cells = [&] (const NodeId& root) {
        return document.get(document.get(root).m_children.back()).m_children;
      };
      REQUIRE((get_cells(grid.m_copy).size() > 32) == (height == 1200));
      auto artboard = document.get(grid.m_main).m_parent;
      history.execute(make_instance_edit(document, std::vector{grid.m_copy},
        std::make_unique<GroupCommand>(std::vector{grid.m_copy})));
      auto around = document.get(grid.m_copy).m_parent;
      auto component = make_component(history, around);
      auto inner = document.get(around).m_children.front();
      auto outer = add_instance(history, component, artboard, 20, 900);
      auto master =
        document.get_resources().m_components.at(component).m_master;
      auto get_names = [&] (const NodeId& root) {
        auto names = std::vector<std::vector<std::string>>();
        for(auto& cell : get_cells(root)) {
          names.emplace_back();
          for(auto& child : document.get(cell).m_children) {
            names.back().push_back(
              resolve_node(document, child).m_header.m_name);
          }
        }
        return names;
      };
      auto names = get_names(grid.m_main);
      auto get_fills = [&] (const NodeId& root) {
        auto fills = std::vector<Fill>();
        for(auto& cell : get_cells(root)) {
          for(auto i : {0, 1}) {
            auto& children = document.get(cell).m_children;
            auto id = std::ranges::find(children, i == 0 ? "Dot" : "Mark",
              [&] (const auto& id) {
                return resolve_node(document, id).m_header.m_name;
              });
            if(id != children.end()) {
              fills.push_back(
                resolve_node(document, *id).get_shape()->m_style.m_fill);
            }
          }
        }
        return fills;
      };
      auto mark = document.get(
        get_cells(document.get(outer).m_children.front())[1]).m_children[1];
      edit(history, mark, make_fill(mark, make_color(0, 255, 0)));
      auto fills = get_fills(document.get(outer).m_children.front());
      auto inner_fills = get_fills(inner);
      REQUIRE(fills != inner_fills);
      auto dot = document.get(get_cells(inner)[1]).m_children.front();
      auto label = document.get(get_cells(inner)[1]).m_children[1];
      edit(history, label, make_fill(label, make_color(0, 0, 255)));
      if(is_reordered) {
        edit(history, dot, std::make_unique<ArrangeCommand>(
          std::vector{dot}, Arrangement::BRING_TO_FRONT));
      } else {
        edit(history, dot,
          std::make_unique<DeleteCommand>(std::vector{dot}));
      }
      auto edited = get_names(inner);
      REQUIRE(edited != names);
      REQUIRE(get_names(document.get(outer).m_children.front()) == edited);
      edit(history, inner,
        std::make_unique<ResetOverridesCommand>(std::vector{inner}));
      auto require_names = [&] (const auto& names) {
        for(auto& root : {inner, document.get(master).m_children.front(),
            document.get(outer).m_children.front()}) {
          REQUIRE(get_names(root) == names);
        }
        REQUIRE(get_fills(inner) == inner_fills);
        REQUIRE(get_fills(document.get(master).m_children.front()) ==
          inner_fills);
        REQUIRE(get_fills(document.get(outer).m_children.front()) == fills);
        require_xd_form(document);
      };
      require_names(names);
      REQUIRE(history.undo());
      REQUIRE(get_names(document.get(outer).m_children.front()) == edited);
      REQUIRE(history.redo());
      require_names(names);
    }
  }

  TEST_CASE("repeat_grid_shared_properties") {
    for(auto is_nested : {false, true}) {
      for(auto i = std::size_t(0); i != 7; ++i) {
        CAPTURE(is_nested);
        CAPTURE(i);
        auto grid = GridCopy(is_nested, i < 4 ? 2 : 0);
        auto& document = grid.m_document;
        auto images = add_images(document);
        auto change = make_cell_changes(images)[i];
        if(change.m_property == "fill") {
          auto id = grid.get_layers(grid.m_main, change.m_layer).front();
          auto image = ImageFill();
          image.m_image = images.front();
          image.m_size = Size(10, 10);
          edit(grid.m_history, id, std::make_unique<SetFillCommand>(
            std::vector{id}, Fill(image)));
        }
        auto get_nodes = [&] (const NodeId& root) {
          auto nodes = std::vector<Node>();
          for(auto& id : grid.get_layers(root, change.m_layer)) {
            nodes.push_back(resolve_node(document, id));
          }
          return nodes;
        };
        auto before = get_nodes(grid.m_copy);
        auto index = before.size() - 1;
        change.m_apply(
          grid, grid.get_layers(grid.m_copy, change.m_layer)[index], true);
        auto after = get_nodes(grid.m_copy);
        auto layers = grid.get_layers(grid.m_copy, change.m_layer);
        auto is_recorded = std::vector<bool>();
        for(auto j = std::size_t(0); j != layers.size(); ++j) {
          CAPTURE(j);
          is_recorded.push_back(std::ranges::contains(
            get_overridden(document, grid.m_copy, layers[j]),
            change.m_property));
          REQUIRE(is_recorded[j] == !change.m_is_same(before[j], after[j]));
        }
        REQUIRE(is_recorded[index]);
        require_xd_form(document);
        for(auto& id : grid.get_layers(grid.m_main, change.m_layer)) {
          change.m_apply(grid, id, false);
        }
        auto main = get_nodes(grid.m_main);
        auto nodes = get_nodes(grid.m_copy);
        for(auto j = std::size_t(0); j != nodes.size(); ++j) {
          CAPTURE(j);
          REQUIRE(change.m_is_same(
            nodes[j], is_recorded[j] ? after[j] : main[j]));
        }
        require_xd_form(document);
      }
    }
  }

  TEST_CASE("repeat_grid_edit_back_to_start") {
    for(auto is_copy : {false, true}) {
      for(auto& edit : make_merged_edits()) {
        CAPTURE(is_copy);
        CAPTURE(edit.m_name);
        auto document = Document();
        auto tiles = build_tiles(document);
        auto history = History(document);
        auto repeat = [&] (const NodeId& id, Size size) {
          auto& made = dynamic_cast<const RepeatGridCommand&>(
            *history.execute(
              std::make_unique<RepeatGridCommand>(std::vector{id})));
          auto grid = made.get_grid();
          history.execute(
            std::make_unique<ResizeRepeatGridCommand>(grid, size));
          return grid;
        };
        history.execute(std::make_unique<SetStackCommand>(
          std::vector{tiles[2]}, Orientation::HORIZONTAL,
          estimate_text_bounds));
        history.execute(std::make_unique<SetPaddingCommand>(
          std::vector{tiles[3]}, true, estimate_text_bounds));
        repeat(tiles[4], Size(6, 4));
        auto root = document.get(repeat(tiles[1], Size(420, 160))).m_parent;
        if(is_copy) {
          auto component = make_component(history, root);
          root = add_instance(
            history, component, document.get(root).m_parent, 20, 400);
        }
        auto get_cells = [&] {
          auto grid = document.get(root).m_children.front();
          auto cells = document.get(grid).m_children;
          REQUIRE(cells.size() == 3);
          return cells;
        };
        auto get_appearances = [&] {
          auto appearances = std::vector<std::vector<Appearance>>();
          for(auto& cell : get_cells()) {
            appearances.emplace_back();
            for(auto& child : document.get(cell).m_children) {
              collect_appearances(document, child, appearances.back());
            }
          }
          return appearances;
        };
        auto make = [&] (double value) {
          auto id =
            document.get(get_cells()[1]).m_children[edit.m_layer + 1];
          return make_instance_edit(
            document, std::vector{id}, edit.m_make(document, id, value));
        };
        history.execute(make(0));
        history.seal();
        auto before = get_appearances();
        for(auto value : {6, 3, 0}) {
          CAPTURE(value);
          history.merge(make(value));
          auto after = get_appearances();
          REQUIRE(after[0] == after[1]);
          REQUIRE(after[2] == after[1]);
          REQUIRE((after == before) == (value == 0));
        }
        require_xd_form(document);
      }
    }
  }

  TEST_CASE("repeat_grid_shared_properties_in_mains") {
    for(auto depth = 0; depth != 3; ++depth) {
      for(auto i = std::size_t(0); i != 10; ++i) {
        CAPTURE(depth);
        CAPTURE(i);
        auto grid = MainGridCopy(depth);
        auto& document = grid.m_document;
        auto images = add_images(document);
        auto change = make_cell_changes(images)[i];
        auto layer = change.m_layer;
        if(change.m_property == "fill") {
          auto image = ImageFill();
          image.m_image = images.front();
          image.m_size = Size(10, 10);
          auto id = grid.get_layers(grid.m_main, layer).front();
          edit(grid.m_history, id, std::make_unique<SetFillCommand>(
            std::vector{id}, Fill(image)));
        }
        auto collect = [&] {
          auto state =
            std::vector<std::tuple<std::vector<Node>, std::vector<bool>>>();
          for(auto& root : grid.get_roots()) {
            state.emplace_back(grid.get_nodes(root, layer),
              grid.get_records(root, layer, change.m_property));
          }
          return state;
        };
        auto before = collect();
        auto start = document.get_undo_count();
        auto former = grid.get_nodes(grid.m_edited, layer);
        auto edited = grid.get_layers(grid.get_row(grid.m_edited), layer)[1];
        change.m_apply(grid, edited, true);
        auto own = grid.get_nodes(grid.m_edited, layer);
        auto expected = std::vector<bool>();
        for(auto j = std::size_t(0); j != own.size(); ++j) {
          expected.push_back(!change.m_is_same(former[j], own[j]));
        }
        REQUIRE(expected[1]);
        for(auto& root : grid.get_roots()) {
          if(root != grid.m_outer) {
            REQUIRE(grid.get_records(root, layer, change.m_property) ==
              expected);
          }
        }
        require_xd_form(document);
        if(i == 2) {
          continue;
        }
        for(auto& id : grid.get_layers(grid.m_main, layer)) {
          change.m_apply(grid, id, false);
        }
        auto main = grid.get_nodes(grid.m_main, layer);
        for(auto& root : grid.get_roots()) {
          auto nodes = grid.get_nodes(root, layer);
          for(auto j = std::size_t(0); j != nodes.size(); ++j) {
            CAPTURE(j);
            auto is_own = expected[j] && (depth != 0 || root != grid.m_outer);
            REQUIRE(change.m_is_same(nodes[j], is_own ? own[j] : main[j]));
          }
        }
        require_xd_form(document);
        auto after = collect();
        auto end = document.get_undo_count();
        while(document.get_undo_count() != start) {
          grid.m_history.undo();
        }
        REQUIRE(collect() == before);
        while(document.get_undo_count() != end) {
          grid.m_history.redo();
        }
        REQUIRE(collect() == after);
      }
    }
  }

  TEST_CASE("repeat_grid_cell_with_earlier_own_properties") {
    for(auto depth = 0; depth != 3; ++depth) {
      CAPTURE(depth);
      auto grid = MainGridCopy(depth);
      auto& document = grid.m_document;
      auto images = add_images(document);
      auto set_fill = [&] (const NodeId& id, const ImageId& image) {
        auto fill = ImageFill();
        fill.m_image = image;
        fill.m_size = Size(10, 10);
        edit(grid.m_history, id, std::make_unique<SetFillCommand>(
          std::vector{id}, Fill(fill)));
      };
      set_fill(grid.get_layers(grid.m_main, 0).front(), images[0]);
      auto row = grid.get_row(grid.m_edited);
      auto dot = grid.get_layers(row, 0)[1];
      auto label = grid.get_layers(row, 2)[1];
      auto require_records = [&] (std::size_t layer,
          const std::string& property, const std::vector<bool>& expected) {
        for(auto& root : grid.get_roots()) {
          if(root != grid.m_outer) {
            CAPTURE(property);
            REQUIRE(grid.get_records(root, layer, property) == expected);
          }
        }
      };
      auto only = std::vector<bool>(grid.get_layers(row, 0).size());
      auto every = std::vector<bool>(only.size(), true);
      only[1] = true;
      set_fill(dot, images[1]);
      require_records(0, "fill", only);
      edit(grid.m_history, label, std::make_unique<EditTextCommand>(
        label, make_text(u"Longer")));
      require_records(2, "text", only);
      require_records(2, "rangedStyles", only);
      require_records(0, "fill", only);
      auto stroke = StrokeEdit();
      stroke.m_width = 3;
      edit(grid.m_history, dot, std::make_unique<SetStrokeCommand>(
        std::vector{dot}, stroke));
      require_records(0, "stroke", every);
      require_records(0, "fill", only);
      auto style = TextStyleEdit();
      style.m_size = 20;
      edit(grid.m_history, label, std::make_unique<SetTextStyleCommand>(
        label, TextRange(0, 6), style));
      require_records(2, "rangedStyles", every);
      require_records(2, "text", only);
      require_xd_form(document);
    }
  }

  TEST_CASE("repeat_grid_cells_without_shared_changes") {
    for(auto depth = 0; depth != 3; ++depth) {
      for(auto i = 0; i != 4; ++i) {
        CAPTURE(depth);
        CAPTURE(i);
        auto grid = MainGridCopy(depth);
        auto& document = grid.m_document;
        auto images = add_images(document);
        auto make_image = [&] (std::size_t index) {
          auto fill = ImageFill();
          fill.m_image = images[index];
          fill.m_size = Size(10, 10);
          return Fill(fill);
        };
        auto dot = grid.get_layers(grid.m_main, 0).front();
        edit(grid.m_history, dot, std::make_unique<SetFillCommand>(
          std::vector{dot}, make_image(0)));
        auto count = std::size_t(0);
        auto collect = [&] {
          auto references = std::vector<bool>();
          for(auto& root : grid.get_roots()) {
            for(auto layer = std::size_t(0); layer != 3; ++layer) {
              auto layers = grid.get_layers(grid.get_row(root), layer);
              count = layers.size();
              for(auto& id : layers) {
                references.push_back(!!document.get(id).get_reference());
              }
            }
          }
          return references;
        };
        auto before = collect();
        auto start = document.get_undo_count();
        auto layer = i == 2 ? 0 : 2;
        auto id = grid.get_layers(grid.get_row(grid.m_edited), layer)[1];
        if(i == 2) {
          edit(grid.m_history, id, std::make_unique<SetFillCommand>(
            std::vector{id}, make_image(1)));
        } else {
          edit(grid.m_history, id, std::make_unique<EditTextCommand>(
            id, make_text(i == 0 ? u"Own" : u"Longer text")));
        }
        if(i == 3) {
          auto style = TextStyleEdit();
          style.m_size = 20;
          edit(grid.m_history, id, std::make_unique<SetTextStyleCommand>(
            id, TextRange(0, 6), style));
        }
        auto after = collect();
        auto expected = before;
        for(auto root = std::size_t(0); root != grid.get_roots().size();
            ++root) {
          if(grid.get_roots()[root] != grid.m_outer) {
            expected[(3 * root + layer) * count + 1] = false;
          }
        }
        REQUIRE(after == expected);
        require_xd_form(document);
        auto end = document.get_undo_count();
        while(document.get_undo_count() != start) {
          grid.m_history.undo();
        }
        REQUIRE(collect() == before);
        while(document.get_undo_count() != end) {
          grid.m_history.redo();
        }
        REQUIRE(collect() == after);
        auto label = grid.get_layers(grid.get_row(grid.m_edited), 2)[1];
        auto style = TextStyleEdit();
        style.m_size = 11;
        edit(grid.m_history, label, std::make_unique<SetTextStyleCommand>(
          std::vector{label}, style));
        for(auto& node : grid.get_nodes(grid.m_edited, 2)) {
          REQUIRE(node.get_text()->m_base_style.m_font.m_size == 11);
        }
        require_xd_form(document);
      }
    }
  }

  TEST_CASE("repeat_grid_cell_layouts_without_shared_changes") {
    for(auto is_stacked : {false, true}) {
      for(auto is_text : {false, true}) {
        CAPTURE(is_stacked);
        CAPTURE(is_text);
        auto document = Document();
        auto main = build_row(document);
        auto history = History(document);
        auto cell = document.get(main).m_children.back();
        if(is_stacked) {
          history.execute(std::make_unique<SetStackCommand>(
            std::vector{cell}, Orientation::VERTICAL, estimate_text_bounds));
        } else {
          history.execute(std::make_unique<SetPaddingCommand>(
            std::vector{cell}, true, estimate_text_bounds));
        }
        auto grid = dynamic_cast<const RepeatGridCommand&>(*history.execute(
          std::make_unique<RepeatGridCommand>(std::vector{cell}))).get_grid();
        history.execute(
          std::make_unique<ResizeRepeatGridCommand>(grid, Size(350, 80)));
        auto component = make_component(history, main);
        auto copy = add_instance(
          history, component, document.get(main).m_parent, 20, 300);
        auto get_cells = [&] {
          return document.get(document.get(copy).m_children.back()).m_children;
        };
        REQUIRE(get_cells().size() >= 3);
        auto cells = get_cells();
        auto width = get_world_bounds(document, cells[0])->m_width;
        auto& layers = document.get(cells[1]).m_children;
        auto id = *std::ranges::find_if(layers, [&] (const auto& layer) {
          auto node = resolve_node(document, layer);
          return is_text && node.get_text() ||
            !is_text && node.m_header.m_name == "Mark";
        });
        if(is_text) {
          edit(history, id, std::make_unique<EditTextCommand>(
            id, make_text(u"Longer text")));
        } else {
          edit(history, id, std::make_unique<TranslateCommand>(
            std::vector{id}, Point(200, 0)));
        }
        REQUIRE(get_cells() == cells);
        for(auto i = std::size_t(0); i != cells.size(); ++i) {
          CAPTURE(i);
          auto bounds = get_world_bounds(document, cells[i]);
          if(is_text && i != 1) {
            REQUIRE(document.get(cells[i]).get_reference());
            REQUIRE(bounds->m_width == doctest::Approx(width));
          } else if(!is_text) {
            REQUIRE(bounds->m_width > width + 100);
            REQUIRE(bounds->m_width == doctest::Approx(
              get_world_bounds(document, cells[1])->m_width));
          }
        }
        require_xd_form(document);
      }
    }
  }

  TEST_CASE("repeat_grid_follows_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto row = NodeId();
    auto cell = NodeId();
    {
      auto transaction = Transaction(document);
      row = transaction.append(parts.m_artboard,
        make_header("Row", make_translation(20, 100)), Group());
      auto payload = Group();
      payload.m_padding = Padding(Margins(5, 10, 5, 10), true, true);
      cell = transaction.append(row, make_header("Cell"), payload);
      transaction.append(
        cell, make_header("Background"), make_rectangle_shape(60, 30));
      transaction.append(cell, make_header("Dot", make_translation(10, 5)),
        make_rectangle_shape(40, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, row);
    auto instance = add_instance(history, component, parts.m_artboard, 20, 200);
    auto dot =
      document.get(document.get(instance).m_children.front()).m_children.back();
    edit(history, dot, make_fill(dot, make_color(0, 255, 0)));
    auto plain = add_instance(history, component, parts.m_artboard, 20, 300);
    auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{cell})));
    history.execute(std::make_unique<ResizeRepeatGridCommand>(
      made.get_grid(), Size(220, 30)));
    auto get_groups = [&] (const NodeId& root) {
      auto groups = std::vector<NodeId>();
      auto grid = document.get(root).m_children.front();
      for(auto& cell : document.get(grid).m_children) {
        auto node = cell;
        while(!resolve_node(document, node).get_group()->m_padding) {
          node = document.get(node).m_children.front();
        }
        groups.push_back(node);
      }
      return groups;
    };
    auto get_box = [&] (const NodeId& id) {
      return *get_bounds(document, id, get_transform(document, id));
    };
    history.execute(std::make_unique<TranslateCommand>(std::vector{
      document.get(get_groups(row)[0]).m_children.back()}, Point(7, 3)));
    for(auto& root : {row, instance, plain}) {
      REQUIRE(get_groups(root).size() == 3);
      for(auto& group : get_groups(root)) {
        auto& children = document.get(group).m_children;
        REQUIRE(get_box(children.back()) == Rect(17, 8, 40, 20));
        REQUIRE(get_box(children.front()) == Rect(7, 3, 60, 30));
        REQUIRE(resolve_node(document, group).get_group()->m_padding->
          m_padding == Margins(5, 10, 5, 10));
      }
    }
    for(auto& group : get_groups(instance)) {
      REQUIRE(get_fill(document, document.get(group).m_children.back()) ==
        make_color(0, 255, 0));
    }
    for(auto& group : get_groups(plain)) {
      for(auto& child : document.get(group).m_children) {
        REQUIRE(document.get(child).get_reference());
        REQUIRE(!document.get(child).get_reference()->m_transform);
      }
    }
    require_xd_form(document);
  }

  TEST_CASE("repeat_grid_ending_in_gap") {
    auto document = Document();
    auto parts = build_parts(document);
    auto transaction = Transaction(document);
    auto row = transaction.append(parts.m_artboard,
      make_header("Row", make_translation(20, 100)), Group());
    transaction.append(
      row, make_header("Plate"), make_rectangle_shape(75, 20));
    auto cell = transaction.append(row, make_header("Cell"), Group());
    transaction.append(cell, make_header("Face"), make_rectangle_shape(20, 20));
    auto dot = transaction.append(cell,
      make_header("Dot", make_translation(5, 5)), make_rectangle_shape(4, 4));
    transaction.commit();
    auto history = History(document);
    auto grid = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{cell}))).get_grid();
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(35, 35)));
    auto component = make_component(history, row);
    auto plain = add_instance(history, component, parts.m_artboard, 20, 200);
    auto wide = add_instance(history, component, parts.m_artboard, 20, 300);
    auto start = *get_world_bounds(document, wide);
    edit(history, wide, std::make_unique<TransformCommand>(std::vector{wide},
      make_rect_mapping(start, Rect(start.m_x, start.m_y, 115, 35)),
      "Resize", TransformMode::RESIZE, ResizeRule::RESPONSIVE,
      estimate_text_bounds));
    auto roots = std::vector{row, plain, wide};
    auto get_boxes = [&] {
      auto boxes = std::vector<Rect>();
      for(auto& root : roots) {
        boxes.push_back(*get_world_bounds(document, root));
        for(auto& child : document.get(root).m_children) {
          boxes.push_back(*get_world_bounds(document, child));
        }
      }
      return boxes;
    };
    auto boxes = get_boxes();
    REQUIRE(boxes[0].get_size() == Size(75, 35));
    REQUIRE(boxes[6].get_size() == Size(115, 35));
    auto require_size = [] (const Size& size, double width) {
      REQUIRE(size.m_width == doctest::Approx(width));
      REQUIRE(size.m_height == doctest::Approx(35));
    };
    auto require_kept = [&] {
      REQUIRE(get_boxes() == boxes);
      require_size(
        document.get_resources().m_components.at(component).m_size, 75);
      require_size(get_role(document, row).m_size, 75);
      require_size(get_role(document, plain).m_size, 75);
      require_size(get_role(document, wide).m_size, 115);
    };
    require_kept();
    history.execute(
      std::make_unique<TranslateCommand>(std::vector{dot}, Point(3, 2)));
    require_kept();
    edit(history, dot, make_fill(dot, make_color(0, 255, 0)));
    require_kept();
    auto copied_dot = document.get(document.get(document.get(
      plain).m_children.back()).m_children.front()).m_children.back();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{copied_dot}, Point(1, 1)));
    require_kept();
    REQUIRE(history.undo());
    REQUIRE(history.undo());
    require_kept();
  }

  TEST_CASE("repeat_grid_instance_edits") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    {
      auto transaction = Transaction(document);
      auto payload = Group();
      payload.m_padding = Padding(Margins(5, 10, 5, 10), true, true);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), payload);
      transaction.append(
        card, make_header("Background"), make_rectangle_shape(60, 30));
      transaction.append(card, make_header("Dot", make_translation(10, 5)),
        make_rectangle_shape(40, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto& added = static_cast<const AddStateCommand&>(*history.execute(
      std::make_unique<AddStateCommand>(
        component, "On", StateKind::HOVER)));
    auto state = added.get_state();
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{card}, StateId()));
    auto instance = add_instance(history, component, parts.m_artboard, 20, 200);
    auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{instance})));
    auto grid = made.get_grid();
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(220, 30)));
    auto get_instances = [&] {
      auto instances = std::vector<NodeId>();
      for(auto& cell : document.get(grid).m_children) {
        auto node = cell;
        while(!document.get(node).get_group()->m_component_instance) {
          node = document.get(node).m_children.front();
        }
        instances.push_back(node);
      }
      return instances;
    };
    auto require_cells = [&] (const std::vector<Size>& sizes,
        const std::vector<double>& paddings, const StateId& state) {
      auto instances = get_instances();
      REQUIRE(instances.size() == sizes.size());
      for(auto i = std::size_t(0); i != instances.size(); ++i) {
        REQUIRE(get_bounds(document, instances[i], Matrix())->get_size() ==
          sizes[i]);
        REQUIRE(document.get(instances[i]).get_group()->m_padding->
          m_padding.m_top == paddings[i]);
        REQUIRE(get_role(document, instances[i]).m_state == state);
      }
      require_xd_form(document);
    };
    auto size = Size(60, 30);
    require_cells({size, size, size}, {5, 5, 5}, StateId());
    auto edited = get_instances()[1];
    auto settings = *document.get(grid).get_group()->m_repeat_grid;
    history.execute(make_bounds_command(
      document, edited, Rect(0, 0, 90, 30), estimate_text_bounds));
    auto wide = Size(90, 30);
    require_cells({size, wide, size}, {5, 5, 5}, StateId());
    REQUIRE(*document.get(grid).get_group()->m_repeat_grid == settings);
    history.execute(std::make_unique<SetPaddingValueCommand>(
      std::vector{edited}, PaddingSide::TOP, 11, estimate_text_bounds));
    wide = Size(90, 36);
    require_cells({size, wide, size}, {5, 11, 5}, StateId());
    REQUIRE(*document.get(grid).get_group()->m_repeat_grid == settings);
    auto other = get_instances()[2];
    history.execute(
      std::make_unique<SetOpacityCommand>(std::vector{other}, 0.5));
    for(auto& id : get_instances()) {
      REQUIRE(document.get(id).m_header.m_opacity == 0.5);
    }
    require_cells({size, wide, size}, {5, 11, 5}, StateId());
    for(auto& selection : {
        std::vector{other}, std::vector{other, edited}, get_instances()}) {
      history.execute(
        std::make_unique<SetInstanceStateCommand>(selection, state));
      require_cells({size, Size(60, 36), size}, {5, 11, 5}, state);
      REQUIRE(history.undo());
      require_cells({size, wide, size}, {5, 11, 5}, StateId());
    }
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(300, 30)));
    require_cells({size, wide, size, size}, {5, 11, 5, 5}, StateId());
  }

  TEST_CASE("own_stack_margin_through_group") {
    auto document = Document();
    auto parts = build_parts(document);
    auto list = NodeId();
    auto item = NodeId();
    {
      auto transaction = Transaction(document);
      list = transaction.append(parts.m_artboard,
        make_header("List", make_translation(20, 20)), Group());
      transaction.append(list, make_header("C", make_translation(0, 60)),
        make_rectangle_shape(80, 20));
      item = transaction.append(list,
        make_header("B", make_translation(0, 30)),
        make_rectangle_shape(80, 20));
      transaction.append(
        list, make_header("A"), make_rectangle_shape(80, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{list}, Orientation::VERTICAL, estimate_text_bounds));
    auto component = make_component(history, list);
    auto copy = add_instance(history, component, parts.m_artboard, 200, 20);
    auto other = add_instance(history, component, parts.m_artboard, 400, 20);
    auto own = document.get(copy).m_children[1];
    edit(history, own, std::make_unique<SetStackSpacingCommand>(
      copy, own, 45, estimate_text_bounds));
    auto get_last = [&] (const NodeId& list) {
      return get_world_bounds(
        document, document.get(list).m_children.front())->m_y;
    };
    auto require_lasts = [&] (double shift) {
      REQUIRE(get_last(list) == 80);
      REQUIRE(get_last(copy) == 80 + shift);
      REQUIRE(get_last(other) == 80);
    };
    require_lasts(35);
    history.execute(std::make_unique<GroupCommand>(std::vector{item}));
    REQUIRE(document.get(own).m_parent != copy);
    REQUIRE(document.get(own).m_header.m_stack_margin == 45);
    REQUIRE(!document.get(item).m_header.m_stack_margin);
    require_xd_form(document);
    history.execute(std::make_unique<UngroupCommand>(
      std::vector{document.get(item).m_parent}));
    REQUIRE(document.get(own).m_parent == copy);
    REQUIRE(get_item_margin(document, own) == 45);
    REQUIRE(get_item_margin(document, item) == 10);
    require_lasts(35);
    require_xd_form(document);
    REQUIRE(history.undo());
    REQUIRE(document.get(own).m_header.m_stack_margin == 45);
    REQUIRE(history.undo());
    REQUIRE(!document.get(own).m_header.m_stack_margin);
    require_lasts(35);
  }

  TEST_CASE("reset_wide_instance_in_cell") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), Group());
      transaction.append(
        card, make_header("Background"), make_rectangle_shape(60, 30));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto instance = add_instance(history, component, parts.m_artboard, 20, 200);
    auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{instance})));
    auto grid = made.get_grid();
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(220, 30)));
    auto edited = document.get(grid).m_children[1];
    while(!document.get(edited).get_group()->m_component_instance) {
      edited = document.get(edited).m_children.front();
    }
    history.execute(std::make_unique<RenameCommand>(edited, "Other"));
    auto settings = *document.get(grid).get_group()->m_repeat_grid;
    history.execute(make_bounds_command(
      document, edited, Rect(0, 0, 90, 30), estimate_text_bounds));
    REQUIRE(get_bounds(document, edited, Matrix())->m_width == 90);
    history.execute(
      std::make_unique<ResetOverridesCommand>(std::vector{edited}));
    REQUIRE(get_bounds(document, edited, Matrix())->m_width == 60);
    REQUIRE(*document.get(grid).get_group()->m_repeat_grid == settings);
    require_xd_form(document);
    REQUIRE(history.undo());
    REQUIRE(get_bounds(document, edited, Matrix())->m_width == 90);
    REQUIRE(*document.get(grid).get_group()->m_repeat_grid == settings);
    REQUIRE(history.redo());
    REQUIRE(get_bounds(document, edited, Matrix())->m_width == 60);
    REQUIRE(*document.get(grid).get_group()->m_repeat_grid == settings);
  }

  TEST_CASE("repeat_grid_instance_background") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    {
      auto transaction = Transaction(document);
      auto payload = Group();
      payload.m_padding = Padding(Margins(5, 10, 5, 10), true, true);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), payload);
      transaction.append(
        card, make_header("Background"), make_rectangle_shape(60, 30));
      transaction.append(card, make_header("Dot", make_translation(10, 5)),
        make_rectangle_shape(40, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto instance = add_instance(history, component, parts.m_artboard, 20, 200);
    auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{instance})));
    history.execute(std::make_unique<ResizeRepeatGridCommand>(
      made.get_grid(), Size(300, 30)));
    auto get_instances = [&] {
      auto instances = std::vector<NodeId>();
      for(auto& cell : document.get(made.get_grid()).m_children) {
        auto node = cell;
        while(!document.get(node).get_group()->m_component_instance) {
          node = document.get(node).m_children.front();
        }
        instances.push_back(node);
      }
      return instances;
    };
    REQUIRE(get_instances().size() >= 3);
    auto edited = get_instances()[1];
    history.execute(std::make_unique<InsertNodeCommand>("Rectangle", edited,
      make_header("Extra", make_translation(12, 8)),
      make_rectangle_shape(10, 10)));
    REQUIRE(document.get(edited).m_children.size() == 3);
    auto get_layers = [&] (const NodeId& id) {
      auto layers = std::vector<std::pair<NodeId, std::optional<Rect>>>();
      for(auto& child : document.get(id).m_children) {
        layers.emplace_back(child,
          get_bounds(document, child, get_world_transform(document, child)));
      }
      return layers;
    };
    auto get_padding = [&] (const NodeId& id) {
      return resolve_node(document, id).get_group()->m_padding->m_padding;
    };
    auto others = std::vector<NodeId>();
    auto layers = std::vector<std::vector<
      std::pair<NodeId, std::optional<Rect>>>>();
    auto paddings = std::vector<Margins>();
    for(auto& id : get_instances()) {
      if(id != edited) {
        others.push_back(id);
        layers.push_back(get_layers(id));
        paddings.push_back(get_padding(id));
      }
    }
    auto background = document.get(edited).m_children.front();
    auto before = *get_bounds(
      document, background, get_world_transform(document, background));
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{background}, Point(3, 2)));
    REQUIRE(get_bounds(document, background,
      get_world_transform(document, background)) ==
        Rect(before.m_x + 3, before.m_y + 2, before.m_width, before.m_height));
    REQUIRE(get_padding(edited) == Margins(3, 13, 7, 7));
    REQUIRE(document.get(edited).m_children.size() == 3);
    for(auto i = std::size_t(0); i != others.size(); ++i) {
      REQUIRE(get_layers(others[i]) == layers[i]);
      REQUIRE(get_padding(others[i]) == paddings[i]);
    }
  }

  TEST_CASE("repeat_grid_group_background") {
    auto document = Document();
    auto parts = build_parts(document);
    auto row = NodeId();
    {
      auto transaction = Transaction(document);
      row = transaction.append(parts.m_artboard,
        make_header("Row", make_translation(20, 100)), Group());
      auto payload = Group();
      payload.m_padding = Padding(Margins(5, 10, 5, 10), true, true);
      auto card = transaction.append(row, make_header("Card"), payload);
      transaction.append(
        card, make_header("Background"), make_rectangle_shape(60, 30));
      transaction.append(card, make_header("Dot", make_translation(10, 5)),
        make_rectangle_shape(40, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{row})));
    history.execute(std::make_unique<ResizeRepeatGridCommand>(
      made.get_grid(), Size(300, 30)));
    auto get_cards = [&] {
      auto cards = std::vector<NodeId>();
      for(auto& cell : document.get(made.get_grid()).m_children) {
        auto& children = document.get(cell).m_children;
        REQUIRE(children.size() == 1);
        cards.push_back(children.front());
      }
      return cards;
    };
    REQUIRE(get_cards().size() >= 3);
    auto get_offset = [&] (const NodeId& id) {
      auto background = document.get(id).m_children.front();
      auto bounds = *get_bounds(
        document, background, get_world_transform(document, background));
      auto frame = get_world_transform(document, id);
      return Point(bounds.m_x - frame.m_tx, bounds.m_y - frame.m_ty);
    };
    auto edited = get_cards()[1];
    auto background = document.get(edited).m_children.front();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{background}, Point(3, 2)));
    for(auto& id : get_cards()) {
      REQUIRE(get_offset(id) == Point(3, 2));
      REQUIRE(resolve_node(document, id).get_group()->m_padding->m_padding ==
        Margins(3, 13, 7, 7));
    }
  }

  TEST_CASE("repeat_grid_cell_background_in_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto bar = NodeId();
    auto card = NodeId();
    {
      auto transaction = Transaction(document);
      bar = transaction.append(parts.m_artboard,
        make_header("Bar", make_translation(20, 100)), Group());
      auto payload = Group();
      payload.m_padding = Padding(Margins(5, 10, 5, 10), true, true);
      card = transaction.append(bar, make_header("Card"), payload);
      transaction.append(
        card, make_header("Background"), make_rectangle_shape(60, 30));
      transaction.append(card, make_header("Dot", make_translation(10, 5)),
        make_rectangle_shape(40, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, bar);
    auto instance = add_instance(history, component, parts.m_artboard, 20, 200);
    auto master = document.get_resources().m_components.at(component).m_master;
    card = document.get(bar).m_children.front();
    auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{card})));
    history.execute(std::make_unique<ResizeRepeatGridCommand>(
      made.get_grid(), Size(220, 30)));
    auto get_cells = [&] (const NodeId& root) {
      return document.get(document.get(root).m_children.front()).m_children;
    };
    for(auto& root : {bar, master, instance}) {
      REQUIRE(get_cells(root).size() == 3);
    }
    auto get_background = [&] (const NodeId& cell) {
      auto background = document.get(cell).m_children.front();
      auto bounds = *get_bounds(
        document, background, get_world_transform(document, background));
      auto frame = get_world_transform(document, cell);
      return Rect(bounds.m_x - frame.m_tx, bounds.m_y - frame.m_ty,
        bounds.m_width, bounds.m_height);
    };
    auto require_cells = [&] (Rect background, Margins padding) {
      for(auto& root : {bar, master, instance}) {
        for(auto& cell : get_cells(root)) {
          REQUIRE(get_background(cell) == background);
          REQUIRE(resolve_node(document, cell).get_group()->m_padding->
            m_padding == padding);
        }
      }
    };
    require_cells(Rect(0, 0, 60, 30), Margins(5, 10, 5, 10));
    auto background = document.get(get_cells(bar)[1]).m_children.front();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{background}, Point(7, 3)));
    require_cells(Rect(7, 3, 60, 30), Margins(2, 17, 8, 3));
    REQUIRE(history.undo());
    require_cells(Rect(0, 0, 60, 30), Margins(5, 10, 5, 10));
    background = document.get(get_cells(bar)[1]).m_children.front();
    history.execute(make_bounds_command(
      document, background, Rect(0, 0, 70, 30), estimate_text_bounds));
    require_cells(Rect(0, 0, 70, 30), Margins(5, 20, 5, 10));
    REQUIRE(history.undo());
    require_cells(Rect(0, 0, 60, 30), Margins(5, 10, 5, 10));
  }

  TEST_CASE("repeat_grid_cell_in_other_frame") {
    auto document = Document();
    auto parts = build_parts(document);
    auto bar = NodeId();
    {
      auto transaction = Transaction(document);
      bar = transaction.append(parts.m_artboard,
        make_header("Bar", make_translation(20, 100)), Group());
      auto payload = Group();
      payload.m_padding = Padding(Margins(5, 10, 5, 10), true, true);
      auto card = transaction.append(bar,
        make_header("Card", make_translation(-15, 0)), payload);
      transaction.append(card,
        make_header("Background", make_translation(15, 0)),
        make_rectangle_shape(60, 30));
      transaction.append(card, make_header("Dot", make_translation(25, 5)),
        make_rectangle_shape(40, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, bar);
    auto master = document.get_resources().m_components.at(component).m_master;
    auto real = add_instance(history, component, parts.m_artboard, 20, 200);
    auto referenced =
      add_instance(history, component, parts.m_artboard, 20, 300);
    history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{bar}, component));
    auto& state =
      document.get_resources().m_components.at(component).m_states.front();
    auto tree = state.m_tree;
    auto id = state.m_id;
    auto show = [&] (const NodeId& instance) {
      history.execute(std::make_unique<SetInstanceStateCommand>(
        std::vector{instance}, id));
      return instance;
    };
    auto real_state = show(
      add_instance(history, component, parts.m_artboard, 20, 400));
    auto referenced_state = show(
      add_instance(history, component, parts.m_artboard, 20, 500));
    {
      auto transaction = Transaction(document);
      for(auto& root : {real, real_state}) {
        auto card = document.get(root).m_children.front();
        materialize_reference(document, transaction, card);
        auto children = document.get(card).m_children;
        REQUIRE(children.size() == 2);
        auto shift = [&] (const NodeId& id, double x, double y) {
          auto header = document.get(id).m_header;
          header.m_transform = make_translation(x, y);
          transaction.replace_header(header);
        };
        shift(card, 0, 0);
        shift(children[0], 0, 0);
        shift(children[1], 10, 5);
      }
      for(auto& root : {referenced, referenced_state}) {
        auto card = document.get(root).m_children.front();
        auto place = [&] (const NodeId& id, double x, double y) {
          auto reference = *document.get(id).get_reference();
          reference.m_transform = make_translation(x, y);
          transaction.replace_payload(id, reference);
        };
        place(card, 0, 0);
        place(document.get(card).m_children[0], 0, 0);
        place(document.get(card).m_children[1], 10, 5);
      }
      transaction.commit();
    }
    auto card = document.get(bar).m_children.front();
    auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{card})));
    history.execute(std::make_unique<ResizeRepeatGridCommand>(
      made.get_grid(), Size(220, 30)));
    auto get_cards = [&] (const NodeId& root) {
      auto cards = std::vector<NodeId>();
      auto& grid = document.get(document.get(root).m_children.front());
      for(auto& cell : grid.m_children) {
        auto node = cell;
        while(!resolve_node(document, node).get_group()->m_padding) {
          node = document.get(node).m_children.front();
        }
        cards.push_back(node);
      }
      return cards;
    };
    auto get_local = [&] (const NodeId& card, const NodeId& child) {
      auto bounds = *get_bounds(
        document, child, get_world_transform(document, child));
      auto frame = get_world_transform(document, card);
      return Rect(bounds.m_x - frame.m_tx, bounds.m_y - frame.m_ty,
        bounds.m_width, bounds.m_height);
    };
    auto require_cards = [&] (Margins padding, Size size) {
      for(auto& root : {bar, master, tree, real, referenced, real_state,
          referenced_state}) {
        auto cards = get_cards(root);
        REQUIRE(cards.size() == 3);
        for(auto& card : cards) {
          auto& children = document.get(card).m_children;
          REQUIRE(resolve_node(document, card).get_group()->m_padding->
            m_padding == padding);
          auto background = get_local(card, children[0]);
          auto content = get_local(card, children[1]);
          REQUIRE(background == Rect(content.m_x - padding.m_left,
            content.m_y - padding.m_top, size.m_width, size.m_height));
        }
      }
    };
    require_cards(Margins(5, 10, 5, 10), Size(60, 30));
    for(auto index : {0, 1, 2}) {
      auto background =
        document.get(get_cards(bar)[index]).m_children.front();
      history.execute(std::make_unique<TranslateCommand>(
        std::vector{background}, Point(7, 3)));
      require_cards(Margins(2, 17, 8, 3), Size(60, 30));
      REQUIRE(history.undo());
      require_cards(Margins(5, 10, 5, 10), Size(60, 30));
      background = document.get(get_cards(bar)[index]).m_children.front();
      history.execute(make_bounds_command(
        document, background, Rect(0, 0, 70, 30), estimate_text_bounds));
      require_cards(Margins(5, 20, 5, 10), Size(70, 30));
      REQUIRE(history.undo());
      require_cards(Margins(5, 10, 5, 10), Size(60, 30));
    }
  }

  TEST_CASE("repeat_grid_cell_with_own_width") {
    for(auto is_referenced : {false, true}) {
      auto document = Document();
      auto parts = build_parts(document);
      auto bar = NodeId();
      {
        auto transaction = Transaction(document);
        bar = transaction.append(parts.m_artboard,
          make_header("Bar", make_translation(20, 100)), Group());
        auto payload = Group();
        payload.m_padding = Padding(Margins(5, 10, 5, 10), true, true);
        auto card = transaction.append(bar,
          make_header("Card", make_translation(-15, 0)), payload);
        transaction.append(card,
          make_header("Background", make_translation(15, 0)),
          make_rectangle_shape(60, 30));
        transaction.append(card, make_header("Dot", make_translation(25, 5)),
          make_rectangle_shape(40, 20));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, bar);
      auto copy = add_instance(history, component, parts.m_artboard, 20, 200);
      {
        auto transaction = Transaction(document);
        auto card = document.get(copy).m_children.front();
        if(is_referenced) {
          auto reference = *document.get(card).get_reference();
          reference.m_transform = Matrix();
          transaction.replace_payload(card, reference);
        } else {
          materialize_reference(document, transaction, card);
          auto header = document.get(card).m_header;
          header.m_transform = Matrix();
          transaction.replace_header(header);
        }
        auto children = document.get(card).m_children;
        REQUIRE(children.size() == 2);
        auto reshape = [&] (const NodeId& id, double x, double y,
            double width, double height) {
          if(document.get(id).get_reference()) {
            materialize_reference(document, transaction, id);
          }
          auto header = document.get(id).m_header;
          header.m_transform = make_translation(x, y);
          transaction.replace_header(header);
          transaction.replace_payload(id, make_rectangle_shape(width, height));
        };
        reshape(children[0], 0, 0, 70, 30);
        reshape(children[1], 10, 5, 50, 20);
        transaction.commit();
      }
      auto repeat = [&] {
        auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
          std::make_unique<RepeatGridCommand>(
            document.get(bar).m_children)));
        history.execute(std::make_unique<ResizeRepeatGridCommand>(
          made.get_grid(), Size(220, 30)));
      };
      repeat();
      auto get_cards = [&] (const NodeId& root) {
        return document.get(document.get(root).m_children.front()).m_children;
      };
      auto get_local = [&] (const NodeId& card, const NodeId& child) {
        auto bounds = *get_bounds(
          document, child, get_world_transform(document, child));
        auto frame = get_world_transform(document, card);
        return Rect(bounds.m_x - frame.m_tx, bounds.m_y - frame.m_ty,
          bounds.m_width, bounds.m_height);
      };
      auto require_cards = [&] (
          Margins padding, double width, double copy_width) {
        for(auto& root : {bar, copy}) {
          auto cards = get_cards(root);
          REQUIRE(cards.size() == 3);
          for(auto& card : cards) {
            auto& children = document.get(card).m_children;
            REQUIRE(resolve_node(document, card).get_group()->m_padding->
              m_padding == padding);
            auto background = get_local(card, children[0]);
            auto content = get_local(card, children[1]);
            REQUIRE(background == Rect(content.m_x - padding.m_left,
              content.m_y - padding.m_top,
              content.m_width + padding.m_left + padding.m_right,
              content.m_height + padding.m_top + padding.m_bottom));
          }
          REQUIRE(get_local(cards[1],
            document.get(cards[1]).m_children.front()).m_width ==
              (root == bar ? width : copy_width));
        }
      };
      require_cards(Margins(5, 10, 5, 10), 60, 70);
      for(auto index : {0, 1}) {
        auto background =
          document.get(get_cards(bar)[index]).m_children.front();
        history.execute(make_bounds_command(
          document, background, Rect(0, 0, 70, 30), estimate_text_bounds));
        require_cards(Margins(5, 20, 5, 10), 70, 80);
        REQUIRE(history.undo());
        require_cards(Margins(5, 10, 5, 10), 60, 70);
      }
      REQUIRE(history.undo());
      REQUIRE(history.undo());
      auto dot = get_cards(copy).back();
      history.execute(make_bounds_command(
        document, dot, Rect(0, 0, 60, 20), estimate_text_bounds));
      repeat();
      require_cards(Margins(5, 10, 5, 10), 60, 80);
      for(auto index : {0, 1}) {
        history.execute(make_bounds_command(document, get_cards(bar)[index],
          Rect(15, 0, 90, 30), estimate_text_bounds));
        require_cards(Margins(5, 10, 5, 10), 90, 80);
        REQUIRE(history.undo());
        require_cards(Margins(5, 10, 5, 10), 60, 80);
      }
    }
  }

  TEST_CASE("repeat_grid_cell_with_own_padding") {
    struct Setup {
      bool m_is_repeated;
      bool m_is_background;
      bool m_is_resized;
    };
    for(auto setup : {Setup(false, false, false), Setup(false, false, true),
        Setup(true, false, false), Setup(true, true, false),
        Setup(true, false, true), Setup(true, true, true)}) {
      CAPTURE(setup.m_is_repeated);
      CAPTURE(setup.m_is_background);
      CAPTURE(setup.m_is_resized);
      auto document = Document();
      auto parts = build_parts(document);
      auto bar = NodeId();
      {
        auto transaction = Transaction(document);
        bar = transaction.append(parts.m_artboard,
          make_header("Bar", make_translation(20, 100)), Group());
        auto payload = Group();
        payload.m_padding = Padding(Margins(5, 10, 5, 10), true, true);
        auto card = transaction.append(bar, make_header("Card"), payload);
        transaction.append(
          card, make_header("Background"), make_rectangle_shape(60, 30));
        transaction.append(card, make_header("Dot", make_translation(10, 5)),
          make_rectangle_shape(40, 20));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, bar);
      auto copy = add_instance(history, component, parts.m_artboard, 20, 200);
      if(setup.m_is_resized) {
        history.execute(make_bounds_command(
          document, copy, Rect(0, 0, 120, 30), estimate_text_bounds));
      }
      auto own = document.get(copy).m_children.front();
      if(setup.m_is_background) {
        auto background = document.get(own).m_children.front();
        edit(history, background, make_bounds_command(document, background,
          Rect(0, 0, setup.m_is_resized ? 150 : 90, 30),
          estimate_text_bounds));
      } else {
        edit(history, own, std::make_unique<SetPaddingValueCommand>(
          std::vector{own}, PaddingSide::RIGHT, 40, estimate_text_bounds));
      }
      if(setup.m_is_repeated) {
        auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
          std::make_unique<RepeatGridCommand>(
            document.get(bar).m_children)));
        history.execute(std::make_unique<ResizeRepeatGridCommand>(
          made.get_grid(), Size(220, 30)));
      }
      auto get_cards = [&] (const NodeId& root) {
        auto child = document.get(root).m_children.front();
        return setup.m_is_repeated ?
          document.get(child).m_children : std::vector{child};
      };
      auto require_padding = [&] (const NodeId& root, Margins padding) {
        auto cards = get_cards(root);
        REQUIRE(cards.size() == (setup.m_is_repeated ? 3 : 1));
        for(auto& card : cards) {
          REQUIRE(resolve_node(document, card).get_group()->m_padding->
            m_padding == padding);
          auto& children = document.get(card).m_children;
          auto background = *get_bounds(document, children[0],
            get_world_transform(document, children[0]));
          auto content = *get_bounds(document, children[1],
            get_world_transform(document, children[1]));
          REQUIRE(content.m_x - background.m_x ==
            doctest::Approx(padding.m_left));
          REQUIRE(content.m_y - background.m_y ==
            doctest::Approx(padding.m_top));
          REQUIRE(background.m_width - content.m_width ==
            doctest::Approx(padding.m_left + padding.m_right));
          REQUIRE(background.m_height - content.m_height ==
            doctest::Approx(padding.m_top + padding.m_bottom));
        }
      };
      require_padding(bar, Margins(5, 10, 5, 10));
      require_padding(copy, Margins(5, 40, 5, 10));
      auto card = get_cards(bar).front();
      auto background = document.get(card).m_children.front();
      auto dot = document.get(card).m_children.back();
      history.execute(make_bounds_command(
        document, background, Rect(0, 0, 75, 30), estimate_text_bounds));
      require_padding(bar, Margins(5, 25, 5, 10));
      require_padding(copy, Margins(5, 40, 5, 10));
      history.execute(make_bounds_command(
        document, dot, Rect(0, 0, 44, 20), estimate_text_bounds));
      require_padding(bar, Margins(5, 25, 5, 10));
      require_padding(copy, Margins(5, 40, 5, 10));
      history.execute(std::make_unique<TranslateCommand>(
        std::vector{dot}, Point(3, 0)));
      require_padding(bar, Margins(5, 25, 5, 10));
      require_padding(copy, Margins(5, 40, 5, 10));
      history.execute(std::make_unique<SetPaddingValueCommand>(
        std::vector{card}, PaddingSide::LEFT, 16, estimate_text_bounds));
      require_padding(bar, Margins(5, 25, 5, 16));
      require_padding(copy, Margins(5, 40, 5, 10));
    }
  }

  TEST_CASE("repeat_grid_cell_with_own_text_in_nested_copies") {
    auto document = Document();
    auto parts = build_parts(document);
    auto bar = NodeId();
    auto room = NodeId();
    {
      auto transaction = Transaction(document);
      bar = transaction.append(parts.m_artboard,
        make_header("Bar", make_translation(20, 100)), Group());
      auto payload = Group();
      payload.m_padding = Padding(Margins(5, 10, 5, 10), true, true);
      auto card = transaction.append(bar, make_header("Card"), payload);
      auto text = make_text(u"Main");
      text.m_frame = PositionedFrame();
      auto bounds = estimate_text_bounds(text);
      transaction.append(card, make_header("Background"),
        make_rectangle_shape(bounds.m_width + 20, bounds.m_height + 10));
      transaction.append(card, make_header("Label",
        make_translation(10 - bounds.m_x, 5 - bounds.m_y)), text);
      room = transaction.append(parts.m_artboard,
        make_header("Room", make_translation(20, 200)), Group());
      transaction.append(
        room, make_header("Floor"), make_rectangle_shape(340, 80));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, bar);
    add_instance(history, component, room, 10, 10);
    auto get_card = [&] (const NodeId& root) {
      return document.get(
        find_nested(document, root, component)).m_children.front();
    };
    auto set_text = [&] (const NodeId& root, const std::u16string& value) {
      auto label = document.get(get_card(root)).m_children.back();
      auto text = *resolve_node(document, label).get_text();
      text.m_content = Shared<std::u16string>(value);
      if(!text.m_runs.empty()) {
        text.m_runs.front().m_length = value.size();
      }
      edit(history, label, std::make_unique<EditTextCommand>(label, text));
    };
    set_text(room, u"Longer");
    auto room_component = make_component(history, room);
    auto same = add_instance(history, room_component, parts.m_artboard, 400, 0);
    auto own =
      add_instance(history, room_component, parts.m_artboard, 400, 200);
    set_text(own, u"The longest");
    auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(document.get(bar).m_children)));
    auto& repeat = *document.get(made.get_grid()).get_group()->m_repeat_grid;
    history.execute(std::make_unique<ResizeRepeatGridCommand>(
      made.get_grid(), Size(3 * repeat.m_cell_size.m_width +
        2 * repeat.m_column_spacing, repeat.m_cell_size.m_height)));
    auto original = resolve_node(document,
      document.get(get_card(bar)).m_children.front()).get_group()->
        m_padding->m_padding;
    auto require_cards = [&] (Margins growth) {
      for(auto& root : {bar, room, same, own}) {
        auto& cards = document.get(get_card(root)).m_children;
        REQUIRE(cards.size() == 3);
        for(auto& card : cards) {
          auto& padding =
            resolve_node(document, card).get_group()->m_padding->m_padding;
          REQUIRE(padding.m_left ==
            doctest::Approx(original.m_left + growth.m_left));
          REQUIRE(padding.m_right ==
            doctest::Approx(original.m_right + growth.m_right));
          auto& children = document.get(card).m_children;
          auto background = *get_bounds(document, children[0],
            get_world_transform(document, children[0]));
          auto content = *get_bounds(document, children[1],
            get_world_transform(document, children[1]));
          REQUIRE(content.m_x - background.m_x ==
            doctest::Approx(padding.m_left));
          REQUIRE(background.m_width - content.m_width ==
            doctest::Approx(padding.m_left + padding.m_right));
        }
      }
    };
    require_cards(Margins(0, 0, 0, 0));
    for(auto index : {0, 1}) {
      auto card = document.get(get_card(bar)).m_children[index];
      auto background = document.get(card).m_children.front();
      auto label = document.get(card).m_children.back();
      history.execute(std::make_unique<TranslateCommand>(
        std::vector{label}, Point(7, 0)));
      require_cards(Margins(0, 0, 0, 0));
      auto bounds = *get_local_bounds(
        document, background, BoundsType::GEOMETRY, estimate_text_bounds);
      bounds.m_width += 10;
      history.execute(make_bounds_command(
        document, background, bounds, estimate_text_bounds));
      require_cards(Margins(0, 10, 0, 0));
      REQUIRE(history.undo());
      REQUIRE(history.undo());
      require_cards(Margins(0, 0, 0, 0));
    }
  }

  TEST_CASE("repeat_grid_of_layer_placed_by_copies") {
    enum class Kind { PLAIN, STACKED, PADDED, ROTATED, SCALED };
    for(auto kind : {Kind::PLAIN, Kind::STACKED, Kind::PADDED, Kind::ROTATED,
        Kind::SCALED}) {
      auto document = Document();
      auto parts = build_parts(document);
      auto shelf = NodeId();
      {
        auto transaction = Transaction(document);
        shelf = transaction.append(parts.m_artboard,
          make_header("Shelf", make_translation(20, 100)), Group());
        transaction.append(
          shelf, make_header("Mat"), make_rectangle_shape(300, 200));
        auto transform = make_translation(30, 40);
        if(kind == Kind::ROTATED) {
          transform = transform * make_rotation(0.5);
        } else if(kind == Kind::SCALED) {
          transform = transform * make_scale(1.5, 1.5);
        }
        auto payload = Group();
        if(kind == Kind::STACKED) {
          payload.m_stack = Stack();
        } else if(kind == Kind::PADDED) {
          payload.m_padding = Padding(Margins(6, 8, 6, 8), true, true);
        }
        auto card =
          transaction.append(shelf, make_header("Card", transform), payload);
        transaction.append(card, make_header("Sheet", make_translation(10, 15)),
          make_rectangle_shape(56, 32));
        transaction.append(card, make_header("Dot", kind == Kind::STACKED ?
          make_translation(10, 47) : make_translation(18, 21)),
          make_rectangle_shape(40, 20));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, shelf);
      auto command = history.execute(std::make_unique<AddStateCommand>(
        component, "Hover State", StateKind::HOVER));
      auto hover = static_cast<const AddStateCommand&>(*command).get_state();
      history.execute(std::make_unique<SetInstanceStateCommand>(
        std::vector{shelf}, component));
      auto add = [&] (double y) {
        return add_instance(history, component, parts.m_artboard, 400, y);
      };
      auto same = add(0);
      auto real = add(250);
      auto referenced = add(500);
      auto moved = add(750);
      auto hovered = add(1000);
      auto place = [&] (const NodeId& root, Point offset, bool is_real) {
        auto transaction = Transaction(document);
        auto card = document.get(root).m_children[1];
        auto transform = make_translation(offset.m_x, offset.m_y) *
          get_transform(document, card);
        if(is_real) {
          materialize_reference(document, transaction, card);
        }
        if(auto reference = document.get(card).get_reference()) {
          auto placed = *reference;
          placed.m_transform = transform;
          transaction.replace_payload(card, placed);
        } else {
          auto header = document.get(card).m_header;
          header.m_transform = transform;
          transaction.replace_header(header);
        }
        transaction.commit();
      };
      auto tree = document.get_resources().m_components.at(component).
        m_states.front().m_tree;
      place(real, Point(100, 50), true);
      place(referenced, Point(50, 20), false);
      place(tree, Point(20, 80), false);
      history.execute(std::make_unique<TranslateCommand>(
        std::vector{document.get(moved).m_children[1]}, Point(15, 25)));
      history.execute(std::make_unique<SetInstanceStateCommand>(
        std::vector{hovered}, hover));
      auto stored = NodeId();
      {
        auto transaction = Transaction(document);
        stored = transaction.insert_root(make_header("Shelf"), Group());
        auto group = *document.get(same).get_group();
        auto record = ComponentState();
        record.m_id = hover;
        record.m_name = "Shelf";
        record.m_tree = stored;
        record.m_size = get_role(document, hovered).m_size;
        for(auto& child : document.get(tree).m_children) {
          record.m_sync_map.emplace(transaction.append(
            stored, make_header(""), Reference(child)), child);
        }
        group.m_component_instance->m_states.push_back(record);
        transaction.replace_payload(same, group);
        transaction.commit();
      }
      place(stored, Point(70, 10), true);
      auto get_places = [&] {
        auto places = std::vector<Rect>();
        for(auto& root :
            {shelf, same, real, referenced, moved, stored, hovered}) {
          auto layer = document.get(root).m_children[1];
          while(!document.get(layer).m_children.empty()) {
            layer = document.get(layer).m_children.front();
          }
          places.push_back(*get_bounds(
            document, layer, get_world_transform(document, layer)));
        }
        return places;
      };
      auto require_places = [&] (const std::vector<Rect>& expected) {
        auto places = get_places();
        REQUIRE(places.size() == expected.size());
        for(auto i = std::size_t(0); i != places.size(); ++i) {
          REQUIRE(places[i].m_x == doctest::Approx(expected[i].m_x));
          REQUIRE(places[i].m_y == doctest::Approx(expected[i].m_y));
          REQUIRE(places[i].m_width == doctest::Approx(expected[i].m_width));
          REQUIRE(places[i].m_height == doctest::Approx(expected[i].m_height));
        }
      };
      auto places = get_places();
      require_undoable(history, std::make_unique<RepeatGridCommand>(
        std::vector{document.get(shelf).m_children[1]}));
      require_places(places);
      for(auto& root :
          {shelf, same, real, referenced, moved, stored, hovered}) {
        auto& children = document.get(root).m_children;
        REQUIRE(children.size() == 2);
        auto shown = *get_bounds(document, children[1],
          get_world_transform(document, children[1]));
        auto original = *get_bounds(document, document.get(children[1]).
          m_children.front(), get_world_transform(document,
          document.get(children[1]).m_children.front()));
        REQUIRE(shown.m_x == doctest::Approx(original.m_x));
        REQUIRE(shown.m_y == doctest::Approx(original.m_y));
      }
      require_xd_form(document);
    }
  }

  TEST_CASE("repeat_grid_of_layer_placed_by_nested_copies") {
    enum class Kind { PLAIN, STACKED, PADDED };
    for(auto round = 0; round != 6; ++round) {
      auto kind = static_cast<Kind>(round % 3);
      auto is_reversed = round >= 3;
      auto document = Document();
      if(is_reversed) {
        auto transaction = Transaction(document);
        auto fillers = std::vector<NodeId>();
        for(auto i = 0; i != 2000; ++i) {
          fillers.push_back(transaction.append(
            NodeId(), make_header("Filler"), make_rectangle_shape(1, 1)));
        }
        for(auto& filler : fillers) {
          transaction.remove(filler);
        }
        transaction.commit();
      }
      auto parts = build_parts(document);
      auto shelf = NodeId();
      auto room = NodeId();
      auto house = NodeId();
      {
        auto transaction = Transaction(document);
        shelf = transaction.append(parts.m_artboard,
          make_header("Shelf", make_translation(20, 100)), Group());
        transaction.append(
          shelf, make_header("Mat"), make_rectangle_shape(300, 200));
        auto payload = Group();
        if(kind == Kind::STACKED) {
          payload.m_stack = Stack();
        } else if(kind == Kind::PADDED) {
          payload.m_padding = Padding(Margins(6, 8, 6, 8), true, true);
        }
        auto card = transaction.append(
          shelf, make_header("Card", make_translation(30, 40)), payload);
        transaction.append(card, make_header("Sheet", make_translation(
          10, kind == Kind::STACKED ? 35 : 15)), make_rectangle_shape(56, 32));
        transaction.append(card, make_header("Dot", kind == Kind::STACKED ?
          make_translation(10, 15) : make_translation(18, 21)),
          make_rectangle_shape(40, 20));
        room = transaction.append(parts.m_artboard,
          make_header("Room", make_translation(20, 400)), Group());
        transaction.append(
          room, make_header("Floor"), make_rectangle_shape(340, 240));
        house = transaction.append(parts.m_artboard,
          make_header("House", make_translation(20, 700)), Group());
        transaction.append(
          house, make_header("Lawn"), make_rectangle_shape(400, 300));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto shelf_component = make_component(history, shelf);
      auto main_shelf = add_instance(history, shelf_component, room, 10, 10);
      history.execute(std::make_unique<TranslateCommand>(
        std::vector{document.get(main_shelf).m_children[1]}, Point(60, 30)));
      auto component = make_component(history, room);
      auto command = history.execute(std::make_unique<AddStateCommand>(
        component, "Hover State", StateKind::HOVER));
      auto hover = static_cast<const AddStateCommand&>(*command).get_state();
      history.execute(std::make_unique<SetInstanceStateCommand>(
        std::vector{room}, component));
      auto add = [&] (double y) {
        return add_instance(history, component, parts.m_artboard, 400, y);
      };
      auto get_card = [&] (const NodeId& root) {
        return document.get(
          find_nested(document, root, shelf_component)).m_children[1];
      };
      auto same = add(0);
      auto real = add(250);
      auto third = add(500);
      auto hovered = add(750);
      auto placed_in_hover = add(1000);
      add_instance(history, component, house, 20, 20);
      auto house_component = make_component(history, house);
      auto house_same = add_instance(
        history, house_component, parts.m_artboard, 900, 0);
      auto house_third = add_instance(
        history, house_component, parts.m_artboard, 900, 400);
      auto& entry = document.get_resources().m_components.at(component);
      auto master = entry.m_master;
      auto tree = entry.m_states.front().m_tree;
      REQUIRE(document.get(get_card(master)).get_group());
      REQUIRE(document.get(get_card(same)).get_reference());
      history.execute(std::make_unique<MaterializeCommand>(get_card(real)));
      REQUIRE(document.get(get_card(real)).get_group());
      for(auto& instance : {hovered, placed_in_hover}) {
        history.execute(std::make_unique<SetInstanceStateCommand>(
          std::vector{instance}, hover));
      }
      for(auto& instance : {third, placed_in_hover, house_third}) {
        history.execute(std::make_unique<TranslateCommand>(
          std::vector{get_card(instance)}, Point(-25, 45)));
      }
      auto stored = NodeId();
      {
        auto transaction = Transaction(document);
        stored = transaction.insert_root(make_header("Room"), Group());
        auto mapping = std::unordered_map<NodeId, NodeId>();
        for(auto& child : document.get(placed_in_hover).m_children) {
          clone_subtree(document, transaction, child, stored,
            document.get(stored).m_children.size(), mapping);
        }
        auto& role = get_role(document, placed_in_hover);
        auto record = ComponentState();
        record.m_id = hover;
        record.m_name = "Room";
        record.m_tree = stored;
        record.m_size = role.m_size;
        for(auto& entry : role.m_sync_map) {
          if(auto copy = mapping.find(entry.first); copy != mapping.end()) {
            record.m_sync_map.emplace(copy->second, entry.second);
          }
        }
        auto group = *document.get(same).get_group();
        group.m_component_instance->m_states.push_back(record);
        transaction.replace_payload(same, group);
        transaction.commit();
      }
      auto house_master =
        document.get_resources().m_components.at(house_component).m_master;
      auto roots = std::vector{room, master, tree, same, real, third, hovered,
        placed_in_hover, stored, house, house_master, house_same, house_third};
      auto get_places = [&] {
        auto places = std::vector<Rect>();
        for(auto& root : roots) {
          auto layer = get_card(root);
          while(!document.get(layer).m_children.empty()) {
            layer = document.get(layer).m_children.front();
          }
          places.push_back(*get_bounds(
            document, layer, get_world_transform(document, layer)));
        }
        return places;
      };
      auto places = get_places();
      require_undoable(history, std::make_unique<RepeatGridCommand>(
        std::vector{document.get(shelf).m_children[1]}));
      auto shown = get_places();
      for(auto i = std::size_t(0); i != roots.size(); ++i) {
        CAPTURE(round);
        CAPTURE(i);
        REQUIRE(shown[i].m_x == doctest::Approx(places[i].m_x));
        REQUIRE(shown[i].m_y == doctest::Approx(places[i].m_y));
        auto grid = get_card(roots[i]);
        REQUIRE(resolve_node(document, grid).get_group()->m_repeat_grid);
        auto cell = document.get(grid).m_children.front();
        auto bounds = get_bounds(
          document, grid, get_world_transform(document, grid));
        auto cell_bounds = get_bounds(
          document, cell, get_world_transform(document, cell));
        REQUIRE(bounds->m_x == doctest::Approx(cell_bounds->m_x));
        REQUIRE(bounds->m_y == doctest::Approx(cell_bounds->m_y));
      }
      for(auto& root :
          {same, real, hovered, house, house_master, house_same}) {
        auto expected = root == hovered ? tree : master;
        for(auto grid = std::pair(get_card(root), get_card(expected));;
            grid = std::pair(document.get(grid.first).m_children.front(),
            document.get(grid.second).m_children.front())) {
          CAPTURE(round);
          REQUIRE(get_transform(document, grid.first) ==
            get_transform(document, grid.second));
          if(auto reference = document.get(grid.first).get_reference()) {
            REQUIRE(!reference->m_transform);
          }
          if(document.get(grid.first).m_children.empty()) {
            break;
          }
        }
      }
      require_xd_form(document);
      auto main_card = get_card(room);
      history.execute(std::make_unique<TranslateCommand>(
        std::vector{main_card}, Point(7, 9)));
      auto moved = get_places();
      for(auto i : {0, 1, 3, 4, 9, 10, 11}) {
        CAPTURE(round);
        CAPTURE(i);
        REQUIRE(moved[i].m_x == doctest::Approx(places[i].m_x + 7));
        REQUIRE(moved[i].m_y == doctest::Approx(places[i].m_y + 9));
      }
      require_xd_form(document);
    }
  }

  TEST_CASE("cells_added_to_repeat_grid_of_copies") {
    auto document = Document();
    auto parts = build_parts(document);
    auto badge = NodeId();
    auto board = NodeId();
    auto card = NodeId();
    auto room = NodeId();
    {
      auto transaction = Transaction(document);
      badge = transaction.append(parts.m_artboard,
        make_header("Badge", make_translation(5, 5)), Group());
      transaction.append(badge, make_header("Dot"), make_rectangle_shape(6, 6));
      board = transaction.append(parts.m_artboard,
        make_header("Board", make_translation(20, 100)), Group());
      transaction.append(
        board, make_header("Mat"), make_rectangle_shape(300, 200));
      card = transaction.append(
        board, make_header("Card", make_translation(10, 12)), Group());
      transaction.append(
        card, make_header("Box"), make_rectangle_shape(50, 30));
      transaction.append(card, make_header("Label", make_translation(4, 4)),
        make_text(u"Main"));
      transaction.append(card, make_header("Pin", make_translation(40, 2)),
        make_rectangle_shape(4, 4));
      room = transaction.append(parts.m_artboard,
        make_header("Room", make_translation(20, 400)), Group());
      transaction.append(
        room, make_header("Floor"), make_rectangle_shape(340, 240));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto badge_component = make_component(history, badge);
    add_instance(history, badge_component, card, 30, 20);
    auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{card})));
    auto grid = made.get_grid();
    auto repeat = *document.get(grid).get_group()->m_repeat_grid;
    auto cell = repeat.m_cell_size;
    auto pitch = Point(cell.m_width + repeat.m_column_spacing,
      cell.m_height + repeat.m_row_spacing);
    history.execute(std::make_unique<ResizeRepeatGridCommand>(
      grid, Size(pitch.m_x + cell.m_width, cell.m_height)));
    auto component = make_component(history, board);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto hover = static_cast<const AddStateCommand&>(*command).get_state();
    auto get_cells = [&] (const NodeId& root) {
      return document.get(document.get(
        find_nested(document, root, component)).m_children.back()).m_children;
    };
    auto find_layer = [&] (const NodeId& cell, std::string_view name) {
      auto pending = std::vector{cell};
      while(!pending.empty()) {
        auto id = pending.back();
        pending.pop_back();
        if(resolve_node(document, id).m_header.m_name == name) {
          return id;
        }
        auto& children = document.get(id).m_children;
        pending.insert(pending.end(), children.begin(), children.end());
      }
      return NodeId();
    };
    auto set_text = [&] (const NodeId& cell, const std::u16string& value) {
      auto label = find_layer(cell, "Label");
      auto text = *resolve_node(document, label).get_text();
      text.m_content = Shared<std::u16string>(value);
      if(!text.m_runs.empty()) {
        text.m_runs.front().m_length = value.size();
      }
      edit(history, label, std::make_unique<EditTextCommand>(label, text));
    };
    set_text(get_cells(board).front(), u"Hover");
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{board}, component));
    add_instance(history, component, room, 10, 10);
    auto room_component = make_component(history, room);
    auto same = add_instance(history, component, parts.m_artboard, 400, 0);
    auto own = add_instance(history, component, parts.m_artboard, 400, 250);
    auto hovered = add_instance(history, component, parts.m_artboard, 400, 500);
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{hovered}, hover));
    auto house =
      add_instance(history, room_component, parts.m_artboard, 800, 0);
    for(auto& root : {own, house}) {
      set_text(get_cells(root)[0], u"First");
      set_text(get_cells(root)[1], u"Second");
      auto dot = find_layer(get_cells(root)[1], "Dot");
      edit(history, dot,
        std::make_unique<SetOpacityCommand>(std::vector{dot}, 0.5));
      auto pin = find_layer(get_cells(root)[1], "Pin");
      edit(history, pin,
        std::make_unique<DeleteCommand>(std::vector{pin}));
      auto label = find_layer(get_cells(root)[0], "Label");
      edit(history, label,
        std::make_unique<TranslateCommand>(std::vector{label}, Point(3, 5)));
    }
    require_undoable(history, std::make_unique<ResizeRepeatGridCommand>(
      grid, Size(2 * pitch.m_x + cell.m_width, pitch.m_y + cell.m_height)));
    auto require_cells = [&] (const NodeId& root, std::u16string_view first,
        std::u16string_view second, bool is_own) {
      auto cells = get_cells(root);
      REQUIRE(cells.size() == 6);
      auto start = get_world_transform(document, cells.front());
      for(auto i = std::size_t(0); i != cells.size(); ++i) {
        CAPTURE(i);
        auto is_first = i % 3 == 0;
        auto label = find_layer(cells[i], "Label");
        REQUIRE(*resolve_node(document, label).get_text()->m_content ==
          (is_first ? first : second));
        auto place = get_world_transform(document, label);
        auto shift = is_own ? Point(3, 5) : Point(0, 0);
        REQUIRE(place.m_tx - start.m_tx == doctest::Approx(
          4 + shift.m_x + static_cast<double>(i % 3) * pitch.m_x));
        REQUIRE(place.m_ty - start.m_ty == doctest::Approx(
          4 + shift.m_y + (i < 3 ? 0 : pitch.m_y)));
        auto dot = find_layer(cells[i], "Dot");
        REQUIRE(resolve_node(document, dot).m_header.m_opacity ==
          (is_own && !is_first ? 0.5 : 1));
        REQUIRE(find_layer(cells[i], "Pin").is_nil() == is_own);
      }
    };
    require_cells(board, u"Main", u"Main", false);
    require_cells(same, u"Main", u"Main", false);
    require_cells(own, u"First", u"Second", true);
    require_cells(hovered, u"Hover", u"Main", false);
    require_cells(room, u"Main", u"Main", false);
    require_cells(house, u"First", u"Second", true);
    require_xd_form(document);
    auto box = find_layer(get_cells(board).back(), "Box");
    edit(history, box, make_fill(box, make_color(10, 20, 30)));
    for(auto& root : {board, same, own, hovered, room, house}) {
      for(auto& cell : get_cells(root)) {
        REQUIRE(get_fill(document, find_layer(cell, "Box")) ==
          make_color(10, 20, 30));
      }
    }
    require_cells(own, u"First", u"Second", true);
    require_cells(house, u"First", u"Second", true);
    history.execute(std::make_unique<ResizeRepeatGridCommand>(
      grid, cell));
    REQUIRE(get_cells(own).size() == 1);
    history.execute(std::make_unique<ResizeRepeatGridCommand>(
      grid, Size(2 * pitch.m_x + cell.m_width, pitch.m_y + cell.m_height)));
    for(auto& root : {own, house}) {
      REQUIRE(get_cells(root).size() == 6);
      for(auto& cell : get_cells(root)) {
        REQUIRE(*resolve_node(document, find_layer(cell, "Label")).
          get_text()->m_content == u"First");
        REQUIRE(find_layer(cell, "Pin").is_nil());
      }
    }
    require_xd_form(document);
  }

  TEST_CASE("repeat_grid_within_cells_resized_in_copy_and_main") {
    for(auto variant : {0, 1, 2, 3}) {
      auto index = variant % 2;
      auto is_stored = variant / 2 != 0;
      CAPTURE(index);
      CAPTURE(is_stored);
      auto document = Document();
      auto parts = build_parts(document);
      auto row = NodeId();
      auto cell = NodeId();
      {
        auto transaction = Transaction(document);
        row = transaction.append(parts.m_artboard,
          make_header("Row", make_translation(20, 100)), Group());
        cell = transaction.append(row, make_header("Cell"), Group());
        transaction.append(
          cell, make_header("Mat"), make_rectangle_shape(40, 40));
        transaction.append(cell, make_header("Dot", make_translation(4, 4)),
          make_rectangle_shape(6, 6));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto repeat = [&] (const NodeId& id, Size size) {
        auto grid = dynamic_cast<const RepeatGridCommand&>(*history.execute(
          std::make_unique<RepeatGridCommand>(std::vector{id}))).get_grid();
        history.execute(
          std::make_unique<ResizeRepeatGridCommand>(grid, size));
        return grid;
      };
      repeat(repeat(cell, Size(100, 40)), Size(100, 100));
      auto component = make_component(history, row);
      auto copy = add_instance(history, component, parts.m_artboard, 10, 10);
      auto get_grids = [&] (const NodeId& root) {
        auto grids = std::vector<NodeId>();
        auto& cells =
          document.get(document.get(root).m_children.front()).m_children;
        for(auto& cell : cells) {
          grids.push_back(document.get(cell).m_children.front());
        }
        return grids;
      };
      auto grid = get_grids(copy).front();
      history.execute(make_instance_edit(document, std::vector{grid},
        std::make_unique<ResizeRepeatGridCommand>(grid, Size(160, 40))));
      require_xd_form(document);
      if(is_stored) {
        auto state = static_cast<const AddStateCommand&>(*history.execute(
          std::make_unique<AddStateCommand>(
            component, "Hover State", StateKind::HOVER))).get_state();
        history.execute(std::make_unique<SetInstanceStateCommand>(
          std::vector{row}, component));
        history.execute(std::make_unique<SetInstanceStateCommand>(
          std::vector{copy}, state));
        require_xd_form(document);
      }
      grid = get_grids(row)[index];
      history.execute(make_instance_edit(document, std::vector{grid},
        std::make_unique<ResizeRepeatGridCommand>(grid, Size(100, 100))));
      require_xd_form(document);
      history.undo();
      require_xd_form(document);
      history.redo();
      require_xd_form(document);
    }
  }

  TEST_CASE("duplicated_nested_copy_with_own_cells") {
    for(auto variant : {0, 1, 2, 3}) {
      auto index = variant % 2;
      auto is_outer = variant / 2 != 0;
      CAPTURE(index);
      CAPTURE(is_outer);
      auto document = Document();
      auto parts = build_parts(document);
      auto row = NodeId();
      auto cell = NodeId();
      auto board = NodeId();
      {
        auto transaction = Transaction(document);
        row = transaction.append(parts.m_artboard,
          make_header("Row", make_translation(20, 100)), Group());
        cell = transaction.append(row, make_header("Cell"), Group());
        transaction.append(
          cell, make_header("Mat"), make_rectangle_shape(40, 40));
        board = transaction.append(parts.m_artboard,
          make_header("Board", make_translation(20, 300)), Group());
        transaction.append(
          board, make_header("Floor"), make_rectangle_shape(300, 200));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto grid = dynamic_cast<const RepeatGridCommand&>(*history.execute(
        std::make_unique<RepeatGridCommand>(std::vector{cell}))).get_grid();
      history.execute(
        std::make_unique<ResizeRepeatGridCommand>(grid, Size(160, 40)));
      auto component = make_component(history, row);
      add_instance(history, component, board, 10, 10);
      auto outer = make_component(history, board);
      auto copy = add_instance(history, outer, parts.m_artboard, 20, 600);
      auto inner = find_nested(document, board, component);
      auto get_cells = [&] (const NodeId& instance) {
        return document.get(
          document.get(instance).m_children.front()).m_children;
      };
      auto own_grid = document.get(inner).m_children.front();
      history.execute(make_instance_edit(document, std::vector{own_grid},
        std::make_unique<ResizeRepeatGridCommand>(own_grid, Size(40, 100))));
      auto set_opacity = [&] (const NodeId& instance, double opacity) {
        auto mat = document.get(get_cells(instance).front()).m_children[0];
        history.execute(make_instance_edit(document, std::vector{mat},
          std::make_unique<SetOpacityCommand>(std::vector{mat}, opacity)));
      };
      set_opacity(inner, 0.5);
      auto nested = find_nested(document, copy, component);
      auto edit = make_instance_edit(document, std::vector{nested},
        std::make_unique<DuplicateCommand>(
          std::vector{nested}, Point(0, 110)));
      history.execute(std::move(edit));
      nested = document.get(copy).m_children[1];
      auto duplicate = document.get(copy).m_children[2];
      auto require_layers = [&] (std::size_t main_count,
          std::size_t nested_count, std::size_t duplicate_count) {
        auto require_cells = [&] (const NodeId& instance, std::size_t cells,
            std::size_t count) {
          REQUIRE(get_cells(instance).size() == cells);
          for(auto& cell : get_cells(instance)) {
            REQUIRE(document.get(cell).m_children.size() == count);
          }
        };
        require_cells(row, 3, main_count);
        require_cells(inner, 2, nested_count);
        require_cells(nested, 2, nested_count);
        require_cells(duplicate, 2, duplicate_count);
        require_xd_form(document);
      };
      require_layers(1, 1, 1);
      auto target = get_cells(is_outer ? inner : row)[index];
      history.execute(make_instance_edit(document, std::vector{target},
        std::make_unique<InsertNodeCommand>("Rectangle", target,
          make_header("Pin", make_translation(20, 8)),
          make_rectangle_shape(5, 5))));
      auto main_count = is_outer ? 1 : 2;
      require_layers(main_count, 2, main_count);
      history.undo();
      require_layers(1, 1, 1);
      history.redo();
      require_layers(main_count, 2, main_count);
      set_opacity(row, 0.25);
      for(auto& instance : {inner, nested, duplicate}) {
        auto mat = document.get(get_cells(instance).front()).m_children[0];
        REQUIRE(resolve_node(document, mat).m_header.m_opacity == 0.5);
      }
    }
  }

  TEST_CASE("repeat_grid_within_cells_completed_in_copy") {
    for(auto variant : {0, 1, 2, 3}) {
      auto index = variant % 2;
      auto is_widened = variant / 2 != 0;
      CAPTURE(index);
      CAPTURE(is_widened);
      auto document = Document();
      auto parts = build_parts(document);
      auto row = NodeId();
      auto cell = NodeId();
      {
        auto transaction = Transaction(document);
        row = transaction.append(parts.m_artboard,
          make_header("Row", make_translation(20, 100)), Group());
        cell = transaction.append(row, make_header("Cell"), Group());
        transaction.append(
          cell, make_header("Mat"), make_rectangle_shape(40, 40));
        transaction.append(cell, make_header("Dot", make_translation(4, 4)),
          make_rectangle_shape(6, 6));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto repeat = [&] (const NodeId& id, Size size) {
        auto grid = dynamic_cast<const RepeatGridCommand&>(*history.execute(
          std::make_unique<RepeatGridCommand>(std::vector{id}))).get_grid();
        history.execute(
          std::make_unique<ResizeRepeatGridCommand>(grid, size));
        return grid;
      };
      auto flip = [&] (Size size) {
        return is_widened ? Size(size.m_height, size.m_width) : size;
      };
      repeat(repeat(cell, flip(Size(100, 40))), Size(220, 220));
      auto component = make_component(history, row);
      auto copy = add_instance(history, component, parts.m_artboard, 10, 10);
      auto get_grids = [&] (const NodeId& root) {
        auto grids = std::vector<NodeId>();
        auto& cells =
          document.get(document.get(root).m_children.front()).m_children;
        for(auto& cell : cells) {
          grids.push_back(document.get(cell).m_children.front());
        }
        return grids;
      };
      auto require_cells = [&] (
          const NodeId& root, int columns, int rows) {
        if(is_widened) {
          std::swap(columns, rows);
        }
        REQUIRE(get_grids(root).size() > 1);
        for(auto& grid : get_grids(root)) {
          auto& node = resolve_node(document, grid);
          auto& repeat_grid = *node.get_group()->m_repeat_grid;
          REQUIRE(repeat_grid.m_column_count == columns);
          REQUIRE(repeat_grid.m_row_count == rows);
          REQUIRE(node.m_children.size() == columns * rows);
          for(auto i = 0; i != columns * rows; ++i) {
            REQUIRE(get_transform(document, node.m_children[i]) ==
              make_translation(60 * (i % columns), 60 * (i / columns)));
          }
        }
      };
      auto grid = get_grids(copy)[0];
      history.execute(make_instance_edit(document, std::vector{grid},
        std::make_unique<ResizeRepeatGridCommand>(
          grid, flip(Size(160, 40)))));
      require_cells(row, 2, 1);
      require_cells(copy, 3, 1);
      history.execute(std::make_unique<ResizeRepeatGridCommand>(
        get_grids(row)[index], flip(Size(100, 100))));
      require_cells(row, 2, 2);
      require_cells(copy, 3, 2);
      require_xd_form(document);
      history.undo();
      require_cells(row, 2, 1);
      require_cells(copy, 3, 1);
      history.redo();
      require_cells(row, 2, 2);
      require_cells(copy, 3, 2);
    }
  }

  TEST_CASE("cell_within_three_repeat_grids") {
    for(auto variant : {0, 1, 2, 3}) {
      auto is_in_copy = variant % 2 != 0;
      auto is_resized = variant / 2 != 0;
      CAPTURE(is_in_copy);
      CAPTURE(is_resized);
      auto document = Document();
      auto parts = build_parts(document);
      auto row = NodeId();
      auto grid = NodeId();
      {
        auto transaction = Transaction(document);
        row = transaction.append(parts.m_artboard,
          make_header("Row", make_translation(20, 100)), Group());
        grid = transaction.append(row, make_header("Cell"), Group());
        transaction.append(
          grid, make_header("Mat"), make_rectangle_shape(40, 40));
        transaction.append(grid, make_header("Dot", make_translation(4, 4)),
          make_rectangle_shape(6, 6));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      for(auto& size : {Size(100, 40), Size(100, 100), Size(220, 100)}) {
        grid = dynamic_cast<const RepeatGridCommand&>(*history.execute(
          std::make_unique<RepeatGridCommand>(std::vector{grid}))).get_grid();
        history.execute(
          std::make_unique<ResizeRepeatGridCommand>(grid, size));
      }
      auto component = make_component(history, row);
      auto copy = add_instance(history, component, parts.m_artboard, 10, 10);
      auto get_cells = [&] (const NodeId& root) {
        auto cells = std::vector{document.get(root).m_children.front()};
        for(auto i = 0; i != 3; ++i) {
          auto grids = std::exchange(cells, std::vector<NodeId>());
          for(auto& grid : grids) {
            for(auto& cell : document.get(grid).m_children) {
              cells.push_back(
                i == 2 ? cell : document.get(cell).m_children.front());
            }
          }
        }
        return cells;
      };
      auto count = std::size_t(8);
      if(is_resized) {
        auto own = document.get(copy).m_children.front();
        history.execute(make_instance_edit(document, std::vector{own},
          std::make_unique<ResizeRepeatGridCommand>(own, Size(340, 100))));
        count = 12;
      }
      auto require_layers = [&] (
          std::size_t main_layers, std::size_t layers) {
        REQUIRE(get_cells(row).size() == 8);
        for(auto& cell : get_cells(row)) {
          REQUIRE(document.get(cell).m_children.size() == main_layers);
        }
        REQUIRE(get_cells(copy).size() == count);
        for(auto& cell : get_cells(copy)) {
          REQUIRE(document.get(cell).m_children.size() == layers);
        }
        require_xd_form(document);
      };
      require_layers(2, 2);
      auto target = get_cells(is_in_copy ? copy : row)[1];
      history.execute(make_instance_edit(document, std::vector{target},
        std::make_unique<InsertNodeCommand>("Rectangle", target,
          make_header("Pin", make_translation(20, 8)),
          make_rectangle_shape(5, 5))));
      auto main_layers = is_in_copy ? 2 : 3;
      require_layers(main_layers, 3);
      history.undo();
      require_layers(2, 2);
      history.redo();
      require_layers(main_layers, 3);
    }
  }

  TEST_CASE("layers_grouped_in_cells_of_copy") {
    for(auto variant : {0, 1, 2, 3}) {
      auto index = variant % 2;
      auto is_changed = variant / 2 != 0;
      CAPTURE(index);
      CAPTURE(is_changed);
      auto document = Document();
      auto parts = build_parts(document);
      auto row = NodeId();
      auto cell = NodeId();
      {
        auto transaction = Transaction(document);
        row = transaction.append(parts.m_artboard,
          make_header("Row", make_translation(20, 100)), Group());
        cell = transaction.append(row, make_header("Cell"), Group());
        for(auto i = 0; i != 3; ++i) {
          transaction.append(cell,
            make_header("Dot", make_translation(15 * i, 0)),
            make_rectangle_shape(10, 10));
        }
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto grid = dynamic_cast<const RepeatGridCommand&>(*history.execute(
        std::make_unique<RepeatGridCommand>(std::vector{cell}))).get_grid();
      history.execute(
        std::make_unique<ResizeRepeatGridCommand>(grid, Size(160, 10)));
      auto component = make_component(history, row);
      auto copy = add_instance(history, component, parts.m_artboard, 10, 10);
      auto cells =
        document.get(document.get(copy).m_children.front()).m_children;
      REQUIRE(cells.size() == 3);
      auto layers = document.get(cells[index]).m_children;
      if(is_changed) {
        history.execute(make_instance_edit(document, std::vector{layers[1]},
          std::make_unique<SetOpacityCommand>(std::vector{layers[1]}, 0.5)));
      }
      history.execute(make_instance_edit(document,
        std::vector{layers[0], layers[1]}, std::make_unique<GroupCommand>(
          std::vector{layers[0], layers[1]})));
      auto require_layers = [&] {
        auto& sync_map =
          document.get(copy).get_group()->m_component_instance->m_sync_map;
        for(auto& cell : cells) {
          auto& children = document.get(cell).m_children;
          REQUIRE(children.size() == 2);
          REQUIRE(sync_map.contains(children.back()));
          auto& grouped = document.get(children.front()).m_children;
          REQUIRE(grouped.size() == 2);
          for(auto& layer : grouped) {
            REQUIRE(!sync_map.contains(layer));
            REQUIRE(!document.get(layer).get_reference());
          }
        }
      };
      require_layers();
      auto main_layers =
        document.get(document.get(grid).m_children.front()).m_children;
      history.execute(
        std::make_unique<DeleteCommand>(std::vector{main_layers[1]}));
      REQUIRE(document.get(
        document.get(grid).m_children.back()).m_children.size() == 2);
      require_layers();
      history.undo();
      require_layers();
      history.undo();
      for(auto& cell : cells) {
        REQUIRE(document.get(cell).m_children.size() == 3);
      }
      history.redo();
      require_layers();
    }
  }

  TEST_CASE("edited_cell_of_main_missing_from_repeat_grid_of_copy") {
    for(auto variant : {0, 1, 2, 3}) {
      auto is_nested = variant % 2 != 0;
      auto index = variant / 2;
      CAPTURE(is_nested);
      CAPTURE(index);
      auto document = Document();
      auto parts = build_parts(document);
      auto row = NodeId();
      auto cell = NodeId();
      auto board = NodeId();
      {
        auto transaction = Transaction(document);
        row = transaction.append(parts.m_artboard,
          make_header("Row", make_translation(20, 100)), Group());
        cell = transaction.append(row, make_header("Cell"), Group());
        transaction.append(
          cell, make_header("Mat"), make_rectangle_shape(40, 40));
        transaction.append(cell, make_header("Dot", make_translation(4, 4)),
          make_rectangle_shape(6, 6));
        board = transaction.append(parts.m_artboard,
          make_header("Board", make_translation(20, 300)), Group());
        transaction.append(
          board, make_header("Floor"), make_rectangle_shape(300, 200));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto grid = dynamic_cast<const RepeatGridCommand&>(*history.execute(
        std::make_unique<RepeatGridCommand>(std::vector{cell}))).get_grid();
      history.execute(
        std::make_unique<ResizeRepeatGridCommand>(grid, Size(160, 40)));
      auto component = make_component(history, row);
      auto copy = add_instance(
        history, component, is_nested ? board : parts.m_artboard, 10, 10);
      auto get_cells = [&] (const NodeId& root) {
        auto holder = find_nested(document, root, component);
        if(holder.is_nil()) {
          holder = root;
        }
        return document.get(
          document.get(holder).m_children.front()).m_children;
      };
      auto wide = std::vector{row,
        document.get_resources().m_components.at(component).m_master};
      auto narrow = std::vector{copy};
      auto resized = copy;
      if(is_nested) {
        auto outer = make_component(history, board);
        narrow.push_back(
          document.get_resources().m_components.at(outer).m_master);
        narrow.push_back(
          add_instance(history, outer, parts.m_artboard, 20, 600));
        resized = find_nested(document, board, component);
        narrow.front() = board;
      }
      auto own_grid = document.get(resized).m_children.front();
      history.execute(make_instance_edit(document, std::vector{own_grid},
        std::make_unique<ResizeRepeatGridCommand>(own_grid, Size(40, 100))));
      auto add_places = [&] (
          auto& self, const NodeId& id, std::vector<Point>& places) -> void {
        for(auto& layer : document.get(id).m_children) {
          auto& node = resolve_node(document, layer);
          places.push_back(Point(
            node.m_header.m_transform.m_tx, node.m_header.m_transform.m_ty));
          self(self, layer, places);
        }
      };
      auto require_cells = [&] (const std::vector<Point>& places) {
        auto require_places = [&] (const auto& roots, std::size_t count) {
          for(auto& root : roots) {
            auto cells = get_cells(root);
            REQUIRE(cells.size() == count);
            for(auto& cell : cells) {
              auto shown = std::vector<Point>();
              add_places(add_places, cell, shown);
              REQUIRE(shown == places);
            }
          }
        };
        require_places(wide, 3);
        require_places(narrow, 2);
        require_xd_form(document);
      };
      auto steps = std::vector{std::vector{Point(0, 0), Point(4, 4)},
        std::vector{Point(0, 0), Point(4, 4), Point(20, 8)},
        std::vector{Point(0, 0), Point(5, 6), Point(20, 8)},
        std::vector{Point(0, 0), Point(5, 6), Point(22, 9)},
        std::vector{Point(0, 0), Point(22, 9)},
        std::vector{Point(0, 0), Point(0, 0), Point(22, 9)}};
      require_cells(steps[0]);
      auto edited = get_cells(row)[index];
      auto dot = document.get(edited).m_children[1];
      history.execute(std::make_unique<InsertNodeCommand>("Rectangle", edited,
        make_header("Pin", make_translation(20, 8)),
        make_rectangle_shape(5, 5)));
      require_cells(steps[1]);
      history.execute(std::make_unique<TranslateCommand>(
        std::vector{dot}, Point(1, 2)));
      require_cells(steps[2]);
      history.execute(std::make_unique<TranslateCommand>(
        std::vector{document.get(edited).m_children[2]}, Point(2, 1)));
      require_cells(steps[3]);
      history.execute(std::make_unique<DeleteCommand>(std::vector{dot}));
      require_cells(steps[4]);
      history.execute(std::make_unique<GroupCommand>(
        std::vector{document.get(edited).m_children[1]}));
      require_cells(steps[5]);
      for(auto i : {4, 3, 2, 1, 0}) {
        history.undo();
        require_cells(steps[i]);
      }
      for(auto i : {1, 2, 3, 4, 5}) {
        history.redo();
        require_cells(steps[i]);
      }
    }
  }

  TEST_CASE("cell_inserted_in_repeat_grid_of_main") {
    for(auto columns : {4, 2}) {
      for(auto index : {-1, 0, 1, 2, 3}) {
        CAPTURE(columns);
        CAPTURE(index);
        auto document = Document();
        auto parts = build_parts(document);
        auto board = NodeId();
        auto card = NodeId();
        {
          auto transaction = Transaction(document);
          board = transaction.append(parts.m_artboard,
            make_header("Board", make_translation(20, 100)), Group());
          card = transaction.append(board, make_header("Card"), Group());
          transaction.append(
            card, make_header("Box"), make_rectangle_shape(50, 30));
          transaction.append(card, make_header("Label", make_translation(4, 4)),
            make_text(u"Main"));
          transaction.commit();
          document.clear_history();
        }
        auto history = History(document);
        auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
          std::make_unique<RepeatGridCommand>(std::vector{card})));
        auto grid = made.get_grid();
        auto repeat = *document.get(grid).get_group()->m_repeat_grid;
        auto resize = [&] (int columns, int rows) {
          return std::make_unique<ResizeRepeatGridCommand>(grid, Size(
            columns * (repeat.m_cell_size.m_width + repeat.m_column_spacing) -
              repeat.m_column_spacing,
            rows * (repeat.m_cell_size.m_height + repeat.m_row_spacing) -
              repeat.m_row_spacing));
        };
        history.execute(resize(columns, 4 / columns));
        auto component = make_component(history, board);
        auto copy = add_instance(history, component, parts.m_artboard, 400, 0);
        auto get_cells = [&] (const NodeId& root) {
          return document.get(
            document.get(root).m_children.front()).m_children;
        };
        auto set_text = [&] (const NodeId& root, std::size_t index,
            const std::u16string& value) {
          auto label = document.get(get_cells(root)[index]).m_children.back();
          auto text = *resolve_node(document, label).get_text();
          text.m_content = Shared<std::u16string>(value);
          text.m_runs.front().m_length = value.size();
          edit(history, label, std::make_unique<EditTextCommand>(label, text));
        };
        auto get_texts = [&] (const NodeId& root) {
          auto texts = std::vector<std::u16string>();
          for(auto& cell : get_cells(root)) {
            texts.push_back(*resolve_node(document,
              document.get(cell).m_children.back()).get_text()->m_content);
          }
          return texts;
        };
        auto expected = std::vector<std::u16string>{u"A", u"B", u"C", u"D"};
        for(auto i = std::size_t(0); i != expected.size(); ++i) {
          set_text(board, i, expected[i]);
        }
        auto own = expected;
        own[1] = u"Own";
        set_text(copy, 1, own[1]);
        REQUIRE(get_texts(copy) == own);
        if(index == -1) {
          require_undoable(history, resize(columns + 1, 4 / columns));
          for(auto texts : {&expected, &own}) {
            for(auto i = 4; i != 0; i -= columns) {
              texts->insert(texts->begin() + i, (*texts)[i - 1]);
            }
          }
        } else {
          require_undoable(history, std::make_unique<DuplicateCommand>(
            std::vector{get_cells(board)[index]}));
          for(auto texts : {&expected, &own}) {
            texts->insert(texts->begin() + index, (*texts)[index]);
          }
        }
        REQUIRE(get_texts(board) == expected);
        REQUIRE(get_texts(copy) == own);
        history.execute(std::make_unique<DeleteCommand>(std::vector{board}));
        auto& restored = static_cast<const RestoreMainComponentCommand&>(
          *require_undoable(history,
            std::make_unique<RestoreMainComponentCommand>(
              component, make_translation(20, 400))));
        REQUIRE(get_texts(restored.get_main()) == expected);
        REQUIRE(get_texts(copy) == own);
        require_xd_form(document);
      }
    }
  }

  TEST_CASE("cells_added_beside_changed_cell_of_copy") {
    for(auto is_repeated : {false, true}) {
      auto document = Document();
      auto parts = build_parts(document);
      auto board = NodeId();
      auto card = NodeId();
      {
        auto transaction = Transaction(document);
        board = transaction.append(parts.m_artboard,
          make_header("Board", make_translation(20, 100)), Group());
        transaction.append(
          board, make_header("Mat"), make_rectangle_shape(300, 200));
        card = transaction.append(
          board, make_header("Card", make_translation(10, 12)), Group());
        transaction.append(
          card, make_header("Box"), make_rectangle_shape(50, 30));
        transaction.append(card, make_header("Tag", make_translation(4, 6)),
          make_rectangle_shape(8, 8));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, board);
      auto copy = add_instance(history, component, parts.m_artboard, 400, 0);
      auto get_layer = [&] (const NodeId& cell, std::size_t index) {
        return document.get(cell).m_children[index];
      };
      auto change = [&] (const NodeId& cell) {
        auto box = get_layer(cell, 0);
        edit(history, box, make_fill(box, make_color(200, 10, 10)));
        auto tag = get_layer(cell, 1);
        edit(history, tag, std::make_unique<TranslateCommand>(
          std::vector{tag}, Point(20, 3)));
      };
      if(!is_repeated) {
        change(document.get(copy).m_children.back());
      }
      auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
        std::make_unique<RepeatGridCommand>(std::vector{card})));
      auto grid = made.get_grid();
      auto repeat = *document.get(grid).get_group()->m_repeat_grid;
      auto pitch = repeat.m_cell_size.m_width + repeat.m_column_spacing;
      auto resize = [&] (int count) {
        history.execute(std::make_unique<ResizeRepeatGridCommand>(grid,
          Size(count * pitch - repeat.m_column_spacing,
            repeat.m_cell_size.m_height)));
      };
      auto get_cells = [&] (const NodeId& root) {
        return document.get(document.get(root).m_children.back()).m_children;
      };
      if(is_repeated) {
        resize(2);
        change(get_cells(copy).back());
      }
      resize(5);
      auto require_cells = [&] {
        auto cells = get_cells(copy);
        REQUIRE(cells.size() == 5);
        for(auto i = std::size_t(is_repeated ? 1 : 0); i != cells.size(); ++i) {
          CAPTURE(i);
          REQUIRE(get_fill(document, get_layer(cells[i], 0)) ==
            make_color(200, 10, 10));
          auto frame = get_world_transform(document, cells[i]);
          auto place = get_world_transform(document, get_layer(cells[i], 1));
          REQUIRE(place.m_tx - frame.m_tx == doctest::Approx(24));
          REQUIRE(place.m_ty - frame.m_ty == doctest::Approx(9));
        }
      };
      require_cells();
      for(auto index : {0, 4}) {
        auto cell = get_cells(board)[index];
        auto box = get_layer(cell, 0);
        edit(history, box, make_fill(box, make_color(10, 200, 10)));
        auto tag = get_layer(cell, 1);
        edit(history, tag, std::make_unique<TranslateCommand>(
          std::vector{tag}, Point(1, 1)));
        for(auto& cell : get_cells(board)) {
          REQUIRE(get_fill(document, get_layer(cell, 0)) ==
            make_color(10, 200, 10));
        }
        require_cells();
      }
      require_xd_form(document);
    }
  }

  TEST_CASE("own_values_in_cells_added_to_repeat_grid_of_copy") {
    enum class Value { CONTENT, NAME, SIZE, PADDING, STATE };
    for(auto value : {Value::CONTENT, Value::NAME, Value::SIZE, Value::PADDING,
        Value::STATE}) {
      for(auto index : {0, 1}) {
        CAPTURE(static_cast<int>(value));
        CAPTURE(index);
        auto document = Document();
        auto parts = build_parts(document);
        auto badge = NodeId();
        auto row = NodeId();
        auto cell = NodeId();
        {
          auto transaction = Transaction(document);
          auto payload = Group();
          payload.m_padding = Padding(Margins(2, 2, 2, 2), true, true);
          badge = transaction.append(parts.m_artboard,
            make_header("Badge", make_translation(5, 5)), payload);
          transaction.append(
            badge, make_header("Plate"), make_rectangle_shape(24, 14));
          auto core = transaction.append(
            badge, make_header("Core", make_translation(2, 2)), Group());
          transaction.append(core, make_header("Dot"),
            make_rectangle_shape(20, 10));
          row = transaction.append(parts.m_artboard,
            make_header("Row", make_translation(20, 100)), Group());
          cell = transaction.append(row, make_header("Cell"), Group());
          transaction.append(
            cell, make_header("Mat"), make_rectangle_shape(60, 40));
          transaction.append(cell, make_header("Label", make_translation(4, 4)),
            make_text(u"Main"));
          transaction.commit();
          document.clear_history();
        }
        auto history = History(document);
        auto badge_component = make_component(history, badge);
        auto add_state = [&] {
          return static_cast<const AddStateCommand&>(*history.execute(
            std::make_unique<AddStateCommand>(
              badge_component, "State", StateKind::HOVER))).get_state();
        };
        auto state = add_state();
        auto main_state = add_state();
        history.execute(std::make_unique<SetInstanceStateCommand>(
          std::vector{badge}, badge_component));
        add_instance(history, badge_component, cell, 30, 20);
        auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
          std::make_unique<RepeatGridCommand>(std::vector{cell})));
        auto grid = made.get_grid();
        history.execute(
          std::make_unique<ResizeRepeatGridCommand>(grid, Size(220, 40)));
        auto component = make_component(history, row);
        auto copy = add_instance(history, component, parts.m_artboard, 20, 300);
        auto get_cells = [&] (const NodeId& root) {
          return document.get(
            document.get(root).m_children.front()).m_children;
        };
        auto get_child = [&] (const NodeId& root, std::size_t index,
            std::size_t child) {
          auto cell = get_cells(root)[index];
          while(document.get(cell).m_children.size() == 1) {
            cell = document.get(cell).m_children.front();
          }
          REQUIRE(document.get(cell).m_children.size() == 3);
          return document.get(cell).m_children[child];
        };
        auto get_layer = [&] (const NodeId& root, std::size_t index) {
          return get_child(root, index,
            value == Value::CONTENT || value == Value::NAME ? 1 : 2);
        };
        auto is_own = [&] (std::size_t index) {
          auto id = get_layer(copy, index);
          auto main = get_layer(row, index);
          auto node = resolve_node(document, id);
          auto source = resolve_node(document, main);
          if(value == Value::CONTENT) {
            return *node.get_text()->m_content != *source.get_text()->m_content;
          } else if(value == Value::NAME) {
            return node.m_header.m_name != source.m_header.m_name;
          } else if(value == Value::SIZE) {
            return get_bounds(document, id, Matrix())->get_size() !=
              get_bounds(document, main, Matrix())->get_size();
          } else if(value == Value::PADDING) {
            return node.get_group()->m_padding->m_padding !=
              source.get_group()->m_padding->m_padding;
          }
          return get_instance_role(node)->m_state !=
            get_instance_role(source)->m_state;
        };
        auto change = [&] (const NodeId& root, std::size_t index,
            bool is_copy) {
          auto id = get_layer(root, index);
          auto command = std::unique_ptr<Command>();
          if(value == Value::CONTENT) {
            command = std::make_unique<EditTextCommand>(
              id, make_text(is_copy ? u"Own" : u"New"));
          } else if(value == Value::NAME) {
            command =
              std::make_unique<RenameCommand>(id, is_copy ? "Own" : "New");
          } else if(value == Value::SIZE) {
            auto place = get_world_transform(document, id);
            auto size = is_copy ? Size(40, 20) : Size(30, 15);
            command = make_bounds_command(document, id, Rect(place.m_tx,
              place.m_ty, size.m_width, size.m_height), estimate_text_bounds);
          } else if(value == Value::PADDING) {
            command = std::make_unique<SetPaddingValueCommand>(std::vector{id},
              PaddingSide::LEFT, is_copy ? 9 : 5, estimate_text_bounds);
          } else {
            command = std::make_unique<SetInstanceStateCommand>(
              std::vector{id}, is_copy ? state : main_state);
          }
          edit(history, id, std::move(command));
        };
        auto name = [&] {
          if(value == Value::CONTENT) {
            return "text";
          } else if(value == Value::NAME) {
            return "name";
          } else if(value == Value::SIZE) {
            return "width";
          } else if(value == Value::PADDING) {
            return "contentPadding";
          }
          return "stateId";
        }();
        auto is_recorded = [&] (std::size_t index) {
          auto& properties = get_instance_role(
            document.get(copy))->m_overrides.m_properties;
          auto names = properties.find(get_layer(copy, index));
          return names != properties.end() &&
            std::ranges::contains(names->second, name);
        };
        change(copy, index, true);
        REQUIRE(is_own(index));
        require_undoable(history,
          std::make_unique<ResizeRepeatGridCommand>(grid, Size(400, 40)));
        auto count = get_cells(row).size();
        REQUIRE(count == 4);
        REQUIRE(get_cells(copy).size() == count);
        for(auto i = std::size_t(0); i != count; ++i) {
          CAPTURE(i);
          REQUIRE(is_own(i) == is_recorded(i));
          if(i > 1) {
            REQUIRE(is_own(i) == is_own(1));
          }
        }
        REQUIRE(is_own(index));
        require_xd_form(document);
        for(auto i = std::size_t(0); i != count; ++i) {
          change(row, i, false);
        }
        for(auto i = std::size_t(0); i != count; ++i) {
          CAPTURE(i);
          REQUIRE(is_own(i) == is_recorded(i));
        }
        REQUIRE(is_own(index));
        for(auto i = std::size_t(0); i != count; ++i) {
          CAPTURE(i);
          auto get_plate = [&] (const NodeId& root) {
            return document.get(get_child(root, i, 2)).m_children.front();
          };
          auto plate = get_plate(row);
          edit(history, plate, make_fill(plate, make_color(10, 20, 30)));
          REQUIRE(get_fill(document, get_plate(row)) == make_color(10, 20, 30));
          if(!is_own(i) || value != Value::STATE) {
            REQUIRE(
              get_fill(document, get_plate(copy)) == make_color(10, 20, 30));
          }
        }
        require_xd_form(document);
      }
    }
  }

  TEST_CASE("padded_group_of_copy_takes_main_frame_with_groups") {
    enum class Own { NONE, FIRST, ALL };
    for(auto depth : {1, 2}) {
      for(auto count : {1, 2}) {
        for(auto moved : {Own::NONE, Own::FIRST, Own::ALL}) {
          CAPTURE(depth);
          CAPTURE(count);
          CAPTURE(static_cast<int>(moved));
          auto dots = std::vector<Rect>();
          for(auto i = 0; i != count; ++i) {
            dots.push_back(Rect(6 + 12 * i, 10, 8, 8));
          }
          auto bar = FramedCopy(Group(), dots, depth);
          if(moved != Own::NONE) {
            auto own = bar.get_dots(bar.m_copy);
            if(moved == Own::FIRST) {
              own.resize(1);
            }
            edit(bar.m_history, own.front(),
              std::make_unique<TranslateCommand>(own, Point(3, 4)));
          }
          bar.require_followed();
        }
      }
    }
  }

  TEST_CASE("padded_group_of_copy_takes_main_frame_with_stacks") {
    enum class Own { NONE, HIDDEN, RESIZED, REMOVED };
    for(auto depth : {1, 2}) {
      for(auto own : {Own::NONE, Own::HIDDEN, Own::RESIZED, Own::REMOVED}) {
        CAPTURE(depth);
        CAPTURE(static_cast<int>(own));
        auto payload = Group();
        payload.m_stack = Stack(Orientation::HORIZONTAL);
        auto bar = FramedCopy(payload, std::vector{Rect(30, 10, 8, 8),
          Rect(18, 10, 8, 8), Rect(6, 10, 8, 8)}, depth);
        auto& document = bar.m_document;
        auto dot = bar.get_dots(bar.m_copy).back();
        auto count = std::size_t(3);
        if(own == Own::HIDDEN) {
          edit(bar.m_history, dot,
            std::make_unique<SetVisibilityCommand>(std::vector{dot}, false));
        } else if(own == Own::RESIZED) {
          auto bounds = *get_world_bounds(document, dot);
          auto target = Rect(bounds.m_x, bounds.m_y, 12, 8);
          edit(bar.m_history, dot, std::make_unique<TransformCommand>(
            std::vector{dot}, make_rect_mapping(bounds, target), "Resize"));
        } else if(own == Own::REMOVED) {
          edit(bar.m_history, dot,
            std::make_unique<DeleteCommand>(std::vector{dot}));
          count = 2;
        }
        REQUIRE(bar.get_dots(bar.m_copy).size() == count);
        auto second = bar.get_bounds(bar.m_copy, bar.get_dots(bar.m_copy)[1]);
        if(own == Own::RESIZED) {
          REQUIRE(second.m_x == doctest::Approx(22));
        } else if(own != Own::NONE) {
          REQUIRE(bar.get_bounds(bar.m_copy,
            bar.get_dots(bar.m_copy)[0]).m_x == doctest::Approx(18));
        }
        bar.require_followed();
      }
    }
  }

  TEST_CASE("nested_instance_in_padded_stack_item_of_state_without_copies") {
    for(auto is_cover_moved : {false, true}) {
      CAPTURE(is_cover_moved);
      auto document = Document();
      auto parts = build_parts(document);
      auto list = NodeId();
      {
        auto transaction = Transaction(document);
        list = transaction.append(parts.m_artboard,
          make_header("List", make_translation(0, 200)), Group());
        for(auto y : {70, 0}) {
          auto payload = Group();
          payload.m_padding = Padding(Margins(10, 10, 10, 10), true, true);
          auto row = transaction.append(
            list, make_header("Row", make_translation(0, y)), payload);
          transaction.append(
            row, make_header("Back"), make_rectangle_shape(120, 60));
          transaction.append(row,
            make_header("Cover", make_translation(10, 10)),
            make_rectangle_shape(100, 40));
        }
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto check = parts.m_group;
      auto check_component = make_component(history, check);
      for(auto& row : std::vector(document.get(list).m_children)) {
        add_instance(history, check_component, row, 20, 15);
      }
      history.execute(std::make_unique<SetStackCommand>(
        std::vector{list}, Orientation::VERTICAL, estimate_text_bounds));
      auto component = make_component(history, list);
      auto state = static_cast<const AddStateCommand&>(*history.execute(
        std::make_unique<AddStateCommand>(
          component, "Short", StateKind::NEW))).get_state();
      history.execute(std::make_unique<SetInstanceStateCommand>(
        std::vector{list}, state));
      auto rows = document.get(list).m_children;
      edit(history, rows[1], std::make_unique<SetVisibilityCommand>(
        std::vector{rows[1]}, false));
      auto items = document.get(rows[0]).m_children;
      auto layers = document.get(items[2]).m_children;
      edit(history, layers.front(),
        std::make_unique<TranslateCommand>(layers, Point(0, 1)));
      if(is_cover_moved) {
        edit(history, items[1], std::make_unique<TranslateCommand>(
          std::vector{items[1]}, Point(3, 0)));
      }
      history.execute(std::make_unique<SetInstanceStateCommand>(
        std::vector{list}, StateId()));
      auto tree = document.get_resources().m_components.at(component).
        m_states.front().m_tree;
      auto shift = is_cover_moved ? 3 : 0;
      auto require_places = [&] (double padding) {
        for(auto& root : {list, tree}) {
          CAPTURE(root == tree);
          auto x = 10 + (root == tree ? shift : 0);
          auto row = document.get(root).m_children.front();
          auto places = std::vector<Point>();
          for(auto& child : document.get(row).m_children) {
            auto place = get_transform(document, child);
            places.push_back(Point(place.m_tx, place.m_ty));
          }
          REQUIRE(places == std::vector{Point(x - padding, 10 - padding),
            Point(x, 10), Point(20, 15)});
          auto start = get_transform(document, row).m_ty + places.front().m_y;
          REQUIRE(start == doctest::Approx(root == tree ? 0 : 70));
        }
      };
      require_places(10);
      auto row = document.get(list).m_children.front();
      edit(history, row, std::make_unique<SetPaddingValueCommand>(
        std::vector{row}, PaddingSide::ALL, 15, estimate_text_bounds));
      require_places(15);
      require_xd_form(document);
      REQUIRE(history.undo());
      require_places(10);
      REQUIRE(history.redo());
      require_places(15);
    }
  }

  TEST_CASE("padded_group_of_copy_takes_main_frame_with_layers_moved_at_once") {
    for(auto depth : {1, 2}) {
      for(auto is_dot_first : {false, true}) {
        for(auto is_group : {false, true}) {
          CAPTURE(depth);
          CAPTURE(is_dot_first);
          CAPTURE(is_group);
          auto bar = FramedCopy(Group(), std::vector{Rect(6, 10, 8, 8)}, depth);
          auto& document = bar.m_document;
          auto layer = bar.get_dots(bar.m_bar).front();
          if(is_group) {
            layer = document.get(layer).m_parent;
          }
          auto layers = std::vector{bar.get_tag(bar.m_bar), layer};
          if(is_dot_first) {
            std::swap(layers[0], layers[1]);
          }
          bar.m_history.execute(
            std::make_unique<TranslateCommand>(layers, Point(5, 0)));
          for(auto& root : {bar.m_bar, bar.m_copy}) {
            CAPTURE(root == bar.m_copy);
            require_near(
              bar.get_bounds(root, bar.get_tag(root)), Rect(11, 6, 40, 18));
            require_near(bar.get_bounds(root, bar.get_dots(root).front()),
              Rect(11, 10, 8, 8));
          }
          require_xd_form(document);
        }
      }
    }
  }

  TEST_CASE("padded_group_of_copy_takes_main_frame_in_padded_group") {
    auto payload = Group();
    payload.m_padding = Padding(Margins(2, 2, 2, 2), true, true);
    for(auto depth : {1, 2}) {
      CAPTURE(depth);
      auto bar = FramedCopy(payload,
        std::vector{Rect(8, 8, 12, 12), Rect(10, 10, 8, 8)}, depth);
      auto dot = bar.get_dots(bar.m_bar).back();
      for(auto shift : {3, 6}) {
        CAPTURE(shift);
        bar.m_history.execute(std::make_unique<TranslateCommand>(
          std::vector{dot}, Point(3, 0)));
        for(auto& root : {bar.m_bar, bar.m_copy}) {
          CAPTURE(root == bar.m_copy);
          auto dots = bar.get_dots(root);
          require_near(
            bar.get_bounds(root, dots[0]), Rect(8 + shift, 8, 12, 12));
          require_near(
            bar.get_bounds(root, dots[1]), Rect(10 + shift, 10, 8, 8));
          require_near(
            bar.get_bounds(root, bar.get_tag(root)), Rect(6, 6, 40, 18));
          require_near(
            bar.get_bounds(root, bar.get_plate(root)), Rect(0, 0, 52, 30));
        }
        require_xd_form(bar.m_document);
      }
      bar.require_followed();
    }
  }

  TEST_CASE("padded_group_of_copy_takes_main_frame") {
    auto document = Document();
    auto parts = build_parts(document);
    auto bar = NodeId();
    {
      auto transaction = Transaction(document);
      bar = transaction.append(parts.m_artboard,
        make_header("Bar", make_translation(20, 100)), Group());
      auto payload = Group();
      payload.m_padding = Padding(Margins(6, 6, 4, 6), true, true);
      auto core = transaction.append(
        bar, make_header("Core", make_translation(-12, 0)), payload);
      transaction.append(core, make_header("Plate", make_translation(12, 0)),
        make_rectangle_shape(52, 30));
      transaction.append(core, make_header("Line", make_translation(18, 24)),
        make_rectangle_shape(40, 2));
      transaction.append(core, make_header("Tag", make_translation(18, 6)),
        make_rectangle_shape(40, 12));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, bar);
    auto plain = add_instance(history, component, parts.m_artboard, 20, 200);
    auto own = add_instance(history, component, parts.m_artboard, 20, 300);
    auto placed = add_instance(history, component, parts.m_artboard, 20, 400);
    auto get_core = [&] (const NodeId& root) {
      return document.get(root).m_children.front();
    };
    auto get_layer = [&] (const NodeId& root, std::size_t index) {
      return document.get(get_core(root)).m_children[index];
    };
    for(auto& root : {own, placed}) {
      auto line = get_layer(root, 1);
      edit(history, line, make_bounds_command(
        document, line, Rect(0, 0, 48, 2), estimate_text_bounds));
    }
    auto core = get_core(placed);
    edit(history, core, std::make_unique<TranslateCommand>(
      std::vector{core}, Point(0, 9)));
    {
      auto transaction = Transaction(document);
      auto place = [&] (const NodeId& id, double x, double y) {
        auto header = document.get(id).m_header;
        header.m_transform = make_translation(x, y);
        transaction.replace_header(header);
      };
      for(auto& root : {own, placed}) {
        materialize_reference(document, transaction, get_core(root));
        for(auto i : {0, 1, 2}) {
          materialize_reference(document, transaction, get_layer(root, i));
        }
        place(get_core(root), 0, root == placed ? 9 : 0);
        place(get_layer(root, 0), 0, 0);
        place(get_layer(root, 1), 6, 24);
        place(get_layer(root, 2), 6, 6);
      }
      transaction.commit();
      document.clear_history();
    }
    auto require_layers = [&] (const NodeId& root, Rect plate, Rect line,
        Rect tag) {
      auto frame = get_world_transform(document, root);
      auto index = std::size_t(0);
      for(auto& expected : {plate, line, tag}) {
        CAPTURE(index);
        auto bounds = *get_world_bounds(document, get_layer(root, index));
        REQUIRE(bounds.m_x - frame.m_tx == doctest::Approx(expected.m_x));
        REQUIRE(bounds.m_y - frame.m_ty == doctest::Approx(expected.m_y));
        REQUIRE(bounds.get_size() == expected.get_size());
        ++index;
      }
    };
    auto require_unchanged = [&] {
      for(auto& root : {bar, plain}) {
        require_layers(root, Rect(0, 0, 52, 30), Rect(6, 24, 40, 2),
          Rect(6, 6, 40, 12));
      }
      require_layers(own, Rect(0, 0, 60, 30), Rect(6, 24, 48, 2),
        Rect(6, 6, 40, 12));
    };
    require_unchanged();
    auto tag = get_layer(bar, 2);
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{tag}, Point(5, 0)));
    for(auto& root : {bar, plain}) {
      require_layers(root, Rect(0, 0, 57, 30), Rect(6, 24, 40, 2),
        Rect(11, 6, 40, 12));
    }
    require_layers(own, Rect(-12, 0, 69, 30), Rect(-6, 24, 48, 2),
      Rect(11, 6, 40, 12));
    REQUIRE(get_transform(document, get_core(placed)) ==
      make_translation(0, 9));
    require_xd_form(document);
    REQUIRE(history.undo());
    require_unchanged();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{tag}, Point(-3, 0)));
    for(auto& root : {bar, plain}) {
      require_layers(root, Rect(-3, 0, 55, 30), Rect(6, 24, 40, 2),
        Rect(3, 6, 40, 12));
    }
    require_layers(own, Rect(-12, 0, 61, 30), Rect(-6, 24, 48, 2),
      Rect(3, 6, 40, 12));
    require_xd_form(document);
    REQUIRE(history.undo());
    require_unchanged();
    auto plate = get_layer(bar, 0);
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{plate}, Point(4, 0)));
    for(auto& root : {bar, plain}) {
      require_layers(root, Rect(4, 0, 52, 30), Rect(6, 24, 40, 2),
        Rect(6, 6, 40, 12));
    }
    require_layers(own, Rect(-8, 0, 64, 30), Rect(-6, 24, 48, 2),
      Rect(6, 6, 40, 12));
    require_xd_form(document);
    REQUIRE(history.undo());
    require_unchanged();
  }

  TEST_CASE("layer_grouped_behind_own_layers_of_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto column = NodeId();
    {
      auto transaction = Transaction(document);
      auto payload = Group();
      payload.m_stack = Stack();
      column = transaction.append(parts.m_artboard,
        make_header("Column", make_translation(20, 100)), payload);
      for(auto i = 0; i != 5; ++i) {
        auto row = transaction.append(column,
          make_header("Row", make_translation(0, 80 - 20 * i)), Group());
        transaction.append(row, make_header("Bar"),
          make_rectangle_shape(50, 10 + i));
      }
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, column);
    auto instance =
      add_instance(history, component, parts.m_artboard, 200, 100);
    for(auto index : {0, 2}) {
      history.execute(std::make_unique<DuplicateCommand>(
        std::vector{document.get(instance).m_children[index]}));
    }
    auto rows = document.get(instance).m_children;
    REQUIRE(rows.size() == 7);
    auto places = std::vector<std::optional<Rect>>();
    for(auto& row : rows) {
      places.push_back(get_world_bounds(document, row));
    }
    require_undoable(history, std::make_unique<GroupCommand>(
      std::vector{document.get(column).m_children[3]}));
    auto children = document.get(instance).m_children;
    REQUIRE(children.size() == rows.size());
    REQUIRE(document.get(children[3]).m_children == std::vector{rows[5]});
    children.erase(children.begin() + 3);
    children.insert(children.begin() + 5, rows[5]);
    REQUIRE(children == rows);
    for(auto i : {0, 1, 2, 6}) {
      CAPTURE(i);
      REQUIRE(get_world_bounds(document, rows[i]) == places[i]);
    }
    require_xd_form(document);
  }

  TEST_CASE("layer_of_plain_group_in_other_frame") {
    enum class Edit {
      MOVE,
      DRAG,
      RESIZE,
      ROTATE,
      MOVE_GROUP,
      RESIZE_GROUP
    };
    for(auto change : {Edit::MOVE, Edit::DRAG, Edit::RESIZE, Edit::ROTATE,
        Edit::MOVE_GROUP, Edit::RESIZE_GROUP}) {
      for(auto is_state_edited : {false, true}) {
        CAPTURE(static_cast<int>(change));
        CAPTURE(is_state_edited);
        auto document = Document();
        auto parts = build_parts(document);
        auto card = NodeId();
        {
          auto transaction = Transaction(document);
          card = transaction.append(parts.m_artboard,
            make_header("Card", make_translation(20, 100)), Group());
          transaction.append(
            card, make_header("Mat"), make_rectangle_shape(90, 60));
          auto badge = transaction.append(
            card, make_header("Badge", make_translation(30, 20)), Group());
          transaction.append(
            badge, make_header("Disc"), make_rectangle_shape(16, 16));
          transaction.append(badge, make_header("Mark", make_translation(5, 5)),
            make_rectangle_shape(6, 6));
          transaction.commit();
          document.clear_history();
        }
        auto history = History(document);
        auto component = make_component(history, card);
        auto add_copy = [&] {
          return add_instance(history, component, parts.m_artboard, 200, 100);
        };
        auto plain = add_copy();
        auto own = add_copy();
        auto alike = add_copy();
        auto stated = add_copy();
        auto state = static_cast<const AddStateCommand&>(*history.execute(
          std::make_unique<AddStateCommand>(
            component, "Second", StateKind::NEW))).get_state();
        history.execute(std::make_unique<SetInstanceStateCommand>(
          std::vector{stated}, state));
        if(!is_state_edited) {
          history.execute(std::make_unique<SetInstanceStateCommand>(
            std::vector{card}, StateId()));
        }
        auto get_layer = [&] (const NodeId& root, int index) {
          return document.get(document.get(root).m_children[1]).
            m_children[index];
        };
        auto shift = [&] (const NodeId& root, Point offset) {
          auto transaction = Transaction(document);
          auto badge = document.get(root).m_children[1];
          materialize_reference(document, transaction, badge);
          for(auto& [id, delta] : {std::pair(badge, offset * -1),
              std::pair(document.get(badge).m_children[0], offset),
              std::pair(document.get(badge).m_children[1], offset)}) {
            auto place = make_translation(delta.m_x, delta.m_y) *
              get_transform(document, id);
            if(auto reference = document.get(id).get_reference()) {
              auto placed = *reference;
              placed.m_transform = place;
              transaction.replace_payload(id, placed);
            } else {
              auto header = document.get(id).m_header;
              header.m_transform = place;
              transaction.replace_header(header);
            }
          }
          transaction.commit();
        };
        shift(plain, Point(700, -300));
        shift(own, Point(-450, 90));
        shift(stated, Point(1200, 800));
        shift(card, Point(-90, 400));
        if(!is_state_edited) {
          shift(document.get_resources().m_components.at(component).
            m_states.front().m_tree, Point(60, 2500));
        }
        auto mark = get_layer(own, 1);
        edit(history, mark, std::make_unique<TranslateCommand>(
          std::vector{mark}, Point(3, -2)));
        auto get_boxes = [&] (const NodeId& root) {
          auto boxes = std::vector<Rect>();
          auto frame = *invert(get_world_transform(document, root));
          for(auto index : {0, 1}) {
            auto layer = get_layer(root, index);
            boxes.push_back(*get_bounds(document, layer,
              frame * get_world_transform(document, layer)));
          }
          return boxes;
        };
        auto require_near = [] (const Rect& left, const Rect& right) {
          REQUIRE(left.m_x == doctest::Approx(right.m_x));
          REQUIRE(left.m_y == doctest::Approx(right.m_y));
          REQUIRE(left.m_width == doctest::Approx(right.m_width));
          REQUIRE(left.m_height == doctest::Approx(right.m_height));
        };
        auto before = get_boxes(card);
        for(auto& root : {plain, alike, stated}) {
          require_near(get_boxes(root)[0], before[0]);
          require_near(get_boxes(root)[1], before[1]);
        }
        auto own_before = get_boxes(own);
        auto layer = get_layer(card, 1);
        auto badge = document.get(card).m_children[1];
        if(change == Edit::MOVE) {
          require_undoable(history, std::make_unique<TranslateCommand>(
            std::vector{layer}, Point(7, 3)));
        } else if(change == Edit::DRAG) {
          for(auto step = 0; step != 5; ++step) {
            history.merge(std::make_unique<TranslateCommand>(
              std::vector{layer}, Point(2, -1)));
          }
        } else if(change == Edit::RESIZE) {
          require_undoable(history, make_bounds_command(
            document, layer, Rect(-4, -3, 12, 11), estimate_text_bounds));
        } else if(change == Edit::ROTATE) {
          require_undoable(history, make_rotate_command(std::vector{layer},
            0.5, get_world_bounds(document, layer)->get_center()));
        } else if(change == Edit::MOVE_GROUP) {
          require_undoable(history, std::make_unique<TranslateCommand>(
            std::vector{badge}, Point(7, 3)));
        } else {
          require_undoable(history, make_bounds_command(
            document, badge, Rect(-4, 0, 24, 20), estimate_text_bounds));
        }
        auto after = get_boxes(card);
        REQUIRE(after != before);
        for(auto& root : {plain, alike, stated}) {
          auto is_following = (root == stated) || !is_state_edited;
          auto& boxes = is_following ? after : before;
          require_near(get_boxes(root)[0], boxes[0]);
          require_near(get_boxes(root)[1], boxes[1]);
        }
        auto& expected = is_state_edited ? before : after;
        require_near(get_boxes(own)[0], expected[0]);
        if(is_state_edited || change == Edit::MOVE || change == Edit::DRAG) {
          require_near(get_boxes(own)[1], own_before[1]);
        } else if(change == Edit::MOVE_GROUP) {
          own_before[1].m_x += 7;
          own_before[1].m_y += 3;
          require_near(get_boxes(own)[1], own_before[1]);
        }
      }
    }
  }

  TEST_CASE("items_after_grid_spaced_in_main") {
    enum class Kind { PLAIN, FILLED, MOVED, RESIZED, EXTENDED, ORDERED };
    for(auto orientation : {Orientation::VERTICAL, Orientation::HORIZONTAL}) {
      for(auto kind : {Kind::PLAIN, Kind::FILLED, Kind::MOVED, Kind::RESIZED,
          Kind::EXTENDED, Kind::ORDERED}) {
        auto is_vertical = orientation == Orientation::VERTICAL;
        CAPTURE(is_vertical);
        CAPTURE(static_cast<int>(kind));
        auto along = [&] (double value) {
          return is_vertical ? Point(0, value) : Point(value, 0);
        };
        auto place = [&] (double value) {
          return make_translation(along(value).m_x, along(value).m_y);
        };
        auto document = Document();
        auto parts = build_parts(document);
        auto card = NodeId();
        auto list = NodeId();
        auto cell = NodeId();
        auto items = std::vector<NodeId>();
        {
          auto transaction = Transaction(document);
          card = transaction.append(parts.m_artboard,
            make_header("Card", make_translation(20, 20)), Group());
          list = transaction.append(card, make_header("List"), Group());
          for(auto i : {2, 1}) {
            items.push_back(transaction.append(list,
              make_header("Item", place(30 * i)),
              make_rectangle_shape(26, 22)));
          }
          cell = transaction.append(list, make_header("Cell"), Group());
          transaction.append(
            cell, make_header("Box"), make_rectangle_shape(26, 22));
          transaction.commit();
          document.clear_history();
        }
        auto history = History(document);
        history.execute(std::make_unique<SetStackCommand>(
          std::vector{list}, orientation, estimate_text_bounds));
        auto component = make_component(history, card);
        auto instance =
          add_instance(history, component, parts.m_artboard, 400, 20);
        auto grid = dynamic_cast<const RepeatGridCommand&>(*history.execute(
          std::make_unique<RepeatGridCommand>(std::vector{cell}))).get_grid();
        history.execute(std::make_unique<ResizeRepeatGridCommand>(
          grid, is_vertical ? Size(26, 110) : Size(120, 22)));
        auto find = [&] (const NodeId& id) {
          return find_copy(
            document, instance, get_master_node(document, card, id));
        };
        auto item = find(items.back());
        if(kind == Kind::FILLED) {
          edit(history, item, make_fill(item, Color(1, 0, 0, 1)));
        } else if(kind == Kind::MOVED) {
          edit(history, item, std::make_unique<TranslateCommand>(
            std::vector{item}, is_vertical ? Point(3, 0) : Point(0, 3)));
        } else if(kind == Kind::RESIZED) {
          edit(history, item, make_bounds_command(document, item,
            Rect(0, 0, 40, 40), estimate_text_bounds));
        } else if(kind == Kind::EXTENDED) {
          auto parent = document.get(find(grid)).m_parent;
          edit(history, parent, std::make_unique<InsertNodeCommand>("Insert",
            parent, make_header("Own"), make_rectangle_shape(6, 6)));
          auto own = document.get(parent).m_children.back();
          edit(history, own, std::make_unique<ArrangeCommand>(
            std::vector{own}, Arrangement::SEND_TO_BACK));
        } else if(kind == Kind::ORDERED) {
          edit(history, item, std::make_unique<ArrangeCommand>(
            std::vector{item}, Arrangement::SEND_TO_BACK));
        }
        auto copy = find(grid);
        refer(document, copy);
        document.clear_history();
        auto editing = History(document);
        auto get_spans = [&] (const NodeId& id) {
          auto spans = std::vector<std::pair<double, double>>();
          auto children = document.get(document.get(id).m_parent).m_children;
          std::ranges::reverse(children);
          for(auto& child : children) {
            auto bounds = *get_world_bounds(document, child);
            spans.push_back(is_vertical ?
              std::pair(bounds.get_top(), bounds.get_bottom()) :
              std::pair(bounds.get_left(), bounds.get_right()));
          }
          return spans;
        };
        auto shown = get_spans(grid);
        auto spans = get_spans(copy);
        auto& repetition =
          *find_rendered_node(document, grid)->get_group()->m_repeat_grid;
        auto spacing = is_vertical ?
          repetition.m_row_spacing : repetition.m_column_spacing;
        require_undoable(
          editing, std::make_unique<SetRepeatGridSpacingCommand>(
            std::vector{grid}, orientation, spacing + 8));
        auto grown = get_spans(grid);
        auto growth = (grown.back().second - grown.front().first) -
          (shown.back().second - shown.front().first);
        REQUIRE(growth > 8);
        auto followed = get_spans(copy);
        auto offset = 0.;
        auto& siblings = document.get(document.get(copy).m_parent).m_children;
        for(auto i = std::size_t(0); i != spans.size(); ++i) {
          REQUIRE(followed[i].first ==
            doctest::Approx(spans[i].first + offset));
          if(siblings[siblings.size() - i - 1] == copy) {
            offset = growth;
          }
          REQUIRE(followed[i].second ==
            doctest::Approx(spans[i].second + offset));
        }
      }
    }
  }

  TEST_CASE("own_layer_after_last_item_grown_in_main") {
    enum class Growth { SPACING, HANDLE, HEIGHT };
    for(auto orientation : {Orientation::VERTICAL, Orientation::HORIZONTAL}) {
      for(auto growth : {Growth::SPACING, Growth::HANDLE, Growth::HEIGHT}) {
        auto is_vertical = orientation == Orientation::VERTICAL;
        CAPTURE(is_vertical);
        CAPTURE(static_cast<int>(growth));
        auto place = [&] (double value) {
          return is_vertical ?
            make_translation(0, value) : make_translation(value, 0);
        };
        auto document = Document();
        auto parts = build_parts(document);
        auto card = NodeId();
        auto list = NodeId();
        auto last = NodeId();
        {
          auto transaction = Transaction(document);
          card = transaction.append(parts.m_artboard,
            make_header("Card", make_translation(20, 20)), Group());
          list = transaction.append(card, make_header("List"), Group());
          last = transaction.append(list, make_header("Last", place(30)),
            make_rectangle_shape(26, 22));
          transaction.append(
            list, make_header("First"), make_rectangle_shape(26, 22));
          transaction.commit();
          document.clear_history();
        }
        auto history = History(document);
        history.execute(std::make_unique<SetStackCommand>(
          std::vector{list}, orientation, estimate_text_bounds));
        if(growth != Growth::HEIGHT) {
          last = dynamic_cast<const RepeatGridCommand&>(*history.execute(
            std::make_unique<RepeatGridCommand>(
              std::vector{last}))).get_grid();
          history.execute(std::make_unique<ResizeRepeatGridCommand>(
            last, is_vertical ? Size(26, 110) : Size(120, 22)));
        }
        auto component = make_component(history, card);
        auto instance =
          add_instance(history, component, parts.m_artboard, 400, 20);
        auto copy = find_copy(
          document, instance, get_master_node(document, card, last));
        auto parent = document.get(copy).m_parent;
        edit(history, parent, std::make_unique<InsertNodeCommand>("Insert",
          parent, make_header("Own"), make_rectangle_shape(6, 6)));
        auto own = document.get(parent).m_children.back();
        edit(history, own, std::make_unique<ArrangeCommand>(
          std::vector{own}, Arrangement::SEND_TO_BACK));
        refer(document, copy);
        refer_with_layers(document, parent);
        document.clear_history();
        auto editing = History(document);
        auto get_gap = [&] {
          auto item = *get_world_bounds(document, copy);
          auto after = *get_world_bounds(document, own);
          return is_vertical ? after.get_top() - item.get_bottom() :
            after.get_left() - item.get_right();
        };
        auto gap = get_gap();
        auto place_before = *get_world_bounds(document, own);
        if(growth == Growth::SPACING) {
          auto& repetition =
            *find_rendered_node(document, last)->get_group()->m_repeat_grid;
          auto spacing = is_vertical ?
            repetition.m_row_spacing : repetition.m_column_spacing;
          require_undoable(
            editing, std::make_unique<SetRepeatGridSpacingCommand>(
              std::vector{last}, orientation, spacing + 8));
        } else if(growth == Growth::HANDLE) {
          require_undoable(editing, std::make_unique<ResizeRepeatGridCommand>(
            last, is_vertical ? Size(26, 190) : Size(200, 22)));
        } else {
          require_undoable(editing, make_bounds_command(document, last,
            is_vertical ? Rect(0, 0, 26, 52) : Rect(0, 0, 56, 22),
            estimate_text_bounds));
        }
        REQUIRE(get_gap() == doctest::Approx(gap));
        REQUIRE(*get_world_bounds(document, own) != place_before);
      }
    }
  }

  TEST_CASE("own_background_fits_content_changed_in_main") {
    enum class Edit {
      HIDE,
      HIDE_NESTED,
      HIDE_GROUP,
      MOVE
    };
    struct Setup {
      Edit m_edit;
      double m_top;
      double m_height;
    };
    for(auto setup : {Setup(Edit::HIDE, 10, 34),
        Setup(Edit::HIDE_NESTED, 0, 24), Setup(Edit::HIDE_GROUP, 0, 14),
        Setup(Edit::MOVE, -8, 52)}) {
      for(auto margin : {0, 3}) {
        CAPTURE(static_cast<int>(setup.m_edit));
        CAPTURE(margin);
        auto document = Document();
        auto parts = build_parts(document);
        auto panel = NodeId();
        {
          auto transaction = Transaction(document);
          auto payload = Group();
          payload.m_padding = Padding(Margins(2, 2, 2, 2), true, true);
          panel = transaction.append(parts.m_artboard,
            make_header("Panel", make_translation(20, 100)), payload);
          transaction.append(
            panel, make_header("Plate"), make_rectangle_shape(64, 44));
          auto rows = transaction.append(
            panel, make_header("Rows", make_translation(2, 12)), Group());
          transaction.append(
            rows, make_header("Row"), make_rectangle_shape(60, 10));
          transaction.append(rows, make_header("Row", make_translation(0, 20)),
            make_rectangle_shape(60, 10));
          transaction.append(panel,
            make_header("Title", make_translation(2, 2)),
            make_rectangle_shape(60, 10));
          transaction.commit();
          document.clear_history();
        }
        auto history = History(document);
        auto component = make_component(history, panel);
        auto copy =
          add_instance(history, component, parts.m_artboard, 200, 100);
        auto filled =
          add_instance(history, component, parts.m_artboard, 400, 100);
        auto fill = document.get(filled).m_children.front();
        edit(history, fill, make_fill(fill, Color(1, 0, 0, 1)));
        auto sized =
          add_instance(history, component, parts.m_artboard, 600, 100);
        auto size = document.get(sized).m_children.front();
        edit(history, size, make_bounds_command(
          document, size, Rect(0, 0, 75, 44), estimate_text_bounds));
        auto placed =
          add_instance(history, component, parts.m_artboard, 800, 100);
        auto place = document.get(placed).m_children.front();
        edit(history, place, std::make_unique<TranslateCommand>(
          std::vector{place}, Point(0, -5)));
        auto state = static_cast<const AddStateCommand&>(*history.execute(
          std::make_unique<AddStateCommand>(
            component, "Second", StateKind::NEW))).get_state();
        history.execute(std::make_unique<SetInstanceStateCommand>(
          std::vector{panel}, StateId()));
        auto stated =
          add_instance(history, component, parts.m_artboard, 1000, 100);
        history.execute(std::make_unique<SetInstanceStateCommand>(
          std::vector{stated}, state));
        auto stated_fill = document.get(stated).m_children.front();
        edit(history, stated_fill,
          make_fill(stated_fill, Color(0, 0, 1, 1)));
        {
          auto own = document.get(copy).m_children.front();
          auto transaction = Transaction(document);
          materialize_reference(document, transaction, own);
          auto header = document.get(own).m_header;
          header.m_transform = make_translation(-margin, 0);
          transaction.replace_header(header);
          transaction.replace_payload(
            own, make_rectangle_shape(64 + 2 * margin, 44));
          transaction.commit();
        }
        auto rows = document.get(panel).m_children[1];
        auto title = document.get(panel).m_children.back();
        auto layer = title;
        if(setup.m_edit == Edit::HIDE_NESTED) {
          layer = document.get(rows).m_children.back();
        } else if(setup.m_edit == Edit::HIDE_GROUP) {
          layer = rows;
        }
        if(setup.m_edit == Edit::MOVE) {
          require_undoable(history, std::make_unique<TranslateCommand>(
            std::vector{layer}, Point(0, -8)));
        } else {
          require_undoable(history, std::make_unique<SetVisibilityCommand>(
            std::vector{layer}, false));
        }
        auto require_plates = [&] (double top, double height) {
          for(auto& root : {panel, copy, filled, stated}) {
            auto reach = root == copy ? margin : 0;
            auto frame = get_world_transform(document, root);
            auto bounds = *get_world_bounds(
              document, document.get(root).m_children.front());
            REQUIRE(bounds.m_x - frame.m_tx == doctest::Approx(-reach));
            REQUIRE(bounds.m_y - frame.m_ty == doctest::Approx(top));
            REQUIRE(bounds.m_width == doctest::Approx(64 + 2 * reach));
            REQUIRE(bounds.m_height == doctest::Approx(height));
          }
          for(auto& [root, own] : {std::pair(sized, Rect(0, 0, 75, 44)),
              std::pair(placed, Rect(0, -5, 64, 44))}) {
            auto frame = get_world_transform(document, root);
            auto bounds = *get_world_bounds(
              document, document.get(root).m_children.front());
            REQUIRE(bounds.m_x - frame.m_tx == doctest::Approx(own.m_x));
            REQUIRE(bounds.m_y - frame.m_ty == doctest::Approx(own.m_y));
            REQUIRE(bounds.m_width == doctest::Approx(own.m_width));
            REQUIRE(bounds.m_height == doctest::Approx(own.m_height));
          }
        };
        require_plates(setup.m_top, setup.m_height);
        if(setup.m_edit != Edit::MOVE) {
          require_undoable(history, std::make_unique<SetVisibilityCommand>(
            std::vector{layer}, true));
          require_plates(0, 44);
        }
      }
    }
  }

  TEST_CASE("own_background_fits_own_group_whose_layer_moves_in_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto panel = NodeId();
    {
      auto transaction = Transaction(document);
      auto payload = Group();
      payload.m_padding = Padding(Margins(2, 2, 2, 2), true, true);
      panel = transaction.append(parts.m_artboard,
        make_header("Panel", make_translation(20, 100)), payload);
      transaction.append(
        panel, make_header("Plate"), make_rectangle_shape(64, 34));
      auto rows = transaction.append(
        panel, make_header("Rows", make_translation(2, 2)), Group());
      transaction.append(
        rows, make_header("Row"), make_rectangle_shape(60, 10));
      transaction.append(rows, make_header("Row", make_translation(0, 20)),
        make_rectangle_shape(60, 10));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, panel);
    auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
    auto plate = document.get(copy).m_children.front();
    edit(history, plate, make_fill(plate, Color(1, 0, 0, 1)));
    auto rows = document.get(copy).m_children.back();
    edit(history, rows,
      std::make_unique<SetOpacityCommand>(std::vector{rows}, 0.5));
    REQUIRE(!document.get(rows).get_reference());
    auto row =
      document.get(document.get(panel).m_children.back()).m_children.back();
    require_undoable(history,
      std::make_unique<TranslateCommand>(std::vector{row}, Point(0, 15)));
    for(auto& root : {panel, copy}) {
      auto bounds =
        *get_world_bounds(document, document.get(root).m_children.front());
      REQUIRE(bounds.get_size() == Size(64, 49));
    }
  }

  TEST_CASE("growing_stack_around_changed_group_in_resized_copy") {
    for(auto width : {80, 250}) {
      CAPTURE(width);
      auto document = Document();
      auto parts = build_parts(document);
      auto panel = NodeId();
      auto shape = NodeId();
      {
        auto transaction = Transaction(document);
        auto payload = Group();
        payload.m_padding = Padding(Margins(), true, true);
        panel = transaction.append(parts.m_artboard,
          make_header("Panel", make_translation(20, 100)), payload);
        transaction.append(
          panel, make_header("Backdrop"), make_rectangle_shape(98, 58));
        payload = Group();
        payload.m_stack = Stack(Orientation::VERTICAL);
        payload.m_stack->m_has_background = true;
        payload.m_stack->m_padding = Margins(4, 4, 4, 4);
        auto body = transaction.append(
          panel, make_header("Body", make_translation(0, 30)), payload);
        transaction.append(
          body, make_header("Plate"), make_rectangle_shape(98, 28));
        payload = Group();
        payload.m_stack = Stack(Orientation::HORIZONTAL);
        auto row = transaction.append(
          body, make_header("Row", make_translation(4, 4)), payload);
        transaction.append(row, make_header("Last", make_translation(70, 0)),
          make_rectangle_shape(20, 20));
        shape = transaction.append(
          row, make_header("Shape"), make_rectangle_shape(60, 20));
        payload.m_stack->m_spacing.emplace(shape, 10);
        transaction.replace_payload(row, payload);
        transaction.append(
          panel, make_header("Title"), make_rectangle_shape(40, 20));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, panel);
      auto copy =
        add_instance(history, component, parts.m_artboard, 300, 100);
      auto body = document.get(copy).m_children[1];
      auto row = document.get(body).m_children.back();
      edit(history, body,
        std::make_unique<SetOpacityCommand>(std::vector{row}, 0.5));
      auto get_bounds = [&] (const NodeId& id) {
        return *get_world_bounds(document, id);
      };
      history.execute(make_bounds_command(document, copy,
        Rect(get_bounds(copy).m_x, 200, width, 58), estimate_text_bounds));
      for(auto extent : {60, 90, 120}) {
        history.execute(make_bounds_command(document, shape,
          Rect(24, 134, extent, 20), estimate_text_bounds));
        auto bounds = get_bounds(row);
        REQUIRE(bounds.m_width == doctest::Approx(extent + 30));
        auto plate = get_bounds(document.get(body).m_children.front());
        REQUIRE(plate.m_x == doctest::Approx(bounds.m_x - 4));
        REQUIRE(plate.get_right() == doctest::Approx(bounds.get_right() + 4));
        auto backdrop = get_bounds(document.get(copy).m_children.front());
        REQUIRE(backdrop.get_right() == doctest::Approx(plate.get_right()));
      }
    }
  }

  TEST_CASE("aligned_items_of_stack_with_changed_copy") {
    for(auto is_nested : {false, true}) {
      CAPTURE(is_nested);
      auto document = Document();
      auto parts = build_parts(document);
      auto card = NodeId();
      auto list = NodeId();
      auto items = std::vector<NodeId>();
      {
        auto transaction = Transaction(document);
        card = transaction.append(parts.m_artboard,
          make_header("Card", make_translation(20, 100)), Group());
        auto payload = Group();
        payload.m_stack = Stack(Orientation::VERTICAL);
        list = transaction.append(card, make_header("List"), payload);
        for(auto i = 7; i >= 0; --i) {
          items.push_back(transaction.append(
            list, make_header("Item", make_translation(0, 14 * i)),
            make_rectangle_shape(30, 13)));
          if(i != 7) {
            payload.m_stack->m_spacing.emplace(items.back(), 1);
          }
        }
        transaction.replace_payload(list, payload);
        transaction.append(card, make_header("Mark", make_translation(200, 0)),
          make_rectangle_shape(30, 13));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, card);
      auto copy = add_instance(history, component, parts.m_artboard, 300, 0);
      if(is_nested) {
        auto outer = make_component(history, copy);
        auto outer_copy =
          add_instance(history, outer, parts.m_artboard, 0, 500);
        copy = document.get(outer_copy).m_children.front();
      }
      auto copy_list = document.get(copy).m_children.front();
      for(auto i = 3; i != 7; ++i) {
        edit(history, copy_list, std::make_unique<SetOpacityCommand>(
          std::vector{document.get(copy_list).m_children[i]}, 0.5));
      }
      auto copies = document.get(copy_list).m_children;
      auto require_order = [&] (const std::vector<int>& order) {
        for(auto i = 0; i != 8; ++i) {
          auto place = make_translation(0, 14 * (7 - i));
          auto item = document.get(list).m_children[i];
          REQUIRE(item == items[order[i]]);
          REQUIRE(get_transform(document, item) == place);
          item = document.get(copy_list).m_children[i];
          REQUIRE(item == copies[order[i]]);
          REQUIRE(get_transform(document, item) == place);
        }
      };
      require_order({0, 1, 2, 3, 4, 5, 6, 7});
      history.execute(std::make_unique<AlignCommand>(
        std::vector{items[0], items[6]}, ObjectAlignment::MIDDLE,
        estimate_text_bounds));
      require_order({1, 2, 0, 6, 3, 4, 5, 7});
      REQUIRE(history.undo());
      require_order({0, 1, 2, 3, 4, 5, 6, 7});
    }
  }

  TEST_CASE("ungrouped_item_in_hidden_stack_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    auto indicator = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), Group());
      auto payload = Group();
      payload.m_stack = Stack(Orientation::HORIZONTAL);
      auto controls =
        transaction.append(card, make_header("Controls"), payload);
      transaction.append(controls,
        make_header("Button", make_translation(9, 0)),
        make_rectangle_shape(16, 16));
      indicator = transaction.append(controls,
        make_header("Indicator", make_translation(0, 5)), Group());
      transaction.append(
        indicator, make_header("Icon"), make_rectangle_shape(5, 6));
      transaction.append(indicator,
        make_header("Arrow", make_translation(5, 12) *
          make_rotation(std::numbers::pi, Point())),
        make_rectangle_shape(5, 6));
      payload.m_stack->m_spacing.emplace(indicator, 4);
      transaction.replace_payload(controls, payload);
      transaction.append(card, make_header("Label", make_translation(60, 0)),
        make_rectangle_shape(30, 16));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto hidden = add_instance(history, component, parts.m_artboard, 200, 0);
    edit(history, hidden, std::make_unique<SetVisibilityCommand>(
      std::vector{document.get(hidden).m_children.front()}, false));
    auto require_places = [&] (
        const NodeId& root, const std::vector<double>& expected) {
      auto places = std::vector<double>();
      auto controls = document.get(root).m_children.front();
      for(auto& child : document.get(controls).m_children) {
        places.push_back(get_transform(document, child).m_tx);
      }
      REQUIRE(places == expected);
    };
    require_places(card, {9, 0});
    require_places(hidden, {9, 0});
    history.execute(std::make_unique<UngroupCommand>(std::vector{indicator}));
    require_places(card, {14, 5, 5});
    require_places(hidden, {9, 0, 5});
    REQUIRE(history.undo());
    require_places(card, {9, 0});
    require_places(hidden, {9, 0});
  }

  TEST_CASE("spacing_of_hidden_stack_in_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    auto controls = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), Group());
      auto payload = Group();
      payload.m_stack = Stack(Orientation::HORIZONTAL);
      controls = transaction.append(card, make_header("Controls"), payload);
      transaction.append(controls,
        make_header("Button", make_translation(9, 0)),
        make_rectangle_shape(16, 16));
      auto indicator = transaction.append(
        controls, make_header("Indicator"), make_rectangle_shape(5, 16));
      payload.m_stack->m_spacing.emplace(indicator, 4);
      transaction.replace_payload(controls, payload);
      transaction.append(card, make_header("Label", make_translation(60, 0)),
        make_rectangle_shape(30, 16));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{controls}, false));
    auto copy = add_instance(history, component, parts.m_artboard, 200, 0);
    auto changed = add_instance(history, component, parts.m_artboard, 400, 0);
    auto find_button = [&] (const NodeId& root) {
      return document.get(
        document.get(root).m_children.front()).m_children.front();
    };
    edit(history, changed, std::make_unique<SetOpacityCommand>(
      std::vector{find_button(changed)}, 0.5));
    auto require_places = [&] (double x) {
      for(auto& root : {card, copy, changed}) {
        REQUIRE(get_transform(document, find_button(root)) ==
          make_translation(x, 0));
      }
    };
    require_places(9);
    history.execute(std::make_unique<SetStackSpacingCommand>(
      std::vector{controls}, 17, estimate_text_bounds));
    require_places(22);
    REQUIRE(history.undo());
    require_places(9);
  }

  TEST_CASE("changed_item_of_hidden_stack_in_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    auto list = NodeId();
    auto item = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), Group());
      auto payload = Group();
      payload.m_stack = Stack(Orientation::HORIZONTAL);
      list = transaction.append(card, make_header("List"), payload);
      transaction.append(list, make_header("Last", make_translation(100, 0)),
        make_rectangle_shape(40, 24));
      item = transaction.append(list,
        make_header("Item", make_translation(50, 0)),
        make_rectangle_shape(40, 24));
      auto first = transaction.append(
        list, make_header("First"), make_rectangle_shape(40, 24));
      payload.m_stack->m_spacing.emplace(item, 10);
      payload.m_stack->m_spacing.emplace(first, 10);
      transaction.replace_payload(list, payload);
      transaction.append(card, make_header("Mark", make_translation(200, 0)),
        make_rectangle_shape(30, 13));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{list}, false));
    auto shown = add_instance(history, component, parts.m_artboard, 300, 0);
    edit(history, shown, std::make_unique<SetVisibilityCommand>(
      std::vector{document.get(shown).m_children.front()}, true));
    auto hidden = add_instance(history, component, parts.m_artboard, 600, 0);
    auto get_place = [&] (const NodeId& root) {
      auto& stack = document.get(root).m_children.front();
      return get_transform(
        document, document.get(stack).m_children.front()).m_tx;
    };
    auto bounds = *get_world_bounds(document, item);
    history.execute(make_bounds_command(document, item,
      Rect(bounds.m_x, bounds.m_y, 60, 24), estimate_text_bounds));
    auto require_places = [&] (double hidden_place, double shown_place) {
      REQUIRE(get_place(card) == doctest::Approx(hidden_place));
      REQUIRE(get_place(hidden) == doctest::Approx(hidden_place));
      REQUIRE(get_place(shown) == doctest::Approx(shown_place));
    };
    require_places(100, 120);
    REQUIRE(history.undo());
    require_places(100, 100);
    REQUIRE(history.redo());
    require_places(100, 120);
    history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{item}, false));
    require_places(100, 50);
    history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{item}, true));
    require_places(100, 120);
    history.execute(std::make_unique<DeleteCommand>(std::vector{item}));
    require_places(100, 50);
    REQUIRE(history.undo());
    require_places(100, 120);
  }

  TEST_CASE("spacing_beside_item_changed_by_copy") {
    for(auto is_hidden : {false, true}) {
      CAPTURE(is_hidden);
      auto document = Document();
      auto parts = build_parts(document);
      auto card = NodeId();
      auto list = NodeId();
      {
        auto transaction = Transaction(document);
        card = transaction.append(parts.m_artboard,
          make_header("Card", make_translation(20, 100)), Group());
        auto payload = Group();
        payload.m_stack = Stack(Orientation::HORIZONTAL);
        list = transaction.append(card, make_header("List"), payload);
        for(auto i = 2; i >= 0; --i) {
          auto item = transaction.append(list,
            make_header("Item", make_translation(50 * i, 0)),
            make_rectangle_shape(40, 24));
          if(i != 2) {
            payload.m_stack->m_spacing.emplace(item, 10);
          }
        }
        transaction.replace_payload(list, payload);
        transaction.append(card, make_header("Mark", make_translation(200, 0)),
          make_rectangle_shape(30, 13));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, card);
      history.execute(std::make_unique<SetVisibilityCommand>(
        std::vector{list}, !is_hidden));
      auto copy = add_instance(history, component, parts.m_artboard, 300, 0);
      auto stack = document.get(copy).m_children.front();
      edit(history, copy, std::make_unique<SetOpacityCommand>(
        std::vector{document.get(stack).m_children[1]}, 0.5));
      edit(history, copy, std::make_unique<SetVisibilityCommand>(
        std::vector{stack}, true));
      auto require_places = [&] (double gap) {
        auto& children = document.get(stack).m_children;
        for(auto i = std::size_t(0); i != children.size(); ++i) {
          REQUIRE(get_transform(document, children[i]).m_tx ==
            doctest::Approx((40 + gap) * (2 - static_cast<double>(i))));
        }
      };
      history.execute(std::make_unique<SetStackSpacingCommand>(
        std::vector{list}, 25, estimate_text_bounds));
      require_places(25);
      REQUIRE(history.undo());
      require_places(10);
      REQUIRE(history.redo());
      require_places(25);
    }
  }

  TEST_CASE("spacing_beside_item_moved_by_copy") {
    for(auto index = std::size_t(0); index != 3; ++index) {
      CAPTURE(index);
      auto document = Document();
      auto parts = build_parts(document);
      auto card = NodeId();
      auto list = NodeId();
      {
        auto transaction = Transaction(document);
        card = transaction.append(parts.m_artboard,
          make_header("Card", make_translation(20, 100)), Group());
        auto payload = Group();
        payload.m_stack = Stack(Orientation::HORIZONTAL);
        list = transaction.append(card, make_header("List"), payload);
        for(auto i = 2; i >= 0; --i) {
          auto item = transaction.append(list,
            make_header("Item", make_translation(50 * i, 0)),
            make_rectangle_shape(40, 24));
          if(i != 2) {
            payload.m_stack->m_spacing.emplace(item, 10);
          }
        }
        transaction.replace_payload(list, payload);
        transaction.append(card, make_header("Mark", make_translation(200, 0)),
          make_rectangle_shape(30, 13));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, card);
      auto copy = add_instance(history, component, parts.m_artboard, 300, 0);
      auto stack = document.get(copy).m_children.front();
      edit(history, copy, std::make_unique<TranslateCommand>(
        std::vector{document.get(stack).m_children[index]}, Point(5, 0)));
      auto require_places = [&] (double gap) {
        auto& children = document.get(stack).m_children;
        for(auto i = std::size_t(0); i != children.size(); ++i) {
          REQUIRE(get_transform(document, children[i]).m_tx ==
            doctest::Approx((40 + gap) * (2 - static_cast<double>(i))));
        }
      };
      require_places(10);
      history.execute(std::make_unique<SetStackSpacingCommand>(
        std::vector{list}, 25, estimate_text_bounds));
      require_places(25);
      REQUIRE(history.undo());
      require_places(10);
      REQUIRE(history.redo());
      require_places(25);
    }
  }

  TEST_CASE("last_item_shown_in_nested_copy_of_hidden_stack") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    auto list = NodeId();
    auto last = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), Group());
      auto payload = Group();
      payload.m_stack = Stack(Orientation::HORIZONTAL);
      list = transaction.append(card, make_header("List"), payload);
      for(auto i = 2; i >= 0; --i) {
        auto item = transaction.append(list,
          make_header("Item", make_translation(50 * i, 0)),
          make_rectangle_shape(40, 24));
        if(i == 2) {
          last = item;
        } else {
          payload.m_stack->m_spacing.emplace(item, 10);
        }
      }
      transaction.replace_payload(list, payload);
      transaction.append(card, make_header("Mark", make_translation(200, 0)),
        make_rectangle_shape(30, 13));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{last}, false));
    history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{list}, false));
    auto inner = add_instance(history, component, parts.m_artboard, 300, 0);
    auto outer = make_component(history, inner);
    auto copy = document.get(add_instance(
      history, outer, parts.m_artboard, 0, 300)).m_children.front();
    auto stack = document.get(copy).m_children.front();
    history.execute(make_instance_edit(document, std::vector{stack},
      std::make_unique<SetVisibilityCommand>(std::vector{stack}, true)));
    auto require_places = [&] {
      auto& children = document.get(stack).m_children;
      for(auto i = std::size_t(0); i != children.size(); ++i) {
        REQUIRE(get_transform(document, children[i]).m_tx ==
          doctest::Approx(50 * (2 - static_cast<double>(i))));
      }
    };
    history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{last}, true));
    require_places();
    REQUIRE(history.undo());
    REQUIRE(history.redo());
    require_places();
  }

  TEST_CASE("stack_item_with_all_contents_hidden") {
    for(auto is_grid : {false, true}) {
      CAPTURE(is_grid);
      auto document = Document();
      auto parts = build_parts(document);
      auto card = NodeId();
      auto list = NodeId();
      auto child = NodeId();
      {
        auto transaction = Transaction(document);
        card = transaction.append(parts.m_artboard,
          make_header("Card", make_translation(20, 100)), Group());
        list = transaction.append(card, make_header("List"), Group());
        transaction.append(list, make_header("Last", make_translation(0, 70)),
          make_rectangle_shape(50, 20));
        auto payload = Group();
        if(!is_grid) {
          payload.m_scroll_group =
            ScrollGroup(ScrollDirection::VERTICAL, Size(20, 20));
        }
        auto box = transaction.append(
          list, make_header("Box", make_translation(0, 40)), payload);
        child = transaction.append(
          box, make_header("Child"), make_rectangle_shape(20, 20));
        transaction.append(
          list, make_header("First"), make_rectangle_shape(50, 30));
        transaction.append(card, make_header("Mark", make_translation(200, 0)),
          make_rectangle_shape(30, 13));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      if(is_grid) {
        history.execute(
          std::make_unique<RepeatGridCommand>(std::vector{child}));
      }
      history.execute(std::make_unique<SetStackCommand>(
        std::vector{list}, Orientation::VERTICAL, estimate_text_bounds));
      auto component = make_component(history, card);
      auto copy = add_instance(history, component, parts.m_artboard, 300, 0);
      auto get_place = [&] (const NodeId& root) {
        auto& stack = document.get(root).m_children.front();
        return get_transform(
          document, document.get(stack).m_children.front()).m_ty;
      };
      auto get_height = [&] (const NodeId& root) {
        return document.get(
          root).get_group()->m_component_instance->m_size.m_height;
      };
      auto place = get_place(card);
      auto height = get_height(card);
      auto first = document.get(list).m_children.back();
      history.execute(std::make_unique<SetVisibilityCommand>(
        std::vector{child}, false));
      REQUIRE(get_place(card) == doctest::Approx(place));
      REQUIRE(get_place(copy) == doctest::Approx(place));
      REQUIRE(get_height(card) == doctest::Approx(height));
      REQUIRE(get_height(copy) == doctest::Approx(height));
      auto bounds = *get_world_bounds(document, first);
      history.execute(make_bounds_command(document, first,
        Rect(bounds.m_x, bounds.m_y, 50, 45), estimate_text_bounds));
      REQUIRE(get_place(card) == doctest::Approx(place + 15));
      REQUIRE(get_place(copy) == doctest::Approx(place + 15));
      history.execute(std::make_unique<SetVisibilityCommand>(
        std::vector{child}, true));
      REQUIRE(get_place(card) == doctest::Approx(place + 15));
      while(history.undo()) {}
      while(history.redo()) {}
      REQUIRE(get_place(copy) == doctest::Approx(place + 15));
    }
  }

  TEST_CASE("last_item_changed_by_copy_moves_up") {
    for(auto index = std::size_t(0); index != 2; ++index) {
      CAPTURE(index);
      auto document = Document();
      auto parts = build_parts(document);
      auto card = NodeId();
      auto list = NodeId();
      auto items = std::vector<NodeId>();
      {
        auto transaction = Transaction(document);
        card = transaction.append(parts.m_artboard,
          make_header("Card", make_translation(20, 100)), Group());
        auto payload = Group();
        payload.m_stack = Stack(Orientation::VERTICAL);
        list = transaction.append(card, make_header("List"), payload);
        for(auto i = 2; i >= 0; --i) {
          items.push_back(transaction.append(list,
            make_header("Item", make_translation(0, 30 * i)),
            make_rectangle_shape(30, 20)));
          if(i != 2) {
            payload.m_stack->m_spacing.emplace(items.back(), 10);
          }
        }
        transaction.replace_payload(list, payload);
        transaction.append(card, make_header("Mark", make_translation(200, 0)),
          make_rectangle_shape(30, 13));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, card);
      auto copy = add_instance(history, component, parts.m_artboard, 300, 0);
      auto copy_list = document.get(copy).m_children.front();
      auto item = document.get(copy_list).m_children[index];
      edit(history, copy, std::make_unique<SetOpacityCommand>(
        std::vector{item}, 0.5));
      auto require_places = [&] {
        for(auto& root : {list, copy_list}) {
          auto& children = document.get(root).m_children;
          for(auto i = std::size_t(0); i != children.size(); ++i) {
            REQUIRE(get_transform(document, children[i]).m_ty ==
              doctest::Approx(30 * (2 - static_cast<double>(i))));
          }
        }
      };
      history.execute(std::make_unique<TranslateCommand>(
        std::vector{items[0]}, Point(0, -33)));
      REQUIRE(document.get(list).m_children ==
        std::vector{items[1], items[0], items[2]});
      REQUIRE(document.get(copy_list).m_children[1 - index] == item);
      require_places();
      REQUIRE(history.undo());
      require_places();
      REQUIRE(history.redo());
      require_places();
    }
  }

  TEST_CASE("item_moved_sideways_by_copy_follows_new_order") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    auto list = NodeId();
    auto items = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), Group());
      auto payload = Group();
      payload.m_stack = Stack(Orientation::VERTICAL);
      list = transaction.append(card, make_header("List"), payload);
      for(auto i = 4; i >= 0; --i) {
        items.push_back(transaction.append(list,
          make_header("Item", make_translation(0, 30 * i)),
          make_rectangle_shape(30, 20)));
        if(i != 4) {
          payload.m_stack->m_spacing.emplace(items.back(), 10);
        }
      }
      transaction.replace_payload(list, payload);
      transaction.append(card, make_header("Mark", make_translation(200, 0)),
        make_rectangle_shape(30, 13));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto copy = add_instance(history, component, parts.m_artboard, 300, 0);
    auto copy_list = document.get(copy).m_children.front();
    auto item = document.get(copy_list).m_children[2];
    edit(history, copy, std::make_unique<TranslateCommand>(
      std::vector{item}, Point(40, 0)));
    history.execute(std::make_unique<AlignCommand>(
      std::vector{items[0], items[2]}, ObjectAlignment::MIDDLE,
      estimate_text_bounds));
    REQUIRE(document.get(list).m_children == std::vector{
      items[0], items[2], items[1], items[3], items[4]});
    auto& children = document.get(copy_list).m_children;
    REQUIRE(children[1] == item);
    for(auto i = std::size_t(0); i != children.size(); ++i) {
      REQUIRE(get_transform(document, children[i]) ==
        make_translation(i == 1 ? 40 : 0, 30 * (4 - static_cast<double>(i))));
    }
  }

  TEST_CASE("item_moved_across_stack_beside_hidden_item") {
    auto document = Document();
    auto parts = build_parts(document);
    auto stack = NodeId();
    auto hidden = NodeId();
    auto first = NodeId();
    {
      auto transaction = Transaction(document);
      stack = transaction.append(parts.m_artboard,
        make_header("Stack", make_translation(20, 100)), Group());
      transaction.append(stack, make_header("Last", make_translation(70, 0)),
        make_rectangle_shape(20, 20));
      hidden = transaction.append(stack,
        make_header("Hidden", make_translation(35, 0)),
        make_rectangle_shape(30, 20));
      first = transaction.append(stack, make_header("First"),
        make_rectangle_shape(30, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{stack}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto component = make_component(history, stack);
    auto copy = add_instance(history, component, parts.m_artboard, 300, 0);
    edit(history, hidden, std::make_unique<SetVisibilityCommand>(
      std::vector{hidden}, false));
    auto shown = document.get(copy).m_children[1];
    edit(history, shown, std::make_unique<SetVisibilityCommand>(
      std::vector{shown}, true));
    auto get_places = [&] {
      auto places = std::vector<double>();
      for(auto& child : document.get(copy).m_children) {
        places.push_back(get_world_bounds(document, child)->m_x);
      }
      return places;
    };
    auto places = get_places();
    auto children = document.get(stack).m_children;
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{first}, Point(0, 3)));
    REQUIRE(document.get(stack).m_children == children);
    REQUIRE(get_places() == places);
  }

  TEST_CASE("layers_of_group_stay_aligned_in_resized_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    auto mark = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), Group());
      transaction.append(
        card, make_header("Plate"), make_rectangle_shape(120, 40));
      auto rows = transaction.append(card, make_header("Rows"), Group());
      auto header = make_header("Row", make_translation(0, 1));
      header.m_constraints.m_is_custom = true;
      header.m_constraints.m_width = true;
      auto row = transaction.append(rows, header, Group());
      transaction.append(
        row, make_header("Fill"), make_rectangle_shape(120, 14));
      mark = transaction.append(row,
        make_header("Mark", make_translation(34, 2)),
        make_rectangle_shape(6, 6));
      transaction.append(
        rows, make_header("Separator"), make_rectangle_shape(120, 1));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto copy = add_instance(history, component, parts.m_artboard, 300, 0);
    history.execute(make_bounds_command(document, copy,
      Rect(300, 0, 112, 40), estimate_text_bounds));
    auto layers = document.get_children(document.get_children(copy).back());
    edit(history, layers.back(), make_bounds_command(document, layers.back(),
      Rect(0, 0, 110, 1), estimate_text_bounds));
    {
      auto transaction = Transaction(document);
      auto reference = *document.get(layers.front()).get_reference();
      reference.m_transform = std::nullopt;
      transaction.replace_payload(layers.front(), reference);
      transaction.commit();
    }
    auto get_left = [&] (const NodeId& id) {
      return get_world_bounds(document, id)->m_x;
    };
    REQUIRE(get_left(layers.front()) == get_left(layers.back()));
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{mark}, Point(0, 1)));
    REQUIRE(get_left(layers.front()) ==
      doctest::Approx(get_left(layers.back())));
  }

  TEST_CASE("stack_item_with_own_frame_in_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto stack = NodeId();
    auto first = NodeId();
    {
      auto transaction = Transaction(document);
      stack = transaction.append(parts.m_artboard,
        make_header("Stack", make_translation(20, 100)), Group());
      auto item = transaction.append(stack,
        make_header("Item", make_translation(30, 10)), Group());
      transaction.append(item, make_header("Content", make_translation(25, 5)),
        make_rectangle_shape(10, 10));
      transaction.append(item, make_header("Frame"),
        make_rectangle_shape(40, 20));
      first = transaction.append(stack, make_header("First"),
        make_rectangle_shape(20, 30));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{stack}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto component = make_component(history, stack);
    auto copy = add_instance(history, component, parts.m_artboard, 300, 0);
    auto item = document.get(copy).m_children.front();
    auto layers = document.get(item).m_children;
    {
      auto transaction = Transaction(document);
      auto offset = [&] (const NodeId& id, double delta) {
        auto reference = *document.get(id).get_reference();
        reference.m_transform =
          make_translation(0, delta) * get_transform(document, id);
        transaction.replace_payload(id, reference);
      };
      offset(item, -20);
      for(auto& layer : layers) {
        offset(layer, 20);
      }
      transaction.commit();
    }
    auto content = *get_world_bounds(document, layers.front());
    auto bounds = *get_world_bounds(document, first);
    history.execute(make_bounds_command(document, first,
      Rect(bounds.m_x, bounds.m_y, 14, 30), estimate_text_bounds));
    auto moved = *get_world_bounds(document, layers.front());
    REQUIRE(moved.m_x == doctest::Approx(content.m_x - 6));
    REQUIRE(moved.m_y == doctest::Approx(content.m_y));
  }

  TEST_CASE("background_moved_off_content_in_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto card = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(20, 100)), Group());
      auto payload = Group();
      payload.m_padding = Padding(Margins(5, 5, 5, 5), true, true);
      auto panel = transaction.append(card, make_header("Panel"), payload);
      transaction.append(
        panel, make_header("Plate"), make_rectangle_shape(26, 26));
      transaction.append(panel, make_header("Mark", make_translation(5, 5)),
        make_rectangle_shape(16, 16));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
    auto get_panel = [&] (const NodeId& root) {
      return document.get(root).m_children.front();
    };
    auto require_plates = [&] (double left, bool has_background) {
      for(auto& root : {card, copy}) {
        auto panel = get_panel(root);
        REQUIRE(resolve_node(document, panel).get_group()->m_padding->
          m_has_background == has_background);
        auto plate = document.get(panel).m_children.front();
        REQUIRE(get_world_bounds(document, plate)->m_x -
          get_world_bounds(document, document.get(panel).m_children.back())->
            m_x == left);
      }
    };
    auto plate = document.get(get_panel(card)).m_children.front();
    require_undoable(history, std::make_unique<TranslateCommand>(
      std::vector{plate}, Point(-90, 0)));
    require_plates(-95, false);
    require_undoable(history,
      std::make_unique<TranslateCommand>(std::vector{plate}, Point(90, 0)));
    require_plates(-5, true);
  }

  TEST_CASE("own_background_follows_main_placed_within_tolerance") {
    for(auto offset : {0.0, 0.0001}) {
      CAPTURE(offset);
      auto document = Document();
      auto parts = build_parts(document);
      auto button = NodeId();
      {
        auto transaction = Transaction(document);
        auto payload = Group();
        payload.m_padding = Padding(Margins(5, 5, 5, 5), true, true);
        button = transaction.append(parts.m_artboard,
          make_header("Button", make_translation(20, 100)), payload);
        transaction.append(
          button, make_header("Plate"), make_rectangle_shape(26, 26));
        transaction.append(button, make_header("Mark", make_translation(5, 5)),
          make_rectangle_shape(16, 16));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, button);
      auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
      auto plate = document.get(button).m_children.front();
      auto own = document.get(copy).m_children.front();
      {
        auto transaction = Transaction(document);
        materialize_reference(document, transaction, own);
        for(auto& id : {get_master_node(document, button, plate), own}) {
          auto header = document.get(id).m_header;
          header.m_transform = make_translation(0, -offset);
          transaction.replace_header(header);
        }
        transaction.commit();
      }
      auto mark = document.get(button).m_children.back();
      require_undoable(history, std::make_unique<TranslateCommand>(
        std::vector{mark}, Point(7, 3)));
      for(auto& root : {button, copy}) {
        auto& children = document.get(root).m_children;
        auto bounds = *get_world_bounds(document, children.front());
        auto frame = get_world_transform(document, root);
        REQUIRE(bounds.m_x - frame.m_tx == doctest::Approx(7));
        REQUIRE(std::abs(bounds.m_y - frame.m_ty - 3) <= 0.001);
        REQUIRE(bounds.get_size() == Size(26, 26));
        REQUIRE(get_transform(document, children.back()) ==
          make_translation(12, 8));
      }
    }
  }

  TEST_CASE("own_wider_content_keeps_padding_when_main_content_moves") {
    for(auto offset : {0.0, 0.0001}) {
      CAPTURE(offset);
      auto document = Document();
      auto parts = build_parts(document);
      auto cell = NodeId();
      auto make_centered = [] (double width) {
        auto shape = Shape();
        shape.m_geometry = RectangleShape(Rect(-width / 2, 0, width, 14));
        return shape;
      };
      {
        auto transaction = Transaction(document);
        cell = transaction.append(parts.m_artboard,
          make_header("Cell", make_translation(20, 100)), Group());
        auto payload = Group();
        payload.m_padding = Padding(Margins(5, 2, 5, 2), true, true);
        auto tag = transaction.append(
          cell, make_header("Tag", make_translation(8, 4)), payload);
        transaction.append(
          tag, make_header("Plate"), make_rectangle_shape(32, 18));
        transaction.append(tag, make_header("Mark", make_translation(16, 2)),
          make_centered(22));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, cell);
      auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
      auto get_layer = [&] (const NodeId& root, std::size_t index) {
        return document.get(
          document.get(root).m_children.front()).m_children[index];
      };
      auto own = document.get(copy).m_children.front();
      edit(history, own,
        std::make_unique<TranslateCommand>(std::vector{own}, Point(4, 0)));
      {
        auto transaction = Transaction(document);
        for(auto i : {0, 1}) {
          materialize_reference(document, transaction, get_layer(copy, i));
        }
        auto header = document.get(get_layer(copy, 0)).m_header;
        header.m_transform = make_translation(-4, 0);
        transaction.replace_header(header);
        transaction.replace_payload(
          get_layer(copy, 0), make_rectangle_shape(40, 18));
        transaction.replace_payload(get_layer(copy, 1), make_centered(30));
        header = document.get(
          get_master_node(document, cell, get_layer(cell, 0))).m_header;
        header.m_transform = make_translation(-offset, 0);
        transaction.replace_header(header);
        transaction.commit();
      }
      require_undoable(history, std::make_unique<TranslateCommand>(
        std::vector{get_layer(cell, 1)}, Point(4, 0)));
      for(auto& root : {cell, copy}) {
        auto plate = *get_world_bounds(document, get_layer(root, 0));
        auto mark = *get_world_bounds(document, get_layer(root, 1));
        REQUIRE(plate.m_x == doctest::Approx(mark.m_x - 5));
        REQUIRE(plate.m_width == doctest::Approx(mark.m_width + 10));
      }
    }
  }

  TEST_CASE("layers_added_at_index_of_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto column = NodeId();
    {
      auto transaction = Transaction(document);
      auto payload = Group();
      payload.m_stack = Stack();
      column = transaction.append(parts.m_artboard,
        make_header("Column", make_translation(20, 20)), payload);
      for(auto i = 0; i != 5; ++i) {
        transaction.append(column,
          make_header("Bar", make_translation(0, 80 - 20 * i)),
          make_rectangle_shape(50, 20));
      }
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, column);
    auto copies = std::vector<NodeId>();
    for(auto i = 0; i != 4; ++i) {
      copies.push_back(add_instance(
        history, component, parts.m_artboard, 100 + 60 * i, 20));
    }
    auto reordered = document.get(copies[1]).m_children[3];
    edit(history, reordered, std::make_unique<ReparentCommand>(
      std::vector{reordered}, copies[1], 1));
    auto removed = document.get(copies[2]).m_children[1];
    edit(history, removed,
      std::make_unique<DeleteCommand>(std::vector{removed}));
    history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
      copies[3], make_header("Own"), make_rectangle_shape(50, 10)));
    auto own = document.get(copies[3]).m_children.back();
    edit(history, own, std::make_unique<ReparentCommand>(
      std::vector{own}, copies[3], 0));
    auto layer = document.get(column).m_children[3];
    auto require_added = [&] (std::unique_ptr<Command> command) {
      auto counts = std::vector<std::size_t>();
      for(auto& copy : copies) {
        counts.push_back(document.get(copy).m_children.size());
      }
      auto count = document.get(column).m_children.size();
      auto& made = *require_undoable(history, std::move(command));
      auto added = made.get_selection()->front();
      auto index = get_index(document, added);
      auto source = get_master_node(document, column, added);
      for(auto i = std::size_t(0); i != copies.size(); ++i) {
        CAPTURE(i);
        auto& children = document.get(copies[i]).m_children;
        REQUIRE(children.size() + count ==
          counts[i] + document.get(column).m_children.size());
        REQUIRE(get_master_node(document, copies[i], children[index]) ==
          source);
        for(auto j = std::size_t(1); j != children.size(); ++j) {
          CAPTURE(j);
          REQUIRE(get_world_bounds(document, children[j])->get_bottom() <=
            get_world_bounds(document, children[j - 1])->m_y);
        }
      }
      require_xd_form(document);
      REQUIRE(history.undo());
    };
    SUBCASE("group") {
      require_added(std::make_unique<GroupCommand>(std::vector{layer}));
    }
    SUBCASE("repeat_grid") {
      require_added(std::make_unique<RepeatGridCommand>(std::vector{layer}));
    }
    SUBCASE("duplicate") {
      require_added(std::make_unique<DuplicateCommand>(std::vector{layer}));
    }
  }

  TEST_CASE("item_grown_in_stack_with_own_order") {
    for(auto is_nested : {false, true}) {
      CAPTURE(is_nested);
      auto document = Document();
      auto parts = build_parts(document);
      auto bar = NodeId();
      {
        auto transaction = Transaction(document);
        bar = transaction.append(parts.m_artboard,
          make_header("Bar", make_translation(20, 100)), Group());
        auto row = bar;
        if(is_nested) {
          row = transaction.append(bar, make_header("Row"), Group());
          transaction.append(bar, make_header("Foot", make_translation(0, 40)),
            make_rectangle_shape(110, 5));
        }
        auto payload = Group();
        payload.m_stack = Stack();
        payload.m_stack->m_orientation = Orientation::HORIZONTAL;
        auto place = 110.0;
        for(auto width : {36.0, 24.0, 30.0}) {
          place -= width;
          auto item = transaction.append(row,
            make_header("Item", make_translation(place, 0)),
            make_rectangle_shape(width, 30));
          if(width != 36) {
            payload.m_stack->m_spacing.emplace(item, 10);
          }
          place -= 10;
        }
        transaction.replace_payload(row, payload);
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, bar);
      auto get_row = [&] (const NodeId& root) {
        return is_nested ? document.get(root).m_children.front() : root;
      };
      auto copies = std::vector<NodeId>();
      for(auto i = 0; i != 3; ++i) {
        copies.push_back(add_instance(
          history, component, parts.m_artboard, 200, 60 * i));
      }
      auto last = document.get(get_row(copies[0])).m_children.front();
      edit(history, last, std::make_unique<ReparentCommand>(
        std::vector{last}, get_row(copies[0]), 2));
      auto middle = document.get(get_row(copies[1])).m_children[1];
      edit(history, middle,
        std::make_unique<DeleteCommand>(std::vector{middle}));
      auto first = document.get(get_row(copies[2])).m_children.back();
      edit(history, first,
        std::make_unique<DuplicateCommand>(std::vector{first}));
      for(auto& copy : copies) {
        auto items = document.get(get_row(copy)).m_children;
        auto payload = *document.get(get_row(copy)).get_group();
        for(auto& item : items) {
          if(get_role(document, copy).m_sync_map.contains(item)) {
            refer(document, item);
          }
        }
        auto transaction = Transaction(document);
        transaction.replace_payload(get_row(copy), payload);
        transaction.commit();
      }
      document.clear_history();
      auto editing = History(document);
      auto get_spans = [&] (const NodeId& root) {
        auto spans = std::vector<std::pair<double, double>>();
        for(auto& item : document.get(get_row(root)).m_children) {
          auto bounds = *get_world_bounds(document, item);
          spans.emplace_back(bounds.m_x, bounds.get_right());
        }
        return spans;
      };
      auto items = document.get(get_row(bar)).m_children;
      for(auto& item : items) {
        CAPTURE(&item - items.data());
        auto spans = std::vector<std::vector<std::pair<double, double>>>();
        for(auto& copy : copies) {
          spans.push_back(get_spans(copy));
        }
        auto bounds = *get_world_bounds(document, item);
        require_undoable(editing, make_bounds_command(document, item,
          Rect(bounds.m_x, bounds.m_y, bounds.m_width + 20, bounds.m_height),
          estimate_text_bounds));
        for(auto i = std::size_t(0); i != copies.size(); ++i) {
          CAPTURE(i);
          auto grown = get_spans(copies[i]);
          REQUIRE(grown.size() == spans[i].size());
          for(auto j = std::size_t(1); j < grown.size(); ++j) {
            REQUIRE(grown[j - 1].first - grown[j].second ==
              doctest::Approx(spans[i][j - 1].first - spans[i][j].second));
          }
        }
        require_xd_form(document);
        REQUIRE(editing.undo());
      }
    }
  }

  TEST_CASE("instances_grown_in_stack") {
    auto document = Document();
    auto parts = build_parts(document);
    auto cell = NodeId();
    auto bar = NodeId();
    auto row = NodeId();
    {
      auto transaction = Transaction(document);
      cell = transaction.append(parts.m_artboard,
        make_header("Cell", make_translation(20, 100)), Group());
      transaction.append(
        cell, make_header("Plate"), make_rectangle_shape(60, 26));
      auto handle = transaction.append(
        cell, make_header("Handle", make_translation(50, 5)), Group());
      bar = transaction.append(
        handle, make_header("Bar"), make_rectangle_shape(8, 8));
      row = transaction.append(parts.m_artboard,
        make_header("Row", make_translation(20, 200)), Group());
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, cell);
    auto instances = std::vector<NodeId>();
    for(auto i = 0; i != 3; ++i) {
      instances.push_back(
        add_instance(history, component, row, 64 * i, 0));
    }
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{row}, Orientation::HORIZONTAL, estimate_text_bounds));
    for(auto& instance : instances) {
      auto handle = document.get(instance).m_children.back();
      refer(document, document.get(handle).m_children.front());
    }
    require_undoable(history, std::make_unique<TranslateCommand>(
      std::vector{bar}, Point(20, 0)));
    for(auto i = std::size_t(0); i != instances.size(); ++i) {
      CAPTURE(i);
      auto bounds = *get_world_bounds(document, instances[i]);
      REQUIRE(bounds.m_width == doctest::Approx(78));
      REQUIRE(bounds.m_x == doctest::Approx(20 + 82 * i));
    }
    require_xd_form(document);
  }

  TEST_CASE("layer_moved_in_nested_instance_of_resized_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto tag = NodeId();
    auto bar = NodeId();
    {
      auto transaction = Transaction(document);
      tag = transaction.append(parts.m_artboard,
        make_header("Tag", make_translation(20, 100)), Group());
      auto plate = make_header("Plate");
      plate.m_constraints.m_is_custom = true;
      plate.m_constraints.m_left = true;
      plate.m_constraints.m_right = true;
      transaction.append(tag, plate, make_rectangle_shape(80, 20));
      auto dot = make_header("Dot", make_translation(10, 5));
      dot.m_constraints.m_is_custom = true;
      dot.m_constraints.m_left = true;
      dot.m_constraints.m_width = true;
      transaction.append(tag, dot, make_rectangle_shape(10, 10));
      auto label = make_header("Label", make_translation(50, 6));
      label.m_constraints.m_is_custom = true;
      label.m_constraints.m_right = true;
      label.m_constraints.m_width = true;
      transaction.append(tag, label, make_rectangle_shape(20, 8));
      bar = transaction.append(parts.m_artboard,
        make_header("Bar", make_translation(20, 200)), Group());
      transaction.append(
        bar, make_header("Base"), make_rectangle_shape(300, 100));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, tag);
    auto items = std::vector<NodeId>();
    for(auto is_wide : {false, true}) {
      auto item = add_instance(
        history, component, bar, 20, is_wide ? 40 : 10);
      auto header = document.get(item).m_header;
      header.m_constraints.m_is_custom = true;
      header.m_constraints.m_left = true;
      header.m_constraints.m_right = is_wide;
      header.m_constraints.m_width = !is_wide;
      auto transaction = Transaction(document);
      transaction.replace_header(header);
      transaction.commit();
      items.push_back(item);
    }
    auto outer = make_component(history, bar);
    auto copy =
      add_instance(history, outer, parts.m_artboard, 20, 400);
    edit(history, copy, make_bounds_command(
      document, copy, Rect(20, 400, 360, 100), estimate_text_bounds));
    auto get_place = [&] (const NodeId& root, int item, int layer) {
      auto& parent = document.get(document.get(root).m_children[item + 1]);
      return get_transform(document, parent.m_children[layer]).m_tx;
    };
    REQUIRE(get_place(copy, 0, 2) == doctest::Approx(50));
    REQUIRE(get_place(copy, 1, 2) == doctest::Approx(110));
    auto dot = document.get(document.get(copy).m_children[1]).m_children[1];
    {
      auto transaction = Transaction(document);
      if(auto reference = document.get(dot).get_reference()) {
        auto target = *reference;
        target.m_transform = make_translation(12, 5);
        transaction.replace_payload(dot, target);
      } else {
        auto header = document.get(dot).m_header;
        header.m_transform = make_translation(12, 5);
        transaction.replace_header(header);
      }
      transaction.commit();
    }
    require_undoable(history, std::make_unique<TranslateCommand>(
      std::vector{document.get(items[0]).m_children[1]}, Point(7, 0)));
    REQUIRE(get_place(bar, 0, 1) == doctest::Approx(17));
    REQUIRE(get_place(copy, 0, 1) == doctest::Approx(17));
    for(auto change : {-7, -5}) {
      auto previous = get_place(copy, 1, 2);
      require_undoable(history, std::make_unique<TranslateCommand>(
        std::vector{document.get(items[1]).m_children[2]}, Point(change, 0)));
      REQUIRE(get_place(copy, 1, 2) == doctest::Approx(previous + change));
    }
    auto place = get_place(copy, 1, 1);
    require_undoable(history, std::make_unique<TranslateCommand>(
      std::vector{document.get(tag).m_children[1]}, Point(4, 0)));
    REQUIRE(get_place(copy, 1, 1) == doctest::Approx(place + 4));
    require_xd_form(document);
  }

  TEST_CASE("repeat_grid_ungrouped_around_layers_moved_in_copies") {
    auto document = Document();
    auto parts = build_parts(document);
    auto bar = NodeId();
    auto layers = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      bar = transaction.append(parts.m_artboard,
        make_header("Bar", make_translation(20, 200)), Group());
      transaction.append(bar, make_header("Foot", make_translation(0, 60)),
        make_rectangle_shape(100, 5));
      layers.push_back(transaction.append(bar,
        make_header("First", make_translation(10, 0)),
        make_rectangle_shape(30, 20)));
      layers.push_back(transaction.append(bar,
        make_header("Second", make_translation(50, 10)),
        make_rectangle_shape(30, 20)));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, bar);
    auto copies = std::vector<NodeId>();
    for(auto i = 0; i != 3; ++i) {
      copies.push_back(
        add_instance(history, component, parts.m_artboard, 200, 100 * i));
    }
    auto first = document.get(copies[1]).m_children[1];
    edit(history, first, std::make_unique<TranslateCommand>(
      std::vector{first}, Point(12, 6)));
    first = document.get(copies[2]).m_children[1];
    edit(history, first, std::make_unique<TranslateCommand>(
      std::vector{first}, Point(12, 6)));
    auto second = document.get(copies[2]).m_children[2];
    edit(history, second, std::make_unique<TranslateCommand>(
      std::vector{second}, Point(20, 3)));
    auto get_places = [&] (const NodeId& root) {
      auto places = std::vector<Rect>();
      auto pending = std::vector<NodeId>({root});
      while(!pending.empty()) {
        auto id = pending.back();
        pending.pop_back();
        auto& children = document.get(id).m_children;
        if(children.empty()) {
          places.push_back(*get_world_bounds(document, id));
        }
        pending.insert(pending.end(), children.begin(), children.end());
      }
      return places;
    };
    auto places = std::vector<std::vector<Rect>>();
    for(auto& copy : copies) {
      places.push_back(get_places(copy));
      REQUIRE(places.back().size() == 3);
    }
    auto require_places = [&] {
      for(auto i = std::size_t(0); i != copies.size(); ++i) {
        CAPTURE(i);
        auto current = get_places(copies[i]);
        REQUIRE(current.size() == 3);
        for(auto j = std::size_t(0); j != current.size(); ++j) {
          CAPTURE(j);
          REQUIRE(current[j].m_x == doctest::Approx(places[i][j].m_x));
          REQUIRE(current[j].m_y == doctest::Approx(places[i][j].m_y));
        }
      }
    };
    require_undoable(history,
      std::make_unique<RepeatGridCommand>(layers, estimate_text_bounds));
    require_places();
    auto grid = document.get(bar).m_children[1];
    require_undoable(history, make_ungroup_grid_command(
      document, std::vector{grid}, estimate_text_bounds));
    require_places();
    require_xd_form(document);
  }

  TEST_CASE("repeat_grid_wider_than_own_text_in_stack") {
    auto document = Document();
    auto parts = build_parts(document);
    auto make_label = [] (const std::u16string& content) {
      auto text = make_text(content);
      text.m_frame = PositionedFrame();
      return text;
    };
    auto row = NodeId();
    auto label = NodeId();
    {
      auto transaction = Transaction(document);
      row = transaction.append(parts.m_artboard,
        make_header("Row", make_translation(20, 200)), Group());
      auto text = make_label(u"Name");
      auto bounds = estimate_text_bounds(text);
      transaction.append(row,
        make_header("Box", make_translation(bounds.m_width + 18, 0)),
        make_rectangle_shape(20, 20));
      label = transaction.append(row,
        make_header("Label", make_translation(-bounds.m_x, -bounds.m_y)),
        text);
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{row}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto component = make_component(history, row);
    auto get_place = [&] (const NodeId& root) {
      return
        get_transform(document, document.get(root).m_children.front()).m_tx;
    };
    auto copies = std::vector<NodeId>();
    for(auto& content :
        std::vector<std::u16string>({u"Na", u"A much longer name"})) {
      auto copy = add_instance(history, component, parts.m_artboard, 200,
        100 * static_cast<double>(copies.size()));
      auto text = document.get(copy).m_children.back();
      edit(history, text,
        std::make_unique<EditTextCommand>(text, make_label(content)));
      REQUIRE(get_place(copy) != doctest::Approx(get_place(row)));
      copies.push_back(copy);
    }
    require_undoable(history, std::make_unique<RepeatGridCommand>(
      std::vector{label}, estimate_text_bounds));
    for(auto& copy : copies) {
      REQUIRE(get_place(copy) == doctest::Approx(get_place(row)));
    }
    require_xd_form(document);
  }

  TEST_CASE("own_spacing_kept_by_nested_instance_switched_in_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto row = NodeId();
    auto host = NodeId();
    {
      auto transaction = Transaction(document);
      row = transaction.append(parts.m_artboard,
        make_header("Row", make_translation(20, 200)), Group());
      for(auto i = 2; i >= 0; --i) {
        transaction.append(row, make_header("Item",
          make_translation(25 * i, 0)), make_rectangle_shape(20, 20));
      }
      host = transaction.append(parts.m_artboard,
        make_header("Host", make_translation(20, 300)), Group());
      transaction.append(host, make_header("Foot", make_translation(0, 30)),
        make_rectangle_shape(100, 5));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{row}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto inner = make_component(history, row);
    auto state = static_cast<const AddStateCommand&>(*history.execute(
      std::make_unique<AddStateCommand>(
        inner, "Hover State", StateKind::HOVER))).get_state();
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{row}, inner));
    auto nested = add_instance(history, inner, host, 0, 0);
    auto outer = make_component(history, host);
    auto plain = add_instance(history, outer, parts.m_artboard, 200, 0);
    auto copy = add_instance(history, outer, parts.m_artboard, 200, 100);
    auto find_items = [&] (const NodeId& root) {
      return document.get(document.get(root).m_children.back()).m_children;
    };
    auto get_places = [&] (const NodeId& root) {
      auto places = std::vector<double>();
      for(auto& item : find_items(root)) {
        places.push_back(get_transform(document, item).m_tx);
      }
      return places;
    };
    auto item = find_items(copy).back();
    edit(history, item, std::make_unique<SetStackSpacingCommand>(
      document.get(item).m_parent, item, 15, estimate_text_bounds));
    REQUIRE(get_places(plain) == std::vector<double>({50, 25, 0}));
    REQUIRE(get_places(copy) == std::vector<double>({60, 35, 0}));
    for(auto i = 0; i != 2; ++i) {
      for(auto& shown : {state, StateId(inner)}) {
        edit(history, nested, std::make_unique<SetInstanceStateCommand>(
          std::vector{nested}, shown));
      }
      REQUIRE(get_places(plain) == std::vector<double>({50, 25, 0}));
      REQUIRE(get_places(copy) == std::vector<double>({60, 35, 0}));
      REQUIRE(get_item_margin(document, find_items(copy).back()) == 15.0);
    }
    require_xd_form(document);
  }

  TEST_CASE("layers_wrapped_beside_own_layer_of_copy") {
    struct Setup {
      bool m_is_replaced;
      bool m_is_grouped;
    };
    for(auto setup : {Setup(false, false), Setup(true, false),
        Setup(false, true), Setup(true, true)}) {
      CAPTURE(setup.m_is_replaced);
      CAPTURE(setup.m_is_grouped);
      auto document = Document();
      auto parts = build_parts(document);
      auto column = NodeId();
      {
        auto transaction = Transaction(document);
        auto payload = Group();
        payload.m_stack = Stack();
        column = transaction.append(parts.m_artboard,
          make_header("Column", make_translation(20, 100)), payload);
        for(auto i = 0; i != 3; ++i) {
          auto row = transaction.append(column,
            make_header("Row", make_translation(0, 40 - 20 * i)), Group());
          transaction.append(row, make_header("Bar", make_translation(5, 0)),
            make_rectangle_shape(50, 20));
        }
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto component = make_component(history, column);
      auto instance =
        add_instance(history, component, parts.m_artboard, 200, 100);
      auto middle = document.get(instance).m_children[1];
      history.execute(
        std::make_unique<DuplicateCommand>(std::vector{middle}));
      if(setup.m_is_replaced) {
        history.execute(
          std::make_unique<DeleteCommand>(std::vector{middle}));
      }
      auto rows = document.get(instance).m_children;
      REQUIRE(rows.size() == (setup.m_is_replaced ? 3 : 4));
      auto get_place = [&] (const NodeId& id) {
        return get_bounds(document, id, get_world_transform(document, id));
      };
      auto own = rows[rows.size() - 2];
      auto place = get_place(rows.back());
      auto own_place = get_place(own);
      auto layers = document.get(column).m_children;
      if(setup.m_is_grouped) {
        auto grouped = setup.m_is_replaced ? std::vector{layers[2]} :
          std::vector{layers[1], layers[2]};
        require_undoable(history, std::make_unique<GroupCommand>(grouped));
        auto& children = document.get(instance).m_children;
        REQUIRE(children.size() == 3);
        REQUIRE(children[0] == rows[0]);
        auto index = setup.m_is_replaced ? 2 : 1;
        REQUIRE(children[3 - index] == own);
        auto& copies = document.get(children[index]).m_children;
        REQUIRE(copies.size() == grouped.size());
        REQUIRE(copies.back() == rows.back());
        require_xd_form(document);
        continue;
      }
      require_undoable(history, std::make_unique<RepeatGridCommand>(
        std::vector{layers.back()}));
      auto& children = document.get(instance).m_children;
      REQUIRE(children.size() == rows.size());
      REQUIRE(children[0] == rows[0]);
      REQUIRE(children[1] == rows[1]);
      auto grid = children[2];
      REQUIRE(resolve_node(document, grid).get_group()->m_repeat_grid);
      if(setup.m_is_replaced) {
        REQUIRE(get_place(own) == own_place);
        REQUIRE(get_place(grid) == place);
      } else {
        REQUIRE(children[3] == own);
        REQUIRE(get_place(own) == place);
        REQUIRE(get_place(grid) == own_place);
      }
      require_xd_form(document);
    }
  }

  TEST_CASE("repeat_grid_made_in_cell") {
    auto document = Document();
    auto parts = build_parts(document);
    auto board = NodeId();
    {
      auto transaction = Transaction(document);
      board = transaction.append(parts.m_artboard,
        make_header("Board", make_translation(20, 100)), Group());
      auto payload = Group();
      payload.m_stack = Stack();
      auto column =
        transaction.append(board, make_header("Column"), payload);
      for(auto i = 0; i != 3; ++i) {
        auto row = transaction.append(column,
          make_header("Row", make_translation(0, 40 - 20 * i)), Group());
        transaction.append(
          row, make_header("Bar"), make_rectangle_shape(50, 20));
      }
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto& made = dynamic_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(
        std::vector{document.get(board).m_children.front()})));
    history.execute(std::make_unique<ResizeRepeatGridCommand>(
      made.get_grid(), Size(190, 60)));
    auto component = make_component(history, board);
    auto instance =
      add_instance(history, component, parts.m_artboard, 300, 100);
    auto get_columns = [&] (const NodeId& root) {
      auto columns = std::vector<NodeId>();
      for(auto& cell :
          document.get(document.get(root).m_children.front()).m_children) {
        auto column = cell;
        while(document.get(column).m_children.size() == 1) {
          column = document.get(column).m_children.front();
        }
        columns.push_back(column);
      }
      return columns;
    };
    auto columns = get_columns(board);
    REQUIRE(columns.size() == 3);
    require_undoable(history, std::make_unique<RepeatGridCommand>(
      std::vector{document.get(columns.front()).m_children[1]}));
    for(auto& root : {board, instance}) {
      for(auto& column : get_columns(root)) {
        auto& rows = document.get(column).m_children;
        REQUIRE(rows.size() == 3);
        REQUIRE(resolve_node(document, rows[1]).get_group()->m_repeat_grid);
        auto frame = get_world_transform(document, column);
        for(auto i = std::size_t(0); i != 3; ++i) {
          REQUIRE(get_bounds(
            document, rows[i], get_world_transform(document, rows[i])) ==
              Rect(frame.m_tx, frame.m_ty + 40 - 20 * static_cast<double>(i),
                50, 20));
        }
      }
    }
    require_xd_form(document);
  }

  TEST_CASE("nested_sync_map") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      auto glyphs = transaction.append(icon, make_header("Glyphs"), Group());
      transaction.append(
        glyphs, make_header("Dot"), make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto history = History(document);
    auto icon_component = make_component(history, icon);
    make_component(history, parts.m_group);
    auto nested = add_instance(history, icon_component, parts.m_group, 2, 2);
    auto glyphs = document.get(nested).m_children.front();
    REQUIRE(history.execute(
      std::make_unique<SetOpacityCommand>(std::vector{glyphs}, 0.5)));
    auto& role = get_role(document, parts.m_group);
    auto tree = get_source_tree(document, role);
    for(auto& entry : role.m_sync_map) {
      REQUIRE(is_ancestor(document, tree, entry.second));
    }
  }

  TEST_CASE("nested_instance_in_another_state") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      transaction.append(icon, make_header("Base"), make_rectangle_shape(9, 9));
      transaction.append(icon, make_header("Dot"), make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, icon);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      inner, "Hover State", StateKind::HOVER));
    auto hover = static_cast<const AddStateCommand&>(*command).get_state();
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{icon}, inner));
    add_instance(history, inner, parts.m_group, 2, 2);
    auto outer = make_component(history, parts.m_group);
    auto nested_main = document.get(parts.m_group).m_children.back();
    auto instance = add_instance(history, outer, parts.m_artboard, 200, 0);
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{document.get(instance).m_children.back()}, "Edit"));
    auto nested = document.get(instance).m_children.back();
    edit(history, nested, std::make_unique<SetInstanceStateCommand>(
      std::vector{nested}, hover));
    REQUIRE(get_role(document, nested).m_state == hover);
    history.execute(std::make_unique<GroupCommand>(
      std::vector{document.get(icon).m_children.back()}));
    auto require_grouped = [&] (const NodeId& id) {
      auto& children = document.get(id).m_children;
      REQUIRE(children.size() == 2);
      REQUIRE(resolve_node(document, children.front()).get_shape());
      REQUIRE(resolve_node(document, children.back()).m_children.size() == 1);
    };
    require_grouped(nested_main);
    require_grouped(nested);
    require_xd_form(document);
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{nested_main}, "Edit"));
    auto base = document.get(nested_main).m_children.front();
    edit(history, base,
      std::make_unique<GroupCommand>(std::vector{base}));
    REQUIRE(document.get(document.get(nested_main).m_children.front()).
      m_children.size() == 1);
    require_grouped(nested);
    history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
      nested_main, make_header("Added"), make_rectangle_shape(4, 4)));
    require_grouped(nested);
    base = document.get(nested_main).m_children.front();
    edit(history, base,
      std::make_unique<DeleteCommand>(std::vector{base}));
    require_grouped(nested);
    require_xd_form(document);
  }

  TEST_CASE("deep_instance_switched_in_main") {
    for(auto depth : {2, 3}) {
      auto document = Document();
      auto history = History(document);
      auto nest = build_nest(document, history, depth);
      auto in_main = find_nested(document, nest.m_main, nest.m_inner);
      auto in_master = find_nested(document, nest.m_master, nest.m_inner);
      auto in_copy = find_nested(document, nest.m_copy, nest.m_inner);
      auto in_other = find_nested(document, nest.m_other, nest.m_inner);
      REQUIRE(history.execute(make_instance_edit(document,
        std::vector{in_copy}, std::make_unique<SetInstanceStateCommand>(
          std::vector{in_copy}, nest.m_pressed))));
      REQUIRE(history.execute(make_instance_edit(document,
        std::vector{in_main}, std::make_unique<SetInstanceStateCommand>(
          std::vector{in_main}, nest.m_hover))));
      REQUIRE(get_role(document, in_main).m_state == nest.m_hover);
      REQUIRE(get_role(document, in_master).m_state == nest.m_hover);
      REQUIRE(get_role(document, in_other).m_state == nest.m_hover);
      REQUIRE(get_role(document, in_copy).m_state == nest.m_pressed);
      REQUIRE(history.undo());
      REQUIRE(get_role(document, in_main).m_state.is_nil());
      REQUIRE(get_role(document, in_master).m_state.is_nil());
      REQUIRE(get_role(document, in_other).m_state.is_nil());
      REQUIRE(get_role(document, in_copy).m_state == nest.m_pressed);
    }
  }

  TEST_CASE("deep_instance_switched_in_instance") {
    auto document = Document();
    auto history = History(document);
    auto nest = build_nest(document, history, 2);
    auto in_copy = find_nested(document, nest.m_copy, nest.m_inner);
    REQUIRE(history.execute(make_instance_edit(document,
      std::vector{in_copy}, std::make_unique<SetInstanceStateCommand>(
        std::vector{in_copy}, nest.m_hover))));
    REQUIRE(get_role(document, in_copy).m_state == nest.m_hover);
    for(auto& root : {nest.m_main, nest.m_master, nest.m_other}) {
      REQUIRE(get_role(
        document, find_nested(document, root, nest.m_inner)).m_state.is_nil());
    }
  }

  TEST_CASE("nested_instance_switched_in_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      transaction.append(icon, make_header("Base"), make_rectangle_shape(9, 9));
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, icon);
    auto add_state = [&] (const ComponentId& component) {
      auto command = history.execute(std::make_unique<AddStateCommand>(
        component, "State", StateKind::NEW));
      return static_cast<const AddStateCommand&>(*command).get_state();
    };
    auto show = [&] (const NodeId& id, const StateId& state) {
      edit(history, id, std::make_unique<SetInstanceStateCommand>(
        std::vector{id}, state));
    };
    auto hover = add_state(inner);
    auto base = document.get(icon).m_children.front();
    edit(history, base, make_fill(base, make_color(0, 255, 255)));
    history.execute(std::make_unique<InsertNodeCommand>(
      "Rectangle", icon, make_header("Extra"), make_rectangle_shape(4, 4)));
    auto pressed = add_state(inner);
    show(icon, inner);
    add_instance(history, inner, parts.m_group, 2, 2);
    auto outer = make_component(history, parts.m_group);
    auto main = parts.m_group;
    auto outer_state = add_state(outer);
    show(main, outer);
    auto plain = add_instance(history, outer, parts.m_artboard, 200, 0);
    auto own = add_instance(history, outer, parts.m_artboard, 200, 50);
    auto other = add_instance(history, outer, parts.m_artboard, 200, 100);
    auto get_nested = [&] (const NodeId& id) {
      return document.get(id).m_children.back();
    };
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{get_nested(own), get_nested(other)}, "Edit"));
    base = document.get(get_nested(own)).m_children.front();
    edit(history, base, make_fill(base, make_color(0, 255, 0)));
    show(get_nested(other), pressed);
    auto count = history.get_undo_count();
    show(get_nested(main), hover);
    REQUIRE(history.get_undo_count() == count + 1);
    auto& component = document.get_resources().m_components.at(outer);
    auto master = component.m_master;
    auto tree = component.m_states.front().m_tree;
    REQUIRE(component.m_states.front().m_id == outer_state);
    auto require_state = [&] (const NodeId& id, const StateId& state,
        const Color& color, std::size_t size) {
      auto nested = get_nested(id);
      auto& node = resolve_node(document, nested);
      REQUIRE(get_instance_role(node)->m_state == state);
      auto& children = document.get(nested).m_children.empty() ?
        node.m_children : document.get(nested).m_children;
      REQUIRE(children.size() == size);
      CAPTURE(document.get(id).m_header.m_name);
      REQUIRE(get_fill(document, children.front()) == color);
    };
    auto require_switched = [&] {
      for(auto& id : {main, master, tree, plain}) {
        require_state(id, hover, make_color(0, 255, 255), 2);
      }
      require_state(own, hover, make_color(0, 255, 255), 2);
      require_state(other, pressed, make_color(0, 255, 255), 2);
      require_xd_form(document);
    };
    require_switched();
    REQUIRE(history.undo());
    require_state(plain, StateId(), make_color(255, 0, 0), 1);
    REQUIRE(history.redo());
    require_switched();
    base = document.get(get_nested(main)).m_children.front();
    edit(history, base, make_fill(base, make_color(0, 0, 255)));
    for(auto& id : {main, master, tree, plain}) {
      require_state(id, hover, make_color(0, 0, 255), 2);
    }
    require_state(own, hover, make_color(0, 0, 255), 2);
    auto extra = document.get(get_nested(main)).m_children.back();
    edit(history, extra, make_fill(extra, make_color(10, 20, 30)));
    for(auto& id : {main, master, tree, own}) {
      REQUIRE(get_fill(document, document.get(get_nested(id)).
        m_children.back()) == make_color(10, 20, 30));
    }
    show(get_nested(main), inner);
    for(auto& id : {main, master, tree, plain}) {
      require_state(id, StateId(), make_color(255, 0, 0), 1);
    }
    require_state(own, StateId(), make_color(0, 255, 0), 1);
    require_state(other, pressed, make_color(0, 255, 255), 2);
    require_xd_form(document);
  }

  TEST_CASE("moved_out_of_nested_instance") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    auto frame = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      transaction.append(icon, make_header("Base"), make_rectangle_shape(9, 9));
      transaction.append(icon, make_header("Dot"), make_rectangle_shape(4, 4));
      frame =
        transaction.append(parts.m_group, make_header("Frame"), Group());
      transaction.append(
        frame, make_header("Edge"), make_rectangle_shape(9, 9));
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, icon);
    auto inner_master =
      document.get_resources().m_components.at(inner).m_master;
    auto inner_dot = document.get(inner_master).m_children.back();
    add_instance(history, inner, parts.m_group, 2, 2);
    auto outer = make_component(history, parts.m_group);
    auto instance = add_instance(history, outer, parts.m_artboard, 200, 0);
    auto nested_main = document.get(parts.m_group).m_children.back();
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{nested_main}, "Edit"));
    auto dot = document.get(nested_main).m_children.back();
    auto master = document.get_resources().m_components.at(outer).m_master;
    auto nested_master = document.get(master).m_children.back();
    auto frame_master = get_master_node(document, parts.m_group, frame);
    for(auto& target : {std::pair(frame, frame_master),
        std::pair(parts.m_group, master)}) {
      edit(history, dot, std::make_unique<ReparentCommand>(
        std::vector{dot}, target.first, 0));
      auto& role = get_role(document, nested_main);
      REQUIRE(role.m_sync_map.size() == 1);
      REQUIRE(role.m_overrides.m_removed == std::vector{inner_dot});
      auto& master_role = get_role(document, nested_master);
      REQUIRE(master_role.m_sync_map.size() == 1);
      REQUIRE(master_role.m_overrides.m_removed == std::vector{inner_dot});
      REQUIRE(document.get(nested_master).m_children.size() == 1);
      REQUIRE(document.get(target.second).m_children.size() ==
        document.get(target.first).m_children.size());
      require_xd_form(document);
      history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
        icon, make_header("Added"), make_rectangle_shape(4, 4)));
      for(auto& id : {nested_main, nested_master,
          document.get(instance).m_children.back()}) {
        REQUIRE(document.get(id).m_children.size() == 2);
      }
      REQUIRE(history.undo());
      REQUIRE(history.undo());
    }
    add_instance(history, outer, parts.m_artboard, 0, 200);
    auto holder = document.get(parts.m_artboard).m_children.back();
    holder = static_cast<const GroupCommand&>(*history.execute(
      std::make_unique<GroupCommand>(std::vector{holder}))).get_group();
    make_component(history, holder);
    auto outer_main = document.get(holder).m_children.back();
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{outer_main}, "Edit"));
    nested_main = document.get(outer_main).m_children.back();
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{nested_main}, "Edit"));
    dot = document.get(nested_main).m_children.back();
    for(auto& target : {holder, outer_main}) {
      edit(history, dot, std::make_unique<ReparentCommand>(
        std::vector{dot}, target, 0));
      auto& role = get_role(document, nested_main);
      REQUIRE(role.m_sync_map.size() == 1);
      REQUIRE(role.m_overrides.m_removed.size() == 1);
      auto& outer_role = get_role(document, outer_main);
      REQUIRE(outer_role.m_overrides.m_removed.empty());
      REQUIRE(outer_role.m_overrides.m_added.size() ==
        (target == outer_main ? 1 : 0));
      require_xd_form(document);
      REQUIRE(history.undo());
    }
  }

  TEST_CASE("nested_component_moved_out_of_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    auto other = NodeId();
    auto frame = NodeId();
    auto tile = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      transaction.append(icon, make_header("Base"), make_rectangle_shape(9, 9));
      auto dots = transaction.append(icon, make_header("Dots"), Group());
      transaction.append(dots, make_header("Dot"), make_rectangle_shape(4, 4));
      other = transaction.append(parts.m_artboard,
        make_header("Other", make_translation(90, 90)),
        make_rectangle_shape(60, 60));
      frame = transaction.append(parts.m_artboard,
        make_header("Frame", make_translation(200, 90)), Group());
      transaction.append(frame, make_header("Edge"),
        make_rectangle_shape(9, 9));
      tile = transaction.append(parts.m_artboard,
        make_header("Tile", make_translation(300, 90)), Group());
      transaction.append(tile, make_header("Plate"),
        make_rectangle_shape(9, 9));
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, icon);
    auto nested = add_instance(history, inner, parts.m_group, 2, 2);
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{nested}, "Edit"));
    auto base = document.get(nested).m_children.front();
    edit(history, base, make_fill(base, Color(255, 0, 0)));
    auto outer = make_component(history, parts.m_group);
    auto copy = add_instance(history, outer, parts.m_artboard, 200, 0);
    for(auto& id : std::vector(document.get(nested).m_children)) {
      if(!document.get(id).get_reference() &&
          document.get(id).m_children.empty()) {
        refer(document, id);
      }
    }
    auto tile_component = make_component(history, tile);
    auto tile_copy =
      add_instance(history, tile_component, parts.m_artboard, 300, 0);
    auto nodes = std::vector{nested, other};
    auto count = document.get(parts.m_group).m_children.size();
    auto bounds = get_world_bounds(document, nested);
    auto commands = std::vector<std::function<std::unique_ptr<Command> ()>>();
    commands.push_back([&] {
      return std::make_unique<GroupCommand>(nodes);
    });
    commands.push_back([&] {
      return std::make_unique<RepeatGridCommand>(nodes);
    });
    commands.push_back([&] {
      return std::make_unique<MaskCommand>(nodes, other);
    });
    commands.push_back([&] {
      return std::make_unique<ScrollGroupCommand>(
        nodes, ScrollDirection::VERTICAL);
    });
    commands.push_back([&] {
      return std::make_unique<MakeComponentCommand>(nodes);
    });
    commands.push_back([&] {
      return std::make_unique<ReparentCommand>(
        std::vector{nested}, parts.m_artboard, 0);
    });
    commands.push_back([&] {
      return std::make_unique<ReparentCommand>(std::vector{nested}, frame, 0);
    });
    commands.push_back([&] {
      return std::make_unique<ReparentCommand>(std::vector{nested}, tile, 0);
    });
    for(auto i = std::size_t(0); i != commands.size(); ++i) {
      CAPTURE(i);
      auto command = commands[i]();
      command->set_container(NodeId());
      auto before = take_snapshot(document);
      auto is_moved = dynamic_cast<const ReparentCommand*>(command.get());
      history.execute(make_instance_edit(document, nodes, std::move(command)));
      REQUIRE(document.find(nested));
      REQUIRE(find_artboard(document, nested) == parts.m_artboard);
      REQUIRE(!is_ancestor(document, parts.m_group, nested));
      REQUIRE(document.get(nested).m_children.size() == 2);
      REQUIRE(get_fill(document, base) == Color(255, 0, 0));
      REQUIRE(get_world_bounds(document, nested) == bounds);
      REQUIRE(document.get(parts.m_group).m_children.size() == count - 1);
      REQUIRE(document.get(copy).m_children.size() ==
        (is_moved ? count - 1 : count));
      require_xd_form(document);
      auto dots = document.get(icon).m_children.back();
      history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
        dots, make_header("Added"), make_rectangle_shape(4, 4)));
      auto shown = document.get(nested).m_children.back();
      REQUIRE(document.get(shown).m_children.size() == 2);
      if(is_ancestor(document, tile, nested)) {
        auto copied = find_nested(document, tile_copy, inner);
        REQUIRE(document.find(copied));
        REQUIRE(get_fill(document,
          document.get(copied).m_children.front()) == Color(255, 0, 0));
        REQUIRE(document.get(
          document.get(copied).m_children.back()).m_children.size() == 2);
      }
      REQUIRE(history.undo());
      REQUIRE(history.undo());
      REQUIRE(take_snapshot(document) == before);
    }
  }

  TEST_CASE("layer_moved_within_instance") {
    auto document = Document();
    auto parts = build_parts(document);
    auto frame = NodeId();
    {
      auto transaction = Transaction(document);
      frame =
        transaction.append(parts.m_group, make_header("Frame"), Group());
      transaction.append(
        frame, make_header("Edge"), make_rectangle_shape(9, 9));
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto main_frame = document.get(parts.m_group).m_children.back();
    auto moved = document.get(instance).m_children.front();
    auto source = get_role(document, instance).m_sync_map.at(moved);
    auto copy = document.get(instance).m_children.back();
    edit(history, moved, std::make_unique<ReparentCommand>(
      std::vector{moved}, copy, 0));
    auto require_moved = [&] {
      auto& overrides = get_role(document, instance).m_overrides;
      REQUIRE(overrides.m_removed == std::vector{source});
      REQUIRE(overrides.m_added == std::vector{moved});
      REQUIRE(overrides.m_owners == std::map<NodeId, NodeId>{{moved, copy}});
      REQUIRE(!get_role(document, instance).m_sync_map.contains(moved));
      REQUIRE(document.get(moved).m_parent == copy);
      REQUIRE(get_fill(document, moved) == make_color(255, 0, 0));
      require_xd_form(document);
    };
    require_moved();
    for(auto& parent : {main_frame, parts.m_group}) {
      history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
        parent, make_header("Added"), make_rectangle_shape(4, 4)));
      require_moved();
    }
    history.execute(make_fill(parts.m_rectangle, make_color(0, 0, 255)));
    require_moved();
    REQUIRE(document.get(copy).m_children.size() == 3);
    history.execute(std::make_unique<ReparentCommand>(
      std::vector{parts.m_rectangle}, main_frame, 0));
    require_moved();
    auto& children = document.get(copy).m_children;
    REQUIRE(children.size() == 4);
    auto returned = find_copy(document, instance, source);
    REQUIRE(
      std::find(children.begin(), children.end(), returned) != children.end());
    REQUIRE(get_fill(document, returned) == make_color(0, 0, 255));
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{parts.m_rectangle}));
    require_moved();
    REQUIRE(document.get(copy).m_children.size() == 3);
    for(auto i = 0; i != 5; ++i) {
      REQUIRE(history.undo());
    }
    require_moved();
    edit(history, moved, std::make_unique<ReparentCommand>(
      std::vector{moved}, instance, 0));
    auto& role = get_role(document, instance);
    REQUIRE(role.m_overrides.m_removed == std::vector{source});
    REQUIRE(role.m_overrides.m_added == std::vector{moved});
    REQUIRE(role.m_overrides.m_owners.empty());
    REQUIRE(!role.m_sync_map.contains(moved));
    require_xd_form(document);
    REQUIRE(history.undo());
    REQUIRE(history.undo());
    REQUIRE(get_role(document, instance).m_sync_map.at(moved) == source);
    REQUIRE(get_role(document, instance).m_overrides == Overrides());
    require_xd_form(document);
  }

  TEST_CASE("group_within_instance") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto rectangle = document.get(instance).m_children.front();
    auto source = get_role(document, instance).m_sync_map.at(rectangle);
    edit(history, rectangle,
      std::make_unique<GroupCommand>(std::vector{rectangle}));
    auto group = document.get(instance).m_children.front();
    auto require_unlinked = [&] (const NodeId& added) {
      auto& role = get_role(document, instance);
      REQUIRE(role.m_sync_map.size() == 1);
      REQUIRE(role.m_overrides.m_removed == std::vector{source});
      REQUIRE(role.m_overrides.m_added == std::vector{added});
      REQUIRE(!document.get(rectangle).get_reference());
      require_xd_form(document);
    };
    REQUIRE(document.get(rectangle).m_parent == group);
    require_unlinked(group);
    history.execute(make_fill(parts.m_rectangle, make_color(0, 0, 255)));
    REQUIRE(get_fill(document, rectangle) == make_color(255, 0, 0));
    edit(history, group,
      std::make_unique<UngroupCommand>(std::vector{group}));
    REQUIRE(document.get(rectangle).m_parent == instance);
    require_unlinked(rectangle);
  }

  TEST_CASE("group_out_of_unedited_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto inner = NodeId();
    auto dot = NodeId();
    {
      auto transaction = Transaction(document);
      inner = transaction.append(parts.m_group,
        make_header("Inner", make_translation(90, 0)), Group());
      dot = transaction.append(
        inner, make_header("Dot"), make_rectangle_shape(10, 10));
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto wide = add_instance(history, component, parts.m_artboard, 200, 100);
    auto bounds = *get_world_bounds(document, wide);
    edit(history, wide, std::make_unique<TransformCommand>(std::vector{wide},
      make_rect_mapping(bounds,
        Rect(bounds.m_x, bounds.m_y, 200, bounds.m_height)), "Resize",
      TransformMode::RESIZE, ResizeRule::RESPONSIVE, estimate_text_bounds));
    auto master = document.get_resources().m_components.at(component).m_master;
    auto get_layers = [&] (const NodeId& id) {
      auto layers = std::vector<std::tuple<std::string, Rect>>();
      auto visit = [&] (this auto& self, const NodeId& layer) -> void {
        layers.emplace_back(resolve_node(document, layer).m_header.m_name,
          *get_world_bounds(document, layer));
        for(auto& child : document.get_children(layer)) {
          self(child);
        }
      };
      visit(id);
      return layers;
    };
    auto before = std::vector{
      get_layers(master), get_layers(instance), get_layers(wide)};
    auto main = get_layers(parts.m_group);
    auto group = std::make_unique<GroupCommand>(
      std::vector{parts.m_label, dot});
    group->set_container(NodeId());
    auto id = static_cast<const GroupCommand&>(
      *history.execute(std::move(group))).get_group();
    auto require_grouped = [&] {
      REQUIRE(document.get(id).m_parent == parts.m_artboard);
      REQUIRE(document.get_children(id) == std::vector{parts.m_label, dot});
      REQUIRE(document.get_children(parts.m_group) ==
        std::vector{parts.m_rectangle});
      REQUIRE(std::vector{get_layers(master), get_layers(instance),
        get_layers(wide)} == before);
      require_xd_form(document);
    };
    require_grouped();
    history.undo();
    REQUIRE(get_layers(parts.m_group) == main);
    REQUIRE(std::vector{get_layers(master), get_layers(instance),
      get_layers(wide)} == before);
    history.redo();
    require_grouped();
    history.execute(make_fill(parts.m_rectangle, make_color(0, 0, 255)));
    REQUIRE(get_fill(document, document.get_children(instance).front()) ==
      make_color(0, 0, 255));
    require_grouped();
    auto entered = std::make_unique<GroupCommand>(
      std::vector{parts.m_rectangle});
    entered->set_container(parts.m_group);
    history.execute(std::move(entered));
    REQUIRE(document.get_children(parts.m_group).size() == 1);
    REQUIRE(document.get_children(instance).size() == 1);
  }

  TEST_CASE("layers_wrapped_out_of_unedited_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto dot = NodeId();
    auto mark = NodeId();
    {
      auto transaction = Transaction(document);
      dot = transaction.append(parts.m_group,
        make_header("Dot", make_translation(70, 5)),
        make_rectangle_shape(10, 10));
      mark = transaction.append(parts.m_group,
        make_header("Mark", make_translation(75, 8)),
        make_rectangle_shape(10, 10));
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto wide = add_instance(history, component, parts.m_artboard, 200, 100);
    auto bounds = *get_world_bounds(document, wide);
    edit(history, wide, std::make_unique<TransformCommand>(std::vector{wide},
      make_rect_mapping(bounds,
        Rect(bounds.m_x, bounds.m_y, 200, bounds.m_height)), "Resize",
      TransformMode::RESIZE, ResizeRule::RESPONSIVE, estimate_text_bounds));
    auto master = document.get_resources().m_components.at(component).m_master;
    auto get_layers = [&] {
      auto layers = std::vector<std::pair<std::string, Rect>>();
      for(auto& id : {master, instance, wide}) {
        for(auto& child : document.get_children(id)) {
          layers.emplace_back(resolve_node(document, child).m_header.m_name,
            *get_world_bounds(document, child));
        }
      }
      return layers;
    };
    auto layers = get_layers();
    auto children = document.get_children(parts.m_group);
    auto require_wrapped = [&] (auto make_command) {
      auto before = take_snapshot(document);
      auto command = make_command();
      command->set_container(NodeId());
      auto wrapper =
        history.execute(std::move(command))->get_selection()->front();
      auto after = take_snapshot(document);
      REQUIRE(document.get(wrapper).m_parent == parts.m_artboard);
      REQUIRE(document.get_children(parts.m_group) ==
        std::vector{parts.m_rectangle, parts.m_label});
      REQUIRE(get_layers() == layers);
      require_xd_form(document);
      history.undo();
      REQUIRE(take_snapshot(document) == before);
      REQUIRE(document.get_children(parts.m_group) == children);
      history.redo();
      REQUIRE(take_snapshot(document) == after);
      history.undo();
      auto entered = make_command();
      entered->set_container(parts.m_group);
      history.execute(std::move(entered));
      REQUIRE(document.get_children(parts.m_group).size() == 3);
      REQUIRE(document.get_children(instance).size() == 3);
      history.undo();
    };
    auto nodes = std::vector{dot, mark};
    SUBCASE("mask") {
      require_wrapped([&] {
        return std::make_unique<MaskCommand>(nodes, mark, estimate_text_bounds);
      });
    }
    SUBCASE("repeat_grid") {
      require_wrapped([&] {
        return std::make_unique<RepeatGridCommand>(nodes, estimate_text_bounds);
      });
    }
    SUBCASE("boolean") {
      require_wrapped([&] {
        return std::make_unique<BooleanCommand>(
          nodes, CompoundOperation::UNION);
      });
    }
    SUBCASE("scroll_group") {
      require_wrapped([&] {
        return std::make_unique<ScrollGroupCommand>(
          nodes, ScrollDirection::VERTICAL, estimate_text_bounds);
      });
    }
    SUBCASE("component") {
      require_wrapped([&] {
        return std::make_unique<MakeComponentCommand>(
          nodes, estimate_text_bounds);
      });
    }
  }

  TEST_CASE("nested_layers_wrapped_out_of_unedited_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    auto badge = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard,
        make_header("Icon", make_translation(0, 200)), Group());
      transaction.append(
        icon, make_header("Base"), make_rectangle_shape(20, 20));
      transaction.append(icon, make_header("Dot", make_translation(15, 5)),
        make_rectangle_shape(10, 10));
      transaction.append(icon, make_header("Mark", make_translation(20, 8)),
        make_rectangle_shape(10, 10));
      badge = transaction.append(parts.m_artboard,
        make_header("Badge", make_translation(100, 200)), Group());
      transaction.append(
        badge, make_header("Plate"), make_rectangle_shape(40, 30));
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, icon);
    auto middle_nested = add_instance(history, inner, badge, 30, 5);
    auto middle = make_component(history, badge);
    auto near_nested = add_instance(history, inner, parts.m_group, 70, 5);
    auto nested = add_instance(history, middle, parts.m_group, 100, 0);
    auto far_nested = find_nested(document, nested, inner);
    auto outer = make_component(history, parts.m_group);
    auto instance = add_instance(history, outer, parts.m_artboard, 0, 60);
    auto wide = add_instance(history, outer, parts.m_artboard, 0, 120);
    auto bounds = *get_world_bounds(document, wide);
    edit(history, wide, std::make_unique<TransformCommand>(std::vector{wide},
      make_rect_mapping(bounds,
        Rect(bounds.m_x, bounds.m_y, 300, bounds.m_height)), "Resize",
      TransformMode::RESIZE, ResizeRule::RESPONSIVE, estimate_text_bounds));
    auto& components = document.get_resources().m_components;
    auto roots = std::vector{components.at(inner).m_master,
      components.at(middle).m_master, components.at(outer).m_master,
      middle_nested, instance, wide};
    auto get_layers = [&] {
      auto layers = std::vector<std::pair<std::string, Rect>>();
      auto visit = [&] (this auto& self, const NodeId& id) -> void {
        layers.emplace_back(resolve_node(document, id).m_header.m_name,
          *get_world_bounds(document, id));
        for(auto& child : document.get_children(id)) {
          self(child);
        }
      };
      for(auto& root : roots) {
        visit(root);
      }
      return layers;
    };
    auto layers = get_layers();
    auto require_wrapped = [&] (auto make_command) {
      for(auto& owner : {near_nested, far_nested}) {
        CAPTURE(owner == far_nested);
        auto children = document.get_children(owner);
        auto nodes = std::vector{children[1], children[2]};
        auto before = take_snapshot(document);
        auto command = make_command(nodes);
        command->set_container(NodeId());
        auto wrapper =
          history.execute(std::move(command))->get_selection()->front();
        auto after = take_snapshot(document);
        REQUIRE(document.get(wrapper).m_parent == parts.m_artboard);
        REQUIRE(
          document.get_children(owner) == std::vector{children.front()});
        REQUIRE(get_layers() == layers);
        require_xd_form(document);
        history.undo();
        REQUIRE(take_snapshot(document) == before);
        history.redo();
        REQUIRE(take_snapshot(document) == after);
        history.undo();
      }
    };
    SUBCASE("group") {
      require_wrapped([] (const auto& nodes) {
        return std::make_unique<GroupCommand>(nodes, estimate_text_bounds);
      });
    }
    SUBCASE("mask") {
      require_wrapped([] (const auto& nodes) {
        return std::make_unique<MaskCommand>(
          nodes, nodes.back(), estimate_text_bounds);
      });
    }
    SUBCASE("repeat_grid") {
      require_wrapped([] (const auto& nodes) {
        return std::make_unique<RepeatGridCommand>(nodes, estimate_text_bounds);
      });
    }
    SUBCASE("boolean") {
      require_wrapped([] (const auto& nodes) {
        return std::make_unique<BooleanCommand>(
          nodes, CompoundOperation::UNION);
      });
    }
    SUBCASE("scroll_group") {
      require_wrapped([] (const auto& nodes) {
        return std::make_unique<ScrollGroupCommand>(
          nodes, ScrollDirection::VERTICAL, estimate_text_bounds);
      });
    }
    SUBCASE("component") {
      require_wrapped([] (const auto& nodes) {
        return std::make_unique<MakeComponentCommand>(
          nodes, estimate_text_bounds);
      });
    }
  }

  TEST_CASE("nested_instance_moved_within_instance") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    auto frame = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      for(auto i = 0; i != 3; ++i) {
        transaction.append(
          icon, make_header("Dot"), make_rectangle_shape(4, 4));
      }
      frame =
        transaction.append(parts.m_group, make_header("Frame"), Group());
      transaction.append(
        frame, make_header("Edge"), make_rectangle_shape(9, 9));
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, icon);
    auto dots = document.get(document.get_resources().m_components.at(
      inner).m_master).m_children;
    auto nested_main = add_instance(history, inner, parts.m_group, 2, 2);
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{nested_main}, "Edit"));
    auto main_dots = document.get(nested_main).m_children;
    edit(history, main_dots[0],
      make_fill(main_dots[0], make_color(0, 0, 255)));
    edit(history, main_dots[1],
      std::make_unique<DeleteCommand>(std::vector{main_dots[1]}));
    history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
      nested_main, make_header("Added"), make_rectangle_shape(4, 4)));
    auto outer = make_component(history, parts.m_group);
    nested_main = document.get(parts.m_group).m_children.back();
    auto instance = add_instance(history, outer, parts.m_artboard, 200, 0);
    auto nested = document.get(instance).m_children.back();
    auto copy = *(document.get(instance).m_children.end() - 2);
    auto children = document.get(nested).m_children;
    REQUIRE(children.size() == 3);
    edit(history, children[1],
      make_fill(children[1], make_color(0, 255, 0)));
    edit(history, nested, std::make_unique<ReparentCommand>(
      std::vector{nested}, copy, 0));
    REQUIRE(document.get(nested).m_parent == copy);
    REQUIRE(document.get(nested).m_children == children);
    REQUIRE(!get_role(document, instance).m_sync_map.contains(nested));
    auto require_local = [&] {
      auto& role = get_role(document, nested);
      REQUIRE(role.m_sync_map == std::map<NodeId, NodeId>(
        {{children[0], dots[0]}, {children[1], dots[2]}}));
      REQUIRE(role.m_overrides.m_removed == std::vector{dots[1]});
      REQUIRE(role.m_overrides.m_added == std::vector{children[2]});
      REQUIRE(get_overridden(document, nested, children[0]) ==
        std::vector<std::string>{"fill"});
      REQUIRE(get_overridden(document, nested, children[1]) ==
        std::vector<std::string>{"fill"});
      REQUIRE(!document.get(children[2]).get_reference());
      require_xd_form(document);
    };
    require_local();
    auto icon_dot = document.get(icon).m_children.front();
    history.execute(make_fill(icon_dot, make_color(9, 9, 9)));
    REQUIRE(get_fill(document, children[0]) == make_color(0, 0, 255));
    history.execute(
      std::make_unique<SetOpacityCommand>(std::vector{icon_dot}, 0.5));
    REQUIRE(
      resolve_node(document, children[0]).m_header.m_opacity == 0.5);
    require_local();
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{nested_main}));
    REQUIRE(document.find(nested));
    require_local();
  }

  TEST_CASE("nested_instance_moved_while_edited") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    auto card = NodeId();
    auto panel = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      transaction.append(icon, make_header("Dot"), make_rectangle_shape(4, 4));
      card = transaction.append(parts.m_artboard, make_header("Card"), Group());
      auto frame =
        transaction.append(card, make_header("Frame"), Group());
      transaction.append(
        frame, make_header("Edge"), make_rectangle_shape(9, 9));
      panel =
        transaction.append(parts.m_artboard, make_header("Panel"), Group());
      transaction.append(
        panel, make_header("Back"), make_rectangle_shape(50, 50));
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, icon);
    add_instance(history, inner, card, 2, 2);
    auto middle = make_component(history, card);
    auto nested = add_instance(history, middle, panel, 5, 5);
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{nested}, "Edit"));
    auto outer = make_component(history, panel);
    auto instance = add_instance(history, outer, parts.m_artboard, 200, 0);
    nested = document.get(panel).m_children.back();
    auto frame = document.get(nested).m_children.front();
    auto moved = document.get(nested).m_children.back();
    auto commands = std::vector<std::unique_ptr<Command>>();
    commands.push_back(std::make_unique<InsertNodeCommand>("Rectangle", icon,
      make_header("Added"), make_rectangle_shape(4, 4)));
    commands.push_back(std::make_unique<ReparentCommand>(
      std::vector{moved}, frame, 0));
    history.execute(
      std::make_unique<CompositeCommand>("Edit", std::move(commands)));
    auto& components = document.get_resources().m_components;
    auto dots = document.get(components.at(inner).m_master).m_children;
    REQUIRE(dots.size() == 2);
    auto count = 0;
    auto master = NodeId();
    for(auto& root : {components.at(outer).m_master, panel, instance}) {
      auto copy = document.get(root).m_children.back();
      for(auto& id : document.get(document.get(copy).m_children.front()).
          m_children) {
        auto group = document.get(id).get_group();
        if(!group || !group->m_component_instance) {
          continue;
        }
        ++count;
        auto& children = document.get(id).m_children;
        auto& role = *group->m_component_instance;
        REQUIRE(role.m_component == inner);
        REQUIRE(children.size() == 2);
        for(auto i = std::size_t(0); i != children.size(); ++i) {
          REQUIRE(resolve_node(document, children[i]).m_header.m_name ==
            document.get(dots[i]).m_header.m_name);
        }
        auto& holder = get_role(document, copy).m_sync_map;
        if(root == components.at(outer).m_master) {
          master = id;
          REQUIRE(!holder.contains(id));
        } else {
          REQUIRE(holder.at(id) == master);
        }
      }
    }
    REQUIRE(count == 3);
    require_xd_form(document);
    auto dot = document.get(icon).m_children.back();
    history.execute(make_fill(dot, make_color(9, 9, 9)));
    for(auto& root : {components.at(outer).m_master, panel}) {
      auto copy = document.get(root).m_children.back();
      auto id = document.get(document.get(copy).m_children.front()).
        m_children.front();
      REQUIRE(get_fill(document, document.get(id).m_children.back()) ==
        make_color(9, 9, 9));
    }
  }

  TEST_CASE("layer_moved_within_state") {
    auto document = Document();
    auto parts = build_parts(document);
    auto frame = NodeId();
    {
      auto transaction = Transaction(document);
      frame =
        transaction.append(parts.m_group, make_header("Frame"), Group());
      transaction.append(
        frame, make_header("Edge"), make_rectangle_shape(9, 9));
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto get_component = [&] () -> const Component& {
      return document.get_resources().m_components.at(component);
    };
    auto tree = get_component().m_states.front().m_tree;
    auto moved = document.get(tree).m_children.front();
    auto source = document.get(get_component().m_master).m_children.front();
    auto main_children = document.get(parts.m_group).m_children;
    auto main_moved = main_children.front();
    edit(history, main_moved, std::make_unique<ReparentCommand>(
      std::vector{main_moved}, main_children.back(), 0));
    auto require_moved = [&] {
      auto& state = get_component().m_states.front();
      REQUIRE(
        document.get(moved).m_parent == document.get(tree).m_children.back());
      REQUIRE(!state.m_sync_map.contains(moved));
      REQUIRE(state.m_overrides.m_removed == std::vector{source});
      REQUIRE(state.m_overrides.m_added == std::vector{moved});
      REQUIRE(get_master_node(document, parts.m_group, main_moved) == moved);
      REQUIRE(get_fill(document, moved) == make_color(255, 0, 0));
      require_xd_form(document);
    };
    require_moved();
    REQUIRE(document.get(source).m_parent == get_component().m_master);
    history.execute(make_fill(source, make_color(0, 0, 255)));
    require_moved();
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{source}));
    require_moved();
  }

  TEST_CASE("stack_and_padding_changed_within_state") {
    for(auto is_stacked : {true, false}) {
      auto document = Document();
      auto parts = build_parts(document);
      auto history = History(document);
      auto stack = [&] (bool is_on) {
        history.execute(std::make_unique<SetStackCommand>(
          std::vector{parts.m_group}, is_on ?
            std::optional(Orientation::VERTICAL) : std::nullopt,
          estimate_text_bounds));
        history.execute(std::make_unique<SetPaddingCommand>(
          std::vector{parts.m_group}, is_on, estimate_text_bounds));
      };
      stack(is_stacked);
      auto component = make_component(history, parts.m_group);
      auto copy = add_instance(history, component, parts.m_artboard, 200, 20);
      auto& stored = document.get_resources().m_components.at(component);
      auto roots = std::vector{parts.m_group, copy, stored.m_master};
      auto layouts = std::vector<Group>();
      for(auto& root : roots) {
        layouts.push_back(*document.get(root).get_group());
      }
      auto state = static_cast<const AddStateCommand&>(*history.execute(
        std::make_unique<AddStateCommand>(
          component, "On", StateKind::NEW))).get_state();
      stack(!is_stacked);
      auto tree = stored.m_states.front().m_tree;
      auto changed = *document.get(tree).get_group();
      REQUIRE(static_cast<bool>(changed.m_stack) == !is_stacked);
      auto require_layout = [&] (const Group& group, const Group& expected) {
        REQUIRE(group.m_padding == expected.m_padding);
        REQUIRE(static_cast<bool>(group.m_stack) ==
          static_cast<bool>(expected.m_stack));
        if(group.m_stack) {
          REQUIRE(
            group.m_stack->m_orientation == expected.m_stack->m_orientation);
          REQUIRE(group.m_stack->m_padding == expected.m_stack->m_padding);
          REQUIRE(group.m_stack->m_spacing.size() ==
            expected.m_stack->m_spacing.size());
        }
      };
      require_undoable(history, std::make_unique<SetInstanceStateCommand>(
        std::vector{parts.m_group}, StateId()));
      for(auto i = std::size_t(0); i != roots.size(); ++i) {
        require_layout(*document.get(roots[i]).get_group(), layouts[i]);
      }
      require_layout(*document.get(tree).get_group(), changed);
      require_undoable(history, std::make_unique<SetInstanceStateCommand>(
        std::vector{parts.m_group}, state));
      require_layout(*document.get(parts.m_group).get_group(), changed);
      require_layout(*document.get(stored.m_master).get_group(), layouts[2]);
      require_undoable(history, std::make_unique<SetInstanceStateCommand>(
        std::vector{copy}, state));
      require_layout(*document.get(copy).get_group(), changed);
    }
  }

  TEST_CASE("layer_moved_between_instances") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto first = add_instance(history, component, parts.m_artboard, 200, 0);
    auto second = add_instance(history, component, parts.m_artboard, 0, 200);
    auto filled = document.get(first).m_children.front();
    auto label = document.get(first).m_children.back();
    auto& master = document.get(
      document.get_resources().m_components.at(component).m_master);
    edit(history, filled, make_fill(filled, make_color(0, 0, 255)));
    auto kept = get_role(document, second).m_sync_map;
    auto removed = std::vector<NodeId>();
    for(auto& id : {label, filled}) {
      history.execute(
        std::make_unique<ReparentCommand>(std::vector{id}, second, 0));
      removed.push_back(master.m_children[1 - removed.size()]);
      auto& role = get_role(document, first);
      REQUIRE(role.m_sync_map.size() == 2 - removed.size());
      REQUIRE(role.m_overrides.m_removed == removed);
      REQUIRE(get_role(document, second).m_sync_map == kept);
      require_xd_form(document);
    }
    REQUIRE(get_role(document, first).m_overrides.m_properties.empty());
    auto& overrides = get_role(document, second).m_overrides;
    REQUIRE(overrides.m_added == std::vector{label, filled});
    REQUIRE(overrides.m_properties.empty());
    REQUIRE(!document.get(label).get_reference());
    REQUIRE(get_fill(document, filled) == make_color(0, 0, 255));
    history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
      parts.m_group, make_header("Added"), make_rectangle_shape(4, 4)));
    REQUIRE(document.get(first).m_children.size() == 1);
    REQUIRE(document.get(second).m_children.size() == 5);
  }

  TEST_CASE("nested_structure_in_state") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      transaction.append(icon, make_header("Dot"), make_rectangle_shape(4, 4));
      transaction.append(icon, make_header("Base"), make_rectangle_shape(9, 9));
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, icon);
    add_instance(history, inner, parts.m_group, 2, 2);
    auto outer = make_component(history, parts.m_group);
    history.execute(std::make_unique<AddStateCommand>(
      outer, "Hover State", StateKind::HOVER));
    auto nested = document.get(parts.m_group).m_children.back();
    auto dot = document.get(nested).m_children.front();
    edit(history, dot, std::make_unique<DeleteCommand>(std::vector{dot}));
    auto tree = document.get_resources().m_components.at(outer).m_states.
      front().m_tree;
    nested = document.get(tree).m_children.back();
    auto require_removed = [&] (std::size_t count) {
      auto& overrides = document.get_resources().m_components.at(outer).
        m_states.front().m_overrides;
      REQUIRE(overrides.m_removed.empty());
      REQUIRE(overrides.m_owners.empty());
      REQUIRE(get_role(document, nested).m_overrides.m_removed.size() ==
        count);
    };
    require_removed(1);
    dot = document.get(nested).m_children.front();
    history.execute(std::make_unique<DeleteCommand>(std::vector{dot}));
    require_removed(2);
  }

  TEST_CASE("reparented_reference") {
    for(auto index : {0, 1, 2, 3}) {
      auto is_forward = index % 2 == 0;
      auto is_empty = index > 1;
      CAPTURE(is_forward);
      CAPTURE(is_empty);
      auto document = Document();
      auto parts = build_parts(document);
      auto frames = std::vector<NodeId>();
      auto box = NodeId();
      {
        auto transaction = Transaction(document);
        for(auto i = 0; i != 2; ++i) {
          frames.push_back(
            transaction.append(parts.m_group, make_header("Frame"), Group()));
          if(!is_empty) {
            transaction.append(frames.back(), make_header("Edge"),
              make_rectangle_shape(9, 9));
          }
        }
        box = transaction.append(
          frames[is_forward ? 0 : 1], make_header("Box"), Group());
        for(auto i = 0; i != 2; ++i) {
          transaction.append(
            box, make_header("Dot"), make_rectangle_shape(4, 4));
        }
        transaction.commit();
      }
      auto history = History(document);
      auto component = make_component(history, parts.m_group);
      auto instance =
        add_instance(history, component, parts.m_artboard, 200, 0);
      auto& sync_map = get_role(document, parts.m_group).m_sync_map;
      auto box_copy = find_copy(document, instance, sync_map.at(box));
      REQUIRE(document.get(box_copy).get_reference());
      auto dot = document.get(box_copy).m_children.front();
      edit(history, dot, make_fill(dot, make_color(0, 0, 255)));
      REQUIRE(document.get(box_copy).get_reference());
      auto target = frames[is_forward ? 1 : 0];
      history.execute(std::make_unique<ReparentCommand>(
        std::vector{box}, target, 0));
      auto target_copy = find_copy(document, instance,
        get_role(document, parts.m_group).m_sync_map.at(target));
      REQUIRE(document.get(target_copy).m_children.size() ==
        (is_empty ? 1 : 2));
      REQUIRE(document.get(target_copy).m_children.front() == box_copy);
      REQUIRE(document.get(box_copy).m_children.front() == dot);
      REQUIRE(get_fill(document, dot) == make_color(0, 0, 255));
      require_xd_form(document);
    }
  }

  TEST_CASE("pasted_references") {
    for(auto is_edited : {false, true}) {
      CAPTURE(is_edited);
      auto document = Document();
      auto parts = build_parts(document);
      auto history = History(document);
      history.execute(std::make_unique<GroupCommand>(
        document.get(parts.m_group).m_children));
      auto component = make_component(history, parts.m_group);
      auto instance =
        add_instance(history, component, parts.m_artboard, 200, 0);
      auto parent = document.get(instance).m_children.front();
      auto rectangle = document.get(parent).m_children.front();
      auto source = document.get(rectangle).get_reference()->m_source;
      if(is_edited) {
        edit(history, rectangle,
          make_fill(rectangle, make_color(0, 0, 255)));
      }
      auto sync_map = get_role(document, instance).m_sync_map;
      history.execute(
        std::make_unique<InsertReferencesCommand>(parent, source));
      REQUIRE(get_role(document, instance).m_sync_map == sync_map);
      auto& group = document.get(document.get(parent).m_children.back());
      REQUIRE(group.m_children.size() == 1);
      REQUIRE(!document.get(group.m_children.front()).get_reference());
      require_xd_form(document);
    }
  }

  TEST_CASE("pasted_references_in_nested_instance") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      transaction.append(icon, make_header("Dot"), make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, icon);
    auto source = document.get(document.get_resources().m_components.at(
      inner).m_master).m_children.front();
    add_instance(history, inner, parts.m_group, 2, 2);
    auto outer = make_component(history, parts.m_group);
    auto instance = add_instance(history, outer, parts.m_artboard, 200, 0);
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{document.get(instance).m_children.back()}, "Edit"));
    auto nested = document.get(instance).m_children.back();
    auto sync_map = get_role(document, nested).m_sync_map;
    REQUIRE(sync_map.size() == 1);
    REQUIRE(sync_map.begin()->second != source);
    history.execute(
      std::make_unique<InsertReferencesCommand>(nested, source));
    REQUIRE(get_role(document, nested).m_sync_map == sync_map);
    auto& group = document.get(document.get(nested).m_children.back());
    REQUIRE(!document.get(group.m_children.front()).get_reference());
    require_xd_form(document);
  }

  TEST_CASE("regrouped_removed_layer") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    history.execute(std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER));
    auto removed = document.get(parts.m_group).m_children.back();
    edit(history, removed,
      std::make_unique<DeleteCommand>(std::vector{removed}));
    removed = document.get(instance).m_children.back();
    edit(history, removed,
      std::make_unique<DeleteCommand>(std::vector{removed}));
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{parts.m_group}, component));
    auto& components = document.get_resources().m_components;
    auto get_overrides = [&] {
      return std::vector({
        components.at(component).m_states.front().m_overrides,
        get_role(document, instance).m_overrides});
    };
    for(auto& overrides : get_overrides()) {
      REQUIRE(overrides.m_removed.size() == 1);
    }
    auto tree = components.at(component).m_states.front().m_tree;
    auto require_returned = [&] (std::size_t count) {
      for(auto& overrides : get_overrides()) {
        REQUIRE(overrides.m_removed.empty());
      }
      for(auto& id : {tree, instance}) {
        auto& group =
          resolve_node(document, document.get(id).m_children.back());
        REQUIRE(group.m_children.size() == count);
      }
      require_xd_form(document);
    };
    history.execute(std::make_unique<GroupCommand>(
      std::vector{document.get(parts.m_group).m_children.back()}));
    require_returned(1);
    REQUIRE(history.undo());
    history.execute(std::make_unique<GroupCommand>(
      document.get(parts.m_group).m_children));
    require_returned(2);
  }

  TEST_CASE("converted_boolean") {
    auto document = Document();
    auto parts = build_parts(document);
    auto dot = NodeId();
    {
      auto transaction = Transaction(document);
      dot = transaction.append(
        parts.m_group, make_header("Dot"), make_rectangle_shape(90, 10));
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto made = history.execute(std::make_unique<BooleanCommand>(
      std::vector{parts.m_rectangle, dot}, CompoundOperation::UNION));
    auto compound =
      dynamic_cast<const BooleanCommand&>(*made).get_compound();
    auto copy = document.get(instance).m_children.front();
    edit(history, copy,
      std::make_unique<SetOpacityCommand>(std::vector{copy}, 0.5));
    REQUIRE(document.get(copy).get_shape());
    REQUIRE(history.execute(
      std::make_unique<ConvertToPathCommand>(std::vector{compound})));
    auto master = document.get_resources().m_components.at(component).m_master;
    for(auto& id :
        {compound, document.get(master).m_children.front(), copy}) {
      REQUIRE(document.get(id).m_children.empty());
      REQUIRE(std::holds_alternative<PathShape>(
        document.get(id).get_shape()->m_geometry));
    }
    REQUIRE(history.undo());
    REQUIRE(std::holds_alternative<CompoundShape>(
      document.get(copy).get_shape()->m_geometry));
  }

  TEST_CASE("boolean_style_in_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto dot = NodeId();
    {
      auto transaction = Transaction(document);
      dot = transaction.append(
        parts.m_group, make_header("Dot"), make_rectangle_shape(90, 10));
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    history.execute(std::make_unique<BooleanCommand>(
      std::vector{parts.m_rectangle, dot}, CompoundOperation::UNION));
    auto get_fills = [&] (const NodeId& id) {
      auto fills = std::vector<Color>();
      auto visit = [&] (this auto& self, const NodeId& layer) -> void {
        if(resolve_node(document, layer).get_shape()) {
          fills.push_back(get_fill(document, layer));
        }
        for(auto& child : document.get_children(layer)) {
          self(child);
        }
      };
      visit(id);
      return fills;
    };
    auto main = get_fills(parts.m_group);
    auto combined = document.get_children(instance).front();
    auto blue = make_color(0, 0, 255);
    edit(history, combined, make_fill(combined, blue));
    REQUIRE(get_fills(combined) == std::vector(3, blue));
    REQUIRE(get_fills(parts.m_group) == main);
    history.undo();
    REQUIRE(get_fills(instance) == main);
    combined = document.get_children(instance).front();
    edit(history, combined,
      std::make_unique<SetOpacityCommand>(std::vector{combined}, 0.5));
    for(auto& id : document.get_children(combined)) {
      REQUIRE(resolve_node(document, id).m_header.m_opacity == 0.5);
    }
    for(auto& id : document.get_children(
        document.get_children(parts.m_group).front())) {
      REQUIRE(document.get(id).m_header.m_opacity == 1);
    }
  }

  TEST_CASE("boolean_look_in_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto dot = NodeId();
    {
      auto transaction = Transaction(document);
      dot = transaction.append(
        parts.m_group, make_header("Dot"), make_rectangle_shape(90, 10));
      auto shape = make_rectangle_shape(10, 60);
      shape.m_style.m_fill = SolidFill(make_color(10, 20, 30));
      auto header = make_header("Bar");
      header.m_opacity = 0.5;
      transaction.insert(parts.m_group, 0, header, shape);
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto instance = add_instance(history, component, parts.m_artboard, 200, 0);
    auto other = add_instance(history, component, parts.m_artboard, 200, 90);
    history.execute(std::make_unique<BooleanCommand>(
      std::vector{parts.m_rectangle, dot}, CompoundOperation::UNION));
    auto get_looks = [&] (const NodeId& id) {
      auto looks = std::vector<std::pair<Color, double>>();
      auto visit = [&] (this auto& self, const NodeId& layer) -> void {
        auto node = resolve_node(document, layer);
        if(node.get_shape()) {
          looks.emplace_back(
            get_fill(document, layer), node.m_header.m_opacity);
        }
        for(auto& child : document.get_children(layer)) {
          self(child);
        }
      };
      visit(id);
      return looks;
    };
    auto main = get_looks(parts.m_group);
    auto layers = document.get_children(instance);
    {
      auto transaction = Transaction(document);
      materialize_reference(document, transaction, layers[1]);
      transaction.commit();
    }
    for(auto& id : std::vector(document.get(layers[1]).m_children)) {
      if(!document.get(id).get_reference()) {
        refer(document, id);
      }
    }
    history.execute(make_instance_edit(document, {layers[0], layers[1]},
      std::make_unique<BooleanCommand>(
        std::vector{layers[0], layers[1]}, CompoundOperation::UNION)));
    auto compound = document.get_children(instance).front();
    auto looks = get_looks(compound);
    REQUIRE(looks.size() == 5);
    REQUIRE(looks ==
      std::vector(5, std::pair(make_color(10, 20, 30), 0.5)));
    REQUIRE(get_looks(other) == main);
    REQUIRE(get_looks(parts.m_group) == main);
    require_xd_form(document);
  }

  TEST_CASE("layers_added_to_nested_instance_combined_in_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      for(auto size : {20, 16}) {
        transaction.append(
          icon, make_header("Dot"), make_rectangle_shape(size, size));
      }
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, icon);
    auto nested = add_instance(history, inner, parts.m_group, 2, 2);
    auto insert = [&] (const NodeId& parent, std::string name,
        Payload payload) {
      return static_cast<const InsertNodeCommand&>(*edit(history, parent,
        std::make_unique<InsertNodeCommand>("Insert", parent,
          make_header(std::move(name)), std::move(payload)))).get_node();
    };
    auto holder = insert(nested, "Holder", Group());
    insert(holder, "Line", make_rectangle_shape(30, 1));
    insert(nested, "Added", make_rectangle_shape(12, 12));
    insert(nested, "Added", make_rectangle_shape(8, 8));
    auto outer = make_component(history, parts.m_group);
    auto main = document.get(parts.m_group).m_children.back();
    auto instance = add_instance(history, outer, parts.m_artboard, 200, 0);
    history.execute(std::make_unique<MakeEditableCommand>(
      std::vector{document.get(instance).m_children.back()}, "Edit"));
    auto copy = document.get(instance).m_children.back();
    auto own = document.get(copy).m_children;
    edit(history, own[0], make_fill(own[0], make_color(0, 255, 0)));
    edit(history, own[3], make_fill(own[3], make_color(0, 0, 255)));
    SUBCASE("unrecorded") {}
    SUBCASE("recorded_as_added") {
      auto transaction = Transaction(document);
      auto group = *document.get(copy).get_group();
      group.m_component_instance->m_overrides.m_added =
        std::vector{own[2], own[3], own[4]};
      transaction.replace_payload(copy, std::move(group));
      transaction.commit();
    }
    auto items = document.get(main).m_children;
    auto pair = std::vector{items[1], items[3]};
    history.execute(make_instance_edit(
      document, pair, std::make_unique<GroupCommand>(pair)));
    history.execute(std::make_unique<UngroupCommand>(
      std::vector{document.get(items[1]).m_parent}));
    REQUIRE(document.get(copy).m_children.size() == items.size());
    require_xd_form(document);
    auto operands = std::vector{items[0], items[1], items[3], items[4]};
    history.execute(make_instance_edit(document, operands,
      std::make_unique<BooleanCommand>(operands, CompoundOperation::EXCLUDE)));
    auto require_combined = [&] {
      REQUIRE(document.get(main).m_children.size() == 2);
      REQUIRE(document.get(copy).m_children.size() == 2);
      auto& combined = document.get(document.get(copy).m_children.front());
      REQUIRE(combined.m_children.size() == operands.size());
      auto colors = std::vector<Color>();
      for(auto& child : combined.m_children) {
        colors.push_back(get_fill(document, child));
      }
      REQUIRE(colors == std::vector({make_color(0, 255, 0),
        make_color(255, 0, 0), make_color(0, 0, 255), make_color(255, 0, 0)}));
      REQUIRE(document.find(own[3]));
      require_xd_form(document);
    };
    require_combined();
    REQUIRE(history.undo());
    REQUIRE(document.get(copy).m_children.size() == items.size());
    REQUIRE(history.redo());
    require_combined();
  }

  TEST_CASE("duplicated_main_with_changed_nested_instance") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      for(auto size : {20, 16, 12}) {
        transaction.append(
          icon, make_header("Dot"), make_rectangle_shape(size, size));
      }
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, icon);
    auto nested = add_instance(history, inner, parts.m_group, 2, 2);
    edit(history, nested, std::make_unique<InsertNodeCommand>("Insert",
      nested, make_header("Added"), make_rectangle_shape(8, 8)));
    auto recolored = document.get(nested).m_children[1];
    edit(history, recolored, make_fill(recolored, make_color(0, 255, 0)));
    auto raised = document.get(nested).m_children[0];
    edit(history, raised, std::make_unique<ArrangeCommand>(
      std::vector{raised}, Arrangement::BRING_FORWARD));
    REQUIRE(get_role(document, nested).m_overrides.m_added.size() == 1);
    make_component(history, parts.m_group);
    auto main = document.get(parts.m_group).m_children.back();
    REQUIRE(get_role(document, main).m_overrides.m_added.size() == 1);
    auto command = history.execute(
      std::make_unique<DuplicateCommand>(std::vector{parts.m_group}));
    auto instance =
      static_cast<const DuplicateCommand&>(*command).get_copies().front();
    auto copy = document.get(instance).m_children.back();
    REQUIRE(get_role(document, main).m_overrides.m_added.size() == 1);
    REQUIRE(get_role(document, copy).m_overrides.m_added.empty());
    REQUIRE(get_role(document, copy).m_overrides.m_reordered.empty());
    REQUIRE(get_role(document, copy).m_overrides.m_owners.empty());
    require_alike(document, main, copy);
    require_xd_form(document);
    edit(history, recolored, make_fill(recolored, make_color(0, 0, 255)));
    auto follower =
      document.get(copy).m_children[get_index(document, recolored)];
    REQUIRE(get_fill(document, follower) == make_color(0, 0, 255));
    auto own = document.get(copy).m_children.front();
    edit(history, copy, std::make_unique<InsertNodeCommand>("Insert",
      copy, make_header("Own"), make_rectangle_shape(6, 6)));
    REQUIRE(get_role(document, copy).m_overrides.m_added.size() == 1);
    auto added = document.get(main).m_children.back();
    edit(history, added,
      std::make_unique<DeleteCommand>(std::vector{added}));
    REQUIRE(document.get(main).m_children.size() == 3);
    REQUIRE(document.get(copy).m_children.size() == 4);
    REQUIRE(document.get(copy).m_children.front() == own);
    REQUIRE(document.get(document.get(copy).m_children.back()).
      m_header.m_name == "Own");
    require_xd_form(document);
  }

  TEST_CASE("order_of_layers_in_nested_instance") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      for(auto size : {20, 16, 12}) {
        transaction.append(
          icon, make_header("Dot"), make_rectangle_shape(size, size));
      }
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, icon);
    auto nested = add_instance(history, inner, parts.m_group, 2, 2);
    auto raised = document.get(nested).m_children.front();
    edit(history, raised, std::make_unique<ArrangeCommand>(
      std::vector{raised}, Arrangement::BRING_FORWARD));
    auto outer = make_component(history, parts.m_group);
    auto copy = add_instance(history, outer, parts.m_artboard, 200, 200);
    auto holder = history.execute(std::make_unique<GroupCommand>(
      std::vector{add_instance(history, outer, parts.m_artboard, 0, 200)}))->
        get_selection()->front();
    auto holder_copy = add_instance(history, make_component(history, holder),
      parts.m_artboard, 0, 300);
    auto duplicate = static_cast<const DuplicateCommand&>(*history.execute(
      std::make_unique<DuplicateCommand>(
        std::vector{parts.m_group}))).get_copies().front();
    auto main = parts.m_group;
    SUBCASE("main") {}
    SUBCASE("restored_main") {
      history.execute(
        std::make_unique<DeleteCommand>(std::vector{parts.m_group}));
      history.execute(std::make_unique<RestoreMainComponentCommand>(
        outer, make_translation(20, 20)));
      main = find_main_component(document, outer);
    }
    auto require_order = [&] (const std::vector<double>& order) {
      auto master = document.get_resources().m_components.at(outer).m_master;
      auto inside = document.get(holder_copy).m_children.front();
      for(auto& root : {main, master, copy, duplicate, inside}) {
        auto widths = std::vector<double>();
        auto instance = document.get(root).m_children.back();
        for(auto& child : document.get(instance).m_children) {
          widths.push_back(get_local_bounds(document, child)->m_width);
        }
        REQUIRE(widths == order);
      }
    };
    require_order({16, 20, 12});
    auto source = find_main_component(document, inner);
    edit(history, source, std::make_unique<InsertNodeCommand>("Insert",
      source, make_header("New"), make_rectangle_shape(5, 5)));
    require_order({16, 20, 12, 5});
    auto removed = document.get(source).m_children[2];
    edit(history, removed,
      std::make_unique<DeleteCommand>(std::vector{removed}));
    require_order({16, 20, 5});
    auto instance = document.get(main).m_children.back();
    edit(history, instance, std::make_unique<InsertNodeCommand>("Insert",
      instance, make_header("Added"), make_rectangle_shape(3, 3)));
    require_order({16, 20, 5, 3});
    require_xd_form(document);
  }

  TEST_CASE("measurer") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto measurer = [] (const Text&) { return Rect(0, 0, 200, 50); };
    history.set_text_measurer(measurer);
    auto command = history.execute(std::make_unique<MakeComponentCommand>(
      std::vector{parts.m_group}, measurer));
    auto component =
      static_cast<const MakeComponentCommand&>(*command).get_component();
    REQUIRE(document.get_resources().m_components.at(component).m_size ==
      Size(210, 55));
    auto inserted = history.execute(std::make_unique<InsertInstanceCommand>(
      component, parts.m_artboard, make_translation(0, 0), measurer));
    REQUIRE(get_role(document, static_cast<const InsertInstanceCommand&>(
      *inserted).get_instance()).m_size == Size(210, 55));
  }

  TEST_CASE("layer_removed_from_group_wrapped_in_main") {
    for(auto is_ungrouped : {false, true}) {
      auto document = Document();
      auto artboard = NodeId();
      auto card = NodeId();
      auto item = NodeId();
      {
        auto transaction = Transaction(document);
        auto frame = Artboard();
        frame.m_frame = Rect(0, 0, 600, 300);
        artboard =
          transaction.append(NodeId(), make_header("Artboard"), frame);
        card = transaction.append(artboard,
          make_header("Card", make_translation(20, 20)), Group());
        transaction.append(
          card, make_header("Base"), make_rectangle_shape(90, 90));
        item = transaction.append(card, make_header("Item"), Group());
        transaction.append(
          item, make_header("Dot"), make_rectangle_shape(20, 20));
        transaction.append(item,
          make_header("Status", make_translation(5, 5)),
          make_rectangle_shape(10, 10));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto make_grid = [&] (const NodeId& id) {
        return dynamic_cast<const RepeatGridCommand&>(*require_undoable(
          history, std::make_unique<RepeatGridCommand>(
            std::vector{id}))).get_grid();
      };
      auto grid = NodeId();
      if(is_ungrouped) {
        grid = make_grid(item);
      }
      auto component = make_component(history, card);
      auto copy = add_instance(history, component, artboard, 300, 20);
      auto get_item = [&] {
        auto id = document.get(copy).m_children.back();
        while(document.get(id).m_children.size() == 1 && !document.get(
            document.get(id).m_children.front()).m_children.empty()) {
          id = document.get(id).m_children.front();
        }
        return id;
      };
      auto dot = document.get(get_item()).m_children.front();
      auto source = find_sources(document, copy, std::vector{dot}).at(dot);
      edit(history, dot, std::make_unique<DeleteCommand>(std::vector{dot}));
      auto require_removed = [&] {
        auto group = get_item();
        auto& children = document.get(group).m_children;
        REQUIRE(resolve_node(document, children.front()).m_header.m_name ==
          "Status");
        auto& overrides = get_role(document, copy).m_overrides;
        REQUIRE(overrides.m_removed == std::vector{source});
        REQUIRE(overrides.m_owners ==
          std::map<NodeId, NodeId>{{source, group}});
        require_xd_form(document);
      };
      require_removed();
      if(is_ungrouped) {
        require_undoable(history,
          std::make_unique<UngroupGridCommand>(std::vector{grid}));
      } else {
        make_grid(document.get(card).m_children.back());
      }
      require_removed();
      history.execute(std::make_unique<ResetOverridesCommand>(
        std::vector{copy}));
      REQUIRE(document.get(get_item()).m_children.size() == 2);
    }
  }

  TEST_CASE("state_left_by_copy") {
    using Edit = std::function<void (Document&, History&, const NodeId&)>;
    auto edits = std::vector<Edit>();
    auto find = [] (const auto& document, const auto& root,
        const std::string& name) {
      auto pending = std::vector{root};
      while(!pending.empty()) {
        auto id = pending.back();
        pending.pop_back();
        if(resolve_node(document, id).m_header.m_name == name) {
          return id;
        }
        auto& children = document.get(id).m_children;
        pending.insert(pending.end(), children.begin(), children.end());
      }
      return NodeId();
    };
    auto remove = [&] (const std::string& name) {
      return [=] (auto& document, auto& history, const auto& copy) {
        auto layer = find(document, copy, name);
        edit(history, layer,
          std::make_unique<DeleteCommand>(std::vector{layer}));
      };
    };
    edits.push_back(remove("Tool 1"));
    edits.push_back(remove("Dot"));
    edits.push_back([&] (auto& document, auto& history, const auto& copy) {
      auto nested = find(document, copy, "Icon");
      edit(history, nested, std::make_unique<InsertNodeCommand>("Rectangle",
        nested, make_header("Star", make_translation(9, 3)),
        make_rectangle_shape(4, 4)));
    });
    edits.push_back([&] (auto& document, auto& history, const auto& copy) {
      auto base = find(document, copy, "Base");
      edit(history, base, make_fill(base, make_color(0, 255, 0)));
    });
    edits.push_back([&] (auto& document, auto& history, const auto& copy) {
      auto base = find(document, copy, "Base");
      edit(history, base, std::make_unique<TranslateCommand>(
        std::vector{base}, Point(3, 4)));
    });
    edits.push_back([&] (auto& document, auto&, const auto& copy) {
      auto label = find(document, copy, "Label");
      auto transaction = Transaction(document);
      materialize_reference(document, transaction, label);
      transaction.replace_payload(label, make_text(u"Price"));
      transaction.commit();
    });
    edits.push_back([&] (auto& document, auto&, const auto& copy) {
      auto transaction = Transaction(document);
      auto action = ArtboardTransition();
      action.m_destination = document.get(copy).m_parent;
      transaction.add_interaction(Interaction(generate_node_id(),
        find(document, copy, "Base"), TapTrigger(), action));
      transaction.commit();
    });
    edits.push_back([&] (auto& document, auto& history, const auto& copy) {
      auto base = find(document, copy, "Base");
      edit(history, base, std::make_unique<SetVisibilityCommand>(
        std::vector{base}, false));
    });
    auto count = edits.size();
    for(auto i = std::size_t(0); i <= count + 1; ++i) {
      CAPTURE(i);
      auto document = Document();
      auto parts = build_parts(document);
      auto icon = NodeId();
      auto card = NodeId();
      {
        auto transaction = Transaction(document);
        icon = transaction.append(parts.m_artboard, make_header("Icon"),
          Group());
        transaction.append(
          icon, make_header("Pin"), make_rectangle_shape(9, 9));
        transaction.append(
          icon, make_header("Dot"), make_rectangle_shape(4, 4));
        card = transaction.append(parts.m_artboard,
          make_header("Card", make_translation(20, 100)), Group());
        transaction.append(
          card, make_header("Base"), make_rectangle_shape(90, 60));
        transaction.append(card, make_header("Label"), make_text(u"Time"));
        auto tools = transaction.append(
          card, make_header("Tools", make_translation(5, 30)), Group());
        transaction.append(
          tools, make_header("Tool 1"), make_rectangle_shape(8, 8));
        transaction.append(tools,
          make_header("Tool 2", make_translation(12, 0)),
          make_rectangle_shape(8, 8));
        transaction.commit();
      }
      auto history = History(document);
      add_instance(history, make_component(history, icon), card, 60, 30);
      auto component = make_component(history, card);
      auto added = history.execute(std::make_unique<AddStateCommand>(
        component, "On", StateKind::NEW));
      auto state = static_cast<const AddStateCommand&>(*added).get_state();
      auto tool = find(document, card, "Tool 2");
      edit(history, tool, make_fill(tool, make_color(1, 2, 3)));
      history.execute(std::make_unique<SetInstanceStateCommand>(
        std::vector{card}, StateId()));
      auto copy =
        add_instance(history, component, parts.m_artboard, 200, 100);
      for(auto j = std::size_t(0); j != count; ++j) {
        if(i == j || i == count) {
          edits[j](document, history, copy);
        }
      }
      auto show = [&] (const StateId& state) {
        require_undoable(history, std::make_unique<SetInstanceStateCommand>(
          std::vector{copy}, state));
      };
      auto take = [&] {
        auto nodes = std::vector<Node>();
        auto pending = std::vector{copy};
        while(!pending.empty()) {
          auto id = pending.back();
          pending.pop_back();
          auto node = document.get(id);
          if(id == copy) {
            auto group = *node.get_group();
            group.m_component_instance->m_states.clear();
            node.m_payload = group;
          }
          pending.insert(pending.end(), node.m_children.begin(),
            node.m_children.end());
          nodes.push_back(std::move(node));
        }
        auto interactions = std::vector<Interaction>();
        for(auto& interaction : document.get_prototype().m_interactions) {
          if(std::ranges::contains(
              nodes, interaction.m_owner, &Node::get_id)) {
            interactions.push_back(interaction);
          }
        }
        return std::pair(nodes, interactions);
      };
      auto before = take();
      show(state);
      REQUIRE(get_role(document, copy).m_states.size() ==
        (i == count + 1 ? 0 : 1));
      REQUIRE(get_fill(document, find(document, copy, "Tool 2")) ==
        make_color(1, 2, 3));
      if(i == 0 || i == count) {
        REQUIRE(!find(document, copy, "Tool 1").is_nil());
      }
      auto& overrides = get_role(document, copy).m_overrides;
      REQUIRE(overrides.m_properties.empty());
      REQUIRE(overrides.m_added.empty());
      REQUIRE(overrides.m_removed.empty());
      REQUIRE(overrides.m_owners.empty());
      require_xd_form(document);
      show(StateId());
      if(i <= count) {
        REQUIRE(take() == before);
      }
      REQUIRE(get_fill(document, find(document, copy, "Tool 2")) !=
        make_color(1, 2, 3));
      show(state);
      tool = find(document, card, "Tool 2");
      edit(history, tool, make_fill(tool, make_color(4, 5, 6)));
      history.execute(std::make_unique<InsertNodeCommand>("Rectangle", card,
        make_header("Late"), make_rectangle_shape(2, 2)));
      REQUIRE(get_fill(document, find(document, copy, "Tool 2")) ==
        make_color(1, 2, 3));
      REQUIRE(!find(document, copy, "Late").is_nil());
      show(StateId());
      REQUIRE(get_fill(document, find(document, copy, "Tool 2")) ==
        make_color(4, 5, 6));
      REQUIRE(!find(document, copy, "Late").is_nil());
      auto require_restored = [&] {
        REQUIRE(find(document, copy, "Tool 1").is_nil() ==
          (i == 0 || i == count));
        REQUIRE(find(document, copy, "Dot").is_nil() ==
          (i == 1 || i == count));
        REQUIRE(find(document, copy, "Star").is_nil() !=
          (i == 2 || i == count));
        require_xd_form(document);
      };
      require_restored();
      show(state);
      require_undoable(
        history, std::make_unique<RemoveStateCommand>(component, state));
      REQUIRE(get_role(document, copy).m_states.empty());
      require_restored();
    }
  }

  TEST_CASE("state_left_by_nested_instance_in_main") {
    for(auto is_linked : {true, false}) {
      CAPTURE(is_linked);
      auto document = Document();
      auto parts = build_parts(document);
      auto icon = NodeId();
      {
        auto transaction = Transaction(document);
        icon =
          transaction.append(parts.m_artboard, make_header("Icon"), Group());
        for(auto& name : {"Base", "Dot"}) {
          transaction.append(
            icon, make_header(name), make_rectangle_shape(9, 9));
        }
        transaction.commit();
      }
      auto history = History(document);
      auto inner = make_component(history, icon);
      auto state = static_cast<const AddStateCommand&>(*history.execute(
        std::make_unique<AddStateCommand>(inner, "On", StateKind::NEW))).
        get_state();
      history.execute(std::make_unique<DeleteCommand>(
        std::vector{document.get(icon).m_children.front()}));
      history.execute(std::make_unique<SetInstanceStateCommand>(
        std::vector{icon}, StateId()));
      REQUIRE(document.get(icon).m_children.size() == 2);
      auto nested = add_instance(history, inner, parts.m_group, 2, 2);
      auto outer = make_component(history, parts.m_group);
      auto copy = add_instance(history, outer, parts.m_artboard, 200, 0);
      auto master = document.get_resources().m_components.at(outer).m_master;
      auto roots = std::vector{parts.m_group, master, copy};
      history.execute(std::make_unique<MakeEditableCommand>(
        std::vector{nested}, "Edit"));
      auto get_base = [&] (const NodeId& root) {
        return document.get(
          document.get(root).m_children.back()).m_children.front();
      };
      auto link = generate_node_id();
      auto color = make_color(1, 2, 3);
      if(is_linked) {
        history.execute(std::make_unique<EditInteractionsCommand>(
          [&] (auto& transaction) {
            auto action = ArtboardTransition();
            action.m_destination = parts.m_artboard;
            transaction.add_interaction(
              Interaction(link, get_base(parts.m_group), TapTrigger(), action));
          }));
      } else {
        auto transaction = Transaction(document);
        for(auto& root : {parts.m_group, master}) {
          auto base = get_base(root);
          auto shape = *resolve_node(document, base).get_shape();
          shape.m_style.m_fill = SolidFill(color);
          materialize_reference(document, transaction, base);
          transaction.replace_payload(base, shape);
        }
        transaction.commit();
      }
      auto before = document.get_prototype().m_interactions;
      auto show = [&] (const StateId& state) {
        require_undoable(history, std::make_unique<SetInstanceStateCommand>(
          std::vector{nested}, state));
      };
      show(state);
      for(auto& root : roots) {
        REQUIRE(document.get(
          document.get(root).m_children.back()).m_children.size() == 1);
      }
      show(StateId());
      if(is_linked) {
        REQUIRE(document.get_prototype().m_interactions == before);
        REQUIRE(before.front().m_owner == get_base(parts.m_group));
      } else {
        for(auto& root : roots) {
          REQUIRE(get_fill(document, get_base(root)) == color);
        }
      }
      require_xd_form(document);
    }
  }

  TEST_CASE("nested_instance_layers_changed_in_other_state") {
    enum class Change { ADDED, DELETED, GROUPED, DELETED_IN_GROUP };
    for(auto change : {Change::ADDED, Change::DELETED, Change::GROUPED,
        Change::DELETED_IN_GROUP}) {
      CAPTURE(static_cast<int>(change));
      auto document = Document();
      auto parts = build_parts(document);
      auto icon = NodeId();
      {
        auto transaction = Transaction(document);
        icon =
          transaction.append(parts.m_artboard, make_header("Icon"), Group());
        for(auto& name : {"Base", "Dot"}) {
          transaction.append(
            icon, make_header(name), make_rectangle_shape(9, 9));
        }
        auto marks =
          transaction.append(icon, make_header("Marks"), Group());
        for(auto& name : {"First", "Second"}) {
          transaction.append(
            marks, make_header(name), make_rectangle_shape(4, 4));
        }
        transaction.append(
          icon, make_header("Pin"), make_rectangle_shape(9, 9));
        transaction.commit();
      }
      auto history = History(document);
      auto inner = make_component(history, icon);
      auto on = static_cast<const AddStateCommand&>(*history.execute(
        std::make_unique<AddStateCommand>(inner, "On", StateKind::NEW))).
        get_state();
      history.execute(std::make_unique<SetInstanceStateCommand>(
        std::vector{icon}, StateId()));
      add_instance(history, inner, parts.m_group, 2, 2);
      auto outer = make_component(history, parts.m_group);
      auto main = parts.m_group;
      auto plain = add_instance(history, outer, parts.m_artboard, 200, 0);
      auto own = add_instance(history, outer, parts.m_artboard, 200, 50);
      auto kept = add_instance(history, outer, parts.m_artboard, 200, 90);
      auto get_nested = [&] (const NodeId& id) {
        return document.get(id).m_children.back();
      };
      auto open = [&] (const NodeId& root) {
        history.execute(std::make_unique<MakeEditableCommand>(
          std::vector{get_nested(root)}, "Edit"));
        return document.get(get_nested(root)).m_children;
      };
      auto show = [&] (const NodeId& root, const StateId& state) {
        require_undoable(history, make_instance_edit(document,
          std::vector{get_nested(root)},
          std::make_unique<SetInstanceStateCommand>(
            std::vector{get_nested(root)}, state)));
      };
      auto describe = [&] (const NodeId& root) {
        auto text = std::string();
        auto add = [&] (auto&& self, const NodeId& id) -> void {
          auto& node = resolve_node(document, id);
          text += node.m_header.m_name + "(";
          auto& children = document.get(id).m_children;
          for(auto& child : children.empty() ? node.m_children : children) {
            self(self, child);
          }
          text += ")";
        };
        add(add, get_nested(root));
        return text;
      };
      auto recolor = [&] (const NodeId& root) {
        auto layer = open(root).back();
        edit(history, layer, make_fill(layer, make_color(9, 9, 9)));
      };
      recolor(own);
      recolor(kept);
      auto before = describe(kept);
      show(plain, on);
      show(own, on);
      auto layers = open(main);
      if(change == Change::ADDED) {
        require_undoable(history, std::make_unique<InsertNodeCommand>(
          "Rectangle", get_nested(main), make_header("Late"),
          make_rectangle_shape(2, 2)));
      } else if(change == Change::DELETED) {
        require_undoable(history, make_instance_edit(document,
          std::vector{layers[1]},
          std::make_unique<DeleteCommand>(std::vector{layers[1]})));
      } else if(change == Change::GROUPED) {
        require_undoable(history, std::make_unique<GroupCommand>(
          std::vector{layers[0], layers[1]}));
      } else {
        history.execute(std::make_unique<MakeEditableCommand>(
          std::vector{layers[2]}, "Edit"));
        auto mark = document.get(open(main)[2]).m_children.front();
        require_undoable(history, make_instance_edit(document,
          std::vector{mark},
          std::make_unique<DeleteCommand>(std::vector{mark})));
      }
      require_xd_form(document);
      REQUIRE(describe(kept) != before);
      REQUIRE(describe(plain) == before);
      REQUIRE(describe(own) == before);
      for(auto& copy : {plain, own}) {
        show(copy, StateId());
        REQUIRE(describe(copy) == describe(kept));
        auto& overrides = get_instance_role(
          resolve_node(document, get_nested(copy)))->m_overrides;
        REQUIRE(overrides.m_added.empty());
        REQUIRE(overrides.m_removed.empty());
      }
      auto pin = document.get(get_nested(own)).m_children;
      auto colored = std::ranges::count_if(pin, [&] (const auto& layer) {
        return resolve_node(document, layer).m_header.m_name == "Pin" &&
          get_fill(document, layer) == make_color(9, 9, 9);
      });
      REQUIRE(colored == 1);
      require_xd_form(document);
      auto text = describe(kept);
      show(own, on);
      REQUIRE(describe(own) == before);
      show(own, StateId());
      REQUIRE(describe(own) == text);
    }
  }

  TEST_CASE("state_switched_after_unwrapping_changed_layer") {
    enum class Change { DELETED, DELETED_IN_WRAPPER, ADDED_IN_WRAPPER };
    for(auto is_group : {false, true}) {
      for(auto change : {Change::DELETED, Change::DELETED_IN_WRAPPER,
          Change::ADDED_IN_WRAPPER}) {
        CAPTURE(is_group);
        CAPTURE(static_cast<int>(change));
        auto document = Document();
        auto artboard = NodeId();
        auto card = NodeId();
        {
          auto transaction = Transaction(document);
          auto frame = Artboard();
          frame.m_frame = Rect(0, 0, 600, 300);
          artboard =
            transaction.append(NodeId(), make_header("Artboard"), frame);
          card = transaction.append(artboard,
            make_header("Card", make_translation(20, 20)), Group());
          for(auto& name : {"Base", "Dot", "Pin"}) {
            transaction.append(
              card, make_header(name), make_rectangle_shape(20, 20));
          }
          transaction.commit();
          document.clear_history();
        }
        auto history = History(document);
        auto find = [&] (const NodeId& root) {
          auto pending = std::vector{root};
          while(!pending.empty()) {
            auto id = pending.back();
            pending.pop_back();
            if(resolve_node(document, id).m_header.m_name == "Dot") {
              return id;
            }
            auto& children = document.get(id).m_children;
            pending.insert(pending.end(), children.begin(), children.end());
          }
          return NodeId();
        };
        auto wrap = [&] {
          auto layers = std::vector{find(card)};
          if(is_group) {
            require_undoable(history, std::make_unique<GroupCommand>(layers));
          } else {
            require_undoable(
              history, std::make_unique<RepeatGridCommand>(layers));
          }
        };
        if(change != Change::DELETED) {
          wrap();
        }
        auto component = make_component(history, card);
        auto state = static_cast<const AddStateCommand&>(*history.execute(
          std::make_unique<AddStateCommand>(
            component, "On", StateKind::NEW))).get_state();
        history.execute(std::make_unique<SetInstanceStateCommand>(
          std::vector{card}, StateId()));
        auto copy = add_instance(history, component, artboard, 300, 20);
        auto dot = find(copy);
        if(change == Change::ADDED_IN_WRAPPER) {
          history.execute(std::make_unique<MakeEditableCommand>(
            std::vector{document.get(dot).m_parent}, "Edit"));
          history.execute(std::make_unique<InsertNodeCommand>("Rectangle",
            document.get(find(copy)).m_parent, make_header("Extra"),
            make_rectangle_shape(2, 2)));
        } else {
          edit(history, dot,
            std::make_unique<DeleteCommand>(std::vector{dot}));
          REQUIRE(find(copy).is_nil());
        }
        if(change == Change::DELETED) {
          wrap();
        }
        auto wrapper = std::vector{document.get(card).m_children[1]};
        if(is_group) {
          require_undoable(
            history, std::make_unique<UngroupCommand>(wrapper));
        } else {
          require_undoable(
            history, std::make_unique<UngroupGridCommand>(wrapper));
        }
        auto require_whole = [&] {
          REQUIRE(document.get(copy).m_children.size() == 3);
          REQUIRE(!find(copy).is_nil());
          auto& overrides = get_role(document, copy).m_overrides;
          REQUIRE(overrides.m_added.empty());
          REQUIRE(overrides.m_removed.empty());
          REQUIRE(overrides.m_owners.empty());
          require_xd_form(document);
        };
        require_whole();
        for(auto& shown : {state, StateId()}) {
          require_undoable(history, std::make_unique<SetInstanceStateCommand>(
            std::vector{copy}, shown));
          require_whole();
        }
      }
    }
  }

  TEST_CASE("changed_nested_instance_switched_in_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(parts.m_artboard, make_header("Icon"), Group());
      for(auto& name : {"Base", "Dot", "Pin"}) {
        transaction.append(icon, make_header(name), make_rectangle_shape(9, 9));
      }
      transaction.commit();
    }
    auto history = History(document);
    auto inner = make_component(history, icon);
    auto hover = static_cast<const AddStateCommand&>(*history.execute(
      std::make_unique<AddStateCommand>(inner, "On", StateKind::NEW))).
      get_state();
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{icon}, StateId()));
    add_instance(history, inner, parts.m_group, 2, 2);
    auto outer = make_component(history, parts.m_group);
    auto main = parts.m_group;
    history.execute(
      std::make_unique<AddStateCommand>(outer, "State", StateKind::NEW));
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{main}, StateId()));
    auto plain = add_instance(history, outer, parts.m_artboard, 200, 0);
    auto own = add_instance(history, outer, parts.m_artboard, 200, 50);
    auto& component = document.get_resources().m_components.at(outer);
    auto copies = std::vector{main, component.m_master,
      component.m_states.front().m_tree, plain, own};
    auto get_nested = [&] (const NodeId& id) {
      return document.get(id).m_children.back();
    };
    auto show_in = [&] (const NodeId& root, const StateId& state) {
      require_undoable(history, make_instance_edit(document,
        std::vector{get_nested(root)},
        std::make_unique<SetInstanceStateCommand>(
          std::vector{get_nested(root)}, state)));
    };
    auto show = [&] (const StateId& state) {
      show_in(main, state);
    };
    auto fill = [&] (const NodeId& root, std::size_t index,
        const Color& color) {
      history.execute(std::make_unique<MakeEditableCommand>(
        std::vector{get_nested(root)}, "Edit"));
      auto layer = document.get(get_nested(root)).m_children[index];
      edit(history, layer, make_fill(layer, color));
    };
    auto require_fills = [&] (const StateId& state, const Color& base,
        const Color& dot) {
      for(auto& copy : copies) {
        CAPTURE(document.get(copy).m_header.m_name);
        auto nested = get_nested(copy);
        auto& node = resolve_node(document, nested);
        REQUIRE(get_instance_role(node)->m_state == state);
        auto& children = document.get(nested).m_children.empty() ?
          node.m_children : document.get(nested).m_children;
        REQUIRE(children.size() == 3);
        REQUIRE(get_fill(document, children[0]) == base);
        REQUIRE(get_fill(document, children[1]) == dot);
        REQUIRE(get_fill(document, children[2]) == (copy == own &&
          state.is_nil() ? make_color(9, 9, 9) : make_color(255, 0, 0)));
      }
      require_xd_form(document);
    };
    auto red = make_color(255, 0, 0);
    fill(main, 0, make_color(1, 1, 1));
    fill(own, 2, make_color(9, 9, 9));
    require_fills(StateId(), make_color(1, 1, 1), red);
    show(hover);
    require_fills(hover, red, red);
    fill(main, 1, make_color(2, 2, 2));
    require_fills(hover, red, make_color(2, 2, 2));
    fill(main, 0, make_color(3, 3, 3));
    require_fills(hover, make_color(3, 3, 3), make_color(2, 2, 2));
    show(StateId());
    require_fills(StateId(), make_color(1, 1, 1), red);
    fill(main, 1, make_color(4, 4, 4));
    require_fills(StateId(), make_color(1, 1, 1), make_color(4, 4, 4));
    show(hover);
    require_fills(hover, make_color(3, 3, 3), make_color(2, 2, 2));
    fill(main, 0, make_color(5, 5, 5));
    require_fills(hover, make_color(5, 5, 5), make_color(2, 2, 2));
    show(StateId());
    require_fills(StateId(), make_color(1, 1, 1), make_color(4, 4, 4));
    show_in(own, hover);
    fill(main, 0, make_color(6, 6, 6));
    fill(main, 1, make_color(7, 7, 7));
    fill(main, 2, make_color(8, 8, 8));
    fill(main, 2, red);
    auto layers = document.get(get_nested(own)).m_children;
    REQUIRE(get_fill(document, layers[0]) == make_color(5, 5, 5));
    REQUIRE(get_fill(document, layers[2]) == red);
    show_in(own, StateId());
    require_fills(StateId(), make_color(6, 6, 6), make_color(7, 7, 7));
  }

  TEST_CASE("switched_cells_interactions") {
    auto document = Document();
    auto artboard = NodeId();
    auto card = NodeId();
    {
      auto transaction = Transaction(document);
      auto board = Artboard();
      board.m_frame = Rect(0, 0, 900, 900);
      artboard = transaction.append(NodeId(), make_header("Board"), board);
      card = transaction.append(
        artboard, make_header("Card", make_translation(20, 20)), Group());
      transaction.append(
        card, make_header("Base"), make_rectangle_shape(40, 20));
      transaction.append(
        card, make_header("Mark"), make_rectangle_shape(10, 10));
      transaction.commit();
    }
    auto history = History(document);
    auto component = make_component(history, card);
    auto state = dynamic_cast<const AddStateCommand&>(*history.execute(
      std::make_unique<AddStateCommand>(
        component, "On", StateKind::NEW))).get_state();
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{card}, StateId()));
    auto copy = add_instance(history, component, artboard, 100, 100);
    auto layer = document.get(copy).m_children.front();
    edit(history, layer, std::make_unique<SetFillCommand>(
      std::vector{layer}, SolidFill(make_color(9, 9, 9))));
    {
      auto transaction = Transaction(document);
      transaction.add_interaction(Interaction(
        NodeId(), layer, TapTrigger(), PreviousArtboard()));
      transaction.commit();
    }
    auto grid = dynamic_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{copy}))).get_grid();
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(280, 180)));
    auto cells = document.get(grid).m_children;
    REQUIRE(cells.size() > 20);
    auto get_card = [&] (std::size_t i) {
      auto cell = document.get(grid).m_children[i];
      return document.get(cell).m_children.front();
    };
    auto require_cells = [&] (const StateId& shown, std::size_t count) {
      auto owners = std::map<NodeId, int>();
      for(auto& interaction : document.get_prototype().m_interactions) {
        ++owners[interaction.m_owner];
      }
      for(auto i = std::size_t(0); i != cells.size(); ++i) {
        auto cell = get_card(i);
        auto& role = get_role(document, cell);
        REQUIRE(role.m_state == shown);
        REQUIRE(role.m_states.size() == count);
        auto is_own = shown.is_nil();
        REQUIRE(owners[document.get(cell).m_children.front()] ==
          (is_own ? 1 : 0));
        for(auto& kept : role.m_states) {
          REQUIRE(owners[document.get(kept.m_tree).m_children.front()] ==
            (is_own ? 0 : 1));
        }
      }
      REQUIRE(
        document.get_prototype().m_interactions.size() == cells.size());
    };
    require_undoable(history, std::make_unique<SetInstanceStateCommand>(
      std::vector{get_card(0)}, state));
    require_cells(state, 1);
    require_undoable(history, std::make_unique<SetInstanceStateCommand>(
      std::vector{get_card(5)}, StateId()));
    require_cells(StateId(), 1);
    require_xd_form(document);
  }

  TEST_CASE("own_stack_background_follows_items_changed_in_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto menu = NodeId();
    {
      auto transaction = Transaction(document);
      auto payload = Group();
      payload.m_stack = Stack(Orientation::VERTICAL);
      payload.m_stack->m_has_background = true;
      menu = transaction.append(parts.m_artboard,
        make_header("Menu", make_translation(20, 100)), payload);
      transaction.append(
        menu, make_header("Plate"), make_rectangle_shape(60, 30));
      transaction.append(menu, make_header("Second", make_translation(0, 20)),
        make_rectangle_shape(60, 10));
      auto first = transaction.append(
        menu, make_header("First"), make_rectangle_shape(60, 10));
      payload.m_stack->m_spacing = {{first, 10}};
      transaction.replace_payload(menu, payload);
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, menu);
    auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
    auto filled = add_instance(history, component, parts.m_artboard, 300, 100);
    auto own = document.get(copy).m_children.front();
    {
      auto transaction = Transaction(document);
      materialize_reference(document, transaction, own);
      transaction.commit();
    }
    edit(history, own, make_fill(own, make_color(255, 0, 0)));
    auto fill = document.get(filled).m_children.front();
    edit(history, fill, make_fill(fill, make_color(0, 255, 0)));
    auto require_plates = [&] (double width, double height) {
      for(auto& root : {menu, copy, filled}) {
        auto bounds = *get_world_bounds(
          document, document.get(root).m_children.front());
        REQUIRE(bounds.m_width == doctest::Approx(width));
        REQUIRE(bounds.m_height == doctest::Approx(height));
      }
    };
    require_plates(60, 30);
    auto item = document.get(menu).m_children.back();
    require_undoable(history, make_bounds_command(
      document, item, Rect(0, 0, 75, 14), estimate_text_bounds));
    require_plates(75, 34);
    require_xd_form(document);
  }

  TEST_CASE("nested_instance_with_outdated_links_resized_in_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto chip = NodeId();
    auto card = NodeId();
    {
      auto transaction = Transaction(document);
      chip = transaction.append(
        parts.m_artboard, make_header("Chip"), Group());
      transaction.append(
        chip, make_header("Base"), make_rectangle_shape(40, 20));
      card = transaction.append(parts.m_artboard,
        make_header("Card", make_translation(100, 0)), Group());
      transaction.append(
        card, make_header("Edge"), make_rectangle_shape(200, 100));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto inner = make_component(history, chip);
    add_instance(history, inner, card, 10, 10);
    auto outer = make_component(history, card);
    auto state = static_cast<const AddStateCommand&>(*history.execute(
      std::make_unique<AddStateCommand>(
        outer, "Second", StateKind::NEW))).get_state();
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{card}, StateId()));
    auto tree =
      document.get_resources().m_components.at(outer).m_states.front().m_tree;
    auto nested = document.get(tree).m_children.back();
    {
      auto transaction = Transaction(document);
      for(auto& child : document.get(nested).m_children) {
        materialize_reference(document, transaction, child);
      }
      auto payload = *document.get(nested).get_group();
      auto& sync_map = payload.m_component_instance->m_sync_map;
      auto sources = sync_map;
      for(auto& entry : sources) {
        sync_map.insert_or_assign(entry.first, generate_node_id());
      }
      transaction.replace_payload(nested, payload);
      transaction.commit();
    }
    auto source = document.get(card).m_children.back();
    require_undoable(history, make_bounds_command(
      document, source, Rect(0, 0, 60, 30), estimate_text_bounds));
    auto require_size = [&] (const NodeId& id) {
      auto bounds = *get_world_bounds(document, id);
      REQUIRE(bounds.m_width == doctest::Approx(60));
      REQUIRE(bounds.m_height == doctest::Approx(30));
    };
    require_size(source);
    require_size(nested);
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{card}, state));
    require_size(document.get(card).m_children.back());
  }

  TEST_CASE("grid_made_in_main_pinned_in_narrower_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto group = NodeId();
    auto layer = NodeId();
    {
      auto transaction = Transaction(document);
      group = transaction.append(parts.m_artboard,
        make_header("Strip", make_translation(20, 100)), Group());
      auto backdrop = make_header("Backdrop");
      backdrop.m_constraints.m_is_custom = true;
      backdrop.m_constraints.m_left = true;
      backdrop.m_constraints.m_right = true;
      backdrop.m_constraints.m_top = true;
      backdrop.m_constraints.m_bottom = true;
      transaction.append(group, backdrop, make_rectangle_shape(120, 40));
      auto stripe = make_header("Stripe", make_translation(0, 10));
      stripe.m_constraints.m_is_custom = true;
      stripe.m_constraints.m_left = true;
      stripe.m_constraints.m_right = true;
      layer = transaction.append(group, stripe, make_rectangle_shape(100, 20));
      transaction.commit();
    }
    auto component = make_component(history, group);
    auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
    history.execute(
      make_bounds_command(document, copy, Rect(0, 0, 80, 40)));
    history.execute(std::make_unique<RepeatGridCommand>(std::vector{layer}));
    auto require_layers = [&] (double width) {
      auto& children = document.get(copy).m_children;
      REQUIRE(*get_world_bounds(document, children.front()) ==
        Rect(200, 100, width, 40));
      REQUIRE(*get_world_bounds(document, children.back()) ==
        Rect(200, 110, 100, 20));
    };
    require_layers(80);
    require_undoable(history,
      make_bounds_command(document, copy, Rect(0, 0, 140, 40)));
    require_layers(120);
  }

  TEST_CASE("grid_made_in_main_group_with_own_pins_in_narrower_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto panel = NodeId();
    auto layer = NodeId();
    {
      auto transaction = Transaction(document);
      auto make_pinned = [&] (std::string name, double x, bool is_wide) {
        auto header = make_header(name, make_translation(x, 0));
        header.m_constraints.m_is_custom = true;
        header.m_constraints.m_left = true;
        header.m_constraints.m_right = is_wide;
        header.m_constraints.m_width = !is_wide;
        return header;
      };
      panel = transaction.append(parts.m_artboard,
        make_header("Panel", make_translation(20, 100)), Group());
      transaction.append(panel, make_pinned("Backdrop", 0, true),
        make_rectangle_shape(200, 40));
      auto strip = transaction.append(
        panel, make_pinned("Strip", 0, true), Group());
      transaction.append(
        strip, make_pinned("Button", 0, false), make_rectangle_shape(30, 20));
      layer = transaction.append(
        strip, make_pinned("Field", 40, true), make_rectangle_shape(160, 20));
      transaction.commit();
    }
    auto component = make_component(history, panel);
    auto plain = add_instance(history, component, parts.m_artboard, 200, 100);
    auto pinned = add_instance(history, component, parts.m_artboard, 200, 200);
    for(auto& copy : {plain, pinned}) {
      history.execute(
        make_bounds_command(document, copy, Rect(0, 0, 120, 40)));
    }
    auto constraints = ConstraintsEdit();
    constraints.m_right = false;
    constraints.m_width = true;
    history.execute(std::make_unique<SetConstraintsCommand>(
      std::vector{document.get(pinned).m_children.back()}, constraints));
    auto get_layer = [&] (const NodeId& copy, bool is_first) {
      auto& children =
        document.get(document.get(copy).m_children.back()).m_children;
      return *get_world_bounds(
        document, is_first ? children.front() : children.back());
    };
    require_undoable(
      history, std::make_unique<RepeatGridCommand>(std::vector{layer}));
    REQUIRE(get_layer(plain, true) == Rect(200, 100, 30, 20));
    REQUIRE(get_layer(plain, false) == Rect(180, 100, 160, 20));
    REQUIRE(get_layer(pinned, true) == Rect(200, 200, 30, 20));
    REQUIRE(get_layer(pinned, false) == Rect(180, 200, 160, 20));
  }

  TEST_CASE("grid_made_in_main_of_copy_with_text_grown_to_left") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto tag = NodeId();
    auto button = NodeId();
    {
      auto transaction = Transaction(document);
      auto make_pinned = [&] (std::string name, double x, double y) {
        auto header = make_header(name, make_translation(x, y));
        header.m_constraints.m_is_custom = true;
        header.m_constraints.m_width = true;
        header.m_constraints.m_height = true;
        return header;
      };
      tag = transaction.append(parts.m_artboard,
        make_header("Tag", make_translation(20, 100)), Group());
      auto plate = make_header("Plate");
      plate.m_constraints.m_is_custom = true;
      plate.m_constraints.m_left = true;
      plate.m_constraints.m_right = true;
      transaction.append(tag, plate, make_rectangle_shape(53, 18));
      auto row =
        transaction.append(tag, make_pinned("Row", -16, 0), Group());
      button = transaction.append(
        row, make_pinned("Button", 48, 1), make_rectangle_shape(16, 16));
      transaction.append(
        row, make_pinned("Label", 21, 2), make_rectangle_shape(24, 14));
      transaction.commit();
    }
    auto component = make_component(history, tag);
    auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
    auto row = document.get(copy).m_children.back();
    auto label = document.get(row).m_children.back();
    {
      auto transaction = Transaction(document);
      auto move = [&] (const NodeId& id, double x, Payload payload) {
        auto header = resolve_node(document, id).m_header;
        header.m_id = id;
        header.m_transform = make_translation(x, 0) * header.m_transform;
        transaction.replace_node(header, std::move(payload));
      };
      move(document.get(copy).m_children.front(), 0,
        make_rectangle_shape(82, 18));
      move(row, 29, Group());
      move(label, -29, make_rectangle_shape(53, 14));
      auto group = *document.get(copy).get_group();
      group.m_component_instance->m_size = Size(82, 18);
      group.m_component_instance->m_overflow.m_left = 29;
      transaction.replace_payload(copy, group);
      transaction.commit();
    }
    REQUIRE(*get_world_bounds(document, label) == Rect(205, 102, 53, 14));
    require_undoable(
      history, std::make_unique<RepeatGridCommand>(std::vector{button}));
    REQUIRE(*get_world_bounds(document, copy) == Rect(200, 100, 82, 18));
    REQUIRE(get_world_bounds(document, label)->get_top_left() ==
      Point(205, 102));
    REQUIRE(*get_world_bounds(
      document, document.get(row).m_children.front()) ==
        Rect(261, 101, 16, 16));
  }

  TEST_CASE("stack_background_in_new_scroll_group") {
    auto document = Document();
    auto parts = build_parts(document);
    auto row = NodeId();
    auto background = NodeId();
    auto last = NodeId();
    {
      auto transaction = Transaction(document);
      row = transaction.append(parts.m_group, make_header("Row"), Group());
      background = transaction.append(
        row, make_header("Background"), make_rectangle_shape(400, 30));
      last = transaction.append(row,
        make_header("Last", make_translation(300, 0)),
        make_rectangle_shape(100, 30));
      transaction.append(row, make_header("First"),
        make_rectangle_shape(300, 30));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{row}, true, estimate_text_bounds));
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{row}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto component = make_component(history, parts.m_group);
    auto plain = add_instance(history, component, parts.m_artboard, 0, 200);
    auto narrow = add_instance(history, component, parts.m_artboard, 0, 300);
    auto get_layer = [&] (const NodeId& copy, const NodeId& id) {
      return find_copy(
        document, copy, get_master_node(document, parts.m_group, id));
    };
    auto get_bounds = [&] (const NodeId& copy) {
      return *get_world_bounds(document, get_layer(copy, background));
    };
    edit(history, get_layer(narrow, last),
      std::make_unique<SetVisibilityCommand>(
        std::vector{get_layer(narrow, last)}, false));
    auto place = get_bounds(plain);
    auto previous = get_bounds(narrow);
    REQUIRE(place.m_width == 400);
    REQUIRE(previous.m_width == 300);
    edit(history, background, std::make_unique<ScrollGroupCommand>(
      std::vector{background}, ScrollDirection::HORIZONTAL));
    REQUIRE(get_bounds(plain) == place);
    REQUIRE(get_bounds(narrow) ==
      Rect(previous.m_x, previous.m_y, 400, previous.m_height));
    REQUIRE(history.undo());
    REQUIRE(get_bounds(narrow) == previous);
    REQUIRE(history.redo());
    REQUIRE(get_bounds(narrow).m_width == 400);
  }

  TEST_CASE("padding_background_in_new_group") {
    auto document = Document();
    auto parts = build_parts(document);
    auto tab = NodeId();
    auto background = NodeId();
    auto item = NodeId();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_padding = Padding(Margins(5, 8, 5, 8), true, true);
      tab = transaction.append(parts.m_group, make_header("Tab"), group);
      background = transaction.append(
        tab, make_header("Background"), make_rectangle_shape(50, 30));
      item = transaction.append(tab,
        make_header("Item", make_translation(8, 5)),
        make_rectangle_shape(34, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto wide = add_instance(history, component, parts.m_artboard, 0, 200);
    auto get_layer = [&] (const NodeId& id) {
      return find_copy(
        document, wide, get_master_node(document, parts.m_group, id));
    };
    edit(history, get_layer(item), make_bounds_command(
      document, get_layer(item), Rect(8, 5, 64, 20), estimate_text_bounds));
    auto place = *get_world_bounds(document, get_layer(background));
    REQUIRE(place.m_width == 80);
    edit(history, background,
      std::make_unique<GroupCommand>(std::vector{background}));
    REQUIRE(*get_world_bounds(document, get_layer(background)) == place);
    REQUIRE(get_world_bounds(document, background)->m_width == 50);
  }

  TEST_CASE("padding_background_grouped_in_main_of_copy_with_wider_text") {
    auto document = Document();
    auto parts = build_parts(document);
    auto key = NodeId();
    auto background = NodeId();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_padding = Padding(Margins(2, 4, 2, 4), true, true);
      key = transaction.append(parts.m_artboard,
        make_header("Key", make_translation(20, 100)), group);
      background = transaction.append(
        key, make_header("Background"), make_rectangle_shape(22, 18));
      transaction.append(key, make_header("Label", make_translation(4, 2)),
        make_rectangle_shape(14, 14));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, key);
    auto copy = add_instance(history, component, parts.m_artboard, 200, 100);
    auto label = document.get(copy).m_children.back();
    {
      auto transaction = Transaction(document);
      auto place = [&] (const NodeId& id, double x, double y, Payload payload) {
        auto header = resolve_node(document, id).m_header;
        header.m_id = id;
        header.m_transform = make_translation(x, y);
        transaction.replace_node(header, std::move(payload));
      };
      place(document.get(copy).m_children.front(), -7, 0,
        make_rectangle_shape(36, 18));
      place(label, -3, 2, make_rectangle_shape(28, 14));
      auto group = *document.get(copy).get_group();
      group.m_component_instance->m_size = Size(36, 18);
      group.m_component_instance->m_overflow = Margins(0, 7, 0, 7);
      transaction.replace_payload(copy, group);
      transaction.commit();
    }
    require_undoable(
      history, std::make_unique<GroupCommand>(std::vector{background}));
    require_near(*get_world_bounds(document, copy), Rect(193, 100, 36, 18));
    require_near(*get_world_bounds(document, label), Rect(197, 102, 28, 14));
    require_near(*get_world_bounds(
      document, document.get(copy).m_children.front()),
      Rect(193, 100, 36, 18));
    REQUIRE(document.get(copy).get_group()->m_padding->m_padding ==
      Margins(2, 4, 2, 4));
    REQUIRE(get_world_bounds(document, key)->m_width == 22);
  }

  TEST_CASE("line_of_own_length_flipped_in_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto pointer = NodeId();
    auto line = NodeId();
    {
      auto transaction = Transaction(document);
      pointer = transaction.append(
        parts.m_group, make_header("Pointer", make_translation(10, 40)),
        Group());
      transaction.append(pointer, make_header("Dot", make_translation(0, -5)),
        make_rectangle_shape(10, 10));
      auto shape = Shape();
      shape.m_geometry = LineShape(Point(60, 0), Point(0, 0));
      line = transaction.append(
        pointer, make_header("Line", make_translation(4, 0)), shape);
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto component = make_component(history, parts.m_group);
    auto plain = add_instance(history, component, parts.m_artboard, 200, 0);
    auto sized = add_instance(history, component, parts.m_artboard, 200, 100);
    auto get_line = [&] (const NodeId& copy) {
      return find_copy(document, copy,
        get_master_node(document, parts.m_group, line));
    };
    edit(history, get_line(sized), make_bounds_command(
      document, get_line(sized), Rect(0, 0, 20, 0), estimate_text_bounds));
    auto place = *get_world_bounds(document, get_line(sized));
    REQUIRE(place.m_width == 20);
    auto previous = *get_world_bounds(document, get_line(plain));
    REQUIRE(previous.m_width == 60);
    edit(history, pointer, make_flip_command(document, {pointer}, true));
    REQUIRE(*get_world_bounds(document, get_line(sized)) == place);
    auto flipped = *get_world_bounds(document, get_line(plain));
    REQUIRE(flipped.m_width == 60);
    REQUIRE(flipped.m_x == doctest::Approx(previous.m_x - 4));
    REQUIRE(history.undo());
    REQUIRE(*get_world_bounds(document, get_line(sized)) == place);
    REQUIRE(*get_world_bounds(document, get_line(plain)) == previous);
  }

  TEST_CASE("layers_with_own_size_converted_in_main") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto frame = NodeId();
    auto line = NodeId();
    {
      auto transaction = Transaction(document);
      transaction.append(
        parts.m_group, make_header("Sheet"), make_rectangle_shape(200, 200));
      frame = transaction.append(parts.m_group,
        make_header("Frame", make_translation(10, 50)),
        make_rectangle_shape(40, 20));
      auto shape = Shape();
      shape.m_geometry = LineShape(Point(0, 0), Point(60, 0));
      line = transaction.append(
        parts.m_group, make_header("Line", make_translation(10, 80)), shape);
      transaction.commit();
    }
    auto component = make_component(history, parts.m_group);
    auto plain = add_instance(history, component, parts.m_artboard, 200, 0);
    auto sized = add_instance(history, component, parts.m_artboard, 200, 100);
    auto get_layer = [&] (const NodeId& copy, const NodeId& source) {
      for(auto& id : document.get(copy).m_children) {
        if(find_rendered_node(document, id)->m_header.m_name ==
            document.get(source).m_header.m_name) {
          return id;
        }
      }
      return NodeId();
    };
    history.execute(make_bounds_command(
      document, get_layer(sized, frame), Rect(0, 0, 90, 50)));
    history.execute(make_bounds_command(
      document, get_layer(sized, line), Rect(40, 0, 20, 0)));
    auto get_bounds = [&] (const NodeId& copy, const NodeId& source) {
      return get_local_bounds(document, get_layer(copy, source))->m_width;
    };
    auto require_sizes = [&] (double width, double length, double own_width,
        double own_length, bool is_path) {
      REQUIRE(get_bounds(plain, frame) == width);
      REQUIRE(get_bounds(plain, line) == length);
      REQUIRE(get_bounds(sized, frame) == own_width);
      REQUIRE(get_bounds(sized, line) == own_length);
      for(auto& copy : {plain, sized}) {
        for(auto& source : {frame, line}) {
          REQUIRE(std::holds_alternative<PathShape>(find_rendered_node(
            document, get_layer(copy, source))->get_shape()->m_geometry) ==
            is_path);
        }
      }
    };
    require_sizes(40, 60, 90, 20, false);
    history.execute(
      std::make_unique<ConvertToPathCommand>(std::vector{frame, line}));
    require_sizes(40, 60, 40, 60, true);
    REQUIRE(history.undo());
    require_sizes(40, 60, 90, 20, false);
    REQUIRE(history.redo());
    auto path = to_editable_path(RectangleShape(Rect(0, 0, 70, 20)));
    history.execute(std::make_unique<SetPathCommand>(
      "Edit Path", frame, PathShape(Shared(path), FillRule::NON_ZERO)));
    require_sizes(70, 60, 70, 60, true);
  }

  TEST_CASE("layer_duplicated_in_main_with_wider_padding_in_nested_copy") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto group = NodeId();
    auto mark = NodeId();
    auto row = NodeId();
    {
      auto transaction = Transaction(document);
      group = transaction.append(parts.m_artboard,
        make_header("Box", make_translation(20, 100)), Group());
      transaction.append(
        group, make_header("Backdrop"), make_rectangle_shape(58, 14));
      mark = transaction.append(
        group, make_header("Mark"), make_rectangle_shape(58, 14));
      row = transaction.append(parts.m_artboard,
        make_header("Row", make_translation(20, 200)), Group());
      transaction.append(
        row, make_header("Sheet"), make_rectangle_shape(200, 60));
      transaction.commit();
    }
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{group}, true, estimate_text_bounds));
    auto component = make_component(history, group);
    auto added = history.execute(std::make_unique<AddStateCommand>(
      component, "Wide", StateKind::NEW));
    auto state = static_cast<const AddStateCommand&>(*added).get_state();
    auto set_state = [&] (const NodeId& copy, const StateId& state) {
      history.execute(std::make_unique<SetInstanceStateCommand>(
        std::vector{copy}, state));
    };
    set_state(group, state);
    history.execute(std::make_unique<SetPaddingValueCommand>(
      std::vector{group}, PaddingSide::ALL, 8, estimate_text_bounds));
    set_state(group, StateId());
    auto inner = add_instance(history, component, row, 20, 20);
    set_state(inner, state);
    auto outer = make_component(history, row);
    auto copy = add_instance(history, outer, parts.m_artboard, 300, 200);
    auto get_bounds = [&] (std::size_t layer) {
      auto box = document.get(copy).m_children.back();
      return *get_world_bounds(document, document.get(box).m_children[layer]);
    };
    auto backdrop = get_bounds(0);
    auto place = get_bounds(1);
    REQUIRE(backdrop.m_width == 74);
    REQUIRE(backdrop.m_height == 30);
    history.execute(
      std::make_unique<DuplicateCommand>(std::vector{mark}));
    REQUIRE(get_bounds(0) == backdrop);
    REQUIRE(get_bounds(1) == place);
    REQUIRE(get_bounds(2) == place);
    REQUIRE(history.undo());
    REQUIRE(get_bounds(0) == backdrop);
    REQUIRE(history.redo());
    REQUIRE(get_bounds(0) == backdrop);
    REQUIRE(get_bounds(2) == place);
  }

  TEST_CASE("background_around_own_place_of_nested_layer") {
    auto document = Document();
    auto parts = build_parts(document);
    auto history = History(document);
    auto group = NodeId();
    auto mark = NodeId();
    {
      auto transaction = Transaction(document);
      group = transaction.append(parts.m_artboard,
        make_header("Window", make_translation(20, 100)), Group());
      transaction.append(
        group, make_header("Backdrop"), make_rectangle_shape(100, 50));
      transaction.append(group, make_header("Body", make_translation(0, 20)),
        make_rectangle_shape(100, 30));
      auto bar = transaction.append(group, make_header("Bar"), Group());
      mark = transaction.append(bar,
        make_header("Mark", make_translation(80, 0)),
        make_rectangle_shape(20, 10));
      transaction.commit();
    }
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{group}, true, estimate_text_bounds));
    auto component = make_component(history, group);
    auto plain = add_instance(history, component, parts.m_artboard, 200, 0);
    auto moved = add_instance(history, component, parts.m_artboard, 200, 100);
    auto bar = document.get(moved).m_children.back();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{document.get(bar).m_children.front()}, Point(-10, 0)));
    auto get_width = [&] (const NodeId& copy) {
      return get_world_bounds(
        document, document.get(copy).m_children.front())->m_width;
    };
    REQUIRE(get_width(moved) == 100);
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{mark}, Point(7, 0)));
    REQUIRE(get_width(group) == 107);
    REQUIRE(get_width(plain) == 107);
    REQUIRE(get_width(moved) == 100);
  }

  TEST_CASE("edits_within_backgrounds_of_cells_in_main_with_changed_copy") {
    for(auto variant = 0; variant != 18; ++variant) {
      auto index = variant % 3;
      auto changed = variant / 3 % 3;
      auto offset = variant / 9 == 0 ? Point(-7, 0) : Point(-7, -5);
      CAPTURE(index);
      CAPTURE(changed);
      CAPTURE(offset);
      auto document = Document();
      auto parts = build_parts(document);
      auto row = NodeId();
      auto cell = NodeId();
      {
        auto transaction = Transaction(document);
        row = transaction.append(parts.m_artboard,
          make_header("Row", make_translation(20, 100)), Group());
        cell = transaction.append(row, make_header("Cell"), Group());
        auto back =
          transaction.append(cell, make_header("Back"), Group());
        transaction.append(back, make_header("Bar", make_translation(30, 0)),
          make_rectangle_shape(5, 20));
        transaction.append(back, make_header("Line", make_translation(40, 25)),
          make_rectangle_shape(50, 5));
        transaction.append(back, make_header("Plate", make_translation(0, 20)),
          make_rectangle_shape(35, 20));
        transaction.append(cell, make_header("Dot", make_translation(30, 25)),
          make_rectangle_shape(20, 5));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto grid = dynamic_cast<const RepeatGridCommand&>(*history.execute(
        std::make_unique<RepeatGridCommand>(std::vector{cell}))).get_grid();
      history.execute(
        std::make_unique<ResizeRepeatGridCommand>(grid, Size(310, 40)));
      auto main_cells = document.get(grid).m_children;
      REQUIRE(main_cells.size() == 3);
      history.execute(std::make_unique<SetPaddingCommand>(
        std::vector{main_cells.front()}, true, estimate_text_bounds));
      auto component = make_component(history, row);
      auto copy = add_instance(history, component, parts.m_artboard, 10, 10);
      auto cells =
        document.get(document.get(copy).m_children.front()).m_children;
      REQUIRE(cells.size() == 3);
      auto get_layers = [&] (const NodeId& cell) {
        return document.get(
          document.get(cell).m_children.front()).m_children;
      };
      auto plate = get_layers(cells[changed])[2];
      history.execute(make_instance_edit(document, std::vector{plate},
        std::make_unique<SetVisibilityCommand>(std::vector{plate}, false)));
      auto measure = [&] (const NodeId& id) {
        auto background = document.get(id).m_parent;
        return *get_bounds(document, id, get_transform(document, background) *
          get_transform(document, id));
      };
      auto require_layers = [&] {
        auto layers = get_layers(cells.front());
        REQUIRE(layers.size() == 3);
        auto bar = measure(layers[0]);
        auto line = measure(layers[1]);
        REQUIRE(line.get_right() - bar.get_left() == doctest::Approx(90));
        for(auto& cell : cells) {
          auto others = get_layers(cell);
          REQUIRE(others.size() == 3);
          for(auto i = std::size_t(0); i != others.size(); ++i) {
            require_near(measure(others[i]), measure(layers[i]));
          }
        }
        return line.m_width;
      };
      auto width = require_layers();
      history.execute(std::make_unique<TranslateCommand>(
        std::vector{get_layers(main_cells[index]).front()}, offset));
      REQUIRE(require_layers() < width);
      history.undo();
      REQUIRE(require_layers() == doctest::Approx(width));
    }
  }
}
