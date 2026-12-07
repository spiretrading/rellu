#include <QEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QObject>
#include "FontChoices.hpp"

using namespace Rellu;

namespace {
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
