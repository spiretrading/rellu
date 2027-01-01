#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <memory>
#include <numbers>
#include <optional>
#include <ranges>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>
#include <doctest/doctest.h>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QMimeData>
#include <QTemporaryDir>
#include "Rellu/Commands/ArtboardCommands.hpp"
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CreationCommands.hpp"
#include "Rellu/Commands/Layouts.hpp"
#include "Rellu/Commands/PropertyCommands.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/StackCommands.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Commands/StyleCommands.hpp"
#include "Rellu/Commands/TextCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Editor/Editor.hpp"
#include "Rellu/Geometry/Shapes.hpp"
#include "Rellu/Io/XdGenerator.hpp"
#include "Rellu/Io/XdImporters.hpp"
#include "Rellu/Io/XdPackage.hpp"
#include "Rellu/Io/XdWriter.hpp"
#include "Rellu/Localization/Localization.hpp"
#include "Rellu/Model/DocumentComparison.hpp"
#include "Rellu/Ui/Clipboard.hpp"
#include "TestDocument.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  QByteArray make_foreign(QByteArray xd) {
    xd.insert(2, QByteArray(" \0", 2));
    return xd;
  }

  NodeId add_artboard(Document& document, std::string name, Rect frame) {
    auto artboard = Artboard();
    artboard.m_frame = frame;
    auto transaction = Transaction(document);
    auto id =
      transaction.append(NodeId(), make_header(std::move(name)), artboard);
    transaction.commit();
    return id;
  }

  void rename(Document& document, const NodeId& id, std::string name) {
    auto header = document.get(id).m_header;
    header.m_name = std::move(name);
    header.m_has_custom_name = false;
    auto transaction = Transaction(document);
    transaction.replace_header(header);
    transaction.commit();
  }

  NodeHeader make_placed_header(std::string name, double x, double y) {
    auto header = make_header(std::move(name));
    header.m_transform = make_translation(x, y);
    return header;
  }

  PasteTarget make_target(
      std::vector<NodeId> selection, std::optional<Rect> view) {
    auto target = PasteTarget();
    target.m_selection = std::move(selection);
    target.m_view = view;
    return target;
  }

  NodeId add_badge(Document& document, const NodeId& parent) {
    auto transaction = Transaction(document);
    auto badge = transaction.append(parent, make_header("Badge"), Group());
    auto compound = Shape();
    compound.m_geometry = CompoundShape(
      CompoundOperation::UNION, Shared(make_rectangle(Rect(0, 0, 1, 1))));
    auto shape = transaction.append(badge, make_header("Union"), compound);
    transaction.append(
      shape, make_header("Left"), make_rectangle_shape(20, 20));
    auto right = make_header("Right");
    right.m_transform = make_translation(10, 0);
    transaction.append(shape, right, make_rectangle_shape(20, 20));
    transaction.commit();
    return badge;
  }

  const Path& get_union(const Document& document, const NodeId& badge) {
    auto& shape = document.get(document.get(badge).m_children.front());
    return *std::get<CompoundShape>(shape.get_shape()->m_geometry).m_path;
  }

  class ReplaceCommand : public Command {
    public:
      ReplaceCommand(NodeId id, NodeId parent)
        : m_id(id),
          m_parent(parent) {}

      std::string get_label() const override {
        return "Replace";
      }

      void apply(const Document& document, Transaction& transaction) override {
        auto payload = document.get(m_id).m_payload;
        transaction.remove(m_id);
        transaction.append(m_parent, make_header("Back"), std::move(payload));
      }

    private:
      NodeId m_id;
      NodeId m_parent;
  };

  const ComponentInstance& get_role(
      const Document& document, const NodeId& id) {
    return *get_instance_role(document.get(id));
  }

  std::vector<double> get_widths(const Document& document, const NodeId& id) {
    auto widths = std::vector<double>();
    for(auto& child : document.get(id).m_children) {
      widths.push_back(get_local_bounds(document, child)->m_width);
    }
    return widths;
  }

  const Fill& get_first_fill(const Document& document, const NodeId& id) {
    return find_rendered_node(document,
      document.get(id).m_children.front())->get_shape()->m_style.m_fill;
  }

  using Snapshot =
    std::map<NodeId, std::tuple<NodeHeader, Payload, std::vector<NodeId>>>;

  Snapshot take_snapshot(const Document& document) {
    auto snapshot = Snapshot();
    document.get_nodes().for_each([&] (const auto& node) {
      snapshot.emplace(node.get_id(), std::tuple(
        node.m_header, node.m_payload, node.m_children));
    });
    return snapshot;
  }

  NodeId add_main_with_changed_instance(Editor& editor) {
    auto& document = editor.get_document();
    auto board = add_artboard(document, "Board", Rect(0, 0, 400, 400));
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(board, make_header("Icon"), Group());
      for(auto size : {40, 20}) {
        transaction.append(
          icon, make_header("Shape"), make_rectangle_shape(size, size));
      }
      transaction.commit();
    }
    REQUIRE(editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{icon})));
    icon = editor.get_selection().get_nodes().front();
    REQUIRE(editor.execute(std::make_unique<InsertInstanceCommand>(
      get_role(document, icon).m_component, board,
      make_translation(0, 100))));
    auto nested = editor.get_selection().get_nodes().front();
    REQUIRE(editor.execute(make_instance_edit(document, {nested},
      std::make_unique<InsertNodeCommand>("Insert", nested,
        make_header("Added"), make_rectangle_shape(10, 10)))));
    REQUIRE(editor.execute(make_instance_edit(document, {nested},
      std::make_unique<ArrangeCommand>(
        std::vector{document.get(nested).m_children.front()},
        Arrangement::BRING_FORWARD))));
    REQUIRE(editor.execute(
      std::make_unique<GroupCommand>(std::vector{nested})));
    REQUIRE(editor.execute(std::make_unique<MakeComponentCommand>(
      std::vector{document.get(nested).m_parent})));
    auto main = editor.get_selection().get_nodes().front();
    auto& overrides =
      get_role(document, document.get(main).m_children.front()).m_overrides;
    REQUIRE(overrides.m_added.size() == 1);
    REQUIRE(!overrides.m_reordered.empty());
    return main;
  }
}

TEST_SUITE("Clipboard") {
  TEST_CASE("copyable") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.is_empty());
    REQUIRE(!clipboard.make_paste_command());
    REQUIRE(!Clipboard::is_copyable(document, std::vector<NodeId>()));
    REQUIRE(Clipboard::is_copyable(document, {ids.m_reference}));
    REQUIRE(!Clipboard::is_copyable(document, {ids.m_master}));
    REQUIRE(Clipboard::is_copyable(document, {ids.m_reference, ids.m_card}));
    REQUIRE(!clipboard.copy(document, {ids.m_master}));
    REQUIRE(clipboard.is_empty());
    REQUIRE(clipboard.copy(document, {ids.m_card}));
    REQUIRE(!clipboard.is_empty());
    clipboard.clear();
    REQUIRE(clipboard.is_empty());
  }

  TEST_CASE("locked") {
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto header = document.get(ids.m_card).m_header;
      header.m_is_locked = true;
      auto transaction = Transaction(document);
      transaction.replace_header(header);
      transaction.commit();
    }
    REQUIRE(!Clipboard::is_copyable(document, {ids.m_card}));
    REQUIRE(!Clipboard::is_copyable(document, {ids.m_background}));
    REQUIRE(Clipboard::get_copied_nodes(document,
      {ids.m_card, ids.m_ellipse}) == std::vector{ids.m_ellipse});
    REQUIRE(Clipboard::make_svg_code(document, {ids.m_card}).empty());
    auto clipboard = Clipboard();
    REQUIRE(!clipboard.copy(document, {ids.m_background}));
    REQUIRE(clipboard.copy(document, {ids.m_card, ids.m_ellipse}));
    auto editor = Editor(document);
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    REQUIRE(editor.get_selection().get_nodes().size() == 1);
  }

  TEST_CASE("paste") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_instance, ids.m_card}));
    auto command = clipboard.make_paste_command();
    REQUIRE(command->get_label() == "Paste");
    REQUIRE(editor.execute(std::move(command)));
    auto& copies = editor.get_selection().get_nodes();
    REQUIRE(copies.size() == 2);
    auto& card = document.get(copies[0]);
    auto& instance = document.get(copies[1]);
    REQUIRE(card.m_header.m_name == "Card");
    REQUIRE(card.m_parent == ids.m_artboard);
    REQUIRE(card.m_children.size() == 2);
    REQUIRE(card.m_children[0] != ids.m_background);
    REQUIRE(document.get(card.m_children[0]).m_header.m_name ==
      "Background");
    REQUIRE(get_world_transform(document, card.get_id()) ==
      get_world_transform(document, ids.m_card));
    REQUIRE(instance.get_group()->m_component_instance);
    REQUIRE(instance.m_children.size() == 1);
    REQUIRE(document.get(instance.m_children[0]).get_reference()->m_source ==
      ids.m_master_shape);
    auto& children = document.get_children(ids.m_artboard);
    REQUIRE(children[children.size() - 2] == card.get_id());
    REQUIRE(children.back() == instance.get_id());
    REQUIRE(editor.undo());
    REQUIRE(document.get_children(ids.m_artboard).size() == 3);
  }

  TEST_CASE("instance_content") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto transaction = Transaction(document);
    auto group =
      transaction.append(ids.m_instance, make_header("Group"), Group());
    transaction.append(
      group, make_header("Shape"), Reference(ids.m_master_shape));
    transaction.commit();
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {group}));
    auto paste = [&] (Document& target) {
      auto editor = Editor(target);
      REQUIRE(editor.execute(clipboard.make_paste_command()));
      auto& copy = target.get(editor.get_selection().get_nodes().front());
      REQUIRE(copy.m_header.m_name == "Group");
      REQUIRE(copy.m_children.size() == 1);
      return target.get(copy.m_children.front());
    };
    REQUIRE(paste(document).m_payload ==
      document.get(ids.m_master_shape).m_payload);
    auto other = Document();
    add_artboard(other, "Board", Rect(0, 0, 400, 400));
    auto shape = paste(other);
    REQUIRE(shape.m_payload == document.get(ids.m_master_shape).m_payload);
    REQUIRE(other.get_resources().m_components.empty());
  }

  TEST_CASE("instance_pasted_after_master_change") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_instance}));
    auto shape = NodeId();
    {
      auto transaction = Transaction(document);
      auto payload = document.get(ids.m_master_shape).m_payload;
      transaction.remove(ids.m_master_shape);
      shape = transaction.append(ids.m_master, make_header("Back"), payload);
      transaction.commit();
    }
    auto editor = Editor(document);
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    auto pasted = editor.get_selection().get_nodes().front();
    auto& children = document.get(pasted).m_children;
    REQUIRE(children.size() == 1);
    auto reference = document.get(children.front()).get_reference();
    REQUIRE(reference);
    REQUIRE(reference->m_source == shape);
    auto& role = *get_instance_role(document.get(pasted));
    REQUIRE(role.m_sync_map.at(children.front()) == shape);
  }

  TEST_CASE("instance_state_pasted_after_master_change") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto command = std::make_unique<AddStateCommand>(
      ids.m_component, "Hover", StateKind::HOVER);
    auto& added = *command;
    REQUIRE(editor.execute(std::move(command)));
    auto hover = added.get_state();
    auto hover_tree = document.get_resources().m_components.at(
      ids.m_component).m_states.front().m_tree;
    auto hover_shape = document.get(hover_tree).m_children.front();
    {
      auto transaction = Transaction(document);
      auto tree = transaction.insert_root(make_header("Hover"), Group());
      auto reference =
        transaction.append(tree, make_header(""), Reference(hover_shape));
      auto group = *document.get(ids.m_instance).get_group();
      auto state = ComponentState();
      state.m_id = hover;
      state.m_name = "Hover";
      state.m_tree = tree;
      state.m_sync_map.emplace(reference, hover_shape);
      group.m_component_instance->m_states.push_back(state);
      transaction.replace_payload(ids.m_instance, group);
      transaction.commit();
    }
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_instance}));
    auto back = NodeId();
    {
      auto transaction = Transaction(document);
      auto payload = document.get(hover_shape).m_payload;
      transaction.remove(hover_shape);
      back = transaction.append(hover_tree, make_header("Back"), payload);
      transaction.commit();
    }
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    auto pasted = editor.get_selection().get_nodes().front();
    REQUIRE(editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{pasted}, hover)));
    auto& children = document.get(pasted).m_children;
    REQUIRE(children.size() == 1);
    auto reference = document.get(children.front()).get_reference();
    REQUIRE(reference);
    REQUIRE(reference->m_source == back);
  }

  TEST_CASE("instance_state_owners_pasted") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto command = std::make_unique<AddStateCommand>(
      ids.m_component, "Hover", StateKind::HOVER);
    auto& added = *command;
    REQUIRE(editor.execute(std::move(command)));
    auto hover = added.get_state();
    auto hover_tree = document.get_resources().m_components.at(
      ids.m_component).m_states.front().m_tree;
    auto hover_shape = document.get(hover_tree).m_children.front();
    auto holder = NodeId();
    {
      auto transaction = Transaction(document);
      auto tree = transaction.insert_root(make_header("Hover"), Group());
      holder = transaction.append(tree, make_header("Holder"), Group());
      auto group = *document.get(ids.m_instance).get_group();
      auto state = ComponentState();
      state.m_id = hover;
      state.m_name = "Hover";
      state.m_tree = tree;
      state.m_sync_map.emplace(holder, hover_shape);
      state.m_overrides.m_removed.push_back(hover_shape);
      state.m_overrides.m_owners.emplace(hover_shape, holder);
      group.m_component_instance->m_states.push_back(state);
      transaction.replace_payload(ids.m_instance, group);
      transaction.commit();
    }
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_instance}));
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    auto pasted = editor.get_selection().get_nodes().front();
    auto& states = get_instance_role(document.get(pasted))->m_states;
    REQUIRE(states.size() == 1);
    auto& state = states.front();
    REQUIRE(state.m_tree != document.get(holder).m_parent);
    auto& owners = state.m_overrides.m_owners;
    REQUIRE(owners.size() == 1);
    auto owner = owners.at(hover_shape);
    REQUIRE(owner != holder);
    REQUIRE(document.find(owner));
    REQUIRE(document.get(owner).m_parent == state.m_tree);
  }

  TEST_CASE("paste_of_instance_layers_in_main") {
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      auto box = transaction.append(ids.m_master, make_header("Box"), Group());
      auto icon = transaction.append(box, make_header("Icon"), Group());
      transaction.append(icon, make_header("Dot"), make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto restored = editor.execute(
      std::make_unique<RestoreMainComponentCommand>(
        ids.m_component, make_translation(200, 200)));
    REQUIRE(restored);
    auto main =
      static_cast<const RestoreMainComponentCommand*>(restored)->get_main();
    auto box = document.get(main).m_children.back();
    REQUIRE(document.get(box).get_reference());
    REQUIRE(document.get(document.get(box).m_children.back()).get_reference());
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {box}));
    editor.get_selection().select(box);
    auto target = make_target(std::vector{box}, std::nullopt);
    target.m_container = main;
    REQUIRE(editor.execute(clipboard.make_paste_command(target)));
    auto pasted = editor.get_selection().get_nodes().front();
    auto nodes = std::vector{pasted};
    for(auto i = std::size_t(0); i != nodes.size(); ++i) {
      auto& node = document.get(nodes[i]);
      REQUIRE(!node.get_reference());
      nodes.insert(nodes.end(), node.m_children.begin(), node.m_children.end());
    }
    REQUIRE(nodes.size() == 3);
    auto masters = std::vector<NodeId>();
    for(auto& entry : get_instance_role(document.get(main))->m_sync_map) {
      masters.push_back(entry.second);
    }
    std::ranges::sort(masters);
    REQUIRE(std::ranges::adjacent_find(masters) == masters.end());
  }

  TEST_CASE("constraints_of_paste_into_main") {
    auto document = Document();
    auto board = add_artboard(document, "Board", Rect(0, 0, 400, 400));
    auto group = NodeId();
    auto mark = NodeId();
    auto loose = NodeId();
    {
      auto transaction = Transaction(document);
      group = transaction.append(board, make_header("Card"), Group());
      transaction.append(
        group, make_header("Bed"), make_rectangle_shape(200, 100));
      mark = transaction.append(group,
        make_placed_header("Mark", 10, 10), make_rectangle_shape(40, 30));
      loose = transaction.append(board,
        make_placed_header("Loose", 20, 200), make_rectangle_shape(40, 20));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto command = editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{group}));
    auto main = static_cast<const MakeComponentCommand&>(*command).get_main();
    {
      auto transaction = Transaction(document);
      for(auto& id : document.get(main).m_children) {
        auto header = document.get(id).m_header;
        header.m_constraints = Constraints();
        transaction.replace_header(header);
      }
      transaction.commit();
    }
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {loose}));
    auto target = make_target(std::vector{loose}, std::nullopt);
    target.m_container = main;
    REQUIRE(editor.execute(clipboard.make_paste_command(target)));
    auto pasted = editor.get_selection().get_nodes().front();
    REQUIRE(document.get(pasted).m_parent == main);
    REQUIRE(document.get(pasted).m_header.m_constraints.m_is_custom);
    auto pinned = Constraints();
    pinned.m_is_custom = true;
    pinned.m_left = true;
    pinned.m_top = true;
    pinned.m_width = true;
    pinned.m_height = true;
    REQUIRE(document.get(mark).m_header.m_constraints == pinned);
  }

  TEST_CASE("paste_into_stack_of_main") {
    auto document = Document();
    auto board = add_artboard(document, "Board", Rect(0, 0, 800, 600));
    auto make_placed = [] (std::string name, double x, double y) {
      auto header = make_header(std::move(name));
      header.m_transform = make_translation(x, y);
      return header;
    };
    auto list = NodeId();
    auto item = NodeId();
    {
      auto transaction = Transaction(document);
      auto master = transaction.insert_root(make_header("Dot"), Group());
      auto dot = transaction.append(
        master, make_header("Fill"), make_rectangle_shape(10, 10));
      auto component = Component();
      component.m_name = "Dot";
      component.m_master = master;
      auto inner = transaction.add_component(component);
      auto card = transaction.append(
        board, make_placed("Card", 20, 20), Group());
      list = transaction.append(card, make_header("List"), Group());
      transaction.append(list, make_header("A"), make_rectangle_shape(20, 20));
      item = transaction.append(
        list, make_placed("Item", 30, 0), Group());
      transaction.append(
        item, make_header("Box"), make_rectangle_shape(20, 20));
      auto instance = Group();
      instance.m_component_instance =
        ComponentInstance(inner, StateId(), Size(10, 10));
      auto nested = transaction.append(item, make_header("Dot"), instance);
      transaction.append(nested, make_header(""), Reference(dot));
      transaction.commit();
    }
    auto editor = Editor(document);
    REQUIRE(editor.execute(std::make_unique<SetStackCommand>(
      std::vector{item}, Orientation::HORIZONTAL, estimate_text_bounds)));
    REQUIRE(editor.execute(std::make_unique<SetStackCommand>(
      std::vector{list}, Orientation::HORIZONTAL, estimate_text_bounds)));
    REQUIRE(editor.execute(std::make_unique<MakeComponentCommand>(
      std::vector{document.get(list).m_parent})));
    auto main = editor.get_selection().get_nodes().front();
    auto outer = get_instance_role(document.get(main))->m_component;
    REQUIRE(editor.execute(std::make_unique<InsertInstanceCommand>(
      outer, board, make_translation(20, 200))));
    auto copy = editor.get_selection().get_nodes().front();
    {
      auto transaction = Transaction(document);
      auto first = document.get(list).m_children.back();
      auto header = document.get(first).m_header;
      header.m_transform = make_translation(0.001, 0);
      transaction.replace_header(header);
      transaction.commit();
    }
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {item}));
    editor.get_selection().select(item);
    auto target = make_target(std::vector{item}, std::nullopt);
    target.m_container = list;
    REQUIRE(editor.execute(clipboard.make_paste_command(target)));
    auto& items =
      document.get(document.get(copy).m_children.front()).m_children;
    REQUIRE(items.size() == 3);
    REQUIRE(get_transform(document, items.back()) == make_translation(0, 0));
  }

  TEST_CASE("pasted_gaps_in_copies") {
    auto document = Document();
    auto board = add_artboard(document, "Board", Rect(0, 0, 800, 600));
    auto add = [&] (auto& transaction, const NodeId& parent, std::string name,
        double x, Payload payload) {
      auto header = make_header(std::move(name));
      header.m_transform = make_translation(x, 0);
      return transaction.append(
        parent, std::move(header), std::move(payload));
    };
    auto card = NodeId();
    auto field = NodeId();
    auto content = NodeId();
    auto pointer = NodeId();
    auto value = NodeId();
    {
      auto transaction = Transaction(document);
      card = add(transaction, board, "Card", 20, Group());
      field = add(transaction, card, "Field", 0, Group());
      add(transaction, field, "Frame", 0, make_rectangle_shape(60, 30));
      content = add(transaction, field, "Content", 5, Group());
      pointer =
        add(transaction, content, "Pointer", 21, make_rectangle_shape(5, 20));
      value =
        add(transaction, content, "Value", 0, make_rectangle_shape(20, 20));
      transaction.commit();
    }
    auto editor = Editor(document);
    REQUIRE(editor.execute(std::make_unique<SetStackCommand>(
      std::vector{content}, Orientation::HORIZONTAL, estimate_text_bounds)));
    REQUIRE(editor.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{pointer}, false)));
    REQUIRE(editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{card})));
    auto main = editor.get_selection().get_primary();
    auto component = get_instance_role(document.get(main))->m_component;
    REQUIRE(editor.execute(std::make_unique<AddStateCommand>(
      component, "Hover", StateKind::HOVER)));
    REQUIRE(editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{main}, component)));
    field = document.get_children(main).front();
    value = document.get_children(document.get_children(field).back()).back();
    REQUIRE(editor.execute(std::make_unique<InsertInstanceCommand>(
      component, board, make_translation(20, 200))));
    auto copy = editor.get_selection().get_primary();
    REQUIRE(get_item_margin(document, value) == 1);
    auto get_margin = [&] (const NodeId& instance) {
      auto id = document.get_children(instance).back();
      id = document.get_children(id).back();
      return get_item_margin(document, document.get_children(id).back());
    };
    auto require_gap = [&] (std::unique_ptr<Command> command) {
      auto before = take_snapshot(document);
      REQUIRE(editor.execute(std::move(command)));
      auto after = take_snapshot(document);
      REQUIRE(document.get_children(main).size() == 2);
      REQUIRE(document.get_children(copy).size() == 2);
      REQUIRE(get_margin(main) == 1);
      REQUIRE(get_margin(copy) == 1);
      auto& states =
        document.get_resources().m_components.at(component).m_states;
      REQUIRE(states.size() == 1);
      REQUIRE(document.get_children(states.front().m_tree).size() == 2);
      REQUIRE(get_margin(states.front().m_tree) == 1);
      REQUIRE(editor.undo());
      REQUIRE(take_snapshot(document) == before);
      REQUIRE(editor.redo());
      REQUIRE(take_snapshot(document) == after);
      REQUIRE(editor.undo());
    };
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {field}));
    auto target = make_target(std::vector{field}, std::nullopt);
    target.m_container = main;
    require_gap(clipboard.make_paste_command(target));
    require_gap(std::make_unique<DuplicateCommand>(std::vector{field}));
  }

  TEST_CASE("paste_with_source_selected") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_instance}));
    auto editor = Editor(document);
    editor.get_selection().select(ids.m_instance);
    REQUIRE(editor.execute(clipboard.make_paste_command(
      make_target({ids.m_instance}, std::nullopt))));
    auto require_source = [&] {
      auto& instance = document.get(ids.m_instance);
      REQUIRE(instance.m_children == std::vector{ids.m_reference});
      auto reference = document.get(ids.m_reference).get_reference();
      REQUIRE(reference);
      REQUIRE(reference->m_source == ids.m_master_shape);
      REQUIRE(get_instance_role(instance)->m_overrides == Overrides());
    };
    require_source();
    REQUIRE(editor.undo());
    require_source();
  }

  TEST_CASE("paste_into_instance_group") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto group = NodeId();
    {
      auto transaction = Transaction(document);
      auto box = transaction.append(ids.m_master, make_header("Box"), Group());
      transaction.append(box, make_header("Dot"), make_rectangle_shape(4, 4));
      group = transaction.append(ids.m_instance, make_header(""),
        Reference(box));
      transaction.commit();
    }
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_ellipse}));
    auto editor = Editor(document);
    auto target = make_target(std::vector<NodeId>(), std::nullopt);
    target.m_container = group;
    REQUIRE(editor.execute(clipboard.make_paste_command(target)));
    auto pasted = editor.get_selection().get_nodes().front();
    REQUIRE(document.get(pasted).m_parent == group);
    REQUIRE(document.get(group).m_children.size() == 2);
    REQUIRE(document.get(ids.m_reference).get_reference());
  }

  TEST_CASE("paste_into_instance_group_with_children") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto group = NodeId();
    auto dot = NodeId();
    {
      auto transaction = Transaction(document);
      auto box = transaction.append(ids.m_master, make_header("Box"), Group());
      auto source = transaction.append(
        box, make_header("Dot"), make_rectangle_shape(4, 4));
      auto reference = Reference(box);
      reference.m_has_children = true;
      group = transaction.append(ids.m_instance, make_header(""), reference);
      dot = transaction.append(group, make_header(""), Reference(source));
      transaction.commit();
    }
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {dot}));
    auto target = make_target(std::vector{dot}, std::nullopt);
    target.m_container = group;
    auto command = clipboard.make_paste_command(target);
    auto transaction = Transaction(document);
    command->apply(document, transaction);
    auto pasted = command->get_selection()->front();
    REQUIRE(document.get(pasted).m_parent == group);
    REQUIRE(document.get(group).get_reference());
    REQUIRE(document.get(dot).get_reference());
    REQUIRE(command->get_kept_interiors().empty());
    transaction.commit();
  }

  TEST_CASE("foreign_instance_content") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto transaction = Transaction(document);
    auto group =
      transaction.append(ids.m_instance, make_header("Group"), Group());
    transaction.append(
      group, make_header("Shape"), Reference(ids.m_master_shape));
    transaction.commit();
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {group}));
    auto data = clipboard.make_mime_data();
    auto xd = std::make_unique<QMimeData>();
    for(auto& format : data->formats()) {
      if(format.contains("com.adobe.xd")) {
        xd->setData(format, make_foreign(data->data(format)));
      }
    }
    auto foreign = Clipboard();
    REQUIRE(foreign.load(*xd));
    auto other = Document();
    add_artboard(other, "Board", Rect(0, 0, 400, 400));
    auto editor = Editor(other);
    REQUIRE(editor.execute(foreign.make_paste_command()));
    auto& copy = other.get(editor.get_selection().get_nodes().front());
    REQUIRE(copy.m_children.size() == 1);
    REQUIRE(other.get(copy.m_children.front()).get_shape());
  }

  TEST_CASE("instance_images") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto image = ImageResource();
    image.m_id = generate_node_id();
    image.m_media_type = "image/png";
    image.m_data = Shared(std::vector<std::byte>({std::byte(1)}));
    auto transaction = Transaction(document);
    transaction.add_image(image);
    auto shape = *document.get(ids.m_master_shape).get_shape();
    auto fill = ImageFill();
    fill.m_image = image.m_id;
    fill.m_size = Size(8, 8);
    shape.m_style.m_fill = fill;
    transaction.replace_payload(ids.m_master_shape, Box<Shape>(shape));
    auto group =
      transaction.append(ids.m_instance, make_header("Group"), Group());
    transaction.append(
      group, make_header("Shape"), Reference(ids.m_master_shape));
    transaction.commit();
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {group}));
    auto other = Document();
    add_artboard(other, "Board", Rect(0, 0, 400, 400));
    auto editor = Editor(other);
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    REQUIRE(other.get_resources().m_images.contains(image.m_id));
  }

  TEST_CASE("instance_layer") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_reference}));
    REQUIRE(document.get(ids.m_reference).get_reference());
    auto fill = document.get(ids.m_master_shape);
    auto other = Document();
    add_artboard(other, "Board", Rect(0, 0, 400, 400));
    for(auto target : {&document, &other}) {
      auto editor = Editor(*target);
      REQUIRE(editor.execute(clipboard.make_paste_command()));
      auto& copy = target->get(editor.get_selection().get_nodes().front());
      REQUIRE(target->get(copy.m_parent).get_artboard());
      REQUIRE(copy.m_header.m_name == "Fill");
      REQUIRE(copy.m_payload == fill.m_payload);
      REQUIRE(editor.undo());
    }
    auto header = fill.m_header;
    header.m_is_locked = true;
    auto transaction = Transaction(document);
    transaction.replace_header(header);
    transaction.commit();
    REQUIRE(!Clipboard::is_copyable(document, {ids.m_reference}));
  }

  TEST_CASE("nested_instance") {
    auto document = Document();
    auto board = add_artboard(document, "Board", Rect(0, 0, 400, 400));
    auto shape = NodeId();
    {
      auto transaction = Transaction(document);
      shape = transaction.append(
        board, make_header("Shape"), make_rectangle_shape(40, 20));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto make = [&] (std::vector<NodeId> nodes) {
      auto command = std::make_unique<MakeComponentCommand>(std::move(nodes));
      REQUIRE(editor.execute(std::move(command)));
      return editor.get_selection().get_nodes().front();
    };
    auto get_component = [&] (const NodeId& id) {
      return document.get(id).get_group()->m_component_instance->m_component;
    };
    auto inner = get_component(make({shape}));
    REQUIRE(editor.execute(std::make_unique<InsertInstanceCommand>(
      inner, board, make_translation(0, 100))));
    auto nested = editor.get_selection().get_nodes().front();
    auto outer = get_component(make({nested}));
    REQUIRE(editor.execute(std::make_unique<InsertInstanceCommand>(
      outer, board, make_translation(200, 100))));
    auto instance = editor.get_selection().get_nodes().front();
    auto copied = document.get(instance).m_children.front();
    {
      auto transaction = Transaction(document);
      materialize_reference(document, transaction, copied);
      transaction.commit();
    }
    REQUIRE(get_component(copied) == inner);
    auto mirrored = document.get(copied).m_children.front();
    REQUIRE(document.get(mirrored).get_reference());
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {copied}));
    auto other = Document();
    add_artboard(other, "Board", Rect(0, 0, 400, 400));
    auto target = Editor(other);
    REQUIRE(target.execute(clipboard.make_paste_command()));
    auto& copy = other.get(target.get_selection().get_nodes().front());
    REQUIRE(copy.get_group()->m_component_instance);
    REQUIRE(copy.get_group()->m_component_instance->m_component == inner);
    REQUIRE(other.get_resources().m_components.size() == 1);
    other.get_nodes().for_each([&] (const auto& node) {
      if(auto reference = node.get_reference()) {
        REQUIRE(other.find(reference->m_source));
      }
    });
  }

  TEST_CASE("layers_added_to_instance_nested_in_main") {
    auto document = Document();
    auto editor = Editor(document);
    auto main = add_main_with_changed_instance(editor);
    auto nested = document.get(main).m_children.front();
    auto overrides = get_role(document, nested).m_overrides;
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {main}));
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    auto copy = document.get(
      editor.get_selection().get_nodes().front()).m_children.front();
    REQUIRE(document.get(copy).m_children.size() == 3);
    REQUIRE(get_role(document, copy).m_overrides.m_added.empty());
    REQUIRE(get_role(document, copy).m_overrides.m_reordered.empty());
    REQUIRE(get_role(document, nested).m_overrides == overrides);
    REQUIRE(clipboard.copy(document, {nested}));
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    auto alone = editor.get_selection().get_nodes().front();
    REQUIRE(get_role(document, alone).m_overrides.m_added.size() == 1);
    REQUIRE(get_role(document, alone).m_overrides.m_reordered.size() ==
      overrides.m_reordered.size());
  }

  TEST_CASE("cut_main_with_changed_nested_instance") {
    auto document = Document();
    auto editor = Editor(document);
    auto main = add_main_with_changed_instance(editor);
    auto nested = document.get(main).m_children.front();
    auto overrides = get_role(document, nested).m_overrides;
    auto component = get_role(document, main).m_component;
    auto master = document.get(document.get_resources().m_components.at(
      component).m_master).m_children.front();
    auto master_overrides = get_role(document, master).m_overrides;
    REQUIRE(master_overrides.m_added.size() == 1);
    REQUIRE(master_overrides.m_reordered.size() ==
      overrides.m_reordered.size());
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {main}));
    REQUIRE(editor.execute(
      std::make_unique<DeleteCommand>(std::vector{main})));
    REQUIRE(!document.find(main));
    for(auto i = 0; i != 2; ++i) {
      REQUIRE(editor.execute(clipboard.make_paste_command()));
      auto pasted = editor.get_selection().get_nodes().front();
      auto is_main = i == 0;
      REQUIRE(get_role(document, pasted).m_is_main == is_main);
      auto copy = document.get(pasted).m_children.front();
      REQUIRE(document.get(copy).m_children.size() == 3);
      REQUIRE(
        get_role(document, copy).m_overrides.m_added.empty() != is_main);
      REQUIRE(
        get_role(document, copy).m_overrides.m_reordered.empty() != is_main);
      REQUIRE(get_role(document, master).m_overrides == master_overrides);
    }
    REQUIRE(editor.execute(std::make_unique<DeleteCommand>(
      std::vector{find_main_component(document, component)})));
    auto command = editor.execute(
      std::make_unique<RestoreMainComponentCommand>(
        component, make_translation(200, 200)));
    REQUIRE(command);
    auto restored =
      static_cast<const RestoreMainComponentCommand*>(command)->get_main();
    REQUIRE(get_widths(document, document.get(restored).m_children.front()) ==
      get_widths(document, master));
    REQUIRE(get_role(document, master).m_overrides == master_overrides);
    for(auto i = 0; i != 5; ++i) {
      REQUIRE(editor.undo());
    }
    REQUIRE(get_role(document, main).m_is_main);
    REQUIRE(get_role(document, nested).m_overrides == overrides);
    REQUIRE(get_role(document, master).m_overrides == master_overrides);
  }

  TEST_CASE("other_document_main_with_changed_nested_instance") {
    auto document = Document();
    auto editor = Editor(document);
    auto main = add_main_with_changed_instance(editor);
    auto component = get_role(document, main).m_component;
    auto board = document.get(main).m_parent;
    auto widths = get_widths(document, document.get(main).m_children.front());
    auto require_pasted = [&] (const NodeId& id) {
      auto clipboard = Clipboard();
      REQUIRE(clipboard.copy(document, {id}));
      auto other = Document();
      auto other_editor = Editor(other);
      auto paste = [&] {
        REQUIRE(other_editor.execute(clipboard.make_paste_command()));
        auto pasted = other_editor.get_selection().get_nodes().front();
        while(!get_instance_role(other.get(pasted))) {
          pasted = other.get(pasted).m_children.back();
        }
        return pasted;
      };
      auto main = paste();
      REQUIRE(get_role(other, main).m_is_main);
      auto nested = other.get(main).m_children.front();
      REQUIRE(get_role(other, nested).m_overrides.m_added.size() == 1);
      REQUIRE(get_widths(other, nested) == widths);
      auto pasted = paste();
      REQUIRE(!get_role(other, pasted).m_is_main);
      REQUIRE(get_role(other, pasted).m_component == component);
      auto copy = other.get(pasted).m_children.front();
      REQUIRE(other.get(copy).m_children.size() == 3);
      REQUIRE(get_role(other, copy).m_overrides.m_added.empty());
      REQUIRE(get_role(other, copy).m_overrides.m_reordered.empty());
      auto master = other.get(other.get_resources().m_components.at(
        component).m_master).m_children.front();
      auto overrides = get_role(other, master).m_overrides;
      REQUIRE(overrides.m_added.size() == 1);
      REQUIRE(!overrides.m_reordered.empty());
      REQUIRE(get_widths(other, copy) == widths);
      REQUIRE(get_widths(other, master) == widths);
      REQUIRE(other_editor.execute(
        std::make_unique<DeleteCommand>(std::vector{main})));
      auto command = other_editor.execute(
        std::make_unique<RestoreMainComponentCommand>(
          component, make_translation(200, 200)));
      REQUIRE(command);
      auto restored =
        static_cast<const RestoreMainComponentCommand*>(command)->get_main();
      REQUIRE(get_widths(
        other, other.get(restored).m_children.front()) == widths);
      REQUIRE(get_role(other, master).m_overrides == overrides);
    };
    require_pasted(main);
    REQUIRE(editor.execute(
      std::make_unique<GroupCommand>(std::vector{main})));
    require_pasted(document.get(main).m_parent);
    require_pasted(board);
  }

  TEST_CASE("nested_instance_sources") {
    auto document = Document();
    auto board = add_artboard(document, "Board", Rect(0, 0, 400, 400));
    auto shape = NodeId();
    {
      auto transaction = Transaction(document);
      shape = transaction.append(
        board, make_header("Shape"), make_rectangle_shape(40, 20));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto make = [&] (std::vector<NodeId> nodes) {
      REQUIRE(editor.execute(
        std::make_unique<MakeComponentCommand>(std::move(nodes))));
      return editor.get_selection().get_nodes().front();
    };
    auto get_component = [&] (const NodeId& id) {
      return document.get(id).get_group()->m_component_instance->m_component;
    };
    auto inner = get_component(make({shape}));
    REQUIRE(editor.execute(std::make_unique<InsertInstanceCommand>(
      inner, board, make_translation(0, 100))));
    auto nested = editor.get_selection().get_nodes().front();
    auto outer = get_component(make({nested}));
    REQUIRE(editor.execute(std::make_unique<InsertInstanceCommand>(
      outer, board, make_translation(200, 100))));
    auto instance = editor.get_selection().get_nodes().front();
    auto copied = document.get(instance).m_children.front();
    auto layer = NodeId();
    {
      auto transaction = Transaction(document);
      auto master = document.get_resources().m_components.at(outer).m_master;
      auto source = document.get(master).m_children.front();
      auto source_layer = document.get(source).m_children.front();
      materialize_reference(document, transaction, source_layer);
      auto header = document.get(source_layer).m_header;
      header.m_opacity = 0.25;
      transaction.replace_header(header);
      auto role = *document.get(source).get_group();
      role.m_component_instance->m_overrides.m_properties.emplace(
        source_layer, std::vector<std::string>({"opacity"}));
      transaction.replace_payload(source, role);
      layer = document.get(copied).m_children.front();
      materialize_reference(document, transaction, layer);
      role = *document.get(copied).get_group();
      role.m_component_instance->m_sync_map =
        std::map<NodeId, NodeId>({{layer, source_layer}});
      role.m_component_instance->m_overrides = Overrides();
      transaction.replace_payload(copied, role);
      transaction.commit();
    }
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {copied}));
    auto other = Document();
    add_artboard(other, "Board", Rect(0, 0, 400, 400));
    auto target = Editor(other);
    REQUIRE(target.execute(clipboard.make_paste_command()));
    auto copy = target.get_selection().get_nodes().front();
    auto pasted = other.get(copy).m_children.front();
    REQUIRE(other.get(pasted).m_header.m_opacity == 0.25);
    auto master = other.get_resources().m_components.at(inner).m_master;
    auto source = other.get(master).m_children.front();
    target.execute(
      std::make_unique<SetOpacityCommand>(std::vector{source}, 0.5));
    REQUIRE(other.get(pasted).m_header.m_opacity == 0.25);
    target.execute(std::make_unique<SetBlendModeCommand>(
      std::vector{source}, BlendMode::MULTIPLY));
    REQUIRE(other.get(pasted).m_header.m_blend_mode == BlendMode::MULTIPLY);
  }

  TEST_CASE("paste_without_container") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_background}));
    auto world = get_world_transform(document, ids.m_background);
    {
      auto transaction = Transaction(document);
      transaction.remove(ids.m_card);
      transaction.commit();
    }
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    auto copy = editor.get_selection().get_primary();
    REQUIRE(document.get(copy).m_parent == ids.m_artboard);
    REQUIRE(get_world_transform(document, copy) == world);
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    REQUIRE(editor.get_selection().get_primary() != copy);
    REQUIRE(document.get_children(ids.m_artboard).size() == 4);
  }

  TEST_CASE("pasted_instance_names") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto& component =
      document.get_resources().m_components.at(ids.m_component);
    auto base = component.m_name + " \xE2\x80\x93 ";
    auto rename = [&] (const NodeId& id, int number) {
      auto transaction = Transaction(document);
      auto header = document.get(id).m_header;
      header.m_name = base + std::to_string(number);
      header.m_has_custom_name = false;
      transaction.replace_header(std::move(header));
      transaction.commit();
    };
    rename(ids.m_instance, 3);
    auto higher = static_cast<const DuplicateCommand&>(*editor.execute(
      std::make_unique<DuplicateCommand>(std::vector{ids.m_instance}))).
        get_copies().front();
    rename(higher, 9);
    auto clipboard = Clipboard();
    auto instances = std::vector{ids.m_instance, higher};
    REQUIRE(clipboard.copy(document, instances));
    REQUIRE(editor.execute(std::make_unique<DeleteCommand>(instances)));
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    auto pasted = editor.get_selection().get_nodes();
    REQUIRE(pasted.size() == 2);
    REQUIRE(document.get(pasted[0]).m_header.m_name == base + "4");
    REQUIRE(document.get(pasted[1]).m_header.m_name == base + "10");
  }

  TEST_CASE("kept_interior") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto badge = add_badge(document, ids.m_artboard);
    auto stored = get_union(document, badge);
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {badge}));
    auto paste = editor.execute(clipboard.make_paste_command());
    REQUIRE(paste);
    REQUIRE(paste->get_kept_interiors() ==
      editor.get_selection().get_nodes());
    auto copy = editor.get_selection().get_primary();
    REQUIRE(get_union(document, copy) == stored);
    REQUIRE(editor.execute(std::make_unique<TranslateCommand>(
      std::vector{copy}, Point(0, 1))));
    REQUIRE(editor.execute(std::make_unique<TranslateCommand>(
      std::vector{ids.m_ellipse}, Point(1, 0))));
    REQUIRE(get_union(document, copy) == stored);
    for(auto i = 0; i != 3; ++i) {
      REQUIRE(editor.undo());
    }
    for(auto i = 0; i != 3; ++i) {
      REQUIRE(editor.redo());
    }
    REQUIRE(get_union(document, copy) == stored);
    auto other = Document();
    add_artboard(other, "Board", Rect(0, 0, 400, 400));
    auto target = Editor(other);
    auto foreign = target.execute(clipboard.make_paste_command());
    REQUIRE(foreign);
    REQUIRE(foreign->get_kept_interiors().empty());
    REQUIRE(
      get_union(other, target.get_selection().get_primary()) != stored);
  }

  TEST_CASE("kept_interior_from_another_document") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto badge = add_badge(document, ids.m_artboard);
    auto stored = get_union(document, badge);
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    auto source = XdClipboardSource("A", "C:\\Designs\\A.xd");
    REQUIRE(clipboard.copy(document, {badge}, {}, {}, source));
    auto other = Document();
    add_artboard(other, "Board", Rect(0, 0, 400, 400));
    auto other_editor = Editor(other);
    auto target = PasteTarget();
    target.m_document = "B";
    auto paste = other_editor.execute(clipboard.make_paste_command(target));
    REQUIRE(paste);
    auto copy = other_editor.get_selection().get_primary();
    REQUIRE(paste->get_kept_interiors() == std::vector{copy});
    REQUIRE(get_union(other, copy) == stored);
    REQUIRE(other_editor.undo());
    REQUIRE(!other.find(copy));
    REQUIRE(other_editor.redo());
    REQUIRE(get_union(other, copy) == stored);
    REQUIRE(editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{badge})));
    REQUIRE(editor.execute(std::make_unique<DuplicateCommand>(
      editor.get_selection().get_nodes())));
    auto instance = editor.get_selection().get_primary();
    stored = get_union(document, document.get_resources().m_components.at(
      document.get(instance).get_group()->m_component_instance->m_component).
        m_master);
    REQUIRE(clipboard.copy(document, {instance}, {}, {}, source));
    paste = other_editor.execute(clipboard.make_paste_command(target));
    REQUIRE(paste);
    copy = other_editor.get_selection().get_primary();
    auto component =
      other.get(copy).get_group()->m_component_instance->m_component;
    auto main = other.get_resources().m_components.at(component).m_master;
    auto kept = paste->get_kept_interiors();
    REQUIRE(std::ranges::contains(kept, copy));
    REQUIRE(std::ranges::contains(kept, main));
    REQUIRE(get_union(other, main) == stored);
  }

  TEST_CASE("kept_resized_instance_from_another_document") {
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      auto component = document.get_resources().m_components.at(
        ids.m_component);
      component.m_size = Size(80, 30);
      transaction.replace_component(component);
      auto instance = *document.get(ids.m_instance).get_group();
      instance.m_component_instance->m_size = Size(160, 30);
      transaction.replace_payload(ids.m_instance, instance);
      transaction.commit();
    }
    auto widths = get_widths(document, ids.m_instance);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_instance}, {}, {},
      XdClipboardSource("A", "C:\\Designs\\A.xd")));
    auto other = Document();
    add_artboard(other, "Board", Rect(0, 0, 400, 400));
    auto editor = Editor(other);
    auto target = PasteTarget();
    target.m_document = "B";
    REQUIRE(editor.execute(clipboard.make_paste_command(target)));
    auto copy = editor.get_selection().get_primary();
    REQUIRE(get_role(other, copy).m_size == Size(160, 30));
    REQUIRE(get_widths(other, copy) == widths);
    auto pasted = take_snapshot(other);
    REQUIRE(editor.undo());
    REQUIRE(!other.find(copy));
    REQUIRE(editor.redo());
    REQUIRE(take_snapshot(other) == pasted);
  }

  TEST_CASE("resized_mask_of_instance") {
    auto document = Document();
    auto board = add_artboard(document, "Board", Rect(0, 0, 400, 400));
    auto card = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(board, make_header("Card"), Group());
      auto shape = MaskShape(Matrix(), RectangleShape(Rect(0, 0, 20, 20)));
      shape.m_id = generate_node_id();
      auto group = Group();
      group.m_mask = Mask(std::vector{shape});
      auto clip = transaction.append(card, make_header("Clip"), group);
      transaction.append(
        clip, make_header("Icon"), make_rectangle_shape(30, 30));
      transaction.commit();
    }
    auto editor = Editor(document);
    REQUIRE(editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{card})));
    auto main = editor.get_selection().get_primary();
    REQUIRE(editor.execute(std::make_unique<InsertInstanceCommand>(
      get_role(document, main).m_component, board, make_translation(0, 100))));
    auto instance = editor.get_selection().get_primary();
    auto resize = [&] (const NodeId& id, const Rect& bounds) {
      auto clip = document.get(id).m_children.front();
      REQUIRE(editor.execute(make_instance_edit(document, {clip},
        make_bounds_command(document, clip, bounds, estimate_text_bounds))));
    };
    resize(instance, Rect(0, 100, 40, 40));
    auto get_mask = [] (const Document& document, const NodeId& id) {
      return find_rendered_node(document, document.get(id).m_children.front())->
        get_group()->m_mask->m_shapes.front();
    };
    auto get_names = [&] (const Document& document, const NodeId& id) {
      auto& properties = get_role(document, id).m_overrides.m_properties;
      auto names = properties.find(get_mask(document, id).m_id);
      return names == properties.end() ? std::vector<std::string>() :
        names->second;
    };
    auto mask = get_mask(document, instance);
    auto names = std::vector<std::string>{"height", "width"};
    {
      auto payload = *document.get(instance).get_group();
      auto& properties = payload.m_component_instance->m_overrides.m_properties;
      properties.insert_or_assign(mask.m_id, names);
      auto transaction = Transaction(document);
      transaction.replace_payload(instance, payload);
      transaction.commit();
    }
    auto require_kept = [&] (const Document& document, const NodeId& id) {
      auto copy = get_mask(document, id);
      REQUIRE(copy.m_transform == mask.m_transform);
      REQUIRE(copy.m_geometry == mask.m_geometry);
      REQUIRE(get_names(document, id) == names);
      auto& role = get_role(document, id);
      auto& master =
        document.get_resources().m_components.at(role.m_component).m_master;
      auto source = role.m_sync_map.find(copy.m_id);
      REQUIRE(source != role.m_sync_map.end());
      REQUIRE(source->second == get_mask(document, master).m_id);
    };
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {instance}, {}, {},
      XdClipboardSource("A", "C:\\Designs\\A.xd")));
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    auto copy = editor.get_selection().get_primary();
    REQUIRE(get_mask(document, copy).m_id != mask.m_id);
    require_kept(document, copy);
    REQUIRE(editor.execute(
      std::make_unique<DuplicateCommand>(std::vector{instance})));
    auto duplicate = editor.get_selection().get_primary();
    REQUIRE(get_mask(document, duplicate).m_id != mask.m_id);
    require_kept(document, duplicate);
    resize(main, Rect(0, 0, 10, 10));
    require_kept(document, instance);
    require_kept(document, copy);
    require_kept(document, duplicate);
    auto other = Document();
    add_artboard(other, "Board", Rect(0, 0, 400, 400));
    auto other_editor = Editor(other);
    auto target = PasteTarget();
    target.m_document = "B";
    REQUIRE(other_editor.execute(clipboard.make_paste_command(target)));
    copy = other_editor.get_selection().get_primary();
    require_kept(other, copy);
    auto pasted = take_snapshot(other);
    REQUIRE(other_editor.undo());
    REQUIRE(other_editor.redo());
    REQUIRE(take_snapshot(other) == pasted);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(other)), reopened);
    require_kept(reopened, copy);
  }

  TEST_CASE("layer_changed_by_outer_component") {
    auto document = Document();
    auto board = add_artboard(document, "Board", Rect(0, 0, 1000, 1000));
    auto button = NodeId();
    {
      auto transaction = Transaction(document);
      button = transaction.append(board, make_header("Button"), Group());
      transaction.append(
        button, make_header("Plate"), make_rectangle_shape(80, 30));
      transaction.append(
        button, make_header("Icon"), make_rectangle_shape(10, 10));
      transaction.append(button, make_header("Label"), make_text(u"Label"));
      transaction.append(
        button, make_header("Dot"), make_rectangle_shape(6, 6));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto make_main = [&] (const NodeId& id) {
      REQUIRE(editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{id})));
      return editor.get_selection().get_primary();
    };
    auto insert = [&] (const NodeId& main, double y) {
      REQUIRE(editor.execute(std::make_unique<InsertInstanceCommand>(
        get_role(document, main).m_component, board, make_translation(0, y))));
      return editor.get_selection().get_primary();
    };
    auto wrap = [&] (const NodeId& id) {
      REQUIRE(editor.execute(
        std::make_unique<GroupCommand>(std::vector{id})));
      return make_main(editor.get_selection().get_primary());
    };
    auto edit = [&] (const NodeId& id, std::unique_ptr<Command> command) {
      REQUIRE(editor.execute(
        make_instance_edit(document, {id}, std::move(command))));
    };
    auto get_layer = [] (const Document& document, const NodeId& id,
        const std::vector<std::size_t>& path) {
      auto layer = id;
      for(auto index : path) {
        layer = document.get(layer).m_children.at(index);
      }
      return layer;
    };
    button = make_main(button);
    auto card = wrap(insert(button, 100));
    edit(get_layer(document, card, {0, 0}), make_bounds_command(document,
      get_layer(document, card, {0, 0}), Rect(0, 100, 120, 40),
      estimate_text_bounds));
    edit(get_layer(document, card, {0, 1}),
      std::make_unique<SetVisibilityCommand>(
        std::vector{get_layer(document, card, {0, 1})}, false));
    edit(get_layer(document, card, {0, 2}), std::make_unique<EditTextCommand>(
      get_layer(document, card, {0, 2}), make_text(u"Buy")));
    auto page = wrap(insert(card, 200));
    edit(get_layer(document, page, {0, 0, 0}),
      std::make_unique<SetFillCommand>(
        std::vector{get_layer(document, page, {0, 0, 0})},
        SolidFill(Color(1, 2, 3))));
    auto card_copy = insert(card, 300);
    auto page_copy = insert(page, 400);
    using Look = std::vector<std::tuple<std::string, bool, Matrix,
      std::optional<Rect>, std::u16string, std::optional<Fill>>>;
    auto get_look = [] (const Document& document, const NodeId& root) {
      auto look = Look();
      auto add = [&] (const NodeId& id, const auto& add) -> void {
        auto& layer = *find_rendered_node(document, id);
        auto text = layer.get_text();
        auto shape = layer.get_shape();
        look.emplace_back(id == root ? std::string() : layer.m_header.m_name,
          layer.m_header.m_is_visible,
          id == root ? Matrix() : get_transform(document, id),
          text ? std::nullopt : get_local_bounds(document, id),
          text ? *text->m_content : std::u16string(),
          shape ? std::optional(shape->m_style.m_fill) : std::nullopt);
        for(auto& child : document.get(id).m_children) {
          add(child, add);
        }
      };
      add(root, add);
      return look;
    };
    auto require_own = [&] (const Document& document, const NodeId& id) {
      auto& role = get_role(document, id);
      auto& layers = document.get(id).m_children;
      auto& properties = role.m_overrides.m_properties;
      auto& component =
        document.get_resources().m_components.at(role.m_component);
      auto& sources = document.get(component.m_master).m_children;
      REQUIRE(layers.size() == 4);
      for(auto i = std::size_t(0); i != layers.size(); ++i) {
        auto source = role.m_sync_map.find(layers[i]);
        REQUIRE(source != role.m_sync_map.end());
        REQUIRE(source->second == sources[i]);
        REQUIRE(properties.contains(layers[i]) == (i != 3));
      }
    };
    auto source = XdClipboardSource("A", "C:\\Designs\\A.xd");
    for(auto& nested : {get_layer(document, card_copy, {0}),
        get_layer(document, page_copy, {0, 0})}) {
      auto look = get_look(document, nested);
      REQUIRE(std::get<4>(look.at(3)) == u"Buy");
      REQUIRE(!std::get<1>(look.at(2)));
      auto original = take_snapshot(document);
      for(auto is_cut : {false, true}) {
        auto clipboard = Clipboard();
        REQUIRE(clipboard.copy(document, {nested}, estimate_text_bounds, {},
          source));
        if(is_cut) {
          edit(nested, std::make_unique<DeleteCommand>(std::vector{nested}));
        }
        auto inside = PasteTarget();
        inside.m_container = document.get(card_copy).get_id();
        for(auto i = 0; i != (is_cut ? 2 : 3); ++i) {
          REQUIRE(editor.execute(i == 2 ?
            make_instance_edit(document, {nested},
              std::make_unique<DuplicateCommand>(std::vector{nested})) :
            clipboard.make_paste_command(i == 0 ? PasteTarget() : inside)));
          auto copy = editor.get_selection().get_primary();
          REQUIRE(get_look(document, copy) == look);
          require_own(document, copy);
          auto reopened = Document();
          import_xd(XdPackage(write_xd(document)), reopened);
          REQUIRE(get_look(reopened, copy) == look);
          require_own(reopened, copy);
          auto pasted = take_snapshot(document);
          REQUIRE(editor.undo());
          REQUIRE(editor.redo());
          REQUIRE(take_snapshot(document) == pasted);
          for(auto& layer : document.get(button).m_children) {
            edit(layer, std::make_unique<SetFillCommand>(
              std::vector{layer}, SolidFill(Color(4, 5, 6))));
          }
          auto changed = get_look(document, copy);
          REQUIRE(std::get<5>(changed.at(4)) ==
            Fill(SolidFill(Color(4, 5, 6))));
          std::get<5>(changed.at(4)) = std::get<5>(look.at(4));
          std::get<5>(changed.at(2)) = std::get<5>(look.at(2));
          if(std::get<5>(look.at(1)) != Fill(SolidFill(Color(1, 2, 3)))) {
            std::get<5>(changed.at(1)) = std::get<5>(look.at(1));
          }
          REQUIRE(changed == look);
          for(auto i = std::size_t(0); i != 5; ++i) {
            REQUIRE(editor.undo());
          }
        }
        auto other = Document();
        add_artboard(other, "Board", Rect(0, 0, 400, 400));
        auto other_editor = Editor(other);
        auto target = PasteTarget();
        target.m_document = "B";
        REQUIRE(
          other_editor.execute(clipboard.make_paste_command(target)));
        auto copy = other_editor.get_selection().get_primary();
        REQUIRE(get_look(other, copy) == look);
        require_own(other, copy);
        auto reopened = Document();
        import_xd(XdPackage(write_xd(other)), reopened);
        REQUIRE(get_look(reopened, copy) == look);
        require_own(reopened, copy);
        if(is_cut) {
          REQUIRE(editor.undo());
        }
        REQUIRE(take_snapshot(document) == original);
      }
    }
    auto outer = get_layer(document, page_copy, {0});
    auto look = get_look(document, outer);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(
      document, {outer}, estimate_text_bounds, {}, source));
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    auto copy = editor.get_selection().get_primary();
    REQUIRE(get_look(document, copy) == look);
    auto plate = get_layer(document, copy, {0, 0});
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    REQUIRE(get_role(reopened, copy).m_overrides ==
      get_role(document, copy).m_overrides);
    edit(document.get(button).m_children.front(),
      std::make_unique<SetFillCommand>(
        std::vector{document.get(button).m_children.front()},
        SolidFill(Color(4, 5, 6))));
    REQUIRE(find_rendered_node(document, plate)->
      get_shape()->m_style.m_fill == Fill(SolidFill(Color(1, 2, 3))));
  }

  TEST_CASE("layers_added_removed_and_reordered_by_outer_component") {
    auto document = Document();
    auto board = add_artboard(document, "Board", Rect(0, 0, 1000, 1000));
    auto button = NodeId();
    auto star = NodeId();
    {
      auto transaction = Transaction(document);
      button = transaction.append(board, make_header("Button"), Group());
      for(auto& name : {"Plate", "Icon", "Label", "Dot"}) {
        transaction.append(
          button, make_header(name), make_rectangle_shape(80, 30));
      }
      star = transaction.append(
        board, make_header("Star"), make_rectangle_shape(5, 5));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto make_main = [&] (const NodeId& id) {
      REQUIRE(editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{id})));
      return editor.get_selection().get_primary();
    };
    auto insert = [&] (const NodeId& main, double y) {
      REQUIRE(editor.execute(std::make_unique<InsertInstanceCommand>(
        get_role(document, main).m_component, board, make_translation(0, y))));
      return editor.get_selection().get_primary();
    };
    auto edit = [&] (const NodeId& id, std::unique_ptr<Command> command) {
      REQUIRE(editor.execute(
        make_instance_edit(document, {id}, std::move(command))));
    };
    button = make_main(button);
    REQUIRE(editor.execute(std::make_unique<GroupCommand>(
      std::vector{insert(button, 100)})));
    auto card = make_main(editor.get_selection().get_primary());
    auto nested = document.get(card).m_children.front();
    auto layers = document.get(nested).m_children;
    edit(layers[1], std::make_unique<DeleteCommand>(std::vector{layers[1]}));
    edit(layers[3], std::make_unique<ArrangeCommand>(
      std::vector{layers[3]}, Arrangement::SEND_TO_BACK));
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {star}));
    auto inside = PasteTarget();
    inside.m_container = nested;
    REQUIRE(editor.execute(clipboard.make_paste_command(inside)));
    auto copy = document.get(insert(card, 300)).m_children.front();
    auto get_names = [] (const Document& document, const NodeId& id) {
      auto names = std::vector<std::string>();
      for(auto& child : document.get(id).m_children) {
        names.push_back(find_rendered_node(document, child)->m_header.m_name);
      }
      return names;
    };
    auto names = std::vector<std::string>({"Dot", "Plate", "Label", "Star"});
    REQUIRE(get_names(document, copy) == names);
    auto source = XdClipboardSource("A", "C:\\Designs\\A.xd");
    REQUIRE(
      clipboard.copy(document, {copy}, estimate_text_bounds, {}, source));
    auto require_kept = [&] (Document& document, const NodeId& id) {
      REQUIRE(get_names(document, id) == names);
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      for(auto target : {&document, &reopened}) {
        REQUIRE(get_names(*target, id) == names);
        auto& component = target->get_resources().m_components.at(
          get_role(*target, id).m_component);
        auto editor = Editor(*target);
        for(auto& layer : target->get(component.m_master).m_children) {
          REQUIRE(editor.execute(make_instance_edit(*target, {layer},
            std::make_unique<SetFillCommand>(
              std::vector{layer}, SolidFill(Color(4, 5, 6))))));
        }
        REQUIRE(get_names(*target, id) == names);
        for(auto& layer : target->get(id).m_children) {
          auto& rendered = *find_rendered_node(*target, layer);
          REQUIRE((rendered.get_shape()->m_style.m_fill ==
            Fill(SolidFill(Color(4, 5, 6)))) ==
            (rendered.m_header.m_name != "Star"));
        }
      }
    };
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    require_kept(document, editor.get_selection().get_primary());
    auto other = Document();
    add_artboard(other, "Board", Rect(0, 0, 400, 400));
    auto other_editor = Editor(other);
    auto target = PasteTarget();
    target.m_document = "B";
    REQUIRE(other_editor.execute(clipboard.make_paste_command(target)));
    require_kept(other, other_editor.get_selection().get_primary());
  }

  TEST_CASE("state_changed_by_outer_component") {
    auto document = Document();
    auto board = add_artboard(document, "Board", Rect(0, 0, 1000, 1000));
    auto button = NodeId();
    {
      auto transaction = Transaction(document);
      button = transaction.append(board, make_header("Button"), Group());
      transaction.append(
        button, make_header("Plate"), make_rectangle_shape(80, 30));
      transaction.append(
        button, make_header("Icon"), make_rectangle_shape(10, 10));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto make_main = [&] (const NodeId& id) {
      REQUIRE(editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{id})));
      return editor.get_selection().get_primary();
    };
    auto insert = [&] (const NodeId& main, double y) {
      REQUIRE(editor.execute(std::make_unique<InsertInstanceCommand>(
        get_role(document, main).m_component, board, make_translation(0, y))));
      return editor.get_selection().get_primary();
    };
    button = make_main(button);
    auto component = get_role(document, button).m_component;
    auto command = std::make_unique<AddStateCommand>(
      component, "Hover State", StateKind::HOVER);
    auto& added = *command;
    REQUIRE(editor.execute(std::move(command)));
    auto hover = added.get_state();
    auto show = [&] (Editor& editor, const NodeId& id, const StateId& state) {
      REQUIRE(editor.execute(make_instance_edit(editor.get_document(), {id},
        std::make_unique<SetInstanceStateCommand>(std::vector{id}, state))));
    };
    show(editor, button, component);
    REQUIRE(editor.execute(std::make_unique<GroupCommand>(
      std::vector{insert(button, 100)})));
    auto card = make_main(editor.get_selection().get_primary());
    auto nested = document.get(card).m_children.front();
    show(editor, nested, hover);
    auto plate = document.get(nested).m_children.front();
    REQUIRE(editor.execute(make_instance_edit(document, {plate},
      std::make_unique<SetFillCommand>(
        std::vector{plate}, SolidFill(Color(1, 2, 3))))));
    auto get_fills = [] (const Document& document, const NodeId& id) {
      auto fills = std::vector<Fill>();
      for(auto& child : document.get(id).m_children) {
        fills.push_back(find_rendered_node(document, child)->
          get_shape()->m_style.m_fill);
      }
      return fills;
    };
    auto changed = get_fills(document, nested);
    REQUIRE(changed.front() == Fill(SolidFill(Color(1, 2, 3))));
    for(auto is_shown : {true, false}) {
      if(!is_shown) {
        show(editor, nested, component);
      }
      REQUIRE(editor.execute(std::make_unique<GroupCommand>(
        std::vector{insert(card, 200)})));
      auto page = make_main(editor.get_selection().get_primary());
      auto page_copy = document.get(insert(page, 400)).m_children.front();
      for(auto& host : {insert(card, 300), page_copy}) {
        auto copy = document.get(host).m_children.front();
        auto look = get_fills(document, copy);
        REQUIRE((look == changed) == is_shown);
        if(!is_shown) {
          show(editor, copy, hover);
          REQUIRE(get_fills(document, copy) == changed);
          REQUIRE(editor.undo());
        }
        auto clipboard = Clipboard();
        REQUIRE(clipboard.copy(document, {copy}, estimate_text_bounds, {},
          XdClipboardSource("A", "C:\\Designs\\A.xd")));
        auto require_kept = [&] (Editor& editor) {
          auto& document = editor.get_document();
          auto id = editor.get_selection().get_primary();
          REQUIRE(get_fills(document, id) == look);
          auto reopened = Document();
          import_xd(XdPackage(write_xd(document)), reopened);
          auto reopened_editor = Editor(reopened);
          for(auto target : {&editor, &reopened_editor}) {
            auto& document = target->get_document();
            REQUIRE(get_fills(document, id) == look);
            auto& component = document.get_resources().m_components.at(
              get_role(document, id).m_component);
            show(*target, id, is_shown ? component.m_default_state : hover);
            REQUIRE((get_fills(document, id) == changed) == !is_shown);
            if(is_shown) {
              show(*target, id, hover);
              REQUIRE(get_fills(document, id) == changed);
            }
          }
        };
        REQUIRE(editor.execute(clipboard.make_paste_command()));
        auto pasted = editor.get_selection().get_primary();
        require_kept(editor);
        show(editor, button, hover);
        auto color = Fill(SolidFill(Color(4, 5, 6)));
        for(auto& layer : document.get(button).m_children) {
          REQUIRE(editor.execute(make_instance_edit(document, {layer},
            std::make_unique<SetFillCommand>(std::vector{layer}, color))));
        }
        REQUIRE(get_fills(document, pasted) ==
          std::vector{changed.front(), color});
        for(auto i = 0; i != 3; ++i) {
          REQUIRE(editor.undo());
        }
        auto other = Document();
        add_artboard(other, "Board", Rect(0, 0, 400, 400));
        auto other_editor = Editor(other);
        auto target = PasteTarget();
        target.m_document = "B";
        REQUIRE(other_editor.execute(clipboard.make_paste_command(target)));
        require_kept(other_editor);
      }
    }
  }

  TEST_CASE("kept_interior_margins") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto cell = NodeId();
    {
      auto transaction = Transaction(document);
      cell = transaction.append(ids.m_artboard, make_header("Cell"), Group());
      auto label = make_header("Label");
      label.m_stack_margin = 0;
      transaction.append(cell, label, make_rectangle_shape(20, 10));
      auto frame = make_header("Frame");
      frame.m_stack_margin = 4;
      transaction.append(cell, frame, make_rectangle_shape(30, 14));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {cell}));
    auto paste = editor.execute(clipboard.make_paste_command());
    REQUIRE(paste);
    REQUIRE(!paste->get_kept_interiors().empty());
    auto& children =
      document.get(editor.get_selection().get_primary()).m_children;
    REQUIRE(children.size() == 2);
    REQUIRE(document.get(children[0]).m_header.m_stack_margin == 0);
    REQUIRE(document.get(children[1]).m_header.m_stack_margin == 4);
  }

  TEST_CASE("kept_interior_guards") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto badge = add_badge(document, ids.m_artboard);
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {badge}));
    auto left = document.get(document.get(badge).m_children.front()).
      m_children.front();
    REQUIRE(editor.execute(std::make_unique<TranslateCommand>(
      std::vector{left}, Point(5, 0))));
    auto edited = editor.execute(clipboard.make_paste_command());
    REQUIRE(edited);
    REQUIRE(edited->get_kept_interiors().empty());
    REQUIRE(clipboard.copy(document, {ids.m_instance}));
    auto unchanged = editor.execute(clipboard.make_paste_command());
    REQUIRE(unchanged);
    REQUIRE(!unchanged->get_kept_interiors().empty());
    REQUIRE(editor.execute(
      std::make_unique<ReplaceCommand>(ids.m_master_shape, ids.m_master)));
    auto changed = editor.execute(clipboard.make_paste_command());
    REQUIRE(changed);
    REQUIRE(changed->get_kept_interiors().empty());
    auto target = PasteTarget();
    target.m_container = ids.m_card;
    REQUIRE(clipboard.copy(document, {ids.m_background}));
    auto grouped = editor.execute(clipboard.make_paste_command(target));
    REQUIRE(grouped);
    REQUIRE(!grouped->get_kept_interiors().empty());
  }

  TEST_CASE("kept_interior_in_instance_or_grid") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto badge = add_badge(document, ids.m_artboard);
    auto stored = get_union(document, badge);
    auto editor = Editor(document);
    auto& made = dynamic_cast<const RepeatGridCommand&>(*editor.execute(
      std::make_unique<RepeatGridCommand>(std::vector{ids.m_card})));
    auto cell = document.get(made.get_grid()).m_children.front();
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {badge}));
    for(auto& container : {ids.m_instance, cell}) {
      auto target = PasteTarget();
      target.m_container = container;
      auto before = take_snapshot(document);
      REQUIRE(editor.execute(clipboard.make_paste_command(target)));
      auto copy = editor.get_selection().get_primary();
      REQUIRE(document.get(copy).m_parent == container);
      REQUIRE(get_union(document, copy) == stored);
      auto pasted = take_snapshot(document);
      REQUIRE(editor.undo());
      REQUIRE(take_snapshot(document) == before);
      REQUIRE(editor.redo());
      REQUIRE(take_snapshot(document) == pasted);
    }
  }

  TEST_CASE("kept_instance_follows_main") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto command = std::make_unique<AddStateCommand>(
      ids.m_component, "Hover", StateKind::HOVER);
    auto& added = *command;
    REQUIRE(editor.execute(std::move(command)));
    auto hover = added.get_state();
    auto hover_tree = document.get_resources().m_components.at(
      ids.m_component).m_states.front().m_tree;
    auto hover_shape = document.get(hover_tree).m_children.front();
    {
      auto transaction = Transaction(document);
      auto tree = transaction.insert_root(make_header("Hover"), Group());
      auto reference =
        transaction.append(tree, make_header(""), Reference(hover_shape));
      auto group = *document.get(ids.m_instance).get_group();
      auto state = ComponentState();
      state.m_id = hover;
      state.m_name = "Hover";
      state.m_tree = tree;
      state.m_sync_map.emplace(reference, hover_shape);
      group.m_component_instance->m_states.push_back(state);
      transaction.replace_payload(ids.m_instance, group);
      transaction.commit();
    }
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_instance}));
    auto paste = editor.execute(clipboard.make_paste_command());
    REQUIRE(paste);
    REQUIRE(paste->get_kept_interiors().size() == 2);
    auto pasted = editor.get_selection().get_primary();
    auto get_source = [&] (const NodeId& instance) {
      auto& children = document.get(instance).m_children;
      REQUIRE(children.size() == 1);
      auto reference = document.get(children.front()).get_reference();
      REQUIRE(reference);
      return reference->m_source;
    };
    REQUIRE(editor.execute(
      std::make_unique<ReplaceCommand>(ids.m_master_shape, ids.m_master)));
    auto back = document.get(ids.m_master).m_children.back();
    REQUIRE(get_source(ids.m_instance) == back);
    REQUIRE(get_source(pasted) == back);
    REQUIRE(editor.execute(std::make_unique<ReplaceCommand>(
      document.get(hover_tree).m_children.front(), hover_tree)));
    auto hover_back = document.get(hover_tree).m_children.back();
    REQUIRE(editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{ids.m_instance, pasted}, hover)));
    REQUIRE(get_source(ids.m_instance) == hover_back);
    REQUIRE(get_source(pasted) == hover_back);
  }

  TEST_CASE("placement") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto second = add_artboard(document, "Second", Rect(600, 50, 375, 812));
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_ellipse}));
    auto paste = [&] (const PasteTarget& target) {
      REQUIRE(editor.execute(clipboard.make_paste_command(target)));
      return editor.get_selection().get_primary();
    };
    auto in_place = paste(make_target({}, Rect(0, 0, 1000, 1000)));
    REQUIRE(document.get(in_place).m_parent == ids.m_artboard);
    REQUIRE(get_world_transform(document, in_place) ==
      get_world_transform(document, ids.m_ellipse));
    auto into = paste(make_target({second}, Rect(0, 0, 1000, 1000)));
    REQUIRE(document.get(into).m_parent == second);
    REQUIRE(get_world_transform(document, into) == make_translation(600, 50));
    auto hidden = paste(make_target({second}, Rect(0, 0, 400, 400)));
    REQUIRE(document.get(hidden).m_parent == ids.m_artboard);
    auto centered =
      paste(make_target({ids.m_artboard}, Rect(2000, 0, 101, 81)));
    REQUIRE(document.is_on_canvas(centered));
    REQUIRE(*get_world_bounds(document, centered) == Rect(2046, 38, 10, 6));
    auto over = paste(make_target({}, Rect(400, 400, 400, 200)));
    REQUIRE(document.get(over).m_parent == second);
    auto focused = make_target({}, Rect(0, 0, 1000, 1000));
    focused.m_focus = second;
    auto focus = paste(focused);
    REQUIRE(document.get(focus).m_parent == second);
    REQUIRE(get_world_transform(document, focus) == make_translation(600, 50));
  }

  TEST_CASE("placement_by_document") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_loose}, estimate_text_bounds, {},
      XdClipboardSource("A", "C:\\Designs\\A.xd")));
    auto bounds = *get_world_bounds(document, ids.m_loose);
    auto paste = [&] (std::string id) {
      auto target = make_target({}, Rect(bounds.m_x - 50, bounds.m_y - 50,
        bounds.m_width + 60, bounds.m_height + 60));
      target.m_document = std::move(id);
      REQUIRE(editor.execute(clipboard.make_paste_command(target)));
      return *get_world_bounds(document, editor.get_selection().get_primary());
    };
    REQUIRE(paste("A") == bounds);
    REQUIRE(paste("B") != bounds);
  }

  TEST_CASE("pasteboard_into_artboard") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto second = add_artboard(document, "Second", Rect(600, 50, 375, 812));
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_loose}));
    REQUIRE(editor.execute(clipboard.make_paste_command(
      make_target({second}, Rect(0, 0, 1000, 1000)))));
    auto copy = editor.get_selection().get_primary();
    REQUIRE(document.get(copy).m_parent == second);
    REQUIRE(*get_world_bounds(document, copy) == Rect(785, 454, 5, 5));
    REQUIRE(editor.execute(clipboard.make_paste_command(
      make_target({second}, Rect(500, 0, 200, 100)))));
    REQUIRE(*get_world_bounds(document,
      editor.get_selection().get_primary()) == Rect(648, 73, 5, 5));
  }

  TEST_CASE("container") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_ellipse}));
    auto target = make_target({}, Rect(0, 0, 1000, 1000));
    target.m_focus = ids.m_artboard;
    target.m_container = ids.m_card;
    REQUIRE(editor.execute(clipboard.make_paste_command(target)));
    auto copy = editor.get_selection().get_primary();
    REQUIRE(document.get(copy).m_parent == ids.m_card);
    REQUIRE(document.get(ids.m_card).m_children.back() == copy);
    REQUIRE(get_world_transform(document, copy) ==
      get_world_transform(document, ids.m_ellipse));
  }

  TEST_CASE("paste_into_boolean_group") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto badge = add_badge(document, ids.m_artboard);
    auto compound = document.get(badge).m_children.front();
    auto style = Style();
    style.m_fill = SolidFill(make_color(1, 2, 3));
    style.m_stroke = Stroke(make_color(4, 5, 6), 3);
    auto shadow = DropShadow();
    shadow.m_offset = Point(2, 3);
    style.m_effects.push_back(shadow);
    auto panel = NodeId();
    auto oval = NodeId();
    auto caption = NodeId();
    {
      auto transaction = Transaction(document);
      auto header = document.get(compound).m_header;
      header.m_opacity = 0.5;
      header.m_blend_mode = BlendMode::MULTIPLY;
      transaction.replace_header(header);
      auto shape = *document.get(compound).get_shape();
      shape.m_style = style;
      transaction.replace_payload(compound, shape);
      panel = transaction.append(
        ids.m_artboard, make_header("Panel"), Group());
      oval = transaction.append(
        panel, make_header("Oval"), make_rectangle_shape(30, 5));
      auto text = Text();
      text.m_content = Shared(std::u16string(u"Go"));
      text.m_style.m_fill = SolidFill(make_color(9, 9, 9));
      caption = transaction.append(panel, make_header("Caption"), text);
      transaction.commit();
    }
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {panel}));
    auto left = document.get(document.get(compound).m_children.front());
    auto target = make_target({}, Rect(0, 0, 1000, 1000));
    target.m_focus = ids.m_artboard;
    target.m_container = compound;
    REQUIRE(editor.execute(clipboard.make_paste_command(target)));
    auto copy = editor.get_selection().get_primary();
    REQUIRE(document.get(copy).m_parent == compound);
    auto require_header = [&] (const NodeId& id) {
      REQUIRE(document.get(id).m_header.m_opacity == 0.5);
      REQUIRE(document.get(id).m_header.m_blend_mode == BlendMode::MULTIPLY);
    };
    auto require_look = [&] (const NodeId& parent) {
      auto& children = document.get(parent).m_children;
      REQUIRE(children.size() == 2);
      require_header(children[0]);
      require_header(children[1]);
      REQUIRE(document.get(children[0]).get_shape()->m_style == style);
      auto& text = document.get(children[1]).get_text()->m_style;
      REQUIRE(text.m_fill == style.m_fill);
      REQUIRE(text.m_effects == style.m_effects);
      REQUIRE(!text.m_stroke->m_is_enabled);
    };
    require_header(copy);
    require_look(copy);
    REQUIRE(
      document.get(document.get(compound).m_children.front()) == left);
    REQUIRE(document.get(oval).get_shape()->m_style != style);
    auto pasted = document.get(document.get(copy).m_children.back());
    REQUIRE(editor.get_history().undo());
    REQUIRE(document.get(compound).m_children.size() == 2);
    REQUIRE(editor.get_history().redo());
    require_header(copy);
    require_look(copy);
    REQUIRE(
      document.get(document.get(copy).m_children.back()) == pasted);
    REQUIRE(clipboard.copy(document, {oval, caption}));
    target.m_container = copy;
    REQUIRE(editor.execute(clipboard.make_paste_command(target)));
    auto& children = document.get(copy).m_children;
    REQUIRE(children.size() == 4);
    for(auto& child : children) {
      require_header(child);
    }
    REQUIRE(document.get(children[2]).get_shape()->m_style == style);
    REQUIRE(document.get(children[3]).get_text()->m_style.m_fill ==
      style.m_fill);
  }

  TEST_CASE("component_in_boolean_group") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto compound = document.get(
      add_badge(document, ids.m_artboard)).m_children.front();
    auto style = Style();
    style.m_fill = SolidFill(make_color(1, 2, 3));
    {
      auto transaction = Transaction(document);
      auto shape = *document.get(compound).get_shape();
      shape.m_style = style;
      transaction.replace_payload(compound, shape);
      transaction.commit();
    }
    auto editor = Editor(document);
    auto source = ids.m_instance;
    auto depth = 1;
    SUBCASE("instance") {}
    SUBCASE("state") {
      REQUIRE(editor.execute(std::make_unique<AddStateCommand>(
        ids.m_component, "Hover", StateKind::HOVER)));
    }
    SUBCASE("nested") {
      REQUIRE(editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{source})));
      source = editor.get_selection().get_primary();
      depth = 2;
    }
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {source}));
    auto target = make_target({}, Rect(0, 0, 1000, 1000));
    target.m_focus = ids.m_artboard;
    target.m_container = compound;
    auto before = take_snapshot(document);
    REQUIRE(editor.execute(clipboard.make_paste_command(target)));
    auto after = take_snapshot(document);
    auto layer = editor.get_selection().get_primary();
    REQUIRE(document.get(layer).m_parent == compound);
    for(auto i = 0; i != depth; ++i) {
      REQUIRE(document.get(layer).get_group());
      REQUIRE(!get_instance_role(document.get(layer)));
      REQUIRE(document.get(layer).m_children.size() == 1);
      layer = document.get(layer).m_children.front();
    }
    REQUIRE(document.get(layer).get_shape());
    REQUIRE(document.get(layer).get_shape()->m_style == style);
    REQUIRE(get_instance_role(document.get(source)));
    REQUIRE(editor.undo());
    REQUIRE(take_snapshot(document) == before);
    REQUIRE(editor.redo());
    REQUIRE(take_snapshot(document) == after);
  }

  TEST_CASE("stack_paste_order") {
    for(auto orientation : {Orientation::VERTICAL, Orientation::HORIZONTAL}) {
      auto document = Document();
      auto artboard = add_artboard(document, "Board", Rect(0, 0, 800, 600));
      auto stack = NodeId();
      auto items = std::vector<NodeId>();
      {
        auto transaction = Transaction(document);
        auto header = make_header("Menu");
        header.m_transform = make_translation(100, 100);
        stack = transaction.append(artboard, header, Group());
        for(auto i : {2, 1, 0}) {
          auto item = make_header("Item");
          item.m_transform = orientation == Orientation::VERTICAL ?
            make_translation(0, 30 * i) : make_translation(30 * i, 0);
          items.push_back(
            transaction.append(stack, item, make_rectangle_shape(20, 20)));
        }
        transaction.commit();
        document.clear_history();
      }
      auto editor = Editor(document);
      editor.execute(std::make_unique<SetStackCommand>(
        std::vector{stack}, orientation, estimate_text_bounds));
      for(auto selection : {std::vector{items[1]},
          std::vector{items[2], items[1]}}) {
        CAPTURE(selection.size());
        auto clipboard = Clipboard();
        REQUIRE(clipboard.copy(document, selection));
        auto target = make_target(selection, std::nullopt);
        target.m_container = stack;
        auto index = document.get(stack).m_children.size();
        for(auto& item : selection) {
          index = std::min(index, static_cast<std::size_t>(std::ranges::find(
            document.get(stack).m_children, item) -
            document.get(stack).m_children.begin()));
        }
        auto places = std::vector<Matrix>();
        for(auto& item : items) {
          places.push_back(get_transform(document, item));
        }
        REQUIRE(editor.execute(clipboard.make_paste_command(target)));
        auto& children = document.get(stack).m_children;
        auto copies = editor.get_selection().get_nodes();
        REQUIRE(copies.size() == selection.size());
        for(auto i = std::size_t(0); i != copies.size(); ++i) {
          REQUIRE(std::ranges::count(copies, children[index + i]) == 1);
        }
        REQUIRE(get_transform(document, items[1]) == places[1]);
        REQUIRE(get_transform(document, items[2]) == places[2]);
        editor.undo();
      }
    }
  }

  TEST_CASE("stack_paste_reaches_copies") {
    enum class Place { MAIN, COPY, CHANGED_COPY, GRID };
    for(auto place : {
        Place::MAIN, Place::COPY, Place::CHANGED_COPY, Place::GRID}) {
      for(auto i = std::size_t(0); i != 4; ++i) {
        CAPTURE(static_cast<int>(place));
        CAPTURE(i);
        auto document = Document();
        auto board = add_artboard(document, "Board", Rect(0, 0, 900, 900));
        auto card = NodeId();
        auto list = NodeId();
        {
          auto transaction = Transaction(document);
          card = transaction.append(board, make_header("Card"), Group());
          list = transaction.append(card, make_header("List"), Group());
          for(auto y : {84, 59, 31, 0}) {
            auto item = make_header("Item");
            item.m_transform = make_translation(0, y);
            transaction.append(list, item, make_rectangle_shape(20, 20));
          }
          transaction.commit();
        }
        auto editor = Editor(document);
        editor.execute(std::make_unique<SetStackCommand>(
          std::vector{list}, Orientation::VERTICAL, estimate_text_bounds));
        auto lists = std::vector{list};
        if(place == Place::GRID) {
          editor.execute(
            std::make_unique<RepeatGridCommand>(std::vector{list}));
          auto grid = document.get(card).m_children.front();
          list = document.get(grid).m_children.front();
          lists = {list};
        } else {
          editor.execute(
            std::make_unique<MakeComponentCommand>(std::vector{card}));
          auto main = editor.get_selection().get_nodes().front();
          auto component = get_role(document, main).m_component;
          for(auto j = 0; j != 2; ++j) {
            editor.execute(std::make_unique<InsertInstanceCommand>(
              component, board, make_translation(200 + 100 * j, 20)));
            auto copy = editor.get_selection().get_nodes().front();
            lists.push_back(document.get(copy).m_children.front());
          }
          editor.execute(std::make_unique<MakeEditableCommand>(
            std::vector{lists[2]}, "Edit"));
          auto item = document.get(lists[2]).m_children[1];
          editor.execute(std::make_unique<SetFillCommand>(
            std::vector{item}, Fill(SolidFill(make_color(0, 255, 0)))));
          if(place == Place::COPY) {
            list = lists[1];
          } else if(place == Place::CHANGED_COPY) {
            list = lists[2];
          }
        }
        if(document.get(list).m_children.empty()) {
          editor.execute(std::make_unique<MakeEditableCommand>(
            std::vector{list}, "Edit"));
        }
        auto read = [&] (const Document& document, const NodeId& id) {
          auto items = std::vector<std::pair<double, double>>();
          auto children = document.get(id).m_children;
          if(children.empty()) {
            children = find_rendered_node(document, id)->m_children;
          }
          for(auto& child : children) {
            items.emplace_back(get_transform(document, child).m_ty,
              get_item_margin(document, child).value_or(-1));
          }
          return items;
        };
        auto original =
          std::vector<std::pair<double, double>>({{84, -1}, {59, 5}, {31, 8},
            {0, 11}});
        auto pasted = original;
        pasted.insert(pasted.begin() + i, original[i]);
        if(i == 0) {
          pasted[1].second = 5;
        }
        auto y = 0.0;
        for(auto& item : pasted | std::views::reverse) {
          item.first = y;
          y += 20 + item.second;
        }
        auto item = document.get(list).m_children[i];
        auto clipboard = Clipboard();
        REQUIRE(clipboard.copy(document, {item}));
        auto target = make_target({item}, std::nullopt);
        target.m_container = list;
        auto take = [&] {
          auto nodes = std::unordered_map<NodeId, Node>();
          document.get_nodes().for_each([&] (const auto& node) {
            nodes.emplace(node.get_id(), node);
          });
          return nodes;
        };
        auto before = take();
        REQUIRE(editor.execute(clipboard.make_paste_command(target)));
        REQUIRE(document.get(list).m_children[i] ==
          editor.get_selection().get_primary());
        REQUIRE(document.get(list).m_children[i + 1] == item);
        auto require_pasted = [&] (const Document& document) {
          for(auto& id : lists) {
            REQUIRE(read(document, id) ==
              (place == Place::MAIN || id == list ? pasted : original));
          }
        };
        require_pasted(document);
        auto after = take();
        editor.undo();
        REQUIRE(take() == before);
        editor.redo();
        REQUIRE(take() == after);
        auto reopened = Document();
        import_xd(XdPackage(write_xd(document)), reopened);
        require_pasted(reopened);
      }
    }
  }

  TEST_CASE("stack_paste_from_elsewhere") {
    for(auto is_background_selected : {false, true}) {
      CAPTURE(is_background_selected);
      auto document = Document();
      auto artboard = add_artboard(document, "Board", Rect(0, 0, 800, 600));
      auto stack = NodeId();
      auto items = std::vector<NodeId>();
      auto sources = std::vector<NodeId>();
      {
        auto transaction = Transaction(document);
        for(auto y : {300, 330}) {
          auto header = make_header("Source " + std::to_string(y));
          header.m_transform = make_translation(0, y);
          sources.push_back(transaction.append(
            artboard, header, make_rectangle_shape(20, 20)));
        }
        stack = transaction.append(artboard, make_header("List"), Group());
        items.push_back(transaction.append(
          stack, make_header("Panel"), make_rectangle_shape(200, 200)));
        for(auto y : {100, 60, 30}) {
          auto header = make_header("Item");
          header.m_transform = make_translation(10, y);
          items.push_back(transaction.append(
            stack, header, make_rectangle_shape(20, 20)));
        }
        transaction.commit();
        document.clear_history();
      }
      auto editor = Editor(document);
      editor.execute(std::make_unique<SetPaddingCommand>(
        std::vector{stack}, true, estimate_text_bounds));
      editor.execute(std::make_unique<SetStackCommand>(
        std::vector{stack}, Orientation::VERTICAL, estimate_text_bounds));
      REQUIRE(document.get(stack).get_group()->m_stack->m_has_background);
      auto clipboard = Clipboard();
      REQUIRE(clipboard.copy(document, sources));
      auto target = make_target(std::vector<NodeId>(), std::nullopt);
      if(is_background_selected) {
        target.m_selection = {items[0]};
      }
      target.m_container = stack;
      REQUIRE(editor.execute(clipboard.make_paste_command(target)));
      auto& children = document.get(stack).m_children;
      REQUIRE(children.size() == 6);
      REQUIRE(children[0] == items[0]);
      REQUIRE(children[3] == items[1]);
      REQUIRE(document.get(children[1]).m_header.m_name == "Source 330");
      REQUIRE(document.get(children[2]).m_header.m_name == "Source 300");
      auto& spacing = document.get(stack).get_group()->m_stack->m_spacing;
      REQUIRE(spacing.at(items[2]) == 20);
      REQUIRE(spacing.at(items[1]) == 20);
      REQUIRE(spacing.at(children[2]) == 10);
      REQUIRE(get_transform(document, items[1]).m_ty == 100);
      REQUIRE(get_transform(document, children[2]).m_ty == 140);
      REQUIRE(get_transform(document, children[1]).m_ty == 170);
    }
  }

  TEST_CASE("stack_paste_margin") {
    auto document = Document();
    auto artboard = add_artboard(document, "Board", Rect(0, 0, 800, 600));
    auto stack = NodeId();
    auto item = NodeId();
    {
      auto transaction = Transaction(document);
      auto header = make_header("Menu");
      header.m_transform = make_translation(100, 100);
      stack = transaction.append(artboard, header, Group());
      auto panel = make_header("Panel");
      panel.m_transform = make_translation(0, 5);
      item = transaction.append(stack, panel, make_rectangle_shape(40, 114));
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    editor.execute(std::make_unique<SetStackCommand>(
      std::vector{stack}, Orientation::VERTICAL, estimate_text_bounds));
    auto place = get_transform(document, item);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {item}));
    auto target = make_target({item}, std::nullopt);
    target.m_container = stack;
    REQUIRE(editor.execute(clipboard.make_paste_command(target)));
    auto copy = editor.get_selection().get_primary();
    REQUIRE(document.get(stack).m_children ==
      std::vector<NodeId>{copy, item});
    REQUIRE(get_transform(document, item) == place);
    auto& spacing = document.get(stack).get_group()->m_stack->m_spacing;
    REQUIRE(spacing.contains(item));
    REQUIRE(spacing.at(item) == 10);
    REQUIRE(!spacing.contains(copy));
    REQUIRE(get_transform(document, copy) == make_translation(0, 129));
  }

  TEST_CASE("stack_paste_cell_margins") {
    auto document = Document();
    auto artboard = add_artboard(document, "Board", Rect(0, 0, 800, 600));
    auto stack = NodeId();
    auto items = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      auto header = make_header("List");
      header.m_transform = make_translation(100, 100);
      stack = transaction.append(artboard, header, Group());
      for(auto [name, y, height] : {std::tuple("Fourth", 115, 26),
          std::tuple("Third", 89, 26), std::tuple("Second", 83, 1),
          std::tuple("First", 52, 26)}) {
        auto item = make_header(name);
        item.m_transform = make_translation(0, y);
        items.push_back(transaction.append(
          stack, item, make_rectangle_shape(100, height)));
      }
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    editor.execute(std::make_unique<SetStackCommand>(
      std::vector{stack}, Orientation::VERTICAL, estimate_text_bounds));
    auto selection = std::vector{items[3], items[1]};
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, selection));
    auto target = make_target(selection, std::nullopt);
    target.m_container = stack;
    REQUIRE(editor.execute(clipboard.make_paste_command(target)));
    auto& children = document.get(stack).m_children;
    REQUIRE(children.size() == 6);
    REQUIRE(children[0] == items[0]);
    REQUIRE(children[3] == items[1]);
    auto third = children[1];
    auto first = children[2];
    REQUIRE(document.get(third).m_header.m_name == "Third");
    REQUIRE(document.get(first).m_header.m_name == "First");
    auto& spacing = document.get(stack).get_group()->m_stack->m_spacing;
    REQUIRE(spacing.at(first) == 11);
    REQUIRE(spacing.at(third) == 0);
    REQUIRE(get_transform(document, first) == make_translation(0, 115));
    REQUIRE(get_transform(document, third) == make_translation(0, 152));
    REQUIRE(get_transform(document, items[0]) == make_translation(0, 178));
    REQUIRE(get_transform(document, items[1]) == make_translation(0, 89));
    REQUIRE(get_transform(document, items[3]) == make_translation(0, 52));
  }

  TEST_CASE("stack_paste_overlapping_cells") {
    auto document = Document();
    auto artboard = add_artboard(document, "Board", Rect(0, 0, 800, 600));
    auto stack = NodeId();
    auto items = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      auto header = make_header("List");
      header.m_transform = make_translation(100, 100);
      stack = transaction.append(artboard, header, Group());
      for(auto [name, y, height] : {std::tuple("Bottom", 90, 20),
          std::tuple("Middle", 70, 20), std::tuple("Top", 30, 40)}) {
        auto item = make_header(name);
        item.m_transform = make_translation(0, y);
        items.push_back(transaction.append(
          stack, item, make_rectangle_shape(100, height)));
      }
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    editor.execute(std::make_unique<SetStackCommand>(
      std::vector{stack}, Orientation::VERTICAL, estimate_text_bounds));
    editor.execute(std::make_unique<SetStackSpacingCommand>(
      stack, items[2], -25, estimate_text_bounds));
    auto& spacing = document.get(stack).get_group()->m_stack->m_spacing;
    REQUIRE(spacing.at(items[2]) == -25);
    auto selection = std::vector{items[2], items[0]};
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, selection));
    auto target = make_target(selection, std::nullopt);
    target.m_container = stack;
    REQUIRE(editor.execute(clipboard.make_paste_command(target)));
    auto& children = document.get(stack).m_children;
    REQUIRE(children.size() == 5);
    REQUIRE(document.get(children[1]).m_header.m_name == "Top");
    auto& pasted = document.get(stack).get_group()->m_stack->m_spacing;
    REQUIRE(pasted.at(children[1]) == -25);
  }

  TEST_CASE("selected_artboards") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto second = add_artboard(document, "Second", Rect(600, 50, 375, 812));
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_ellipse}));
    REQUIRE(editor.execute(clipboard.make_paste_command(
      make_target({ids.m_artboard, second}, Rect(0, 0, 1000, 1000)))));
    auto& copies = editor.get_selection().get_nodes();
    REQUIRE(copies.size() == 2);
    REQUIRE(document.get(copies[0]).m_parent == ids.m_artboard);
    REQUIRE(document.get(copies[1]).m_parent == second);
    REQUIRE(get_world_transform(document, copies[1]) ==
      make_translation(600, 50));
  }

  TEST_CASE("overflow") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto second = add_artboard(document, "Second", Rect(600, 50, 375, 812));
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_ellipse, ids.m_loose}));
    REQUIRE(editor.execute(clipboard.make_paste_command(
      make_target({second}, Rect(590, 40, 40, 40)))));
    auto& selection = editor.get_selection().get_nodes();
    REQUIRE(selection.size() == 1);
    auto& group = document.get(selection.front());
    REQUIRE(group.get_group());
    REQUIRE(group.m_header.m_name == "Group 1");
    REQUIRE(group.m_parent == second);
    REQUIRE(group.m_children.size() == 2);
  }

  TEST_CASE("names") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto second = add_artboard(document, "Second", Rect(600, 50, 375, 812));
    rename(document, ids.m_card, "Group 3");
    rename(document, ids.m_ellipse, "Ellipse 2");
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    auto paste = [&] (const PasteTarget& target) {
      REQUIRE(editor.execute(clipboard.make_paste_command(target)));
      return editor.get_selection().get_primary();
    };
    REQUIRE(clipboard.copy(document, {ids.m_card}));
    auto group = paste(PasteTarget());
    REQUIRE(document.get(group).m_header.m_name == "Group 4");
    REQUIRE(document.get(document.get(group).m_children.front()).m_header.
      m_name == "Background");
    REQUIRE(clipboard.copy(document, {ids.m_ellipse}));
    REQUIRE(document.get(paste(PasteTarget())).m_header.m_name ==
      "Ellipse 3");
    REQUIRE(document.get(paste(make_target({second}, std::nullopt))).
      m_header.m_name == "Ellipse 2");
    REQUIRE(clipboard.copy(document, {ids.m_instance}));
    REQUIRE(document.get(paste(PasteTarget())).m_header.m_name ==
      "Button \xE2\x80\x93 1");
    REQUIRE(document.get(paste(PasteTarget())).m_header.m_name ==
      "Button \xE2\x80\x93 2");
    REQUIRE(clipboard.copy(document, {ids.m_artboard}));
    auto board = paste(PasteTarget());
    REQUIRE(document.get(board).m_header.m_name == "Home \xE2\x80\x93 1");
    REQUIRE(clipboard.copy(document, {board}));
    REQUIRE(document.get(paste(PasteTarget())).m_header.m_name ==
      "Home \xE2\x80\x93 2");
  }

  TEST_CASE("artboards") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_artboard, ids.m_loose}));
    REQUIRE(editor.execute(clipboard.make_paste_command(
      make_target({ids.m_artboard}, Rect(0, 0, 2000, 1000)))));
    auto& copies = editor.get_selection().get_nodes();
    REQUIRE(copies.size() == 1);
    auto& copy = document.get(copies.front());
    REQUIRE(copy.get_artboard()->m_frame == Rect(545, 50, 375, 812));
    REQUIRE(copy.m_children.size() == 3);
    REQUIRE(document.get_canvas()[1] == copy.get_id());
    REQUIRE(clipboard.copy(document, {ids.m_artboard}));
    REQUIRE(editor.execute(clipboard.make_paste_command(
      make_target({ids.m_artboard}, Rect(0, 0, 2000, 1000)))));
    REQUIRE(document.get(editor.get_selection().get_primary()).
      get_artboard()->m_frame == Rect(990, 50, 375, 812));
  }

  TEST_CASE("artboard_grids") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_artboard}));
    auto other = Document();
    auto layout = GridOverride();
    layout.m_maximum_width = 2000;
    layout.m_column_count = 3;
    layout.m_gutter = 20;
    auto defaults = GridDefaults();
    defaults.m_overrides = std::vector{layout};
    {
      auto transaction = Transaction(other);
      transaction.set_grid_defaults(defaults);
      transaction.commit();
    }
    auto editor = Editor(other);
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    auto pasted = editor.get_selection().get_primary();
    auto& artboard = *other.get(pasted).get_artboard();
    REQUIRE(artboard.m_layout_grid == make_initial_grid(artboard, defaults));
    REQUIRE(artboard.m_layout_grid->m_column_count == 3);
    REQUIRE(!document.get(ids.m_artboard).get_artboard()->m_layout_grid);
    auto target = PasteTarget();
    target.m_is_prototyping = true;
    REQUIRE(editor.execute(clipboard.make_paste_command(target)));
    REQUIRE(!other.get(editor.get_selection().get_primary()).get_artboard()->
      m_layout_grid);
    REQUIRE(clipboard.copy(other, {pasted}));
    auto grid = *other.get(pasted).get_artboard()->m_layout_grid;
    auto source_editor = Editor(document);
    REQUIRE(source_editor.execute(clipboard.make_paste_command()));
    REQUIRE(document.get(source_editor.get_selection().get_primary()).
      get_artboard()->m_layout_grid == grid);
  }

  TEST_CASE("interactions") {
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      transaction.add_interaction(Interaction(NodeId(), ids.m_ellipse,
        TapTrigger(), ArtboardTransition(ids.m_artboard)));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_ellipse}));
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    REQUIRE(document.get_prototype().m_interactions.size() == 1);
    auto target = PasteTarget();
    target.m_is_prototyping = true;
    REQUIRE(editor.execute(clipboard.make_paste_command(target)));
    auto& interactions = document.get_prototype().m_interactions;
    REQUIRE(interactions.size() == 2);
    REQUIRE(interactions.back().m_owner ==
      editor.get_selection().get_primary());
  }

  TEST_CASE("inherited_interactions") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto source = InteractionId();
    {
      auto transaction = Transaction(document);
      source = transaction.add_interaction(Interaction(NodeId(), ids.m_master,
        TapTrigger(), PreviousArtboard()));
      transaction.add_interaction(Interaction(
        derive_inherited_id(source, ids.m_instance), ids.m_instance,
        TapTrigger(), PreviousArtboard()));
      transaction.commit();
    }
    auto get_owned = [] (const Document& document, const NodeId& owner) {
      auto owned = std::vector<Interaction>();
      for(auto& interaction : document.get_prototype().m_interactions) {
        if(interaction.m_owner == owner) {
          owned.push_back(interaction);
        }
      }
      return owned;
    };
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_instance}));
    auto editor = Editor(document);
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    auto copy = editor.get_selection().get_primary();
    auto owned = get_owned(document, copy);
    REQUIRE(owned.size() == 1);
    REQUIRE(owned.front().m_id == derive_inherited_id(source, copy));
    auto other = Document();
    auto other_editor = Editor(other);
    REQUIRE(other_editor.execute(clipboard.make_paste_command()));
    auto pasted = other_editor.get_selection().get_primary();
    auto master = get_owned(other, ids.m_master);
    REQUIRE(master.size() == 1);
    REQUIRE(std::holds_alternative<PreviousArtboard>(
      master.front().m_action));
    owned = get_owned(other, pasted);
    REQUIRE(owned.size() == 1);
    REQUIRE(owned.front().m_id ==
      derive_inherited_id(master.front().m_id, pasted));
  }

  TEST_CASE("main_component") {
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto group = *document.get(ids.m_instance).get_group();
      group.m_component_instance->m_is_main = true;
      auto transaction = Transaction(document);
      transaction.replace_payload(ids.m_instance, group);
      transaction.commit();
    }
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_instance}));
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    auto& copy = document.get(editor.get_selection().get_primary());
    REQUIRE(!copy.get_group()->m_component_instance->m_is_main);
    REQUIRE(copy.get_group()->m_component_instance->m_component ==
      ids.m_component);
  }

  TEST_CASE("cut_main") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto second = add_artboard(document, "Second", Rect(600, 50, 375, 812));
    auto editor = Editor(document);
    auto make = [&] (const NodeId& node) {
      REQUIRE(editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{node})));
      return editor.get_selection().get_primary();
    };
    auto main = make(ids.m_card);
    auto loose = make(ids.m_loose);
    auto component = get_role(document, main).m_component;
    auto artboard = document.get(main).m_parent;
    auto original = take_snapshot(document);
    auto widths = get_widths(document, main);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {main}));
    auto cut = [&] (const NodeId& node) {
      REQUIRE(editor.execute(
        std::make_unique<DeleteCommand>(std::vector{node})));
      REQUIRE(find_main_component(document, component).is_nil());
    };
    auto paste = [&] (const PasteTarget& target) {
      REQUIRE(editor.execute(clipboard.make_paste_command(target)));
      return editor.get_selection().get_primary();
    };
    cut(main);
    auto pasted = paste(PasteTarget());
    REQUIRE(find_main_component(document, component) == pasted);
    REQUIRE(get_widths(document, pasted) == widths);
    auto snapshot = take_snapshot(document);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    REQUIRE(!find_main_component(reopened, component).is_nil());
    auto instance = paste(PasteTarget());
    REQUIRE(find_main_component(document, component) == pasted);
    REQUIRE(!get_role(document, instance).m_is_main);
    auto shape = document.get(pasted).m_children.front();
    REQUIRE(editor.execute(std::make_unique<SetFillCommand>(
      std::vector{shape}, SolidFill(Color(1, 2, 3)))));
    REQUIRE(get_first_fill(document, instance) ==
      Fill(SolidFill(Color(1, 2, 3))));
    REQUIRE(editor.undo());
    REQUIRE(editor.undo());
    REQUIRE(take_snapshot(document) == snapshot);
    REQUIRE(editor.undo());
    REQUIRE(editor.redo());
    REQUIRE(take_snapshot(document) == snapshot);
    REQUIRE(editor.undo());
    REQUIRE(editor.undo());
    REQUIRE(take_snapshot(document) == original);
    REQUIRE(!get_role(document, paste(PasteTarget())).m_is_main);
    REQUIRE(find_main_component(document, component) == main);
    REQUIRE(editor.undo());
    cut(main);
    auto inside = PasteTarget();
    inside.m_container = loose;
    REQUIRE(!get_role(document, paste(inside)).m_is_main);
    REQUIRE(find_main_component(document, component).is_nil());
    REQUIRE(get_role(document, paste(PasteTarget())).m_is_main);
    REQUIRE(editor.undo());
    REQUIRE(editor.undo());
    paste(make_target({artboard, second}, Rect(0, 0, 1000, 1000)));
    auto& copies = editor.get_selection().get_nodes();
    REQUIRE(copies.size() == 2);
    REQUIRE(get_role(document, copies.front()).m_is_main);
    REQUIRE(!get_role(document, copies.back()).m_is_main);
    REQUIRE(editor.undo());
    REQUIRE(editor.undo());
    REQUIRE(clipboard.copy(document, {artboard}));
    cut(artboard);
    auto board = paste(PasteTarget());
    pasted = find_main_component(document, component);
    REQUIRE(document.get(pasted).m_parent == board);
  }

  TEST_CASE("cut_main_after_change") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    REQUIRE(editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{ids.m_card})));
    auto main = editor.get_selection().get_primary();
    auto component = get_role(document, main).m_component;
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {main}));
    REQUIRE(editor.execute(std::make_unique<SetFillCommand>(
      std::vector{document.get(main).m_children.front()},
      SolidFill(Color(1, 2, 3)))));
    REQUIRE(editor.execute(std::make_unique<InsertNodeCommand>("Insert", main,
      make_header("Added"), make_rectangle_shape(10, 10))));
    REQUIRE(editor.execute(std::make_unique<DeleteCommand>(
      std::vector{document.get(main).m_children[1]})));
    auto widths = get_widths(document, main);
    REQUIRE(editor.execute(
      std::make_unique<DeleteCommand>(std::vector{main})));
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    auto pasted = editor.get_selection().get_primary();
    REQUIRE(find_main_component(document, component) == pasted);
    REQUIRE(get_widths(document, pasted) == widths);
    REQUIRE(get_first_fill(document, pasted) ==
      Fill(SolidFill(Color(1, 2, 3))));
    REQUIRE(get_widths(document, document.get_resources().m_components.at(
      component).m_master) == widths);
  }

  TEST_CASE("other_document_main") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    REQUIRE(editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{ids.m_card})));
    auto main = editor.get_selection().get_primary();
    auto target = PasteTarget();
    target.m_document = "B";
    for(auto& path : {"", "C:/Designs/A.xd"}) {
      auto clipboard = Clipboard();
      REQUIRE(clipboard.copy(document, {main}, estimate_text_bounds, {},
        XdClipboardSource("A", path)));
      auto other = Document();
      import_xd(XdPackage(write_xd(document)), other);
      auto other_editor = Editor(other);
      REQUIRE(other_editor.execute(clipboard.make_paste_command(target)));
      auto pasted = other_editor.get_selection().get_primary();
      auto& role = get_role(other, pasted);
      REQUIRE(role.m_component != get_role(document, main).m_component);
      auto is_main = std::string(path).empty();
      REQUIRE(role.m_is_main == is_main);
      REQUIRE(clipboard.count_missing_mains(other, "B") == is_main);
      auto data = clipboard.make_mime_data();
      auto xd = QMimeData();
      for(auto& format : data->formats()) {
        if(format.contains("com.adobe.xd")) {
          xd.setData(format, make_foreign(data->data(format)));
        }
      }
      auto foreign = Clipboard();
      REQUIRE(foreign.load(xd));
      auto empty = Document();
      auto empty_editor = Editor(empty);
      REQUIRE(empty_editor.execute(foreign.make_paste_command(target)));
      pasted = empty_editor.get_selection().get_primary();
      REQUIRE(get_role(empty, pasted).m_is_main == is_main);
    }
  }

  TEST_CASE("other_document") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_instance, ids.m_loose}));
    auto other = Document();
    auto editor = Editor(other);
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    auto& copies = editor.get_selection().get_nodes();
    REQUIRE(copies.size() == 2);
    REQUIRE(other.get_resources().m_components.contains(ids.m_component));
    REQUIRE(other.find(ids.m_master_shape));
    REQUIRE(get_world_transform(other, copies[0]) ==
      get_world_transform(document, ids.m_instance));
    REQUIRE(get_world_transform(other, copies[1]) ==
      get_world_transform(document, ids.m_loose));
    REQUIRE(other.get(copies[1]).m_header.m_name == "Loose");
    REQUIRE(editor.undo());
    REQUIRE(!other.find(ids.m_master_shape));
  }

  TEST_CASE("other_document_assets") {
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      auto swatch = ColorSwatch();
      swatch.m_name = "Accent";
      swatch.m_color = make_color(0, 0, 255);
      auto swatch_id = transaction.add_swatch(swatch);
      auto style = CharacterStyle();
      style.m_name = "Title";
      style.m_style = document.get(ids.m_label).get_text()->m_base_style;
      auto style_id = transaction.add_character_style(style);
      auto shape = *document.get(ids.m_background).get_shape();
      shape.m_style.m_fill = SolidFill(swatch.m_color, swatch_id);
      transaction.replace_payload(ids.m_background, shape);
      auto text = *document.get(ids.m_label).get_text();
      for(auto& run : text.m_runs) {
        run.m_character_style = style_id;
      }
      transaction.replace_payload(ids.m_label, text);
      transaction.commit();
    }
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_card}));
    auto other = Document();
    auto editor = Editor(other);
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    REQUIRE(other.get_resources().m_swatches.empty());
    REQUIRE(other.get_resources().m_character_styles.empty());
    auto& card = other.get(editor.get_selection().get_primary());
    auto& background = other.get(card.m_children.front());
    REQUIRE(std::get<SolidFill>(background.get_shape()->m_style.m_fill) ==
      std::get<SolidFill>(
        document.get(ids.m_background).get_shape()->m_style.m_fill));
    auto& label = other.get(card.m_children.back());
    REQUIRE(label.get_text()->m_runs ==
      document.get(ids.m_label).get_text()->m_runs);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(other)), reopened);
    auto differences = find_differences(other, reopened);
    std::erase(differences, "document opaque data differs");
    REQUIRE(differences.empty());
  }

  TEST_CASE("other_document_components") {
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto component = document.get_resources().m_components.at(
        ids.m_component);
      component.m_link = ComponentLink("C:\\Designs\\A.xd", "A", 0);
      auto transaction = Transaction(document);
      transaction.replace_component(component);
      transaction.commit();
    }
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_instance}, estimate_text_bounds,
      {}, XdClipboardSource("A", "C:\\Designs\\A.xd")));
    auto other = Document();
    auto editor = Editor(other);
    auto target = PasteTarget();
    target.m_document = "B";
    REQUIRE(editor.execute(clipboard.make_paste_command(target)));
    auto& copy = other.get(editor.get_selection().get_primary());
    REQUIRE(get_world_transform(other, copy.get_id()) ==
      get_world_transform(document, ids.m_instance));
    REQUIRE(copy.m_header.m_name == "Button \xE2\x80\x93 1");
    auto& instance = *copy.get_group()->m_component_instance;
    REQUIRE(instance.m_component != ids.m_component);
    auto& components = other.get_resources().m_components;
    REQUIRE(components.size() == 1);
    auto& component = components.at(instance.m_component);
    REQUIRE(!component.m_link);
    REQUIRE(component.m_name == "Button");
    REQUIRE(component.m_master != ids.m_master);
    REQUIRE(!other.find(ids.m_master_shape));
    auto& master = other.get(component.m_master);
    REQUIRE(master.m_children.size() == 1);
    auto& reference = other.get(copy.m_children.front());
    REQUIRE(reference.get_reference()->m_source == master.m_children.front());
    auto data = clipboard.make_mime_data();
    auto xd = QMimeData();
    for(auto& format : data->formats()) {
      if(format.contains("com.adobe.xd")) {
        xd.setData(format, make_foreign(data->data(format)));
      }
    }
    auto foreign = Clipboard();
    REQUIRE(foreign.load(xd));
    auto pasted = Document();
    auto pasted_editor = Editor(pasted);
    REQUIRE(pasted_editor.execute(foreign.make_paste_command(target)));
    auto& pasted_components = pasted.get_resources().m_components;
    REQUIRE(pasted_components.size() == 1);
    REQUIRE(!pasted_components.contains(ids.m_component));
    REQUIRE(!pasted_components.begin()->second.m_link);
    auto same = Clipboard();
    REQUIRE(same.copy(document, {ids.m_instance}, estimate_text_bounds, {},
      XdClipboardSource("A", "C:\\Designs\\A.xd")));
    auto again = Document();
    auto again_editor = Editor(again);
    REQUIRE(again_editor.execute(same.make_paste_command()));
    REQUIRE(again.get_resources().m_components.contains(ids.m_component));
  }

  TEST_CASE("library_links") {
    auto is_kept = [] (std::string reference) {
      auto document = Document();
      auto ids = build_test_document(document);
      auto component =
        document.get_resources().m_components.at(ids.m_component);
      component.m_link = ComponentLink(std::move(reference), "Library", 0);
      auto transaction = Transaction(document);
      transaction.replace_component(component);
      transaction.commit();
      auto clipboard = Clipboard();
      REQUIRE(clipboard.copy(document, {ids.m_instance}, estimate_text_bounds,
        {}, XdClipboardSource("A", "C:\\Designs\\A.xd")));
      auto other = Document();
      auto editor = Editor(other);
      auto target = PasteTarget();
      target.m_document = "B";
      REQUIRE(editor.execute(clipboard.make_paste_command(target)));
      auto& components = other.get_resources().m_components;
      REQUIRE(components.size() == 1);
      return static_cast<bool>(components.begin()->second.m_link);
    };
    REQUIRE(is_kept("cloud-asset://library/element"));
    REQUIRE(is_kept(R"({"libraryUrn":"urn:aaid:sc:US:1"})"));
    REQUIRE(is_kept("xdcloud:///cloud-asset%3A%2F%2Flibrary"));
    REQUIRE(!is_kept("{library"));
    REQUIRE(!is_kept("https://xd.adobe.com/view/document"));
    REQUIRE(!is_kept(
      "data:text/plain;path=C%3A%5CA.xd;relativePath=A.xd,"));
  }

  TEST_CASE("linked_documents") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto path = std::string("C:/Designs/A.xd");
    auto clipboard = Clipboard();
    REQUIRE(clipboard.get_linked_documents(XdClipboardSource()).empty());
    REQUIRE(clipboard.copy(document, {ids.m_instance}, estimate_text_bounds,
      {}, XdClipboardSource("A", path)));
    auto target = XdClipboardSource("B", "C:/Designs/B.xd");
    REQUIRE(clipboard.get_linked_documents(target) == std::vector{path});
    REQUIRE(clipboard.get_linked_documents(
      XdClipboardSource("A", path)).empty());
    REQUIRE(clipboard.get_linked_documents(
      XdClipboardSource("C", path)).empty());
    auto data = clipboard.make_mime_data();
    auto xd = QMimeData();
    for(auto& format : data->formats()) {
      if(format.contains("com.adobe.xd")) {
        xd.setData(format, make_foreign(data->data(format)));
      }
    }
    auto foreign = Clipboard();
    REQUIRE(foreign.load(xd));
    REQUIRE(foreign.get_linked_documents(target) == std::vector{path});
    auto unsaved = Clipboard();
    REQUIRE(unsaved.copy(document, {ids.m_instance}, estimate_text_bounds,
      {}, XdClipboardSource("A", "")));
    REQUIRE(unsaved.get_linked_documents(target).empty());
    {
      auto component = document.get_resources().m_components.at(
        ids.m_component);
      component.m_link = ComponentLink("{\"id\":\"1\"}", "Library", 0);
      auto transaction = Transaction(document);
      transaction.replace_component(component);
      transaction.commit();
    }
    auto library = Clipboard();
    REQUIRE(library.copy(document, {ids.m_instance}, estimate_text_bounds,
      {}, XdClipboardSource("A", path)));
    REQUIRE(library.get_linked_documents(target).empty());
  }

  TEST_CASE("system_clipboard") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto clipboard = Clipboard();
    REQUIRE(!clipboard.make_mime_data());
    REQUIRE(clipboard.copy(document, {ids.m_card, ids.m_loose}));
    auto data = clipboard.make_mime_data();
    REQUIRE(Clipboard::is_loadable(*data));
    auto receiver = Clipboard();
    REQUIRE(receiver.load(*data));
    auto xd_format = data->formats()[1];
    REQUIRE(receiver.make_mime_data()->data(xd_format) ==
      data->data(xd_format));
    auto get_xd = [] (const QMimeData& data) {
      auto xd = std::make_unique<QMimeData>();
      for(auto& format : data.formats()) {
        if(format.contains("com.adobe.xd")) {
          xd->setData(format, make_foreign(data.data(format)));
        }
      }
      return xd;
    };
    auto xd = get_xd(*data);
    REQUIRE(!xd->formats().isEmpty());
    auto foreign = Clipboard();
    REQUIRE(foreign.load(*xd));
    auto other = Document();
    auto editor = Editor(other);
    REQUIRE(editor.execute(foreign.make_paste_command()));
    auto& copies = editor.get_selection().get_nodes();
    REQUIRE(copies.size() == 2);
    REQUIRE(other.get(copies[0]).m_header.m_name == "Card");
    REQUIRE(other.get(copies[0]).m_children.size() == 2);
    REQUIRE(get_world_transform(other, copies[0]) ==
      get_world_transform(document, ids.m_card));
    REQUIRE(get_world_transform(other, copies[1]) ==
      get_world_transform(document, ids.m_loose));
    auto board = add_artboard(other, "Board", Rect(1000, 0, 300, 300));
    REQUIRE(clipboard.copy(document, {ids.m_card}));
    REQUIRE(foreign.load(*get_xd(*clipboard.make_mime_data())));
    auto target = PasteTarget();
    target.m_focus = board;
    REQUIRE(editor.execute(foreign.make_paste_command(target)));
    auto focused = editor.get_selection().get_primary();
    REQUIRE(other.get(focused).m_parent == board);
    REQUIRE(get_world_transform(other, focused) ==
      make_translation(1010, 20));
  }

  TEST_CASE("paste_appearance") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto source = make_rectangle_shape(40, 40);
    std::get<RectangleShape>(source.m_geometry).m_radii =
      CornerRadii(5, 5, 5, 5);
    source.m_style.m_fill = SolidFill(make_color(0, 0, 255));
    source.m_style.m_stroke = Stroke(make_color(255, 0, 0), 3);
    source.m_style.m_effects.push_back(DropShadow(Point(0, 3), 6,
      make_color(0, 0, 0), true));
    auto header = make_header("Source");
    header.m_opacity = 0.5;
    auto rectangle = NodeId();
    {
      auto transaction = Transaction(document);
      rectangle = transaction.append(ids.m_artboard, header, source);
      transaction.commit();
    }
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    REQUIRE(!clipboard.make_paste_appearance_command({ids.m_ellipse}));
    REQUIRE(clipboard.copy(document, {rectangle}));
    REQUIRE(!clipboard.make_paste_appearance_command({}));
    auto command = clipboard.make_paste_appearance_command(
      {ids.m_ellipse, ids.m_background});
    REQUIRE(command->get_label() == "Paste Appearance");
    REQUIRE(editor.execute(std::move(command)));
    REQUIRE(editor.execute(
      clipboard.make_paste_appearance_command({ids.m_artboard})));
    auto& ellipse = document.get(ids.m_ellipse);
    REQUIRE(ellipse.m_header.m_opacity == 0.5);
    REQUIRE(ellipse.get_shape()->m_style == source.m_style);
    REQUIRE(std::holds_alternative<EllipseShape>(
      ellipse.get_shape()->m_geometry));
    auto& background = *document.get(ids.m_background).get_shape();
    REQUIRE(std::get<RectangleShape>(background.m_geometry).m_radii ==
      CornerRadii(5, 5, 5, 5));
    REQUIRE(document.get(ids.m_artboard).get_artboard()->m_background ==
      source.m_style.m_fill);
    REQUIRE(editor.execute(
      clipboard.make_paste_appearance_command({ids.m_label})));
    auto& label = *document.get(ids.m_label).get_text();
    REQUIRE(get_runs(label).front().m_style.m_color ==
      make_color(0, 0, 255));
    REQUIRE(!label.m_style.m_stroke->m_is_enabled);
    REQUIRE(clipboard.copy(document, {ids.m_card}));
    REQUIRE(editor.execute(
      clipboard.make_paste_appearance_command({ids.m_loose})));
    auto& loose = *document.get(ids.m_loose).get_shape();
    REQUIRE(loose.m_style.m_fill == Fill(SolidFill(make_color(0, 0, 255))));
    REQUIRE(clipboard.copy(document, {ids.m_ellipse, ids.m_loose}));
    REQUIRE(!clipboard.make_paste_appearance_command({ids.m_card}));
    auto text = QMimeData();
    text.setText("Words");
    REQUIRE(clipboard.load(text));
    REQUIRE(!clipboard.make_paste_appearance_command({ids.m_card}));
  }

  TEST_CASE("text_appearance_alignment") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto measurer = [] (const Text& text) {
      auto width = 5 * get_runs(text).front().m_style.m_font.m_size;
      auto alignment = text.m_paragraph_style.m_alignment;
      if(alignment == TextAlignment::CENTER) {
        return Rect(-width / 2, -12, width, 16);
      } else if(alignment == TextAlignment::RIGHT) {
        return Rect(-width, -12, width, 16);
      }
      return Rect(0, -12, width, 16);
    };
    auto source = *document.get(ids.m_label).get_text();
    source.m_paragraph_style.m_alignment = TextAlignment::RIGHT;
    auto edit = TextStyleEdit();
    edit.m_size = 30;
    source = edit_text_style(
      source, TextRange(0, source.m_content->size()), edit);
    auto text = NodeId();
    {
      auto transaction = Transaction(document);
      text = transaction.append(
        ids.m_artboard, make_header("Source"), source);
      transaction.commit();
    }
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    auto before = document.get(ids.m_label).m_header.m_transform;
    REQUIRE(clipboard.copy(document, {text}));
    REQUIRE(editor.execute(
      clipboard.make_paste_appearance_command({ids.m_label}, measurer)));
    auto& label = document.get(ids.m_label);
    REQUIRE(label.get_text()->m_paragraph_style.m_alignment ==
      TextAlignment::RIGHT);
    REQUIRE(label.m_header.m_transform ==
      before * make_translation(150, 0));
    REQUIRE(editor.undo());
    REQUIRE(document.get(ids.m_label).m_header.m_transform == before);
  }

  TEST_CASE("group_appearance") {
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto loose = *document.get(ids.m_loose).get_shape();
      std::get<RectangleShape>(loose.m_geometry).m_radii =
        CornerRadii(3, 3, 3, 3);
      loose.m_style.m_stroke = Stroke(make_color(0, 255, 0), 4);
      loose.m_style.m_effects.push_back(DropShadow(Point(0, 3), 6,
        make_color(0, 0, 0), true));
      auto label = *document.get(ids.m_label).get_text();
      label.m_style.m_fill = SolidFill(make_color(255, 0, 0));
      auto transaction = Transaction(document);
      transaction.replace_payload(ids.m_loose, loose);
      transaction.replace_payload(ids.m_label, label);
      transaction.commit();
    }
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_card}));
    REQUIRE(editor.execute(
      clipboard.make_paste_appearance_command({ids.m_loose})));
    auto& loose = *document.get(ids.m_loose).get_shape();
    REQUIRE(loose.m_style.m_fill == Fill(SolidFill(make_color(255, 0, 0))));
    REQUIRE(loose.m_style.m_effects.empty());
    REQUIRE(std::get<RectangleShape>(loose.m_geometry).m_radii ==
      CornerRadii(0, 0, 0, 0));
    REQUIRE(loose.m_style.m_stroke->m_is_enabled);
    REQUIRE(loose.m_style.m_stroke->m_color == make_color(0, 255, 0));
  }

  TEST_CASE("paste_into_visible_artboard") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_ellipse}));
    auto target = make_target({}, Rect(300, 400, 400, 200));
    target.m_focus = ids.m_artboard;
    REQUIRE(editor.execute(clipboard.make_paste_command(target)));
    auto& copy = document.get(editor.get_selection().get_primary());
    REQUIRE(copy.m_parent == ids.m_artboard);
    REQUIRE(*get_world_bounds(document, copy.get_id()) ==
      Rect(383, 497, 10, 6));
  }

  TEST_CASE("xd_components_and_images") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto image = ImageResource();
    image.m_id = generate_node_id();
    image.m_media_type = "image/png";
    image.m_data = Shared(std::vector<std::byte>(
      {std::byte(1), std::byte(2), std::byte(3)}));
    {
      auto transaction = Transaction(document);
      transaction.add_image(image);
      auto shape = *document.get(ids.m_master_shape).get_shape();
      auto fill = ImageFill();
      fill.m_image = image.m_id;
      fill.m_size = Size(8, 8);
      shape.m_style.m_fill = fill;
      transaction.replace_payload(ids.m_master_shape, Box<Shape>(shape));
      transaction.commit();
    }
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_instance}));
    auto data = clipboard.make_mime_data();
    auto xd = std::make_unique<QMimeData>();
    for(auto& format : data->formats()) {
      if(format.contains("com.adobe.xd")) {
        xd->setData(format, make_foreign(data->data(format)));
      }
    }
    auto foreign = Clipboard();
    REQUIRE(foreign.load(*xd));
    auto other = Document();
    auto editor = Editor(other);
    REQUIRE(editor.execute(foreign.make_paste_command()));
    auto& copy = other.get(editor.get_selection().get_primary());
    auto& instance = *copy.get_group()->m_component_instance;
    REQUIRE(instance.m_component == ids.m_component);
    auto& components = other.get_resources().m_components;
    REQUIRE(components.contains(ids.m_component));
    auto& master = other.get(components.at(ids.m_component).m_master);
    REQUIRE(master.m_children.size() == 1);
    auto& fill = std::get<ImageFill>(
      other.get(master.m_children.front()).get_shape()->m_style.m_fill);
    REQUIRE(fill.m_image == image.m_id);
    REQUIRE(other.get_resources().m_images.at(image.m_id).m_data ==
      image.m_data);
  }

  TEST_CASE("other_document_images") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto make_image = [] (std::byte value) {
      auto image = ImageResource();
      image.m_id = generate_node_id();
      image.m_media_type = "image/png";
      image.m_data = Shared(std::vector<std::byte>({value}));
      return image;
    };
    auto first = make_image(std::byte(1));
    auto second = make_image(std::byte(2));
    auto third = make_image(std::byte(3));
    auto fourth = make_image(std::byte(4));
    auto masked = NodeId();
    {
      auto transaction = Transaction(document);
      for(auto& image : {first, second, third, fourth}) {
        transaction.add_image(image);
      }
      auto shape = *document.get(ids.m_loose).get_shape();
      auto fill = ImageFill();
      fill.m_image = first.m_id;
      shape.m_style.m_fill = fill;
      shape.m_repeat_fills.push_back(fill);
      fill.m_image = second.m_id;
      shape.m_repeat_fills.push_back(fill);
      transaction.replace_payload(ids.m_loose, Box<Shape>(shape));
      auto group = Group();
      auto mask = MaskShape(Matrix(), RectangleShape(Rect(0, 0, 20, 20)));
      auto style = Style();
      fill.m_image = third.m_id;
      style.m_fill = fill;
      mask.m_style = style;
      auto layer = make_rectangle_shape(20, 20);
      fill.m_image = fourth.m_id;
      layer.m_style.m_fill = fill;
      auto header = make_header("Layer");
      header.m_id = generate_node_id();
      mask.m_layers = MaskLayers(std::vector{Node(
        std::move(header), layer, NodeId(), std::vector<NodeId>())});
      group.m_mask = Mask();
      group.m_mask->m_shapes.push_back(mask);
      masked = transaction.append(NodeId(), make_header("Masked"), group);
      transaction.append(masked, make_header("Inside"),
        make_rectangle_shape(10, 10));
      transaction.commit();
    }
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_loose, masked}));
    auto other = Document();
    auto editor = Editor(other);
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    auto& images = other.get_resources().m_images;
    REQUIRE(images.contains(first.m_id));
    REQUIRE(images.contains(second.m_id));
    REQUIRE(images.contains(third.m_id));
    REQUIRE(images.contains(fourth.m_id));
  }

  TEST_CASE("other_document_videos") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto make_image = [] (std::byte value) {
      auto image = ImageResource();
      image.m_id = generate_node_id();
      image.m_media_type = "image/png";
      image.m_data = Shared(std::vector<std::byte>({value}));
      return image;
    };
    auto poster = make_image(std::byte(1));
    auto media = make_image(std::byte(2));
    {
      auto transaction = Transaction(document);
      transaction.add_image(poster);
      transaction.add_image(media);
      auto shape = *document.get(ids.m_loose).get_shape();
      auto video = Video();
      video.m_poster.m_image = poster.m_id;
      video.m_media = media.m_id;
      shape.m_video = video;
      transaction.replace_payload(ids.m_loose, Box<Shape>(shape));
      transaction.commit();
    }
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_loose}));
    auto other = Document();
    auto editor = Editor(other);
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    auto& images = other.get_resources().m_images;
    REQUIRE(images.contains(poster.m_id));
    REQUIRE(images.contains(media.m_id));
  }

  TEST_CASE("xd_embedded_images") {
    auto image = QByteArray("embedded image");
    auto uid = QString::fromLatin1(
      QCryptographicHash::hash(image, QCryptographicHash::Md5).toHex());
    auto json = QString(R"({"version":"1.5.0","children":[{"type":"shape",)"
      R"("name":"Logo","meta":{"ux":{"sourceGuid":)"
      R"("5c6f2d43-7d8e-4e5b-9a3f-0c1d2e3f4a5b"}},"transform":{"a":1,"b":0,)"
      R"("c":0,"d":1,"tx":0,"ty":0},"style":{"fill":{"type":"pattern",)"
      R"("pattern":{"width":536,"height":200,"meta":{"ux":{"scaleBehavior":)"
      R"("fill","uid":"%1"}},"href":"/Users/missing/logo.png"}}},"shape":{)"
      R"("type":"rect","x":0,"y":0,"width":134,"height":50}}],"resources":{)"
      R"("gradients":{},"clipPaths":{},"patterns":{}},"artboards":{},)"
      R"("meta":{"ux":{"groupItems":false,"docId":)"
      R"("14f646c2-d2fb-48a4-b1c8-905eba2cc124"}}})").arg(uid);
    json.append(QChar(0));
    auto data = QMimeData();
    data.setData("application/x-qt-windows-mime;value=\"com.adobe.xd\"",
      QByteArray(reinterpret_cast<const char*>(json.utf16()),
        json.size() * static_cast<qsizetype>(sizeof(char16_t))));
    data.setData(
      "application/x-qt-windows-mime;value=\"Scalable Vector Graphics\"",
      "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\""
      "http://www.w3.org/1999/xlink\"><image width=\"134\" height=\"50\" "
      "xlink:href=\"data:image/png;base64," + image.toBase64() +
      "\"/></svg>");
    auto clipboard = Clipboard();
    REQUIRE(clipboard.load(data));
    auto document = Document();
    auto editor = Editor(document);
    REQUIRE(editor.execute(clipboard.make_paste_command()));
    auto& images = document.get_resources().m_images;
    REQUIRE(images.size() == 1);
    auto& bytes = *images.begin()->second.m_data;
    REQUIRE(QByteArray(reinterpret_cast<const char*>(bytes.data()),
      static_cast<qsizetype>(bytes.size())) == image);
  }

  TEST_CASE("image_files") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto image = ImageResource();
    image.m_id = generate_node_id();
    image.m_media_type = "image/png";
    image.m_data = Shared(std::vector<std::byte>({std::byte(9)}));
    {
      auto transaction = Transaction(document);
      transaction.add_image(image);
      auto shape = *document.get(ids.m_background).get_shape();
      auto fill = ImageFill();
      fill.m_image = image.m_id;
      fill.m_size = Size(1, 1);
      shape.m_style.m_fill = fill;
      transaction.replace_payload(ids.m_background, Box<Shape>(shape));
      transaction.commit();
    }
    auto temporary = QTemporaryDir();
    REQUIRE(temporary.isValid());
    auto directory = std::filesystem::path(temporary.path().toStdU16String());
    auto list = [&] {
      auto paths = std::vector<std::filesystem::path>();
      for(auto& entry : std::filesystem::directory_iterator(directory)) {
        paths.push_back(entry.path());
      }
      return paths;
    };
    auto clipboard = Clipboard(directory);
    REQUIRE(clipboard.copy(document, {ids.m_card}));
    auto first = list();
    REQUIRE(first.size() == 1);
    REQUIRE(std::filesystem::is_regular_file(
      first.front() / to_uid(image.m_id)));
    auto other = Clipboard(directory);
    REQUIRE(other.copy(document, {ids.m_card}));
    auto second = list();
    REQUIRE(second.size() == 1);
    REQUIRE(second.front() != first.front());
    REQUIRE(clipboard.copy(document, {ids.m_loose}));
    REQUIRE(list().empty());
    REQUIRE(clipboard.copy(document, {ids.m_card}));
    auto current = list().front();
    auto data = clipboard.make_mime_data();
    auto now = std::filesystem::last_write_time(current);
    auto older = directory / "older";
    std::filesystem::create_directory(older);
    std::filesystem::last_write_time(older, now - std::chrono::hours(1));
    auto stray = directory / "stray";
    std::ofstream(stray).put('x');
    std::filesystem::last_write_time(stray, now - std::chrono::hours(1));
    auto later = directory / "later";
    std::filesystem::create_directory(later);
    std::filesystem::last_write_time(later, now + std::chrono::hours(1));
    Clipboard::remove_stale_images(directory, data.get());
    REQUIRE(std::filesystem::exists(current));
    REQUIRE(std::filesystem::exists(later));
    REQUIRE(!std::filesystem::exists(older));
    REQUIRE(!std::filesystem::exists(stray));
    auto foreign = QMimeData();
    foreign.setText("Other");
    Clipboard::remove_stale_images(directory, &foreign);
    REQUIRE(list().empty());
  }

  TEST_CASE("release_system_data") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto clipboard = Clipboard(std::filesystem::path());
    REQUIRE(clipboard.copy(document, {ids.m_card}));
    QGuiApplication::clipboard()->setMimeData(
      clipboard.make_mime_data().release());
    Clipboard::release_system_data();
    auto data = QGuiApplication::clipboard()->mimeData();
    REQUIRE(data);
    REQUIRE(Clipboard::is_loadable(*data));
    QGuiApplication::clipboard()->clear();
  }

  TEST_CASE("svg") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    auto text = QMimeData();
    text.setText(R"svg(<svg xmlns="http://www.w3.org/2000/svg"><rect
      width="40" height="20" fill="#0f0"/><circle cx="5" cy="5"
      r="5"/></svg>)svg");
    REQUIRE(Clipboard::is_loadable(text));
    REQUIRE(clipboard.load(text));
    auto view = Rect(0, 0, 600, 600);
    REQUIRE(editor.execute(
      clipboard.make_paste_command(make_target({}, view))));
    auto& group = document.get(editor.get_selection().get_primary());
    REQUIRE(group.m_parent == ids.m_artboard);
    REQUIRE(group.get_group());
    REQUIRE(group.m_children.size() == 2);
    REQUIRE(group.m_header.m_name == "Group 1");
    auto& box = document.get(group.m_children.front());
    REQUIRE(box.m_header.m_name == "Rectangle 1");
    REQUIRE(box.get_shape()->m_style.m_fill ==
      Fill(SolidFill(make_color(0, 255, 0))));
    REQUIRE(document.get(group.m_children.back()).m_header.m_name ==
      "Ellipse 1");
    auto markup = QMimeData();
    markup.setData(
      "application/x-qt-windows-mime;value=\"Scalable Vector Graphics\"",
      R"svg(<svg
      xmlns="http://www.w3.org/2000/svg"><path id="Mark"
      d="M0 0L5 5"/></svg>)svg");
    REQUIRE(clipboard.load(markup));
    REQUIRE(editor.execute(
      clipboard.make_paste_command(make_target({}, view))));
    auto& mark = document.get(editor.get_selection().get_primary());
    REQUIRE(mark.m_header.m_name == "Mark");
    REQUIRE(std::holds_alternative<PathShape>(
      mark.get_shape()->m_geometry));
  }

  TEST_CASE("svg_failures") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {ids.m_loose}));
    auto text = QMimeData();
    text.setText(R"svg(<svg xmlns="http://www.w3.org/2000/svg"><defs><rect
      id="r" width="1" height="1"/></defs><use href="#r"/><circle r="5"/>
      </svg>)svg");
    REQUIRE(!clipboard.load(text));
    REQUIRE(!clipboard.make_paste_command());
    auto failed = QMimeData();
    failed.setText(R"svg(<svg xmlns="http://www.w3.org/2000/svg"><defs><filter
      id="u"><feOffset dx="5px" dy="2"/><feGaussianBlur stdDeviation="2"/>
      <feFlood/><feComposite operator="in"/></filter></defs><rect width="1"
      height="1" filter="url(#u)"/></svg>)svg");
    REQUIRE(clipboard.load(failed));
    auto editor = Editor(document);
    REQUIRE(editor.execute(clipboard.make_paste_command(
      make_target({}, Rect(0, 0, 600, 600)))));
    auto& empty = document.get(editor.get_selection().get_primary());
    REQUIRE(empty.get_group());
    REQUIRE(empty.m_children.empty());
    REQUIRE(get_world_transform(document, empty.get_id()) == Matrix());
    auto mixed = QMimeData();
    mixed.setText(R"svg(<svg xmlns="http://www.w3.org/2000/svg"><defs><filter
      id="u"><feOffset dx="5px" dy="2"/><feGaussianBlur stdDeviation="2"/>
      <feFlood/><feComposite operator="in"/></filter></defs><g><rect
      width="50" height="50" filter="url(#u)"/></g><circle cx="200" cy="25"
      r="25"/></svg>)svg");
    REQUIRE(clipboard.load(mixed));
    REQUIRE(editor.execute(clipboard.make_paste_command(
      make_target({}, Rect(0, 0, 600, 600)))));
    auto& placed = document.get(editor.get_selection().get_primary());
    REQUIRE(placed.m_children.size() == 2);
    auto circle = *get_world_bounds(document, placed.m_children[1]);
    auto& anchored = document.get(placed.m_children[0]);
    REQUIRE(anchored.m_children.empty());
    REQUIRE(get_world_transform(document, anchored.get_id()) == Matrix());
    auto lone = QMimeData();
    lone.setText(R"svg(<svg xmlns="http://www.w3.org/2000/svg"><circle
      cx="200" cy="25" r="25"/></svg>)svg");
    REQUIRE(clipboard.load(lone));
    REQUIRE(editor.execute(clipboard.make_paste_command(
      make_target({}, Rect(0, 0, 600, 600)))));
    REQUIRE(*get_world_bounds(document, editor.get_selection().get_primary())
      == circle);
  }

  TEST_CASE("svg_fonts") {
    auto document = Document();
    build_test_document(document);
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    auto text = QMimeData();
    text.setText(R"svg(<svg xmlns="http://www.w3.org/2000/svg"><text x="10"
      y="30" font-family="NoSuchFont, Arial">Two</text><text x="10" y="70"
      font-family="'Courier New', Arial">One</text></svg>)svg");
    REQUIRE(clipboard.load(text));
    REQUIRE(editor.execute(clipboard.make_paste_command(
      make_target({}, Rect(0, 0, 600, 600)))));
    auto& group = document.get(editor.get_selection().get_primary());
    REQUIRE(group.m_children.size() == 2);
    auto& missing = document.get(group.m_children[0]).get_text()->
      m_base_style.m_font;
    REQUIRE(missing.m_family == "Segoe UI");
    REQUIRE(missing.m_postscript_name == "SegoeUI");
    auto& courier = document.get(group.m_children[1]).get_text()->
      m_base_style.m_font;
    REQUIRE(courier.m_family == "Courier New");
    REQUIRE(courier.m_postscript_name == "CourierNewPSMT");
  }

  TEST_CASE("svg_line_spacing") {
    auto document = Document();
    build_test_document(document);
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    auto text = QMimeData();
    text.setText(R"svg(<svg xmlns="http://www.w3.org/2000/svg"><text
      font-family="Arial" font-size="20"><tspan x="10" y="30">A</tspan><tspan
      x="10" y="53">B</tspan><tspan x="10" y="106">C</tspan></text>
      </svg>)svg");
    REQUIRE(clipboard.load(text));
    REQUIRE(editor.execute(clipboard.make_paste_command(
      make_target({}, Rect(0, 0, 600, 600)))));
    auto& node = document.get(editor.get_selection().get_primary());
    auto& pasted = *node.get_text();
    REQUIRE(*pasted.m_content == u"A\nB\n\nC");
    REQUIRE(pasted.m_runs.size() == 3);
    REQUIRE(pasted.m_runs[1].m_style.m_font.m_size == 27.42729949951172);
    auto spacer = [&] (const QString& family, int size, int y2, int y3) {
      auto markup = QMimeData();
      markup.setText(QString(R"svg(<svg xmlns="http://www.w3.org/2000/svg"
        ><text font-family="%1" font-size="%2"><tspan x="10" y="30">A</tspan
        ><tspan x="10" y="%3">B</tspan><tspan x="10" y="%4">C</tspan></text>
        </svg>)svg").arg(family).arg(size).arg(y2).arg(y3));
      REQUIRE(clipboard.load(markup));
      REQUIRE(editor.execute(clipboard.make_paste_command(
        make_target({}, Rect(0, 0, 600, 600)))));
      auto& spaced = *document.get(
        editor.get_selection().get_primary()).get_text();
      REQUIRE(spaced.m_runs.size() == 3);
      return spaced.m_runs[1].m_style.m_font.m_size;
    };
    REQUIRE(spacer("Georgia", 20, 53, 103) == 24.014089584350586);
    REQUIRE(spacer("Arial", 18, 51, 97) == 23.19403076171875);
    REQUIRE(spacer("Arial", 15, 47, 86) == 19.904529571533203);
  }

  TEST_CASE("svg_split_positions") {
    auto document = Document();
    build_test_document(document);
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    auto positions = [&] (const QString& markup) {
      auto text = QMimeData();
      text.setText(markup);
      REQUIRE(clipboard.load(text));
      REQUIRE(editor.execute(clipboard.make_paste_command(
        make_target({}, Rect(0, 0, 600, 600)))));
      auto& group = document.get(editor.get_selection().get_primary());
      auto result = std::vector<double>();
      for(auto& child : group.m_children) {
        result.push_back(document.get(child).m_header.m_transform.m_tx);
      }
      return result;
    };
    auto make = [] (const QString& family, const QString& size,
        const QString& x, const QStringList& runs) {
      auto spans = QString();
      for(auto i = 0; i != runs.size(); ++i) {
        spans += QString(R"(<tspan%1>%2</tspan>)").arg(
          i % 2 == 0 ? R"( stroke="#f00")" : "", runs[i]);
      }
      return QString(R"svg(<svg xmlns="http://www.w3.org/2000/svg"><text
        x="%1" y="30" font-family="%2" font-size="%3">%4</text></svg>)svg").
        arg(x, family, size, spans);
    };
    REQUIRE(positions(make("Arial", "20", "10", {"W", "i", "m"})) ==
      std::vector<double>({10, 29, 33}));
    REQUIRE(positions(make("Times New Roman", "17", "10.4", {"A", "m", "i"}))
      == std::vector<double>({10.399999618530273, 22.399999618530273,
        35.400001525878906}));
    REQUIRE(positions(make("Georgia", "31", "10", {"m", "W", "i"})) ==
      std::vector<double>({10, 37, 68}));
    REQUIRE(positions(make("Verdana", "13", "10.6", {"i", "i", "i", "i"})) ==
      std::vector<double>({10.600000381469727, 14.600000381469727,
        18.600000381469727, 22.600000381469727}));
    REQUIRE(positions(make("Arial", "23", "10", {"mmm", "A", "W"})) ==
      std::vector<double>({10, 67, 82}));
  }

  TEST_CASE("svg_group") {
    auto document = Document();
    build_test_document(document);
    auto artboard =
      add_artboard(document, "Square", Rect(1000, 0, 400, 400));
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    auto text = QMimeData();
    text.setText(R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="200"
      height="150"><g transform="translate(50,30)"><rect x="10" y="20"
      width="40" height="30" fill="#ff8800"/><rect x="70" y="60" width="30"
      height="20" fill="#0088ff"/></g></svg>)svg");
    REQUIRE(clipboard.load(text));
    REQUIRE(editor.execute(clipboard.make_paste_command(
      make_target({artboard}, Rect(0, 0, 2000, 2000)))));
    auto& selection = editor.get_selection().get_nodes();
    REQUIRE(selection.size() == 1);
    auto& group = document.get(selection.front());
    REQUIRE(group.m_parent == artboard);
    REQUIRE(group.m_header.m_name == "Group 1");
    REQUIRE(group.m_header.m_transform == make_translation(145, 150));
    REQUIRE(group.m_children.size() == 2);
    auto& first = document.get(group.m_children[0]);
    REQUIRE(first.m_header.m_name == "Rectangle 1");
    REQUIRE(first.m_header.m_transform == make_translation(10, 20));
    auto& second = document.get(group.m_children[1]);
    REQUIRE(second.m_header.m_name == "Rectangle 2");
    REQUIRE(second.m_header.m_transform == make_translation(70, 60));
  }

  TEST_CASE("svg_features") {
    auto document = Document();
    build_test_document(document);
    auto artboard =
      add_artboard(document, "Board", Rect(1000, 0, 420, 320));
    auto editor = Editor(document);
    auto paste = [&] (const QString& markup) -> const Node& {
      auto clipboard = Clipboard();
      auto text = QMimeData();
      text.setText(markup);
      REQUIRE(clipboard.load(text));
      REQUIRE(editor.execute(clipboard.make_paste_command(
        make_target({artboard}, Rect(0, 0, 3000, 3000)))));
      return document.get(editor.get_selection().get_primary());
    };
    auto& clipped = paste(R"svg(<svg xmlns="http://www.w3.org/2000/svg"
      width="200" height="200"><defs><clipPath id="c"><circle cx="100"
      cy="100" r="60"/></clipPath></defs><rect x="20" y="20" width="160"
      height="160" fill="#22aa66" clip-path="url(#c)"/></svg>)svg");
    REQUIRE(clipped.m_header.m_name == "Group 1");
    REQUIRE(clipped.get_group()->m_mask);
    REQUIRE(clipped.m_header.m_transform == make_translation(130, 80));
    auto& switched = paste(R"svg(<svg xmlns="http://www.w3.org/2000/svg"
      width="160" height="100"><switch><foreignObject width="1"
      height="1"/><g><rect x="20" y="20" width="100" height="60"
      fill="#996633"/></g></switch></svg>)svg");
    REQUIRE(switched.m_header.m_name == "Group 2");
    REQUIRE(switched.m_parent == artboard);
    REQUIRE(switched.m_children.empty());
    REQUIRE(switched.m_header.m_transform == make_translation(210, 160));
    auto& text = paste(R"svg(<svg xmlns="http://www.w3.org/2000/svg"
      width="300" height="80"><text x="10" y="40" font-family="Arial"
      font-size="24" fill="#333">Hello <tspan
      font-weight="bold">World</tspan></text></svg>)svg");
    REQUIRE(text.m_header.m_name == "Hello World");
    auto& content = *text.get_text();
    REQUIRE(content.m_base_style.m_font.m_postscript_name == "Arial-BoldMT");
    REQUIRE(content.m_runs.front().m_style.m_font.m_postscript_name ==
      "ArialMT");
    auto markup = QString(R"svg(<svg
      xmlns="http://www.w3.org/2000/svg" width="200" height="200"><defs>
      <clipPath id="n"><circle cx="50" cy="50" r="40"/></clipPath></defs>
      <rect width="100" height="100" clip-path="url(#n)"/><circle cx="150"
      cy="150" r="20"/></svg>)svg");
    auto& nested = paste(markup);
    REQUIRE(nested.m_header.m_name == "Group 4");
    REQUIRE(document.get(nested.m_children.front()).m_header.m_name ==
      "Group 3");
    set_language(Language::GERMAN);
    auto& localized = paste(markup);
    set_language(Language::ENGLISH);
    REQUIRE(localized.m_header.m_name == "Gruppe 2");
    REQUIRE(document.get(localized.m_children.front()).m_header.m_name ==
      "Gruppe 1");
    REQUIRE(document.get(localized.m_children.back()).m_header.m_name ==
      "Ellipse 2");
  }

  TEST_CASE("image_on_pasteboard") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    auto image = QImage(50, 40, QImage::Format_RGBA8888);
    image.fill(QColor(255, 128, 0));
    auto data = QMimeData();
    data.setImageData(image);
    REQUIRE(clipboard.load(data));
    auto target = make_target({}, Rect(2000, 2000, 600, 600));
    target.m_focus = ids.m_artboard;
    REQUIRE(editor.execute(clipboard.make_paste_command(target)));
    auto& picture = document.get(editor.get_selection().get_primary());
    REQUIRE(picture.m_parent.is_nil());
    REQUIRE(document.is_on_canvas(picture.get_id()));
    REQUIRE(*get_world_bounds(document, picture.get_id()) ==
      Rect(2275, 2280, 50, 40));
    REQUIRE(picture.m_header.m_aspect_lock == Size(50, 40));
    auto& fill = std::get<ImageFill>(picture.get_shape()->m_style.m_fill);
    auto& bytes = *document.get_resources().m_images.at(fill.m_image).m_data;
    auto digest = QCryptographicHash::hash(QByteArray(
      reinterpret_cast<const char*>(bytes.data()),
      static_cast<qsizetype>(bytes.size())), QCryptographicHash::Md5);
    REQUIRE(QByteArray(reinterpret_cast<const char*>(
      fill.m_image.get_bytes().data()), NodeId::SIZE) == digest);
  }

  TEST_CASE("content_in_repeat_grid_cell") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto grid = NodeId();
    auto cells = std::vector<NodeId>();
    auto tiles = std::vector<NodeId>();
    auto groups = std::vector<NodeId>();
    auto left = NodeId();
    auto right = NodeId();
    {
      auto transaction = Transaction(document);
      auto place = make_header("Left");
      place.m_transform = make_translation(300, 20);
      left = transaction.append(
        ids.m_artboard, place, make_rectangle_shape(10, 10));
      place = make_header("Right");
      place.m_transform = make_translation(320, 30);
      right = transaction.append(
        ids.m_artboard, place, make_rectangle_shape(10, 10));
      auto group = Group();
      group.m_repeat_grid =
        RepeatGrid(Size(40, 30), 10, 10, 2, 1, Size(90, 30));
      auto header = make_header("Grid");
      header.m_transform = make_translation(100, 200);
      grid = transaction.append(ids.m_artboard, header, group);
      for(auto i = 0; i != 2; ++i) {
        auto cell = make_header("Cell");
        cell.m_transform = make_translation(50 * i, 0);
        cells.push_back(transaction.append(grid, cell, Group()));
        tiles.push_back(transaction.append(
          cells.back(), make_header("Tile"), make_rectangle_shape(40, 30)));
        groups.push_back(transaction.append(
          cells.back(), make_header("Group"), Group()));
        auto dot = make_header("Dot");
        dot.m_transform = make_translation(0, 10);
        transaction.append(
          groups.back(), dot, make_rectangle_shape(20, 10));
      }
      transaction.commit();
    }
    auto& artboard = document.get(ids.m_artboard).get_artboard()->m_frame;
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    auto image = QImage(12, 12, QImage::Format_RGBA8888);
    image.fill(QColor(255, 128, 0));
    auto data = QMimeData();
    data.setImageData(image);
    REQUIRE(clipboard.load(data));
    auto paste = [&] (const NodeId& container, const Rect& view) {
      auto target = make_target({tiles[1]}, view);
      target.m_focus = ids.m_artboard;
      target.m_container = container;
      REQUIRE(editor.execute(clipboard.make_paste_command(target)));
      return editor.get_selection().get_primary();
    };
    auto tile = *get_world_bounds(document, tiles[1]);
    auto view = Rect(artboard.m_x, artboard.m_y, 400, 400);
    auto picture = paste(cells[1], view);
    REQUIRE(document.get(picture).m_parent == cells[1]);
    REQUIRE(*get_world_bounds(document, picture) ==
      Rect(tile.m_x + 14, tile.m_y + 9, 12, 12));
    REQUIRE(editor.undo());
    view = Rect(tile.m_x + 20, tile.m_y - 100, 200, 200);
    picture = paste(cells[1], view);
    REQUIRE(document.get(picture).m_parent == cells[1]);
    REQUIRE(*get_world_bounds(document, picture) ==
      Rect(tile.m_x + 24, tile.m_y + 9, 12, 12));
    REQUIRE(editor.undo());
    view = Rect(tile.m_x + 100, tile.m_y, 100, 100);
    picture = paste(cells[1], view);
    REQUIRE(document.get(picture).m_parent == ids.m_artboard);
    REQUIRE(*get_world_bounds(document, picture) ==
      Rect(tile.m_x + 144, tile.m_y + 44, 12, 12));
    REQUIRE(editor.undo());
    REQUIRE(clipboard.copy(document, {left, right}));
    auto require_layers = [&] (
        const NodeId& container, const Rect& view, Point place) {
      paste(container, view);
      auto& nodes = editor.get_selection().get_nodes();
      REQUIRE(nodes.size() == 2);
      for(auto& node : nodes) {
        REQUIRE(document.get(node).m_parent ==
          (view.intersects(tile) ? container : ids.m_artboard));
      }
      REQUIRE(document.get(cells[0]).m_children.size() ==
        document.get(cells[1]).m_children.size());
      REQUIRE(document.get(groups[0]).m_children.size() ==
        document.get(groups[1]).m_children.size());
      REQUIRE(*get_world_bounds(document, nodes[0]) ==
        Rect(place.m_x, place.m_y, 10, 10));
      REQUIRE(*get_world_bounds(document, nodes[1]) ==
        Rect(place.m_x + 20, place.m_y + 10, 10, 10));
      REQUIRE(editor.undo());
    };
    auto middle = Point(tile.m_x + 5, tile.m_y + 5);
    require_layers(
      cells[1], Rect(artboard.m_x, artboard.m_y, 400, 400), middle);
    require_layers(
      cells[1], Rect(tile.m_x + 20, tile.m_y - 100, 200, 200), middle);
    require_layers(groups[1], Rect(artboard.m_x, artboard.m_y, 400, 400),
      Point(tile.m_x - 5, tile.m_y + 5));
    require_layers(cells[1], Rect(tile.m_x + 100, tile.m_y, 100, 100),
      Point(tile.m_x + 135, tile.m_y + 40));
    require_layers(cells[1], Rect(artboard.m_x + 290, artboard.m_y, 100, 100),
      Point(artboard.m_x + 300, artboard.m_y + 20));
  }

  TEST_CASE("image_appearance") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    auto image = QImage(8, 8, QImage::Format_RGBA8888);
    image.fill(QColor(0, 128, 0));
    auto data = QMimeData();
    data.setImageData(image);
    REQUIRE(clipboard.load(data));
    REQUIRE(editor.execute(
      clipboard.make_paste_appearance_command({ids.m_card})));
    auto& background = *document.get(ids.m_background).get_shape();
    auto& fill = std::get<ImageFill>(background.m_style.m_fill);
    REQUIRE(fill.m_scale_behavior == ScaleBehavior::COVER);
    REQUIRE(document.get_resources().m_images.contains(fill.m_image));
  }

  TEST_CASE("image_and_text") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto clipboard = Clipboard();
    auto image = QImage(50, 40, QImage::Format_RGBA8888);
    image.fill(QColor(255, 128, 0));
    auto data = QMimeData();
    data.setImageData(image);
    REQUIRE(clipboard.load(data));
    auto view = Rect(0, 0, 600, 600);
    REQUIRE(editor.execute(
      clipboard.make_paste_command(make_target({}, view))));
    auto& picture = document.get(editor.get_selection().get_primary());
    REQUIRE(picture.m_header.m_name == "Image 1");
    REQUIRE(picture.m_parent == ids.m_artboard);
    auto& fill = std::get<ImageFill>(picture.get_shape()->m_style.m_fill);
    REQUIRE(document.get_resources().m_images.contains(fill.m_image));
    REQUIRE(*get_world_bounds(document, picture.get_id()) ==
      Rect(275, 280, 50, 40));
    REQUIRE(editor.execute(
      clipboard.make_paste_command(make_target({ids.m_artboard}, view))));
    auto& framed = document.get(editor.get_selection().get_primary());
    REQUIRE(framed.m_header.m_name == "Image 2");
    REQUIRE(*get_world_bounds(document, framed.get_id()) ==
      Rect(263, 305, 50, 40));
    auto text = QMimeData();
    text.setText("Pasted\r\nwords");
    REQUIRE(clipboard.load(text));
    REQUIRE(editor.execute(
      clipboard.make_paste_command(make_target({}, view))));
    auto& label = document.get(editor.get_selection().get_primary());
    REQUIRE(label.m_header.m_name == "Pasted\nwords");
    REQUIRE(*label.get_text()->m_content == u"Pasted\nwords");
    REQUIRE(get_world_transform(document, label.get_id()) ==
      make_translation(150, 150));
  }

  TEST_CASE("deferred_flavors") {
    auto document = Document();
    auto id = NodeId();
    {
      auto transaction = Transaction(document);
      id = transaction.append(NodeId(), make_header("Label"),
        make_text(u"Deferred"));
      transaction.commit();
    }
    auto render = [] (const Document& document,
        const std::vector<NodeId>& nodes, const Rect& bounds) {
      auto image = QImage(static_cast<int>(std::ceil(bounds.m_width)),
        static_cast<int>(std::ceil(bounds.m_height)),
        QImage::Format_ARGB32_Premultiplied);
      image.fill(qRgba(0, 0, static_cast<int>(nodes.size()), 255));
      return image;
    };
    auto svg = Clipboard::make_svg_code(document, {id});
    auto bounds = *Clipboard::get_bitmap_bounds(document, {id});
    auto image = render(document, {id}, bounds);
    auto measurements = 0;
    auto measurer = [&] (const Text& text) {
      ++measurements;
      return estimate_text_bounds(text);
    };
    auto renderings = 0;
    auto renderer = [&] (const Document& document,
        const std::vector<NodeId>& nodes, const Rect& bounds) {
      ++renderings;
      return render(document, nodes, bounds);
    };
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {id}, measurer));
    auto copied = measurements;
    auto data = clipboard.make_mime_data(renderer);
    REQUIRE(measurements == copied);
    REQUIRE(renderings == 0);
    {
      auto edit = Transaction(document);
      edit.remove(id);
      edit.commit();
    }
    auto expected = QByteArray::fromStdString(svg);
    expected.append('\0');
    auto formats = data->formats();
    REQUIRE(formats.size() == 4);
    REQUIRE(formats[0] ==
      "application/x-qt-windows-mime;value=\"Preferred DropEffect\"");
    REQUIRE(formats[1] ==
      "application/x-qt-windows-mime;value=\"com.adobe.xd\"");
    REQUIRE(formats[2] ==
      "application/x-qt-windows-mime;value=\"Scalable Vector Graphics\"");
    REQUIRE(formats[3] == "application/x-qt-image");
    REQUIRE(data->data(formats[0]) == QByteArray("\x01\x00\x00\x00", 4));
    REQUIRE(data->data(formats[2]) == expected);
    REQUIRE(measurements > copied);
    REQUIRE(renderings == 0);
    REQUIRE(qvariant_cast<QImage>(data->imageData()) == image);
    REQUIRE(renderings == 1);
  }

  TEST_CASE("detached_svg") {
    auto document = Document();
    auto child = NodeId();
    {
      auto transaction = Transaction(document);
      auto header = make_header("Outer");
      header.m_transform = make_rotation(std::numbers::pi / 6);
      auto group = transaction.append(NodeId(), std::move(header), Group());
      child = transaction.append(
        group, make_header("Child"), make_rectangle_shape(180, 120));
      transaction.commit();
    }
    auto expected = std::string(
      "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"180\" "
      "height=\"120\" viewBox=\"0 0 180 120\">\r\n"
      "  <rect id=\"Child\" width=\"180\" height=\"120\" "
      "fill=\"red\"/>\r\n"
      "</svg>\r\n");
    REQUIRE(Clipboard::make_svg_code(document, {child}) == expected);
    auto clipboard = Clipboard();
    REQUIRE(clipboard.copy(document, {child}, estimate_text_bounds));
    auto data = clipboard.make_mime_data();
    auto is_found = false;
    for(auto& format : data->formats()) {
      if(format.contains("Scalable Vector Graphics")) {
        auto svg = QByteArray::fromStdString(expected);
        svg.append('\0');
        REQUIRE(data->data(format) == svg);
        is_found = true;
      }
    }
    REQUIRE(is_found);
  }

  TEST_CASE("svg_code_data") {
    auto data = Clipboard::make_svg_mime_data("<svg/>\r\n");
    REQUIRE(data->text() == "<svg/>\r\n");
    auto formats = data->formats();
    REQUIRE(formats.size() == 3);
    REQUIRE(formats[0] ==
      "application/x-qt-windows-mime;value=\"Preferred DropEffect\"");
    REQUIRE(formats[1] ==
      "application/x-qt-windows-mime;value=\"Scalable Vector Graphics\"");
    REQUIRE(formats[2] == "text/plain");
    REQUIRE(data->data(formats[0]) == QByteArray("\x01\x00\x00\x00", 4));
    REQUIRE(data->data(formats[1]) == QByteArray("<svg/>\r\n", 9));
    REQUIRE(Clipboard::make_svg_code(Document(), {}).empty());
  }

  TEST_CASE("import_files") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto temporary = QTemporaryDir();
    REQUIRE(temporary.isValid());
    auto directory = QDir(temporary.path());
    auto write = [&] (const QString& name, const QByteArray& bytes) {
      auto file = QFile(directory.filePath(name));
      REQUIRE(file.open(QIODevice::WriteOnly));
      file.write(bytes);
      return std::filesystem::path(file.fileName().toStdU16String());
    };
    auto save = [&] (const QString& name, const char* format, QSize size) {
      auto image = QImage(size, QImage::Format_RGB32);
      image.fill(QColor(255, 128, 0));
      auto path = directory.filePath(name);
      REQUIRE(image.save(path, format));
      return std::filesystem::path(path.toStdU16String());
    };
    auto photo = save("Photo.png", "PNG", QSize(50, 40));
    auto broken = write("Broken.png", "nope");
    auto logo = write("Logo.svg", R"svg(<svg
      xmlns="http://www.w3.org/2000/svg"><rect width="40" height="20"/>
      <circle cx="5" cy="5" r="5"/></svg>)svg");
    auto invalid = write("Bad.svg", "<html/>");
    auto mark = write("Mark.svg", R"svg(<svg
      xmlns="http://www.w3.org/2000/svg"><path id="Mark" d="M0 0L5 5"/>
      </svg>)svg");
    auto dot = write("dot.svg", R"svg(<svg
      xmlns="http://www.w3.org/2000/svg"><circle r="3"/></svg>)svg");
    auto strip = save("Strip.bmp", "BMP", QSize(10, 4));
    auto scan = write("Scan.tif", QByteArray::fromHex(
      "49492a001a000000ff000000ff000000ff0a141e28323c46505a09000001030001"
      "0000000300000001010300010000000200000002010300010000000800000003"
      "0103000100000001000000060103000100000002000000110104000100000008"
      "0000001501030001000000030000001601030001000000020000001701040001"
      "0000001200000000000000"));
    auto clipboard = Clipboard(std::filesystem::path());
    REQUIRE(clipboard.load_files({photo, broken, logo, invalid, mark, dot,
      strip, scan}) == std::vector{ImportFailure(broken, ImportError::IMAGE),
        ImportFailure(invalid, ImportError::INVALID_SVG)});
    auto target = make_target({}, Rect(0, 0, 600, 600));
    target.m_focus = ids.m_artboard;
    auto count = document.get(ids.m_artboard).m_children.size();
    auto command = clipboard.make_import_command(target);
    REQUIRE(command->get_label() == "Import");
    REQUIRE(editor.execute(std::move(command)));
    auto& nodes = editor.get_selection().get_nodes();
    REQUIRE(nodes.size() == 6);
    auto& picture = document.get(nodes[0]);
    REQUIRE(picture.m_parent == ids.m_artboard);
    REQUIRE(picture.m_header.m_name == "Photo");
    REQUIRE(picture.m_header.m_has_custom_name);
    REQUIRE(picture.m_header.m_has_external_name);
    REQUIRE(picture.m_header.m_aspect_lock == Size(50, 40));
    REQUIRE(*get_world_bounds(document, nodes[0]) == Rect(263, 305, 50, 40));
    auto& fill = std::get<ImageFill>(picture.get_shape()->m_style.m_fill);
    REQUIRE(fill.m_size == Size(50, 40));
    auto photo_path = QString::fromStdU16String(photo.u16string());
    REQUIRE(fill.m_href ==
      QDir::toNativeSeparators(photo_path).toStdString());
    REQUIRE(fill.m_href_modified ==
      QFileInfo(photo_path).lastModified().toSecsSinceEpoch());
    auto& resource = document.get_resources().m_images.at(fill.m_image);
    REQUIRE(resource.m_media_type == "image/png");
    auto& group = document.get(nodes[1]);
    REQUIRE(group.get_group());
    REQUIRE(group.m_header.m_name == "Logo");
    REQUIRE(group.m_header.m_has_external_name);
    REQUIRE(document.get(group.m_children.front()).m_header.m_name ==
      "Rectangle 1");
    REQUIRE(get_world_bounds(document, nodes[1])->get_top_left() ==
      Point(323, 305));
    auto& path = document.get(nodes[2]);
    REQUIRE(path.m_header.m_name == "Mark");
    REQUIRE(!path.m_header.m_has_external_name);
    auto& circle = document.get(nodes[3]);
    REQUIRE(circle.m_header.m_name == "dot");
    REQUIRE(circle.m_header.m_has_external_name);
    auto& bitmap = document.get(nodes[4]);
    REQUIRE(bitmap.m_header.m_name == "Strip");
    auto& strip_fill =
      std::get<ImageFill>(bitmap.get_shape()->m_style.m_fill);
    auto& converted =
      document.get_resources().m_images.at(strip_fill.m_image);
    REQUIRE(converted.m_media_type == "image/png");
    REQUIRE(QImage::fromData(QByteArray(
      reinterpret_cast<const char*>(converted.m_data->data()),
      static_cast<qsizetype>(converted.m_data->size())), "PNG").size() ==
        QSize(10, 4));
    auto& tiff = document.get(nodes[5]);
    REQUIRE(tiff.m_header.m_name == "Scan");
    auto& tiff_fill = std::get<ImageFill>(tiff.get_shape()->m_style.m_fill);
    REQUIRE(tiff_fill.m_size == Size(3, 2));
    auto& encoded = document.get_resources().m_images.at(tiff_fill.m_image);
    REQUIRE(encoded.m_media_type == "image/png");
    auto decoded = QImage::fromData(QByteArray(
      reinterpret_cast<const char*>(encoded.m_data->data()),
      static_cast<qsizetype>(encoded.m_data->size())), "PNG");
    REQUIRE(decoded.pixel(0, 0) == qRgb(255, 0, 0));
    REQUIRE(decoded.pixel(2, 1) == qRgb(70, 80, 90));
    REQUIRE(editor.undo());
    REQUIRE(document.get(ids.m_artboard).m_children.size() == count);
  }

  TEST_CASE("import_resources") {
    auto document = Document();
    build_test_document(document);
    auto editor = Editor(document);
    auto temporary = QTemporaryDir();
    REQUIRE(temporary.isValid());
    auto directory = QDir(temporary.path());
    auto save = [&] (const QString& name, const char* format) {
      auto image = QImage(QSize(30, 20), QImage::Format_RGB32);
      image.fill(QColor(0, 128, 255));
      auto path = directory.filePath(name);
      REQUIRE(image.save(path, format));
      return path;
    };
    auto read = [] (const QString& path) {
      auto file = QFile(path);
      REQUIRE(file.open(QIODevice::ReadOnly));
      return file.readAll();
    };
    auto photo = save("Photo.png", "PNG");
    auto picture = save("Picture.jpg", "JPEG");
    auto animation = directory.filePath("Animation.gif");
    {
      auto file = QFile(animation);
      REQUIRE(file.open(QIODevice::WriteOnly));
      file.write(QByteArray::fromHex("474946383961010001008000"
        "00ffffff00000021f90401000000002c00000000010001000002024401003b"));
    }
    auto truncated = directory.filePath("Truncated.png");
    {
      auto file = QFile(truncated);
      REQUIRE(file.open(QIODevice::WriteOnly));
      file.write(read(photo).left(40));
    }
    auto paths = std::vector<std::filesystem::path>();
    for(auto& path : {photo, photo, picture, animation, truncated}) {
      paths.push_back(std::filesystem::path(path.toStdU16String()));
    }
    auto clipboard = Clipboard(std::filesystem::path());
    REQUIRE(clipboard.load_files(paths).empty());
    auto images = document.get_resources().m_images.size();
    REQUIRE(editor.execute(clipboard.make_import_command(
      make_target({}, Rect(0, 0, 600, 600)))));
    REQUIRE(document.get_resources().m_images.size() == images + 4);
    auto& nodes = editor.get_selection().get_nodes();
    REQUIRE(nodes.size() == 5);
    auto get_fill = [&] (std::size_t index) -> const ImageFill& {
      return std::get<ImageFill>(
        document.get(nodes[index]).get_shape()->m_style.m_fill);
    };
    REQUIRE(get_fill(0).m_image == get_fill(1).m_image);
    auto expected = std::vector<std::tuple<QString, std::string, Size>>({
      {photo, "image/png", Size(30, 20)}, {photo, "image/png", Size(30, 20)},
      {picture, "image/jpeg", Size(30, 20)},
      {animation, "image/gif", Size(1, 1)},
      {truncated, "image/png", Size(30, 20)}});
    for(auto i = std::size_t(0); i != expected.size(); ++i) {
      auto& [path, media_type, size] = expected[i];
      auto& fill = get_fill(i);
      REQUIRE(fill.m_size == size);
      auto bytes = read(path);
      REQUIRE(to_uid(fill.m_image) == QCryptographicHash::hash(
        bytes, QCryptographicHash::Md5).toHex().toStdString());
      auto& resource = document.get_resources().m_images.at(fill.m_image);
      REQUIRE(resource.m_media_type == media_type);
      REQUIRE(QByteArray(
        reinterpret_cast<const char*>(resource.m_data->data()),
        static_cast<qsizetype>(resource.m_data->size())) == bytes);
    }
  }

  TEST_CASE("import_empty_svg") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto temporary = QTemporaryDir();
    REQUIRE(temporary.isValid());
    auto path = QDir(temporary.path()).filePath("Defs.svg");
    {
      auto file = QFile(path);
      REQUIRE(file.open(QIODevice::WriteOnly));
      file.write(R"svg(<svg xmlns="http://www.w3.org/2000/svg"><defs><rect
        id="r" width="1" height="1"/></defs></svg>)svg");
    }
    auto clipboard = Clipboard(std::filesystem::path());
    REQUIRE(clipboard.load_files(
      {std::filesystem::path(path.toStdU16String())}).empty());
    auto target = make_target({}, Rect(0, 0, 600, 600));
    target.m_focus = ids.m_artboard;
    REQUIRE(editor.execute(clipboard.make_import_command(target)));
    auto& group = document.get(editor.get_selection().get_primary());
    REQUIRE(group.get_group());
    REQUIRE(group.m_children.empty());
    REQUIRE(group.m_parent == ids.m_artboard);
    REQUIRE(group.m_header.m_name == "Group 1");
    REQUIRE(!group.m_header.m_has_custom_name);
    REQUIRE(!group.m_header.m_has_external_name);
    REQUIRE(group.m_header.m_transform == make_translation(188, 275));
  }

  TEST_CASE("import_target") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto other = add_artboard(document, "B", Rect(500, 50, 375, 812));
    auto editor = Editor(document);
    auto temporary = QTemporaryDir();
    REQUIRE(temporary.isValid());
    auto path = QDir(temporary.path()).filePath("Photo.png");
    auto image = QImage(20, 10, QImage::Format_RGB32);
    image.fill(Qt::red);
    REQUIRE(image.save(path, "PNG"));
    auto clipboard = Clipboard(std::filesystem::path());
    REQUIRE(clipboard.load_files(
      {std::filesystem::path(path.toStdU16String())}).empty());
    auto target = make_target({other, ids.m_artboard}, Rect(0, 0, 1000, 1000));
    auto before = document.get(ids.m_artboard).m_children.size();
    REQUIRE(editor.execute(clipboard.make_import_command(target)));
    auto& nodes = editor.get_selection().get_nodes();
    REQUIRE(nodes.size() == 1);
    REQUIRE(document.get(nodes.front()).m_parent == other);
    REQUIRE(document.get(ids.m_artboard).m_children.size() == before);
    REQUIRE(clipboard.load_files({}).empty());
    REQUIRE(clipboard.is_empty());
    REQUIRE(!clipboard.make_import_command(target));
  }

  TEST_CASE("bitmap") {
    auto image = QImage(2, 2, QImage::Format_ARGB32_Premultiplied);
    image.setPixel(0, 0, qRgba(128, 0, 0, 128));
    image.setPixel(1, 0, qRgba(0, 0, 0, 0));
    image.setPixel(0, 1, qRgba(0, 255, 0, 255));
    image.setPixel(1, 1, qRgba(0, 0, 255, 255));
    auto bitmap = Clipboard::make_bitmap(image);
    auto expected = QByteArray::fromHex(
      "2800000002000000020000000100200003000000100000000000000000000000"
      "0000000000000000"
      "0000ff0000ff0000ff000000"
      "00ff00ffff0000ff"
      "0000808000000000");
    REQUIRE(bitmap == expected);
  }

  TEST_CASE("file_drop") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(0, 0, 400, 300);
    auto board_header = NodeHeader();
    board_header.m_name = "Board";
    auto board = transaction.append(NodeId(), board_header, artboard);
    auto shape_header = NodeHeader();
    shape_header.m_name = "Rectangle";
    shape_header.m_transform = make_translation(50, 50);
    auto shape = Shape();
    shape.m_geometry = RectangleShape(Rect(0, 0, 100, 100));
    auto rectangle = transaction.append(board, shape_header, shape);
    auto text_header = NodeHeader();
    text_header.m_name = "Label";
    auto text = Text();
    text.m_content = Shared(std::u16string(u"Label"));
    auto label = transaction.append(board, text_header, text);
    transaction.commit();
    auto editor = Editor(document);
    auto temporary = QTemporaryDir();
    REQUIRE(temporary.isValid());
    auto directory = QDir(temporary.path());
    auto lines = directory.filePath("Names.txt");
    {
      auto file = QFile(lines);
      REQUIRE(file.open(QIODevice::WriteOnly));
      file.write("Ann\r\n\r\nBob\n");
    }
    auto photo = directory.filePath("Photo.png");
    {
      auto image = QImage(QSize(30, 20), QImage::Format_RGB32);
      image.fill(QColor(0, 128, 255));
      REQUIRE(image.save(photo, "PNG"));
    }
    auto to_path = [] (const QString& path) {
      return std::filesystem::path(path.toStdU16String());
    };
    REQUIRE(Clipboard::is_text_file(to_path(lines)));
    REQUIRE(!Clipboard::is_text_file(to_path(photo)));
    auto failures = std::vector<ImportFailure>();
    auto command = Clipboard::make_drop_command(document, {to_path(lines)},
      label, Point(10, 10), board, estimate_text_bounds, failures);
    REQUIRE(command->get_label() == "Import");
    REQUIRE(editor.execute(std::move(command)));
    REQUIRE(*document.get(label).get_text()->m_content == u"Ann");
    REQUIRE(document.get(label).get_text()->m_repeat_data ==
      std::vector<std::u16string>{u"Ann", u"Bob"});
    REQUIRE(editor.execute(Clipboard::make_drop_command(document,
      {to_path(photo)}, rectangle, Point(100, 100), board,
      estimate_text_bounds, failures)));
    auto& filled = document.get(rectangle);
    auto& fill = std::get<ImageFill>(filled.get_shape()->m_style.m_fill);
    REQUIRE(fill.m_scale_behavior == ScaleBehavior::COVER);
    REQUIRE(document.get_resources().m_images.contains(fill.m_image));
    REQUIRE(filled.m_header.m_name == "Photo");
    auto count = document.get(board).m_children.size();
    REQUIRE(editor.execute(Clipboard::make_drop_command(document,
      {to_path(photo)}, NodeId(), Point(300, 200), board,
      estimate_text_bounds, failures)));
    REQUIRE(document.get(board).m_children.size() == count + 1);
    auto placed = document.get(board).m_children.back();
    REQUIRE(*get_world_bounds(document, placed) == Rect(300, 200, 30, 20));
    REQUIRE(editor.execute(Clipboard::make_drop_command(document,
      {to_path(lines)}, NodeId(), Point(300, 100), board,
      estimate_text_bounds, failures)));
    auto dropped = document.get(document.get(board).m_children.back());
    REQUIRE(dropped.get_text());
    REQUIRE(failures.empty());
    count = document.get(board).m_children.size();
    auto missing = directory.filePath("Missing.png");
    REQUIRE(editor.execute(Clipboard::make_drop_command(document,
      {to_path(lines), to_path(photo), to_path(missing)}, NodeId(),
      Point(20, 250), board, estimate_text_bounds, failures)));
    auto& children = document.get(board).m_children;
    REQUIRE(children.size() == count + 2);
    REQUIRE(document.get(children[count]).get_text());
    REQUIRE(editor.get_selection().get_nodes() ==
      std::vector{children[count]});
    auto image = *get_world_bounds(document, children[count + 1]);
    REQUIRE(image.m_y == 250);
    REQUIRE(image.m_x > 30);
    REQUIRE(failures ==
      std::vector{ImportFailure(to_path(missing), ImportError::IMAGE)});
  }
}
