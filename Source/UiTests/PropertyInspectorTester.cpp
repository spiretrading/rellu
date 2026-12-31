#include <algorithm>
#include <array>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>
#include <doctest/doctest.h>
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFrame>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMargins>
#include <QMenu>
#include <QMouseEvent>
#include <QRect>
#include <QRegion>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QStyle>
#include <QStyleFactory>
#include <QToolButton>
#include <QWheelEvent>
#include <QWidget>
#include "Rellu/Commands/ArtboardCommands.hpp"
#include "Rellu/Commands/CommandRegistry.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/PropertyCommands.hpp"
#include "Rellu/Commands/ScrollGroupCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Editor/Editor.hpp"
#include "Rellu/Localization/Localization.hpp"
#include "Rellu/Ui/ComponentActions.hpp"
#include "Rellu/Ui/ComponentPropertyEditors.hpp"
#include "Rellu/Ui/EditActions.hpp"
#include "Rellu/Ui/GridActions.hpp"
#include "Rellu/Ui/LayoutProperties.hpp"
#include "Rellu/Ui/PropertyInspector.hpp"
#include "Rellu/Ui/TextMeasurement.hpp"
#include "Rellu/Ui/TextPropertyEditors.hpp"
#include "Rellu/Ui/Theme.hpp"
#include "Rellu/Ui/XdMenus.hpp"
#include "FocusWindow.hpp"
#include "LayoutChecks.hpp"
#include "TestDocument.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  using Sections = std::vector<std::string>;

  std::shared_ptr<const DisplayConversion> make_adobe_rgb() {
    auto profile = DisplayProfile();
    profile.m_primaries = std::array<std::array<double, 3>, 3>({
      std::array<double, 3>({0.6097412, 0.2052765, 0.1492310}),
      std::array<double, 3>({0.3111267, 0.6256714, 0.0632019}),
      std::array<double, 3>({0.0194702, 0.0608673, 0.7445679})});
    auto curve = ToneCurve(563 / 256.0);
    profile.m_curves = std::array<ToneCurve, 3>({curve, curve, curve});
    return std::make_shared<const DisplayConversion>(profile);
  }

  bool is_near(QColor color, QColor expected) {
    return std::abs(color.red() - expected.red()) <= 1 &&
      std::abs(color.green() - expected.green()) <= 1 &&
      std::abs(color.blue() - expected.blue()) <= 1;
  }

  QString get_text(const PropertyInspector& inspector, const char* path) {
    auto property = find_property(inspector.get_properties(), path);
    REQUIRE(property);
    return to_text(property->m_value);
  }

  bool is_mixed(const PropertyInspector& inspector, const char* path) {
    auto property = find_property(inspector.get_properties(), path);
    REQUIRE(property);
    return property->m_is_mixed;
  }

  QLineEdit& get_line(const PropertyInspector& inspector, const char* path) {
    auto line = qobject_cast<QLineEdit*>(inspector.find_field(path));
    REQUIRE(line);
    return *line;
  }

  QLineEdit& get_display(
      const PropertyInspector& inspector, const char* path) {
    auto line = qobject_cast<QLineEdit*>(inspector.find_display(path));
    REQUIRE(line);
    return *line;
  }

  void enter(
      PropertyInspector& inspector, const char* path, const QString& text) {
    auto& line = get_line(inspector, path);
    line.setText(text);
    Q_EMIT line.editingFinished();
  }

  void make_editable(PropertyInspector& inspector, Editor& editor) {
    inspector.set_property_editors(
      make_standard_property_editors(estimate_text_bounds));
    inspector.set_editor(&editor);
  }

  PropertyInspector* make_focused_inspector(Editor& editor) {
    auto inspector = new PropertyInspector();
    auto& library = get_default_font_library();
    auto editors = make_standard_property_editors(estimate_text_bounds);
    add_text_property_editors(editors, library, make_text_measurer(library),
      [editor = &editor] {
        return &editor->get_text_selection();
      });
    inspector->set_property_editors(std::move(editors));
    inspector->set_editor(&editor);
    return inspector;
  }

  QLineEdit& focus(const PropertyInspector& inspector, const char* path) {
    auto& line = get_line(inspector, path);
    line.setFocus();
    line.selectAll();
    REQUIRE(line.hasFocus());
    return line;
  }

  NodeId add_shape(
      Document& document, const NodeId& parent, ShapeGeometry geometry) {
    auto shape = Shape();
    shape.m_geometry = std::move(geometry);
    auto transaction = Transaction(document);
    auto id = transaction.append(parent, make_header("Shape"), shape);
    transaction.commit();
    return id;
  }

  void fade(Document& document, const NodeId& id) {
    for(auto purpose : {TransactionPurpose::ANY, TransactionPurpose::AMEND}) {
      auto transaction = Transaction(document, purpose);
      auto header = document.get(id).m_header;
      header.m_opacity /= 2;
      transaction.replace_header(header);
      if(purpose == TransactionPurpose::ANY) {
        transaction.commit();
      } else {
        transaction.amend();
      }
    }
  }

  std::vector<NodeChange> undo_modifications(Document& document) {
    auto published = std::vector<ChangeSet>();
    auto subscription = document.subscribe([&] (const ChangeSet& changes) {
      published.push_back(changes);
    });
    REQUIRE(document.undo());
    REQUIRE(published.size() == 1);
    return published.front().m_modified;
  }

  using Names = std::vector<std::string>;

  struct StateFixture {
    Document m_document;
    TestDocument m_ids;
    QWidget m_owner;
    ActionRegistry m_actions;
    Editor m_editor;
    ComponentActions m_component_actions;
    PropertyInspector* m_inspector;
    std::unique_ptr<FocusWindow> m_window;

    StateFixture()
        : m_ids(build_test_document(m_document)),
          m_actions(m_owner),
          m_editor(m_document),
          m_component_actions((add_xd_menus(m_actions), m_actions)),
          m_inspector(new PropertyInspector()) {
      m_component_actions.set_editor(&m_editor);
      auto editors = make_standard_property_editors(estimate_text_bounds);
      add_component_property_editors(editors);
      m_inspector->set_actions(&m_actions);
      m_inspector->set_property_editors(std::move(editors));
      m_inspector->set_editor(&m_editor);
      m_window = std::make_unique<FocusWindow>(m_inspector);
      m_window->m_frame.resize(900, 900);
      m_inspector->set_release_handler([this] {
        m_window->release();
      });
      m_component_actions.edit_main_component(m_ids.m_component);
      QApplication::processEvents();
    }

    ~StateFixture() {
      m_inspector->set_editor(nullptr);
    }

    std::vector<QWidget*> get_rows() const {
      auto rows = std::vector<QWidget*>();
      auto section = m_inspector->find_section("component");
      for(auto row : section->findChildren<QWidget*>("state_row")) {
        if(row->isVisible()) {
          rows.push_back(row);
        }
      }
      return rows;
    }

    Names get_names() const {
      auto names = Names();
      for(auto row : get_rows()) {
        names.push_back(
          row->findChild<QLabel*>("state_label")->text().toStdString());
      }
      return names;
    }

    int get_state() const {
      auto rows = get_rows();
      return static_cast<int>(std::ranges::find_if(rows, [] (auto row) {
        return row->property("selected").toBool();
      }) - rows.begin());
    }

    bool is_overridden(int index) const {
      auto icon = get_rows()[index]->findChild<QLabel*>("state_icon")->
        pixmap().toImage();
      auto center = QPoint(icon.width() / 2, icon.height() / 2);
      auto edge = QPoint(center.x(), center.y() - 3 * icon.height() / 14);
      return icon.pixelColor(center).alpha() == 255 &&
        icon.pixelColor(edge).alpha() == 0;
    }

    QLineEdit* find_editor() const {
      return m_inspector->findChild<QLineEdit*>("state_name");
    }

    void add_state() {
      for(auto row : get_rows()) {
        if(auto button = row->findChild<QToolButton*>("state_action")) {
          button->menu()->actions().front()->trigger();
          break;
        }
      }
      QApplication::processEvents();
      QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }

    void send(
        QEvent::Type type, int index, QPointF position = QPointF(100, 16)) {
      auto row = get_rows()[index];
      auto buttons = Qt::MouseButtons(Qt::LeftButton);
      if(type == QEvent::MouseButtonRelease) {
        buttons = Qt::NoButton;
      }
      auto event = QMouseEvent(type, position, row->mapToGlobal(position),
        Qt::LeftButton, buttons, Qt::NoModifier);
      QApplication::sendEvent(row, &event);
      QApplication::processEvents();
      QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }

    void click(int index) {
      send(QEvent::MouseButtonPress, index);
      send(QEvent::MouseButtonRelease, index);
    }

    void double_click(int index) {
      click(index);
      send(QEvent::MouseButtonDblClick, index);
      send(QEvent::MouseButtonRelease, index);
    }

    void drag(int index, int offset) {
      send(QEvent::MouseButtonPress, index);
      send(QEvent::MouseMove, index, QPointF(100, 16 + offset / 2));
      send(QEvent::MouseMove, index, QPointF(100, 16 + offset));
    }

    void drop(int index, int offset) {
      drag(index, offset);
      send(QEvent::MouseButtonRelease, index, QPointF(100, 16 + offset));
    }

    QMenu* open_menu(int index) {
      auto row = get_rows()[index];
      auto position = QPoint(100, 16);
      auto event = QContextMenuEvent(QContextMenuEvent::Mouse, position,
        row->mapToGlobal(position));
      QApplication::sendEvent(row, &event);
      QApplication::processEvents();
      return qobject_cast<QMenu*>(QApplication::activePopupWidget());
    }
  };

  void preview_rotation(PropertyInspector& inspector, const QString& text) {
    auto& rotation = get_line(inspector, "transform.rotation");
    rotation.setText(text);
    Q_EMIT rotation.textEdited(text);
  }
}

TEST_SUITE("PropertyInspector") {
  TEST_CASE("current") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto inspector = PropertyInspector();
    inspector.set_document(&document);
    REQUIRE(inspector.get_properties().empty());
    REQUIRE(inspector.get_sections() == Sections({"align", "boolean",
      "component", "transform", "layout", "appearance"}));
    REQUIRE(!inspector.find_section("transform")->isEnabled());
    inspector.set_current(ids.m_background);
    REQUIRE(inspector.get_current() == ids.m_background);
    REQUIRE(inspector.find_section("transform")->isEnabled());
    REQUIRE(get_display(inspector, "transform.width").text() == "100");
    inspector.set_current(NodeId());
    REQUIRE(inspector.get_properties().empty());
    REQUIRE(get_display(inspector, "transform.width").text() == "0");
  }

  TEST_CASE("section_order") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto line = add_shape(
      document, ids.m_artboard, LineShape(Point(0, 0), Point(10, 10)));
    auto inspector = PropertyInspector();
    inspector.set_document(&document);
    inspector.set_current(ids.m_background);
    REQUIRE(inspector.get_sections() == Sections({"align", "boolean",
      "component", "transform", "layout", "appearance", "geometry", "fill",
      "stroke", "effects", "export"}));
    inspector.set_current(ids.m_ellipse);
    REQUIRE(inspector.get_sections() == Sections({"align", "boolean",
      "component", "transform", "layout", "appearance", "fill", "stroke",
      "effects", "export"}));
    inspector.set_current(line);
    REQUIRE(inspector.get_sections() == Sections({"align", "boolean",
      "component", "transform", "layout", "appearance", "stroke", "effects",
      "export"}));
    inspector.set_current(ids.m_label);
    REQUIRE(inspector.get_sections() == Sections({"align", "boolean",
      "component", "transform", "layout", "text", "appearance", "fill",
      "stroke", "effects", "export"}));
    inspector.set_current(ids.m_card);
    REQUIRE(inspector.get_sections() == Sections({"align", "boolean",
      "component", "transform", "layout", "appearance", "fill", "stroke",
      "export"}));
    inspector.set_current(ids.m_instance);
    REQUIRE(inspector.get_sections() == Sections({"align", "boolean",
      "component", "transform", "layout", "appearance", "fill", "stroke",
      "export"}));
    inspector.set_current(ids.m_artboard);
    REQUIRE(inspector.get_sections() == Sections({"align", "boolean",
      "component", "transform", "layout", "scrolling", "appearance", "fill",
      "grid"}));
    inspector.set_workspace(Workspace::PROTOTYPE);
    REQUIRE(inspector.get_sections() == Sections({"interaction"}));
    inspector.set_workspace(Workspace::SHARE);
    REQUIRE(inspector.get_sections() == Sections({"link_settings"}));
  }

  TEST_CASE("restored_sections") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto inspector = PropertyInspector();
    inspector.set_document(&document);
    inspector.set_current(ids.m_background);
    auto geometry = inspector.find_section("geometry");
    REQUIRE(geometry);
    inspector.set_current(ids.m_ellipse);
    REQUIRE(!inspector.find_section("geometry"));
    {
      auto transaction = Transaction(document);
      auto shape = *document.get(ids.m_background).get_shape();
      auto rectangle = std::get<RectangleShape>(shape.m_geometry);
      rectangle.m_bounds.m_width = 150;
      shape.m_geometry = rectangle;
      transaction.replace_payload(ids.m_background, shape);
      transaction.commit();
    }
    inspector.set_current(ids.m_background);
    REQUIRE(inspector.find_section("geometry") == geometry);
    REQUIRE(get_display(inspector, "transform.width").text() == "150");
    inspector.set_current(ids.m_ellipse);
    inspector.set_current(ids.m_background);
    REQUIRE(get_text(inspector, "transform.width") == "150");
  }

  TEST_CASE("section_metrics") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto inspector = PropertyInspector();
    inspector.set_document(&document);
    inspector.set_current(ids.m_artboard);
    auto find = [&] (const char* path) {
      auto section = inspector.find_section(path);
      REQUIRE(section);
      return section;
    };
    REQUIRE(find("align")->sizeHint().height() == 50);
    REQUIRE(find("component")->sizeHint().height() == 40);
    REQUIRE(find("boolean")->layout()->contentsMargins() ==
      QMargins(13, 11, 10, 12));
    REQUIRE(find("transform")->layout()->contentsMargins() ==
      QMargins(13, 11, 16, 17));
    REQUIRE(find("layout")->layout()->contentsMargins() ==
      QMargins(16, 14, 16, 15));
    REQUIRE(find("scrolling")->layout()->contentsMargins() ==
      QMargins(16, 11, 16, 30));
    REQUIRE(find("appearance")->layout()->contentsMargins() ==
      QMargins(16, 14, 16, 21));
    REQUIRE(find("grid")->layout()->contentsMargins() ==
      QMargins(16, 14, 16, 30));
    auto rules = 0;
    for(auto rule : inspector.findChildren<QFrame*>("section_rule")) {
      if(rule->minimumHeight() == rule->maximumHeight()) {
        REQUIRE(rule->maximumHeight() == 2);
        ++rules;
      }
    }
    REQUIRE(rules > 0);
    auto icons = 0;
    for(auto label : find("transform")->findChildren<QLabel*>()) {
      if(label->toolTip() == "TRANSFORM" || label->toolTip() == "Transform") {
        REQUIRE(label->size() == QSize(17, 17));
        auto image = label->pixmap().toImage();
        auto ink = QColor(Qt::transparent);
        for(auto y = 0; y != image.height(); ++y) {
          for(auto x = 0; x != image.width(); ++x) {
            if(image.pixelColor(x, y).alpha() > ink.alpha()) {
              ink = image.pixelColor(x, y);
            }
          }
        }
        REQUIRE(is_near(ink, QColor(0x8E, 0x8E, 0x8E)));
        REQUIRE(static_cast<QHBoxLayout*>(
          label->parentWidget()->layout())->spacing() == 5);
        ++icons;
      }
    }
    REQUIRE(icons == 1);
  }

  TEST_CASE("header_buttons") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto inspector = PropertyInspector();
    inspector.set_document(&document);
    inspector.set_current(ids.m_background);
    inspector.resize(PropertyInspector::WIDTH - 2, 1200);
    inspector.show();
    QCoreApplication::processEvents();
    auto check = [&] (const char* path, const QString& name, QSize size,
        int icon) {
      auto section = inspector.find_section(path);
      REQUIRE(section);
      auto button = static_cast<QToolButton*>(nullptr);
      for(auto candidate : section->findChildren<QToolButton*>()) {
        if(candidate->accessibleName() == name) {
          button = candidate;
        }
      }
      REQUIRE(button);
      REQUIRE(button->size() == size);
      REQUIRE(button->iconSize() == QSize(icon, icon));
      auto heading = section->findChild<QLabel*>("section_heading");
      REQUIRE(heading);
      auto center = [&] (QWidget& widget) {
        return widget.mapTo(section, widget.rect().center()).y();
      };
      REQUIRE(center(*button) == center(*heading));
      REQUIRE(button->mapTo(section, QPoint(button->width(), 0)).x() ==
        section->width() - 16);
    };
    check("component", "Make Component", QSize(11, 19), 15);
    check("transform", "3D Transforms", QSize(21, 19), 22);
  }

  TEST_CASE("corner_radius_field") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(ids.m_background);
    inspector.resize(PropertyInspector::WIDTH - 2, 1200);
    inspector.show();
    QCoreApplication::processEvents();
    auto& line = get_line(inspector, "geometry.radii.all");
    REQUIRE(line.width() == 32);
    auto section = inspector.find_section("geometry");
    auto segments = 0;
    for(auto button : section->findChildren<QToolButton*>()) {
      if(button->toolTip() == "Different radius for each corner") {
        segments = button->mapTo(section, QPoint(button->width(), 0)).x();
      }
    }
    REQUIRE(line.mapTo(section, QPoint(0, 0)).x() - segments == 16);
  }

  TEST_CASE("field_labels") {
    auto theme = ThemeScope();
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    inspector.resize(PropertyInspector::WIDTH - 2, 1200);
    inspector.show();
    editor.get_selection().select(ids.m_background);
    QCoreApplication::processEvents();
    auto labels = 0;
    for(auto label : inspector.findChildren<QLabel*>("field_label")) {
      REQUIRE(label->font().pixelSize() == 10);
      if(label->text() == "Opacity" || label->text() == "Blend Mode") {
        REQUIRE(label->height() == 15);
        ++labels;
      }
    }
    REQUIRE(labels == 2);
  }

  TEST_CASE("switch_labels") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    auto disabled = 0;
    for(auto id : {ids.m_background, ids.m_instance}) {
      editor.get_selection().select(id);
      auto section = inspector.find_section("layout");
      REQUIRE(section);
      for(auto label : section->findChildren<QLabel*>("row_label")) {
        auto toggle = static_cast<QAbstractButton*>(nullptr);
        for(auto button :
            label->parentWidget()->findChildren<QAbstractButton*>()) {
          toggle = button;
        }
        if(toggle) {
          REQUIRE(label->isEnabled() == toggle->isEnabled());
          disabled += !toggle->isEnabled();
        }
      }
    }
    REQUIRE(disabled != 0);
  }

  TEST_CASE("boolean_buttons") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto inspector = PropertyInspector();
    inspector.set_document(&document);
    inspector.set_current(ids.m_background);
    inspector.resize(PropertyInspector::WIDTH - 2, 1200);
    inspector.show();
    QCoreApplication::processEvents();
    auto section = inspector.find_section("boolean");
    REQUIRE(section);
    auto right = section->width() - 10;
    auto names = std::vector<QString>(
      {"Exclude Overlap", "Intersect", "Subtract", "Add"});
    for(auto& name : names) {
      auto button = static_cast<QToolButton*>(nullptr);
      for(auto candidate : section->findChildren<QToolButton*>()) {
        if(candidate->accessibleName() == name) {
          button = candidate;
        }
      }
      REQUIRE(button);
      REQUIRE(button->width() == 33);
      REQUIRE(button->iconSize() == QSize(23, 23));
      REQUIRE(button->mapTo(section, QPoint(button->width(), 0)).x() ==
        right);
      right -= 33;
    }
  }

  TEST_CASE("content_blocks") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto set_responsive = [&] (bool is_enabled) {
      auto transaction = Transaction(document);
      auto header = document.get(ids.m_card).m_header;
      header.m_constraints.m_is_enabled = is_enabled;
      transaction.replace_header(header);
      transaction.commit();
    };
    set_responsive(true);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    inspector.resize(PropertyInspector::WIDTH - 2, 1200);
    inspector.show();
    editor.get_selection().select(ids.m_card);
    QCoreApplication::processEvents();
    auto section = inspector.find_section("layout");
    REQUIRE(section);
    auto stack = section->findChild<QWidget*>("stack_block");
    auto padding = section->findChild<QWidget*>("padding_block");
    REQUIRE(stack);
    REQUIRE(padding);
    REQUIRE(stack->y() < padding->y());
    for(auto [block, text] :
        {std::pair(stack, "Stack"), std::pair(padding, "Padding")}) {
      REQUIRE(block->findChild<QLabel*>("field_label")->text() == text);
      auto check = block->findChild<QCheckBox*>();
      REQUIRE(check);
      REQUIRE(check->width() == 16);
      auto left = check->mapTo(block, QPoint(check->width(), 0)).x() + 16;
      auto segments = 0;
      for(auto button : block->findChildren<QToolButton*>("segment")) {
        REQUIRE(button->size() == QSize(32, 32));
        REQUIRE(button->property("edge").toString() ==
          (segments == 0 ? "left" : "right"));
        REQUIRE(button->mapTo(block, QPoint(0, 0)).x() ==
          left + 32 * segments);
        ++segments;
      }
      REQUIRE(segments == 2);
    }
    set_responsive(false);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    section = inspector.find_section("layout");
    REQUIRE(!section->findChild<QWidget*>("stack_block"));
    REQUIRE(!section->findChild<QWidget*>("padding_block"));
  }

  TEST_CASE("content_fields") {
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      auto header = document.get(ids.m_card).m_header;
      header.m_constraints.m_is_enabled = true;
      transaction.replace_header(header);
      auto group = *document.get(ids.m_card).get_group();
      group.m_stack = Stack();
      group.m_stack->m_orientation = Orientation::VERTICAL;
      group.m_stack->m_has_background = true;
      group.m_stack->m_padding = Margins(8, 8, 8, 8);
      transaction.replace_payload(ids.m_card, group);
      transaction.commit();
    }
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    inspector.resize(PropertyInspector::WIDTH - 2, 1200);
    inspector.show();
    editor.get_selection().select(ids.m_card);
    QCoreApplication::processEvents();
    auto require_in_row = [&] (const char* path, const char* name) {
      auto field = inspector.find_display(path);
      auto block =
        inspector.find_section("layout")->findChild<QWidget*>(name);
      REQUIRE(field);
      REQUIRE(block);
      REQUIRE(block->isAncestorOf(field));
      REQUIRE(field->width() == 48);
      auto button = block->findChildren<QToolButton*>("segment").back();
      auto center = [&] (const QWidget& widget) {
        return widget.mapTo(block, widget.rect().center());
      };
      REQUIRE(std::abs(center(*field).y() - center(*button).y()) <= 8);
      REQUIRE(center(*field).x() > center(*button).x());
    };
    require_in_row("layout.stack.spacing", "stack_block");
    require_in_row("layout.padding.all", "padding_block");
    REQUIRE(!inspector.find_display("layout.padding.top"));
    auto get_icon_image = [&] {
      auto block =
        inspector.find_section("layout")->findChild<QWidget*>("stack_block");
      for(auto label : block->findChildren<QLabel*>()) {
        if(!label->pixmap().isNull()) {
          return label->pixmap().toImage();
        }
      }
      return QImage();
    };
    auto vertical = get_icon_image();
    REQUIRE(!vertical.isNull());
    {
      auto transaction = Transaction(document);
      auto group = *document.get(ids.m_card).get_group();
      group.m_stack->m_orientation = Orientation::HORIZONTAL;
      group.m_stack->m_padding = Margins(8, 4, 8, 4);
      transaction.replace_payload(ids.m_card, group);
      transaction.commit();
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    REQUIRE(get_icon_image() != vertical);
    REQUIRE(!inspector.find_display("layout.padding.all"));
    REQUIRE(inspector.find_display("layout.padding.top"));
  }

  TEST_CASE("choice_chevron") {
    auto theme = ThemeScope();
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(ids.m_background);
    inspector.resize(PropertyInspector::WIDTH - 2, 1200);
    inspector.show();
    QCoreApplication::processEvents();
    auto box = qobject_cast<QComboBox*>(
      inspector.find_field("appearance.blend_mode"));
    REQUIRE(box);
    auto image = QImage(box->size(), QImage::Format_ARGB32);
    image.fill(QColor(0xF5, 0xF5, 0xF5));
    box->render(&image);
    auto left = image.width();
    auto right = -1;
    for(auto y = 0; y != image.height(); ++y) {
      for(auto x = image.width() - 40; x != image.width(); ++x) {
        if(qGray(image.pixel(x, y)) < 0xB0) {
          left = std::min(left, x);
          right = std::max(right, x);
        }
      }
    }
    REQUIRE(left >= image.width() - 21);
    REQUIRE(right <= image.width() - 12);
    REQUIRE(right - left <= 8);
  }

  TEST_CASE("boolean_rows") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto get_offset = [&] (Language language) {
      set_language(language);
      auto inspector = PropertyInspector();
      inspector.set_document(&document);
      inspector.set_current(ids.m_background);
      inspector.resize(PropertyInspector::WIDTH - 2, 1200);
      inspector.show();
      QCoreApplication::processEvents();
      set_language(Language::ENGLISH);
      auto buttons =
        inspector.find_section("boolean")->findChildren<QToolButton*>();
      REQUIRE(buttons.size() == 5);
      auto top = [&] (int index) {
        return buttons[index]->mapTo(&inspector, QPoint(0, 0)).y();
      };
      REQUIRE(top(4) == top(1));
      return buttons[1]->mapTo(&inspector, QPoint(0, 0)) -
        buttons[0]->mapTo(&inspector, QPoint(0, 0));
    };
    REQUIRE(get_offset(Language::ENGLISH).x() > 100);
    REQUIRE(std::abs(get_offset(Language::ENGLISH).y()) < 10);
    REQUIRE(get_offset(Language::SPANISH) == QPoint(0, 33));
    REQUIRE(get_offset(Language::JAPANESE) == QPoint(0, 33));
  }

  TEST_CASE("repeat_grid_button") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto inspector = PropertyInspector();
    inspector.set_document(&document);
    inspector.set_current(ids.m_background);
    auto button = static_cast<QToolButton*>(nullptr);
    for(auto candidate :
        inspector.find_section("boolean")->findChildren<QToolButton*>()) {
      if(candidate->text() == "Repeat Grid") {
        button = candidate;
      }
    }
    REQUIRE(button);
    REQUIRE(button->height() == 26);
    REQUIRE(button->iconSize() == QSize(24, 22));
    auto image = button->icon().pixmap(QSize(24, 22), 1.0).toImage();
    REQUIRE(image.pixelColor(22, 10).alpha() == 0);
    REQUIRE(image.pixelColor(10, 1).alpha() == 0);
  }

  TEST_CASE("layout_modes") {
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      auto header = document.get(ids.m_background).m_header;
      header.m_constraints.m_is_enabled = true;
      transaction.replace_header(header);
      transaction.commit();
    }
    auto inspector = PropertyInspector();
    inspector.set_document(&document);
    inspector.set_current(ids.m_background);
    auto buttons = std::vector<QToolButton*>();
    for(auto button :
        inspector.find_section("layout")->findChildren<QToolButton*>()) {
      if(button->text() == "Auto" || button->text() == "Manual") {
        buttons.push_back(button);
      }
    }
    REQUIRE(buttons.size() == 2);
    REQUIRE(buttons[0]->objectName() == "mode_left");
    REQUIRE(buttons[1]->objectName() == "mode_right");
    for(auto button : buttons) {
      REQUIRE(button->height() == 26);
      REQUIRE(button->sizePolicy().horizontalPolicy() == QSizePolicy::Ignored);
    }
    REQUIRE(buttons[0]->parentWidget() == buttons[1]->parentWidget());
    REQUIRE(buttons[0]->parentWidget()->layout()->contentsMargins().top() ==
      3);
  }

  TEST_CASE("transform_field_widths") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto inspector = PropertyInspector();
    inspector.set_document(&document);
    inspector.set_current(ids.m_ellipse);
    for(auto path : {"transform.width", "transform.height", "transform.x",
        "transform.y"}) {
      REQUIRE(inspector.find_display(path)->width() == 48);
    }
    REQUIRE(inspector.find_display("transform.rotation")->width() == 36);
    inspector.set_current(ids.m_artboard);
    auto portrait = static_cast<QToolButton*>(nullptr);
    for(auto button :
        inspector.find_section("transform")->findChildren<QToolButton*>()) {
      if(button->accessibleName() == "Portrait" ||
          button->toolTip().startsWith("Portrait")) {
        portrait = button;
      }
    }
    REQUIRE(portrait);
    REQUIRE(portrait->size() == QSize(30, 24));
  }

  TEST_CASE("blur_type_choice") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto inspector = PropertyInspector();
    inspector.set_document(&document);
    inspector.set_current(ids.m_ellipse);
    auto type = inspector.find_section("effects")->findChild<QComboBox*>(
      "plain_choice");
    REQUIRE(type);
    REQUIRE(type->sizePolicy().horizontalStretch() == 0);
  }

  TEST_CASE("empty_headings") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto inspector = PropertyInspector();
    auto headings = [&] {
      auto result = std::vector<bool>();
      for(auto label : inspector.findChildren<QLabel*>("section_heading")) {
        if(label->isVisibleTo(&inspector)) {
          result.push_back(label->property("empty").toBool());
        }
      }
      return result;
    };
    inspector.set_document(&document);
    auto empty = headings();
    REQUIRE(!empty.empty());
    REQUIRE(std::all_of(empty.begin(), empty.end(), [] (auto is_empty) {
      return is_empty;
    }));
    inspector.set_current(ids.m_ellipse);
    auto filled = headings();
    REQUIRE(std::none_of(filled.begin(), filled.end(), [] (auto is_empty) {
      return is_empty;
    }));
  }

  TEST_CASE("translated_layout") {
    auto theme = ThemeScope();
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      auto shape = *document.get(ids.m_background).get_shape();
      shape.m_style.m_stroke = Stroke(make_color(0, 102, 255), 1);
      transaction.replace_payload(ids.m_background, shape);
      auto header = document.get(ids.m_background).m_header;
      header.m_constraints.m_is_enabled = true;
      transaction.replace_header(header);
      transaction.commit();
    }
    auto editor = Editor(document);
    auto failures = std::vector<std::string>();
    for(auto language : LANGUAGES) {
      set_language(language);
      auto inspector = PropertyInspector();
      make_editable(inspector, editor);
      inspector.resize(PropertyInspector::WIDTH - 2, 1200);
      inspector.show();
      for(auto id : {ids.m_background, ids.m_label, ids.m_instance}) {
        editor.get_selection().select(id);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents();
        for(auto& overflow : find_overflows(inspector)) {
          failures.push_back(std::string(get_code(language)) + ": " +
            overflow);
        }
        for(auto button : inspector.findChildren<QToolButton*>()) {
          if(button->isVisibleTo(&inspector) && !button->text().isEmpty() &&
              button->sizeHint().width() > button->width() &&
              (button->property("repeat_grid").toBool() ||
                button->toolTip() != button->text())) {
            failures.push_back(std::string(get_code(language)) + ": " +
              button->text().toStdString() + " elided");
          }
        }
      }
    }
    set_language(Language::ENGLISH);
    for(auto& failure : failures) {
      MESSAGE(failure);
    }
    REQUIRE(failures.empty());
  }

  TEST_CASE("width") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto inspector = PropertyInspector();
    inspector.set_document(&document);
    inspector.set_current(ids.m_background);
    auto width = PropertyInspector::WIDTH - 1;
    REQUIRE(inspector.find_section("align")->minimumSizeHint().width() <=
      width);
    auto margins =
      inspector.find_section("stroke")->layout()->contentsMargins();
    for(auto path : {"stroke.alignment", "stroke.join"}) {
      auto row = inspector.find_display(path)->parentWidget();
      REQUIRE(row->minimumSizeHint().width() + margins.left() +
        margins.right() <= width);
    }
  }

  TEST_CASE("scroll_bar") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto inspector = PropertyInspector();
    inspector.set_document(&document);
    inspector.set_current(ids.m_background);
    inspector.resize(600, 200);
    inspector.show();
    QCoreApplication::processEvents();
    auto scroll = inspector.findChild<QScrollArea*>("inspector_scroll");
    REQUIRE(scroll);
    REQUIRE(scroll->verticalScrollBar()->maximum() > 0);
    REQUIRE(scroll->widget()->width() == scroll->width());
  }

  TEST_CASE("wheel") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(ids.m_background);
    auto scroll = [] (QWidget& widget) {
      auto event = QWheelEvent(QPointF(5, 5), QPointF(5, 5), QPoint(),
        QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase,
        false);
      QCoreApplication::sendEvent(&widget, &event);
      return event.isAccepted();
    };
    auto slider = inspector.findChild<QSlider*>("opacity_slider");
    REQUIRE(slider);
    REQUIRE(slider->value() == 100);
    REQUIRE(!scroll(*slider));
    REQUIRE(slider->value() == 100);
    REQUIRE(get_line(inspector, "appearance.opacity").text() == "100%");
    auto box =
      qobject_cast<QComboBox*>(inspector.find_field("appearance.blend_mode"));
    REQUIRE(box);
    auto index = box->currentIndex();
    REQUIRE(!scroll(*box));
    REQUIRE(box->currentIndex() == index);
    REQUIRE(!editor.get_history().can_undo());
  }

  TEST_CASE("updates") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto inspector = PropertyInspector();
    inspector.set_document(&document);
    inspector.set_current(ids.m_reference);
    REQUIRE(get_text(inspector, "fill.color") == "#0000FF");
    {
      auto transaction = Transaction(document);
      auto shape = *document.get(ids.m_master_shape).get_shape();
      shape.m_style.m_fill = SolidFill(make_color(0, 255, 0));
      transaction.replace_payload(ids.m_master_shape, shape);
      transaction.commit();
    }
    REQUIRE(get_text(inspector, "fill.color") == "#00FF00");
    {
      auto transaction = Transaction(document);
      auto header = document.get(ids.m_master_shape).m_header;
      header.m_opacity = 0.25;
      transaction.replace_header(header);
      transaction.commit();
    }
    REQUIRE(get_display(inspector, "appearance.opacity").text() == "25%");
    {
      auto transaction = Transaction(document);
      transaction.remove(ids.m_instance);
      transaction.commit();
    }
    REQUIRE(inspector.get_current().is_nil());
    REQUIRE(inspector.get_properties().empty());
  }

  TEST_CASE("deferred_updates") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto inspector = PropertyInspector();
    inspector.set_document(&document);
    inspector.set_current(ids.m_reference);
    REQUIRE(get_text(inspector, "fill.color") == "#0000FF");
    inspector.set_refresh_deferred(true);
    {
      auto transaction = Transaction(document);
      auto shape = *document.get(ids.m_master_shape).get_shape();
      shape.m_style.m_fill = SolidFill(make_color(0, 255, 0));
      transaction.replace_payload(ids.m_master_shape, shape);
      transaction.commit();
    }
    REQUIRE(get_text(inspector, "fill.color") == "#0000FF");
    inspector.set_refresh_deferred(false);
    REQUIRE(get_text(inspector, "fill.color") == "#00FF00");
  }

  TEST_CASE("previews_after_amendment") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(ids.m_background);
    fade(document, ids.m_background);
    preview_rotation(inspector, "45");
    REQUIRE(document.get(ids.m_background).m_header.m_rotation == 45);
    REQUIRE(undo_modifications(document) ==
      std::vector{NodeChange(ids.m_background, ChangeMask::OPACITY)});
  }

  TEST_CASE("discarded_previews_after_amendment") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(ids.m_background);
    preview_rotation(inspector, "30");
    REQUIRE(document.get(ids.m_background).m_header.m_rotation == 30);
    fade(document, ids.m_background);
    inspector.set_editor(nullptr);
    REQUIRE(document.get(ids.m_background).m_header.m_rotation == 0);
    REQUIRE(undo_modifications(document) ==
      std::vector{NodeChange(ids.m_background, ChangeMask::OPACITY)});
  }

  TEST_CASE("ancestor_updates") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto inspector = PropertyInspector();
    inspector.set_document(&document);
    inspector.set_current(ids.m_background);
    auto x = get_text(inspector, "transform.x").toDouble();
    {
      auto transaction = Transaction(document);
      auto header = document.get(ids.m_card).m_header;
      header.m_transform = make_translation(30, 0) * header.m_transform;
      transaction.replace_header(header);
      transaction.commit();
    }
    REQUIRE(get_text(inspector, "transform.x").toDouble() == x + 30);
    REQUIRE(get_display(inspector, "transform.x").text() ==
      QString::number(x + 30));
  }

  TEST_CASE("blend_mode_options") {
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      auto header = document.get(ids.m_card).m_header;
      header.m_is_isolated = true;
      transaction.replace_header(header);
      auto group = *document.get(ids.m_card).get_group();
      group.m_scroll_group = ScrollGroup();
      transaction.replace_payload(ids.m_card, group);
      transaction.commit();
    }
    auto inspector = PropertyInspector();
    inspector.set_document(&document);
    auto get_box = [&] {
      auto box = qobject_cast<QComboBox*>(
        inspector.find_display("appearance.blend_mode"));
      REQUIRE(box);
      return box;
    };
    inspector.set_nodes(std::vector{ids.m_ellipse, ids.m_card});
    inspector.set_nodes(std::vector{ids.m_label});
    inspector.set_nodes(std::vector{ids.m_card});
    REQUIRE(get_box()->currentText() == "Normal");
    REQUIRE(get_box()->findText("Pass Through") != -1);
  }

  TEST_CASE("read_only_fields") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    inspector.set_document(&document);
    inspector.set_current(ids.m_background);
    REQUIRE(!inspector.find_field("appearance.opacity"));
    REQUIRE(get_display(inspector, "appearance.opacity").isReadOnly());
    make_editable(inspector, editor);
    editor.get_selection().select(ids.m_background);
    REQUIRE(inspector.find_field("appearance.opacity"));
    REQUIRE(inspector.find_field("export.marked"));
    auto text = make_text(u"Point");
    text.m_frame = PositionedFrame();
    auto transaction = Transaction(document);
    auto point = transaction.append(ids.m_artboard, make_header("Point"), text);
    transaction.commit();
    editor.get_selection().select(point);
    REQUIRE(!inspector.find_field("transform.width"));
    REQUIRE(get_display(inspector, "transform.width").isReadOnly());
    REQUIRE(inspector.find_field("transform.x"));
  }

  TEST_CASE("display_conventions") {
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      auto shape = *document.get(ids.m_background).get_shape();
      shape.m_style.m_effects.push_back(
        DropShadow(Point(0, 4), 8, make_color(0, 0, 0, 0.16)));
      transaction.replace_payload(ids.m_background, shape);
      auto header = document.get(ids.m_background).m_header;
      header.m_transform = make_rotation(0.5);
      transaction.replace_header(header);
      transaction.commit();
    }
    auto inspector = PropertyInspector();
    inspector.set_document(&document);
    inspector.set_current(ids.m_background);
    REQUIRE(get_text(inspector, "effects.drop_shadow.blur") == "8");
    REQUIRE(get_display(inspector, "effects.drop_shadow.blur").text() ==
      "16");
    REQUIRE(get_display(inspector, "effects.drop_shadow.y").text() == "4");
    REQUIRE(get_display(inspector, "transform.rotation").text() ==
      QString("28.65") + QChar(0x00B0));
  }

  TEST_CASE("number_edits") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    auto& history = editor.get_history();
    editor.get_selection().select(ids.m_background);
    REQUIRE(inspector.get_current() == ids.m_background);
    REQUIRE(get_line(inspector, "appearance.opacity").text() == "100%");
    enter(inspector, "appearance.opacity", "50%");
    REQUIRE(document.get(ids.m_background).m_header.m_opacity == 0.5);
    enter(inspector, "appearance.opacity", "25");
    REQUIRE(document.get(ids.m_background).m_header.m_opacity == 0.25);
    REQUIRE(get_line(inspector, "appearance.opacity").text() == "25%");
    REQUIRE(history.get_undo_count() == 1);
    REQUIRE(history.get_undo_label() == "Opacity");
    enter(inspector, "appearance.opacity", "-30");
    REQUIRE(document.get(ids.m_background).m_header.m_opacity == 0);
    REQUIRE(history.get_undo_count() == 1);
    REQUIRE(get_text(inspector, "transform.x") == "10");
    enter(inspector, "transform.x", "30");
    REQUIRE(get_text(inspector, "transform.x") == "30");
    REQUIRE(get_world_transform(document, ids.m_background).m_tx == 130);
    REQUIRE(document.get(ids.m_background).m_header.m_transform.m_tx == 20);
    enter(inspector, "transform.x", "35");
    REQUIRE(get_text(inspector, "transform.x") == "35");
    REQUIRE(history.get_undo_count() == 2);
    REQUIRE(history.get_undo_label() == "Move Object");
    enter(inspector, "transform.width", "-5");
    REQUIRE(get_text(inspector, "transform.width") == "0.5");
    REQUIRE(get_line(inspector, "transform.width").text() == "0.5");
    REQUIRE(history.get_undo_count() == 3);
    REQUIRE(editor.undo());
    REQUIRE(get_line(inspector, "transform.width").text() == "100");
    enter(inspector, "transform.width", "wide");
    REQUIRE(get_line(inspector, "transform.width").text() == "100");
    REQUIRE(history.get_undo_count() == 2);
    enter(inspector, "transform.width", "150");
    REQUIRE(get_text(inspector, "transform.width") == "150");
    REQUIRE(get_text(inspector, "transform.x") == "35");
    REQUIRE(history.get_undo_count() == 3);
    REQUIRE(history.get_undo_label() == "Resize");
    enter(inspector, "transform.rotation", "90");
    REQUIRE(get_text(inspector, "transform.rotation") == "90");
    REQUIRE(history.get_undo_count() == 4);
    REQUIRE(editor.undo());
    REQUIRE(get_text(inspector, "transform.rotation") == "0");
    REQUIRE(editor.undo());
    REQUIRE(get_text(inspector, "transform.width") == "100");
    REQUIRE(editor.undo());
    REQUIRE(get_text(inspector, "transform.x") == "10");
    REQUIRE(get_line(inspector, "transform.x").text() == "10");
    REQUIRE(editor.undo());
    REQUIRE(document.get(ids.m_background).m_header.m_opacity == 1);
  }

  TEST_CASE("number_expressions") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(ids.m_background);
    enter(inspector, "transform.width", "100+20*2");
    REQUIRE(get_text(inspector, "transform.width") == "140");
    enter(inspector, "transform.height", " (10 + 5) / 3 ");
    REQUIRE(get_text(inspector, "transform.height") == "5");
    enter(inspector, "transform.x", "12,5");
    REQUIRE(get_text(inspector, "transform.x") == "12.5");
    REQUIRE(get_line(inspector, "transform.x").text() == "12.5");
    enter(inspector, "appearance.opacity", "100%/4");
    REQUIRE(document.get(ids.m_background).m_header.m_opacity == 0.25);
    auto count = editor.get_history().get_undo_count();
    enter(inspector, "transform.width", "10/0");
    REQUIRE(get_line(inspector, "transform.width").text() == "140");
    enter(inspector, "transform.width", "5+");
    REQUIRE(get_line(inspector, "transform.width").text() == "140");
    REQUIRE(editor.get_history().get_undo_count() == count);
  }

  TEST_CASE("number_ranges") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(ids.m_background);
    enter(inspector, "transform.width", "0");
    REQUIRE(get_text(inspector, "transform.width") == "0.5");
    enter(inspector, "transform.height", "2000000");
    REQUIRE(get_text(inspector, "transform.height") == "999999");
    enter(inspector, "geometry.radii.all", "20000");
    REQUIRE(get_line(inspector, "geometry.radii.all").text() == "9999");
    enter(inspector, "appearance.opacity", "55.5");
    REQUIRE(document.get(ids.m_background).m_header.m_opacity ==
      doctest::Approx(0.555));
    REQUIRE(get_line(inspector, "appearance.opacity").text() == "56%");
    auto editors = make_standard_property_editors(estimate_text_bounds);
    auto columns = editors.find("grid.columns");
    REQUIRE(columns);
    REQUIRE(columns->m_maximum == 9999);
    REQUIRE(columns->m_decimals == 0);
  }

  TEST_CASE("arrow_steps") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(ids.m_background);
    auto press = [&] (const char* path, int key, Qt::KeyboardModifiers
        modifiers = Qt::NoModifier) {
      auto event = QKeyEvent(QEvent::KeyPress, key, modifiers);
      QApplication::sendEvent(&get_line(inspector, path), &event);
    };
    press("transform.width", Qt::Key_Up);
    REQUIRE(get_text(inspector, "transform.width") == "101");
    press("transform.width", Qt::Key_Up, Qt::ShiftModifier);
    REQUIRE(get_text(inspector, "transform.width") == "111");
    press("transform.width", Qt::Key_Down);
    REQUIRE(get_text(inspector, "transform.width") == "110");
    get_line(inspector, "transform.width").setText("100/2");
    press("transform.width", Qt::Key_Up);
    REQUIRE(get_text(inspector, "transform.width") == "51");
    get_line(inspector, "transform.width").setText("wide");
    press("transform.width", Qt::Key_Up);
    REQUIRE(get_text(inspector, "transform.width") == "51");
    press("appearance.opacity", Qt::Key_Up);
    REQUIRE(document.get(ids.m_background).m_header.m_opacity == 1);
    press("appearance.opacity", Qt::Key_Down, Qt::ShiftModifier);
    REQUIRE(document.get(ids.m_background).m_header.m_opacity ==
      doctest::Approx(0.9));
    editor.get_selection().select(
      std::vector{ids.m_background, ids.m_ellipse});
    REQUIRE(is_mixed(inspector, "transform.width"));
    auto count = editor.get_history().get_undo_count();
    press("transform.width", Qt::Key_Up);
    REQUIRE(is_mixed(inspector, "transform.width"));
    REQUIRE(editor.get_history().get_undo_count() == count);
  }

  TEST_CASE("corner_count_fractions") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto polygon = add_shape(
      document, ids.m_artboard, PolygonShape(5, Size(40, 40)));
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(polygon);
    auto corners = [&] {
      return std::get<PolygonShape>(
        document.get(polygon).get_shape()->m_geometry).m_corner_count;
    };
    enter(inspector, "geometry.corners", "6.5");
    REQUIRE(corners() == 5);
    REQUIRE(get_line(inspector, "geometry.corners").text() == "5");
    enter(inspector, "geometry.corners", "3*3");
    REQUIRE(corners() == 9);
    enter(inspector, "geometry.corners", "500");
    REQUIRE(corners() == 100);
  }

  TEST_CASE("corner_count_heart") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto polygon = add_shape(
      document, ids.m_artboard, PolygonShape(5, Size(40, 40)));
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(polygon);
    enter(inspector, "geometry.corners", "<4");
    REQUIRE(editor.get_history().get_undo_count() == 0);
    enter(inspector, "geometry.corners", " <3 ");
    REQUIRE(std::holds_alternative<PathShape>(
      document.get(polygon).get_shape()->m_geometry));
    REQUIRE(editor.get_history().get_undo_label() == "Heart Shape");
    REQUIRE(editor.get_selection().get_primary() == polygon);
  }

  TEST_CASE("position_clamp") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(0, 0, 400, 300);
    auto board =
      transaction.append(NodeId(), make_header("Board"), artboard);
    auto box = transaction.append(
      board, make_header("Box"), make_rectangle_shape(14, 80));
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(box);
    enter(inspector, "transform.x", "99999");
    REQUIRE(get_text(inspector, "transform.x") == "24986");
    enter(inspector, "transform.y", "99999");
    REQUIRE(get_text(inspector, "transform.y") == "24920");
    enter(inspector, "transform.x", "-99999");
    REQUIRE(get_text(inspector, "transform.x") == "-25000");
    REQUIRE(*get_world_bounds(document, box) ==
      Rect(-25000, 24920, 14, 80));
  }

  TEST_CASE("rotation_edits") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(ids.m_background);
    enter(inspector, "transform.rotation", "-90");
    REQUIRE(get_text(inspector, "transform.rotation") == "-90");
    REQUIRE(document.get(ids.m_background).m_header.m_rotation == -90);
    REQUIRE(get_rotation(document.get(ids.m_background).m_header.
      m_transform) == doctest::Approx(-90));
    enter(inspector, "transform.rotation", "360500");
    REQUIRE(document.get(ids.m_background).m_header.m_rotation ==
      doctest::Approx(140));
    enter(inspector, "transform.rotation", "360");
    REQUIRE(get_text(inspector, "transform.rotation") == "360");
    REQUIRE(document.get(ids.m_background).m_header.m_rotation == 360);
    enter(inspector, "transform.rotation", "-450");
    REQUIRE(document.get(ids.m_background).m_header.m_rotation ==
      doctest::Approx(-90));
  }

  TEST_CASE("choice_edits") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    auto& history = editor.get_history();
    editor.get_selection().select(ids.m_background);
    auto blend_mode = qobject_cast<QComboBox*>(
      inspector.find_field("appearance.blend_mode"));
    REQUIRE(blend_mode);
    auto multiply = blend_mode->findText("Multiply");
    REQUIRE(multiply > 0);
    blend_mode->setCurrentIndex(multiply);
    Q_EMIT blend_mode->activated(multiply);
    REQUIRE(document.get(ids.m_background).m_header.m_blend_mode ==
      BlendMode::MULTIPLY);
    REQUIRE(history.get_undo_label() == "Set Blend Mode");
    REQUIRE(inspector.find_field("fill.paint"));
    auto fill =qobject_cast<QCheckBox*>(inspector.find_field("fill.enabled"));
    REQUIRE(fill);
    REQUIRE(fill->isChecked());
    auto paint = document.get(ids.m_background).get_shape()->m_style.m_fill;
    fill->click();
    QCoreApplication::processEvents();
    REQUIRE(get_text(inspector, "fill.enabled") == "No");
    REQUIRE(document.get(ids.m_background).get_shape()->m_style.m_fill ==
      disable_fill(paint));
    REQUIRE(history.get_undo_count() == 2);
    fill = qobject_cast<QCheckBox*>(inspector.find_field("fill.enabled"));
    REQUIRE(fill);
    fill->click();
    QCoreApplication::processEvents();
    REQUIRE(get_text(inspector, "fill.enabled") == "Yes");
    REQUIRE(document.get(ids.m_background).get_shape()->m_style.m_fill ==
      paint);
    REQUIRE(history.get_undo_count() == 3);
    auto border =
      qobject_cast<QCheckBox*>(inspector.find_field("stroke.enabled"));
    REQUIRE(border);
    border->click();
    QCoreApplication::processEvents();
    REQUIRE(get_text(inspector, "stroke.enabled") == "Yes");
    REQUIRE(history.get_undo_count() == 4);
  }

  TEST_CASE("frame_ends_editing") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector =
      std::unique_ptr<PropertyInspector>(make_focused_inspector(editor));
    auto ends = 0;
    inspector->set_edit_end_handler([&] {
      ++ends;
      editor.get_text_selection().clear();
    });
    editor.get_selection().select(ids.m_label);
    editor.get_text_selection().set(ids.m_label, 0, 0);
    QCoreApplication::processEvents();
    auto click = [&] (int index) {
      auto frame = inspector->find_field("text.frame");
      REQUIRE(frame);
      auto buttons = frame->findChildren<QToolButton*>();
      REQUIRE(buttons.size() == 3);
      buttons[index]->click();
      QCoreApplication::processEvents();
    };
    click(1);
    REQUIRE(ends == 1);
    REQUIRE(!editor.get_text_selection().is_editing());
    REQUIRE(std::holds_alternative<AutoHeightFrame>(
      document.get(ids.m_label).get_text()->m_frame));
    click(2);
    REQUIRE(ends == 1);
    REQUIRE(std::holds_alternative<AreaFrame>(
      document.get(ids.m_label).get_text()->m_frame));
  }

  TEST_CASE("multiple_selection") {
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      auto header = document.get(ids.m_background).m_header;
      header.m_opacity = 0.5;
      transaction.replace_header(header);
      transaction.commit();
    }
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(
      std::vector<NodeId>({ids.m_background, ids.m_ellipse}));
    REQUIRE(inspector.get_nodes().size() == 2);
    REQUIRE(inspector.get_current() == ids.m_ellipse);
    REQUIRE(is_mixed(inspector, "appearance.opacity"));
    REQUIRE(get_line(inspector, "appearance.opacity").text().isEmpty());
    REQUIRE(get_line(inspector, "appearance.opacity").placeholderText() ==
      QString(QChar(0x2014)));
    REQUIRE(!is_mixed(inspector, "appearance.blend_mode"));
    REQUIRE(is_mixed(inspector, "fill"));
    REQUIRE(!find_property(inspector.get_properties(), "fill.color"));
    REQUIRE(!find_property(inspector.get_properties(), "geometry"));
    REQUIRE(get_text(inspector, "transform.x") == "0");
    REQUIRE(get_text(inspector, "transform.y") == "2");
    REQUIRE(is_mixed(inspector, "transform.width"));
    REQUIRE(is_mixed(inspector, "transform.height"));
    REQUIRE(get_line(inspector, "transform.width").text().isEmpty());
    REQUIRE(!is_mixed(inspector, "transform.x"));
    enter(inspector, "appearance.opacity", "80");
    REQUIRE(document.get(ids.m_background).m_header.m_opacity == 0.8);
    REQUIRE(document.get(ids.m_ellipse).m_header.m_opacity == 0.8);
    REQUIRE(!is_mixed(inspector, "appearance.opacity"));
    REQUIRE(editor.get_history().get_undo_count() == 1);
    enter(inspector, "transform.x", "10");
    REQUIRE(get_text(inspector, "transform.x") == "10");
    REQUIRE(get_world_transform(document, ids.m_ellipse).m_tx == 110);
    REQUIRE(get_world_transform(document, ids.m_background).m_tx == 120);
    REQUIRE(editor.get_history().get_undo_count() == 2);
    enter(inspector, "transform.width", "40");
    REQUIRE(get_text(inspector, "transform.width") == "40");
    REQUIRE(!is_mixed(inspector, "transform.width"));
    REQUIRE(is_mixed(inspector, "transform.height"));
    REQUIRE(get_text(inspector, "transform.x") == "10");
    REQUIRE(editor.get_history().get_undo_label() == "Resize");
    REQUIRE(editor.get_history().get_undo_count() == 3);
  }

  TEST_CASE("orientation") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(std::vector<NodeId>({ids.m_artboard}));
    auto field = inspector.find_field("transform.orientation");
    REQUIRE(field);
    auto buttons = field->findChildren<QToolButton*>();
    REQUIRE(buttons.size() == 2);
    REQUIRE(buttons[0]->isChecked());
    REQUIRE(!buttons[1]->isChecked());
    buttons[1]->click();
    QCoreApplication::processEvents();
    REQUIRE(document.get(ids.m_artboard).get_artboard()->m_frame ==
      Rect(100, 50, 812, 375));
    REQUIRE(get_text(inspector, "transform.orientation") == "Landscape");
    REQUIRE(editor.get_history().get_undo_label() == "Resize");
  }

  TEST_CASE("mixed_swatches") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto white = NodeId();
    {
      auto transaction = Transaction(document);
      auto shape = make_rectangle_shape(20, 20);
      shape.m_style.m_fill = SolidFill(make_color(255, 255, 255));
      shape.m_style.m_stroke = Stroke(make_color(0, 0, 255), 2);
      white = transaction.append(ids.m_artboard, make_header("White"), shape);
      auto red = *document.get(ids.m_background).get_shape();
      red.m_style.m_stroke = Stroke(make_color(0, 255, 0), 2);
      transaction.replace_payload(ids.m_background, red);
      transaction.commit();
    }
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    auto sample = [&] (const char* path, int x, int y) {
      auto swatch = qobject_cast<QToolButton*>(inspector.find_field(path));
      REQUIRE(swatch);
      return swatch->icon().pixmap(QSize(32, 16), 1.0).toImage().pixelColor(
        x, y);
    };
    editor.get_selection().select(ids.m_background);
    REQUIRE(sample("fill.paint", 16, 8) == QColor(255, 0, 0));
    editor.get_selection().select(
      std::vector<NodeId>({ids.m_background, white}));
    REQUIRE(get_text(inspector, "fill.enabled") == "Yes");
    for(auto path : {"fill.paint", "stroke.color"}) {
      REQUIRE(is_mixed(inspector, path));
      REQUIRE(sample(path, 16, 8) == QColor(0xC2, 0xC2, 0xC2));
      REQUIRE(sample(path, 6, 8) == QColor(0xFB, 0xF7, 0xF3));
    }
  }

  TEST_CASE("display_conversion") {
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      auto red = *document.get(ids.m_background).get_shape();
      red.m_style.m_stroke = Stroke(make_color(0, 0, 255), 2);
      transaction.replace_payload(ids.m_background, red);
      transaction.commit();
    }
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    auto sample = [&] (const char* path) {
      auto swatch = qobject_cast<QToolButton*>(inspector.find_field(path));
      REQUIRE(swatch);
      return swatch->icon().pixmap(QSize(32, 16), 1.0).toImage().pixelColor(
        16, 8);
    };
    editor.get_selection().select(ids.m_background);
    REQUIRE(sample("fill.paint") == QColor(255, 0, 0));
    REQUIRE(sample("stroke.color") == QColor(0, 0, 255));
    auto conversion = make_adobe_rgb();
    inspector.set_display_conversion(conversion);
    REQUIRE(inspector.get_display_conversion() == conversion);
    REQUIRE(inspector.get_color_picker().get_display_conversion() ==
      conversion);
    REQUIRE(is_near(sample("fill.paint"), QColor(219, 0, 0)));
    REQUIRE(is_near(sample("stroke.color"), QColor(0, 3, 250)));
    REQUIRE(std::get<Color>(find_property(inspector.get_properties(),
      "stroke.color")->m_value) == make_color(0, 0, 255));
    editor.get_selection().clear();
    editor.get_selection().select(ids.m_background);
    REQUIRE(is_near(sample("fill.paint"), QColor(219, 0, 0)));
    inspector.set_display_conversion(nullptr);
    REQUIRE(sample("fill.paint") == QColor(255, 0, 0));
  }

  TEST_CASE("corner_modes") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(std::vector<NodeId>({ids.m_background}));
    auto click = [&] (int index) {
      auto field = inspector.find_field("geometry.radii");
      REQUIRE(field);
      auto buttons = field->findChildren<QToolButton*>();
      REQUIRE(buttons.size() == 2);
      buttons[index]->click();
      QCoreApplication::processEvents();
    };
    auto get_radii = [&] {
      return std::get<RectangleShape>(
        document.get(ids.m_background).get_shape()->m_geometry).m_radii;
    };
    REQUIRE(inspector.find_field("geometry.radii.all"));
    click(1);
    REQUIRE(get_text(inspector, "geometry.radii") ==
      "Different radius for each corner");
    REQUIRE(!inspector.find_field("geometry.radii.all"));
    REQUIRE(editor.get_history().get_undo_count() == 0);
    enter(inspector, "geometry.radii.top_left", "6");
    REQUIRE(get_radii() == CornerRadii(6, 0, 0, 0));
    REQUIRE(editor.get_history().get_undo_label() ==
      "Corner Radius Top Left");
    click(0);
    REQUIRE(get_radii() == CornerRadii(6, 6, 6, 6));
    REQUIRE(editor.get_history().get_undo_label() == "Corner Radius");
    REQUIRE(editor.get_history().get_undo_count() == 2);
    REQUIRE(get_text(inspector, "geometry.radii") ==
      "Same radius for all corners");
    click(1);
    REQUIRE(inspector.find_field("geometry.radii.top_left"));
    editor.get_selection().select(std::vector<NodeId>({ids.m_ellipse}));
    editor.get_selection().select(std::vector<NodeId>({ids.m_background}));
    REQUIRE(inspector.find_field("geometry.radii.all"));
    REQUIRE(editor.get_history().get_undo_count() == 2);
  }

  TEST_CASE("action_buttons") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto window = QWidget();
    auto actions = ActionRegistry(window);
    add_xd_menus(actions);
    auto triggered = 0;
    actions.set_handler("object.align.left", [&] { ++triggered; });
    auto inspector = PropertyInspector();
    inspector.set_actions(&actions);
    inspector.set_document(&document);
    inspector.set_current(ids.m_background);
    auto align = inspector.find_section("align");
    REQUIRE(align);
    auto buttons = align->findChildren<QToolButton*>();
    auto left = static_cast<QToolButton*>(nullptr);
    for(auto button : buttons) {
      if(button->accessibleName() == "Align Left") {
        left = button;
      } else {
        REQUIRE(!button->isEnabled());
      }
    }
    REQUIRE(left);
    REQUIRE(left->toolTip().toStdString() ==
      "Align Left (Shift + Ctrl + Left)");
    REQUIRE(left->isEnabled());
    left->click();
    REQUIRE(triggered == 1);
    actions.set_enabled("object.align.left", false);
    REQUIRE(!left->isEnabled());
  }

  TEST_CASE("scroll_buttons") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto window = QWidget();
    auto actions = ActionRegistry(window);
    add_xd_menus(actions);
    auto commands = CommandRegistry();
    add_standard_commands(commands);
    add_scroll_group_commands(commands);
    auto edit_actions = EditActions(actions, commands);
    edit_actions.set_editor(&editor);
    auto inspector = PropertyInspector();
    inspector.set_actions(&actions);
    make_editable(inspector, editor);
    auto find_button = [&] (const QString& name) {
      auto section = inspector.find_section("transform");
      REQUIRE(section);
      auto found = static_cast<QToolButton*>(nullptr);
      for(auto button : section->findChildren<QToolButton*>()) {
        if(button->accessibleName() == name) {
          found = button;
        }
      }
      REQUIRE(found);
      return found;
    };
    editor.get_selection().select(ids.m_card);
    auto vertical = find_button("Vertical Scroll");
    REQUIRE(vertical->isEnabled());
    REQUIRE(!vertical->isChecked());
    REQUIRE(vertical->toolTip().toStdString() ==
      "Vertical Scroll (Shift + Alt + V)");
    vertical->click();
    REQUIRE(editor.get_history().get_undo_label() == "Vertical Scroll");
    REQUIRE(editor.get_selection().get_nodes().size() == 1);
    auto scroll = editor.get_selection().get_nodes().front();
    REQUIRE(is_scroll_group(document, scroll));
    REQUIRE(document.get(scroll).m_children == std::vector{ids.m_card});
    REQUIRE(find_button("Vertical Scroll")->isChecked());
    find_button("Horizontal Scroll")->click();
    REQUIRE(editor.get_history().get_undo_label() == "Horizontal Scroll");
    REQUIRE(document.get(scroll).get_group()->m_scroll_group->m_direction ==
      ScrollDirection::HORIZONTAL);
    REQUIRE(find_button("Horizontal Scroll")->isChecked());
    REQUIRE(!find_button("Vertical Scroll")->isChecked());
    find_button("Horizontal Scroll")->click();
    REQUIRE(editor.get_history().get_undo_label() == "Ungroup");
    REQUIRE(!document.find(scroll));
    REQUIRE(editor.get_selection().get_nodes() == std::vector{ids.m_card});
    REQUIRE(!find_button("Horizontal Scroll")->isChecked());
  }

  TEST_CASE("component_section") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto window = QWidget();
    auto actions = ActionRegistry(window);
    add_xd_menus(actions);
    auto editor = Editor(document);
    auto component_actions = ComponentActions(actions);
    component_actions.set_editor(&editor);
    auto inspector = PropertyInspector();
    inspector.set_actions(&actions);
    auto editors = make_standard_property_editors(estimate_text_bounds);
    add_component_property_editors(editors);
    inspector.set_property_editors(std::move(editors));
    inspector.set_editor(&editor);
    editor.get_selection().select(ids.m_instance);
    auto section = inspector.find_section("component");
    REQUIRE(section);
    REQUIRE(!section->findChild<QComboBox*>());
    auto edit_main = static_cast<QToolButton*>(nullptr);
    for(auto button : section->findChildren<QToolButton*>()) {
      if(button->accessibleName() == "Edit Main Component") {
        edit_main = button;
      }
    }
    REQUIRE(edit_main);
    REQUIRE(edit_main->text().isEmpty());
    edit_main->click();
    auto main = find_main_component(document, ids.m_component);
    REQUIRE(editor.get_selection().get_primary() == main);
    section = inspector.find_section("component");
    auto add = static_cast<QToolButton*>(nullptr);
    for(auto button : section->findChildren<QToolButton*>()) {
      if(button->toolTip() == "Add State") {
        add = button;
      }
    }
    REQUIRE(add);
    REQUIRE(add->isEnabled());
    REQUIRE(add->menu()->actions().size() == 3);
    add->menu()->actions().front()->trigger();
    auto state_name = static_cast<QLineEdit*>(nullptr);
    for(auto line : inspector.findChildren<QLineEdit*>("state_name")) {
      REQUIRE(!state_name);
      state_name = line;
    }
    REQUIRE(state_name);
    REQUIRE(state_name->text() == "State 2");
    state_name->setText("Pressed");
    Q_EMIT state_name->editingFinished();
    REQUIRE(document.get_resources().m_components.at(ids.m_component).
      m_states.front().m_name == "Pressed");
    section = inspector.find_section("component");
    REQUIRE(!section->findChild<QComboBox*>());
    auto rows = std::vector<QWidget*>();
    for(auto row : section->findChildren<QWidget*>("state_row")) {
      if(row->isVisibleTo(section)) {
        rows.push_back(row);
      }
    }
    REQUIRE(rows.size() == 2);
    REQUIRE(rows[1]->property("selected").toBool());
    REQUIRE(rows[1]->findChild<QLabel*>("state_label")->toolTip() ==
      "Pressed");
    REQUIRE(rows[0]->findChild<QToolButton*>()->toolTip() == "Add State");
    auto icon = rows[0]->findChild<QLabel*>("state_icon")->pixmap().toImage();
    REQUIRE(is_near(icon.pixelColor(icon.width() / 2, icon.height() / 2),
      QColor(0xC4, 0xC4, 0xC4)));
    REQUIRE(icon.pixelColor(icon.width() / 2, icon.height() / 2).alpha() ==
      255);
    auto press = QMouseEvent(QEvent::MouseButtonPress, QPointF(100, 16),
      rows[0]->mapToGlobal(QPointF(100, 16)), Qt::LeftButton, Qt::LeftButton,
      Qt::NoModifier);
    QApplication::sendEvent(rows[0], &press);
    QCoreApplication::processEvents();
    REQUIRE(get_instance_role(document.get(main))->m_state.is_nil());
  }

  TEST_CASE("state_names") {
    auto fixture = StateFixture();
    auto& editor = fixture.m_editor;
    auto& history = editor.get_history();
    fixture.add_state();
    REQUIRE(fixture.get_names() == Names({"Default State", "State 2"}));
    REQUIRE(fixture.find_editor());
    REQUIRE(fixture.find_editor()->hasFocus());
    REQUIRE(fixture.find_editor()->selectedText() == "State 2");
    type(" Pressed ");
    press(Qt::Key_Return);
    REQUIRE(!fixture.find_editor());
    REQUIRE(fixture.get_names() == Names({"Default State", "Pressed"}));
    REQUIRE(fixture.m_window->m_canvas->hasFocus());
    REQUIRE(history.get_undo_label() == "Rename Component State");
    auto count = history.get_undo_count();
    fixture.double_click(1);
    REQUIRE(fixture.find_editor()->hasFocus());
    REQUIRE(fixture.find_editor()->text() == "Pressed");
    type("Other");
    press(Qt::Key_Escape);
    REQUIRE(!fixture.find_editor());
    REQUIRE(fixture.get_names() == Names({"Default State", "Pressed"}));
    REQUIRE(fixture.m_window->m_canvas->hasFocus());
    fixture.double_click(1);
    fixture.find_editor()->clear();
    press(Qt::Key_Return);
    REQUIRE(fixture.get_names() == Names({"Default State", "Pressed"}));
    REQUIRE(history.get_undo_count() == count);
    fixture.double_click(1);
    type("Active");
    fixture.m_window->m_canvas->setFocus(Qt::MouseFocusReason);
    QApplication::processEvents();
    REQUIRE(!fixture.find_editor());
    REQUIRE(fixture.get_names() == Names({"Default State", "Active"}));
    REQUIRE(history.get_undo_count() == count + 1);
    fixture.double_click(1);
    type("Down");
    fixture.click(0);
    REQUIRE(!fixture.find_editor());
    REQUIRE(fixture.get_names() == Names({"Default State", "Down"}));
    REQUIRE(fixture.get_state() == 0);
    fixture.double_click(0);
    REQUIRE(!fixture.find_editor());
    fixture.double_click(1);
    REQUIRE(fixture.get_state() == 1);
    REQUIRE(fixture.find_editor()->text() == "Down");
    press(Qt::Key_Escape);
    fixture.add_state();
    REQUIRE(fixture.find_editor()->text() == "State 3");
    REQUIRE(fixture.get_state() == 2);
    press(Qt::Key_Escape);
    REQUIRE(fixture.get_names() ==
      Names({"Default State", "Down", "State 3"}));
    editor.get_selection().select(fixture.m_ids.m_instance);
    QApplication::processEvents();
    fixture.click(1);
    fixture.double_click(1);
    REQUIRE(!fixture.find_editor());
  }

  TEST_CASE("state_order") {
    auto fixture = StateFixture();
    auto& history = fixture.m_editor.get_history();
    for(auto i = 0; i != 3; ++i) {
      fixture.add_state();
      press(Qt::Key_Escape);
    }
    auto count = history.get_undo_count();
    auto original =
      Names({"Default State", "State 2", "State 3", "State 4"});
    REQUIRE(fixture.get_names() == original);
    REQUIRE(fixture.get_state() == 3);
    fixture.drop(1, 70);
    REQUIRE(fixture.get_names() ==
      Names({"Default State", "State 3", "State 4", "State 2"}));
    REQUIRE(fixture.get_state() == 2);
    REQUIRE(history.get_undo_label() == "Reorder Component State");
    REQUIRE(history.get_undo_count() == count + 1);
    REQUIRE(history.undo());
    REQUIRE(fixture.get_names() == original);
    REQUIRE(fixture.get_state() == 3);
    fixture.drop(3, -70);
    REQUIRE(fixture.get_names() ==
      Names({"Default State", "State 4", "State 2", "State 3"}));
    REQUIRE(fixture.get_state() == 1);
    REQUIRE(history.undo());
    fixture.drop(1, 24);
    REQUIRE(fixture.get_names() == original);
    fixture.drop(1, 40);
    REQUIRE(fixture.get_names() ==
      Names({"Default State", "State 3", "State 2", "State 4"}));
    REQUIRE(history.undo());
    fixture.drop(2, -64);
    REQUIRE(fixture.get_names() == original);
    fixture.drop(2, 300);
    REQUIRE(fixture.get_names() == original);
    fixture.drop(0, 70);
    REQUIRE(fixture.get_names() == original);
    REQUIRE(fixture.get_state() == 0);
    auto indicator =
      fixture.m_inspector->findChild<QFrame*>("state_drop_indicator");
    REQUIRE(!indicator->isVisible());
    fixture.drag(1, 70);
    REQUIRE(indicator->isVisible());
    auto escape = QKeyEvent(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(QWidget::keyboardGrabber(), &escape);
    REQUIRE(!indicator->isVisible());
    REQUIRE(!QWidget::keyboardGrabber());
    fixture.send(QEvent::MouseButtonRelease, 1, QPointF(100, 86));
    REQUIRE(fixture.get_names() == original);
    REQUIRE(fixture.get_state() == 0);
  }

  TEST_CASE("state_list_height") {
    auto fixture = StateFixture();
    for(auto i = 0; i != 4; ++i) {
      fixture.add_state();
      press(Qt::Key_Escape);
    }
    auto find_area = [&] {
      auto areas = fixture.m_inspector->findChildren<QScrollArea*>(
        "states_scroll");
      REQUIRE(areas.size() == 1);
      return areas.front();
    };
    REQUIRE(find_area()->height() == 128);
    REQUIRE(find_area()->verticalScrollBar()->maximum() == 0);
    for(auto i = 0; i != 4; ++i) {
      fixture.add_state();
      press(Qt::Key_Escape);
    }
    auto area = find_area();
    REQUIRE(area->height() == 144);
    REQUIRE(area->verticalScrollBar()->maximum() == 8 * 32 - 144);
    REQUIRE(area->verticalScrollBar()->value() == 8 * 32 - 144);
    REQUIRE(fixture.get_rows().size() == 9);
    REQUIRE(!area->isAncestorOf(fixture.get_rows().front()));
    area->verticalScrollBar()->setValue(0);
    fixture.click(2);
    REQUIRE(fixture.get_state() == 2);
    REQUIRE(find_area()->verticalScrollBar()->value() == 0);
    fixture.drag(1, 130);
    REQUIRE(find_area()->verticalScrollBar()->value() == 2);
    auto indicator = area->findChild<QFrame*>("state_drop_indicator");
    fixture.drag(1, -6);
    REQUIRE(indicator->isVisible());
    REQUIRE(indicator->y() == 0);
    fixture.drag(1, 160);
    auto offset = area->verticalScrollBar()->value();
    auto timer = QElapsedTimer();
    timer.start();
    while(area->verticalScrollBar()->value() == offset &&
        timer.elapsed() < 5000) {
      QApplication::processEvents(QEventLoop::WaitForMoreEvents, 100);
    }
    REQUIRE(area->verticalScrollBar()->value() > offset);
    area->verticalScrollBar()->setValue(2);
    fixture.drag(1, 130);
    fixture.send(QEvent::MouseButtonRelease, 1, QPointF(100, 146));
    REQUIRE(fixture.get_names()[5] == "State 2");
    fixture.m_editor.get_selection().select(fixture.m_ids.m_instance);
    QApplication::processEvents();
    REQUIRE(find_area()->height() == 144);
  }

  TEST_CASE("state_menu") {
    auto fixture = StateFixture();
    auto& history = fixture.m_editor.get_history();
    fixture.add_state();
    press(Qt::Key_Escape);
    fixture.add_state();
    press(Qt::Key_Escape);
    REQUIRE(!fixture.open_menu(0));
    auto menu = fixture.open_menu(1);
    REQUIRE(menu);
    REQUIRE(menu->actions().size() == 1);
    REQUIRE(menu->actions().front()->text() == "Delete");
    menu->actions().front()->trigger();
    menu->close();
    QApplication::processEvents();
    REQUIRE(history.get_undo_label() == "Delete State");
    REQUIRE(fixture.get_names() == Names({"Default State", "State 3"}));
    REQUIRE(fixture.get_state() == 1);
    fixture.double_click(1);
    type("Last");
    menu = fixture.open_menu(1);
    REQUIRE(menu);
    REQUIRE(!fixture.find_editor());
    REQUIRE(fixture.get_names() == Names({"Default State", "Last"}));
    menu->actions().front()->trigger();
    menu->close();
    QApplication::processEvents();
    REQUIRE(fixture.get_names() == Names({"Default State"}));
    REQUIRE(fixture.get_state() == 0);
    REQUIRE(history.undo());
    QApplication::processEvents();
    REQUIRE(fixture.get_names() == Names({"Default State", "Last"}));
    fixture.m_editor.get_selection().select(fixture.m_ids.m_instance);
    QApplication::processEvents();
    REQUIRE(!fixture.open_menu(1));
  }

  TEST_CASE("state_overrides") {
    auto fixture = StateFixture();
    auto& history = fixture.m_editor.get_history();
    {
      auto transaction = Transaction(fixture.m_document);
      auto component = fixture.m_document.get_resources().m_components.at(
        fixture.m_ids.m_component);
      component.m_size = Size(80, 30);
      transaction.replace_component(std::move(component));
      transaction.commit();
    }
    fixture.add_state();
    press(Qt::Key_Escape);
    REQUIRE(!fixture.is_overridden(0));
    REQUIRE(!fixture.is_overridden(1));
    auto command = history.execute(std::make_unique<InsertInstanceCommand>(
      fixture.m_ids.m_component, fixture.m_ids.m_artboard, Matrix()));
    auto instance =
      static_cast<const InsertInstanceCommand&>(*command).get_instance();
    fixture.m_editor.get_selection().select(instance);
    QApplication::processEvents();
    REQUIRE(!fixture.is_overridden(0));
    REQUIRE(!fixture.is_overridden(1));
    auto change = [&] {
      auto child = fixture.m_document.get(instance).m_children.front();
      history.execute(
        std::make_unique<SetOpacityCommand>(std::vector{child}, 0.5));
      QApplication::processEvents();
    };
    change();
    REQUIRE(fixture.is_overridden(0));
    REQUIRE(!fixture.is_overridden(1));
    fixture.click(1);
    REQUIRE(fixture.get_state() == 1);
    REQUIRE(fixture.is_overridden(0));
    REQUIRE(!fixture.is_overridden(1));
    change();
    REQUIRE(fixture.is_overridden(0));
    REQUIRE(fixture.is_overridden(1));
    history.execute(
      std::make_unique<ResetOverridesCommand>(std::vector{instance}));
    QApplication::processEvents();
    REQUIRE(fixture.is_overridden(0));
    REQUIRE(!fixture.is_overridden(1));
    REQUIRE(history.undo());
    QApplication::processEvents();
    REQUIRE(fixture.is_overridden(0));
    REQUIRE(fixture.is_overridden(1));
    REQUIRE(history.redo());
    QApplication::processEvents();
    REQUIRE(fixture.is_overridden(0));
    REQUIRE(!fixture.is_overridden(1));
  }

  TEST_CASE("state_hover") {
    auto& application = static_cast<QApplication&>(*QApplication::instance());
    auto style = application.style()->name();
    auto style_sheet = application.styleSheet();
    apply_theme(application);
    {
      auto fixture = StateFixture();
      fixture.add_state();
      press(Qt::Key_Escape);
      auto get_color = [&] (int index) {
        auto row = fixture.get_rows()[index];
        row->setAttribute(Qt::WA_UnderMouse, true);
        auto color = row->grab().toImage().pixelColor(1, 1);
        row->setAttribute(Qt::WA_UnderMouse, false);
        return color;
      };
      REQUIRE(fixture.get_state() == 1);
      REQUIRE(get_color(0) == QColor(0xEE, 0xF9, 0xFF));
      REQUIRE(get_color(1) == QColor(0xE0, 0xF0, 0xFA));
      fixture.click(0);
      REQUIRE(get_color(0) == QColor(0xE0, 0xF0, 0xFA));
      REQUIRE(get_color(1) == QColor(0xEE, 0xF9, 0xFF));
      auto row = fixture.get_rows()[1];
      REQUIRE(row->testAttribute(Qt::WA_Hover));
      row->setEnabled(false);
      REQUIRE(get_color(1) != QColor(0xEE, 0xF9, 0xFF));
    }
    application.setStyleSheet(style_sheet);
    QApplication::setStyle(QStyleFactory::create(style));
  }

  TEST_CASE("instance_component_section") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    auto editors = make_standard_property_editors(estimate_text_bounds);
    add_component_property_editors(editors);
    inspector.set_property_editors(std::move(editors));
    inspector.set_editor(&editor);
    inspector.resize(PropertyInspector::WIDTH - 2, 1200);
    inspector.show();
    editor.get_selection().select(ids.m_instance);
    QCoreApplication::processEvents();
    auto section = inspector.find_section("component");
    REQUIRE(section);
    auto name = section->findChild<QLineEdit*>("component_name");
    REQUIRE(name);
    REQUIRE(name->text() == "Button");
    REQUIRE(name->isReadOnly());
    REQUIRE(name->height() == 24);
    auto click = QMouseEvent(QEvent::MouseButtonDblClick, QPointF(20, 12),
      name->mapToGlobal(QPointF(20, 12)), Qt::LeftButton, Qt::LeftButton,
      Qt::NoModifier);
    QApplication::sendEvent(name, &click);
    REQUIRE(!name->isReadOnly());
    Q_EMIT name->editingFinished();
    REQUIRE(name->isReadOnly());
    auto rows = section->findChildren<QWidget*>("state_row");
    REQUIRE(rows.size() == 1);
    REQUIRE(rows[0]->height() == 32);
    REQUIRE(rows[0]->width() == section->width());
    REQUIRE(rows[0]->property("selected").toBool());
    REQUIRE(rows[0]->findChild<QLabel*>("state_label")->text() ==
      "Default State");
    REQUIRE(rows[0]->findChild<QLabel*>("state_icon")->pixmap().
      deviceIndependentSize().toSize() == QSize(14, 14));
    auto state = editor.get_history().execute(std::make_unique<AddStateCommand>(
      ids.m_component, "Pressed", StateKind::NEW));
    REQUIRE(state);
    auto added = static_cast<const AddStateCommand&>(*state).get_state();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    section = inspector.find_section("component");
    rows.clear();
    for(auto row : section->findChildren<QWidget*>("state_row")) {
      if(row->isVisibleTo(section)) {
        rows.push_back(row);
      }
    }
    REQUIRE(rows.size() == 2);
    REQUIRE(rows[1]->findChild<QLabel*>("state_label")->text() == "Pressed");
    REQUIRE(rows[1]->layout()->contentsMargins().left() ==
      rows[0]->layout()->contentsMargins().left() + 18);
    REQUIRE(!rows[1]->findChild<QToolButton*>());
    auto press = QMouseEvent(QEvent::MouseButtonPress, QPointF(100, 16),
      rows[1]->mapToGlobal(QPointF(100, 16)), Qt::LeftButton, Qt::LeftButton,
      Qt::NoModifier);
    QApplication::sendEvent(rows[1], &press);
    QCoreApplication::processEvents();
    REQUIRE(get_instance_role(document.get(ids.m_instance))->m_state == added);
    section = inspector.find_section("component");
    rows.clear();
    for(auto row : section->findChildren<QWidget*>("state_row")) {
      if(row->isVisibleTo(section)) {
        rows.push_back(row);
      }
    }
    REQUIRE(rows.size() == 2);
    REQUIRE(!rows[0]->property("selected").toBool());
    REQUIRE(rows[1]->property("selected").toBool());
  }

  TEST_CASE("effect_edits") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(ids.m_background);
    REQUIRE(!inspector.find_field("effects.drop_shadow.x"));
    auto shadow =
      qobject_cast<QCheckBox*>(inspector.find_field("effects.drop_shadow"));
    REQUIRE(shadow);
    shadow->click();
    QCoreApplication::processEvents();
    auto effects = [&] () -> const std::vector<Effect>& {
      return document.get(ids.m_background).get_shape()->m_style.m_effects;
    };
    REQUIRE(effects().size() == 1);
    REQUIRE(get_line(inspector, "effects.drop_shadow.blur").text() == "6");
    enter(inspector, "effects.drop_shadow.blur", "20");
    REQUIRE(std::get<DropShadow>(effects().front()).m_blur == 10);
    enter(inspector, "effects.drop_shadow.x", "4");
    REQUIRE(std::get<DropShadow>(effects().front()).m_offset == Point(4, 3));
    REQUIRE(
      editor.get_history().get_undo_label() == "Drop Shadow Reposition");
    auto blur = qobject_cast<QCheckBox*>(inspector.find_field("effects.blur"));
    REQUIRE(blur);
    blur->click();
    QCoreApplication::processEvents();
    REQUIRE(effects().size() == 2);
    REQUIRE(get_line(inspector, "effects.blur.amount").text() == "30");
    REQUIRE(get_line(inspector, "effects.blur.brightness").text() == "15");
    REQUIRE(get_line(inspector, "effects.blur.opacity").text() == "0%");
    enter(inspector, "effects.blur.amount", "12");
    auto type =
      qobject_cast<QComboBox*>(inspector.find_field("effects.blur.type"));
    REQUIRE(type);
    Q_EMIT type->activated(1);
    QCoreApplication::processEvents();
    REQUIRE(!std::get<Blur>(effects().back()).m_is_background);
    REQUIRE(std::get<Blur>(effects().back()).m_amount == 12);
    REQUIRE(inspector.find_field("effects.blur.amount"));
    REQUIRE(!inspector.find_field("effects.blur.brightness"));
    Q_EMIT qobject_cast<QComboBox*>(
      inspector.find_field("effects.blur.type"))->activated(0);
    QCoreApplication::processEvents();
    REQUIRE(std::get<Blur>(effects().back()).m_amount == 12);
    REQUIRE(std::get<Blur>(effects().back()).m_brightness == 15);
  }

  TEST_CASE("history_labels") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editors = make_standard_property_editors(estimate_text_bounds);
    add_layout_property_editors(editors, estimate_text_bounds);
    auto get_label = [&] (const char* path, const NodeId& id,
        const PropertyValue& value) {
      auto editor = editors.find(path);
      REQUIRE(editor);
      auto command = editor->m_setter(document, std::vector{id}, value);
      REQUIRE(command);
      return command->get_label();
    };
    auto shape = ids.m_background;
    auto black = make_color(0, 0, 0);
    REQUIRE(get_label("transform.x", shape, 30.0) == "Move Object");
    REQUIRE(get_label("transform.width", shape, 30.0) == "Resize");
    REQUIRE(get_label("transform.rotation", shape, 30.0) == "Rotate");
    REQUIRE(get_label("fill.enabled", shape, false) == "Fill");
    REQUIRE(get_label("fill.color", shape, black) == "Fill");
    REQUIRE(get_label("stroke.enabled", shape, true) == "Border Color");
    REQUIRE(get_label("stroke.color", shape, black) == "Border Color");
    REQUIRE(get_label("stroke.width", shape, 3.0) == "Border Width");
    REQUIRE(get_label("stroke.alignment", shape, Choice(1, QStringList())) ==
      "Stroke Position");
    REQUIRE(get_label("stroke.cap", shape, Choice(1, QStringList())) ==
      "End Cap");
    REQUIRE(get_label("stroke.join", shape, Choice(1, QStringList())) ==
      "Stroke Join");
    REQUIRE(get_label("stroke.dash", shape, 4.0) == "Dash");
    REQUIRE(get_label("stroke.gap", shape, 4.0) == "Gap");
    REQUIRE(get_label("geometry.radii.top_left", shape, 4.0) ==
      "Corner Radius Top Left");
    REQUIRE(get_label("effects.drop_shadow", shape, true) ==
      "Drop Shadow Color");
    REQUIRE(get_label("effects.drop_shadow.x", shape, 4.0) ==
      "Drop Shadow Reposition");
    REQUIRE(get_label("effects.drop_shadow.blur", shape, 4.0) ==
      "Drop Shadow Blur");
    REQUIRE(get_label("effects.inner_shadow.color", shape, black) ==
      "Inner Shadow Color");
    REQUIRE(get_label("effects.blur", shape, true) == "Toggle Blur");
    REQUIRE(get_label("effects.blur.type", shape, Choice(1, QStringList())) ==
      "Set Blur Type");
    REQUIRE(get_label("effects.blur.amount", shape, 4.0) == "Blur Amount");
    REQUIRE(get_label("effects.blur.brightness", shape, 4.0) ==
      "Brightness Amount");
    REQUIRE(get_label("effects.blur.opacity", shape, 0.5) == "Fill Opacity");
    REQUIRE(get_label("layout.responsive", shape, false) ==
      "Enable/Disable Constraints");
    REQUIRE(get_label("layout.responsive.mode", shape,
      Choice(1, QStringList())) == "Manual Constraints");
    REQUIRE(get_label("layout.responsive.mode", shape,
      Choice(0, QStringList())) == "Auto Constraints");
    REQUIRE(get_label("layout.responsive.top", shape, true) == "Fix Top");
    REQUIRE(get_label("transform.fixed_position", ids.m_ellipse, true) ==
      "Fixed Position");
    REQUIRE(get_label("export.marked", shape, true) == "Mark for Export");
    REQUIRE(get_label("layout.padding", ids.m_card, true) ==
      "Enable/Disable Padding");
    REQUIRE(get_label("layout.stack", ids.m_card, true) ==
      "Enable/Disable Stack");
    auto artboard = ids.m_artboard;
    REQUIRE(get_label("scrolling.type", artboard, Choice(1, QStringList())) ==
      "Scroll Setting");
    REQUIRE(get_label("scrolling.viewport_height", artboard, 400.0) ==
      "Viewport Height");
    REQUIRE(get_label("grid.columns", artboard, 6.0) == "Grid Columns");
    REQUIRE(get_label("grid.gutter", artboard, 6.0) == "Grid Gutter Width");
    REQUIRE(get_label("grid.linked_margins", artboard, false) ==
      "Margin Type");
    REQUIRE(get_label("grid.margin_linked", artboard, 6.0) ==
      "Margins Left/Right Linked");
    REQUIRE(get_label("grid.margin_top", artboard, 6.0) == "Margin Top");
    REQUIRE(get_label("grid.column_color", artboard, black) ==
      "Grid Column Color");
    REQUIRE(get_label("grid.size", artboard, 6.0) == "Grid Square Size");
    REQUIRE(get_label("grid.color", artboard, black) == "Grid Color");
    REQUIRE(get_label("grid.use_default", artboard, true) ==
      "Grid Use Default");
    REQUIRE(get_label("grid.make_default", artboard, true) ==
      "Grid Make Default");
  }

  TEST_CASE("transform_toggles") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(ids.m_background);
    auto lock =
      qobject_cast<QToolButton*>(inspector.find_field("transform.lock_aspect"));
    REQUIRE(lock);
    REQUIRE(!lock->isChecked());
    lock->click();
    REQUIRE(document.get(ids.m_background).m_header.m_aspect_lock ==
      Size(100, 50));
    REQUIRE(lock->isChecked());
    enter(inspector, "transform.width", "200");
    REQUIRE(get_text(inspector, "transform.height") == "100");
    REQUIRE(!inspector.find_field("transform.fixed_position"));
    editor.get_selection().select(ids.m_ellipse);
    auto fixed = qobject_cast<QCheckBox*>(
      inspector.find_field("transform.fixed_position"));
    REQUIRE(fixed);
    fixed->click();
    REQUIRE(document.get(ids.m_ellipse).m_header.m_is_fixed_position);
    editor.get_selection().select(ids.m_background);
    auto mark =
      qobject_cast<QCheckBox*>(inspector.find_field("export.marked"));
    REQUIRE(mark);
    mark->click();
    REQUIRE(document.get(ids.m_background).m_header.m_is_marked_for_export);
    REQUIRE(editor.get_history().get_undo_label() == "Mark for Export");
  }

  TEST_CASE("aspect_lock") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    inspector.resize(PropertyInspector::WIDTH, 900);
    inspector.show();
    editor.get_selection().select(ids.m_background);
    QCoreApplication::processEvents();
    auto lock =
      qobject_cast<QToolButton*>(inspector.find_field("transform.lock_aspect"));
    REQUIRE(lock);
    auto& width = get_line(inspector, "transform.width");
    auto corner = width.mapTo(lock->parentWidget(),
      QPoint(width.width(), width.height() - 1));
    REQUIRE(lock->geometry() ==
      QRect(corner.x() - 4, corner.y() - 23, 24, 46));
    REQUIRE(get_line(inspector, "transform.x").parentWidget()->x() ==
      corner.x() + 22);
    auto click = [&] (QPointF point) {
      auto press = QMouseEvent(QEvent::MouseButtonPress, point,
        lock->mapToGlobal(point), Qt::LeftButton, Qt::LeftButton,
        Qt::NoModifier);
      QCoreApplication::sendEvent(lock, &press);
      auto release = QMouseEvent(QEvent::MouseButtonRelease, point,
        lock->mapToGlobal(point), Qt::LeftButton, Qt::NoButton,
        Qt::NoModifier);
      QCoreApplication::sendEvent(lock, &release);
      QCoreApplication::processEvents();
    };
    click(QPointF(12, 5));
    REQUIRE(!lock->isChecked());
    click(QPointF(12, 45));
    REQUIRE(!lock->isChecked());
    click(QPointF(1, 13));
    REQUIRE(lock->isChecked());
    REQUIRE(document.get(ids.m_background).m_header.m_aspect_lock ==
      Size(100, 50));
    click(QPointF(23, 43));
    REQUIRE(!lock->isChecked());
    REQUIRE(!document.get(ids.m_background).m_header.m_aspect_lock);
    auto render = [&] {
      auto image = QImage(lock->size(), QImage::Format_ARGB32);
      image.fill(QColor(0xF5, 0xF5, 0xF5));
      lock->render(&image, QPoint(), QRegion(), QWidget::DrawChildren);
      return image;
    };
    auto find_ink = [] (const QImage& image) {
      auto ink = QRect();
      for(auto y = 0; y != image.height(); ++y) {
        for(auto x = 0; x != image.width(); ++x) {
          if(image.pixelColor(x, y).value() < 0xDC) {
            ink |= QRect(x, y, 1, 1);
          }
        }
      }
      return ink;
    };
    auto unlocked = render();
    REQUIRE(unlocked.pixelColor(11, 24) == QColor(0xB3, 0xB3, 0xB3));
    REQUIRE(unlocked.pixelColor(8, 1) == QColor(0xDD, 0xDD, 0xDD));
    REQUIRE(unlocked.pixelColor(8, 42) == QColor(0xDD, 0xDD, 0xDD));
    REQUIRE(unlocked.pixelColor(13, 20) == QColor(0xF5, 0xF5, 0xF5));
    REQUIRE(find_ink(unlocked) == QRect(8, 17, 7, 10));
    lock->click();
    auto locked = render();
    REQUIRE(locked.pixelColor(11, 24) == QColor(0x66, 0x66, 0x66));
    REQUIRE(locked.pixelColor(8, 1) == QColor(0xDD, 0xDD, 0xDD));
    REQUIRE(locked.pixelColor(13, 20) != QColor(0xF5, 0xF5, 0xF5));
    REQUIRE(find_ink(locked) == QRect(8, 18, 7, 9));
    editor.get_selection().clear();
    QCoreApplication::processEvents();
    auto disabled = qobject_cast<QToolButton*>(
      inspector.find_display("transform.lock_aspect"));
    REQUIRE(disabled);
    REQUIRE(!disabled->isEnabled());
    lock = disabled;
    REQUIRE(render().pixelColor(11, 24) == QColor(0xB3, 0xB3, 0xB3));
    inspector.hide();
  }

  TEST_CASE("constraints") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    inspector.resize(PropertyInspector::WIDTH - 2, 1200);
    inspector.show();
    editor.get_selection().select(ids.m_background);
    REQUIRE(get_text(inspector, "layout.responsive.mode") == "Auto");
    auto responsive = qobject_cast<QAbstractButton*>(
      inspector.find_field("layout.responsive"));
    REQUIRE(responsive);
    responsive->click();
    QCoreApplication::processEvents();
    REQUIRE(
      !document.get(ids.m_background).m_header.m_constraints.m_is_enabled);
    REQUIRE(!find_property(
      inspector.get_properties(), "layout.responsive.mode"));
    responsive = qobject_cast<QAbstractButton*>(
      inspector.find_field("layout.responsive"));
    REQUIRE(responsive);
    responsive->click();
    QCoreApplication::processEvents();
    REQUIRE(document.get(ids.m_background).m_header.m_constraints.m_is_enabled);
    REQUIRE(get_text(inspector, "layout.responsive.mode") == "Auto");
    REQUIRE(!inspector.find_field("layout.responsive.width"));
    auto section = inspector.find_section("layout");
    auto manual = static_cast<QToolButton*>(nullptr);
    for(auto button : section->findChildren<QToolButton*>()) {
      if(button->text() == "Manual") {
        manual = button;
      }
    }
    REQUIRE(manual);
    manual->click();
    QCoreApplication::processEvents();
    REQUIRE(document.get(ids.m_background).m_header.m_constraints.m_is_custom);
    auto width = qobject_cast<QAbstractButton*>(
      inspector.find_field("layout.responsive.width"));
    REQUIRE(width);
    REQUIRE(width->size() == QSize(27, 27));
    section = inspector.find_section("layout");
    auto diagram = section->findChild<QWidget*>("pin_diagram");
    REQUIRE(diagram);
    QCoreApplication::processEvents();
    REQUIRE(diagram->size() == QSize(72, 72));
    REQUIRE(width->mapTo(section, QPoint(0, 0)).x() ==
      diagram->mapTo(section, QPoint(diagram->width(), 0)).x() + 15);
    REQUIRE(width->mapTo(section, QPoint(0, 0)).y() ==
      diagram->mapTo(section, QPoint(0, 0)).y());
    auto is_fixed =
      document.get(ids.m_background).m_header.m_constraints.m_width;
    width->click();
    REQUIRE(document.get(ids.m_background).m_header.m_constraints.m_width ==
      !is_fixed);
  }

  TEST_CASE("locked_selection") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(ids.m_background);
    REQUIRE(!inspector.is_locked());
    REQUIRE(get_line(inspector, "appearance.opacity").isEnabled());
    REQUIRE(editor.execute(std::make_unique<SetLockCommand>(
      std::vector{ids.m_background}, true)));
    QCoreApplication::processEvents();
    REQUIRE(inspector.is_locked());
    REQUIRE(!inspector.find_section("transform")->isEnabled());
    REQUIRE(!get_line(inspector, "appearance.opacity").isEnabled());
    REQUIRE(!inspector.open_color_picker("fill.paint"));
    editor.get_selection().select(
      std::vector{ids.m_background, ids.m_ellipse});
    REQUIRE(!inspector.is_locked());
    REQUIRE(inspector.get_nodes() == std::vector{ids.m_ellipse});
    REQUIRE(get_line(inspector, "appearance.opacity").isEnabled());
    REQUIRE(editor.execute(std::make_unique<SetLockCommand>(
      std::vector{ids.m_background}, false)));
    REQUIRE(editor.execute(std::make_unique<SetLockCommand>(
      std::vector{ids.m_card}, true)));
    QCoreApplication::processEvents();
    REQUIRE(inspector.get_nodes() == std::vector{ids.m_ellipse});
    editor.get_selection().select(ids.m_background);
    REQUIRE(inspector.is_locked());
    REQUIRE(inspector.get_nodes() == std::vector{ids.m_background});
  }

  TEST_CASE("disabled_fill_picker") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(ids.m_background);
    auto paint = document.get(ids.m_background).get_shape()->m_style.m_fill;
    qobject_cast<QCheckBox*>(inspector.find_field("fill.enabled"))->click();
    QCoreApplication::processEvents();
    REQUIRE(document.get(ids.m_background).get_shape()->m_style.m_fill ==
      disable_fill(paint));
    REQUIRE(inspector.open_color_picker("fill.paint"));
    auto& picker = inspector.get_color_picker();
    REQUIRE(picker.get_color() == std::get<SolidFill>(paint).m_color);
    picker.apply_color(make_color(0, 128, 0));
    picker.hide();
    REQUIRE(document.get(ids.m_background).get_shape()->m_style.m_fill ==
      Fill(SolidFill(make_color(0, 128, 0))));
    REQUIRE(get_text(inspector, "fill.enabled") == "Yes");
  }

  TEST_CASE("color_picker") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(ids.m_background);
    auto& history = editor.get_history();
    REQUIRE(inspector.open_color_picker("fill.paint"));
    auto& picker = inspector.get_color_picker();
    REQUIRE(picker.is_gradient_enabled());
    REQUIRE(picker.get_color() == make_color(255, 0, 0));
    picker.apply_color(make_color(0, 128, 0));
    picker.apply_type(1);
    QCoreApplication::processEvents();
    auto& fill = document.get(ids.m_background).get_shape()->m_style.m_fill;
    auto gradient = std::get_if<GradientFill>(&fill);
    REQUIRE(gradient);
    REQUIRE(gradient->m_stops.front().m_color == make_color(0, 128, 0));
    picker.hide();
    REQUIRE(history.get_undo_count() == 1);
    REQUIRE(history.get_undo_label() == "Fill");
    REQUIRE(inspector.open_color_picker("stroke.color"));
    REQUIRE(!picker.is_gradient_enabled());
    picker.apply_color(make_color(0, 0, 255));
    picker.hide();
    REQUIRE(document.get(ids.m_background).get_shape()->m_style.m_stroke->
      m_color == make_color(0, 0, 255));
    REQUIRE(history.get_undo_count() == 2);
    REQUIRE(history.get_undo_label() == "Border Color");
    REQUIRE(editor.undo());
    REQUIRE(editor.undo());
    REQUIRE(document.get(ids.m_background).get_shape()->m_style.m_fill ==
      Fill(SolidFill(make_color(255, 0, 0))));
    editor.get_selection().select(ids.m_label);
    REQUIRE(inspector.open_color_picker("fill.paint"));
    REQUIRE(!picker.is_gradient_enabled());
    picker.hide();
    editor.get_selection().select(
      std::vector<NodeId>({ids.m_label, ids.m_background}));
    REQUIRE(inspector.open_color_picker("fill.paint"));
    REQUIRE(picker.is_gradient_enabled());
    picker.hide();
  }

  TEST_CASE("eyedropper") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    auto close_overlays = [] {
      auto count = 0;
      for(auto widget : QApplication::topLevelWidgets()) {
        if(widget->isVisible() &&
            widget->cursor().shape() == Qt::BitmapCursor &&
            widget->cursor().hotSpot() == QPoint(2, 17)) {
          auto key =
            QKeyEvent(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
          QCoreApplication::sendEvent(widget, &key);
          ++count;
        }
      }
      return count;
    };
    REQUIRE(!inspector.open_eyedropper());
    editor.get_selection().select(ids.m_background);
    auto dropper = static_cast<QToolButton*>(nullptr);
    for(auto button : inspector.findChildren<QToolButton*>()) {
      if(button->accessibleName() == "Pick color from screen") {
        dropper = button;
      }
    }
    REQUIRE(dropper);
    auto glyph = dropper->icon().pixmap(QSize(48, 48), 1.0).toImage();
    REQUIRE(qAlpha(glyph.pixel(18, 30)) == 0);
    REQUIRE(qAlpha(glyph.pixel(33, 15)) == 255);
    REQUIRE(inspector.open_eyedropper());
    REQUIRE(close_overlays() > 0);
    REQUIRE(close_overlays() == 0);
    REQUIRE(inspector.open_color_picker("stroke.color"));
    auto& picker = inspector.get_color_picker();
    REQUIRE(inspector.open_eyedropper());
    REQUIRE(!picker.isVisible());
    REQUIRE(close_overlays() > 0);
    REQUIRE(picker.isVisible());
    picker.hide();
  }

  TEST_CASE("picker_swatches") {
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      transaction.set_picker_swatches({make_color(245, 245, 245)});
      transaction.add_swatch(ColorSwatch(generate_node_id(), "Brand",
        make_color(1, 2, 3), std::vector<GradientStop>(),
        std::vector<AssetPlacement>()));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(ids.m_background);
    REQUIRE(inspector.open_color_picker("fill.paint"));
    auto& picker = inspector.get_color_picker();
    auto find = [&] (const QString& name) {
      for(auto button : picker.findChildren<QToolButton*>()) {
        if(button->accessibleName() == name && !button->isHidden()) {
          return button;
        }
      }
      return static_cast<QToolButton*>(nullptr);
    };
    REQUIRE(find("#F5F5F5"));
    REQUIRE(!find("#010203"));
    auto add = find("Add to Assets");
    REQUIRE(add);
    REQUIRE(add->toolTip().isEmpty());
    add->click();
    auto& swatches = document.get_resources().m_picker_swatches;
    REQUIRE(swatches == std::vector{make_color(255, 0, 0),
      make_color(245, 245, 245)});
    REQUIRE(editor.get_history().get_undo_label() == "Color Swatch");
    REQUIRE(document.get_resources().m_swatches.size() == 1);
    QCoreApplication::processEvents();
    add = find("Add to Assets");
    REQUIRE(add);
    add->click();
    REQUIRE(swatches.size() == 2);
    REQUIRE(editor.undo());
    REQUIRE(swatches == std::vector{make_color(245, 245, 245)});
    picker.hide();
  }

  TEST_CASE("grid_edits") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto window = QWidget();
    auto actions = ActionRegistry(window);
    add_xd_menus(actions);
    auto grids = GridActions(actions);
    grids.set_editor(&editor);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    inspector.set_grid_actions(&grids);
    editor.get_selection().select(ids.m_artboard);
    REQUIRE(inspector.find_field("transform.lock_aspect"));
    auto visible =
      qobject_cast<QCheckBox*>(inspector.find_field("grid.visible"));
    REQUIRE(visible);
    REQUIRE(!visible->isChecked());
    visible->click();
    QCoreApplication::processEvents();
    REQUIRE(grids.get_settings().m_is_layout_visible);
    REQUIRE(editor.get_history().get_undo_label() == "Show Layout Grid");
    auto& grid = document.get(ids.m_artboard).get_artboard()->m_layout_grid;
    REQUIRE(grid);
    REQUIRE(!grid->m_is_visible);
    REQUIRE(grid->m_type == GridType::SQUARE);
    REQUIRE(get_line(inspector, "grid.columns").text() == "4");
    REQUIRE(get_line(inspector, "grid.margin_linked").text() == "36");
    enter(inspector, "grid.columns", "6");
    REQUIRE(document.get(ids.m_artboard).get_artboard()->m_layout_grid->
      m_column_count == 6);
    enter(inspector, "grid.margin_linked", "20");
    REQUIRE(document.get(ids.m_artboard).get_artboard()->m_layout_grid->
      m_margins.m_right == 20);
    REQUIRE(get_display(inspector, "grid.column_width").font().italic());
    auto use_default = static_cast<QToolButton*>(nullptr);
    for(auto button :
        inspector.find_section("grid")->findChildren<QToolButton*>()) {
      if(button->text() == "Use Default") {
        use_default = button;
      }
    }
    REQUIRE(use_default);
    REQUIRE(use_default->isEnabled());
    REQUIRE(use_default->objectName() == "joined_left");
    REQUIRE(use_default->height() == 32);
    use_default->click();
    QCoreApplication::processEvents();
    REQUIRE(document.get(ids.m_artboard).get_artboard()->m_layout_grid->
      m_column_count == 4);
    REQUIRE(get_line(inspector, "grid.margin_linked").text() == "36");
    auto scrolling =
      qobject_cast<QComboBox*>(inspector.find_field("scrolling.type"));
    REQUIRE(scrolling);
    Q_EMIT scrolling->activated(1);
    QCoreApplication::processEvents();
    REQUIRE(document.get(ids.m_artboard).get_artboard()->m_viewport_height ==
      812);
    auto type = qobject_cast<QComboBox*>(inspector.find_field("grid.type"));
    REQUIRE(type);
    REQUIRE(type->currentIndex() == 0);
    Q_EMIT type->activated(1);
    QCoreApplication::processEvents();
    REQUIRE(grids.get_settings().m_is_square_visible);
    REQUIRE(!grids.get_settings().m_is_layout_visible);
    REQUIRE(editor.get_history().get_undo_label() == "Grid Type");
    REQUIRE(get_line(inspector, "grid.size").text() == "8");
    REQUIRE(!find_property(inspector.get_properties(), "grid.columns"));
    qobject_cast<QCheckBox*>(inspector.find_field("grid.visible"))->click();
    QCoreApplication::processEvents();
    REQUIRE(!is_grid_visible(grids.get_settings()));
    REQUIRE(editor.get_history().get_undo_label() == "Hide Square Grid");
    REQUIRE(qobject_cast<QComboBox*>(
      inspector.find_field("grid.type"))->currentIndex() == 1);
    REQUIRE(!document.get(ids.m_artboard).get_artboard()->m_layout_grid->
      m_is_visible);
  }

  TEST_CASE("initial_grids") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto second = NodeId();
    auto third = NodeId();
    {
      auto artboard = Artboard();
      artboard.m_frame = Rect(600, 50, 1920, 1080);
      auto gridded = artboard;
      gridded.m_frame = Rect(2600, 50, 400, 300);
      gridded.m_layout_grid = LayoutGrid();
      gridded.m_layout_grid->m_column_count = 5;
      auto transaction = Transaction(document);
      second = transaction.append(NodeId(), make_header("Second"), artboard);
      third = transaction.append(NodeId(), make_header("Third"), gridded);
      transaction.commit();
    }
    auto editor = Editor(document);
    auto& history = editor.get_history();
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    auto get_grid = [&] (const NodeId& id) {
      return document.get(id).get_artboard()->m_layout_grid;
    };
    inspector.set_workspace(Workspace::PROTOTYPE);
    editor.get_selection().select(ids.m_artboard);
    REQUIRE(!get_grid(ids.m_artboard));
    editor.get_selection().select(std::vector{ids.m_ellipse, second});
    inspector.set_workspace(Workspace::DESIGN);
    REQUIRE(!get_grid(second));
    editor.get_selection().select(std::vector{third, ids.m_ellipse, second});
    REQUIRE(get_grid(third)->m_column_count == 5);
    auto& artboard = *document.get(second).get_artboard();
    REQUIRE(get_grid(second) == make_initial_grid(artboard));
    REQUIRE(get_grid(second)->m_column_count == 12);
    REQUIRE(!get_grid(ids.m_artboard));
    REQUIRE(!history.can_undo());
    REQUIRE(!history.is_dirty());
    inspector.set_workspace(Workspace::PROTOTYPE);
    editor.get_selection().select(ids.m_artboard);
    inspector.set_workspace(Workspace::DESIGN);
    REQUIRE(get_grid(ids.m_artboard) ==
      make_initial_grid(*document.get(ids.m_artboard).get_artboard()));
    REQUIRE(!history.can_undo());
    REQUIRE(!history.is_dirty());
  }

  TEST_CASE("typed_value_in_mode_switch") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(ids.m_background);
    inspector.show();
    inspector.activateWindow();
    auto& line = get_line(inspector, "transform.width");
    line.setFocus();
    QApplication::processEvents();
    REQUIRE(QApplication::focusWidget() == &line);
    line.selectAll();
    line.insert("150");
    REQUIRE(get_text(inspector, "transform.width") == "100");
    inspector.set_workspace(Workspace::PROTOTYPE);
    inspector.set_workspace(Workspace::DESIGN);
    REQUIRE(get_text(inspector, "transform.width") == "150");
    REQUIRE(editor.get_history().get_undo_count() == 1);
  }

  TEST_CASE("group_style") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    make_editable(inspector, editor);
    editor.get_selection().select(ids.m_card);
    REQUIRE(inspector.open_color_picker("fill.paint"));
    inspector.get_color_picker().apply_color(make_color(0, 0, 0));
    inspector.get_color_picker().hide();
    REQUIRE(document.get(ids.m_background).get_shape()->m_style.m_fill ==
      Fill(SolidFill(make_color(0, 0, 0))));
    REQUIRE(document.get(ids.m_label).get_text()->m_style.m_fill ==
      Fill(SolidFill(make_color(0, 0, 0))));
  }

  TEST_CASE("group_style_updates") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto inspector = PropertyInspector();
    inspector.set_document(&document);
    inspector.set_current(ids.m_card);
    auto recolor = [&] (Color color) {
      auto transaction = Transaction(document);
      auto shape = *document.get(ids.m_background).get_shape();
      shape.m_style.m_fill = SolidFill(color);
      transaction.replace_payload(ids.m_background, shape);
      auto text = *document.get(ids.m_label).get_text();
      text.m_style.m_fill = SolidFill(color);
      transaction.replace_payload(ids.m_label, text);
      transaction.commit();
    };
    recolor(make_color(0, 255, 0));
    REQUIRE(get_text(inspector, "fill.color") == "#00FF00");
    {
      auto transaction = Transaction(document);
      auto header = document.get(ids.m_card).m_header;
      header.m_transform = make_translation(7, 3) * header.m_transform;
      transaction.replace_header(header);
      transaction.commit();
    }
    REQUIRE(get_text(inspector, "fill.color") == "#00FF00");
    recolor(make_color(255, 0, 0));
    REQUIRE(get_text(inspector, "fill.color") == "#FF0000");
  }

  TEST_CASE("field_keys") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = make_focused_inspector(editor);
    auto window = FocusWindow(inspector);
    inspector->set_release_handler([&] {
      window.release();
    });
    auto& history = editor.get_history();
    editor.get_selection().select(ids.m_background);
    QApplication::processEvents();
    focus(*inspector, "transform.width");
    type("150");
    press(Qt::Key_Return);
    REQUIRE(get_text(*inspector, "transform.width") == "150");
    REQUIRE(window.m_canvas->hasFocus());
    REQUIRE(window.m_releases == 1);
    REQUIRE(history.get_undo_count() == 1);
    focus(*inspector, "transform.x");
    type("30");
    press(Qt::Key_Tab);
    REQUIRE(get_text(*inspector, "transform.x") == "30");
    REQUIRE(window.m_canvas->hasFocus());
    REQUIRE(window.m_releases == 2);
    REQUIRE(history.get_undo_count() == 2);
    auto& position = focus(*inspector, "transform.y");
    auto shortcut = QKeyEvent(
      QEvent::ShortcutOverride, Qt::Key_Tab, Qt::ControlModifier);
    shortcut.ignore();
    QApplication::sendEvent(&position, &shortcut);
    REQUIRE(!shortcut.isAccepted());
    REQUIRE(position.hasFocus());
    auto& opacity = focus(*inspector, "appearance.opacity");
    type("40");
    press(Qt::Key_Escape);
    REQUIRE(document.get(ids.m_background).m_header.m_opacity == 1);
    REQUIRE(opacity.text() == "100%");
    REQUIRE(window.m_canvas->hasFocus());
    REQUIRE(window.m_releases == 3);
    REQUIRE(history.get_undo_count() == 2);
    REQUIRE(editor.get_selection().get_size() == 1);
    REQUIRE(editor.get_selection().get_primary() == ids.m_background);
    focus(*inspector, "transform.height");
    type("80");
    window.m_canvas->setFocus(Qt::MouseFocusReason);
    QApplication::processEvents();
    REQUIRE(get_text(*inspector, "transform.height") == "80");
    REQUIRE(history.get_undo_count() == 3);
    editor.get_selection().select(ids.m_label);
    QApplication::processEvents();
    focus(*inspector, "text.size");
    type("20");
    press(Qt::Key_Return);
    REQUIRE(get_text(*inspector, "text.size") == "20");
    REQUIRE(window.m_canvas->hasFocus());
    focus(*inspector, "text.letter_spacing");
    type("50");
    press(Qt::Key_Tab);
    REQUIRE(get_text(*inspector, "text.letter_spacing") == "50");
    REQUIRE(window.m_canvas->hasFocus());
    REQUIRE(!window.m_zoom->hasFocus());
  }

  TEST_CASE("live_rotation") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = make_focused_inspector(editor);
    auto window = FocusWindow(inspector);
    inspector->set_release_handler([&] {
      window.release();
    });
    auto& history = editor.get_history();
    editor.get_selection().select(ids.m_background);
    QApplication::processEvents();
    enter(*inspector, "appearance.opacity", "50");
    REQUIRE(editor.undo());
    history.mark_clean();
    auto header = document.get(ids.m_background).m_header;
    auto& rotation = focus(*inspector, "transform.rotation");
    auto text = rotation.text();
    type("4");
    REQUIRE(document.get(ids.m_background).m_header.m_rotation == 4);
    type("5");
    REQUIRE(document.get(ids.m_background).m_header.m_rotation == 45);
    REQUIRE(rotation.text() == "45");
    REQUIRE(history.get_undo_count() == 0);
    REQUIRE(history.get_redo_count() == 1);
    press(Qt::Key_Escape);
    REQUIRE(document.get(ids.m_background).m_header == header);
    REQUIRE(history.get_undo_count() == 0);
    REQUIRE(history.get_redo_count() == 1);
    REQUIRE(!history.is_dirty());
    REQUIRE(rotation.text() == text);
    REQUIRE(window.m_canvas->hasFocus());
    REQUIRE(editor.redo());
    REQUIRE(document.get(ids.m_background).m_header.m_opacity == 0.5);
    REQUIRE(document.get(ids.m_background).m_header.m_rotation == 0);
    focus(*inspector, "transform.rotation");
    type("30");
    REQUIRE(document.get(ids.m_background).m_header.m_rotation == 30);
    REQUIRE(history.get_undo_count() == 1);
    press(Qt::Key_Return);
    REQUIRE(document.get(ids.m_background).m_header.m_rotation == 30);
    REQUIRE(history.get_undo_count() == 2);
    REQUIRE(history.get_redo_count() == 0);
    REQUIRE(history.get_undo_label() == "Rotate");
    REQUIRE(history.is_dirty());
    REQUIRE(window.m_canvas->hasFocus());
    focus(*inspector, "transform.rotation");
    type("60");
    window.m_canvas->setFocus(Qt::MouseFocusReason);
    QApplication::processEvents();
    REQUIRE(document.get(ids.m_background).m_header.m_rotation == 60);
    REQUIRE(history.get_undo_count() == 3);
    REQUIRE(editor.undo());
    REQUIRE(document.get(ids.m_background).m_header.m_rotation == 30);
    REQUIRE(editor.undo());
    REQUIRE(document.get(ids.m_background).m_header.m_rotation == 0);
    REQUIRE(editor.undo());
    REQUIRE(document.get(ids.m_background).m_header == header);
    editor.get_selection().select(
      std::vector<NodeId>({ids.m_background, ids.m_ellipse}));
    QApplication::processEvents();
    auto ellipse = document.get(ids.m_ellipse).m_header;
    focus(*inspector, "transform.rotation");
    type("20");
    REQUIRE(document.get(ids.m_background).m_header.m_rotation == 20);
    REQUIRE(document.get(ids.m_ellipse).m_header.m_rotation == 20);
    REQUIRE(history.get_redo_count() == 3);
    press(Qt::Key_Escape);
    REQUIRE(document.get(ids.m_background).m_header == header);
    REQUIRE(document.get(ids.m_ellipse).m_header == ellipse);
    REQUIRE(history.get_undo_count() == 0);
    REQUIRE(history.get_redo_count() == 3);
    focus(*inspector, "transform.rotation");
    type("10");
    press(Qt::Key_Tab);
    REQUIRE(document.get(ids.m_background).m_header.m_rotation == 10);
    REQUIRE(document.get(ids.m_ellipse).m_header.m_rotation == 10);
    REQUIRE(history.get_undo_count() == 1);
    REQUIRE(history.get_redo_count() == 0);
    REQUIRE(history.get_undo_label() == "Rotate");
    REQUIRE(editor.undo());
    REQUIRE(document.get(ids.m_background).m_header == header);
    REQUIRE(document.get(ids.m_ellipse).m_header == ellipse);
  }

  TEST_CASE("rebuild_focus") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto inspector = make_focused_inspector(editor);
    auto window = FocusWindow(inspector);
    inspector->set_release_handler([&] {
      window.release();
    });
    editor.get_selection().select(ids.m_background);
    QApplication::processEvents();
    focus(*inspector, "transform.width");
    editor.get_selection().select(ids.m_label);
    QApplication::processEvents();
    REQUIRE(window.m_canvas->hasFocus());
    REQUIRE(!window.m_zoom->hasFocus());
    REQUIRE(window.m_releases == 1);
  }

  TEST_CASE("font_fields") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto library = FontLibrary({RELLU_FONTS_DIRECTORY});
    auto inspector = make_focused_inspector(editor);
    inspector->set_font_families([] {
      return QStringList({"Open Sans", "Roboto", "", "Solo"});
    });
    inspector->set_font_styles([&] (const QString& family) {
      if(family == "Solo") {
        return QStringList({"Regular"});
      }
      return list_font_styles(library, family);
    });
    auto window = FocusWindow(inspector);
    inspector->set_release_handler([&] {
      window.release();
    });
    auto& history = editor.get_history();
    editor.get_selection().select(ids.m_label);
    QApplication::processEvents();
    auto family =
      qobject_cast<QComboBox*>(inspector->find_field("text.family"));
    REQUIRE(family);
    REQUIRE(family->count() == 4);
    REQUIRE(family->itemText(2) == "-");
    REQUIRE(family->maxVisibleItems() == 12);
    REQUIRE(family->view()->sizeHintForRow(0) == 41);
    REQUIRE(family->currentText() == "Roboto");
    auto style = qobject_cast<QComboBox*>(inspector->find_field("text.style"));
    REQUIRE(style);
    REQUIRE(style->isEnabled());
    REQUIRE(style->count() == 18);
    REQUIRE(style->currentText() == "Medium");
    family->setCurrentIndex(2);
    Q_EMIT family->activated(2);
    REQUIRE(family->currentText() == "Roboto");
    REQUIRE(history.get_undo_count() == 0);
    family->setFocus();
    family->lineEdit()->selectAll();
    type("o");
    REQUIRE(family->lineEdit()->text() == "Open Sans");
    REQUIRE(family->lineEdit()->selectedText() == "pen Sans");
    press(Qt::Key_Return);
    REQUIRE(get_text(*inspector, "text.family") == "Open Sans");
    REQUIRE(get_text(*inspector, "text.style") == "Regular");
    REQUIRE(window.m_canvas->hasFocus());
    REQUIRE(window.m_releases == 1);
    REQUIRE(history.get_undo_count() == 1);
    family = qobject_cast<QComboBox*>(inspector->find_field("text.family"));
    REQUIRE(family->currentText() == "Open Sans");
    family->setFocus();
    family->lineEdit()->selectAll();
    type("zz");
    press(Qt::Key_Return);
    REQUIRE(family->currentText() == "Open Sans");
    REQUIRE(history.get_undo_count() == 1);
    family->setFocus();
    family->lineEdit()->selectAll();
    type("rob");
    REQUIRE(family->lineEdit()->text() == "Roboto");
    press(Qt::Key_Escape);
    REQUIRE(family->currentText() == "Open Sans");
    REQUIRE(window.m_canvas->hasFocus());
    REQUIRE(history.get_undo_count() == 1);
    style = qobject_cast<QComboBox*>(inspector->find_field("text.style"));
    style->setFocus();
    style->lineEdit()->selectAll();
    type("b");
    press(Qt::Key_Return);
    REQUIRE(get_text(*inspector, "text.style") == "Bold");
    REQUIRE(document.get(ids.m_label).get_text()->m_runs.front().m_style.
      m_font.m_postscript_name == "OpenSans-Bold");
    REQUIRE(history.get_undo_count() == 2);
    family = qobject_cast<QComboBox*>(inspector->find_field("text.family"));
    family->setCurrentIndex(3);
    Q_EMIT family->activated(3);
    QApplication::processEvents();
    REQUIRE(get_text(*inspector, "text.family") == "Solo");
    style = qobject_cast<QComboBox*>(inspector->find_field("text.style"));
    REQUIRE(!style->isEnabled());
    REQUIRE(style->currentText() == "Bold");
  }

  TEST_CASE("missing_font") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto library = FontLibrary({RELLU_FONTS_DIRECTORY});
    auto inspector = std::unique_ptr<PropertyInspector>(
      make_focused_inspector(editor));
    auto is_installed = true;
    inspector->set_font_families([] {
      return QStringList({"Roboto"});
    });
    inspector->set_font_styles([&] (const QString& family) {
      if(!is_installed) {
        return QStringList();
      }
      return list_font_styles(library, family);
    });
    editor.get_selection().select(ids.m_label);
    QApplication::processEvents();
    auto alert = inspector->findChild<QWidget*>("missing_font");
    REQUIRE(alert);
    REQUIRE(alert->isHidden());
    REQUIRE(alert->toolTip() == "Missing Font");
    is_installed = false;
    editor.get_selection().clear();
    editor.get_selection().select(ids.m_label);
    QApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    alert = inspector->findChild<QWidget*>("missing_font");
    REQUIRE(alert);
    REQUIRE(!alert->isHidden());
  }
}
