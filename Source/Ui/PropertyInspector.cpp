#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <exception>
#include <memory>
#include <optional>
#include <tuple>
#include <unordered_set>
#include <utility>
#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QConicalGradient>
#include <QContextMenuEvent>
#include <QFocusEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIconEngine>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QRadialGradient>
#include <QRectF>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyle>
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QTimer>
#include <QToolButton>
#include <QWheelEvent>
#include "Rellu/Commands/ArtboardCommands.hpp"
#include "Rellu/Commands/AssetCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/Locks.hpp"
#include "Rellu/Model/ReferenceResolution.hpp"
#include "Rellu/Model/Transaction.hpp"
#include "Rellu/Ui/DisplayColors.hpp"
#include "Rellu/Ui/FeatureCards.hpp"
#include "Rellu/Ui/NumberFields.hpp"
#include "Rellu/Ui/PropertyInspector.hpp"
#include "Rellu/Ui/Translation.hpp"
#include "Rellu/Ui/XdMenus.hpp"
#include "Colors.hpp"
#include "FieldKeys.hpp"
#include "FontChoices.hpp"
#include "HyperlinkStatus.hpp"
#include "Icons.hpp"

using namespace Rellu;

namespace {
  constexpr auto LARGE_STEP = 10.0;
  constexpr auto EXTRACTION_LIMIT = std::size_t(4);
  constexpr auto CONTENT_LIMIT = std::size_t(3);
  constexpr auto SIDE_MARGIN = 16;
  constexpr auto ALIGN_MARGIN = 10;
  constexpr auto ALIGN_ROW_HEIGHT = 50;
  constexpr auto REPEAT_GRID_HEIGHT = 26;
  constexpr auto TEXT_BUTTON_MINIMUM_WIDTH = 48;
  constexpr auto NUMBER_MINIMUM_WIDTH = 20;
  const auto REPEAT_GRID_ICON_SIZE = QSizeF(24, 22);
  constexpr auto RULE_WIDTH = 2;
  constexpr auto HEADER_HEIGHT = 19;
  constexpr auto INFO_ICON_SIZE = 17;
  constexpr auto HEADING_SPACING = 5;
  const auto INFO_ICON_COLOR = QColor(0x8E, 0x8E, 0x8E);
  constexpr auto SECTION_SPACING = 12;
  constexpr auto STYLE_ROW_HEIGHT = 36;
  constexpr auto STYLE_ROW_LEAD = 9;
  constexpr auto STROKE_INDENT = 32;
  constexpr auto STROKE_GROUP_SPACING = 16;
  constexpr auto STROKE_SEGMENT_MARGIN = 4;
  constexpr auto STROKE_BOTTOM_MARGIN = 10;
  constexpr auto STROKE_LABEL_SPACING = 9;
  constexpr auto BLEND_MODE_SPACING = 4;
  constexpr auto MODE_BUTTON_HEIGHT = 26;
  constexpr auto MODE_ROW_MARGIN = 3;
  constexpr auto ICON_BUTTON_SIZE = 30;
  constexpr auto ICON_SIZE = 20;
  constexpr auto CHEVRON_INSET = 16;
  const auto CHEVRON_SIZE = QSizeF(3.25, 1.7);
  constexpr auto PLUS_BUTTON_WIDTH = 11;
  constexpr auto PLUS_ICON_SIZE = 15;
  constexpr auto CUBE_BUTTON_WIDTH = 21;
  constexpr auto CUBE_ICON_SIZE = 22;
  constexpr auto COMPONENT_NAME_GAP = 10;
  constexpr auto COMPONENT_NAME_HEIGHT = 24;
  constexpr auto STATE_LIST_GAP = 6;
  constexpr auto STATE_LIST_BOTTOM = 20;
  constexpr auto STATE_ROW_HEIGHT = 32;
  constexpr auto STATE_LIST_HEIGHT = 144;
  constexpr auto STATE_ROW_LEFT = 13;
  constexpr auto STATE_ROW_INDENT = 18;
  constexpr auto STATE_ICON_SIZE = 18;
  constexpr auto INSTANCE_STATE_ICON_SIZE = 14;
  constexpr auto STATE_ICON_SPACING = 4;
  constexpr auto STATE_BUTTON_SIZE = 24;
  constexpr auto PENCIL_ICON_SIZE = 13;
  constexpr auto STATE_PLUS_ICON_SIZE = 16;
  constexpr auto STATE_NAME_HEIGHT = 24;
  constexpr auto STATE_NAME_LENGTH = 150;
  constexpr auto STATE_DROP_INDICATOR_HEIGHT = 2;
  constexpr auto STATE_SCROLL_INTERVAL = 50;
  constexpr auto CONTENT_BLOCK_TOP = 6;
  constexpr auto BOOLEAN_BUTTON_WIDTH = 33;
  constexpr auto BOOLEAN_ICON_SIZE = 23;
  constexpr auto BOOLEAN_RIGHT_MARGIN = 10;
  constexpr auto BOOLEAN_ROW_GAP = 7;
  constexpr auto PIN_BOX_SIZE = 72;
  constexpr auto PIN_BOX_RADIUS = 3.0;
  constexpr auto PIN_INSET = 8.0;
  constexpr auto PIN_HALF = 7.5;
  constexpr auto PIN_LENGTH = 20.0;
  constexpr auto PIN_WIDTH = 5.0;
  constexpr auto PIN_FIX_SPACING = 15;
  constexpr auto PIN_ROW_TOP = 5;
  constexpr auto FIX_TOGGLE_SIZE = 27;
  constexpr auto FIX_BAR_HALF = 7.0;
  constexpr auto FIX_LABEL_SPACING = 16;
  constexpr auto CONTENT_LABEL_SPACING = 7;
  constexpr auto CONTENT_ROW_SPACING = 16;
  constexpr auto LINE_EDIT_MARGIN = 2;
  const auto INACTIVE_ICON_COLOR = QColor(0xC4, 0xC4, 0xC4);
  constexpr auto SEGMENT_SIZE = 32;
  constexpr auto STROKE_SEGMENT_WIDTH = 34;
  constexpr auto SWATCH_WIDTH = 32;
  constexpr auto SWATCH_HEIGHT = 16;
  constexpr auto CHECK_SIZE = 16;
  constexpr auto CHECK_ROW_SPACING = 16;
  constexpr auto LOCK_WIDTH = 24;
  constexpr auto LOCK_HEIGHT = 46;
  constexpr auto LOCK_RISE = 23;
  constexpr auto LOCK_OVERLAP = 4;
  constexpr auto LOCK_GAP = 2;
  const auto LOCK_HIT_AREA = QRectF(0, 37.0 / 3, LOCK_WIDTH, 32);
  const auto BRACKET_COLOR = QColor(0xDD, 0xDD, 0xDD);
  const auto LOCKED_COLOR = QColor(0x66, 0x66, 0x66);
  const auto UNLOCKED_COLOR = QColor(0xB3, 0xB3, 0xB3);
  const auto MIXED_SWATCH_BORDER = QColor(0xB3, 0xB3, 0xB3);
  const auto MIXED_SWATCH_RING = QColor(0xF1, 0xED, 0xE9);
  const auto MIXED_SWATCH_FILL = QColor(0xFB, 0xF7, 0xF3);
  const auto MIXED_SWATCH_DASH = QColor(0xC2, 0xC2, 0xC2);
  constexpr auto ALERT_RADIUS = 19.0 / 3;
  constexpr auto LABEL_BASELINE_MARGIN = 9;
  constexpr auto TRANSFORM_ROW_SPACING = 16;
  constexpr auto TRANSFORM_SPACING = 9;
  constexpr auto ORIENTATION_WIDTH = 30;
  constexpr auto TRANSFORM_FIELD_WIDTH = 48;
  constexpr auto ROTATION_FIELD_WIDTH = 36;
  constexpr auto ORIENTATION_HEIGHT = 24;
  constexpr auto TRANSFORM_GRID_BOTTOM = 9;
  constexpr auto TRANSFORM_SCROLL_BOTTOM = 4;
  constexpr auto TEXT_ROW_SPACING = 16;
  constexpr auto TEXT_FIELD_ROW_MARGIN = 4;
  constexpr auto FIELD_HEIGHT = 28;
  constexpr auto SLIDER_ROW_HEIGHT = 24;
  constexpr auto SLIDER_FIELD_OFFSET = 6;
  constexpr auto RADIUS_ROW_TOP = 6;
  constexpr auto RADIUS_ROW_BOTTOM = 0;
  constexpr auto RADIUS_FIELD_WIDTH = 32;
  constexpr auto RADIUS_FIELD_SPACING = 16;
  constexpr auto LINK_ROW_MARGIN = 3;
  constexpr auto GRID_FIRST_ROW_MARGIN = 17;
  constexpr auto GRID_ROW_MARGIN = 14;
  constexpr auto GRID_MARGINS_ROW_MARGIN = 6;
  constexpr auto GRID_DEFAULTS_MARGIN = 22;
  constexpr auto JOINED_BUTTON_HEIGHT = 32;
  constexpr auto VIEWPORT_ROW_GAP = 6;
  constexpr auto VIEWPORT_FIELD_WIDTH = 44;
  const auto ALERT_COLOR = QColor(0xE6, 0x86, 0x19);
  const auto EM_DASH = QString(QChar(0x2014));
  const auto DEGREE = QString(QChar(0x00B0));
  const auto BLEND_SEPARATORS = QStringList(
    {"Normal", "Color Burn", "Color Dodge", "Hard Light", "Exclusion"});

  QColor to_qcolor(const Color& color) {
    return QColor::fromRgbF(static_cast<float>(color.m_red),
      static_cast<float>(color.m_green), static_cast<float>(color.m_blue),
      static_cast<float>(color.m_alpha));
  }

  NodeId get_source(const Document& document, const NodeId& id) {
    if(auto resolution = resolve_reference(document.get_nodes(), id)) {
      return resolution->m_source;
    }
    return NodeId();
  }

  void split_corners(std::vector<PropertyDescriptor>& properties,
      std::string_view path = "geometry.radii") {
    for(auto& property : properties) {
      if(auto choice = std::get_if<Choice>(&property.m_value);
          choice && property.m_path == path) {
        choice->m_index = 1;
        property.m_is_mixed = false;
      }
      split_corners(property.m_children, path);
    }
  }

  const auto GRID_SETTING_EDITOR = PropertyEditor();

  bool is_grid_setting(std::string_view path) {
    return path == "grid.visible" || path == "grid.type";
  }

  bool is_structural(const std::string& path) {
    return path == "geometry.radii" || path == "layout.padding.mode" ||
      path == "layout.stack.orientation" || path == "stroke.enabled" ||
      path == "grid.visible" || path == "grid.type" ||
      path == "grid.linked_margins" || path == "scrolling.type" ||
      path == "effects.inner_shadow" || path == "effects.drop_shadow" ||
      path == "effects.blur";
  }

  bool is_same_structure(const std::vector<PropertyDescriptor>& left,
      const std::vector<PropertyDescriptor>& right) {
    if(left.size() != right.size()) {
      return false;
    }
    for(auto i = std::size_t(0); i != left.size(); ++i) {
      if(left[i].m_path != right[i].m_path ||
          left[i].m_label != right[i].m_label ||
          left[i].m_value.index() != right[i].m_value.index() ||
          left[i].m_is_read_only != right[i].m_is_read_only ||
          (is_structural(left[i].m_path) &&
            !(left[i].m_value == right[i].m_value)) ||
          !is_same_structure(left[i].m_children, right[i].m_children)) {
        return false;
      }
    }
    return true;
  }

  std::optional<Color> parse_color(QString text) {
    text = text.trimmed();
    auto alpha = 1.0;
    if(auto space = text.indexOf(' '); space != -1) {
      auto percent = text.mid(space + 1).trimmed();
      if(percent.endsWith('%')) {
        percent.chop(1);
      }
      auto is_valid = false;
      alpha = percent.toDouble(&is_valid) / 100;
      if(!is_valid || !(alpha >= 0 && alpha <= 1)) {
        return std::nullopt;
      }
      text = text.left(space);
    }
    if(text.startsWith('#')) {
      text.remove(0, 1);
    }
    if(text.size() == 3) {
      text = QString("%1%1%2%2%3%3").arg(text[0]).arg(text[1]).arg(text[2]);
    }
    if(text.size() != 6) {
      return std::nullopt;
    }
    auto is_valid = false;
    auto rgb = text.toUInt(&is_valid, 16);
    if(!is_valid) {
      return std::nullopt;
    }
    return make_color(static_cast<int>((rgb >> 16) & 0xFF),
      static_cast<int>((rgb >> 8) & 0xFF), static_cast<int>(rgb & 0xFF), alpha);
  }

  class FieldLine : public QLineEdit {
    public:
      std::function<void (int steps)> m_step;
      std::function<void ()> m_leave;

    protected:
      void keyPressEvent(QKeyEvent* event) override {
        if(m_step && !isReadOnly() &&
            (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down)) {
          auto steps = event->key() == Qt::Key_Up ? 1 : -1;
          if(event->modifiers() & Qt::ShiftModifier) {
            steps *= static_cast<int>(LARGE_STEP);
          }
          m_step(steps);
          event->accept();
          return;
        }
        QLineEdit::keyPressEvent(event);
      }

      void focusOutEvent(QFocusEvent* event) override {
        QLineEdit::focusOutEvent(event);
        if(m_leave) {
          m_leave();
        }
      }
  };

  class Switch : public QAbstractButton {
    public:
      Switch() {
        setCheckable(true);
        setFocusPolicy(Qt::NoFocus);
        setFixedSize(34, 18);
      }

    protected:
      void paintEvent(QPaintEvent* event) override {
        auto painter = QPainter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto color = isEnabled() ? QColor(0x4B, 0x4B, 0x4B) :
          QColor(0xC8, 0xC8, 0xC8);
        auto track = QRectF(3.5, 2.5, 25, height() - 5);
        auto radius = track.height() / 2;
        if(isChecked()) {
          painter.setPen(Qt::NoPen);
          painter.setBrush(color);
          painter.drawRoundedRect(track, radius, radius);
          painter.setBrush(Colors::PANEL);
          painter.drawEllipse(QPointF(track.right() - radius,
            track.center().y()), radius - 2.5, radius - 2.5);
        } else {
          painter.setPen(QPen(color, 1.5));
          painter.setBrush(Qt::NoBrush);
          painter.drawRoundedRect(track, radius, radius);
          painter.setPen(Qt::NoPen);
          painter.setBrush(color);
          painter.drawEllipse(QPointF(track.left() + radius,
            track.center().y()), radius + 0.5, radius + 0.5);
          painter.setBrush(Colors::PANEL);
          painter.drawEllipse(QPointF(track.left() + radius,
            track.center().y()), radius - 1.5, radius - 1.5);
        }
      }
  };

  class OverlayScrollArea : public QScrollArea {
    public:
      OverlayScrollArea()
          : m_bar(new QScrollBar(Qt::Vertical, this)) {
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_bar->hide();
        auto source = verticalScrollBar();
        QObject::connect(source, &QScrollBar::rangeChanged, m_bar,
          [this] (int minimum, int maximum) {
            m_bar->setRange(minimum, maximum);
            m_bar->setPageStep(viewport()->height());
            m_bar->setVisible(maximum > minimum);
            m_bar->raise();
          });
        QObject::connect(
          source, &QScrollBar::valueChanged, m_bar, &QScrollBar::setValue);
        QObject::connect(
          m_bar, &QScrollBar::valueChanged, source, &QScrollBar::setValue);
      }

    protected:
      void resizeEvent(QResizeEvent* event) override {
        QScrollArea::resizeEvent(event);
        auto extent = m_bar->sizeHint().width();
        m_bar->setGeometry(width() - extent, 0, extent, height());
        m_bar->setPageStep(viewport()->height());
      }

    private:
      QScrollBar* m_bar;
  };

  class Slider : public QSlider {
    public:
      Slider()
        : QSlider(Qt::Horizontal) {}

    protected:
      void wheelEvent(QWheelEvent* event) override {
        event->ignore();
      }
  };

  class ChoiceBox : public QComboBox {
    protected:
      void wheelEvent(QWheelEvent* event) override {
        event->ignore();
      }

      void paintEvent(QPaintEvent* event) override {
        QComboBox::paintEvent(event);
        auto painter = QPainter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto color = isEnabled() ? Colors::ICON : Colors::DISABLED_TEXT;
        auto is_field = objectName() == "choice_field";
        auto center = QPointF(width() - (is_field ? CHEVRON_INSET : 14),
          height() / 2.0);
        auto half = is_field ? CHEVRON_SIZE : QSizeF(4, 2);
        auto pen = QPen(color, 1.3);
        painter.setPen(pen);
        painter.drawPolyline(QList<QPointF>({
          QPointF(center.x() - half.width(), center.y() - half.height()),
          QPointF(center.x(), center.y() + half.height()),
          QPointF(center.x() + half.width(), center.y() - half.height())}));
      }
  };

  class FontBox : public ChoiceBox {
    public:
      FontBox()
          : m_is_mixed(false) {
        setEditable(true);
        setInsertPolicy(QComboBox::NoInsert);
        setFocusPolicy(Qt::ClickFocus);
      }

      const QString& get_value() const {
        return m_value;
      }

      void set_value(const QString& value, bool is_mixed) {
        m_value = value;
        m_is_mixed = is_mixed;
        revert();
      }

      void revert() {
        auto index = m_is_mixed ? -1 : findData(m_value);
        if(currentIndex() != index) {
          setCurrentIndex(index);
        }
        lineEdit()->setPlaceholderText(m_is_mixed ? EM_DASH : QString());
        auto text = m_is_mixed ? QString() : m_value;
        if(currentText() != text) {
          setEditText(text);
        }
      }

    private:
      QString m_value;
      bool m_is_mixed;
  };

  class FontAlert : public QWidget {
    public:
      FontAlert() {
        setObjectName("missing_font");
        setFixedSize(ICON_BUTTON_SIZE, ICON_SIZE);
        setToolTip(translate("inspector", "Missing Font"));
        setAccessibleName(toolTip());
      }

    protected:
      void paintEvent(QPaintEvent*) override {
        auto painter = QPainter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(ALERT_COLOR);
        auto center = QRectF(rect()).center();
        painter.drawEllipse(center, ALERT_RADIUS, ALERT_RADIUS);
        painter.setBrush(Qt::white);
        painter.drawRoundedRect(QRectF(center.x() - 0.8, center.y() - 4,
          1.6, 4.8), 0.8, 0.8);
        painter.drawEllipse(QPointF(center.x(), center.y() + 2.9), 0.95, 0.95);
      }
  };

  struct Display {
    double m_scale;
    QString m_suffix;
    int m_decimals = 2;
  };

  Display get_default_display(const std::string& path) {
    if(path == "appearance.opacity" || path == "geometry.star_ratio" ||
        path == "effects.blur.opacity") {
      return Display(100, "%");
    } else if(path == "effects.inner_shadow.blur" ||
        path == "effects.drop_shadow.blur") {
      return Display(2, "");
    } else if(path == "transform.rotation") {
      return Display(1, DEGREE);
    }
    return Display(1, "");
  }

  Display get_display(const std::string& path, const PropertyEditor* editor) {
    auto display = get_default_display(path);
    if(editor) {
      display.m_scale = editor->m_scale;
      display.m_decimals = editor->m_decimals;
      if(!editor->m_suffix.isEmpty()) {
        display.m_suffix = editor->m_suffix;
      }
    }
    return display;
  }

  using Updater = std::function<void (const PropertyDescriptor&)>;

  void collect_nodes(
      const Document& document, const NodeId& id, std::vector<Node>& nodes) {
    auto node = document.find(id);
    if(!node) {
      return;
    }
    nodes.push_back(*node);
    for(auto& child : node->m_children) {
      collect_nodes(document, child, nodes);
    }
  }

  void restore_nodes(const Document& document, Transaction& transaction,
      const std::vector<Node>& nodes) {
    for(auto& node : nodes) {
      auto current = document.find(node.m_header.m_id);
      if(!current) {
        continue;
      }
      if(current->m_header != node.m_header) {
        transaction.replace_header(node.m_header);
      }
      if(current->m_payload != node.m_payload) {
        transaction.replace_payload(node.m_header.m_id, node.m_payload);
      }
    }
  }

  struct Binding {
    std::function<const PropertyDescriptor* (std::string_view)> m_find;
    std::function<const PropertyEditor* (const PropertyDescriptor&)> m_editor;
    std::function<void (const std::string&, const PropertyValue&)> m_commit;
    std::function<void (const std::string&)> m_finish;
    std::function<void (const std::string&, const PropertyValue&)> m_preview;
    std::function<void (const std::string&)> m_cancel;
    std::function<void ()> m_release;
    std::function<void ()> m_edit_state_name;
    std::function<void (const std::string&, QWidget*, bool, Updater)>
      m_register;
    std::function<void (QWidget&, const std::string&)> m_pick;
    std::function<const DisplayConversion* ()> m_conversion;
    std::function<QStringList ()> m_font_families;
    std::function<QStringList (const QString&)> m_font_styles;
    ActionRegistry* m_actions;
    bool m_is_enabled;
  };

  QLabel* make_label(const QString& text, const char* name = "field_label") {
    auto label = new QLabel(translate("inspector", text));
    label->setObjectName(name);
    return label;
  }

  QLabel* make_icon_label(Glyph glyph) {
    auto label = new QLabel();
    label->setPixmap(get_icon(glyph).pixmap(QSize(18, 18)));
    label->setFixedSize(20, 20);
    return label;
  }

  QWidget* make_row(QHBoxLayout*& layout, int spacing = 8) {
    auto row = new QWidget();
    layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(spacing);
    return row;
  }

  QFrame* make_rule(Qt::Orientation orientation) {
    auto rule = new QFrame();
    rule->setObjectName("section_rule");
    if(orientation == Qt::Horizontal) {
      rule->setFixedHeight(RULE_WIDTH);
    } else {
      rule->setFixedWidth(1);
    }
    return rule;
  }

  QToolButton* make_icon_button(Glyph glyph, const QString& tip,
      const char* name = "icon_toggle") {
    auto button = new QToolButton();
    button->setObjectName(name);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setIcon(get_icon(glyph));
    button->setIconSize(QSize(ICON_SIZE, ICON_SIZE));
    button->setFixedSize(ICON_BUTTON_SIZE, ICON_BUTTON_SIZE);
    button->setToolTip(translate("inspector", tip));
    button->setAccessibleName(translate("inspector", tip));
    return button;
  }

  QToolButton* fit_header(QToolButton* button, int width, int icon) {
    button->setFixedSize(width, HEADER_HEIGHT);
    button->setIconSize(QSize(icon, icon));
    return button;
  }

  void bind_action(const Binding& binding, QToolButton& button,
      const char* name, const char* unchecked_name = nullptr) {
    auto action =
      binding.m_actions ? binding.m_actions->find(name) : nullptr;
    auto unchecked_action = unchecked_name && binding.m_actions ?
      binding.m_actions->find(unchecked_name) : nullptr;
    if(!action || !binding.m_is_enabled) {
      button.setEnabled(false);
      return;
    }
    button.setEnabled(action->isEnabled());
    QObject::connect(action, &QAction::changed, &button, [&button, action] {
      button.setEnabled(action->isEnabled());
    });
    QObject::connect(&button, &QToolButton::clicked, action,
      [&button, action, unchecked_action] {
        if(unchecked_action && button.isCheckable() && !button.isChecked()) {
          unchecked_action->trigger();
        } else {
          action->trigger();
        }
      });
  }

  class AspectLock : public QToolButton {
    public:
      explicit AspectLock(QWidget& anchor)
          : m_line(anchor.findChild<QLineEdit*>()) {
        setObjectName("aspect_lock");
        setCheckable(true);
        setFocusPolicy(Qt::NoFocus);
        setFixedSize(LOCK_WIDTH, LOCK_HEIGHT);
        setToolTip(translate("inspector", "Lock Aspect"));
        setAccessibleName(toolTip());
        anchor.installEventFilter(this);
        if(m_line) {
          m_line->installEventFilter(this);
        }
      }

    protected:
      bool eventFilter(QObject* watched, QEvent* event) override {
        if(event->type() == QEvent::Move || event->type() == QEvent::Resize) {
          place();
        }
        return QToolButton::eventFilter(watched, event);
      }

      bool hitButton(const QPoint& position) const override {
        return LOCK_HIT_AREA.contains(position);
      }

      void paintEvent(QPaintEvent*) override {
        auto painter = QPainter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        auto bracket = QPainterPath();
        bracket.setFillRule(Qt::WindingFill);
        bracket.addRect(QRectF(6, 1, 6.5, 1));
        bracket.addRect(QRectF(11.5, 1, 1, 32.0 / 3));
        bracket.addRect(QRectF(11.5, 97.0 / 3, 1, 32.0 / 3));
        bracket.addRect(QRectF(6, 42, 6.5, 1));
        painter.fillPath(bracket, BRACKET_COLOR);
        auto is_locked = isChecked();
        auto color =
          is_locked && isEnabled() ? LOCKED_COLOR : UNLOCKED_COLOR;
        painter.setBrush(color);
        painter.drawRoundedRect(QRectF(8.125, 21.5, 6.75, 5.25), 0.5, 0.5);
        auto center = is_locked ? 20.3 : 19.68;
        auto shackle = QPainterPath(QPointF(9.83, 21.75));
        shackle.lineTo(9.83, center);
        shackle.arcTo(
          QRectF(9.83, center - 5.0 / 3, 10.0 / 3, 10.0 / 3), 180, -180);
        if(is_locked) {
          shackle.lineTo(13.17, 21.75);
        }
        auto pen = QPen(color, 1);
        pen.setCapStyle(Qt::FlatCap);
        painter.strokePath(shackle, pen);
      }

    private:
      QLineEdit* m_line;

      void place() {
        if(!m_line || !parentWidget() ||
            !parentWidget()->isAncestorOf(m_line)) {
          return;
        }
        auto corner = m_line->mapTo(
          parentWidget(), QPoint(m_line->width(), m_line->height() - 1));
        move(corner.x() - LOCK_OVERLAP, corner.y() - LOCK_RISE);
      }
  };

  QToolButton* make_aspect_lock(const Binding& binding, QWidget& anchor) {
    auto path = std::string("transform.lock_aspect");
    auto property = binding.m_find(path);
    if(!property) {
      return nullptr;
    }
    auto editor = binding.m_editor(*property);
    auto button = new AspectLock(anchor);
    button->setEnabled(binding.m_is_enabled && editor);
    if(editor) {
      QObject::connect(button, &QToolButton::clicked, button,
        [=, commit = binding.m_commit, finish = binding.m_finish] {
          commit(path, button->isChecked());
          finish(path);
        });
    }
    binding.m_register(path, button, static_cast<bool>(editor),
      [=] (const PropertyDescriptor& property) {
        auto value = std::get_if<bool>(&property.m_value);
        button->setChecked(value && *value && !property.m_is_mixed);
      });
    return button;
  }

  QToolButton* make_action_button(const Binding& binding, Glyph glyph,
      const QString& tip, const char* action,
      const char* unchecked_action = nullptr) {
    auto button = make_icon_button(glyph, tip);
    bind_action(binding, *button, action, unchecked_action);
    auto command =
      binding.m_actions ? binding.m_actions->find(action) : nullptr;
    if(command && !command->shortcut().isEmpty()) {
      button->setToolTip(translate("inspector", tip + " (%1)").arg(
        to_xd_tool_tip_shortcut_text(command->shortcut())));
    }
    return button;
  }

  class InsetIconEngine : public QIconEngine {
    public:
      InsetIconEngine(QIcon icon, QSizeF size, double side)
        : m_icon(std::move(icon)),
          m_size(size),
          m_side(side) {}

      void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode,
          QIcon::State state) override {
        auto scale = rect.width() / m_size.width();
        auto side = static_cast<int>(std::lround(m_side * scale));
        m_icon.paint(painter, QRect(rect.left(), rect.bottom() + 1 - side,
          side, side), Qt::AlignCenter, mode, state);
      }

      QPixmap pixmap(const QSize& size, QIcon::Mode mode,
          QIcon::State state) override {
        return scaledPixmap(size, mode, state, 1);
      }

      QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode,
          QIcon::State state, qreal scale) override {
        auto pixmap = QPixmap(size * scale);
        pixmap.fill(Qt::transparent);
        {
          auto painter = QPainter(&pixmap);
          paint(&painter, QRect(QPoint(0, 0), size * scale), mode, state);
        }
        pixmap.setDevicePixelRatio(scale);
        return pixmap;
      }

      QIconEngine* clone() const override {
        return new InsetIconEngine(m_icon, m_size, m_side);
      }

    private:
      QIcon m_icon;
      QSizeF m_size;
      double m_side;
  };

  class ElidedToolButton : public QToolButton {
    protected:
      void paintEvent(QPaintEvent*) override {
        auto option = QStyleOptionToolButton();
        initStyleOption(&option);
        auto overflow = sizeHint().width() - width();
        if(overflow > 0) {
          option.text = fontMetrics().elidedText(option.text, Qt::ElideRight,
            fontMetrics().horizontalAdvance(option.text) - overflow);
        }
        auto painter = QStylePainter(this);
        painter.drawComplexControl(QStyle::CC_ToolButton, option);
      }

      void resizeEvent(QResizeEvent* event) override {
        QToolButton::resizeEvent(event);
        setToolTip(sizeHint().width() > width() ? text() : QString());
      }
  };

  class StateRow : public QWidget {
    public:
      std::function<void ()> m_select;
      std::function<void (const QString& name)> m_rename;
      std::function<void (const QPoint& position)> m_open_menu;
      std::function<void ()> m_finish_names;
      std::function<void (const QPoint& position)> m_drag;
      std::function<void (bool is_dropped)> m_end_drag;
      std::function<void ()> m_release;
      QLabel* m_label = nullptr;

      bool is_editing() const {
        return m_line;
      }

      void edit() {
        if(m_line || !m_rename) {
          return;
        }
        m_line = new QLineEdit();
        m_line->setObjectName("state_name");
        m_line->setAccessibleName(m_label->text());
        m_line->setFixedHeight(STATE_NAME_HEIGHT);
        m_line->setMaxLength(std::max(
          STATE_NAME_LENGTH, static_cast<int>(m_label->text().size())));
        m_line->setText(m_label->text());
        bind_field_keys(*m_line, [=, this, line = m_line] {
          line->setText(m_label->text());
        }, m_release);
        QObject::connect(m_line, &QLineEdit::editingFinished, this, [this] {
          finish();
        });
        auto row = static_cast<QHBoxLayout*>(layout());
        row->insertWidget(row->indexOf(m_label), m_line, 1);
        m_label->hide();
        show();
        m_line->show();
        m_line->setFocus(Qt::OtherFocusReason);
        m_line->selectAll();
      }

      void finish() {
        if(!m_line) {
          return;
        }
        auto line = std::exchange(m_line, nullptr);
        auto name = line->text().trimmed();
        auto is_focused = line->window()->focusWidget() == line;
        line->clearFocus();
        line->hide();
        line->deleteLater();
        m_label->show();
        if(is_focused) {
          m_release();
        }
        if(!name.isEmpty() && name != m_label->text()) {
          m_rename(name);
        }
      }

    protected:
      void mousePressEvent(QMouseEvent* event) override {
        if(event->button() == Qt::LeftButton && m_select) {
          m_finish_names();
          if(m_drag) {
            m_press = event->position().toPoint();
          } else {
            m_select();
          }
          event->accept();
          return;
        }
        QWidget::mousePressEvent(event);
      }

      void mouseMoveEvent(QMouseEvent* event) override {
        if(!m_press) {
          QWidget::mouseMoveEvent(event);
          return;
        }
        auto distance = event->position().toPoint() - *m_press;
        if(!m_is_dragging && distance.manhattanLength() >=
            QApplication::startDragDistance()) {
          m_is_dragging = true;
          grabKeyboard();
        }
        if(m_is_dragging) {
          m_position = event->globalPosition().toPoint();
          m_drag(m_position);
          if(!m_timer) {
            m_timer = new QTimer(this);
            m_timer->setInterval(STATE_SCROLL_INTERVAL);
            QObject::connect(m_timer, &QTimer::timeout, this, [this] {
              m_drag(m_position);
            });
          }
          m_timer->start();
        }
        event->accept();
      }

      void mouseReleaseEvent(QMouseEvent* event) override {
        if(event->button() != Qt::LeftButton || !m_press) {
          QWidget::mouseReleaseEvent(event);
          return;
        }
        event->accept();
        if(m_is_dragging) {
          end_drag(true);
        } else {
          m_press.reset();
          m_select();
        }
      }

      void keyPressEvent(QKeyEvent* event) override {
        if(m_is_dragging && event->key() == Qt::Key_Escape) {
          end_drag(false);
          event->accept();
          return;
        }
        QWidget::keyPressEvent(event);
      }

      void mouseDoubleClickEvent(QMouseEvent* event) override {
        if(event->button() == Qt::LeftButton && m_rename &&
            property("selected").toBool() &&
            m_label->geometry().contains(event->position().toPoint())) {
          edit();
          event->accept();
          return;
        }
        QWidget::mouseDoubleClickEvent(event);
      }

      void contextMenuEvent(QContextMenuEvent* event) override {
        if(m_open_menu) {
          m_open_menu(event->globalPos());
          event->accept();
          return;
        }
        QWidget::contextMenuEvent(event);
      }

    private:
      QLineEdit* m_line = nullptr;
      std::optional<QPoint> m_press;
      QPoint m_position;
      QTimer* m_timer = nullptr;
      bool m_is_dragging = false;

      void end_drag(bool is_dropped) {
        m_press.reset();
        m_is_dragging = false;
        m_timer->stop();
        releaseKeyboard();
        m_end_drag(is_dropped);
      }
  };

  class StateArea : public OverlayScrollArea {
    public:
      StateArea()
          : m_content(new QWidget()),
            m_layout(new QVBoxLayout(m_content)),
            m_indicator(new QFrame(m_content)) {
        setObjectName("states_scroll");
        setFrameShape(QFrame::NoFrame);
        setFocusPolicy(Qt::NoFocus);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setWidgetResizable(true);
        m_content->setObjectName("states_content");
        m_layout->setContentsMargins(0, 0, 0, 0);
        m_layout->setSpacing(0);
        m_indicator->setObjectName("state_drop_indicator");
        m_indicator->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_indicator->hide();
        setWidget(m_content);
      }

      void add(StateRow& row) {
        m_layout->addWidget(&row);
        setFixedHeight(
          std::min(m_layout->count() * STATE_ROW_HEIGHT, STATE_LIST_HEIGHT));
      }

      void reveal(StateRow& row) {
        QTimer::singleShot(0, &row, [this, &row] {
          ensureWidgetVisible(&row, 0, 0);
        });
      }

      QPoint reach(const QPoint& position) {
        auto point = m_content->mapFromGlobal(position);
        ensureVisible(0, point.y(), 0, 0);
        return point;
      }

      void show_indicator(int edge) {
        auto top = std::clamp(edge - STATE_DROP_INDICATOR_HEIGHT / 2, 0,
          m_content->height() - STATE_DROP_INDICATOR_HEIGHT);
        m_indicator->setGeometry(
          0, top, m_content->width(), STATE_DROP_INDICATOR_HEIGHT);
        m_indicator->raise();
        m_indicator->show();
      }

      void hide_indicator() {
        m_indicator->hide();
      }

    private:
      QWidget* m_content;
      QVBoxLayout* m_layout;
      QFrame* m_indicator;
  };

  class RenameFilter : public QObject {
    public:
      using QObject::QObject;

    protected:
      bool eventFilter(QObject* watched, QEvent* event) override {
        if(event->type() == QEvent::MouseButtonDblClick) {
          auto line = static_cast<QLineEdit*>(watched);
          if(line->isReadOnly() && line->isEnabled()) {
            line->setReadOnly(false);
            line->setFocus(Qt::MouseFocusReason);
            line->selectAll();
            return true;
          }
        }
        return QObject::eventFilter(watched, event);
      }
  };

  QToolButton* make_text_button(const Binding& binding, const QString& text,
      const char* action, std::optional<Glyph> glyph = std::nullopt,
      QToolButton* button = nullptr) {
    if(!button) {
      button = new QToolButton();
    }
    button->setObjectName("text_button");
    button->setFocusPolicy(Qt::NoFocus);
    button->setText(translate("inspector", text));
    if(glyph) {
      button->setIcon(get_icon(*glyph));
      button->setIconSize(QSize(18, 18));
      button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    }
    if(action) {
      bind_action(binding, *button, action);
    } else {
      button->setEnabled(false);
    }
    return button;
  }

  QToolButton* make_command_button(const Binding& binding,
      const QString& text, const std::string& path) {
    auto button = make_text_button(binding, text, nullptr);
    auto probe = PropertyDescriptor();
    probe.m_path = path;
    auto editor = binding.m_editor(probe);
    button->setAccessibleName(translate("inspector", text));
    button->setEnabled(binding.m_is_enabled && editor);
    if(editor) {
      QObject::connect(button, &QToolButton::clicked, button,
        [=, commit = binding.m_commit, finish = binding.m_finish] {
          commit(path, true);
          finish(path);
        });
    }
    return button;
  }

  struct SectionFrame {
    QWidget* m_widget;
    QVBoxLayout* m_layout;
    QHBoxLayout* m_header;
  };

  struct SectionMetrics {
    int m_left;
    int m_top;
    int m_gap;
    int m_spacing;
    int m_bottom;
  };

  SectionMetrics get_section_metrics(std::string_view path) {
    if(path == "align") {
      return SectionMetrics(ALIGN_MARGIN, 0, 0, SECTION_SPACING, 0);
    } else if(path == "boolean") {
      return SectionMetrics(13, 11, 0, SECTION_SPACING, 12);
    } else if(path == "component") {
      return SectionMetrics(13, 11, SECTION_SPACING, SECTION_SPACING, 10);
    } else if(path == "transform") {
      return SectionMetrics(13, 11, 14, TRANSFORM_SPACING, 17);
    } else if(path == "layout") {
      return SectionMetrics(SIDE_MARGIN, 14, 20, SECTION_SPACING, 15);
    } else if(path == "scrolling") {
      return SectionMetrics(
        SIDE_MARGIN, 11, SECTION_SPACING, SECTION_SPACING, 30);
    } else if(path == "text") {
      return SectionMetrics(SIDE_MARGIN, 14, 19, TEXT_ROW_SPACING, 26);
    } else if(path == "appearance" || path == "effects") {
      return SectionMetrics(
        SIDE_MARGIN, 14, SECTION_SPACING, SECTION_SPACING, 21);
    } else if(path == "export") {
      return SectionMetrics(
        SIDE_MARGIN, 12, SECTION_SPACING, SECTION_SPACING, 13);
    } else if(path == "grid") {
      return SectionMetrics(SIDE_MARGIN, 14, 15, SECTION_SPACING, 30);
    }
    return SectionMetrics(
      SIDE_MARGIN, 14, SECTION_SPACING, SECTION_SPACING, 16);
  }

  SectionFrame make_section(const QString& title,
      std::optional<Feature> feature, const SectionMetrics& metrics) {
    auto widget = new QWidget();
    widget->setObjectName("inspector_section");
    auto layout = new QVBoxLayout(widget);
    layout->setContentsMargins(
      metrics.m_left, metrics.m_top, SIDE_MARGIN, metrics.m_bottom);
    layout->setSpacing(metrics.m_spacing);
    auto header = static_cast<QHBoxLayout*>(nullptr);
    if(!title.isEmpty()) {
      auto row = make_row(header, HEADING_SPACING);
      auto extra = std::max(0, metrics.m_gap - metrics.m_spacing);
      header->setContentsMargins(0, 0, 0, extra);
      auto heading = translate("inspector.section", title);
      header->addWidget(make_label(heading.toUpper(), "section_heading"));
      if(feature) {
        auto info = new QLabel();
        info->setFixedSize(INFO_ICON_SIZE, INFO_ICON_SIZE);
        info->setPixmap(make_icon(Glyph::INFO, INFO_ICON_COLOR).pixmap(
          QSize(INFO_ICON_SIZE, INFO_ICON_SIZE)));
        info->setToolTip(heading);
        set_feature(*info, *feature);
        header->addWidget(info);
      }
      header->addStretch(1);
      row->setFixedHeight(HEADER_HEIGHT + extra);
      layout->addWidget(row);
    }
    return SectionFrame(widget, layout, header);
  }

  QWidget* make_number(const Binding& binding, const std::string& path,
      const QString& label = QString(), std::optional<Glyph> glyph =
      std::nullopt, int width = 0) {
    auto property = binding.m_find(path);
    if(!property) {
      return nullptr;
    }
    auto editor = binding.m_editor(*property);
    auto display = get_display(path, editor);
    auto layout = static_cast<QHBoxLayout*>(nullptr);
    auto container = make_row(layout, 6);
    if(glyph) {
      layout->addWidget(make_icon_label(*glyph));
    } else if(!label.isEmpty()) {
      auto text = make_label(label);
      text->setContentsMargins(0, 0, 0, LABEL_BASELINE_MARGIN);
      layout->addWidget(text, 0, Qt::AlignBottom);
    }
    auto line = new FieldLine();
    line->setObjectName("number_field");
    line->setProperty("inspector", true);
    line->setAccessibleName(translate("inspector", property->m_label));
    line->setEnabled(binding.m_is_enabled && !property->m_is_read_only);
    line->setReadOnly(!editor);
    if(width > 0) {
      line->setFixedWidth(width);
    } else {
      line->setMinimumWidth(NUMBER_MINIMUM_WIDTH);
    }
    layout->addWidget(line, 1);
    auto is_integer = std::holds_alternative<int>(property->m_value);
    auto shown = std::make_shared<QString>();
    auto is_mixed = std::make_shared<bool>(false);
    auto is_stepped_when_mixed = !path.starts_with("transform.") &&
      !path.starts_with("layout.");
    auto scale = display.m_scale;
    auto suffix = display.m_suffix;
    auto minimum = editor ? editor->m_minimum : std::nullopt;
    auto maximum = editor ? editor->m_maximum : std::nullopt;
    auto decimals = display.m_decimals;
    auto is_whole = editor && editor->m_is_whole;
    auto word = editor ? editor->m_word : QString();
    auto parse = [=] (const QString& text) -> std::optional<double> {
      auto value = evaluate_number(text, suffix);
      if(!value || (is_whole && *value != std::floor(*value))) {
        return std::nullopt;
      }
      auto number = *value / scale;
      if(minimum) {
        number = std::max(number, *minimum);
      }
      if(maximum) {
        number = std::min(number, *maximum);
      }
      return number;
    };
    auto to_value = [=] (double number) -> PropertyValue {
      if(is_integer) {
        return static_cast<int>(std::lround(number));
      }
      return number;
    };
    auto commit = [=, commit = binding.m_commit] (double number) {
      commit(path, to_value(number));
    };
    if(editor) {
      auto cancel = [=, cancel = binding.m_cancel] {
        cancel(path);
        line->setText(*shown);
      };
      QObject::connect(line, &QLineEdit::editingFinished, line,
        [=, commit_word = binding.m_commit] {
          if(line->text() == *shown) {
            cancel();
          } else if(auto number = parse(line->text())) {
            commit(*number);
          } else if(!word.isEmpty() && line->text().trimmed() == word) {
            commit_word(path, word);
          } else {
            cancel();
          }
        });
      if(editor->m_is_live) {
        QObject::connect(line, &QLineEdit::textEdited, line,
          [=, preview = binding.m_preview] (const QString& text) {
            if(auto number = parse(text)) {
              preview(path, to_value(*number));
            }
          });
      }
      bind_field_keys(*line, cancel, binding.m_release);
      line->m_step = [=] (int steps) {
        if(*is_mixed && !is_stepped_when_mixed) {
          return;
        }
        auto base = 0.0;
        if(!line->text().trimmed().isEmpty()) {
          if(auto number = parse(line->text())) {
            base = *number;
          } else {
            return;
          }
        }
        if(auto number = parse(QString::number(base * scale + steps))) {
          commit(*number);
        }
      };
      line->m_leave = [=, finish = binding.m_finish] {
        finish(path);
      };
    }
    binding.m_register(path, line, static_cast<bool>(editor),
      [=] (const PropertyDescriptor& property) {
        auto text = QString();
        *is_mixed = property.m_is_mixed;
        if(property.m_is_mixed) {
          line->setPlaceholderText(EM_DASH);
        } else if(auto number = std::get_if<double>(&property.m_value)) {
          line->setPlaceholderText(QString());
          text = format_field_number(*number * scale, decimals) + suffix;
        } else if(auto number = std::get_if<int>(&property.m_value)) {
          line->setPlaceholderText(QString());
          text = to_text(*number) + suffix;
        }
        *shown = text;
        if(line->text() != text) {
          line->setText(text);
        }
      });
    return container;
  }

  QWidget* make_text_field(const Binding& binding, const std::string& path,
      const QString& text, bool is_entered = false) {
    auto property = binding.m_find(path);
    if(!property) {
      return nullptr;
    }
    auto placeholder = translate("inspector", text);
    auto editor = binding.m_editor(*property);
    auto line = new FieldLine();
    line->setObjectName("text_field");
    line->setProperty("inspector", true);
    line->setAccessibleName(translate("inspector", property->m_label));
    line->setPlaceholderText(placeholder);
    line->setEnabled(binding.m_is_enabled);
    line->setReadOnly(!editor);
    auto shown = std::make_shared<QString>();
    if(editor) {
      bind_field_keys(*line, [=] {
        line->setText(*shown);
      }, binding.m_release);
    }
    if(editor && is_entered) {
      QObject::connect(line, &QLineEdit::editingFinished, line,
        [=, commit = binding.m_commit, finish = binding.m_finish] {
          if(line->isModified()) {
            line->setModified(false);
            commit(path, line->text());
          }
          finish(path);
        });
    } else if(editor) {
      QObject::connect(line, &QLineEdit::textEdited, line,
        [=, commit = binding.m_commit] (const QString& text) {
          commit(path, text);
        });
      QObject::connect(line, &QLineEdit::editingFinished, line,
        [=, finish = binding.m_finish] {
          finish(path);
        });
    }
    binding.m_register(path, line, static_cast<bool>(editor),
      [=] (const PropertyDescriptor& property) {
        auto text = property.m_is_mixed ? QString() : to_text(property.m_value);
        line->setPlaceholderText(property.m_is_mixed ? EM_DASH : placeholder);
        *shown = text;
        if(line->text() != text) {
          line->setText(text);
        }
      });
    return line;
  }

  QCheckBox* make_check(const Binding& binding, const std::string& path,
      const QString& text = QString()) {
    auto property = binding.m_find(path);
    if(!property) {
      return nullptr;
    }
    auto editor = binding.m_editor(*property);
    auto box = new QCheckBox(translate("inspector", text));
    if(text.isEmpty()) {
      box->setFixedWidth(CHECK_SIZE);
    }
    box->setFocusPolicy(Qt::NoFocus);
    box->setAccessibleName(translate("inspector", property->m_label));
    box->setEnabled(binding.m_is_enabled && editor);
    if(editor) {
      QObject::connect(box, &QCheckBox::clicked, box,
        [=, commit = binding.m_commit, finish = binding.m_finish] {
          auto is_checked = box->checkState() != Qt::Unchecked;
          box->setTristate(false);
          commit(path, is_checked);
          finish(path);
        });
    }
    binding.m_register(path, box, static_cast<bool>(editor),
      [=] (const PropertyDescriptor& property) {
        if(property.m_is_mixed) {
          box->setTristate(true);
          box->setCheckState(Qt::PartiallyChecked);
        } else if(auto value = std::get_if<bool>(&property.m_value)) {
          box->setTristate(false);
          box->setChecked(*value);
        }
      });
    return box;
  }

  QWidget* make_switch(const Binding& binding, const std::string& path) {
    auto property = binding.m_find(path);
    if(!property) {
      return nullptr;
    }
    auto editor = binding.m_editor(*property);
    auto toggle = new Switch();
    toggle->setAccessibleName(translate("inspector", property->m_label));
    toggle->setEnabled(binding.m_is_enabled && editor);
    if(editor) {
      QObject::connect(toggle, &QAbstractButton::clicked, toggle,
        [=, commit = binding.m_commit, finish = binding.m_finish] {
          commit(path, toggle->isChecked());
          finish(path);
        });
    }
    binding.m_register(path, toggle, static_cast<bool>(editor),
      [=] (const PropertyDescriptor& property) {
        if(auto value = std::get_if<bool>(&property.m_value)) {
          toggle->setChecked(*value && !property.m_is_mixed);
        }
      });
    return toggle;
  }

  QComboBox* make_combo(const Binding& binding, const std::string& path,
      const char* name = "choice_field") {
    auto property = binding.m_find(path);
    if(!property) {
      return nullptr;
    }
    auto editor = binding.m_editor(*property);
    auto box = new ChoiceBox();
    box->setObjectName(name);
    box->setFocusPolicy(Qt::NoFocus);
    box->setAccessibleName(translate("inspector", property->m_label));
    box->setPlaceholderText(EM_DASH);
    auto options = std::make_shared<QStringList>();
    if(auto choice = std::get_if<Choice>(&property->m_value)) {
      *options = choice->m_options;
    } else {
      options->push_back(to_text(property->m_value));
    }
    auto is_translated = std::holds_alternative<Choice>(property->m_value) &&
      path != "component.state";
    auto populate = [=] {
      box->clear();
      for(auto i = 0; i != options->size(); ++i) {
        if(is_translated) {
          box->addItem(translate("inspector." + path, (*options)[i]), i);
        } else {
          box->addItem((*options)[i], i);
        }
        if(path.ends_with("blend_mode") &&
            BLEND_SEPARATORS.contains((*options)[i])) {
          box->insertSeparator(box->count());
        }
      }
    };
    populate();
    box->setEnabled(binding.m_is_enabled && editor);
    if(editor) {
      QObject::connect(box, &QComboBox::activated, box,
        [=, commit = binding.m_commit, finish = binding.m_finish] (
            int index) {
          auto data = box->itemData(index);
          if(!data.isValid()) {
            return;
          }
          commit(path, Choice(data.toInt(), *options));
          finish(path);
        });
    }
    binding.m_register(path, box, static_cast<bool>(editor),
      [=] (const PropertyDescriptor& property) {
        auto index = -1;
        if(property.m_is_mixed) {
          index = -1;
        } else if(auto choice = std::get_if<Choice>(&property.m_value)) {
          if(choice->m_options != *options) {
            *options = choice->m_options;
            auto blocker = QSignalBlocker(box);
            populate();
            box->setCurrentIndex(-1);
          }
          index = box->findData(choice->m_index);
        } else {
          box->setItemText(0, to_text(property.m_value));
          index = 0;
        }
        if(box->currentIndex() != index) {
          box->setCurrentIndex(index);
        }
      });
    return box;
  }

  FontBox* make_font_field(const Binding& binding, const std::string& path) {
    auto property = binding.m_find(path);
    if(!property) {
      return nullptr;
    }
    auto editor = binding.m_editor(*property);
    auto box = new FontBox();
    box->setObjectName("underlined_choice");
    box->setProperty("inspector", true);
    box->setAccessibleName(translate("inspector", property->m_label));
    box->setEnabled(binding.m_is_enabled && editor);
    complete_font_choices(*box);
    present_font_choices(*box);
    if(editor) {
      auto choose = [=, commit = binding.m_commit,
          finish = binding.m_finish] (int index) {
        auto data = index < 0 ? QVariant() : box->itemData(index);
        if(!data.isValid() || data.toString() == box->get_value()) {
          box->revert();
          return;
        }
        auto name = data.toString();
        box->set_value(name, false);
        commit(path, name);
        finish(path);
      };
      QObject::connect(box, &QComboBox::activated, box, choose);
      QObject::connect(box->lineEdit(), &QLineEdit::editingFinished, box,
        [=] {
          choose(find_font_choice(*box, box->currentText()));
        });
      bind_field_keys(*box, [=] {
        box->revert();
      }, binding.m_release);
    }
    binding.m_register(path, box, static_cast<bool>(editor),
      [=] (const PropertyDescriptor& property) {
        box->set_value(property.m_is_mixed ? QString() :
          to_text(property.m_value), property.m_is_mixed);
      });
    return box;
  }

  struct Segment {
    int m_index;
    Glyph m_glyph;
    QString m_tip;
  };

  void set_segment_edges(const std::vector<QToolButton*>& buttons) {
    for(auto i = std::size_t(0); i != buttons.size(); ++i) {
      auto edge = buttons.size() == 1 ? "both" : i == 0 ? "left" :
        i + 1 == buttons.size() ? "right" : "middle";
      buttons[i]->setProperty("edge", edge);
    }
  }

  QWidget* make_segments(const Binding& binding, const std::string& path,
      std::vector<Segment> segments, bool is_toggle = false,
      int width = SEGMENT_SIZE, int height = SEGMENT_SIZE) {
    auto property = binding.m_find(path);
    if(!property) {
      return nullptr;
    }
    auto editor = binding.m_editor(*property);
    auto layout = static_cast<QHBoxLayout*>(nullptr);
    auto container = make_row(layout, 0);
    auto buttons = std::make_shared<std::vector<QToolButton*>>();
    auto options = QStringList();
    if(auto choice = std::get_if<Choice>(&property->m_value)) {
      options = choice->m_options;
    }
    auto current = std::make_shared<int>(-1);
    auto is_bool = std::holds_alternative<bool>(property->m_value);
    for(auto& segment : segments) {
      auto button = make_icon_button(
        segment.m_glyph, segment.m_tip, is_toggle ? "icon_toggle" : "segment");
      button->setCheckable(true);
      if(!is_toggle) {
        button->setFixedSize(width, height);
      }
      button->setEnabled(binding.m_is_enabled && editor);
      layout->addWidget(button);
      buttons->push_back(button);
      auto index = segment.m_index;
      if(editor) {
        QObject::connect(button, &QToolButton::clicked, button,
          [=, commit = binding.m_commit, finish = binding.m_finish] {
            auto chosen = index;
            if(is_toggle && *current == index) {
              chosen = 0;
            }
            if(is_bool) {
              commit(path, chosen != 0);
            } else {
              commit(path, Choice(chosen, options));
            }
            finish(path);
          });
      }
    }
    if(is_toggle) {
      layout->setSpacing(4);
    } else {
      set_segment_edges(*buttons);
    }
    binding.m_register(path, container, static_cast<bool>(editor),
      [=] (const PropertyDescriptor& property) {
        auto index = -1;
        if(property.m_is_mixed) {
          index = -1;
        } else if(auto choice = std::get_if<Choice>(&property.m_value)) {
          index = choice->m_index;
        } else if(auto value = std::get_if<bool>(&property.m_value)) {
          index = *value ? 1 : 0;
        }
        *current = index;
        for(auto i = std::size_t(0); i != buttons->size(); ++i) {
          (*buttons)[i]->setChecked(segments[i].m_index == index);
        }
      });
    return container;
  }

  void paint_swatch(QToolButton& button, const PropertyDescriptor* property,
      const DisplayConversion* conversion) {
    auto ratio = button.devicePixelRatioF();
    auto pixmap = QPixmap(static_cast<int>(SWATCH_WIDTH * ratio),
      static_cast<int>(SWATCH_HEIGHT * ratio));
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    auto painter = QPainter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    auto bounds = QRectF(0.5, 0.5, SWATCH_WIDTH - 1, SWATCH_HEIGHT - 1);
    if(property && property->m_is_mixed) {
      painter.setPen(Qt::NoPen);
      painter.setBrush(MIXED_SWATCH_RING);
      painter.drawRoundedRect(bounds, 2, 2);
      painter.setBrush(MIXED_SWATCH_FILL);
      painter.drawRect(bounds.adjusted(1.5, 1.5, -1.5, -1.5));
      painter.setBrush(MIXED_SWATCH_DASH);
      painter.drawRect(QRectF(SWATCH_WIDTH / 2.0 - 4, SWATCH_HEIGHT / 2.0 - 1,
        8, 2));
      painter.setPen(QPen(MIXED_SWATCH_BORDER, 1.25));
      painter.setBrush(Qt::NoBrush);
      painter.drawRoundedRect(bounds, 2, 2);
      painter.end();
      button.setIcon(QIcon(pixmap));
      return;
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(Qt::white);
    painter.drawRoundedRect(bounds, 2, 2);
    painter.setBrush(QColor(0xD0, 0xD0, 0xD0));
    for(auto y = 0; y < SWATCH_HEIGHT; y += 6) {
      for(auto x = (y / 6) % 2 * 6; x < SWATCH_WIDTH; x += 12) {
        painter.drawRect(QRectF(x, y, 6, 6).intersected(bounds));
      }
    }
    auto fill = Fill();
    if(property && !property->m_is_mixed) {
      if(auto color = std::get_if<Color>(&property->m_value)) {
        fill = SolidFill(*color);
      } else if(auto value = std::get_if<Fill>(&property->m_value)) {
        fill = *value;
      }
    }
    if(auto solid = std::get_if<SolidFill>(&fill)) {
      painter.setBrush(to_display(to_qcolor(solid->m_color), conversion));
      painter.drawRoundedRect(bounds, 2, 2);
    } else if(auto gradient = std::get_if<GradientFill>(&fill)) {
      auto set_stops = [&] (QGradient& paint) {
        for(auto& stop : gradient->m_stops) {
          paint.setColorAt(
            std::clamp(stop.m_offset, 0.0, 1.0), to_qcolor(stop.m_color));
        }
      };
      if(std::holds_alternative<RadialGradient>(gradient->m_geometry)) {
        auto paint = QRadialGradient(bounds.center(), bounds.width() / 2);
        set_stops(paint);
        painter.setBrush(paint);
      } else if(auto angular =
          std::get_if<AngularGradient>(&gradient->m_geometry)) {
        auto paint = QConicalGradient(bounds.center(), -angular->m_rotation);
        for(auto& stop : gradient->m_stops) {
          paint.setColorAt(1 - std::clamp(stop.m_offset, 0.0, 1.0),
            to_qcolor(stop.m_color));
        }
        painter.setBrush(paint);
      } else {
        auto paint = QLinearGradient(bounds.topLeft(), bounds.topRight());
        set_stops(paint);
        painter.setBrush(paint);
      }
      auto brush = painter.brush();
      paint_for_display(painter, bounds.adjusted(-1, -1, 1, 1), conversion,
        [&] (QPainter& painter) {
          painter.setPen(Qt::NoPen);
          painter.setBrush(brush);
          painter.drawRoundedRect(bounds, 2, 2);
        });
    } else if(std::holds_alternative<ImageFill>(fill)) {
      painter.setBrush(QColor(0x9A, 0xB8, 0xD6));
      painter.drawRoundedRect(bounds, 2, 2);
      painter.setBrush(QColor(0x5C, 0x8A, 0x5C));
      painter.drawPolygon(QList<QPointF>({QPointF(4, SWATCH_HEIGHT - 3),
        QPointF(12, 6), QPointF(20, SWATCH_HEIGHT - 3)}));
    }
    painter.setPen(QPen(Colors::BORDER, 1));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(bounds, 2, 2);
    painter.end();
    button.setIcon(QIcon(pixmap));
  }

  QToolButton* make_swatch(const Binding& binding, const std::string& path) {
    auto button = new QToolButton();
    button->setObjectName("swatch");
    button->setFocusPolicy(Qt::NoFocus);
    button->setAutoRaise(true);
    button->setIconSize(QSize(SWATCH_WIDTH, SWATCH_HEIGHT));
    button->setFixedSize(SWATCH_WIDTH + 4, SWATCH_HEIGHT + 4);
    auto property = binding.m_find(path);
    auto editor = property ? binding.m_editor(*property) : nullptr;
    button->setEnabled(binding.m_is_enabled);
    if(property) {
      button->setAccessibleName(translate("inspector", property->m_label));
    }
    if(editor) {
      QObject::connect(button, &QToolButton::clicked, button,
        [=, pick = binding.m_pick] {
          if(pick) {
            pick(*button, path);
          }
        });
    }
    if(property) {
      binding.m_register(path, button, static_cast<bool>(editor),
        [=, conversion = binding.m_conversion] (
            const PropertyDescriptor& property) {
          paint_swatch(*button, &property, conversion());
        });
    } else {
      paint_swatch(*button, nullptr, nullptr);
    }
    return button;
  }

  QToolButton* make_eyedropper(
      const Binding& binding, const std::string& color_path) {
    auto dropper =
      make_icon_button(Glyph::EYEDROPPER, "Pick color from screen");
    dropper->setObjectName("icon_toggle");
    dropper->setProperty("color_path", QString::fromStdString(color_path));
    auto probe = PropertyDescriptor();
    probe.m_path = color_path;
    auto property = binding.m_find(color_path);
    auto editor = binding.m_editor(property ? *property : probe);
    dropper->setEnabled(binding.m_is_enabled && editor);
    if(editor) {
      QObject::connect(dropper, &QToolButton::clicked, dropper,
        [=, commit = binding.m_commit, finish = binding.m_finish] {
          pick_screen_color([=] (const Color& color) {
            commit(color_path, color);
            finish(color_path);
          });
        });
    }
    return dropper;
  }

  QWidget* make_style_row(const Binding& binding, const std::string& path,
      const QString& label, const std::string& swatch_path,
      const std::string& dropper_path, bool is_first) {
    auto layout = static_cast<QHBoxLayout*>(nullptr);
    auto row = make_row(layout, 14);
    auto lead = is_first ? STYLE_ROW_LEAD : 0;
    layout->setContentsMargins(0, lead, 0, 0);
    row->setFixedHeight(STYLE_ROW_HEIGHT + lead);
    if(auto box = make_check(binding, path)) {
      layout->addWidget(box);
    }
    layout->addWidget(make_swatch(binding, swatch_path));
    layout->addWidget(make_label(label, "row_label"), 1);
    if(!dropper_path.empty()) {
      layout->addWidget(make_eyedropper(binding, dropper_path));
    }
    return row;
  }

  QWidget* make_slider_block(
      const QString& label, QWidget& slider, QWidget* field) {
    auto block = new QWidget();
    auto grid = new QGridLayout(block);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(16);
    grid->setVerticalSpacing(0);
    grid->addWidget(make_label(label), 0, 0);
    grid->addWidget(&slider, 1, 0);
    grid->setRowMinimumHeight(1, SLIDER_ROW_HEIGHT);
    grid->setColumnStretch(0, 1);
    if(field) {
      field->layout()->setContentsMargins(0, SLIDER_FIELD_OFFSET, 0, 0);
      grid->addWidget(field, 0, 1, 2, 1, Qt::AlignTop);
    }
    return block;
  }

  QWidget* make_slider(const Binding& binding, const std::string& path,
      const QString& label, double minimum, double maximum) {
    auto property = binding.m_find(path);
    if(!property) {
      return nullptr;
    }
    auto editor = binding.m_editor(*property);
    auto display = get_display(path, editor);
    auto slider = new Slider();
    slider->setObjectName("opacity_slider");
    slider->setAccessibleName(translate("inspector", property->m_label));
    slider->setFocusPolicy(Qt::NoFocus);
    auto scale = display.m_scale;
    slider->setRange(static_cast<int>(std::lround(minimum * scale)),
      static_cast<int>(std::lround(maximum * scale)));
    slider->setEnabled(binding.m_is_enabled && editor);
    auto container = make_slider_block(label, *slider,
      make_number(binding, path, QString(), std::nullopt, 44));
    if(editor) {
      QObject::connect(slider, &QSlider::sliderMoved, slider,
        [=, commit = binding.m_commit] (int value) {
          commit(path, value / scale);
        });
      QObject::connect(slider, &QSlider::sliderReleased, slider,
        [=, finish = binding.m_finish] {
          finish(path);
        });
    }
    binding.m_register(path, slider, false,
      [=] (const PropertyDescriptor& property) {
        if(auto value = std::get_if<double>(&property.m_value)) {
          if(!slider->isSliderDown()) {
            slider->setValue(static_cast<int>(std::lround(*value * scale)));
          }
        }
      });
    return container;
  }

  void build_align(const Binding& binding, QVBoxLayout& layout) {
    auto margins = layout.contentsMargins();
    layout.setContentsMargins(
      ALIGN_MARGIN, margins.top(), ALIGN_MARGIN, margins.bottom());
    auto row_layout = static_cast<QHBoxLayout*>(nullptr);
    auto row = make_row(row_layout, 2);
    row->setFixedHeight(ALIGN_ROW_HEIGHT);
    auto add = [&] (Glyph glyph, const QString& tip, const char* action) {
      row_layout->addWidget(make_action_button(binding, glyph, tip, action),
        0, Qt::AlignVCenter);
    };
    add(Glyph::ALIGN_TOP, "Align Top", "object.align.top");
    add(Glyph::ALIGN_MIDDLE, "Align Middle (Vertically)",
      "object.align.middle");
    add(Glyph::ALIGN_BOTTOM, "Align Bottom", "object.align.bottom");
    add(Glyph::DISTRIBUTE_HORIZONTALLY, "Distribute Horizontally",
      "object.distribute.horizontally");
    row_layout->addSpacing(5);
    row_layout->addWidget(make_rule(Qt::Vertical));
    row_layout->addSpacing(4);
    add(Glyph::ALIGN_LEFT, "Align Left", "object.align.left");
    add(Glyph::ALIGN_CENTER, "Align Center (Horizontally)",
      "object.align.center");
    add(Glyph::ALIGN_RIGHT, "Align Right", "object.align.right");
    add(Glyph::DISTRIBUTE_VERTICALLY, "Distribute Vertically",
      "object.distribute.vertically");
    layout.addWidget(row);
  }

  void build_boolean(const Binding& binding, QVBoxLayout& layout) {
    auto row_layout = static_cast<QHBoxLayout*>(nullptr);
    auto row = make_row(row_layout, 2);
    auto is_grid = static_cast<bool>(binding.m_find("layout.repeat_grid"));
    auto grid_button = make_text_button(binding, "Repeat Grid",
      is_grid ? "object.ungroup" : "object.repeat_grid", Glyph::REPEAT_GRID,
      new ElidedToolButton());
    grid_button->setMinimumWidth(TEXT_BUTTON_MINIMUM_WIDTH);
    grid_button->setProperty("repeat_grid", true);
    grid_button->setFixedHeight(REPEAT_GRID_HEIGHT);
    grid_button->setIcon(QIcon(new InsetIconEngine(
      get_icon(Glyph::REPEAT_GRID), REPEAT_GRID_ICON_SIZE, 18)));
    grid_button->setIconSize(REPEAT_GRID_ICON_SIZE.toSize());
    grid_button->setCheckable(true);
    grid_button->setChecked(is_grid);
    if(!is_grid) {
      set_feature(*grid_button, Feature::REPEAT_GRID);
    } else if(auto ungroup = binding.m_actions ?
        binding.m_actions->find("object.ungroup") : nullptr) {
      grid_button->setToolTip(translate("inspector", "Ungroup Grid (%1)").
        arg(to_xd_tool_tip_shortcut_text(ungroup->shortcut())));
    }
    row_layout->addWidget(grid_button);
    row_layout->addStretch(1);
    auto is_split = get_language() != Language::ENGLISH;
    if(is_split) {
      layout.addWidget(row);
      layout.addSpacing(BOOLEAN_ROW_GAP - layout.spacing());
      row = make_row(row_layout, 0);
    }
    auto buttons = std::make_shared<std::vector<QToolButton*>>();
    for(auto [glyph, tip, action] : {
        std::tuple(Glyph::BOOLEAN_ADD, "Add", "object.path.add"),
        std::tuple(Glyph::BOOLEAN_SUBTRACT, "Subtract", "object.path.subtract"),
        std::tuple(
          Glyph::BOOLEAN_INTERSECT, "Intersect", "object.path.intersect"),
        std::tuple(Glyph::BOOLEAN_EXCLUDE, "Exclude Overlap",
          "object.path.exclude")}) {
      auto button = make_action_button(binding, glyph, tip, action);
      button->setCheckable(true);
      button->setFixedWidth(BOOLEAN_BUTTON_WIDTH);
      button->setIconSize(QSize(BOOLEAN_ICON_SIZE, BOOLEAN_ICON_SIZE));
      row_layout->addWidget(button);
      buttons->push_back(button);
    }
    row_layout->setSpacing(0);
    if(is_split) {
      row_layout->addStretch(1);
    } else {
      auto margins = layout.contentsMargins();
      margins.setRight(BOOLEAN_RIGHT_MARGIN);
      layout.setContentsMargins(margins);
    }
    if(binding.m_find("boolean.operation")) {
      binding.m_register("boolean.operation", row, false,
        [=] (const PropertyDescriptor& property) {
          auto choice = std::get_if<Choice>(&property.m_value);
          for(auto i = std::size_t(0); i != buttons->size(); ++i) {
            (*buttons)[i]->setChecked(choice && !property.m_is_mixed &&
              choice->m_index == static_cast<int>(i));
          }
        });
    }
    layout.addWidget(row);
  }

  StateRow* make_state_row(const Binding& binding, int index, bool is_main) {
    auto row = new StateRow();
    row->setObjectName("state_row");
    row->setAttribute(Qt::WA_StyledBackground);
    row->setAttribute(Qt::WA_Hover);
    row->setFixedHeight(STATE_ROW_HEIGHT);
    auto layout = new QHBoxLayout(row);
    layout->setContentsMargins(STATE_ROW_LEFT +
      (index == 0 ? 0 : STATE_ROW_INDENT), 0, SIDE_MARGIN, 0);
    layout->setSpacing(STATE_ICON_SPACING);
    auto icon = new QLabel();
    icon->setObjectName("state_icon");
    icon->setFixedSize(STATE_ICON_SIZE, STATE_ICON_SIZE);
    icon->setAlignment(Qt::AlignCenter);
    layout->addWidget(icon);
    auto label = new QLabel();
    label->setObjectName("state_label");
    label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addWidget(label, 1);
    row->m_label = label;
    row->m_release = binding.m_release;
    if(index != 0) {
      return row;
    }
    if(is_main) {
      auto add = new QToolButton();
      add->setObjectName("state_action");
      add->setAutoRaise(true);
      add->setFocusPolicy(Qt::NoFocus);
      add->setFixedSize(STATE_BUTTON_SIZE, STATE_BUTTON_SIZE);
      add->setIconSize(QSize(STATE_PLUS_ICON_SIZE, STATE_PLUS_ICON_SIZE));
      add->setIcon(get_icon(Glyph::PLUS));
      auto tip = translate("inspector", "Add State");
      add->setToolTip(tip);
      add->setAccessibleName(tip);
      auto menu = new QMenu(add);
      for(auto name : {"component.add_state", "component.add_hover_state",
          "component.add_toggle_state"}) {
        if(auto action =
            binding.m_actions ? binding.m_actions->find(name) : nullptr) {
          menu->addAction(action);
        }
      }
      QObject::connect(menu, &QMenu::triggered, menu,
        [edit_state_name = binding.m_edit_state_name] {
        edit_state_name();
      });
      add->setMenu(menu);
      add->setPopupMode(QToolButton::InstantPopup);
      add->setEnabled(binding.m_is_enabled && !menu->isEmpty() &&
        !binding.m_find("component.linked"));
      layout->addWidget(add);
      return row;
    }
    auto edit = new QToolButton();
    edit->setObjectName("state_action");
    edit->setAutoRaise(true);
    edit->setFocusPolicy(Qt::NoFocus);
    edit->setFixedSize(STATE_BUTTON_SIZE, STATE_BUTTON_SIZE);
    edit->setIconSize(QSize(PENCIL_ICON_SIZE, PENCIL_ICON_SIZE));
    auto tip = translate("inspector", "Edit Main Component");
    edit->setToolTip(tip);
    edit->setAccessibleName(tip);
    auto action = binding.m_actions && binding.m_is_enabled ?
      binding.m_actions->find("object.edit_main_component") : nullptr;
    auto update = [=] {
      edit->setIcon(make_icon(Glyph::PENCIL, action && action->isEnabled() ?
        Colors::ICON : INACTIVE_ICON_COLOR));
    };
    update();
    if(action) {
      QObject::connect(action, &QAction::changed, edit, update);
      QObject::connect(edit, &QToolButton::clicked, action, [=] {
        if(action->isEnabled()) {
          action->trigger();
        }
      });
    }
    layout->addWidget(edit);
    return row;
  }

  QWidget* make_state_list(const Binding& binding, bool is_main) {
    auto path = std::string("component.state");
    auto property = binding.m_find(path);
    if(!property || !std::holds_alternative<Choice>(property->m_value)) {
      return nullptr;
    }
    auto editor = binding.m_editor(*property);
    auto is_editable = editor && binding.m_is_enabled;
    auto has_editor = [&] (const std::string& path) {
      auto probe = PropertyDescriptor();
      probe.m_path = path;
      return is_main && is_editable && !binding.m_find("component.linked") &&
        binding.m_editor(probe);
    };
    auto name_path = std::string("component.state_name");
    auto is_renamable = has_editor(name_path);
    auto removal_path = std::string("component.removed_state");
    auto is_removable = has_editor(removal_path);
    auto move_path = std::string("component.moved_state");
    auto is_movable = has_editor(move_path);
    auto list = new QWidget();
    auto layout = new QVBoxLayout(list);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto area = std::make_shared<StateArea*>(nullptr);
    auto rows = std::make_shared<std::vector<StateRow*>>();
    auto revealed = std::make_shared<int>(-1);
    auto options = std::make_shared<QStringList>();
    auto target = std::make_shared<std::optional<int>>();
    auto finish_name = [=] {
      auto row = std::ranges::find_if(*rows, &StateRow::is_editing);
      if(row != rows->end()) {
        (*row)->finish();
      }
    };
    auto populate = [=] (const QStringList& names) {
      for(auto row : *rows) {
        row->setProperty("selected", false);
        row->hide();
        row->deleteLater();
      }
      rows->clear();
      if(*area) {
        (*area)->hide();
        (*area)->deleteLater();
        *area = nullptr;
      }
      *revealed = -1;
      for(auto i = 0; i != names.size(); ++i) {
        auto row = make_state_row(binding, i, is_main);
        row->setEnabled(binding.m_is_enabled);
        row->m_finish_names = finish_name;
        if(is_editable) {
          row->m_select = [=, commit = binding.m_commit,
              finish = binding.m_finish] {
            commit(path, Choice(i, *options));
            finish(path);
          };
        }
        if(i != 0 && is_renamable) {
          row->m_rename = [=, commit = binding.m_commit,
              finish = binding.m_finish] (const QString& name) {
            commit(name_path, name);
            finish(name_path);
          };
        }
        if(i != 0 && is_removable) {
          row->m_open_menu = [=, commit = binding.m_commit,
              finish = binding.m_finish] (const QPoint& position) {
            finish_name();
            auto menu = new QMenu(list);
            menu->setAttribute(Qt::WA_DeleteOnClose);
            menu->addAction(translate("inspector", "Delete"), list, [=] {
              commit(removal_path, Choice(i, *options));
              finish(removal_path);
            });
            menu->popup(position);
          };
        }
        if(i != 0 && is_movable) {
          row->m_drag = [=] (const QPoint& position) {
            target->reset();
            (*area)->hide_indicator();
            auto point = (*area)->reach(position);
            for(auto j = 1; j != static_cast<int>(rows->size()); ++j) {
              auto bounds = (*rows)[j]->geometry();
              if(!bounds.contains(point)) {
                continue;
              }
              auto is_above = point.y() <= bounds.center().y();
              if(is_above) {
                *target = i < j ? j - 1 : j;
              } else {
                *target = i > j ? j + 1 : j;
              }
              (*area)->show_indicator(
                is_above ? bounds.top() : bounds.bottom() + 1);
              return;
            }
          };
          row->m_end_drag = [=, commit = binding.m_commit,
              finish = binding.m_finish] (bool is_dropped) {
            (*area)->hide_indicator();
            auto index = std::exchange(*target, std::nullopt);
            if(is_dropped && index && *index != i) {
              commit(move_path, Point(i, *index));
              finish(move_path);
            }
          };
        }
        if(i == 0) {
          layout->addWidget(row);
        } else {
          if(!*area) {
            *area = new StateArea();
            layout->addWidget(*area);
          }
          (*area)->add(*row);
        }
        rows->push_back(row);
      }
    };
    auto update = [=] (const QStringList& names) {
      if(names.size() != static_cast<int>(rows->size())) {
        populate(names);
      }
      *options = names;
      for(auto i = 0; i != names.size(); ++i) {
        (*rows)[i]->m_label->setText(names[i]);
        (*rows)[i]->m_label->setToolTip(names[i]);
      }
    };
    auto select = [=] (const PropertyDescriptor& property) {
      auto index = property.m_is_mixed ? -1 :
        std::get<Choice>(property.m_value).m_index;
      for(auto i = 0; i != static_cast<int>(rows->size()); ++i) {
        auto row = (*rows)[i];
        auto is_selected = i == index;
        row->setProperty("selected", is_selected);
        row->style()->unpolish(row);
        row->style()->polish(row);
        auto is_overridden =
          i < static_cast<int>(property.m_children.size()) &&
          property.m_children[i].m_value == PropertyValue(true);
        auto glyph = is_main ? Glyph::MAIN_STATE :
          is_overridden ? Glyph::OVERRIDDEN_STATE : Glyph::INSTANCE_STATE;
        auto size = is_main ? STATE_ICON_SIZE : INSTANCE_STATE_ICON_SIZE;
        row->findChild<QLabel*>("state_icon")->setPixmap(
          make_icon(glyph, is_selected ? Colors::ICON : INACTIVE_ICON_COLOR).
            pixmap(QSize(size, size)));
      }
      if(index > 0 && index != *revealed) {
        (*area)->reveal(*(*rows)[index]);
      }
      *revealed = index;
    };
    auto& choice = std::get<Choice>(property->m_value);
    update(choice.m_options);
    select(*property);
    binding.m_register(path, list, static_cast<bool>(editor),
      [=] (const PropertyDescriptor& property) {
        auto choice = std::get_if<Choice>(&property.m_value);
        if(!choice) {
          return;
        }
        if(choice->m_options != *options) {
          update(choice->m_options);
        }
        select(property);
      });
    return list;
  }

  void build_component_list(
      const Binding& binding, SectionFrame& frame, bool is_main) {
    auto margins = frame.m_layout->contentsMargins();
    frame.m_layout->setContentsMargins(0, margins.top(), 0, STATE_LIST_BOTTOM);
    frame.m_layout->setSpacing(0);
    auto header = frame.m_header->contentsMargins();
    frame.m_header->setContentsMargins(
      margins.left(), header.top(), margins.right(), header.bottom());
    if(auto field = make_text_field(binding, "component.name", QString())) {
      auto name = static_cast<QLineEdit*>(field);
      name->setObjectName("component_name");
      name->setFixedHeight(COMPONENT_NAME_HEIGHT);
      name->setTextMargins(margins.left() - LINE_EDIT_MARGIN, 0,
        margins.right() - LINE_EDIT_MARGIN, 0);
      if(!name->isReadOnly()) {
        name->setReadOnly(true);
        name->installEventFilter(new RenameFilter(name));
        QObject::connect(name, &QLineEdit::editingFinished, name, [=] {
          name->deselect();
          name->setReadOnly(true);
        });
      }
      frame.m_layout->addSpacing(COMPONENT_NAME_GAP);
      frame.m_layout->addWidget(name);
    }
    if(auto list = make_state_list(binding, is_main)) {
      frame.m_layout->addSpacing(STATE_LIST_GAP);
      frame.m_layout->addWidget(list);
    }
  }

  void build_component(const Binding& binding, SectionFrame& frame) {
    if(!binding.m_find("component.name")) {
      frame.m_header->addWidget(fit_header(make_action_button(
        binding, Glyph::PLUS, "Make Component", "object.make_component"),
        PLUS_BUTTON_WIDTH, PLUS_ICON_SIZE));
      return;
    }
    build_component_list(binding, frame,
      static_cast<bool>(binding.m_find("component.main")));
  }


  void build_transform(const Binding& binding, SectionFrame& frame) {
    auto is_artboard =
      static_cast<bool>(binding.m_find("transform.orientation"));
    if(!is_artboard && binding.m_find("transform.rotation")) {
      frame.m_header->addWidget(fit_header(make_action_button(
        binding, Glyph::CUBE, "3D Transforms", "view.transforms_3d"),
        CUBE_BUTTON_WIDTH, CUBE_ICON_SIZE));
    }
    auto grid = new QWidget();
    auto layout = new QGridLayout(grid);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setHorizontalSpacing(10);
    layout->setVerticalSpacing(TRANSFORM_ROW_SPACING);
    auto place = [&] (QWidget* widget, int row, int column) {
      if(widget) {
        layout->addWidget(widget, row, column);
      }
    };
    auto width = make_number(
      binding, "transform.width", "W", std::nullopt, TRANSFORM_FIELD_WIDTH);
    place(width, 0, 0);
    place(make_number(binding, "transform.height", "H", std::nullopt,
      TRANSFORM_FIELD_WIDTH), 1, 0);
    auto lock = width ? make_aspect_lock(binding, *width) : nullptr;
    if(lock) {
      auto gap = new QWidget();
      gap->setFixedWidth(LOCK_GAP);
      layout->addWidget(gap, 0, 1);
      lock->setParent(grid);
    }
    place(make_number(
      binding, "transform.x", "X", std::nullopt, TRANSFORM_FIELD_WIDTH), 0, 2);
    place(make_number(
      binding, "transform.y", "Y", std::nullopt, TRANSFORM_FIELD_WIDTH), 1, 2);
    if(is_artboard) {
      if(auto segments = make_segments(binding, "transform.orientation", {
          Segment(0, Glyph::PORTRAIT, "Portrait"),
          Segment(1, Glyph::LANDSCAPE, "Landscape")}, false,
          ORIENTATION_WIDTH, ORIENTATION_HEIGHT)) {
        layout->addWidget(segments, 0, 3, Qt::AlignTop);
      }
    } else {
      place(make_number(binding, "transform.rotation", QString(),
        Glyph::ROTATION, ROTATION_FIELD_WIDTH), 0, 3);
    }
    layout->setColumnStretch(4, 1);
    auto has_scroll = static_cast<bool>(binding.m_find("transform.scroll"));
    auto has_fixed =
      static_cast<bool>(binding.m_find("transform.fixed_position"));
    if(!has_scroll && !has_fixed) {
      layout->setContentsMargins(0, 0, 0, TRANSFORM_GRID_BOTTOM);
    }
    if(lock) {
      lock->raise();
    }
    frame.m_layout->addWidget(grid);
    if(has_scroll) {
      auto row_layout = static_cast<QHBoxLayout*>(nullptr);
      auto row = make_row(row_layout, 2);
      if(!has_fixed) {
        row_layout->setContentsMargins(0, 0, 0, TRANSFORM_SCROLL_BOTTOM);
      }
      row_layout->addWidget(make_action_button(binding,
        Glyph::FLIP_HORIZONTAL, "Flip Horizontal",
        "object.transform.flip_horizontally"));
      row_layout->addWidget(make_action_button(binding, Glyph::FLIP_VERTICAL,
        "Flip Vertical", "object.transform.flip_vertically"));
      row_layout->addSpacing(20);
      auto buttons = std::make_shared<std::vector<QToolButton*>>();
      for(auto [glyph, tip, action] : {
          std::tuple(Glyph::SCROLL_HORIZONTAL, "Horizontal Scroll",
            "object.scroll_group.horizontal"),
          std::tuple(Glyph::SCROLL_VERTICAL, "Vertical Scroll",
            "object.scroll_group.vertical"),
          std::tuple(Glyph::SCROLL_PANNING, "Horizontal & Vertical Scroll",
            "object.scroll_group.panning")}) {
        auto button =
          make_action_button(binding, glyph, tip, action, "object.ungroup");
        button->setCheckable(true);
        row_layout->addWidget(button);
        buttons->push_back(button);
      }
      row_layout->addStretch(1);
      binding.m_register("transform.scroll", row, false,
        [=] (const PropertyDescriptor& property) {
          auto choice = std::get_if<Choice>(&property.m_value);
          for(auto i = std::size_t(0); i != buttons->size(); ++i) {
            (*buttons)[i]->setChecked(choice && !property.m_is_mixed &&
              choice->m_index == static_cast<int>(i) + 1);
          }
        });
      frame.m_layout->addWidget(row);
    }
    if(auto box = make_check(binding, "transform.fixed_position",
        "Fix Position When Scrolling")) {
      frame.m_layout->addWidget(box);
    }
  }

  class PinDiagram : public QWidget {
    public:
      std::array<bool, 4> m_pins = std::array<bool, 4>();
      std::array<bool, 4> m_is_editable = std::array<bool, 4>();
      std::function<void (int side)> m_toggle;

      PinDiagram() {
        setObjectName("pin_diagram");
        setFixedSize(PIN_BOX_SIZE, PIN_BOX_SIZE);
        setCursor(Qt::PointingHandCursor);
      }

    protected:
      void paintEvent(QPaintEvent*) override {
        auto painter = QPainter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(Colors::BORDER, 1));
        painter.setBrush(Colors::BUTTON);
        painter.drawRoundedRect(QRectF(0.5, 0.5, width() - 1, height() - 1),
          PIN_BOX_RADIUS, PIN_BOX_RADIUS);
        auto center = width() / 2.0;
        auto low = PIN_INSET;
        auto high = width() - PIN_INSET;
        auto pins = std::to_array<QLineF>({
          QLineF(center - PIN_HALF, low, center + PIN_HALF, low),
          QLineF(center, low, center, PIN_LENGTH),
          QLineF(high, center - PIN_HALF, high, center + PIN_HALF),
          QLineF(high, center, width() - PIN_LENGTH, center),
          QLineF(center - PIN_HALF, high, center + PIN_HALF, high),
          QLineF(center, high, center, height() - PIN_LENGTH),
          QLineF(low, center - PIN_HALF, low, center + PIN_HALF),
          QLineF(low, center, PIN_LENGTH, center)});
        for(auto i = 0; i != 4; ++i) {
          auto is_enabled = isEnabled() && m_is_editable[i];
          auto color = !is_enabled ? Colors::DISABLED_TEXT :
            m_pins[i] ? Colors::ACTIVE : Colors::ICON;
          painter.setPen(QPen(color, PIN_WIDTH, Qt::SolidLine, Qt::RoundCap));
          painter.drawLine(pins[2 * i]);
          painter.drawLine(pins[2 * i + 1]);
        }
      }

      void mousePressEvent(QMouseEvent* event) override {
        auto position = event->position();
        auto center = QPointF(width() / 2.0, height() / 2.0);
        auto dx = position.x() - center.x();
        auto dy = position.y() - center.y();
        if(std::abs(dx) < 10 && std::abs(dy) < 10) {
          return;
        }
        auto side = 0;
        if(std::abs(dx) > std::abs(dy)) {
          side = dx > 0 ? 1 : 3;
        } else {
          side = dy > 0 ? 2 : 0;
        }
        if(m_toggle && m_is_editable[side]) {
          m_toggle(side);
        }
      }
  };

  class FixToggle : public QAbstractButton {
    public:
      explicit FixToggle(bool is_vertical)
          : m_is_vertical(is_vertical) {
        setObjectName("fix_toggle");
        setCheckable(true);
        setFocusPolicy(Qt::NoFocus);
        setFixedSize(FIX_TOGGLE_SIZE, FIX_TOGGLE_SIZE);
      }

    protected:
      void paintEvent(QPaintEvent*) override {
        auto painter = QPainter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(Colors::BORDER, 1));
        painter.setBrush(Colors::BUTTON);
        painter.drawRoundedRect(QRectF(0.5, 0.5, width() - 1, height() - 1),
          PIN_BOX_RADIUS, PIN_BOX_RADIUS);
        auto color = !isEnabled() ? Colors::DISABLED_TEXT :
          isChecked() ? Colors::ACTIVE : Colors::ICON;
        painter.setPen(QPen(color, PIN_WIDTH, Qt::SolidLine, Qt::RoundCap));
        auto center = width() / 2.0;
        auto half = FIX_BAR_HALF;
        if(m_is_vertical) {
          painter.drawLine(
            QLineF(center, center - half, center, center + half));
        } else {
          painter.drawLine(
            QLineF(center - half, center, center + half, center));
        }
      }

    private:
      bool m_is_vertical;
  };

  QWidget* make_fix_row(const Binding& binding, const std::string& path,
      const QString& text, bool is_vertical) {
    auto property = binding.m_find(path);
    if(!property) {
      return nullptr;
    }
    auto editor = binding.m_editor(*property);
    auto layout = static_cast<QHBoxLayout*>(nullptr);
    auto row = make_row(layout, FIX_LABEL_SPACING);
    auto toggle = new FixToggle(is_vertical);
    toggle->setToolTip(translate("inspector", text));
    toggle->setAccessibleName(translate("inspector", property->m_label));
    toggle->setEnabled(binding.m_is_enabled && editor);
    if(editor) {
      QObject::connect(toggle, &QAbstractButton::clicked, toggle,
        [=, commit = binding.m_commit, finish = binding.m_finish] {
          commit(path, toggle->isChecked());
          finish(path);
        });
    }
    binding.m_register(path, toggle, static_cast<bool>(editor),
      [=] (const PropertyDescriptor& property) {
        auto value = std::get_if<bool>(&property.m_value);
        toggle->setChecked(value && *value && !property.m_is_mixed);
      });
    layout->addWidget(toggle);
    auto label = make_label(text, "row_label");
    label->setEnabled(toggle->isEnabled());
    layout->addWidget(label, 1);
    return row;
  }

  void build_constraints(const Binding& binding, SectionFrame& frame) {
    auto mode = binding.m_find("layout.responsive.mode");
    if(!mode) {
      return;
    }
    auto layout = static_cast<QHBoxLayout*>(nullptr);
    auto modes = make_row(layout, 0);
    auto editor = binding.m_editor(*mode);
    auto buttons = std::make_shared<std::vector<QToolButton*>>();
    for(auto [index, text] : {std::pair(0, "Auto"), std::pair(1, "Manual")}) {
      auto button = new QToolButton();
      button->setObjectName(index == 0 ? "mode_left" : "mode_right");
      button->setFixedHeight(MODE_BUTTON_HEIGHT);
      button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
      button->setFocusPolicy(Qt::NoFocus);
      button->setCheckable(true);
      button->setText(translate("inspector.layout.resize", text));
      button->setAccessibleName(button->text());
      button->setEnabled(binding.m_is_enabled && editor);
      layout->addWidget(button, 1);
      buttons->push_back(button);
      if(editor) {
        QObject::connect(button, &QToolButton::clicked, button,
          [=, commit = binding.m_commit, finish = binding.m_finish] {
            commit("layout.responsive.mode",
              Choice(index, QStringList({"Auto", "Manual"})));
            finish("layout.responsive.mode");
          });
      }
    }
    binding.m_register("layout.responsive.mode", modes, false,
      [=] (const PropertyDescriptor& property) {
        auto choice = std::get_if<Choice>(&property.m_value);
        for(auto i = std::size_t(0); i != buttons->size(); ++i) {
          (*buttons)[i]->setChecked(choice && !property.m_is_mixed &&
            choice->m_index == static_cast<int>(i));
        }
      });
    layout->setContentsMargins(0, MODE_ROW_MARGIN, 0, 0);
    frame.m_layout->addWidget(modes);
    if(!binding.m_find("layout.responsive.top")) {
      return;
    }
    auto pins = make_row(layout, PIN_FIX_SPACING);
    layout->setContentsMargins(0, PIN_ROW_TOP, 0, 0);
    auto diagram = new PinDiagram();
    auto paths = std::array<std::string, 4>({"layout.responsive.top",
      "layout.responsive.right", "layout.responsive.bottom",
      "layout.responsive.left"});
    auto is_editable = false;
    for(auto i = 0; i != 4; ++i) {
      auto property = binding.m_find(paths[i]);
      if(!property) {
        continue;
      }
      auto pin_editor = binding.m_editor(*property);
      diagram->m_is_editable[i] = static_cast<bool>(pin_editor);
      is_editable |= static_cast<bool>(pin_editor);
      binding.m_register(paths[i], diagram, static_cast<bool>(pin_editor),
        [=] (const PropertyDescriptor& property) {
          auto value = std::get_if<bool>(&property.m_value);
          diagram->m_pins[i] = value && *value && !property.m_is_mixed;
          diagram->update();
        });
    }
    diagram->setEnabled(binding.m_is_enabled && is_editable);
    diagram->m_toggle = [=, commit = binding.m_commit,
        finish = binding.m_finish] (int side) {
      commit(paths[side], !diagram->m_pins[side]);
      finish(paths[side]);
    };
    layout->addWidget(diagram);
    auto checks = new QWidget();
    auto checks_layout = new QVBoxLayout(checks);
    checks_layout->setContentsMargins(0, 0, 0, 0);
    checks_layout->setSpacing(0);
    if(auto fix = make_fix_row(
        binding, "layout.responsive.width", "Fix Width", false)) {
      checks_layout->addWidget(fix);
    }
    checks_layout->addStretch(1);
    if(auto fix = make_fix_row(
        binding, "layout.responsive.height", "Fix Height", true)) {
      checks_layout->addWidget(fix);
    }
    checks->setFixedHeight(PIN_BOX_SIZE);
    layout->addWidget(checks, 1);
    frame.m_layout->addWidget(pins);
  }

  void build_layout(const Binding& binding, SectionFrame& frame) {
    auto layout = static_cast<QHBoxLayout*>(nullptr);
    auto row = make_row(layout);
    auto responsive = make_label("Responsive Resize", "row_label");
    layout->addWidget(responsive, 1);
    if(auto toggle = make_switch(binding, "layout.responsive")) {
      toggle->setToolTip(
        translate("inspector", "Enable/Disable Constraints"));
      responsive->setEnabled(toggle->isEnabled());
      layout->addWidget(toggle);
    }
    frame.m_layout->addWidget(row);
    build_constraints(binding, frame);
    auto responsive_property = binding.m_find("layout.responsive");
    auto is_responsive = responsive_property &&
      !responsive_property->m_is_read_only &&
      std::get_if<bool>(&responsive_property->m_value) &&
      std::get<bool>(responsive_property->m_value);
    for(auto [path, label] : {std::pair("layout.stack", "Stack"),
        std::pair("layout.padding", "Padding")}) {
      if(!is_responsive || !binding.m_find(path)) {
        continue;
      }
      auto is_stack = std::string_view(path) == "layout.stack";
      auto block = new QWidget();
      block->setObjectName(is_stack ? "stack_block" : "padding_block");
      auto block_layout = new QVBoxLayout(block);
      block_layout->setContentsMargins(0, CONTENT_BLOCK_TOP, 0, 0);
      block_layout->setSpacing(CONTENT_LABEL_SPACING);
      block_layout->addWidget(make_label(label));
      auto toggle_row = make_row(layout, CONTENT_ROW_SPACING);
      auto check = make_check(binding, path);
      check->setToolTip(translate("inspector", is_stack ?
        "Enable/Disable Stack" : "Enable/Disable Padding"));
      layout->addWidget(check);
      auto segments = is_stack ? std::vector<Segment>({
          Segment(1, Glyph::STACK_VERTICAL, "Vertical Stack"),
          Segment(0, Glyph::STACK_HORIZONTAL, "Horizontal Stack")}) :
        std::vector<Segment>({Segment(0, Glyph::PADDING_SAME, "Padding"),
          Segment(1, Glyph::PADDING_SIDES, "All Padding Values")});
      auto choice_path =
        is_stack ? "layout.stack.orientation" : "layout.padding.mode";
      if(auto group = make_segments(binding, choice_path, segments)) {
        layout->addWidget(group);
      } else {
        auto placeholder = static_cast<QHBoxLayout*>(nullptr);
        auto disabled = make_row(placeholder, 0);
        auto buttons = std::vector<QToolButton*>();
        for(auto& segment : segments) {
          auto button =
            make_icon_button(segment.m_glyph, segment.m_tip, "segment");
          button->setFixedSize(SEGMENT_SIZE, SEGMENT_SIZE);
          button->setEnabled(false);
          placeholder->addWidget(button);
          buttons.push_back(button);
        }
        set_segment_edges(buttons);
        layout->addWidget(disabled);
      }
      auto choice_property = binding.m_find(choice_path);
      auto choice = choice_property ?
        std::get_if<Choice>(&choice_property->m_value) : nullptr;
      auto is_first_choice =
        choice && choice->m_index == 0 && !choice_property->m_is_mixed;
      if(is_stack && binding.m_find("layout.stack.spacing")) {
        layout->addWidget(make_number(binding, "layout.stack.spacing",
          QString(), is_first_choice ? Glyph::STACK_SPACING_HORIZONTAL :
            Glyph::STACK_SPACING_VERTICAL, TRANSFORM_FIELD_WIDTH));
      } else if(!is_stack && is_first_choice) {
        layout->addWidget(make_number(binding, "layout.padding.all", QString(),
          std::nullopt, TRANSFORM_FIELD_WIDTH));
      }
      layout->addStretch(1);
      block_layout->addWidget(toggle_row);
      frame.m_layout->addWidget(block);
      if(!is_stack && !is_first_choice &&
          binding.m_find("layout.padding.top")) {
        auto sides = make_row(layout, 10);
        for(auto [side, letter] : {std::pair("layout.padding.top", "T"),
            std::pair("layout.padding.right", "R"),
            std::pair("layout.padding.bottom", "B"),
            std::pair("layout.padding.left", "L")}) {
          layout->addWidget(make_number(binding, side, letter), 1);
        }
        frame.m_layout->addWidget(sides);
      }
    }
    if(binding.m_find("layout.spacing_before") ||
        binding.m_find("layout.spacing_after")) {
      auto spacings = make_row(layout, 10);
      layout->addWidget(make_label("Adjacent Spacings", "row_label"), 1);
      for(auto path : {"layout.spacing_before", "layout.spacing_after"}) {
        if(auto field = make_number(binding, path)) {
          layout->addWidget(field, 1);
        }
      }
      frame.m_layout->addWidget(spacings);
    }
    if(binding.m_find("layout.repeat_grid")) {
      for(auto [path, label] : {
          std::pair("layout.repeat_grid.column_spacing", "Column Spacing"),
          std::pair("layout.repeat_grid.row_spacing", "Row Spacing")}) {
        frame.m_layout->addWidget(make_number(binding, path, label));
      }
    }
  }

  void build_scrolling(const Binding& binding, SectionFrame& frame) {
    if(auto type = make_combo(binding, "scrolling.type")) {
      frame.m_layout->addWidget(type);
    }
    if(!binding.m_find("scrolling.viewport_height")) {
      return;
    }
    frame.m_layout->addSpacing(VIEWPORT_ROW_GAP);
    auto layout = static_cast<QHBoxLayout*>(nullptr);
    auto row = make_row(layout, 12);
    layout->addWidget(make_label("Viewport Height"), 1);
    layout->addWidget(make_number(binding, "scrolling.viewport_height",
      QString(), std::nullopt, VIEWPORT_FIELD_WIDTH));
    frame.m_layout->addWidget(row);
  }

  void add_missing_font_alert(const Binding& binding, SectionFrame& frame) {
    if(!frame.m_header || !binding.m_font_styles) {
      return;
    }
    auto alert = new FontAlert();
    alert->hide();
    frame.m_header->addWidget(alert);
    struct Font {
      std::optional<QString> m_family;
      std::optional<QString> m_style;
    };
    auto font = std::make_shared<Font>();
    auto styles = binding.m_font_styles;
    auto update = [=] {
      alert->setVisible(font->m_family && font->m_style &&
        !styles(*font->m_family).contains(*font->m_style));
    };
    binding.m_register("text.family", alert, false,
      [=] (const PropertyDescriptor& property) {
        font->m_family = property.m_is_mixed ? std::nullopt :
          std::optional(to_text(property.m_value));
        update();
      });
    binding.m_register("text.style", alert, false,
      [=] (const PropertyDescriptor& property) {
        font->m_style = property.m_is_mixed ? std::nullopt :
          std::optional(to_text(property.m_value));
        update();
      });
  }

  void build_text(const Binding& binding, SectionFrame& frame) {
    add_missing_font_alert(binding, frame);
    if(auto family = make_font_field(binding, "text.family")) {
      family->setFixedHeight(FIELD_HEIGHT);
      if(binding.m_font_families) {
        set_font_choices(*family, binding.m_font_families());
      }
      frame.m_layout->addWidget(family);
    }
    auto layout = static_cast<QHBoxLayout*>(nullptr);
    auto row = make_row(layout, 14);
    layout->setContentsMargins(0, TEXT_FIELD_ROW_MARGIN, 0, 0);
    if(auto size = make_number(binding, "text.size", QString(), std::nullopt,
        48)) {
      layout->addWidget(size);
    }
    if(auto style = make_font_field(binding, "text.style")) {
      style->setFixedHeight(FIELD_HEIGHT);
      layout->addWidget(style, 1);
      auto is_enabled = style->isEnabled();
      binding.m_register("text.family", style, false,
        [=, styles = binding.m_font_styles] (
            const PropertyDescriptor& property) {
          auto names = QStringList();
          if(!property.m_is_mixed && styles) {
            names = styles(to_text(property.m_value));
          }
          set_font_choices(*style, names);
          style->revert();
          style->setEnabled(is_enabled && names.size() > 1);
        });
    }
    frame.m_layout->addWidget(row);
    auto spacing = make_row(layout, 14);
    layout->setContentsMargins(0, TEXT_FIELD_ROW_MARGIN, 0, 0);
    for(auto [path, glyph] : {
        std::pair("text.letter_spacing", Glyph::CHARACTER_SPACING),
        std::pair("text.line_height", Glyph::LINE_SPACING),
        std::pair("text.paragraph_spacing", Glyph::PARAGRAPH_SPACING)}) {
      if(auto field = make_number(binding, path, QString(), glyph)) {
        layout->addWidget(field, 1);
      }
    }
    frame.m_layout->addWidget(spacing);
    auto alignment = make_row(layout, 14);
    if(auto segments = make_segments(binding, "text.alignment", {
        Segment(0, Glyph::TEXT_LEFT, "Left Align"),
        Segment(1, Glyph::TEXT_CENTER, "Center"),
        Segment(2, Glyph::TEXT_RIGHT, "Right Align")})) {
      layout->addWidget(segments);
    }
    if(auto segments = make_segments(binding, "text.frame", {
        Segment(0, Glyph::AUTO_WIDTH, "Auto Width"),
        Segment(1, Glyph::AUTO_HEIGHT, "Auto Height"),
        Segment(2, Glyph::FIXED_SIZE, "Fixed Size")})) {
      layout->addWidget(segments);
    }
    layout->addStretch(1);
    frame.m_layout->addWidget(alignment);
    auto styles = make_row(layout, 4);
    if(auto toggles = make_segments(binding, "text.transform", {
        Segment(1, Glyph::UPPERCASE, "Uppercase"),
        Segment(2, Glyph::LOWERCASE, "Lowercase"),
        Segment(3, Glyph::TITLE_CASE, "Title Case")}, true)) {
      layout->addWidget(toggles);
    }
    if(auto toggles = make_segments(binding, "text.script", {
        Segment(1, Glyph::SUPERSCRIPT, "Superscript"),
        Segment(2, Glyph::SUBSCRIPT, "Subscript")}, true)) {
      layout->addWidget(toggles);
    }
    if(auto toggle = make_segments(binding, "text.underline",
        {Segment(1, Glyph::UNDERLINE, "Underline")}, true)) {
      layout->addWidget(toggle);
    }
    if(auto toggle = make_segments(binding, "text.strikethrough",
        {Segment(1, Glyph::STRIKETHROUGH, "Strikethrough")}, true)) {
      layout->addWidget(toggle);
    }
    layout->addStretch(1);
    frame.m_layout->addWidget(styles);
    auto link = make_row(layout, 8);
    layout->setContentsMargins(0, LINK_ROW_MARGIN, 0, 0);
    layout->addWidget(make_icon_label(Glyph::HYPERLINK));
    if(auto field =
        make_text_field(binding, "text.hyperlink", "Insert URL here", true)) {
      layout->addWidget(field, 1);
      link = add_hyperlink_status(link, *static_cast<QLineEdit*>(field));
    }
    frame.m_layout->addWidget(link);
  }

  void build_appearance(const Binding& binding, SectionFrame& frame) {
    auto opacity = binding.m_find("appearance.opacity");
    if(opacity) {
      auto slider = new Slider();
      slider->setObjectName("opacity_slider");
      slider->setAccessibleName(translate("inspector", "Opacity"));
      slider->setFocusPolicy(Qt::NoFocus);
      slider->setRange(0, 100);
      auto row = make_slider_block("Opacity", *slider, make_number(
        binding, "appearance.opacity", QString(), std::nullopt, 44));
      auto editor = binding.m_editor(*opacity);
      slider->setEnabled(binding.m_is_enabled && editor);
      if(editor) {
        QObject::connect(slider, &QSlider::sliderMoved, slider,
          [commit = binding.m_commit] (int value) {
            commit("appearance.opacity", value / 100.0);
          });
        QObject::connect(slider, &QSlider::sliderReleased, slider,
          [finish = binding.m_finish] {
            finish("appearance.opacity");
          });
      }
      binding.m_register("appearance.opacity", slider, false,
        [=] (const PropertyDescriptor& property) {
          if(auto value = std::get_if<double>(&property.m_value)) {
            if(!slider->isSliderDown()) {
              slider->setValue(static_cast<int>(std::lround(*value * 100)));
            }
          }
        });
      frame.m_layout->addWidget(row);
    }
    if(binding.m_find("appearance.blend_mode")) {
      auto block = new QWidget();
      auto layout = new QVBoxLayout(block);
      layout->setContentsMargins(0, 0, 0, 0);
      layout->setSpacing(BLEND_MODE_SPACING);
      layout->addWidget(make_label("Blend Mode"));
      layout->addWidget(make_combo(binding, "appearance.blend_mode"));
      frame.m_layout->addWidget(block);
    }
  }

  void build_geometry(const Binding& binding, SectionFrame& frame) {
    auto layout = static_cast<QHBoxLayout*>(nullptr);
    auto row = make_row(layout, 12);
    layout->setContentsMargins(0, RADIUS_ROW_TOP, 0, RADIUS_ROW_BOTTOM);
    if(auto radii = binding.m_find("geometry.radii")) {
      layout->addWidget(make_segments(binding, "geometry.radii", {
        Segment(0, Glyph::CORNERS_SAME, "Same radius for all corners"),
        Segment(1, Glyph::CORNERS_DIFFERENT,
          "Different radius for each corner")}));
      auto choice = std::get_if<Choice>(&radii->m_value);
      if(choice && choice->m_index == 0 && !radii->m_is_mixed) {
        layout->addSpacing(RADIUS_FIELD_SPACING - layout->spacing());
        layout->addWidget(make_number(binding, "geometry.radii.all",
          QString(), std::nullopt, RADIUS_FIELD_WIDTH));
        layout->addStretch(1);
      } else {
        for(auto path : {"geometry.radii.top_left", "geometry.radii.top_right",
            "geometry.radii.bottom_right", "geometry.radii.bottom_left"}) {
          layout->addWidget(make_number(binding, path), 1);
        }
      }
    } else {
      if(auto field = make_number(
          binding, "geometry.corners", QString(), Glyph::POLYGON)) {
        layout->addWidget(field, 1);
      }
      if(auto field = make_number(
          binding, "geometry.corner_radius", QString(), Glyph::CORNERS_SAME)) {
        layout->addWidget(field, 1);
      }
      if(auto field = make_number(binding, "geometry.star_ratio", QString(),
          Glyph::LAYER_POLYGON)) {
        layout->addWidget(field, 1);
      }
    }
    frame.m_layout->addWidget(row);
  }

  void build_fill(const Binding& binding, SectionFrame& frame) {
    frame.m_layout->addWidget(make_style_row(
      binding, "fill.enabled", "Fill", "fill.paint", "fill.color", true));
  }

  void build_stroke(const Binding& binding, SectionFrame& frame) {
    frame.m_layout->addWidget(make_style_row(binding, "stroke.enabled",
      "Border", "stroke.color", "stroke.color",
      !binding.m_find("fill.enabled")));
    if(!binding.m_find("stroke.width")) {
      return;
    }
    auto layout = static_cast<QHBoxLayout*>(nullptr);
    auto sizes = make_row(layout, 12);
    layout->setContentsMargins(STROKE_INDENT, 0, 0, 0);
    for(auto [path, label] : {std::pair("stroke.width", "Size"),
        std::pair("stroke.dash", "Dash"), std::pair("stroke.gap", "Gap")}) {
      if(auto field = make_number(binding, path, label)) {
        field->layout()->setSpacing(STROKE_LABEL_SPACING);
        layout->addWidget(field, 1);
      }
    }
    frame.m_layout->addWidget(sizes);
    auto ends = make_row(layout, STROKE_GROUP_SPACING);
    layout->setContentsMargins(STROKE_INDENT, STROKE_SEGMENT_MARGIN, 0, 0);
    if(auto segments = make_segments(binding, "stroke.alignment", {
        Segment(1, Glyph::STROKE_INNER, "Inner Stroke"),
        Segment(2, Glyph::STROKE_OUTER, "Outer Stroke"),
        Segment(0, Glyph::STROKE_CENTER, "Center Stroke")}, false,
        STROKE_SEGMENT_WIDTH)) {
      layout->addWidget(segments);
    }
    if(auto segments = make_segments(binding, "stroke.cap", {
        Segment(0, Glyph::CAP_BUTT, "Butt Cap"),
        Segment(1, Glyph::CAP_ROUND, "Round Cap"),
        Segment(2, Glyph::CAP_PROJECTING, "Projecting Cap")}, false,
        STROKE_SEGMENT_WIDTH)) {
      layout->addWidget(segments);
    }
    layout->addStretch(1);
    frame.m_layout->addWidget(ends);
    auto joins = make_row(layout, STROKE_GROUP_SPACING);
    layout->setContentsMargins(
      STROKE_INDENT, STROKE_SEGMENT_MARGIN, 0, STROKE_BOTTOM_MARGIN);
    if(auto segments = make_segments(binding, "stroke.join", {
        Segment(0, Glyph::JOIN_MITER, "Miter Join"),
        Segment(1, Glyph::JOIN_ROUND, "Round Join"),
        Segment(2, Glyph::JOIN_BEVEL, "Bevel Join")}, false,
        STROKE_SEGMENT_WIDTH)) {
      layout->addWidget(segments);
    }
    layout->addStretch(1);
    frame.m_layout->addWidget(joins);
  }

  void build_grid(const Binding& binding, SectionFrame& frame) {
    auto layout = static_cast<QHBoxLayout*>(nullptr);
    auto row = make_row(layout, CHECK_ROW_SPACING);
    if(auto box = make_check(binding, "grid.visible")) {
      box->setToolTip(translate("inspector", "Show/Hide Grid"));
      layout->addWidget(box);
    }
    if(auto type = make_combo(binding, "grid.type")) {
      layout->addWidget(type, 1);
    }
    frame.m_layout->addWidget(row);
    auto visible = binding.m_find("grid.visible");
    if(!visible || !std::get<bool>(visible->m_value)) {
      return;
    }
    if(binding.m_find("grid.columns")) {
      auto columns = make_row(layout, 12);
      layout->setContentsMargins(0, GRID_FIRST_ROW_MARGIN, 0, 0);
      layout->addWidget(make_swatch(binding, "grid.column_color"));
      layout->addWidget(make_label("Columns", "row_label"), 1);
      layout->addWidget(make_number(
        binding, "grid.columns", QString(), std::nullopt, 40));
      frame.m_layout->addWidget(columns);
      for(auto [path, label] : {std::pair("grid.gutter", "Gutter Width"),
          std::pair("grid.column_width", "Column Width")}) {
        auto field_row = make_row(layout, 12);
        layout->setContentsMargins(0, GRID_ROW_MARGIN, 0, 0);
        layout->addWidget(make_label(label), 1);
        auto field = make_number(binding, path, QString(), std::nullopt, 40);
        if(field && std::string_view(path) == "grid.column_width") {
          for(auto line : field->findChildren<QLineEdit*>()) {
            auto font = line->font();
            font.setItalic(true);
            line->setFont(font);
          }
        }
        layout->addWidget(field);
        frame.m_layout->addWidget(field_row);
      }
      auto margins = make_row(layout, 12);
      layout->setContentsMargins(0, GRID_MARGINS_ROW_MARGIN, 0, 0);
      layout->addWidget(make_segments(binding, "grid.linked_margins", {
        Segment(1, Glyph::MARGINS_LINKED, "Linked Margins"),
        Segment(0, Glyph::MARGINS_SEPARATE, "Different Margins")}));
      if(binding.m_find("grid.margin_linked")) {
        layout->addStretch(1);
        layout->addWidget(make_number(
          binding, "grid.margin_linked", QString(), std::nullopt, 40));
      } else {
        for(auto path : {"grid.margin_top", "grid.margin_right",
            "grid.margin_bottom", "grid.margin_left"}) {
          layout->addWidget(make_number(binding, path), 1);
        }
      }
      frame.m_layout->addWidget(margins);
      auto defaults = make_row(layout, 0);
      layout->setContentsMargins(0, GRID_DEFAULTS_MARGIN, 0, 0);
      for(auto [text, path, name] : {
          std::tuple("Use Default", "grid.use_default", "joined_left"),
          std::tuple("Make Default", "grid.make_default", "joined_right")}) {
        auto button = make_command_button(binding, text, path);
        button->setObjectName(name);
        button->setFixedHeight(JOINED_BUTTON_HEIGHT);
        button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        layout->addWidget(button, 1);
      }
      frame.m_layout->addWidget(defaults);
    } else {
      auto square = make_row(layout, 12);
      layout->addWidget(make_swatch(binding, "grid.color"));
      layout->addWidget(make_label("Square Size", "row_label"), 1);
      layout->addWidget(make_number(
        binding, "grid.size", QString(), std::nullopt, 40));
      frame.m_layout->addWidget(square);
    }
  }

  void build_effects(const Binding& binding, SectionFrame& frame) {
    auto is_first = true;
    for(auto [path, label] : {
        std::pair(std::string("effects.inner_shadow"), "Inner Shadow"),
        std::pair(std::string("effects.drop_shadow"), "Drop Shadow")}) {
      auto row = binding.m_find(path);
      if(!row) {
        continue;
      }
      frame.m_layout->addWidget(make_style_row(
        binding, path, label, path + ".color", "", std::exchange(is_first,
          false)));
      if(std::get<bool>(row->m_value) && binding.m_find(path + ".x")) {
        auto layout = static_cast<QHBoxLayout*>(nullptr);
        auto offsets = make_row(layout, 12);
        layout->setContentsMargins(STROKE_INDENT, 0, 0, 0);
        for(auto [name, text] : {std::pair(".x", "X"), std::pair(".y", "Y"),
            std::pair(".blur", "B")}) {
          layout->addWidget(make_number(binding, path + name, text), 1);
        }
        frame.m_layout->addWidget(offsets);
      }
    }
    if(auto blur = binding.m_find("effects.blur")) {
      auto layout = static_cast<QHBoxLayout*>(nullptr);
      auto row = make_row(layout, CHECK_ROW_SPACING);
      auto lead = is_first ? STYLE_ROW_LEAD : 0;
      layout->setContentsMargins(0, lead, 0, 0);
      row->setFixedHeight(STYLE_ROW_HEIGHT + lead);
      if(auto box = make_check(binding, "effects.blur")) {
        layout->addWidget(box);
      }
      if(auto type = make_combo(binding, "effects.blur.type", "plain_choice")) {
        layout->addWidget(type);
      }
      layout->addStretch(1);
      frame.m_layout->addWidget(row);
      if(std::get<bool>(blur->m_value)) {
        for(auto [path, label, minimum, maximum] : {
            std::tuple("effects.blur.amount", "Blur Amount", 0.0, 50.0),
            std::tuple("effects.blur.brightness", "Brightness", -50.0, 50.0),
            std::tuple("effects.blur.opacity", "Effect Opacity", 0.0, 1.0)}) {
          if(auto slider = make_slider(
              binding, path, label, minimum, maximum)) {
            frame.m_layout->addWidget(slider);
          }
        }
      }
    }
  }

  void build_export(const Binding& binding, SectionFrame& frame) {
    if(auto box = make_check(binding, "export.marked", "Mark for Export")) {
      frame.m_layout->addWidget(box);
    }
  }

  void build_generic(const Binding& binding,
      const PropertyDescriptor& property, QVBoxLayout& layout) {
    for(auto& child : property.m_children) {
      auto row_layout = static_cast<QHBoxLayout*>(nullptr);
      auto row = make_row(row_layout, 12);
      row_layout->addWidget(make_label(child.m_label), 1);
      if(std::holds_alternative<double>(child.m_value) ||
          std::holds_alternative<int>(child.m_value)) {
        row_layout->addWidget(make_number(
          binding, child.m_path, QString(), std::nullopt, 60));
      } else if(std::holds_alternative<bool>(child.m_value)) {
        row_layout->addWidget(make_check(binding, child.m_path));
      } else if(std::holds_alternative<Choice>(child.m_value)) {
        row_layout->addWidget(make_combo(binding, child.m_path), 1);
      } else if(std::holds_alternative<Color>(child.m_value)) {
        row_layout->addWidget(make_swatch(binding, child.m_path));
      } else if(!std::holds_alternative<std::monostate>(child.m_value)) {
        row_layout->addWidget(
          make_text_field(binding, child.m_path, QString()), 1);
      }
      layout.addWidget(row);
      build_generic(binding, child, layout);
    }
  }

  bool has_header(const std::string& path) {
    return path != "align" && path != "boolean" && path != "export" &&
      path != "geometry" && path != "fill" && path != "stroke";
  }

  std::optional<Feature> get_info_feature(const std::string& path) {
    if(path == "component") {
      return Feature::COMPONENTS;
    } else if(path == "transform") {
      return Feature::TRANSFORM;
    } else if(path == "layout") {
      return Feature::LAYOUT;
    }
    return std::nullopt;
  }

  bool continues_group(const std::string& path) {
    return path == "geometry" || path == "fill" || path == "stroke";
  }

  std::vector<PropertyDescriptor> make_empty_sections() {
    auto make = [] (std::string path, QString label) {
      return PropertyDescriptor(std::move(path), std::move(label),
        PropertyValue(), std::vector<PropertyDescriptor>());
    };
    auto add = [] (PropertyDescriptor& section, const std::string& name,
        QString label, PropertyValue value) {
      section.m_children.push_back(PropertyDescriptor(
        section.m_path + "." + name, std::move(label), std::move(value),
        std::vector<PropertyDescriptor>()));
    };
    auto sections = std::vector<PropertyDescriptor>();
    sections.push_back(make("align", "Align"));
    sections.push_back(make("boolean", "Boolean"));
    sections.push_back(make("component", "Component"));
    auto transform = make("transform", "Transform");
    add(transform, "width", "W", 0.0);
    add(transform, "height", "H", 0.0);
    add(transform, "lock_aspect", "Lock Aspect", false);
    add(transform, "x", "X", 0.0);
    add(transform, "y", "Y", 0.0);
    sections.push_back(std::move(transform));
    auto layout = make("layout", "Layout");
    add(layout, "responsive", "Responsive Resize", true);
    sections.push_back(std::move(layout));
    auto appearance = make("appearance", "Appearance");
    add(appearance, "opacity", "Opacity", 0.0);
    sections.push_back(std::move(appearance));
    return sections;
  }

  bool is_text_appearance(const std::string& path) {
    return path == "fill" || path == "fill.enabled" || path == "fill.color" ||
      path == "stroke.enabled" || path == "stroke.color" ||
      path == "stroke.width";
  }

  void remember_text(Editor& editor, const std::vector<NodeId>& nodes) {
    for(auto& id : nodes) {
      if(auto node = editor.get_document().find(id)) {
        if(auto text = node->get_text()) {
          editor.get_text_selection().remember(*text);
          return;
        }
      }
    }
  }

  QWidget* make_static_combo(const QString& label, const QString& value) {
    auto widget = new QWidget();
    auto layout = new QVBoxLayout(widget);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    layout->addWidget(make_label(label));
    auto box = new ChoiceBox();
    box->setObjectName("choice_field");
    box->addItem(translate("inspector", value));
    box->setEnabled(false);
    layout->addWidget(box);
    return widget;
  }
}

struct PropertyInspector::Field {
  std::string m_path;
  QWidget* m_input;
  bool m_is_editable;
  Updater m_update;
};

PropertyInspector::PropertyInspector(QWidget* parent)
    : QWidget(parent),
      m_document(nullptr),
      m_editor(nullptr),
      m_actions(nullptr),
      m_grid_actions(nullptr),
      m_workspace(Workspace::DESIGN),
      m_measurer(estimate_text_bounds),
      m_generation(0),
      m_last_generation(0),
      m_is_committing(false),
      m_is_rebuild_pending(false),
      m_is_refresh_deferred(false),
      m_is_refresh_pending(false),
      m_is_locked(false),
      m_is_corner_split(false),
      m_is_padding_split(false),
      m_is_reusable(false),
      m_scroll(new OverlayScrollArea()),
      m_content(nullptr),
      m_layout(nullptr),
      m_picker(new ColorPicker(this)),
      m_footer(nullptr),
      m_is_footer_exclusive(false) {
  setObjectName("inspector");
  m_picker->set_close_handler([this] {
    auto path = std::exchange(m_picked_path, std::string());
    if(!path.empty()) {
      seal(path);
    }
  });
  m_picker->set_change_handler([this] (const Fill& fill) {
    if(m_picked_path.empty()) {
      return;
    } else if(m_picked_path.ends_with(".paint")) {
      apply(m_picked_path, fill);
    } else if(auto solid = std::get_if<SolidFill>(&fill)) {
      apply(m_picked_path, solid->m_color);
    }
  });
  m_picker->set_add_handler([this] (const Color& color) {
    add_swatch(color);
  });
  connect(qApp, &QApplication::focusChanged, this,
    [this] (QWidget*, QWidget* now) {
      auto path = std::string();
      for(auto& field : m_fields) {
        if(now && field->m_input &&
            (field->m_input == now || field->m_input->isAncestorOf(now))) {
          path = field->m_path;
          break;
        }
      }
      if(path == m_focused_path) {
        return;
      }
      m_focused_path = std::move(path);
      if(m_focus_handler) {
        m_focus_handler(m_focused_path);
      }
    });
  m_scroll->setObjectName("inspector_scroll");
  m_scroll->setFrameShape(QFrame::NoFrame);
  m_scroll->setWidgetResizable(true);
  m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  auto layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->addWidget(m_scroll);
  rebuild();
}

PropertyInspector::~PropertyInspector() {
  discard_preview();
  for(auto& content : m_contents) {
    delete content.m_widget;
  }
}

void PropertyInspector::set_document(Document* document) {
  discard_preview();
  m_selection_subscription.release();
  m_text_selection_subscription.release();
  m_history_subscription.release();
  m_editor = nullptr;
  attach(document);
  rebuild();
}

Editor* PropertyInspector::get_editor() const {
  return m_editor;
}

void PropertyInspector::set_editor(Editor* editor) {
  discard_preview();
  m_selection_subscription.release();
  m_text_selection_subscription.release();
  m_history_subscription.release();
  m_editor = editor;
  if(!m_editor) {
    attach(nullptr);
    rebuild();
    return;
  }
  attach(&m_editor->get_document());
  auto follow = [this] {
    give_initial_grids();
    set_nodes(get_shown_nodes());
  };
  m_selection_subscription = m_editor->get_selection().subscribe(follow);
  m_text_selection_subscription =
    m_editor->get_text_selection().subscribe([this] {
      refresh();
    });
  m_history_subscription = m_editor->get_history().subscribe([this] {
    give_initial_grids();
    if(auto nodes = get_shown_nodes(); nodes != m_nodes) {
      set_nodes(std::move(nodes));
    }
  });
  follow();
}

void PropertyInspector::set_property_editors(PropertyEditors editors) {
  m_property_editors = std::move(editors);
  rebuild();
}

void PropertyInspector::set_measurer(TextMeasurer measurer) {
  m_measurer = std::move(measurer);
  m_bounds_cache.clear();
  m_extractions.clear();
  refresh();
}

void PropertyInspector::set_font_families(
    std::function<QStringList ()> families) {
  m_font_families = std::move(families);
  rebuild();
}

void PropertyInspector::set_font_styles(
    std::function<QStringList (const QString& family)> styles) {
  m_font_styles = std::move(styles);
  rebuild();
}

void PropertyInspector::set_actions(ActionRegistry* actions) {
  m_actions = actions;
  rebuild();
}

void PropertyInspector::set_grid_actions(GridActions* actions) {
  m_grid_subscription.release();
  m_grid_actions = actions;
  if(m_grid_actions) {
    m_grid_subscription = m_grid_actions->subscribe([this] {
      refresh();
    });
  }
  rebuild();
}

void PropertyInspector::set_workspace(Workspace workspace) {
  if(auto focus = QApplication::focusWidget();
      focus && m_content && m_content->isAncestorOf(focus)) {
    focus->clearFocus();
  }
  m_workspace = workspace;
  give_initial_grids();
  rebuild();
}

void PropertyInspector::set_footer(QWidget* footer, bool is_exclusive) {
  if(footer == m_footer && is_exclusive == m_is_footer_exclusive) {
    return;
  }
  if(m_footer) {
    m_footer->hide();
    m_footer->setParent(this);
  }
  m_footer = footer;
  m_is_footer_exclusive = is_exclusive;
  rebuild();
}

const NodeId& PropertyInspector::get_current() const {
  return m_current;
}

void PropertyInspector::set_current(const NodeId& id) {
  if(id.is_nil()) {
    set_nodes({});
  } else {
    set_nodes({id});
  }
}

const std::vector<NodeId>& PropertyInspector::get_nodes() const {
  return m_nodes;
}

void PropertyInspector::set_nodes(std::vector<NodeId> nodes) {
  if(nodes != m_nodes) {
    m_is_corner_split = false;
    m_is_padding_split = false;
    if(m_picker->isVisible()) {
      m_picker->hide();
    }
  }
  m_nodes = std::move(nodes);
  m_current = m_nodes.empty() ? NodeId() : m_nodes.back();
  m_edited_path.clear();
  refresh();
}

void PropertyInspector::set_refresh_deferred(bool is_deferred) {
  m_is_refresh_deferred = is_deferred;
  if(!m_is_refresh_deferred && m_is_refresh_pending) {
    m_is_refresh_pending = false;
    refresh();
  }
}

const std::vector<PropertyDescriptor>&
    PropertyInspector::get_properties() const {
  return m_properties;
}

std::vector<std::string> PropertyInspector::get_sections() const {
  auto sections = std::vector<std::string>();
  for(auto& section : m_sections) {
    sections.push_back(section.first);
  }
  return sections;
}

QWidget* PropertyInspector::find_section(std::string_view path) const {
  for(auto& section : m_sections) {
    if(section.first == path) {
      return section.second;
    }
  }
  return nullptr;
}

QWidget* PropertyInspector::find_field(std::string_view path) const {
  for(auto& field : m_fields) {
    if(field->m_path == path && field->m_is_editable) {
      return field->m_input;
    }
  }
  return nullptr;
}

QWidget* PropertyInspector::find_display(std::string_view path) const {
  for(auto& field : m_fields) {
    if(field->m_path == path) {
      return field->m_input;
    }
  }
  return nullptr;
}

void PropertyInspector::attach(Document* document) {
  m_subscription.release();
  m_bounds_cache.clear();
  m_extractions.clear();
  m_group_styles.clear();
  forget_contents();
  m_is_reusable = false;
  m_document = document;
  m_nodes.clear();
  m_current = NodeId();
  m_edited_path.clear();
  if(m_document) {
    m_subscription = m_document->subscribe([this] (const auto& changes) {
      on_change(changes);
    });
  }
}

void PropertyInspector::give_initial_grids() {
  if(!m_editor || m_workspace != Workspace::DESIGN ||
      m_editor->get_document().is_publishing()) {
    return;
  }
  initialize_grids(
    m_editor->get_document(), m_editor->get_selection().get_nodes());
}

void PropertyInspector::show_grid_settings(
    std::vector<PropertyDescriptor>& properties) const {
  auto section = std::find_if(properties.begin(), properties.end(),
    [] (const auto& property) { return property.m_path == "grid"; });
  if(section == properties.end()) {
    return;
  }
  auto settings = m_grid_actions ? m_grid_actions->get_settings() :
    GridSettings();
  auto is_square = get_offered_grid(settings) == GridType::SQUARE;
  std::erase_if(section->m_children, [&] (const auto& property) {
    auto is_square_property =
      property.m_path == "grid.size" || property.m_path == "grid.color";
    auto is_shared =
      property.m_path == "grid.visible" || property.m_path == "grid.type";
    return !is_shared && is_square_property != is_square;
  });
  for(auto& property : section->m_children) {
    if(property.m_path == "grid.visible") {
      property.m_value = is_grid_visible(settings);
      property.m_is_mixed = false;
    } else if(property.m_path == "grid.type") {
      auto choice = std::get<Choice>(property.m_value);
      choice.m_index = is_square ? 1 : 0;
      property.m_value = std::move(choice);
      property.m_is_mixed = false;
    }
  }
}

std::vector<PropertyDescriptor> PropertyInspector::extract() {
  auto selection = m_editor ? &m_editor->get_text_selection() : nullptr;
  auto is_editing = selection && selection->is_editing();
  auto version = m_document->get_version();
  std::erase_if(m_extractions, [&] (const auto& extraction) {
    return extraction.m_version != version;
  });
  if(!is_editing) {
    for(auto& extraction : m_extractions) {
      if(extraction.m_nodes == m_nodes) {
        return extraction.m_properties;
      }
    }
  }
  auto memo = BoundsMemo(*m_document, m_bounds_cache);
  auto properties =
    extract_common_properties(
      *m_document, m_nodes, m_measurer, selection, &m_group_styles);
  if(!is_editing) {
    if(m_extractions.size() == EXTRACTION_LIMIT) {
      m_extractions.erase(m_extractions.begin());
    }
    m_extractions.push_back(Extraction(m_nodes, version, properties));
  }
  return properties;
}

void PropertyInspector::refresh() {
  auto properties = std::vector<PropertyDescriptor>();
  m_sources.clear();
  if(m_document) {
    std::erase_if(m_nodes, [&] (const auto& id) {
      return !m_document->find(id);
    });
    properties = extract();
    if(m_is_corner_split) {
      split_corners(properties);
    }
    if(m_is_padding_split) {
      split_corners(properties, "layout.padding.mode");
    }
    show_grid_settings(properties);
    for(auto& id : m_nodes) {
      if(auto source = get_source(*m_document, id); !source.is_nil()) {
        m_sources.push_back(source);
      }
    }
  } else {
    m_nodes.clear();
  }
  m_current = m_nodes.empty() ? NodeId() : m_nodes.back();
  auto is_locked = find_lock();
  auto is_same = is_same_structure(properties, m_properties) &&
    is_locked == m_is_locked;
  auto was_locked = std::exchange(m_is_locked, is_locked);
  auto previous = std::exchange(m_properties, std::move(properties));
  if(is_same && !m_is_rebuild_pending && !m_sections.empty()) {
    update_fields();
  } else if(m_is_committing) {
    if(!m_is_rebuild_pending) {
      m_is_rebuild_pending = true;
      QTimer::singleShot(0, this, [this] {
        if(m_is_rebuild_pending) {
          rebuild();
        }
      });
    }
  } else {
    replace(std::move(previous), was_locked);
  }
}

void PropertyInspector::rebuild() {
  forget_contents();
  build(m_scroll->verticalScrollBar()->value());
}

void PropertyInspector::forget_contents() {
  for(auto& content : m_contents) {
    content.m_widget->deleteLater();
  }
  m_contents.clear();
}

void PropertyInspector::replace(
    std::vector<PropertyDescriptor> previous, bool was_locked) {
  m_is_rebuild_pending = false;
  auto generation = std::exchange(m_generation, ++m_last_generation);
  discard_preview();
  if(auto focus = QApplication::focusWidget();
      focus && m_content && m_content->isAncestorOf(focus)) {
    focus->clearFocus();
    release();
  }
  auto scroll = m_scroll->verticalScrollBar()->value();
  if(m_footer) {
    m_footer->hide();
    m_footer->setParent(this);
  }
  if(auto old = m_scroll->takeWidget(); old && !m_is_reusable) {
    old->deleteLater();
  } else if(old) {
    old->hide();
    m_contents.push_back(Content(old, m_layout, std::move(m_sections),
      std::move(m_fields), std::move(previous), was_locked, generation));
    if(m_contents.size() > CONTENT_LIMIT) {
      m_contents.front().m_widget->deleteLater();
      m_contents.erase(m_contents.begin());
    }
  }
  m_sections.clear();
  m_fields.clear();
  m_content = nullptr;
  auto content = std::find_if(m_contents.begin(), m_contents.end(),
    [&] (const auto& content) {
      return content.m_is_locked == m_is_locked &&
        is_same_structure(content.m_properties, m_properties);
    });
  if(content == m_contents.end()) {
    build(scroll);
    return;
  }
  m_content = content->m_widget;
  m_layout = content->m_layout;
  m_sections = std::move(content->m_sections);
  m_fields = std::move(content->m_fields);
  m_generation = content->m_generation;
  m_contents.erase(content);
  m_is_reusable = true;
  if(m_footer) {
    m_layout->insertWidget(m_layout->count() - 1, m_footer);
    m_footer->show();
  }
  m_scroll->setWidget(m_content);
  m_scroll->verticalScrollBar()->setValue(scroll);
  for(auto& field : m_fields) {
    if(auto property = find_property(m_properties, field->m_path)) {
      field->m_update(*property);
    }
  }
}

void PropertyInspector::build(int scroll) {
  m_is_rebuild_pending = false;
  m_generation = ++m_last_generation;
  discard_preview();
  if(auto focus = QApplication::focusWidget();
      focus && m_content && m_content->isAncestorOf(focus)) {
    focus->clearFocus();
    release();
  }
  if(!m_document) {
    m_properties.clear();
  }
  m_fields.clear();
  m_sections.clear();
  if(m_footer) {
    m_footer->hide();
    m_footer->setParent(this);
  }
  auto old = m_scroll->takeWidget();
  if(old) {
    old->deleteLater();
  }
  m_content = new QWidget();
  m_content->setObjectName("inspector_content");
  m_layout = new QVBoxLayout(m_content);
  m_layout->setContentsMargins(0, 0, 0, 0);
  m_layout->setSpacing(0);
  auto add_rule = [&] {
    m_layout->addWidget(make_rule(Qt::Horizontal));
  };
  if(m_workspace == Workspace::PROTOTYPE) {
    auto frame = make_section(
      "Interaction", std::nullopt, get_section_metrics("interaction"));
    auto add = make_icon_button(Glyph::PLUS, "Add Interaction");
    add->setEnabled(false);
    frame.m_header->addWidget(
      fit_header(add, PLUS_BUTTON_WIDTH, PLUS_ICON_SIZE));
    frame.m_layout->addWidget(make_static_combo("Trigger", "Tap"));
    frame.m_layout->addWidget(make_static_combo("Type", "Transition"));
    frame.m_layout->addWidget(make_static_combo("Destination", ""));
    frame.m_layout->addWidget(make_static_combo("Animation", "None"));
    frame.m_layout->addWidget(make_static_combo("Easing", "Ease In"));
    frame.m_layout->addWidget(make_static_combo("Duration", "0.2 s"));
    m_layout->addWidget(frame.m_widget);
    m_sections.emplace_back("interaction", frame.m_widget);
  } else if(m_workspace == Workspace::SHARE) {
    auto frame = make_section("Link Settings", std::nullopt,
      get_section_metrics("link_settings"));
    frame.m_layout->addWidget(make_static_combo("Link", "Untitled"));
    frame.m_layout->addWidget(
      make_static_combo("View Setting", "Design Review"));
    frame.m_layout->addWidget(
      make_static_combo("Link Access", "Anyone with the link"));
    auto create = new QToolButton();
    create->setObjectName("text_button");
    create->setText(translate("inspector", "Create Link"));
    create->setEnabled(false);
    frame.m_layout->addWidget(create);
    m_layout->addWidget(frame.m_widget);
    m_sections.emplace_back("link_settings", frame.m_widget);
  } else {
    auto is_empty = m_properties.empty();
    auto sections = is_empty ? make_empty_sections() : m_properties;
    if(m_footer && m_is_footer_exclusive) {
      sections.clear();
    }
    auto binding = Binding();
    binding.m_find = [sections = std::make_shared<
        std::vector<PropertyDescriptor>>(sections)] (std::string_view path) {
      return find_property(*sections, path);
    };
    binding.m_editor = [this, is_empty] (
        const PropertyDescriptor& property) -> const PropertyEditor* {
      if(is_empty || !m_editor || property.m_is_read_only) {
        return nullptr;
      }
      if(is_grid_setting(property.m_path)) {
        return m_grid_actions ? &GRID_SETTING_EDITOR : nullptr;
      }
      return m_property_editors.find(property.m_path);
    };
    auto generation = m_generation;
    binding.m_commit = [this, generation] (
        const std::string& path, const PropertyValue& value) {
      commit(generation, path, value);
    };
    binding.m_finish = [this, generation] (const std::string& path) {
      finish(generation, path);
    };
    binding.m_preview = [this, generation] (
        const std::string& path, const PropertyValue& value) {
      preview(generation, path, value);
    };
    binding.m_cancel = [this, generation] (const std::string& path) {
      cancel(generation, path);
    };
    binding.m_release = [this] {
      release();
    };
    binding.m_edit_state_name = [this] {
      auto list = find_field("component.state");
      if(!list) {
        return;
      }
      for(auto row : list->findChildren<QWidget*>("state_row")) {
        if(row->property("selected").toBool()) {
          static_cast<StateRow*>(row)->edit();
        }
      }
    };
    binding.m_register = [this] (const std::string& path, QWidget* input,
        bool is_editable, Updater update) {
      m_fields.push_back(std::make_unique<Field>(
        path, input, is_editable, std::move(update)));
    };
    binding.m_pick = [this] (QWidget& anchor, const std::string& path) {
      open_picker(QRect(anchor.mapToGlobal(QPoint(0, 0)), anchor.size()),
        path);
    };
    binding.m_conversion = [this] {
      return m_conversion.get();
    };
    binding.m_font_families = m_font_families;
    binding.m_font_styles = m_font_styles;
    binding.m_actions = m_actions;
    binding.m_is_enabled = !is_empty && !m_is_locked;
    auto current = static_cast<SectionFrame*>(nullptr);
    auto frames = std::vector<SectionFrame>();
    frames.reserve(sections.size());
    for(auto& section : sections) {
      auto& path = section.m_path;
      if(!continues_group(path) || !current) {
        if(current) {
          add_rule();
        }
        frames.push_back(make_section(
          has_header(path) ? section.m_label : QString(),
          get_info_feature(path), get_section_metrics(path)));
        current = &frames.back();
        if(auto heading =
            current->m_widget->findChild<QLabel*>("section_heading")) {
          heading->setProperty("empty", is_empty);
        }
        current->m_widget->setEnabled(!is_empty && !m_is_locked);
        m_layout->addWidget(current->m_widget);
      }
      auto& frame = *current;
      if(path == "align") {
        build_align(binding, *frame.m_layout);
      } else if(path == "boolean") {
        build_boolean(binding, *frame.m_layout);
      } else if(path == "component") {
        build_component(binding, frame);
      } else if(path == "transform") {
        build_transform(binding, frame);
      } else if(path == "layout") {
        build_layout(binding, frame);
      } else if(path == "scrolling") {
        build_scrolling(binding, frame);
      } else if(path == "text") {
        build_text(binding, frame);
      } else if(path == "appearance") {
        build_appearance(binding, frame);
      } else if(path == "geometry") {
        build_geometry(binding, frame);
      } else if(path == "fill") {
        build_fill(binding, frame);
      } else if(path == "stroke") {
        build_stroke(binding, frame);
      } else if(path == "grid") {
        build_grid(binding, frame);
      } else if(path == "effects") {
        build_effects(binding, frame);
      } else if(path == "export") {
        build_export(binding, frame);
      } else {
        build_generic(binding, section, *frame.m_layout);
      }
      m_sections.emplace_back(path, frame.m_widget);
    }
    if(current) {
      add_rule();
    }
    for(auto& field : m_fields) {
      if(auto property = find_property(sections, field->m_path)) {
        field->m_update(*property);
      }
    }
    if(is_empty) {
      m_properties.clear();
    }
    if(m_footer) {
      m_layout->addWidget(m_footer);
      m_footer->show();
    }
  }
  m_layout->addStretch(1);
  m_scroll->setWidget(m_content);
  m_scroll->verticalScrollBar()->setValue(scroll);
  m_is_reusable = true;
}

void PropertyInspector::update_fields() {
  for(auto& field : m_fields) {
    auto property = find_property(m_properties, field->m_path);
    if(!property) {
      continue;
    }
    if(field->m_path == m_preview_path && field->m_input->hasFocus()) {
      continue;
    }
    if(m_is_committing || !field->m_input->hasFocus()) {
      field->m_update(*property);
    }
  }
}

ColorPicker& PropertyInspector::get_color_picker() {
  return *m_picker;
}

const std::shared_ptr<const DisplayConversion>&
    PropertyInspector::get_display_conversion() const {
  return m_conversion;
}

void PropertyInspector::set_display_conversion(
    std::shared_ptr<const DisplayConversion> conversion) {
  if(conversion == m_conversion) {
    return;
  }
  m_conversion = std::move(conversion);
  m_picker->set_display_conversion(m_conversion);
  for(auto& field : m_fields) {
    if(field->m_input->objectName() != "swatch") {
      continue;
    }
    if(auto property = find_property(m_properties, field->m_path)) {
      field->m_update(*property);
    }
  }
}

const std::string& PropertyInspector::get_picked_path() const {
  return m_picked_path;
}

bool PropertyInspector::open_color_picker(std::string_view path) {
  auto field = find_field(path);
  if(!field || !field->isEnabled()) {
    return false;
  }
  open_picker(QRect(field->mapToGlobal(QPoint(0, 0)), field->size()),
    std::string(path));
  return true;
}

bool PropertyInspector::open_eyedropper() {
  if(m_picker->isVisible()) {
    m_picker->pick_from_screen();
    return true;
  }
  for(auto button : findChildren<QToolButton*>()) {
    if(button->property("color_path").toString() == "fill.color" &&
        button->isVisibleTo(this) && button->isEnabled()) {
      button->click();
      return true;
    }
  }
  return false;
}

bool PropertyInspector::is_locked() const {
  return m_is_locked;
}

void PropertyInspector::set_release_handler(ReleaseHandler handler) {
  m_release_handler = std::move(handler);
}

void PropertyInspector::commit(
    int generation, const std::string& path, const PropertyValue& value) {
  if(generation != m_generation) {
    return;
  }
  if(path == m_preview_path) {
    discard_preview();
  }
  apply(path, value);
}

void PropertyInspector::apply(
    const std::string& path, const PropertyValue& value) {
  if(!m_editor) {
    return;
  }
  if(is_grid_setting(path)) {
    if(m_grid_actions) {
      m_is_committing = true;
      if(path == "grid.visible") {
        m_grid_actions->toggle(
          get_offered_grid(m_grid_actions->get_settings()));
      } else if(auto choice = std::get_if<Choice>(&value)) {
        m_grid_actions->choose(
          choice->m_index == 1 ? GridType::SQUARE : GridType::LAYOUT);
      }
      m_is_committing = false;
    }
    return;
  }
  auto editor = m_property_editors.find(path);
  if(!editor) {
    return;
  }
  if(path == "text.frame" && m_edit_end_handler &&
      m_editor->get_text_selection().is_editing()) {
    m_edit_end_handler();
  }
  auto& history = m_editor->get_history();
  if(path != m_edited_path) {
    history.seal();
    m_edited_path = path;
  }
  auto is_corner_mode = path == "geometry.radii";
  auto is_padding_mode = path == "layout.padding.mode";
  if(auto choice = std::get_if<Choice>(&value); choice && is_corner_mode) {
    m_is_corner_split = choice->m_index == 1;
  } else if(choice && is_padding_mode) {
    m_is_padding_split = choice->m_index == 1;
  }
  auto command = editor->m_setter(m_editor->get_document(), m_nodes, value);
  if((is_corner_mode || is_padding_mode) && !command) {
    refresh();
    return;
  }
  m_is_committing = true;
  if(command) {
    try {
      m_editor->merge(std::move(command));
    } catch(const std::exception&) {}
    if(is_text_appearance(path)) {
      remember_text(*m_editor, m_nodes);
    }
  }
  if(!m_is_rebuild_pending) {
    update_fields();
  }
  m_is_committing = false;
}

void PropertyInspector::finish(int generation, const std::string& path) {
  if(generation != m_generation) {
    return;
  }
  if(path == m_preview_path) {
    discard_preview();
  }
  seal(path);
}

void PropertyInspector::preview(
    int generation, const std::string& path, const PropertyValue& value) {
  if(generation != m_generation || !m_editor) {
    return;
  }
  auto editor = m_property_editors.find(path);
  if(!editor) {
    return;
  }
  auto& document = m_editor->get_document();
  if(path != m_preview_path) {
    discard_preview();
    m_editor->get_history().seal();
    m_edited_path.clear();
    m_preview_path = path;
    for(auto& id : m_nodes) {
      collect_nodes(document, id, m_preview_nodes);
    }
  }
  auto is_committing = std::exchange(m_is_committing, true);
  try {
    auto transaction = Transaction(document);
    restore_nodes(document, transaction, m_preview_nodes);
    if(auto command = editor->m_setter(document, m_nodes, value)) {
      command->apply(document, transaction);
    }
    transaction.commit_unrecorded();
  } catch(const std::exception&) {}
  m_is_committing = is_committing;
}

void PropertyInspector::cancel(int generation, const std::string& path) {
  if(generation == m_generation && path == m_preview_path) {
    discard_preview();
  }
}

void PropertyInspector::discard_preview() {
  if(m_preview_path.empty()) {
    return;
  }
  m_preview_path.clear();
  auto nodes = std::exchange(m_preview_nodes, std::vector<Node>());
  if(!m_editor) {
    return;
  }
  auto& document = m_editor->get_document();
  auto is_committing = std::exchange(m_is_committing, true);
  try {
    auto transaction = Transaction(document);
    restore_nodes(document, transaction, nodes);
    transaction.commit_unrecorded();
  } catch(const std::exception&) {}
  m_is_committing = is_committing;
}

void PropertyInspector::set_edit_end_handler(EditEndHandler handler) {
  m_edit_end_handler = std::move(handler);
}

void PropertyInspector::set_focus_handler(FocusHandler handler) {
  m_focus_handler = std::move(handler);
}

const std::string& PropertyInspector::get_focused_path() const {
  return m_focused_path;
}

void PropertyInspector::release() {
  if(m_release_handler) {
    m_release_handler();
  }
}

void PropertyInspector::seal(const std::string& path) {
  if(!m_editor || path != m_edited_path) {
    return;
  }
  m_editor->get_history().seal();
  m_edited_path.clear();
}

void PropertyInspector::open_picker(
    const QRect& anchor, const std::string& path) {
  auto property = find_property(m_properties, path);
  if(!property || !m_editor) {
    return;
  }
  if(m_picker->isVisible()) {
    m_picker->hide();
  }
  auto is_fill = path.ends_with(".paint");
  auto fill = Fill(SolidFill());
  if(auto value = std::get_if<Fill>(&property->m_value)) {
    fill = *value;
    if(std::holds_alternative<NoFill>(fill)) {
      fill = SolidFill(Color(1, 1, 1, 1));
    }
  } else if(auto color = std::get_if<Color>(&property->m_value)) {
    fill = SolidFill(*color);
  }
  m_picker->set_gradient_enabled(is_fill && (m_nodes.empty() ||
    !std::all_of(m_nodes.begin(), m_nodes.end(), [&] (const auto& id) {
      auto node = m_editor->get_document().find(id);
      return node && (node->get_text() ||
        is_text_reference(m_editor->get_document(), id));
    })));
  m_picker->set_fill(fill);
  m_picker->set_swatches(
    m_editor->get_document().get_resources().m_picker_swatches);
  m_picked_path = path;
  auto window = this->window();
  auto left = mapToGlobal(QPoint(0, 0)).x();
  if(window) {
    left = std::min(left, window->mapToGlobal(QPoint(0, 0)).x() +
      window->width());
  }
  m_picker->popup(QRect(left, anchor.top(), 1, anchor.height()));
}

void PropertyInspector::add_swatch(const Color& color) {
  if(!m_editor) {
    return;
  }
  auto swatches = m_editor->get_document().get_resources().m_picker_swatches;
  if(std::find(swatches.begin(), swatches.end(), color) != swatches.end()) {
    return;
  }
  swatches.insert(swatches.begin(), color);
  seal(m_edited_path);
  try {
    m_editor->execute(
      std::make_unique<SetPickerSwatchesCommand>(std::move(swatches)));
  } catch(const std::exception&) {}
  m_picker->set_swatches(
    m_editor->get_document().get_resources().m_picker_swatches);
}

bool PropertyInspector::find_lock() const {
  if(!m_document) {
    return false;
  }
  return std::any_of(m_nodes.begin(), m_nodes.end(), [&] (const auto& id) {
    auto header = find_rendered_header(*m_document, id);
    return (header && header->m_is_locked) ||
      is_locked_node(*m_document, id);
  });
}

std::vector<NodeId> PropertyInspector::get_shown_nodes() const {
  auto& selection = m_editor->get_selection();
  auto nodes = selection.get_nodes();
  if(auto editable = get_editable(m_editor->get_document(), nodes);
      !editable.empty()) {
    nodes = std::move(editable);
  }
  auto primary =
    std::find(nodes.begin(), nodes.end(), selection.get_primary());
  if(primary != nodes.end()) {
    std::rotate(primary, primary + 1, nodes.end());
  }
  return nodes;
}

bool PropertyInspector::is_affected(const ChangeSet& changes) const {
  auto selected = std::unordered_set<NodeId>(m_nodes.begin(), m_nodes.end());
  auto lineage = std::unordered_set<NodeId>();
  for(auto& id : m_nodes) {
    auto node = m_document->find(id);
    while(node && lineage.insert(node->get_id()).second) {
      node = m_document->find(node->m_parent);
    }
  }
  auto is_related = [&] (const NodeId& id) {
    if(lineage.contains(id)) {
      return true;
    }
    auto node = m_document->find(id);
    while(node && !node->m_parent.is_nil()) {
      if(selected.contains(node->m_parent)) {
        return true;
      }
      node = m_document->find(node->m_parent);
    }
    return std::find(m_sources.begin(), m_sources.end(), id) !=
      m_sources.end();
  };
  for(auto& change : changes.m_modified) {
    if(is_related(change.m_id)) {
      return true;
    }
  }
  for(auto& id : changes.m_moved) {
    if(is_related(id)) {
      return true;
    }
  }
  for(auto& id : changes.m_inserted) {
    if(is_related(id)) {
      return true;
    }
  }
  return !changes.m_removed.empty() && std::any_of(m_nodes.begin(),
    m_nodes.end(), [&] (const auto& id) {
      return !m_document->get(id).m_children.empty();
    });
}

void PropertyInspector::on_change(const ChangeSet& changes) {
  if(!changes.m_inserted.empty() || !changes.m_removed.empty() ||
      !changes.m_moved.empty() || !changes.m_components.empty() ||
      !changes.m_images.empty() || !changes.m_swatches.empty() ||
      !changes.m_character_styles.empty() ||
      std::any_of(changes.m_modified.begin(), changes.m_modified.end(),
        [] (const auto& change) {
          return change.m_mask != ChangeMask::TRANSFORM;
        })) {
    m_group_styles.clear();
  }
  if(changes.m_is_picker_swatch_changed && m_picker->isVisible()) {
    m_picker->set_swatches(m_document->get_resources().m_picker_swatches);
  }
  if(m_nodes.empty()) {
    return;
  }
  auto is_removed = std::any_of(m_nodes.begin(), m_nodes.end(),
    [&] (const auto& id) {
      return !m_document->find(id);
    });
  if(is_removed || is_affected(changes) || !changes.m_components.empty() ||
      changes.m_is_asset_group_changed) {
    if(m_is_refresh_deferred) {
      m_is_refresh_pending = true;
    } else {
      refresh();
    }
  }
}
