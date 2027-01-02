#include <string>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CreationCommands.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/PathCommands.hpp"
#include "Rellu/Commands/PropertyCommands.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/ScrollGroupCommands.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Commands/StyleCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Editor/Editor.hpp"
#include "../CommandsTests/Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  CommandRegistry make_registry() {
    auto registry = CommandRegistry();
    add_standard_commands(registry);
    return registry;
  }
}

TEST_SUITE("Editor") {
  TEST_CASE("group") {
    auto document = Document();
    auto scene = build_scene(document);
    auto editor = Editor(document);
    auto registry = make_registry();
    auto& selection = editor.get_selection();
    selection.select({scene.m_rectangle, scene.m_mask});
    REQUIRE(editor.execute(registry, "object.group"));
    REQUIRE(editor.get_history().get_undo_label() == "Group");
    REQUIRE(selection.get_size() == 1);
    auto group = selection.get_primary();
    REQUIRE(document.get_children(group) ==
      std::vector{scene.m_rectangle, scene.m_mask});
    REQUIRE(editor.undo());
    REQUIRE(selection.get_nodes() ==
      std::vector{scene.m_rectangle, scene.m_mask});
    REQUIRE(selection.get_primary() == scene.m_mask);
    REQUIRE(editor.redo());
    REQUIRE(selection.get_nodes() == std::vector{group});
    REQUIRE(editor.execute(registry, "object.ungroup"));
    REQUIRE(selection.get_nodes() ==
      std::vector{scene.m_rectangle, scene.m_mask});
    selection.select({scene.m_rectangle});
    REQUIRE(!editor.execute(registry, "object.ungroup"));
  }

  TEST_CASE("repeat_grid_border_and_ungroup") {
    auto document = Document();
    auto scene = build_scene(document);
    auto editor = Editor(document);
    auto registry = make_registry();
    add_repeat_grid_commands(registry);
    auto& selection = editor.get_selection();
    selection.select({scene.m_rectangle});
    REQUIRE(editor.execute(registry, "object.repeat_grid"));
    auto grid = selection.get_primary();
    REQUIRE(editor.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(160, 20))));
    auto get_grid = [&] {
      return *document.get(grid).get_group()->m_repeat_grid;
    };
    REQUIRE(get_grid().m_column_count == 3);
    auto stroke = StrokeEdit();
    stroke.m_width = 5;
    stroke.m_alignment = StrokeAlignment::OUTSIDE;
    REQUIRE(editor.execute(std::make_unique<SetStrokeCommand>(
      std::vector{scene.m_rectangle}, stroke)));
    REQUIRE(get_grid().m_cell_size == Size(50, 30));
    REQUIRE(get_grid().m_column_spacing == 14);
    selection.select({grid});
    REQUIRE(editor.execute(registry, "object.ungroup"));
    REQUIRE(!document.find(grid));
    REQUIRE(selection.get_size() == 3);
    for(auto& id : selection.get_nodes()) {
      REQUIRE(document.get(id).m_parent == scene.m_artboard);
      REQUIRE(document.get(id).get_shape());
    }
  }

  TEST_CASE("delete") {
    auto document = Document();
    auto scene = build_scene(document);
    auto editor = Editor(document);
    auto registry = make_registry();
    auto& selection = editor.get_selection();
    selection.select({scene.m_rectangle, scene.m_group}, scene.m_rectangle);
    REQUIRE(editor.execute(registry, "edit.delete"));
    REQUIRE(selection.is_empty());
    REQUIRE(!editor.execute(registry, "edit.delete"));
    REQUIRE(editor.undo());
    REQUIRE(selection.get_nodes() ==
      std::vector{scene.m_rectangle, scene.m_group});
    REQUIRE(selection.get_primary() == scene.m_rectangle);
    REQUIRE(editor.redo());
    REQUIRE(selection.is_empty());
    REQUIRE(!editor.redo());
  }

  TEST_CASE("duplicate") {
    auto document = Document();
    auto scene = build_scene(document);
    auto editor = Editor(document);
    auto registry = make_registry();
    editor.get_selection().select(scene.m_rectangle);
    REQUIRE(editor.execute(registry, "edit.duplicate"));
    auto copy = editor.get_selection().get_primary();
    REQUIRE(copy != scene.m_rectangle);
    REQUIRE(document.get(copy).m_header.m_name == "Rectangle");
  }

  TEST_CASE("interaction_history") {
    auto document = Document();
    auto scene = build_scene(document);
    auto editor = Editor(document);
    auto registry = make_registry();
    auto& edit = editor.get_context();
    auto& selection = editor.get_selection();
    edit.set_prototyping(true);
    selection.select(scene.m_rectangle);
    edit.set_interactions(scene.m_rectangle, {scene.m_interaction});
    auto pending = Interaction(generate_node_id(), scene.m_rectangle,
      TapTrigger(), ArtboardTransition());
    auto before = edit.get_interaction_selection();
    edit.set_interactions(scene.m_rectangle, {pending.m_id});
    edit.set_pending({pending});
    editor.record("Create Wire", before);
    REQUIRE(editor.get_history().get_undo_label() == "Create Wire");
    selection.select(scene.m_ellipse);
    edit.set_interactions(scene.m_ellipse, {});
    REQUIRE(editor.execute(registry, "edit.delete"));
    REQUIRE(editor.undo());
    REQUIRE(selection.get_nodes() == std::vector{scene.m_ellipse});
    REQUIRE(edit.get_interactions().empty());
    REQUIRE(edit.get_interaction_owner() == scene.m_ellipse);
    REQUIRE(editor.undo());
    REQUIRE(selection.get_nodes() == std::vector{scene.m_rectangle});
    REQUIRE(edit.get_interactions() == std::vector{scene.m_interaction});
    REQUIRE(edit.get_pending().empty());
    REQUIRE(editor.redo());
    REQUIRE(edit.get_interactions() == std::vector{pending.m_id});
    REQUIRE(edit.get_pending() == std::vector{pending});
    edit.set_prototyping(false);
    REQUIRE(editor.undo());
    REQUIRE(edit.get_pending() == std::vector{pending});
    edit.set_prototyping(true);
    REQUIRE(editor.redo());
    selection.select(scene.m_rectangle);
    edit.set_prototyping(false);
    REQUIRE(editor.execute(registry, "edit.delete"));
    edit.set_prototyping(true);
    edit.set_interactions(NodeId(), {scene.m_interaction});
    REQUIRE(editor.undo());
    REQUIRE(edit.get_interactions().empty());
    REQUIRE(edit.get_interaction_owner() == scene.m_rectangle);
  }

  TEST_CASE("merge") {
    auto document = Document();
    auto scene = build_scene(document);
    auto editor = Editor(document);
    auto& selection = editor.get_selection();
    auto& history = editor.get_history();
    selection.select(scene.m_rectangle);
    auto nudge = [&] {
      return editor.merge(make_nudge_command(selection.get_nodes(),
        Point(1, 0)));
    };
    REQUIRE(nudge());
    REQUIRE(nudge());
    REQUIRE(history.get_undo_count() == 1);
    selection.select(scene.m_loose);
    selection.select(scene.m_rectangle);
    REQUIRE(nudge());
    REQUIRE(history.get_undo_count() == 2);
    REQUIRE(get_world_transform(document, scene.m_rectangle) ==
      make_translation(113, 60));
    selection.select(scene.m_loose);
    REQUIRE(editor.undo());
    REQUIRE(selection.get_nodes() == std::vector{scene.m_rectangle});
    REQUIRE(editor.undo());
    REQUIRE(get_world_transform(document, scene.m_rectangle) ==
      make_translation(110, 60));
  }

  TEST_CASE("drag") {
    auto document = Document();
    auto scene = build_scene(document);
    auto editor = Editor(document);
    auto& selection = editor.get_selection();
    selection.select({scene.m_rectangle, scene.m_loose});
    REQUIRE(editor.execute(std::make_unique<TranslateCommand>(
      selection.get_nodes(), Point(2, 0))));
    for(auto i = 0; i != 5; ++i) {
      REQUIRE(editor.merge(std::make_unique<TranslateCommand>(
        selection.get_nodes(), Point(2, 1))));
    }
    REQUIRE(editor.get_history().get_undo_count() == 1);
    REQUIRE(get_world_transform(document, scene.m_loose) ==
      make_translation(-38, -45));
    REQUIRE(selection.get_nodes() ==
      std::vector{scene.m_rectangle, scene.m_loose});
  }

  TEST_CASE("active_artboard") {
    auto document = Document();
    auto scene = build_scene(document);
    auto editor = Editor(document);
    REQUIRE(editor.get_context().get_artboard().is_nil());
    editor.get_selection().select(scene.m_ellipse);
    REQUIRE(editor.get_context().get_artboard() == scene.m_artboard);
    editor.get_selection().select(scene.m_loose);
    REQUIRE(editor.get_context().get_artboard() == scene.m_artboard);
  }

  TEST_CASE("select_all") {
    auto document = Document();
    auto scene = build_scene(document);
    auto editor = Editor(document);
    auto& selection = editor.get_selection();
    auto everything = std::vector{scene.m_rectangle, scene.m_group,
      scene.m_mask, scene.m_instance, scene.m_loose};
    editor.execute(std::make_unique<SetLockCommand>(
      std::vector{scene.m_mask, scene.m_loose}, true));
    editor.select_all();
    REQUIRE(selection.get_nodes() == everything);
    editor.get_context().set_artboard(scene.m_artboard);
    editor.select_all();
    REQUIRE(selection.get_nodes() == everything);
    editor.get_context().enter(scene.m_group);
    editor.select_all();
    REQUIRE(selection.get_nodes() ==
      std::vector{scene.m_ellipse, scene.m_text});
  }

  TEST_CASE("wrapper_container") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(0, 0, 400, 300);
    auto board = transaction.append(NodeId(), make_header("Board"), artboard);
    artboard.m_frame = Rect(500, -100, 400, 300);
    auto upper = transaction.append(NodeId(), make_header("Upper"), artboard);
    auto add = [&] (const NodeId& parent, const std::string& name) {
      return transaction.append(
        parent, make_header(name), make_rectangle_shape(40, 20));
    };
    auto outer = transaction.append(board, make_header("Outer"), Group());
    auto first = add(outer, "First");
    auto inner = transaction.append(outer, make_header("Inner"), Group());
    auto deep = add(inner, "Deep");
    auto rest = add(inner, "Rest");
    auto last = add(outer, "Last");
    auto above = add(board, "Above");
    auto remote = add(upper, "Remote");
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto registry = make_registry();
    add_repeat_grid_commands(registry);
    add_component_commands(registry);
    add_path_commands(registry);
    add_scroll_group_commands(registry);
    auto& selection = editor.get_selection();
    auto& context = editor.get_context();
    for(auto name : {"object.group", "object.mask", "object.repeat_grid",
        "object.make_component", "object.scroll_group.vertical"}) {
      CAPTURE(name);
      REQUIRE(context.enter(outer));
      selection.select({first, deep});
      REQUIRE(editor.execute(registry, name));
      auto wrapper = selection.get_primary();
      REQUIRE(document.get_children(outer) ==
        std::vector{inner, wrapper, last});
      REQUIRE(document.get_children(inner) == std::vector{rest});
      context.enclose({});
      REQUIRE(editor.undo());
      REQUIRE(context.get_container() == outer);
      REQUIRE(document.get_children(outer) == std::vector{first, inner, last});
      context.enclose({});
      REQUIRE(editor.redo());
      REQUIRE(context.get_container() == outer);
      REQUIRE(editor.undo());
      context.enclose({});
      selection.select({first, deep});
      REQUIRE(editor.execute(registry, name));
      REQUIRE(document.get_children(board) ==
        std::vector{outer, selection.get_primary(), above});
      REQUIRE(editor.undo());
    }
    context.enclose({});
    selection.select({deep, rest, remote});
    REQUIRE(editor.execute(registry, "object.group"));
    REQUIRE(document.get_children(upper) ==
      std::vector{selection.get_primary()});
    REQUIRE(editor.undo());
    REQUIRE(context.enter(inner));
    selection.select({first, above});
    REQUIRE(editor.execute(registry, "object.group"));
    REQUIRE(document.get_children(inner) ==
      std::vector{deep, rest, selection.get_primary()});
    REQUIRE(editor.undo());
    selection.select({outer, above});
    REQUIRE(editor.execute(registry, "object.group"));
    REQUIRE(document.get_children(board) ==
      std::vector{selection.get_primary()});
    REQUIRE(editor.undo());
    REQUIRE(context.enter(outer));
    selection.select({deep, last});
    REQUIRE(editor.execute(registry, "object.path.add"));
    REQUIRE(document.get_children(outer) ==
      std::vector{first, selection.get_primary(), inner});
    REQUIRE(editor.undo());
    auto component = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{outer}))).
        get_component();
    auto instance = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(
        component, board, make_translation(0, 100)))).get_instance();
    auto nested = document.get_children(instance)[1];
    REQUIRE(document.get(nested).get_reference());
    auto copies = document.get_children(nested);
    context.enclose({copies.front()});
    selection.select(copies.front());
    REQUIRE(editor.execute(registry, "object.group"));
    REQUIRE(document.get_children(nested) ==
      std::vector{selection.get_primary(), copies.back()});
  }

  TEST_CASE("wrap_across_mains") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(0, 0, 400, 300);
    auto board = transaction.append(NodeId(), make_header("Board"), artboard);
    auto add = [&] (const NodeId& parent, const std::string& name) {
      return transaction.append(
        parent, make_header(name), make_rectangle_shape(40, 20));
    };
    auto outer = transaction.append(board, make_header("Outer"), Group());
    auto first = add(outer, "First");
    auto inner = transaction.append(outer, make_header("Inner"), Group());
    auto deep = add(inner, "Deep");
    auto rest = add(inner, "Rest");
    auto above = add(board, "Above");
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto registry = make_registry();
    add_repeat_grid_commands(registry);
    add_component_commands(registry);
    add_scroll_group_commands(registry);
    inner = editor.execute(std::make_unique<MakeComponentCommand>(
      std::vector{inner}))->get_selection()->front();
    auto command = static_cast<const MakeComponentCommand*>(editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{outer})));
    outer = command->get_selection()->front();
    auto component = command->get_component();
    auto instance = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(
        component, board, make_translation(0, 100)))).get_instance();
    auto& selection = editor.get_selection();
    auto& context = editor.get_context();
    for(auto& layers : {std::vector{first, above}, std::vector{deep, above},
        std::vector{above, first, deep}}) {
      for(auto& name : std::vector<std::string>{"object.group", "object.mask",
          "object.repeat_grid", "object.make_component",
          "object.scroll_group.vertical"}) {
        CAPTURE(name);
        context.enclose({});
        selection.select(layers);
        auto before = take_snapshot(document);
        REQUIRE(editor.execute(registry, name));
        REQUIRE(is_ancestor(document, selection.get_primary(), outer));
        REQUIRE(document.get_children(outer) == std::vector{first, inner});
        REQUIRE(document.get_children(inner) == std::vector{deep, rest});
        editor.execute(std::make_unique<InsertNodeCommand>("Rectangle",
          outer, make_header("Added"), make_rectangle_shape(4, 4)));
        auto is_main = get_instance_role(document.get(outer))->m_is_main;
        REQUIRE(document.get_children(instance).size() == (is_main ? 3 : 2));
        REQUIRE(editor.undo());
        REQUIRE(editor.undo());
        REQUIRE(take_snapshot(document) == before);
        REQUIRE(selection.get_nodes() == layers);
      }
    }
    REQUIRE(context.enter(outer));
    selection.select({first, deep});
    REQUIRE(editor.execute(registry, "object.group"));
    REQUIRE(document.get_children(outer) ==
      std::vector{inner, selection.get_primary()});
    REQUIRE(document.get_children(selection.get_primary()) ==
      std::vector{first, deep});
  }

  TEST_CASE("undo_without_records") {
    auto document = Document();
    auto scene = build_scene(document);
    auto editor = Editor(document);
    auto& selection = editor.get_selection();
    REQUIRE(!editor.undo());
    editor.get_history().execute(std::make_unique<DeleteCommand>(
      std::vector{scene.m_loose}));
    selection.select(scene.m_rectangle);
    REQUIRE(editor.undo());
    REQUIRE(document.find(scene.m_loose));
    REQUIRE(selection.get_nodes() == std::vector{scene.m_rectangle});
  }

  TEST_CASE("instance_edit") {
    auto document = Document();
    auto scene = build_scene(document);
    auto editor = Editor(document);
    auto& selection = editor.get_selection();
    selection.select(scene.m_reference);
    auto command = editor.execute(std::make_unique<SetFillCommand>(
      std::vector{scene.m_reference}, Fill(SolidFill(make_color(0, 0, 255)))));
    REQUIRE(command);
    REQUIRE(dynamic_cast<const SetFillCommand*>(command));
    auto& node = document.get(scene.m_reference);
    REQUIRE(!node.get_reference());
    REQUIRE(std::get<SolidFill>(node.get_shape()->m_style.m_fill).m_color ==
      make_color(0, 0, 255));
    auto& overrides = document.get(scene.m_instance).get_group()->
      m_component_instance->m_overrides;
    REQUIRE(overrides.m_properties.at(scene.m_reference) ==
      std::vector<std::string>{"fill"});
    REQUIRE(editor.merge(std::make_unique<SetFillCommand>(
      std::vector{scene.m_reference}, Fill(SolidFill(make_color(0, 255, 0))))));
    REQUIRE(editor.get_history().get_undo_count() == 1);
    REQUIRE(editor.undo());
    REQUIRE(document.get(scene.m_reference).get_reference());
    REQUIRE(selection.get_nodes() == std::vector{scene.m_reference});
  }

  TEST_CASE("const_access") {
    auto document = Document();
    build_scene(document);
    auto editor = Editor(document);
    const auto& view = editor;
    REQUIRE(view.get_selection().is_empty());
    REQUIRE(!view.get_history().can_undo());
    REQUIRE(view.get_context().get_container().is_nil());
    REQUIRE(&view.get_document() == &document);
  }
  TEST_CASE("settled_containers") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(0, 0, 400, 300);
    auto board =
      transaction.append(NodeId(), make_header("Artboard"), artboard);
    auto group = transaction.append(board, make_header("Group"), Group());
    auto first = transaction.append(group,
      make_header("First", make_translation(10, 10)),
      make_rectangle_shape(40, 40));
    auto second = transaction.append(group,
      make_header("Second", make_translation(60, 10)),
      make_rectangle_shape(40, 40));
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    REQUIRE(editor.get_context().enter(group));
    editor.get_selection().select({first, second});
    REQUIRE(editor.get_context().get_artboard() == board);
    REQUIRE(editor.execute(std::make_unique<TranslateCommand>(
      std::vector{first}, Point(500, 0))));
    REQUIRE(document.get(group).m_parent == board);
    REQUIRE(editor.execute(std::make_unique<TranslateCommand>(
      std::vector{second}, Point(500, 0))));
    REQUIRE(document.get(group).m_parent.is_nil());
    REQUIRE(editor.get_context().get_artboard().is_nil());
    REQUIRE(editor.get_history().get_undo_count() == 2);
    REQUIRE(editor.undo());
    REQUIRE(document.get(group).m_parent == board);
  }

  TEST_CASE("add_to_selection") {
    auto document = Document();
    auto grid = NodeId();
    auto cells = std::vector<NodeId>();
    auto layers = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_repeat_grid =
        RepeatGrid(Size(20, 10), 5, 5, 2, 1, Size(45, 10));
      grid = transaction.append(NodeId(), make_header("Grid"), group);
      for(auto i = 0; i != 2; ++i) {
        cells.push_back(transaction.append(
          grid, make_header("", make_translation(25 * i, 0)), Group()));
        for(auto j = 0; j != 2; ++j) {
          layers.push_back(transaction.append(cells.back(),
            make_header("Layer", make_translation(10 * j, 0)),
            make_rectangle_shape(10, 10)));
        }
      }
      transaction.commit();
    }
    auto editor = Editor(document);
    auto& selection = editor.get_selection();
    auto& context = editor.get_context();
    context.enter(cells[1]);
    editor.select_all();
    REQUIRE(selection.get_nodes() == std::vector{layers[2], layers[3]});
    selection.clear();
    editor.add_to_selection(layers[2]);
    editor.add_to_selection(layers[3]);
    REQUIRE(selection.get_nodes() == std::vector{layers[2], layers[3]});
    REQUIRE(context.get_container() == cells[1]);
    editor.add_to_selection(layers[0]);
    REQUIRE(selection.get_nodes() == std::vector{grid});
    REQUIRE(context.get_container().is_nil());
  }
}
