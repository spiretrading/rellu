#include <algorithm>
#include <cmath>
#include <variant>
#include <QColor>
#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Prototype/InteractionCommands.hpp"
#include "Rellu/Tools/FlowLabels.hpp"
#include "Rellu/Tools/ToolContext.hpp"

using namespace Rellu;

namespace {
  constexpr auto PADDING = 7.0;
  constexpr auto HEIGHT = 28.0;
  constexpr auto RADIUS = 4.0;
  constexpr auto BASELINE = 19.0;
  constexpr auto OFFSET = -57.0;
  constexpr auto SMALL_OFFSET = -39.0;
  constexpr auto SMALL_ZOOM = 0.16;
  constexpr auto FONT_SIZE = 14;
  constexpr auto MAXIMUM_DEPTH = 512;
  constexpr auto IMAGE_LIMIT = std::size_t(256);
  const auto GREY = QColor(75, 75, 75);
  const auto BLUE = QColor(38, 128, 235);

  QFont make_font() {
    auto font = QFont();
    font.setPixelSize(FONT_SIZE);
    return font;
  }

  double get_width(const std::string& name) {
    return QFontMetricsF(make_font()).horizontalAdvance(
      QString::fromStdString(name)) + 2 * PADDING;
  }

  bool is_shown(const Document& document, const NodeId& id) {
    auto current = id;
    for(auto depth = 0; depth != MAXIMUM_DEPTH && !current.is_nil();
        ++depth) {
      auto node = document.find(current);
      if(!node || !node->m_header.m_is_visible) {
        return false;
      }
      current = node->m_parent;
    }
    return true;
  }

  NodeId get_destination(const Interaction& interaction) {
    if(auto transition =
        std::get_if<ArtboardTransition>(&interaction.m_action)) {
      return transition->m_destination;
    } else if(auto overlay = std::get_if<Overlay>(&interaction.m_action)) {
      return overlay->m_destination;
    }
    return NodeId();
  }

  std::vector<NodeId> find_reachable(
      const Document& document, const NodeId& artboard) {
    auto reached = std::vector<NodeId>({artboard});
    for(auto i = std::size_t(0); i != reached.size(); ++i) {
      for(auto& interaction : document.get_prototype().m_interactions) {
        if(find_artboard(document, interaction.m_owner) != reached[i] ||
            !is_shown(document, interaction.m_owner)) {
          continue;
        }
        auto destination = get_destination(interaction);
        auto node = document.find(destination);
        if(node && node->get_artboard() &&
            !std::ranges::contains(reached, destination)) {
          reached.push_back(destination);
        }
      }
    }
    std::ranges::reverse(reached);
    return reached;
  }

  std::optional<Point> get_origin(
      const ToolContext& context, const NodeId& artboard) {
    auto node = context.get_document().find(artboard);
    if(!node || !node->get_artboard() || !node->m_header.m_is_visible) {
      return std::nullopt;
    }
    auto offset = context.get_zoom() < SMALL_ZOOM ? SMALL_OFFSET : OFFSET;
    return context.to_view(node->get_artboard()->m_frame.get_top_left()) +
      Point(0, offset);
  }
}

std::optional<Rect> FlowLabels::get_label(
    const ToolContext& context, const NodeId& artboard) const {
  auto flow = find_flow(context.get_document(), artboard);
  if(!flow) {
    return std::nullopt;
  }
  auto origin = get_origin(context, artboard);
  if(!origin) {
    return std::nullopt;
  }
  return Rect(origin->m_x, origin->m_y, get_width(flow->m_name), HEIGHT);
}

NodeId FlowLabels::find(const ToolContext& context, Point position) const {
  for(auto& flow : context.get_document().get_prototype().m_flows) {
    auto origin = get_origin(context, flow.m_artboard);
    if(origin && position.m_x >= origin->m_x &&
        position.m_y >= origin->m_y && position.m_y <= origin->m_y + HEIGHT &&
        position.m_x <= origin->m_x + get_width(flow.m_name)) {
      return flow.m_artboard;
    }
  }
  return NodeId();
}

bool FlowLabels::is_focused(
    const ToolContext& context, const NodeId& artboard) const {
  return !artboard.is_nil() && artboard == m_focused &&
    context.get_editor().get_selection().get_nodes() == m_selection;
}

void FlowLabels::focus(ToolContext& context, const NodeId& artboard) {
  auto& selection = context.get_editor().get_selection();
  auto& edit = context.get_editor().get_context();
  while(!edit.get_container().is_nil()) {
    edit.exit();
  }
  selection.select(find_reachable(context.get_document(), artboard));
  m_focused = artboard;
  m_selection = selection.get_nodes();
}

void FlowLabels::draw(const ToolContext& context, CanvasOverlay& overlay) {
  auto size = context.get_size();
  for(auto& flow : context.get_document().get_prototype().m_flows) {
    auto origin = get_origin(context, flow.m_artboard);
    if(!origin || origin->m_x > size.m_width || origin->m_y > size.m_height ||
        origin->m_y + HEIGHT < 0) {
      continue;
    }
    overlay.m_images.push_back(OverlayImage(get_image(flow.m_name,
      is_focused(context, flow.m_artboard), context.get_scale()), *origin));
  }
}

std::shared_ptr<const QImage> FlowLabels::get_image(
    const std::string& name, bool is_focused, double scale) {
  auto key = name + "|" + std::to_string(is_focused) + "|" +
    std::to_string(scale);
  if(auto entry = m_images.find(key); entry != m_images.end()) {
    return entry->second;
  }
  if(m_images.size() > IMAGE_LIMIT) {
    m_images.clear();
  }
  auto width = get_width(name);
  auto image = QImage(
    std::max(1, static_cast<int>(std::ceil(width * scale))),
    std::max(1, static_cast<int>(std::ceil(HEIGHT * scale))),
    QImage::Format_RGBA8888_Premultiplied);
  image.fill(Qt::transparent);
  auto painter = QPainter(&image);
  painter.setRenderHint(QPainter::Antialiasing);
  painter.scale(scale, scale);
  painter.setPen(Qt::NoPen);
  painter.setBrush(is_focused ? BLUE : GREY);
  painter.drawRoundedRect(QRectF(0, 0, width, HEIGHT), RADIUS, RADIUS);
  painter.setFont(make_font());
  painter.setPen(Qt::white);
  painter.drawText(QPointF(PADDING, BASELINE), QString::fromStdString(name));
  painter.end();
  return m_images.emplace(
    key, std::make_shared<const QImage>(std::move(image))).first->second;
}
