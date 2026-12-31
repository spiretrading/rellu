#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <memory>
#include <numbers>
#include <tuple>
#include <utility>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDrag>
#include <QDropEvent>
#include <QEnterEvent>
#include <QFontMetrics>
#include <QGraphicsDropShadowEffect>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
#include <QPolygonF>
#include <QPushButton>
#include <QRadialGradient>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QToolButton>
#include <QToolTip>
#include <QWidgetAction>
#include "Rellu/Commands/AssetCommands.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CompositeCommand.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/Locks.hpp"
#include "Rellu/Commands/StyleCommands.hpp"
#include "Rellu/Commands/TextCommands.hpp"
#include "Rellu/Ui/AssetMoveDialog.hpp"
#include "Rellu/Ui/AssetsPanel.hpp"
#include "Rellu/Ui/DisplayColors.hpp"
#include "Rellu/Ui/TextPropertyEditors.hpp"
#include "Rellu/Ui/Translation.hpp"
#include "Rellu/Ui/XdMenus.hpp"
#include "Colors.hpp"
#include "FontChoices.hpp"
#include "Icons.hpp"

using namespace Rellu;

namespace {
  struct SwatchModes {
    bool m_is_fill = false;
    bool m_is_border = false;
  };

  bool is_line(const Node& node) {
    auto shape = node.get_shape();
    return shape && std::holds_alternative<LineShape>(shape->m_geometry);
  }

  SwatchModes get_swatch_modes(const Document& document,
      const std::vector<NodeId>& nodes, const ColorSwatch& swatch,
      bool is_editing_text) {
    auto modes = SwatchModes();
    if(nodes.empty()) {
      return modes;
    }
    if(!swatch.m_gradient.empty()) {
      modes.m_is_fill = std::any_of(nodes.begin(), nodes.end(),
        [&] (const auto& id) {
          auto& node = document.get(id);
          return !is_line(node) && !node.get_text();
        });
      return modes;
    }
    auto& first = document.get(nodes.front());
    modes.m_is_fill = !is_line(first);
    modes.m_is_border = !is_editing_text && !first.get_artboard();
    return modes;
  }

  constexpr auto THUMBNAIL_SIZE = 24;
  constexpr auto REPEAT_CLICK_INTERVAL = std::chrono::milliseconds(500);
  constexpr auto TOOLTIP_WIDTH = 190;
  constexpr auto GRID_PADDING = 4;
  constexpr auto GRID_LEFT = 12;
  constexpr auto GRID_RIGHT = 4;
  constexpr auto GRID_MINIMUM_BREAKPOINT = 290;
  constexpr auto GRID_BREAKPOINT = 110;
  constexpr auto GRID_WIDE_HEIGHT = 54;
  constexpr auto GRID_RADIUS = 4.0;
  constexpr auto GRID_NAME_HEIGHT = 16;
  constexpr auto GRID_TILE_PADDING = 6;
  constexpr auto GRID_TEXT_LEFT = 6;
  constexpr auto GRID_TEXT_BASELINE = 24;
  constexpr auto GRID_SUBSCRIPT_BASELINE = 30;
  constexpr auto MINIMUM_PREVIEW_SIZE = 11.0;
  constexpr auto MAXIMUM_PREVIEW_SIZE = 20.0;
  constexpr auto CHECKER_SIZE = 6;
  constexpr auto THUMBNAIL_RADIUS = 1.0;
  constexpr auto PANEL_BRIGHTNESS = 245.0;
  constexpr auto CONTRAST_THRESHOLD = 10.0;
  const auto THUMBNAIL_BORDER = QColor(0xDB, 0xDB, 0xDB);
  const auto COMPONENT_TILE = QColor(0xD3, 0xD3, 0xD3);
  constexpr auto THUMBNAIL_RATIO = 3.0;
  constexpr auto ROW_HEIGHT = 32;
  constexpr auto OVERLAY_BAR_WIDTH = 4;
  constexpr auto ILLUSTRATION_WIDTH = 87;
  constexpr auto ILLUSTRATION_HEIGHT = 71;
  constexpr auto ILLUSTRATION_STROKE = 3.0;
  constexpr auto ILLUSTRATION_BAR = 4.0;
  constexpr auto EMPTY_TOP = 32;
  constexpr auto EMPTY_MESSAGE_GAP = 15;
  constexpr auto EMPTY_LINE_HEIGHT = 115;
  constexpr auto EMPTY_LINK_GAP = 9;
  const auto ILLUSTRATION_COLOR = QColor(0x71, 0x71, 0x71);
  constexpr auto HEADER_LEFT = 4;
  constexpr auto HEADER_TOP = 8;
  constexpr auto HEADER_RIGHT = 6;
  constexpr auto HEADER_TITLE_GAP = 1;
  constexpr auto BACK_WIDTH = 20;
  constexpr auto SHARE_ICON_SIZE = 20;
  constexpr auto SEARCH_LEFT = 35;
  constexpr auto SEARCH_TOP = 2;
  constexpr auto SEARCH_RIGHT = 3;
  constexpr auto SEARCH_GAP = 6;
  constexpr auto SEARCH_HEIGHT = 30;
  constexpr auto SEARCH_TEXT_LEFT = 22;
  constexpr auto SEARCH_GLASS_LEFT = 1;
  constexpr auto SEARCH_GLASS_TOP = 6;
  constexpr auto CONTROL_ICON_SIZE = 18;
  constexpr auto ADD_HEIGHT = 21;
  constexpr auto CONTROLS_LEFT = 11;
  constexpr auto CONTROLS_TOP = 9;
  constexpr auto CONTROLS_RIGHT = 11;
  constexpr auto CONTROLS_BOTTOM = 3;
  constexpr auto CONTROLS_GAP = 13;
  constexpr auto VIEW_GAP = 3;
  constexpr auto ROW_LEFT = 12;
  constexpr auto ROW_RIGHT = 16;
  constexpr auto LABEL_GAP = 9;
  constexpr auto COLOR_LABEL_GAP = 11;
  constexpr auto SECTION_GAP = 12;
  constexpr auto SECTION_HEIGHT = 24;
  constexpr auto SECTION_LEFT = 7;
  constexpr auto SECTION_RIGHT = 11;
  constexpr auto GROUP_HEIGHT = 24;
  constexpr auto GROUP_LEFT = 9;
  constexpr auto GROUP_TEXT_GAP = 2;
  constexpr auto TOGGLE_SIZE = 14;
  constexpr auto CHEVRON_SPAN = 6.7;
  constexpr auto CHEVRON_WIDTH = 4.0 / 3;
  const auto CHEVRON_COLOR = QColor(0x66, 0x66, 0x66);
  const auto ICON = QColor(0x66, 0x66, 0x66);
  const auto DARK_ICON = QColor(0x50, 0x50, 0x50);
  constexpr auto MAXIMUM_CHECKED_CHANGES = 4096;
  constexpr auto MAXIMUM_DEPTH = 256;
  constexpr auto GROUP_INDENT = 16;
  constexpr auto MAXIMUM_SEARCH_LENGTH = 248;
  constexpr auto NO_RESULT_ICON_SIZE = 100;
  constexpr auto RECENT_SEARCH_DELAY = std::chrono::milliseconds(3000);
  constexpr auto STORED_RECENT_SEARCHES = 15;
  constexpr auto ACTION_DELAY = std::chrono::milliseconds(100);
  constexpr auto MISSING_FONT_DELAY = std::chrono::milliseconds(2000);
  constexpr auto REPLACER_WIDTH = 271;
  constexpr auto REPLACER_HEIGHT = 218;
  constexpr auto REPLACER_ARROW = 10;
  constexpr auto REPLACER_SHADOW = 10;
  constexpr auto REPLACER_GAP = 16;
  constexpr auto REPLACER_RADIUS = 4.0;
  constexpr auto REPLACER_PADDING = 23;
  constexpr auto REPLACER_TITLE_TOP = 23;
  constexpr auto REPLACER_TITLE_HEIGHT = 16;
  constexpr auto REPLACER_FAMILY_GAP = 22;
  constexpr auto REPLACER_STYLE_GAP = 18;
  constexpr auto REPLACER_FIELD_HEIGHT = 30;
  constexpr auto REPLACER_BUTTON_GAP = 24;
  constexpr auto REPLACER_BUTTON_WIDTH = 70;
  constexpr auto REPLACER_BUTTON_HEIGHT = 32;
  const auto REPLACER_BORDER = QColor(0xC2, 0xC2, 0xC2);
  const auto REPLACER_SHADOW_COLOR = QColor(0, 0, 0, 40);
  constexpr auto MISSING_HEADER_HEIGHT = 32;
  constexpr auto MISSING_TITLE_SIZE = 14;
  constexpr auto MISSING_TITLE_X = 28.7;
  constexpr auto MISSING_CAP_TOP = 13.3;
  constexpr auto MISSING_CHEVRON_X = 15.7;
  constexpr auto MISSING_CHEVRON_SPAN = 6.7;
  constexpr auto MISSING_CHEVRON_WIDTH = 4.0 / 3;
  constexpr auto MISSING_CHEVRON_OPEN_DROP = 0.4;
  const auto MISSING_CHEVRON_COLOR = QColor(0x66, 0x66, 0x66);
  constexpr auto MISSING_CHEVRON_SIZE = 14;
  constexpr auto MISSING_CHEVRON_DROP = 6.3;
  constexpr auto MISSING_ALERT_RIGHT = 19.0;
  constexpr auto MISSING_TOP = 4;
  constexpr auto MISSING_ALERT_DROP = -0.7;
  constexpr auto MISSING_ALERT_RADIUS = 7.0;
  constexpr auto MISSING_ROW_HEIGHT = 40;
  constexpr auto MISSING_ROW_LEFT = 12;
  constexpr auto MISSING_THUMBNAIL_LEFT = 24;
  constexpr auto MISSING_THUMBNAIL_RIGHT = 2;
  constexpr auto MISSING_THUMBNAIL_HEIGHT = 24;
  constexpr auto MISSING_THUMBNAIL_RADIUS = 1.0;
  constexpr auto MISSING_ICON_SPREAD = 3.6;
  constexpr auto MISSING_ICON_RADIUS_X = 5.4;
  constexpr auto MISSING_ICON_RADIUS_Y = 5.6;
  constexpr auto MISSING_ICON_STROKE = 1.8;
  constexpr auto MISSING_LABEL_LEFT = 17;
  constexpr auto MISSING_LABEL_SIZE = 10;
  constexpr auto MISSING_FOOTER = 8;
  constexpr auto MISSING_ROWS_SHARE = 0.3;
  const auto MISSING_ALERT = QColor(0xF2, 0x94, 0x23);
  const auto MISSING_TITLE_COLOR = QColor(0x50, 0x50, 0x50);
  const auto MISSING_THUMBNAIL = QColor(0xD3, 0xD3, 0xD3);
  const auto MISSING_ICON_COLOR = QColor(0x78, 0x78, 0x78);
  const auto MISSING_LABEL_COLOR = QColor(0x9E, 0x9E, 0x9E);
  const auto MISSING_ROW_HOVER = QColor(0xE8, 0xF0, 0xF5);
  const auto MISSING_ROW_SELECTED = QColor(0xDE, 0xEB, 0xF4);
  const auto MISSING_SCROLL_LINE = QColor(0xF0, 0xF0, 0xEF);
  constexpr auto SHOWN_RECENT_SEARCHES = 5;
  constexpr auto RECENT_SEARCH_OFFSET = 8;
  constexpr auto FILTER_DOT_RADIUS = 2.5;
  constexpr auto FILTER_POPUP_WIDTH = 180;
  constexpr auto FILTER_ROW_HEIGHT = 24;
  constexpr auto FILTER_CHECK_RIGHT = 44.0 / 3;
  constexpr auto FILTER_CHECK_WIDTH = 26.0 / 3;
  constexpr auto FILTER_CHECK_HEIGHT = 20.0 / 3;
  constexpr auto FILTER_RADIUS = 4.0;
  const auto FILTER_CHECK = QColor(0x15, 0x92, 0xE6);
  const auto FILTER_BORDER = QColor(0xCC, 0xCC, 0xCC);
  const auto FILTER_DOT = QColor(0x44, 0x91, 0xDA);
  constexpr auto RECENT_SHADOW_BLUR = 10;
  constexpr auto RECENT_SHADOW_OFFSET = 5;
  constexpr auto RECENT_ROW_HEIGHT = 22;
  const auto RECENT_DIM = QColor(0xF5, 0xF5, 0xF5, 0x80);
  const auto RECENT_SHADOW = QColor(0, 0, 0, 0x33);
  const auto PATH_SEPARATOR = QString(" / ");
  const auto PATH_ELLIPSIS = QString("...");
  const auto DETAIL_SEPARATOR = QString(", ");
  const auto EM_DASH = QString(QChar(0x2014));
  const auto SELECTED_ROW = QColor(0xDE, 0xEB, 0xF4);
  const auto FOCUS_RING = QColor(0x37, 0x8E, 0xF0);
  const auto GRID_BACKGROUND = QColor(0xD3, 0xD3, 0xD3);
  const auto GRID_SELECTED = QColor(0x44, 0x91, 0xDA);
  const auto GRID_HOVERED = QColor(0xB3, 0xB3, 0xB3);
  const auto CHECKER_DARK = QColor(0xC4, 0xC4, 0xC4);
  const auto CHECKER_LIGHT = QColor(0xF5, 0xF5, 0xF5);
  const auto HOVERED_ROW = QColor(0xE8, 0xF0, 0xF5);

  std::string get_section_id(AssetSection section) {
    if(section == AssetSection::COLORS) {
      return COLOR_SECTION;
    } else if(section == AssetSection::COMPONENTS) {
      return COMPONENT_SECTION;
    }
    return CHARACTER_STYLE_SECTION;
  }

  class GroupRow : public QWidget {
    public:
      std::function<void ()> m_double_click;
      std::function<QMenu* (QWidget*)> m_menu;

    protected:
      void mouseDoubleClickEvent(QMouseEvent* event) override {
        if(event->button() == Qt::LeftButton && m_double_click) {
          m_double_click();
        }
      }

      void contextMenuEvent(QContextMenuEvent* event) override {
        if(!m_menu) {
          return;
        }
        auto menu = m_menu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->popup(event->globalPos());
      }
  };

  QColor to_qcolor(const Color& color) {
    return QColor::fromRgbF(static_cast<float>(color.m_red),
      static_cast<float>(color.m_green), static_cast<float>(color.m_blue),
      static_cast<float>(color.m_alpha));
  }

  int to_byte(double component) {
    return std::clamp(static_cast<int>(std::lround(component * 255)), 0, 255);
  }

  QIcon make_inert_icon(Glyph glyph, const QColor& color, int size) {
    auto source = make_icon(glyph, color);
    auto icon = QIcon();
    auto pixmap = source.pixmap(QSize(size, size), THUMBNAIL_RATIO);
    icon.addPixmap(pixmap, QIcon::Normal);
    icon.addPixmap(pixmap, QIcon::Disabled);
    return icon;
  }

  QPixmap make_thumbnail(auto paint, bool is_bordered) {
    auto ratio = THUMBNAIL_RATIO;
    auto pixmap = QPixmap(static_cast<int>(THUMBNAIL_SIZE * ratio),
      static_cast<int>(THUMBNAIL_SIZE * ratio));
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    auto painter = QPainter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    auto bounds = QRectF(0, 0, THUMBNAIL_SIZE, THUMBNAIL_SIZE);
    auto clip = QPainterPath();
    clip.addRoundedRect(bounds, THUMBNAIL_RADIUS, THUMBNAIL_RADIUS);
    painter.setClipPath(clip);
    painter.setPen(Qt::NoPen);
    paint(painter, bounds);
    if(is_bordered) {
      painter.setClipping(false);
      painter.setPen(QPen(THUMBNAIL_BORDER, 1));
      painter.setBrush(Qt::NoBrush);
      painter.drawRoundedRect(bounds.adjusted(0.5, 0.5, -0.5, -0.5),
        THUMBNAIL_RADIUS, THUMBNAIL_RADIUS);
    }
    return pixmap;
  }

  bool is_low_contrast(const Color& color) {
    auto brightness = (to_byte(color.m_red) + to_byte(color.m_green) +
      to_byte(color.m_blue)) / 3.0;
    return std::abs(brightness - PANEL_BRIGHTNESS) <= CONTRAST_THRESHOLD;
  }

  void paint_swatch(
      QPainter& painter, const ColorSwatch& swatch, const QRectF& bounds) {
    painter.setPen(Qt::NoPen);
    if(swatch.m_gradient.empty()) {
      painter.setBrush(to_qcolor(swatch.m_color));
    } else if(swatch.m_gradient_kind == SwatchGradient::RADIAL) {
      auto gradient = QRadialGradient(bounds.center(), bounds.width() / 2);
      for(auto& stop : swatch.m_gradient) {
        gradient.setColorAt(std::clamp(stop.m_offset, 0.0, 1.0),
          to_qcolor(stop.m_color));
      }
      painter.setBrush(gradient);
    } else {
      auto gradient = QLinearGradient(bounds.topLeft(), bounds.topRight());
      for(auto& stop : swatch.m_gradient) {
        gradient.setColorAt(std::clamp(stop.m_offset, 0.0, 1.0),
          to_qcolor(stop.m_color));
      }
      painter.setBrush(gradient);
    }
    painter.drawRect(bounds);
  }

  QPixmap make_swatch_thumbnail(
      const ColorSwatch& swatch, const DisplayConversion* conversion) {
    return make_thumbnail([&] (QPainter& painter, const QRectF& bounds) {
      paint_for_display(painter, bounds, conversion, [&] (QPainter& painter) {
        paint_swatch(painter, swatch, bounds);
      });
    }, is_low_contrast(swatch.m_color));
  }

  QPixmap make_component_thumbnail() {
    return make_thumbnail([] (QPainter& painter, const QRectF& bounds) {
      painter.setBrush(COMPONENT_TILE);
      painter.drawRect(bounds);
    }, false);
  }

  QPixmap make_component_thumbnail(const QImage& image) {
    return make_thumbnail([&] (QPainter& painter, const QRectF& bounds) {
      painter.setBrush(COMPONENT_TILE);
      painter.drawRect(bounds);
      auto inner = bounds.adjusted(2, 2, -2, -2);
      auto size =
        QSizeF(image.size()).scaled(inner.size(), Qt::KeepAspectRatio);
      auto target = QRectF(inner.center().x() - size.width() / 2,
        inner.center().y() - size.height() / 2, size.width(), size.height());
      painter.setRenderHint(QPainter::SmoothPixmapTransform);
      painter.drawImage(target, image);
    }, false);
  }

  QRect get_rename_geometry(const QWidget& row, const QWidget& label) {
    if(row.property("grid_cell").toBool()) {
      return QRect(0, row.height() - GRID_NAME_HEIGHT, row.width(),
        GRID_NAME_HEIGHT);
    }
    return label.geometry();
  }

  std::pair<const char*, const char*> get_add_action(AssetSection section) {
    if(section == AssetSection::COLORS) {
      return std::pair("object.add_color", "Add color from selection (%1)");
    } else if(section == AssetSection::CHARACTER_STYLES) {
      return std::pair("object.add_character_style",
        "Add character style from selection (%1)");
    } else if(section == AssetSection::COMPONENTS) {
      return std::pair(
        "object.make_component", "Make Component from selection (%1)");
    }
    return std::pair(nullptr, nullptr);
  }

  QToolButton* make_tool_button(Glyph glyph, const QString& tip) {
    auto button = new QToolButton();
    button->setObjectName("panel_button");
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setIcon(get_icon(glyph));
    button->setIconSize(QSize(16, 16));
    button->setFixedSize(24, 24);
    button->setToolTip(translate("assets", tip));
    button->setAccessibleName(translate("assets", tip));
    return button;
  }

  QIcon make_chevron_icon(bool is_open) {
    auto ratio = THUMBNAIL_RATIO;
    auto pixmap = QPixmap(static_cast<int>(TOGGLE_SIZE * ratio),
      static_cast<int>(TOGGLE_SIZE * ratio));
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    auto painter = QPainter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    auto pen = QPen(CHEVRON_COLOR, CHEVRON_WIDTH);
    pen.setCapStyle(Qt::FlatCap);
    painter.setPen(pen);
    auto center = QPointF(TOGGLE_SIZE / 2.0, TOGGLE_SIZE / 2.0);
    auto across = CHEVRON_SPAN / 2;
    auto along = CHEVRON_SPAN / 4;
    if(is_open) {
      painter.drawPolyline(QList<QPointF>({center + QPointF(-across, -along),
        center + QPointF(0, along), center + QPointF(across, -along)}));
    } else {
      painter.drawPolyline(QList<QPointF>({center + QPointF(-along, -across),
        center + QPointF(along, 0), center + QPointF(-along, across)}));
    }
    painter.end();
    return QIcon(pixmap);
  }

  void fill_row(QWidget& row, const QPixmap& thumbnail,
      const QString& thumbnail_text, const QString& label) {
    row.setObjectName("asset_row");
    row.setFixedHeight(ROW_HEIGHT);
    auto layout = new QHBoxLayout(&row);
    layout->setContentsMargins(ROW_LEFT, 0, ROW_RIGHT, 0);
    layout->setSpacing(LABEL_GAP);
    auto image = new QLabel();
    image->setObjectName("asset_thumbnail");
    image->setFixedSize(THUMBNAIL_SIZE, THUMBNAIL_SIZE);
    if(thumbnail_text.isEmpty()) {
      image->setPixmap(thumbnail);
    } else {
      image->setObjectName("character_style_preview");
      image->setText(thumbnail_text);
      image->setAlignment(Qt::AlignCenter);
    }
    layout->addWidget(image);
    auto text = new QLabel(label);
    text->setObjectName("asset_label");
    layout->addWidget(text, 1);
  }

  void paint_row_state(QWidget& row) {
    auto color = QColor();
    if(row.property("highlighted").toBool()) {
      color = SELECTED_ROW;
    } else if(row.underMouse()) {
      color = HOVERED_ROW;
    }
    auto painter = QPainter(&row);
    auto bounds = QRect(ROW_LEFT, 0, row.width() - ROW_LEFT, row.height());
    if(color.isValid()) {
      painter.fillRect(bounds, color);
    }
    if(row.property("focused").toBool()) {
      painter.setPen(QPen(FOCUS_RING, 2));
      painter.drawRect(QRectF(bounds).adjusted(1, 1, -1, -1));
    }
  }

  void set_highlighted(QWidget& row, bool is_highlighted) {
    if(row.property("highlighted").toBool() != is_highlighted) {
      row.setProperty("highlighted", is_highlighted);
      row.update();
    }
  }

  bool show_tooltip(QWidget& widget, QEvent& event,
      const std::function<QString ()>& tooltip) {
    if(event.type() != QEvent::ToolTip || !tooltip) {
      return false;
    }
    auto text = tooltip();
    widget.setToolTip(text);
    QToolTip::showText(
      static_cast<QHelpEvent&>(event).globalPos(), text, &widget);
    return true;
  }

  enum class GridSize : unsigned char {
    SMALL,
    WIDE,
    LARGE
  };

  using CellPainter = std::function<void (QPainter&, const QRectF&)>;

  void paint_checker(QPainter& painter, const QRectF& bounds) {
    painter.fillRect(bounds, CHECKER_LIGHT);
    for(auto y = 0; y < bounds.height(); y += CHECKER_SIZE / 2) {
      for(auto x = (y / (CHECKER_SIZE / 2)) % 2 * (CHECKER_SIZE / 2);
          x < bounds.width(); x += CHECKER_SIZE) {
        painter.fillRect(QRectF(bounds.left() + x, bounds.top() + y,
          CHECKER_SIZE / 2, CHECKER_SIZE / 2).intersected(bounds),
          CHECKER_DARK);
      }
    }
  }

  void paint_grid_cell(QWidget& cell, const CellPainter& paint) {
    auto painter = QPainter(&cell);
    painter.setRenderHint(QPainter::Antialiasing);
    auto bounds = QRectF(cell.rect());
    auto clip = QPainterPath();
    clip.addRoundedRect(bounds, GRID_RADIUS, GRID_RADIUS);
    auto is_selected = cell.property("highlighted").toBool();
    auto is_hovered = cell.underMouse();
    painter.save();
    painter.setClipPath(clip);
    painter.fillRect(bounds, GRID_BACKGROUND);
    paint(painter, bounds);
    if(is_selected || is_hovered) {
      auto bar = QRectF(bounds.left(), bounds.bottom() - GRID_NAME_HEIGHT,
        bounds.width(), GRID_NAME_HEIGHT);
      painter.fillRect(bar, Qt::white);
      painter.setPen(Qt::black);
      auto text = bar.adjusted(4, 0, -4, 0);
      painter.drawText(text, Qt::AlignLeft | Qt::AlignVCenter,
        cell.fontMetrics().elidedText(cell.property("asset_name").toString(),
          Qt::ElideRight, static_cast<int>(text.width())));
    }
    painter.restore();
    if(is_selected || is_hovered) {
      painter.setPen(QPen(is_selected ? GRID_SELECTED : GRID_HOVERED, 1));
      painter.setBrush(Qt::NoBrush);
      painter.drawRoundedRect(bounds.adjusted(0.5, 0.5, -0.5, -0.5),
        GRID_RADIUS, GRID_RADIUS);
    }
    if(cell.property("focused").toBool()) {
      painter.setPen(QPen(FOCUS_RING, 2));
      painter.setBrush(Qt::NoBrush);
      painter.drawRoundedRect(bounds.adjusted(1, 1, -1, -1), GRID_RADIUS,
        GRID_RADIUS);
    }
  }

  class GridBlock : public QWidget {
    public:
      GridBlock(GridSize size, int indent)
          : m_size(size),
            m_indent(indent) {
        setObjectName("asset_grid");
        auto policy = QSizePolicy(QSizePolicy::Preferred,
          QSizePolicy::Preferred);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
      }

      void add(QWidget& cell) {
        cell.setParent(this);
        m_cells.push_back(&cell);
      }

      bool hasHeightForWidth() const override {
        return true;
      }

      int heightForWidth(int width) const override {
        auto layout = get_layout(width);
        return GRID_PADDING + layout.m_rows * (layout.m_height + GRID_PADDING);
      }

      QSize sizeHint() const override {
        return QSize(GRID_MINIMUM_BREAKPOINT,
          heightForWidth(GRID_MINIMUM_BREAKPOINT));
      }

    protected:
      void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        auto layout = get_layout(width());
        for(auto i = 0; i != static_cast<int>(m_cells.size()); ++i) {
          auto column = i % layout.m_columns;
          auto row = i / layout.m_columns;
          m_cells[i]->setGeometry(
            m_indent + GRID_LEFT + column * (layout.m_width + GRID_PADDING),
            GRID_PADDING + row * (layout.m_height + GRID_PADDING),
            layout.m_width, layout.m_height);
        }
      }

    private:
      struct Layout {
        int m_columns;
        int m_width;
        int m_height;
        int m_rows;
      };
      GridSize m_size;
      int m_indent;
      std::vector<QWidget*> m_cells;

      Layout get_layout(int width) const {
        auto available = width - m_indent - 2 * GRID_LEFT - GRID_RIGHT;
        auto steps = std::max(0, static_cast<int>(std::ceil(
          (width - GRID_MINIMUM_BREAKPOINT) / static_cast<double>(
            GRID_BREAKPOINT))));
        auto layout = Layout();
        if(m_size == GridSize::SMALL) {
          layout.m_columns = 4 + 2 * steps;
        } else if(m_size == GridSize::WIDE) {
          layout.m_columns = 1 + steps / 2;
        } else {
          layout.m_columns = 2 + steps;
        }
        layout.m_width = std::max(1,
          (available + GRID_PADDING) / layout.m_columns - GRID_PADDING);
        if(m_size == GridSize::SMALL) {
          layout.m_height = layout.m_width;
        } else if(m_size == GridSize::WIDE) {
          layout.m_height = GRID_WIDE_HEIGHT;
        } else {
          layout.m_height = static_cast<int>(std::floor(0.8 * layout.m_width));
        }
        auto count = static_cast<int>(m_cells.size());
        layout.m_rows = (count + layout.m_columns - 1) / layout.m_columns;
        return layout;
      }
  };

  class SectionHeader : public QWidget {
    public:
      explicit SectionHeader(int gap)
          : m_gap(gap) {
        setAttribute(Qt::WA_Hover);
        setFixedHeight(m_gap + SECTION_HEIGHT);
      }

    protected:
      void paintEvent(QPaintEvent*) override {
        if(underMouse()) {
          auto painter = QPainter(this);
          painter.fillRect(rect().adjusted(0, m_gap, 0, 0), HOVERED_ROW);
        }
      }

    private:
      int m_gap;
  };

  class AssetRow : public QWidget {
    public:
      std::function<void (Qt::KeyboardModifiers)> m_click;
      std::function<void ()> m_double_click;
      std::function<QMenu* (QWidget*)> m_menu;
      std::function<QString ()> m_tooltip;
      std::function<void ()> m_drag;
      CellPainter m_cell;

      AssetRow() {
        setAttribute(Qt::WA_Hover);
      }

    protected:
      bool event(QEvent* event) override {
        return show_tooltip(*this, *event, m_tooltip) ||
          QWidget::event(event);
      }

      void paintEvent(QPaintEvent*) override {
        if(m_cell) {
          paint_grid_cell(*this, m_cell);
        } else {
          paint_row_state(*this);
        }
      }

      void mousePressEvent(QMouseEvent* event) override {
        if(event->button() == Qt::LeftButton) {
          m_press = event->position().toPoint();
          m_is_pressed = true;
          if(m_click) {
            m_click(event->modifiers());
          }
        }
        QWidget::mousePressEvent(event);
      }

      void mouseReleaseEvent(QMouseEvent* event) override {
        m_is_pressed = false;
        QWidget::mouseReleaseEvent(event);
      }

      void mouseMoveEvent(QMouseEvent* event) override {
        if(m_is_pressed && m_drag &&
            (event->position().toPoint() - m_press).manhattanLength() >=
              QApplication::startDragDistance()) {
          m_is_pressed = false;
          m_drag();
          return;
        }
        QWidget::mouseMoveEvent(event);
      }

      void mouseDoubleClickEvent(QMouseEvent* event) override {
        if(event->button() == Qt::LeftButton && m_double_click) {
          m_double_click();
        }
      }

      void contextMenuEvent(QContextMenuEvent* event) override {
        if(!m_menu) {
          return;
        }
        auto menu = m_menu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->popup(event->globalPos());
      }

    private:
      QPoint m_press;
      bool m_is_pressed = false;
  };

  std::optional<double> parse_number(const QString& text) {
    auto is_valid = false;
    auto number = text.trimmed().toDouble(&is_valid);
    if(!is_valid || !std::isfinite(number)) {
      return std::nullopt;
    }
    return number;
  }

  QString format_number(double value) {
    return QString::number(std::round(value * 100) / 100);
  }

  QString to_hex(const Color& color) {
    return QString("#%1%2%3").arg(to_byte(color.m_red), 2, 16, QChar('0')).
      arg(to_byte(color.m_green), 2, 16, QChar('0')).
      arg(to_byte(color.m_blue), 2, 16, QChar('0')).toUpper();
  }

  class EmptyIllustration : public QWidget {
    public:
      EmptyIllustration() {
        setFixedSize(ILLUSTRATION_WIDTH, ILLUSTRATION_HEIGHT);
      }

    protected:
      void paintEvent(QPaintEvent*) override {
        auto painter = QPainter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto pen = QPen(ILLUSTRATION_COLOR, ILLUSTRATION_STROKE);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.scale(1 / 1.5, 1 / 1.5);
        auto lines = QPainterPath();
        lines.moveTo(22.5, 5);
        lines.lineTo(22.5, 15);
        lines.moveTo(6, 20.5);
        lines.lineTo(16, 20.5);
        lines.moveTo(22.5, 44);
        lines.lineTo(22.5, 20.5);
        lines.lineTo(61, 20.5);
        lines.moveTo(98, 20.5);
        lines.lineTo(110, 20.5);
        lines.lineTo(110, 52.5);
        lines.moveTo(22.5, 54);
        lines.lineTo(22.5, 74);
        lines.moveTo(17.5, 74);
        lines.lineTo(27.5, 74);
        lines.moveTo(22.5, 80);
        lines.lineTo(22.5, 86);
        lines.lineTo(90, 86);
        lines.moveTo(97, 76);
        lines.lineTo(77, 76);
        lines.arcTo(QRectF(69, 60, 16, 16), 270, -180);
        lines.lineTo(117, 60);
        lines.arcTo(QRectF(109, 60, 16, 16), 90, -135);
        painter.drawPath(lines);
        painter.drawEllipse(QPointF(79.5, 20.5), 13, 13);
        auto cursor = QPainterPath();
        cursor.moveTo(105, 64);
        cursor.lineTo(129, 93);
        cursor.lineTo(116, 91);
        cursor.lineTo(107, 101);
        cursor.closeSubpath();
        painter.drawPath(cursor);
        auto bar = pen;
        bar.setWidthF(ILLUSTRATION_BAR);
        bar.setCapStyle(Qt::FlatCap);
        painter.setPen(bar);
        painter.drawLine(QPointF(10, 52), QPointF(35, 52));
      }
  };

  class HoverScrollArea : public QScrollArea {
    public:
      HoverScrollArea()
          : m_bar(new QScrollBar(Qt::Vertical, this)) {
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_bar->setObjectName("assets_overlay_bar");
        m_bar->hide();
        auto source = verticalScrollBar();
        m_bar->setRange(source->minimum(), source->maximum());
        QObject::connect(source, &QScrollBar::rangeChanged, m_bar,
          [this] (int minimum, int maximum) {
            m_bar->setRange(minimum, maximum);
            m_bar->setPageStep(viewport()->height());
            update_bar();
          });
        QObject::connect(
          source, &QScrollBar::valueChanged, m_bar, &QScrollBar::setValue);
        QObject::connect(
          m_bar, &QScrollBar::valueChanged, source, &QScrollBar::setValue);
      }

    protected:
      void enterEvent(QEnterEvent* event) override {
        QScrollArea::enterEvent(event);
        update_bar();
      }

      void leaveEvent(QEvent* event) override {
        QScrollArea::leaveEvent(event);
        update_bar();
      }

      void resizeEvent(QResizeEvent* event) override {
        QScrollArea::resizeEvent(event);
        m_bar->setGeometry(
          width() - OVERLAY_BAR_WIDTH, 0, OVERLAY_BAR_WIDTH, height());
        m_bar->setPageStep(viewport()->height());
      }

    private:
      QScrollBar* m_bar;

      void update_bar() {
        m_bar->setVisible(
          underMouse() && m_bar->maximum() > m_bar->minimum());
        m_bar->raise();
      }
  };

  class SearchField : public QLineEdit {
    public:
      std::function<void ()> m_escape;
      std::function<void ()> m_click;

      SearchField() {
        setTextMargins(SEARCH_TEXT_LEFT, 0, 0, 0);
      }

    protected:
      void paintEvent(QPaintEvent* event) override {
        QLineEdit::paintEvent(event);
        auto painter = QPainter(this);
        get_icon(Glyph::SEARCH).paint(&painter,
          QRect(SEARCH_GLASS_LEFT, SEARCH_GLASS_TOP, 16, 16));
      }

      void mousePressEvent(QMouseEvent* event) override {
        QLineEdit::mousePressEvent(event);
        if(event->button() == Qt::LeftButton && m_click) {
          m_click();
        }
      }

      void keyPressEvent(QKeyEvent* event) override {
        if(event->key() == Qt::Key_Escape && m_escape) {
          m_escape();
          event->accept();
          return;
        }
        QLineEdit::keyPressEvent(event);
      }
  };

  class FilterButton : public QToolButton {
    public:
      bool m_is_active = false;

    protected:
      void paintEvent(QPaintEvent* event) override {
        QToolButton::paintEvent(event);
        if(!m_is_active) {
          return;
        }
        auto painter = QPainter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(FILTER_DOT);
        auto icon = QRectF(QPointF(0, 0), QSizeF(iconSize()));
        icon.moveCenter(QRectF(rect()).center());
        painter.drawEllipse(QPointF(icon.right() - FILTER_DOT_RADIUS,
          icon.top() + FILTER_DOT_RADIUS), FILTER_DOT_RADIUS,
          FILTER_DOT_RADIUS);
      }
  };

  class FilterPopup : public QFrame {
    public:
      explicit FilterPopup(QWidget* parent)
          : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint) {
        setAttribute(Qt::WA_TranslucentBackground);
      }

    protected:
      void paintEvent(QPaintEvent*) override {
        auto painter = QPainter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(FILTER_BORDER, 1));
        painter.setBrush(Qt::white);
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
          FILTER_RADIUS, FILTER_RADIUS);
      }
  };

  class FilterOption : public QPushButton {
    protected:
      void paintEvent(QPaintEvent* event) override {
        QPushButton::paintEvent(event);
        if(!isChecked()) {
          return;
        }
        auto painter = QPainter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto pen = QPen(FILTER_CHECK, 4.0 / 3);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        painter.setPen(pen);
        auto right = width() - FILTER_CHECK_RIGHT;
        auto center = height() / 2.0;
        painter.drawPolyline(QList<QPointF>({
          QPointF(right - FILTER_CHECK_WIDTH, center),
          QPointF(right - FILTER_CHECK_WIDTH * 0.62,
            center + FILTER_CHECK_HEIGHT / 2),
          QPointF(right, center - FILTER_CHECK_HEIGHT / 2)}));
      }
  };

  class RecentOverlay : public QWidget {
    public:
      std::function<void ()> m_dismiss;

    protected:
      void paintEvent(QPaintEvent*) override {
        auto painter = QPainter(this);
        painter.fillRect(rect(), RECENT_DIM);
      }

      void mousePressEvent(QMouseEvent* event) override {
        if(m_dismiss) {
          m_dismiss();
        }
        event->accept();
      }
  };

  std::string get_asset_name(const Resources& resources, const NodeId& asset) {
    for(auto& swatch : resources.m_swatches) {
      if(swatch.m_id == asset) {
        return swatch.m_name;
      }
    }
    for(auto& style : resources.m_character_styles) {
      if(style.m_id == asset) {
        return style.m_name;
      }
    }
    for(auto& component : resources.m_components) {
      if(component.second.m_master == asset) {
        return component.second.m_name;
      }
    }
    return std::string();
  }

  int count_canvas_instances(
      const Document& document, const ComponentId& component) {
    auto count = 0;
    for(auto& id : find_instances(document, component)) {
      auto node = document.find(id);
      auto is_shown = true;
      while(node && is_shown) {
        is_shown = node->m_header.m_is_visible;
        if(node->m_parent.is_nil()) {
          break;
        }
        node = document.find(node->m_parent);
      }
      if(node && is_shown && document.is_on_canvas(node->get_id())) {
        ++count;
      }
    }
    return count;
  }

  QString format_hundredths(double value) {
    return QString::number(std::round(value * 100) / 100);
  }

  QStringList get_style_properties(const CharacterStyle& style) {
    auto properties = QStringList();
    auto& font = style.m_style.m_font;
    if(!font.m_family.empty()) {
      auto description = QString::fromStdString(font.m_family);
      auto font_style = QString::fromStdString(font.m_style);
      auto normalized = font_style.toLower();
      if(!normalized.isEmpty() && !normalized.contains("normal") &&
          !normalized.contains("regular")) {
        description += ' ' + font_style;
      }
      description += QString(" %1 ").arg(EM_DASH) +
        translate("assets", "%1pt").arg(format_hundredths(font.m_size));
      properties.push_back(description);
    }
    if(style.m_style.m_is_underlined) {
      properties.push_back(translate("assets", "Underline"));
    }
    if(style.m_style.m_is_struck_through) {
      properties.push_back(translate("assets", "Strikethrough"));
    }
    if(style.m_line_height && *style.m_line_height != 0) {
      properties.push_back(translate("assets", "Line spacing: %1").arg(
        translate("assets", "%1pt").arg(
          format_hundredths(*style.m_line_height))));
    }
    if(style.m_paragraph_spacing != 0) {
      properties.push_back(translate("assets", "Paragraph spacing: %1").arg(
        translate("assets", "%1pt").arg(
          format_hundredths(style.m_paragraph_spacing))));
    }
    properties.push_back(translate("assets", "Character spacing: %1").arg(
      QString::number(style.m_style.m_letter_spacing)));
    return properties;
  }

  class DetailLabel : public QLabel {
    public:
      DetailLabel(QString basic, QStringList groups)
          : m_basic(std::move(basic)),
            m_groups(std::move(groups)) {
        setText(make_text(QWIDGETSIZE_MAX));
      }

    protected:
      void resizeEvent(QResizeEvent* event) override {
        QLabel::resizeEvent(event);
        auto text = make_text(contentsRect().width());
        if(text != this->text()) {
          setText(text);
        }
      }

    private:
      QString m_basic;
      QStringList m_groups;

      QString make_text(int width) const {
        if(m_groups.isEmpty()) {
          return m_basic;
        }
        auto groups = m_groups;
        if(!m_basic.isEmpty()) {
          groups.front() = DETAIL_SEPARATOR + groups.front();
        }
        auto path = shorten_group_path(groups, fontMetrics(),
          width - fontMetrics().horizontalAdvance(m_basic));
        if(!m_basic.isEmpty() && !path.startsWith(DETAIL_SEPARATOR)) {
          path = DETAIL_SEPARATOR + path;
        }
        return m_basic + path;
      }
  };

  void add_detail_line(
      QWidget& row, const QString& basic, const QStringList& groups) {
    auto label = row.findChild<QLabel*>("asset_label");
    auto layout = static_cast<QHBoxLayout*>(row.layout());
    if(!label || !layout) {
      return;
    }
    auto index = layout->indexOf(label);
    layout->removeWidget(label);
    auto column = new QWidget();
    auto column_layout = new QVBoxLayout(column);
    column_layout->setContentsMargins(0, 0, 0, 0);
    column_layout->setSpacing(2);
    column_layout->addStretch(1);
    column_layout->addWidget(label);
    auto info = new DetailLabel(basic, groups);
    info->setObjectName("asset_detail");
    info->setTextFormat(Qt::PlainText);
    info->setMinimumWidth(0);
    info->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    column_layout->addWidget(info);
    column_layout->addStretch(1);
    layout->insertWidget(index, column, 1);
  }

  QString strip_leading_spaces(const QString& text) {
    auto start = qsizetype(0);
    while(start != text.size() && text[start].isSpace()) {
      ++start;
    }
    return text.mid(start);
  }

  bool is_search_empty(const QString& text) {
    return text.trimmed().isEmpty() || text == "\"\"";
  }

  QStringList get_keywords(const QString& text) {
    auto search = text.trimmed().toLower();
    if(search.isEmpty()) {
      return QStringList();
    } else if(search.size() > 2 && search.startsWith('"') &&
        search.endsWith('"')) {
      return QStringList({search.mid(1, search.size() - 2)});
    } else if(search.contains(' ') || search.contains('/')) {
      return search.split(QRegularExpression("[ /]+"));
    }
    return QStringList({search});
  }

  bool is_match(const QStringList& keywords, const QStringList& fields) {
    return !keywords.isEmpty() && std::all_of(keywords.begin(),
      keywords.end(), [&] (const auto& keyword) {
        return std::any_of(fields.begin(), fields.end(),
          [&] (const auto& field) {
            return field.contains(keyword);
          });
      });
  }

  QString get_gradient_name(const ColorSwatch& swatch) {
    auto& stops = swatch.m_gradient;
    auto name = to_hex(stops.front().m_color);
    if(stops.size() > 2) {
      name += " ... ";
    } else if(stops.size() == 2) {
      name += " - ";
    }
    if(stops.size() > 1) {
      name += to_hex(stops.back().m_color);
    }
    return name;
  }

  QStringList get_search_fields(const Resources& resources,
      AssetSection section, const NodeId& asset) {
    auto fields = QStringList();
    if(section == AssetSection::COLORS) {
      for(auto& swatch : resources.m_swatches) {
        if(swatch.m_id != asset) {
          continue;
        }
        if(!swatch.m_name.empty()) {
          fields.push_back(QString::fromStdString(swatch.m_name));
        } else if(!swatch.m_gradient.empty()) {
          fields.push_back(get_gradient_name(swatch));
        } else {
          fields.push_back(to_hex(swatch.m_color));
        }
        if(swatch.m_gradient.empty()) {
          fields.push_back(to_hex(swatch.m_color));
        }
        for(auto& stop : swatch.m_gradient) {
          fields.push_back(to_hex(stop.m_color));
        }
      }
    } else if(section == AssetSection::CHARACTER_STYLES) {
      for(auto& style : resources.m_character_styles) {
        if(style.m_id != asset) {
          continue;
        }
        if(!style.m_name.empty()) {
          fields.push_back(QString::fromStdString(style.m_name));
        } else {
          auto& font = style.m_style.m_font;
          fields.push_back(QString("%1 %2 %3pt").arg(
            QString::fromStdString(font.m_family), EM_DASH,
            QString::number(std::round(font.m_size * 100) / 100)));
        }
      }
    } else if(section == AssetSection::COMPONENTS) {
      for(auto& component : resources.m_components) {
        if(component.second.m_master == asset) {
          fields.push_back(QString::fromStdString(component.second.m_name));
        }
      }
    }
    for(auto& field : fields) {
      field = field.toLower();
    }
    return fields;
  }

  void find_matches(const Resources& resources, AssetSection section,
      const std::string& group, const QStringList& groups,
      const QStringList& keywords, std::unordered_set<NodeId>& found) {
    for(auto& entry : list_assets(resources, group)) {
      if(!entry.m_group.empty()) {
        auto subgroup = std::find_if(resources.m_asset_groups.begin(),
          resources.m_asset_groups.end(), [&] (const auto& candidate) {
            return candidate.m_id == entry.m_group;
          });
        if(subgroup == resources.m_asset_groups.end()) {
          continue;
        }
        auto names = groups;
        names.push_back(QString::fromStdString(subgroup->m_name).toLower());
        find_matches(
          resources, section, entry.m_group, names, keywords, found);
        continue;
      }
      auto fields = groups;
      fields.append(get_search_fields(resources, section, entry.m_asset));
      if(is_match(keywords, fields)) {
        found.insert(entry.m_asset);
      }
    }
  }

  class ComponentRow : public QWidget {
    public:
      std::function<void (Qt::KeyboardModifiers)> m_click;
      std::function<void ()> m_double_click;
      std::function<QMenu* (QWidget*)> m_menu;
      std::function<QString ()> m_tooltip;
      std::function<QByteArray ()> m_assets;
      CellPainter m_cell;

      ComponentRow(AssetsPanel& panel, const ComponentId& component)
          : m_panel(&panel),
            m_component(component) {
        setAttribute(Qt::WA_Hover);
      }

    protected:
      bool event(QEvent* event) override {
        return show_tooltip(*this, *event, m_tooltip) ||
          QWidget::event(event);
      }

      void paintEvent(QPaintEvent*) override {
        if(m_cell) {
          paint_grid_cell(*this, m_cell);
        } else {
          paint_row_state(*this);
        }
      }

      void mousePressEvent(QMouseEvent* event) override {
        if(event->button() == Qt::LeftButton) {
          m_press = event->position().toPoint();
          m_is_pressed = true;
          if(m_click) {
            m_click(event->modifiers());
          }
        }
        QWidget::mousePressEvent(event);
      }

      void mouseReleaseEvent(QMouseEvent* event) override {
        m_is_pressed = false;
        QWidget::mouseReleaseEvent(event);
      }

      void mouseDoubleClickEvent(QMouseEvent* event) override {
        if(event->button() == Qt::LeftButton && m_double_click) {
          m_double_click();
        }
      }

      void mouseMoveEvent(QMouseEvent* event) override {
        if(!m_is_pressed || !m_panel->get_editor() ||
            (event->position().toPoint() - m_press).manhattanLength() <
              QApplication::startDragDistance()) {
          QWidget::mouseMoveEvent(event);
          return;
        }
        m_is_pressed = false;
        auto drag = new QDrag(this);
        auto data = make_component_mime_data(m_component);
        if(m_assets) {
          data->setData(ASSETS_MIME_TYPE, m_assets());
        }
        drag->setMimeData(data);
        auto pixmap = m_panel->make_drag_pixmap(m_component);
        if(!pixmap.isNull()) {
          drag->setPixmap(pixmap);
          drag->setHotSpot(m_press);
        }
        for(auto action : {Qt::CopyAction, SWAP_DROP_ACTION}) {
          drag->setDragCursor(make_drag_cursor(action), action);
        }
        drag->exec(Qt::CopyAction | SWAP_DROP_ACTION | Qt::MoveAction,
          Qt::CopyAction);
      }

      void contextMenuEvent(QContextMenuEvent* event) override {
        auto menu = m_menu ? m_menu(this) :
          m_panel->make_component_menu(m_component, this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->popup(event->globalPos());
      }

    private:
      AssetsPanel* m_panel;
      ComponentId m_component;
      QPoint m_press;
      bool m_is_pressed = false;
  };

  bool is_text_changed(const ChangeSet& changes) {
    return !changes.m_inserted.empty() || !changes.m_removed.empty() ||
      std::any_of(changes.m_modified.begin(), changes.m_modified.end(),
        [] (const auto& change) {
          return is_set(
            change.m_mask, ChangeMask::TEXT | ChangeMask::REFERENCE);
        });
  }

  bool is_font(const Font& font, const MissingFont& missing) {
    return font.m_family == missing.m_family &&
      font.m_style == missing.m_style;
  }

  bool uses_font(const Text& text, const MissingFont& font) {
    auto runs = get_runs(text);
    return std::any_of(runs.begin(), runs.end(), [&] (const auto& run) {
      return is_font(run.m_style.m_font, font);
    });
  }

  void collect_font_users(const Document& document, const NodeId& id,
      const MissingFont& font, std::vector<NodeId>& users) {
    auto node = document.find(id);
    if(!node || !node->m_header.m_is_visible) {
      return;
    }
    if(auto text = node->get_text(); text && uses_font(*text, font)) {
      users.push_back(id);
    }
    for(auto& child : node->m_children) {
      collect_font_users(document, child, font, users);
    }
  }

  void collect_texts(const Document& document, const MissingFont& font,
      std::vector<NodeId>& texts) {
    auto pending = std::vector<NodeId>(
      document.get_canvas().rbegin(), document.get_canvas().rend());
    while(!pending.empty()) {
      auto id = pending.back();
      pending.pop_back();
      auto node = document.find(id);
      if(!node) {
        continue;
      }
      if(auto text = node->get_text(); text && uses_font(*text, font)) {
        texts.push_back(id);
      }
      pending.insert(
        pending.end(), node->m_children.rbegin(), node->m_children.rend());
    }
  }

  class ReplaceFontCommand : public Command {
    public:
      ReplaceFontCommand(MissingFont font, std::string family,
          std::string style) noexcept
        : m_font(std::move(font)),
          m_family(std::move(family)),
          m_style(std::move(style)) {}

      std::string get_label() const override {
        return "Replace Font";
      }

      void apply(const Document& document, Transaction& transaction) override {
        if(m_family == m_font.m_family && m_style == m_font.m_style) {
          return;
        }
        auto texts = std::vector<NodeId>();
        collect_texts(document, m_font, texts);
        for(auto& id : texts) {
          auto& text = *document.get(id).get_text();
          auto payload = edit_text_style(text,
            TextRange(0, text.m_content->size()),
            [&] (const TextStyle& style) {
              auto edit = TextStyleEdit();
              if(is_font(style.m_font, m_font)) {
                edit.m_family = m_family;
                edit.m_style = m_style;
              }
              return edit;
            });
          if(!(payload == text)) {
            transaction.replace_payload(id, std::move(payload));
          }
        }
        for(auto& style : document.get_resources().m_character_styles) {
          if(is_font(style.m_style.m_font, m_font)) {
            auto replacement = style;
            auto& font = replacement.m_style.m_font;
            font.m_family = m_family;
            font.m_style = m_style;
            font.m_postscript_name.clear();
            transaction.replace_character_style(std::move(replacement));
          }
        }
      }

      bool is_selection_edit() const override {
        return false;
      }

    private:
      MissingFont m_font;
      std::string m_family;
      std::string m_style;
  };

  void paint_missing_font_icon(QPainter& painter, QPointF center) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(MISSING_ICON_COLOR, MISSING_ICON_STROKE));
    painter.setBrush(Qt::NoBrush);
    for(auto side : {-1.0, 1.0}) {
      painter.drawEllipse(
        QPointF(center.x() + side * MISSING_ICON_SPREAD, center.y()),
        MISSING_ICON_RADIUS_X, MISSING_ICON_RADIUS_Y);
    }
    painter.restore();
  }

  class MissingFontsHeader : public QWidget {
    public:
      std::function<void ()> m_toggle;

      MissingFontsHeader(QString title, bool is_collapsed)
          : m_title(std::move(title)),
            m_is_collapsed(is_collapsed) {
        setObjectName("missing_fonts_header");
        setFixedHeight(MISSING_HEADER_HEIGHT);
        setAccessibleName(m_title);
        auto font = this->font();
        font.setPixelSize(MISSING_TITLE_SIZE);
        font.setBold(true);
        m_font = font;
      }

      QRectF get_chevron_rect() const {
        return QRectF(MISSING_CHEVRON_X - MISSING_CHEVRON_SIZE / 2.0,
          MISSING_CAP_TOP + MISSING_CHEVRON_DROP - MISSING_CHEVRON_SIZE / 2.0,
          MISSING_CHEVRON_SIZE, MISSING_CHEVRON_SIZE);
      }

      QRectF get_alert_rect() const {
        auto center = QPointF(width() - MISSING_ALERT_RIGHT,
          MISSING_CAP_TOP + MISSING_ALERT_DROP);
        return QRectF(center.x() - MISSING_ALERT_RADIUS,
          center.y() - MISSING_ALERT_RADIUS, 2 * MISSING_ALERT_RADIUS,
          2 * MISSING_ALERT_RADIUS);
      }

    protected:
      bool event(QEvent* event) override {
        if(event->type() == QEvent::ToolTip) {
          auto help = static_cast<QHelpEvent*>(event);
          if(get_alert_rect().contains(help->pos())) {
            QToolTip::showText(help->globalPos(),
              translate("assets", "Missing fonts"), this);
          } else {
            QToolTip::hideText();
          }
          return true;
        }
        return QWidget::event(event);
      }

      void mousePressEvent(QMouseEvent* event) override {
        if(event->button() == Qt::LeftButton &&
            get_chevron_rect().adjusted(-4, -4, 4, 4).contains(
              event->position()) && m_toggle) {
          m_toggle();
          return;
        }
        QWidget::mousePressEvent(event);
      }

      void paintEvent(QPaintEvent*) override {
        auto painter = QPainter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto pen = QPen(MISSING_CHEVRON_COLOR, MISSING_CHEVRON_WIDTH);
        pen.setCapStyle(Qt::FlatCap);
        painter.setPen(pen);
        auto chevron = get_chevron_rect().center();
        auto across = MISSING_CHEVRON_SPAN / 2;
        auto along = MISSING_CHEVRON_SPAN / 4;
        if(m_is_collapsed) {
          painter.drawPolyline(QList<QPointF>({
            chevron + QPointF(-along, -across), chevron + QPointF(along, 0),
            chevron + QPointF(-along, across)}));
        } else {
          chevron.ry() += MISSING_CHEVRON_OPEN_DROP;
          painter.drawPolyline(QList<QPointF>({
            chevron + QPointF(-across, -along), chevron + QPointF(0, along),
            chevron + QPointF(across, -along)}));
        }
        painter.setFont(m_font);
        painter.setPen(MISSING_TITLE_COLOR);
        auto metrics = QFontMetricsF(m_font);
        painter.drawText(QPointF(MISSING_TITLE_X,
          MISSING_CAP_TOP + metrics.capHeight()), m_title);
        auto alert = get_alert_rect();
        painter.setPen(Qt::NoPen);
        painter.setBrush(MISSING_ALERT);
        painter.drawEllipse(alert);
        auto center = alert.center();
        painter.setBrush(Qt::white);
        painter.drawRoundedRect(QRectF(center.x() - 0.8, center.y() - 4,
          1.6, 4.8), 0.8, 0.8);
        painter.drawEllipse(QPointF(center.x(), center.y() + 2.9), 0.95, 0.95);
      }

    private:
      QString m_title;
      bool m_is_collapsed;
      QFont m_font;
  };

  class MissingFontRow : public QWidget {
    public:
      std::function<QMenu* (QWidget*)> m_menu;

      explicit MissingFontRow(QString label)
          : m_label(std::move(label)),
            m_is_selected(false) {
        setObjectName("missing_font_row");
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::ClickFocus);
        setFixedHeight(MISSING_ROW_HEIGHT);
        setAccessibleName(m_label);
        auto font = this->font();
        font.setPixelSize(MISSING_LABEL_SIZE);
        m_font = font;
      }

      const QString& get_label() const {
        return m_label;
      }

      bool is_selected() const {
        return m_is_selected;
      }

    protected:
      void mousePressEvent(QMouseEvent* event) override {
        if(event->button() == Qt::LeftButton) {
          set_selected(true);
        }
        QWidget::mousePressEvent(event);
      }

      void focusOutEvent(QFocusEvent* event) override {
        QWidget::focusOutEvent(event);
        if(event->reason() != Qt::PopupFocusReason) {
          set_selected(false);
        }
      }

      void contextMenuEvent(QContextMenuEvent* event) override {
        if(!m_menu) {
          return;
        }
        auto menu = m_menu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->popup(event->globalPos());
      }

      void paintEvent(QPaintEvent*) override {
        auto painter = QPainter(this);
        auto row = QRectF(rect()).adjusted(MISSING_ROW_LEFT, 0, 0, 0);
        if(m_is_selected) {
          painter.fillRect(row, MISSING_ROW_SELECTED);
        } else if(underMouse()) {
          painter.fillRect(row, MISSING_ROW_HOVER);
        }
        painter.setRenderHint(QPainter::Antialiasing);
        auto thumbnail = QRectF(MISSING_THUMBNAIL_LEFT, 0,
          width() - MISSING_THUMBNAIL_LEFT - MISSING_THUMBNAIL_RIGHT,
          MISSING_THUMBNAIL_HEIGHT);
        painter.setPen(Qt::NoPen);
        painter.setBrush(MISSING_THUMBNAIL);
        painter.drawRoundedRect(thumbnail, MISSING_THUMBNAIL_RADIUS,
          MISSING_THUMBNAIL_RADIUS);
        paint_missing_font_icon(painter, thumbnail.center());
        painter.setFont(m_font);
        painter.setPen(MISSING_LABEL_COLOR);
        painter.setClipRect(rect());
        painter.drawText(QRectF(MISSING_LABEL_LEFT, MISSING_THUMBNAIL_HEIGHT,
          width() - MISSING_LABEL_LEFT, height()),
          Qt::AlignLeft | Qt::AlignTop | Qt::TextSingleLine,
          QFontMetrics(m_font).elidedText(m_label, Qt::ElideRight,
            width() - MISSING_LABEL_LEFT));
      }

    private:
      QString m_label;
      bool m_is_selected;
      QFont m_font;

      void set_selected(bool is_selected) {
        if(is_selected != m_is_selected) {
          m_is_selected = is_selected;
          update();
        }
      }
  };

  class FontReplacer : public QFrame {
    public:
      using ChangeHandler =
        std::function<void (const QString& family, const QString& style)>;
      using CloseHandler = std::function<void (bool is_confirmed)>;

      FontReplacer(const MissingFont& font, const QStringList& families,
          FontStyleLister styles, ChangeHandler change,
          CloseHandler dismissal, QWidget* parent)
          : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint |
              Qt::NoDropShadowWindowHint),
            m_styles(std::move(styles)),
            m_change(std::move(change)),
            m_close(std::move(dismissal)),
            m_family(new QComboBox()),
            m_style(new QComboBox()),
            m_is_confirmed(false) {
        setObjectName("font_replacer");
        setAttribute(Qt::WA_DeleteOnClose);
        setAttribute(Qt::WA_TranslucentBackground);
        setFixedSize(REPLACER_WIDTH + REPLACER_ARROW + 2 * REPLACER_SHADOW,
          REPLACER_HEIGHT + 2 * REPLACER_SHADOW);
        auto layout = new QVBoxLayout(this);
        layout->setContentsMargins(
          REPLACER_SHADOW + REPLACER_ARROW + REPLACER_PADDING,
          REPLACER_SHADOW + REPLACER_TITLE_TOP,
          REPLACER_SHADOW + REPLACER_PADDING,
          REPLACER_SHADOW + REPLACER_PADDING);
        layout->setSpacing(0);
        auto title = new QLabel(translate("assets", "Replace Missing Font"));
        title->setObjectName("font_replacer_title");
        title->setFixedHeight(REPLACER_TITLE_HEIGHT);
        layout->addWidget(title);
        layout->addSpacing(REPLACER_FAMILY_GAP);
        m_family->setObjectName("underlined_choice");
        m_family->setEditable(true);
        m_family->setInsertPolicy(QComboBox::NoInsert);
        m_family->setFixedHeight(REPLACER_FIELD_HEIGHT);
        set_font_choices(*m_family, families);
        complete_font_choices(*m_family);
        m_family->setAccessibleName(translate("assets", "Font Family"));
        m_family->setEditText(QString::fromStdString(font.m_family));
        layout->addWidget(m_family);
        layout->addSpacing(REPLACER_STYLE_GAP);
        m_style->setObjectName("underlined_choice");
        m_style->setEditable(true);
        m_style->setInsertPolicy(QComboBox::NoInsert);
        m_style->setFixedHeight(REPLACER_FIELD_HEIGHT);
        complete_font_choices(*m_style);
        m_style->setAccessibleName(translate("assets", "Font Style"));
        load_styles(QString::fromStdString(font.m_family));
        m_style->setEditText(QString::fromStdString(font.m_style));
        layout->addWidget(m_style);
        layout->addSpacing(REPLACER_BUTTON_GAP);
        auto confirm = new QPushButton(translate("assets", "OK"));
        confirm->setObjectName("font_replacer_confirm");
        confirm->setAutoDefault(false);
        confirm->setFixedSize(REPLACER_BUTTON_WIDTH, REPLACER_BUTTON_HEIGHT);
        confirm->setCursor(Qt::PointingHandCursor);
        layout->addWidget(confirm, 0, Qt::AlignRight);
        layout->addStretch(1);
        if(auto line = m_family->lineEdit()) {
          QTimer::singleShot(0, line, [line] {
            line->setFocus();
            line->selectAll();
          });
        }
        QObject::connect(m_family, &QComboBox::activated, this, [this] {
          choose_family();
        });
        if(auto line = m_family->lineEdit()) {
          QObject::connect(line, &QLineEdit::editingFinished, this, [this] {
            choose_family();
          });
        }
        QObject::connect(m_style, &QComboBox::activated, this, [this] {
          choose_style();
        });
        if(auto line = m_style->lineEdit()) {
          QObject::connect(line, &QLineEdit::editingFinished, this, [this] {
            choose_style();
          });
        }
        QObject::connect(confirm, &QPushButton::clicked, this, [this] {
          m_is_confirmed = true;
          close();
        });
      }

      void place(const QRect& panel, QPoint row) {
        auto tip = QPoint(panel.right() + 1 + REPLACER_GAP, row.y());
        auto position = QPoint(tip.x() - REPLACER_SHADOW,
          row.y() - height() / 2);
        if(auto screen = QGuiApplication::screenAt(tip)) {
          auto area = screen->availableGeometry();
          position.setY(std::clamp(position.y(), area.top(),
            std::max(area.top(), area.bottom() - height())));
        }
        m_arrow = row.y() - position.y();
        move(position);
      }

    protected:
      void paintEvent(QPaintEvent*) override {
        auto painter = QPainter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto body = QRectF(REPLACER_SHADOW + REPLACER_ARROW, REPLACER_SHADOW,
          REPLACER_WIDTH, REPLACER_HEIGHT);
        auto arrow = std::clamp(static_cast<double>(m_arrow),
          body.top() + REPLACER_RADIUS + REPLACER_ARROW,
          body.bottom() - REPLACER_RADIUS - REPLACER_ARROW);
        auto shape = QPainterPath();
        shape.addRoundedRect(body, REPLACER_RADIUS, REPLACER_RADIUS);
        auto tip = QPainterPath();
        tip.moveTo(body.left() + 1, arrow - REPLACER_ARROW);
        tip.lineTo(body.left() - REPLACER_ARROW, arrow);
        tip.lineTo(body.left() + 1, arrow + REPLACER_ARROW);
        tip.closeSubpath();
        shape = shape.united(tip);
        painter.setPen(Qt::NoPen);
        for(auto i = REPLACER_SHADOW; i > 0; --i) {
          auto color = REPLACER_SHADOW_COLOR;
          color.setAlphaF(REPLACER_SHADOW_COLOR.alphaF() *
            (1 - static_cast<double>(i) / (REPLACER_SHADOW + 1)) /
            REPLACER_SHADOW);
          painter.setBrush(color);
          auto stroke = QPainterPathStroker();
          stroke.setWidth(2 * i);
          stroke.setJoinStyle(Qt::RoundJoin);
          painter.drawPath(stroke.createStroke(shape).united(shape));
        }
        painter.setPen(QPen(REPLACER_BORDER, 1));
        painter.setBrush(QColor(0xFF, 0xFF, 0xFF));
        painter.drawPath(shape);
      }

      void hideEvent(QHideEvent* event) override {
        QFrame::hideEvent(event);
        if(m_close) {
          std::exchange(m_close, CloseHandler())(m_is_confirmed);
        }
      }

    private:
      FontStyleLister m_styles;
      ChangeHandler m_change;
      CloseHandler m_close;
      QComboBox* m_family;
      QComboBox* m_style;
      bool m_is_confirmed;
      int m_arrow = 0;
      QString m_chosen_family;
      QString m_chosen_style;

      void load_styles(const QString& family) {
        auto styles = m_styles ? m_styles(family) : QStringList();
        set_font_choices(*m_style, styles);
        m_style->setEnabled(styles.size() > 1);
      }

      void choose_family() {
        auto index = find_font_choice(*m_family, m_family->currentText());
        if(index < 0) {
          return;
        }
        auto family = m_family->itemData(index).toString();
        if(family == m_chosen_family) {
          return;
        }
        auto current = m_style->currentText();
        load_styles(family);
        auto styles = m_styles ? m_styles(family) : QStringList();
        auto style = QString();
        if(styles.contains(current)) {
          style = current;
        } else if(styles.contains("Regular")) {
          style = "Regular";
        } else if(!styles.isEmpty()) {
          style = styles.front();
        }
        m_style->setEditText(style);
        apply(family, style);
      }

      void choose_style() {
        if(m_chosen_family.isEmpty()) {
          return;
        }
        auto index = find_font_choice(*m_style, m_style->currentText());
        if(index < 0) {
          return;
        }
        apply(m_chosen_family, m_style->itemData(index).toString());
      }

      void apply(const QString& family, const QString& style) {
        if(family == m_chosen_family && style == m_chosen_style) {
          return;
        }
        m_chosen_family = family;
        m_chosen_style = style;
        if(m_change) {
          m_change(family, style);
        }
      }
  };
}

class AssetsPanel::StyleEditor : public QFrame {
  public:
    using ChangeHandler = std::function<void (const CharacterStyle& style)>;
    using CloseHandler = std::function<void ()>;

    StyleEditor(CharacterStyle style, const QStringList& families,
        std::function<QStringList (const QString&)> styles,
        ChangeHandler change, CloseHandler close, QWidget* parent)
        : QFrame(parent, Qt::Popup),
          m_style(std::move(style)),
          m_styles(std::move(styles)),
          m_change(std::move(change)),
          m_close(std::move(close)),
          m_family(new QComboBox()),
          m_font_style(new QComboBox()),
          m_size(new QLineEdit()),
          m_letter_spacing(new QLineEdit()),
          m_line_height(new QLineEdit()),
          m_paragraph_spacing(new QLineEdit()),
          m_color(new QToolButton()),
          m_picker(new ColorPicker(this)) {
      setObjectName("character_style_editor");
      setAttribute(Qt::WA_DeleteOnClose);
      setAttribute(Qt::WA_StyledBackground);
      setStyleSheet("QFrame#character_style_editor { background: #FFFFFF; "
        "border: 1px solid #D0D0D0; }");
      setFixedWidth(260);
      auto layout = new QVBoxLayout(this);
      layout->setContentsMargins(16, 14, 16, 14);
      layout->setSpacing(10);
      m_family->setObjectName("underlined_choice");
      m_family->setEditable(true);
      m_family->setInsertPolicy(QComboBox::NoInsert);
      set_font_choices(*m_family, families);
      complete_font_choices(*m_family);
      m_family->setAccessibleName(translate("assets", "Font"));
      layout->addWidget(m_family);
      auto row = new QWidget();
      auto row_layout = new QHBoxLayout(row);
      row_layout->setContentsMargins(0, 0, 0, 0);
      row_layout->setSpacing(14);
      m_size->setObjectName("number_field");
      m_size->setAccessibleName(translate("assets", "Font Size"));
      m_size->setFixedWidth(48);
      row_layout->addWidget(m_size);
      m_font_style->setObjectName("underlined_choice");
      m_font_style->setEditable(true);
      m_font_style->setInsertPolicy(QComboBox::NoInsert);
      complete_font_choices(*m_font_style);
      m_font_style->setAccessibleName(translate("assets", "Font Style"));
      row_layout->addWidget(m_font_style, 1);
      layout->addWidget(row);
      auto spacing = new QWidget();
      auto spacing_layout = new QHBoxLayout(spacing);
      spacing_layout->setContentsMargins(0, 0, 0, 0);
      spacing_layout->setSpacing(10);
      for(auto [field, glyph, name] : {
          std::tuple(m_letter_spacing, Glyph::CHARACTER_SPACING,
            "Character Spacing"),
          std::tuple(m_line_height, Glyph::LINE_SPACING, "Line Spacing"),
          std::tuple(m_paragraph_spacing, Glyph::PARAGRAPH_SPACING,
            "Paragraph Spacing")}) {
        auto icon = new QLabel();
        icon->setPixmap(get_icon(glyph).pixmap(QSize(18, 18)));
        spacing_layout->addWidget(icon);
        field->setObjectName("number_field");
        field->setAccessibleName(translate("assets", name));
        spacing_layout->addWidget(field, 1);
      }
      layout->addWidget(spacing);
      for(auto field : {m_size, m_letter_spacing, m_line_height,
          m_paragraph_spacing}) {
        QObject::connect(field, &QLineEdit::editingFinished, this, [this] {
          commit();
        });
      }
      m_line_height->setPlaceholderText(translate("assets", "Auto"));
      auto toggles = new QWidget();
      auto toggles_layout = new QHBoxLayout(toggles);
      toggles_layout->setContentsMargins(0, 0, 0, 0);
      toggles_layout->setSpacing(2);
      for(auto [glyph, name, transform] : {
          std::tuple(Glyph::UPPERCASE, "Uppercase", TextTransform::UPPERCASE),
          std::tuple(Glyph::LOWERCASE, "Lowercase", TextTransform::LOWERCASE),
          std::tuple(
            Glyph::TITLE_CASE, "Title Case", TextTransform::TITLE_CASE)}) {
        auto button = make_toggle(glyph, name);
        toggles_layout->addWidget(button);
        m_transforms.emplace_back(transform, button);
        QObject::connect(button, &QToolButton::clicked, this,
          [this, transform] {
            auto& current = m_style.m_style.m_transform;
            set_transform(current == transform ? TextTransform::NONE :
              transform);
          });
      }
      toggles_layout->addSpacing(8);
      for(auto [glyph, name, script] : {
          std::tuple(
            Glyph::SUPERSCRIPT, "Superscript", TextScript::SUPERSCRIPT),
          std::tuple(Glyph::SUBSCRIPT, "Subscript", TextScript::SUBSCRIPT)}) {
        auto button = make_toggle(glyph, name);
        toggles_layout->addWidget(button);
        m_scripts.emplace_back(script, button);
        QObject::connect(button, &QToolButton::clicked, this, [this, script] {
          auto& current = m_style.m_style.m_script;
          set_script(current == script ? TextScript::NORMAL : script);
        });
      }
      toggles_layout->addSpacing(8);
      m_underline = make_toggle(Glyph::UNDERLINE, "Underline");
      m_strikethrough = make_toggle(Glyph::STRIKETHROUGH, "Strikethrough");
      for(auto button : {m_underline, m_strikethrough}) {
        toggles_layout->addWidget(button);
        QObject::connect(button, &QToolButton::clicked, this, [this] {
          commit();
        });
      }
      toggles_layout->addStretch(1);
      layout->addWidget(toggles);
      m_color->setObjectName("swatch");
      m_color->setAccessibleName(translate("assets", "Color"));
      m_color->setFocusPolicy(Qt::NoFocus);
      m_color->setAutoRaise(true);
      m_color->setIconSize(QSize(30, 18));
      m_color->setFixedSize(34, 22);
      layout->addWidget(m_color);
      m_picker->set_gradient_enabled(false);
      m_picker->set_change_handler([this] (const Fill& fill) {
        if(auto solid = std::get_if<SolidFill>(&fill)) {
          auto style = m_style;
          style.m_style.m_color = solid->m_color;
          apply(std::move(style));
        }
      });
      QObject::connect(m_color, &QToolButton::clicked, this, [this] {
        m_picker->set_fill(SolidFill(m_style.m_style.m_color));
        m_picker->popup(QRect(m_color->mapToGlobal(QPoint(0, 0)),
          m_color->size()));
      });
      QObject::connect(m_family, &QComboBox::activated, this, [this] {
        commit();
      });
      if(auto line = m_family->lineEdit()) {
        QObject::connect(line, &QLineEdit::editingFinished, this, [this] {
          commit();
        });
      }
      QObject::connect(m_font_style, &QComboBox::activated, this, [this] {
        commit();
      });
      if(auto line = m_font_style->lineEdit()) {
        QObject::connect(line, &QLineEdit::editingFinished, this, [this] {
          commit();
        });
      }
      load();
    }

    ColorPicker& get_color_picker() {
      return *m_picker;
    }

    void set_display_conversion(
        std::shared_ptr<const DisplayConversion> conversion) {
      m_conversion = std::move(conversion);
      m_picker->set_display_conversion(m_conversion);
      m_color->setIcon(QIcon(make_color_icon(m_style.m_style.m_color)));
    }

  protected:
    void hideEvent(QHideEvent* event) override {
      QFrame::hideEvent(event);
      if(m_close) {
        std::exchange(m_close, CloseHandler())();
      }
    }

    void keyPressEvent(QKeyEvent* event) override {
      if(event->key() == Qt::Key_Escape) {
        close();
        return;
      }
      QFrame::keyPressEvent(event);
    }

  private:
    CharacterStyle m_style;
    std::function<QStringList (const QString&)> m_styles;
    ChangeHandler m_change;
    CloseHandler m_close;
    QComboBox* m_family;
    QComboBox* m_font_style;
    QLineEdit* m_size;
    QLineEdit* m_letter_spacing;
    QLineEdit* m_line_height;
    QLineEdit* m_paragraph_spacing;
    std::vector<std::pair<TextTransform, QToolButton*>> m_transforms;
    std::vector<std::pair<TextScript, QToolButton*>> m_scripts;
    QToolButton* m_underline;
    QToolButton* m_strikethrough;
    QToolButton* m_color;
    ColorPicker* m_picker;
    std::shared_ptr<const DisplayConversion> m_conversion;

    QToolButton* make_toggle(Glyph glyph, const QString& name) {
      auto button = new QToolButton();
      button->setObjectName("icon_toggle");
      button->setAutoRaise(true);
      button->setFocusPolicy(Qt::NoFocus);
      button->setCheckable(true);
      button->setIcon(get_icon(glyph));
      button->setIconSize(QSize(18, 18));
      button->setFixedSize(26, 26);
      button->setToolTip(translate("assets", name));
      button->setAccessibleName(translate("assets", name));
      return button;
    }

    void load() {
      auto& text = m_style.m_style;
      auto family = QString::fromStdString(text.m_font.m_family);
      m_family->setEditText(family);
      set_font_choices(
        *m_font_style, m_styles ? m_styles(family) : QStringList());
      m_font_style->setEnabled(m_font_style->count() > 1);
      m_font_style->setEditText(QString::fromStdString(text.m_font.m_style));
      m_size->setText(format_number(text.m_font.m_size));
      m_letter_spacing->setText(format_number(text.m_letter_spacing));
      m_line_height->setText(m_style.m_line_height ?
        format_number(*m_style.m_line_height) : QString());
      m_paragraph_spacing->setText(format_number(m_style.m_paragraph_spacing));
      for(auto& [transform, button] : m_transforms) {
        button->setChecked(text.m_transform == transform);
      }
      for(auto& [script, button] : m_scripts) {
        button->setChecked(text.m_script == script);
      }
      m_underline->setChecked(text.m_is_underlined);
      m_strikethrough->setChecked(text.m_is_struck_through);
      m_color->setIcon(QIcon(make_color_icon(text.m_color)));
    }

    QPixmap make_color_icon(const Color& color) const {
      auto ratio = devicePixelRatioF();
      auto pixmap = QPixmap(static_cast<int>(30 * ratio),
        static_cast<int>(18 * ratio));
      pixmap.setDevicePixelRatio(ratio);
      pixmap.fill(Qt::transparent);
      auto painter = QPainter(&pixmap);
      auto bounds = QRectF(0.5, 0.5, 29, 17);
      painter.fillRect(
        bounds, to_display(to_qcolor(color), m_conversion.get()));
      painter.setPen(QPen(Colors::BORDER, 1));
      painter.drawRect(bounds);
      return pixmap;
    }

    void set_transform(TextTransform transform) {
      auto style = m_style;
      style.m_style.m_transform = transform;
      apply(std::move(style));
    }

    void set_script(TextScript script) {
      auto style = m_style;
      style.m_style.m_script = script;
      apply(std::move(style));
    }

    void apply(CharacterStyle style) {
      if(!(style == m_style)) {
        m_style = std::move(style);
        if(m_change) {
          m_change(m_style);
        }
      }
      load();
    }

    void commit() {
      auto style = m_style;
      auto& text = style.m_style;
      if(auto index = find_font_choice(*m_family, m_family->currentText());
          index >= 0) {
        auto family = m_family->itemData(index).toString().toStdString();
        if(family != text.m_font.m_family) {
          text.m_font.m_family = family;
          text.m_font.m_postscript_name.clear();
        }
      }
      if(auto index =
          find_font_choice(*m_font_style, m_font_style->currentText());
          index >= 0) {
        auto font_style =
          m_font_style->itemData(index).toString().toStdString();
        if(font_style != text.m_font.m_style) {
          text.m_font.m_style = font_style;
          text.m_font.m_postscript_name.clear();
        }
      }
      if(auto size = parse_number(m_size->text()); size && *size > 0) {
        text.m_font.m_size = *size;
      }
      if(auto spacing = parse_number(m_letter_spacing->text())) {
        text.m_letter_spacing = *spacing;
      }
      if(m_line_height->text().trimmed().isEmpty()) {
        style.m_line_height = std::nullopt;
      } else if(auto height = parse_number(m_line_height->text());
          height && *height > 0) {
        style.m_line_height = *height;
      }
      if(auto spacing = parse_number(m_paragraph_spacing->text());
          spacing && *spacing >= 0) {
        style.m_paragraph_spacing = *spacing;
      }
      text.m_is_underlined = m_underline->isChecked();
      text.m_is_struck_through = m_strikethrough->isChecked();
      apply(std::move(style));
    }
};

AssetsPanel::AssetsPanel(QWidget* parent)
    : QWidget(parent),
      m_document(nullptr),
      m_editor(nullptr),
      m_actions(nullptr),
      m_entries(4),
      m_group_names(4),
      m_is_group_deletion_confirmed(true),
      m_removal_limit(2000),
      m_picker(new ColorPicker(this)),
      m_content(new QWidget()),
      m_content_layout(new QVBoxLayout(m_content)),
      m_missing_layout(nullptr),
      m_is_empty_shown(false),
      m_title(nullptr),
      m_back(nullptr),
      m_share(nullptr),
      m_sort(nullptr),
      m_search(nullptr),
      m_clear(nullptr),
      m_is_no_result_shown(false),
      m_filter_button(nullptr),
      m_filter_popup(nullptr),
      m_sort_popup(nullptr),
      m_sort_order(AssetSort::CUSTOM),
      m_is_grid(false),
      m_view_button(nullptr),
      m_is_sort_reversed(false),
      m_drop_indicator(nullptr),
      m_recent(nullptr),
      m_is_missing_fonts_collapsed(true) {
  setObjectName("assets_panel");
  setFocusPolicy(Qt::ClickFocus);
  m_action_timer.setSingleShot(true);
  m_action_timer.setInterval(ACTION_DELAY);
  QObject::connect(&m_action_timer, &QTimer::timeout, this, [this] {
    update_actions();
  });
  m_missing_font_timer.setSingleShot(true);
  m_missing_font_timer.setInterval(MISSING_FONT_DELAY);
  QObject::connect(&m_missing_font_timer, &QTimer::timeout, this, [this] {
    update_missing_fonts();
  });
  m_recent_timer.setSingleShot(true);
  m_recent_timer.setInterval(RECENT_SEARCH_DELAY);
  QObject::connect(&m_recent_timer, &QTimer::timeout, this, [this] {
    record_search();
  });
  m_picker->set_close_handler([this] {
    if(!m_edited_swatch.is_nil() && m_editor) {
      m_editor->get_history().seal();
    }
    m_edited_swatch = SwatchId();
    m_edit_version.reset();
  });
  m_picker->set_change_handler([this] (const Fill& fill) {
    if(m_edited_swatch.is_nil() || !m_document) {
      return;
    }
    auto& swatches = m_document->get_resources().m_swatches;
    auto current = std::find_if(swatches.begin(), swatches.end(),
      [&] (const auto& swatch) {
        return swatch.m_id == m_edited_swatch;
      });
    if(current == swatches.end()) {
      return;
    }
    auto swatch = *current;
    if(auto solid = std::get_if<SolidFill>(&fill)) {
      swatch.m_color = solid->m_color;
      swatch.m_gradient.clear();
    } else if(auto gradient = std::get_if<GradientFill>(&fill)) {
      swatch.m_gradient = gradient->m_stops;
      swatch.m_gradient_kind = get_swatch_gradient(gradient->m_geometry);
      if(!gradient->m_stops.empty()) {
        swatch.m_color = gradient->m_stops.front().m_color;
      }
    }
    replace_swatch(swatch);
  });
  m_thumbnail_timer.setSingleShot(true);
  m_thumbnail_timer.setInterval(0);
  QObject::connect(&m_thumbnail_timer, &QTimer::timeout, this, [this] {
    render_thumbnails();
  });
  auto layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  auto header = new QWidget();
  auto header_layout = new QHBoxLayout(header);
  header_layout->setContentsMargins(HEADER_LEFT, HEADER_TOP, HEADER_RIGHT, 0);
  header_layout->setSpacing(HEADER_TITLE_GAP);
  m_back = make_tool_button(Glyph::CHEVRON_LEFT, "Back");
  m_back->setIcon(make_inert_icon(Glyph::CHEVRON_LEFT, DARK_ICON, 16));
  m_back->setFixedWidth(BACK_WIDTH);
  m_back->setEnabled(false);
  header_layout->addWidget(m_back);
  m_title = new QLabel(translate("assets", "DOCUMENT ASSETS"));
  m_title->setObjectName("assets_heading");
  header_layout->addWidget(m_title, 1);
  m_share = make_tool_button(Glyph::SHARE, "Share");
  m_share->setIcon(make_inert_icon(Glyph::SHARE, ICON, SHARE_ICON_SIZE));
  m_share->setIconSize(QSize(SHARE_ICON_SIZE, SHARE_ICON_SIZE));
  m_share->setEnabled(false);
  header_layout->addWidget(m_share);
  header->setFixedHeight(HEADER_TOP + 24);
  layout->addWidget(header);
  auto search = new QWidget();
  auto search_layout = new QHBoxLayout(search);
  search_layout->setContentsMargins(SEARCH_LEFT, SEARCH_TOP, SEARCH_RIGHT, 0);
  search_layout->setSpacing(SEARCH_GAP);
  auto field = new SearchField();
  m_search = field;
  m_search->setObjectName("assets_search_field");
  m_search->setPlaceholderText(
    translate("assets", "Search document assets"));
  m_search->setMaxLength(MAXIMUM_SEARCH_LENGTH);
  m_clear =
    m_search->addAction(get_icon(Glyph::CLOSE), QLineEdit::TrailingPosition);
  m_clear->setToolTip(translate("assets", "Exit search"));
  m_clear->setVisible(false);
  QObject::connect(m_clear, &QAction::triggered, this, [this] {
    set_search_text(QString());
  });
  QObject::connect(m_search, &QLineEdit::textEdited, this,
    [this] (const QString& text) {
      set_search_text(text);
      if(text.isEmpty() && !m_recent_searches.isEmpty()) {
        show_recent_searches();
      }
    });
  field->m_escape = [this] {
    set_search_text(QString());
  };
  field->m_click = [this] {
    if(m_search->text().isEmpty() && !m_recent_searches.isEmpty()) {
      show_recent_searches();
    }
  };
  m_search->setFixedHeight(SEARCH_HEIGHT);
  search_layout->addWidget(m_search, 1, Qt::AlignTop);
  auto scope = make_tool_button(Glyph::CHEVRON_DOWN, "Search in");
  scope->setIcon(make_inert_icon(Glyph::CHEVRON_DOWN, ICON, 16));
  scope->setFixedHeight(SEARCH_HEIGHT);
  scope->setEnabled(false);
  search_layout->addWidget(scope, 0, Qt::AlignTop);
  layout->addWidget(search);
  auto controls = new QWidget();
  auto controls_layout = new QHBoxLayout(controls);
  controls_layout->setContentsMargins(
    CONTROLS_LEFT, CONTROLS_TOP, CONTROLS_RIGHT, CONTROLS_BOTTOM);
  controls_layout->setSpacing(0);
  auto filter = new FilterButton();
  filter->setObjectName("panel_button");
  filter->setAutoRaise(true);
  filter->setFocusPolicy(Qt::NoFocus);
  filter->setIcon(get_icon(Glyph::FILTER));
  filter->setIconSize(QSize(CONTROL_ICON_SIZE, CONTROL_ICON_SIZE));
  filter->setFixedSize(24, 24);
  filter->setToolTip(translate("assets", "Filter"));
  filter->setAccessibleName(filter->toolTip());
  m_filter_popup = new FilterPopup(this);
  m_filter_popup->setObjectName("assets_filter_popup");
  m_filter_popup->setFixedWidth(FILTER_POPUP_WIDTH);
  QObject::connect(filter, &QToolButton::clicked, this, [this] {
    show_filter_popup();
  });
  m_filter_button = filter;
  controls_layout->addWidget(filter);
  controls_layout->addSpacing(CONTROLS_GAP);
  m_sort = make_tool_button(Glyph::SORT, "Sort options");
  m_sort->setIcon(get_icon(Glyph::SORT));
  m_sort->setIconSize(QSize(CONTROL_ICON_SIZE, CONTROL_ICON_SIZE));
  m_sort->setFixedSize(24, 24);
  m_sort_popup = new FilterPopup(this);
  m_sort_popup->setObjectName("assets_sort_popup");
  m_sort_popup->setFixedWidth(FILTER_POPUP_WIDTH);
  QObject::connect(m_sort, &QToolButton::clicked, this, [this] {
    show_sort_popup();
  });
  controls_layout->addWidget(m_sort);
  controls_layout->addStretch(1);
  auto list = make_tool_button(Glyph::LIST_VIEW, "List View");
  list->setIcon(
    make_inert_icon(Glyph::LIST_VIEW, DARK_ICON, CONTROL_ICON_SIZE));
  list->setIconSize(QSize(CONTROL_ICON_SIZE, CONTROL_ICON_SIZE));
  list->setEnabled(false);
  controls_layout->addWidget(list);
  controls_layout->addSpacing(VIEW_GAP);
  m_view_button = make_tool_button(Glyph::GRID_VIEW, "Grid view");
  m_view_button->setIconSize(QSize(CONTROL_ICON_SIZE, CONTROL_ICON_SIZE));
  m_view_button->setFixedSize(24, 24);
  QObject::connect(m_view_button, &QToolButton::clicked, this, [this] {
    set_grid_view(!m_is_grid);
  });
  controls_layout->addWidget(m_view_button);
  update_view_button();
  layout->addWidget(controls);
  auto missing = new QWidget();
  m_missing_layout = new QVBoxLayout(missing);
  m_missing_layout->setContentsMargins(0, 0, 0, 0);
  m_missing_layout->setSpacing(0);
  layout->addWidget(missing);
  auto scroll = new HoverScrollArea();
  scroll->setObjectName("assets_scroll");
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setWidgetResizable(true);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  m_content->setObjectName("assets_content");
  m_content->setAcceptDrops(true);
  m_content->installEventFilter(this);
  m_drop_indicator = new QFrame(m_content);
  m_drop_indicator->setObjectName("assets_drop_indicator");
  m_drop_indicator->setStyleSheet(
    QString("border: 2px solid %1;").arg(FOCUS_RING.name()));
  m_drop_indicator->setAttribute(Qt::WA_TransparentForMouseEvents);
  m_drop_indicator->hide();
  m_content_layout->setContentsMargins(0, 0, 0, 16);
  m_content_layout->setSpacing(0);
  scroll->setWidget(m_content);
  layout->addWidget(scroll, 1);
  rebuild();
}

Document* AssetsPanel::get_document() const {
  return m_document;
}

void AssetsPanel::set_document(Document* document) {
  m_selection_subscription.release();
  m_editor = nullptr;
  attach(document);
  rebuild();
}

Editor* AssetsPanel::get_editor() const {
  return m_editor;
}

void AssetsPanel::set_actions(ActionRegistry* actions) {
  m_actions = actions;
  rebuild();
}

void AssetsPanel::set_editor(Editor* editor) {
  m_selection_subscription.release();
  m_editor = editor;
  if(m_editor) {
    m_selection_subscription = m_editor->get_selection().subscribe([this] {
      m_action_timer.start();
    });
  }
  attach(editor ? &editor->get_document() : nullptr);
  rebuild();
}

void AssetsPanel::set_thumbnailer(ComponentThumbnailer thumbnailer) {
  m_thumbnailer = std::move(thumbnailer);
  m_thumbnails.clear();
  rebuild();
}

void AssetsPanel::set_main_component_handler(
    std::function<void (const ComponentId& component)> handler) {
  m_main_component_handler = std::move(handler);
}

std::vector<QString> AssetsPanel::get_entries(AssetSection section) const {
  return m_entries[static_cast<int>(section)];
}

std::vector<ComponentId> AssetsPanel::get_components() const {
  return m_components;
}

QPixmap AssetsPanel::get_thumbnail(const ComponentId& component) const {
  if(auto entry = m_thumbnails.find(component); entry != m_thumbnails.end()) {
    return entry->second;
  }
  return QPixmap();
}

void AssetsPanel::render_thumbnails() {
  auto pending =
    std::exchange(m_pending, std::unordered_set<ComponentId>());
  if(!m_document || !m_thumbnailer) {
    return;
  }
  auto& components = m_document->get_resources().m_components;
  for(auto& id : pending) {
    if(!components.contains(id)) {
      continue;
    }
    auto image = QImage();
    try {
      image = m_thumbnailer(*m_document, id,
        static_cast<int>(THUMBNAIL_SIZE * THUMBNAIL_RATIO));
    } catch(const std::exception&) {}
    auto thumbnail = image.isNull() ? make_component_thumbnail() :
      make_component_thumbnail(image);
    m_thumbnails.insert_or_assign(id, thumbnail);
    if(auto label = m_thumbnail_labels.find(id);
        label != m_thumbnail_labels.end() && label->second) {
      label->second->setPixmap(thumbnail);
    }
  }
}

QPixmap AssetsPanel::make_drag_pixmap(const ComponentId& component) {
  auto row = m_component_rows.find(component);
  if(row == m_component_rows.end() || !row->second) {
    return get_thumbnail(component);
  }
  auto& widget = *row->second;
  widget.ensurePolished();
  if(auto layout = widget.layout()) {
    layout->activate();
  }
  auto size = widget.size().isEmpty() ? widget.sizeHint() : widget.size();
  auto ratio = widget.devicePixelRatioF();
  auto pixmap = QPixmap(size * ratio);
  pixmap.setDevicePixelRatio(ratio);
  pixmap.fill(SELECTED_ROW);
  widget.render(&pixmap, QPoint(), QRegion(), QWidget::DrawChildren);
  return pixmap;
}

QMenu* AssetsPanel::make_component_menu(
    const ComponentId& component, QWidget* parent) {
  auto menu = new QMenu(parent);
  auto linked = m_document && is_linked(*m_document, component);
  auto edit = menu->addAction(translate("assets", "Edit Main Component"));
  edit->setEnabled(static_cast<bool>(m_main_component_handler) && !linked);
  QObject::connect(edit, &QAction::triggered, this, [this, component] {
    if(m_main_component_handler) {
      m_main_component_handler(component);
    }
  });
  auto master = NodeId();
  if(m_document) {
    auto& components = m_document->get_resources().m_components;
    if(auto entry = components.find(component); entry != components.end()) {
      master = entry->second.m_master;
    }
  }
  menu->addSeparator();
  auto group = menu->addAction(translate("assets", "New group from element"));
  group->setEnabled(m_editor && !master.is_nil());
  QObject::connect(group, &QAction::triggered, this, [this, master] {
    group_assets({master});
  });
  menu->addSeparator();
  if(master.is_nil()) {
    add_move_menu(*menu, "Move to...", {});
  } else {
    add_move_menu(*menu, "Move to...", {master});
  }
  menu->addSeparator();
  auto rename = menu->addAction(translate("assets", "Rename"));
  rename->setEnabled(m_editor && !linked);
  QObject::connect(rename, &QAction::triggered, this, [this, component] {
    start_component_rename(component);
  });
  auto remove = menu->addAction(translate("assets", "Delete"));
  remove->setEnabled(
    m_editor && can_delete_component(m_editor->get_document(), component));
  QObject::connect(remove, &QAction::triggered, this, [this, component] {
    delete_components({component});
  });
  return menu;
}

void AssetsPanel::set_confirmation_handler(AssetConfirmationHandler handler) {
  m_confirmation_handler = std::move(handler);
}

bool AssetsPanel::is_group_deletion_confirmed() const {
  return m_is_group_deletion_confirmed;
}

void AssetsPanel::set_group_deletion_confirmed(bool is_confirmed) {
  m_is_group_deletion_confirmed = is_confirmed;
}

void AssetsPanel::set_removal_limit(std::size_t limit) {
  m_removal_limit = limit;
}

bool AssetsPanel::confirm_removal(std::size_t count) {
  if(count <= m_removal_limit || !m_confirmation_handler) {
    return true;
  }
  return m_confirmation_handler(translate("assets", "Permanently delete"),
    translate("assets",
      "Are you sure you want to delete %1 items? This cannot be undone.").
        arg(count), translate("assets", "Delete"),
    translate("assets", "Cancel"), QString()).m_is_accepted;
}

bool AssetsPanel::delete_group(const std::string& group) {
  if(!m_editor) {
    return false;
  }
  auto& resources = m_editor->get_document().get_resources();
  auto count = std::size_t(0);
  auto pending = std::vector<std::string>({group});
  for(auto i = std::size_t(0); i != pending.size(); ++i) {
    for(auto& entry : list_assets(resources, pending[i])) {
      if(entry.m_group.empty()) {
        ++count;
      } else {
        pending.push_back(entry.m_group);
      }
    }
  }
  auto selection = m_editor->get_selection().get_nodes();
  if(count > m_removal_limit) {
    if(!confirm_removal(count)) {
      return false;
    }
    return run(std::make_unique<RemoveAssetGroupCommand>(group, selection));
  }
  if(m_is_group_deletion_confirmed && m_confirmation_handler) {
    auto answer = m_confirmation_handler(
      translate("assets", "Delete group and contents"),
      translate("assets", "This will delete the group and any subgroups or "
        "elements that it contains. To remove the group without deleting "
        "its elements, use the Ungroup action."),
      translate("assets", "Delete"), translate("assets", "Cancel"),
      translate("assets", "Do not show this again"));
    if(!answer.m_is_accepted) {
      return false;
    }
    if(answer.m_is_dismissed) {
      m_is_group_deletion_confirmed = false;
    }
  }
  return run(std::make_unique<RemoveAssetGroupCommand>(group, selection));
}

bool AssetsPanel::delete_components(
    const std::vector<ComponentId>& components) {
  if(!m_editor || components.empty() || !confirm_removal(components.size())) {
    return false;
  }
  return run(std::make_unique<DeleteComponentsCommand>(
    components, m_editor->get_selection().get_nodes()));
}

bool AssetsPanel::rename_component(
    const ComponentId& component, const QString& name) {
  if(!m_editor || name.trimmed().isEmpty() ||
      is_linked(m_editor->get_document(), component)) {
    return false;
  }
  try {
    return m_editor->execute(std::make_unique<RenameComponentCommand>(
      component, name.trimmed().toStdString())) != nullptr;
  } catch(const std::exception&) {
    return false;
  }
}

void AssetsPanel::reveal(const ComponentId& component) {
  reveal(std::vector{component});
}

void AssetsPanel::reveal(const std::vector<ComponentId>& components) {
  for(auto& row : m_component_rows) {
    if(row.second) {
      set_highlighted(
        *row.second, std::ranges::contains(components, row.first));
    }
  }
  if(components.empty()) {
    return;
  }
  auto row = m_component_rows.find(components.front());
  if(row == m_component_rows.end() || !row->second) {
    return;
  }
  if(auto scroll = findChild<QScrollArea*>("assets_scroll")) {
    scroll->ensureWidgetVisible(row->second);
  }
}

bool AssetsPanel::is_empty_shown() const {
  return m_is_empty_shown;
}

const QString& AssetsPanel::get_search_text() const {
  return m_search_text;
}

void AssetsPanel::set_search_text(const QString& text) {
  auto search = strip_leading_spaces(text).left(MAXIMUM_SEARCH_LENGTH);
  m_search_text = search;
  if(m_search->text() != search) {
    m_search->setText(search);
  }
  m_recent_timer.stop();
  if(!search.trimmed().isEmpty()) {
    m_pending_search = search;
    m_recent_timer.start();
    hide_recent_searches();
  } else if(search.isEmpty()) {
    hide_recent_searches();
  }
  m_selected.clear();
  if(is_search_empty(search)) {
    m_found = std::nullopt;
  } else {
    find_assets();
  }
  update_search_controls();
  rebuild();
}

bool AssetsPanel::is_no_result_shown() const {
  return m_is_no_result_shown;
}

void AssetsPanel::find_assets() {
  m_found = std::unordered_set<NodeId>();
  if(!m_document) {
    return;
  }
  auto keywords = get_keywords(m_search_text);
  auto& resources = m_document->get_resources();
  for(auto [section, title] : {std::pair(AssetSection::COLORS, "Colors"),
      std::pair(AssetSection::CHARACTER_STYLES, "Character Styles"),
      std::pair(AssetSection::COMPONENTS, "Components")}) {
    find_matches(resources, section, get_section_id(section),
      QStringList({translate("assets", title).toLower()}), keywords,
      *m_found);
  }
}

void AssetsPanel::update_search_controls() {
  auto is_searching = m_found.has_value();
  m_title->setText(is_searching ? translate("assets", "SEARCH") :
    translate("assets", "DOCUMENT ASSETS"));
  m_back->setVisible(!is_searching);
  m_share->setVisible(!is_searching);
  m_sort->setVisible(!is_searching);
  m_clear->setVisible(!m_search_text.isEmpty());
}

bool AssetFilter::is_active() const {
  return !m_sections.empty() || m_is_local;
}

const AssetFilter& AssetsPanel::get_filter() const {
  return m_filter;
}

void AssetsPanel::set_filter(AssetFilter filter) {
  if(filter == m_filter) {
    return;
  }
  m_filter = std::move(filter);
  m_selected.clear();
  rebuild();
}

QToolButton& AssetsPanel::get_filter_button() {
  return *m_filter_button;
}

bool AssetsPanel::is_listed(AssetSection section) const {
  return m_filter.m_sections.empty() ||
    std::find(m_filter.m_sections.begin(), m_filter.m_sections.end(),
      section) != m_filter.m_sections.end();
}

bool AssetsPanel::has_assets(AssetSection section) const {
  if(!m_document || section == AssetSection::VIDEOS) {
    return false;
  }
  auto& resources = m_document->get_resources();
  auto id = get_section_id(section);
  auto is_found = [&] (const NodeId& asset) {
    return find_section(resources, asset) == id &&
      (!m_found || m_found->contains(asset));
  };
  if(section == AssetSection::COLORS) {
    return std::any_of(resources.m_swatches.begin(),
      resources.m_swatches.end(), [&] (const auto& swatch) {
        return is_found(swatch.m_id);
      });
  } else if(section == AssetSection::CHARACTER_STYLES) {
    return std::any_of(resources.m_character_styles.begin(),
      resources.m_character_styles.end(), [&] (const auto& style) {
        return is_found(style.m_id);
      });
  }
  return std::any_of(resources.m_components.begin(),
    resources.m_components.end(), [&] (const auto& component) {
      return is_found(component.second.m_master);
    });
}

void AssetsPanel::update_filter_button() {
  auto button = static_cast<FilterButton*>(m_filter_button);
  button->m_is_active = m_filter.is_active();
  auto has_options = false;
  for(auto section : {AssetSection::COLORS, AssetSection::CHARACTER_STYLES,
      AssetSection::COMPONENTS}) {
    has_options |= has_assets(section);
  }
  if(m_found) {
    auto count = std::size_t(0);
    for(auto& entries : m_entries) {
      count += entries.size();
    }
    button->setEnabled(m_filter.is_active() || count != 0);
  } else {
    button->setEnabled(has_options);
  }
  button->update();
}

void AssetsPanel::show_filter_popup() {
  fill_filter_popup();
  auto bottom = m_filter_button->mapToGlobal(
    QPoint(0, m_filter_button->height()));
  m_filter_popup->adjustSize();
  m_filter_popup->move(bottom.x(), bottom.y() + 1);
  m_filter_popup->show();
}

AssetSort AssetsPanel::get_sort() const {
  return m_sort_order;
}

void AssetsPanel::set_sort(AssetSort sort) {
  if(sort == m_sort_order) {
    return;
  }
  m_sort_order = sort;
  if(m_sort_handler) {
    m_sort_handler(m_sort_order, m_is_sort_reversed);
  }
  rebuild();
}

bool AssetsPanel::is_sort_reversed() const {
  return m_is_sort_reversed;
}

void AssetsPanel::set_sort_reversed(bool is_reversed) {
  if(is_reversed == m_is_sort_reversed) {
    return;
  }
  m_is_sort_reversed = is_reversed;
  if(m_sort_handler) {
    m_sort_handler(m_sort_order, m_is_sort_reversed);
  }
}

void AssetsPanel::set_sort_handler(
    std::function<void (AssetSort sort, bool is_reversed)> handler) {
  m_sort_handler = std::move(handler);
}

QToolButton& AssetsPanel::get_sort_button() {
  return *m_sort;
}

bool AssetsPanel::is_grid_view() const {
  return m_is_grid;
}

void AssetsPanel::set_grid_view(bool is_grid) {
  if(is_grid == m_is_grid) {
    return;
  }
  m_is_grid = is_grid;
  update_view_button();
  if(m_view_handler) {
    m_view_handler(m_is_grid);
  }
  rebuild();
}

void AssetsPanel::set_view_handler(std::function<void (bool is_grid)> handler) {
  m_view_handler = std::move(handler);
}

QToolButton& AssetsPanel::get_view_button() {
  return *m_view_button;
}

void AssetsPanel::update_view_button() {
  auto glyph = m_is_grid ? Glyph::LIST_VIEW : Glyph::GRID_VIEW;
  m_view_button->setIcon(get_icon(glyph));
  m_view_button->setToolTip(m_is_grid ? translate("assets", "List view") :
    translate("assets", "Grid view"));
  m_view_button->setAccessibleName(m_view_button->toolTip());
}

QPixmap AssetsPanel::get_tile(const ComponentId& component, QSize size) {
  if(auto tile = m_tiles.find(component); tile != m_tiles.end() &&
      tile->second.deviceIndependentSize().toSize() == size) {
    return tile->second;
  }
  auto image = QImage();
  if(m_thumbnailer && m_document && !size.isEmpty()) {
    try {
      image = m_thumbnailer(*m_document, component, static_cast<int>(
        std::max(size.width(), size.height()) * THUMBNAIL_RATIO));
    } catch(const std::exception&) {}
  }
  auto tile = QPixmap();
  if(!image.isNull()) {
    tile = QPixmap(size * THUMBNAIL_RATIO);
    tile.setDevicePixelRatio(THUMBNAIL_RATIO);
    tile.fill(Qt::transparent);
    auto painter = QPainter(&tile);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    auto fitted =
      QSizeF(image.size()).scaled(QSizeF(size), Qt::KeepAspectRatio);
    painter.drawImage(QRectF(QPointF((size.width() - fitted.width()) / 2,
      (size.height() - fitted.height()) / 2), fitted), image);
  }
  m_tiles.insert_or_assign(component, tile);
  return tile;
}

void AssetsPanel::make_grid_cell(
    QWidget& row, AssetSection section, const NodeId& asset) {
  for(auto child : row.findChildren<QWidget*>(Qt::FindDirectChildrenOnly)) {
    child->hide();
  }
  row.setMinimumHeight(0);
  row.setMaximumHeight(QWIDGETSIZE_MAX);
  row.setProperty("grid_cell", true);
  auto& resources = m_document->get_resources();
  auto painter = CellPainter();
  if(section == AssetSection::COLORS) {
    for(auto& swatch : resources.m_swatches) {
      if(swatch.m_id != asset) {
        continue;
      }
      row.setProperty("asset_name", get_swatch_label(swatch));
      painter = [swatch, conversion = m_conversion] (
          QPainter& painter, const QRectF& bounds) {
        if(!swatch.m_gradient.empty() || swatch.m_color.m_alpha < 1) {
          paint_checker(painter, bounds);
        }
        if(swatch.m_gradient.empty()) {
          painter.fillRect(
            bounds, to_display(to_qcolor(swatch.m_color), conversion.get()));
          return;
        }
        auto brush = QBrush();
        if(swatch.m_gradient_kind == SwatchGradient::RADIAL) {
          auto gradient =
            QRadialGradient(bounds.center(), bounds.width() / 2);
          for(auto& stop : swatch.m_gradient) {
            gradient.setColorAt(std::clamp(stop.m_offset, 0.0, 1.0),
              to_qcolor(stop.m_color));
          }
          brush = QBrush(gradient);
        } else {
          auto gradient =
            QLinearGradient(bounds.topLeft(), bounds.topRight());
          for(auto& stop : swatch.m_gradient) {
            gradient.setColorAt(std::clamp(stop.m_offset, 0.0, 1.0),
              to_qcolor(stop.m_color));
          }
          brush = QBrush(gradient);
        }
        paint_for_display(painter, bounds, conversion.get(),
          [&] (QPainter& painter) {
            painter.fillRect(bounds, brush);
          });
      };
    }
  } else if(section == AssetSection::CHARACTER_STYLES) {
    for(auto& style : resources.m_character_styles) {
      if(style.m_id != asset) {
        continue;
      }
      auto name = style.m_name.empty() ? get_character_style_label(style) :
        QString::fromStdString(style.m_name);
      row.setProperty("asset_name", name);
      painter = [style, name] (QPainter& painter, const QRectF& bounds) {
        painter.fillRect(bounds, Qt::white);
        auto& face = style.m_style.m_font;
        auto font = QFont(QString::fromStdString(face.m_family));
        font.setStyleName(QString::fromStdString(face.m_style));
        font.setPixelSize(static_cast<int>(std::clamp(
          face.m_size, MINIMUM_PREVIEW_SIZE, MAXIMUM_PREVIEW_SIZE)));
        font.setUnderline(style.m_style.m_is_underlined);
        font.setStrikeOut(style.m_style.m_is_struck_through);
        painter.setFont(font);
        painter.setPen(to_qcolor(style.m_style.m_color));
        auto baseline = style.m_style.m_script == TextScript::SUBSCRIPT ?
          GRID_SUBSCRIPT_BASELINE : GRID_TEXT_BASELINE;
        auto width = static_cast<int>(bounds.width()) - 2 * GRID_TEXT_LEFT;
        painter.drawText(QPointF(bounds.left() + GRID_TEXT_LEFT,
          bounds.top() + baseline),
          QFontMetrics(font).elidedText(name, Qt::ElideRight, width));
      };
    }
  } else {
    for(auto& component : resources.m_components) {
      if(component.second.m_master != asset) {
        continue;
      }
      row.setProperty("asset_name",
        QString::fromStdString(component.second.m_name));
      auto id = component.first;
      painter = [this, id] (QPainter& painter, const QRectF& bounds) {
        auto inner = bounds.adjusted(GRID_TILE_PADDING, GRID_TILE_PADDING,
          -GRID_TILE_PADDING, -GRID_TILE_PADDING);
        auto tile = get_tile(id, inner.size().toSize());
        if(!tile.isNull()) {
          painter.drawPixmap(inner.topLeft(), tile);
        }
      };
    }
  }
  if(auto cell = dynamic_cast<AssetRow*>(&row)) {
    cell->m_cell = std::move(painter);
  } else if(auto cell = dynamic_cast<ComponentRow*>(&row)) {
    cell->m_cell = std::move(painter);
  }
}

void AssetsPanel::show_sort_popup() {
  fill_sort_popup();
  auto bottom = m_sort->mapToGlobal(QPoint(0, m_sort->height()));
  m_sort_popup->adjustSize();
  m_sort_popup->move(bottom.x(), bottom.y() + 1);
  m_sort_popup->show();
}

void AssetsPanel::fill_sort_popup() {
  if(auto layout = m_sort_popup->layout()) {
    while(auto item = layout->takeAt(0)) {
      if(auto widget = item->widget()) {
        widget->hide();
        widget->deleteLater();
      }
      delete item;
    }
    delete layout;
  }
  auto layout = new QVBoxLayout(m_sort_popup);
  layout->setContentsMargins(1, 8, 1, 8);
  layout->setSpacing(0);
  auto title = new QLabel(translate("assets", "Sort by").toUpper());
  title->setObjectName("filter_title");
  title->setFixedHeight(FILTER_ROW_HEIGHT);
  layout->addWidget(title);
  auto add_option = [&] (const QString& text, bool is_chosen,
      std::function<void ()> choose) {
    auto option = new FilterOption();
    option->setObjectName("filter_option");
    option->setText(text);
    option->setCheckable(true);
    option->setChecked(is_chosen);
    option->setFocusPolicy(Qt::NoFocus);
    option->setFixedHeight(FILTER_ROW_HEIGHT);
    option->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    QObject::connect(option, &QPushButton::clicked, this,
      [this, choose = std::move(choose)] {
        m_sort_popup->hide();
        choose();
      });
    layout->addWidget(option);
  };
  for(auto [sort, label] : {std::pair(AssetSort::NAME, "Name"),
      std::pair(AssetSort::CUSTOM, "Custom order"),
      std::pair(AssetSort::MODIFIED, "Date modified")}) {
    add_option(translate("assets", label), m_sort_order == sort,
      [this, sort] {
        set_sort(sort);
      });
  }
  if(m_sort_order == AssetSort::NAME) {
    auto divider = new QWidget();
    auto divider_layout = new QVBoxLayout(divider);
    divider_layout->setContentsMargins(10, 4, 10, 4);
    auto rule = new QFrame();
    rule->setObjectName("filter_divider");
    rule->setFixedHeight(1);
    divider_layout->addWidget(rule);
    layout->addWidget(divider);
    add_option(translate("assets", "Reverse order"), false, [this] {
      set_sort_reversed(!m_is_sort_reversed);
    });
  }
}

void AssetsPanel::fill_filter_popup() {
  if(auto layout = m_filter_popup->layout()) {
    while(auto item = layout->takeAt(0)) {
      if(auto widget = item->widget()) {
        widget->hide();
        widget->deleteLater();
      }
      delete item;
    }
    delete layout;
  }
  auto layout = new QVBoxLayout(m_filter_popup);
  layout->setContentsMargins(1, 8, 1, 8);
  layout->setSpacing(0);
  auto add_title = [&] (const QString& title) {
    auto label = new QLabel(title.toUpper());
    label->setObjectName("filter_title");
    label->setFixedHeight(FILTER_ROW_HEIGHT);
    layout->addWidget(label);
  };
  auto add_option = [&] (const QString& text, bool is_chosen,
      std::function<void ()> toggle) {
    auto option = new FilterOption();
    option->setObjectName("filter_option");
    option->setText(text);
    option->setCheckable(true);
    option->setChecked(is_chosen);
    option->setFocusPolicy(Qt::NoFocus);
    option->setFixedHeight(FILTER_ROW_HEIGHT);
    option->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    QObject::connect(option, &QPushButton::clicked, this,
      [this, toggle = std::move(toggle)] {
        toggle();
        fill_filter_popup();
      });
    layout->addWidget(option);
  };
  auto add_divider = [&] {
    auto divider = new QWidget();
    auto divider_layout = new QVBoxLayout(divider);
    divider_layout->setContentsMargins(10, 4, 10, 4);
    auto rule = new QFrame();
    rule->setObjectName("filter_divider");
    rule->setFixedHeight(1);
    divider_layout->addWidget(rule);
    layout->addWidget(divider);
  };
  add_title(translate("assets", "Filter by type"));
  for(auto [section, title] : {std::pair(AssetSection::COLORS, "Colors"),
      std::pair(AssetSection::CHARACTER_STYLES, "Character Styles"),
      std::pair(AssetSection::COMPONENTS, "Components")}) {
    auto is_chosen = std::find(m_filter.m_sections.begin(),
      m_filter.m_sections.end(), section) != m_filter.m_sections.end();
    if(is_chosen || has_assets(section)) {
      add_option(translate("assets", title), is_chosen, [this, section] {
        toggle_section_filter(section);
      });
    }
  }
  add_divider();
  add_title(translate("assets", "Filter by source"));
  add_option(translate("assets", "Local assets"), m_filter.m_is_local, [this] {
    auto filter = m_filter;
    filter.m_is_local = !filter.m_is_local;
    set_filter(std::move(filter));
  });
  add_divider();
  auto clear = new QPushButton(
    get_icon(Glyph::CLOSE), translate("assets", "Clear filters"));
  clear->setObjectName("clear_filters");
  clear->setIconSize(QSize(16, 16));
  clear->setFocusPolicy(Qt::NoFocus);
  clear->setFixedHeight(FILTER_ROW_HEIGHT);
  clear->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  clear->setEnabled(m_filter.is_active());
  QObject::connect(clear, &QPushButton::clicked, this, [this] {
    set_filter(AssetFilter());
    fill_filter_popup();
  });
  layout->addWidget(clear);
}

void AssetsPanel::toggle_section_filter(AssetSection section) {
  auto filter = m_filter;
  auto entry =
    std::find(filter.m_sections.begin(), filter.m_sections.end(), section);
  if(entry == filter.m_sections.end()) {
    filter.m_sections.push_back(section);
  } else {
    filter.m_sections.erase(entry);
  }
  set_filter(std::move(filter));
}

const QStringList& AssetsPanel::get_recent_searches() const {
  return m_recent_searches;
}

void AssetsPanel::set_recent_searches(QStringList searches) {
  if(searches.size() > STORED_RECENT_SEARCHES) {
    searches.resize(STORED_RECENT_SEARCHES);
  }
  m_recent_searches = std::move(searches);
  if(m_recent_searches.isEmpty()) {
    hide_recent_searches();
  } else if(is_recent_searches_shown()) {
    show_recent_searches();
  }
}

void AssetsPanel::set_recent_search_handler(
    std::function<void (const QStringList& searches)> handler) {
  m_recent_search_handler = std::move(handler);
}

void AssetsPanel::set_recent_search_delay(std::chrono::milliseconds delay) {
  m_recent_timer.setInterval(delay);
}

bool AssetsPanel::is_recent_searches_shown() const {
  return m_recent && m_recent->isVisible();
}

void AssetsPanel::record_search() {
  auto search = m_pending_search;
  if(search.trimmed().isEmpty()) {
    return;
  }
  auto searches = m_recent_searches;
  searches.removeAll(search);
  searches.push_front(search);
  set_recent_searches(std::move(searches));
  if(m_recent_search_handler) {
    m_recent_search_handler(m_recent_searches);
  }
}

void AssetsPanel::remove_recent_search(const QString& search) {
  auto searches = m_recent_searches;
  searches.removeAll(search);
  set_recent_searches(std::move(searches));
  if(m_recent_search_handler) {
    m_recent_search_handler(m_recent_searches);
  }
}

void AssetsPanel::show_recent_searches() {
  if(!m_recent) {
    auto overlay = new RecentOverlay();
    overlay->setParent(this);
    overlay->setObjectName("recent_searches_overlay");
    overlay->m_dismiss = [this] {
      hide_recent_searches();
    };
    m_recent = overlay;
  }
  if(auto layout = m_recent->layout()) {
    while(auto item = layout->takeAt(0)) {
      if(auto widget = item->widget()) {
        widget->hide();
        widget->deleteLater();
      }
      delete item;
    }
    delete layout;
  }
  auto layout = new QVBoxLayout(m_recent);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  auto content = new QFrame();
  content->setObjectName("recent_searches");
  auto shadow = new QGraphicsDropShadowEffect(content);
  shadow->setBlurRadius(RECENT_SHADOW_BLUR);
  shadow->setOffset(0, RECENT_SHADOW_OFFSET);
  shadow->setColor(RECENT_SHADOW);
  content->setGraphicsEffect(shadow);
  auto content_layout = new QVBoxLayout(content);
  content_layout->setContentsMargins(0, 0, 0, 2);
  content_layout->setSpacing(0);
  auto header = new QWidget();
  header->setObjectName("recent_searches_header");
  header->setFixedHeight(RECENT_ROW_HEIGHT);
  auto header_layout = new QHBoxLayout(header);
  header_layout->setContentsMargins(12, 0, 12, 0);
  header_layout->setSpacing(0);
  auto title = new QLabel(translate("assets", "Recent"));
  title->setObjectName("recent_searches_title");
  header_layout->addWidget(title, 1);
  auto clear = new QToolButton();
  clear->setObjectName("recent_searches_clear");
  clear->setText(translate("assets", "Clear all"));
  clear->setAutoRaise(true);
  clear->setFocusPolicy(Qt::NoFocus);
  clear->setCursor(Qt::PointingHandCursor);
  QObject::connect(clear, &QToolButton::clicked, this, [this] {
    hide_recent_searches();
    set_recent_searches(QStringList());
    if(m_recent_search_handler) {
      m_recent_search_handler(m_recent_searches);
    }
  });
  header_layout->addWidget(clear);
  content_layout->addWidget(header);
  auto count = std::min(
    static_cast<int>(m_recent_searches.size()), SHOWN_RECENT_SEARCHES);
  for(auto i = 0; i != count; ++i) {
    auto search = m_recent_searches[i];
    auto row = new QWidget();
    row->setObjectName("recent_search_row");
    row->setAttribute(Qt::WA_Hover);
    row->setAttribute(Qt::WA_StyledBackground);
    row->setMinimumHeight(RECENT_ROW_HEIGHT);
    auto row_layout = new QHBoxLayout(row);
    row_layout->setContentsMargins(16, 0, 12, 0);
    row_layout->setSpacing(4);
    auto text = new QToolButton();
    text->setObjectName("recent_search");
    text->setText(search);
    text->setAutoRaise(true);
    text->setFocusPolicy(Qt::NoFocus);
    text->setToolButtonStyle(Qt::ToolButtonTextOnly);
    text->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    QObject::connect(text, &QToolButton::clicked, this, [this, search] {
      hide_recent_searches();
      set_search_text(search);
    });
    row_layout->addWidget(text, 1);
    auto remove = new QToolButton();
    remove->setObjectName("recent_search_remove");
    remove->setIcon(get_icon(Glyph::CLOSE));
    remove->setIconSize(QSize(16, 16));
    remove->setAutoRaise(true);
    remove->setFocusPolicy(Qt::NoFocus);
    remove->setAccessibleName(translate("assets", "Clear"));
    QObject::connect(remove, &QToolButton::clicked, this, [this, search] {
      remove_recent_search(search);
    });
    row_layout->addWidget(remove);
    content_layout->addWidget(row);
  }
  layout->addWidget(content);
  layout->addStretch(1);
  auto top = m_search->mapTo(this, QPoint(0, m_search->height())).y() +
    RECENT_SEARCH_OFFSET;
  m_recent->setGeometry(0, top, width(), height() - top);
  m_recent->show();
  m_recent->raise();
}

bool AssetsPanel::event(QEvent* event) {
  if(event->type() == QEvent::ShortcutOverride && hasFocus()) {
    auto key = static_cast<QKeyEvent*>(event);
    auto code = key->key();
    if(code == Qt::Key_Left || code == Qt::Key_Right || code == Qt::Key_Up ||
        code == Qt::Key_Down || code == Qt::Key_Space ||
        code == Qt::Key_Return || code == Qt::Key_Enter ||
        code == Qt::Key_Escape || key->matches(QKeySequence::SelectAll)) {
      event->accept();
      return true;
    }
  } else if(event->type() == QEvent::Show) {
    m_action_timer.start();
  }
  return QWidget::event(event);
}

void AssetsPanel::keyPressEvent(QKeyEvent* event) {
  auto key = event->key();
  auto modifiers = event->modifiers();
  if(event->matches(QKeySequence::SelectAll)) {
    m_selected = get_view_order();
    m_range_end = NodeId();
    update_selection();
  } else if(key == Qt::Key_Escape) {
    m_selected.clear();
    m_focused = NodeId();
    m_range_end = NodeId();
    update_selection();
  } else if(key == Qt::Key_Space) {
    if(!m_focused.is_nil()) {
      if(auto i = std::ranges::find(m_selected, m_focused);
          i != m_selected.end()) {
        m_selected.erase(i);
      } else {
        m_selected.push_back(m_focused);
      }
      update_selection();
    }
  } else if(key == Qt::Key_Return || key == Qt::Key_Enter) {
    auto target = m_focused;
    if(target.is_nil() && !m_selected.empty()) {
      target = m_selected.back();
    }
    if(!target.is_nil()) {
      click_asset(target, Qt::NoModifier);
    }
  } else if(!navigate(key, modifiers)) {
    QWidget::keyPressEvent(event);
    return;
  }
  event->accept();
}

std::vector<NodeId> AssetsPanel::get_view_order() const {
  auto order = std::vector<NodeId>();
  auto add = [&] (const NodeId& id, const QPointer<QWidget>& row) {
    if(row && row->isVisibleTo(this)) {
      order.push_back(id);
    }
  };
  for(auto& ids : {m_swatches, m_character_styles}) {
    for(auto& id : ids) {
      if(auto row = m_asset_rows.find(id); row != m_asset_rows.end()) {
        add(id, row->second);
      }
    }
  }
  if(m_document) {
    auto& components = m_document->get_resources().m_components;
    for(auto& id : m_components) {
      auto row = m_component_rows.find(id);
      auto component = components.find(id);
      if(row != m_component_rows.end() && component != components.end()) {
        add(component->second.m_master, row->second);
      }
    }
  }
  return order;
}

bool AssetsPanel::navigate(int key, Qt::KeyboardModifiers modifiers) {
  auto is_forward = key == Qt::Key_Down || key == Qt::Key_Right;
  if(!is_forward && key != Qt::Key_Up && key != Qt::Key_Left) {
    return false;
  }
  auto order = get_view_order();
  if(order.empty()) {
    return true;
  }
  if(modifiers & Qt::AltModifier) {
    reorder_selection(key);
    return true;
  }
  auto index = [&] (const NodeId& id) {
    return std::ranges::find(order, id) - order.begin();
  };
  auto selected = std::vector<std::ptrdiff_t>();
  for(auto& id : m_selected) {
    if(auto i = index(id); i != std::ssize(order)) {
      selected.push_back(i);
    }
  }
  std::ranges::sort(selected);
  auto next = std::ptrdiff_t(0);
  if(selected.empty()) {
    next = 0;
  } else {
    auto pivot = is_forward ? selected.back() : selected.front();
    if(modifiers & Qt::ShiftModifier && !m_range_end.is_nil() &&
        index(m_range_end) != std::ssize(order)) {
      pivot = index(m_range_end);
    } else if(modifiers & Qt::ControlModifier && !m_focused.is_nil() &&
        index(m_focused) != std::ssize(order)) {
      pivot = index(m_focused);
    }
    next = find_next(order, pivot, key);
    if(next < 0 || next >= std::ssize(order)) {
      return true;
    }
  }
  auto target = order[next];
  if(modifiers & Qt::ShiftModifier && !m_selected.empty()) {
    auto anchor = index(m_selected.front());
    if(anchor == std::ssize(order)) {
      anchor = next;
    }
    auto range = std::vector<NodeId>();
    auto step = next >= anchor ? 1 : -1;
    for(auto i = anchor; i != next + step; i += step) {
      range.push_back(order[i]);
    }
    m_selected = std::move(range);
    m_range_end = target;
  } else if(modifiers & Qt::ControlModifier) {
    m_focused = target;
  } else {
    m_selected = {target};
    m_range_end = NodeId();
  }
  if(!(modifiers & Qt::ControlModifier)) {
    m_focused = NodeId();
  }
  update_selection();
  return true;
}

struct AssetsPanel::AssetDrop {
  std::string m_group;
  std::vector<NodeId> m_assets;
  NodeId m_previous;
  NodeId m_next;
  bool m_is_into = false;
  QRect m_indicator;
};

QByteArray AssetsPanel::get_drag_data(const NodeId& id) {
  if(!std::ranges::contains(m_selected, id)) {
    m_selected = {id};
    m_focused = NodeId();
    m_range_end = NodeId();
    update_selection();
  }
  auto lines = QStringList();
  for(auto& asset : m_selected) {
    lines.push_back(QString::fromStdString(to_string(asset)));
  }
  return lines.join(QChar('\n')).toUtf8();
}

void AssetsPanel::start_asset_drag(const NodeId& id, QWidget& row) {
  auto data = new QMimeData();
  data->setData(ASSETS_MIME_TYPE, get_drag_data(id));
  auto drag = new QDrag(&row);
  drag->setMimeData(data);
  drag->setPixmap(row.grab());
  drag->setHotSpot(row.mapFromGlobal(QCursor::pos()));
  drag->exec(Qt::MoveAction, Qt::MoveAction);
}

std::optional<AssetsPanel::AssetDrop> AssetsPanel::find_drop(
    QPoint position, const std::vector<NodeId>& assets) const {
  if(!m_document || !m_editor || assets.empty()) {
    return std::nullopt;
  }
  auto& resources = m_document->get_resources();
  auto section = find_section(resources, assets.front());
  if(section.empty() || std::ranges::any_of(assets, [&] (const auto& asset) {
      return find_section(resources, asset) != section;
    })) {
    return std::nullopt;
  }
  auto find_root = [&] (std::string group) {
    for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
      auto entry = std::ranges::find_if(resources.m_asset_groups,
        [&] (const auto& candidate) {
          return candidate.m_id == group;
        });
      if(entry == resources.m_asset_groups.end()) {
        break;
      }
      group = entry->m_parent;
    }
    return group;
  };
  auto get_members = [&] (const std::string& group) {
    auto members = std::vector<NodeId>();
    for(auto& entry : list_assets(resources, group)) {
      if(entry.m_group.empty()) {
        members.push_back(entry.m_asset);
      }
    }
    return members;
  };
  auto order = get_view_order();
  auto moved = assets;
  std::ranges::sort(moved, [&] (const auto& left, const auto& right) {
    return std::ranges::find(order, left) < std::ranges::find(order, right);
  });
  auto into = [&] (const std::string& group,
      const QWidget& widget) -> std::optional<AssetDrop> {
    auto drop = AssetDrop();
    drop.m_group = group;
    drop.m_is_into = true;
    drop.m_assets = moved;
    if(m_sort_order != AssetSort::CUSTOM) {
      std::erase_if(drop.m_assets, [&] (const auto& asset) {
        return find_asset_group(resources, asset) == group;
      });
    }
    if(drop.m_assets.empty()) {
      return std::nullopt;
    }
    for(auto& member : get_members(group)) {
      if(!std::ranges::contains(drop.m_assets, member)) {
        drop.m_previous = member;
      }
    }
    drop.m_indicator = QRect(widget.mapTo(m_content, QPoint(0, 0)),
      widget.size());
    return drop;
  };
  for(auto widget = m_content->childAt(position);
      widget && widget != m_content; widget = widget->parentWidget()) {
    if(auto group = widget->property("asset_group"); group.isValid()) {
      auto id = group.toString().toStdString();
      if(find_root(id) != section) {
        return std::nullopt;
      }
      return into(id, *widget);
    }
    auto asset = NodeId();
    for(auto& row : m_asset_rows) {
      if(row.second == widget) {
        asset = row.first;
      }
    }
    for(auto& row : m_component_rows) {
      if(row.second == widget) {
        asset = resources.m_components.at(row.first).m_master;
      }
    }
    if(asset.is_nil()) {
      continue;
    }
    if(find_section(resources, asset) != section) {
      return std::nullopt;
    }
    auto group = find_asset_group(resources, asset);
    if(m_sort_order != AssetSort::CUSTOM) {
      return into(group, *widget);
    }
    auto members = get_members(group);
    auto top = widget->mapTo(m_content, QPoint(0, 0));
    auto is_cell = widget->property("grid_cell").toBool();
    auto is_below = is_cell ?
      position.x() >= top.x() + widget->width() / 2 :
      position.y() >= top.y() + widget->height() / 2;
    auto index = std::ranges::find(members, asset) - members.begin() +
      (is_below ? 1 : 0);
    if(moved.size() == 1 && (index > 0 && members[index - 1] == moved[0] ||
        index < std::ssize(members) && members[index] == moved[0])) {
      return std::nullopt;
    }
    auto drop = AssetDrop();
    drop.m_group = group;
    drop.m_assets = moved;
    for(auto i = index - 1; i >= 0; --i) {
      if(!std::ranges::contains(moved, members[i])) {
        drop.m_previous = members[i];
        break;
      }
    }
    for(auto i = index; i < std::ssize(members); ++i) {
      if(!std::ranges::contains(moved, members[i])) {
        drop.m_next = members[i];
        break;
      }
    }
    if(is_cell) {
      auto x = top.x() + (is_below ? widget->width() + GRID_PADDING / 2 :
        -GRID_PADDING / 2);
      drop.m_indicator = QRect(x - 1, top.y(), 2, widget->height());
    } else {
      auto y = top.y() + (is_below ? widget->height() : 0);
      drop.m_indicator = QRect(top.x(), y - 1, widget->width(), 2);
    }
    return drop;
  }
  return std::nullopt;
}

bool AssetsPanel::eventFilter(QObject* watched, QEvent* event) {
  if(watched != m_content) {
    return QWidget::eventFilter(watched, event);
  }
  auto type = event->type();
  if(type == QEvent::DragLeave) {
    m_drop_indicator->hide();
    return true;
  } else if(type != QEvent::DragEnter && type != QEvent::DragMove &&
      type != QEvent::Drop) {
    return QWidget::eventFilter(watched, event);
  }
  auto drag = static_cast<QDropEvent*>(event);
  auto assets = std::vector<NodeId>();
  if(auto data = drag->mimeData(); data && data->hasFormat(ASSETS_MIME_TYPE)) {
    for(auto& line : QString::fromUtf8(
        data->data(ASSETS_MIME_TYPE)).split(QChar('\n'))) {
      if(auto id = parse_node_id(line.toStdString())) {
        assets.push_back(*id);
      }
    }
  }
  auto drop = find_drop(drag->position().toPoint(), assets);
  if(!drop) {
    m_drop_indicator->hide();
    if(type == QEvent::DragEnter && !assets.empty()) {
      drag->acceptProposedAction();
    } else {
      drag->ignore();
    }
    return true;
  }
  drag->setDropAction(Qt::MoveAction);
  drag->accept();
  if(type != QEvent::Drop) {
    m_drop_indicator->setGeometry(drop->m_indicator);
    m_drop_indicator->raise();
    m_drop_indicator->show();
    return true;
  }
  m_drop_indicator->hide();
  if(drop->m_is_into) {
    run(std::make_unique<ReorderAssetsCommand>(std::move(drop->m_assets),
      drop->m_group, drop->m_previous, NodeId(), "Set Order in Group"));
  } else {
    run(std::make_unique<ReorderAssetsCommand>(std::move(drop->m_assets),
      drop->m_group, drop->m_previous, drop->m_next));
  }
  return true;
}

std::ptrdiff_t AssetsPanel::find_next(const std::vector<NodeId>& order,
    std::ptrdiff_t pivot, int key) const {
  if(key == Qt::Key_Left || !m_is_grid && key == Qt::Key_Up) {
    return pivot - 1;
  } else if(key == Qt::Key_Right || !m_is_grid) {
    return pivot + 1;
  }
  auto positions = std::vector<QPoint>();
  auto& components = m_document->get_resources().m_components;
  for(auto& id : order) {
    auto row = static_cast<QWidget*>(nullptr);
    if(auto entry = m_asset_rows.find(id); entry != m_asset_rows.end()) {
      row = entry->second;
    }
    for(auto& entry : m_component_rows) {
      if(auto component = components.find(entry.first);
          component != components.end() && component->second.m_master == id) {
        row = entry.second;
      }
    }
    positions.push_back(row ? row->mapTo(m_content, QPoint(0, 0)) : QPoint());
  }
  auto& from = positions[pivot];
  auto next = std::ptrdiff_t(-1);
  if(key == Qt::Key_Up) {
    for(auto i = pivot - 1; i >= 0; --i) {
      if(next != -1 && positions[i].x() < from.x()) {
        break;
      }
      if(positions[i].y() < from.y()) {
        next = i;
        if(positions[i].x() == from.x()) {
          break;
        }
      }
    }
    return next;
  }
  auto row = from.y();
  for(auto i = pivot + 1; i < std::ssize(positions); ++i) {
    if(next != -1 && positions[i].y() > row && row > from.y()) {
      break;
    }
    if(positions[i].y() > from.y()) {
      next = i;
      row = positions[i].y();
      if(positions[i].x() == from.x()) {
        break;
      }
    }
  }
  return next == -1 ? std::ssize(order) : next;
}

void AssetsPanel::reorder_selection(int key) {
  auto is_forward = key == Qt::Key_Down || key == Qt::Key_Right;
  if(!m_document || m_selected.empty()) {
    return;
  }
  auto& resources = m_document->get_resources();
  auto order = get_view_order();
  auto index = [&] (const NodeId& id) {
    return std::ranges::find(order, id) - order.begin();
  };
  auto selected = std::vector<std::ptrdiff_t>();
  for(auto& id : m_selected) {
    if(auto i = index(id); i != std::ssize(order)) {
      selected.push_back(i);
    }
  }
  if(selected.empty()) {
    return;
  }
  std::ranges::sort(selected);
  auto next = find_next(order,
    is_forward ? selected.back() : selected.front(), key);
  if(next < 0 || next >= std::ssize(order)) {
    return;
  }
  auto previous = NodeId();
  auto following = NodeId();
  if(is_forward) {
    previous = order[next];
    if(next + 1 < std::ssize(order)) {
      following = order[next + 1];
    }
  } else {
    following = order[next];
    if(next > 0) {
      previous = order[next - 1];
    }
  }
  auto section = find_section(resources, m_selected.front());
  auto& anchor = is_forward ? previous : following;
  auto group = find_asset_group(resources, anchor);
  if(find_section(resources, anchor) != section) {
    return;
  }
  auto in_group = [&] (const NodeId& id) {
    return !id.is_nil() && find_asset_group(resources, id) == group &&
      !std::ranges::contains(m_selected, id) ? id : NodeId();
  };
  auto moved = std::vector<NodeId>();
  for(auto i : selected) {
    moved.push_back(order[i]);
  }
  run(std::make_unique<ReorderAssetsCommand>(std::move(moved), group,
    in_group(previous), in_group(following)));
}

void AssetsPanel::resizeEvent(QResizeEvent* event) {
  QWidget::resizeEvent(event);
  if(is_recent_searches_shown()) {
    auto top = m_search->mapTo(this, QPoint(0, m_search->height())).y() +
      RECENT_SEARCH_OFFSET;
    m_recent->setGeometry(0, top, width(), height() - top);
  }
}

void AssetsPanel::hide_recent_searches() {
  if(m_recent) {
    m_recent->hide();
  }
}

QStringList AssetsPanel::get_tooltip(const NodeId& asset) const {
  auto lines = QStringList();
  if(!m_document) {
    return lines;
  }
  auto add = [&] (const QString& line) {
    if(!line.isEmpty()) {
      lines.push_back(line);
    }
  };
  auto path = get_detail(asset).second;
  auto group = path.isEmpty() ? QString() :
    shorten_group_path(path, QFontMetrics(QToolTip::font()), TOOLTIP_WIDTH);
  auto& resources = m_document->get_resources();
  for(auto& swatch : resources.m_swatches) {
    if(swatch.m_id != asset) {
      continue;
    }
    auto name = QString::fromStdString(swatch.m_name);
    if(!swatch.m_gradient.empty()) {
      add(name);
      add(group);
      if(swatch.m_gradient_kind == SwatchGradient::LINEAR) {
        add(translate("assets", "Linear"));
      } else if(swatch.m_gradient_kind == SwatchGradient::RADIAL) {
        add(translate("assets", "Radial"));
      }
      return lines;
    }
    auto hex = to_hex(swatch.m_color);
    if(name != hex) {
      add(name);
    }
    add(hex);
    add(group);
    add(QString("R%1 G%2 B%3").arg(to_byte(swatch.m_color.m_red)).arg(
      to_byte(swatch.m_color.m_green)).arg(to_byte(swatch.m_color.m_blue)));
    add(translate("assets", "Opacity:") + QString(" %1%").arg(
      std::lround(swatch.m_color.m_alpha * 100)));
    return lines;
  }
  for(auto& style : resources.m_character_styles) {
    if(style.m_id != asset) {
      continue;
    }
    add(QString::fromStdString(style.m_name));
    add(group);
    for(auto& property : get_style_properties(style)) {
      add(property);
    }
    auto& font = style.m_style.m_font;
    if(std::ranges::any_of(m_missing_fonts, [&] (const auto& missing) {
        return missing.m_family == font.m_family &&
          missing.m_style == font.m_style;
      })) {
      add(translate("assets", "You do not have the required font"));
    }
    return lines;
  }
  for(auto& component : resources.m_components) {
    if(component.second.m_master != asset) {
      continue;
    }
    add(QString::fromStdString(component.second.m_name));
    add(group);
    auto count = count_canvas_instances(*m_document, component.first);
    if(count == 0) {
      add(translate("assets", "No instances on canvas"));
    } else if(count == 1) {
      add(translate("assets", "1 instance"));
    } else {
      add(translate("assets", "%1 instances").arg(count));
    }
    return lines;
  }
  return lines;
}

std::pair<QString, QStringList> AssetsPanel::get_detail(
    const NodeId& asset) const {
  if(!m_document) {
    return {};
  }
  auto& resources = m_document->get_resources();
  auto section = find_section(resources, asset);
  auto names = QStringList();
  auto depth = 0;
  for(auto group = find_asset_group(resources, asset);
      group != section && depth != MAXIMUM_DEPTH; ++depth) {
    auto entry = std::find_if(resources.m_asset_groups.begin(),
      resources.m_asset_groups.end(), [&] (const auto& candidate) {
        return candidate.m_id == group;
      });
    if(entry == resources.m_asset_groups.end()) {
      break;
    }
    names.push_front(QString::fromStdString(entry->m_name));
    group = entry->m_parent;
  }
  auto details = QStringList();
  for(auto& style : resources.m_character_styles) {
    if(style.m_id == asset) {
      details = get_style_properties(style);
    }
  }
  return std::pair(details.join(DETAIL_SEPARATOR), names);
}

void AssetsPanel::add_search_result_header(int count) {
  auto text = count == 1 ? translate("assets", "1 result from document") :
    translate("assets", "%1 results from document").arg(count);
  auto header = new QLabel(text.toUpper());
  header->setObjectName("assets_heading");
  header->setContentsMargins(12, 7, 12, 12);
  m_content_layout->insertWidget(0, header);
}

void AssetsPanel::add_no_result() {
  auto view = new QWidget();
  view->setObjectName("no_search_result");
  auto layout = new QVBoxLayout(view);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  auto header = new QLabel(
    translate("assets", "%1 results from document").arg(0).toUpper());
  header->setObjectName("assets_heading");
  header->setContentsMargins(12, 12, 12, 12);
  layout->addWidget(header);
  auto info = new QWidget();
  auto info_layout = new QVBoxLayout(info);
  info_layout->setContentsMargins(24, 24, 24, 0);
  info_layout->setSpacing(6);
  auto illustration = new QLabel();
  illustration->setAlignment(Qt::AlignCenter);
  illustration->setPixmap(make_icon(Glyph::SEARCH, Colors::SECONDARY_TEXT).
    pixmap(NO_RESULT_ICON_SIZE, NO_RESULT_ICON_SIZE));
  info_layout->addWidget(illustration);
  auto title = new QLabel(translate("assets", "No results found"));
  title->setObjectName("empty_title");
  title->setAlignment(Qt::AlignCenter);
  info_layout->addWidget(title);
  auto body = new QLabel(translate("assets",
    "Try adjusting your search options to find what you're looking for."));
  body->setObjectName("empty_message");
  body->setAlignment(Qt::AlignCenter);
  body->setWordWrap(true);
  info_layout->addWidget(body);
  info_layout->addSpacing(6);
  if(m_filter.is_active()) {
    auto clear = new QToolButton();
    clear->setObjectName("clear_filters_link");
    clear->setText(translate("assets", "Clear filters"));
    clear->setAutoRaise(true);
    clear->setFocusPolicy(Qt::NoFocus);
    clear->setCursor(Qt::PointingHandCursor);
    QObject::connect(clear, &QToolButton::clicked, this, [this] {
      set_filter(AssetFilter());
    });
    info_layout->addWidget(clear, 0, Qt::AlignHCenter);
  } else {
    auto link = new QLabel(QString("<u>%1</u>").arg(
      translate("assets", "Search all libraries")));
    link->setObjectName("empty_link");
    link->setAlignment(Qt::AlignCenter);
    link->setEnabled(false);
    info_layout->addWidget(link);
  }
  layout->addWidget(info);
  m_content_layout->addWidget(view);
}

void AssetsPanel::attach(Document* document) {
  m_subscription.release();
  if(document != m_document) {
    m_search_text.clear();
    m_search->clear();
    m_found = std::nullopt;
    m_recent_timer.stop();
    hide_recent_searches();
    update_search_controls();
  }
  m_document = document;
  m_thumbnails.clear();
  m_pending.clear();
  m_missing_font_timer.stop();
  m_missing_fonts.clear();
  if(m_document) {
    m_missing_fonts = find_missing_fonts(*m_document, m_font_styles);
    m_subscription = m_document->subscribe([this] (const auto& changes) {
      invalidate_thumbnails(changes);
      m_action_timer.start();
      if(!m_missing_font_timer.isActive() && is_text_changed(changes)) {
        m_missing_font_timer.start();
      }
      if(!changes.m_components.empty() || !changes.m_swatches.empty() ||
          !changes.m_character_styles.empty() ||
          changes.m_is_asset_group_changed) {
        rebuild();
      }
    });
  }
}

void AssetsPanel::update_actions() {
  if(!m_actions || !m_editor || !isVisible()) {
    return;
  }
  for(auto section : {AssetSection::COLORS, AssetSection::CHARACTER_STYLES}) {
    auto name = get_add_action(section).first;
    if(m_actions->find(name)) {
      m_actions->validate(std::string_view(name));
    }
  }
}

void AssetsPanel::rebuild() {
  m_action_timer.start();
  for(auto& entries : m_entries) {
    entries.clear();
  }
  for(auto& names : m_group_names) {
    names.clear();
  }
  m_components.clear();
  m_swatches.clear();
  m_character_styles.clear();
  m_asset_rows.clear();
  m_group_rows.clear();
  m_thumbnail_labels.clear();
  m_component_rows.clear();
  for(auto content : {m_content_layout, m_missing_layout}) {
    while(auto item = content->takeAt(0)) {
      if(auto widget = item->widget()) {
        widget->deleteLater();
      }
      delete item;
    }
  }
  if(m_document) {
    auto& resources = m_document->get_resources();
    std::erase_if(m_selected, [&] (const auto& id) {
      return find_section(resources, id).empty();
    });
  }
  if(m_found && m_found->empty()) {
    find_assets();
  }
  if(!m_found) {
    add_missing_fonts();
  }
  add_section(AssetSection::COLORS, "Colors");
  add_section(AssetSection::CHARACTER_STYLES, "Character Styles");
  add_section(AssetSection::COMPONENTS, "Components");
  add_section(AssetSection::VIDEOS, "Videos");
  update_selection();
  auto count = 0;
  for(auto& entries : m_entries) {
    count += static_cast<int>(entries.size());
  }
  m_is_empty_shown = !m_found && !m_filter.is_active() && count == 0;
  m_is_no_result_shown = m_found && count == 0;
  if(m_is_no_result_shown) {
    add_no_result();
  } else if(m_found) {
    add_search_result_header(count);
    auto message = new QWidget();
    auto message_layout = new QVBoxLayout(message);
    message_layout->setContentsMargins(24, 36, 24, 36);
    message_layout->setSpacing(4);
    auto prompt = new QLabel(
      translate("assets", "Can't find what you're looking for?"));
    prompt->setObjectName("empty_message");
    prompt->setAlignment(Qt::AlignCenter);
    message_layout->addWidget(prompt);
    auto link = new QLabel(
      QString("<u>%1</u>").arg(translate("assets", "Search all libraries")));
    link->setObjectName("empty_link");
    link->setAlignment(Qt::AlignCenter);
    link->setEnabled(false);
    message_layout->addWidget(link);
    m_content_layout->addWidget(message);
  }
  if(m_is_empty_shown) {
    auto invitation = new QWidget();
    auto layout = new QVBoxLayout(invitation);
    layout->setContentsMargins(24, EMPTY_TOP, 24, 0);
    layout->setSpacing(0);
    layout->addWidget(new EmptyIllustration(), 0, Qt::AlignHCenter);
    layout->addSpacing(EMPTY_MESSAGE_GAP);
    auto message = new QLabel(QString(
      "<p style=\"line-height: %1%\">%2</p>").arg(EMPTY_LINE_HEIGHT).arg(
        translate("assets", "Add your styles and components, or use "
          "elements from existing libraries.").toHtmlEscaped()));
    message->setObjectName("empty_message");
    message->setAlignment(Qt::AlignCenter);
    message->setWordWrap(true);
    layout->addWidget(message);
    layout->addSpacing(EMPTY_LINK_GAP);
    auto link = new QLabel(
      QString("<u>%1</u>").arg(translate("assets", "View libraries")));
    link->setObjectName("empty_link");
    link->setAlignment(Qt::AlignCenter);
    link->setEnabled(false);
    layout->addWidget(link);
    m_content_layout->addWidget(invitation);
  }
  m_content_layout->addStretch(1);
  if(!m_pending.empty()) {
    m_thumbnail_timer.start();
  }
  update_filter_button();
}

void AssetsPanel::add_missing_fonts() {
  if(m_missing_fonts.empty()) {
    return;
  }
  auto section = new QWidget();
  section->setObjectName("missing_fonts");
  auto layout = new QVBoxLayout(section);
  layout->setContentsMargins(0, MISSING_TOP, 0, 0);
  layout->setSpacing(0);
  auto header = new MissingFontsHeader(translate("assets",
    "Missing Fonts (%1)").arg(m_missing_fonts.size()),
    m_is_missing_fonts_collapsed);
  header->m_toggle = [this] {
    QTimer::singleShot(0, this, [this] {
      set_missing_fonts_collapsed(!m_is_missing_fonts_collapsed);
    });
  };
  layout->addWidget(header);
  if(!m_is_missing_fonts_collapsed) {
    auto rows = new QWidget();
    rows->setObjectName("missing_fonts_rows");
    auto rows_layout = new QVBoxLayout(rows);
    rows_layout->setContentsMargins(0, 0, 0, 0);
    rows_layout->setSpacing(0);
    for(auto& font : m_missing_fonts) {
      auto row = new MissingFontRow(get_missing_font_label(font));
      row->m_menu = [this, font] (QWidget* parent) {
        return make_missing_font_menu(font, parent);
      };
      rows_layout->addWidget(row);
    }
    auto scroll = new QScrollArea();
    scroll->setObjectName("missing_fonts_scroll");
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(rows);
    auto content =
      MISSING_ROW_HEIGHT * static_cast<int>(m_missing_fonts.size());
    auto limit = std::max(static_cast<int>(height() * MISSING_ROWS_SHARE),
      MISSING_ROW_HEIGHT);
    scroll->setFixedHeight(std::min(content, limit));
    layout->addWidget(scroll);
    auto footer = new QFrame();
    footer->setObjectName("missing_fonts_footer");
    footer->setFixedHeight(MISSING_FOOTER);
    auto line = new QFrame(footer);
    line->setGeometry(0, 0, QWIDGETSIZE_MAX, 3);
    line->setAutoFillBackground(true);
    auto palette = line->palette();
    palette.setColor(QPalette::Window, content > scroll->height() ?
      MISSING_SCROLL_LINE : Colors::PANEL);
    line->setPalette(palette);
    layout->addWidget(footer);
  }
  m_missing_layout->addWidget(section);
}

void AssetsPanel::add_section(AssetSection section, const QString& title) {
  if(!is_listed(section)) {
    return;
  }
  auto listed = m_entries[static_cast<int>(section)].size();
  auto gap = SECTION_GAP;
  if(m_content_layout->count() == 0 && m_missing_layout->count() != 0) {
    gap -= MISSING_TOP;
  }
  auto header = new SectionHeader(gap);
  if(section == AssetSection::COLORS) {
    header->setProperty("asset_group", QString::fromStdString(COLOR_SECTION));
  } else if(section == AssetSection::CHARACTER_STYLES) {
    header->setProperty("asset_group",
      QString::fromStdString(CHARACTER_STYLE_SECTION));
  } else if(section == AssetSection::COMPONENTS) {
    header->setProperty("asset_group",
      QString::fromStdString(COMPONENT_SECTION));
  }
  auto header_layout = new QHBoxLayout(header);
  header_layout->setContentsMargins(SECTION_LEFT, gap, SECTION_RIGHT, 0);
  header_layout->setSpacing(4);
  auto toggle = new QToolButton();
  toggle->setObjectName("section_toggle");
  toggle->setAutoRaise(true);
  toggle->setCheckable(true);
  toggle->setChecked(true);
  toggle->setFocusPolicy(Qt::NoFocus);
  toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  toggle->setIcon(make_chevron_icon(true));
  toggle->setIconSize(QSize(TOGGLE_SIZE, TOGGLE_SIZE));
  toggle->setFixedHeight(SECTION_HEIGHT);
  toggle->setText(translate("assets", title));
  header_layout->addWidget(toggle, 1, Qt::AlignLeft);
  auto add = make_tool_button(Glyph::PLUS, "Add");
  add->setFixedHeight(ADD_HEIGHT);
  add->setEnabled(false);
  auto [name, tip] = get_add_action(section);
  auto action = m_actions && name ? m_actions->find(name) : nullptr;
  if(m_editor && !m_found && action) {
    add->setToolTip(translate("assets", tip).arg(
      to_xd_tool_tip_shortcut_text(action->shortcut())));
    add->setAccessibleName(add->toolTip());
    add->setEnabled(action->isEnabled());
    QObject::connect(action, &QAction::changed, add, [=] {
      add->setEnabled(action->isEnabled());
    });
    QObject::connect(add, &QToolButton::clicked, action, [=] {
      action->trigger();
    });
  } else if(m_editor && !m_found && section == AssetSection::COLORS) {
    add->setToolTip(translate("assets", "Add Color"));
    add->setAccessibleName(add->toolTip());
    add->setEnabled(true);
    QObject::connect(add, &QToolButton::clicked, this, [this] {
      add_colors();
    });
  } else if(m_editor && !m_found &&
      section == AssetSection::CHARACTER_STYLES) {
    add->setToolTip(translate("assets", "Add Character Style"));
    add->setAccessibleName(add->toolTip());
    add->setEnabled(true);
    QObject::connect(add, &QToolButton::clicked, this, [this] {
      add_character_styles();
    });
  }
  header_layout->addWidget(add, 0, Qt::AlignTop);
  auto rows = new QWidget();
  auto rows_layout = new QVBoxLayout(rows);
  rows_layout->setContentsMargins(0, 0, 0, 0);
  rows_layout->setSpacing(0);
  if(m_document && section != AssetSection::VIDEOS) {
    add_entries(section, get_section_id(section), *rows_layout, 0);
  }
  if((m_found || m_filter.is_active()) &&
      m_entries[static_cast<int>(section)].size() == listed) {
    delete header;
    delete rows;
    return;
  }
  m_content_layout->addWidget(header);
  m_content_layout->addWidget(rows);
  QObject::connect(toggle, &QToolButton::toggled, rows, [=] (bool is_open) {
    rows->setVisible(is_open);
    toggle->setIcon(make_chevron_icon(is_open));
  });
}

void AssetsPanel::start_component_rename(const ComponentId& component) {
  auto row = m_component_rows.find(component);
  if(row == m_component_rows.end() || !row->second) {
    return;
  }
  auto label = row->second->findChild<QLabel*>("asset_label");
  if(!label) {
    return;
  }
  auto field = new QLineEdit(label->text(), row->second);
  field->setObjectName("asset_rename");
  field->setGeometry(get_rename_geometry(*row->second, *label));
  field->selectAll();
  field->show();
  field->setFocus();
  QObject::connect(field, &QLineEdit::editingFinished, this,
    [this, component, field = QPointer<QLineEdit>(field)] {
      if(!field) {
        return;
      }
      auto text = field->text();
      field->deleteLater();
      rename_component(component, text);
    });
}

QWidget* AssetsPanel::make_component_row(const Component& component) {
  auto row = new ComponentRow(*this, component.m_id);
  auto id = component.m_id;
  row->m_double_click = [this, id] {
    if(m_editor && m_document && !is_linked(*m_document, id)) {
      start_component_rename(id);
    }
  };
  auto master = component.m_master;
  row->m_tooltip = [this, master] {
    return get_tooltip(master).join(QChar('\n'));
  };
  row->m_click = [this, master] (Qt::KeyboardModifiers modifiers) {
    click_asset(master, modifiers);
  };
  row->m_assets = [this, master] {
    return get_drag_data(master);
  };
  row->m_menu = [this, id, master] (QWidget* parent) {
    if(m_selected.size() > 1 && std::ranges::contains(m_selected, master)) {
      return make_selection_menu(parent);
    }
    m_selected = {master};
    update_selection();
    return make_component_menu(id, parent);
  };
  auto thumbnail = get_thumbnail(component.m_id);
  if(thumbnail.isNull()) {
    thumbnail = make_component_thumbnail();
    if(m_thumbnailer) {
      m_pending.insert(component.m_id);
    }
  }
  fill_row(*row, thumbnail, QString(),
    QString::fromStdString(component.m_name));
  row->setToolTip(row->m_tooltip());
  m_thumbnail_labels.emplace(component.m_id,
    row->findChild<QLabel*>("asset_thumbnail"));
  m_component_rows.emplace(component.m_id, row);
  return row;
}

void AssetsPanel::invalidate_thumbnails(const ChangeSet& changes) {
  if(!m_thumbnailer || m_thumbnails.empty()) {
    return;
  }
  auto masters = std::unordered_map<NodeId, ComponentId>();
  for(auto& component : m_document->get_resources().m_components) {
    masters.emplace(component.second.m_master, component.first);
  }
  auto ids = std::vector<NodeId>();
  for(auto& change : changes.m_modified) {
    ids.push_back(change.m_id);
  }
  ids.insert(ids.end(), changes.m_inserted.begin(), changes.m_inserted.end());
  ids.insert(ids.end(), changes.m_moved.begin(), changes.m_moved.end());
  for(auto& id : changes.m_components) {
    if(masters.contains(id) || m_document->get_resources().m_components.
        contains(id)) {
      m_thumbnails.erase(id);
      m_tiles.erase(id);
      m_pending.insert(id);
    }
  }
  if(ids.size() > MAXIMUM_CHECKED_CHANGES) {
    for(auto& entry : masters) {
      m_thumbnails.erase(entry.second);
      m_pending.insert(entry.second);
    }
  } else {
    for(auto& id : ids) {
      auto current = id;
      for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
        auto node = m_document->find(current);
        if(!node) {
          break;
        }
        if(node->m_parent.is_nil()) {
          if(auto master = masters.find(current); master != masters.end()) {
            m_thumbnails.erase(master->second);
            m_pending.insert(master->second);
          }
          break;
        }
        current = node->m_parent;
      }
    }
  }
  if(!m_pending.empty()) {
    m_thumbnail_timer.start();
  }
}

std::vector<SwatchId> AssetsPanel::get_swatches() const {
  return m_swatches;
}

std::vector<CharacterStyleId> AssetsPanel::get_character_styles() const {
  return m_character_styles;
}

void AssetsPanel::set_font_families(
    std::function<QStringList ()> families) {
  m_font_families = std::move(families);
}

ColorPicker& AssetsPanel::get_color_picker() {
  return *m_picker;
}

const std::shared_ptr<const DisplayConversion>&
    AssetsPanel::get_display_conversion() const {
  return m_conversion;
}

void AssetsPanel::set_display_conversion(
    std::shared_ptr<const DisplayConversion> conversion) {
  if(conversion == m_conversion) {
    return;
  }
  m_conversion = std::move(conversion);
  m_picker->set_display_conversion(m_conversion);
  if(m_style_editor) {
    m_style_editor->set_display_conversion(m_conversion);
  }
  rebuild();
}
bool AssetsPanel::add_colors() {
  if(!m_editor) {
    return false;
  }
  return run(make_add_colors_command(
    m_editor->get_document(), m_editor->get_selection().get_nodes()));
}

bool AssetsPanel::add_character_styles() {
  if(!m_editor) {
    return false;
  }
  return run(make_add_character_styles_command(
    m_editor->get_document(), m_editor->get_selection().get_nodes()));
}

bool AssetsPanel::apply_swatch(const SwatchId& swatch, bool is_border) {
  if(!m_editor) {
    return false;
  }
  auto& document = m_editor->get_document();
  auto& swatches = document.get_resources().m_swatches;
  auto entry = std::find_if(swatches.begin(), swatches.end(),
    [&] (const auto& candidate) {
      return candidate.m_id == swatch;
    });
  if(entry == swatches.end()) {
    return false;
  }
  auto& selection = m_editor->get_text_selection();
  if(selection.is_editing() && document.find(selection.get_node())) {
    if(is_border || !entry->m_gradient.empty()) {
      return false;
    }
    auto edit = TextStyleEdit();
    edit.m_color = entry->m_color;
    return run(make_text_style_command(document,
      std::vector{selection.get_node()}, &selection, std::move(edit),
      TextLayouter(), "Apply Color"));
  }
  auto nodes = get_editable(document, m_editor->get_selection().get_nodes());
  if(nodes.empty()) {
    return false;
  }
  auto modes = get_swatch_modes(document, nodes, *entry, false);
  if(is_border && !entry->m_gradient.empty()) {
    is_border = false;
  }
  if(is_border ? !modes.m_is_border : !modes.m_is_fill) {
    return false;
  }
  return run(std::make_unique<ApplySwatchCommand>(nodes, *entry, is_border));
}

bool AssetsPanel::apply_character_style(const CharacterStyleId& style) {
  if(!m_editor) {
    return false;
  }
  auto& document = m_editor->get_document();
  auto& selection = m_editor->get_text_selection();
  if(selection.is_editing() && document.find(selection.get_node())) {
    auto range = selection.get_range();
    if(range.m_start == range.m_end) {
      auto& styles = document.get_resources().m_character_styles;
      auto entry = std::find_if(styles.begin(), styles.end(),
        [&] (const auto& candidate) {
          return candidate.m_id == style;
        });
      if(entry == styles.end()) {
        return false;
      }
      selection.set_pending_style(entry->m_style);
      return true;
    }
    return run(std::make_unique<ApplyCharacterStyleCommand>(
      std::vector{selection.get_node()}, style, range));
  }
  auto nodes = get_editable(document, m_editor->get_selection().get_nodes());
  if(nodes.empty()) {
    return false;
  }
  return run(std::make_unique<ApplyCharacterStyleCommand>(nodes, style));
}

bool AssetsPanel::replace_swatch(const ColorSwatch& swatch) {
  if(!m_editor) {
    return false;
  }
  if(swatch.m_id != m_edited_swatch) {
    return run(std::make_unique<ReplaceSwatchCommand>(swatch));
  }
  auto& document = m_editor->get_document();
  auto is_undone =
    m_edit_version == document.get_version() && m_editor->undo();
  auto is_replaced = run(std::make_unique<ReplaceSwatchCommand>(swatch));
  m_edit_version.reset();
  if(is_replaced) {
    m_edit_version = document.get_version();
  }
  return is_replaced || is_undone;
}

bool AssetsPanel::replace_character_style(const CharacterStyle& style) {
  if(!m_editor) {
    return false;
  }
  return run(std::make_unique<ReplaceCharacterStyleCommand>(style),
    static_cast<bool>(m_style_editor));
}

bool AssetsPanel::rename_swatch(const SwatchId& swatch, const QString& name) {
  return run(std::make_unique<RenameSwatchCommand>(
    swatch, name.trimmed().toStdString()));
}

bool AssetsPanel::rename_character_style(
    const CharacterStyleId& style, const QString& name) {
  if(name.trimmed().isEmpty()) {
    return false;
  }
  return run(std::make_unique<RenameCharacterStyleCommand>(
    style, name.trimmed().toStdString()));
}
bool AssetsPanel::delete_swatch(const SwatchId& swatch) {
  return run(std::make_unique<RemoveSwatchCommand>(swatch));
}

bool AssetsPanel::delete_character_style(const CharacterStyleId& style) {
  return run(std::make_unique<RemoveCharacterStyleCommand>(style));
}

void AssetsPanel::edit_swatch(const SwatchId& swatch) {
  if(!m_editor || !m_document) {
    return;
  }
  auto& swatches = m_document->get_resources().m_swatches;
  auto entry = std::find_if(swatches.begin(), swatches.end(),
    [&] (const auto& candidate) {
      return candidate.m_id == swatch;
    });
  if(entry == swatches.end()) {
    return;
  }
  if(m_picker->isVisible()) {
    m_picker->hide();
  }
  m_editor->get_history().seal();
  m_edit_version.reset();
  m_picker->set_gradient_enabled(!entry->m_gradient.empty());
  m_picker->set_fill(make_swatch_fill(*entry));
  m_picker->set_swatches({});
  m_edited_swatch = swatch;
  auto row = m_asset_rows.find(swatch);
  auto anchor = QRect(mapToGlobal(QPoint(width(), 0)), QSize(1, height()));
  if(row != m_asset_rows.end() && row->second) {
    auto origin = row->second->mapToGlobal(QPoint(0, 0));
    anchor = QRect(QPoint(mapToGlobal(QPoint(width(), 0)).x() +
      m_picker->width() + 16, origin.y()), QSize(1, row->second->height()));
  }
  m_picker->popup(anchor);
}

void AssetsPanel::edit_character_style(const CharacterStyleId& style) {
  if(!m_editor || !m_document) {
    return;
  }
  auto& styles = m_document->get_resources().m_character_styles;
  auto entry = std::find_if(styles.begin(), styles.end(),
    [&] (const auto& candidate) {
      return candidate.m_id == style;
    });
  if(entry == styles.end()) {
    return;
  }
  if(m_style_editor) {
    m_style_editor->close();
  }
  m_editor->get_history().seal();
  auto families = m_font_families ? m_font_families() : QStringList();
  auto editor = new StyleEditor(*entry, families, m_font_styles,
    [this] (const CharacterStyle& style) {
      replace_character_style(style);
    }, [this] {
      if(m_editor) {
        m_editor->get_history().seal();
      }
    }, this);
  editor->set_display_conversion(m_conversion);
  editor->get_color_picker().set_model(m_picker->get_model());
  editor->get_color_picker().set_model_handler([this] (ColorModel model) {
    m_picker->apply_model(model);
  });
  m_style_editor = editor;
  editor->adjustSize();
  auto position = mapToGlobal(QPoint(width() + 8, 0));
  if(auto row = m_asset_rows.find(style);
      row != m_asset_rows.end() && row->second) {
    position.setY(row->second->mapToGlobal(QPoint(0, 0)).y());
  }
  if(auto screen = QGuiApplication::screenAt(position)) {
    auto available = screen->availableGeometry();
    position.setY(std::clamp(position.y(), available.top(),
      std::max(available.bottom() - editor->height(), available.top())));
  }
  editor->move(position);
  editor->show();
}

QMenu* AssetsPanel::make_swatch_menu(const SwatchId& swatch, QWidget* parent) {
  auto menu = new QMenu(parent);
  auto entry = static_cast<const ColorSwatch*>(nullptr);
  if(m_document) {
    for(auto& candidate : m_document->get_resources().m_swatches) {
      if(candidate.m_id == swatch) {
        entry = &candidate;
      }
    }
  }
  auto modes = SwatchModes();
  if(m_editor && entry) {
    auto& document = m_editor->get_document();
    modes = get_swatch_modes(document,
      get_editable(document, m_editor->get_selection().get_nodes()), *entry,
      m_editor->get_text_selection().is_editing());
  }
  auto add_apply = [&] (const char* label, bool is_border) {
    auto apply = menu->addAction(translate("assets", label));
    QObject::connect(apply, &QAction::triggered, this,
      [this, swatch, is_border] {
        apply_swatch(swatch, is_border);
      });
  };
  if(!entry || entry->m_gradient.empty()) {
    if(modes.m_is_fill) {
      add_apply("Apply fill color", false);
    }
    if(modes.m_is_border) {
      add_apply("Apply border color", true);
    }
    auto color = entry ? to_hex(entry->m_color) : QString();
    auto copy = menu->addAction(translate("assets", "Copy %1").arg(color));
    QObject::connect(copy, &QAction::triggered, this, [color] {
      if(auto clipboard = QGuiApplication::clipboard()) {
        clipboard->setText(color);
      }
    });
  } else if(modes.m_is_fill) {
    add_apply("Apply gradient", false);
  }
  auto edit = menu->addAction(translate("assets", "Edit"));
  edit->setEnabled(static_cast<bool>(m_editor));
  QObject::connect(edit, &QAction::triggered, this, [this, swatch] {
    edit_swatch(swatch);
  });
  menu->addSeparator();
  auto highlight = menu->addAction(translate("assets", "Highlight on canvas"));
  highlight->setEnabled(static_cast<bool>(m_editor));
  QObject::connect(highlight, &QAction::triggered, this, [this, swatch] {
    highlight_instances(swatch);
  });
  menu->addSeparator();
  auto group = menu->addAction(translate("assets", "New group from element"));
  group->setEnabled(static_cast<bool>(m_editor));
  QObject::connect(group, &QAction::triggered, this, [this, swatch] {
    group_assets({swatch});
  });
  menu->addSeparator();
  add_move_menu(*menu, "Move to...", {swatch});
  menu->addSeparator();
  auto rename = menu->addAction(translate("assets", "Rename"));
  rename->setEnabled(static_cast<bool>(m_editor));
  QObject::connect(rename, &QAction::triggered, this, [this, swatch] {
    start_rename(swatch, [this, swatch] (const QString& name) {
      rename_swatch(swatch, name);
    });
  });
  auto remove = menu->addAction(translate("assets", "Delete"));
  remove->setEnabled(static_cast<bool>(m_editor));
  QObject::connect(remove, &QAction::triggered, this, [this, swatch] {
    delete_swatch(swatch);
  });
  return menu;
}

QMenu* AssetsPanel::make_character_style_menu(
    const CharacterStyleId& style, QWidget* parent) {
  auto menu = new QMenu(parent);
  auto remove_font = menu->addAction(translate("assets", "Remove font"));
  remove_font->setEnabled(false);
  menu->addSeparator();
  auto edit = menu->addAction(translate("assets", "Edit"));
  edit->setEnabled(static_cast<bool>(m_editor));
  QObject::connect(edit, &QAction::triggered, this, [this, style] {
    edit_character_style(style);
  });
  menu->addSeparator();
  auto highlight = menu->addAction(translate("assets", "Highlight on canvas"));
  highlight->setEnabled(static_cast<bool>(m_editor));
  QObject::connect(highlight, &QAction::triggered, this, [this, style] {
    highlight_instances(style);
  });
  menu->addSeparator();
  auto group = menu->addAction(translate("assets", "New group from element"));
  group->setEnabled(static_cast<bool>(m_editor));
  QObject::connect(group, &QAction::triggered, this, [this, style] {
    group_assets({style});
  });
  menu->addSeparator();
  add_move_menu(*menu, "Move to...", {style});
  menu->addSeparator();
  auto rename = menu->addAction(translate("assets", "Rename"));
  rename->setEnabled(static_cast<bool>(m_editor));
  QObject::connect(rename, &QAction::triggered, this, [this, style] {
    start_rename(style, [this, style] (const QString& name) {
      rename_character_style(style, name);
    });
  });
  auto remove = menu->addAction(translate("assets", "Delete"));
  remove->setEnabled(static_cast<bool>(m_editor));
  QObject::connect(remove, &QAction::triggered, this, [this, style] {
    delete_character_style(style);
  });
  return menu;
}

void AssetsPanel::reveal_swatch(const SwatchId& swatch) {
  highlight({swatch});
}

void AssetsPanel::reveal_character_style(const CharacterStyleId& style) {
  highlight({style});
}

void AssetsPanel::reveal_assets(const std::vector<NodeId>& assets) {
  highlight(assets);
}

QWidget* AssetsPanel::make_swatch_row(const ColorSwatch& swatch) {
  auto row = new AssetRow();
  fill_row(*row, make_swatch_thumbnail(swatch, m_conversion.get()), QString(),
    get_swatch_label(swatch));
  row->layout()->setSpacing(COLOR_LABEL_GAP);
  auto id = swatch.m_id;
  row->m_tooltip = [this, id] {
    return get_tooltip(id).join(QChar('\n'));
  };
  row->setToolTip(row->m_tooltip());
  row->m_click = [this, id] (Qt::KeyboardModifiers modifiers) {
    click_asset(id, modifiers);
  };
  row->m_drag = [this, id, row] {
    start_asset_drag(id, *row);
  };
  row->m_double_click = [this, id] {
    start_rename(id, [this, id] (const QString& name) {
      rename_swatch(id, name);
    });
  };
  row->m_menu = [this, id] (QWidget* parent) {
    return make_asset_menu(id, parent);
  };
  m_asset_rows.emplace(id, row);
  return row;
}

QWidget* AssetsPanel::make_character_style_row(const CharacterStyle& style) {
  auto row = new AssetRow();
  fill_row(*row, QPixmap(), "Ag", get_character_style_label(style));
  if(auto preview = row->findChild<QLabel*>("character_style_preview")) {
    auto font = preview->font();
    font.setFamily(QString::fromStdString(style.m_style.m_font.m_family));
    preview->setFont(font);
  }
  auto id = style.m_id;
  row->m_tooltip = [this, id] {
    return get_tooltip(id).join(QChar('\n'));
  };
  row->setToolTip(row->m_tooltip());
  row->m_click = [this, id] (Qt::KeyboardModifiers modifiers) {
    click_asset(id, modifiers);
  };
  row->m_drag = [this, id, row] {
    start_asset_drag(id, *row);
  };
  row->m_double_click = [this, id] {
    start_rename(id, [this, id] (const QString& name) {
      rename_character_style(id, name);
    });
  };
  row->m_menu = [this, id] (QWidget* parent) {
    return make_asset_menu(id, parent);
  };
  m_asset_rows.emplace(id, row);
  return row;
}

void AssetsPanel::start_rename(
    const NodeId& id, std::function<void (QString)> done) {
  auto row = m_asset_rows.find(id);
  if(row == m_asset_rows.end() || !row->second) {
    return;
  }
  auto label = row->second->findChild<QLabel*>("asset_label");
  if(!label) {
    return;
  }
  auto field = new QLineEdit(label->text(), row->second);
  field->setObjectName("asset_rename");
  field->setGeometry(get_rename_geometry(*row->second, *label));
  field->selectAll();
  field->show();
  field->setFocus();
  QObject::connect(field, &QLineEdit::editingFinished, this,
    [field = QPointer<QLineEdit>(field), done = std::move(done)] {
      if(!field) {
        return;
      }
      auto text = field->text();
      field->deleteLater();
      done(text);
    });
}

void AssetsPanel::highlight(const std::vector<NodeId>& ids) {
  m_selected = ids;
  update_selection();
  for(auto& row : m_component_rows) {
    if(row.second) {
      set_highlighted(*row.second, std::ranges::contains(ids, row.first));
    }
  }
  if(ids.empty()) {
    return;
  }
  auto row = m_asset_rows.find(ids.front());
  if(row == m_asset_rows.end() || !row->second) {
    return;
  }
  if(auto scroll = findChild<QScrollArea*>("assets_scroll")) {
    scroll->ensureWidgetVisible(row->second);
  }
}

void AssetsPanel::set_font_styles(
    std::function<QStringList (const QString& family)> styles) {
  m_font_styles = std::move(styles);
  update_missing_fonts();
}

const std::vector<MissingFont>& AssetsPanel::get_missing_fonts() const {
  return m_missing_fonts;
}

bool AssetsPanel::is_missing_fonts_collapsed() const {
  return m_is_missing_fonts_collapsed;
}

void AssetsPanel::set_missing_fonts_collapsed(bool is_collapsed) {
  if(is_collapsed == m_is_missing_fonts_collapsed) {
    return;
  }
  m_is_missing_fonts_collapsed = is_collapsed;
  rebuild();
}

void AssetsPanel::set_missing_font_delay(std::chrono::milliseconds delay) {
  m_missing_font_timer.setInterval(delay);
}

void AssetsPanel::update_missing_fonts() {
  m_missing_font_timer.stop();
  auto fonts = std::vector<MissingFont>();
  if(m_document) {
    fonts = find_missing_fonts(*m_document, m_font_styles);
  }
  if(fonts == m_missing_fonts) {
    return;
  }
  m_missing_fonts = std::move(fonts);
  rebuild();
}

QMenu* AssetsPanel::make_missing_font_menu(
    const MissingFont& font, QWidget* parent) {
  auto menu = new QMenu(parent);
  auto replace = menu->addAction(translate("assets", "Replace font"));
  replace->setEnabled(m_editor && font.m_unlinked_instances > 0);
  QObject::connect(replace, &QAction::triggered, this, [this, font] {
    edit_missing_font(font);
  });
  auto highlight = menu->addAction(translate("assets", "Highlight on canvas"));
  highlight->setEnabled(m_editor != nullptr);
  QObject::connect(highlight, &QAction::triggered, this, [this, font] {
    highlight_missing_font(font);
  });
  return menu;
}

bool AssetsPanel::highlight_missing_font(const MissingFont& font) {
  if(!m_editor) {
    return false;
  }
  auto& document = m_editor->get_document();
  auto users = std::vector<NodeId>();
  for(auto& id : document.get_canvas()) {
    collect_font_users(document, id, font, users);
  }
  if(users.empty()) {
    if(m_highlight_handler) {
      m_highlight_handler({});
    }
    return false;
  }
  m_editor->get_selection().clear();
  if(m_highlight_handler) {
    m_highlight_handler(users);
  }
  return true;
}

bool AssetsPanel::replace_missing_font(const MissingFont& font,
    const std::string& family, const std::string& style) {
  return run(std::make_unique<ReplaceFontCommand>(font, family, style));
}

void AssetsPanel::edit_missing_font(const MissingFont& font) {
  if(!m_editor || m_font_editor) {
    return;
  }
  auto row = static_cast<QWidget*>(nullptr);
  for(auto candidate : findChildren<QWidget*>("missing_font_row")) {
    if(auto missing = dynamic_cast<MissingFontRow*>(candidate);
        missing && missing->get_label() == get_missing_font_label(font)) {
      row = candidate;
    }
  }
  auto is_replaced = std::make_shared<bool>(false);
  auto replacer = new FontReplacer(font,
    m_font_families ? m_font_families() : QStringList(), m_font_styles,
    [this, font, is_replaced] (const QString& family, const QString& style) {
      if(*is_replaced) {
        m_editor->undo();
      }
      *is_replaced = replace_missing_font(
        font, family.toStdString(), style.toStdString());
    },
    [this, is_replaced] (bool is_confirmed) {
      if(*is_replaced && !is_confirmed && m_editor) {
        m_editor->undo();
      }
      if(m_editor) {
        m_editor->get_history().seal();
      }
      update_missing_fonts();
    }, this);
  m_font_editor = replacer;
  auto anchor = row ? row : static_cast<QWidget*>(this);
  replacer->place(QRect(mapToGlobal(QPoint(0, 0)), size()),
    anchor->mapToGlobal(QPoint(0, anchor->height() / 2)));
  replacer->show();
}

void AssetsPanel::set_highlight_handler(
    std::function<void (const std::vector<NodeId>& nodes)> handler) {
  m_highlight_handler = std::move(handler);
}

void AssetsPanel::set_message_handler(
    std::function<void (const QString& message)> handler) {
  m_message_handler = std::move(handler);
}

const std::vector<NodeId>& AssetsPanel::get_selected_assets() const {
  return m_selected;
}

void AssetsPanel::set_selected_assets(std::vector<NodeId> assets) {
  m_selected = std::move(assets);
  update_selection();
}

bool AssetsPanel::highlight_instances(const NodeId& asset) {
  if(!m_editor) {
    return false;
  }
  auto& document = m_editor->get_document();
  auto& resources = document.get_resources();
  auto instances = std::vector<NodeId>();
  auto message = QString();
  for(auto& swatch : resources.m_swatches) {
    if(swatch.m_id == asset) {
      instances = find_swatch_instances(document, swatch);
      message = translate("assets", "0 objects use this color");
    }
  }
  for(auto& style : resources.m_character_styles) {
    if(style.m_id == asset) {
      instances = find_character_style_instances(document, style);
      message = translate("assets", "0 objects use this character style");
    }
  }
  if(instances.empty()) {
    if(m_highlight_handler) {
      m_highlight_handler({});
    }
    if(m_message_handler && !message.isEmpty()) {
      m_message_handler(message);
    }
    return false;
  }
  m_editor->get_selection().clear();
  if(m_highlight_handler) {
    m_highlight_handler(instances);
  }
  return true;
}

std::string AssetsPanel::group_assets(const std::vector<NodeId>& assets) {
  if(!m_editor || assets.empty()) {
    return std::string();
  }
  auto ordered = std::vector<NodeId>();
  for(auto& id : m_swatches) {
    if(std::find(assets.begin(), assets.end(), id) != assets.end()) {
      ordered.push_back(id);
    }
  }
  for(auto& id : m_character_styles) {
    if(std::find(assets.begin(), assets.end(), id) != assets.end()) {
      ordered.push_back(id);
    }
  }
  if(ordered.size() != assets.size()) {
    ordered = assets;
  }
  auto command = std::make_unique<GroupAssetsCommand>(ordered);
  auto group = command->get_group();
  if(!run(std::move(command))) {
    return std::string();
  }
  start_group_rename(group);
  return group;
}

bool AssetsPanel::move_assets(
    const std::vector<NodeId>& assets, const std::string& group) {
  return run(std::make_unique<MoveAssetsCommand>(assets, group));
}

bool AssetsPanel::rename_group(const std::string& group, const QString& name) {
  if(name.trimmed().isEmpty()) {
    return false;
  }
  return run(std::make_unique<RenameAssetGroupCommand>(
    group, name.trimmed().toStdString()));
}

bool AssetsPanel::delete_assets(const std::vector<NodeId>& assets) {
  if(!m_document || assets.empty() || !confirm_removal(assets.size())) {
    return false;
  }
  auto& resources = m_document->get_resources();
  auto commands = std::vector<std::unique_ptr<Command>>();
  auto colors = 0;
  auto styles = 0;
  auto components = std::vector<ComponentId>();
  for(auto& asset : assets) {
    auto section = find_section(resources, asset);
    if(section == COMPONENT_SECTION) {
      for(auto& component : resources.m_components) {
        if(component.second.m_master == asset) {
          components.push_back(component.first);
        }
      }
    } else if(section == COLOR_SECTION) {
      commands.push_back(std::make_unique<RemoveSwatchCommand>(asset));
      ++colors;
    } else if(section == CHARACTER_STYLE_SECTION) {
      commands.push_back(
        std::make_unique<RemoveCharacterStyleCommand>(asset));
      ++styles;
    }
  }
  if(commands.empty()) {
    return !components.empty() && delete_components(components);
  }
  auto label = std::string("Delete Mixed Assets");
  if(!components.empty()) {
    if(!m_editor) {
      return false;
    }
    commands.push_back(std::make_unique<DeleteComponentsCommand>(
      components, m_editor->get_selection().get_nodes()));
  } else if(commands.size() == 1) {
    return run(std::move(commands.front()));
  } else if(styles == 0) {
    label = "Delete Colors";
  } else if(colors == 0) {
    label = "Delete Character Styles";
  }
  return run(std::make_unique<CompositeCommand>(label, std::move(commands)));
}

std::vector<QString> AssetsPanel::get_group_names(AssetSection section) const {
  return m_group_names[static_cast<int>(section)];
}

QMenu* AssetsPanel::make_group_menu(
    const std::string& group, QWidget* parent) {
  auto menu = new QMenu(parent);
  auto subgroup = menu->addAction(translate("assets", "Create subgroup"));
  subgroup->setEnabled(static_cast<bool>(m_editor));
  QObject::connect(subgroup, &QAction::triggered, this, [this, group] {
    auto command = std::make_unique<AddAssetGroupCommand>(group);
    auto id = command->get_group();
    if(run(std::move(command))) {
      start_group_rename(id);
    }
  });
  menu->addSeparator();
  auto rename = menu->addAction(translate("assets", "Rename group"));
  rename->setEnabled(static_cast<bool>(m_editor));
  QObject::connect(rename, &QAction::triggered, this, [this, group] {
    start_group_rename(group);
  });
  auto ungroup = menu->addAction(translate("assets", "Ungroup"));
  ungroup->setEnabled(static_cast<bool>(m_editor));
  QObject::connect(ungroup, &QAction::triggered, this, [this, group] {
    run(std::make_unique<RemoveAssetGroupCommand>(group, false));
  });
  auto remove = menu->addAction(translate("assets", "Delete"));
  remove->setEnabled(static_cast<bool>(m_editor));
  QObject::connect(remove, &QAction::triggered, this, [this, group] {
    delete_group(group);
  });
  return menu;
}

QMenu* AssetsPanel::make_selection_menu(QWidget* parent) {
  auto menu = new QMenu(parent);
  auto selected = m_selected;
  auto is_one_section = !selected.empty() && m_document &&
    std::all_of(selected.begin(), selected.end(), [&] (const auto& id) {
      return find_section(m_document->get_resources(), id) ==
        find_section(m_document->get_resources(), selected.front());
    });
  auto group = menu->addAction(translate("assets", "New group from selection"));
  group->setEnabled(m_editor && is_one_section);
  QObject::connect(group, &QAction::triggered, this, [this, selected] {
    group_assets(selected);
  });
  menu->addSeparator();
  if(is_one_section) {
    add_move_menu(*menu, "Move selected items to", selected);
  } else {
    menu->addAction(translate("assets", "Move selected items to"))->
      setEnabled(false);
  }
  menu->addSeparator();
  auto remove = menu->addAction(translate("assets", "Delete"));
  remove->setEnabled(static_cast<bool>(m_editor));
  QObject::connect(remove, &QAction::triggered, this, [this, selected] {
    delete_assets(selected);
  });
  return menu;
}

void AssetsPanel::add_entries(AssetSection section, const std::string& group,
    QVBoxLayout& layout, int depth) {
  auto& resources = m_document->get_resources();
  auto index = static_cast<int>(section);
  auto entries = list_assets(resources, group);
  std::stable_partition(entries.begin(), entries.end(),
    [] (const auto& entry) {
      return entry.m_group.empty();
    });
  if(m_sort_order == AssetSort::NAME) {
    auto get_name = [&] (const AssetEntry& entry) {
      if(!entry.m_group.empty()) {
        for(auto& candidate : resources.m_asset_groups) {
          if(candidate.m_id == entry.m_group) {
            return QString::fromStdString(candidate.m_name);
          }
        }
      }
      return QString::fromStdString(get_asset_name(resources, entry.m_asset));
    };
    std::stable_sort(entries.begin(), entries.end(),
      [&] (const auto& left, const auto& right) {
        if(left.m_group.empty() != right.m_group.empty()) {
          return left.m_group.empty();
        }
        return QString::localeAwareCompare(
          get_name(left), get_name(right)) < 0;
      });
  }
  auto block = static_cast<GridBlock*>(nullptr);
  for(auto& entry : entries) {
    if(!entry.m_group.empty() && m_found) {
      add_entries(section, entry.m_group, layout, depth);
      continue;
    } else if(!entry.m_group.empty()) {
      auto found = std::find_if(resources.m_asset_groups.begin(),
        resources.m_asset_groups.end(), [&] (const auto& candidate) {
          return candidate.m_id == entry.m_group;
        });
      m_group_names[index].push_back(QString::fromStdString(found->m_name));
      auto members = new QWidget();
      auto members_layout = new QVBoxLayout(members);
      members_layout->setContentsMargins(0, 0, 0, 0);
      members_layout->setSpacing(0);
      layout.addWidget(make_group_row(*found, *members, depth));
      add_entries(section, entry.m_group, *members_layout, depth + 1);
      layout.addWidget(members);
      continue;
    }
    if(m_found && !m_found->contains(entry.m_asset)) {
      continue;
    }
    auto row = static_cast<QWidget*>(nullptr);
    if(section == AssetSection::COLORS) {
      for(auto& swatch : resources.m_swatches) {
        if(swatch.m_id == entry.m_asset) {
          m_entries[index].push_back(get_swatch_label(swatch));
          m_swatches.push_back(swatch.m_id);
          row = make_swatch_row(swatch);
        }
      }
    } else if(section == AssetSection::COMPONENTS) {
      for(auto& component : resources.m_components) {
        if(component.second.m_master == entry.m_asset) {
          m_entries[index].push_back(
            QString::fromStdString(component.second.m_name));
          m_components.push_back(component.first);
          row = make_component_row(component.second);
        }
      }
    } else {
      for(auto& style : resources.m_character_styles) {
        if(style.m_id == entry.m_asset) {
          m_entries[index].push_back(get_character_style_label(style));
          m_character_styles.push_back(style.m_id);
          row = make_character_style_row(style);
        }
      }
    }
    if(row && m_is_grid) {
      if(!block) {
        auto size = GridSize::LARGE;
        if(section == AssetSection::COLORS) {
          size = GridSize::SMALL;
        } else if(section == AssetSection::CHARACTER_STYLES) {
          size = GridSize::WIDE;
        }
        block = new GridBlock(size, GROUP_INDENT * depth);
        layout.addWidget(block);
      }
      make_grid_cell(*row, section, entry.m_asset);
      block->add(*row);
    } else if(row) {
      row->layout()->setContentsMargins(
        ROW_LEFT + GROUP_INDENT * depth, 0, ROW_RIGHT, 0);
      if(m_found) {
        if(auto [basic, groups] = get_detail(entry.m_asset);
            !basic.isEmpty() || !groups.isEmpty()) {
          add_detail_line(*row, basic, groups);
        }
      }
      layout.addWidget(row);
    }
  }
}

QWidget* AssetsPanel::make_group_row(
    const AssetGroup& group, QWidget& members, int depth) {
  auto row = new GroupRow();
  row->setObjectName("asset_group_row");
  row->setProperty("asset_group", QString::fromStdString(group.m_id));
  row->setFixedHeight(GROUP_HEIGHT);
  auto layout = new QHBoxLayout(row);
  layout->setContentsMargins(
    GROUP_LEFT + GROUP_INDENT * (depth + 1), 0, ROW_RIGHT, 0);
  layout->setSpacing(GROUP_TEXT_GAP);
  auto toggle = new QToolButton();
  toggle->setObjectName("section_toggle");
  toggle->setAutoRaise(true);
  toggle->setCheckable(true);
  toggle->setChecked(true);
  toggle->setFocusPolicy(Qt::NoFocus);
  toggle->setIcon(make_chevron_icon(true));
  toggle->setIconSize(QSize(TOGGLE_SIZE, TOGGLE_SIZE));
  toggle->setFixedSize(TOGGLE_SIZE, TOGGLE_SIZE);
  toggle->setAccessibleName(QString::fromStdString(group.m_name));
  layout->addWidget(toggle);
  auto label = new QLabel(QString::fromStdString(group.m_name));
  label->setObjectName("asset_label");
  layout->addWidget(label, 1);
  QObject::connect(toggle, &QToolButton::toggled, &members,
    [toggle, members = &members] (bool is_open) {
      members->setVisible(is_open);
      toggle->setIcon(make_chevron_icon(is_open));
    });
  auto id = group.m_id;
  row->m_double_click = [this, id] {
    start_group_rename(id);
  };
  row->m_menu = [this, id] (QWidget* parent) {
    return make_group_menu(id, parent);
  };
  m_group_rows.emplace(id, row);
  return row;
}

void AssetsPanel::click_asset(
    const NodeId& id, Qt::KeyboardModifiers modifiers) {
  auto now = std::chrono::steady_clock::now();
  auto last = m_click_times.find(id);
  auto is_repeated =
    last != m_click_times.end() && now - last->second < REPEAT_CLICK_INTERVAL;
  m_click_times.insert_or_assign(id, now);
  m_focused = NodeId();
  m_range_end = NodeId();
  if(modifiers & Qt::ControlModifier) {
    if(auto i = std::find(m_selected.begin(), m_selected.end(), id);
        i != m_selected.end()) {
      m_selected.erase(i);
    } else {
      m_selected.push_back(id);
    }
    update_selection();
    return;
  } else if(modifiers & Qt::ShiftModifier && !m_selected.empty()) {
    auto section = m_document ?
      find_section(m_document->get_resources(), id) : std::string();
    auto masters = std::vector<NodeId>();
    if(section == COMPONENT_SECTION) {
      for(auto& component : m_components) {
        masters.push_back(
          m_document->get_resources().m_components.at(component).m_master);
      }
    }
    auto& order = section == COLOR_SECTION ? m_swatches :
      section == COMPONENT_SECTION ? masters : m_character_styles;
    auto anchor = std::find(order.begin(), order.end(), m_selected.front());
    auto target = std::find(order.begin(), order.end(), id);
    if(anchor != order.end() && target != order.end()) {
      auto first = std::min(anchor, target);
      auto last = std::max(anchor, target);
      auto range = std::vector<NodeId>(first, last + 1);
      if(target < anchor) {
        std::reverse(range.begin(), range.end());
      }
      m_selected = std::move(range);
      m_range_end = id;
      update_selection();
      return;
    }
  }
  m_selected = {id};
  update_selection();
  if(is_repeated || modifiers & Qt::ShiftModifier || !m_document) {
    return;
  }
  auto section = find_section(m_document->get_resources(), id);
  if(section == COLOR_SECTION) {
    apply_swatch(id, static_cast<bool>(modifiers & Qt::AltModifier));
  } else if(section == CHARACTER_STYLE_SECTION) {
    apply_character_style(id);
  }
}

QMenu* AssetsPanel::make_asset_menu(const NodeId& id, QWidget* parent) {
  if(m_selected.size() > 1 &&
      std::find(m_selected.begin(), m_selected.end(), id) !=
        m_selected.end()) {
    return make_selection_menu(parent);
  }
  m_selected = {id};
  update_selection();
  if(m_document && find_section(m_document->get_resources(), id) ==
      COLOR_SECTION) {
    return make_swatch_menu(id, parent);
  }
  return make_character_style_menu(id, parent);
}

void AssetsPanel::add_move_menu(QMenu& menu, const QString& title,
    const std::vector<NodeId>& assets) {
  auto action = menu.addAction(translate("assets", title));
  if(!m_editor || !m_document || assets.empty()) {
    action->setEnabled(false);
    return;
  }
  QObject::connect(action, &QAction::triggered, this, [this, assets] {
    if(!m_editor) {
      return;
    }
    auto dialog = new AssetMoveDialog(*m_editor, assets, this);
    dialog->popup(QCursor::pos());
  });
}

void AssetsPanel::start_group_rename(const std::string& group) {
  auto row = m_group_rows.find(group);
  if(row == m_group_rows.end() || !row->second) {
    return;
  }
  auto label = row->second->findChild<QLabel*>("asset_label");
  if(!label) {
    return;
  }
  auto field = new QLineEdit(label->text(), row->second);
  field->setObjectName("asset_rename");
  field->setGeometry(get_rename_geometry(*row->second, *label));
  field->selectAll();
  field->show();
  field->setFocus();
  QObject::connect(field, &QLineEdit::editingFinished, this,
    [this, group, field = QPointer<QLineEdit>(field)] {
      if(!field) {
        return;
      }
      auto text = field->text();
      field->deleteLater();
      rename_group(group, text);
    });
}

void AssetsPanel::update_selection() {
  auto set_focused = [] (QWidget& row, bool is_focused) {
    if(row.property("focused").toBool() != is_focused) {
      row.setProperty("focused", is_focused);
      row.update();
    }
  };
  for(auto& row : m_asset_rows) {
    if(row.second) {
      set_highlighted(*row.second, std::find(m_selected.begin(),
        m_selected.end(), row.first) != m_selected.end());
      set_focused(*row.second, row.first == m_focused);
    }
  }
  if(!m_document) {
    return;
  }
  auto& components = m_document->get_resources().m_components;
  for(auto& row : m_component_rows) {
    auto component = components.find(row.first);
    if(row.second && component != components.end()) {
      set_highlighted(*row.second, std::ranges::contains(m_selected,
        row.first) || std::ranges::contains(m_selected,
          component->second.m_master));
      set_focused(*row.second, component->second.m_master == m_focused);
    }
  }
}

bool AssetsPanel::run(std::unique_ptr<Command> command, bool is_merged) {
  if(!m_editor || !command) {
    return false;
  }
  try {
    if(is_merged) {
      return static_cast<bool>(m_editor->merge(std::move(command)));
    }
    m_editor->get_history().seal();
    return static_cast<bool>(m_editor->execute(std::move(command)));
  } catch(const std::exception&) {
    return false;
  }
}

QMimeData* Rellu::make_component_mime_data(const ComponentId& component) {
  auto data = new QMimeData();
  data->setData(COMPONENT_MIME_TYPE,
    QByteArray::fromStdString(to_string(component)));
  return data;
}

std::optional<ComponentId> Rellu::read_component_mime_data(
    const QMimeData& data) {
  if(!data.hasFormat(COMPONENT_MIME_TYPE)) {
    return std::nullopt;
  }
  if(auto id = parse_node_id(data.data(COMPONENT_MIME_TYPE).toStdString())) {
    return *id;
  }
  return std::nullopt;
}

QPixmap Rellu::make_swap_cursor() {
  constexpr auto SIZE = 32;
  auto pixmap = QPixmap(SIZE, SIZE);
  pixmap.fill(Qt::transparent);
  auto painter = QPainter(&pixmap);
  painter.setRenderHint(QPainter::Antialiasing);
  auto arrow = QPolygonF({QPointF(1, 1), QPointF(1, 17), QPointF(5, 13.5),
    QPointF(8, 20), QPointF(10.5, 19), QPointF(7.5, 12.5),
    QPointF(12.5, 12.5)});
  painter.setPen(QPen(Qt::white, 1.5, Qt::SolidLine, Qt::RoundCap,
    Qt::RoundJoin));
  painter.setBrush(Qt::black);
  painter.drawPolygon(arrow);
  auto bounds = QRectF(15.5, 16.5, 11, 11);
  auto draw = [&] (const QColor& color, double width) {
    painter.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap,
      Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    for(auto start : {20, 200}) {
      auto arc = QPainterPath();
      arc.arcMoveTo(bounds, start);
      arc.arcTo(bounds, start, 140);
      painter.drawPath(arc);
      auto end = arc.pointAtPercent(1);
      auto tangent = arc.angleAtPercent(1) * std::numbers::pi / 180;
      auto back = QPointF(-std::cos(tangent), std::sin(tangent)) * 3;
      auto side = QPointF(-back.y(), back.x());
      painter.drawLine(end, end + back + side);
      painter.drawLine(end, end + back - side);
    }
  };
  draw(Qt::white, 3.5);
  draw(Qt::black, 1.5);
  painter.end();
  return pixmap;
}

QPixmap Rellu::make_arrow_cursor() {
  constexpr auto SIZE = 32;
  auto pixmap = QPixmap(SIZE, SIZE);
  pixmap.fill(Qt::transparent);
  auto painter = QPainter(&pixmap);
  painter.setRenderHint(QPainter::Antialiasing);
  auto arrow = QPolygonF({QPointF(0.5, 0.5), QPointF(0.5, 17),
    QPointF(4.5, 13), QPointF(7.5, 19.5), QPointF(10, 18.5),
    QPointF(7, 12), QPointF(12.5, 12)});
  painter.setPen(QPen(Qt::black, 1, Qt::SolidLine, Qt::SquareCap,
    Qt::MiterJoin));
  painter.setBrush(Qt::white);
  painter.drawPolygon(arrow);
  painter.end();
  return pixmap;
}

QPixmap Rellu::make_drag_cursor(Qt::DropAction action) {
  if(action == SWAP_DROP_ACTION) {
    return make_swap_cursor();
  }
  return make_arrow_cursor();
}

Qt::DropAction Rellu::get_component_drop_action(const NodeId& target) {
  if(target.is_nil()) {
    return Qt::CopyAction;
  }
  return SWAP_DROP_ACTION;
}

QString Rellu::get_swatch_label(const ColorSwatch& swatch) {
  if(!swatch.m_name.empty()) {
    return QString::fromStdString(swatch.m_name);
  }
  return QString("#%1%2%3").arg(to_byte(swatch.m_color.m_red), 2, 16,
    QChar('0')).arg(to_byte(swatch.m_color.m_green), 2, 16, QChar('0')).arg(
    to_byte(swatch.m_color.m_blue), 2, 16, QChar('0')).toUpper();
}

QString Rellu::get_character_style_label(const CharacterStyle& style) {
  auto& font = style.m_style.m_font;
  auto name = QString::fromStdString(font.m_family);
  if(!font.m_style.empty() && font.m_style != "Regular") {
    name += " " + QString::fromStdString(font.m_style);
  }
  auto size = QString::number(std::round(font.m_size * 100) / 100);
  return QString("%1 %2 %3pt").arg(name, EM_DASH, size);
}

QString Rellu::shorten_group_path(
    const QStringList& groups, const QFontMetrics& metrics, int width) {
  auto entries = groups;
  while(true) {
    auto path = entries.join(PATH_SEPARATOR);
    if(width == 0 || entries.size() < 2 ||
        metrics.horizontalAdvance(path) < width) {
      return path;
    }
    auto is_collapsed = entries[1] == PATH_ELLIPSIS;
    if(entries.size() == 2 || (is_collapsed && entries.size() == 3)) {
      return PATH_ELLIPSIS + PATH_SEPARATOR + entries.back();
    }
    auto shortened = QStringList({entries.front(), PATH_ELLIPSIS});
    shortened.append(entries.mid(is_collapsed ? 3 : 2));
    entries = std::move(shortened);
  }
}

std::vector<MissingFont> Rellu::find_missing_fonts(
    const Document& document, const FontStyleLister& styles) {
  auto fonts = std::vector<MissingFont>();
  if(!styles) {
    return fonts;
  }
  auto installed = std::unordered_map<std::string, QStringList>();
  auto is_missing = [&] (const Font& font) {
    auto entry = installed.find(font.m_family);
    if(entry == installed.end()) {
      entry = installed.emplace(font.m_family,
        styles(QString::fromStdString(font.m_family))).first;
    }
    return !entry->second.contains(QString::fromStdString(font.m_style));
  };
  auto pending = std::vector<NodeId>(
    document.get_canvas().rbegin(), document.get_canvas().rend());
  while(!pending.empty()) {
    auto id = pending.back();
    pending.pop_back();
    auto node = document.find(id);
    if(!node) {
      continue;
    }
    if(auto text = node->get_text()) {
      auto counted = std::vector<std::pair<std::size_t, bool>>();
      for(auto& run : get_runs(*text)) {
        auto& font = run.m_style.m_font;
        if(!is_missing(font)) {
          continue;
        }
        auto entry = std::find_if(fonts.begin(), fonts.end(),
          [&] (const auto& candidate) {
            return is_font(font, candidate);
          });
        if(entry == fonts.end()) {
          auto& added = fonts.emplace_back();
          added.m_family = font.m_family;
          added.m_style = font.m_style;
          entry = fonts.end() - 1;
        }
        auto index = static_cast<std::size_t>(entry - fonts.begin());
        auto is_unlinked = run.m_character_style.is_nil();
        auto count = [&] (bool is_local) {
          if(std::find(counted.begin(), counted.end(),
              std::pair(index, is_local)) != counted.end()) {
            return;
          }
          counted.emplace_back(index, is_local);
          if(is_local) {
            ++entry->m_unlinked_instances;
          } else {
            ++entry->m_instances;
          }
        };
        count(false);
        if(is_unlinked) {
          count(true);
        }
      }
    }
    pending.insert(
      pending.end(), node->m_children.rbegin(), node->m_children.rend());
  }
  return fonts;
}

QString Rellu::get_missing_font_label(const MissingFont& font) {
  auto family = font.m_family.empty() ?
    translate("assets", "Unavailable") : QString::fromStdString(font.m_family);
  auto count = QString();
  if(font.m_instances == 0) {
    count = translate("assets", "No instances on canvas");
  } else if(font.m_instances == 1) {
    count = translate("assets", "1 instance");
  } else {
    count = translate("assets", "%1 instances").arg(font.m_instances);
  }
  return QString("%1 %2 %3 %4").arg(
    family, QString::fromStdString(font.m_style), EM_DASH, count);
}
