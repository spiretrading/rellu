#ifndef RELLU_COMMANDS_ASSET_COMMANDS_HPP
#define RELLU_COMMANDS_ASSET_COMMANDS_HPP
#include <optional>
#include <string>
#include <vector>
#include "Rellu/Commands/Command.hpp"
#include "Rellu/Commands/CommandRegistry.hpp"
#include "Rellu/Commands/TextCommands.hpp"
#include "Rellu/Model/Resources.hpp"

namespace Rellu {

  /** The id of the section of the document's assets listing colors. */
  inline const auto COLOR_SECTION = std::string("groupColors");

  /** The id of the section of the document's assets listing text styles. */
  inline const auto CHARACTER_STYLE_SECTION =
    std::string("groupCharacterStyles");

  /**
   * The id of the section of the document's assets listing components, each
   * listed as the id of its master.
   */
  inline const auto COMPONENT_SECTION = std::string("groupComponents");

  /** An entry listed within a section or group of the document's assets. */
  struct AssetEntry {

    /** The id of the group listed, or empty if the entry is an asset. */
    std::string m_group;

    /** The id of the asset listed, or nil if the entry is a group. */
    NodeId m_asset;

    bool operator ==(const AssetEntry&) const = default;
  };

  /**
   * Returns the key Adobe XD orders an asset by between two others.
   * @param lower The key before, or empty for the start.
   * @param upper The key after, or empty for the end.
   */
  std::string make_order_between(
    const std::string& lower, const std::string& upper);

  /**
   * Returns ascending keys spread between two others as Adobe XD makes
   * them for several assets at once.
   * @param count The number of keys.
   * @param lower The key before, or empty for the start.
   * @param upper The key after, or empty for the end.
   */
  std::vector<std::string> make_orders_between(
    std::size_t count, const std::string& lower, const std::string& upper);

  /**
   * Returns the id of the section listing an asset: COLOR_SECTION,
   * CHARACTER_STYLE_SECTION, COMPONENT_SECTION, or empty if there is no
   * such asset.
   * @param resources The resources holding the asset.
   * @param asset The id of a color swatch, character style or component's
   *        master.
   */
  std::string find_section(const Resources& resources, const NodeId& asset);

  /**
   * Returns the id of the group directly holding an asset, its section's
   * id if it is in no group.
   * @param resources The resources holding the asset.
   * @param asset The id of a color swatch, character style or component's
   *        master.
   */
  std::string find_asset_group(
    const Resources& resources, const NodeId& asset);

  /**
   * Returns the names of the groups holding an asset, outermost first, as
   * Adobe XD's Layers panel shows them before a component's name.
   * @param resources The resources holding the asset.
   * @param asset The id of a color swatch, character style or component's
   *        master.
   */
  std::vector<std::string> get_group_path(
    const Resources& resources, const NodeId& asset);

  /**
   * Files an asset into the group of its section a path of group names
   * leads to, creating the groups missing, as Adobe XD does for a component
   * named with slashes: an asset not already in that group is ordered first
   * in it, and the groups it leaves that become empty are removed.
   * @param document The document holding the asset.
   * @param transaction The open transaction on the <i>document</i>.
   * @param asset The id of a color swatch, character style or component's
   *        master.
   * @param path The names of the groups, outermost first, or empty for the
   *        section.
   */
  void file_asset(const Document& document, Transaction& transaction,
    const NodeId& asset, const std::vector<std::string>& path);

  /**
   * Orders the assets of a section that are in no group first in the
   * section, as Adobe XD does for assets added.
   * @param document The document holding the assets.
   * @param transaction The open transaction on the <i>document</i>.
   * @param section The section's id.
   */
  void place_new_assets(const Document& document, Transaction& transaction,
    const std::string& section);

  /**
   * Lists the groups and assets directly within a section or group in the
   * order Adobe XD's Document Assets panel shows them: those without an
   * ordering key first, latest first, then by their keys.
   * @param resources The resources holding the assets.
   * @param group The id of the section or group.
   */
  std::vector<AssetEntry> list_assets(
    const Resources& resources, const std::string& group);

  /**
   * Lists the visible nodes on the canvas painted with a color swatch's
   * color or gradient as a fill or border.
   * @param document The document.
   * @param swatch The swatch.
   */
  std::vector<NodeId> find_swatch_instances(
    const Document& document, const ColorSwatch& swatch);

  /**
   * Lists the visible text on the canvas styled by a character style.
   * @param document The document.
   * @param style The style.
   */
  std::vector<NodeId> find_character_style_instances(
    const Document& document, const CharacterStyle& style);

  /**
   * Places assets of one section in a new group of assets named New group
   * within the group holding the first of them, labelled Create Asset
   * Group.
   */
  class GroupAssetsCommand : public Command {
    public:

      /**
       * Constructs a GroupAssetsCommand.
       * @param assets The ids of the color swatches, character styles or
       *        components' masters.
       */
      explicit GroupAssetsCommand(std::vector<NodeId> assets) noexcept;

      /** Returns the id of the group made. */
      const std::string& get_group() const;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      bool is_selection_edit() const override;

    private:
      std::vector<NodeId> m_assets;
      std::string m_group;
  };

  /**
   * Moves assets of one section to the start of a group of that section or
   * to the section itself, labelled Set Order in Group.
   */
  class MoveAssetsCommand : public Command {
    public:

      /**
       * Constructs a MoveAssetsCommand.
       * @param assets The ids of the color swatches, character styles or
       *        components' masters.
       * @param group The id of the group, or of the section.
       */
      MoveAssetsCommand(std::vector<NodeId> assets, std::string group) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      bool is_selection_edit() const override;

    private:
      std::vector<NodeId> m_assets;
      std::string m_group;
  };

  /**
   * Moves assets of one section into a group of that section or the section
   * itself, between two of its assets, labelled Reorder in group unless
   * given another label.
   */
  class ReorderAssetsCommand : public Command {
    public:

      /**
       * Constructs a ReorderAssetsCommand.
       * @param assets The ids of the color swatches, character styles or
       *        components' masters.
       * @param group The id of the group, or of the section.
       * @param previous The asset of the group the assets follow, or nil to
       *        place them first.
       * @param next The asset of the group the assets precede, or nil to
       *        place them after the <i>previous</i> one.
       */
      ReorderAssetsCommand(std::vector<NodeId> assets, std::string group,
        const NodeId& previous, const NodeId& next) noexcept;

      /**
       * Constructs a ReorderAssetsCommand with a label.
       * @param assets The ids of the color swatches, character styles or
       *        components' masters.
       * @param group The id of the group, or of the section.
       * @param previous The asset of the group the assets follow, or nil to
       *        place them first.
       * @param next The asset of the group the assets precede, or nil to
       *        place them after the <i>previous</i> one.
       * @param label The label naming the operation.
       */
      ReorderAssetsCommand(std::vector<NodeId> assets, std::string group,
        const NodeId& previous, const NodeId& next,
        std::string label) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      bool is_selection_edit() const override;

    private:
      std::vector<NodeId> m_assets;
      std::string m_group;
      NodeId m_previous;
      NodeId m_next;
      std::string m_label;
  };

  /**
   * Adds a group of assets first within another group or a section,
   * labelled Create Asset Group, as Create subgroup does.
   */
  class AddAssetGroupCommand : public Command {
    public:

      /**
       * Constructs an AddAssetGroupCommand naming the group New group.
       * @param parent The id of the group or section to hold the new group.
       */
      explicit AddAssetGroupCommand(std::string parent) noexcept;

      /**
       * Constructs an AddAssetGroupCommand.
       * @param parent The id of the group or section to hold the new group.
       * @param name The new group's name.
       */
      AddAssetGroupCommand(std::string parent, std::string name) noexcept;

      /** Returns the id of the group made. */
      const std::string& get_group() const;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      bool is_selection_edit() const override;

    private:
      std::string m_parent;
      std::string m_name;
      std::string m_group;
  };

  /**
   * Removes a group of assets, labelled Delete Asset Group: as Ungroup
   * does, its assets and groups then belonging to its parent, or as Delete
   * does, deleting them too.
   */
  class RemoveAssetGroupCommand : public Command {
    public:

      /**
       * Constructs a RemoveAssetGroupCommand.
       * @param group The group's id.
       * @param is_content_deleted Whether the assets and groups within the
       *        group are deleted.
       */
      RemoveAssetGroupCommand(
        std::string group, bool is_content_deleted) noexcept;

      /**
       * Constructs a RemoveAssetGroupCommand deleting the group's content.
       * @param group The group's id.
       * @param selection The nodes selected, selected afterwards as
       *        remap_selection does when components are deleted.
       */
      RemoveAssetGroupCommand(
        std::string group, std::vector<NodeId> selection) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      bool is_selection_edit() const override;
      std::optional<std::vector<NodeId>> get_selection() const override;

    private:
      std::string m_group;
      bool m_is_content_deleted;
      std::vector<NodeId> m_selection;
      std::optional<std::vector<NodeId>> m_remapped;
  };

  /** Renames a group of assets, labelled Rename Asset Group. */
  class RenameAssetGroupCommand : public Command {
    public:

      /**
       * Constructs a RenameAssetGroupCommand.
       * @param group The group's id.
       * @param name The new name.
       */
      RenameAssetGroupCommand(std::string group, std::string name) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      bool is_selection_edit() const override;

    private:
      std::string m_group;
      std::string m_name;
  };

  /**
   * Appends a color swatch to the document's assets, labelled Add Color to
   * Assets, ordering it first among the assets of its section.
   */
  class AddSwatchCommand : public Command {
    public:

      /**
       * Constructs an AddSwatchCommand.
       * @param swatch The swatch, whose id is generated if nil.
       */
      explicit AddSwatchCommand(ColorSwatch swatch) noexcept;

      /** Returns the id of the swatch added. */
      const SwatchId& get_id() const;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      bool is_selection_edit() const override;

    private:
      ColorSwatch m_swatch;
  };

  /** Replaces the colors listed by the color picker, labelled Color Swatch. */
  class SetPickerSwatchesCommand : public Command {
    public:

      /**
       * Constructs a SetPickerSwatchesCommand.
       * @param swatches The colors in stored order.
       */
      explicit SetPickerSwatchesCommand(std::vector<Color> swatches) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      bool is_selection_edit() const override;

    private:
      std::vector<Color> m_swatches;
  };

  /**
   * Replaces a color swatch as Adobe XD's Edit Color does, labelled Edit
   * Color: the fills, borders and text painted with its previous color or
   * gradient, or linked to it, take the new one, and the other swatches of
   * the new color or gradient are removed.
   */
  class ReplaceSwatchCommand : public Command {
    public:

      /**
       * Constructs a ReplaceSwatchCommand.
       * @param swatch The new swatch, replacing the one with its id.
       */
      explicit ReplaceSwatchCommand(ColorSwatch swatch) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      bool is_selection_edit() const override;

    private:
      ColorSwatch m_swatch;
  };

  /** Renames a color swatch, labelled Rename Color. */
  class RenameSwatchCommand : public Command {
    public:

      /**
       * Constructs a RenameSwatchCommand.
       * @param id The swatch's id.
       * @param name The new name, empty for none.
       */
      RenameSwatchCommand(const SwatchId& id, std::string name) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      bool is_selection_edit() const override;

    private:
      SwatchId m_id;
      std::string m_name;
  };

  /**
   * Removes a color swatch, unlinking the fills linked to it while keeping
   * their color, labelled Delete Color.
   */
  class RemoveSwatchCommand : public Command {
    public:

      /**
       * Constructs a RemoveSwatchCommand.
       * @param id The swatch's id.
       */
      explicit RemoveSwatchCommand(const SwatchId& id) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      bool is_selection_edit() const override;

    private:
      SwatchId m_id;
  };

  /**
   * Appends a character style to the document's assets, labelled Add
   * Character Style to Assets, ordering it first among the character
   * styles.
   */
  class AddCharacterStyleCommand : public Command {
    public:

      /**
       * Constructs an AddCharacterStyleCommand.
       * @param style The style, whose id is generated if nil.
       */
      explicit AddCharacterStyleCommand(CharacterStyle style) noexcept;

      /** Returns the id of the style added. */
      const CharacterStyleId& get_id() const;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      bool is_selection_edit() const override;

    private:
      CharacterStyle m_style;
  };

  /**
   * Replaces a character style, restyling the text linked to it, labelled
   * Edit Character Style.
   */
  class ReplaceCharacterStyleCommand : public Command {
    public:

      /**
       * Constructs a ReplaceCharacterStyleCommand.
       * @param style The new style, replacing the one with its id.
       */
      explicit ReplaceCharacterStyleCommand(CharacterStyle style) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      bool is_selection_edit() const override;

      /**
       * Takes the style of a ReplaceCharacterStyleCommand replacing the same
       * one.
       */
      bool merge(const Command& command) override;

    private:
      CharacterStyle m_style;
  };

  /** Renames a character style, labelled Rename Character Style. */
  class RenameCharacterStyleCommand : public Command {
    public:

      /**
       * Constructs a RenameCharacterStyleCommand.
       * @param id The style's id.
       * @param name The new name.
       */
      RenameCharacterStyleCommand(
        const CharacterStyleId& id, std::string name) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      bool is_selection_edit() const override;

    private:
      CharacterStyleId m_id;
      std::string m_name;
  };

  /**
   * Removes a character style, unlinking the text linked to it while
   * keeping its styling, labelled Delete Character Style.
   */
  class RemoveCharacterStyleCommand : public Command {
    public:

      /**
       * Constructs a RemoveCharacterStyleCommand.
       * @param id The style's id.
       */
      explicit RemoveCharacterStyleCommand(
        const CharacterStyleId& id) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      bool is_selection_edit() const override;

    private:
      CharacterStyleId m_id;
  };

  /**
   * Styles the whole of text nodes, or a range of them, with a character
   * style and links the text styled to it, labelled Apply Character Style.
   */
  class ApplyCharacterStyleCommand : public Command {
    public:

      /**
       * Constructs an ApplyCharacterStyleCommand.
       * @param nodes The nodes to style; those that are not text are left
       *        unchanged.
       * @param style The style's id.
       * @param range The range of the text to style, or none for the whole
       *        of it.
       */
      ApplyCharacterStyleCommand(std::vector<NodeId> nodes,
        const CharacterStyleId& style,
        std::optional<TextRange> range = std::nullopt) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

    private:
      std::vector<NodeId> m_nodes;
      CharacterStyleId m_style;
      std::optional<TextRange> m_range;
  };

  /**
   * Applies a color swatch to nodes as Adobe XD's Document Assets panel
   * does, labelled Apply Color, or Apply Gradient for a gradient. As a
   * fill, the swatch paints the nodes other than lines and the shapes and
   * text within groups whose fill is on and not an image, a gradient
   * skipping text and keeping the geometry of a gradient of its kind it
   * replaces, and a fill that is off staying off. As a border, its color
   * turns on the border of the nodes other than artboards and of the shapes
   * and text within groups whose border is on.
   */
  class ApplySwatchCommand : public Command {
    public:

      /**
       * Constructs an ApplySwatchCommand.
       * @param nodes The nodes to paint.
       * @param swatch The swatch.
       * @param is_border Whether the swatch's color is applied to borders
       *        rather than fills.
       */
      ApplySwatchCommand(std::vector<NodeId> nodes, ColorSwatch swatch,
        bool is_border) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

    private:
      std::vector<NodeId> m_nodes;
      ColorSwatch m_swatch;
      bool m_is_border;
  };

  /**
   * Makes the command adding the distinct fill and border colors of nodes
   * to the document's assets, labelled Add Color to Assets or Add Colors to
   * Assets, skipping colors already there and angular gradients, taking the
   * color of each run of text, and ordering the last color added first.
   * @param document The document holding the nodes.
   * @param nodes The nodes, the shapes and text within groups, artboards
   *        and component instances included.
   * @return The command, or <code>nullptr</code> if there is no new color.
   */
  std::unique_ptr<Command> make_add_colors_command(
    const Document& document, const std::vector<NodeId>& nodes);

  /**
   * Makes the command adding the distinct character styles of the runs of
   * text nodes to the document's assets, labelled Add Character Style to
   * Assets or Add Character Styles to Assets, skipping styles already there
   * and ordering the last style added first.
   * @param document The document holding the nodes.
   * @param nodes The nodes, the text within groups, artboards and component
   *        instances included.
   * @return The command, or <code>nullptr</code> if there is no new style.
   */
  std::unique_ptr<Command> make_add_character_styles_command(
    const Document& document, const std::vector<NodeId>& nodes);

  /**
   * Tests whether make_add_colors_command has a color to add.
   * @param document The document holding the nodes.
   * @param nodes The nodes.
   */
  bool has_new_colors(
    const Document& document, const std::vector<NodeId>& nodes);

  /**
   * Tests whether make_add_character_styles_command has a style to add.
   * @param document The document holding the nodes.
   * @param nodes The nodes.
   */
  bool has_new_character_styles(
    const Document& document, const std::vector<NodeId>& nodes);

  /**
   * Adds the commands object.add_color and object.add_character_style.
   * @param registry The registry to add to.
   */
  void add_asset_commands(CommandRegistry& registry);

  /**
   * Returns the fill painting a color swatch: a solid fill linked to it, or
   * a gradient of its stops, top to bottom when linear, filling the
   * bounding box from its center when radial, and around its center when
   * angular.
   * @param swatch The swatch.
   */
  Fill make_swatch_fill(const ColorSwatch& swatch);

  /**
   * Returns the kind of swatch gradient a gradient's geometry paints.
   * @param geometry The geometry.
   */
  SwatchGradient get_swatch_gradient(const GradientGeometry& geometry);

  /**
   * Returns the character style describing the first character of a text.
   * @param text The text.
   */
  CharacterStyle make_character_style(const Text& text);

  /**
   * Finds the swatch a fill shows: the one it is linked to, otherwise the
   * first whose color or stops it paints.
   * @param resources The resources holding the swatches.
   * @param fill The fill.
   * @return The swatch, or <code>nullptr</code> if there is none.
   */
  const ColorSwatch* find_swatch(const Resources& resources, const Fill& fill);

  /**
   * Finds the character style the first character of a text shows: the one
   * it is linked to, otherwise the first describing it.
   * @param resources The resources holding the styles.
   * @param text The text.
   * @return The style, or <code>nullptr</code> if there is none.
   */
  const CharacterStyle* find_character_style(
    const Resources& resources, const Text& text);

  /**
   * Finds the swatches showing the fill and border colors of nodes, as
   * Adobe XD's Reveal Color in Assets does.
   * @param document The document holding the nodes.
   * @param nodes The nodes, the shapes and text within groups included.
   * @return The distinct swatches in the order found.
   */
  std::vector<SwatchId> find_used_swatches(
    const Document& document, const std::vector<NodeId>& nodes);

  /**
   * Finds the character styles shown by the text of nodes, as Adobe XD's
   * Reveal Character Style in Assets does.
   * @param document The document holding the nodes.
   * @param nodes The nodes, the text within groups included.
   * @return The distinct styles in the order found.
   */
  std::vector<CharacterStyleId> find_used_character_styles(
    const Document& document, const std::vector<NodeId>& nodes);
}

#endif
