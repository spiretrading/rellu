#include <exception>
#include <filesystem>
#include <utility>
#include <vector>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QUrl>
#include "Rellu/Tools/FileDrops.hpp"
#include "Rellu/Ui/Clipboard.hpp"
#include "FileDrop.hpp"

using namespace Rellu;

namespace {
  Point to_point(QPointF position) {
    return Point(position.x(), position.y());
  }

  std::vector<std::filesystem::path> get_paths(const QMimeData* data) {
    auto paths = std::vector<std::filesystem::path>();
    if(!data || !data->hasUrls()) {
      return paths;
    }
    for(auto& url : data->urls()) {
      if(url.isLocalFile()) {
        paths.push_back(
          std::filesystem::path(url.toLocalFile().toStdU16String()));
      }
    }
    return paths;
  }

  FileDropKind get_drop_kind(
      const std::vector<std::filesystem::path>& paths) {
    if(Clipboard::is_text_file(paths.front())) {
      return FileDropKind::TEXT;
    }
    return FileDropKind::IMAGE;
  }
}

FileDrop::FileDrop(DocumentView& view)
    : m_view(&view),
      m_editor(nullptr) {
  view.setAcceptDrops(true);
  view.installEventFilter(this);
}

void FileDrop::set_editor(Editor* editor) {
  m_editor = editor;
}

void FileDrop::set_failure_handler(
    std::function<void (const std::vector<ImportFailure>&)> handler) {
  m_failure_handler = std::move(handler);
}

bool FileDrop::eventFilter(QObject* watched, QEvent* event) {
  auto tools = m_view->get_tools();
  if(watched != m_view || !m_editor || !tools) {
    return QObject::eventFilter(watched, event);
  }
  if(event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove) {
    auto drag = static_cast<QDragMoveEvent*>(event);
    auto paths = get_paths(drag->mimeData());
    if(paths.empty()) {
      return QObject::eventFilter(watched, event);
    }
    auto target = find_file_drop_target(tools->get_context(),
      get_drop_kind(paths), to_point(drag->position()));
    m_editor->get_context().set_hover(target);
    tools->set_drop_target(target);
    m_view->update();
    drag->setDropAction(Qt::CopyAction);
    drag->accept();
    return true;
  } else if(event->type() == QEvent::Drop) {
    auto drop = static_cast<QDropEvent*>(event);
    auto paths = get_paths(drop->mimeData());
    if(paths.empty()) {
      return QObject::eventFilter(watched, event);
    }
    m_editor->get_context().set_hover(NodeId());
    tools->set_drop_target(NodeId());
    auto& context = tools->get_context();
    auto position = to_point(drop->position());
    auto failures = std::vector<ImportFailure>();
    try {
      if(auto command = Clipboard::make_drop_command(context.get_document(),
          paths,
          find_file_drop_target(context, get_drop_kind(paths), position),
          context.to_document(position),
          find_file_drop_artboard(context, position),
          context.get_text_measurer(), failures)) {
        m_editor->execute(std::move(command));
      }
    } catch(const std::exception&) {}
    if(!failures.empty() && m_failure_handler) {
      m_failure_handler(failures);
    }
    drop->setDropAction(Qt::CopyAction);
    drop->accept();
    m_view->setFocus();
    return true;
  }
  return QObject::eventFilter(watched, event);
}
