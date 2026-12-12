#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>
#include <QString>
#include "Rellu/Commands/AlignCommands.hpp"
#include "Rellu/Commands/AssetCommands.hpp"
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/CommandRegistry.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/HeaderCommands.hpp"
#include "Rellu/Commands/PathCommands.hpp"
#include "Rellu/Commands/PropertyCommands.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/ScrollGroupCommands.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Commands/StyleCommands.hpp"
#include "Rellu/Commands/TextCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Editor/Editor.hpp"
#include "Rellu/Io/DiscardHold.hpp"
#include "Rellu/Io/XdImporters.hpp"
#include "Rellu/Io/XdPreview.hpp"
#include "Rellu/Io/XdWriter.hpp"
#include "Rellu/Rendering/CanvasRenderer.hpp"
#include "Rellu/Rendering/StripRasterizer.hpp"
#include "Rellu/Scene/Scene.hpp"
#include "Rellu/Text/FontLibrary.hpp"
#include "Rellu/Tools/TextTool.hpp"
#include "Rellu/Tools/ToolManager.hpp"
#include "Rellu/Ui/AssetExport.hpp"
#include "Rellu/Ui/Clipboard.hpp"
#include "Rellu/Ui/TextMeasurement.hpp"
#include "Harness.hpp"
#include "Operations.hpp"

using namespace Rellu;

namespace {
  constexpr auto MAXIMUM_FRAMES = 2000;
  constexpr auto RESCALE_BUDGET = std::chrono::milliseconds(400);
  constexpr auto OPERAND_COUNT = std::size_t(8);
  constexpr auto TYPED_COUNT = 20;
  constexpr auto DUPLICATE_REPEATS = 6;
  constexpr auto SLOWEST_COUNT = std::size_t(6);

  using Clock = BenchmarkClock;

  std::size_t count_nodes(const Document& document, const NodeId& id) {
    auto count = std::size_t(1);
    for(auto& child : document.get(id).m_children) {
      count += count_nodes(document, child);
    }
    return count;
  }

  void visit(const Document& document, const NodeId& id, auto& visitor) {
    visitor(document.get(id));
    for(auto& child : document.get(id).m_children) {
      visit(document, child, visitor);
    }
  }

  void visit_canvas(const Document& document, auto visitor) {
    for(auto& id : document.get_canvas()) {
      visit(document, id, visitor);
    }
  }

  std::size_t count_points(const Node& node) {
    auto shape = node.get_shape();
    if(!shape) {
      return 0;
    }
    if(auto path = std::get_if<PathShape>(&shape->m_geometry)) {
      return path->m_path->get_segments().size();
    }
    if(auto compound = std::get_if<CompoundShape>(&shape->m_geometry)) {
      return compound->m_path->get_segments().size();
    }
    return 0;
  }

  std::optional<NodeId> find_descendant(
      const Document& document, const NodeId& id, auto predicate) {
    auto& node = document.get(id);
    if(predicate(node)) {
      return id;
    }
    for(auto& child : node.m_children) {
      if(auto found = find_descendant(document, child, predicate)) {
        return found;
      }
    }
    return std::nullopt;
  }

  NodeId find_artboard(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    while(node && !node->get_artboard() && !node->m_parent.is_nil()) {
      node = document.find(node->m_parent);
    }
    if(!node) {
      return NodeId();
    }
    return node->get_id();
  }

  class Stage {
    public:
      explicit Stage(Document& document)
          : m_scene(document, StripRasterizer::TOLERANCE),
            m_harness(m_renderer),
            m_region(0, 0, 0, 0) {
        m_renderer.set_drawing(m_scene.get_drawing());
      }

      Scene& get_scene() {
        return m_scene;
      }

      CanvasRenderer& get_renderer() {
        return m_renderer;
      }

      void look_at(const Rect& region) {
        auto width = BENCHMARK_SIZE.width();
        auto height = BENCHMARK_SIZE.height();
        auto fit = 0.9 * std::min(width / std::max(region.m_width, 1.0),
          height / std::max(region.m_height, 1.0));
        auto view = make_translation(width / 2.0, height / 2.0) *
          make_scale(fit, fit) * make_translation(
            -region.get_center().m_x, -region.get_center().m_y);
        m_renderer.set_view(view);
        auto inverse = *invert(view);
        auto top_left = inverse.map(Point(0, 0));
        auto bottom_right = inverse.map(Point(width, height));
        m_region = Rect(top_left.m_x, top_left.m_y,
          bottom_right.m_x - top_left.m_x, bottom_right.m_y - top_left.m_y);
        m_scene.set_text_transform(make_scale(fit, fit));
        m_scene.set_text_region(
          inflate(m_region, m_region.m_width, m_region.m_height));
        settle();
      }

      void settle() {
        for(auto i = 0; i != MAXIMUM_FRAMES && (!m_scene.is_current() ||
            !m_scene.is_rasterized() || !m_renderer.is_complete()); ++i) {
          if(!m_scene.is_current()) {
            m_renderer.invalidate(
              m_scene.update_rasterized(m_region, RESCALE_BUDGET));
          } else {
            m_renderer.invalidate(
              m_scene.rasterize(m_region, RESCALE_BUDGET));
          }
          m_harness.render();
        }
      }

      double draw(ToolManager* tools = nullptr) {
        auto start = Clock::now();
        auto frames = 0;
        do {
          m_renderer.invalidate(
            m_scene.update_rasterized(m_region, RESCALE_BUDGET));
          if(tools) {
            m_renderer.set_overlay(tools->draw());
          }
          m_harness.render();
          ++frames;
        } while(frames != MAXIMUM_FRAMES && (!m_scene.is_current() ||
          !m_renderer.get_tiles().is_view_complete()));
        return to_milliseconds(Clock::now() - start);
      }

      void time(const char* name, Editor& editor, auto operation) {
        auto start = Clock::now();
        auto is_changed = operation();
        auto handled = to_milliseconds(Clock::now() - start);
        auto drawn = draw();
        std::printf("  %s: %.1f ms, drawn after %.1f ms\n", name, handled,
          handled + drawn);
        settle();
        if(is_changed) {
          editor.undo();
          settle();
        }
      }

    private:
      Scene m_scene;
      CanvasRenderer m_renderer;
      Harness m_harness;
      Rect m_region;
  };

  void time_availability(const char* name, const CommandRegistry& registry,
      const Document& document, const std::vector<NodeId>& targets) {
    auto times = std::vector<std::pair<double, std::string>>();
    auto total = 0.0;
    for(auto& command : registry.get_names()) {
      auto start = Clock::now();
      registry.make(command, document, targets);
      auto time = to_milliseconds(Clock::now() - start);
      total += time;
      times.emplace_back(time, command);
    }
    std::sort(times.rbegin(), times.rend());
    std::printf("  availability of %zu commands for %s (%zu targets): %.1f "
      "ms; slowest", times.size(), name, targets.size(), total);
    for(auto i = std::size_t(0); i != std::min(SLOWEST_COUNT, times.size());
        ++i) {
      std::printf(" %s %.1f", times[i].second.c_str(), times[i].first);
    }
    std::printf("\n");
  }

  bool execute(Editor& editor, const CommandRegistry& registry,
      const char* name, const std::vector<NodeId>& targets) {
    auto command = registry.make(name, editor.get_document(), targets);
    return command && editor.execute(std::move(command));
  }

  std::vector<NodeId> find_operands(const Document& document) {
    auto parents = std::map<NodeId, std::vector<std::pair<std::size_t,
      NodeId>>>();
    visit_canvas(document, [&] (const Node& node) {
      if(auto count = count_points(node); count != 0 &&
          node.m_header.m_is_visible && !node.m_header.m_is_locked) {
        parents[node.m_parent].emplace_back(count, node.get_id());
      }
    });
    auto best = std::vector<NodeId>();
    auto best_count = std::size_t(0);
    for(auto& entry : parents) {
      auto shapes = entry.second;
      if(shapes.size() < 2) {
        continue;
      }
      std::sort(shapes.rbegin(), shapes.rend());
      shapes.resize(std::min(shapes.size(), OPERAND_COUNT));
      auto count = std::size_t(0);
      for(auto& shape : shapes) {
        count += shape.first;
      }
      if(count > best_count) {
        best_count = count;
        best.clear();
        for(auto& shape : shapes) {
          best.push_back(shape.second);
        }
      }
    }
    return best;
  }

  void time_component(Stage& stage, Editor& editor) {
    auto& document = editor.get_document();
    auto counts = std::map<ComponentId, std::size_t>();
    auto mains = std::map<ComponentId, NodeId>();
    visit_canvas(document, [&] (const Node& node) {
      auto group = node.get_group();
      if(!group || !group->m_component_instance) {
        return;
      }
      auto& instance = *group->m_component_instance;
      if(instance.m_is_main) {
        mains.emplace(instance.m_component, node.get_id());
      } else {
        ++counts[instance.m_component];
      }
    });
    auto best = mains.end();
    auto best_count = std::size_t(0);
    for(auto entry = mains.begin(); entry != mains.end(); ++entry) {
      if(auto count = counts[entry->first]; count > best_count) {
        best = entry;
        best_count = count;
      }
    }
    if(best == mains.end()) {
      return;
    }
    auto main = best->second;
    auto artboards = std::map<NodeId, std::size_t>();
    visit_canvas(document, [&] (const Node& node) {
      auto group = node.get_group();
      if(group && group->m_component_instance &&
          group->m_component_instance->m_component == best->first) {
        ++artboards[find_artboard(document, node.get_id())];
      }
    });
    auto shown = std::max_element(artboards.begin(), artboards.end(),
      [] (const auto& left, const auto& right) {
        return left.second < right.second;
      });
    if(auto bounds = get_world_bounds(document, shown->first)) {
      stage.look_at(*bounds);
    }
    std::printf("  main component with %zu instances (%zu on the artboard "
      "shown), %zu nodes\n", best_count, shown->second,
      count_nodes(document, main));
    auto& component = document.get_resources().m_components.at(best->first);
    auto resized = std::size_t(0);
    visit_canvas(document, [&] (const Node& node) {
      auto group = node.get_group();
      if(group && group->m_component_instance &&
          !group->m_component_instance->m_is_main &&
          group->m_component_instance->m_component == best->first &&
          group->m_component_instance->m_size != component.m_size) {
        ++resized;
      }
    });
    std::printf("  instances of another size than the component: %zu\n",
      resized);
    if(auto& children = document.get(main).m_children; !children.empty()) {
      auto layer = children.front();
      editor.get_selection().select(std::vector{layer});
      for(auto i = 1; i <= 3; ++i) {
        auto name = "move " + std::to_string(i) +
          " of a layer of the main component";
        stage.time(name.c_str(), editor, [&] {
          return editor.execute(std::make_unique<TranslateCommand>(
            std::vector{layer}, Point(2, 0)));
        });
      }
      if(auto bounds = get_world_bounds(document, layer)) {
        auto mapping = make_translation(bounds->m_x, bounds->m_y) *
          make_scale(1.25, 1) * make_translation(-bounds->m_x, -bounds->m_y);
        stage.time("resize of a layer of the main component", editor, [&] {
          return editor.execute(std::make_unique<TransformCommand>(
            std::vector{layer}, mapping, "Resize"));
        });
      }
      stage.time("opacity of a layer of the main component", editor, [&] {
        return editor.execute(std::make_unique<SetOpacityCommand>(
          std::vector{layer}, 0.5));
      });
      editor.get_selection().clear();
    }
    auto shape = find_descendant(document, main, [] (const Node& node) {
      auto shape = node.get_shape();
      return shape && std::holds_alternative<SolidFill>(shape->m_style.m_fill);
    });
    if(shape) {
      stage.time("fill of the main component's shape", editor, [&] {
        return editor.execute(std::make_unique<SetFillCommand>(
          std::vector{*shape}, Fill(SolidFill(make_color(200, 30, 90)))));
      });
      auto bounds = get_world_bounds(document, *shape);
      if(bounds) {
        auto mapping = make_translation(bounds->m_x, bounds->m_y) *
          make_scale(1.25, 1) * make_translation(-bounds->m_x, -bounds->m_y);
        stage.time("resize of the main component's shape", editor, [&] {
          return editor.execute(std::make_unique<TransformCommand>(
            std::vector{*shape}, mapping, "Resize"));
        });
      }
    }
    auto text = find_descendant(document, main, [] (const Node& node) {
      return node.get_text() != nullptr;
    });
    if(text) {
      auto edited = *document.get(*text).get_text();
      edited.m_content = Shared(*edited.m_content + u"X");
      stage.time("text of the main component", editor, [&] {
        return editor.execute(
          std::make_unique<EditTextCommand>(*text, edited));
      });
    }
  }

  void time_repeat_grid(Stage& stage, Editor& editor) {
    auto& document = editor.get_document();
    auto grid = NodeId();
    auto cells = 0;
    visit_canvas(document, [&] (const Node& node) {
      auto group = node.get_group();
      if(group && group->m_repeat_grid) {
        auto count = group->m_repeat_grid->m_column_count *
          group->m_repeat_grid->m_row_count;
        if(count > cells) {
          cells = count;
          grid = node.get_id();
        }
      }
    });
    if(grid.is_nil()) {
      return;
    }
    if(auto bounds = get_world_bounds(document, grid)) {
      stage.look_at(inflate(*bounds, bounds->m_width / 2,
        bounds->m_height / 2));
    }
    auto& repeat = *document.get(grid).get_group()->m_repeat_grid;
    std::printf("  repeat grid of %d by %d cells, %zu nodes\n",
      repeat.m_column_count, repeat.m_row_count, count_nodes(document, grid));
    auto size = repeat.m_size;
    auto cell = repeat.m_cell_size;
    auto column_spacing = repeat.m_column_spacing;
    auto row_spacing = repeat.m_row_spacing;
    stage.time("rows added to the repeat grid", editor, [&] {
      return editor.execute(std::make_unique<ResizeRepeatGridCommand>(grid,
        Size(size.m_width, size.m_height + 2 * (cell.m_height +
          row_spacing))));
    });
    stage.time("columns added to the repeat grid", editor, [&] {
      return editor.execute(std::make_unique<ResizeRepeatGridCommand>(grid,
        Size(size.m_width + 2 * (cell.m_width + column_spacing),
          size.m_height)));
    });
    stage.time("column spacing of the repeat grid", editor, [&] {
      return editor.execute(std::make_unique<SetRepeatGridSpacingCommand>(
        std::vector{grid}, Orientation::HORIZONTAL, column_spacing + 4));
    });
    stage.time("row spacing of the repeat grid", editor, [&] {
      return editor.execute(std::make_unique<SetRepeatGridSpacingCommand>(
        std::vector{grid}, Orientation::VERTICAL, row_spacing + 4));
    });
    auto text = find_descendant(document, grid, [] (const Node& node) {
      return node.get_text() != nullptr;
    });
    if(text) {
      auto edited = *document.get(*text).get_text();
      edited.m_content = Shared(*edited.m_content + u"X");
      stage.time("text of a repeat grid cell", editor, [&] {
        return editor.execute(
          std::make_unique<EditTextCommand>(*text, edited));
      });
    }
  }

  void time_typing(Stage& stage, Editor& editor,
      const TextMeasurer& measurer) {
    auto& document = editor.get_document();
    auto text = NodeId();
    auto length = std::size_t(0);
    visit_canvas(document, [&] (const Node& node) {
      if(auto payload = node.get_text(); payload &&
          node.m_header.m_is_visible && !node.m_header.m_is_locked &&
          payload->m_content->size() > length) {
        length = payload->m_content->size();
        text = node.get_id();
      }
    });
    if(text.is_nil()) {
      return;
    }
    auto bounds = get_world_bounds(document, text);
    if(!bounds) {
      return;
    }
    stage.look_at(*bounds);
    auto tools = ToolManager(editor, measurer);
    auto view = stage.get_renderer().get_view();
    tools.set_view(view, 1,
      Size(BENCHMARK_SIZE.width(), BENCHMARK_SIZE.height()));
    tools.set_tool("text");
    auto& tool = static_cast<TextTool&>(tools.get_tool());
    tool.edit(tools.get_context(), text, length / 2, length / 2);
    stage.get_scene().set_edited_text(text);
    stage.settle();
    auto typing = std::vector<double>();
    for(auto i = 0; i != TYPED_COUNT; ++i) {
      auto start = Clock::now();
      tools.key_press(KeyEvent(Qt::Key_A, Qt::NoModifier, false, u"a"));
      stage.draw(&tools);
      typing.push_back(to_milliseconds(Clock::now() - start));
    }
    auto selecting = std::vector<double>();
    for(auto i = 0; i != TYPED_COUNT; ++i) {
      auto start = Clock::now();
      tools.key_press(KeyEvent(Qt::Key_Left, Qt::ShiftModifier, false, u""));
      stage.draw(&tools);
      selecting.push_back(to_milliseconds(Clock::now() - start));
    }
    auto typed = get_statistics(typing);
    auto selected = get_statistics(selecting);
    std::printf("  typing in a text of %zu characters: median %.1f ms, max "
      "%.1f ms; selecting with Shift+Left: median %.1f ms, max %.1f ms\n",
      length, typed.m_median, typed.m_maximum, selected.m_median,
      selected.m_maximum);
    tools.key_press(KeyEvent(Qt::Key_Escape, Qt::NoModifier, false, u""));
    stage.get_scene().set_edited_text(NodeId());
    while(editor.get_history().get_undo_count() != 0) {
      editor.undo();
    }
    stage.settle();
  }

  void time_files(const Document& document, const std::filesystem::path& path,
      const std::filesystem::path& folder, const TextMeasurer& measurer) {
    auto layout = make_xd_text_layout(get_default_font_library());
    auto start = Clock::now();
    auto previews = render_xd_previews(document, measurer);
    auto rendered = Clock::now();
    auto options = XdWriteOptions();
    options.m_layout = layout;
    options.m_name = path.stem().string() + '\x01';
    options.m_previews = std::move(previews);
    write_xd(document, folder / path.filename(), options);
    auto written = Clock::now();
    std::printf("  save as: previews %.1f ms, writing %.1f ms\n",
      to_milliseconds(rendered - start), to_milliseconds(written - rendered));
    auto artboards = get_export_artboards(document);
    for(auto format : {ExportFormat::PNG, ExportFormat::SVG,
        ExportFormat::PDF}) {
      auto export_options = ExportOptions();
      export_options.m_format = format;
      auto destination = folder / std::string(get_extension(format));
      std::filesystem::create_directories(destination);
      auto tasks = make_export_tasks(document, to_export_assets(artboards),
        export_options, QString::fromStdU16String(destination.u16string()),
        QString::fromStdU16String(path.stem().u16string()), measurer);
      start = Clock::now();
      auto result = run_export(document, tasks, export_options, measurer,
        [] (int, int) {
          return true;
        });
      std::printf("  export of %zu artboards to %s: %.1f ms (%zu files)\n",
        artboards.size(), std::string(get_extension(format)).c_str(),
        to_milliseconds(Clock::now() - start), result.m_written.size());
    }
  }
}

void Rellu::run_operations(const std::filesystem::path& path,
    const std::filesystem::path& folder, const std::string& phase) {
  auto document = Document();
  auto hold = DiscardHold();
  auto start = Clock::now();
  import_xd(path, document);
  std::printf("%s: %zu nodes, import %.1f ms\n",
    path.filename().string().c_str(), document.get_nodes().get_size(),
    to_milliseconds(Clock::now() - start));
  auto measurer = make_text_measurer(get_default_font_library());
  auto registry = CommandRegistry();
  add_standard_commands(registry, measurer);
  add_align_commands(registry, measurer);
  add_path_commands(
    registry, make_text_outliner(get_default_font_library()));
  add_repeat_grid_commands(registry, measurer);
  add_scroll_group_commands(registry, measurer);
  add_component_commands(registry, measurer);
  add_header_commands(registry, measurer);
  add_asset_commands(registry);
  auto editor = Editor(document);
  editor.get_history().set_text_measurer(measurer);
  auto stage = Stage(document);
  auto largest = NodeId();
  auto largest_size = std::size_t(0);
  for(auto& id : document.get_canvas()) {
    if(auto size = count_nodes(document, id); size > largest_size &&
        document.get(id).get_artboard()) {
      largest = id;
      largest_size = size;
    }
  }
  if(largest.is_nil()) {
    return;
  }
  auto group = NodeId();
  auto group_size = std::size_t(0);
  for(auto& child : document.get(largest).m_children) {
    if(auto size = count_nodes(document, child); size > group_size) {
      group = child;
      group_size = size;
    }
  }
  auto crowd = NodeId();
  auto crowd_size = std::size_t(0);
  visit_canvas(document, [&] (const Node& node) {
    if(node.m_children.size() > crowd_size && !node.get_reference() &&
        (node.get_artboard() || (node.get_group() &&
          !node.get_group()->m_repeat_grid &&
          !node.get_group()->m_component_instance))) {
      crowd = node.get_id();
      crowd_size = node.m_children.size();
    }
  });
  auto crowd_children = document.get(crowd).m_children;
  auto artboard_bounds = get_world_bounds(document, largest);
  auto clipboard = Clipboard(folder / "clipboard");
  auto layout = make_xd_text_layout(get_default_font_library());
  start = Clock::now();
  stage.get_scene().update();
  std::printf("  conversion of the canvas: %.1f ms\n",
    to_milliseconds(Clock::now() - start));
  if(phase == "open") {
    start = Clock::now();
    stage.look_at(stage.get_scene().get_drawing()->get_bounds());
    std::printf("  first settled drawing of the whole canvas: %.1f ms\n",
      to_milliseconds(Clock::now() - start));
    hold.release();
    return;
  }
  start = Clock::now();
  stage.look_at(*artboard_bounds);
  std::printf("  first drawing of the largest artboard (%zu nodes): %.1f "
    "ms\n", largest_size, to_milliseconds(Clock::now() - start));
  hold.release();
  if(!phase.empty() && phase != "edits") {
    if(phase == "memory") {
      std::printf("  idle frame: %.1f ms\n", stage.draw());
    } else if(phase == "typing") {
      time_typing(stage, editor, measurer);
    } else if(phase == "files") {
      time_files(document, path, folder, measurer);
    } else if(phase == "duplicate") {
      editor.get_selection().select(std::vector{group});
      for(auto i = 0; i != DUPLICATE_REPEATS; ++i) {
        stage.time("duplicate of the largest group", editor, [&] {
          return editor.execute(std::make_unique<DuplicateCommand>(
            std::vector{group}, Point(0, 0), DuplicateMode::DESIGN)) !=
            nullptr;
        });
      }
    }
    return;
  }
  time_availability("the largest group", registry, document,
    std::vector{group});
  time_availability("the most children", registry, document, crowd_children);
  editor.get_selection().select(std::vector{group});
  stage.time("duplicate of the largest group", editor, [&] {
    return editor.execute(std::make_unique<DuplicateCommand>(
      std::vector{group}, Point(0, 0), DuplicateMode::DESIGN)) != nullptr;
  });
  stage.time("copy of the largest group", editor, [&] {
    clipboard.copy(document, std::vector{group}, measurer, layout);
    return false;
  });
  stage.time("paste of the largest group", editor, [&] {
    auto target = PasteTarget();
    target.m_selection = std::vector{group};
    target.m_focus = largest;
    auto command = clipboard.make_paste_command(target);
    return command && editor.execute(std::move(command));
  });
  if(auto bounds = get_world_bounds(document, crowd)) {
    stage.look_at(*bounds);
  }
  std::printf("  container with the most children: %zu\n", crowd_size);
  editor.get_selection().select(crowd_children);
  auto is_grouped = false;
  stage.time("group of the most children", editor, [&] {
    is_grouped = execute(editor, registry, "object.group", crowd_children);
    return false;
  });
  if(is_grouped) {
    auto grouped = editor.get_selection().get_nodes();
    stage.time("ungroup of the group made", editor, [&] {
      execute(editor, registry, "object.ungroup", grouped);
      return false;
    });
    editor.undo();
    editor.undo();
    stage.settle();
  }
  editor.get_selection().select(crowd_children);
  for(auto name : {"object.align.left", "object.align.middle",
      "object.distribute.horizontally", "object.distribute.vertically",
      "object.path.convert", "object.path.outline_stroke"}) {
    stage.time(name, editor, [&] {
      return execute(editor, registry, name, crowd_children);
    });
  }
  auto operands = find_operands(document);
  if(operands.size() >= 2) {
    auto points = std::size_t(0);
    for(auto& operand : operands) {
      points += count_points(document.get(operand));
    }
    if(auto bounds = get_world_bounds(document, operands.front())) {
      stage.look_at(inflate(*bounds, bounds->m_width, bounds->m_height));
    }
    std::printf("  %zu boolean operands of %zu segments\n", operands.size(),
      points);
    editor.get_selection().select(operands);
    for(auto name : {"object.path.add", "object.path.subtract",
        "object.path.intersect", "object.path.exclude"}) {
      stage.time(name, editor, [&] {
        return execute(editor, registry, name, operands);
      });
    }
  }
  editor.get_selection().clear();
  time_component(stage, editor);
  time_repeat_grid(stage, editor);
  if(phase.empty()) {
    time_typing(stage, editor, measurer);
    time_files(document, path, folder, measurer);
  }
}
