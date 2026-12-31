#include <algorithm>
#include <array>
#include <exception>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>
#include <QClipboard>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QKeySequence>
#include <QMimeData>
#include <QStandardPaths>
#include <QUrl>
#include "Rellu/Commands/AssetCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CompositeCommand.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/Locks.hpp"
#include "Rellu/Commands/PropertyCommands.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Prototype/InteractionCommands.hpp"
#include "Rellu/Ui/EditActions.hpp"
#include "Rellu/Ui/Translation.hpp"

using namespace Rellu;

namespace {
  constexpr auto DIGIT_INTERVAL = std::chrono::milliseconds(500);
  const auto DEFERRED_ACTIONS = std::array<std::string_view, 3>({
    "object.add_color", "object.add_character_style",
    "object.align_to_pixel_grid"});

  const auto ARRANGE_TEXTS =
    std::to_array<std::pair<std::string_view, const char*>>({
      std::pair("arrange.bring_to_front", "Bring to Front"),
      std::pair("arrange.bring_forward", "Bring Forward"),
      std::pair("arrange.send_backward", "Send Backward"),
      std::pair("arrange.send_to_back", "Send to Back")});

  const char* find_arrange_text(const std::string& name) {
    for(auto& entry : ARRANGE_TEXTS) {
      if(entry.first == name) {
        return entry.second;
      }
    }
    return nullptr;
  }

  bool is_deferred(const std::string& name) {
    return std::find(DEFERRED_ACTIONS.begin(), DEFERRED_ACTIONS.end(), name) !=
      DEFERRED_ACTIONS.end();
  }

  QString escape(const QString& label) {
    return QString(label).replace("&", "&&");
  }

  const QMimeData* get_system_data() {
    if(auto clipboard = QGuiApplication::clipboard()) {
      return clipboard->mimeData();
    }
    return nullptr;
  }

  void remember_text(Editor& editor) {
    for(auto& id : editor.get_selection().get_nodes()) {
      if(auto node = editor.get_document().find(id)) {
        if(auto text = node->get_text()) {
          editor.get_text_selection().remember(*text);
          return;
        }
      }
    }
  }

  QString truncate_middle(const QString& text, qsizetype length) {
    constexpr auto ELLIPSIS = qsizetype(3);
    length = std::max(length, qsizetype(5));
    auto points = text.toUcs4();
    if(points.size() <= length) {
      return text;
    }
    auto head = (length - ELLIPSIS + 1) / 2;
    auto tail = (length - ELLIPSIS) / 2;
    return QString::fromUcs4(points.constData(), head) + "..." +
      QString::fromUcs4(points.constData() + points.size() - tail, tail);
  }

  bool is_every_header(const Document& document,
      const std::vector<NodeId>& nodes, auto predicate) {
    return !nodes.empty() && std::ranges::all_of(nodes, [&] (const auto& id) {
      auto header = find_rendered_header(document, id);
      return header && predicate(*header);
    });
  }

  QString make_history_text(const QString& text, const std::string& label) {
    if(label.empty()) {
      return translate("menu", text);
    }
    return translate("menu", text + " %1").arg(
      escape(translate("history", QString::fromStdString(label))));
  }

  bool is_in_instance_or_grid(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    while(node && !node->m_parent.is_nil()) {
      node = document.find(node->m_parent);
      auto group = node ? node->get_group() : nullptr;
      if(group && (group->m_component_instance || group->m_repeat_grid)) {
        return true;
      }
    }
    return false;
  }

  class MainWatcher {
    public:
      explicit MainWatcher(Document& document)
        : m_document(&document),
          m_subscription(document.subscribe([this] (const auto& changes) {
            for(auto& id : changes.m_inserted) {
              note(id);
            }
            for(auto& id : changes.m_moved) {
              note(id);
            }
          })) {}

      int count_converted() const {
        return static_cast<int>(
          std::ranges::count_if(m_components, [&] (const auto& component) {
            return find_main_component(*m_document, component).is_nil();
          }));
      }

    private:
      Document* m_document;
      std::unordered_set<ComponentId> m_components;
      Subscription m_subscription;

      MainWatcher(const MainWatcher&) = delete;
      MainWatcher& operator =(const MainWatcher&) = delete;

      void note(const NodeId& id) {
        auto node = m_document->find(id);
        if(!node) {
          return;
        }
        if(auto role = get_instance_role(*node); role && role->m_is_main) {
          m_components.insert(role->m_component);
        }
        for(auto& child : node->m_children) {
          note(child);
        }
      }
  };
}

QString Rellu::make_linked_paste_message(
    const std::vector<std::string>& documents) {
  constexpr auto MAXIMUM_NAME_LENGTH = qsizetype(20);
  if(documents.empty()) {
    return QString();
  }
  auto name = QString();
  if(documents.size() == 1) {
    name = QFileInfo(QString::fromStdString(documents.front())).fileName();
  }
  if(name.isEmpty()) {
    return translate("To paste linked assets across documents, publish a "
      "library from source documents. [Learn more|https://www.adobe.com/go/"
      "xd_designsys_migration_links_not_migrated_learnmore] ");
  }
  return translate("To paste linked assets across documents, publish a "
    "library from '%1'. [Learn more|https://www.adobe.com/go/"
    "xd_designsys_migration_links_not_migrated_learnmore] ").arg(
      truncate_middle(name, MAXIMUM_NAME_LENGTH));
}

QString Rellu::make_color_profile_message() {
  return translate("Colors of the pasted object may look slightly different "
    "compared to the original. [Learn more about Color Management.|https://"
    "www.adobe.com/go/xd_color_management]");
}

QString Rellu::make_conversion_message(MainConversion conversion, int count) {
  auto message = [&] {
    if(conversion == MainConversion::CREATED) {
      return translate("Component created as an instance. [Learn more]");
    } else if(conversion == MainConversion::INNER) {
      if(count == 1) {
        return translate("The inner component has been converted from a main "
          "component to an instance. [Learn more]");
      }
      return translate("The inner components have been converted from main "
        "components to instances. [Learn more]");
    } else if(count == 1) {
      return translate(
        "Main component was pasted as an instance. [Learn more]");
    }
    return translate(
      "Main components were pasted as instances. [Learn more]");
  }();
  return message.insert(
    message.lastIndexOf(']'), "|https://adobe.com/go/xd_nested_main");
}

XdAlertContent Rellu::make_import_alert(
    const std::vector<ImportFailure>& failures) {
  constexpr auto MAXIMUM_LISTED = std::size_t(5);
  auto get_message = [] (ImportError error, bool is_single) {
    if(error == ImportError::INVALID_SVG) {
      if(is_single) {
        return translate("import", "There was a problem importing your SVG "
          "asset because it contains invalid SVG markup.");
      }
      return translate("import", "There was a problem importing %1 of your "
        "SVG assets because they contain invalid SVG markup.");
    } else if(error == ImportError::SVG_CONVERSION) {
      if(is_single) {
        return translate(
          "import", "There was a problem importing your SVG asset.");
      }
      return translate(
        "import", "There was a problem importing %1 of your SVG assets.");
    } else if(is_single) {
      return translate("import", "There was a problem importing your asset.");
    }
    return translate(
      "import", "There was a problem importing %1 of your assets.");
  };
  auto content = XdAlertContent();
  auto error = failures.front().m_error;
  if(failures.size() == 1) {
    content.m_message = get_message(error, true);
  } else if(std::ranges::all_of(failures, [&] (const auto& failure) {
      return failure.m_error == error;
    })) {
    content.m_message = get_message(error, false).arg(failures.size());
  } else {
    content.m_message = translate("import",
      "There was a problem importing %1 of your assets.").arg(
        failures.size());
  }
  if(failures.size() <= MAXIMUM_LISTED) {
    auto names = QStringList();
    for(auto& failure : failures) {
      names.append(QUrl::fromPercentEncoding(QString::fromStdU16String(
        failure.m_path.filename().u16string()).toUtf8()));
    }
    content.m_explanation = names.join(u'\n');
  }
  content.m_link = translate("import", "Please take a look at [this "
    "document|http://adobe.com/go/xd_import_errors] for suggested ways to "
    "resolve this issue.");
  content.m_buttons.push_back(translate("import", "OK"));
  return content;
}

QStringList Rellu::make_import_filters() {
  auto patterns = QStringList({"*.svg", "*.gif", "*.jpg", "*.jpeg", "*.png",
    "*.tiff", "*.tif", "*.bmp"});
  auto filters = patterns;
  filters.append(QStringLiteral("All files (%1)").arg(patterns.join(u';')));
  return filters;
}

QStringList Rellu::make_image_filters() {
  auto patterns = QStringList({"*.gif", "*.jpg", "*.jpeg", "*.png", "*.tiff",
    "*.tif", "*.bmp"});
  auto filters = patterns;
  filters.append(QStringLiteral("All files (%1)").arg(patterns.join(u';')));
  return filters;
}

std::vector<std::filesystem::path> Rellu::choose_image_file(QWidget* parent) {
  auto dialog = QFileDialog(parent);
  dialog.setFileMode(QFileDialog::ExistingFile);
  dialog.setDirectory(
    QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
  auto filters = make_image_filters();
  dialog.setNameFilters(filters);
  dialog.selectNameFilter(filters.back());
  dialog.setLabelText(QFileDialog::Accept, translate("import", "Import"));
  auto paths = std::vector<std::filesystem::path>();
  if(dialog.exec() != QDialog::Accepted) {
    return paths;
  }
  for(auto& file : dialog.selectedFiles()) {
    paths.push_back(std::filesystem::path(file.toStdU16String()));
  }
  return paths;
}

std::vector<std::filesystem::path> Rellu::choose_import_files(
    QWidget* parent) {
  auto dialog = QFileDialog(parent);
  dialog.setFileMode(QFileDialog::ExistingFiles);
  dialog.setDirectory(
    QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
  auto filters = make_import_filters();
  dialog.setNameFilters(filters);
  dialog.selectNameFilter(filters.back());
  dialog.setLabelText(QFileDialog::Accept, translate("import", "Import"));
  auto paths = std::vector<std::filesystem::path>();
  if(dialog.exec() != QDialog::Accepted) {
    return paths;
  }
  for(auto& file : dialog.selectedFiles()) {
    paths.push_back(std::filesystem::path(file.toStdU16String()));
  }
  return paths;
}

EditActions::EditActions(
    ActionRegistry& actions, const CommandRegistry& commands)
    : m_actions(&actions),
      m_commands(&commands),
      m_editor(nullptr),
      m_workspace(Workspace::DESIGN),
      m_measurer(estimate_text_bounds),
      m_clock([] { return std::chrono::steady_clock::now(); }),
      m_last_digit(0) {
  set_action("edit.undo", [this] {
    run([&] { m_editor->undo(); });
  });
  set_action("edit.redo", [this] {
    run([&] { m_editor->redo(); });
  });
  set_action("edit.cut", [this] { cut(); });
  set_action("edit.copy", [this] { copy(); });
  set_action("edit.copy_svg", [this] { copy_svg(); });
  set_action("edit.paste", [this] { paste(); });
  set_action("edit.paste_appearance", [this] { paste_appearance(); });
  set_action("edit.select_all", [this] {
    run([&] { m_editor->select_all(); });
  });
  set_action("edit.deselect_all", [this] {
    run([&] {
      m_editor->get_selection().clear();
      m_editor->get_context().set_artboard(NodeId());
    });
  });
  set_action("file.import", [this] { import_files(); });
  m_actions->add(ActionDefinition("object.replace_image",
    translate("menu", "Replace Image..."), QKeySequence(), "", "canvas"));
  set_action("object.replace_image", [this] { replace_image(); });
  m_actions->add(ActionDefinition("object.stack.make_background",
    translate("menu", "Make Background"), QKeySequence(), "", "canvas"));
  m_actions->add(ActionDefinition("object.stack.replace_background",
    translate("menu", "Replace Background"), QKeySequence(), "", "canvas"));
  for(auto digit = 0; digit != 10; ++digit) {
    auto name = "edit.opacity." + std::to_string(digit);
    auto key = static_cast<Qt::Key>(Qt::Key_0 + digit);
    auto& action = m_actions->add(
      ActionDefinition(name, QString(), QKeySequence(key), "", "canvas"));
    action.setShortcuts(
      {QKeySequence(key), QKeySequence(Qt::KeypadModifier | key)});
    set_action(name, [this, digit] { type_opacity(digit); });
  }
  auto& next = m_actions->add(ActionDefinition("edit.blend_mode.next",
    QString(), QKeySequence("Shift+Alt++"), "", "canvas"));
  next.setShortcuts(
    {QKeySequence("Shift+Alt++"), QKeySequence("Shift+Alt+=")});
  set_action("edit.blend_mode.next", [this] { step_blend_mode(true); });
  auto& previous = m_actions->add(ActionDefinition("edit.blend_mode.previous",
    QString(), QKeySequence("Shift+Alt+-"), "", "canvas"));
  previous.setShortcuts(
    {QKeySequence("Shift+Alt+-"), QKeySequence("Shift+Alt+_")});
  set_action("edit.blend_mode.previous", [this] { step_blend_mode(false); });
  set_action("edit.color_profile.srgb", [this] {
    run([&] {
      m_editor->execute(
        std::make_unique<SetColorProfileCommand>(ColorProfile::SRGB));
    });
  });
  set_action("edit.color_profile.unmanaged", [this] {
    run([&] {
      m_editor->execute(
        std::make_unique<SetColorProfileCommand>(ColorProfile::UNMANAGED));
    });
  });
  for(auto& name : m_actions->get_names()) {
    if(!m_commands->contains(name)) {
      continue;
    }
    if(name == "edit.duplicate") {
      set_action(name, [this] { duplicate(); });
    } else if(name == "edit.delete") {
      set_action(name, [this, name] {
        run([&] {
          if(!remove_interactions() && is_available(name)) {
            m_editor->execute(*m_commands, name);
          }
        });
      });
    } else if(name == "object.make_component") {
      set_action(name, [this] { make_component(); });
    } else {
      set_action(name, [this, name] {
        run([&] {
          if(is_available(name)) {
            m_editor->execute(*m_commands, name);
          }
        });
      });
    }
    m_command_actions.push_back(name);
    if(is_deferred(name)) {
      m_actions->set_validator(name, [this, name] { validate(name); });
    }
  }
  auto& remove = m_actions->get("edit.delete");
  auto shortcuts = remove.shortcuts();
  if(!shortcuts.contains(QKeySequence(Qt::Key_Backspace))) {
    shortcuts.append(QKeySequence(Qt::Key_Backspace));
    remove.setShortcuts(shortcuts);
  }
  if(auto clipboard = QGuiApplication::clipboard()) {
    m_clipboard_connection = QObject::connect(clipboard,
      &QClipboard::dataChanged, [this] { update(); });
  }
  update();
}

EditActions::~EditActions() {
  QObject::disconnect(m_clipboard_connection);
  for(auto& name : m_command_actions) {
    if(is_deferred(name)) {
      m_actions->set_validator(name, {});
    }
  }
}

Editor* EditActions::get_editor() const {
  return m_editor;
}

void EditActions::set_editor(Editor* editor) {
  m_selection_subscription.release();
  m_history_subscription.release();
  m_text_selection_subscription.release();
  m_context_subscription.release();
  m_bounds_cache.clear();
  m_editor = editor;
  if(m_editor) {
    m_selection_subscription = m_editor->get_selection().subscribe([this] {
      update();
    });
    m_history_subscription = m_editor->get_history().subscribe([this] {
      update();
    });
    m_text_selection_subscription =
      m_editor->get_text_selection().subscribe(
        [this, is_editing = m_editor->get_text_selection().is_editing()]
            () mutable {
          if(m_editor->get_text_selection().is_editing() != is_editing) {
            is_editing = !is_editing;
            update();
          }
        });
    m_context_subscription = m_editor->get_context().subscribe(
      [this, is_empty = m_editor->get_context().get_interactions().empty()]
          () mutable {
        if(m_editor->get_context().get_interactions().empty() != is_empty) {
          is_empty = !is_empty;
          if(m_workspace == Workspace::PROTOTYPE) {
            update();
          }
        }
      });
  }
  update();
}

Clipboard& EditActions::get_clipboard() {
  return m_clipboard;
}

void EditActions::set_view_provider(ViewProvider provider) {
  m_view_provider = std::move(provider);
}

void EditActions::set_reveal_handler(RevealHandler handler) {
  m_reveal_handler = std::move(handler);
}

void EditActions::set_workspace(Workspace workspace) {
  m_workspace = workspace;
  update();
}

void EditActions::set_text_measurer(TextMeasurer measurer) {
  m_measurer = std::move(measurer);
}

void EditActions::set_text_layout(XdTextLayout layout) {
  m_layout = std::move(layout);
}

void EditActions::set_image_renderer(ImageRenderer renderer) {
  m_image_renderer = std::move(renderer);
}

void EditActions::set_source_provider(SourceProvider provider) {
  m_source_provider = std::move(provider);
}

void EditActions::set_error_handler(ErrorHandler handler) {
  m_error_handler = std::move(handler);
}

void EditActions::set_paste_handler(PasteHandler handler) {
  m_paste_handler = std::move(handler);
  update();
}

void EditActions::set_notice_handler(NoticeHandler handler) {
  m_notice_handler = std::move(handler);
}

void EditActions::set_conversion_handler(NoticeHandler handler) {
  m_conversion_handler = std::move(handler);
}

void EditActions::set_file_chooser(FileChooser chooser) {
  m_file_chooser = std::move(chooser);
  update();
}

void EditActions::set_image_chooser(FileChooser chooser) {
  m_image_chooser = std::move(chooser);
  update();
}

void EditActions::set_alert_handler(AlertHandler handler) {
  m_alert_handler = std::move(handler);
}

void EditActions::set_clock(Clock clock) {
  m_clock = std::move(clock);
}

void EditActions::update() {
  auto document = m_editor ? &m_editor->get_document() : nullptr;
  auto is_srgb = document &&
    document->get_resources().m_color_profile == ColorProfile::SRGB;
  m_actions->get("edit.color_profile.srgb").setChecked(is_srgb);
  m_actions->get("edit.color_profile.unmanaged").setChecked(!is_srgb);
  auto& undo = m_actions->get("edit.undo");
  auto& redo = m_actions->get("edit.redo");
  m_stale.clear();
  auto& lock = m_actions->get("object.toggle_lock");
  auto& visibility = m_actions->get("object.toggle_visibility");
  auto& mark = m_actions->get("object.mark_for_export");
  if(!m_editor) {
    undo.setText(translate("menu", "Undo"));
    redo.setText(translate("menu", "Redo"));
    lock.setText(translate("menu", "Lock"));
    visibility.setText(translate("menu", "Hide"));
    mark.setText(translate("menu", "Mark for Export"));
    for(auto& name : m_names) {
      m_actions->set_enabled(name, false);
    }
    return;
  }
  auto& history = m_editor->get_history();
  auto& nodes = m_editor->get_selection().get_nodes();
  auto memo = BoundsMemo(*document, m_bounds_cache);
  undo.setText(make_history_text("Undo", history.get_undo_label()));
  redo.setText(make_history_text("Redo", history.get_redo_label()));
  lock.setText(translate("menu", is_every_header(*document, nodes,
    [] (const auto& header) { return header.m_is_locked; }) ?
      "Unlock" : "Lock"));
  visibility.setText(translate("menu", is_every_header(*document, nodes,
    [] (const auto& header) { return !header.m_is_visible; }) ?
      "Show" : "Hide"));
  mark.setText(translate("menu", is_every_header(*document, nodes,
    [] (const auto& header) { return header.m_is_marked_for_export; }) ?
      "Unmark for Export" : "Mark for Export"));
  m_actions->set_enabled("edit.undo", history.can_undo());
  m_actions->set_enabled("edit.redo", history.can_redo());
  auto is_copyable = Clipboard::is_copyable(*document, nodes);
  m_actions->set_enabled("edit.copy", is_copyable);
  m_actions->set_enabled("edit.copy_svg", is_copyable);
  m_actions->set_enabled("edit.cut", is_copyable &&
    m_commands->make("edit.delete", *document, nodes));
  auto data = get_system_data();
  m_actions->set_enabled("edit.paste", !m_clipboard.is_empty() ||
    (data && (Clipboard::is_loadable(*data) ||
      (m_paste_handler && m_paste_handler(*data, false)))));
  auto editable = get_editable(*document, nodes);
  auto& paste_appearance = m_actions->get("edit.paste_appearance");
  if(m_workspace == Workspace::PROTOTYPE) {
    paste_appearance.setProperty("context_text", translate("menu",
      m_copied_interactions.size() > 1 ? "Paste Interactions" :
        "Paste Interaction"));
    m_actions->set_enabled("edit.paste_appearance",
      !m_copied_interactions.empty() && !editable.empty());
  } else {
    paste_appearance.setProperty("context_text", QString());
    auto has_appearance = data ? Clipboard::is_appearance_loadable(*data) :
      !m_clipboard.is_empty();
    m_actions->set_enabled("edit.paste_appearance", has_appearance &&
      !editable.empty() &&
      std::none_of(editable.begin(), editable.end(), [&] (const auto& id) {
        auto node = document->find(id);
        return node && node->get_shape() && node->get_shape()->m_video;
      }));
  }
  m_actions->set_enabled("edit.select_all", true);
  m_actions->set_enabled("edit.color_profile.srgb", true);
  m_actions->set_enabled("edit.color_profile.unmanaged", true);
  m_actions->set_enabled("file.import",
    m_file_chooser && m_workspace != Workspace::SHARE);
  m_actions->set_enabled("edit.deselect_all", true);
  m_actions->set_enabled("object.replace_image",
    m_image_chooser && !find_replaced_image().is_nil());
  auto has_artwork = std::any_of(editable.begin(), editable.end(),
    [&] (const auto& id) {
      auto node = document->find(id);
      return node && !node->get_artboard();
    });
  for(auto digit = 0; digit != 10; ++digit) {
    m_actions->set_enabled(
      "edit.opacity." + std::to_string(digit), has_artwork);
  }
  m_actions->set_enabled("edit.blend_mode.next", has_artwork);
  m_actions->set_enabled("edit.blend_mode.previous", has_artwork);
  for(auto& name : m_command_actions) {
    if(is_deferred(name)) {
      m_stale.push_back(name);
      continue;
    }
    auto command = std::unique_ptr<Command>();
    if(is_available(name)) {
      command = m_commands->make(name, *document, nodes);
    }
    m_actions->set_enabled(name, static_cast<bool>(command));
    auto arrange = find_arrange_text(name);
    if(command && (name == "object.ungroup" || arrange)) {
      m_actions->get(name).setText(escape(
        translate("menu", QString::fromStdString(command->get_label()))));
    } else if(!command && name == "object.ungroup") {
      m_actions->get(name).setText(translate("menu", "Ungroup"));
    } else if(!command && arrange) {
      m_actions->get(name).setText(translate("menu", arrange));
    }
  }
  if(m_workspace == Workspace::PROTOTYPE &&
      !m_editor->get_context().get_interactions().empty()) {
    m_actions->set_enabled("edit.delete", true);
  }
}

void EditActions::set_action(
    const std::string& name, std::function<void ()> handler) {
  m_actions->set_handler(name, std::move(handler));
  m_names.push_back(name);
}

void EditActions::run(auto operation) {
  if(!m_editor) {
    return;
  }
  try {
    operation();
  } catch(const std::exception& error) {
    if(m_error_handler) {
      m_error_handler(QString::fromUtf8(error.what()));
    }
  }
  update();
}

void EditActions::show_conversion(MainConversion conversion, int count) {
  if(m_conversion_handler) {
    std::exchange(m_conversion_handler, nullptr)(
      make_conversion_message(conversion, count));
  }
}

void EditActions::make_component() {
  run([&] {
    auto name = std::string("object.make_component");
    if(!is_available(name)) {
      return;
    }
    auto& document = m_editor->get_document();
    auto watcher = MainWatcher(document);
    if(!m_editor->execute(*m_commands, name)) {
      return;
    }
    auto& created = m_editor->get_selection().get_primary();
    auto node = document.find(created);
    auto role = node ? get_instance_role(*node) : nullptr;
    if(!role) {
      return;
    }
    auto count = watcher.count_converted();
    if(!role->m_is_main) {
      show_conversion(MainConversion::CREATED, count);
    } else if(count != 0) {
      show_conversion(MainConversion::INNER, count);
    }
  });
}

bool EditActions::remove_interactions() {
  if(m_workspace != Workspace::PROTOTYPE) {
    return false;
  }
  auto& document = m_editor->get_document();
  auto& selection = m_editor->get_selection();
  auto& edit = m_editor->get_context();
  if(selection.get_size() != 1 ||
      edit.get_interaction_owner() != selection.get_primary()) {
    return false;
  }
  auto removed = std::vector<InteractionId>();
  for(auto& id : edit.get_interactions()) {
    if(std::ranges::any_of(document.get_prototype().m_interactions,
        [&] (const auto& interaction) {
          return interaction.m_id == id;
        })) {
      removed.push_back(id);
    }
  }
  if(removed.empty()) {
    if(edit.get_pending().empty()) {
      return false;
    }
    edit.set_interactions(selection.get_primary(), {});
    return true;
  }
  auto next = find_next_interaction(document, removed);
  auto commands = std::vector<std::unique_ptr<Command>>();
  for(auto& id : removed) {
    commands.push_back(std::make_unique<RemoveInteractionCommand>(id));
  }
  auto is_recorded = m_editor->execute(
    std::make_unique<CompositeCommand>("Delete", std::move(commands))) !=
      nullptr;
  auto chosen = std::vector<InteractionId>();
  if(!next.is_nil()) {
    chosen.push_back(next);
  }
  edit.set_interactions(selection.get_primary(), std::move(chosen));
  if(is_recorded) {
    m_editor->update_selection();
  }
  return true;
}

bool EditActions::is_available(const std::string& name) const {
  return (name != "object.reset_main_state" &&
    name != "object.transform.flip_horizontally" &&
    name != "object.transform.flip_vertically") ||
    !m_editor->get_text_selection().is_editing();
}

void EditActions::validate(const std::string& name) {
  if(std::erase(m_stale, name) == 0) {
    return;
  }
  auto& document = m_editor->get_document();
  auto& nodes = m_editor->get_selection().get_nodes();
  auto is_enabled = [&] {
    if(!is_available(name)) {
      return false;
    } else if(name == "object.add_color") {
      return has_new_colors(document, nodes);
    } else if(name == "object.add_character_style") {
      return has_new_character_styles(document, nodes);
    }
    auto memo = BoundsMemo(document, m_bounds_cache);
    return static_cast<bool>(m_commands->make(name, document, nodes));
  }();
  m_actions->set_enabled(name, is_enabled);
}

bool EditActions::copy_selection() {
  auto source = XdClipboardSource();
  if(m_source_provider) {
    source = m_source_provider();
  }
  auto& document = m_editor->get_document();
  auto& nodes = m_editor->get_selection().get_nodes();
  if(!m_clipboard.copy(document, nodes, m_measurer, m_layout, source)) {
    return false;
  }
  m_copied_interactions.clear();
  m_copied_document = source.m_id;
  if(m_workspace == Workspace::PROTOTYPE) {
    if(auto roots = get_top_level(document, get_editable(document, nodes));
        roots.size() == 1) {
      for(auto& interaction : document.get_prototype().m_interactions) {
        if(interaction.m_owner == roots.front() && interaction.m_is_enabled) {
          m_copied_interactions.push_back(interaction);
        }
      }
    }
  }
  remember_text(*m_editor);
  if(auto clipboard = QGuiApplication::clipboard()) {
    if(auto data = m_clipboard.make_mime_data(m_image_renderer)) {
      clipboard->setMimeData(data.release());
    }
  }
  return true;
}

void EditActions::cut() {
  run([&] {
    auto& document = m_editor->get_document();
    auto& nodes = m_editor->get_selection().get_nodes();
    auto command = m_commands->make("edit.delete", document, nodes);
    if(!command || !copy_selection()) {
      return;
    }
    auto commands = std::vector<std::unique_ptr<Command>>();
    commands.push_back(std::move(command));
    m_editor->execute(
      std::make_unique<CompositeCommand>("Cut", std::move(commands)));
  });
}

void EditActions::copy() {
  run([&] {
    copy_selection();
  });
}

void EditActions::copy_svg() {
  run([&] {
    auto svg = Clipboard::make_svg_code(m_editor->get_document(),
      m_editor->get_selection().get_nodes(), m_measurer, m_layout);
    if(svg.empty()) {
      return;
    }
    if(auto clipboard = QGuiApplication::clipboard()) {
      clipboard->setMimeData(Clipboard::make_svg_mime_data(svg).release());
    }
  });
}

void EditActions::paste() {
  run([&] {
    if(auto data = get_system_data()) {
      if(m_paste_handler && m_paste_handler(*data, true)) {
        return;
      }
      m_clipboard.load(*data, m_measurer);
    }
    auto target = make_target();
    if(auto command = m_clipboard.make_paste_command(target);
        command && m_editor->execute(std::move(command))) {
      reveal_artboards();
      auto& document = m_editor->get_document();
      if(is_in_instance_or_grid(
          document, m_editor->get_selection().get_primary())) {
        if(auto count = m_clipboard.count_missing_mains(
            document, target.m_document); count != 0) {
          show_conversion(MainConversion::PASTED, count);
        }
      }
      if(m_notice_handler && m_clipboard.is_from_other_document(
          target.m_document)) {
        auto profile =
          m_editor->get_document().get_resources().m_color_profile;
        if(profile != ColorProfile::SRGB) {
          m_notice_handler(make_color_profile_message());
        }
      }
      if(m_notice_handler && m_source_provider) {
        auto message = make_linked_paste_message(
          m_clipboard.get_linked_documents(m_source_provider()));
        if(!message.isEmpty()) {
          m_notice_handler(message);
        }
      }
    }
  });
}

void EditActions::paste_appearance() {
  if(m_workspace == Workspace::PROTOTYPE) {
    paste_interactions();
    return;
  }
  run([&] {
    if(auto data = get_system_data()) {
      m_clipboard.load(*data, m_measurer);
    }
    if(auto command = m_clipboard.make_paste_appearance_command(
        get_editable(m_editor->get_document(),
          m_editor->get_selection().get_nodes()), m_measurer)) {
      m_editor->execute(std::move(command));
      remember_text(*m_editor);
    }
  });
}

void EditActions::paste_interactions() {
  run([&] {
    if(m_source_provider && m_source_provider().m_id != m_copied_document) {
      return;
    }
    auto& document = m_editor->get_document();
    if(auto command = make_paste_interactions_command(document,
        m_copied_interactions,
        get_editable(document, m_editor->get_selection().get_nodes()))) {
      m_editor->execute(std::move(command));
    }
  });
}

void EditActions::duplicate() {
  run([&] {
    auto& document = m_editor->get_document();
    auto& nodes = m_editor->get_selection().get_nodes();
    if(!m_commands->make("edit.duplicate", document, nodes)) {
      return;
    }
    auto mode = DuplicateMode::DESIGN;
    if(m_workspace == Workspace::PROTOTYPE) {
      mode = DuplicateMode::PROTOTYPE;
    }
    auto roots = get_top_level(document, nodes);
    auto command = std::unique_ptr<Command>();
    if(auto view = get_view()) {
      command = std::make_unique<DuplicateCommand>(roots, *view, mode);
    } else {
      command = std::make_unique<DuplicateCommand>(roots, Point(0, 0), mode);
    }
    if(m_editor->execute(std::move(command))) {
      reveal_artboards();
    }
  });
}

void EditActions::type_opacity(int digit) {
  run([&] {
    auto& document = m_editor->get_document();
    auto nodes =
      get_editable(document, m_editor->get_selection().get_nodes());
    if(nodes.empty() || std::any_of(nodes.begin(), nodes.end(),
        [&] (const auto& id) {
          auto node = document.find(id);
          return !node || node->get_artboard();
        })) {
      return;
    }
    auto time = m_clock();
    auto is_continued =
      m_last_digit_time && time - *m_last_digit_time < DIGIT_INTERVAL;
    auto percent = 10 * digit;
    if(is_continued) {
      percent = 10 * m_last_digit + digit;
    } else if(digit == 0) {
      percent = 100;
    }
    m_last_digit = digit;
    m_last_digit_time = time;
    if(!is_continued) {
      m_editor->get_history().seal();
    }
    m_editor->merge(
      std::make_unique<SetOpacityCommand>(std::move(nodes), percent / 100.0));
  });
}

void EditActions::step_blend_mode(bool is_forward) {
  run([&] {
    auto& document = m_editor->get_document();
    if(auto command = make_blend_mode_step(document,
        get_editable(document, m_editor->get_selection().get_nodes()),
        is_forward)) {
      m_editor->execute(std::move(command));
    }
  });
}

NodeId EditActions::find_replaced_image() const {
  auto& document = m_editor->get_document();
  auto nodes = get_editable(document, m_editor->get_selection().get_nodes());
  if(nodes.size() != 1) {
    return NodeId();
  }
  auto is_image = [&] (const NodeId& id) {
    auto node = document.find(id);
    auto shape = node ? node->get_shape() : nullptr;
    return shape && !shape->m_video &&
      std::holds_alternative<ImageFill>(shape->m_style.m_fill);
  };
  auto& id = nodes.front();
  if(is_image(id)) {
    return id;
  }
  auto group = document.get(id).get_group();
  if(group && group->m_mask && document.get(id).m_children.size() == 1 &&
      is_image(document.get(id).m_children.front())) {
    return document.get(id).m_children.front();
  }
  return NodeId();
}

void EditActions::replace_image() {
  run([&] {
    auto target = find_replaced_image();
    if(target.is_nil() || !m_image_chooser) {
      return;
    }
    auto paths = m_image_chooser();
    if(paths.empty()) {
      return;
    }
    auto clipboard = Clipboard(std::filesystem::path());
    auto failures = clipboard.load_files({paths.front()}, m_measurer);
    if(!failures.empty() && m_alert_handler) {
      m_alert_handler(make_import_alert(failures));
      return;
    }
    if(auto command = clipboard.make_replace_image_command(target)) {
      m_editor->execute(std::move(command));
    }
  });
}

void EditActions::import_files() {
  run([&] {
    if(!m_file_chooser) {
      return;
    }
    auto paths = m_file_chooser();
    if(paths.empty()) {
      return;
    }
    auto clipboard = Clipboard(std::filesystem::path());
    auto failures = clipboard.load_files(paths, m_measurer);
    if(!failures.empty() && m_alert_handler) {
      m_alert_handler(make_import_alert(failures));
    }
    if(auto command = clipboard.make_import_command(make_target());
        command && m_editor->execute(std::move(command))) {
      auto profile = m_editor->get_document().get_resources().m_color_profile;
      if(m_notice_handler && profile != ColorProfile::SRGB) {
        m_notice_handler(make_color_profile_message());
      }
    }
  });
}

PasteTarget EditActions::make_target() const {
  auto target = PasteTarget();
  target.m_selection = m_editor->get_selection().get_nodes();
  target.m_focus = m_editor->get_context().get_artboard();
  target.m_container = m_editor->get_context().get_container();
  target.m_view = get_view();
  target.m_is_prototyping = m_workspace == Workspace::PROTOTYPE;
  if(m_source_provider) {
    target.m_document = m_source_provider().m_id;
  }
  return target;
}

std::optional<Rect> EditActions::get_view() const {
  if(!m_view_provider) {
    return std::nullopt;
  }
  return m_view_provider();
}

void EditActions::reveal_artboards() {
  auto& document = m_editor->get_document();
  auto first = std::optional<Rect>();
  for(auto& id : m_editor->get_selection().get_nodes()) {
    auto node = document.find(id);
    auto artboard = node ? node->get_artboard() : nullptr;
    if(!artboard) {
      return;
    }
    auto& frame = artboard->m_frame;
    if(!first || frame.m_y < first->m_y ||
        (frame.m_y == first->m_y && frame.m_x < first->m_x)) {
      first = frame;
    }
  }
  if(!first) {
    return;
  }
  auto& context = m_editor->get_context();
  while(!context.get_container().is_nil()) {
    context.exit();
  }
  if(m_reveal_handler) {
    m_reveal_handler(*first);
  }
}
