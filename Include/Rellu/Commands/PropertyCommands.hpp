#ifndef RELLU_COMMANDS_PROPERTY_COMMANDS_HPP
#define RELLU_COMMANDS_PROPERTY_COMMANDS_HPP
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "Rellu/Commands/Command.hpp"
#include "Rellu/Geometry/BlendMode.hpp"
#include "Rellu/Model/Resources.hpp"

namespace Rellu {

  /**
   * Sets the opacity of nodes, labelled Opacity. A boolean group and the
   * shapes and text within it share one opacity, so that setting it on any of
   * them sets it on all.
   */
  class SetOpacityCommand : public Command {
    public:

      /**
       * Constructs a SetOpacityCommand.
       * @param nodes The nodes to change.
       * @param opacity The opacity, clamped to the range [0, 1].
       */
      SetOpacityCommand(std::vector<NodeId> nodes, double opacity) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

      /** Takes the opacity of a SetOpacityCommand changing the same nodes. */
      bool merge(const Command& command) override;

    private:
      std::vector<NodeId> m_nodes;
      double m_opacity;
  };

  /**
   * Sets the blend mode of nodes, labelled Set Blend Mode. A boolean group
   * and the shapes and text within it share one blend mode, so that setting
   * it on any of them sets it on all.
   */
  class SetBlendModeCommand : public Command {
    public:

      /**
       * Constructs a SetBlendModeCommand leaving the nodes' isolation.
       * @param nodes The nodes to change.
       * @param blend_mode The blend mode.
       */
      SetBlendModeCommand(
        std::vector<NodeId> nodes, BlendMode blend_mode) noexcept;

      /**
       * Constructs a SetBlendModeCommand.
       * @param nodes The nodes to change.
       * @param blend_mode The blend mode.
       * @param is_isolated Whether the nodes blend in isolation, or none to
       *        leave their isolation.
       */
      SetBlendModeCommand(std::vector<NodeId> nodes, BlendMode blend_mode,
        std::optional<bool> is_isolated) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

    private:
      std::vector<NodeId> m_nodes;
      BlendMode m_blend_mode;
      std::optional<bool> m_is_isolated;
  };

  /**
   * Makes the command stepping the blend mode as Adobe XD's Shift+Alt+Plus
   * and Shift+Alt+Minus do: the topmost node's blend mode moves to the
   * next or previous one the Properties panel lists for the nodes, which
   * every node then takes.
   * @param document The document holding the nodes.
   * @param nodes The nodes, artboards being left unchanged.
   * @param is_forward Whether to step to the next blend mode rather than
   *        the previous one.
   * @return The command, or <code>nullptr</code> if no node can change.
   */
  std::unique_ptr<Command> make_blend_mode_step(const Document& document,
    const std::vector<NodeId>& nodes, bool is_forward);

  /** Shows or hides nodes, labelled Show or Hide. */
  class SetVisibilityCommand : public Command {
    public:

      /**
       * Constructs a SetVisibilityCommand.
       * @param nodes The nodes to change.
       * @param is_visible Whether the nodes are shown.
       */
      SetVisibilityCommand(
        std::vector<NodeId> nodes, bool is_visible) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

    private:
      std::vector<NodeId> m_nodes;
      bool m_is_visible;
  };

  /** Locks or unlocks nodes, labelled Lock or Unlock. */
  class SetLockCommand : public Command {
    public:

      /**
       * Constructs a SetLockCommand.
       * @param nodes The nodes to change.
       * @param is_locked Whether the nodes are locked.
       */
      SetLockCommand(std::vector<NodeId> nodes, bool is_locked) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

    private:
      std::vector<NodeId> m_nodes;
      bool m_is_locked;
  };

  /**
   * Gives a node a custom name, labelled Rename, a component instance being
   * renamed as rename_instance describes.
   */
  class RenameCommand : public Command {
    public:

      /**
       * Constructs a RenameCommand.
       * @param id The node's id.
       * @param name The new name.
       */
      RenameCommand(const NodeId& id, std::string name) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

      /** Takes the name of a RenameCommand renaming the same node. */
      bool merge(const Command& command) override;

    private:
      NodeId m_id;
      std::string m_name;
  };

  /**
   * Sets the color profile of the document, labelled sRGB or Unmanaged,
   * changing nothing when the document already has it, one recording none
   * having the unmanaged profile.
   */
  class SetColorProfileCommand : public Command {
    public:

      /**
       * Constructs a SetColorProfileCommand.
       * @param profile The profile, SRGB or UNMANAGED.
       */
      explicit SetColorProfileCommand(ColorProfile profile) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      bool is_selection_edit() const override;

    private:
      ColorProfile m_profile;
  };
}

#endif
