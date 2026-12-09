#ifndef RELLU_UI_COMPONENT_ACTIONS_HPP
#define RELLU_UI_COMPONENT_ACTIONS_HPP
#include <functional>
#include <vector>
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Editor/Editor.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Model/Subscription.hpp"
#include "Rellu/Ui/ActionRegistry.hpp"

namespace Rellu {

  /**
   * Handles the actions navigating between component instances and their
   * main components, and the actions adding and deleting the states of the
   * selected main component: object.edit_main_component,
   * object.previous_instance, object.reveal_component, component.add_state,
   * component.add_hover_state, component.add_toggle_state and
   * component.delete_state, enabling each while it applies to the selection.
   * Back to Previous Instance applies while the selection starts within the
   * main component last edited. Edit Main Component applies while every
   * selected node lies in an instance of the same component.
   * Reveal Component in Assets shows the components of the instances among
   * the selection and its descendants, as Adobe XD does, its context menu
   * entry reading Reveal Components in Assets for several instances.
   */
  class ComponentActions {
    public:

      /** Shows a node to the user. */
      using NodeHandler = std::function<void (const NodeId& id)>;

      /** Shows components to the user. */
      using ComponentHandler =
        std::function<void (const std::vector<ComponentId>& ids)>;

      /**
       * Constructs ComponentActions without an editor.
       * @param actions The registry holding the actions, to which the
       *        component state actions are added.
       */
      explicit ComponentActions(ActionRegistry& actions);

      ~ComponentActions();

      /** Returns the editor acted on, or <code>nullptr</code>. */
      Editor* get_editor() const;

      /**
       * Sets the editor acted on.
       * @param editor The editor, or <code>nullptr</code> for none.
       */
      void set_editor(Editor* editor);

      /**
       * Sets the function showing a node that becomes selected.
       * @param handler The function.
       */
      void set_reveal_handler(NodeHandler handler);

      /**
       * Sets the function showing components in the assets panel.
       * @param handler The function.
       */
      void set_component_handler(ComponentHandler handler);

      /**
       * Selects a component's main component, placing one on the pasteboard
       * as Edit Main Component does when the component has none.
       * @param component The component.
       * @return <code>true</code> iff a main component is selected.
       */
      bool edit_main_component(const ComponentId& component);

      /**
       * Selects the instance the most recent Edit Main Component started
       * from.
       * @return <code>true</code> iff an instance is selected.
       */
      bool return_to_instance();

      /** Enables the actions that apply to the editor's selection. */
      void update();

    private:
      ActionRegistry* m_actions;
      Editor* m_editor;
      NodeHandler m_reveal_handler;
      ComponentHandler m_component_handler;
      std::vector<NodeId> m_instances;
      NodeId m_main;
      Subscription m_selection_subscription;
      Subscription m_history_subscription;

      ComponentActions(const ComponentActions&) = delete;
      ComponentActions& operator =(const ComponentActions&) = delete;
      std::vector<NodeId> find_revealed_instances() const;
      ComponentId get_selected_component() const;
      NodeId get_selected_main() const;
      void add_state(StateKind kind);
      void delete_state();
  };
}

#endif
