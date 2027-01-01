#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <tuple>
#include <utility>
#include <vector>
#include <clipper2/clipper.h>
#include "Rellu/Geometry/BooleanOperation.hpp"
#include "Rellu/Geometry/Polyline.hpp"
#include "Precision.hpp"
#include "Subdivision.hpp"

using namespace Rellu;
using namespace Rellu::Details;

namespace {
  Clipper2Lib::FillRule to_clipper(FillRule rule) {
    if(rule == FillRule::EVEN_ODD) {
      return Clipper2Lib::FillRule::EvenOdd;
    }
    return Clipper2Lib::FillRule::NonZero;
  }

  Clipper2Lib::ClipType to_clipper(BooleanOperation operation) {
    if(operation == BooleanOperation::ADD) {
      return Clipper2Lib::ClipType::Union;
    } else if(operation == BooleanOperation::SUBTRACT) {
      return Clipper2Lib::ClipType::Difference;
    } else if(operation == BooleanOperation::INTERSECT) {
      return Clipper2Lib::ClipType::Intersection;
    }
    return Clipper2Lib::ClipType::Xor;
  }

  Clipper2Lib::PathsD to_clipper(const Path& path, double tolerance) {
    auto polygons = Clipper2Lib::PathsD();
    for(auto& polyline : flatten(path, tolerance)) {
      auto& polygon = polygons.emplace_back();
      polygon.reserve(polyline.m_points.size());
      for(auto& point : polyline.m_points) {
        polygon.emplace_back(point.m_x, point.m_y);
      }
    }
    return polygons;
  }

  Path to_path(const Clipper2Lib::PathsD& polygons) {
    auto path = Path(FillRule::NON_ZERO);
    for(auto& polygon : polygons) {
      path.move_to(Point(polygon.front().x, polygon.front().y));
      for(auto i = std::size_t(1); i != polygon.size(); ++i) {
        path.line_to(Point(polygon[i].x, polygon[i].y));
      }
      path.close();
    }
    return path;
  }

  Clipper2Lib::PathsD normalize(const Path& path, Precision precision) {
    return Clipper2Lib::Union(to_clipper(path, precision.m_tolerance),
      to_clipper(path.get_fill_rule()), precision.m_digits);
  }

  Clipper2Lib::PathsD apply(const Clipper2Lib::PathsD& region,
      const Path& operand, BooleanOperation operation, Precision precision) {
    return Clipper2Lib::BooleanOp(to_clipper(operation),
      to_clipper(operand.get_fill_rule()), region,
      to_clipper(operand, precision.m_tolerance), precision.m_digits);
  }

  using Cubic = std::array<Point, 4>;
  using Vertex = Clipper2Lib::Point64;

  constexpr auto ROUNDING = 4.0;
  constexpr auto MAXIMUM_GAP = 1.0;
  constexpr auto MAXIMUM_OVERLAP = 0.5;
  constexpr auto MAXIMUM_SHIFT = 2.0;
  constexpr auto MAXIMUM_DISPLACEMENT = 10.0;
  constexpr auto MAXIMUM_DETOUR = 2.0;
  constexpr auto MAXIMUM_ITERATIONS = 16;
  constexpr auto MAXIMUM_LOOKAHEAD = std::size_t(32);
  constexpr auto STRAIGHT = -1;

  struct Curve {
    Cubic m_points;
    std::vector<Vertex> m_vertices;

    double get_count() const {
      return static_cast<double>(m_vertices.size() - 1);
    }
  };

  struct Origin {
    Vertex m_vertex;
    Point m_point;
    int m_curve;
    int m_index;
    bool m_is_end;
  };

  struct Match {
    int m_curve;
    double m_start;
    double m_end;
    double m_deviation;

    bool is_forward() const {
      return m_end > m_start;
    }
  };

  struct Run {
    int m_curve;
    double m_start;
    double m_end;
    std::size_t m_first;
    std::size_t m_last;
    bool m_is_forward;
  };

  struct Joint {
    Point m_point;
    Vertex m_vertex;
  };

  bool is_before(const Vertex& left, const Vertex& right) {
    return std::tie(left.x, left.y) < std::tie(right.x, right.y);
  }

  Point to_point(const Vertex& vertex) {
    return Point(static_cast<double>(vertex.x),
      static_cast<double>(vertex.y));
  }

  Point evaluate(const Cubic& cubic, double t) {
    auto s = 1 - t;
    return s * s * s * cubic[0] + 3 * s * s * t * cubic[1] +
      3 * s * t * t * cubic[2] + t * t * t * cubic[3];
  }

  Point get_derivative(const Cubic& cubic, double t) {
    auto s = 1 - t;
    return 3 * s * s * (cubic[1] - cubic[0]) +
      6 * s * t * (cubic[2] - cubic[1]) + 3 * t * t * (cubic[3] - cubic[2]);
  }

  Cubic get_part(const Cubic& cubic, double start, double end) {
    if(start == 0 && end == 1) {
      return cubic;
    } else if(start == 1 && end == 0) {
      return Cubic({cubic[3], cubic[2], cubic[1], cubic[0]});
    }
    auto reach = (end - start) / 3;
    auto first = evaluate(cubic, start);
    auto last = evaluate(cubic, end);
    return Cubic({first, first + reach * get_derivative(cubic, start),
      last - reach * get_derivative(cubic, end), last});
  }

  double get_distance(Point point, Point start, Point end) {
    auto chord = end - start;
    auto squared = dot(chord, chord);
    if(squared == 0) {
      return distance(point, start);
    }
    auto t = std::clamp(dot(point - start, chord) / squared, 0.0, 1.0);
    return distance(point, start + chord * t);
  }

  bool has_curves(const Path& path) {
    return std::ranges::any_of(path.get_segments(),
      [] (const auto& segment) {
        return segment.m_type == SegmentType::QUADRATIC ||
          segment.m_type == SegmentType::CUBIC;
      });
  }

  class Combination {
    public:
      Combination(std::span<const Path> operands, double tolerance,
        double scale);

      Path combine(BooleanOperation operation);

    private:
      double m_tolerance;
      double m_scale;
      std::vector<Clipper2Lib::Paths64> m_polygons;
      std::vector<Clipper2Lib::FillRule> m_rules;
      std::vector<Curve> m_curves;
      std::vector<Origin> m_origins;

      Vertex to_vertex(Point point) const;
      void add(const Path& path);
      void add_curve(Clipper2Lib::Path64& polygon, const Cubic& cubic);
      std::span<const Origin> find_origins(const Vertex& vertex) const;
      const Origin* find_end(const Vertex& vertex) const;
      std::optional<Match> match(int curve, int index, const Vertex& start,
        const Vertex& end) const;
      std::vector<Match> match(const Vertex& start, const Vertex& end) const;
      bool is_continued(const Run& run, const Match& match) const;
      bool extend(Run& run, const Vertex& vertex, std::size_t index) const;
      bool is_near(const Clipper2Lib::Path64& polygon, const Run& run,
        const Run& next) const;
      std::vector<Run> make_runs(const Clipper2Lib::Path64& polygon) const;
      void absorb(
        const Clipper2Lib::Path64& polygon, std::vector<Run>& runs) const;
      Point join(const Clipper2Lib::Path64& polygon, Run& run,
        Run& next) const;
      void append(const Clipper2Lib::Path64& polygon, Path& path) const;
  };

  Combination::Combination(std::span<const Path> operands, double tolerance,
      double scale)
      : m_tolerance(tolerance),
        m_scale(scale) {
    for(auto& operand : operands) {
      add(operand);
    }
    std::ranges::stable_sort(m_origins, [] (const auto& left,
        const auto& right) {
      return is_before(left.m_vertex, right.m_vertex);
    });
  }

  Path Combination::combine(BooleanOperation operation) {
    auto type = to_clipper(operation);
    auto region = Clipper2Lib::Union(m_polygons.front(), m_rules.front());
    for(auto i = std::size_t(1); i != m_polygons.size(); ++i) {
      region =
        Clipper2Lib::BooleanOp(type, m_rules[i], region, m_polygons[i]);
    }
    auto path = Path();
    for(auto& polygon : region) {
      append(polygon, path);
    }
    return path;
  }

  Vertex Combination::to_vertex(Point point) const {
    return Vertex(point.m_x * m_scale, point.m_y * m_scale);
  }

  void Combination::add(const Path& path) {
    auto& polygons = m_polygons.emplace_back();
    m_rules.push_back(to_clipper(path.get_fill_rule()));
    auto current = Point();
    auto add_vertex = [&] (Point point) {
      auto vertex = to_vertex(point);
      polygons.back().push_back(vertex);
      m_origins.push_back(Origin(vertex, point, STRAIGHT, 0, true));
      current = point;
    };
    for(auto& segment : path.get_segments()) {
      auto& points = segment.m_points;
      if(segment.m_type == SegmentType::MOVE) {
        polygons.emplace_back();
        add_vertex(points[0]);
      } else if(segment.m_type == SegmentType::LINE) {
        add_vertex(points[0]);
      } else if(segment.m_type == SegmentType::QUADRATIC) {
        add_curve(polygons.back(), Cubic({current,
          current + 2 * (points[0] - current) / 3,
          points[1] + 2 * (points[0] - points[1]) / 3, points[1]}));
        current = points[1];
      } else if(segment.m_type == SegmentType::CUBIC) {
        add_curve(polygons.back(),
          Cubic({current, points[0], points[1], points[2]}));
        current = points[2];
      }
    }
  }

  void Combination::add_curve(
      Clipper2Lib::Path64& polygon, const Cubic& cubic) {
    auto count = count_subdivisions(
      cubic[0], cubic[1], cubic[2], cubic[3], m_tolerance);
    auto id = static_cast<int>(m_curves.size());
    auto& curve = m_curves.emplace_back(cubic);
    curve.m_vertices.reserve(count + 1);
    for(auto i = 0; i <= count; ++i) {
      auto point = [&] {
        if(i == 0) {
          return cubic.front();
        } else if(i == count) {
          return cubic.back();
        }
        return evaluate(cubic, static_cast<double>(i) / count);
      }();
      auto vertex = to_vertex(point);
      curve.m_vertices.push_back(vertex);
      m_origins.push_back(
        Origin(vertex, point, id, i, i == 0 || i == count));
      if(i != 0) {
        polygon.push_back(vertex);
      }
    }
  }

  std::span<const Origin> Combination::find_origins(
      const Vertex& vertex) const {
    return std::ranges::equal_range(
      m_origins, vertex, is_before, &Origin::m_vertex);
  }

  const Origin* Combination::find_end(const Vertex& vertex) const {
    for(auto& origin : find_origins(vertex)) {
      if(origin.m_is_end) {
        return &origin;
      }
    }
    return nullptr;
  }

  std::optional<Match> Combination::match(int curve, int index,
      const Vertex& start, const Vertex& end) const {
    auto& vertices = m_curves[curve].m_vertices;
    if(index < 0 || index + 1 >= static_cast<int>(vertices.size())) {
      return std::nullopt;
    }
    auto origin = to_point(vertices[index]);
    auto chord = to_point(vertices[index + 1]) - origin;
    auto squared = dot(chord, chord);
    if(squared == 0) {
      return std::nullopt;
    }
    auto magnitude = std::sqrt(squared);
    auto slack = ROUNDING / magnitude;
    auto match = Match(curve, 0, 0, 0);
    auto locate = [&] (const Vertex& vertex, double& position) {
      auto offset = to_point(vertex) - origin;
      auto deviation = std::abs(cross(offset, chord)) / magnitude;
      position = dot(offset, chord) / squared;
      if(deviation > ROUNDING || position < -slack || position > 1 + slack) {
        return false;
      }
      match.m_deviation = std::max(match.m_deviation, deviation);
      position = index + std::clamp(position, 0.0, 1.0);
      return true;
    };
    if(!locate(start, match.m_start) || !locate(end, match.m_end) ||
        match.m_start == match.m_end) {
      return std::nullopt;
    }
    return match;
  }

  std::vector<Match> Combination::match(
      const Vertex& start, const Vertex& end) const {
    auto matches = std::vector<Match>();
    auto add = [&] (int curve, int index) {
      for(auto& entry : matches) {
        if(entry.m_curve == curve &&
            std::floor(std::min(entry.m_start, entry.m_end)) == index) {
          return;
        }
      }
      if(auto result = match(curve, index, start, end)) {
        matches.push_back(*result);
      }
    };
    auto starts = find_origins(start);
    auto ends = find_origins(end);
    for(auto origins : {starts, ends}) {
      for(auto& origin : origins) {
        if(origin.m_curve != STRAIGHT) {
          add(origin.m_curve, origin.m_index - 1);
          add(origin.m_curve, origin.m_index);
        }
      }
    }
    if(matches.empty() && (starts.empty() || ends.empty())) {
      for(auto i = std::size_t(0); i != m_curves.size(); ++i) {
        for(auto j = std::size_t(0);
            j + 1 < m_curves[i].m_vertices.size(); ++j) {
          add(static_cast<int>(i), static_cast<int>(j));
        }
      }
    }
    return matches;
  }

  bool Combination::is_continued(const Run& run, const Match& match) const {
    auto gap = match.m_start - run.m_end;
    if(!run.m_is_forward) {
      gap = -gap;
    }
    return run.m_curve == match.m_curve &&
      run.m_is_forward == match.is_forward() && gap >= -MAXIMUM_OVERLAP &&
      gap <= MAXIMUM_GAP;
  }

  bool Combination::extend(
      Run& run, const Vertex& vertex, std::size_t index) const {
    if(run.m_curve == STRAIGHT || run.m_end != std::floor(run.m_end)) {
      return false;
    }
    auto& vertices = m_curves[run.m_curve].m_vertices;
    auto end = run.m_is_forward ? run.m_end + 1 : run.m_end - 1;
    if(end < 0 || end >= static_cast<double>(vertices.size()) ||
        vertices[static_cast<std::size_t>(end)] != vertex) {
      return false;
    }
    run.m_end = end;
    run.m_last = index;
    return true;
  }

  bool Combination::is_near(const Clipper2Lib::Path64& polygon,
      const Run& run, const Run& next) const {
    auto& curve = m_curves[run.m_curve];
    auto first = static_cast<std::size_t>(
      std::floor(std::min(run.m_end, next.m_start)));
    auto last = static_cast<std::size_t>(
      std::ceil(std::max(run.m_end, next.m_start)));
    auto part = std::vector<Point>();
    for(auto i = first; i <= last; ++i) {
      part.push_back(to_point(curve.m_vertices[i]));
    }
    auto detour = std::vector<Point>();
    for(auto i = run.m_last; ; i = (i + 1) % polygon.size()) {
      detour.push_back(to_point(polygon[i]));
      if(i == next.m_first) {
        break;
      }
    }
    auto is_within = [&] (std::span<const Point> points,
        std::span<const Point> line) {
      return std::ranges::all_of(points, [&] (const auto& point) {
        auto deviation = distance(point, line.front());
        for(auto i = std::size_t(1); i < line.size(); ++i) {
          deviation =
            std::min(deviation, get_distance(point, line[i - 1], line[i]));
        }
        return deviation <= MAXIMUM_DETOUR * m_tolerance * m_scale;
      });
    };
    auto inner = std::span(part);
    if(inner.size() > 2) {
      inner = inner.subspan(1, inner.size() - 2);
    } else {
      inner = std::span<Point>();
    }
    return is_within(detour, part) && is_within(inner, detour);
  }

  std::vector<Run> Combination::make_runs(
      const Clipper2Lib::Path64& polygon) const {
    auto runs = std::vector<Run>();
    for(auto i = std::size_t(0); i != polygon.size(); ++i) {
      auto end = (i + 1) % polygon.size();
      if(!runs.empty() && extend(runs.back(), polygon[end], end)) {
        continue;
      }
      auto matches = match(polygon[i], polygon[end]);
      if(matches.empty()) {
        runs.push_back(Run(STRAIGHT, 0, 0, i, end, true));
        continue;
      }
      if(!runs.empty() && runs.back().m_curve != STRAIGHT) {
        auto continuation = std::ranges::find_if(matches,
          [&] (const auto& match) {
            return is_continued(runs.back(), match);
          });
        if(continuation != matches.end()) {
          runs.back().m_end = continuation->m_end;
          runs.back().m_last = end;
          continue;
        }
      }
      auto& best =
        *std::ranges::min_element(matches, {}, &Match::m_deviation);
      runs.push_back(Run(best.m_curve, best.m_start, best.m_end, i, end,
        best.is_forward()));
    }
    absorb(polygon, runs);
    auto& first = runs.front();
    auto& last = runs.back();
    if(runs.size() > 1 && last.m_curve != STRAIGHT &&
        is_continued(last, Match(
          first.m_curve, first.m_start, first.m_end, 0))) {
      first.m_start = last.m_start;
      first.m_first = last.m_first;
      runs.pop_back();
    }
    return runs;
  }

  void Combination::absorb(const Clipper2Lib::Path64& polygon,
      std::vector<Run>& runs) const {
    for(auto i = std::size_t(0); i < runs.size(); ++i) {
      if(runs[i].m_curve == STRAIGHT) {
        continue;
      }
      for(auto j = i + 2; j < std::min(runs.size(), i + MAXIMUM_LOOKAHEAD);
          ++j) {
        auto& run = runs[i];
        auto& next = runs[j];
        if(next.m_curve != run.m_curve ||
            next.m_is_forward != run.m_is_forward ||
            (next.m_end > run.m_end) != run.m_is_forward) {
          continue;
        }
        if(is_near(polygon, run, next)) {
          run.m_end = next.m_end;
          run.m_last = next.m_last;
          runs.erase(runs.begin() + i + 1, runs.begin() + j + 1);
          j = i + 1;
        } else {
          break;
        }
      }
    }
  }

  Point Combination::join(
      const Clipper2Lib::Path64& polygon, Run& run, Run& next) const {
    auto& vertex = polygon[run.m_last];
    if(auto end = find_end(vertex)) {
      return end->m_point;
    }
    auto point = to_point(vertex) / m_scale;
    if(run.m_curve == STRAIGHT && next.m_curve == STRAIGHT) {
      return point;
    }
    auto get_position = [&] (const Run& run, double position) {
      if(run.m_curve == STRAIGHT) {
        return point + position * (to_point(polygon[run.m_last]) -
          to_point(polygon[run.m_first])) / m_scale;
      }
      auto& curve = m_curves[run.m_curve];
      return evaluate(curve.m_points, position / curve.get_count());
    };
    auto get_direction = [&] (const Run& run, double position) {
      if(run.m_curve == STRAIGHT) {
        return (to_point(polygon[run.m_last]) -
          to_point(polygon[run.m_first])) / m_scale;
      }
      auto& curve = m_curves[run.m_curve];
      return get_derivative(curve.m_points, position / curve.get_count()) /
        curve.get_count();
    };
    auto get_limit = [&] (const Run& run) {
      if(run.m_curve == STRAIGHT) {
        return 0.0;
      }
      return m_curves[run.m_curve].get_count();
    };
    auto start = run.m_curve == STRAIGHT ? 0.0 : run.m_end;
    auto end = next.m_curve == STRAIGHT ? 0.0 : next.m_start;
    auto left = start;
    auto right = end;
    auto epsilon = 1e-9 * std::max(1.0, length(point));
    for(auto i = 0; i != MAXIMUM_ITERATIONS; ++i) {
      auto position = get_position(run, left);
      auto offset = get_position(next, right) - position;
      if(length(offset) <= epsilon) {
        if(distance(position, point) >
            MAXIMUM_DISPLACEMENT * m_tolerance) {
          break;
        }
        if(run.m_curve != STRAIGHT) {
          run.m_end = left;
        }
        if(next.m_curve != STRAIGHT) {
          next.m_start = right;
        }
        return position;
      }
      auto first = get_direction(run, left);
      auto second = get_direction(next, right);
      auto determinant = cross(first, second);
      if(std::abs(determinant) <= 1e-9 * length(first) * length(second)) {
        break;
      }
      left += cross(offset, second) / determinant;
      right += cross(offset, first) / determinant;
      if(run.m_curve != STRAIGHT && (std::abs(left - start) > MAXIMUM_SHIFT ||
          left < 0 || left > get_limit(run)) ||
          next.m_curve != STRAIGHT && (std::abs(right - end) > MAXIMUM_SHIFT ||
          right < 0 || right > get_limit(next))) {
        break;
      }
    }
    return point;
  }

  void Combination::append(
      const Clipper2Lib::Path64& polygon, Path& path) const {
    auto runs = make_runs(polygon);
    auto joints = std::vector<Joint>();
    joints.reserve(runs.size());
    for(auto i = std::size_t(0); i != runs.size(); ++i) {
      auto& previous = runs[(i + runs.size() - 1) % runs.size()];
      joints.push_back(Joint(join(polygon, previous, runs[i]),
        polygon[runs[i].m_first]));
    }
    auto has_curve = std::ranges::any_of(runs, [] (const auto& run) {
      return run.m_curve != STRAIGHT;
    });
    auto first = std::size_t(0);
    if(has_curve) {
      auto sign = Clipper2Lib::Area(polygon) > 0 ? 1.0 : -1.0;
      for(auto i = std::size_t(1); i != runs.size(); ++i) {
        auto offset = sign * (to_point(joints[i].m_vertex) -
          to_point(joints[first].m_vertex));
        if(offset.m_y > ROUNDING ||
            offset.m_y >= -ROUNDING && offset.m_x > 0) {
          first = i;
        }
      }
    }
    path.move_to(joints[first].m_point);
    for(auto i = std::size_t(0); i != runs.size(); ++i) {
      auto index = (first + i) % runs.size();
      auto& run = runs[index];
      auto start = joints[index].m_point;
      auto end = joints[(index + 1) % runs.size()].m_point;
      auto is_last = i + 1 == runs.size();
      if(run.m_curve == STRAIGHT || run.m_start == run.m_end ||
          (run.m_end > run.m_start) != run.m_is_forward) {
        if(!is_last || has_curve) {
          path.line_to(end);
        }
        continue;
      }
      auto& curve = m_curves[run.m_curve];
      auto part = get_part(curve.m_points, run.m_start / curve.get_count(),
        run.m_end / curve.get_count());
      path.cubic_to(part[1] + (start - part[0]), part[2] + (end - part[3]),
        end);
    }
    path.close();
  }
}

Path Rellu::combine(const Path& left, const Path& right,
    BooleanOperation operation, double tolerance) {
  auto extent = std::max(get_extent(left), get_extent(right));
  if(!(extent <= MAXIMUM_COORDINATE)) {
    return combine(drop_unrepresentable(left), drop_unrepresentable(right),
      operation, tolerance);
  }
  auto precision =
    get_precision(limit_tolerance(tolerance, extent), extent);
  return to_path(
    apply(normalize(left, precision), right, operation, precision));
}

Path Rellu::combine(std::span<const Path> operands,
    BooleanOperation operation, double tolerance) {
  if(operands.empty()) {
    return Path();
  }
  auto extent = 0.0;
  for(auto& operand : operands) {
    extent = std::max(extent, get_extent(operand));
  }
  if(!(extent <= MAXIMUM_COORDINATE)) {
    auto representable = std::vector<Path>();
    representable.reserve(operands.size());
    for(auto& operand : operands) {
      representable.push_back(drop_unrepresentable(operand));
    }
    return combine(representable, operation, tolerance);
  }
  auto precision =
    get_precision(limit_tolerance(tolerance, extent), extent);
  auto region = normalize(operands.front(), precision);
  for(auto& operand : operands.subspan(1)) {
    region = apply(region, operand, operation, precision);
  }
  return to_path(region);
}

Path Rellu::combine_curves(std::span<const Path> operands,
    BooleanOperation operation, double tolerance) {
  if(std::ranges::none_of(operands, has_curves)) {
    return combine(operands, operation, tolerance);
  }
  auto extent = 0.0;
  for(auto& operand : operands) {
    extent = std::max(extent, get_extent(operand));
  }
  if(!(extent <= MAXIMUM_COORDINATE)) {
    auto representable = std::vector<Path>();
    representable.reserve(operands.size());
    for(auto& operand : operands) {
      representable.push_back(drop_unrepresentable(operand));
    }
    return combine_curves(representable, operation, tolerance);
  }
  auto precision =
    get_precision(limit_tolerance(tolerance, extent), extent);
  auto scale = std::pow(2.0,
    std::ilogb(std::pow(10.0, precision.m_digits)) + 1);
  return Combination(operands, precision.m_tolerance, scale).combine(
    operation);
}
