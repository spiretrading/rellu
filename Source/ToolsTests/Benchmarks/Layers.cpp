#include <chrono>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <vector>
#include <QAbstractItemModel>
#include <QCoreApplication>
#include <QImage>
#include <QScrollBar>
#include <QTreeView>
#include "Rellu/Editor/Editor.hpp"
#include "Rellu/Io/XdImporters.hpp"
#include "Rellu/Ui/LayersPanel.hpp"
#include "Harness.hpp"
#include "Operations.hpp"

using namespace Rellu;

namespace {
  constexpr auto PANEL_WIDTH = 220;
  constexpr auto PANEL_HEIGHT = 900;
  constexpr auto SCROLL_COUNT = 12;

  using Clock = BenchmarkClock;

  double paint(QWidget& widget) {
    auto start = Clock::now();
    QCoreApplication::processEvents();
    auto image = QImage(widget.size(), QImage::Format_ARGB32_Premultiplied);
    widget.render(&image);
    return to_milliseconds(Clock::now() - start);
  }

  double time(QWidget& widget, const std::function<void ()>& action) {
    auto start = Clock::now();
    action();
    paint(widget);
    return to_milliseconds(Clock::now() - start);
  }

  int count_rows(QTreeView& view, const QModelIndex& parent) {
    auto& model = *view.model();
    auto count = 0;
    for(auto row = 0; row != model.rowCount(parent); ++row) {
      ++count;
      auto index = model.index(row, 0, parent);
      if(view.isExpanded(index)) {
        count += count_rows(view, index);
      }
    }
    return count;
  }

  QModelIndex find_largest(QTreeView& view, const QModelIndex& parent) {
    auto& model = *view.model();
    auto largest = QModelIndex();
    auto size = 0;
    for(auto row = 0; row != model.rowCount(parent); ++row) {
      auto index = model.index(row, 0, parent);
      if(model.rowCount(index) > size) {
        size = model.rowCount(index);
        largest = index;
      }
    }
    return largest;
  }

  void time_scrolling(const char* name, QTreeView& view, QWidget& panel) {
    auto& bar = *view.verticalScrollBar();
    auto wheel = std::vector<double>();
    for(auto i = 0; i != SCROLL_COUNT && bar.value() < bar.maximum(); ++i) {
      wheel.push_back(time(panel, [&] {
        bar.setValue(bar.value() + 3 * bar.singleStep());
      }));
    }
    auto drag = std::vector<double>();
    for(auto i = 1; i <= SCROLL_COUNT; ++i) {
      drag.push_back(time(panel, [&] {
        bar.setValue(bar.maximum() * i / SCROLL_COUNT);
      }));
    }
    auto wheeled = get_statistics(wheel);
    auto dragged = get_statistics(drag);
    std::printf("  scrolling %s (%d rows): wheel notch median %.2f ms, max "
      "%.2f ms; scrollbar drag step median %.2f ms, max %.2f ms\n", name,
      count_rows(view, view.rootIndex()), wheeled.m_median,
      wheeled.m_maximum, dragged.m_median, dragged.m_maximum);
  }
}

void Rellu::run_layers(const std::filesystem::path& path) {
  auto document = Document();
  import_xd(path, document);
  std::printf("%s: %zu nodes\n", path.filename().string().c_str(),
    document.get_nodes().get_size());
  auto editor = Editor(document);
  auto panel = LayersPanel();
  panel.resize(PANEL_WIDTH, PANEL_HEIGHT);
  auto start = Clock::now();
  panel.set_editor(&editor);
  auto attached = to_milliseconds(Clock::now() - start);
  auto shown = time(panel, [&] {
    panel.show();
  });
  std::printf("  attach %.2f ms, first show %.2f ms\n", attached, shown);
  panel.hide();
  QCoreApplication::processEvents();
  auto reshown = time(panel, [&] {
    panel.show();
  });
  std::printf("  show again %.2f ms\n", reshown);
  auto& view = panel.get_view();
  auto artboard = find_largest(view, view.rootIndex());
  if(!artboard.isValid()) {
    return;
  }
  auto group = find_largest(view, artboard);
  auto selected = time(panel, [&] {
    panel.set_current(panel.get_model().get_id(group));
  });
  std::printf("  select the largest artboard's largest layer %.2f ms\n",
    selected);
  auto expanded = time(panel, [&] {
    view.expand(group);
  });
  std::printf("  expand it (%d children) %.2f ms\n",
    view.model()->rowCount(group), expanded);
  time_scrolling("after one expansion", view, panel);
  auto deep = time(panel, [&] {
    view.expandRecursively(group);
  });
  std::printf("  expand all its descendants %.2f ms\n", deep);
  time_scrolling("the whole expanded tree", view, panel);
  auto collapsed = time(panel, [&] {
    view.collapse(group);
  });
  std::printf("  collapse it %.2f ms\n", collapsed);
}
