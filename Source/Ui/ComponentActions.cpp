#include <algorithm>
#include <exception>
#include <memory>
#include <string>
#include "Rellu/Commands/ArtboardPlacement.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CompositeCommand.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Ui/ComponentActions.hpp"
#include "Rellu/Ui/PropertyDescriptor.hpp"
#include "Rellu/Ui/Translation.hpp"

using namespace Rellu;

namespace {
  const auto EDIT_MAIN = "object.edit_main_component";
  const auto PREVIOUS_INSTANCE = "object.previous_instance";
  const auto REVEAL_COMPONENT = "object.reveal_component";
  const auto ADD_STATE = "component.add_state";
  const auto ADD_HOVER_STATE = "component.add_hover_state";
  const auto ADD_TOGGLE_STATE = "component.add_toggle_state";

  class EditMainCommand : public CompositeCommand {
    public:
      EditMainCommand(std::string label,
          std::vector<std::unique_ptr<Command>> commands, NodeId main)
        : CompositeCommand(std::move(label), std::move(commands)),
          m_main(main) {}

      std::optional<std::vector<NodeId>> get_selection() const override {
        return std::vector{m_main};
      }

    private:
      NodeId m_main;
  };

  bool is_in_front(const Document& document, const NodeId& id) {
    auto& siblings = document.get_children(document.get(id).m_parent);
    return std::ranges::none_of(std::ranges::find(siblings, id),
      siblings.end(), [&] (const auto& sibling) {
        return sibling != id && !document.get(sibling).get_artboard();
      });
  }

  void ensure(ActionRegistry& actions, const char* name, const QString& text) {
    if(!actions.find(name)) {
      actions.add(ActionDefinition(
        name, translate("menu", text), QKeySequence(), "", "component"));
    }
  }

  std::string make_state_name(const Document& document, const ComponentId& id,
      StateKind kind) {
    auto& component = document.get_resources().m_components.at(id);
    auto is_taken = [&] (const std::string& candidate) {
      return std::any_of(component.m_states.begin(), component.m_states.end(),
        [&] (const auto& state) {
          auto name = QString::fromStdString(state.m_name).trimmed();
          return name.toStdString() == candidate;
        });
    };
    if(kind == StateKind::NEW) {
      for(auto i = component.m_states.size() + 2;; ++i) {
        auto candidate = translate("name", "State %1").arg(i).toStdString();
        if(!is_taken(candidate)) {
          return candidate;
        }
      }
    }
    if(kind == StateKind::TOGGLE) {
      return std::string(localize("name", "Toggle State"));
    }
    return std::string(localize("name", "Hover State"));
  }

  Rect get_main_bounds(const Document& document, const ComponentId& id,
      const TextMeasurer& measurer) {
    auto& master =
      document.get_resources().m_components.at(id).m_master;
    auto inverse = invert(document.get(master).m_header.m_transform);
    auto frame = get_frame(document, std::vector{master}, measurer);
    if(!frame || !inverse) {
      return Rect(0, 0, 0, 0);
    }
    return inverse->map(*frame);
  }

  std::vector<Rect> get_loose_instances(
      const Document& document, const TextMeasurer& measurer) {
    auto instances = std::vector<Rect>();
    for(auto& id : document.get_canvas()) {
      if(get_instance_role(document.get(id))) {
        if(auto frame = get_frame(document, std::vector{id}, measurer)) {
          instances.push_back(*frame);
        }
      }
    }
    return instances;
  }
}

ComponentActions::ComponentActions(
  ActionRegistry& actions, TextMeasurer measurer)
    : m_actions(&actions),
      m_editor(nullptr),
      m_measurer(std::move(measurer)) {
  ensure(actions, ADD_STATE, "New State");
  ensure(actions, ADD_HOVER_STATE, "Hover State");
  ensure(actions, ADD_TOGGLE_STATE, "Toggle State");
  actions.set_handler(EDIT_MAIN, [this] {
    auto component = get_selected_component();
    if(!component.is_nil()) {
      auto& document = m_editor->get_document();
      auto instance =
        find_instance(document, m_editor->get_selection().get_primary());
      edit_main_component(
        component, get_instance_role(document.get(instance))->m_state);
    }
  });
  actions.set_handler(PREVIOUS_INSTANCE, [this] {
    return_to_instance();
  });
  actions.set_handler(REVEAL_COMPONENT, [this] {
    auto components = std::vector<ComponentId>();
    for(auto& instance : find_revealed_instances()) {
      auto& component = get_instance_role(
        m_editor->get_document().get(instance))->m_component;
      if(!std::ranges::contains(components, component)) {
        components.push_back(component);
      }
    }
    if(!components.empty() && m_component_handler) {
      m_component_handler(components);
    }
  });
  actions.set_validator(REVEAL_COMPONENT, [this] {
    auto count = find_revealed_instances().size();
    m_actions->set_enabled(REVEAL_COMPONENT, count != 0);
    m_actions->get(REVEAL_COMPONENT).setProperty("context_text",
      translate("menu", count > 1 ? "Reveal Components in Assets" :
        "Reveal Component in Assets"));
  });
  actions.set_handler(ADD_STATE, [this] { add_state(StateKind::NEW); });
  actions.set_handler(ADD_HOVER_STATE, [this] {
    add_state(StateKind::HOVER);
  });
  actions.set_handler(ADD_TOGGLE_STATE, [this] {
    add_state(StateKind::TOGGLE);
  });
  update();
}

ComponentActions::~ComponentActions() {
  m_actions->set_validator(REVEAL_COMPONENT, {});
}

Editor* ComponentActions::get_editor() const {
  return m_editor;
}

void ComponentActions::set_editor(Editor* editor) {
  m_selection_subscription.release();
  m_history_subscription.release();
  m_editor = editor;
  m_instances.clear();
  if(m_editor) {
    m_selection_subscription = m_editor->get_selection().subscribe([this] {
      update();
    });
    m_history_subscription = m_editor->get_history().subscribe([this] {
      update();
    });
  }
  update();
}

void ComponentActions::set_reveal_handler(NodeHandler handler) {
  m_reveal_handler = std::move(handler);
}

void ComponentActions::set_view_provider(ViewProvider provider) {
  m_view_provider = std::move(provider);
}

void ComponentActions::set_component_handler(ComponentHandler handler) {
  m_component_handler = std::move(handler);
}

bool ComponentActions::edit_main_component(const ComponentId& component) {
  return edit_main_component(component, std::nullopt);
}

bool ComponentActions::edit_main_component(
    const ComponentId& component, const std::optional<StateId>& state) {
  if(!m_editor || is_linked(m_editor->get_document(), component)) {
    return false;
  }
  auto& document = m_editor->get_document();
  auto entry = document.get_resources().m_components.find(component);
  if(entry == document.get_resources().m_components.end()) {
    return false;
  }
  auto has_state = state && (state->is_nil() || std::ranges::contains(
    entry->second.m_states, *state, &ComponentState::m_id));
  auto origin = m_editor->get_selection().get_primary();
  auto instance = origin.is_nil() ? NodeId() : find_instance(document, origin);
  auto main = find_main_component(document, component);
  auto place = [&] (const Rect& bounds) {
    auto artboard =
      instance.is_nil() ? NodeId() : find_artboard(document, instance);
    auto view = m_view_provider ? m_view_provider() : std::nullopt;
    return place_main_component(document, artboard,
      get_loose_instances(document, m_measurer),
      view.value_or(CANVAS_BOUNDS), bounds);
  };
  if(main.is_nil()) {
    auto position = place(get_main_bounds(document, component, m_measurer));
    try {
      auto command = m_editor->execute(
        std::make_unique<RestoreMainComponentCommand>(
          component, make_translation(position.m_x, position.m_y),
          has_state ? *state : StateId()));
      if(!command) {
        return false;
      }
      main = static_cast<const RestoreMainComponentCommand&>(*command).
        get_main();
    } catch(const std::exception&) {
      return false;
    }
  } else {
    m_editor->get_context().enclose(std::vector{main});
    auto commands = std::vector<std::unique_ptr<Command>>();
    auto label = std::string("Change State");
    if(auto frame = get_frame(document, std::vector{main}, m_measurer);
        frame && !CANVAS_BOUNDS.contains(*frame)) {
      label = "Edit Main Component";
      commands.push_back(std::make_unique<TranslateCommand>(
        std::vector{main}, place(*frame)));
    }
    if(!is_in_front(document, main)) {
      label = "Edit Main Component";
      commands.push_back(std::make_unique<ArrangeCommand>(
        std::vector{main}, Arrangement::BRING_TO_FRONT));
    }
    if(has_state) {
      commands.push_back(std::make_unique<SetInstanceStateCommand>(
        std::vector{main}, *state));
    }
    m_editor->execute(std::make_unique<EditMainCommand>(
      std::move(label), std::move(commands), main));
    m_editor->get_selection().select(main);
  }
  if(!instance.is_nil() && instance != main) {
    m_instances.push_back(instance);
  }
  m_main = main;
  if(m_reveal_handler) {
    m_reveal_handler(main);
  }
  update();
  return true;
}

bool ComponentActions::return_to_instance() {
  if(!m_editor) {
    return false;
  }
  while(!m_instances.empty()) {
    auto instance = m_instances.back();
    m_instances.pop_back();
    if(m_editor->get_document().find(instance)) {
      m_editor->get_context().enclose(std::vector{instance});
      m_editor->get_selection().select(instance);
      if(m_reveal_handler) {
        m_reveal_handler(instance);
      }
      update();
      return true;
    }
  }
  update();
  return false;
}

void ComponentActions::update() {
  auto component = get_selected_component();
  auto main = get_selected_main();
  auto is_editable = !component.is_nil() && m_editor &&
    !is_linked(m_editor->get_document(), component);
  m_actions->set_enabled(EDIT_MAIN, is_editable && main.is_nil());
  auto is_in_main = false;
  if(m_editor && !m_editor->get_selection().is_empty()) {
    auto& first = m_editor->get_selection().get_nodes().front();
    is_in_main = first == m_main ||
      is_ancestor(m_editor->get_document(), m_main, first);
  }
  m_actions->set_enabled(PREVIOUS_INSTANCE, is_in_main && std::any_of(
    m_instances.begin(), m_instances.end(), [&] (const auto& instance) {
      return m_editor->get_document().find(instance) != nullptr;
    }));
  auto is_main_editable = is_editable && !main.is_nil();
  m_actions->set_enabled(ADD_STATE, is_main_editable);
  auto has_trigger = [&] (auto is_trigger) {
    if(!is_main_editable) {
      return false;
    }
    auto& document = m_editor->get_document();
    auto& master = document.get_resources().m_components.at(
      get_instance_role(document.get(main))->m_component).m_master;
    return std::ranges::any_of(document.get_prototype().m_interactions,
      [&] (const auto& interaction) {
        return interaction.m_owner == master &&
          is_trigger(interaction.m_trigger);
      });
  };
  auto has_states = is_main_editable && !m_editor->get_document().
    get_resources().m_components.at(get_instance_role(
      m_editor->get_document().get(main))->m_component).m_states.empty();
  m_actions->set_enabled(ADD_HOVER_STATE, is_main_editable && (!has_states ||
    !has_trigger([] (const Trigger& trigger) {
      return std::holds_alternative<HoverTrigger>(trigger);
    })));
  m_actions->set_enabled(ADD_TOGGLE_STATE, is_main_editable &&
    !has_trigger([] (const Trigger& trigger) {
      return std::holds_alternative<TapTrigger>(trigger);
    }));
}

std::vector<NodeId> ComponentActions::find_revealed_instances() const {
  auto instances = std::vector<NodeId>();
  if(!m_editor) {
    return instances;
  }
  auto& document = m_editor->get_document();
  auto pending = m_editor->get_selection().get_nodes();
  while(!pending.empty()) {
    auto id = pending.back();
    pending.pop_back();
    auto node = document.find(id);
    if(!node) {
      continue;
    }
    if(get_instance_role(*node)) {
      instances.push_back(id);
    }
    pending.insert(
      pending.end(), node->m_children.begin(), node->m_children.end());
  }
  return instances;
}

ComponentId ComponentActions::get_selected_component() const {
  if(!m_editor) {
    return ComponentId();
  }
  auto& document = m_editor->get_document();
  auto component = ComponentId();
  for(auto& id : m_editor->get_selection().get_nodes()) {
    auto instance = find_instance(document, id);
    if(instance.is_nil()) {
      return ComponentId();
    }
    auto& found = get_instance_role(document.get(instance))->m_component;
    if(!component.is_nil() && found != component) {
      return ComponentId();
    }
    component = found;
  }
  return component;
}

NodeId ComponentActions::get_selected_main() const {
  if(!m_editor) {
    return NodeId();
  }
  auto& primary = m_editor->get_selection().get_primary();
  if(primary.is_nil()) {
    return NodeId();
  }
  auto& document = m_editor->get_document();
  auto instance = find_instance(document, primary);
  if(instance.is_nil() || !get_instance_role(document.get(instance))->
      m_is_main) {
    return NodeId();
  }
  return instance;
}

void ComponentActions::add_state(StateKind kind) {
  auto main = get_selected_main();
  if(main.is_nil()) {
    return;
  }
  auto& document = m_editor->get_document();
  auto component = get_instance_role(document.get(main))->m_component;
  try {
    m_editor->execute(std::make_unique<AddStateCommand>(
      component, make_state_name(document, component, kind), kind));
  } catch(const std::exception&) {}
  update();
}
