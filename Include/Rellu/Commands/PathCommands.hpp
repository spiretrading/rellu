#ifndef RELLU_COMMANDS_PATH_COMMANDS_HPP
#define RELLU_COMMANDS_PATH_COMMANDS_HPP
#include <functional>
#include <optional>
#include <string>
#include <vector>
#include "Rellu/Commands/Command.hpp"
#include "Rellu/Commands/CommandRegistry.hpp"
#include "Rellu/Geometry/Path.hpp"
#include "Rellu/Model/CompoundResolution.hpp"
#include "Rellu/Model/ShapeGeometry.hpp"
#include "Rellu/Model/Style.hpp"
#include "Rellu/Model/Text.hpp"

namespace Rellu {

  /**
   * Returns the style Adobe XD gives a path drawn with its pen tool: no fill
   * and a 1 pixel #707070 centered border.
   */
  Style make_default_path_style();

  /**
   * Returns the label Adobe XD's menus give a boolean operation: Add,
   * Subtract, Intersect or Exclude Overlap.
   * @param operation The operation.
   */
  std::string get_operation_label(CompoundOperation operation);

  /**
   * Returns the prefix Adobe XD names the compound shapes made by a boolean
   * operation with: Union, Subtraction, Intersection or Exclusion followed
   * by a space.
   * @param operation The operation.
   */
  std::string get_name_prefix(CompoundOperation operation);

  /**
   * Replaces the geometry of a shape with a path, keeping its header and
   * style, so that editing the points of a rectangle, ellipse, polygon or
   * line converts it to a path.
   */
  class SetPathCommand : public Command {
    public:

      /**
       * Constructs a SetPathCommand.
       * @param label The label naming the operation, such as Edit Path.
       * @param id The shape node.
       * @param geometry The path in the node's local space.
       */
      SetPathCommand(std::string label, const NodeId& id,
        PathShape geometry) noexcept;

      /** Returns the node changed. */
      const NodeId& get_node() const;

      /** Returns the path set. */
      const PathShape& get_geometry() const;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

      /** Takes the path of a SetPathCommand changing the same node. */
      bool merge(const Command& command) override;

    private:
      std::string m_label;
      NodeId m_node;
      PathShape m_geometry;
  };

  /**
   * Returns the outline of a shape's geometry as a path of lines and
   * curves, as Convert to Path stores it.
   * @param geometry The geometry.
   */
  Path to_editable_path(const ShapeGeometry& geometry);

  /**
   * Tests whether Convert to Path changes a node: a shape that is not
   * already a path, or text that isn't blank.
   * @param document The document holding the node.
   * @param id The node's id.
   */
  bool is_convertible_to_path(const Document& document, const NodeId& id);

  /**
   * Converts shapes and text to paths drawing the same outline, labelled
   * Convert to Path. A compound shape becomes a path holding its result, and
   * its operands are removed. Text becomes a single path of all its glyphs
   * in the color of its last character. Nodes that are not convertible are
   * left unchanged.
   */
  class ConvertToPathCommand : public Command {
    public:

      /**
       * Constructs a ConvertToPathCommand.
       * @param nodes The shapes and text to convert.
       * @param outliner The function outlining the glyphs of text, or none
       *        if text is left unchanged.
       */
      explicit ConvertToPathCommand(std::vector<NodeId> nodes,
        TextOutliner outliner = TextOutliner()) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

    private:
      std::vector<NodeId> m_nodes;
      TextOutliner m_outliner;
  };

  /**
   * Gives a layer added to a boolean group, and the layers in it, the fill,
   * stroke, effects, opacity and blend mode of the closest boolean group
   * around it, as Adobe XD does. Component instances become ordinary groups
   * of editable layers. A layer outside of boolean groups is left alone.
   * @param document The document holding the layer.
   * @param transaction The transaction changing the document.
   * @param id The layer added.
   */
  void adopt_compound_look(
    const Document& document, Transaction& transaction, const NodeId& id);

  /**
   * Combines shapes, text and groups into a new compound shape, as Adobe
   * XD's boolean operations do, labelled after the operation. The compound
   * shape goes where find_wrapper_placement places it for the bottom-most
   * node, with the style of the first shape or text found from that node
   * down through groups,
   * holds the nodes as its operands, each keeping where it appears on the
   * canvas, and stores the result of combining their outlines, a group's
   * being the union of its children's. It is named after the operation with
   * the next number free, such as Union 1, and its operands and their
   * descendants lose their responsive resize pins.
   */
  class BooleanCommand : public Command {
    public:

      /**
       * Constructs a BooleanCommand.
       * @param nodes The nodes to combine, at least two.
       * @param operation The operation combining them.
       * @param outliner The function outlining the glyphs of text, or none
       *        if text contributes nothing.
       */
      BooleanCommand(std::vector<NodeId> nodes, CompoundOperation operation,
        TextOutliner outliner = TextOutliner()) noexcept;

      /** Returns the compound shape made by the last application, or nil. */
      const NodeId& get_compound() const;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      void set_container(const NodeId& container) override;
      std::optional<std::vector<NodeId>> get_selection() const override;
      std::vector<NodeId> get_unedited_mains() const override;

    private:
      std::vector<NodeId> m_nodes;
      CompoundOperation m_operation;
      TextOutliner m_outliner;
      std::optional<NodeId> m_container;
      NodeId m_compound;
      std::vector<NodeId> m_unedited_mains;
  };

  /**
   * Changes the operation of compound shapes and recomputes their results,
   * giving those without a custom name the operation's default name,
   * labelled after the operation.
   */
  class SetCompoundOperationCommand : public Command {
    public:

      /**
       * Constructs a SetCompoundOperationCommand.
       * @param nodes The compound shapes to change.
       * @param operation The operation to set.
       * @param outliner The function outlining the glyphs of text, or none
       *        if text contributes nothing.
       */
      SetCompoundOperationCommand(std::vector<NodeId> nodes,
        CompoundOperation operation,
        TextOutliner outliner = TextOutliner()) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

    private:
      std::vector<NodeId> m_nodes;
      CompoundOperation m_operation;
      TextOutliner m_outliner;
  };

  /**
   * Tests whether Outline Stroke changes a node, as Adobe XD enables it: a
   * shape, compound shape or text whose border is enabled, other than an
   * operand of a compound shape, or a group or mask group holding such a
   * node.
   * @param document The document holding the node.
   * @param id The node's id.
   */
  bool is_outline_strokable(const Document& document, const NodeId& id);

  /**
   * Turns the borders of shapes, compound shapes and text into filled paths
   * of curves as Adobe XD's Outline Stroke does, labelled Outline Stroke,
   * acting on the nodes within groups and mask groups. A node without a
   * fill, or a line, is replaced by a path of the same id and name filled
   * with its border's color. Otherwise the path, named after the node
   * followed by - Outline, is placed above the node, whose border is
   * disabled, along with copies of its interactions, and the two are
   * grouped under the node's name, opacity and blend mode when the node is
   * translucent, blended or in a stack. The path keeps the node's disabled
   * border and its hidden shadows and blur, which are hidden on a node kept
   * too.
   */
  class OutlineStrokeCommand : public Command {
    public:

      /**
       * Constructs an OutlineStrokeCommand.
       * @param nodes The nodes to outline, those that cannot be outlined
       *        staying selected.
       * @param outliner The function outlining the glyphs of text, or none
       *        to leave text as it is.
       */
      OutlineStrokeCommand(
        std::vector<NodeId> nodes, TextOutliner outliner) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      std::optional<std::vector<NodeId>> get_selection() const override;

    private:
      std::vector<NodeId> m_nodes;
      TextOutliner m_outliner;
      std::vector<NodeId> m_selection;

      void outline(const Document& document, Transaction& transaction,
        const NodeId& id, std::vector<NodeId>& results);
  };
  /**
   * Adds the commands of Adobe XD's Object > Path menu acting on targets:
   * object.path.add, object.path.subtract, object.path.intersect and
   * object.path.exclude, which combine two or more shapes, text or groups
   * other than component instances, scroll groups and videos, or change the
   * operation of a single compound shape, object.path.convert and
   * object.path.outline_stroke.
   * @param registry The registry to add to.
   * @param outliner The function outlining the glyphs of text, or none to
   *        leave text out of boolean operations and Outline Stroke.
   */
  void add_path_commands(
    CommandRegistry& registry, TextOutliner outliner = TextOutliner());
}

#endif
