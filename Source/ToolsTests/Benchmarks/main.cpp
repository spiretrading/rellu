#include <algorithm>
#include <chrono>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>
#include <QGuiApplication>
#include <QtPlugin>
#include <rhi/qrhi_platform.h>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Editor/Editor.hpp"
#include "Rellu/Io/XdImporters.hpp"
#include "Rellu/Rendering/CanvasRenderer.hpp"
#include "Rellu/Rendering/StripRasterizer.hpp"
#include "Rellu/Scene/Scene.hpp"
#include "Rellu/Scene/SceneBuilder.hpp"
#include "Rellu/Text/FontLibrary.hpp"
#include "Rellu/Text/TextLayout.hpp"
#include "Rellu/Tools/SelectionBox.hpp"
#include "Rellu/Tools/ToolManager.hpp"
#include "Rellu/Tools/ZoomAnimation.hpp"

Q_IMPORT_PLUGIN(QGifPlugin)
Q_IMPORT_PLUGIN(QJpegPlugin)
Q_IMPORT_PLUGIN(QOffscreenIntegrationPlugin)
Q_IMPORT_PLUGIN(QWindowsIntegrationPlugin)

using namespace Rellu;

namespace {
  constexpr auto HIT_COUNT = 5000;
  constexpr auto MARQUEE_COUNT = 200;
  constexpr auto DRAG_FRAMES = 60;
  constexpr auto SNAP_COUNT = 1000;
  constexpr auto NUDGE_COUNT = 30;
  constexpr auto REDRAW_COUNT = 10;
  constexpr auto RESIZE_FRAMES = 12;
  constexpr auto ZOOM_STEPS = 6;
  constexpr auto ITEM_SIZE = std::size_t(100);
  constexpr auto MAXIMUM_FRAMES = 2000;
  constexpr auto SCENE_BUDGET = std::chrono::milliseconds(8);
  constexpr auto RESCALE_BUDGET = std::chrono::milliseconds(400);
  const auto SIZE = QSize(1920, 1080);

  using Clock = std::chrono::steady_clock;

  double to_milliseconds(Clock::duration duration) {
    return std::chrono::duration<double, std::milli>(duration).count();
  }

  struct Statistics {
    double m_median;
    double m_maximum;
  };

  Statistics get_statistics(std::vector<double> values) {
    if(values.empty()) {
      return Statistics(0, 0);
    }
    std::sort(values.begin(), values.end());
    return Statistics(values[values.size() / 2], values.back());
  }

  class Harness {
    public:
      explicit Harness(Renderer& renderer)
          : m_renderer(&renderer) {
        auto parameters = QRhiD3D11InitParams();
        m_rhi.reset(QRhi::create(QRhi::D3D11, &parameters));
        if(!m_rhi) {
          throw std::runtime_error("Unable to create the QRhi.");
        }
        m_texture.reset(m_rhi->newTexture(
          QRhiTexture::RGBA8, SIZE, 1, QRhiTexture::RenderTarget));
        m_texture->create();
        m_depth_stencil.reset(m_rhi->newRenderBuffer(
          QRhiRenderBuffer::DepthStencil, SIZE, 1));
        m_depth_stencil->create();
        m_target.reset(m_rhi->newTextureRenderTarget(
          QRhiTextureRenderTargetDescription(
            QRhiColorAttachment(m_texture.get()), m_depth_stencil.get())));
        m_descriptor.reset(m_target->newCompatibleRenderPassDescriptor());
        m_target->setRenderPassDescriptor(m_descriptor.get());
        m_target->create();
        m_renderer->initialize(*m_rhi, *m_descriptor, 1);
      }

      ~Harness() {
        m_renderer->release();
      }

      double render() {
        auto start = Clock::now();
        auto buffer = static_cast<QRhiCommandBuffer*>(nullptr);
        m_rhi->beginOffscreenFrame(&buffer);
        m_renderer->render(*buffer, *m_target, 1);
        m_rhi->endOffscreenFrame();
        return to_milliseconds(Clock::now() - start);
      }

    private:
      Renderer* m_renderer;
      std::unique_ptr<QRhi> m_rhi;
      std::unique_ptr<QRhiTexture> m_texture;
      std::unique_ptr<QRhiRenderBuffer> m_depth_stencil;
      std::unique_ptr<QRhiRenderPassDescriptor> m_descriptor;
      std::unique_ptr<QRhiTextureRenderTarget> m_target;
  };

  std::size_t count_nodes(const Document& document, const NodeId& id) {
    auto count = std::size_t(1);
    for(auto& child : document.get(id).m_children) {
      count += count_nodes(document, child);
    }
    return count;
  }

  std::optional<NodeId> find_shape(
      const Document& document, const NodeId& id, int depth) {
    auto node = document.find(id);
    if(!node || depth > 64 || !node->m_header.m_is_visible ||
        node->m_header.m_is_locked) {
      return std::nullopt;
    }
    if(auto shape = node->get_shape()) {
      if(std::holds_alternative<SolidFill>(shape->m_style.m_fill)) {
        return id;
      }
    }
    auto& children = node->m_children;
    for(auto i = children.rbegin(); i != children.rend(); ++i) {
      if(auto shape = find_shape(document, *i, depth + 1)) {
        return shape;
      }
    }
    return std::nullopt;
  }

  PointerEvent make_event(Point position, Qt::MouseButton button,
      Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers) {
    return PointerEvent(position, button, buttons, modifiers);
  }

  void drag(const char* name, Document& document, Scene& scene,
      CanvasRenderer& renderer, Harness& harness, ToolManager& tools,
      Point start, Qt::KeyboardModifiers modifiers) {
    tools.press(
      make_event(start, Qt::LeftButton, Qt::LeftButton, modifiers));
    auto& selection = tools.get_context().get_editor().get_selection();
    auto selected = selection.is_empty() ? NodeId() : selection.get_nodes()[0];
    auto size = std::size_t(0);
    if(!selected.is_nil()) {
      size = count_nodes(document, selected);
    }
    auto tool_times = std::vector<double>();
    auto scene_times = std::vector<double>();
    auto render_times = std::vector<double>();
    auto totals = std::vector<double>();
    auto view = renderer.get_view();
    auto region = Rect(-view.m_tx, -view.m_ty, SIZE.width(), SIZE.height());
    for(auto i = 1; i <= DRAG_FRAMES; ++i) {
      auto frame_start = Clock::now();
      tools.move(make_event(start + Point(3 * i, 2 * i), Qt::NoButton,
        Qt::LeftButton, Qt::NoModifier));
      auto moved = Clock::now();
      renderer.invalidate(scene.update(region, SCENE_BUDGET));
      auto updated = Clock::now();
      renderer.set_overlay(tools.draw());
      auto render = harness.render();
      auto rendered = Clock::now();
      tool_times.push_back(to_milliseconds(moved - frame_start));
      scene_times.push_back(to_milliseconds(updated - moved));
      render_times.push_back(render);
      totals.push_back(to_milliseconds(rendered - frame_start));
    }
    auto release_start = Clock::now();
    tools.release(make_event(start + Point(3 * DRAG_FRAMES, 2 * DRAG_FRAMES),
      Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    auto release = to_milliseconds(Clock::now() - release_start);
    auto tool = get_statistics(tool_times);
    auto update = get_statistics(scene_times);
    auto render = get_statistics(render_times);
    auto total = get_statistics(totals);
    std::printf("  drag %s (%zu nodes moved, %zu undo steps): frame median "
      "%.2f ms, max %.2f ms; tools %.2f (max %.2f), scene %.2f (max %.2f), "
      "render %.2f (max %.2f); release %.2f ms\n", name, size,
      tools.get_context().get_editor().get_history().get_undo_count(),
      total.m_median, total.m_maximum, tool.m_median, tool.m_maximum,
      update.m_median, update.m_maximum, render.m_median, render.m_maximum,
      release);
  }

  void nudge(const char* name, Scene& scene, CanvasRenderer& renderer,
      Harness& harness, ToolManager& tools, int key,
      Qt::KeyboardModifiers modifiers) {
    auto tool_times = std::vector<double>();
    auto scene_times = std::vector<double>();
    auto totals = std::vector<double>();
    auto view = renderer.get_view();
    auto region = Rect(-view.m_tx, -view.m_ty, SIZE.width(), SIZE.height());
    auto event = KeyEvent();
    event.m_key = key;
    event.m_modifiers = modifiers;
    for(auto i = 0; i != NUDGE_COUNT; ++i) {
      auto frame_start = Clock::now();
      tools.key_press(event);
      tools.key_release(event);
      auto pressed = Clock::now();
      renderer.invalidate(scene.update(region, SCENE_BUDGET));
      auto updated = Clock::now();
      renderer.set_overlay(tools.draw());
      harness.render();
      tool_times.push_back(to_milliseconds(pressed - frame_start));
      scene_times.push_back(to_milliseconds(updated - pressed));
      totals.push_back(to_milliseconds(Clock::now() - frame_start));
    }
    auto tool = get_statistics(tool_times);
    auto update = get_statistics(scene_times);
    auto total = get_statistics(totals);
    std::printf("  nudge %s (%zu undo steps): frame median %.2f ms, max "
      "%.2f ms; tools %.2f (max %.2f), scene %.2f (max %.2f)\n", name,
      tools.get_context().get_editor().get_history().get_undo_count(),
      total.m_median, total.m_maximum, tool.m_median, tool.m_maximum,
      update.m_median, update.m_maximum);
  }

  void time_history(Editor& editor) {
    auto start = Clock::now();
    editor.undo();
    auto undone = Clock::now();
    editor.redo();
    auto redone = Clock::now();
    std::printf("  undo of the last edit %.2f ms, redo %.2f ms\n",
      to_milliseconds(undone - start), to_milliseconds(redone - undone));
  }

  std::optional<NodeId> find_stack_item(
      const Document& document, const NodeId& id, int depth) {
    auto node = document.find(id);
    if(!node || depth > 64 || !node->m_header.m_is_visible ||
        node->m_header.m_is_locked) {
      return std::nullopt;
    }
    auto& children = node->m_children;
    for(auto i = children.rbegin(); i != children.rend(); ++i) {
      if(auto item = find_stack_item(document, *i, depth + 1)) {
        return item;
      }
    }
    auto parent = document.find(node->m_parent);
    auto group = parent ? parent->get_group() : nullptr;
    if(group && group->m_stack && count_nodes(document, id) <= ITEM_SIZE &&
        find_shape(document, id, 0)) {
      return id;
    }
    return std::nullopt;
  }

  Rect get_view_region(const Matrix& view) {
    auto inverse = *invert(view);
    auto top_left = inverse.map(Point(0, 0));
    auto bottom_right = inverse.map(Point(SIZE.width(), SIZE.height()));
    return Rect(top_left.m_x, top_left.m_y, bottom_right.m_x - top_left.m_x,
      bottom_right.m_y - top_left.m_y);
  }

  void settle(Scene& scene, CanvasRenderer& renderer, Harness& harness) {
    auto region = get_view_region(renderer.get_view());
    auto i = 0;
    do {
      renderer.invalidate(scene.update(region, SCENE_BUDGET));
      harness.render();
    } while(++i != MAXIMUM_FRAMES &&
      (!scene.is_current() || !renderer.is_complete()));
  }

  struct Redraw {
    std::vector<double> m_firsts;
    std::vector<double> m_totals;
    std::vector<double> m_tools;
    std::vector<double> m_scene;
    std::vector<double> m_render;
  };

  void rasterize(Scene& scene, CanvasRenderer& renderer, Harness& harness) {
    auto region = get_view_region(renderer.get_view());
    auto i = 0;
    do {
      if(!scene.is_current()) {
        renderer.invalidate(scene.update(region, SCENE_BUDGET));
      } else {
        renderer.invalidate(scene.rasterize(region, SCENE_BUDGET));
      }
      harness.render();
    } while(++i != MAXIMUM_FRAMES && (!scene.is_current() ||
      !scene.is_rasterized() || !renderer.is_complete()));
  }

  void measure(Scene& scene, CanvasRenderer& renderer, Harness& harness,
      ToolManager& tools, Clock::time_point start, Redraw& redraw) {
    auto region = get_view_region(renderer.get_view());
    auto handled = Clock::now();
    renderer.invalidate(scene.update(region, SCENE_BUDGET));
    auto updated = Clock::now();
    renderer.set_overlay(tools.draw());
    auto render = harness.render();
    redraw.m_firsts.push_back(to_milliseconds(Clock::now() - start));
    redraw.m_tools.push_back(to_milliseconds(handled - start));
    redraw.m_scene.push_back(to_milliseconds(updated - handled));
    redraw.m_render.push_back(render);
    for(auto i = 0; i != MAXIMUM_FRAMES && (!scene.is_current() ||
        !renderer.get_tiles().is_view_complete()); ++i) {
      renderer.invalidate(scene.update(region, SCENE_BUDGET));
      renderer.set_overlay(tools.draw());
      harness.render();
    }
    redraw.m_totals.push_back(to_milliseconds(Clock::now() - start));
    rasterize(scene, renderer, harness);
  }

  void report(const char* name, const Redraw& redraw) {
    std::printf("  redraw %s: first frame median %.2f ms, max %.2f ms; tools "
      "%.2f, scene %.2f, render %.2f; until drawn median %.2f ms\n", name,
      get_statistics(redraw.m_firsts).m_median,
      get_statistics(redraw.m_firsts).m_maximum,
      get_statistics(redraw.m_tools).m_median,
      get_statistics(redraw.m_scene).m_median,
      get_statistics(redraw.m_render).m_median,
      get_statistics(redraw.m_totals).m_median);
  }

  void redraw_drag(const char* name, Scene& scene, CanvasRenderer& renderer,
      Harness& harness, ToolManager& tools, Point start,
      Qt::KeyboardModifiers modifiers) {
    rasterize(scene, renderer, harness);
    tools.press(make_event(start, Qt::LeftButton, Qt::LeftButton, modifiers));
    tools.move(make_event(start + Point(6, 0), Qt::NoButton, Qt::LeftButton,
      Qt::NoModifier));
    rasterize(scene, renderer, harness);
    auto redraw = Redraw();
    for(auto i = 1; i <= REDRAW_COUNT; ++i) {
      auto move_start = Clock::now();
      tools.move(make_event(start + Point(6 + 12 * i, 0), Qt::NoButton,
        Qt::LeftButton, Qt::NoModifier));
      measure(scene, renderer, harness, tools, move_start, redraw);
    }
    tools.release(make_event(start + Point(6 + 12 * REDRAW_COUNT, 0),
      Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    rasterize(scene, renderer, harness);
    report(name, redraw);
  }

  void redraw_nudge(const char* name, Scene& scene, CanvasRenderer& renderer,
      Harness& harness, ToolManager& tools) {
    rasterize(scene, renderer, harness);
    auto event = KeyEvent();
    event.m_key = Qt::Key_Right;
    auto redraw = Redraw();
    for(auto i = 0; i != REDRAW_COUNT; ++i) {
      auto press_start = Clock::now();
      tools.key_press(event);
      tools.key_release(event);
      measure(scene, renderer, harness, tools, press_start, redraw);
    }
    report(name, redraw);
  }

  void time_redraw(const char* name, Scene& scene, CanvasRenderer& renderer,
      Harness& harness, const Rect& region, Clock::time_point start,
      Clock::time_point handled) {
    renderer.invalidate(scene.update(region, SCENE_BUDGET));
    auto updated = Clock::now();
    auto render = harness.render();
    auto first = to_milliseconds(Clock::now() - start);
    for(auto i = 0; i != MAXIMUM_FRAMES && (!scene.is_current() ||
        !renderer.get_tiles().is_view_complete()); ++i) {
      renderer.invalidate(scene.update(region, SCENE_BUDGET));
      harness.render();
    }
    std::printf("  %s: %.2f ms, first frame %.2f ms (scene %.2f, render "
      "%.2f), until drawn %.2f ms\n", name,
      to_milliseconds(handled - start), first,
      to_milliseconds(updated - handled), render,
      to_milliseconds(Clock::now() - start));
  }

  void time_rasterized_redraw(const char* name, Scene& scene,
      CanvasRenderer& renderer, Harness& harness, const Rect& region,
      Clock::time_point start, Clock::time_point handled) {
    auto scene_time = 0.0;
    auto render_time = 0.0;
    auto frames = 0;
    do {
      auto update_start = Clock::now();
      renderer.invalidate(scene.update_rasterized(region, RESCALE_BUDGET));
      scene_time += to_milliseconds(Clock::now() - update_start);
      render_time += harness.render();
      ++frames;
    } while(frames != MAXIMUM_FRAMES && (!scene.is_current() ||
      !renderer.get_tiles().is_view_complete()));
    std::printf("  %s: %.2f ms, until drawn %.2f ms in %d "
      "frames (scene %.2f, render %.2f)\n", name,
      to_milliseconds(handled - start), to_milliseconds(Clock::now() - start),
      frames, scene_time, render_time);
  }

  void resize_group(const char* name, Editor& editor, Scene& scene,
      CanvasRenderer& renderer, Harness& harness, const NodeId& group) {
    auto& document = editor.get_document();
    auto tools = ToolManager(editor, [] (const Text& text) {
      return measure_text(text, get_default_font_library());
    });
    auto extent = *get_world_bounds(document, group);
    auto fit = 0.8 * std::min(
      SIZE.width() / extent.m_width, SIZE.height() / extent.m_height);
    auto view = make_translation(SIZE.width() / 2.0, SIZE.height() / 2.0) *
      make_scale(fit, fit) * make_translation(
        -extent.get_center().m_x, -extent.get_center().m_y);
    renderer.set_view(view);
    tools.set_view(view, 1, Size(SIZE.width(), SIZE.height()));
    auto region = get_view_region(view);
    scene.set_text_transform(make_scale(fit, fit));
    scene.set_text_region(inflate(region, region.m_width, region.m_height));
    rasterize(scene, renderer, harness);
    while(!editor.get_context().get_container().is_nil()) {
      editor.get_context().exit();
    }
    editor.get_selection().select(std::vector{group});
    auto box = get_selection_box(
      document, std::vector{group}, tools.get_context().get_text_measurer());
    if(!box) {
      return;
    }
    auto handle = view.map(box->m_transform.map(
      Point(box->m_rect.get_right(), box->m_rect.get_center().m_y)));
    tools.move(
      make_event(handle, Qt::NoButton, Qt::NoButton, Qt::NoModifier));
    tools.press(
      make_event(handle, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    auto tool_times = std::vector<double>();
    auto scene_times = std::vector<double>();
    auto render_times = std::vector<double>();
    auto totals = std::vector<double>();
    for(auto i = 1; i <= RESIZE_FRAMES; ++i) {
      auto frame_start = Clock::now();
      tools.move(make_event(handle + Point(4 * i, 0), Qt::NoButton,
        Qt::LeftButton, Qt::NoModifier));
      auto moved = Clock::now();
      renderer.invalidate(scene.update(region, SCENE_BUDGET));
      auto updated = Clock::now();
      renderer.set_overlay(tools.draw());
      render_times.push_back(harness.render());
      tool_times.push_back(to_milliseconds(moved - frame_start));
      scene_times.push_back(to_milliseconds(updated - moved));
      totals.push_back(to_milliseconds(Clock::now() - frame_start));
    }
    auto release_start = Clock::now();
    tools.release(make_event(handle + Point(4 * RESIZE_FRAMES, 0),
      Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    time_redraw("release", scene, renderer, harness, region, release_start,
      Clock::now());
    auto total = get_statistics(totals);
    auto tool = get_statistics(tool_times);
    std::printf("  resize %s (%zu nodes): frame median %.2f ms, max %.2f ms; "
      "tools %.2f (max %.2f), scene %.2f, render %.2f\n", name,
      count_nodes(document, group), total.m_median, total.m_maximum,
      tool.m_median, tool.m_maximum, get_statistics(scene_times).m_median,
      get_statistics(render_times).m_median);
    rasterize(scene, renderer, harness);
    for(auto i = 0; i != 2; ++i) {
      auto undo_start = Clock::now();
      editor.undo();
      time_rasterized_redraw("undo of the resize", scene, renderer, harness,
        region, undo_start, Clock::now());
      rasterize(scene, renderer, harness);
      auto redo_start = Clock::now();
      editor.redo();
      time_rasterized_redraw("redo of the resize", scene, renderer, harness,
        region, redo_start, Clock::now());
      rasterize(scene, renderer, harness);
    }
    scene.set_text_transform(std::nullopt);
    scene.set_text_region(std::nullopt);
    editor.undo();
    editor.get_selection().clear();
    settle(scene, renderer, harness);
  }

  void zoom_steps(const char* name, Scene& scene, CanvasRenderer& renderer,
      Harness& harness, double factor) {
    rasterize(scene, renderer, harness);
    auto& tiles = renderer.get_tiles();
    auto frames = std::vector<double>();
    auto sharps = std::vector<double>();
    for(auto i = 0; i != ZOOM_STEPS; ++i) {
      auto origin = renderer.get_view();
      auto animation = ZoomAnimation();
      animation.zoom(origin.m_a, factor);
      auto center = Point(SIZE.width() / 2.0, SIZE.height() / 2.0);
      tiles.set_transient(true);
      auto view = origin;
      for(auto frame = 1; animation.is_active(); ++frame) {
        auto zoom = animation.step(frame) / origin.m_a;
        view = make_translation(center.m_x, center.m_y) *
          make_scale(zoom, zoom) *
          make_translation(-center.m_x, -center.m_y) * origin;
        auto frame_start = Clock::now();
        renderer.set_view(view);
        harness.render();
        frames.push_back(to_milliseconds(Clock::now() - frame_start));
      }
      auto start = Clock::now();
      auto region = get_view_region(view);
      scene.set_text_transform(make_scale(view.m_a, view.m_a));
      scene.set_text_region(inflate(region, region.m_width, region.m_height));
      auto count = 0;
      do {
        renderer.invalidate(scene.update_rasterized(region, RESCALE_BUDGET));
        tiles.set_transient(!scene.is_current());
        harness.render();
      } while(++count != MAXIMUM_FRAMES && (!scene.is_current() ||
        !tiles.is_view_complete()));
      sharps.push_back(to_milliseconds(Clock::now() - start));
      rasterize(scene, renderer, harness);
    }
    auto frame = get_statistics(frames);
    std::printf("  zoom %s by %.2f: animation frame median %.2f ms, max "
      "%.2f ms; sharp after the animation in", name, factor, frame.m_median,
      frame.m_maximum);
    for(auto sharp : sharps) {
      std::printf(" %.0f", sharp);
    }
    std::printf(" ms\n");
  }

  void drag_marquee(const char* name, Editor& editor, Scene& scene,
      CanvasRenderer& renderer, Harness& harness, ToolManager& tools,
      Point start, Point end, Qt::KeyboardModifiers modifiers) {
    auto& selection = editor.get_selection();
    auto ghosts = selection.subscribe([&] {
      scene.set_ghosts(selection.get_nodes());
    });
    settle(scene, renderer, harness);
    tools.press(make_event(start, Qt::LeftButton, Qt::LeftButton, modifiers));
    auto tool_times = std::vector<double>();
    auto scene_times = std::vector<double>();
    auto draw_times = std::vector<double>();
    auto render_times = std::vector<double>();
    auto totals = std::vector<double>();
    auto region = get_view_region(renderer.get_view());
    auto changes = 0;
    for(auto i = 1; i <= DRAG_FRAMES; ++i) {
      auto previous = selection.get_nodes();
      auto frame_start = Clock::now();
      tools.move(make_event(start + (static_cast<double>(i) / DRAG_FRAMES) *
        (end - start), Qt::NoButton, Qt::LeftButton, modifiers));
      auto moved = Clock::now();
      renderer.invalidate(scene.update(region, SCENE_BUDGET));
      auto updated = Clock::now();
      renderer.set_overlay(tools.draw());
      auto drawn = Clock::now();
      auto render = harness.render();
      auto rendered = Clock::now();
      if(selection.get_nodes() != previous) {
        ++changes;
      }
      tool_times.push_back(to_milliseconds(moved - frame_start));
      scene_times.push_back(to_milliseconds(updated - moved));
      draw_times.push_back(to_milliseconds(drawn - updated));
      render_times.push_back(render);
      totals.push_back(to_milliseconds(rendered - frame_start));
    }
    auto size = selection.get_size();
    tools.release(
      make_event(end, Qt::LeftButton, Qt::NoButton, modifiers));
    auto tool = get_statistics(tool_times);
    auto update = get_statistics(scene_times);
    auto draw = get_statistics(draw_times);
    auto render = get_statistics(render_times);
    auto total = get_statistics(totals);
    std::printf("  marquee %s (%zu selected, %d changes): frame median "
      "%.2f ms, max %.2f ms; tools %.2f (max %.2f), scene %.2f (max %.2f), "
      "overlay %.2f (max %.2f), render %.2f (max %.2f)\n", name, size,
      changes, total.m_median, total.m_maximum, tool.m_median,
      tool.m_maximum, update.m_median, update.m_maximum, draw.m_median,
      draw.m_maximum, render.m_median, render.m_maximum);
    selection.clear();
    settle(scene, renderer, harness);
  }

  void run(const std::filesystem::path& path) {
    auto document = Document();
    auto start = Clock::now();
    import_xd(path, document);
    std::printf("%s: %zu nodes, %zu top-level nodes, import %.1f ms\n",
      path.filename().string().c_str(), document.get_nodes().get_size(),
      document.get_canvas().size(), to_milliseconds(Clock::now() - start));
    {
      auto prepared = HitTester(document);
      auto calls = 1;
      start = Clock::now();
      while(!prepared.prepare(std::chrono::milliseconds(8))) {
        ++calls;
      }
      std::printf("  prepare: %.1f ms in %d slices of 8 ms\n",
        to_milliseconds(Clock::now() - start), calls);
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tester = tools.get_hit_tester();
    auto bounds = Rect(0, 0, 0, 0);
    for(auto& id : document.get_canvas()) {
      if(auto extent = get_world_bounds(document, id)) {
        bounds = unite(bounds, *extent);
      }
    }
    auto random = std::mt19937(11);
    auto x = std::uniform_real_distribution<double>(
      bounds.get_left(), bounds.get_right());
    auto y = std::uniform_real_distribution<double>(
      bounds.get_top(), bounds.get_bottom());
    auto times = std::vector<double>();
    auto hits = 0;
    start = Clock::now();
    for(auto i = 0; i != HIT_COUNT; ++i) {
      auto hit_start = Clock::now();
      if(!tester.hit(Point(x(random), y(random)), 3).is_nil()) {
        ++hits;
      }
      times.push_back(to_milliseconds(Clock::now() - hit_start));
    }
    auto cold = get_statistics(times);
    std::printf("  cold hits: %d of %d hit, total %.1f ms, median %.4f ms, "
      "max %.2f ms\n", hits, HIT_COUNT, to_milliseconds(Clock::now() - start),
      cold.m_median, cold.m_maximum);
    times.clear();
    hits = 0;
    for(auto i = 0; i != HIT_COUNT; ++i) {
      auto hit_start = Clock::now();
      if(!tester.hit(Point(x(random), y(random)), 3).is_nil()) {
        ++hits;
      }
      times.push_back(to_milliseconds(Clock::now() - hit_start));
    }
    auto warm = get_statistics(times);
    std::printf("  warm hits: %d of %d hit, median %.4f ms, max %.3f ms\n",
      hits, HIT_COUNT, warm.m_median, warm.m_maximum);
    times.clear();
    auto selected = std::size_t(0);
    auto& canvas = document.get_canvas();
    for(auto i = 0; i != MARQUEE_COUNT; ++i) {
      auto& id = canvas[i % canvas.size()];
      auto artboard = document.get(id).get_artboard();
      auto query_start = Clock::now();
      if(artboard) {
        auto& frame = artboard->m_frame;
        selected += tester.query(id, Rect(frame.m_x, frame.m_y,
          frame.m_width / 2, frame.m_height / 2)).size();
      } else {
        selected += tester.query(NodeId(), Rect(x(random), y(random),
          bounds.m_width / 10, bounds.m_height / 10)).size();
      }
      times.push_back(to_milliseconds(Clock::now() - query_start));
    }
    auto marquee = get_statistics(times);
    std::printf("  marquee queries: %zu nodes selected, median %.4f ms, max "
      "%.3f ms\n", selected, marquee.m_median, marquee.m_maximum);
    auto largest = NodeId();
    auto largest_size = std::size_t(0);
    for(auto& id : canvas) {
      if(!document.get(id).get_artboard()) {
        continue;
      }
      auto size = count_nodes(document, id);
      if(size > largest_size) {
        largest = id;
        largest_size = size;
      }
    }
    auto shape = std::optional<NodeId>();
    if(!largest.is_nil()) {
      shape = find_shape(document, largest, 0);
    }
    if(!shape) {
      return;
    }
    auto shape_bounds = *get_world_bounds(document, *shape);
    auto center = shape_bounds.get_center();
    auto view = make_translation(SIZE.width() / 2.0 - center.m_x,
      SIZE.height() / 2.0 - center.m_y);
    auto scene = Scene(document, StripRasterizer::TOLERANCE);
    start = Clock::now();
    scene.update();
    std::printf("  largest artboard %zu nodes; scene %.1f ms\n", largest_size,
      to_milliseconds(Clock::now() - start));
    {
      auto builder = SceneBuilder(document, StripRasterizer::TOLERANCE);
      builder.build(largest);
      start = Clock::now();
      auto list = std::make_shared<const DrawList>(builder.build(largest));
      auto built = Clock::now();
      auto drawing = Drawing();
      drawing.set_lists({list});
      std::printf("  rebuild of the largest artboard %.2f ms (%zu commands), "
        "indexing %.2f ms\n", to_milliseconds(built - start), list->size(),
        to_milliseconds(Clock::now() - built));
      auto sizes = std::vector<std::size_t>();
      for(auto& child : document.get(largest).m_children) {
        sizes.push_back(count_nodes(document, child));
      }
      std::sort(sizes.rbegin(), sizes.rend());
      std::printf("  %zu children, largest:", sizes.size());
      for(auto i = std::size_t(0); i != std::min<std::size_t>(5, sizes.size());
          ++i) {
        std::printf(" %zu", sizes[i]);
      }
      std::printf("\n");
    }
    auto renderer = CanvasRenderer();
    renderer.set_drawing(scene.get_drawing());
    renderer.set_view(view);
    auto harness = Harness(renderer);
    for(auto i = 0; i != MAXIMUM_FRAMES && !renderer.is_complete(); ++i) {
      harness.render();
    }
    tools.set_view(view, 1, Size(SIZE.width(), SIZE.height()));
    auto idle = std::vector<double>();
    for(auto i = 0; i != 10; ++i) {
      renderer.set_overlay(tools.draw());
      idle.push_back(harness.render());
    }
    std::printf("  idle frame with overlay %.2f ms\n",
      get_statistics(idle).m_median);
    auto hover_times = std::vector<double>();
    for(auto i = 0; i != 200; ++i) {
      auto hover_start = Clock::now();
      tools.move(make_event(Point(SIZE.width() * (i % 20) / 20.0,
        SIZE.height() * (i / 20) / 10.0), Qt::NoButton, Qt::NoButton,
        Qt::NoModifier));
      hover_times.push_back(to_milliseconds(Clock::now() - hover_start));
    }
    auto hover = get_statistics(hover_times);
    std::printf("  hover: median %.3f ms, max %.3f ms\n", hover.m_median,
      hover.m_maximum);
    auto measure_snapping = [&] (const NodeId& moved) {
      auto& snap = tools.get_context().get_snap_service();
      auto container = document.get(moved).m_parent;
      auto extent = get_world_bounds(document, moved);
      if(!extent) {
        return;
      }
      auto moved_bounds = *extent;
      start = Clock::now();
      snap.begin(container, std::vector{moved});
      snap.snap_move(moved_bounds, Point(1, 1), Qt::NoModifier);
      auto collection = to_milliseconds(Clock::now() - start);
      auto snap_times = std::vector<double>();
      for(auto i = 0; i != SNAP_COUNT; ++i) {
        auto snap_start = Clock::now();
        snap.snap_move(moved_bounds, Point(0.37 * i, 0.53 * i),
          Qt::NoModifier);
        snap_times.push_back(to_milliseconds(Clock::now() - snap_start));
      }
      snap.end();
      auto snapping = get_statistics(snap_times);
      std::printf("  smart guides among %zu siblings: collection %.2f ms, "
        "snap median %.4f ms, max %.3f ms\n",
        document.get(container).m_children.size(), collection,
        snapping.m_median, snapping.m_maximum);
    };
    measure_snapping(*shape);
    if(!document.get(largest).m_children.empty()) {
      measure_snapping(document.get(largest).m_children.front());
    }
    auto press = view.map(center);
    drag("deep", document, scene, renderer, harness, tools, press,
      Qt::ControlModifier);
    editor.get_selection().clear();
    editor.get_context().set_hover(NodeId());
    drag("top-level", document, scene, renderer, harness, tools,
      view.map(center + Point(3 * DRAG_FRAMES, 2 * DRAG_FRAMES)),
      Qt::NoModifier);
    time_history(editor);
    editor.get_selection().clear();
    editor.get_context().set_hover(NodeId());
    auto set_view = [&] (const Matrix& matrix) {
      renderer.set_view(matrix);
      tools.set_view(matrix, 1, Size(SIZE.width(), SIZE.height()));
      settle(scene, renderer, harness);
    };
    if(auto item = find_stack_item(document, largest, 0)) {
      auto& stack = *document.get(document.get(*item).m_parent).get_group()->
        m_stack;
      auto key = Qt::Key_Right;
      if(stack.m_orientation == Orientation::HORIZONTAL) {
        key = Qt::Key_Down;
      }
      auto target = *get_world_bounds(document, *find_shape(document, *item,
        0));
      auto item_center = target.get_center();
      auto item_view = make_translation(SIZE.width() / 2.0 - item_center.m_x,
        SIZE.height() / 2.0 - item_center.m_y);
      set_view(item_view);
      while(!editor.get_context().get_container().is_nil()) {
        editor.get_context().exit();
      }
      editor.get_selection().select(std::vector{*item});
      drag("stack item", document, scene, renderer, harness, tools,
        item_view.map(item_center), Qt::NoModifier);
      time_history(editor);
      editor.get_selection().select(std::vector{*item});
      if(auto box = get_selection_box(document, std::vector{*item},
          tools.get_context().get_text_measurer())) {
        drag("resizing stack item", document, scene, renderer, harness, tools,
          item_view.map(box->m_transform.map(box->m_rect.get_bottom_right())),
          Qt::NoModifier);
        time_history(editor);
      }
      editor.get_selection().select(std::vector{*item});
      nudge("stack item", scene, renderer, harness, tools, key,
        Qt::NoModifier);
      editor.get_selection().clear();
      editor.get_context().set_hover(NodeId());
    }
    auto group = NodeId();
    for(auto& child : document.get(largest).m_children) {
      if(group.is_nil() ||
          count_nodes(document, child) > count_nodes(document, group)) {
        group = child;
      }
    }
    if(auto inner = find_shape(document, group, 0)) {
      auto inner_center = get_world_bounds(document, *inner)->get_center();
      auto group_view = make_translation(SIZE.width() / 2.0 - inner_center.m_x,
        SIZE.height() / 2.0 - inner_center.m_y);
      set_view(group_view);
      while(!editor.get_context().get_container().is_nil()) {
        editor.get_context().exit();
      }
      editor.get_selection().select(std::vector{group});
      drag("largest group", document, scene, renderer, harness, tools,
        group_view.map(inner_center), Qt::NoModifier);
      time_history(editor);
      resize_group("of the largest group by its right handle", editor, scene,
        renderer, harness, group);
      editor.get_selection().clear();
      editor.get_context().set_hover(NodeId());
    }
    set_view(view);
    editor.get_selection().select(std::vector{*shape});
    nudge("deep", scene, renderer, harness, tools, Qt::Key_Right,
      Qt::NoModifier);
    nudge("deep with Shift", scene, renderer, harness, tools, Qt::Key_Down,
      Qt::ShiftModifier);
    time_history(editor);
    editor.get_selection().clear();
    editor.get_context().set_hover(NodeId());
    auto& frame = document.get(largest).get_artboard()->m_frame;
    auto background = std::optional<Point>();
    for(auto i = 1; i != 20 && !background; ++i) {
      for(auto j = 1; j != 20 && !background; ++j) {
        auto point = Point(frame.m_x + frame.m_width * j / 20,
          frame.m_y + frame.m_height * i / 20);
        if(tester.hit(point, 3) == largest) {
          background = point;
        }
      }
    }
    if(background) {
      drag_marquee("inside the largest artboard", editor, scene, renderer,
        harness, tools, view.map(*background), view.map(*background) +
        Point(0.4 * SIZE.width(), 0.4 * SIZE.height()), Qt::NoModifier);
    }
    auto fit = 0.9 * std::min(SIZE.width() / bounds.m_width,
      SIZE.height() / bounds.m_height);
    auto overview =
      make_translation(SIZE.width() / 2.0, SIZE.height() / 2.0) *
      make_scale(fit, fit) * make_translation(
        -bounds.get_center().m_x, -bounds.get_center().m_y);
    renderer.set_view(overview);
    tools.set_view(overview, 1, Size(SIZE.width(), SIZE.height()));
    settle(scene, renderer, harness);
    hover_times.clear();
    for(auto i = 0; i != 200; ++i) {
      auto hover_start = Clock::now();
      tools.move(make_event(Point(SIZE.width() * (i % 20) / 20.0,
        SIZE.height() * (i / 20) / 10.0), Qt::NoButton, Qt::NoButton,
        Qt::NoModifier));
      hover_times.push_back(to_milliseconds(Clock::now() - hover_start));
    }
    hover = get_statistics(hover_times);
    std::printf("  overview at %.3f: hover median %.3f ms, max %.3f ms\n",
      fit, hover.m_median, hover.m_maximum);
    auto corner = Point(5, 5);
    auto across = Point(0.6 * SIZE.width(), 0.7 * SIZE.height());
    drag_marquee("over the overview", editor, scene, renderer, harness, tools,
      corner, across, Qt::NoModifier);
    drag_marquee("over the overview with Shift", editor, scene, renderer,
      harness, tools, corner, across, Qt::ShiftModifier);
    editor.get_selection().clear();
    editor.get_context().set_hover(NodeId());
    scene.set_text_transform(make_scale(fit, fit));
    scene.set_text_region(get_view_region(overview));
    redraw_drag("of a deep shape over the overview", scene, renderer, harness,
      tools, overview.map(get_world_bounds(document, *shape)->get_center()),
      Qt::ControlModifier);
    redraw_nudge("of a deep shape over the overview", scene, renderer,
      harness, tools);
    while(!editor.get_context().get_container().is_nil()) {
      editor.get_context().exit();
    }
    if(auto inner = find_shape(document, group, 0)) {
      editor.get_selection().select(std::vector{group});
      redraw_drag("of the largest group over the overview", scene, renderer,
        harness, tools, overview.map(
          get_world_bounds(document, *inner)->get_center()), Qt::NoModifier);
    }
    editor.get_selection().clear();
    scene.set_ghosts({});
    renderer.set_overlay(CanvasOverlay());
    renderer.set_view(overview);
    zoom_steps("in from the overview", scene, renderer, harness, 1.3);
    zoom_steps("out to the overview", scene, renderer, harness, 1 / 1.3);
  }
}

int main(int argc, char** argv) {
  auto platform = std::string("-platform");
  auto offscreen = std::string("offscreen");
  auto arguments = std::vector<char*>(argv, argv + argc);
  arguments.insert(arguments.begin() + 1, {platform.data(), offscreen.data()});
  argc = static_cast<int>(arguments.size());
  arguments.push_back(nullptr);
  argv = arguments.data();
  auto application = QGuiApplication(argc, argv);
  auto paths = std::vector<std::filesystem::path>();
  for(auto i = 1; i < argc; ++i) {
    paths.push_back(std::filesystem::path(argv[i]));
  }
  if(paths.empty()) {
    std::fprintf(stderr, "Usage: ToolsBenchmarks <xd file>...\n");
    return 2;
  }
  try {
    for(auto& path : paths) {
      run(path);
    }
  } catch(const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
  }
  return 0;
}
