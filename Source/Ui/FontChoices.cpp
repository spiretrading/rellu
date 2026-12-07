#include <algorithm>
#include <cmath>
#include <QAbstractItemView>
#include <QApplication>
#include <QEvent>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QLineEdit>
#include <QObject>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QScreen>
#include <QStyledItemDelegate>
#include "FontChoices.hpp"

using namespace Rellu;

namespace {
  constexpr auto VISIBLE_ROWS = 12;
  constexpr auto CURRENT_ROW = 6;
  constexpr auto ROW_HEIGHT = 62.0 / 3 * 2;
  constexpr auto ROW_INSET = 4.0 / 3;
  constexpr auto TEXT_INDENT = 40.0 / 3;
  constexpr auto BAR_LEFT = 4.0 / 3;
  constexpr auto BAR_WIDTH = 2.0;
  constexpr auto CHECK_RIGHT = 44.0 / 3;
  constexpr auto CHECK_WIDTH = 28.0 / 3;
  constexpr auto CHECK_HEIGHT = 20.0 / 3;
  constexpr auto TEXT_SIZE = 40.0 / 3;
  const auto TEXT_COLOR = QColor(0x3F, 0x3F, 0x3F);
  const auto HOVER_TEXT_COLOR = QColor(0, 0, 0);
  const auto CURRENT_COLOR = QColor(0x15, 0x92, 0xE6);
  const auto HOVER_BACKGROUND = QColor(0xF5, 0xF5, 0xF5);
  const auto CURRENT_HOVER_BACKGROUND = QColor(0xE6, 0xE6, 0xE6);

  class FontChoiceDelegate : public QStyledItemDelegate {
    public:
      explicit FontChoiceDelegate(QComboBox& box)
        : QStyledItemDelegate(&box),
          m_box(&box) {}

      QSize sizeHint(const QStyleOptionViewItem& option,
          const QModelIndex& index) const override {
        return QSize(QStyledItemDelegate::sizeHint(option, index).width(),
          static_cast<int>(std::round(ROW_HEIGHT)));
      }

      void paint(QPainter* painter, const QStyleOptionViewItem& option,
          const QModelIndex& index) const override {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        auto row = QRectF(option.rect);
        auto is_current = index.row() == m_box->currentIndex();
        auto is_hovered = static_cast<bool>(
          option.state & (QStyle::State_MouseOver | QStyle::State_Selected));
        auto area = row.adjusted(ROW_INSET, ROW_INSET, -ROW_INSET, -ROW_INSET);
        if(is_hovered) {
          painter->fillRect(area,
            is_current ? CURRENT_HOVER_BACKGROUND : HOVER_BACKGROUND);
        }
        if(is_current) {
          painter->fillRect(QRectF(row.left() + BAR_LEFT, area.top(),
            BAR_WIDTH, area.height()), CURRENT_COLOR);
          auto center_y = row.center().y();
          auto right = row.right() - CHECK_RIGHT;
          auto check = QPainterPath(
            QPointF(right - CHECK_WIDTH, center_y));
          check.lineTo(right - CHECK_WIDTH * 0.62,
            center_y + CHECK_HEIGHT / 2);
          check.lineTo(right, center_y - CHECK_HEIGHT / 2);
          auto pen = QPen(CURRENT_COLOR, 4.0 / 3);
          pen.setCapStyle(Qt::RoundCap);
          pen.setJoinStyle(Qt::RoundJoin);
          painter->setPen(pen);
          painter->setBrush(Qt::NoBrush);
          painter->drawPath(check);
        }
        auto font = QApplication::font();
        font.setPixelSize(static_cast<int>(std::round(TEXT_SIZE)));
        painter->setFont(font);
        if(is_current) {
          painter->setPen(CURRENT_COLOR);
        } else if(is_hovered) {
          painter->setPen(HOVER_TEXT_COLOR);
        } else {
          painter->setPen(TEXT_COLOR);
        }
        auto text = row.adjusted(TEXT_INDENT, 0,
          -(CHECK_RIGHT + CHECK_WIDTH + TEXT_INDENT), 0);
        painter->drawText(text, Qt::AlignLeft | Qt::AlignVCenter,
          QFontMetricsF(font).elidedText(
            index.data(Qt::DisplayRole).toString(), Qt::ElideRight,
            text.width()));
        painter->restore();
      }

    private:
      QComboBox* m_box;
  };

  class FontPopupPlacement : public QObject {
    public:
      explicit FontPopupPlacement(QComboBox& box)
        : QObject(&box),
          m_box(&box) {}

    protected:
      bool eventFilter(QObject* watched, QEvent* event) override {
        if(event->type() == QEvent::Show) {
          place();
        }
        return QObject::eventFilter(watched, event);
      }

    private:
      QComboBox* m_box;

      void place() {
        auto view = m_box->view();
        auto container = view->window();
        auto count = m_box->count();
        auto current = m_box->currentIndex() < 0 ?
          std::min(CURRENT_ROW, count - 1) : m_box->currentIndex();
        auto row_height = view->sizeHintForRow(0);
        if(count == 0 || row_height <= 0) {
          return;
        }
        auto first = std::clamp(current - CURRENT_ROW, 0,
          std::max(count - VISIBLE_ROWS, 0));
        auto column = m_box->modelColumn();
        view->scrollTo(m_box->model()->index(first, column),
          QAbstractItemView::PositionAtTop);
        auto row = view->visualRect(m_box->model()->index(current, column));
        auto row_center = view->viewport()->mapTo(container, row.center());
        auto field = m_box->mapToGlobal(QPoint(0, m_box->height() / 2));
        auto top = field.y() - row_center.y();
        auto position = QPoint(container->x(), top);
        if(auto screen = m_box->screen()) {
          auto bounds = screen->availableGeometry();
          position.setY(std::clamp(position.y(), bounds.top(),
            std::max(bounds.top(), bounds.bottom() - container->height())));
        }
        container->move(position);
      }
  };
  class FontCompletion : public QObject {
    public:
      explicit FontCompletion(QComboBox& box)
          : QObject(&box),
            m_box(&box),
            m_is_deleting(false) {
        box.setCompleter(nullptr);
        box.installEventFilter(this);
        if(auto line = box.lineEdit()) {
          QObject::connect(line, &QLineEdit::textEdited, this,
            [this] (const QString& text) {
              complete(text);
            });
        }
      }

    protected:
      bool eventFilter(QObject* watched, QEvent* event) override {
        if(event->type() == QEvent::KeyPress) {
          auto key = static_cast<QKeyEvent*>(event)->key();
          m_is_deleting = key == Qt::Key_Backspace || key == Qt::Key_Delete;
        }
        return QObject::eventFilter(watched, event);
      }

    private:
      QComboBox* m_box;
      bool m_is_deleting;

      void complete(const QString& text) {
        auto line = m_box->lineEdit();
        if(m_is_deleting || text.isEmpty() ||
            line->cursorPosition() != text.size()) {
          return;
        }
        for(auto i = 0; i != m_box->count(); ++i) {
          auto data = m_box->itemData(i);
          if(!data.isValid()) {
            continue;
          }
          auto name = data.toString();
          if(name.startsWith(text, Qt::CaseInsensitive)) {
            line->setText(name);
            line->setSelection(name.size(), text.size() - name.size());
            return;
          }
        }
      }
  };
}

void Rellu::set_font_choices(QComboBox& box, const QStringList& names) {
  box.clear();
  for(auto& name : names) {
    if(name.isEmpty()) {
      box.addItem("-");
    } else {
      box.addItem(name, name);
    }
  }
}

int Rellu::find_font_choice(const QComboBox& box, const QString& text) {
  for(auto i = 0; i != box.count(); ++i) {
    auto data = box.itemData(i);
    if(data.isValid() &&
        data.toString().compare(text, Qt::CaseInsensitive) == 0) {
      return i;
    }
  }
  return -1;
}

void Rellu::complete_font_choices(QComboBox& box) {
  new FontCompletion(box);
}

void Rellu::present_font_choices(QComboBox& box) {
  box.setMaxVisibleItems(VISIBLE_ROWS);
  box.setItemDelegate(new FontChoiceDelegate(box));
  box.view()->setMouseTracking(true);
  box.view()->window()->installEventFilter(new FontPopupPlacement(box));
}
