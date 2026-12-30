#include <memory>
#include <string>
#include <vector>
#include <doctest/doctest.h>
#include <QWidget>
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Ui/ComponentActions.hpp"
#include "Rellu/Ui/XdMenus.hpp"
#include "TestDocument.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  struct Fixture {
    QWidget m_window;
    ActionRegistry m_actions;
    std::unique_ptr<ComponentActions> m_component_actions;
    std::vector<NodeId> m_revealed;
    std::vector<ComponentId> m_components;

    Fixture()
        : m_actions(m_window) {
      add_xd_menus(m_actions);
      m_component_actions = std::make_unique<ComponentActions>(m_actions);
      m_component_actions->set_reveal_handler([this] (const auto& id) {
        m_revealed.push_back(id);
      });
      m_component_actions->set_component_handler([this] (const auto& ids) {
        m_components = ids;
      });
    }

    bool is_enabled(const std::string& name) const {
      m_actions.validate();
      return m_actions.get(name).isEnabled();
    }
  };
}

TEST_SUITE("ComponentActions") {
  TEST_CASE("edit_main_component") {
    auto fixture = Fixture();
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    fixture.m_component_actions->set_editor(&editor);
    REQUIRE(!fixture.is_enabled("object.edit_main_component"));
    editor.get_selection().select(ids.m_reference);
    REQUIRE(fixture.is_enabled("object.edit_main_component"));
    REQUIRE(!fixture.is_enabled("object.reveal_component"));
    REQUIRE(!fixture.is_enabled("object.previous_instance"));
    REQUIRE(!fixture.is_enabled("component.add_state"));
    REQUIRE(fixture.m_actions.trigger("object.edit_main_component"));
    auto main = find_main_component(document, ids.m_component);
    REQUIRE(!main.is_nil());
    REQUIRE(document.is_on_canvas(main));
    REQUIRE(editor.get_selection().get_primary() == main);
    REQUIRE(fixture.m_revealed == std::vector{main});
    REQUIRE(!fixture.is_enabled("object.edit_main_component"));
    REQUIRE(fixture.is_enabled("object.previous_instance"));
    REQUIRE(fixture.is_enabled("component.add_state"));
    REQUIRE(fixture.m_actions.trigger("object.previous_instance"));
    REQUIRE(editor.get_selection().get_primary() == ids.m_instance);
    REQUIRE(!fixture.is_enabled("object.previous_instance"));
    REQUIRE(fixture.m_actions.trigger("object.edit_main_component"));
    REQUIRE(editor.get_selection().get_primary() == main);
    REQUIRE(editor.get_history().get_undo_count() == 1);
    REQUIRE(fixture.m_actions.trigger("object.reveal_component"));
    REQUIRE(fixture.m_components == std::vector{ids.m_component});
    REQUIRE(fixture.m_actions.get("object.reveal_component").property(
      "context_text").toString() == "Reveal Component in Assets");
    editor.get_selection().select(std::vector{main, ids.m_instance});
    REQUIRE(fixture.is_enabled("object.reveal_component"));
    REQUIRE(fixture.m_actions.get("object.reveal_component").property(
      "context_text").toString() == "Reveal Components in Assets");
    REQUIRE(fixture.m_actions.get("object.reveal_component").text() ==
      "Reveal Component in Assets");
    fixture.m_component_actions->set_editor(nullptr);
    REQUIRE(!fixture.is_enabled("object.reveal_component"));
  }

  TEST_CASE("edit_main_component_state") {
    auto fixture = Fixture();
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto& history = editor.get_history();
    fixture.m_component_actions->set_editor(&editor);
    REQUIRE(editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{ids.m_card})));
    auto main = editor.get_selection().get_primary();
    auto component = get_instance_role(document.get(main))->m_component;
    REQUIRE(editor.execute(std::make_unique<AddStateCommand>(
      component, "Hover", StateKind::HOVER)));
    auto hover = document.get_resources().m_components.at(
      component).m_states.front().m_id;
    REQUIRE(editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{main}, StateId())));
    REQUIRE(editor.execute(std::make_unique<InsertInstanceCommand>(
      component, NodeId(), make_translation(600, 40))));
    auto instance = editor.get_selection().get_primary();
    REQUIRE(editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{instance}, hover)));
    auto edit = [&] {
      editor.get_selection().select(instance);
      REQUIRE(fixture.m_actions.trigger("object.edit_main_component"));
      REQUIRE(find_main_component(document, component) ==
        editor.get_selection().get_primary());
    };
    auto get_state = [&] {
      return get_instance_role(
        document.get(find_main_component(document, component)))->m_state;
    };
    auto siblings = document.get(ids.m_artboard).m_children;
    REQUIRE(siblings.back() != main);
    auto count = history.get_undo_count();
    edit();
    REQUIRE(get_state() == hover);
    REQUIRE(document.get(ids.m_artboard).m_children.back() == main);
    REQUIRE(history.get_undo_count() == count + 1);
    REQUIRE(history.get_undo_label() == "Edit Main Component");
    REQUIRE(editor.undo());
    REQUIRE(get_state().is_nil());
    REQUIRE(document.get(ids.m_artboard).m_children == siblings);
    REQUIRE(editor.get_selection().get_primary() == instance);
    REQUIRE(editor.redo());
    REQUIRE(get_state() == hover);
    REQUIRE(editor.get_selection().get_primary() == main);
    edit();
    REQUIRE(history.get_undo_count() == count + 1);
    REQUIRE(editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{instance}, StateId())));
    REQUIRE(fixture.m_component_actions->edit_main_component(component));
    REQUIRE(get_state() == hover);
    REQUIRE(history.get_undo_count() == count + 2);
    edit();
    REQUIRE(get_state().is_nil());
    REQUIRE(history.get_undo_count() == count + 3);
    REQUIRE(history.get_undo_label() == "Change State");
    REQUIRE(editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{instance}, hover)));
    REQUIRE(editor.execute(
      std::make_unique<DeleteCommand>(std::vector{main})));
    edit();
    REQUIRE(get_state() == hover);
    REQUIRE(history.get_undo_count() == count + 6);
    REQUIRE(history.get_undo_label() == "Edit Main Component");
    REQUIRE(editor.undo());
    REQUIRE(find_main_component(document, component).is_nil());
  }

  TEST_CASE("main_component_place") {
    auto fixture = Fixture();
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto view = std::optional(Rect(0, 0, 1000, 1000));
    fixture.m_component_actions->set_view_provider([&] {
      return view;
    });
    fixture.m_component_actions->set_editor(&editor);
    auto place = [&] {
      editor.get_selection().select(ids.m_instance);
      REQUIRE(fixture.m_actions.trigger("object.edit_main_component"));
      auto main = find_main_component(document, ids.m_component);
      auto transform = get_world_transform(document, main);
      REQUIRE(editor.get_history().undo());
      REQUIRE(find_main_component(document, ids.m_component).is_nil());
      return transform;
    };
    REQUIRE(place() == make_translation(545, 50));
    editor.execute(std::make_unique<InsertInstanceCommand>(
      ids.m_component, NodeId(), make_translation(600, 40)));
    REQUIRE(place() == make_translation(750, 50));
    view = Rect(2000, 0, 1000, 1000);
    REQUIRE(place() == make_translation(2460, 485));
    view = std::nullopt;
    REQUIRE(place() == make_translation(750, 50));
  }

  TEST_CASE("main_component_outside_canvas") {
    auto fixture = Fixture();
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto& history = editor.get_history();
    fixture.m_component_actions->set_view_provider([] {
      return Rect(0, 0, 1000, 1000);
    });
    fixture.m_component_actions->set_editor(&editor);
    REQUIRE(editor.execute(std::make_unique<RestoreMainComponentCommand>(
      ids.m_component, make_translation(24990, 100))));
    auto main = editor.get_selection().get_primary();
    auto count = history.get_undo_count();
    auto edit = [&] {
      editor.get_selection().select(ids.m_instance);
      REQUIRE(fixture.m_actions.trigger("object.edit_main_component"));
      REQUIRE(editor.get_selection().get_primary() == main);
    };
    edit();
    REQUIRE(get_world_transform(document, main) == make_translation(545, 50));
    REQUIRE(history.get_undo_count() == count + 1);
    REQUIRE(history.get_undo_label() == "Edit Main Component");
    edit();
    REQUIRE(history.get_undo_count() == count + 1);
    REQUIRE(editor.undo());
    REQUIRE(
      get_world_transform(document, main) == make_translation(24990, 100));
    REQUIRE(editor.redo());
    REQUIRE(get_world_transform(document, main) == make_translation(545, 50));
  }

  TEST_CASE("edit_main_component_selection") {
    auto fixture = Fixture();
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    fixture.m_component_actions->set_editor(&editor);
    editor.get_selection().select(
      std::vector{ids.m_instance, ids.m_ellipse});
    REQUIRE(!fixture.is_enabled("object.edit_main_component"));
    editor.get_selection().select(
      std::vector{ids.m_ellipse, ids.m_instance});
    REQUIRE(!fixture.is_enabled("object.edit_main_component"));
    editor.get_selection().select(ids.m_instance);
    REQUIRE(fixture.is_enabled("object.edit_main_component"));
    REQUIRE(fixture.m_actions.trigger("object.edit_main_component"));
    auto main = editor.get_selection().get_primary();
    REQUIRE(fixture.is_enabled("object.previous_instance"));
    editor.get_selection().select(ids.m_ellipse);
    REQUIRE(!fixture.is_enabled("object.previous_instance"));
    editor.get_selection().select(main);
    REQUIRE(fixture.is_enabled("object.previous_instance"));
  }

  TEST_CASE("states") {
    auto fixture = Fixture();
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    fixture.m_component_actions->set_editor(&editor);
    editor.get_selection().select(ids.m_instance);
    fixture.m_actions.trigger("object.edit_main_component");
    auto main = find_main_component(document, ids.m_component);
    REQUIRE(fixture.m_actions.trigger("component.add_hover_state"));
    auto& component = document.get_resources().m_components.at(
      ids.m_component);
    REQUIRE(component.m_states.size() == 1);
    REQUIRE(component.m_states.front().m_name == "Hover State");
    REQUIRE(get_instance_role(document.get(main))->m_state ==
      component.m_states.front().m_id);
    REQUIRE(!fixture.is_enabled("component.add_hover_state"));
    REQUIRE(fixture.is_enabled("component.add_toggle_state"));
    REQUIRE(fixture.m_actions.trigger("component.add_toggle_state"));
    REQUIRE(document.get_resources().m_components.at(ids.m_component).
      m_states.back().m_name == "Toggle State");
    REQUIRE(!fixture.is_enabled("component.add_toggle_state"));
    editor.execute(std::make_unique<RemoveStateCommand>(ids.m_component,
      get_instance_role(document.get(main))->m_state));
    REQUIRE(get_instance_role(document.get(main))->m_state.is_nil());
    REQUIRE(fixture.m_actions.trigger("component.add_state"));
    REQUIRE(document.get_resources().m_components.at(ids.m_component).
      m_states.back().m_name == "State 3");
    REQUIRE(fixture.m_actions.trigger("component.add_state"));
    REQUIRE(document.get_resources().m_components.at(ids.m_component).
      m_states.back().m_name == "State 4");
  }

  TEST_CASE("new_state_name") {
    auto fixture = Fixture();
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    fixture.m_component_actions->set_editor(&editor);
    editor.get_selection().select(ids.m_instance);
    fixture.m_actions.trigger("object.edit_main_component");
    REQUIRE(fixture.m_actions.trigger("component.add_state"));
    auto& states = document.get_resources().m_components.at(ids.m_component).
      m_states;
    REQUIRE(states.back().m_name == "State 2");
    editor.execute(std::make_unique<RenameStateCommand>(
      ids.m_component, states.back().m_id, " State 3 "));
    REQUIRE(fixture.m_actions.trigger("component.add_state"));
    REQUIRE(document.get_resources().m_components.at(ids.m_component).
      m_states.back().m_name == "State 4");
  }

  TEST_CASE("linked") {
    auto fixture = Fixture();
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      auto component =
        document.get_resources().m_components.at(ids.m_component);
      component.m_link = ComponentLink("cloud-asset://library", "Library");
      transaction.replace_component(component);
      transaction.commit();
    }
    auto editor = Editor(document);
    fixture.m_component_actions->set_editor(&editor);
    editor.get_selection().select(ids.m_instance);
    REQUIRE(!fixture.is_enabled("object.edit_main_component"));
    REQUIRE(fixture.is_enabled("object.reveal_component"));
    REQUIRE(!fixture.m_component_actions->edit_main_component(
      ids.m_component));
  }
}
