#include <memory>
#include <string>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CreationCommands.hpp"
#include "Rellu/Commands/PropertyCommands.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/StyleCommands.hpp"
#include "Rellu/Commands/TextCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Editor/Editor.hpp"
#include "Rellu/Io/XdImporters.hpp"
#include "Rellu/Io/XdPackage.hpp"
#include "Rellu/Io/XdWriter.hpp"
#include "Rellu/Model/DocumentComparison.hpp"
#include "Rellu/Model/ReferenceResolution.hpp"
#include "Rellu/Model/Transaction.hpp"

using namespace Rellu;

namespace {
  NodeHeader make_header(std::string name, const Matrix& transform = Matrix()) {
    auto header = NodeHeader();
    header.m_id = generate_node_id();
    header.m_name = std::move(name);
    header.m_has_custom_name = !header.m_name.empty();
    header.m_transform = transform;
    return header;
  }

  Shape make_rectangle(double width, double height, const Color& color) {
    auto shape = Shape();
    shape.m_geometry =
      RectangleShape(Rect(0, 0, width, height), CornerRadii(0, 0, 0, 0));
    shape.m_style.m_fill = SolidFill(color);
    return shape;
  }

  Text make_label(const std::u16string& content) {
    auto text = Text();
    text.m_content = Shared(content);
    text.m_frame = PositionedFrame();
    text.m_base_style.m_font = Font("Roboto", "Regular", "Roboto-Regular", 14);
    text.m_style.m_fill = SolidFill(text.m_base_style.m_color);
    text.m_runs.push_back(TextRun(content.size(), text.m_base_style));
    return text;
  }

  std::vector<std::string> filter(std::vector<std::string> differences) {
    std::erase(differences, "document opaque data differs");
    return differences;
  }

  std::string join(const std::vector<std::string>& differences) {
    auto text = std::string();
    for(auto& difference : differences) {
      text += difference + '\n';
    }
    return text;
  }

  NodeId find_copy(const Document& document, const NodeId& instance,
      const NodeId& source) {
    for(auto& entry : get_instance_role(document.get(instance))->m_sync_map) {
      if(entry.second == source) {
        return entry.first;
      }
    }
    return NodeId();
  }

  void execute(Editor& editor, const NodeId& id,
      std::unique_ptr<Command> command) {
    editor.get_selection().select(id);
    editor.execute(std::move(command));
  }

  NodeId insert(
      Editor& editor, const ComponentId& component, const NodeId& parent) {
    return static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(
        component, parent, make_translation(0, 0)))).get_instance();
  }

  struct Card {
    NodeId m_button;
    NodeId m_card;
    ComponentId m_component;
    StateId m_state;
  };

  Card build_card(Document& document, Editor& editor) {
    auto card = Card();
    {
      auto transaction = Transaction(document);
      card.m_button = transaction.append(NodeId(),
        make_header("Button", make_translation(0, 200)), Group());
      transaction.append(card.m_button, make_header("Background"),
        make_rectangle(80, 30, make_color(255, 0, 0)));
      transaction.append(card.m_button,
        make_header("Label", make_translation(10, 20)), make_label(u"OK"));
      card.m_card =
        transaction.append(NodeId(), make_header("Card"), Group());
      transaction.append(card.m_card,
        make_header("Edge", make_translation(0, 40)),
        make_rectangle(90, 2, make_color(0, 0, 0)));
      transaction.commit();
    }
    auto make = [&] (NodeId& group) {
      auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{group})));
      group = made.get_main();
      return made.get_component();
    };
    insert(editor, make(card.m_button), card.m_card);
    card.m_component = make(card.m_card);
    card.m_state = static_cast<const AddStateCommand&>(*editor.execute(
      std::make_unique<AddStateCommand>(
        card.m_component, "On", StateKind::NEW))).get_state();
    return card;
  }

  void require_round_trip(const Document& document) {
    auto imported = Document();
    auto report = import_xd(XdPackage(write_xd(document)), imported);
    REQUIRE(report.m_warnings.empty());
    REQUIRE(join(filter(find_differences(document, imported))) == "");
    auto rewritten = Document();
    import_xd(XdPackage(write_xd(imported)), rewritten);
    REQUIRE(join(find_differences(imported, rewritten)) == "");
  }
}

TEST_SUITE("ComponentRoundTrip") {
  TEST_CASE("edits") {
    auto document = Document();
    auto artboard = NodeId();
    auto group = NodeId();
    auto background = NodeId();
    auto label = NodeId();
    {
      auto transaction = Transaction(document);
      auto frame = Artboard();
      frame.m_frame = Rect(0, 0, 400, 300);
      frame.m_background = SolidFill(make_color(255, 255, 255));
      artboard = transaction.append(NodeId(), make_header("Home"), frame);
      group = transaction.append(
        artboard, make_header("Button", make_translation(20, 20)), Group());
      background = transaction.append(group, make_header("Background"),
        make_rectangle(80, 30, make_color(255, 0, 0)));
      label = transaction.append(group,
        make_header("Label", make_translation(10, 20)), make_label(u"OK"));
      transaction.commit();
    }
    auto editor = Editor(document);
    editor.get_selection().select(group);
    auto make = editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{group}));
    auto component =
      static_cast<const MakeComponentCommand&>(*make).get_component();
    group = static_cast<const MakeComponentCommand&>(*make).get_main();
    auto master = document.get_resources().m_components.at(component).m_master;
    auto master_background = document.get(master).m_children.front();
    auto master_label = document.get(master).m_children.back();
    auto plain = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(component, artboard,
        make_translation(200, 20)))).get_instance();
    auto edited = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(component, artboard,
        make_translation(200, 100)))).get_instance();
    auto edited_background = find_copy(document, edited, master_background);
    editor.get_selection().select(edited_background);
    editor.execute(std::make_unique<SetFillCommand>(
      std::vector{edited_background}, Fill(SolidFill(make_color(0, 255, 0)))));
    auto edited_label = find_copy(document, edited, master_label);
    editor.get_selection().select(edited_label);
    editor.execute(std::make_unique<EditTextCommand>(
      edited_label, make_label(u"Cancel")));
    editor.get_selection().select(background);
    editor.execute(std::make_unique<SetOpacityCommand>(
      std::vector{background}, 0.5));
    auto state = static_cast<const AddStateCommand&>(*editor.execute(
      std::make_unique<AddStateCommand>(
        component, "Hover State", StateKind::HOVER))).get_state();
    auto main_background = document.get(group).m_children.front();
    editor.get_selection().select(main_background);
    editor.execute(std::make_unique<SetFillCommand>(
      std::vector{main_background}, Fill(SolidFill(make_color(0, 0, 255)))));
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{plain, edited}, state));
    auto& role = *get_instance_role(document.get(edited));
    REQUIRE(role.m_state == state);
    REQUIRE(!role.m_overrides.m_properties.empty());
    REQUIRE(get_instance_role(document.get(group))->m_is_main);
    require_round_trip(document);
    auto written = XdPackage(write_xd(document));
    auto imported = Document();
    import_xd(written, imported);
    REQUIRE(get_instance_role(imported.get(group))->m_is_main);
    REQUIRE(get_instance_role(imported.get(edited))->m_overrides ==
      role.m_overrides);
    REQUIRE(imported.get_resources().m_components.at(component).
      m_states.size() == 1);
  }

  TEST_CASE("nested_own_changes_in_another_state") {
    auto document = Document();
    auto editor = Editor(document);
    auto [button, card, component, state] = build_card(document, editor);
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{card}, StateId()));
    auto copy = insert(editor, component, NodeId());
    auto get_layers = [&] (const Document& document) {
      return document.get(
        document.get(copy).m_children.back()).m_children;
    };
    auto green = Fill(SolidFill(make_color(0, 255, 0)));
    auto background = get_layers(document)[0];
    execute(editor, background,
      std::make_unique<SetFillCommand>(std::vector{background}, green));
    auto label = get_layers(document)[1];
    execute(editor, label,
      std::make_unique<EditTextCommand>(label, make_label(u"Cancel")));
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{copy}, state));
    require_round_trip(document);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    auto reopened_editor = Editor(reopened);
    auto layers = reopened.get(button).m_children;
    execute(reopened_editor, layers[0], std::make_unique<SetFillCommand>(
      std::vector{layers[0]}, Fill(SolidFill(make_color(0, 0, 255)))));
    execute(reopened_editor, layers[1],
      std::make_unique<EditTextCommand>(layers[1], make_label(u"Apply")));
    layers = get_layers(reopened);
    REQUIRE(find_rendered_node(
      reopened, layers[0])->get_shape()->m_style.m_fill == green);
    REQUIRE(*find_rendered_node(
      reopened, layers[1])->get_text()->m_content == u"Cancel");
    require_round_trip(reopened);
  }

  TEST_CASE("nested_text_of_main_in_state") {
    for(auto is_default : {false, true}) {
      auto document = Document();
      auto editor = Editor(document);
      auto card = build_card(document, editor);
      auto get_label = [] (const Document& document, const NodeId& root) {
        return document.get(document.get(root).m_children.back()).
          m_children.back();
      };
      if(is_default) {
        editor.execute(std::make_unique<SetInstanceStateCommand>(
          std::vector{card.m_card}, StateId()));
      }
      auto label = get_label(document, card.m_card);
      execute(editor, label,
        std::make_unique<EditTextCommand>(label, make_label(u"Own")));
      auto copy = insert(editor, card.m_component, NodeId());
      if(!is_default) {
        for(auto& state : {StateId(), card.m_state}) {
          editor.execute(std::make_unique<SetInstanceStateCommand>(
            std::vector{card.m_card, copy}, state));
        }
      }
      require_round_trip(document);
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      auto reopened_editor = Editor(reopened);
      auto main_label = reopened.get(card.m_button).m_children.back();
      execute(reopened_editor, main_label,
        std::make_unique<EditTextCommand>(main_label, make_label(u"Base")));
      auto& definition =
        reopened.get_resources().m_components.at(card.m_component);
      auto tree = is_default ? definition.m_master :
        definition.m_states.front().m_tree;
      for(auto& root : {card.m_card, copy, tree}) {
        REQUIRE(*find_rendered_node(reopened, get_label(reopened, root))->
          get_text()->m_content == u"Own");
      }
      require_round_trip(reopened);
    }
  }

  TEST_CASE("repeat_grid_cell_edits") {
    auto document = Document();
    auto row = NodeId();
    {
      auto transaction = Transaction(document);
      row = transaction.append(NodeId(), make_header("Row"), Group());
      auto cell = transaction.append(row, make_header("Cell"), Group());
      transaction.append(cell, make_header("Dot"),
        make_rectangle(8, 8, make_color(255, 0, 0)));
      transaction.append(cell, make_header("Mark", make_translation(0, 10)),
        make_rectangle(6, 4, make_color(0, 0, 255)));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto grid = static_cast<const RepeatGridCommand&>(*editor.execute(
      std::make_unique<RepeatGridCommand>(std::vector{
        document.get(row).m_children.front()}))).get_grid();
    editor.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(70, 14)));
    auto& make = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{row})));
    auto component = make.get_component();
    auto main = make.get_main();
    auto copy = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(
        component, NodeId(), make_translation(0, 50)))).get_instance();
    auto get_layers = [] (const Document& document, const NodeId& instance,
        std::size_t index) {
      auto layers = std::vector<NodeId>();
      auto grid = document.get(instance).m_children.front();
      for(auto& cell : document.get(grid).m_children) {
        layers.push_back(document.get(cell).m_children[index]);
      }
      REQUIRE(layers.size() == 3);
      return layers;
    };
    auto dot = get_layers(document, copy, 0)[1];
    auto green = Fill(SolidFill(make_color(0, 255, 0)));
    execute(editor, dot,
      std::make_unique<SetFillCommand>(std::vector{dot}, green));
    dot = get_layers(document, copy, 0)[1];
    execute(editor, dot, std::make_unique<TranslateCommand>(
      std::vector{dot}, Point(3, 2), "Move"));
    dot = get_layers(document, copy, 0)[1];
    execute(editor, dot, make_bounds_command(
      document, dot, Rect(0, 0, 5, 6), estimate_text_bounds));
    dot = get_layers(document, copy, 0)[1];
    execute(editor, dot,
      std::make_unique<SetVisibilityCommand>(std::vector{dot}, false));
    require_round_trip(document);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    auto reopened_editor = Editor(reopened);
    auto mark = get_layers(reopened, main, 1)[0];
    execute(reopened_editor, mark, std::make_unique<TranslateCommand>(
      std::vector{mark}, Point(1, 0), "Move"));
    dot = get_layers(reopened, main, 0)[2];
    execute(reopened_editor, dot,
      std::make_unique<SetOpacityCommand>(std::vector{dot}, 0.5));
    for(auto i : {0, 1, 2}) {
      dot = get_layers(reopened, main, 0)[i];
      execute(reopened_editor, dot, std::make_unique<TranslateCommand>(
        std::vector{dot}, Point(0, 1), "Move"));
      execute(reopened_editor, dot, std::make_unique<SetFillCommand>(
        std::vector{dot}, Fill(SolidFill(make_color(0, 0, 255)))));
      execute(reopened_editor, dot, make_bounds_command(
        reopened, dot, Rect(0, 0, 7 + i, 7), estimate_text_bounds));
      for(auto is_visible : {false, true}) {
        execute(reopened_editor, dot, std::make_unique<SetVisibilityCommand>(
          std::vector{dot}, is_visible));
      }
    }
    for(auto& id : get_layers(reopened, copy, 0)) {
      auto& node = *find_rendered_node(reopened, id);
      REQUIRE(!node.m_header.m_is_visible);
      REQUIRE(node.m_header.m_opacity == 0.5);
      REQUIRE(node.get_shape()->m_style.m_fill == green);
      REQUIRE(get_transform(reopened, id) == make_translation(3, 2));
      REQUIRE(get_bounds(reopened, id, Matrix())->get_size() == Size(5, 6));
    }
    require_round_trip(reopened);
    for(auto& id : get_layers(reopened, copy, 1)) {
      REQUIRE(get_transform(reopened, id) == make_translation(1, 10));
    }
  }

  TEST_CASE("deleted") {
    auto document = Document();
    auto group = NodeId();
    {
      auto transaction = Transaction(document);
      group = transaction.append(NodeId(), make_header("Card"), Group());
      transaction.append(group, make_header("Fill"),
        make_rectangle(40, 40, make_color(10, 20, 30)));
      transaction.append(group, make_header("Label"), make_label(u"Card"));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto make = editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{group}));
    auto inner =
      static_cast<const MakeComponentCommand&>(*make).get_component();
    group = static_cast<const MakeComponentCommand&>(*make).get_main();
    auto nested = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(inner, NodeId(),
        make_translation(100, 0)))).get_instance();
    make = editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{nested}));
    auto outer =
      static_cast<const MakeComponentCommand&>(*make).get_component();
    auto outer_instance = static_cast<const InsertInstanceCommand&>(
      *editor.execute(std::make_unique<InsertInstanceCommand>(outer, NodeId(),
        make_translation(300, 0)))).get_instance();
    editor.get_selection().select(group);
    editor.execute(std::make_unique<DeleteComponentsCommand>(
      std::vector{inner}, editor.get_selection().get_nodes()));
    REQUIRE(!document.find(group));
    auto converted = editor.get_selection().get_primary();
    REQUIRE(!converted.is_nil());
    REQUIRE(converted != group);
    REQUIRE(!get_instance_role(document.get(converted)));
    auto outer_master =
      document.get_resources().m_components.at(outer).m_master;
    auto copy = document.get(outer_instance).m_children.front();
    auto resolution = resolve_reference(document.get_nodes(), copy);
    REQUIRE(resolution);
    REQUIRE(resolution->m_source ==
      document.get(outer_master).m_children.front());
    require_round_trip(document);
    auto imported = Document();
    import_xd(XdPackage(write_xd(document)), imported);
    REQUIRE(imported.find(converted));
    REQUIRE(!imported.find(group));
    REQUIRE(resolve_reference(imported.get_nodes(), copy));
    REQUIRE(editor.undo());
    REQUIRE(document.find(group));
    REQUIRE(get_instance_role(document.get(group))->m_component == inner);
    REQUIRE(!document.find(converted));
  }

  TEST_CASE("ungrouped") {
    auto document = Document();
    auto group = NodeId();
    {
      auto transaction = Transaction(document);
      group = transaction.append(NodeId(), make_header("Card"), Group());
      transaction.append(group, make_header("Fill"),
        make_rectangle(40, 40, make_color(10, 20, 30)));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto make = editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{group}));
    auto component =
      static_cast<const MakeComponentCommand&>(*make).get_component();
    group = static_cast<const MakeComponentCommand&>(*make).get_main();
    auto instance = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(component, NodeId(),
        make_translation(100, 0)))).get_instance();
    editor.execute(std::make_unique<UngroupComponentCommand>(
      std::vector{instance}));
    REQUIRE(!document.find(instance));
    require_round_trip(document);
  }
}
