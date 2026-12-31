#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <utility>
#include "Rellu/Commands/PathCommands.hpp"
#include "Rellu/Commands/PolygonCommands.hpp"
#include "Rellu/Geometry/Shapes.hpp"
#include "Rellu/Geometry/SvgPath.hpp"

using namespace Rellu;

namespace {
  constexpr auto HEART = "M230,420C106.33,336.14,41.47,259.85,14.87,196"
    "-56.39,24.89,147.15-56.94,230,44.07,312.85-56.94,516.39,24.89,445.13,196"
    ",418.53,259.85,353.67,336.14,230,420Z";

  double snap(double start, double size, double offset) {
    auto snapped = std::round(start - offset) + offset;
    return std::round(start + size - offset) + offset - snapped;
  }

  double get_offset(double position) {
    if(position - std::floor(position) == 0.5) {
      return 0.5;
    }
    return 0;
  }

  bool is_translation(const Matrix& matrix) {
    return matrix.m_a == 1 && matrix.m_b == 0 && matrix.m_c == 0 &&
      matrix.m_d == 1;
  }

  void reshape(Matrix& transform, Size& size, int count) {
    auto aspect = get_equilateral_aspect(count);
    auto center = transform.map(Point(size.m_width / 2, size.m_height / 2));
    size.m_width = aspect.m_width / aspect.m_height * size.m_height;
    if(is_translation(transform)) {
      size = Size(snap(transform.m_tx, size.m_width, get_offset(
        transform.m_tx)), snap(transform.m_ty, size.m_height,
          get_offset(transform.m_ty)));
    }
    auto moved = transform.map(Point(size.m_width / 2, size.m_height / 2));
    transform.m_tx += center.m_x - moved.m_x;
    transform.m_ty += center.m_y - moved.m_y;
  }
}

SetCornerCountCommand::SetCornerCountCommand(
  std::vector<NodeId> nodes, int count) noexcept
  : m_nodes(std::move(nodes)),
    m_count(std::clamp(count, MINIMUM_CORNERS, MAXIMUM_CORNERS)) {}

std::string SetCornerCountCommand::get_label() const {
  return "Corner Count";
}

void SetCornerCountCommand::apply(
    const Document& document, Transaction& transaction) {
  auto visited = std::unordered_set<NodeId>();
  for(auto& id : m_nodes) {
    auto node = document.find(id);
    if(!node || !visited.insert(id).second) {
      continue;
    }
    auto shape = node->get_shape();
    if(!shape) {
      continue;
    }
    auto polygon = std::get_if<PolygonShape>(&shape->m_geometry);
    if(!polygon || polygon->m_corner_count == m_count) {
      continue;
    }
    auto payload = *shape;
    auto& edited = std::get<PolygonShape>(payload.m_geometry);
    auto is_equal = is_equilateral(edited.m_corner_count, edited.m_size);
    edited.m_corner_count = m_count;
    edited.m_vertices.clear();
    if(is_equal) {
      auto header = node->m_header;
      reshape(header.m_transform, edited.m_size, m_count);
      transaction.replace_header(std::move(header));
    }
    transaction.replace_payload(id, std::move(payload));
  }
}

bool SetCornerCountCommand::merge(const Command& command) {
  auto corners = dynamic_cast<const SetCornerCountCommand*>(&command);
  if(!corners || corners->m_nodes != m_nodes) {
    return false;
  }
  m_count = corners->m_count;
  return true;
}

MakeHeartCommand::MakeHeartCommand(std::vector<NodeId> nodes) noexcept
  : m_nodes(std::move(nodes)) {}

std::string MakeHeartCommand::get_label() const {
  return "Heart Shape";
}

void MakeHeartCommand::apply(
    const Document& document, Transaction& transaction) {
  auto heart = *parse_svg_path(HEART);
  auto bounds = get_bounds(heart);
  for(auto& id : m_nodes) {
    auto node = document.find(id);
    auto shape = node ? node->get_shape() : nullptr;
    auto polygon =
      shape ? std::get_if<PolygonShape>(&shape->m_geometry) : nullptr;
    if(!polygon) {
      continue;
    }
    auto area = polygon->m_size;
    auto scale = std::min(
      area.m_width / bounds.m_width, area.m_height / bounds.m_height);
    auto size = Size(bounds.m_width * scale, bounds.m_height * scale);
    ConvertToPathCommand(std::vector{id}).apply(document, transaction);
    auto header = document.get(id).m_header;
    auto& matrix = header.m_transform;
    if(is_translation(matrix)) {
      auto offset = Point(get_offset(matrix.m_tx), get_offset(matrix.m_ty));
      size = Size(snap(matrix.m_tx, size.m_width, offset.m_x),
        snap(matrix.m_ty, size.m_height, offset.m_y));
      matrix.m_tx = std::round(matrix.m_tx - offset.m_x) + offset.m_x;
      matrix.m_ty = std::round(matrix.m_ty - offset.m_y) + offset.m_y;
    }
    matrix = matrix * make_translation((area.m_width - size.m_width) / 2,
      (area.m_height - size.m_height) / 2);
    transaction.replace_header(std::move(header));
    auto payload = *document.get(id).get_shape();
    auto across = size.m_width / bounds.m_width;
    auto down = size.m_height / bounds.m_height;
    payload.m_geometry = PathShape(Shared(transform(heart, Matrix(across, 0, 0,
      down, -bounds.m_x * across, -bounds.m_y * down))), FillRule::NON_ZERO);
    transaction.replace_payload(id, std::move(payload));
  }
}

SetStarRatioCommand::SetStarRatioCommand(
  std::vector<NodeId> nodes, double ratio) noexcept
  : m_nodes(std::move(nodes)),
    m_ratio(std::clamp(ratio, MINIMUM_RATIO, MAXIMUM_RATIO)) {}

std::string SetStarRatioCommand::get_label() const {
  return "Star Ratio";
}

void SetStarRatioCommand::apply(
    const Document& document, Transaction& transaction) {
  auto visited = std::unordered_set<NodeId>();
  for(auto& id : m_nodes) {
    auto node = document.find(id);
    if(!node || !visited.insert(id).second) {
      continue;
    }
    auto shape = node->get_shape();
    if(!shape) {
      continue;
    }
    auto polygon = std::get_if<PolygonShape>(&shape->m_geometry);
    if(!polygon || polygon->m_star_ratio == m_ratio) {
      continue;
    }
    auto payload = *shape;
    auto& edited = std::get<PolygonShape>(payload.m_geometry);
    edited.m_star_ratio = m_ratio;
    edited.m_vertices.clear();
    transaction.replace_payload(id, std::move(payload));
  }
}

bool SetStarRatioCommand::merge(const Command& command) {
  auto ratio = dynamic_cast<const SetStarRatioCommand*>(&command);
  if(!ratio || ratio->m_nodes != m_nodes) {
    return false;
  }
  m_ratio = ratio->m_ratio;
  return true;
}
