#ifndef RELLU_UI_PROPERTY_DESCRIPTOR_HPP
#define RELLU_UI_PROPERTY_DESCRIPTOR_HPP
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>
#include <QString>
#include <QStringList>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/StackCommands.hpp"
#include "Rellu/Editor/TextSelection.hpp"
#include "Rellu/Geometry/BlendMode.hpp"
#include "Rellu/Geometry/Color.hpp"
#include "Rellu/Geometry/Point.hpp"
#include "Rellu/Geometry/Rect.hpp"
#include "Rellu/Geometry/Size.hpp"
#include "Rellu/Model/Document.hpp"
#include "Rellu/Model/Node.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Model/Style.hpp"

namespace Rellu {

  /** A value chosen among named options, such as a blend mode. */
  struct Choice {

    /** The index of the option chosen. */
    int m_index = 0;

    /** The names of the options. */
    QStringList m_options;

    bool operator ==(const Choice&) const = default;
  };

  /**
   * The value of a property, where std::monostate stands for a heading
   * without a value of its own.
   */
  using PropertyValue = std::variant<std::monostate, bool, int, double,
    QString, Color, Point, Size, Choice, Fill>;

  /** Describes a property of a node, along with its nested properties. */
  struct PropertyDescriptor {

    /**
     * The dot separated path identifying the property within its node, such
     * as <code>appearance.opacity</code>.
     */
    std::string m_path;

    /** The label shown. */
    QString m_label;

    /** The value. */
    PropertyValue m_value;

    /** The nested properties. */
    std::vector<PropertyDescriptor> m_children;

    /** Whether the value differs among the nodes described. */
    bool m_is_mixed = false;

    /**
     * Whether the value is shown without being editable, as the size of
     * text that sizes itself is.
     */
    bool m_is_read_only = false;
  };

  /** The style sections described for groups, by the groups' ids. */
  using GroupStyles =
    std::unordered_map<NodeId, std::vector<PropertyDescriptor>>;

  /**
   * Describes the properties of a node the way Adobe XD's property inspector
   * shows them, grouped into top-level sections in XD's order: align,
   * boolean, component, transform, layout, text, appearance, geometry,
   * fill, stroke, grid, effects and export, each present only for the kinds
   * of node XD shows it for. A reference is described by what it displays.
   * The grid section describes both kinds of grid, showing neither, since
   * the window rather than the artboard sets which kind is shown.
   * The text section of text being edited in place describes the
   * characters selected, or at a caret, the text typed there.
   * @param document The document containing the node.
   * @param id The node's id.
   * @param measurer The function measuring text.
   * @param selection The text being edited in place, or nullptr.
   * @return The sections, or empty if there is no such node.
   */
  std::vector<PropertyDescriptor> extract_properties(const Document& document,
    const NodeId& id, const TextMeasurer& measurer = estimate_text_bounds,
    const TextSelection* selection = nullptr);

  /**
   * Describes the properties several nodes share, a value that differs
   * among them being marked mixed and otherwise taken from the last node,
   * or for the font size and character spacing from the first: numbers
   * differ when they differ to two decimals from the first node's, and a
   * mixed value is the first node's. The position in the transform
   * section of several nodes is that of the frame of them all, and their
   * component section is only a heading.
   * @param document The document containing the nodes.
   * @param nodes The nodes' ids.
   * @param measurer The function measuring text.
   * @param selection The text being edited in place, or nullptr.
   * @param styles The style sections of groups described before, reused
   *        and added to, or nullptr.
   * @return The sections, or empty if there are no nodes.
   */
  std::vector<PropertyDescriptor> extract_common_properties(
    const Document& document, const std::vector<NodeId>& nodes,
    const TextMeasurer& measurer = estimate_text_bounds,
    const TextSelection* selection = nullptr, GroupStyles* styles = nullptr);

  /**
   * Returns the position and size shown for nodes: the top left corner of
   * the box around their transformed local bounds in document space,
   * relative to the artboard holding them all if there is one, with the
   * size of a single node's local bounds or of the box around several
   * nodes. A group's local bounds enclose the boxes of its children in its
   * space. The frame of a single artboard is its own.
   * @param document The document containing the nodes.
   * @param nodes The nodes' ids.
   * @param measurer The function measuring text.
   * @return The frame, or <code>std::nullopt</code> if the nodes draw
   *         nothing.
   */
  std::optional<Rect> get_frame(const Document& document,
    const std::vector<NodeId>& nodes,
    const TextMeasurer& measurer = estimate_text_bounds);

  /**
   * Returns the size shown for a node: the size stored for a component
   * instance, even where its content has another one, as in Adobe XD, or
   * otherwise the size of its content.
   * @param node The node.
   * @param content The size of the node's content.
   */
  Size get_shown_size(const Node& node, Size content);

  /**
   * Finds a property by its path.
   * @param properties The properties to search, including nested ones.
   * @param path The property's path.
   * @return The property, or <code>nullptr</code> if there is none.
   */
  const PropertyDescriptor* find_property(
    const std::vector<PropertyDescriptor>& properties, std::string_view path);

  /**
   * Formats a property value for display.
   * @param value The value to format.
   */
  QString to_text(const PropertyValue& value);

  /**
   * Returns the blend mode chosen among the options of a blend mode
   * property, Pass Through choosing BlendMode::NORMAL.
   * @param choice The choice.
   * @return The blend mode, or <code>std::nullopt</code> if the choice
   *         names none.
   */
  std::optional<BlendMode> get_blend_mode(const Choice& choice);

  /**
   * Returns the padding side a property's field sets.
   * @param path The property's path.
   * @return The side, or <code>std::nullopt</code> if the field sets no
   *         padding.
   */
  std::optional<PaddingSide> get_padding_side(std::string_view path);
}

#endif
