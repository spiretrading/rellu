#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <tuple>
#include <utility>
#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QSettings>
#include <QShowEvent>
#include <QSizePolicy>
#include <QToolButton>
#include <QTimer>
#include <QToolTip>
#include <QVBoxLayout>
#include "Rellu/Commands/AlignCommands.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/ArtboardCommands.hpp"
#include "Rellu/Commands/AssetCommands.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/CompositeCommand.hpp"
#include "Rellu/Commands/HeaderCommands.hpp"
#include "Rellu/Commands/PathCommands.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/ScrollGroupCommands.hpp"
#include "Rellu/Commands/StyleCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Geometry/Matrix.hpp"
#include "Rellu/Geometry/Size.hpp"
#include "Rellu/Io/XdImporters.hpp"
#include "Rellu/Rendering/RenderPlan.hpp"
#include "Rellu/Text/FontLibrary.hpp"
#include "Rellu/Tools/CanvasCursors.hpp"
#include "Rellu/Tools/ViewFit.hpp"
#include "Rellu/Ui/CanvasFrame.hpp"
#include "Rellu/Ui/CaptionButtons.hpp"
#include "Rellu/Ui/ClipboardRenderer.hpp"
#include "Rellu/Ui/ComponentPropertyEditors.hpp"
#include "Rellu/Ui/ContextMenus.hpp"
#include "Rellu/Ui/DocumentSettings.hpp"
#include "Rellu/Ui/LastProperties.hpp"
#include "Rellu/Ui/LayoutProperties.hpp"
#include "Rellu/Ui/PropertyEditors.hpp"
#include "Rellu/Ui/TextMeasurement.hpp"
#include "Rellu/Ui/TextPropertyEditors.hpp"
#include "Rellu/Ui/Theme.hpp"
#include "Rellu/Ui/Translation.hpp"
#include "Rellu/Ui/XdAlert.hpp"
#include "Rellu/Ui/XdMenus.hpp"
#include "MainWindow.hpp"
#include "NativeFrame.hpp"

using namespace Rellu;

namespace {
  constexpr auto LEFT_PANEL_WIDTH = 1222.0 / 3;
  const auto LEFT_PANEL_WIDTH_KEY = QString("main_window/left_panel_width");
  constexpr auto MENU_ROW_HEIGHT = 32;
  constexpr auto HIT_TOLERANCE = 3.0;
  constexpr auto HIGHLIGHT_WIDTH = 2.0;
  constexpr auto MESSAGE_MARGIN = 48;
  const auto HIGHLIGHT_COLOR = QColor(0x00, 0x90, 0xE9);
  const auto FILE_FILTER = QString("Adobe XD Files (*.xd);;All Files (*)");
  const auto PASTEBOARD = QColor(0xE4, 0xE4, 0xE4);
  const auto DEFAULT_PANEL = QString("layers");
  const auto LANGUAGE_PREFIX = std::string("edit.preferences.language.");
  const auto LANGUAGE_KEY = QString("preferences/language");
  const auto LAST_PROPERTIES_KEY = QString("last_text_properties");
  const auto GROUP_DELETION_KEY =
    QString("assets/delete_nested_group_contents_dismissed");
  const auto PADDING_HINT_KEY = QString("tools/padding_hint_dismissed");
  const auto CONVERSION_KEY =
    QString("components/converted_main_dismissed");
  const auto RECENT_SEARCHES_KEY = QString("assets/recent_searches");
  const auto SORT_KEY = QString("assets/sort");
  const auto SORT_REVERSED_KEY = QString("assets/sort_reversed");
  const auto GRID_VIEW_KEY = QString("assets/grid_view");

  void load_asset_settings(AssetsPanel& panel) {
    auto settings = QSettings();
    auto sort = settings.value(SORT_KEY, static_cast<int>(AssetSort::CUSTOM));
    if(auto index = sort.toInt(); index >= 0 &&
        index <= static_cast<int>(AssetSort::MODIFIED)) {
      panel.set_sort(static_cast<AssetSort>(index));
    }
    panel.set_sort_reversed(settings.value(SORT_REVERSED_KEY, false).toBool());
    panel.set_grid_view(settings.value(GRID_VIEW_KEY, false).toBool());
  }
  const auto GUIDE_SETTINGS_KEY = QString("guides/documents");
  const auto GRID_SETTINGS_KEY = QString("grids/documents");
  const auto EXPORT_SETTINGS_KEY = QString("exports/documents");
  const auto OBSOLETE_EXPORT_GROUP = QString("export");

  QStringList list_default_font_families() {
    static auto families = list_font_families(get_default_font_library());
    return families;
  }

  QStringList list_default_font_styles(const QString& family) {
    return list_font_styles(get_default_font_library(), family);
  }

  std::int64_t get_time() {
    return QDateTime::currentDateTimeUtc().toMSecsSinceEpoch();
  }

  std::string get_recent_name(int index) {
    return "file.recent." + std::to_string(index);
  }

  std::string get_window_name(int index) {
    return "window.document." + std::to_string(index);
  }

  std::string get_nudge_label(int key) {
    if(key == Qt::Key_Left) {
      return "Nudge Left";
    } else if(key == Qt::Key_Right) {
      return "Nudge Right";
    } else if(key == Qt::Key_Up) {
      return "Nudge Up";
    } else if(key == Qt::Key_Down) {
      return "Nudge Down";
    }
    return std::string();
  }

  std::optional<Point> get_nudge_direction(int key) {
    if(key == Qt::Key_Left) {
      return Point(-1, 0);
    } else if(key == Qt::Key_Right) {
      return Point(1, 0);
    } else if(key == Qt::Key_Up) {
      return Point(0, -1);
    } else if(key == Qt::Key_Down) {
      return Point(0, 1);
    }
    return std::nullopt;
  }

  std::string get_panel_action(const std::string& panel) {
    if(panel == "assets") {
      return "view.libraries";
    } else if(panel == "layers") {
      return "view.layers";
    }
    return "view.plugins";
  }

  class HighlightOverlay : public QWidget {
    public:
      std::function<std::vector<QPolygonF> ()> m_outlines;

      explicit HighlightOverlay(QWidget* parent)
          : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setAttribute(Qt::WA_TranslucentBackground);
        hide();
      }

    protected:
      void paintEvent(QPaintEvent*) override {
        if(!m_outlines) {
          return;
        }
        auto painter = QPainter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(HIGHLIGHT_COLOR, 2 * HIGHLIGHT_WIDTH));
        painter.setBrush(Qt::NoBrush);
        for(auto& outline : m_outlines()) {
          auto path = QPainterPath();
          path.addPolygon(outline);
          path.closeSubpath();
          painter.save();
          painter.setClipPath(path);
          painter.drawPath(path);
          painter.restore();
        }
      }
  };

  class PaintOverlay : public QWidget {
    public:
      std::function<void (QPainter&)> m_paint;

      explicit PaintOverlay(QWidget* parent)
          : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setAttribute(Qt::WA_TranslucentBackground);
        hide();
      }

    protected:
      void paintEvent(QPaintEvent*) override {
        if(!m_paint) {
          return;
        }
        auto painter = QPainter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        m_paint(painter);
      }
  };

  QPixmap make_mark(double ratio) {
    auto size = 20;
    auto pixmap = QPixmap(static_cast<int>(size * ratio),
      static_cast<int>(size * ratio));
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    auto painter = QPainter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0x2B, 0x2F, 0x4A));
    painter.drawRoundedRect(QRectF(0, 0, size, size), 3, 3);
    auto font = QFont("Segoe UI");
    font.setPixelSize(11);
    font.setBold(true);
    painter.setFont(font);
    painter.setPen(QColor(0x8F, 0xD3, 0xFF));
    painter.drawText(QRectF(0, 0, size, size), Qt::AlignCenter, "Rl");
    return pixmap;
  }
}

Language Rellu::load_language() {
  auto settings = QSettings();
  return parse_language(settings.value(LANGUAGE_KEY).toString().
    toStdString()).value_or(Language::ENGLISH);
}

MainWindow::MainWindow(DocumentWindows& windows, QWidget* parent)
    : QMainWindow(parent),
      m_windows(&windows),
      m_view(new DocumentView()),
      m_menu_row(nullptr),
      m_menu_bar(nullptr),
      m_maximize(nullptr),
      m_actions(*this),
      m_app_bar(new AppBar()),
      m_toolbar(new Toolbar(make_xd_tools(), make_xd_panels())),
      m_left_panel(new PaneFrame()),
      m_canvas_frame(nullptr),
      m_assets(new AssetsPanel()),
      m_layers(new LayersPanel()),
      m_plugins(new PluginsPanel()),
      m_inspector(new PropertyInspector()),
      m_prototype_inspector(new PrototypeInspector()),
      m_presets(new ArtboardPresetsPanel(m_inspector)),
      m_preview(nullptr),
      m_inspector_frame(new QWidget()),
      m_recent_count(0),
      m_window_count(0),
      m_measurer(make_text_measurer(get_default_font_library())),
      m_highlight(nullptr),
      m_gradient_overlay(nullptr),
      m_is_launching(false),
      m_is_restored_expanded(false),
      m_left_panel_width(LEFT_PANEL_WIDTH),
      m_pane_resizer(nullptr) {
  add_standard_commands(m_commands, m_measurer);
  add_align_commands(m_commands, m_measurer);
  add_path_commands(
    m_commands, make_text_outliner(get_default_font_library()));
  add_repeat_grid_commands(m_commands, m_measurer);
  add_scroll_group_commands(m_commands, m_measurer);
  add_component_commands(m_commands, m_measurer);
  add_header_commands(m_commands, m_measurer);
  add_asset_commands(m_commands);
  m_view->get_renderer().set_background(PASTEBOARD);
  m_view->set_conversion_handler([this] {
    auto& conversion = m_view->get_renderer().get_conversion();
    m_inspector->set_display_conversion(conversion);
    m_assets->set_display_conversion(conversion);
  });
  m_view->installEventFilter(this);
  auto highlight = new HighlightOverlay(m_view);
  highlight->m_outlines = [this] {
    return get_highlight_outlines();
  };
  m_highlight = highlight;
  auto gradient_overlay = new PaintOverlay(m_view);
  gradient_overlay->m_paint = [this] (QPainter& painter) {
    paint_gradient_editor(painter);
  };
  m_gradient_overlay = gradient_overlay;
  m_inspector->get_color_picker().installEventFilter(this);
  m_inspector->get_color_picker().set_canvas_handler(
    [this] (auto event, auto position) {
      return handle_gradient_event(event, position);
    });
  m_inspector->get_color_picker().set_key_handler([this] (const auto& event) {
    return handle_gradient_key(event);
  });
  m_inspector->get_color_picker().set_pointer_handler(
    [this] (auto position) {
      return get_gradient_pointer(position);
    });
  m_inspector->get_color_picker().set_model_handler([this] (auto model) {
    m_assets->get_color_picker().set_model(model);
  });
  m_assets->get_color_picker().set_model_handler([this] (auto model) {
    m_inspector->get_color_picker().set_model(model);
  });
  m_inspector->set_measurer(m_measurer);
  auto editors = make_standard_property_editors(m_measurer);
  add_text_property_editors(editors, get_default_font_library(), m_measurer,
    [this] () -> TextSelection* {
      if(!m_session) {
        return nullptr;
      }
      return &m_session->get_editor().get_text_selection();
    });
  add_layout_property_editors(editors, m_measurer);
  add_component_property_editors(editors);
  m_inspector->set_property_editors(std::move(editors));
  m_inspector->set_font_families(list_default_font_families);
  m_inspector->set_font_styles(list_default_font_styles);
  m_inspector->set_actions(&m_actions);
  m_layers->set_actions(&m_actions);
  m_assets->set_actions(&m_actions);
  m_layers->set_activation_handler([this] (const auto& id) {
    reveal(id);
  });
  m_toolbar->set_tool_handler([this] (const auto& name) {
    select_tool(name);
  });
  m_toolbar->set_panel_handler([this] (const auto& name) {
    show_panel(name);
  });
  m_app_bar->set_workspace_handler([this] (auto workspace) {
    set_workspace(workspace);
  });
  m_app_bar->set_zoom_handler([this] (auto zoom) {
    m_view->set_zoom(zoom);
  });
  m_app_bar->set_release_handler([this] {
    m_view->setFocus();
  });
  auto release = [this] {
    if(m_view) {
      m_view->setFocus();
    }
  };
  m_inspector->set_release_handler(release);
  m_layers->set_release_handler(release);
  auto end_editing = [this] {
    if(auto tools = m_view->get_tools()) {
      tools->cancel();
    }
  };
  m_inspector->set_edit_end_handler(end_editing);
  m_inspector->set_focus_handler([this] (const auto& path) {
    auto side = get_padding_side(path);
    if(auto tools = m_view->get_tools()) {
      tools->get_context().set_focused_padding(side);
      m_view->update();
    }
  });
  m_prototype_inspector->set_release_handler(release);
  auto bar = make_layout();
  add_xd_menus(m_actions);
  add_actions();
  add_component_actions();
  m_text_actions =
    std::make_unique<TextActions>(m_actions, get_default_font_library());
  add_asset_actions();
  m_guide_actions = std::make_unique<GuideActions>(m_actions);
  m_guide_actions->set_settings_handler([this] (const auto& settings) {
    if(auto tools = m_view->get_tools()) {
      tools->get_context().set_guide_settings(settings);
      m_view->update();
    }
    store_guide_settings();
  });
  m_grid_actions = std::make_unique<GridActions>(m_actions);
  m_grid_actions->set_settings_handler([this] (const auto& settings) {
    if(auto tools = m_view->get_tools()) {
      tools->get_context().set_grid_settings(settings);
      m_view->update();
    }
    store_grid_settings();
  });
  m_inspector->set_grid_actions(m_grid_actions.get());
  m_export_actions = std::make_unique<ExportActions>(m_actions, *this);
  m_export_actions->set_text_measurer(
    make_painted_text_measurer(get_default_font_library()));
  m_export_actions->set_edit_end_handler(end_editing);
  m_export_actions->set_path_provider([this] {
    return m_session ? m_session->get_path() : QString();
  });
  m_export_actions->set_settings_handler([this] {
    store_export_settings();
  });
  m_edit_actions->set_paste_handler([this] (const auto& data, auto is_applied) {
    return m_guide_actions->paste(data, is_applied);
  });
  m_actions.build(*bar);
  restore_settings();
  m_windows_subscription = m_windows->subscribe([this] {
    update_recent_files();
    update_window_actions();
  });
  update_window_actions();
  update_title();
  update_selection_actions();
  update_zoom();
  update_document_state();
}

MainWindow::~MainWindow() {
  detach();
  delete m_view;
  m_view = nullptr;
  m_session.reset();
}

ActionRegistry& MainWindow::get_actions() {
  return m_actions;
}

QWidget& MainWindow::get_widget() {
  return *this;
}

QString MainWindow::get_path() const {
  return m_session ? m_session->get_path() : QString();
}

QString MainWindow::get_name() const {
  return m_session ? m_session->get_name() : translate("Untitled");
}

void MainWindow::place(DocumentWindow& window) {
  auto& widget = window.get_widget();
  m_maximized_bounds.reset();
  m_is_restored_expanded = false;
  setWindowState(Qt::WindowNoState);
  if(auto normal = get_normal_bounds(widget); normal.isValid()) {
    auto ratio = widget.devicePixelRatioF();
    apply_normal_bounds(
      get_cascade_bounds(normal, ratio, get_work_area(normal)), ratio);
  } else {
    m_restored_bounds.reset();
    setGeometry(get_cascade_bounds(widget.normalGeometry(), 1));
  }
}

void MainWindow::place(const QWidget& host) {
  auto normal = get_normal_bounds(host);
  if(!normal.isValid()) {
    move(host.normalGeometry().topLeft());
    return;
  }
  auto ratio = host.devicePixelRatioF();
  auto size = m_saved_bounds ? m_saved_bounds->size() :
    get_cascade_bounds(normal, ratio).size();
  apply_normal_bounds(QRect(normal.topLeft(), size), ratio);
}

void MainWindow::apply_normal_bounds(QRect bounds, double ratio) {
  if(auto area = get_work_area(bounds); area.isValid()) {
    auto fitted = fit_window(
      Rect(bounds.x(), bounds.y(), bounds.width(), bounds.height()),
      Rect(area.x(), area.y(), area.width(), area.height()));
    bounds = QRect(static_cast<int>(fitted.m_x),
      static_cast<int>(fitted.m_y), static_cast<int>(fitted.m_width),
      static_cast<int>(fitted.m_height));
  }
  if(m_is_restored_expanded) {
    m_restored_bounds.reset();
    m_maximized_bounds = bounds;
    return;
  }
  m_restored_bounds = bounds;
  setGeometry(QRect(QPoint(static_cast<int>(std::lround(bounds.x() / ratio)),
    static_cast<int>(std::lround(bounds.y() / ratio))),
    QSize(static_cast<int>(std::lround(bounds.width() / ratio)),
      static_cast<int>(std::lround(bounds.height() / ratio)))));
}

void MainWindow::set_document(
    std::unique_ptr<Document> document, const QString& path) {
  install(std::move(document), path);
  if(path.isEmpty()) {
    auto& canvas = m_session->get_document().get_canvas();
    if(!canvas.empty()) {
      m_session->get_editor().get_selection().select(canvas.front());
    }
  } else if(!m_assets->get_missing_fonts().empty()) {
    show_panel("assets");
  }
}

void MainWindow::keep_until_drawn(std::unique_ptr<DiscardHold> hold) {
  m_view->keep_until_drawn(std::move(hold));
}

void MainWindow::set_home_handler(std::function<void ()> handler) {
  m_app_bar->set_home_handler(std::move(handler));
}

bool MainWindow::open(const QString& path) {
  return m_windows->open(path);
}

bool MainWindow::revert() {
  if(!m_session || m_session->get_path().isEmpty()) {
    return false;
  }
  auto path = m_session->get_path();
  auto box = QMessageBox(QMessageBox::Warning, "Rellu", translate("dialog",
    "Do you want to revert to the most recently saved version of the "
    "document \"%1\"?").arg(QFileInfo(path).fileName()),
    QMessageBox::NoButton, this);
  box.setInformativeText(
    translate("dialog", "Your current changes will be lost."));
  auto revert =
    box.addButton(translate("dialog", "Revert"), QMessageBox::AcceptRole);
  box.addButton(QMessageBox::Cancel)->setText(translate("dialog", "Cancel"));
  box.setDefaultButton(revert);
  box.exec();
  if(box.clickedButton() != revert) {
    return false;
  }
  QApplication::setOverrideCursor(Qt::WaitCursor);
  auto document = std::make_unique<Document>();
  DiscardHold::release_all();
  auto hold = std::make_unique<DiscardHold>();
  try {
    import_xd(std::filesystem::path(path.toStdU16String()), *document);
  } catch(const std::exception& error) {
    QApplication::restoreOverrideCursor();
    QMessageBox::critical(this, "Rellu",
      QString("Unable to open %1:\n%2").arg(path, error.what()));
    return false;
  }
  install(std::move(document), path);
  keep_until_drawn(std::move(hold));
  QApplication::restoreOverrideCursor();
  return true;
}

bool MainWindow::make_new() {
  return m_windows->make_new();
}

bool MainWindow::save() {
  if(!m_session) {
    return false;
  } else if(m_session->get_path().isEmpty()) {
    return save_as();
  }
  return save_to(m_session->get_path());
}

bool MainWindow::save_as() {
  if(!m_session) {
    return false;
  }
  auto initial = m_session->get_path();
  if(initial.isEmpty()) {
    initial = m_session->get_name() + ".xd";
  }
  auto path = QFileDialog::getSaveFileName(this, "Save As", initial,
    FILE_FILTER);
  if(path.isEmpty()) {
    return false;
  }
  path = to_xd_path(path);
  if(auto window = m_windows->find(path); window && window != this) {
    show_xd_alert(make_open_document_alert(path), this);
    return false;
  }
  return save_to(path);
}

void MainWindow::closeEvent(QCloseEvent* event) {
  if(!confirm_close()) {
    event->ignore();
    return;
  }
  store_properties();
  save_settings();
  QMainWindow::closeEvent(event);
  m_windows->remove(*this);
}

void MainWindow::changeEvent(QEvent* event) {
  QMainWindow::changeEvent(event);
  if(event->type() == QEvent::ActivationChange && isActiveWindow()) {
    m_windows->locate_recent_files();
    check_language(load_language());
    m_assets->set_group_deletion_confirmed(
      !QSettings().value(GROUP_DELETION_KEY, false).toBool());
    if(auto tools = m_view->get_tools()) {
      tools->get_context().set_padding_hint_enabled(
        !QSettings().value(PADDING_HINT_KEY, false).toBool());
    }
    m_assets->set_recent_searches(
      QSettings().value(RECENT_SEARCHES_KEY).toStringList());
    load_asset_settings(*m_assets);
  }
  if(event->type() == QEvent::WindowStateChange) {
    update_launch();
  }
  if(event->type() == QEvent::WindowStateChange && m_maximize) {
    update_maximize_tip(*m_maximize, isMaximized());
  }
}

void MainWindow::resizeEvent(QResizeEvent* event) {
  QMainWindow::resizeEvent(event);
  fit_left_panel();
}

void MainWindow::showEvent(QShowEvent* event) {
  QMainWindow::showEvent(event);
  fit_left_panel();
}

double MainWindow::get_pane_space() const {
  auto space = static_cast<double>(centralWidget()->width() -
    m_toolbar->width());
  if(m_inspector_frame->isVisible()) {
    space -= m_inspector_frame->width();
  }
  return space;
}

void MainWindow::fit_left_panel() {
  if(!centralWidget() || !isVisible() || isMinimized() ||
      !m_left_panel->isVisible()) {
    return;
  }
  set_left_panel_width(m_left_panel_width);
}

void MainWindow::set_left_panel_width(double width) {
  if(!centralWidget()) {
    return;
  }
  width = fit_pane_width(width, get_pane_space());
  if(width != m_left_panel_width) {
    m_left_panel_width = width;
    QSettings().setValue(LEFT_PANEL_WIDTH_KEY, m_left_panel_width);
  }
  apply_left_panel();
}

void MainWindow::apply_left_panel() {
  auto ratio = devicePixelRatio();
  auto width = static_cast<int>(std::lround(m_left_panel_width * ratio));
  m_left_panel->set_device_width(width);
  if(m_pane_resizer) {
    m_pane_resizer->place();
  }
  if(!m_canvas_frame) {
    return;
  }
  if(m_left_panel->isVisibleTo(this)) {
    auto origin = m_left_panel->mapTo(this, QPoint(0, 0));
    m_canvas_frame->set_leading_edge(
      static_cast<int>(std::lround(origin.x() * ratio)) + width);
  } else {
    m_canvas_frame->set_leading_edge(std::nullopt);
  }
}

void MainWindow::place_caption_buttons() {
  if(!m_menu_row) {
    return;
  }
  auto x = m_menu_row->width();
  for(auto i = m_caption_buttons.rbegin(); i != m_caption_buttons.rend();
      ++i) {
    x -= (*i)->width();
    (*i)->move(x, 0);
    (*i)->raise();
  }
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
  if(watched == m_menu_row && (event->type() == QEvent::Resize ||
      event->type() == QEvent::Show)) {
    place_caption_buttons();
  }
  if(m_view && watched == m_view) {
    if(event->type() == QEvent::Resize || event->type() == QEvent::Show) {
      update_launch();
    } else if(event->type() == QEvent::MouseButtonPress ||
        event->type() == QEvent::Wheel || event->type() == QEvent::KeyPress) {
      finish_launch();
    }
    if(event->type() == QEvent::Resize) {
      m_highlight->setGeometry(m_view->rect());
      m_gradient_overlay->setGeometry(m_view->rect());
    } else if(event->type() == QEvent::MouseButtonPress) {
      set_highlights({});
    }
    if(event->type() == QEvent::Paint) {
      update_zoom();
      if(m_highlight->isVisible()) {
        m_highlight->update();
      }
      update_gradient_editor();
    } else if(event->type() == QEvent::ContextMenu && m_session) {
      auto context = static_cast<QContextMenuEvent*>(event);
      if(!select_for_context_menu(context->pos())) {
        return true;
      }
      auto menu = make_context_menu(m_actions, ContextMenuKind::CANVAS,
        m_session->get_editor().get_selection().get_size(), this);
      menu->setAttribute(Qt::WA_DeleteOnClose);
      if(menu->isEmpty()) {
        menu->deleteLater();
      } else {
        menu->popup(context->globalPos());
      }
      return true;
    }
  }
  if(watched == &m_inspector->get_color_picker() &&
      (event->type() == QEvent::Show || event->type() == QEvent::Hide)) {
    m_gradient_handles.reset();
    QTimer::singleShot(0, this, [this] {
      update_gradient_editor();
    });
  }
  return QMainWindow::eventFilter(watched, event);
}

bool MainWindow::nativeEvent(
    const QByteArray& type, void* message, qintptr* result) {
  if(m_restored_bounds && is_showing(message)) {
    set_normal_bounds(*this, *m_restored_bounds);
    m_restored_bounds.reset();
  }
  if(m_maximize && handle_frame_event(*this, message, result,
      [this] (QPoint position) {
        return is_caption(position);
      }, MENU_ROW_HEIGHT, m_maximize)) {
    return true;
  }
  return QMainWindow::nativeEvent(type, message, result);
}

bool MainWindow::select_for_context_menu(QPoint position) {
  auto tools = m_view->get_tools();
  auto inverse = invert(m_view->get_renderer().get_view());
  if(!tools || !inverse) {
    return true;
  }
  auto& editor = m_session->get_editor();
  auto& document = m_session->get_document();
  auto& selection = editor.get_selection();
  auto location = Point(position.x(), position.y());
  auto target = tools->get_context().get_titles().find(location);
  auto background = NodeId();
  if(target.is_nil()) {
    auto hit = tools->get_hit_tester().hit(
      inverse->map(location), HIT_TOLERANCE / get_zoom(), true);
    if(!hit.is_nil() && document.get(hit).get_artboard()) {
      background = hit;
    } else if(!hit.is_nil()) {
      auto& context = editor.get_context();
      while(!context.get_container().is_nil() &&
          !is_ancestor(document, context.get_container(), hit)) {
        context.exit();
      }
      target = context.resolve(hit);
    }
  }
  if(!target.is_nil()) {
    if(!selection.contains(target)) {
      selection.select(target);
    }
    return true;
  }
  selection.clear();
  return background.is_nil();
}

bool MainWindow::is_caption(QPoint position) const {
  if(!m_menu_row || !m_menu_row->geometry().contains(position)) {
    return false;
  }
  auto local = m_menu_row->mapFrom(this, position);
  auto child = m_menu_row->childAt(local);
  if(!child) {
    return true;
  } else if(child == m_menu_bar) {
    return !m_menu_bar->actionAt(m_menu_bar->mapFrom(m_menu_row, local));
  }
  return static_cast<bool>(qobject_cast<QLabel*>(child));
}

std::optional<Rect> MainWindow::find_view_region() const {
  auto inverse = invert(m_view->get_renderer().get_view());
  if(!inverse || m_view->width() <= 0 || m_view->height() <= 0) {
    return std::nullopt;
  }
  return inverse->map(Rect(0, 0, m_view->width(), m_view->height()));
}

std::optional<MainWindow::GradientTarget>
    MainWindow::find_gradient_target() const {
  auto& picker = m_inspector->get_color_picker();
  if(!m_session || !picker.isVisible() ||
      m_inspector->get_picked_path() != "fill.paint") {
    return std::nullopt;
  }
  auto gradient = std::get_if<GradientFill>(&picker.get_fill());
  if(!gradient || !GradientHandles::is_editable(*gradient)) {
    return std::nullopt;
  }
  auto& document = m_session->get_document();
  auto& nodes = m_inspector->get_nodes();
  auto target = std::find_if(nodes.begin(), nodes.end(), [&] (const auto& id) {
    auto node = document.find(id);
    auto shape = node ? node->get_shape() : nullptr;
    return shape && !std::holds_alternative<LineShape>(shape->m_geometry);
  });
  if(target == nodes.end()) {
    return std::nullopt;
  }
  auto& id = *target;
  auto bounds =
    get_local_bounds(document, id, BoundsType::GEOMETRY, m_measurer);
  if(!bounds || !(bounds->m_width > 0) || !(bounds->m_height > 0)) {
    return std::nullopt;
  }
  auto to_view =
    m_view->get_renderer().get_view() * get_world_transform(document, id);
  if(!invert(to_view)) {
    return std::nullopt;
  }
  return GradientTarget(*gradient, GradientFrame(*bounds, to_view));
}

void MainWindow::paint_gradient_editor(QPainter& painter) {
  if(auto target = find_gradient_target()) {
    m_gradient_handles.paint(painter, target->m_fill, target->m_frame,
      m_inspector->get_color_picker().get_stop());
  }
}

bool MainWindow::handle_gradient_event(
    ColorPicker::CanvasEvent event, QPointF position) {
  if(event == ColorPicker::CanvasEvent::RELEASE) {
    m_gradient_handles.release();
    if(m_session) {
      m_session->get_editor().get_history().seal();
    }
    return true;
  }
  auto target = find_gradient_target();
  if(!target) {
    return false;
  }
  auto local = QPointF(m_view->mapFromGlobal(position.toPoint()));
  auto point = Point(local.x(), local.y());
  auto edit = GradientEdit();
  auto& editor = m_session->get_editor();
  if(event == ColorPicker::CanvasEvent::PRESS) {
    edit = m_gradient_handles.press(target->m_fill, target->m_frame, point);
    editor.get_history().seal();
  } else {
    edit = m_gradient_handles.move(target->m_fill, target->m_frame, point,
      QGuiApplication::keyboardModifiers());
    edit.m_is_handled = true;
  }
  auto& picker = m_inspector->get_color_picker();
  if(edit.m_fill) {
    editor.merge(std::make_unique<SetFillCommand>(
      m_inspector->get_nodes(), Fill(*edit.m_fill), edit.m_label));
    if(event == ColorPicker::CanvasEvent::PRESS) {
      editor.get_history().seal();
    }
    picker.set_fill(*edit.m_fill);
  }
  if(edit.m_stop) {
    picker.set_stop(*edit.m_stop);
  }
  m_gradient_overlay->update();
  return edit.m_is_handled;
}

QCursor MainWindow::get_gradient_pointer(QPointF position) const {
  auto cursor = ToolCursor();
  if(auto target = find_gradient_target()) {
    auto local = QPointF(m_view->mapFromGlobal(position.toPoint()));
    auto pointer = m_gradient_handles.get_pointer(
      target->m_fill, target->m_frame, Point(local.x(), local.y()));
    if(pointer.m_kind == GradientPointerKind::ADD) {
      cursor = ToolCursor(CursorKind::ARROW_ADD);
    } else if(pointer.m_kind == GradientPointerKind::OPEN_HAND) {
      cursor = ToolCursor(CursorKind::OPEN_HAND);
    } else if(pointer.m_kind == GradientPointerKind::CLOSED_HAND) {
      cursor = ToolCursor(CursorKind::CLOSED_HAND);
    } else if(pointer.m_kind == GradientPointerKind::ROTATE) {
      cursor = ToolCursor(CursorKind::ROTATE, pointer.m_angle);
    }
  }
  auto hot_spot = get_hot_spot(cursor);
  return QCursor(QPixmap::fromImage(draw_cursor(cursor, devicePixelRatio())),
    hot_spot.x(), hot_spot.y());
}

bool MainWindow::handle_gradient_key(const QKeyEvent& event) {
  auto target = find_gradient_target();
  if(!target) {
    return false;
  }
  auto& picker = m_inspector->get_color_picker();
  auto& editor = m_session->get_editor();
  auto direction = get_nudge_direction(event.key());
  auto edit = GradientEdit();
  if(direction && event.modifiers().testFlag(Qt::AltModifier)) {
    return true;
  } else if(direction) {
    edit = GradientHandles::nudge(target->m_fill, target->m_frame.m_bounds,
      get_zoom(), picker.get_stop(), get_gradient_nudge(*direction,
        event.modifiers().testFlag(Qt::ShiftModifier)));
  } else {
    edit = GradientHandles::press_key(target->m_fill,
      target->m_frame.m_bounds, get_zoom(), picker.get_stop(), event.key(),
      event.modifiers());
  }
  if(!edit.m_is_handled) {
    return false;
  }
  if(auto label = get_nudge_label(event.key()); !label.empty()) {
    if(edit.m_fill) {
      if(!editor.get_history().is_dirty()) {
        editor.get_history().seal();
      }
      editor.merge(std::make_unique<SetFillCommand>(
        m_inspector->get_nodes(), Fill(*edit.m_fill), std::move(label)));
      picker.set_fill(*edit.m_fill);
    }
  } else if(edit.m_fill) {
    auto commands = std::vector<std::unique_ptr<Command>>();
    commands.push_back(std::make_unique<SetFillCommand>(
      m_inspector->get_nodes(), Fill(*edit.m_fill)));
    editor.get_history().seal();
    editor.execute(
      std::make_unique<CompositeCommand>("Delete", std::move(commands)));
    editor.get_history().seal();
    picker.set_fill(*edit.m_fill);
  }
  if(edit.m_stop) {
    picker.set_stop(*edit.m_stop);
  }
  m_gradient_overlay->update();
  return true;
}

Point MainWindow::get_gradient_nudge(Point direction, bool is_large) const {
  auto& document = m_session->get_document();
  auto& editor = m_session->get_editor();
  auto& nodes = m_inspector->get_nodes();
  auto delta = direction;
  if(is_large) {
    auto artboard = editor.get_context().get_artboard();
    auto nudged = std::vector<NodeId>();
    for(auto& id : nodes) {
      if(find_artboard(document, id) == artboard) {
        nudged.push_back(id);
      }
    }
    delta = direction * 10;
    if(auto bounds = get_world_bounds(
        document, nudged, BoundsType::GEOMETRY, m_measurer)) {
      delta =
        get_large_nudge(document, artboard, bounds->get_top_left(), direction);
    }
  }
  if(auto bounds =
      get_world_bounds(document, nodes, BoundsType::GEOMETRY, m_measurer)) {
    delta = keep_on_canvas(*bounds, delta);
  }
  return delta;
}

void MainWindow::update_gradient_editor() {
  m_gradient_overlay->setGeometry(m_view->rect());
  m_gradient_overlay->setVisible(static_cast<bool>(find_gradient_target()));
  m_gradient_overlay->raise();
  m_gradient_overlay->update();
}

void MainWindow::set_highlights(std::vector<NodeId> nodes) {
  m_highlighted = std::move(nodes);
  m_highlight->setGeometry(m_view->rect());
  m_highlight->setVisible(!m_highlighted.empty());
  m_highlight->raise();
  m_highlight->update();
}

std::vector<QPolygonF> MainWindow::get_highlight_outlines() const {
  auto outlines = std::vector<QPolygonF>();
  if(!m_session) {
    return outlines;
  }
  auto& document = m_session->get_document();
  auto view = m_view->get_renderer().get_view();
  for(auto& id : m_highlighted) {
    if(!document.find(id)) {
      continue;
    }
    auto bounds =
      get_local_bounds(document, id, BoundsType::GEOMETRY, m_measurer);
    if(!bounds) {
      continue;
    }
    auto world = get_world_transform(document, id);
    auto outline = QPolygonF();
    for(auto corner : {bounds->get_top_left(),
        Point(bounds->m_x + bounds->m_width, bounds->m_y),
        Point(bounds->m_x + bounds->m_width, bounds->m_y + bounds->m_height),
        Point(bounds->m_x, bounds->m_y + bounds->m_height)}) {
      auto point = view.map(world.map(corner));
      outline.push_back(QPointF(point.m_x, point.m_y));
    }
    outlines.push_back(std::move(outline));
  }
  return outlines;
}

void MainWindow::add_asset_actions() {
  m_assets->set_highlight_handler([this] (const auto& nodes) {
    set_highlights(nodes);
  });
  m_assets->set_message_handler([this] (const auto& message) {
    show_message(message);
  });
  m_assets->set_font_styles(list_default_font_styles);
  m_assets->set_font_families(list_default_font_families);
  m_actions.set_handler("object.reveal_color", [this] {
    if(!m_session) {
      return;
    }
    auto swatches = find_used_swatches(m_session->get_document(),
      m_session->get_editor().get_selection().get_nodes());
    if(!swatches.empty()) {
      show_panel("assets");
      m_assets->reveal_assets(swatches);
    }
  });
  m_actions.set_handler("object.reveal_character_style", [this] {
    if(!m_session) {
      return;
    }
    auto styles = find_used_character_styles(m_session->get_document(),
      m_session->get_editor().get_selection().get_nodes());
    if(!styles.empty()) {
      show_panel("assets");
      m_assets->reveal_assets(styles);
    }
  });
  m_actions.set_validator("object.reveal_color", [this] {
    auto count = std::size_t(0);
    if(m_session) {
      count = find_used_swatches(m_session->get_document(),
        m_session->get_editor().get_selection().get_nodes()).size();
    }
    auto& action = m_actions.get("object.reveal_color");
    m_actions.set_enabled("object.reveal_color",
      count != 0 && m_toolbar->get_panel() == "assets");
    action.setProperty("context_text", translate("menu",
      count > 1 ? "Reveal Colors in Assets" : "Reveal Color in Assets"));
  });
  m_actions.set_validator("object.reveal_character_style", [this] {
    auto count = std::size_t(0);
    if(m_session) {
      count = find_used_character_styles(m_session->get_document(),
        m_session->get_editor().get_selection().get_nodes()).size();
    }
    auto& action = m_actions.get("object.reveal_character_style");
    m_actions.set_enabled("object.reveal_character_style",
      count != 0 && m_toolbar->get_panel() == "assets");
    action.setProperty("context_text", translate("menu",
      count > 1 ? "Reveal Character Styles in Assets" :
        "Reveal Character Style in Assets"));
  });
}

QMenuBar* MainWindow::make_layout() {
  auto menu_row = new QWidget();
  menu_row->setObjectName("menu_row");
  menu_row->setAttribute(Qt::WA_StyledBackground);
  menu_row->setFixedHeight(MENU_ROW_HEIGHT);
  menu_row->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  menu_row->installEventFilter(this);
  auto menu_layout = new QHBoxLayout(menu_row);
  menu_layout->setSizeConstraint(QLayout::SetNoConstraint);
  menu_layout->setContentsMargins(15, 0, 0, 0);
  menu_layout->setSpacing(14);
  auto mark = new QLabel();
  mark->setPixmap(make_mark(devicePixelRatioF()));
  mark->setToolTip("Rellu");
  menu_layout->addWidget(mark);
  auto bar = new QMenuBar();
  bar->setNativeMenuBar(false);
  bar->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
  menu_layout->addWidget(bar);
  menu_layout->addStretch(1);
  m_menu_row = menu_row;
  m_menu_bar = bar;
  if(is_custom_frame_supported()) {
    menu_layout->setSpacing(0);
    menu_layout->insertSpacing(1, 14);
    auto buttons = make_caption_buttons(*this, *menu_row);
    m_caption_buttons.assign(buttons.begin(), buttons.end());
    m_maximize = buttons[1];
    enable_custom_frame(*this);
  }
  setMenuWidget(menu_row);
  auto central = new QWidget();
  central->setObjectName("central");
  central->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
  auto layout = new QVBoxLayout(central);
  layout->setSizeConstraint(QLayout::SetNoConstraint);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  layout->addWidget(m_app_bar);
  auto body = new QWidget();
  auto body_layout = new QHBoxLayout(body);
  body_layout->setSizeConstraint(QLayout::SetNoConstraint);
  body_layout->setContentsMargins(0, 0, 0, 0);
  body_layout->setSpacing(0);
  body_layout->addWidget(m_toolbar);
  m_left_panel->setObjectName("left_panel");
  apply_left_panel();
  m_left_panel->addWidget(m_assets);
  m_left_panel->addWidget(m_layers);
  m_left_panel->addWidget(m_plugins);
  body_layout->addWidget(m_left_panel);
  m_pane_resizer = new PaneResizer(*m_left_panel, this);
  m_pane_resizer->set_width_handler([this] (auto width) {
    set_left_panel_width(width);
  });
  m_pane_resizer->set_width_provider([this] {
    return m_left_panel_width;
  });
  m_canvas_frame = new CanvasFrame(*m_view);
  body_layout->addWidget(m_canvas_frame, 1);
  m_inspector_frame->setObjectName("inspector_frame");
  m_inspector_frame->setAttribute(Qt::WA_StyledBackground);
  m_inspector_frame->setFixedWidth(PropertyInspector::WIDTH);
  auto inspector_layout = new QVBoxLayout(m_inspector_frame);
  inspector_layout->setContentsMargins(2, 0, 0, 0);
  inspector_layout->addWidget(m_inspector);
  inspector_layout->addWidget(m_prototype_inspector);
  m_prototype_inspector->hide();
  m_prototype_inspector->set_fixed_position_factory(
    [] (const NodeId& node, bool is_fixed) {
      return std::make_unique<SetFixedPositionCommand>(
        std::vector<NodeId>({node}), is_fixed);
    });
  body_layout->addWidget(m_inspector_frame);
  layout->addWidget(body, 1);
  setCentralWidget(central);
  apply_left_panel();
  m_banners = std::make_unique<BannerHost>(*central);
  return bar;
}

void MainWindow::add_actions() {
  m_actions.set_handler("file.new", [this] { make_new(); });
  m_actions.set_handler("file.open", [this] { prompt_open(); });
  m_actions.set_handler("file.open_local", [this] { prompt_open(); });
  m_actions.set_handler("file.close", [this] { close(); });
  m_actions.set_handler("file.save", [this] { save(); });
  m_actions.set_handler("file.save_as", [this] { save_as(); });
  m_actions.set_handler("file.save_as_local", [this] { save_as(); });
  m_actions.set_handler("file.revert", [this] { revert(); });
  m_edit_actions = std::make_unique<EditActions>(m_actions, m_commands);
  m_edit_actions->set_text_measurer(m_measurer);
  m_edit_actions->set_text_layout(
    make_xd_text_layout(get_default_font_library()));
  m_edit_actions->set_image_renderer(
    [renderer = std::make_shared<ClipboardRenderer>()] (
        const auto& document, const auto& nodes, const auto& bounds) {
      return renderer->render(document, nodes, bounds);
    });
  m_edit_actions->set_source_provider([this] {
    auto source = XdClipboardSource();
    if(m_session) {
      source.m_id = m_session->get_instance();
      source.m_path =
        QDir::toNativeSeparators(m_session->get_path()).toStdString();
    }
    return source;
  });
  auto view_provider = [this] {
    return find_view_region();
  };
  m_edit_actions->set_view_provider(view_provider);
  m_presets->set_view_provider(view_provider);
  m_presets->hide();
  m_edit_actions->set_reveal_handler([this] (const auto& region) {
    show_region(region);
  });
  m_presets->set_reveal_handler([this] (const auto& region) {
    reveal_artboard(region);
  });
  m_edit_actions->set_error_handler([this] (const auto& message) {
    QMessageBox::warning(this, "Rellu", message);
  });
  if(!QSettings().value(CONVERSION_KEY, false).toBool()) {
    m_edit_actions->set_conversion_handler([this] (const auto& message) {
      QSettings().setValue(CONVERSION_KEY, true);
      m_banners->show(message);
    });
  }
  m_edit_actions->set_notice_handler([this] (const auto& message) {
    m_banners->show(message);
  });
  m_edit_actions->set_file_chooser([this] {
    return choose_import_files(this);
  });
  m_edit_actions->set_image_chooser([this] {
    return choose_image_file(this);
  });
  m_edit_actions->set_alert_handler([this] (const auto& content) {
    return show_xd_alert(content, this);
  });
  m_actions.set_handler("edit.rename", [this] {
    if(!m_session) {
      return;
    }
    auto& primary = m_session->get_editor().get_selection().get_primary();
    if(primary.is_nil()) {
      return;
    }
    show_panel("layers");
    m_layers->rename(primary);
  });
  auto& zoom_in = m_actions.get("view.zoom_in");
  zoom_in.setShortcuts({QKeySequence("Ctrl++"), QKeySequence("Ctrl+=")});
  m_actions.set_handler("view.zoom_in", [this] {
    m_view->zoom_in();
  });
  m_actions.set_handler("view.zoom_out", [this] {
    m_view->zoom_out();
  });
  m_actions.set_handler("view.zoom_actual", [this] { m_view->set_zoom(1); });
  m_actions.set_handler("view.zoom_double", [this] { m_view->set_zoom(2); });
  m_actions.set_handler("view.zoom_selection", [this] {
    zoom_to_selection();
  });
  m_actions.set_validator("view.zoom_selection", [this] {
    m_actions.set_enabled("view.zoom_selection", m_session &&
      (!m_session->get_editor().get_selection().is_empty() ||
        !m_session->get_editor().get_context().get_artboard().is_nil()));
  });
  m_actions.set_handler("view.zoom_fit", [this] { m_view->fit(); });
  for(auto panel : {"assets", "layers", "plugins"}) {
    auto name = std::string(panel);
    m_actions.set_handler(get_panel_action(name), [this, name] {
      if(m_toolbar->get_panel() == name) {
        show_panel("");
      } else {
        show_panel(name);
      }
    });
  }
  m_actions.set_handler("window.preview", [this] { toggle_preview(); });
  for(auto language : LANGUAGES) {
    m_actions.set_handler(LANGUAGE_PREFIX + std::string(get_code(language)),
      [this, language] {
        choose_language(language);
      });
  }
  for(auto button : m_app_bar->findChildren<QToolButton*>()) {
    if(button->accessibleName() == translate("app_bar", "Desktop Preview")) {
      button->setEnabled(true);
      connect(button, &QToolButton::clicked, this, [this] {
        m_actions.get("window.preview").trigger();
      });
    }
  }
  for(auto& [name, shortcut, workspace] : std::to_array<
      std::tuple<const char*, const char*, Workspace>>({
        std::tuple("mode.design", "Alt+1", Workspace::DESIGN),
        std::tuple("mode.prototype", "Alt+2", Workspace::PROTOTYPE),
        std::tuple("mode.share", "Alt+3", Workspace::SHARE)})) {
    m_actions.add(ActionDefinition(
      name, QString(), QKeySequence(shortcut), "", "modes"));
    m_actions.set_handler(name, [this, mode = workspace] {
      set_workspace(mode);
    });
  }
  m_actions.add(ActionDefinition(
    "mode.next", QString(), QKeySequence("Ctrl+Tab"), "", "modes"));
  m_actions.set_handler("mode.next", [this] {
    set_workspace(get_next_workspace(m_app_bar->get_workspace()));
  });
  m_actions.add(ActionDefinition(
    "edit.eyedropper", QString(), QKeySequence(Qt::Key_I), "", "canvas"));
  m_actions.set_handler("edit.eyedropper", [this] {
    if(m_inspector->isVisible()) {
      m_inspector->open_eyedropper();
    }
  });
  add_tool_actions();
}

void MainWindow::add_component_actions() {
  m_component_actions =
    std::make_unique<ComponentActions>(m_actions, m_measurer);
  m_component_actions->set_view_provider([this] {
    return find_view_region();
  });
  m_component_actions->set_reveal_handler([this] (const auto& id) {
    if(auto bounds = get_world_bounds(m_session->get_document(), id,
        BoundsType::GEOMETRY, m_measurer)) {
      show_region(*bounds);
    }
  });
  m_component_actions->set_component_handler([this] (const auto& ids) {
    show_panel("assets");
    m_assets->reveal(ids);
  });
  m_assets->set_thumbnailer([this] (const auto& document,
      const auto& component, int size) {
    return m_thumbnails.render(document, component, size);
  });
  m_assets->set_main_component_handler([this] (const auto& component) {
    m_component_actions->edit_main_component(component);
  });
  m_assets->set_group_deletion_confirmed(
    !QSettings().value(GROUP_DELETION_KEY, false).toBool());
  m_assets->set_recent_searches(
    QSettings().value(RECENT_SEARCHES_KEY).toStringList());
  m_assets->set_recent_search_handler([] (const QStringList& searches) {
    QSettings().setValue(RECENT_SEARCHES_KEY, searches);
  });
  load_asset_settings(*m_assets);
  m_assets->set_view_handler([] (bool is_grid) {
    QSettings().setValue(GRID_VIEW_KEY, is_grid);
  });
  m_assets->set_sort_handler([] (AssetSort sort, bool is_reversed) {
    auto settings = QSettings();
    settings.setValue(SORT_KEY, static_cast<int>(sort));
    settings.setValue(SORT_REVERSED_KEY, is_reversed);
  });
  m_assets->set_confirmation_handler([this] (const QString& title,
      const QString& message, const QString& ok, const QString& cancel,
      const QString& dismissal) {
    auto box = QMessageBox(QMessageBox::Warning, title, message,
      QMessageBox::NoButton, this);
    auto accept = box.addButton(ok, QMessageBox::AcceptRole);
    box.addButton(QMessageBox::Cancel)->setText(cancel);
    box.setDefaultButton(accept);
    auto check = static_cast<QCheckBox*>(nullptr);
    if(!dismissal.isEmpty()) {
      check = new QCheckBox(dismissal);
      box.setCheckBox(check);
    }
    box.exec();
    auto answer = AssetConfirmation();
    answer.m_is_accepted = box.clickedButton() == accept;
    answer.m_is_dismissed =
      answer.m_is_accepted && check && check->isChecked();
    if(answer.m_is_dismissed) {
      QSettings().setValue(GROUP_DELETION_KEY, true);
    }
    return answer;
  });
  m_component_drop = std::make_unique<ComponentDrop>(*m_view);
  m_file_drop = std::make_unique<FileDrop>(*m_view);
  m_file_drop->set_failure_handler([this] (const auto& failures) {
    show_xd_alert(make_import_alert(failures), this);
  });
}

void MainWindow::add_tool_actions() {
  for(auto& tool : m_toolbar->get_tools()) {
    auto name = "tool." + tool.m_name;
    m_actions.add(
      ActionDefinition(name, tool.m_label, tool.m_shortcut, "", "tools"));
    m_actions.set_handler(name, [this, tool = tool.m_name] {
      select_tool(tool);
    });
  }
}

void MainWindow::select_tool(const std::string& name) {
  auto tool = name;
  if(tool == "select" && m_app_bar->get_workspace() == Workspace::PROTOTYPE) {
    tool = "prototype";
  }
  if(auto tools = m_view->get_tools(); tools && tools->has_tool(tool)) {
    tools->set_tool(tool);
  }
  update_tool();
}

void MainWindow::update_tool() {
  if(auto tools = m_view->get_tools()) {
    if(auto& name = tools->get_tool_name();
        name == "prototype" || name == "path_edit" || name == "image_edit") {
      m_toolbar->set_tool("select");
    } else {
      m_toolbar->set_tool(tools->get_tool_name());
    }
  }
  update_presets();
}

void MainWindow::show_panel(const std::string& name) {
  auto panel = name;
  if(m_app_bar->get_workspace() == Workspace::SHARE) {
    panel.clear();
  }
  m_toolbar->set_panel(name);
  if(name == "assets") {
    m_left_panel->setCurrentWidget(m_assets);
  } else if(name == "layers") {
    m_left_panel->setCurrentWidget(m_layers);
  } else if(name == "plugins") {
    m_left_panel->setCurrentWidget(m_plugins);
  }
  m_left_panel->setVisible(!panel.empty());
  fit_left_panel();
  apply_left_panel();
  for(auto candidate : {"assets", "layers", "plugins"}) {
    m_actions.get(get_panel_action(candidate)).setChecked(
      m_toolbar->get_panel() == candidate);
  }
}

void MainWindow::set_workspace(Workspace workspace) {
  m_app_bar->set_workspace(workspace);
  for(auto& tool : m_toolbar->get_tools()) {
    m_toolbar->set_tool_visible(tool.m_name, workspace == Workspace::DESIGN ||
      tool.m_name == "select" || tool.m_name == "zoom");
  }
  if(workspace != Workspace::DESIGN && m_toolbar->get_tool() != "zoom") {
    select_tool("select");
  } else if(auto tools = m_view->get_tools();
      tools && tools->get_tool_name() == "prototype") {
    select_tool("select");
  }
  update_document_actions(m_actions, workspace, static_cast<bool>(m_session));
  m_inspector->set_workspace(workspace);
  if(m_session) {
    m_session->get_editor().get_context().set_prototyping(
      workspace == Workspace::PROTOTYPE);
  }
  m_edit_actions->set_workspace(workspace);
  m_guide_actions->set_workspace(workspace);
  m_grid_actions->set_workspace(workspace);
  update_presets();
  m_inspector->setVisible(workspace != Workspace::PROTOTYPE);
  m_prototype_inspector->setVisible(workspace == Workspace::PROTOTYPE);
  show_panel(m_toolbar->get_panel());
}

void MainWindow::toggle_preview() {
  auto& action = m_actions.get("window.preview");
  if(m_preview && m_preview->isVisible()) {
    m_preview->close();
    action.setChecked(false);
    return;
  }
  auto start = NodeId();
  if(m_session) {
    start =
      find_preview_start(m_session->get_document(), get_preview_focus());
  }
  if(!m_session) {
    action.setChecked(false);
    return;
  }
  if(!m_preview) {
    m_preview = new PreviewWindow(this);
    m_preview->addAction(&action);
    m_preview->set_close_handler([this] {
      m_actions.get("window.preview").setChecked(false);
    });
    m_preview->set_activation_handler([this] (bool is_active) {
      handle_preview_activation(is_active);
    });
  }
  if(start.is_nil()) {
    m_preview->show_empty();
  } else {
    m_preview->setWindowTitle(
      translate("preview", "Preview : ") + m_session->get_name());
    m_preview->play(m_session->get_document(), start);
  }
  m_preview->show();
  m_preview->raise();
  m_preview->activateWindow();
  action.setChecked(true);
}

std::vector<NodeId> MainWindow::get_preview_focus() const {
  if(!m_session) {
    return {};
  }
  auto& editor = m_session->get_editor();
  auto focus = editor.get_selection().get_nodes();
  if(auto& artboard = editor.get_context().get_artboard();
      !artboard.is_nil()) {
    focus.push_back(artboard);
  }
  return focus;
}

void MainWindow::handle_preview_activation(bool is_active) {
  if(!m_session || !m_preview || !m_preview->isVisible()) {
    m_preview_focus.reset();
    return;
  }
  auto& document = m_session->get_document();
  auto artboard = m_session->get_editor().get_context().get_artboard();
  if(!is_active) {
    m_preview_focus = artboard;
    return;
  }
  auto previous = std::exchange(m_preview_focus, std::nullopt);
  if(previous && *previous != artboard) {
    auto start = find_preview_start(document, get_preview_focus());
    if(!start.is_nil()) {
      m_preview->setWindowTitle(
        translate("preview", "Preview : ") + m_session->get_name());
      m_preview->play(document, start);
    }
  }
}

void MainWindow::restore_settings() {
  auto settings = QSettings();
  update_recent_files();
  m_left_panel_width = std::max(settings.value(LEFT_PANEL_WIDTH_KEY,
    LEFT_PANEL_WIDTH).toDouble(), 0.0);
  apply_left_panel();
  if(!restoreGeometry(settings.value("main_window/geometry").toByteArray())) {
    if(auto screen = this->screen()) {
      auto area = screen->availableGeometry();
      auto geometry = center_window(Size(1600, 960),
        Rect(area.x(), area.y(), area.width(), area.height()));
      setGeometry(static_cast<int>(geometry.m_x),
        static_cast<int>(geometry.m_y), static_cast<int>(geometry.m_width),
        static_cast<int>(geometry.m_height));
    } else {
      resize(1600, 960);
    }
  } else if(auto saved = settings.value("main_window/bounds").toRect();
      saved.isValid()) {
    if(auto area = get_work_area(saved); area.isValid()) {
      auto bounds = fit_window(
        Rect(saved.x(), saved.y(), saved.width(), saved.height()),
        Rect(area.x(), area.y(), area.width(), area.height()));
      auto normal = QRect(static_cast<int>(bounds.m_x),
        static_cast<int>(bounds.m_y), static_cast<int>(bounds.m_width),
        static_cast<int>(bounds.m_height));
      m_saved_bounds = normal;
      if(windowState() & (Qt::WindowMaximized | Qt::WindowFullScreen)) {
        m_maximized_bounds = normal;
        QTimer::singleShot(0, this, [this] {
          if(m_maximized_bounds) {
            set_normal_bounds(*this, *m_maximized_bounds);
            m_maximized_bounds.reset();
          }
        });
      } else {
        m_restored_bounds = normal;
      }
    }
  }
  m_is_restored_expanded = static_cast<bool>(
    windowState() & (Qt::WindowMaximized | Qt::WindowFullScreen));
  m_is_launching = true;
  m_view->set_fit_held(true);
  show_panel(settings.value("main_window/panel", DEFAULT_PANEL).toString().
    toStdString());
  check_language(load_language());
}

void MainWindow::update_launch() {
  if(!m_is_launching || !isVisible()) {
    return;
  }
  auto state = windowState();
  auto area = QRect();
  if(auto screen = this->screen()) {
    area = state & Qt::WindowFullScreen ? screen->geometry() :
      screen->availableGeometry();
  }
  auto frame = frameGeometry();
  if(is_settled(m_is_restored_expanded,
      static_cast<bool>(state & (Qt::WindowMaximized | Qt::WindowFullScreen)),
      Size(frame.width(), frame.height()), Size(area.width(), area.height()))) {
    QTimer::singleShot(0, this, [this] {
      finish_launch();
    });
  }
}

void MainWindow::finish_launch() {
  if(m_is_launching) {
    m_is_launching = false;
    m_view->set_fit_held(false);
  }
}

void MainWindow::check_language(Language language) {
  for(auto candidate : LANGUAGES) {
    m_actions.get(LANGUAGE_PREFIX + std::string(get_code(candidate))).
      setChecked(candidate == language);
  }
}

void MainWindow::choose_language(Language language) {
  auto previous = load_language();
  check_language(language);
  if(language == previous) {
    return;
  }
  auto settings = QSettings();
  auto code = get_code(language);
  settings.setValue(LANGUAGE_KEY,
    QString::fromUtf8(code.data(), static_cast<qsizetype>(code.size())));
  auto message = localize("message",
    "You must restart Rellu to apply the language change.", language);
  show_message(QString::fromUtf8(
    message.data(), static_cast<qsizetype>(message.size())));
}

void MainWindow::show_message(const QString& message) {
  QToolTip::showText(m_view->mapToGlobal(QPoint(m_view->width() / 2,
    m_view->height() - MESSAGE_MARGIN)), message, m_view);
}

void MainWindow::restore_properties() {
  m_inspector->get_color_picker().set_model(ColorModel::HEX);
  m_assets->get_color_picker().set_model(ColorModel::HEX);
  if(!m_session || m_session->get_id().empty()) {
    return;
  }
  auto settings = QSettings();
  if(auto properties = find_last_properties(
      settings.value(LAST_PROPERTIES_KEY).toByteArray(),
      m_session->get_id())) {
    apply_properties(*properties);
  }
}

LastProperties MainWindow::get_properties() const {
  auto& selection = m_session->get_editor().get_text_selection();
  auto properties = LastProperties();
  properties.m_text = LastTextProperties(selection.get_last_style(),
    selection.get_last_paragraph_style(), selection.is_last_fill_enabled(),
    selection.get_last_border());
  properties.m_color_model = m_inspector->get_color_picker().get_model();
  return properties;
}

void MainWindow::apply_properties(const LastProperties& properties) {
  auto& selection = m_session->get_editor().get_text_selection();
  if(auto& text = properties.m_text) {
    selection.set_last_style(text->m_style, text->m_paragraph);
    selection.set_last_appearance(text->m_is_fill_enabled, text->m_border);
  }
  m_inspector->get_color_picker().set_model(properties.m_color_model);
  m_assets->get_color_picker().set_model(properties.m_color_model);
}

void MainWindow::store_properties() {
  if(!m_session || m_session->get_id().empty()) {
    return;
  }
  auto settings = QSettings();
  settings.setValue(LAST_PROPERTIES_KEY, record_last_properties(
    settings.value(LAST_PROPERTIES_KEY).toByteArray(), m_session->get_id(),
    get_properties(), QDateTime::currentDateTimeUtc()));
}

void MainWindow::change_properties_id() {
  auto properties = get_properties();
  auto settings = QSettings();
  settings.setValue(LAST_PROPERTIES_KEY, change_last_properties_id(
    settings.value(LAST_PROPERTIES_KEY).toByteArray(), m_session->get_id(),
    properties, QDateTime::currentDateTimeUtc()));
  apply_properties(properties);
}

void MainWindow::load_document_settings(
    GuideSettings guides, GridSettings grids) {
  if(m_session && !m_session->get_id().empty()) {
    auto& id = m_session->get_id();
    auto settings = QSettings();
    auto time = get_time();
    for(auto& key : {GUIDE_SETTINGS_KEY, GRID_SETTINGS_KEY}) {
      settings.setValue(key, purge_document_settings(
        settings.value(key).toByteArray(), id, time));
    }
    if(auto recorded = find_guide_settings(
        settings.value(GUIDE_SETTINGS_KEY).toByteArray(), id)) {
      guides = *recorded;
    }
    if(auto recorded = find_grid_settings(
        settings.value(GRID_SETTINGS_KEY).toByteArray(), id, grids)) {
      grids = *recorded;
    }
  }
  m_guide_actions->set_settings(guides);
  m_grid_actions->set_settings(grids);
  store_guide_settings();
  store_grid_settings();
}

void MainWindow::load_export_settings() {
  auto settings = QSettings();
  settings.remove(OBSOLETE_EXPORT_GROUP);
  auto restored = ExportSettings();
  if(m_session && !m_session->get_path().isEmpty() &&
      !m_session->get_id().empty()) {
    auto& id = m_session->get_id();
    auto store = purge_document_settings(
      settings.value(EXPORT_SETTINGS_KEY).toByteArray(), id, get_time());
    settings.setValue(EXPORT_SETTINGS_KEY, store);
    if(auto recorded = find_export_settings(store, id)) {
      restored = *recorded;
    }
  }
  m_export_actions->set_settings(restored);
}

void MainWindow::store_export_settings() const {
  if(!m_export_actions || !m_session || m_session->get_path().isEmpty() ||
      m_session->get_id().empty()) {
    return;
  }
  auto settings = QSettings();
  settings.setValue(EXPORT_SETTINGS_KEY, record_export_settings(
    settings.value(EXPORT_SETTINGS_KEY).toByteArray(), m_session->get_id(),
    m_export_actions->get_settings(), get_time()));
}

void MainWindow::store_guide_settings() const {
  if(!m_guide_actions || !m_session || m_session->get_id().empty()) {
    return;
  }
  auto settings = QSettings();
  settings.setValue(GUIDE_SETTINGS_KEY, record_guide_settings(
    settings.value(GUIDE_SETTINGS_KEY).toByteArray(), m_session->get_id(),
    m_guide_actions->get_settings(), get_time()));
}

void MainWindow::store_grid_settings() const {
  if(!m_grid_actions || !m_session || m_session->get_id().empty()) {
    return;
  }
  auto settings = QSettings();
  settings.setValue(GRID_SETTINGS_KEY, record_grid_settings(
    settings.value(GRID_SETTINGS_KEY).toByteArray(), m_session->get_id(),
    m_grid_actions->get_settings(), get_time()));
}

void MainWindow::save_settings() const {
  auto settings = QSettings();
  settings.setValue("main_window/geometry", saveGeometry());
  if(auto bounds = get_normal_bounds(*this); bounds.isValid()) {
    settings.setValue("main_window/bounds", bounds);
  }
  settings.setValue("main_window/panel",
    QString::fromStdString(m_toolbar->get_panel()));
}

void MainWindow::update_recent_files() {
  for(auto i = 0; i != m_recent_count; ++i) {
    m_actions.remove(get_recent_name(i));
  }
  m_actions.remove("file.recent.clear");
  auto& paths = m_windows->get_recent_files();
  m_recent_count = static_cast<int>(paths.size());
  for(auto i = 0; i != m_recent_count; ++i) {
    auto path = paths[i];
    auto name = get_recent_name(i);
    auto text = QFileInfo(path).fileName().replace("&", "&&");
    auto& action = m_actions.add(ActionDefinition(
      name, text, QKeySequence(), "file.recent", "files"));
    action.setToolTip(path);
    action.setStatusTip(path);
    m_actions.set_handler(name, [this, path] { open(path); });
  }
  m_actions.add(ActionDefinition("file.recent.clear",
    translate("menu", "Clear Menu"), QKeySequence(), "file.recent", "clear"));
  m_actions.set_handler("file.recent.clear", [this] {
    m_windows->clear_recent_files();
  });
  m_actions.set_enabled("file.recent.clear", !paths.isEmpty());
}

void MainWindow::update_window_actions() {
  for(auto i = 0; i != m_window_count; ++i) {
    m_actions.remove(get_window_name(i));
  }
  auto windows = m_windows->get_menu_windows(*this);
  m_window_count = static_cast<int>(windows.size());
  for(auto i = 0; i != m_window_count; ++i) {
    auto window = windows[i];
    auto name = get_window_name(i);
    auto& action = m_actions.add(ActionDefinition(name,
      window->get_name().replace("&", "&&"), QKeySequence(), "window",
      "documents", true));
    action.setChecked(window == this);
    m_actions.set_handler(name, [this, window, name] {
      m_actions.get(name).setChecked(window == this);
      m_windows->activate(*window);
    });
  }
}

void MainWindow::prompt_open() {
  auto path = QFileDialog::getOpenFileName(this, "Open", QString(),
    FILE_FILTER);
  if(!path.isEmpty()) {
    open(path);
  }
}

bool MainWindow::save_to(const QString& path) {
  QApplication::setOverrideCursor(Qt::WaitCursor);
  auto id = m_session->get_id();
  try {
    m_session->save(path);
  } catch(const std::exception& error) {
    QApplication::restoreOverrideCursor();
    QMessageBox::critical(this, "Rellu",
      QString("Unable to save %1:\n%2").arg(path, error.what()));
    return false;
  }
  QApplication::restoreOverrideCursor();
  m_windows->add_recent_file(path);
  save_settings();
  update_title();
  m_windows->update();
  if(m_session->get_id() == id) {
    store_properties();
  } else {
    change_properties_id();
    load_document_settings(
      m_guide_actions->get_settings(), m_grid_actions->get_settings());
  }
  store_export_settings();
  return true;
}

bool MainWindow::confirm_close() {
  if(!m_session) {
    return true;
  }
  return resolve_unsaved_changes(*m_session, [this] {
    return prompt_unsaved();
  }, [this] {
    return save();
  });
}

UnsavedChoice MainWindow::prompt_unsaved() {
  auto choice = show_xd_alert(make_unsaved_alert(m_session->get_name()), this);
  if(choice == 0) {
    return UnsavedChoice::SAVE;
  } else if(choice == 1) {
    return UnsavedChoice::DISCARD;
  }
  return UnsavedChoice::CANCEL;
}

void MainWindow::install(
    std::unique_ptr<Document> document, const QString& path) {
  auto session = std::make_unique<DocumentSession>(
    *document, path, make_xd_text_layout(get_default_font_library()));
  if(path.isEmpty() && m_windows) {
    session->set_untitled_name(m_windows->make_untitled_name());
  }
  detach();
  m_view->set_editor(&session->get_editor());
  m_view->set_document(std::move(document));
  m_session = std::move(session);
  restore_properties();
  auto& editor = m_session->get_editor();
  editor.get_history().set_text_measurer(m_measurer);
  editor.get_history().set_text_outliner(
    make_text_outliner(get_default_font_library()));
  editor.get_context().set_prototyping(
    m_app_bar->get_workspace() == Workspace::PROTOTYPE);
  m_layers->set_editor(&editor);
  m_assets->set_editor(&editor);
  m_inspector->set_editor(&editor);
  m_prototype_inspector->set_editor(&editor);
  m_presets->set_editor(&editor);
  m_edit_actions->set_editor(&editor);
  m_component_actions->set_editor(&editor);
  m_text_actions->set_editor(&editor);
  m_guide_actions->set_editor(&editor);
  m_grid_actions->set_editor(&editor);
  m_export_actions->set_editor(&editor);
  load_document_settings(GuideSettings(), GridSettings());
  load_export_settings();
  m_component_drop->set_editor(&editor);
  m_file_drop->set_editor(&editor);
  m_history_subscription = editor.get_history().subscribe([this] {
    update_title();
    update_canvas_color();
  });
  m_selection_subscription = editor.get_selection().subscribe([this] {
    set_highlights({});
    update_selection_actions();
  });
  if(auto tools = m_view->get_tools()) {
    tools->get_context().set_text_measurer(m_measurer);
    tools->get_context().set_rich_text_locale(get_rich_text_locale());
    tools->get_context().set_rich_text_face_finder(
      make_rich_text_face_finder(get_default_font_library()));
    tools->get_context().set_rich_text_encoder(get_rich_text_encoder());
    tools->get_context().set_padding_hint_enabled(
      !QSettings().value(PADDING_HINT_KEY, false).toBool());
    tools->get_context().set_padding_hint_handler([] {
      QSettings().setValue(PADDING_HINT_KEY, true);
    });
    m_guide_actions->set_settings(m_guide_actions->get_settings());
    m_grid_actions->set_settings(m_grid_actions->get_settings());
    m_tool_subscription = tools->subscribe_tool([this] {
      update_tool();
    });
    m_gesture_subscription = tools->subscribe([this, tools] {
      m_inspector->set_refresh_deferred(tools->is_busy());
    });
  }
  update_title();
  update_tool();
  update_selection_actions();
  update_zoom();
  update_document_state();
  update_canvas_color();
  m_view->setFocus();
}

void MainWindow::update_canvas_color() {
  auto color = m_session ? get_canvas_color(m_session->get_document()) :
    PASTEBOARD;
  auto& renderer = m_view->get_renderer();
  if(renderer.get_background() != color) {
    renderer.set_background(color);
    m_view->update();
  }
}

void MainWindow::detach() {
  store_properties();
  set_highlights({});
  m_tool_subscription.release();
  m_gesture_subscription.release();
  m_inspector->set_refresh_deferred(false);
  m_history_subscription.release();
  m_selection_subscription.release();
  m_edit_actions->set_editor(nullptr);
  if(m_component_actions) {
    m_component_actions->set_editor(nullptr);
  }
  if(m_text_actions) {
    m_text_actions->set_editor(nullptr);
  }
  if(m_guide_actions) {
    m_guide_actions->set_editor(nullptr);
  }
  if(m_grid_actions) {
    m_grid_actions->set_editor(nullptr);
  }
  if(m_export_actions) {
    m_export_actions->set_editor(nullptr);
  }
  if(m_file_drop) {
    m_file_drop->set_editor(nullptr);
  }
  if(m_component_drop) {
    m_component_drop->set_editor(nullptr);
  }
  m_inspector->set_editor(nullptr);
  m_prototype_inspector->set_editor(nullptr);
  m_presets->set_editor(nullptr);
  if(m_preview) {
    m_preview->close();
  }
  m_layers->set_editor(nullptr);
  m_assets->set_document(nullptr);
  if(m_view) {
    m_view->set_editor(nullptr);
  }
}

void MainWindow::update_title() {
  auto has_session = static_cast<bool>(m_session);
  if(has_session) {
    auto name = m_session->get_name();
    setWindowTitle(make_window_title(name));
    m_app_bar->set_title(name, m_session->is_dirty());
  } else {
    setWindowTitle("Rellu");
    m_app_bar->set_title(QString(), false);
  }
  m_actions.set_enabled("file.save", has_session &&
    (m_session->is_dirty() || m_session->get_path().isEmpty()));
  m_actions.set_enabled("file.save_as", has_session);
  m_actions.set_enabled("file.revert", has_session &&
    m_session->is_dirty() && !m_session->get_path().isEmpty());
  m_actions.set_enabled("file.save_as_local", has_session);
}

void MainWindow::update_document_state() {
  auto has_session = static_cast<bool>(m_session);
  for(auto widget : std::to_array<QWidget*>({m_app_bar, m_toolbar,
      m_left_panel, m_view, m_inspector_frame})) {
    widget->setEnabled(has_session);
  }
  update_document_actions(m_actions, m_app_bar->get_workspace(), has_session);
}

void MainWindow::update_selection_actions() {
  auto has_selection = m_session &&
    !m_session->get_editor().get_selection().is_empty();
  m_actions.set_enabled("view.zoom_selection", has_selection || (m_session &&
    !m_session->get_editor().get_context().get_artboard().is_nil()));
  m_actions.set_enabled("edit.rename", has_selection);
  update_presets();
}

void MainWindow::reveal(const NodeId& id) {
  if(!m_session || m_view->width() <= 0 || m_view->height() <= 0) {
    return;
  }
  auto bounds = get_world_bounds(m_session->get_document(), id,
    BoundsType::GEOMETRY, m_measurer);
  auto inverse = invert(m_view->get_renderer().get_view());
  if(!bounds || !inverse) {
    return;
  }
  auto visible = inverse->map(Rect(0, 0, m_view->width(), m_view->height()));
  if(visible.intersects(*bounds) || visible.contains(bounds->get_center())) {
    return;
  }
  auto fitted = get_fitted_region(bounds->get_center(), get_zoom(),
    m_view->get_view_region().get_size());
  if(bounds->m_width > fitted.m_width || bounds->m_height > fitted.m_height) {
    m_view->zoom_to(*bounds);
    return;
  }
  m_view->zoom_to(fitted);
}

void MainWindow::reveal_artboard(const Rect& frame) {
  auto inverse = invert(m_view->get_renderer().get_view());
  if(!inverse || m_view->width() <= 0 || m_view->height() <= 0) {
    return;
  }
  auto visible = inverse->map(Rect(0, 0, m_view->width(), m_view->height()));
  if(frame.m_width > visible.m_width || frame.m_height > visible.m_height) {
    m_view->zoom_to(frame);
    return;
  }
  show_region(frame);
}

void MainWindow::show_region(const Rect& region) {
  auto inverse = invert(m_view->get_renderer().get_view());
  if(!inverse || m_view->width() <= 0 || m_view->height() <= 0) {
    return;
  }
  auto visible = inverse->map(Rect(0, 0, m_view->width(), m_view->height()));
  if(auto center = find_scroll_center(region, visible)) {
    m_view->center_on(*center);
  }
}

void MainWindow::update_presets() {
  auto tools = m_view ? m_view->get_tools() : nullptr;
  if(!m_session || !tools || tools->get_tool_name() != "artboard" ||
      m_app_bar->get_workspace() != Workspace::DESIGN) {
    m_inspector->set_footer(nullptr, false);
    return;
  }
  auto& document = m_session->get_document();
  auto& nodes = m_session->get_editor().get_selection().get_nodes();
  auto has_artboard = std::any_of(nodes.begin(), nodes.end(),
    [&] (const auto& id) {
      auto node = document.find(id);
      return node && node->get_artboard();
    });
  m_inspector->set_footer(m_presets, !has_artboard);
}

void MainWindow::zoom_to_selection() {
  if(!m_session) {
    return;
  }
  auto& editor = m_session->get_editor();
  auto nodes = editor.get_selection().get_nodes();
  if(nodes.empty() && !editor.get_context().get_artboard().is_nil()) {
    nodes.push_back(editor.get_context().get_artboard());
  }
  if(auto bounds = get_world_bounds(m_session->get_document(), nodes,
      BoundsType::GEOMETRY, m_measurer)) {
    m_view->zoom_to(Rect(bounds->m_x, bounds->m_y,
      bounds->m_width > 0 ? bounds->m_width : 1,
      bounds->m_height > 0 ? bounds->m_height : 1));
  }
}

double MainWindow::get_zoom() const {
  return m_view->get_renderer().get_view().m_a;
}

void MainWindow::update_zoom() {
  m_app_bar->set_zoom(get_zoom());
}

std::unique_ptr<MainWindow> Rellu::make_main_window(DocumentWindows& windows,
    const QString& path, std::unique_ptr<Document> document,
    QWidget* origin) {
  QApplication::setOverrideCursor(Qt::WaitCursor);
  auto hold = std::unique_ptr<DiscardHold>();
  if(!document) {
    DiscardHold::release_all();
    hold = std::make_unique<DiscardHold>();
    document = std::make_unique<Document>();
    try {
      import_xd(std::filesystem::path(path.toStdU16String()), *document);
    } catch(const std::exception& error) {
      QApplication::restoreOverrideCursor();
      show_xd_alert(make_load_failure_alert(path), origin);
      return nullptr;
    }
  }
  auto window = std::make_unique<MainWindow>(windows);
  window->set_document(std::move(document), path);
  window->keep_until_drawn(std::move(hold));
  QApplication::restoreOverrideCursor();
  return window;
}
