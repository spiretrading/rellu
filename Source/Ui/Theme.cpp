#include <algorithm>
#include <QColor>
#include <QFont>
#include <QKeySequence>
#include <QPainter>
#include <QPainterPath>
#include <QProxyStyle>
#include <QStyleFactory>
#include <QStyleOptionMenuItem>
#include <QWidget>
#include "Rellu/Ui/Theme.hpp"
#include "Rellu/Ui/XdMenus.hpp"
#include "Colors.hpp"

using namespace Rellu;

namespace {
  constexpr auto MENU_ITEM_HEIGHT = 32;
  constexpr auto MENU_TEXT_INDENT = 27;
  constexpr auto MENU_SHORTCUT_GAP = 32;
  constexpr auto MENU_RIGHT_MARGIN = 14;
  constexpr auto MENU_ARROW_WIDTH = 22;
  constexpr auto MENU_BAR_HEIGHT = 32;
  constexpr auto MENU_BAR_PADDING = 12;
  constexpr auto CHECK_BOX_SIZE = 16;
  const auto MENU_BORDER = QColor(0xD0, 0xD0, 0xD0);
  const auto WHITE = QColor(0xFF, 0xFF, 0xFF);
  const auto PLACEHOLDER_CHECK = QColor(0xAD, 0xAD, 0xAD);

  const auto STYLE_SHEET = QString(R"(
QMainWindow, QWidget#central {
  background: #F5F5F5;
}
QWidget#menu_row {
  background: #E4E4E4;
}
QWidget#app_bar {
  background: #F5F5F5;
  border-bottom: 2px solid #E4E4E4;
}
QWidget#toolbar {
  background: #F5F5F5;
  border-right: 2px solid #E4E4E4;
}
QWidget#assets_panel, QWidget#plugins_panel, QWidget#layers_panel,
QWidget#assets_content, QScrollArea#assets_scroll {
  background: #F5F5F5;
}
QWidget#inspector_frame {
  background: #F5F5F5;
  border-left: 2px solid #E4E4E4;
}
QScrollArea#inspector_scroll, QWidget#inspector_content,
QScrollArea#states_scroll, QWidget#states_content {
  background: #F5F5F5;
}
QToolTip {
  background: #F0F0F0;
  color: #3F3F3F;
  border: 1px solid #CFCFCF;
  padding: 5px 8px 7px 8px;
}
QToolButton#toolbar_button, QToolButton#app_bar_button,
QToolButton#panel_button, QToolButton#zoom_presets {
  border: none;
  border-radius: 4px;
  background: transparent;
}
QToolButton#toolbar_button:hover, QToolButton#toolbar_button:pressed,
QToolButton#toolbar_button:checked {
  background: transparent;
}
QToolButton#panel_button:hover {
  background: #EAEAEA;
}
QToolButton#zoom_presets::menu-indicator,
QToolButton#panel_button::menu-indicator,
QToolButton#layers_filter::menu-indicator {
  image: none;
  width: 0px;
}
QToolButton#workspace_button {
  border: none;
  background: transparent;
  font-size: 10pt;
}
QLabel#document_title {
  color: #3F3F3F;
  font-size: 14px;
}
QToolButton#layers_filter {
  border: none;
  background: transparent;
}
QLineEdit#zoom_field {
  background: transparent;
  border: none;
  color: #3F3F3F;
  font-size: 12px;
}
QLabel#panel_heading {
  color: #6E6E6E;
  font-size: 11px;
  letter-spacing: 1px;
}
QLineEdit#search_field {
  background: transparent;
  border: none;
  color: #3F3F3F;
  placeholder-text-color: #666666;
  font-size: 12px;
  padding: 4px 0px 8px 0px;
}
QLineEdit#assets_search_field {
  background: transparent;
  border: none;
  border-bottom: 1px solid #E4E4E4;
  color: #3F3F3F;
  placeholder-text-color: #666666;
  font-size: 10px;
  padding: 4px 0px 8px 0px;
  selection-background-color: #2680EB;
}
QLineEdit#assets_search_field:focus {
  border-bottom: 1px solid #2680EB;
}
QToolButton#section_toggle {
  border: none;
  background: transparent;
  color: #505050;
  font-weight: bold;
  font-size: 10px;
}
QLabel#assets_heading {
  color: #505050;
  font-size: 10px;
  letter-spacing: 0.5px;
}
QLabel#asset_label {
  color: #505050;
  font-size: 10px;
}
QScrollBar#assets_overlay_bar {
  background: transparent;
  border: none;
  width: 4px;
  margin: 0px;
}
QScrollBar#assets_overlay_bar::handle:vertical {
  background: #8E8E8E;
  border-radius: 2px;
  min-height: 20px;
  margin: 0px;
}
QScrollBar#assets_overlay_bar::add-line,
QScrollBar#assets_overlay_bar::sub-line {
  height: 0px;
  border: none;
  background: transparent;
}
QScrollBar#assets_overlay_bar::add-page,
QScrollBar#assets_overlay_bar::sub-page {
  background: transparent;
}
QScrollArea#missing_fonts_scroll, QWidget#missing_fonts_rows {
  background: #F5F5F5;
}
QLabel#font_replacer_title {
  color: #3F3F3F;
  font-size: 12px;
  font-weight: bold;
}
QPushButton#font_replacer_confirm {
  background: #FFFFFF;
  border: 2px solid #4B4B4B;
  border-radius: 16px;
  color: #4B4B4B;
  font-size: 13px;
  font-weight: bold;
}
QPushButton#font_replacer_confirm:hover {
  background: #4B4B4B;
  color: #FFFFFF;
}
QLabel#filter_title {
  color: #666666;
  font-size: 11px;
  font-weight: 600;
  letter-spacing: 1px;
  padding-left: 12px;
}
QPushButton#filter_option, QPushButton#clear_filters {
  border: none;
  background: transparent;
  color: #666666;
  font-size: 11px;
  text-align: left;
  padding-left: 12px;
}
QPushButton#clear_filters {
  padding-left: 9px;
}
QPushButton#filter_option:hover, QPushButton#clear_filters:hover {
  background: #F7F7F7;
}
QPushButton#filter_option:checked {
  color: #1592E6;
}
QPushButton#clear_filters:disabled {
  color: #D1D1D1;
  background: transparent;
}
QFrame#filter_divider {
  background: #D4D4D4;
  border: none;
}
QLabel#asset_detail {
  color: #9F9F9F;
  font-size: 10px;
}
QFrame#recent_searches {
  background: #F5F5F5;
  border: none;
  border-bottom: 1px solid #DBDBDB;
}
QLabel#recent_searches_title {
  color: #3F3F3F;
  font-size: 12px;
  font-weight: bold;
}
QToolButton#recent_searches_clear, QToolButton#clear_filters_link {
  border: none;
  background: transparent;
  color: #5F5F5F;
  font-size: 12px;
}
QToolButton#recent_searches_clear:hover {
  color: #3F3F3F;
}
QWidget#recent_search_row:hover {
  background: #EBEBEB;
}
QToolButton#recent_search {
  border: none;
  background: transparent;
  color: #3F3F3F;
  font-size: 12px;
  text-align: left;
  padding: 5px 4px 5px 0px;
}
QToolButton#recent_search_remove {
  border: none;
  background: transparent;
}
QLabel#character_style_preview {
  background: #FFFFFF;
  border-radius: 1px;
  color: #000000;
  font-size: 17px;
}
QLabel#empty_message, QLabel#empty_link {
  color: #717171;
  font-size: 10px;
}
QLabel#empty_title {
  color: #3F3F3F;
  font-size: 14px;
}
QTreeView#layers {
  background: #F5F5F5;
  border: none;
  outline: 0;
  color: #3F3F3F;
  font-size: 12px;
  show-decoration-selected: 1;
}
QTreeView#layers::item {
  height: 32px;
  border: none;
}
QTreeView#layers::item:first {
  padding-left: 6px;
}
QTreeView#layers::item:selected {
  background: #E0F0FA;
  color: #3F3F3F;
}
QTreeView#layers::item:hover:!selected {
  background: #EAF7FF;
}
QLabel#layers_heading {
  color: #8E8E8E;
  font-size: 10px;
  letter-spacing: 1px;
}
QLabel#section_heading {
  color: #8E8E8E;
  font-size: 10px;
  letter-spacing: 1px;
}
QFrame#section_rule {
  background: #E4E4E4;
  border: none;
}
QLabel#field_label {
  color: #8E8E8E;
  font-size: 11px;
}
QWidget#inspector_content QLabel#field_label {
  font-size: 10px;
  min-height: 15px;
}
QLabel#row_label {
  color: #3F3F3F;
  font-size: 12px;
}
QLabel#row_label:disabled, QLabel#field_label:disabled,
QLabel#section_heading:disabled {
  color: #C8C8C8;
}
QLabel#section_heading[empty="true"]:disabled {
  color: #8E8E8E;
}
QLineEdit#number_field, QLineEdit#text_field {
  background: transparent;
  border: none;
  border-bottom: 1px solid #CACACA;
  color: #3F3F3F;
  font-size: 12px;
  padding: 2px 0px;
  selection-background-color: #2680EB;
}
QLineEdit#number_field[inspector="true"],
QLineEdit#text_field[inspector="true"] {
  border-bottom: 1px solid #DDDDDD;
  padding: 2px 0px 7px 0px;
}
QLineEdit#number_field:focus, QLineEdit#text_field:focus {
  border-bottom: 1px solid #2680EB;
}
QLineEdit#number_field:disabled, QLineEdit#text_field:disabled {
  color: #B8B8B8;
}
QLineEdit#number_field[mixed="true"] {
  color: #3F3F3F;
}
QLineEdit#component_name {
  background: transparent;
  border: none;
  color: #3F3F3F;
  font-size: 12px;
  padding: 0px;
  selection-background-color: #2680EB;
}
QLineEdit#component_name:hover {
  background: #EEF9FF;
}
QLineEdit#component_name:disabled {
  color: #B8B8B8;
}
QWidget#state_row {
  background: transparent;
}
QWidget#state_row[selected="false"]:hover:enabled {
  background: #EEF9FF;
}
QWidget#state_row[selected="true"] {
  background: #E0F0FA;
}
QLabel#state_label {
  color: #3F3F3F;
  font-size: 12px;
}
QLabel#state_label:disabled {
  color: #B8B8B8;
}
QLineEdit#state_name {
  background: #FFFFFF;
  border: 1px solid #1592E6;
  color: #3F3F3F;
  font-size: 12px;
  padding: 0px;
  selection-background-color: #2680EB;
}
QFrame#state_drop_indicator {
  background: #2680EB;
  border: none;
}
QToolButton#state_action {
  background: transparent;
  border: none;
  border-radius: 4px;
}
QToolButton#state_action::menu-indicator {
  image: none;
  width: 0px;
}
QComboBox#choice_field {
  background: #FAFAFA;
  border: 1px solid #DDDDDD;
  border-radius: 4px;
  color: #3F3F3F;
  font-size: 12px;
  padding: 4px 10px 4px 15px;
  min-height: 22px;
}
QComboBox#choice_field:disabled {
  color: #B8B8B8;
}
QComboBox#choice_field[placeholder="true"]:disabled,
QComboBox#line_choice[placeholder="true"]:disabled {
  color: #8E8E8E;
}
QComboBox#choice_field::drop-down, QComboBox#plain_choice::drop-down,
QComboBox#underlined_choice::drop-down, QComboBox#line_choice::drop-down {
  border: none;
  width: 26px;
}
QComboBox#choice_field::down-arrow,
QComboBox#plain_choice::down-arrow,
QComboBox#underlined_choice::down-arrow, QComboBox#line_choice::down-arrow {
  image: none;
}
QComboBox#plain_choice {
  background: transparent;
  border: none;
  color: #3F3F3F;
  font-size: 12px;
  padding: 0px 15px 0px 0px;
  min-height: 22px;
}
QComboBox#plain_choice:disabled {
  color: #B8B8B8;
}
QComboBox#line_choice {
  background: transparent;
  border: none;
  border-bottom: 1px solid #E4E4E4;
  color: #3F3F3F;
  font-size: 12px;
  padding: 2px 0px 7px 0px;
}
QComboBox#line_choice QLineEdit {
  background: transparent;
}
QComboBox#line_choice:disabled,
QComboBox#line_choice QLineEdit:disabled {
  color: #B8B8B8;
}
QComboBox#underlined_choice {
  background: transparent;
  border: none;
  border-bottom: 1px solid #CACACA;
  color: #3F3F3F;
  font-size: 13px;
  padding: 2px 0px;
}
QComboBox#underlined_choice[inspector="true"] {
  border-bottom: 1px solid #E4E4E4;
  padding: 2px 0px 7px 0px;
}
QComboBox#underlined_choice:focus {
  border-bottom: 1px solid #2680EB;
}
QComboBox#underlined_choice QLineEdit {
  background: transparent;
  selection-background-color: #2680EB;
}
QComboBox#underlined_choice:disabled,
QComboBox#underlined_choice QLineEdit:disabled {
  color: #B8B8B8;
}
QComboBox#underlined_choice[inspector="true"] QAbstractItemView {
  background: #FFFFFF;
  border: 1px solid #DDDDDD;
  outline: 0;
}
QComboBox#underlined_choice[inspector="true"]
    QAbstractItemView QScrollBar:vertical {
  background: transparent;
  width: 8px;
  margin: 0px;
}
QComboBox#underlined_choice[inspector="true"]
    QAbstractItemView QScrollBar::handle:vertical {
  background: #8E8E8E;
  border-radius: 2px;
  min-height: 20px;
  margin: 0px 2px 0px 2px;
}
QComboBox#underlined_choice[inspector="true"]
    QAbstractItemView QScrollBar::add-line,
QComboBox#underlined_choice[inspector="true"]
    QAbstractItemView QScrollBar::sub-line {
  height: 0px;
}
QComboBox#underlined_choice[inspector="true"]
    QAbstractItemView QScrollBar::add-page,
QComboBox#underlined_choice[inspector="true"]
    QAbstractItemView QScrollBar::sub-page {
  background: transparent;
}
QComboBox QAbstractItemView {
  background: #FFFFFF;
  border: 1px solid #D0D0D0;
  selection-background-color: #2680EB;
  selection-color: #FFFFFF;
  outline: 0;
}
QToolButton#icon_toggle {
  background: transparent;
  border: none;
  border-radius: 3px;
}
QToolButton#segment {
  background: #FAFAFA;
  border: 1px solid #DDDDDD;
  border-radius: 0px;
}
QToolButton#segment:hover {
  background: #F0F0F0;
}
QToolButton#segment[edge="left"] {
  border-top-left-radius: 4px;
  border-bottom-left-radius: 4px;
}
QToolButton#segment[edge="right"] {
  border-left: none;
  border-top-right-radius: 4px;
  border-bottom-right-radius: 4px;
}
QToolButton#segment[edge="middle"] {
  border-left: none;
}
QToolButton#segment[edge="both"] {
  border-radius: 4px;
}
QToolButton#text_button {
  background: #FAFAFA;
  border: 1px solid #DDDDDD;
  border-radius: 4px;
  color: #3F3F3F;
  font-size: 13px;
  padding: 4px 10px;
}
QToolButton#text_button[repeat_grid="true"] {
  font-size: 12px;
  padding: 0px 3px 4px 4px;
}
QToolButton#text_button:disabled {
  color: #B8B8B8;
}
QToolButton#mode_left, QToolButton#mode_right {
  background: #FAFAFA;
  border: 1px solid #DDDDDD;
  color: #3F3F3F;
  font-size: 12px;
  padding: 0px;
}
QToolButton#mode_left {
  border-top-left-radius: 4px;
  border-bottom-left-radius: 4px;
}
QToolButton#mode_right {
  border-left: none;
  border-top-right-radius: 4px;
  border-bottom-right-radius: 4px;
}
QToolButton#mode_left:checked, QToolButton#mode_right:checked {
  color: #1492E6;
}
QToolButton#mode_left:disabled, QToolButton#mode_right:disabled {
  color: #B8B8B8;
}
QToolButton#joined_left, QToolButton#joined_right {
  background: #FAFAFA;
  border: 1px solid #E4E4E4;
  color: #3F3F3F;
  font-size: 13px;
  padding: 0px;
}
QToolButton#joined_left {
  border-right: 1px solid #E9E9E9;
  border-top-left-radius: 4px;
  border-bottom-left-radius: 4px;
}
QToolButton#joined_right {
  border-left: none;
  border-top-right-radius: 4px;
  border-bottom-right-radius: 4px;
}
QToolButton#joined_left:disabled, QToolButton#joined_right:disabled {
  color: #B8B8B8;
}
QToolButton#text_button:checked {
  background: #FFFFFF;
  border: 1px solid #2680EB;
  color: #2680EB;
}
QToolButton#swatch {
  border: none;
  background: transparent;
}
QCheckBox {
  spacing: 10px;
  color: #3F3F3F;
  font-size: 12px;
}
QCheckBox:disabled {
  color: #B8B8B8;
}
QCheckBox[placeholder="true"]:disabled {
  color: #A3A3A3;
}
QSlider#opacity_slider::groove:horizontal {
  height: 2px;
  background: #6E6E6E;
}
QSlider#opacity_slider::groove:horizontal:disabled {
  background: #D0D0D0;
}
QSlider#opacity_slider::handle:horizontal {
  width: 14px;
  height: 14px;
  margin: -7px 0px;
  border: 2px solid #505050;
  border-radius: 8px;
  background: #F5F5F5;
}
QSlider#opacity_slider::handle:horizontal:disabled {
  width: 14px;
  height: 14px;
  margin: -7px 0px;
  border: 2px solid #D0D0D0;
  border-radius: 8px;
  background: #F5F5F5;
}
QSlider#opacity_slider {
  min-height: 20px;
}
QLabel#placeholder {
  color: #8E8E8E;
  padding: 16px;
}
QScrollBar:vertical {
  width: 8px;
  background: transparent;
  margin: 0px;
}
QScrollBar::handle:vertical {
  background: #C8C8C8;
  border-radius: 3px;
  min-height: 30px;
  margin: 2px;
}
QScrollBar:horizontal {
  height: 8px;
  background: transparent;
  margin: 0px;
}
QScrollBar::handle:horizontal {
  background: #C8C8C8;
  border-radius: 3px;
  min-width: 30px;
  margin: 2px;
}
QScrollBar::add-line, QScrollBar::sub-line {
  width: 0px;
  height: 0px;
}
QScrollBar::add-page, QScrollBar::sub-page {
  background: transparent;
}
)");

  QString to_menu_shortcut(const QString& text) {
    auto sequence = QKeySequence::fromString(text, QKeySequence::NativeText);
    if(sequence.count() != 1) {
      return text;
    }
    return to_xd_shortcut_text(sequence);
  }

  void paint_check(QPainter& painter, const QRectF& box, const QColor& color) {
    auto path = QPainterPath(QPointF(box.left() + box.width() * 0.22,
      box.top() + box.height() * 0.52));
    path.lineTo(box.left() + box.width() * 0.42,
      box.top() + box.height() * 0.72);
    path.lineTo(box.left() + box.width() * 0.78,
      box.top() + box.height() * 0.30);
    auto pen = QPen(color, std::max(1.5, box.width() / 8));
    pen.setCapStyle(Qt::SquareCap);
    pen.setJoinStyle(Qt::MiterJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(path);
  }

  void paint_chevron(
      QPainter& painter, const QRectF& rect, const QColor& color) {
    auto size = std::min(rect.width(), rect.height());
    auto center = rect.center();
    auto half = size * 0.25;
    auto pen = QPen(color, 1.3);
    pen.setCapStyle(Qt::FlatCap);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    painter.drawPolyline(QList<QPointF>({
      QPointF(center.x() - half, center.y() - half / 2),
      QPointF(center.x(), center.y() + half / 2),
      QPointF(center.x() + half, center.y() - half / 2)}));
  }

  class RelluStyle : public QProxyStyle {
    public:
      RelluStyle()
        : QProxyStyle(QStyleFactory::create("Fusion")) {}

      int pixelMetric(PixelMetric metric, const QStyleOption* option,
          const QWidget* widget) const override {
        switch(metric) {
          case PM_MenuPanelWidth:
            return 1;
          case PM_MenuHMargin:
          case PM_MenuVMargin:
          case PM_MenuBarPanelWidth:
          case PM_MenuBarVMargin:
          case PM_MenuBarHMargin:
          case PM_MenuBarItemSpacing:
            return 0;
          case PM_IndicatorWidth:
          case PM_IndicatorHeight:
            return CHECK_BOX_SIZE;
          case PM_SubMenuOverlap:
            return 0;
          default:
            return QProxyStyle::pixelMetric(metric, option, widget);
        }
      }

      QSize sizeFromContents(ContentsType type, const QStyleOption* option,
          const QSize& size, const QWidget* widget) const override {
        if(type == CT_MenuItem) {
          auto item = qstyleoption_cast<const QStyleOptionMenuItem*>(option);
          if(!item) {
            return size;
          }
          if(item->menuItemType == QStyleOptionMenuItem::Separator) {
            return QSize(10, 1);
          }
          auto text = item->text;
          auto shortcut = QString();
          if(auto tab = text.indexOf('\t'); tab != -1) {
            shortcut = to_menu_shortcut(text.mid(tab + 1));
            text = text.left(tab);
          }
          auto metrics = item->fontMetrics;
          auto width = MENU_TEXT_INDENT + metrics.horizontalAdvance(
            QString(text).remove('&')) + MENU_RIGHT_MARGIN;
          if(!shortcut.isEmpty()) {
            width += MENU_SHORTCUT_GAP + metrics.horizontalAdvance(shortcut);
          }
          if(item->menuItemType == QStyleOptionMenuItem::SubMenu) {
            width += MENU_SHORTCUT_GAP + MENU_ARROW_WIDTH;
          }
          return QSize(width, MENU_ITEM_HEIGHT);
        } else if(type == CT_MenuBarItem) {
          return QSize(size.width() + 2 * MENU_BAR_PADDING, MENU_BAR_HEIGHT);
        }
        return QProxyStyle::sizeFromContents(type, option, size, widget);
      }

      void drawPrimitive(PrimitiveElement element, const QStyleOption* option,
          QPainter* painter, const QWidget* widget) const override {
        if(element == PE_PanelMenu || element == PE_FrameMenu) {
          painter->save();
          painter->setPen(MENU_BORDER);
          painter->setBrush(element == PE_PanelMenu ? Colors::PANEL :
            QColor(Qt::transparent));
          painter->drawRect(option->rect.adjusted(0, 0, -1, -1));
          painter->restore();
          return;
        } else if(element == PE_PanelMenuBar) {
          painter->fillRect(option->rect, Colors::MENU_ROW);
          return;
        } else if(element == PE_IndicatorCheckBox) {
          draw_check_box(*option, *painter, widget);
          return;
        } else if(element == PE_IndicatorArrowDown) {
          painter->save();
          painter->setRenderHint(QPainter::Antialiasing);
          paint_chevron(*painter, QRectF(option->rect),
            option->state & State_Enabled ? Colors::ICON :
            Colors::DISABLED_TEXT);
          painter->restore();
          return;
        }
        QProxyStyle::drawPrimitive(element, option, painter, widget);
      }

      void drawControl(ControlElement element, const QStyleOption* option,
          QPainter* painter, const QWidget* widget) const override {
        if(element == CE_MenuItem) {
          if(auto item =
              qstyleoption_cast<const QStyleOptionMenuItem*>(option)) {
            draw_menu_item(*item, *painter);
            return;
          }
        } else if(element == CE_MenuBarItem) {
          if(auto item =
              qstyleoption_cast<const QStyleOptionMenuItem*>(option)) {
            draw_menu_bar_item(*item, *painter);
            return;
          }
        } else if(element == CE_MenuBarEmptyArea ||
            element == CE_MenuEmptyArea) {
          painter->fillRect(option->rect, element == CE_MenuBarEmptyArea ?
            Colors::MENU_ROW : Colors::PANEL);
          return;
        }
        QProxyStyle::drawControl(element, option, painter, widget);
      }

      int styleHint(StyleHint hint, const QStyleOption* option,
          const QWidget* widget, QStyleHintReturn* data) const override {
        if(hint == SH_Menu_SubMenuPopupDelay) {
          return 150;
        } else if(hint == SH_ComboBox_Popup) {
          return 0;
        }
        return QProxyStyle::styleHint(hint, option, widget, data);
      }

    private:
      void draw_check_box(const QStyleOption& option, QPainter& painter,
          const QWidget* widget) const {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        auto box = QRectF(option.rect).adjusted(0.75, 0.75, -0.75, -0.75);
        auto is_enabled = static_cast<bool>(option.state & State_Enabled);
        auto color = is_enabled ? Colors::CHECK :
          widget && widget->property("placeholder").toBool() ?
            PLACEHOLDER_CHECK : Colors::DISABLED_TEXT;
        if(option.state & State_On) {
          painter.setPen(Qt::NoPen);
          painter.setBrush(color);
          painter.drawRoundedRect(box.adjusted(-0.75, -0.75, 0.75, 0.75), 2,
            2);
          paint_check(painter, box, WHITE);
        } else if(option.state & State_NoChange) {
          painter.setPen(Qt::NoPen);
          painter.setBrush(color);
          painter.drawRoundedRect(box.adjusted(-0.75, -0.75, 0.75, 0.75), 2,
            2);
          painter.setPen(QPen(WHITE, 2));
          painter.drawLine(QPointF(box.left() + 3, box.center().y()),
            QPointF(box.right() - 3, box.center().y()));
        } else {
          painter.setPen(QPen(color, 1.5));
          painter.setBrush(Qt::NoBrush);
          painter.drawRoundedRect(box, 2, 2);
        }
        painter.restore();
      }

      void draw_menu_item(
          const QStyleOptionMenuItem& item, QPainter& painter) const {
        painter.save();
        auto& rect = item.rect;
        painter.fillRect(rect, Colors::PANEL);
        if(item.menuItemType == QStyleOptionMenuItem::Separator) {
          painter.fillRect(QRect(rect.left(), rect.center().y(),
            rect.width(), 1), Colors::MENU_SEPARATOR);
          painter.restore();
          return;
        }
        auto is_enabled = static_cast<bool>(item.state & State_Enabled);
        auto is_selected =
          is_enabled && static_cast<bool>(item.state & State_Selected);
        if(is_selected) {
          painter.fillRect(rect, Colors::SELECTION);
        }
        auto color = is_selected ? WHITE :
          is_enabled ? Colors::TEXT : Colors::DISABLED_TEXT;
        painter.setRenderHint(QPainter::Antialiasing);
        if(item.checkType != QStyleOptionMenuItem::NotCheckable &&
            item.checked) {
          auto box = QRectF(rect.left() + 7, rect.center().y() - 6, 12, 12);
          paint_check(painter, box, color);
        }
        auto text = item.text;
        auto shortcut = QString();
        if(auto tab = text.indexOf('\t'); tab != -1) {
          shortcut = to_menu_shortcut(text.mid(tab + 1));
          text = text.left(tab);
        }
        painter.setFont(item.font);
        painter.setPen(color);
        auto text_rect = rect.adjusted(MENU_TEXT_INDENT, 0, 0, 0);
        painter.drawText(text_rect, Qt::AlignVCenter | Qt::AlignLeft |
          Qt::TextShowMnemonic | Qt::TextHideMnemonic, text);
        if(!shortcut.isEmpty()) {
          painter.drawText(rect.adjusted(0, 0, -MENU_RIGHT_MARGIN, 0),
            Qt::AlignVCenter | Qt::AlignRight, shortcut);
        }
        if(item.menuItemType == QStyleOptionMenuItem::SubMenu) {
          auto center = QPointF(rect.right() - MENU_RIGHT_MARGIN - 4,
            rect.center().y() + 0.5);
          painter.setPen(Qt::NoPen);
          painter.setBrush(is_selected ? WHITE :
            is_enabled ? QColor(0x1F, 0x1F, 0x1F) : Colors::DISABLED_TEXT);
          painter.drawPolygon(QList<QPointF>({
            QPointF(center.x() - 3.5, center.y() - 6),
            QPointF(center.x() + 3.5, center.y()),
            QPointF(center.x() - 3.5, center.y() + 6)}));
        }
        painter.restore();
      }

      void draw_menu_bar_item(
          const QStyleOptionMenuItem& item, QPainter& painter) const {
        painter.save();
        auto is_open = static_cast<bool>(item.state & State_Sunken);
        auto is_hovered = static_cast<bool>(item.state & State_Selected);
        if(is_open) {
          painter.fillRect(item.rect, Colors::MENU_PRESSED);
        } else if(is_hovered) {
          painter.fillRect(item.rect, QColor(0xD6, 0xD6, 0xD6));
        } else {
          painter.fillRect(item.rect, Colors::MENU_ROW);
        }
        painter.setFont(item.font);
        painter.setPen(item.state & State_Enabled ? Colors::TEXT :
          Colors::DISABLED_TEXT);
        painter.drawText(item.rect, Qt::AlignCenter | Qt::TextShowMnemonic |
          Qt::TextHideMnemonic, item.text);
        painter.restore();
      }
  };
}

QPalette Rellu::make_light_palette() {
  auto palette = QPalette();
  palette.setColor(QPalette::Window, Colors::PANEL);
  palette.setColor(QPalette::WindowText, Colors::TEXT);
  palette.setColor(QPalette::Base, WHITE);
  palette.setColor(QPalette::AlternateBase, Colors::PANEL);
  palette.setColor(QPalette::Text, Colors::TEXT);
  palette.setColor(QPalette::PlaceholderText, Colors::SECONDARY_TEXT);
  palette.setColor(QPalette::Button, Colors::BUTTON);
  palette.setColor(QPalette::ButtonText, Colors::TEXT);
  palette.setColor(QPalette::BrightText, WHITE);
  palette.setColor(QPalette::ToolTipBase, WHITE);
  palette.setColor(QPalette::ToolTipText, Colors::TEXT);
  palette.setColor(QPalette::Highlight, Colors::SELECTION);
  palette.setColor(QPalette::HighlightedText, WHITE);
  palette.setColor(QPalette::Link, Colors::SELECTION);
  palette.setColor(QPalette::Light, WHITE);
  palette.setColor(QPalette::Midlight, Colors::BUTTON);
  palette.setColor(QPalette::Mid, Colors::BORDER);
  palette.setColor(QPalette::Dark, Colors::BORDER.darker(120));
  palette.setColor(QPalette::Shadow, Colors::BORDER.darker(160));
  for(auto role :
      {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
    palette.setColor(QPalette::Disabled, role, Colors::DISABLED_TEXT);
  }
  palette.setColor(QPalette::Inactive, QPalette::Highlight, Colors::SELECTION);
  palette.setColor(QPalette::Inactive, QPalette::HighlightedText, WHITE);
  return palette;
}

QColor Rellu::get_canvas_color(const Document& document) {
  for(auto& id : document.get_canvas()) {
    if(document.get(id).get_artboard()) {
      return Colors::PASTEBOARD;
    }
  }
  return WHITE;
}

void Rellu::apply_theme(QApplication& application) {
  application.setStyle(new RelluStyle());
  application.setPalette(make_light_palette());
  auto font = QFont("Segoe UI");
  font.setPixelSize(12);
  QApplication::setFont(font);
  auto menu_font = QFont("Segoe UI");
  menu_font.setPixelSize(14);
  QApplication::setFont(menu_font, "QMenu");
  QApplication::setFont(menu_font, "QMenuBar");
  application.setStyleSheet(STYLE_SHEET);
}
