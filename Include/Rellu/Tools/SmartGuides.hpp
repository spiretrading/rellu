#ifndef RELLU_TOOLS_SMART_GUIDES_HPP
#define RELLU_TOOLS_SMART_GUIDES_HPP
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include <QImage>
#include "Rellu/Geometry/Color.hpp"
#include "Rellu/Geometry/Point.hpp"
#include "Rellu/Geometry/Rect.hpp"
#include "Rellu/Geometry/Size.hpp"
#include "Rellu/Tools/SnapService.hpp"
#include "Rellu/Tools/ToolContext.hpp"

namespace Rellu {

  /** A line drawn by smart guides, in document space. */
  struct GuideLine {

    /** The start of the line. */
    Point m_start = Point(0, 0);

    /** The end of the line. */
    Point m_end = Point(0, 0);

    bool operator ==(const GuideLine&) const = default;
  };

  /** Lists the sides of a distance its label is drawn on. */
  enum class LabelSide : unsigned char {

    /** Above a horizontal distance, left of a vertical one. */
    LEADING,

    /** Below a horizontal distance, right of a vertical one. */
    TRAILING
  };

  /**
   * A distance drawn by smart guides, a line labelled with its length, in
   * document space.
   */
  struct GuideDistance {

    /** The start of the line. */
    Point m_start = Point(0, 0);

    /** The end of the line. */
    Point m_end = Point(0, 0);

    /** The side the label is drawn on. */
    LabelSide m_side = LabelSide::LEADING;

    /**
     * Whether the distance is measured vertically, which places the label
     * of a zero distance.
     */
    bool m_is_vertical = false;

    /** Returns the length labelled. */
    double get_length() const;

    bool operator ==(const GuideDistance&) const = default;
  };

  /**
   * A space between two nodes drawn by smart guides to show spacing equal
   * to the space the snapped nodes keep, in document space.
   */
  struct GuideSpacing {

    /**
     * The space, spanning the gap along the spacing's direction and both
     * nodes across it.
     */
    Rect m_bounds = Rect(0, 0, 0, 0);

    /** Whether the gap runs horizontally, from a left node to a right one. */
    bool m_is_horizontal = true;

    /** The spacing labelled. */
    double m_length = 0;

    bool operator ==(const GuideSpacing&) const = default;
  };

  /**
   * Snaps as Adobe XD's smart guides do. Within a distance on screen, the
   * edges and centers of what is moved, resized or drawn snap first to its
   * artboard, then within a larger distance to the artboard's guides and
   * then to its visible layout or square grid, then to spacing equal to
   * that between its neighbours, then to the other nodes of its container
   * that are on screen, a later stage taking only exact alignments along a
   * direction an earlier stage snapped. Cyan lines show the nodes lined up
   * with, each with a magenta distance to the nearest of them on either
   * side, translucent magenta spaces show the equal spacing, all labelled
   * with plain numbers, and the measurements taken while Alt is held are
   * magenta distances with dashed magenta lines projecting a measurement to
   * an object it does not face. A label lies centred above a horizontal
   * distance or left of a vertical one, except that a horizontal
   * measurement starting at a bottom corner is labelled below it and a
   * vertical one starting at a right corner to its right, kept within the
   * view. A move's displacement is rounded to whole units, along every
   * direction when what moves starts on whole units and otherwise along
   * the directions nothing snapped. Holding Ctrl suspends snapping.
   */
  class SmartGuides : public SnapService {
    public:

      /**
       * The distance in logical units that an edge or center must be
       * within, exclusively, to snap to a node or spacing.
       */
      static constexpr auto THRESHOLD = 4.0;

      /**
       * The distance in logical units that an edge must be within,
       * inclusively, to snap to a guide or grid.
       */
      static constexpr auto GUIDE_THRESHOLD = 8.0;

      /**
       * The zoom at or below which moving an artboard snaps no centers to
       * nodes.
       */
      static constexpr auto CENTER_ZOOM = 0.05;

      /** The color of the lines along what lined up. */
      static constexpr auto ALIGNMENT_COLOR = make_color(32, 224, 255);

      /** The color of the lines showing distances. */
      static constexpr auto DISTANCE_COLOR = make_color(255, 74, 225);

      /** The color filling the spaces showing equal spacing. */
      static constexpr auto SPACING_COLOR = make_color(255, 74, 225, 0.4);

      /** The color of the text labelling distances. */
      static constexpr auto LABEL_COLOR = make_color(255, 73, 225);

      /** The width in logical units of a line. */
      static constexpr auto LINE_WIDTH = 1.0;

      /**
       * The distance in logical units from a distance to the baseline of
       * the label above it, or to the end of the label left of it.
       */
      static constexpr auto LABEL_OFFSET = 6.0;

      /** The height in logical units of a label's text above its baseline. */
      static constexpr auto FONT_ASCENT = 6.0;

      /** The size in logical units of the font of a label. */
      static constexpr auto FONT_SIZE = 10.0;

      /** The height in logical units of a label. */
      static constexpr auto LABEL_HEIGHT = 15.0;

      /** The space in logical units on either side of a label's text. */
      static constexpr auto LABEL_PADDING = 4.0;

      /**
       * Constructs SmartGuides.
       * @param context The context snapped in, which must outlive these
       *        SmartGuides.
       */
      explicit SmartGuides(const ToolContext& context);

      /**
       * Returns the lines showing what the most recent adjustment lined
       * up.
       */
      const std::vector<GuideLine>& get_lines() const;

      /**
       * Returns the distances along the lines get_lines returns, from what
       * was adjusted to the nearest node it lined up with on either side.
       */
      const std::vector<GuideDistance>& get_distances() const;

      /** Returns the spaces showing the equal spacing snapped to. */
      const std::vector<GuideSpacing>& get_spacings() const;

      /** Returns the lines extending the edges measured to. */
      const std::vector<GuideLine>& get_measured_lines() const;

      /**
       * Returns the lines along the edges the measured selection shares
       * with what it is measured to.
       */
      const std::vector<GuideLine>& get_measured_edges() const;

      /** Returns the distances measured. */
      const std::vector<GuideDistance>& get_measured_distances() const;

      /** Returns the bounds outlined while measuring. */
      const std::vector<Rect>& get_measured_outlines() const;

      void begin(const NodeId& container,
        const std::vector<NodeId>& nodes) override;
      void begin_within(const NodeId& node) override;
      void include(const std::vector<NodeId>& nodes) override;
      Point snap_move(const Rect& bounds, Point delta,
        Qt::KeyboardModifiers modifiers) override;
      Point snap_point(Point point, SnapAxes axes,
        Qt::KeyboardModifiers modifiers) override;
      LineEnds snap_line(Point start, Point end, bool is_angle_kept,
        bool is_mirrored, Qt::KeyboardModifiers modifiers) override;
      Rect snap_box(const Rect& box, SnapSide horizontal, SnapSide vertical,
        const std::optional<Size>& aspect,
        Qt::KeyboardModifiers modifiers) override;
      void place(const Rect& bounds) override;
      void show_alignment(const Rect& bounds) override;
      bool is_grid_snapped() const override;
      void end() override;
      void measure(const std::optional<Rect>& selection, const Rect& target,
        const std::vector<Rect>& outlines = {}) override;
      void draw(const Matrix& view, CanvasOverlay& overlay) const override;

    private:
      enum class Side : unsigned char {
        START,
        CENTER,
        END
      };
      enum class Suppress : unsigned char {
        NONE,
        X,
        Y,
        ALL,
        CENTER
      };
      struct Entry {
        double m_value;
        std::size_t m_target;
        Side m_side;
      };
      struct Target {
        Rect m_bounds;
        bool m_is_artboard;
        bool m_is_object;
      };
      struct Alignment {
        std::size_t m_target;
        std::optional<Side> m_side;
        Side m_target_side;
        double m_value;
      };
      struct AxisSnap {
        bool m_is_snapped = false;
        double m_delta = 0;
        double m_target = 0;
        bool m_is_grid = false;
        std::vector<Alignment> m_alignments;
      };
      struct Snap {
        AxisSnap m_x;
        AxisSnap m_y;
      };
      struct Gap {
        Rect m_first;
        Rect m_second;
      };
      struct SpacingMatch {
        Rect m_neighbour;
        bool m_is_before;
        double m_value;
        double m_delta;
        std::vector<Gap> m_gaps;
      };
      struct LayoutColumns {
        Rect m_frame;
        double m_left;
        double m_width;
        double m_gutter;
        int m_count;
        double m_right;
        double m_top;
        double m_bottom;
      };
      struct RowIndex {
        double m_origin = 0;
        double m_bin_width = 1;
        std::vector<std::vector<std::size_t>> m_bins;
        std::vector<std::size_t> m_wide;
      };
      const ToolContext* m_context;
      bool m_is_active;
      bool m_is_within;
      bool m_is_collected;
      bool m_is_grid_snapped;
      bool m_has_artboard_nodes;
      std::uint64_t m_revision;
      double m_zoom;
      GridSettings m_grid_settings;
      GuideSettings m_guide_settings;
      NodeId m_container;
      std::vector<NodeId> m_nodes;
      std::vector<NodeId> m_included;
      std::vector<Target> m_targets;
      std::vector<std::size_t> m_objects;
      std::optional<std::size_t> m_artboard;
      std::vector<Entry> m_x_entries;
      std::vector<Entry> m_y_entries;
      std::vector<double> m_x_guides;
      std::vector<double> m_y_guides;
      std::optional<LayoutColumns> m_columns;
      std::optional<Rect> m_square_frame;
      Size m_square_size;
      bool m_is_grid_shown;
      mutable std::optional<Rect> m_viewport;
      mutable std::vector<char> m_on_screen;
      RowIndex m_row_index;
      RowIndex m_column_index;
      mutable std::vector<std::uint64_t> m_marks;
      mutable std::uint64_t m_mark;
      std::optional<Point> m_line_end;
      Snap m_snap;
      std::vector<SpacingMatch> m_x_spacing;
      std::vector<SpacingMatch> m_y_spacing;
      std::vector<GuideLine> m_lines;
      std::vector<GuideDistance> m_distances;
      std::vector<GuideSpacing> m_spacings;
      std::vector<GuideLine> m_measured_lines;
      std::vector<GuideLine> m_measured_edges;
      std::vector<GuideDistance> m_measured_distances;
      std::vector<Rect> m_measured_outlines;
      mutable double m_label_scale;
      mutable std::unordered_map<std::string, std::shared_ptr<const QImage>>
        m_labels;

      SmartGuides(const SmartGuides&) = delete;
      SmartGuides& operator =(const SmartGuides&) = delete;
      void prepare();
      void collect();
      void add_target(const Rect& bounds, bool is_artboard, bool is_object);
      void add_artboard(const NodeId& id);
      void clear_guides();
      void update_viewport() const;
      bool is_on_screen(std::size_t target) const;
      void index(bool is_x);
      std::vector<std::size_t> find_row(
        bool is_x, double start, double end) const;
      bool is_guide_snapping() const;
      bool is_grid_snapping() const;
      Snap snap_objects(const Rect& moving, bool is_point,
        const std::function<bool (std::size_t)>& filter, Suppress suppress,
        std::optional<double> initial_x,
        std::optional<double> initial_y) const;
      Snap snap_guides(const Rect& moving, bool is_point,
        Suppress suppress) const;
      Snap snap_grid(const Rect& moving, bool is_point,
        Suppress suppress) const;
      std::vector<SpacingMatch> snap_spacing(bool is_x, const Rect& moving,
        std::optional<double> initial) const;
      Snap snap_aligned(Point point, Suppress suppress,
        std::optional<double> initial) const;
      std::optional<Point> find_line_offset(
        Point point, Point anchor, bool is_angle_kept, Snap& snap) const;
      void show(const Rect& bounds, bool is_point);
      std::shared_ptr<const QImage> get_label(
        const std::string& text, double scale) const;
      void draw_line(const Matrix& view, const GuideLine& line, Color color,
        CanvasOverlay& overlay) const;
      void draw_distance(const Matrix& view, const GuideDistance& distance,
        double scale, bool is_clamped, CanvasOverlay& overlay) const;
      void draw_spacing(const Matrix& view, const GuideSpacing& spacing,
        double scale, CanvasOverlay& overlay) const;
  };

  /**
   * Draws the label Adobe XD shows beside a distance: the text in magenta
   * centered in an image SmartGuides::LABEL_HEIGHT high, with
   * SmartGuides::LABEL_PADDING on either side.
   * @param text The text.
   * @param scale The number of pixels per logical unit.
   */
  std::shared_ptr<const QImage> make_distance_label(
    const std::string& text, double scale);

  /**
   * Formats a distance as smart guides label it, rounded to one decimal
   * without a trailing zero, its thousands separated by commas.
   * @param distance The distance in document units.
   */
  std::string format_distance(double distance);
}

#endif
