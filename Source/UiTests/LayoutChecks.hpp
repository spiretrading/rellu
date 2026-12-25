#ifndef RELLU_UI_TESTS_LAYOUT_CHECKS_HPP
#define RELLU_UI_TESTS_LAYOUT_CHECKS_HPP
#include <string>
#include <vector>
#include <QAbstractButton>
#include <QApplication>
#include <QBoxLayout>
#include <QComboBox>
#include <QFont>
#include <QFontDatabase>
#include <QLabel>
#include <QLineEdit>
#include <QPalette>
#include <QScrollArea>
#include <QStyle>
#include <QStyleFactory>
#include <QWidget>
#include "Rellu/Ui/Theme.hpp"

namespace Rellu::Tests {

  class ThemeScope {
    public:
      ThemeScope()
          : m_style(QApplication::style()->name()),
            m_palette(QApplication::palette()),
            m_font(QApplication::font()),
            m_sheet(qApp->styleSheet()) {
        QFontDatabase::addApplicationFont(
          QString(RELLU_FONTS_DIRECTORY) + "/OpenSans-Regular.ttf");
        apply_theme(*qApp);
        auto font = QFont("Open Sans");
        font.setPixelSize(12);
        QApplication::setFont(font);
      }

      ~ThemeScope() {
        qApp->setStyleSheet(m_sheet);
        QApplication::setStyle(QStyleFactory::create(m_style));
        QApplication::setPalette(m_palette);
        QApplication::setFont(m_font);
        QApplication::setFont(m_font, "QMenu");
        QApplication::setFont(m_font, "QMenuBar");
      }

    private:
      QString m_style;
      QPalette m_palette;
      QFont m_font;
      QString m_sheet;
  };

  inline std::vector<std::string> find_overflows(QWidget& inspector) {
    auto overflows = std::vector<std::string>();
    auto name = [] (QWidget& widget) {
      auto text = widget.accessibleName();
      if(auto label = qobject_cast<QLabel*>(&widget)) {
        text = label->text();
      } else if(auto button = qobject_cast<QAbstractButton*>(&widget)) {
        text = button->text().isEmpty() ? button->toolTip() : button->text();
      } else if(auto box = qobject_cast<QComboBox*>(&widget)) {
        text = box->currentText();
      }
      return std::string(widget.metaObject()->className()) + " '" +
        text.toStdString() + "'";
    };
    auto scroll = inspector.findChild<QScrollArea*>("inspector_scroll");
    auto content = scroll->widget();
    auto available = scroll->viewport()->width();
    if(content->minimumSizeHint().width() > available) {
      overflows.push_back("panel needs " +
        std::to_string(content->minimumSizeHint().width()));
      for(auto row : content->findChildren<QWidget*>()) {
        auto parent = row->parentWidget();
        if(!row->isVisibleTo(content) || !parent ||
            parent->objectName() != "inspector_section") {
          continue;
        }
        auto margins = parent->layout()->contentsMargins();
        auto width = row->minimumSizeHint().width() + margins.left() +
          margins.right();
        if(width > available) {
          auto names = std::string();
          for(auto child : row->findChildren<QWidget*>()) {
            if(child->isVisibleTo(row) && (qobject_cast<QLabel*>(child) ||
                qobject_cast<QAbstractButton*>(child) ||
                qobject_cast<QLineEdit*>(child) ||
                qobject_cast<QComboBox*>(child))) {
              names += name(*child) + "=" +
                std::to_string(child->minimumSizeHint().width()) + " ";
            }
          }
          overflows.push_back("  row " + name(*row) + " " +
            std::to_string(width) + ": " + names);
        }
      }
    }
    for(auto section : content->findChildren<QWidget*>("inspector_section")) {
      if(!section->isVisibleTo(content)) {
        continue;
      }
      auto edge = section->contentsRect().right() + 1;
      if(auto layout = section->layout()) {
        edge = section->width() - layout->contentsMargins().right();
      }
      for(auto widget : section->findChildren<QWidget*>()) {
        if(!widget->isVisibleTo(section) || !(qobject_cast<QLabel*>(widget) ||
            qobject_cast<QAbstractButton*>(widget) ||
            qobject_cast<QLineEdit*>(widget) ||
            qobject_cast<QComboBox*>(widget))) {
          continue;
        }
        auto right = widget->mapTo(section, QPoint(widget->width(), 0)).x();
        if(right > edge) {
          overflows.push_back(name(*widget) + " ends at " +
            std::to_string(right) + " past " + std::to_string(edge));
        }
      }
      for(auto layout : section->findChildren<QBoxLayout*>()) {
        if(layout->direction() != QBoxLayout::LeftToRight) {
          continue;
        }
        auto previous = static_cast<QWidget*>(nullptr);
        for(auto i = 0; i != layout->count(); ++i) {
          auto widget = layout->itemAt(i)->widget();
          if(!widget || !widget->isVisibleTo(section)) {
            continue;
          }
          if(previous && previous->geometry().right() >=
              widget->geometry().left()) {
            overflows.push_back(name(*previous) + " overlaps " +
              name(*widget));
          }
          previous = widget;
        }
      }
    }
    return overflows;
  }
}

#endif
