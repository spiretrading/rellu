#ifndef RELLU_COMMANDS_REPEAT_GRID_COMMANDS_HPP
#define RELLU_COMMANDS_REPEAT_GRID_COMMANDS_HPP
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/Command.hpp"
#include "Rellu/Commands/CommandRegistry.hpp"
#include "Rellu/Geometry/Size.hpp"
#include "Rellu/Model/Layout.hpp"
#include "Rellu/Model/Resources.hpp"
#include "Rellu/Model/Style.hpp"

namespace Rellu {

  /** The space Adobe XD puts between the cells of a new repeat grid. */
  inline constexpr auto DEFAULT_REPEAT_SPACING = 20.0;

  /** The most layers a single edit creates by making repeat grids larger. */
  inline constexpr auto MAXIMUM_CREATED_LAYERS = std::int64_t(200000);

  /**
   * Tests whether a node is a group with the repeat grid role.
   * @param document The document holding the node.
   * @param id The node's id.
   */
  bool is_repeat_grid(const Document& document, const NodeId& id);

  /**
   * Tests whether a node is or shows, as in a component's copy, a repeat
   * grid.
   * @param document The document holding the node.
   * @param id The node's id.
   */
  bool is_shown_as_repeat_grid(const Document& document, const NodeId& id);

  /**
   * Counts the layers created by adding a cell to a repeat grid, those
   * created in its copies in other cells and component instances included.
   * @param document The document holding the grid.
   * @param grid The repeat grid's id.
   */
  std::int64_t count_cell_layers(const Document& document, const NodeId& grid);

  /**
   * Limits the size a repeat grid is given to the largest size, between its
   * own and the one asked for, that adds no more than a number of cells.
   * @param grid The repeat grid before the edit.
   * @param size The size asked for.
   * @param rows The number of rows the grid has now.
   * @param cells The most cells to add.
   */
  Size limit_repeat_size(
    const RepeatGrid& grid, Size size, int rows, std::int64_t cells);

  /**
   * Gives the texts and shapes of a repeat grid's cell that have a series of
   * contents or fills the ones for the cell's position.
   * @param document The document holding the cell.
   * @param transaction The open transaction on the <i>document</i>.
   * @param cell The cell's id.
   * @param index The cell's position among the grid's cells.
   */
  void continue_series(const Document& document, Transaction& transaction,
    const NodeId& cell, std::size_t index);

  /**
   * Finds the repeat grid two nodes lie in different cells of.
   * @param document The document holding the nodes.
   * @param first The first node's id.
   * @param second The second node's id.
   * @return The grid's id, or nil if there is none.
   */
  NodeId find_spanned_grid(
    const Document& document, const NodeId& first, const NodeId& second);

  /**
   * Turns nodes into a repeat grid of one cell, labelled Make Repeat Grid,
   * named Repeat Grid with the next free number. Hidden nodes are shown. A
   * single group, stacked or padded or not, other than a component
   * instance, mask, scroll group or repeat grid, that is opaque, not
   * blended, not rotated, scaled or turned in 3D becomes the cell itself,
   * the grid taking its custom name;
   * otherwise the nodes are grouped into the cell. The grid takes the place
   * of the cell, or goes where find_wrapper_placement places it, and covers
   * what the nodes draw, its cell sized to
   * match, and every node keeps where it appears on the canvas.
   */
  class RepeatGridCommand : public Command {
    public:

      /**
       * Constructs a RepeatGridCommand.
       * @param nodes The nodes to repeat, none of them an artboard.
       * @param measurer The function measuring text, which sizes the cell.
       */
      explicit RepeatGridCommand(std::vector<NodeId> nodes,
        TextMeasurer measurer = estimate_text_bounds) noexcept;

      /** Returns the grid made by the last application, or nil. */
      const NodeId& get_grid() const;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      void set_container(const NodeId& container) override;
      std::optional<std::vector<NodeId>> get_selection() const override;
      std::vector<NodeId> get_unedited_mains() const override;

    private:
      std::vector<NodeId> m_nodes;
      TextMeasurer m_measurer;
      std::optional<NodeId> m_container;
      NodeId m_grid;
      std::vector<NodeId> m_unedited_mains;
  };

  /**
   * Ungroups repeat grids as Adobe XD does, labelled Ungroup Grid: the layers
   * of cells that each hold one layer take the grid's place, and otherwise
   * its cells do, as named groups.
   */
  class UngroupGridCommand : public Command {
    public:

      /**
       * Constructs an UngroupGridCommand.
       * @param nodes The repeat grids, other nodes being left unchanged.
       * @param measurer Measures text bounds.
       */
      explicit UngroupGridCommand(std::vector<NodeId> nodes,
        TextMeasurer measurer = estimate_text_bounds) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      std::optional<std::vector<NodeId>> get_selection() const override;

    private:
      std::vector<NodeId> m_nodes;
      TextMeasurer m_measurer;
      std::vector<NodeId> m_selection;
  };

  /**
   * Sets the size a repeat grid shows, labelled Resize, adding or removing
   * the cells that start within it, as many as limit_repeat_cells allows,
   * the rest of the size staying empty. A new cell copies the nearest existing
   * cell in its column, or in its row past the last column, except that, as
   * in Adobe XD, a cell removed earlier in the same merged resize comes back
   * at its row and column. The grid stops at the largest size that keeps the
   * layers created since the first of the merged resizes within a maximum.
   */
  class ResizeRepeatGridCommand : public Command {
    public:

      /**
       * Constructs a ResizeRepeatGridCommand.
       * @param grid The repeat grid.
       * @param size The size shown.
       * @param maximum The most layers to create.
       */
      ResizeRepeatGridCommand(const NodeId& grid, Size size,
        std::int64_t maximum = MAXIMUM_CREATED_LAYERS) noexcept;

      /**
       * Returns the number of layers another cell creates, if the last
       * application needed it.
       */
      std::optional<std::int64_t> get_cell_layers() const;

      /**
       * Sets the number of layers another cell creates, which is counted
       * otherwise.
       */
      void set_cell_layers(std::int64_t layers);

      /** Returns the number of layers created since the first resize. */
      std::int64_t get_created_layers() const;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

      /** Takes the size of a ResizeRepeatGridCommand of the same grid. */
      bool merge(const Command& command) override;

    private:
      struct Progress;
      NodeId m_grid;
      Size m_size;
      std::int64_t m_maximum;
      std::optional<std::int64_t> m_cell_layers;
      mutable std::shared_ptr<Progress> m_progress;
  };

  /**
   * Sets the space between the columns or rows of repeat grids, labelled
   * Spacing, a grid showing all its cells growing or shrinking with them.
   */
  class SetRepeatGridSpacingCommand : public Command {
    public:

      /**
       * Constructs a SetRepeatGridSpacingCommand.
       * @param nodes The repeat grids, other nodes being left unchanged.
       * @param orientation HORIZONTAL for the space between columns,
       *        VERTICAL for the space between rows.
       * @param spacing The space, at least one less than the negated cell
       *        size.
       */
      SetRepeatGridSpacingCommand(std::vector<NodeId> nodes,
        Orientation orientation, double spacing) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

      /**
       * Takes the spacing of a SetRepeatGridSpacingCommand of the same grids
       * and orientation.
       */
      bool merge(const Command& command) override;

    private:
      std::vector<NodeId> m_nodes;
      Orientation m_orientation;
      double m_spacing;
  };

  /**
   * Fills text with the lines of a text file dropped on it, labelled Import,
   * as Adobe XD does: empty lines are dropped, and the text keeps the lines
   * as its series, the copy of it in each cell of a repeat grid holding it
   * showing the line at its cell's place in turn. Within a component
   * instance the text shows the first line only.
   */
  class TextSeriesCommand : public Command {
    public:

      /**
       * Constructs a TextSeriesCommand.
       * @param text The text.
       * @param lines The lines.
       */
      TextSeriesCommand(
        const NodeId& text, std::vector<std::u16string> lines) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      std::optional<std::vector<NodeId>> get_selection() const override;

    private:
      NodeId m_text;
      std::vector<std::u16string> m_lines;
  };

  /**
   * Fills a shape with images dropped on it, labelled Import, as Adobe XD
   * does. Several images become the shape's series, the copy of it in each
   * cell of a repeat grid holding it showing the image at its cell's place
   * in turn. A single image replaces the one at the shape's place in its
   * series, or, replacing an image in a cell other than the first of a
   * repeat grid, alternates with it across the cells; otherwise it fills
   * the shape alone. A shape without a custom name, or named after an image,
   * takes the image's name as a name from an external source.
   */
  class ImageSeriesCommand : public Command {
    public:

      /**
       * Constructs an ImageSeriesCommand.
       * @param shape The shape.
       * @param fills The image fills, in order.
       * @param images The images the fills show.
       * @param name The name of the first image, or empty to keep the
       *        shape's name.
       */
      ImageSeriesCommand(const NodeId& shape, std::vector<Fill> fills,
        std::vector<ImageResource> images, std::string name) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      std::optional<std::vector<NodeId>> get_selection() const override;

    private:
      NodeId m_shape;
      std::vector<Fill> m_fills;
      std::vector<ImageResource> m_images;
      std::string m_name;
  };

  /**
   * Makes the commands giving repeat grids the same width or height.
   * @param document The document holding the grids.
   * @param grids The repeat grids.
   * @param orientation HORIZONTAL for the width, VERTICAL for the height.
   * @param extent The width or height.
   * @param maximum The most layers the commands create together.
   */
  std::vector<std::unique_ptr<Command>> make_repeat_grid_resizes(
    const Document& document, const std::vector<NodeId>& grids,
    Orientation orientation, double extent,
    std::int64_t maximum = MAXIMUM_CREATED_LAYERS);

  /**
   * Makes the command ungrouping targets that are all repeat grids.
   * @param document The document holding the targets.
   * @param targets The targets.
   * @param measurer Measures text bounds.
   * @return An UngroupGridCommand, or <code>nullptr</code> unless every
   *         top-level target is a repeat grid.
   */
  std::unique_ptr<Command> make_ungroup_grid_command(
    const Document& document, const std::vector<NodeId>& targets,
    const TextMeasurer& measurer = estimate_text_bounds);

  /**
   * Adds object.repeat_grid, making a repeat grid of the targets unless they
   * are all repeat grids already.
   * @param registry The registry to add to.
   * @param measurer The function measuring text, which sizes cells.
   */
  void add_repeat_grid_commands(CommandRegistry& registry,
    TextMeasurer measurer = estimate_text_bounds);
}

#endif
