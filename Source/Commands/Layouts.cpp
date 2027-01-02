#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <exception>
#include <execution>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/Layouts.hpp"
#include "Rellu/Commands/ScrollGroupCommands.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Commands/TextCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Geometry/Path.hpp"
#include "Rellu/Model/IdMap.hpp"
#include "Rellu/Model/IdSet.hpp"
#include "Rellu/Model/ReferenceResolution.hpp"
#include "Rellu/Model/ShapeGeometry.hpp"

using namespace Rellu;

namespace {
  thread_local auto active_memo = static_cast<FormerStateMemo*>(nullptr);

  constexpr auto TOLERANCE = 1e-6;
  constexpr auto LAYOUT_TOLERANCE = 0.05;
  constexpr auto MINIMUM_BACKGROUND_SIZE = 1.0;
  constexpr auto MAXIMUM_DEPTH = 256;
  constexpr auto MAXIMUM_CELLS = 100000;
  constexpr auto MAXIMUM_REPEAT_LINES = 800;
  constexpr auto MAXIMUM_REPEAT_CELLS = 20000;
  constexpr auto PARALLEL_CHANGES = std::size_t(2048);
  constexpr auto DEFAULT_MARGIN = 10.0;
  constexpr auto MARGIN_PROPERTY = std::string_view("contentStackMarginAfter");
  constexpr auto LAYOUT_PROPERTIES = std::array<std::string_view, 3>(
    {"contentPadding", "hasContentBackground", "repeatGridStructure"});
  constexpr auto LAYOUT_CHANGES = ChangeMask::TRANSFORM |
    ChangeMask::GEOMETRY | ChangeMask::TEXT | ChangeMask::CHILDREN |
    ChangeMask::VISIBILITY | ChangeMask::ROLES | ChangeMask::REFERENCE;
  constexpr auto COPIED_COMPOUND_CHANGES = ChangeMask::TRANSFORM |
    ChangeMask::VISIBILITY | ChangeMask::REFERENCE;
  constexpr auto CONTENT_CHANGES = ChangeMask::GEOMETRY | ChangeMask::TEXT |
    ChangeMask::CHILDREN | ChangeMask::ROLES | ChangeMask::REFERENCE;

  constexpr auto RENDERING_CHANGES = ChangeMask::NAME | ChangeMask::LOCK |
    ChangeMask::OPACITY | ChangeMask::BLEND_MODE | ChangeMask::ISOLATION |
    ChangeMask::CONSTRAINTS | ChangeMask::EXPORT | ChangeMask::STYLE;
  constexpr auto CELL_CHANGES = RENDERING_CHANGES | ChangeMask::TRANSFORM |
    ChangeMask::GEOMETRY | ChangeMask::TEXT | ChangeMask::VISIBILITY |
    ChangeMask::ROLES;
  constexpr auto INSTANCE_CHANGES = RENDERING_CHANGES | ChangeMask::TRANSFORM |
    ChangeMask::TEXT | ChangeMask::VISIBILITY;
  constexpr auto SHOWN_CHANGES = RENDERING_CHANGES | ChangeMask::TRANSFORM |
    ChangeMask::GEOMETRY | ChangeMask::TEXT | ChangeMask::VISIBILITY;

  struct Originals {
    IdMap<const Node*> m_own;
    const IdMap<const Node*>* m_shared = nullptr;
    IdSet m_dirty;
    NodeId m_marked;

    const IdMap<const Node*>& get_records() const {
      return m_shared ? *m_shared : m_own;
    }
  };

  enum class Following {
    NONE,
    DIRECT,
    DEEP
  };

  struct FormerKey {
    std::array<std::uint64_t, 6> m_matrix;
    BoundsType m_type;
    Following m_following;
    bool m_is_counted;

    bool operator ==(const FormerKey&) const = default;
  };

  enum class Lasting {
    NEVER,
    UNTIL_CHANGED,
    ALWAYS
  };

  struct FormerMeasurement {
    std::optional<Rect> m_bounds;
    Lasting m_lasting;
  };

  class FormerBounds {
    public:
      void set_epoch(std::uint64_t epoch) {
        m_epoch = epoch;
      }

      std::optional<FormerMeasurement> find(
          const NodeId& id, const FormerKey& key, int depth) {
        auto& shard = get_shard(id);
        auto lock = std::lock_guard(shard.m_mutex);
        auto entries = shard.m_entries.find(id);
        if(entries == shard.m_entries.end()) {
          return std::nullopt;
        }
        for(auto& entry : entries->second) {
          if(entry.m_key == key && depth <= entry.m_depth &&
              (entry.m_measurement.m_lasting == Lasting::ALWAYS ||
                entry.m_epoch == m_epoch)) {
            return entry.m_measurement;
          }
        }
        return std::nullopt;
      }

      void store(const NodeId& id, const FormerKey& key, int depth,
          const FormerMeasurement& measurement) {
        constexpr auto ENTRY_LIMIT = std::size_t(6);
        auto& shard = get_shard(id);
        auto lock = std::lock_guard(shard.m_mutex);
        auto& entries = shard.m_entries[id];
        std::erase_if(entries, [&] (const auto& entry) {
          return entry.m_measurement.m_lasting != Lasting::ALWAYS &&
            entry.m_epoch != m_epoch;
        });
        if(entries.size() == ENTRY_LIMIT) {
          entries.erase(entries.begin());
        }
        entries.push_back(Entry(key, depth, m_epoch, measurement));
      }

      bool is_untouched(const Document& document, const Originals& originals,
          const NodeId& id, int depth = 0) {
        auto& shard = get_shard(id);
        {
          auto lock = std::lock_guard(shard.m_mutex);
          auto entry = shard.m_untouched.find(id);
          if(entry != shard.m_untouched.end() &&
              entry->second.first == m_epoch) {
            return entry->second.second;
          }
        }
        auto node = document.find(id);
        if(!node || depth > MAXIMUM_DEPTH) {
          return false;
        }
        auto reference = node->get_reference();
        auto is_untouched = !originals.m_dirty.contains(id) && (!reference ||
          this->is_untouched(
            document, originals, reference->m_source, depth + 1)) &&
          std::ranges::all_of(node->m_children, [&] (const auto& child) {
            return this->is_untouched(document, originals, child, depth + 1);
          });
        auto lock = std::lock_guard(shard.m_mutex);
        shard.m_untouched.insert_or_assign(
          id, std::pair(m_epoch, is_untouched));
        return is_untouched;
      }

    private:
      struct Entry {
        FormerKey m_key;
        int m_depth;
        std::uint64_t m_epoch;
        FormerMeasurement m_measurement;
      };
      struct Shard {
        std::mutex m_mutex;
        IdMap<std::vector<Entry>> m_entries;
        IdMap<std::pair<std::uint64_t, bool>> m_untouched;
      };
      std::uint64_t m_epoch = 0;
      std::array<Shard, 64> m_shards;

      Shard& get_shard(const NodeId& id) {
        return m_shards[std::hash<NodeId>()(id) % m_shards.size()];
      }
  };

  struct Context {
    const Document* m_document;
    Transaction* m_transaction;
    const TextMeasurer* m_measurer;
    bool m_is_changed;
    mutable std::size_t m_count = 0;
    std::shared_ptr<Originals> m_originals = std::make_shared<Originals>();
    const std::unordered_set<ComponentId>* m_components = nullptr;
    bool m_is_followed = false;
    std::unordered_map<NodeId, bool>* m_grids = nullptr;
    const std::unordered_set<NodeId>* m_restructured = nullptr;
    FormerBounds* m_former_bounds = nullptr;
    const bool* m_is_measured = nullptr;
  };

  struct Baseline {
    std::unordered_map<NodeId, Rect> m_bounds;
    std::vector<NodeId> m_order;
    std::unordered_set<NodeId> m_blanks;
    std::map<NodeId, double> m_spacing;
    std::optional<Rect> m_background;
    std::optional<Rect> m_content;
    const Node* m_background_record = nullptr;
    Matrix m_background_transform;
  };

  struct MarginPlan {
    std::vector<NodeId> m_initial;
    std::unordered_map<NodeId, bool> m_arrivals;
    bool m_had_background = false;
  };

  struct StackPlan {
    std::optional<Baseline> m_baseline;
    std::optional<MarginPlan> m_margins;
    std::unordered_set<NodeId> m_moved;
    std::unordered_set<NodeId> m_floating;
    std::unordered_set<NodeId> m_released;
    bool m_is_detached = false;
    bool m_is_copied = false;
    bool m_has_lead = false;
    std::optional<bool> m_is_restructured;
    double m_shift = 0;
    NodeId m_kept;
    std::unordered_set<NodeId> m_frozen;
    std::unordered_set<NodeId> m_followed;
  };

  struct Entry {
    int m_depth = 0;
    bool m_is_changed = false;
    bool m_is_measured = false;
    bool m_is_copied = false;
    std::vector<NodeId> m_cells;
    std::unordered_set<NodeId> m_translated;
    std::unordered_set<NodeId> m_reshaped;
  };

  struct Analysis {
    IdMap<ChangeMask> m_masks;
    IdSet m_inserted;
    IdSet m_arrived;
    IdSet m_containing;
    std::unordered_map<NodeId, Entry> m_entries;
    std::vector<NodeId> m_references;
  };

  struct Findings {
    IdSet m_containing;
    std::vector<NodeId> m_contained;
    std::unordered_map<NodeId, Entry> m_entries;
    std::vector<NodeId> m_order;
    std::vector<NodeId> m_references;

    void contain(const NodeId& id) {
      if(m_containing.insert(id)) {
        m_contained.push_back(id);
      }
    }

    Entry& get_entry(const NodeId& id) {
      auto [entry, is_added] = m_entries.try_emplace(id);
      if(is_added) {
        m_order.push_back(id);
      }
      return entry->second;
    }
  };

  struct OriginalCell {
    RepeatGrid m_grid;
    std::vector<NodeId> m_cells;
    std::vector<Matrix> m_transforms;
    Size m_extent;
  };

  struct CellSync {
    NodeId m_source;
    NodeId m_target;
    std::unordered_map<NodeId, NodeId> m_counterparts;
    std::vector<std::pair<NodeId, NodeId>> m_displaced;
    bool m_is_nested = false;
  };

  struct EditedLayer {
    NodeId m_id;
    std::size_t m_parent;
    std::size_t m_index;
    std::size_t m_child_count;
    ChangeMask m_mask;
    bool m_has_edits;
  };

  struct CellEdit {
    std::vector<EditedLayer> m_layers;
    std::vector<std::size_t> m_order;
  };

  struct CellLayout {
    int m_depth;
    NodeId m_id;
    NodeId m_counterpart;
    std::optional<Baseline> m_baseline;
    std::optional<OriginalCell> m_cell;
    bool m_is_edited = false;
  };

  bool is_near(double left, double right) {
    return std::abs(left - right) <= TOLERANCE;
  }

  bool is_near(const Rect& left, const Rect& right) {
    return is_near(left.m_x, right.m_x) && is_near(left.m_y, right.m_y) &&
      is_near(left.m_width, right.m_width) &&
      is_near(left.m_height, right.m_height);
  }

  bool is_near(const Rect& left, const Rect& right, double tolerance) {
    return std::abs(left.m_x - right.m_x) <= tolerance &&
      std::abs(left.m_y - right.m_y) <= tolerance &&
      std::abs(left.m_width - right.m_width) <= tolerance &&
      std::abs(left.m_height - right.m_height) <= tolerance;
  }

  bool is_near(const Margins& left, const Margins& right) {
    return is_near(left.m_top, right.m_top) &&
      is_near(left.m_right, right.m_right) &&
      is_near(left.m_bottom, right.m_bottom) &&
      is_near(left.m_left, right.m_left);
  }

  bool is_near(const Matrix& left, const Matrix& right) {
    return is_near(left.m_a, right.m_a) && is_near(left.m_b, right.m_b) &&
      is_near(left.m_c, right.m_c) && is_near(left.m_d, right.m_d) &&
      is_near(left.m_tx, right.m_tx) && is_near(left.m_ty, right.m_ty);
  }

  bool is_reshaped(const Shape& original, const Shape& shape) {
    if(original.m_geometry.index() != shape.m_geometry.index()) {
      return true;
    }
    auto before = std::get_if<PathShape>(&original.m_geometry);
    auto after = std::get_if<PathShape>(&shape.m_geometry);
    if(!before || !after) {
      return false;
    }
    auto resized = transform(*before->m_path, make_rect_mapping(
      get_bounds(*before->m_path), get_bounds(*after->m_path)));
    auto& left = resized.get_segments();
    auto& right = after->m_path->get_segments();
    return !std::equal(left.begin(), left.end(), right.begin(), right.end(),
      [] (const auto& left, const auto& right) {
        return left.m_type == right.m_type && std::equal(
          left.m_points.begin(), left.m_points.end(), right.m_points.begin(),
          [] (const auto& left, const auto& right) {
            return is_near(left.m_x, right.m_x) &&
              is_near(left.m_y, right.m_y);
          });
      });
  }

  bool has_layout(const Node& node) {
    auto group = node.get_group();
    return group &&
      (group->m_stack || group->m_padding || group->m_repeat_grid);
  }

  bool is_shown(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    if(!node) {
      return false;
    }
    if(node->get_reference()) {
      auto resolution = resolve_reference(document.get_nodes(), id);
      if(!resolution) {
        return false;
      }
      auto source = document.find(resolution->m_source);
      return source && source->m_header.m_is_visible;
    }
    return node->m_header.m_is_visible;
  }

  bool can_be_blank(const Group* group) {
    return group && !group->m_mask && !group->m_scroll_group &&
      !group->m_repeat_grid;
  }

  bool is_blank(const Document& document, const NodeId& id) {
    auto rendered = find_rendered_node(document, id);
    if(!rendered || !can_be_blank(rendered->get_group())) {
      return false;
    } else if(rendered->get_group()->m_component_instance) {
      return true;
    }
    auto& own = document.get(id).m_children;
    return std::ranges::any_of(own.empty() ? rendered->m_children : own,
      [&] (const auto& child) {
        return is_shown(document, child);
      });
  }

  void place_blanks(const std::vector<NodeId>& order,
      const std::unordered_set<NodeId>& blanks,
      const std::unordered_map<NodeId, Rect>* before, bool is_vertical,
      auto get_margin, std::unordered_map<NodeId, Rect>& bounds) {
    auto get_end = [&] (const Rect& rect) {
      return is_vertical ? rect.get_bottom() : rect.get_right();
    };
    auto make_blank = [&] (Rect rect, double start) {
      if(is_vertical) {
        rect.m_y = start;
        rect.m_height = 0;
      } else {
        rect.m_x = start;
        rect.m_width = 0;
      }
      return rect;
    };
    for(auto i = order.begin(); i != order.end(); ++i) {
      if(!blanks.contains(*i)) {
        continue;
      }
      if(before && before->contains(*i)) {
        auto& rect = before->at(*i);
        bounds.emplace(
          *i, make_blank(rect, is_vertical ? rect.m_y : rect.m_x));
        continue;
      }
      auto previous = std::find_if(std::make_reverse_iterator(i),
        order.rend(), [&] (const auto& item) {
          return bounds.contains(item);
        });
      if(previous != order.rend()) {
        auto& rect = bounds.at(*previous);
        bounds.emplace(
          *i, make_blank(rect, get_end(rect) + get_margin(*previous)));
        continue;
      }
      auto next = std::find_if(i, order.end(), [&] (const auto& item) {
        return bounds.contains(item);
      });
      if(next != order.end()) {
        auto& rect = bounds.at(*next);
        bounds.emplace(*i, make_blank(rect,
          (is_vertical ? rect.m_y : rect.m_x) - get_margin(*i)));
      }
    }
  }

  std::optional<Rect> measure_child(const Document& document,
      const NodeId& id, const TextMeasurer& measurer) {
    if(!document.find(id)) {
      return std::nullopt;
    }
    return get_bounds(document, id, get_transform(document, id),
      BoundsType::LAYOUT, measurer);
  }

  Rect expand_by_padding(
      const Group* group, const Rect& bounds, Orientation orientation) {
    auto padding = std::optional<Margins>();
    if(!group) {
      return bounds;
    } else if(group->m_stack) {
      if(!group->m_stack->m_has_background) {
        padding = group->m_stack->m_padding;
      }
    } else if(group->m_padding && group->m_padding->m_is_content_aware &&
        !group->m_padding->m_has_background) {
      padding = group->m_padding->m_padding;
    }
    if(!padding) {
      return bounds;
    } else if(orientation == Orientation::VERTICAL) {
      return Rect(bounds.m_x, bounds.m_y - padding->m_top, bounds.m_width,
        bounds.m_height + padding->m_top + padding->m_bottom);
    }
    return Rect(bounds.m_x - padding->m_left, bounds.m_y,
      bounds.m_width + padding->m_left + padding->m_right, bounds.m_height);
  }

  Rect get_item_bounds(const Group* group, const Matrix& transform,
      const Rect& bounds, Orientation orientation) {
    if(group && group->m_repeat_grid && !group->m_scroll_group) {
      auto& size = group->m_repeat_grid->m_size;
      return transform.map(Rect(0, 0, size.m_width, size.m_height));
    }
    return expand_by_padding(group, bounds, orientation);
  }

  std::optional<Rect> unite(
      const std::optional<Rect>& left, const std::optional<Rect>& right) {
    if(!left) {
      return right;
    } else if(!right) {
      return left;
    }
    auto x = std::min(left->get_left(), right->get_left());
    auto y = std::min(left->get_top(), right->get_top());
    return Rect(x, y, std::max(left->get_right(), right->get_right()) - x,
      std::max(left->get_bottom(), right->get_bottom()) - y);
  }

  void translate(Context& context, const NodeId& id, Point delta) {
    auto& document = *context.m_document;
    set_transform(document, *context.m_transaction, id,
      make_translation(delta.m_x, delta.m_y) * get_transform(document, id));
    context.m_is_changed = true;
  }

  void place(Context& context, const NodeId& id, const Matrix& transform) {
    if(is_near(get_transform(*context.m_document, id), transform)) {
      return;
    }
    set_transform(*context.m_document, *context.m_transaction, id, transform);
    context.m_is_changed = true;
  }

  void reorder(Context& context, const NodeId& parent,
      const std::vector<NodeId>& order) {
    if(reorder_children(
        *context.m_document, *context.m_transaction, parent, order)) {
      context.m_is_changed = true;
    }
  }

  bool is_valid_background(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    if(node && node->get_reference()) {
      auto resolution = resolve_reference(document.get_nodes(), id);
      node = resolution ? document.find(resolution->m_source) : nullptr;
    }
    return node && can_be_background(*node);
  }

  bool is_scrolled_background(const Document& document, const NodeId& id) {
    auto& node = document.get(id);
    auto group = node.get_group();
    return group && group->m_stack && group->m_stack->m_has_background &&
      node.m_children.size() > 1 &&
      is_scroll_group(document, node.m_children.front());
  }

  bool is_overlapping(const Rect& left, const Rect& right) {
    return left.get_right() > right.get_left() &&
      right.get_right() > left.get_left() &&
      left.get_bottom() > right.get_top() &&
      right.get_bottom() > left.get_top();
  }

  bool is_mirrored(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    for(auto depth = 0; node && depth != MAXIMUM_DEPTH; ++depth) {
      auto group = node->get_group();
      if(group && group->m_component_instance &&
          !group->m_component_instance->m_is_main) {
        return true;
      }
      node = document.find(node->m_parent);
    }
    return false;
  }

  void fit_background(Context& context, const NodeId& group,
      const NodeId& background, const Rect& content, const Margins& padding,
      const Baseline* baseline) {
    auto& document = *context.m_document;
    if(!is_valid_background(document, background)) {
      return;
    }
    auto target = Rect(content.m_x - padding.m_left,
      content.m_y - padding.m_top,
      content.m_width + padding.m_left + padding.m_right,
      content.m_height + padding.m_top + padding.m_bottom);
    if(baseline && baseline->m_background && baseline->m_content) {
      auto& before = *baseline->m_background;
      auto& old = *baseline->m_content;
      auto left = before.get_left() + content.get_left() - old.get_left();
      auto top = before.get_top() + content.get_top() - old.get_top();
      auto right = before.get_right() + content.get_right() - old.get_right();
      auto bottom =
        before.get_bottom() + content.get_bottom() - old.get_bottom();
      auto width = old.m_width + padding.m_left + padding.m_right;
      auto height = old.m_height + padding.m_top + padding.m_bottom;
      if(width >= MINIMUM_BACKGROUND_SIZE) {
        target.m_x = left;
        target.m_width = right - left;
      }
      if(height >= MINIMUM_BACKGROUND_SIZE) {
        target.m_y = top;
        target.m_height = bottom - top;
      }
    }
    auto current = measure_child(document, background, *context.m_measurer);
    if(!current) {
      return;
    }
    target.m_width = std::max(
      target.m_width, std::min(current->m_width, MINIMUM_BACKGROUND_SIZE));
    target.m_height = std::max(
      target.m_height, std::min(current->m_height, MINIMUM_BACKGROUND_SIZE));
    if(is_near(*current, target)) {
      return;
    }
    if(document.get(background).get_reference() &&
        is_mirrored(document, background) &&
        is_near(*current, target, LAYOUT_TOLERANCE)) {
      return;
    }
    if(baseline && baseline->m_background_record &&
        baseline->m_background && is_near(*baseline->m_background, target)) {
      auto& original = *baseline->m_background_record;
      auto& node = document.get(background);
      if(original.get_kind() == node.get_kind() &&
          (original.get_shape() &&
            !is_reshaped(*original.get_shape(), *node.get_shape()) ||
            original.get_text())) {
        auto header = node.m_header;
        header.m_transform = baseline->m_background_transform;
        context.m_transaction->replace_header(std::move(header));
        auto payload = node.m_payload;
        if(auto shape = original.get_shape()) {
          auto copy = *node.get_shape();
          copy.m_geometry = shape->m_geometry;
          payload = Payload(Box<Shape>(std::move(copy)));
        } else if(auto text = original.get_text()) {
          auto copy = *node.get_text();
          copy.m_frame = text->m_frame;
          payload = Payload(Box<Text>(std::move(copy)));
        }
        context.m_transaction->replace_payload(background, std::move(payload));
        context.m_is_changed = true;
        auto restored =
          measure_child(document, background, *context.m_measurer);
        if(restored && is_near(*restored, target)) {
          return;
        }
        current = restored;
        if(!current) {
          return;
        }
      }
    }
    auto world = get_world_transform(document, group);
    auto inverse = invert(world);
    if(!inverse) {
      return;
    }
    transform_node(document, *context.m_transaction, background,
      world * make_rect_mapping(*current, target) * *inverse);
    context.m_is_changed = true;
  }

  double get_common_margin(const std::map<NodeId, double>& spacing) {
    auto counts = std::map<double, int>();
    for(auto& entry : spacing) {
      ++counts[entry.second];
    }
    auto margin = 0.0;
    auto best = 0;
    for(auto& entry : counts) {
      if(entry.second > best) {
        best = entry.second;
        margin = entry.first;
      }
    }
    return margin;
  }

  void apply_margin_rules(Context& context, const std::vector<NodeId>& entries,
      const MarginPlan& plan, std::map<NodeId, double>& spacing) {
    auto& document = *context.m_document;
    auto get = [&] (const NodeId& item) {
      if(auto entry = spacing.find(item); entry != spacing.end()) {
        return std::optional(entry->second);
      }
      if(auto reference = document.get(item).get_reference()) {
        return get_item_margin(document, reference->m_source);
      }
      return std::optional<double>();
    };
    auto mark = [&] (const NodeId& item) {
      if(set_property_overridden(document, *context.m_transaction, item,
          MARGIN_PROPERTY, true)) {
        context.m_is_changed = true;
      }
    };
    auto set = [&] (const NodeId& item, std::optional<double> margin,
        bool is_forced) {
      if(!is_forced && get(item)) {
        return;
      }
      if(!margin) {
        spacing.erase(item);
        return;
      }
      if(auto source = find_mirrored_node(document, item); !source.is_nil()) {
        if(auto value = get_item_margin(document, source)) {
          spacing[item] = *value;
        } else {
          spacing[item] = *margin;
          mark(item);
        }
      } else {
        spacing[item] = *margin;
      }
    };
    if(!plan.m_initial.empty() && !entries.empty()) {
      auto kept = std::vector<NodeId>();
      for(auto& entry : entries) {
        if(!plan.m_arrivals.contains(entry)) {
          kept.push_back(entry);
        }
      }
      auto members = std::unordered_set<NodeId>(kept.begin(), kept.end());
      auto initial = std::vector<NodeId>();
      for(auto& entry : plan.m_initial) {
        if(members.contains(entry)) {
          initial.push_back(entry);
        }
      }
      auto& old_last = plan.m_initial.back();
      auto& new_last = entries.back();
      if(kept != initial && old_last != new_last &&
          members.contains(old_last) && !plan.m_arrivals.contains(new_last)) {
        auto source = find_mirrored_node(document, old_last);
        auto margin = source.is_nil() ||
          is_property_overridden(document, new_last, MARGIN_PROPERTY) ?
          std::nullopt : get_item_margin(document, source);
        if(!margin) {
          margin = get(new_last);
        }
        if(margin) {
          spacing[old_last] = *margin;
        } else {
          spacing.erase(old_last);
        }
        if(!find_mirrored_node(document, old_last).is_nil() &&
            (is_property_overridden(document, new_last, MARGIN_PROPERTY) ||
              find_mirrored_node(document, new_last).is_nil())) {
          mark(old_last);
        }
      }
    }
    auto count = entries.size();
    auto last = count;
    while(last != 0 && plan.m_arrivals.contains(entries[last - 1])) {
      --last;
    }
    if(last != 0 && last + 1 < count) {
      set(entries[last - 1], last == 1 ? std::optional(DEFAULT_MARGIN) :
        get(entries[last - 2]), plan.m_arrivals.at(entries[last]));
    }
    for(auto i = std::size_t(0); i != count; ++i) {
      auto arrival = plan.m_arrivals.find(entries[i]);
      if(arrival == plan.m_arrivals.end()) {
        continue;
      }
      auto is_forced = arrival->second;
      auto& item = entries[i];
      if(i + 1 == count) {
        set(item, std::nullopt, is_forced);
        if(count == 2) {
          set(entries[0], DEFAULT_MARGIN, is_forced);
        } else if(count > 2) {
          set(entries[count - 2], get(entries[count - 3]), is_forced);
        }
      } else if(i == 0) {
        if(count == 2) {
          set(item, DEFAULT_MARGIN, is_forced);
        } else {
          set(item, get(entries[1]), is_forced);
        }
      } else {
        set(item, get(entries[i - 1]), is_forced);
      }
    }
  }

  void arrange_stack(Context& context, const NodeId& id,
      const StackPlan& plan) {
    auto& document = *context.m_document;
    auto node = document.find(id);
    if(!node || !node->get_group() || !node->get_group()->m_stack) {
      return;
    }
    auto stack = *node->get_group()->m_stack;
    auto is_vertical = stack.m_orientation == Orientation::VERTICAL;
    auto children = node->m_children;
    auto background = NodeId();
    auto entries = std::vector<NodeId>(children.rbegin(), children.rend());
    if(stack.m_has_background && !entries.empty()) {
      background = children.front();
      entries.pop_back();
    }
    auto bounds = std::unordered_map<NodeId, Rect>();
    auto blanks = std::unordered_set<NodeId>();
    for(auto& entry : entries) {
      if(is_shown(document, entry) &&
          !(plan.m_is_detached && plan.m_floating.contains(entry))) {
        if(auto rect = measure_child(document, entry, *context.m_measurer)) {
          auto rendered = find_rendered_node(document, entry);
          bounds.emplace(entry, get_item_bounds(
            rendered ? rendered->get_group() : nullptr,
            get_transform(document, entry), *rect, stack.m_orientation));
        } else if(is_blank(document, entry)) {
          blanks.insert(entry);
        }
      }
    }
    place_blanks(entries, blanks,
      plan.m_baseline ? &plan.m_baseline->m_bounds : nullptr, is_vertical,
      [&] (const auto& item) {
        return std::max(get_stack_margin(document, stack, item), 0.0);
      }, bounds);
    if(plan.m_baseline) {
      for(auto& item : plan.m_frozen) {
        auto before = plan.m_baseline->m_bounds.find(item);
        auto current = bounds.find(item);
        if(before != plan.m_baseline->m_bounds.end() &&
            current != bounds.end()) {
          current->second = before->second;
        }
      }
    }
    auto get_start = [&] (const Rect& rect) {
      return is_vertical ? rect.m_y : rect.m_x;
    };
    auto get_extent = [&] (const Rect& rect) {
      return is_vertical ? rect.m_height : rect.m_width;
    };
    auto get_center = [&] (const Rect& rect) {
      return get_start(rect) + get_extent(rect) / 2;
    };
    if(!plan.m_moved.empty()) {
      auto order = std::vector<NodeId>();
      auto moved = std::vector<NodeId>();
      for(auto& entry : entries) {
        if(plan.m_moved.contains(entry) && bounds.contains(entry)) {
          moved.push_back(entry);
        } else {
          order.push_back(entry);
        }
      }
      auto reaches = std::vector<double>();
      auto reach = -std::numeric_limits<double>::infinity();
      for(auto& entry : order) {
        if(auto rect = bounds.find(entry); rect != bounds.end()) {
          reach = std::max(reach, get_center(rect->second));
        }
        reaches.push_back(reach);
      }
      auto arrivals = std::vector<std::pair<std::size_t, NodeId>>();
      for(auto& item : moved) {
        auto position = std::ranges::upper_bound(
          reaches, get_center(bounds.at(item)));
        arrivals.emplace_back(position - reaches.begin(), item);
      }
      std::ranges::stable_sort(
        arrivals, {}, &std::pair<std::size_t, NodeId>::first);
      auto merged = std::vector<NodeId>();
      auto arrival = arrivals.begin();
      for(auto i = std::size_t(0); i <= order.size(); ++i) {
        for(; arrival != arrivals.end() && arrival->first == i; ++arrival) {
          merged.push_back(arrival->second);
        }
        if(i != order.size()) {
          merged.push_back(order[i]);
        }
      }
      order = std::move(merged);
      auto get_shown = [&] (auto items) {
        std::erase_if(items, [&] (const auto& item) {
          return !bounds.contains(item);
        });
        return items;
      };
      if(get_shown(order) != get_shown(entries)) {
        entries = std::move(order);
      }
    }
    auto desired = std::vector<NodeId>();
    if(!background.is_nil()) {
      desired.push_back(background);
    }
    desired.insert(desired.end(), entries.rbegin(), entries.rend());
    if(desired != children) {
      reorder(context, id, desired);
    }
    auto items = std::vector<NodeId>();
    for(auto& entry : entries) {
      if(bounds.contains(entry)) {
        items.push_back(entry);
      }
    }
    auto spacing = stack.m_spacing;
    std::erase_if(spacing, [&] (const auto& entry) {
      return std::find(children.begin(), children.end(), entry.first) ==
        children.end();
    });
    for(auto& entry : entries) {
      auto& header = document.get(entry).m_header;
      if(!header.m_stack_margin) {
        continue;
      }
      auto is_stacked = false;
      if(plan.m_margins) {
        auto arrival = plan.m_margins->m_arrivals.find(entry);
        is_stacked =
          arrival != plan.m_margins->m_arrivals.end() && arrival->second;
      }
      if(!is_stacked && !spacing.contains(entry)) {
        spacing.emplace(entry, *header.m_stack_margin);
      }
      auto cleared = header;
      cleared.m_stack_margin = std::nullopt;
      context.m_transaction->replace_header(std::move(cleared));
      context.m_is_changed = true;
    }
    if(plan.m_margins) {
      apply_margin_rules(context, entries, *plan.m_margins, spacing);
    }
    auto common = get_common_margin(spacing);
    auto has_margins = !spacing.empty();
    auto is_restructured = plan.m_is_restructured ?
      *plan.m_is_restructured || desired != children : !plan.m_margins ||
      !plan.m_margins->m_arrivals.empty() ||
      plan.m_margins->m_initial != entries || desired != children ||
      plan.m_margins->m_had_background != stack.m_has_background;
    for(auto i = std::size_t(0); i != items.size(); ++i) {
      if(i + 1 == items.size() && !is_restructured) {
        continue;
      } else if(items[i] == entries.back()) {
        spacing.erase(items[i]);
        if(set_property_overridden(document, *context.m_transaction, items[i],
            MARGIN_PROPERTY, false)) {
          context.m_is_changed = true;
        }
      } else if(!spacing.contains(items[i]) &&
          !document.get(items[i]).get_reference()) {
        auto source = has_margins ? NodeId() :
          find_mirrored_node(document, items[i]);
        auto margin = source.is_nil() ? std::nullopt :
          get_item_margin(document, source);
        spacing.emplace(items[i], margin.value_or(common));
      }
    }
    auto is_spacing_changed = spacing != stack.m_spacing;
    stack.m_spacing = std::move(spacing);
    auto baseline = plan.m_baseline ? &*plan.m_baseline : nullptr;
    if(!items.empty() && !plan.m_is_copied) {
      auto start = std::optional<double>();
      if(!plan.m_released.empty()) {
        auto offset = 0.0;
        for(auto& item : items) {
          if(!plan.m_released.contains(item)) {
            start = get_start(bounds.at(item));
            if(!plan.m_is_detached) {
              *start -= offset;
            }
            break;
          }
          offset += get_extent(bounds.at(item)) +
            std::max(get_stack_margin(document, stack, item), 0.0);
        }
      } else if(baseline) {
        for(auto& item : baseline->m_order) {
          auto value = get_start(baseline->m_bounds.at(item));
          start = start ? std::min(*start, value) : value;
          if(item == items.front() && item == baseline->m_order.front()) {
            break;
          }
        }
        if(start) {
          *start -= plan.m_shift;
        }
        if(!plan.m_kept.is_nil() && items.front() == plan.m_kept) {
          start = get_start(bounds.at(plan.m_kept));
        }
      }
      if(!start && plan.m_has_lead && items.size() == entries.size() &&
          !background.is_nil() && is_shown(document, background)) {
        if(auto rect =
            measure_child(document, background, *context.m_measurer)) {
          start = get_start(*rect) + (is_vertical ?
            stack.m_padding.m_top : stack.m_padding.m_left);
        }
      }
      if(!start) {
        for(auto& item : items) {
          if(!plan.m_floating.contains(item)) {
            auto item_start = get_start(bounds.at(item));
            start = start ? std::min(*start, item_start) : item_start;
          }
        }
      }
      auto old_indexes = std::unordered_map<NodeId, std::size_t>();
      if(baseline) {
        for(auto i = std::size_t(0); i != baseline->m_order.size(); ++i) {
          old_indexes.emplace(baseline->m_order[i], i);
        }
      }
      auto get_gap = [&] (const NodeId& previous, const NodeId& item) {
        auto margin = get_stack_margin(document, stack, previous);
        if(!baseline) {
          return margin;
        }
        margin = std::max(margin, 0.0);
        if(plan.m_released.contains(previous) ||
            plan.m_released.contains(item) ||
            baseline->m_blanks.contains(previous) &&
              !blanks.contains(previous)) {
          return margin;
        }
        auto before = old_indexes.find(previous);
        auto after = old_indexes.find(item);
        if(before == old_indexes.end() || after == old_indexes.end() ||
            after->second != before->second + 1) {
          return margin;
        }
        auto find = [&] (const std::map<NodeId, double>& spacing) {
          auto entry = spacing.find(previous);
          if(entry != spacing.end()) {
            return std::optional(entry->second);
          } else if(auto reference = document.get(previous).get_reference()) {
            return get_item_margin(document, reference->m_source);
          }
          return std::optional<double>();
        };
        auto old_margin = find(baseline->m_spacing);
        auto new_margin = find(stack.m_spacing);
        if(old_margin.has_value() != new_margin.has_value() ||
            new_margin && !is_near(*old_margin, *new_margin)) {
          return margin;
        }
        auto& old_previous = baseline->m_bounds.at(previous);
        return get_start(baseline->m_bounds.at(item)) -
          (get_start(old_previous) + get_extent(old_previous));
      };
      auto anchor = std::ranges::find_if(items, [&] (const auto& item) {
        return plan.m_followed.contains(item);
      });
      if(start && baseline && plan.m_released.empty() &&
          anchor != items.end() && items.front() != plan.m_kept) {
        if(anchor != items.begin() &&
            baseline->m_bounds.contains(items.front())) {
          auto& previous = bounds.at(*(anchor - 1));
          auto place = get_start(previous) + get_extent(previous) +
            get_gap(*(anchor - 1), *anchor);
          if(std::abs(place - get_start(bounds.at(*anchor))) <= TOLERANCE) {
            anchor = items.begin();
          }
        }
        *start += get_start(bounds.at(*anchor)) -
          get_start(baseline->m_bounds.at(*anchor));
      }
      auto position = start.value_or(get_start(bounds.at(items.front())));
      if(plan.m_has_lead) {
        auto offset = 0.0;
        auto lead = 0.0;
        for(auto i = std::size_t(1); i != items.size(); ++i) {
          offset += get_extent(bounds.at(items[i - 1])) +
            get_gap(items[i - 1], items[i]);
          lead = std::max(lead, -offset);
        }
        position += lead;
      }
      for(auto i = std::size_t(0); i != items.size(); ++i) {
        auto& item = items[i];
        auto& rect = bounds.at(item);
        if(i != 0) {
          auto& previous = bounds.at(items[i - 1]);
          position = get_start(previous) + get_extent(previous) +
            get_gap(items[i - 1], item);
        }
        if(!plan.m_floating.contains(item)) {
          auto delta = position - get_start(rect);
          if(std::abs(delta) > TOLERANCE) {
            if(is_vertical) {
              translate(context, item, Point(0, delta));
              rect.m_y += delta;
            } else {
              translate(context, item, Point(delta, 0));
              rect.m_x += delta;
            }
          }
        } else if(is_vertical) {
          rect.m_y = position;
        } else {
          rect.m_x = position;
        }
      }
    }
    if(is_spacing_changed) {
      auto payload = *document.get(id).get_group();
      payload.m_stack->m_spacing = stack.m_spacing;
      context.m_transaction->replace_payload(id, std::move(payload));
      context.m_is_changed = true;
    }
    if(!background.is_nil() && !plan.m_is_copied) {
      auto content = std::optional<Rect>();
      for(auto& item : items) {
        if(!blanks.contains(item)) {
          content = unite(content, bounds.at(item));
        }
      }
      if(content) {
        fit_background(
          context, id, background, *content, stack.m_padding, baseline);
      }
    }
  }

  void arrange_padding(
      Context& context, const NodeId& id, const Baseline* baseline) {
    auto& document = *context.m_document;
    auto node = document.find(id);
    if(!node || !node->get_group() || !node->get_group()->m_padding) {
      return;
    }
    auto padding = *node->get_group()->m_padding;
    auto children = node->m_children;
    if(!padding.m_has_background || children.size() < 2) {
      return;
    }
    auto content = std::optional<Rect>();
    for(auto i = std::size_t(1); i != children.size(); ++i) {
      if(is_shown(document, children[i])) {
        content = unite(content,
          measure_child(document, children[i], *context.m_measurer));
      }
    }
    if(content) {
      fit_background(context, id, children.front(), *content,
        padding.m_padding, baseline);
    }
  }

  std::optional<Size> combine(
      const std::optional<Size>& left, const std::optional<Size>& right) {
    if(!left || !right) {
      return left ? left : right;
    }
    return Size(std::max(left->m_width, right->m_width),
      std::max(left->m_height, right->m_height));
  }

  std::optional<Size> get_cell_extent(
      const std::vector<NodeId>& cells, auto measure) {
    auto extent = std::optional<Size>();
    for(auto& cell : cells) {
      if(auto bounds = measure(cell)) {
        extent = combine(extent, Size(std::ceil(bounds->m_width - TOLERANCE),
          std::ceil(bounds->m_height - TOLERANCE)));
      }
    }
    return extent;
  }

  Size get_pitch(const RepeatGrid& grid) {
    return Size(grid.m_cell_size.m_width + grid.m_column_spacing,
      grid.m_cell_size.m_height + grid.m_row_spacing);
  }

  bool is_rearranged(const Document& document, const RepeatGrid& grid,
      const std::vector<NodeId>& cells, const OriginalCell& original) {
    auto pitch = get_pitch(grid);
    auto original_pitch = get_pitch(original.m_grid);
    if(grid.m_column_count != original.m_grid.m_column_count ||
        !is_near(pitch.m_width, original_pitch.m_width) ||
        !is_near(pitch.m_height, original_pitch.m_height) ||
        cells.size() != original.m_cells.size()) {
      return true;
    }
    for(auto i = std::size_t(0); i != cells.size(); ++i) {
      if(cells[i] != original.m_cells[i]) {
        auto cell = document.find(original.m_cells[i]);
        if(!cell || cell->m_parent != cells[i]) {
          return true;
        }
      } else if(!is_near(get_transform(document, cells[i]),
          original.m_transforms[i])) {
        return true;
      }
    }
    return false;
  }

  void add_original(const Document& document, Originals& originals,
      const NodeId& id, const Node* record) {
    auto mark = [&] (NodeId id) {
      if(id == originals.m_marked) {
        return;
      }
      originals.m_marked = id;
      for(auto depth = 0; !id.is_nil() && depth != MAXIMUM_DEPTH; ++depth) {
        if(!originals.m_dirty.insert(id)) {
          return;
        }
        auto entry = originals.get_records().find(id);
        if(entry != originals.get_records().end() && entry->second) {
          id = entry->second->m_parent;
        } else if(auto node = document.find(id)) {
          id = node->m_parent;
        } else {
          return;
        }
      }
    };
    if(originals.m_dirty.insert(id) && record) {
      mark(record->m_parent);
    }
    if(auto node = document.find(id)) {
      mark(node->m_parent);
    }
  }

  struct KeptOriginals {
    std::shared_ptr<Originals> m_originals;
    std::uint64_t m_structure_count = 0;
    std::size_t m_undo_count = 0;
    std::size_t m_record_count = 0;
    NodeId m_last;
    std::uint64_t m_epoch = 0;
  };

  std::shared_ptr<const Originals> make_originals(
      const Document& document, KeptOriginals* kept) {
    auto& records = document.get_original_records();
    auto count = std::size_t(0);
    auto originals = std::shared_ptr<Originals>();
    if(kept && kept->m_originals &&
        kept->m_structure_count == document.get_structure_count() &&
        kept->m_undo_count == document.get_undo_count() &&
        kept->m_record_count <= records.size() &&
        (kept->m_record_count == 0 ||
          records[kept->m_record_count - 1].first == kept->m_last)) {
      originals = kept->m_originals;
      count = kept->m_record_count;
    } else {
      originals = std::make_shared<Originals>();
      originals->m_dirty.reserve(records.size());
    }
    originals->m_shared = &document.index_original_records();
    for(auto i = count; i != records.size(); ++i) {
      add_original(
        document, *originals, records[i].first, records[i].second.get());
    }
    if(kept) {
      auto is_same =
        kept->m_originals == originals && count == records.size();
      *kept = KeptOriginals(originals, document.get_structure_count(),
        document.get_undo_count(), records.size(),
        records.empty() ? NodeId() : records.back().first,
        kept->m_epoch + (is_same ? 0 : 1));
    }
    return originals;
  }

  const Originals& get_pass_originals(const Context& context) {
    auto& records = context.m_transaction->get_original_records();
    for(; context.m_count != records.size(); ++context.m_count) {
      auto& entry = records[context.m_count];
      context.m_originals->m_own.emplace(entry.first, entry.second.get());
      add_original(*context.m_document, *context.m_originals, entry.first,
        entry.second.get());
    }
    return *context.m_originals;
  }

  void measure_items(
      const Context& context, std::size_t count, auto measure) {
    get_pass_originals(context);
    measure_nodes(*context.m_document, count, *context.m_measurer,
      [&] (auto i, const auto& measurer) {
        auto item_context = context;
        if(&measurer == context.m_measurer) {
          measure(item_context, i);
          return;
        }
        auto is_measured = true;
        auto item_measurer = TextMeasurer([&] (const auto& text) {
          auto bounds = measurer(text);
          is_measured = is_measured && bounds != Rect();
          return bounds;
        });
        item_context.m_measurer = &item_measurer;
        item_context.m_is_measured = &is_measured;
        measure(item_context, i);
      });
  }

  std::optional<Size> measure_cells(const Context& context,
      const Originals& originals, const std::vector<NodeId>& cells,
      bool is_following, auto measure) {
    auto& pass = get_pass_originals(context);
    auto changed = std::vector<std::size_t>();
    for(auto i = std::size_t(0); i != cells.size(); ++i) {
      if(is_following || originals.m_dirty.contains(cells[i]) ||
          pass.m_dirty.contains(cells[i])) {
        changed.push_back(i);
      }
    }
    auto bounds = std::unordered_map<NodeId, std::optional<Rect>>();
    for(auto& i : changed) {
      bounds.emplace(cells[i], std::nullopt);
    }
    measure_items(context, changed.size(),
      [&] (const Context& context, std::size_t i) {
        auto& cell = cells[changed[i]];
        bounds.find(cell)->second = measure(context, cell);
      });
    return get_cell_extent(cells, [&] (const auto& cell) {
      if(auto entry = bounds.find(cell); entry != bounds.end()) {
        return entry->second;
      }
      return measure(context, cell);
    });
  }

  std::optional<RepeatGrid> fit_grid(const Context& context,
      const Originals& originals, const NodeId& id,
      const OriginalCell& original) {
    auto& document = *context.m_document;
    auto& node = document.get(id);
    auto size = measure_cells(context, originals, node.m_children, false,
      [&] (const Context& context, const auto& cell) {
        return get_bounds(document, cell, get_transform(document, cell),
          BoundsType::DRAW, *context.m_measurer);
      });
    if(!size) {
      return std::nullopt;
    }
    auto grid = *node.get_group()->m_repeat_grid;
    auto resize = [] (double cell, double before, double after) {
      if(before > cell && is_near(cell, after)) {
        return cell;
      }
      return cell + after - before;
    };
    auto& cell_size = original.m_grid.m_cell_size;
    size = Size(
      resize(cell_size.m_width, original.m_extent.m_width, size->m_width),
      resize(
        cell_size.m_height, original.m_extent.m_height, size->m_height));
    if(is_near(size->m_width, grid.m_cell_size.m_width) &&
        is_near(size->m_height, grid.m_cell_size.m_height)) {
      return std::nullopt;
    }
    grid.m_column_spacing -= size->m_width - grid.m_cell_size.m_width;
    grid.m_row_spacing -= size->m_height - grid.m_cell_size.m_height;
    grid.m_cell_size = *size;
    return grid;
  }

  bool resize_cells(Context& context, const NodeId& id,
      const std::optional<RepeatGrid>& grid) {
    if(!grid) {
      return false;
    }
    auto payload = *context.m_document->get(id).get_group();
    payload.m_repeat_grid = *grid;
    context.m_transaction->replace_payload(id, std::move(payload));
    context.m_is_changed = true;
    return true;
  }

  void fit_grids(Context& context, const Originals& originals,
      const std::vector<std::pair<NodeId, OriginalCell>>& grids) {
    auto fitted = std::vector<std::optional<RepeatGrid>>(grids.size());
    measure_items(context, grids.size(),
      [&] (const Context& context, std::size_t i) {
        auto& [id, original] = grids[i];
        auto node = context.m_document->find(id);
        if(node && node->get_group() && node->get_group()->m_repeat_grid) {
          fitted[i] = fit_grid(context, originals, id, original);
        }
      });
    for(auto i = std::size_t(0); i != grids.size(); ++i) {
      auto is_resized = resize_cells(context, grids[i].first, fitted[i]);
      if(context.m_grids) {
        (*context.m_grids)[grids[i].first] |= is_resized;
      }
    }
  }

  void arrange_grid(Context& context, const Originals& originals,
      const NodeId& id, bool is_measured,
      const std::optional<OriginalCell>& original,
      std::vector<std::pair<NodeId, OriginalCell>>* unfitted = nullptr) {
    auto& document = *context.m_document;
    auto node = document.find(id);
    if(!node || !node->get_group() || !node->get_group()->m_repeat_grid) {
      return;
    }
    auto grid = *node->get_group()->m_repeat_grid;
    auto cells = node->m_children;
    if(cells.empty()) {
      return;
    }
    if(!is_measured || !original ||
        is_rearranged(document, grid, cells, *original)) {
      auto base = get_transform(document, cells.front());
      if(original && cells.front() != original->m_cells.front() &&
          std::find(original->m_cells.begin(), original->m_cells.end(),
            cells.front()) != original->m_cells.end()) {
        base = original->m_transforms.front();
        place(context, cells.front(), base);
      }
      auto pitch = get_pitch(grid);
      auto columns = std::max(grid.m_column_count, 1);
      for(auto i = std::size_t(1); i < cells.size(); ++i) {
        auto row = static_cast<int>(i) / columns;
        auto column = static_cast<int>(i) % columns;
        place(context, cells[i], make_translation(
          column * pitch.m_width, row * pitch.m_height) * base);
      }
    }
    if(is_measured && original) {
      if(unfitted) {
        unfitted->emplace_back(id, *original);
      } else {
        fit_grids(context, originals, {{id, *original}});
      }
    }
  }

  const Node* find_pass_record(const Context& context, const NodeId& id) {
    auto& records = get_pass_originals(context).get_records();
    auto record = records.find(id);
    return record == records.end() ? nullptr : record->second;
  }

  const Node* find_original(const Context& context,
      const Originals& originals, const NodeId& id) {
    auto entry = originals.get_records().find(id);
    if(entry != originals.get_records().end()) {
      return entry->second;
    }
    auto& records = get_pass_originals(context).get_records();
    if(auto record = records.find(id); record != records.end()) {
      return record->second;
    }
    return context.m_document->find(id);
  }

  Matrix get_original_transform(const Context& context,
      const Originals& originals, const Node& record) {
    auto node = &record;
    for(auto depth = 0; depth <= MAXIMUM_DEPTH; ++depth) {
      auto reference = node->get_reference();
      if(!reference) {
        return node->m_header.m_transform;
      } else if(reference->m_transform) {
        return *reference->m_transform;
      }
      node = find_original(context, originals, reference->m_source);
      if(!node) {
        break;
      }
    }
    return record.m_header.m_transform;
  }

  const Node* find_original_source(const Context& context,
      const Originals& originals, const Node* record) {
    for(auto depth = 0; record && record->get_reference() &&
        depth != MAXIMUM_DEPTH; ++depth) {
      record =
        find_original(context, originals, record->get_reference()->m_source);
    }
    return record;
  }

  const Group* find_original_group(const Context& context,
      const Originals& originals, const Node* record) {
    auto source = find_original_source(context, originals, record);
    return source ? source->get_group() : nullptr;
  }

  bool is_original_shown(const Context& context, const Originals& originals,
      const NodeId& id) {
    auto record = find_original(context, originals, id);
    auto source = find_original_source(context, originals, record);
    return record && record->m_header.m_is_visible && source &&
      source->m_header.m_is_visible;
  }

  bool is_original_blank(const Context& context, const Originals& originals,
      const NodeId& id) {
    auto record = find_original(context, originals, id);
    auto source = find_original_source(context, originals, record);
    if(!source || !is_original_shown(context, originals, id) ||
        !can_be_blank(source->get_group())) {
      return false;
    } else if(source->get_group()->m_component_instance) {
      return true;
    }
    return std::ranges::any_of(
      record->m_children.empty() ? source->m_children : record->m_children,
      [&] (const auto& child) {
        return is_original_shown(context, originals, child);
      });
  }

  bool is_recorded(
      const Context& context, const Originals& originals, NodeId id) {
    for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
      if(originals.m_dirty.contains(id)) {
        return true;
      }
      auto node = context.m_document->find(id);
      auto reference = node ? node->get_reference() : nullptr;
      if(!reference) {
        return false;
      }
      id = reference->m_source;
    }
    return false;
  }

  std::optional<Rect> measure_original(const Context& context,
    const Originals& originals, const Node& record, const Matrix& parent,
    int depth, BoundsType type, Following following, bool is_counted,
    Lasting& lasting);

  FormerMeasurement measure_current(const Context& context,
      const Originals& originals, const NodeId& id, const Matrix& parent,
      int depth, BoundsType type, Following following, bool is_counted) {
    auto& document = *context.m_document;
    auto measure = [&] () -> std::optional<Rect> {
      if(!is_counted && !is_shown(document, id)) {
        return std::nullopt;
      }
      return get_bounds(document, id, parent * get_transform(document, id),
        type, *context.m_measurer);
    };
    auto former = context.m_former_bounds;
    if(!former || !get_pass_originals(context).get_records().empty() ||
        !former->is_untouched(document, originals, id)) {
      return FormerMeasurement(measure(), Lasting::NEVER);
    }
    auto key = FormerKey(std::bit_cast<std::array<std::uint64_t, 6>>(parent),
      type, following, is_counted);
    if(auto measurement = former->find(id, key, depth)) {
      return *measurement;
    }
    auto measurement = FormerMeasurement(measure(), Lasting::UNTIL_CHANGED);
    if(context.m_is_measured && !*context.m_is_measured) {
      measurement.m_lasting = Lasting::NEVER;
    } else {
      former->store(id, key, depth, measurement);
    }
    return measurement;
  }

  std::optional<Rect> get_original_bounds(const Context& context,
      const Originals& originals, const NodeId& id, const Matrix& parent,
      int depth, BoundsType type, Following following, bool is_background,
      Lasting& lasting) {
    if(depth > MAXIMUM_DEPTH) {
      lasting = Lasting::NEVER;
      return std::nullopt;
    }
    auto is_dirty = originals.m_dirty.contains(id);
    auto is_counted =
      is_background || depth == 0 && type == BoundsType::DRAW;
    if(following != Following::DEEP && !is_dirty &&
        !get_pass_originals(context).m_dirty.contains(id) &&
        (following == Following::NONE ||
          !is_recorded(context, originals, id))) {
      auto measurement = measure_current(context, originals, id, parent,
        depth, type, following, is_counted);
      lasting = std::min(lasting, measurement.m_lasting);
      return measurement.m_bounds;
    }
    auto record = find_original(context, originals, id);
    if(!record || !is_counted && !record->m_header.m_is_visible) {
      return std::nullopt;
    }
    auto is_kept = is_dirty || following == Following::DEEP;
    auto former = is_kept ? context.m_former_bounds : nullptr;
    auto key = FormerKey();
    if(former) {
      key = FormerKey(std::bit_cast<std::array<std::uint64_t, 6>>(parent),
        type, following, is_counted);
      auto measurement = former->find(id, key, depth);
      if(measurement && (measurement->m_lasting == Lasting::ALWAYS ||
          get_pass_originals(context).get_records().empty())) {
        lasting = std::min(lasting, measurement->m_lasting);
        return measurement->m_bounds;
      }
    }
    auto measurement = FormerMeasurement(
      std::nullopt, is_kept ? Lasting::ALWAYS : Lasting::NEVER);
    measurement.m_bounds = measure_original(context, originals, *record,
      parent, depth, type, following, is_counted, measurement.m_lasting);
    if(context.m_is_measured && !*context.m_is_measured) {
      measurement.m_lasting = Lasting::NEVER;
    }
    if(former && measurement.m_lasting != Lasting::NEVER) {
      former->store(id, key, depth, measurement);
    }
    lasting = std::min(lasting, measurement.m_lasting);
    return measurement.m_bounds;
  }

  std::optional<Rect> get_original_bounds(const Context& context,
      const Originals& originals, const NodeId& id, const Matrix& parent,
      int depth, BoundsType type = BoundsType::LAYOUT,
      Following following = Following::NONE) {
    auto lasting = Lasting::ALWAYS;
    return get_original_bounds(context, originals, id, parent, depth, type,
      following, false, lasting);
  }

  std::optional<Rect> measure_original(const Context& context,
      const Originals& originals, const Node& original, const Matrix& parent,
      int depth, BoundsType type, Following following, bool is_counted,
      Lasting& lasting) {
    auto record = &original;
    auto source = find_original_source(context, originals, record);
    if(!source || !is_counted && !source->m_header.m_is_visible) {
      return std::nullopt;
    }
    auto matrix =
      parent * get_original_transform(context, originals, *record);
    if(auto shape = source->get_shape()) {
      auto path = to_path(shape->m_geometry);
      if(path.is_empty()) {
        return std::nullopt;
      } else if(type == BoundsType::DRAW) {
        return get_styled_bounds(path, shape->m_style, false, matrix, type);
      }
      return get_bounds(path, matrix);
    } else if(auto text = source->get_text()) {
      return matrix.map((*context.m_measurer)(*text));
    } else if(auto group = source->get_group();
        group && group->m_mask && !group->m_mask->m_shapes.empty()) {
      auto bounds = std::optional<Rect>();
      for(auto& shape : group->m_mask->m_shapes) {
        auto path = to_path(shape.m_geometry);
        if(!path.is_empty()) {
          bounds = unite(bounds, get_bounds(path, matrix * shape.m_transform));
        }
      }
      return bounds;
    }
    auto group = source->get_group();
    auto is_scrolled = group && group->m_scroll_group;
    auto inner = is_scrolled ? Matrix() : matrix;
    auto bounds = std::optional<Rect>();
    auto is_own = record == source || record->get_reference()->m_has_children;
    auto is_framed = group && group->m_repeat_grid && !is_scrolled &&
      type != BoundsType::DRAW;
    auto& contents = is_own ? record->m_children : source->m_children;
    auto background = type == BoundsType::LAYOUT && group &&
      !contents.empty() && has_padded_background(*group) ?
      contents.front() : NodeId();
    for(auto& child : contents) {
      bounds = unite(bounds, get_original_bounds(context, originals, child,
        inner, depth + 1, type, following, child == background, lasting));
      if(is_framed && bounds) {
        break;
      }
    }
    if(!bounds && type != BoundsType::DRAW && !contents.empty()) {
      if(is_scrolled) {
        bounds = get_scroll_viewport(*group->m_scroll_group);
      } else if(is_framed) {
        bounds = Rect();
      }
    }
    if(is_scrolled && bounds) {
      return matrix.map(get_scroll_frame(*group->m_scroll_group, *bounds));
    } else if(group && group->m_repeat_grid && bounds) {
      auto& size = group->m_repeat_grid->m_size;
      auto clip = matrix.map(Rect(0, 0, size.m_width, size.m_height));
      if(type != BoundsType::DRAW) {
        return clip;
      }
      auto left = std::max(bounds->get_left(), clip.get_left());
      auto top = std::max(bounds->get_top(), clip.get_top());
      auto right = std::min(bounds->get_right(), clip.get_right());
      auto bottom = std::min(bounds->get_bottom(), clip.get_bottom());
      if(right < left || bottom < top) {
        return std::nullopt;
      }
      return Rect(left, top, right - left, bottom - top);
    }
    return bounds;
  }

  std::optional<Rect> get_original_child_bounds(const Context& context,
      const Originals& originals, const NodeId& parent, const NodeId& id,
      BoundsType type = BoundsType::LAYOUT,
      Following following = Following::NONE) {
    auto record = find_original(context, originals, id);
    if(!record || record->m_parent != parent) {
      return std::nullopt;
    }
    return get_original_bounds(
      context, originals, id, Matrix(), 0, type, following);
  }

  std::optional<double> get_original_margin(const Context& context,
      const Originals& originals, const NodeId& id) {
    auto node = find_original(context, originals, id);
    for(auto depth = 0; node && depth != MAXIMUM_DEPTH; ++depth) {
      auto parent = find_original(context, originals, node->m_parent);
      auto group = parent ? parent->get_group() : nullptr;
      if(group && group->m_stack) {
        auto& spacing = group->m_stack->m_spacing;
        if(auto entry = spacing.find(node->get_id());
            entry != spacing.end()) {
          return entry->second;
        }
      } else if(node->m_header.m_stack_margin) {
        return node->m_header.m_stack_margin;
      }
      auto reference = node->get_reference();
      if(!reference) {
        return std::nullopt;
      }
      node = find_original(context, originals, reference->m_source);
    }
    return std::nullopt;
  }

  std::optional<Baseline> make_baseline(const Context& context,
      const Originals& originals, const NodeId& id, bool is_fitted = false,
      const std::unordered_set<NodeId>& holders = {}) {
    auto record = find_original(context, originals, id);
    auto group = find_original_group(context, originals, record);
    if(!group || (!group->m_stack && !group->m_padding)) {
      return std::nullopt;
    }
    auto reference = record->get_reference();
    if(reference && !reference->m_has_children) {
      return std::nullopt;
    }
    auto current = context.m_document->get(id).get_group();
    if(group->m_padding && current && current->m_padding &&
        current->m_padding->m_padding != group->m_padding->m_padding) {
      return std::nullopt;
    }
    auto baseline = Baseline();
    auto children = record->m_children;
    auto background = NodeId();
    if(group->m_stack) {
      auto current = context.m_document->get(id).get_group();
      baseline.m_spacing = reference && current && current->m_stack ?
        current->m_stack->m_spacing : group->m_stack->m_spacing;
      if(reference && current && current->m_stack) {
        for(auto& entry : baseline.m_spacing) {
          auto margin = get_original_margin(context, originals, entry.first);
          auto source = margin ? NodeId() :
            find_mirrored_node(*context.m_document, entry.first);
          if(!source.is_nil()) {
            margin = get_original_margin(context, originals, source);
          }
          entry.second = margin.value_or(entry.second);
        }
      }
      if(group->m_stack->m_has_background && !children.empty()) {
        background = children.front();
        children.erase(children.begin());
      }
    } else if(group->m_padding->m_has_background && !children.empty()) {
      background = children.front();
      children.erase(children.begin());
    }
    for(auto& child : children) {
      if(baseline.m_spacing.contains(child)) {
        continue;
      }
      auto original = find_original(context, originals, child);
      if(original && original->get_reference()) {
        if(auto margin = get_original_margin(context, originals,
            original->get_reference()->m_source)) {
          baseline.m_spacing.emplace(child, *margin);
        }
      }
    }
    auto measure = [&] (const auto& child, auto following) {
      auto bounds = get_original_child_bounds(
        context, originals, id, child, BoundsType::LAYOUT, following);
      if(bounds && group->m_stack) {
        auto item = find_original(context, originals, child);
        *bounds = get_item_bounds(
          find_original_group(context, originals, item),
          get_original_transform(context, originals, *item), *bounds,
          group->m_stack->m_orientation);
      }
      return bounds;
    };
    if(!is_fitted && !background.is_nil() &&
        !find_mirrored_node(*context.m_document, background).is_nil()) {
      auto before = get_original_child_bounds(context, originals, id,
        background, BoundsType::LAYOUT, Following::DEEP);
      auto now =
        measure_child(*context.m_document, background, *context.m_measurer);
      is_fitted = before && now && !is_near(*before, *now);
    }
    auto followed = std::unordered_map<NodeId, Rect>();
    auto order = std::vector<NodeId>();
    for(auto i = children.rbegin(); i != children.rend(); ++i) {
      auto is_toggled = group->m_stack && is_shown(*context.m_document, *i) !=
        is_original_shown(context, originals, *i);
      auto bounds =
        measure(*i, is_toggled ? Following::DEEP : Following::NONE);
      auto original = is_toggled ? bounds :
        is_fitted || holders.contains(*i) ? measure(*i, Following::DEEP) :
        is_recorded(context, originals, *i) ?
          measure(*i, Following::DIRECT) : bounds;
      if(bounds) {
        baseline.m_bounds.emplace(*i, *bounds);
        baseline.m_order.push_back(*i);
        if(original && !is_near(*original, *bounds)) {
          followed.emplace(*i, *original);
        }
        order.push_back(*i);
      } else if(!original && group->m_stack &&
          is_original_blank(context, originals, *i) &&
          !measure(*i, Following::DEEP)) {
        baseline.m_blanks.insert(*i);
        order.push_back(*i);
      }
      baseline.m_content = unite(baseline.m_content, original);
    }
    auto is_even = std::ranges::all_of(baseline.m_order,
      [&] (const auto& child) {
        if(followed.empty() || followed.contains(child) ||
            originals.m_dirty.contains(child)) {
          return true;
        }
        auto original = measure(child, Following::DEEP);
        return !original || is_near(*original, baseline.m_bounds.at(child));
      });
    if(is_even) {
      for(auto& entry : followed) {
        baseline.m_bounds.at(entry.first) = entry.second;
      }
    }
    if(!baseline.m_blanks.empty()) {
      place_blanks(order, baseline.m_blanks, nullptr,
        group->m_stack->m_orientation == Orientation::VERTICAL,
        [&] (const auto& item) {
          auto entry = baseline.m_spacing.find(item);
          return entry == baseline.m_spacing.end() ? 0.0 :
            std::max(entry->second, 0.0);
        }, baseline.m_bounds);
      std::erase_if(order, [&] (const auto& item) {
        return !baseline.m_bounds.contains(item);
      });
      baseline.m_order = std::move(order);
    }
    if(!background.is_nil()) {
      baseline.m_background = get_original_child_bounds(
        context, originals, id, background, BoundsType::LAYOUT,
        Following::DIRECT);
      if(auto entry = originals.get_records().find(background);
          entry != originals.get_records().end()) {
        baseline.m_background_record =
          find_original_source(context, originals, entry->second);
        if(baseline.m_background_record) {
          baseline.m_background_transform =
            get_original_transform(context, originals, *entry->second);
          if(auto group = baseline.m_background_record->get_group();
              group && group->m_scroll_group) {
            baseline.m_background = std::nullopt;
          }
        }
      }
    }
    return baseline;
  }

  bool has_background(const Group& group) {
    return (group.m_stack && group.m_stack->m_has_background) ||
      (group.m_padding && group.m_padding->m_has_background);
  }

  std::optional<Margins> measure_padding(
      const Context& context, const NodeId& id, bool is_overlapped) {
    auto& document = *context.m_document;
    auto& children = document.get(id).m_children;
    if(children.size() < 2 ||
        !is_valid_background(document, children.front())) {
      return std::nullopt;
    }
    auto background =
      measure_child(document, children.front(), *context.m_measurer);
    if(!background) {
      return std::nullopt;
    }
    auto content = std::optional<Rect>();
    for(auto i = std::size_t(1); i != children.size(); ++i) {
      if(!is_shown(document, children[i])) {
        continue;
      }
      if(auto bounds =
          measure_child(document, children[i], *context.m_measurer)) {
        if(is_overlapped && !is_overlapping(*background, *bounds)) {
          return std::nullopt;
        }
        content = unite(content, *bounds);
      }
    }
    if(!content) {
      return std::nullopt;
    }
    return Margins(content->get_top() - background->get_top(),
      background->get_right() - content->get_right(),
      background->get_bottom() - content->get_bottom(),
      content->get_left() - background->get_left());
  }

  void drop_background(
      Context& context, const NodeId& id, const NodeId& background) {
    auto& document = *context.m_document;
    auto payload = *document.get(id).get_group();
    auto& padding = payload.m_stack ? payload.m_stack->m_padding :
      payload.m_padding->m_padding;
    auto& is_background = payload.m_stack ?
      payload.m_stack->m_has_background : payload.m_padding->m_has_background;
    if(auto measured = payload.m_stack ? std::nullopt :
        measure_padding(context, id, true)) {
      padding = *measured;
    } else {
      auto is_inside = false;
      auto ancestor = document.find(background);
      for(auto depth = 0; ancestor && !is_inside && depth != MAXIMUM_DEPTH;
          ++depth) {
        is_inside = ancestor->m_parent == id;
        ancestor = document.find(ancestor->m_parent);
      }
      is_background = false;
      if(is_inside) {
        padding = Margins();
      } else {
        padding = Margins(std::max(0.0, padding.m_top),
          std::max(0.0, padding.m_right), std::max(0.0, padding.m_bottom),
          std::max(0.0, padding.m_left));
      }
    }
    context.m_transaction->replace_payload(id, std::move(payload));
    context.m_is_changed = true;
  }

  NodeId find_mirror(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    if(!node) {
      return NodeId();
    }
    auto owner = find_instance(document, node->m_parent);
    if(!owner.is_nil()) {
      auto& sync_map = get_instance_role(document.get(owner))->m_sync_map;
      if(auto entry = sync_map.find(id); entry != sync_map.end()) {
        return entry->second;
      }
    }
    if(auto reference = node->get_reference()) {
      return reference->m_source;
    }
    return NodeId();
  }

  NodeId find_mirrored_layout(const Document& document, const NodeId& id) {
    auto role = get_instance_role(document.get(id));
    return role ? get_source_tree(document, *role) :
      find_mirror(document, id);
  }

  bool follow_order(
      Context& context, const Originals& originals, const NodeId& id) {
    auto& document = *context.m_document;
    auto source = find_mirrored_layout(document, id);
    auto node = source == id ? nullptr : document.find(source);
    auto record = node ? find_original(context, originals, source) : nullptr;
    if(!record || record->m_children == node->m_children) {
      return false;
    }
    auto children = document.get(id).m_children;
    auto copies = std::unordered_map<NodeId, NodeId>();
    auto previous = std::vector<NodeId>();
    for(auto& child : children) {
      previous.push_back(find_mirror(document, child));
      copies.emplace(previous.back(), child);
    }
    if(previous != record->m_children ||
        previous.size() != node->m_children.size()) {
      return false;
    }
    auto order = std::vector<NodeId>();
    for(auto& child : node->m_children) {
      auto copy = copies.find(child);
      if(copy == copies.end()) {
        return false;
      }
      order.push_back(copy->second);
    }
    reorder(context, id, order);
    return true;
  }

  NodeId find_shown_source(const Document& document, const NodeId& id) {
    auto source = id;
    for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
      auto mirror = find_mirror(document, source);
      if(mirror.is_nil() || mirror == source) {
        break;
      }
      source = mirror;
    }
    return source;
  }

  class EditedSources {
    public:
      EditedSources(const Document& document,
        const std::unordered_set<NodeId>& edited)
        : m_document(&document),
          m_edited(&edited),
          m_count(0),
          m_is_built(false),
          m_is_searched(false) {}

      const std::unordered_set<NodeId>& get_edited() const {
        return *m_edited;
      }

      bool is_first_search() {
        return !m_is_built && !std::exchange(m_is_searched, true);
      }

      auto find(const NodeId& source) {
        update();
        return std::ranges::equal_range(
          m_layers, source, {}, &std::pair<NodeId, NodeId>::first) |
          std::views::values;
      }

    private:
      struct Link {
        NodeId m_parent;
        std::optional<SyncMap> m_sync_map;
        bool m_is_present;
      };
      const Document* m_document;
      const std::unordered_set<NodeId>* m_edited;
      std::vector<std::pair<NodeId, NodeId>> m_layers;
      IdMap<NodeId> m_mirrors;
      IdMap<Link> m_links;
      std::uint64_t m_count;
      bool m_is_built;
      bool m_is_searched;

      void add_links(const NodeId& id) {
        auto current = id;
        while(!current.is_nil() && !m_links.contains(current)) {
          auto link = Link(NodeId(), std::nullopt, false);
          auto node = m_document->find(current);
          if(node) {
            link.m_parent = node->m_parent;
            link.m_is_present = true;
            if(auto role = get_instance_role(*node)) {
              link.m_sync_map = role->m_sync_map;
            }
          }
          auto parent = link.m_parent;
          m_links.emplace(current, std::move(link));
          current = parent;
        }
      }

      NodeId get_mirror(const NodeId& id) {
        auto entry = m_mirrors.find(id);
        if(entry == m_mirrors.end()) {
          add_links(id);
          entry = m_mirrors.emplace(id, find_mirror(*m_document, id)).first;
        }
        return entry->second;
      }

      bool is_mirror_changed(const NodeId& id) const {
        auto entry = m_mirrors.find(id);
        return entry != m_mirrors.end() &&
          find_mirror(*m_document, id) != entry->second;
      }

      bool is_relinked(const NodeId& id) {
        auto entry = m_links.find(id);
        if(entry == m_links.end()) {
          return false;
        }
        auto& link = entry->second;
        auto node = m_document->find(id);
        if(!node) {
          return link.m_is_present;
        }
        auto role = get_instance_role(*node);
        if(!link.m_is_present || node->m_parent != link.m_parent ||
            !role != !link.m_sync_map) {
          return true;
        }
        auto is_changed = is_mirror_changed(id);
        if(role) {
          auto check = [&] (const auto& entry) {
            is_changed = is_changed || is_mirror_changed(entry.first);
          };
          role->m_sync_map.for_each_change(*link.m_sync_map, check);
          link.m_sync_map->for_each_change(role->m_sync_map, check);
          link.m_sync_map = role->m_sync_map;
        }
        return is_changed;
      }

      void build() {
        m_layers.clear();
        m_mirrors = IdMap<NodeId>();
        m_links = IdMap<Link>();
        m_layers.reserve(m_edited->size());
        m_mirrors.reserve(m_edited->size());
        m_links.reserve(m_edited->size());
        for(auto& layer : *m_edited) {
          add_links(layer);
          if(!m_document->find(layer)) {
            continue;
          }
          auto source = layer;
          for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
            auto mirror = get_mirror(source);
            if(mirror.is_nil() || mirror == source) {
              break;
            }
            source = mirror;
          }
          m_layers.emplace_back(source, layer);
        }
        std::ranges::stable_sort(
          m_layers, {}, &std::pair<NodeId, NodeId>::first);
      }

      void update() {
        auto count = m_document->get_modification_count();
        if(m_is_built && count == m_count) {
          return;
        }
        auto modified = m_is_built ?
          m_document->get_modified_since(m_count) : std::nullopt;
        if(!modified || std::ranges::any_of(*modified,
            [&] (const auto& id) { return is_relinked(id); })) {
          build();
          m_is_built = true;
        }
        m_count = count;
      }
  };

  const ComponentInstance* find_shown_role(
      const Document& document, const NodeId& id) {
    auto rendered = document.find(id) ? find_rendered_node(document, id) :
      nullptr;
    return rendered ? get_instance_role(*rendered) : nullptr;
  }

  struct FollowedComponents {
    std::unordered_set<ComponentId> m_components;
    std::unordered_set<NodeId> m_trees;
    std::unordered_map<NodeId, bool> m_holders;
    bool m_has_mains = false;
  };

  std::optional<ComponentId> find_padding_main(const Document& document,
      const Originals& originals, const NodeId& id) {
    auto record = originals.get_records().find(id);
    auto node = record != originals.get_records().end() && record->second ?
      record->second : document.find(id);
    if(!node || !document.find(node->m_parent)) {
      return std::nullopt;
    }
    auto find_record = [&] (const NodeId& id) {
      auto entry = originals.get_records().find(id);
      return entry != originals.get_records().end() && entry->second ?
        entry->second : document.find(id);
    };
    auto parent = find_record(node->m_parent);
    auto shown = parent;
    for(auto depth = 0; shown && shown->get_reference() &&
        depth != MAXIMUM_DEPTH; ++depth) {
      shown = find_record(shown->get_reference()->m_source);
    }
    auto group = shown ? shown->get_group() : nullptr;
    if(!group || !group->m_padding || !group->m_padding->m_has_background ||
        !group->m_padding->m_is_content_aware ||
        parent->m_children.size() < 2 || parent->m_children.front() != id) {
      return std::nullopt;
    }
    for(auto owner = find_instance(document, node->m_parent);
        !owner.is_nil(); owner = find_instance(
          document, document.get(owner).m_parent)) {
      auto role = get_instance_role(document.get(owner));
      if(role->m_is_main) {
        return role->m_component;
      }
      if(document.get(owner).m_parent.is_nil()) {
        break;
      }
    }
    return std::nullopt;
  }

  void add_trees(const Document& document, FollowedComponents& followed) {
    for(auto& component : followed.m_components) {
      auto entry = document.get_resources().m_components.find(component);
      if(entry == document.get_resources().m_components.end()) {
        continue;
      }
      followed.m_trees.insert(entry->second.m_master);
      for(auto& state : entry->second.m_states) {
        followed.m_trees.insert(state.m_tree);
      }
    }
  }

  FollowedComponents find_followed_components(const Document& document,
      const Originals& originals, const LayoutOptions& options) {
    auto followed = FollowedComponents();
    for(auto& edited : options.m_edited) {
      if(auto component = find_padding_main(document, originals, edited)) {
        followed.m_components.insert(*component);
      }
    }
    add_trees(document, followed);
    return followed;
  }

  bool is_followed_stack(const Document& document,
      const FollowedComponents& followed, const NodeId& id) {
    auto node = document.find(id);
    for(auto depth = 0; node && depth != MAXIMUM_DEPTH; ++depth) {
      auto role = find_shown_role(document, node->get_id());
      if(role && followed.m_components.contains(role->m_component)) {
        return true;
      }
      if(node->m_parent.is_nil()) {
        return followed.m_trees.contains(node->get_id());
      }
      node = document.find(node->m_parent);
    }
    return false;
  }

  bool holds_followed_copy(const Document& document,
      FollowedComponents& followed, const NodeId& id, int depth) {
    if(auto entry = followed.m_holders.find(id);
        entry != followed.m_holders.end()) {
      return entry->second;
    }
    auto role = find_shown_role(document, id);
    auto is_holder = role && (followed.m_has_mains || !role->m_is_main) &&
      followed.m_components.contains(role->m_component);
    if(!is_holder && depth != MAXIMUM_DEPTH) {
      for(auto& child : document.get(id).m_children) {
        if(holds_followed_copy(document, followed, child, depth + 1)) {
          is_holder = true;
          break;
        }
      }
    }
    followed.m_holders.emplace(id, is_holder);
    return is_holder;
  }

  std::unordered_set<NodeId> find_followed_items(const Context& context,
      FollowedComponents& followed, const NodeId& id,
      const Baseline& baseline) {
    auto& document = *context.m_document;
    auto items = std::unordered_set<NodeId>();
    for(auto& child : document.get(id).m_children) {
      if(baseline.m_bounds.contains(child) &&
          measure_child(document, child, *context.m_measurer) &&
          holds_followed_copy(document, followed, child, 0)) {
        items.insert(child);
      }
    }
    return items;
  }

  NodeId find_state_source(const Document& document, const NodeId& id) {
    auto root = id;
    while(!document.get(root).m_parent.is_nil()) {
      root = document.get(root).m_parent;
    }
    if(document.is_on_canvas(root)) {
      return NodeId();
    }
    for(auto& entry : document.get_resources().m_components) {
      for(auto& state : entry.second.m_states) {
        if(state.m_tree == root) {
          auto source = state.m_sync_map.find(id);
          return source == state.m_sync_map.end() ? NodeId() : source->second;
        }
      }
    }
    return NodeId();
  }

  NodeId find_default_source(const Document& document, const NodeId& id) {
    auto source = find_shown_source(document, id);
    for(auto depth = 0; depth != MAXIMUM_DEPTH && document.find(source);
        ++depth) {
      auto state = find_state_source(document, source);
      if(state.is_nil()) {
        break;
      }
      source = find_shown_source(document, state);
    }
    return source;
  }

  bool is_followed_in_main(
      const Document& document, NodeId edited, NodeId copy) {
    for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
      auto owner = find_instance(document, document.get(edited).m_parent);
      if(owner.is_nil() || find_default_source(document, edited) !=
          find_default_source(document, copy)) {
        return false;
      } else if(get_instance_role(document.get(owner))->m_is_main) {
        return true;
      }
      edited = owner;
      copy = find_instance(document, document.get(copy).m_parent);
      if(copy.is_nil()) {
        return false;
      }
    }
    return false;
  }

  NodeId find_followed_in_main(const Document& document,
      const LayoutOptions& options, const NodeId& id) {
    for(auto& edited : options.m_edited) {
      if(edited != id && document.find(edited) &&
          is_followed_in_main(document, edited, id)) {
        return document.get(edited).m_parent;
      }
    }
    return NodeId();
  }

  NodeId find_followed_main(const Document& document,
      EditedSources& sources, const NodeId& id) {
    auto source = find_shown_source(document, id);
    auto find_main = [&] (const auto& layers) {
      for(auto& edited : layers) {
        if(edited == id || !document.find(edited)) {
          continue;
        }
        auto owner = find_instance(document, document.get(edited).m_parent);
        if(!owner.is_nil() &&
            get_instance_role(document.get(owner))->m_is_main &&
            find_shown_source(document, edited) == source) {
          return document.get(edited).m_parent;
        }
      }
      return NodeId();
    };
    if(sources.is_first_search()) {
      return find_main(sources.get_edited());
    }
    return find_main(sources.find(source));
  }

  NodeId find_followed_in_frame(const Document& document,
      EditedSources& sources, const NodeId& id) {
    auto& node = document.get(id);
    if(node.get_reference() || node.m_children.size() < 2) {
      return NodeId();
    }
    auto main = find_followed_main(document, sources, node.m_children.front());
    if(main.is_nil() || !std::all_of(
        node.m_children.begin() + 1, node.m_children.end(),
        [&] (const auto& child) {
          auto source = find_shown_source(document, child);
          return source == child || !document.find(source) ||
            get_transform(document, child) == get_transform(document, source);
        })) {
      return NodeId();
    }
    return main;
  }

  bool follow_main_padding(Context& context, const Originals& originals,
      const LayoutOptions& options, EditedSources& sources,
      const NodeId& id) {
    if(options.m_padded.contains(id)) {
      return false;
    }
    auto& document = *context.m_document;
    auto main = find_followed_in_frame(document, sources, id);
    if(main.is_nil()) {
      return false;
    }
    auto padding = measure_padding(context, main, true);
    if(!padding) {
      if(measure_padding(context, id, true)) {
        return false;
      }
      drop_background(context, id, document.get(id).m_children.front());
      return true;
    }
    auto original = find_original_group(
      context, originals, find_original(context, originals, main));
    if(original && original->m_padding && is_near(
        original->m_padding->m_padding, *padding)) {
      return false;
    }
    auto payload = *document.get(id).get_group();
    if(payload.m_padding->m_padding != *padding) {
      payload.m_padding->m_padding = *padding;
      context.m_transaction->replace_payload(id, std::move(payload));
      context.m_is_changed = true;
    }
    arrange_padding(context, id, nullptr);
    return true;
  }

  bool is_rotation_followed(const Context& context,
      const Originals& originals, const LayoutOptions& options,
      const NodeId& id) {
    auto& document = *context.m_document;
    auto& node = document.get(id);
    if(options.m_padded.contains(id) || node.m_children.size() < 2) {
      return false;
    }
    auto& background = node.m_children.front();
    auto transform = get_transform(document, background);
    if(transform.m_b == 0 && transform.m_c == 0) {
      return false;
    }
    auto main = find_followed_in_main(document, options, background);
    if(main.is_nil()) {
      auto source = find_state_source(document, background);
      if(!source.is_nil()) {
        main = find_followed_in_main(document, options, source);
      }
    }
    auto record =
      main.is_nil() ? nullptr : find_original(context, originals, main);
    if(record) {
      record = find_original_source(context, originals, record);
    }
    auto group = record ? record->get_group() : nullptr;
    return group && group->m_padding &&
      group->m_padding->m_padding == node.get_group()->m_padding->m_padding;
  }

  bool has_arrival(const Analysis& analysis, const Node& node) {
    return std::ranges::any_of(node.m_children, [&] (const auto& child) {
      return analysis.m_arrived.contains(child);
    });
  }

  bool is_background_edited(const Context& context,
      const Originals& originals, const LayoutOptions& options,
      const NodeId& id) {
    auto& document = *context.m_document;
    auto& node = document.get(id);
    auto group = node.get_group();
    if(!group || !group->m_padding || !group->m_padding->m_has_background ||
        !group->m_padding->m_is_content_aware ||
        node.m_children.size() < 2) {
      return false;
    }
    auto& background = node.m_children.front();
    auto record = find_original(context, originals, id);
    if(!record || record->m_children.empty() ||
        record->m_children.front() != background) {
      return false;
    }
    return options.m_edited.contains(background);
  }

  bool is_edited_layer(const Document& document,
      const std::unordered_set<NodeId>& edited, EditedSources& sources,
      const NodeId& id) {
    return edited.contains(id) ||
      !sources.find(find_shown_source(document, id)).empty();
  }

  bool is_hidden_spacing_followed(const Context& context,
      const Originals& originals, const NodeId& id) {
    auto& document = *context.m_document;
    auto source = find_shown_source(document, id);
    if(source == id || is_shown(document, source)) {
      return false;
    }
    auto node = document.find(source);
    auto group = node ? node->get_group() : nullptr;
    auto record = find_original(context, originals, source);
    auto original = record ? record->get_group() : nullptr;
    return group && group->m_stack && original && original->m_stack &&
      record->m_children == node->m_children &&
      group->m_stack->m_spacing != original->m_stack->m_spacing;
  }

  void keep_places(Context& context, const Originals& originals,
      const LayoutOptions& options, EditedSources& sources,
      const Entry& entry, const NodeId& id, const Baseline* baseline) {
    auto& document = *context.m_document;
    auto stack = *document.get(id).get_group()->m_stack;
    auto children = document.get(id).m_children;
    auto background = stack.m_has_background && !children.empty() ?
      children.front() : NodeId();
    for(auto& child : children) {
      if(find_mirrored_node(document, child).is_nil() ||
          is_edited_layer(document, options.m_edited, sources, child)) {
        continue;
      }
      if(child == background) {
        if(baseline && baseline->m_content) {
          fit_background(context, id, background, *baseline->m_content,
            stack.m_padding, baseline);
        }
        continue;
      }
      auto record = entry.m_reshaped.contains(child) ? nullptr :
        find_original(context, originals, child);
      auto transform = Matrix();
      for(auto depth = 0; record && depth != MAXIMUM_DEPTH; ++depth) {
        transform =
          get_original_transform(context, originals, *record) * transform;
        if(record->m_parent == id) {
          place(context, child, transform);
          break;
        }
        record = find_original(context, originals, record->m_parent);
      }
    }
  }

  void derive_padding(Context& context, const NodeId& id) {
    auto& document = *context.m_document;
    auto padding = measure_padding(context, id, true);
    if(!padding) {
      drop_background(context, id, document.get(id).m_children.front());
      return;
    }
    auto payload = *document.get(id).get_group();
    auto& current = payload.m_padding->m_padding;
    if(is_near(padding->m_top, current.m_top) &&
        is_near(padding->m_right, current.m_right) &&
        is_near(padding->m_bottom, current.m_bottom) &&
        is_near(padding->m_left, current.m_left)) {
      return;
    }
    current = *padding;
    context.m_transaction->replace_payload(id, std::move(payload));
    context.m_is_changed = true;
  }

  bool follow_grouped_background(
      Context& context, const Originals& originals, const NodeId& id) {
    auto& document = *context.m_document;
    auto background = document.get(id).m_children.front();
    auto source = document.find(find_shown_source(document, background));
    auto main = source && source->get_id() != background ?
      document.find(source->m_parent) : nullptr;
    auto group = main ? main->get_group() : nullptr;
    if(!group || !group->m_padding || !group->m_padding->m_has_background ||
        main->m_children.front() != source->get_id()) {
      return false;
    }
    auto original = find_original_group(
      context, originals, find_original(context, originals, main->get_id()));
    auto padding = measure_padding(context, main->get_id(), true);
    if(!original || !original->m_padding || !padding) {
      return false;
    }
    auto payload = *document.get(id).get_group();
    auto& current = payload.m_padding->m_padding;
    if(is_near(current, original->m_padding->m_padding) &&
        !is_near(current, *padding)) {
      current = *padding;
      context.m_transaction->replace_payload(id, std::move(payload));
      context.m_is_changed = true;
    }
    arrange_padding(context, id, nullptr);
    return true;
  }

  bool refresh_background(Context& context, const Analysis& analysis,
      const Originals& originals, const NodeId& id, bool is_changed) {
    auto& document = *context.m_document;
    auto node = document.find(id);
    auto group = node ? node->get_group() : nullptr;
    if(!group || !has_background(*group) || node->m_children.empty()) {
      return false;
    }
    auto& children = node->m_children;
    auto front = children.front();
    auto background = front;
    auto is_held = true;
    auto record = find_original(context, originals, id);
    auto original = find_original_group(context, originals, record);
    if(original && has_background(*original) && !record->m_children.empty()) {
      background = record->m_children.front();
    }
    if(front != background) {
      if(std::find(children.begin(), children.end(), background) !=
          children.end()) {
        context.m_transaction->move(background, id, 0);
        context.m_is_changed = true;
        return false;
      }
      auto holder = document.find(background);
      for(auto depth = 0; holder && holder->m_parent != id &&
          depth != MAXIMUM_DEPTH; ++depth) {
        holder = document.find(holder->m_parent);
      }
      is_held = holder && holder->get_id() == front;
      auto front_record = find_original(context, originals, front);
      if(!group->m_stack && is_held && !front_record &&
          follow_grouped_background(context, originals, id)) {
        return true;
      }
      auto is_kept = front_record &&
        std::ranges::contains(record->m_children, front) &&
        (!group->m_stack || is_near(get_transform(document, front),
          get_original_transform(context, originals, *front_record)));
      if(is_kept || !analysis.m_arrived.contains(front) &&
          (!front_record || front_record->m_parent == id)) {
        drop_background(context, id, background);
        return true;
      }
      if(!group->m_stack && is_held) {
        if(auto padding = measure_padding(context, id, true)) {
          auto& current = group->m_padding->m_padding;
          if(!is_near(padding->m_top, current.m_top) ||
              !is_near(padding->m_right, current.m_right) ||
              !is_near(padding->m_bottom, current.m_bottom) ||
              !is_near(padding->m_left, current.m_left)) {
            auto payload = *group;
            payload.m_padding->m_padding = *padding;
            context.m_transaction->replace_payload(id, std::move(payload));
            context.m_is_changed = true;
          }
          return true;
        }
      }
    }
    if(is_changed && !is_valid_background(document, front) &&
        !(is_held && is_scrolled_background(document, id))) {
      drop_background(context, id, background);
      return true;
    }
    return false;
  }

  double get_emptied_shift(const Context& context, const Originals& originals,
      const NodeId& id, Orientation orientation) {
    if(orientation != Orientation::VERTICAL) {
      return 0;
    }
    auto& document = *context.m_document;
    auto& children = document.get(id).m_children;
    for(auto i = children.rbegin(); i != children.rend(); ++i) {
      auto node = document.find(*i);
      auto group = node ? node->get_group() : nullptr;
      if(!group || !group->m_padding || group->m_padding->m_has_background ||
          node->m_children.size() < 2) {
        continue;
      }
      auto record = find_original(context, originals, *i);
      auto original = find_original_group(context, originals, record);
      auto& layers = node->m_children;
      if(!original || !original->m_padding ||
          !original->m_padding->m_has_background ||
          record->m_children != layers) {
        continue;
      }
      if(!is_shown(document, layers.front()) ||
          std::any_of(layers.begin() + 1, layers.end(),
            [&] (const auto& layer) { return is_shown(document, layer); }) ||
          std::none_of(layers.begin() + 1, layers.end(),
            [&] (const auto& layer) {
              auto before = find_original(context, originals, layer);
              return before && before->m_header.m_is_visible;
            })) {
        continue;
      }
      if(auto bounds =
          measure_child(document, layers.front(), *context.m_measurer)) {
        return bounds->m_y;
      }
    }
    return 0;
  }

  NodeId find_vacated_item(
      const Context& context, const Originals& originals, const NodeId& id) {
    auto& document = *context.m_document;
    auto& children = document.get(id).m_children;
    for(auto i = children.rbegin(); i != children.rend(); ++i) {
      auto node = document.find(*i);
      auto group = node ? node->get_group() : nullptr;
      if(!group || !group->m_padding || !group->m_padding->m_is_content_aware ||
          group->m_padding->m_has_background) {
        continue;
      }
      auto record = find_original(context, originals, *i);
      auto original = find_original_group(context, originals, record);
      if(!original || !original->m_padding ||
          original->m_padding->m_has_background) {
        continue;
      }
      auto& layers = node->m_children;
      if(std::any_of(record->m_children.begin(), record->m_children.end(),
          [&] (const auto& layer) {
            return std::find(layers.begin(), layers.end(), layer) ==
              layers.end();
          })) {
        return *i;
      }
    }
    return NodeId();
  }

  bool is_swapped(
      const Document& document, const NodeId& left, const NodeId& right) {
    auto has_state = [&] (const NodeId& id, const NodeId& tree) {
      auto node = document.find(id);
      auto role = node ? get_instance_role(*node) : nullptr;
      return role && std::ranges::contains(
        role->m_states, tree, &ComponentState::m_tree);
    };
    return has_state(left, right) || has_state(right, left);
  }

  std::optional<MarginPlan> make_margin_plan(
      const Context& context, const Originals& originals, const NodeId& id) {
    auto record = find_original(context, originals, id);
    auto group = find_original_group(context, originals, record);
    if(!group || !group->m_stack) {
      return std::nullopt;
    }
    auto children = record->m_children;
    if(group->m_stack->m_has_background && !children.empty()) {
      children.erase(children.begin());
    }
    auto plan = MarginPlan();
    plan.m_initial.assign(children.rbegin(), children.rend());
    plan.m_had_background = group->m_stack->m_has_background;
    auto members = std::unordered_set<NodeId>(
      record->m_children.begin(), record->m_children.end());
    for(auto& child : context.m_document->get(id).m_children) {
      if(members.contains(child)) {
        continue;
      }
      auto is_stacked = false;
      if(auto original = find_original(context, originals, child)) {
        if(auto parent = find_original(context, originals, original->m_parent);
            parent && parent->get_group() &&
            context.m_document->find(original->m_parent) &&
            !is_swapped(*context.m_document, id, original->m_parent)) {
          is_stacked = static_cast<bool>(parent->get_group()->m_stack);
        }
      }
      plan.m_arrivals.emplace(child, is_stacked);
    }
    return plan;
  }

  bool is_restructured(const Context& context, const Originals& originals,
      const NodeId& id) {
    auto plan = make_margin_plan(context, originals, id);
    auto node = context.m_document->find(id);
    auto group = node ? node->get_group() : nullptr;
    if(!plan || !group || !group->m_stack) {
      return true;
    }
    auto entries =
      std::vector<NodeId>(node->m_children.rbegin(), node->m_children.rend());
    if(group->m_stack->m_has_background && !entries.empty()) {
      entries.pop_back();
    }
    return !plan->m_arrivals.empty() || plan->m_initial != entries ||
      plan->m_had_background != group->m_stack->m_has_background;
  }

  bool has_own_margin(const Document& document, const NodeId& id) {
    return !find_mirrored_node(document, id).is_nil() &&
      is_property_overridden(document, id, MARGIN_PROPERTY);
  }

  std::vector<NodeId> find_cleared_margins(const Document& document,
      const ChangeSet& changes, const std::unordered_set<NodeId>& kept) {
    auto inserted =
      IdSet(changes.m_inserted.begin(), changes.m_inserted.end());
    auto arrivals = changes.m_moved;
    for(auto& id : changes.m_inserted) {
      auto node = document.find(id);
      if(node && !inserted.contains(node->m_parent)) {
        arrivals.push_back(id);
      }
    }
    auto cleared = std::vector<NodeId>();
    for(auto& id : arrivals) {
      auto node = document.find(id);
      if(!node) {
        continue;
      }
      if(auto parent = document.find(node->m_parent)) {
        if(parent->get_reference() ||
            (parent->get_group() && parent->get_group()->m_stack)) {
          continue;
        }
        auto grid = document.find(parent->m_parent);
        if(grid && grid->get_group() && grid->get_group()->m_repeat_grid) {
          continue;
        }
      }
      if(node->m_header.m_stack_margin || has_own_margin(document, id)) {
        cleared.push_back(id);
      }
      auto group = node->get_group();
      if(!node->get_reference() && (!group || !group->m_stack) &&
          !kept.contains(id)) {
        for(auto& child : node->m_children) {
          if(document.get(child).m_header.m_stack_margin) {
            cleared.push_back(child);
          }
        }
      }
    }
    return cleared;
  }

  bool needs_original_cell(const Context& context,
      const Originals& originals, const Node& grid, bool is_measured) {
    if(is_measured) {
      return true;
    }
    auto record = find_original(context, originals, grid.get_id());
    if(record && record->m_children.empty()) {
      record = find_original_source(context, originals, record);
    }
    return record && !record->m_children.empty() &&
      !grid.m_children.empty() &&
      record->m_children.front() != grid.m_children.front();
  }

  std::optional<Size> get_original_extent(const Context& context,
      const Originals& originals, const NodeId& id,
      const std::vector<NodeId>& cells, Following following) {
    return measure_cells(
      context, originals, cells, following == Following::DEEP,
      [&] (const Context& context, const auto& cell) {
        return get_original_child_bounds(
          context, originals, id, cell, BoundsType::DRAW, following);
      });
  }

  std::optional<OriginalCell> get_original_cell(const Context& context,
      const Originals& originals, const NodeId& id,
      Following following = Following::NONE) {
    auto record = find_original(context, originals, id);
    auto source = find_original_source(context, originals, record);
    auto group = source ? source->get_group() : nullptr;
    if(!group || !group->m_repeat_grid) {
      return std::nullopt;
    }
    if(record->m_children.empty()) {
      record = source;
    }
    if(record->m_children.empty()) {
      return std::nullopt;
    }
    auto extent = get_original_extent(
      context, originals, record->get_id(), record->m_children, following);
    if(!extent) {
      return std::nullopt;
    }
    auto transforms = std::vector<Matrix>();
    for(auto& cell : record->m_children) {
      auto original = find_original(context, originals, cell);
      transforms.push_back(original ?
        get_original_transform(context, originals, *original) : Matrix());
    }
    return OriginalCell(*group->m_repeat_grid, record->m_children,
      std::move(transforms), *extent);
  }

  bool is_new_layout(const Context& context, const Originals& originals,
      const NodeId& id, const Group& group) {
    auto entry = originals.get_records().find(id);
    if(entry == originals.get_records().end()) {
      return false;
    }
    auto record = find_original_group(context, originals, entry->second);
    return !record || static_cast<bool>(record->m_stack) !=
      static_cast<bool>(group.m_stack) ||
      static_cast<bool>(record->m_padding) !=
        static_cast<bool>(group.m_padding);
  }

  NodeId clone(Context& context, const NodeId& source, const NodeId& parent) {
    auto copy =
      copy_into(*context.m_document, *context.m_transaction, source, parent);
    if(!copy.is_nil()) {
      context.m_is_changed = true;
    }
    return copy;
  }

  bool is_image(const Fill& fill) {
    return std::holds_alternative<ImageFill>(fill);
  }

  std::vector<std::pair<TextStyle, CharacterStyleId>> get_styles(
      const std::vector<TextRun>& runs) {
    auto styles = std::vector<std::pair<TextStyle, CharacterStyleId>>();
    for(auto& run : runs) {
      auto style = std::pair(run.m_style, run.m_character_style);
      if(std::find(styles.begin(), styles.end(), style) == styles.end()) {
        styles.push_back(std::move(style));
      }
    }
    return styles;
  }

  bool has_same_styles(
      const std::vector<TextRun>& left, const std::vector<TextRun>& right) {
    return get_styles(left) == get_styles(right);
  }

  std::vector<TextRun> restyle(const Text& source, std::size_t length) {
    if(source.m_runs.empty()) {
      return {};
    }
    auto total = std::size_t(0);
    for(auto& run : source.m_runs) {
      total += run.m_length;
    }
    if(total == length) {
      return source.m_runs;
    }
    auto run = source.m_runs.front();
    run.m_length = length;
    return std::vector{run};
  }

  TextStyleEdit get_changes(const TextStyle& before, const TextStyle& after) {
    auto edit = TextStyleEdit();
    auto add = [] (auto& change, const auto& before, const auto& after) {
      if(!(before == after)) {
        change = after;
      }
    };
    if(before.m_font.m_family != after.m_font.m_family ||
        before.m_font.m_style != after.m_font.m_style ||
        before.m_font.m_postscript_name != after.m_font.m_postscript_name) {
      edit.m_family = after.m_font.m_family;
      edit.m_style = after.m_font.m_style;
      edit.m_postscript_name = after.m_font.m_postscript_name;
    }
    add(edit.m_size, before.m_font.m_size, after.m_font.m_size);
    add(edit.m_letter_spacing, before.m_letter_spacing,
      after.m_letter_spacing);
    add(edit.m_color, before.m_color, after.m_color);
    add(edit.m_is_underlined, before.m_is_underlined, after.m_is_underlined);
    add(edit.m_is_struck_through, before.m_is_struck_through,
      after.m_is_struck_through);
    add(edit.m_transform, before.m_transform, after.m_transform);
    add(edit.m_script, before.m_script, after.m_script);
    return edit;
  }

  bool is_shared(const Fill& before, const Fill& after) {
    auto from = std::get_if<ImageFill>(&before);
    auto to = std::get_if<ImageFill>(&after);
    return before != after &&
      (!from || !to || from->m_image == to->m_image);
  }

  void copy_changes(const Fill& before, const Fill& after, Fill& fill) {
    if(!is_shared(before, after)) {
      return;
    }
    auto from = std::get_if<ImageFill>(&before);
    auto to = std::get_if<ImageFill>(&after);
    if(!from || !to) {
      fill = after;
      return;
    }
    auto image = std::get_if<ImageFill>(&fill);
    if(image && image->m_image == to->m_image) {
      image->m_scale_behavior = to->m_scale_behavior;
      image->m_offset = to->m_offset;
      image->m_scale = to->m_scale;
      image->m_horizontal_scale = to->m_horizontal_scale;
      image->m_vertical_scale = to->m_vertical_scale;
      image->m_is_flipped_horizontally = to->m_is_flipped_horizontally;
      image->m_is_flipped_vertically = to->m_is_flipped_vertically;
    }
  }

  void copy_changes(const Style* before, const Style& after, Style& style) {
    if(before) {
      copy_changes(before->m_fill, after.m_fill, style.m_fill);
    } else if(!is_image(style.m_fill) && !is_image(after.m_fill)) {
      style.m_fill = after.m_fill;
    }
    if(!before || !before->m_stroke || !after.m_stroke || !style.m_stroke) {
      if(!before || !(before->m_stroke == after.m_stroke)) {
        style.m_stroke = after.m_stroke;
      }
    } else {
      auto& from = *before->m_stroke;
      auto& to = *after.m_stroke;
      auto& stroke = *style.m_stroke;
      auto copy = [&] (auto member) {
        if(!(from.*member == to.*member)) {
          stroke.*member = to.*member;
        }
      };
      copy(&Stroke::m_color);
      copy(&Stroke::m_width);
      copy(&Stroke::m_alignment);
      copy(&Stroke::m_cap);
      copy(&Stroke::m_join);
      copy(&Stroke::m_miter_limit);
      copy(&Stroke::m_dashes);
      copy(&Stroke::m_is_enabled);
      copy(&Stroke::m_dash_offset);
    }
    if(!before || !(before->m_effects == after.m_effects)) {
      style.m_effects = after.m_effects;
    }
  }

  bool is_restyled(const Text& before, const Text& after) {
    return !has_same_styles(before.m_runs, after.m_runs) &&
      (before.m_base_style != after.m_base_style ||
        get_styles(after.m_runs).size() <= 1);
  }

  void copy_changes(const Text& before, const Text& after, Text& text) {
    text.m_base_style = edit_style(text.m_base_style,
      get_changes(before.m_base_style, after.m_base_style));
    if(!(before.m_paragraph_style == after.m_paragraph_style)) {
      text.m_paragraph_style = after.m_paragraph_style;
    }
    if(!is_restyled(before, after)) {
      return;
    }
    if(before.m_runs.empty() || after.m_runs.empty() ||
        has_same_styles(before.m_runs, text.m_runs)) {
      text.m_runs = restyle(after, text.m_content->size());
      return;
    }
    auto changes = get_changes(
      before.m_runs.front().m_style, after.m_runs.front().m_style);
    for(auto& run : text.m_runs) {
      run.m_style = edit_style(run.m_style, changes);
    }
  }

  bool is_inserted(const Originals& originals, const NodeId& id) {
    auto record = originals.get_records().find(id);
    return record != originals.get_records().end() && !record->second;
  }

  ChangeMask drop_kept_properties(
      const Node& before, const Node& after, ChangeMask mask) {
    auto kept = static_cast<std::uint32_t>(ChangeMask::NONE);
    auto drop = [&] (auto member, ChangeMask property) {
      if(before.m_header.*member == after.m_header.*member) {
        kept |= static_cast<std::uint32_t>(property);
      }
    };
    drop(&NodeHeader::m_name, ChangeMask::NAME);
    drop(&NodeHeader::m_is_locked, ChangeMask::LOCK);
    drop(&NodeHeader::m_opacity, ChangeMask::OPACITY);
    drop(&NodeHeader::m_blend_mode, ChangeMask::BLEND_MODE);
    drop(&NodeHeader::m_is_isolated, ChangeMask::ISOLATION);
    drop(&NodeHeader::m_constraints, ChangeMask::CONSTRAINTS);
    drop(&NodeHeader::m_is_marked_for_export, ChangeMask::EXPORT);
    auto has_same_style = [&] {
      if(before.get_shape() && after.get_shape()) {
        return before.get_shape()->m_style == after.get_shape()->m_style;
      } else if(before.get_text() && after.get_text()) {
        return before.get_text()->m_style == after.get_text()->m_style;
      }
      return before.get_group() && after.get_group();
    }();
    if(has_same_style) {
      kept |= static_cast<std::uint32_t>(ChangeMask::STYLE);
    }
    return static_cast<ChangeMask>(static_cast<std::uint32_t>(mask) & ~kept);
  }

  const Style* find_style(const Node& node) {
    if(auto shape = node.get_shape()) {
      return &shape->m_style;
    } else if(auto text = node.get_text()) {
      return &text->m_style;
    }
    return nullptr;
  }

  ChangeMask drop_unshared_changes(
      const Node& before, const Node& after, ChangeMask mask) {
    auto dropped = static_cast<std::uint32_t>(ChangeMask::NONE);
    auto style = find_style(before);
    auto edited_style = find_style(after);
    if(style && edited_style) {
      auto copy = *style;
      copy_changes(style, *edited_style, copy);
      if(copy == *style) {
        dropped |= static_cast<std::uint32_t>(ChangeMask::STYLE);
      }
    }
    auto text = before.get_text();
    auto edited_text = after.get_text();
    if(text && edited_text) {
      auto copy = *text;
      copy_changes(*text, *edited_text, copy);
      if(copy == *text) {
        dropped |= static_cast<std::uint32_t>(ChangeMask::TEXT);
      }
    }
    return static_cast<ChangeMask>(
      static_cast<std::uint32_t>(mask) & ~dropped);
  }

  bool place_counterpart(Context& context, const NodeId& source,
      const NodeId& target) {
    auto& document = *context.m_document;
    auto transform = get_transform(document, source);
    if(get_transform(document, target) == transform) {
      return false;
    }
    if(auto reference = document.get(target).get_reference()) {
      auto payload = *reference;
      payload.m_transform = transform;
      context.m_transaction->replace_payload(target, std::move(payload));
    } else {
      auto header = document.get(target).m_header;
      header.m_transform = transform;
      context.m_transaction->replace_header(std::move(header));
    }
    context.m_is_changed = true;
    return true;
  }

  void copy_changes(
      const RepeatGrid& before, const RepeatGrid& after, RepeatGrid& grid) {
    auto copy = [&] (auto member) {
      if(!(before.*member == after.*member)) {
        grid.*member = after.*member;
      }
    };
    copy(&RepeatGrid::m_column_count);
    copy(&RepeatGrid::m_row_count);
    copy(&RepeatGrid::m_size);
    if(before.m_cell_size == after.m_cell_size) {
      copy(&RepeatGrid::m_column_spacing);
      copy(&RepeatGrid::m_row_spacing);
    }
  }

  const Node* find_counterpart_record(const Context& context,
      const Analysis& analysis, const Originals& originals,
      const NodeId& id) {
    auto entry = originals.get_records().find(id);
    if(entry == originals.get_records().end() ||
        analysis.m_masks.contains(id)) {
      return nullptr;
    }
    return find_original_source(context, originals, entry->second);
  }

  void restore_header(
      const NodeHeader& record, ChangeMask mask, NodeHeader& header) {
    auto restore = [&] (auto member, ChangeMask property) {
      if(is_set(mask, property)) {
        header.*member = record.*member;
      }
    };
    restore(&NodeHeader::m_is_locked, ChangeMask::LOCK);
    restore(&NodeHeader::m_opacity, ChangeMask::OPACITY);
    restore(&NodeHeader::m_blend_mode, ChangeMask::BLEND_MODE);
    restore(&NodeHeader::m_is_isolated, ChangeMask::ISOLATION);
    restore(&NodeHeader::m_constraints, ChangeMask::CONSTRAINTS);
    restore(&NodeHeader::m_is_marked_for_export, ChangeMask::EXPORT);
  }

  void restore_text(const Text& record, ChangeMask mask, Text& text) {
    if(is_set(mask, ChangeMask::STYLE)) {
      text.m_style = record.m_style;
    }
    if(is_set(mask, ChangeMask::TEXT) &&
        *record.m_content == *text.m_content) {
      text.m_base_style = record.m_base_style;
      text.m_paragraph_style = record.m_paragraph_style;
      text.m_runs = record.m_runs;
    }
  }

  void copy_changes(Context& context, const Analysis& analysis,
      const Originals& originals, const NodeId& source_id,
      const NodeId& target_id, ChangeMask mask, bool is_nested) {
    auto& document = *context.m_document;
    auto edited = mask;
    auto record = static_cast<const Node*>(nullptr);
    if(auto entry = originals.get_records().find(source_id);
        entry != originals.get_records().end()) {
      record = entry->second;
    }
    if(record && record->get_reference() &&
        !document.get(source_id).get_reference()) {
      record = find_original_source(context, originals, record);
      if(record) {
        mask = drop_kept_properties(*record, document.get(source_id), mask);
      }
    }
    auto original = edited == ChangeMask::TRANSFORM ? nullptr :
      find_counterpart_record(context, analysis, originals, target_id);
    if(static_cast<bool>(document.get(source_id).get_reference()) !=
        static_cast<bool>(document.get(target_id).get_reference())) {
      if(record && !is_nested && !is_inserted(originals, source_id)) {
        mask = drop_unshared_changes(*record, document.get(source_id), mask);
      }
      if(context.m_is_followed || (mask & CELL_CHANGES) == ChangeMask::NONE) {
        return;
      } else if((mask & CELL_CHANGES) == ChangeMask::TRANSFORM &&
          !document.get(source_id).m_header.m_transform_3d) {
        place_counterpart(context, source_id, target_id);
        return;
      }
      materialize_reference(document, *context.m_transaction, target_id);
      context.m_is_changed = true;
    }
    auto& source = document.get(source_id);
    auto& target = document.get(target_id);
    auto is_converted = source.get_shape() && target.get_text();
    if(source.get_kind() != target.get_kind() && !is_converted) {
      return;
    }
    if(edited == ChangeMask::TRANSFORM && !is_converted &&
        !source.get_reference() && (!is_set(mask, ChangeMask::TRANSFORM) ||
          source.m_header.m_transform == target.m_header.m_transform &&
            source.m_header.m_transform_3d ==
              target.m_header.m_transform_3d)) {
      return;
    }
    auto header = target.m_header;
    if(original) {
      restore_header(original->m_header, edited, header);
    }
    auto& from = source.m_header;
    auto is_copied = is_nested || is_inserted(originals, source_id);
    if(is_set(mask, ChangeMask::NAME) && (is_copied || !(source.get_text() &&
        (is_set(mask, ChangeMask::TEXT) || !from.m_has_custom_name)))) {
      header.m_name = from.m_name;
      header.m_has_custom_name = from.m_has_custom_name;
      header.m_has_external_name = from.m_has_external_name;
      header.m_is_naming_disabled = from.m_is_naming_disabled;
    }
    if(is_set(mask, ChangeMask::VISIBILITY)) {
      header.m_is_visible = from.m_is_visible;
    }
    if(is_set(mask, ChangeMask::LOCK)) {
      header.m_is_locked = from.m_is_locked;
    }
    if(is_set(mask, ChangeMask::TRANSFORM)) {
      header.m_transform = from.m_transform;
      header.m_transform_3d = from.m_transform_3d;
    }
    if(is_set(mask, ChangeMask::OPACITY)) {
      header.m_opacity = from.m_opacity;
    }
    if(is_set(mask, ChangeMask::BLEND_MODE)) {
      header.m_blend_mode = from.m_blend_mode;
    }
    if(is_set(mask, ChangeMask::ISOLATION)) {
      header.m_is_isolated = from.m_is_isolated;
    }
    if(is_set(mask, ChangeMask::CONSTRAINTS)) {
      header.m_constraints = from.m_constraints;
    }
    if(is_set(mask, ChangeMask::EXPORT)) {
      header.m_is_marked_for_export = from.m_is_marked_for_export;
    }
    if(!(header == target.m_header)) {
      context.m_transaction->replace_header(std::move(header));
      context.m_is_changed = true;
    }
    if(edited == ChangeMask::TRANSFORM && !is_converted &&
        !document.get(source_id).get_reference()) {
      return;
    }
    auto& current = document.get(target_id);
    auto& updated = document.get(source_id);
    auto payload = std::optional<Payload>();
    if(is_converted) {
      payload = updated.m_payload;
    } else if(auto shape = updated.get_shape()) {
      auto copy = *current.get_shape();
      if(is_set(mask, ChangeMask::GEOMETRY)) {
        copy.m_geometry = shape->m_geometry;
      }
      auto fill = copy.m_style.m_fill;
      if(is_set(edited, ChangeMask::STYLE) &&
          original && original->get_shape()) {
        copy.m_style = original->get_shape()->m_style;
      }
      if(is_set(mask, ChangeMask::STYLE)) {
        auto before = record ? record->get_shape() : nullptr;
        copy_changes(
          before ? &before->m_style : nullptr, shape->m_style, copy.m_style);
      }
      if(!copy.m_repeat_fills.empty()) {
        copy.m_style.m_fill = std::move(fill);
      }
      if(!(copy == *current.get_shape())) {
        payload = Payload(Box<Shape>(std::move(copy)));
      }
    } else if(auto text = updated.get_text()) {
      auto copy = *current.get_text();
      auto before = record ? record->get_text() : nullptr;
      if(original && original->get_text()) {
        restore_text(*original->get_text(), edited, copy);
      }
      if(is_set(mask, ChangeMask::GEOMETRY)) {
        copy.m_frame = text->m_frame;
      }
      if(is_set(mask, ChangeMask::STYLE)) {
        copy_changes(
          before ? &before->m_style : nullptr, text->m_style, copy.m_style);
      }
      if(is_set(mask, ChangeMask::TEXT) && is_copied) {
        copy.m_content = text->m_content;
        copy.m_base_style = text->m_base_style;
        copy.m_paragraph_style = text->m_paragraph_style;
        copy.m_runs = text->m_runs;
        copy.m_layout = text->m_layout;
      } else if(is_set(mask, ChangeMask::TEXT) && before) {
        copy_changes(*before, *text, copy);
      } else if(is_set(mask, ChangeMask::TEXT)) {
        copy.m_base_style = text->m_base_style;
        copy.m_paragraph_style = text->m_paragraph_style;
        if(!has_same_styles(text->m_runs, copy.m_runs)) {
          copy.m_runs = restyle(*text, copy.m_content->size());
        }
      }
      if(*copy.m_content != *current.get_text()->m_content &&
          !current.m_header.m_has_custom_name &&
          !current.m_header.m_is_naming_disabled) {
        auto renamed = current.m_header;
        renamed.m_name = make_text_name(*copy.m_content);
        if(renamed.m_name != current.m_header.m_name) {
          context.m_transaction->replace_header(std::move(renamed));
          context.m_is_changed = true;
        }
      }
      if(!(copy == *current.get_text())) {
        payload = Payload(Box<Text>(std::move(copy)));
      }
    } else if(auto group = updated.get_group();
        group && is_set(mask, ChangeMask::ROLES)) {
      auto copy = *current.get_group();
      copy.m_mask = group->m_mask;
      copy.m_scroll_group = group->m_scroll_group;
      auto is_component =
        group->m_component_instance && copy.m_component_instance;
      if(!is_component) {
        copy.m_padding = group->m_padding;
        copy.m_stack = group->m_stack;
      }
      if(!is_component && copy.m_stack) {
        auto spacing = std::map<NodeId, double>();
        auto& from_children = updated.m_children;
        auto& to_children = current.m_children;
        for(auto& entry : group->m_stack->m_spacing) {
          auto position =
            std::find(from_children.begin(), from_children.end(), entry.first);
          auto index =
            static_cast<std::size_t>(position - from_children.begin());
          if(index < to_children.size()) {
            spacing.emplace(to_children[index], entry.second);
          }
        }
        copy.m_stack->m_spacing = std::move(spacing);
      }
      auto before = record ? record->get_group() : nullptr;
      if(before && before->m_repeat_grid && group->m_repeat_grid &&
          copy.m_repeat_grid) {
        auto start = original ? original->get_group() : nullptr;
        if(start && start->m_repeat_grid) {
          copy.m_repeat_grid = start->m_repeat_grid;
        }
        copy_changes(*before->m_repeat_grid, *group->m_repeat_grid,
          *copy.m_repeat_grid);
      }
      if(!(copy == *current.get_group())) {
        payload = Payload(std::move(copy));
      }
    } else if(auto reference = updated.get_reference();
        reference && is_set(mask, ChangeMask::TRANSFORM)) {
      auto copy = *current.get_reference();
      copy.m_transform = reference->m_transform;
      if(!(copy == *current.get_reference())) {
        payload = Payload(std::move(copy));
      }
    }
    if(payload) {
      context.m_transaction->replace_payload(target_id, std::move(*payload));
      context.m_is_changed = true;
    }
  }

  bool is_within(
      const Document& document, const NodeId& id, const NodeId& ancestor) {
    auto current = id;
    for(auto depth = 0; !current.is_nil() && depth != MAXIMUM_DEPTH;
        ++depth) {
      if(current == ancestor) {
        return true;
      }
      auto node = document.find(current);
      current = node ? node->m_parent : NodeId();
    }
    return false;
  }

  bool is_nested(
      const Document& document, const NodeId& id, const NodeId& cell) {
    auto node = document.find(id);
    auto current = node ? node->m_parent : NodeId();
    for(auto depth = 0; !current.is_nil() && current != cell &&
        depth != MAXIMUM_DEPTH; ++depth) {
      auto parent = document.find(current);
      if(!parent) {
        return false;
      }
      if(auto group = parent->get_group(); group && group->m_repeat_grid) {
        return true;
      }
      current = parent->m_parent;
    }
    return false;
  }

  bool is_instance(const Node& node) {
    auto group = node.get_group();
    return group && group->m_component_instance;
  }

  bool is_in_instance(
      const Document& document, const NodeId& id, const NodeId& cell) {
    auto node = document.find(id);
    for(auto depth = 0; node && node->m_parent != cell &&
        depth != MAXIMUM_DEPTH; ++depth) {
      node = document.find(node->m_parent);
      if(node && is_instance(*node)) {
        return true;
      }
    }
    return false;
  }

  const std::vector<NodeId>& find_pass_children(
      Context& context, const Node& node) {
    auto record = find_pass_record(context, node.get_id());
    return record ? record->m_children : node.m_children;
  }

  const std::vector<NodeId>& find_unsorted_children(const Analysis& analysis,
      const Originals& originals, const Node& node) {
    auto mask = analysis.m_masks.find(node.get_id());
    auto record = originals.get_records().find(node.get_id());
    if(mask == analysis.m_masks.end() ||
        !is_set(mask->second, ChangeMask::CHILDREN) ||
        record == originals.get_records().end() || !record->second ||
        !std::ranges::is_permutation(
          record->second->m_children, node.m_children)) {
      return node.m_children;
    }
    return record->second->m_children;
  }

  void match_cells(Context& context, const Analysis& analysis,
      const Originals& originals, const NodeId& source, const NodeId& target,
      int depth, CellSync& sync) {
    auto& document = *context.m_document;
    auto node = document.find(source);
    auto is_restructured = false;
    if(auto mask = analysis.m_masks.find(source); !node ||
        mask != analysis.m_masks.end() &&
          is_set(mask->second, ChangeMask::CHILDREN)) {
      if(auto record = originals.get_records().find(source);
          record != originals.get_records().end()) {
        node = record->second;
        is_restructured = true;
      }
    }
    auto target_node = document.find(target);
    if(!node || !target_node || depth > MAXIMUM_DEPTH ||
        is_instance(*node)) {
      return;
    }
    auto& children = is_restructured ? node->m_children :
      find_pass_children(context, *node);
    auto& counterparts =
      find_unsorted_children(analysis, originals, *target_node);
    if(children.size() != counterparts.size()) {
      return;
    }
    for(auto i = std::size_t(0); i != children.size(); ++i) {
      auto& child = children[i];
      auto& counterpart = counterparts[i];
      sync.m_counterparts.emplace(child, counterpart);
      if(analysis.m_containing.contains(child) || !document.find(child)) {
        match_cells(context, analysis, originals, child, counterpart,
          depth + 1, sync);
      }
    }
  }

  NodeId find_counterpart(
      const Context& context, const CellSync& sync, const NodeId& id) {
    auto counterpart = sync.m_counterparts.find(id);
    if(counterpart == sync.m_counterparts.end() ||
        !context.m_document->find(counterpart->second)) {
      return NodeId();
    }
    return counterpart->second;
  }

  void drop(Context& context, const CellSync& sync, const NodeId& id) {
    auto& document = *context.m_document;
    auto kept = std::set<NodeId>();
    for(auto& entry : sync.m_counterparts) {
      if(entry.second != id && is_within(document, entry.second, id) &&
          is_within(document, entry.first, sync.m_source) &&
          !is_in_instance(document, entry.first, sync.m_source)) {
        kept.insert(entry.second);
      }
    }
    auto roots = std::vector<NodeId>();
    for(auto& node : kept) {
      if(!kept.contains(document.get(node).m_parent)) {
        roots.push_back(node);
      }
    }
    for(auto& node : roots) {
      context.m_transaction->move(node, sync.m_target,
        document.get(sync.m_target).m_children.size());
    }
    context.m_transaction->remove(id);
    context.m_is_changed = true;
  }

  void synchronize_node(Context& context, const Analysis& analysis,
    const Originals& originals, CellSync& sync, const NodeId& source,
    const NodeId& target, int depth);

  void adopt_own_fill(
      Context& context, const ImageFill& fill, const NodeId& copy) {
    auto& document = *context.m_document;
    auto& transaction = *context.m_transaction;
    set_property_overridden(document, transaction, copy, "fill", true);
    auto shape = *document.get(copy).get_shape();
    shape.m_style.m_fill = fill;
    transaction.replace_payload(copy, Box<Shape>(std::move(shape)));
    context.m_is_changed = true;
  }

  void adopt_own_text(Context& context, const Text& own,
      const std::string& name, const NodeId& copy) {
    auto& document = *context.m_document;
    auto& transaction = *context.m_transaction;
    set_property_overridden(document, transaction, copy, "text", true);
    auto text = *document.get(copy).get_text();
    if(text.m_runs != own.m_runs) {
      set_property_overridden(
        document, transaction, copy, "rangedStyles", true);
    }
    text.m_content = own.m_content;
    text.m_runs = own.m_runs;
    text.m_layout = own.m_layout;
    transaction.replace_payload(copy, Box<Text>(std::move(text)));
    auto header = document.get(copy).m_header;
    if(!header.m_has_custom_name && header.m_name != name) {
      header.m_name = name;
      transaction.replace_header(std::move(header));
    }
    context.m_is_changed = true;
  }

  void adopt_own_content(Context& context, const Node& former,
      const NodeId& counterpart, const NodeId& copy) {
    auto own = *find_rendered_node(*context.m_document, counterpart);
    auto& shown = *find_rendered_node(*context.m_document, copy);
    if(auto text = own.get_text()) {
      if(*text->m_content != *former.get_text()->m_content &&
          *text->m_content != *shown.get_text()->m_content) {
        adopt_own_text(context, *text, own.m_header.m_name, copy);
      }
    } else if(auto shape = own.get_shape()) {
      auto& fill = shape->m_style.m_fill;
      if(is_image(fill) && fill != former.get_shape()->m_style.m_fill &&
          is_image(shown.get_shape()->m_style.m_fill) &&
          fill != shown.get_shape()->m_style.m_fill) {
        adopt_own_fill(context, std::get<ImageFill>(fill), copy);
      }
    }
  }

  void collect_leaves(const Document& document, const NodeId& id,
      std::vector<NodeId>& leaves) {
    auto& children = document.get(id).m_children;
    if(children.empty()) {
      leaves.push_back(id);
    }
    for(auto& child : children) {
      collect_leaves(document, child, leaves);
    }
  }

  void collect_former_leaves(const Context& context,
      const Originals& originals, const NodeId& id,
      std::vector<const Node*>& leaves) {
    auto record = find_original(context, originals, id);
    if(!record || record->m_children.empty()) {
      leaves.push_back(find_original_source(context, originals, record));
      return;
    }
    for(auto& child : record->m_children) {
      collect_former_leaves(context, originals, child, leaves);
    }
  }

  void adopt_own_contents(Context& context, const Originals& originals,
      const std::vector<std::pair<NodeId, NodeId>>& lost,
      const std::vector<std::pair<NodeId, NodeId>>& clones) {
    auto& document = *context.m_document;
    auto copies = std::vector<NodeId>();
    for(auto& clone : clones) {
      if(is_instance(document.get(clone.first))) {
        collect_leaves(document, clone.second, copies);
      }
    }
    if(lost.empty() || copies.empty()) {
      return;
    }
    auto former = std::vector<const Node*>();
    auto counterparts = std::vector<NodeId>();
    for(auto& [source, counterpart] : lost) {
      collect_former_leaves(context, originals, source, former);
      collect_leaves(document, counterpart, counterparts);
    }
    if(former.size() != copies.size() ||
        counterparts.size() != copies.size()) {
      return;
    }
    for(auto i = std::size_t(0); i != copies.size(); ++i) {
      auto own = find_rendered_node(document, counterparts[i]);
      auto shown = find_rendered_node(document, copies[i]);
      if(!former[i] || !own || !shown ||
          own->get_kind() != former[i]->get_kind() ||
          own->get_kind() != shown->get_kind()) {
        return;
      }
    }
    for(auto i = std::size_t(0); i != copies.size(); ++i) {
      adopt_own_content(context, *former[i], counterparts[i], copies[i]);
    }
  }

  void adopt_counterparts(Context& context, const Analysis& analysis,
      const Originals& originals, CellSync& sync, const NodeId& source,
      const NodeId& copy, int depth) {
    auto& document = *context.m_document;
    auto children = document.get(source).m_children;
    auto copies = document.get(copy).m_children;
    if(is_instance(document.get(source)) || depth > MAXIMUM_DEPTH ||
        children.size() != copies.size()) {
      return;
    }
    for(auto i = std::size_t(0); i != children.size(); ++i) {
      auto counterpart = find_counterpart(context, sync, children[i]);
      if(counterpart.is_nil()) {
        adopt_counterparts(context, analysis, originals, sync, children[i],
          copies[i], depth + 1);
        continue;
      }
      context.m_transaction->move(counterpart, copy, i);
      if(auto group = document.get(copy).get_group();
          group && group->m_stack) {
        auto& spacing = group->m_stack->m_spacing;
        if(auto entry = spacing.find(copies[i]); entry != spacing.end()) {
          auto payload = *group;
          payload.m_stack->m_spacing.erase(copies[i]);
          payload.m_stack->m_spacing.insert_or_assign(
            counterpart, entry->second);
          context.m_transaction->replace_payload(copy, std::move(payload));
        }
      }
      context.m_transaction->remove(copies[i]);
      synchronize_node(context, analysis, originals, sync, children[i],
        counterpart, depth + 1);
    }
  }

  bool is_in_component(const Document& document, const NodeId& id) {
    if(!find_instance(document, id).is_nil()) {
      return true;
    }
    auto root = document.find(id);
    for(auto depth = 0; root && !root->m_parent.is_nil() &&
        depth != MAXIMUM_DEPTH; ++depth) {
      root = document.find(root->m_parent);
    }
    return !root || !document.is_on_canvas(root->get_id());
  }

  void drop_inserted(Context& context, const Analysis& analysis,
      const Originals& originals, const NodeId& target,
      const std::vector<NodeId>& children,
      std::vector<NodeId>& previous, std::vector<NodeId>& counterparts) {
    auto is_new = [&] (const auto& id) {
      return is_inserted(originals, id);
    };
    auto kept = counterparts;
    std::erase_if(kept, is_new);
    if(kept.size() != previous.size()) {
      return;
    }
    auto inserted = children;
    std::erase_if(inserted, [&] (const auto& id) {
      return !is_new(id);
    });
    auto copies = counterparts;
    std::erase_if(copies, [&] (const auto& id) {
      return !is_new(id);
    });
    auto is_earlier = [&] (const auto& id) {
      return !analysis.m_arrived.contains(id);
    };
    if(inserted.size() != copies.size() && (
        std::ranges::is_partitioned(children, is_earlier) ||
        !is_in_component(*context.m_document, target))) {
      std::erase_if(inserted, std::not_fn(is_earlier));
    }
    if(inserted.size() == copies.size()) {
      previous.insert(previous.end(), inserted.begin(), inserted.end());
      kept.insert(kept.end(), copies.begin(), copies.end());
    } else {
      for(auto& copy : copies) {
        context.m_transaction->remove(copy);
        context.m_is_changed = true;
      }
    }
    counterparts = std::move(kept);
  }

  void copy_margins(Context& context, const NodeId& source,
      const NodeId& target, const std::vector<NodeId>& children,
      const std::vector<NodeId>& counterparts,
      const std::unordered_map<NodeId, std::size_t>& indexes) {
    auto& document = *context.m_document;
    auto source_group = document.get(source).get_group();
    auto target_group = document.get(target).get_group();
    if(!source_group || !source_group->m_stack || !target_group ||
        !target_group->m_stack) {
      return;
    }
    auto find_margin = [] (const Stack& stack, const NodeId& id) {
      auto entry = stack.m_spacing.find(id);
      return entry != stack.m_spacing.end() ? std::optional(entry->second) :
        std::nullopt;
    };
    auto record = find_pass_record(context, source);
    auto record_group = record ? record->get_group() : nullptr;
    auto before = record_group && record_group->m_stack ?
      &*record_group->m_stack : nullptr;
    auto payload = *target_group;
    auto& spacing = payload.m_stack->m_spacing;
    auto overridden = std::vector<NodeId>();
    for(auto i = std::size_t(0); i != children.size(); ++i) {
      auto margin = find_margin(*source_group->m_stack, children[i]);
      if(!indexes.contains(children[i])) {
        if(margin) {
          spacing[counterparts[i]] = *margin;
        }
      } else if(before && margin != find_margin(*before, children[i])) {
        if(margin) {
          spacing[counterparts[i]] = *margin;
        } else {
          spacing.erase(counterparts[i]);
        }
        if(is_property_overridden(document, children[i], MARGIN_PROPERTY)) {
          overridden.push_back(counterparts[i]);
        }
      }
    }
    if(payload != *target_group) {
      context.m_transaction->replace_payload(target, std::move(payload));
      context.m_is_changed = true;
    }
    for(auto& id : overridden) {
      if(set_property_overridden(
          document, *context.m_transaction, id, MARGIN_PROPERTY, true)) {
        context.m_is_changed = true;
      }
    }
  }

  bool is_in_own_cell(
      const Context& context, const Originals& originals, const NodeId& id) {
    auto& document = *context.m_document;
    auto cells = std::vector<NodeId>();
    for(auto node = document.find(id); node;
        node = document.find(node->m_parent)) {
      if(auto role = get_instance_role(*node)) {
        return std::ranges::any_of(cells, [&] (const auto& cell) {
          return !role->m_sync_map.contains(cell) &&
            !is_inserted(originals, cell);
        });
      }
      auto parent = document.find(node->m_parent);
      auto group = parent ? parent->get_group() : nullptr;
      if(group && group->m_repeat_grid) {
        cells.push_back(node->get_id());
      }
    }
    return false;
  }

  void synchronize_children(Context& context, const Analysis& analysis,
      const Originals& originals, CellSync& sync, const NodeId& source,
      const NodeId& target, int depth) {
    auto& document = *context.m_document;
    auto source_node = document.find(source);
    auto target_node = document.find(target);
    if(!source_node || !target_node || depth > MAXIMUM_DEPTH) {
      return;
    }
    if(is_instance(*source_node)) {
      return;
    }
    auto children = source_node->m_children;
    auto previous = find_pass_children(context, *source_node);
    auto mask = analysis.m_masks.find(source);
    auto is_restructured = mask != analysis.m_masks.end() &&
      is_set(mask->second, ChangeMask::CHILDREN);
    if(auto entry = analysis.m_entries.find(source);
        entry != analysis.m_entries.end() && !is_restructured &&
          !entry->second.m_cells.empty()) {
      return;
    }
    if(is_restructured) {
      auto record = originals.get_records().find(source);
      if(record != originals.get_records().end() && record->second) {
        previous = record->second->m_children;
      } else {
        previous = children;
      }
    }
    auto counterparts =
      find_unsorted_children(analysis, originals, *target_node);
    if(is_restructured && counterparts.size() != previous.size()) {
      drop_inserted(context, analysis, originals, target, children, previous,
        counterparts);
    }
    if(counterparts.size() != previous.size()) {
      return;
    }
    if(auto reference = document.get(target).get_reference();
        reference && !reference->m_has_children && previous.empty() &&
          !children.empty()) {
      if(context.m_is_followed) {
        return;
      }
      context.m_is_changed = true;
      if(!materialize_reference(
          document, *context.m_transaction, target).empty()) {
        return;
      }
    }
    auto indexes = std::unordered_map<NodeId, std::size_t>();
    for(auto i = std::size_t(0); i != previous.size(); ++i) {
      indexes.emplace(previous[i], i);
    }
    auto is_kept = std::vector<bool>(previous.size(), false);
    auto pairs = std::vector<std::pair<NodeId, NodeId>>();
    auto clones = std::vector<std::pair<NodeId, NodeId>>();
    auto order = std::vector<NodeId>();
    for(auto& child : children) {
      if(auto index = indexes.find(child); index != indexes.end()) {
        is_kept[index->second] = true;
        order.push_back(counterparts[index->second]);
        pairs.emplace_back(child, counterparts[index->second]);
      } else if(auto counterpart = find_counterpart(context, sync, child);
          !counterpart.is_nil()) {
        context.m_transaction->move(counterpart, target,
          document.get(target).m_children.size());
        context.m_is_changed = true;
        order.push_back(counterpart);
        pairs.emplace_back(child, counterpart);
      } else {
        auto copy = clone(context, child, target);
        if(!copy.is_nil()) {
          if(is_in_own_cell(context, originals, target)) {
            detach_layer(document, *context.m_transaction, child);
            detach_layer(document, *context.m_transaction, copy);
          }
          adopt_counterparts(
            context, analysis, originals, sync, child, copy, depth + 1);
          order.push_back(copy);
          clones.emplace_back(child, copy);
        }
      }
    }
    auto lost = std::vector<std::pair<NodeId, NodeId>>();
    for(auto i = std::size_t(0); i != previous.size(); ++i) {
      if(!is_kept[i] && document.find(counterparts[i])) {
        lost.emplace_back(previous[i], counterparts[i]);
      }
    }
    adopt_own_contents(context, originals, lost, clones);
    for(auto i = std::size_t(0); i != previous.size(); ++i) {
      if(is_kept[i] || !document.find(counterparts[i])) {
        continue;
      }
      if(is_within(document, previous[i], sync.m_source)) {
        sync.m_displaced.emplace_back(counterparts[i], target);
      } else {
        drop(context, sync, counterparts[i]);
      }
    }
    if(document.get(target).m_children != order) {
      reorder(context, target, order);
    }
    if(auto group = document.get(target).get_group();
        group && group->m_stack) {
      auto payload = *group;
      auto is_spaced = std::erase_if(payload.m_stack->m_spacing,
        [&] (const auto& entry) {
          return std::find(order.begin(), order.end(), entry.first) ==
            order.end();
        }) != 0;
      auto source_parent = document.find(source);
      auto source_group =
        source_parent ? source_parent->get_group() : nullptr;
      for(auto& entry : clones) {
        auto header = document.get(entry.second).m_header;
        auto margin = header.m_stack_margin;
        if(source_group && source_group->m_stack) {
          auto& spacing = source_group->m_stack->m_spacing;
          if(auto spaced = spacing.find(entry.first);
              spaced != spacing.end()) {
            margin = spaced->second;
          }
        }
        if(margin) {
          payload.m_stack->m_spacing.insert_or_assign(entry.second, *margin);
          is_spaced = true;
        }
        if(header.m_stack_margin) {
          header.m_stack_margin = std::nullopt;
          context.m_transaction->replace_header(std::move(header));
          context.m_is_changed = true;
        }
      }
      if(is_spaced) {
        context.m_transaction->replace_payload(target, std::move(payload));
        context.m_is_changed = true;
      }
    }
    if(order.size() == children.size()) {
      copy_margins(context, source, target, children, order, indexes);
    }
    for(auto& pair : pairs) {
      synchronize_node(context, analysis, originals, sync, pair.first,
        pair.second, depth + 1);
    }
  }

  void synchronize_node(Context& context, const Analysis& analysis,
      const Originals& originals, CellSync& sync, const NodeId& source,
      const NodeId& target, int depth) {
    if(!analysis.m_containing.contains(source)) {
      return;
    }
    synchronize_children(
      context, analysis, originals, sync, source, target, depth);
    if(auto mask = analysis.m_masks.find(source);
        mask != analysis.m_masks.end()) {
      copy_changes(context, analysis, originals, source, target,
        mask->second, sync.m_is_nested ||
          is_nested(*context.m_document, source, sync.m_source));
    }
  }

  bool is_padding_arranged(
      const Analysis& analysis, const Group& group, const NodeId& id) {
    if(group.m_stack || !group.m_padding) {
      return false;
    }
    auto entry = analysis.m_entries.find(id);
    return entry != analysis.m_entries.end() && entry->second.m_is_changed;
  }

  std::vector<CellLayout> find_layouts(const Context& context,
      const Analysis& analysis, const Originals& originals,
      const CellSync& sync) {
    auto& document = *context.m_document;
    auto layouts = std::vector<CellLayout>();
    auto add = [&] (const NodeId& source, const NodeId& id) {
      auto entry = analysis.m_entries.find(source);
      if(entry == analysis.m_entries.end() || !entry->second.m_is_changed ||
          !document.find(id) || is_instance(document.get(source)) ||
          !is_within(document, source, sync.m_source)) {
        return;
      }
      auto layout = CellLayout(
        entry->second.m_depth, source, id, std::nullopt, std::nullopt);
      auto group = document.get(source).get_group();
      auto mirror = document.get(id).get_group();
      if(group->m_repeat_grid && mirror && mirror->m_repeat_grid) {
        layout.m_cell = get_original_cell(context, originals, id);
      }
      auto mask = analysis.m_masks.find(source);
      layout.m_is_edited = is_new_layout(context, originals, source, *group) ||
        is_padding_arranged(analysis, *group, id) ||
        mask != analysis.m_masks.end() &&
          is_set(mask->second, ChangeMask::ROLES);
      if(!layout.m_is_edited) {
        layout.m_baseline = make_baseline(context, originals, id);
      }
      layouts.push_back(std::move(layout));
    };
    add(sync.m_source, sync.m_target);
    for(auto& entry : sync.m_counterparts) {
      add(entry.first, entry.second);
    }
    std::sort(layouts.begin(), layouts.end(),
      [] (const auto& left, const auto& right) {
        if(left.m_depth != right.m_depth) {
          return left.m_depth > right.m_depth;
        }
        return left.m_id < right.m_id;
      });
    return layouts;
  }

  Group make_background(const Context& context, const Originals& originals,
      const NodeId& source, const Group& target) {
    auto record = find_original(context, originals, source);
    if(!originals.get_records().contains(source)) {
      if(auto pass_record = find_pass_record(context, source)) {
        record = pass_record;
      }
    }
    auto before = record ? record->get_group() : nullptr;
    auto after = context.m_document->get(source).get_group();
    auto payload = target;
    if(!before || !after) {
      return payload;
    }
    auto copy = [&] (auto member) {
      auto& from = before->*member;
      auto& to = after->*member;
      auto& layout = payload.*member;
      if(from && to && layout &&
          (from->m_has_background != to->m_has_background ||
            !(from->m_padding == to->m_padding))) {
        layout->m_has_background = to->m_has_background;
        layout->m_padding = to->m_padding;
      }
    };
    copy(&Group::m_stack);
    copy(&Group::m_padding);
    return payload;
  }

  bool copy_background(Context& context, const Originals& originals,
      const NodeId& source, const NodeId& target) {
    auto& group = *context.m_document->get(target).get_group();
    auto payload = make_background(context, originals, source, group);
    if(payload == group) {
      return false;
    }
    context.m_transaction->replace_payload(target, std::move(payload));
    context.m_is_changed = true;
    return true;
  }

  bool is_layout_kept(const Context& context, const Originals& originals,
      const CellLayout& layout) {
    if(context.m_is_changed || layout.m_is_edited) {
      return false;
    }
    auto rendered =
      find_rendered_node(*context.m_document, layout.m_counterpart);
    auto group = rendered ? rendered->get_group() : nullptr;
    return group && !group->m_repeat_grid && make_background(
      context, originals, layout.m_id, *group) == *group;
  }

  bool add_edits(Context& context, const Analysis& analysis,
      const NodeId& id, std::size_t parent, std::size_t index, int depth,
      CellEdit& edit) {
    auto node = context.m_document->find(id);
    if(!node || depth > MAXIMUM_DEPTH) {
      return false;
    }
    auto mask = ChangeMask::NONE;
    if(auto entry = analysis.m_masks.find(id);
        entry != analysis.m_masks.end()) {
      mask = entry->second;
    }
    auto position = edit.m_layers.size();
    edit.m_layers.push_back(EditedLayer(
      id, parent, index, node->m_children.size(), mask, false));
    if(!is_instance(*node)) {
      if(is_set(mask, ChangeMask::CHILDREN) || has_layout(*node) ||
          find_pass_children(context, *node) != node->m_children) {
        return false;
      }
      for(auto i = std::size_t(0); i != node->m_children.size(); ++i) {
        if(analysis.m_containing.contains(node->m_children[i])) {
          edit.m_layers[position].m_has_edits = true;
          if(!add_edits(context, analysis, node->m_children[i], position, i,
              depth + 1, edit)) {
            return false;
          }
        }
      }
    }
    if(position != 0 && mask != ChangeMask::NONE) {
      edit.m_order.push_back(position);
    }
    return true;
  }

  std::optional<CellEdit> find_direct_edit(Context& context,
      const Analysis& analysis, const Originals& originals,
      const NodeId& source) {
    auto group = context.m_document->get(source).get_group();
    if(group && is_new_layout(context, originals, source, *group)) {
      return std::nullopt;
    }
    auto edit = CellEdit();
    if(!add_edits(context, analysis, source, 0, 0, 0, edit)) {
      return std::nullopt;
    }
    return edit;
  }

  bool copy_edit(Context& context, const Analysis& analysis,
      const Originals& originals, const CellEdit& edit,
      const NodeId& target, bool is_nested) {
    auto& layers = edit.m_layers;
    auto counterparts = std::vector<const Node*>();
    counterparts.reserve(layers.size());
    for(auto& layer : layers) {
      auto node = context.m_document->find(counterparts.empty() ? target :
        counterparts[layer.m_parent]->m_children[layer.m_index]);
      if(!node) {
        return false;
      }
      if(layer.m_has_edits) {
        auto mask = analysis.m_masks.find(node->get_id());
        if(node->m_children.size() != layer.m_child_count ||
            mask != analysis.m_masks.end() &&
              is_set(mask->second, ChangeMask::CHILDREN)) {
          return false;
        }
      }
      counterparts.push_back(node);
    }
    auto ids = std::vector<NodeId>();
    ids.reserve(edit.m_order.size());
    for(auto& position : edit.m_order) {
      ids.push_back(counterparts[position]->get_id());
    }
    for(auto i = std::size_t(0); i != ids.size(); ++i) {
      auto& layer = layers[edit.m_order[i]];
      copy_changes(context, analysis, originals, layer.m_id, ids[i],
        layer.m_mask, is_nested);
    }
    return true;
  }

  void copy_background_layers(Context& context, const Analysis& analysis,
      const Originals& originals, const CellSync& sync, const NodeId& id,
      const NodeId& counterpart) {
    auto& document = *context.m_document;
    auto& node = document.get(id);
    if(!has_background(*node.get_group()) || node.m_children.empty()) {
      return;
    }
    auto background = node.m_children.front();
    if(!document.get(background).get_group() ||
        !analysis.m_containing.contains(background)) {
      return;
    }
    auto& counterparts = document.get(counterpart).m_children;
    if(counterparts.empty()) {
      return;
    }
    auto pending = std::vector{std::pair(background, counterparts.front())};
    while(!pending.empty()) {
      auto [source, target] = pending.back();
      pending.pop_back();
      if(find_counterpart(context, sync, source).is_nil()) {
        continue;
      }
      copy_changes(context, analysis, originals, source, target,
        ChangeMask::TRANSFORM | ChangeMask::GEOMETRY, sync.m_is_nested);
      auto& layer = document.get(source);
      auto& children = document.get(target).m_children;
      if(layer.m_children.size() != children.size()) {
        continue;
      }
      for(auto i = std::size_t(0); i != children.size(); ++i) {
        pending.emplace_back(layer.m_children[i], children[i]);
      }
    }
  }

  void propagate(Context& context, const Analysis& analysis,
      const Originals& originals, const NodeId& source,
      const NodeId& target, bool is_nested,
      std::vector<std::pair<NodeId, OriginalCell>>& unfitted) {
    auto& document = *context.m_document;
    auto sync = CellSync(source, target, {}, {}, is_nested);
    match_cells(context, analysis, originals, source, target, 0, sync);
    auto layouts = find_layouts(context, analysis, originals, sync);
    auto is_changed = std::exchange(context.m_is_changed, false);
    synchronize_children(
      context, analysis, originals, sync, source, target, 0);
    if(auto group = document.get(source).get_group();
        group && is_new_layout(context, originals, source, *group)) {
      copy_changes(context, analysis, originals, source, target,
        ChangeMask::ROLES, is_nested);
    }
    for(auto& displaced : sync.m_displaced) {
      auto node = document.find(displaced.first);
      if(node && node->m_parent == displaced.second) {
        drop(context, sync, displaced.first);
      }
    }
    for(auto& layout : layouts) {
      auto node = document.find(layout.m_counterpart);
      if(node && node->get_reference() && !context.m_is_followed) {
        if(is_layout_kept(context, originals, layout)) {
          continue;
        }
        materialize_reference(
          document, *context.m_transaction, layout.m_counterpart);
        context.m_is_changed = true;
        node = document.find(layout.m_counterpart);
      }
      auto group = node ? node->get_group() : nullptr;
      if(!group) {
        continue;
      }
      copy_background_layers(context, analysis, originals, sync,
        layout.m_id, layout.m_counterpart);
      group = document.get(layout.m_counterpart).get_group();
      if(copy_background(
          context, originals, layout.m_id, layout.m_counterpart)) {
        group = document.get(layout.m_counterpart).get_group();
        if(group->m_padding) {
          layout.m_baseline = std::nullopt;
        }
      }
      if(group->m_repeat_grid) {
        auto next = layouts.begin() + (&layout - layouts.data()) + 1;
        auto has_reference = std::any_of(next, layouts.end(),
          [&] (const auto& layout) {
            auto node = document.find(layout.m_counterpart);
            return node && node->get_reference();
          });
        arrange_grid(context, originals, layout.m_counterpart, true,
          layout.m_cell, has_reference ? nullptr : &unfitted);
      } else if(group->m_stack) {
        auto& entry = analysis.m_entries.at(layout.m_id);
        auto plan = StackPlan();
        plan.m_baseline = std::move(layout.m_baseline);
        plan.m_is_restructured =
          is_restructured(context, originals, layout.m_id);
        for(auto& item : entry.m_translated) {
          auto counterpart = find_counterpart(context, sync, item);
          if(!entry.m_reshaped.contains(item) && !counterpart.is_nil()) {
            plan.m_moved.insert(counterpart);
          }
        }
        arrange_stack(context, layout.m_counterpart, plan);
      } else if(group->m_padding) {
        arrange_padding(context, layout.m_counterpart,
          layout.m_baseline ? &*layout.m_baseline : nullptr);
      }
    }
    context.m_is_changed |= is_changed;
  }

  bool is_repeat_grid_shown(const Document& document, const NodeId& id) {
    auto node = find_rendered_node(document, id);
    auto group = node ? node->get_group() : nullptr;
    return group && group->m_repeat_grid;
  }

  NodeId find_mirrored_layer(
      const Context& context, const CellSync& sync, const NodeId& id) {
    if(id == sync.m_source) {
      return sync.m_target;
    }
    auto& document = *context.m_document;
    if(auto counterpart = find_counterpart(context, sync, id);
        !counterpart.is_nil()) {
      return counterpart;
    }
    auto parent = document.find(document.get(id).m_parent);
    if(!parent) {
      return NodeId();
    }
    auto mirror = document.find(
      find_mirrored_layer(context, sync, parent->get_id()));
    if(!mirror || mirror->m_children.size() != parent->m_children.size()) {
      return NodeId();
    }
    auto index = std::ranges::find(parent->m_children, id) -
      parent->m_children.begin();
    return mirror->m_children[index];
  }

  std::vector<NodeId> find_mirrored_grids(Context& context,
      const Analysis& analysis, const Originals& originals,
      const NodeId& id) {
    auto& document = *context.m_document;
    auto grids = std::vector{id};
    auto cell = id;
    for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
      auto parent_id = document.get(cell).m_parent;
      auto parent = document.find(parent_id);
      if(!parent || is_instance(*parent)) {
        break;
      }
      auto group = parent->get_group();
      if(group && group->m_repeat_grid) {
        auto count = grids.size();
        for(auto& sibling : std::vector<NodeId>(parent->m_children)) {
          if(sibling == cell) {
            continue;
          }
          auto sync = CellSync(cell, sibling, {}, {});
          match_cells(context, analysis, originals, cell, sibling, 0, sync);
          for(auto i = std::size_t(0); i != count; ++i) {
            auto mirror = find_mirrored_layer(context, sync, grids[i]);
            if(mirror.is_nil() || !is_repeat_grid_shown(document, mirror)) {
              continue;
            }
            if(document.get(mirror).get_reference()) {
              if(context.m_is_followed) {
                continue;
              }
              materialize_reference(
                document, *context.m_transaction, mirror);
              context.m_is_changed = true;
            }
            grids.push_back(mirror);
          }
        }
      }
      cell = parent_id;
    }
    return grids;
  }

  bool is_followed(const Context& context, const NodeId& id) {
    if(!context.m_components || context.m_components->empty()) {
      return false;
    }
    auto node = context.m_document->find(id);
    for(auto depth = 0; node && depth != MAXIMUM_DEPTH; ++depth) {
      auto role = get_instance_role(*node);
      if(role && !role->m_is_main &&
          context.m_components->contains(role->m_component)) {
        return true;
      }
      node = context.m_document->find(node->m_parent);
    }
    return false;
  }

  bool is_mirrored(const Context& context, const NodeId& id) {
    auto is_following = false;
    auto node = context.m_document->find(id);
    for(auto depth = 0; node && depth != MAXIMUM_DEPTH; ++depth) {
      if(auto role = get_instance_role(*node)) {
        auto& overrides = role->m_overrides;
        is_following = is_following ||
          context.m_components->contains(role->m_component);
        if(!overrides.m_added.empty() || !overrides.m_removed.empty() ||
            !overrides.m_reordered.empty() ||
            overrides.m_properties.contains(id)) {
          return false;
        }
      }
      node = context.m_document->find(node->m_parent);
    }
    return is_following;
  }

  bool has_filled_group(const Document& document, const Analysis& analysis) {
    auto& inserted = analysis.m_inserted;
    auto parents = IdSet();
    auto is_filled = false;
    inserted.for_each([&] (const auto& id) {
      auto node = document.find(id);
      auto parent = node ? document.find(node->m_parent) : nullptr;
      if(is_filled || !parent || inserted.contains(parent->get_id()) ||
          !parents.insert(parent->get_id())) {
        return;
      }
      is_filled = std::ranges::all_of(parent->m_children,
        [&] (const auto& child) {
          return inserted.contains(child);
        });
    });
    return is_filled;
  }

  bool is_inserting_into_cells(const Document& document,
      const ChangeSet& changes, const Analysis& analysis) {
    if(changes.m_inserted.empty() || !changes.m_moved.empty() ||
        !changes.m_removed.empty() || has_filled_group(document, analysis)) {
      return false;
    }
    return std::ranges::all_of(analysis.m_entries, [&] (const auto& entry) {
      auto node = document.find(entry.first);
      auto group = node ? node->get_group() : nullptr;
      if(!group || !group->m_repeat_grid || entry.second.m_cells.size() != 1) {
        return false;
      }
      for(auto depth = 0; node && depth != MAXIMUM_DEPTH; ++depth) {
        node = document.find(node->m_parent);
        auto parent = node ? node->get_group() : nullptr;
        if(parent && parent->m_repeat_grid) {
          return false;
        }
      }
      return true;
    });
  }

  void synchronize_grids(Context& context, const Analysis& analysis,
      const Originals& originals, const NodeId& id, NodeId source) {
    auto& document = *context.m_document;
    context.m_is_followed = is_followed(context, id);
    auto& siblings = document.get(id).m_children;
    auto index = static_cast<std::size_t>(
      std::find(siblings.begin(), siblings.end(), source) - siblings.begin());
    auto is_grid = is_repeat_grid_shown(document, source);
    auto edit = find_direct_edit(context, analysis, originals, source);
    auto unfitted = std::vector<std::pair<NodeId, OriginalCell>>();
    for(auto& grid :
        find_mirrored_grids(context, analysis, originals, id)) {
      auto is_arranged = grid != id && analysis.m_entries.at(id).m_is_changed;
      auto original = is_arranged ?
        get_original_cell(context, originals, grid) : std::nullopt;
      auto cells = document.get(grid).m_children;
      for(auto i = std::size_t(0); i != cells.size(); ++i) {
        if(cells[i] != source &&
            !context.m_restructured->contains(cells[i]) &&
            is_repeat_grid_shown(document, cells[i]) == is_grid) {
          auto is_nested = grid != id && i == index;
          if(!edit || !copy_edit(context, analysis, originals, *edit,
              cells[i], is_nested)) {
            propagate(context, analysis, originals, source, cells[i],
              is_nested, unfitted);
          }
        }
      }
      if(is_arranged) {
        arrange_grid(context, originals, grid, true, original, &unfitted);
      }
    }
    fit_grids(context, originals, unfitted);
  }

  bool is_compound(const Node& node) {
    auto shape = node.get_shape();
    return shape && std::holds_alternative<CompoundShape>(shape->m_geometry);
  }

  bool has_same_spacing(
      const Document& document, const Node& source, const Node& copy) {
    if(source.m_children.size() != copy.m_children.size()) {
      return true;
    }
    auto find = [&] (const Node& node, const NodeId& item) {
      auto& spacing = node.get_group()->m_stack->m_spacing;
      if(auto entry = spacing.find(item); entry != spacing.end()) {
        return std::optional(entry->second);
      }
      return document.find(item) ? get_item_margin(document, item) :
        std::nullopt;
    };
    for(auto i = std::size_t(0); i != copy.m_children.size(); ++i) {
      auto margin = find(copy, copy.m_children[i]);
      if(margin && margin != find(source, source.m_children[i])) {
        return false;
      }
    }
    return true;
  }

  bool is_same_layout(
      const Document& document, const Node& source, const Node& copy) {
    auto& left = *source.get_group();
    auto right = *copy.get_group();
    right.m_component_instance = left.m_component_instance;
    if(left.m_stack && right.m_stack) {
      if(!has_same_spacing(document, source, copy)) {
        return false;
      }
      right.m_stack->m_spacing = left.m_stack->m_spacing;
    }
    return left == right;
  }

  ChangeMask find_content_changes(
      const Document& document, const Node& before, const Node& after) {
    if(before.get_text() && after.get_shape()) {
      return ChangeMask::GEOMETRY | ChangeMask::STYLE;
    } else if(before.get_kind() != after.get_kind()) {
      return ChangeMask::REFERENCE;
    }
    auto mask = ChangeMask::NONE;
    if(auto shape = before.get_shape();
        shape && shape->m_geometry != after.get_shape()->m_geometry) {
      mask |= ChangeMask::GEOMETRY;
    }
    if(auto text = before.get_text(); text && *text != *after.get_text()) {
      mask |= ChangeMask::TEXT;
      if(text->m_frame != after.get_text()->m_frame) {
        mask |= ChangeMask::GEOMETRY;
      }
    }
    if(before.get_group() && !is_same_layout(document, before, after)) {
      mask |= ChangeMask::ROLES;
    }
    return mask;
  }

  ChangeMask find_rendered_changes(const Document& document,
      const Node& source, const Matrix& transform, const Node& after) {
    auto mask = find_content_changes(document, source, after);
    auto& header = source.m_header;
    if(transform != after.m_header.m_transform ||
        header.m_transform_3d != after.m_header.m_transform_3d) {
      mask |= ChangeMask::TRANSFORM;
    }
    if(header.m_is_visible != after.m_header.m_is_visible) {
      mask |= ChangeMask::VISIBILITY;
    }
    return mask;
  }

  std::optional<ResolvedReference> resolve(
      const Document& document, const NodeId& id) {
    auto node = document.find(id);
    if(!node) {
      return std::nullopt;
    }
    if(!node->get_reference()) {
      return ResolvedReference(id, node->m_header.m_transform, id);
    }
    return resolve_reference(document.get_nodes(), id);
  }

  class Expansions {
    public:
      Expansions(const Document& document, const ChangeSet& changes)
          : m_document(&document) {
        auto is_indexed = false;
        for(auto& entry : document.get_original_records()) {
          auto reference =
            entry.second ? entry.second->get_reference() : nullptr;
          if(!reference || reference->m_has_children) {
            continue;
          }
          auto node = document.find(entry.first);
          if(!node || node->m_children.empty()) {
            continue;
          }
          if(!std::exchange(is_indexed, true)) {
            index(changes);
          }
          if(add(entry.first, reference->m_source)) {
            m_expanded.insert(entry.first);
          }
        }
      }

      bool contains(const NodeId& id) const {
        return m_expanded.contains(id);
      }

      std::optional<ChangeMask> find_changes(const NodeId& id) const {
        if(auto entry = m_changes.find(id); entry != m_changes.end()) {
          return entry->second;
        }
        return std::nullopt;
      }

    private:
      const Document* m_document;
      IdSet m_inserted;
      IdSet m_containing;
      IdSet m_expanded;
      IdMap<ChangeMask> m_changes;

      void index(const ChangeSet& changes) {
        m_inserted.reserve(changes.m_inserted.size());
        m_containing.reserve(changes.m_inserted.size() +
          changes.m_moved.size() + changes.m_modified.size());
        auto marked = NodeId();
        for(auto& id : changes.m_inserted) {
          m_inserted.insert(id);
          mark(id, marked);
        }
        for(auto& id : changes.m_moved) {
          mark(id, marked);
        }
        for(auto& change : changes.m_modified) {
          if(is_set(change.m_mask, LAYOUT_CHANGES)) {
            mark(change.m_id, marked);
          }
        }
      }

      void mark(const NodeId& id, NodeId& marked) {
        auto current = id;
        while(!current.is_nil() && m_containing.insert(current)) {
          auto node = m_document->find(current);
          auto parent = node ? node->m_parent : NodeId();
          if(parent == marked) {
            return;
          }
          if(current == id) {
            marked = parent;
          }
          current = parent;
        }
      }

      std::optional<ChangeMask> compare(
          const NodeId& source, const NodeId& id) const {
        auto shown = resolve(*m_document, source);
        auto copy = resolve(*m_document, id);
        if(!shown || !copy || !m_inserted.contains(id) ||
            m_containing.contains(source) ||
            m_containing.contains(shown->m_source)) {
          return std::nullopt;
        }
        auto& node = m_document->get(id);
        if(node.get_reference()) {
          if(shown->m_source != copy->m_source) {
            return std::nullopt;
          }
          return shown->m_transform == copy->m_transform ?
            ChangeMask::NONE : ChangeMask::TRANSFORM;
        }
        auto& rendered = m_document->get(shown->m_source);
        if(rendered.get_kind() != node.get_kind()) {
          return std::nullopt;
        }
        return find_rendered_changes(
          *m_document, rendered, shown->m_transform, node);
      }

      bool add(const NodeId& parent, const NodeId& source) {
        auto resolution = resolve(*m_document, source);
        if(!resolution || m_containing.contains(source) ||
            m_containing.contains(resolution->m_child_source)) {
          return false;
        }
        auto holder = m_document->find(resolution->m_child_source);
        auto& children = m_document->get(parent).m_children;
        if(!holder || holder->m_children.size() != children.size()) {
          return false;
        }
        auto changes = std::vector<ChangeMask>();
        for(auto i = std::size_t(0); i != children.size(); ++i) {
          auto change = compare(holder->m_children[i], children[i]);
          if(!change) {
            return false;
          }
          changes.push_back(*change);
        }
        for(auto i = std::size_t(0); i != children.size(); ++i) {
          if(!m_document->get(children[i]).m_children.empty() &&
              !add(children[i], holder->m_children[i])) {
            changes[i] |= ChangeMask::CHILDREN;
          }
          m_changes.insert_or_assign(children[i], changes[i]);
        }
        return true;
      }
  };

  bool has_same_role(const NodeId& id, const ComponentInstance& before,
      const ComponentInstance& after) {
    auto is_overridden = [&] (
        const ComponentInstance& instance, std::string_view property) {
      auto names = instance.m_overrides.m_properties.find(id);
      return names != instance.m_overrides.m_properties.end() &&
        std::ranges::contains(names->second, property);
    };
    return before.m_component == after.m_component &&
      before.m_state == after.m_state && before.m_size == after.m_size &&
      std::ranges::all_of(LAYOUT_PROPERTIES, [&] (auto property) {
        return is_overridden(before, property) ==
          is_overridden(after, property);
      });
  }

  void drop_kept_margins(const Document& document,
      const IdMap<const Node*>& originals,
      const Stack& before, Stack& after) {
    std::erase_if(after.m_spacing, [&] (const auto& entry) {
      if(before.m_spacing.contains(entry.first)) {
        return false;
      }
      auto original = originals.find(entry.first);
      auto reference = original != originals.end() && original->second ?
        original->second->get_reference() : nullptr;
      return reference && document.find(reference->m_source) &&
        get_item_margin(document, reference->m_source) == entry.second;
    });
  }

  void restore_absent_margins(const Node& before, const Node& after,
      const Stack& original, Stack& stack) {
    auto [first, other_first] = std::ranges::mismatch(
      before.m_children, after.m_children);
    auto last = before.m_children.end();
    auto other_last = after.m_children.end();
    while(last != first && other_last != other_first &&
        *std::prev(last) == *std::prev(other_last)) {
      --last;
      --other_last;
    }
    auto left = std::vector<NodeId>(first, last);
    auto right = std::vector<NodeId>(other_first, other_last);
    std::ranges::sort(left);
    std::ranges::sort(right);
    auto absent = std::vector<NodeId>();
    std::ranges::set_symmetric_difference(
      left, right, std::back_inserter(absent));
    for(auto& id : absent) {
      auto entry = original.m_spacing.find(id);
      if(entry != original.m_spacing.end()) {
        stack.m_spacing[id] = entry->second;
      } else {
        stack.m_spacing.erase(id);
      }
    }
  }

  bool has_same_roles(const Document& document,
      const IdMap<const Node*>& originals,
      const Node& before, const Node& after) {
    auto original = before.get_group();
    auto group = after.get_group();
    if(!original || !group || *original == *group) {
      return false;
    }
    auto copy = *group;
    if(original->m_component_instance && copy.m_component_instance &&
        has_same_role(before.get_id(), *original->m_component_instance,
          *copy.m_component_instance)) {
      copy.m_component_instance = original->m_component_instance;
    }
    if(original->m_stack && copy.m_stack) {
      drop_kept_margins(
        document, originals, *original->m_stack, *copy.m_stack);
      restore_absent_margins(
        before, after, *original->m_stack, *copy.m_stack);
    }
    return copy == *original;
  }

  ChangeMask find_layout_changes(const Document& document,
      const IdMap<const Node*>& originals,
      const Expansions& expansions, const Node& before, ChangeMask mask) {
    auto after = document.find(before.get_id());
    if(!after) {
      return mask;
    } else if(!before.get_reference()) {
      return has_same_roles(document, originals, before, *after) ?
        mask & (SHOWN_CHANGES | ChangeMask::CHILDREN) : mask;
    } else if(!is_set(mask, ChangeMask::REFERENCE)) {
      return mask;
    }
    auto& mirror = *before.get_reference();
    auto is_expanded = expansions.contains(before.get_id());
    if(auto reference = after->get_reference()) {
      return is_expanded && reference->m_source == mirror.m_source &&
        reference->m_transform == mirror.m_transform ?
          mask & SHOWN_CHANGES : mask;
    }
    auto transform = std::optional<Matrix>();
    auto source = &before;
    for(auto depth = 0; source && source->get_reference() &&
        depth != MAXIMUM_DEPTH; ++depth) {
      auto& reference = *source->get_reference();
      if(!transform) {
        transform = reference.m_transform;
      }
      auto original = originals.find(reference.m_source);
      source = original != originals.end() && original->second ?
        original->second : document.find(reference.m_source);
    }
    if(!source || source->get_reference()) {
      return mask;
    }
    auto changes = find_rendered_changes(document, *source,
      transform.value_or(source->m_header.m_transform), *after);
    if(!is_expanded && (mirror.m_has_children ?
        before.m_children != after->m_children :
        !after->m_children.empty())) {
      changes |= ChangeMask::CHILDREN;
    }
    return changes | mask & RENDERING_CHANGES;
  }

  bool mirrors_layout(const Document& document, const Node& node) {
    if(!node.get_reference()) {
      return false;
    }
    auto resolution =
      resolve_reference(document.get_nodes(), node.get_id());
    auto source = resolution ? document.find(resolution->m_source) : nullptr;
    auto group = source ? source->get_group() : nullptr;
    return group && (group->m_stack ||
      group->m_padding && group->m_padding->m_has_background);
  }

  bool mirrors_children(const Document& document, const Node& node) {
    if(!node.get_reference()->m_has_children) {
      return true;
    }
    auto source = document.find(node.get_reference()->m_source);
    return source && std::ranges::equal(node.m_children, source->m_children,
      [&] (const auto& left, const auto& right) {
        auto reference = document.get(left).get_reference();
        return reference && !reference->m_transform &&
          reference->m_source == right;
      });
  }

  bool is_recloned(const Document& document,
      const std::unordered_set<NodeId>& recloned, const NodeId& id) {
    if(recloned.empty()) {
      return false;
    }
    auto node = document.find(id);
    for(auto depth = 0; node && depth != MAXIMUM_DEPTH; ++depth) {
      if(recloned.contains(node->get_id())) {
        return true;
      }
      node = document.find(node->m_parent);
    }
    return false;
  }

  std::unordered_set<NodeId> find_ancestors(
      const Document& document, const std::unordered_set<NodeId>& layers) {
    auto ancestors = std::unordered_set<NodeId>();
    for(auto& layer : layers) {
      auto node = document.find(layer);
      while(node && !node->m_parent.is_nil() &&
          ancestors.insert(node->m_parent).second) {
        node = document.find(node->m_parent);
      }
    }
    return ancestors;
  }

  bool is_switched(const Node& instance, const Node* original) {
    auto before = original ? get_instance_role(*original) : nullptr;
    auto after = get_instance_role(instance);
    return !before || before->m_component != after->m_component ||
      before->m_state != after->m_state;
  }

  void for_each_entry(auto& entries, auto handle) {
    if(entries.size() < PARALLEL_CHANGES) {
      std::for_each(entries.begin(), entries.end(), handle);
    } else {
      std::for_each(
        std::execution::par, entries.begin(), entries.end(), handle);
    }
  }

  void find_layouts(const Document& document,
      const IdMap<const Node*>& originals, const LayoutOptions& options,
      const std::unordered_set<NodeId>& ancestors, const Analysis& analysis,
      std::span<const NodeId> touched, Findings& findings) {
    auto& edited = options.m_edited;
    auto& inserted = analysis.m_inserted;
    findings.m_containing.reserve(touched.size());
    auto rooted = IdSet();
    auto path = std::vector<NodeId>();
    for(auto& id : touched) {
      auto node = document.find(id);
      if(!node) {
        continue;
      }
      auto mask = ChangeMask::NONE;
      if(auto entry = analysis.m_masks.find(id);
          entry != analysis.m_masks.end()) {
        mask = entry->second;
      }
      auto is_arrived = analysis.m_arrived.contains(id);
      auto is_copied =
        inserted.contains(id) && inserted.contains(node->m_parent);
      auto is_layout = is_arrived && !is_copied || is_set(mask,
        is_copied && is_compound(*node) ? COPIED_COMPOUND_CHANGES :
          LAYOUT_CHANGES);
      if(has_layout(*node) &&
          is_set(mask, ChangeMask::ROLES | ChangeMask::CHILDREN)) {
        auto& entry = findings.get_entry(id);
        if(inserted.contains(id) && !node->m_children.empty() &&
            std::all_of(node->m_children.begin(), node->m_children.end(),
              [&] (const auto& child) {
                return inserted.contains(child);
              })) {
          entry.m_is_copied = true;
        } else {
          entry.m_is_changed = true;
        }
      }
      auto is_own =
        !node->get_reference() || is_set(mask, ChangeMask::TRANSFORM);
      if(is_set(mask, ChangeMask::CHILDREN) &&
          mirrors_layout(document, *node) &&
          !mirrors_children(document, *node)) {
        findings.m_references.push_back(id);
        is_own = true;
      }
      findings.contain(id);
      auto child = id;
      auto parent_id = node->m_parent;
      auto is_inside_arrival = is_arrived;
      auto is_inside_component = false;
      if(!edited.empty() && is_instance(*node) && !edited.contains(id)) {
        is_inside_component = ancestors.contains(id);
      }
      auto is_passive = !is_layout && !is_set(mask, ChangeMask::STYLE);
      auto is_rooted = false;
      auto is_kept = false;
      auto is_followed = false;
      auto enter = [&] (const Node& node) {
        if(auto role = get_instance_role(node)) {
          is_kept = true;
          is_followed = is_followed || role->m_is_main ||
            options.m_components.contains(role->m_component);
        }
      };
      if(is_instance(*node) && !is_arrived &&
          !is_set(mask, INSTANCE_CHANGES)) {
        auto original = originals.find(id);
        if(original == originals.end() || !original->second ||
            !is_switched(*node, original->second)) {
          enter(*node);
        }
      }
      auto is_kept_root = is_kept;
      path.clear();
      for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
        if(parent_id.is_nil() || is_passive && is_inside_arrival &&
            child != id && rooted.contains(parent_id)) {
          is_rooted = true;
          break;
        }
        auto parent = document.find(parent_id);
        if(!parent) {
          is_rooted = true;
          break;
        }
        path.push_back(parent_id);
        findings.contain(parent_id);
        if(has_layout(*parent)) {
          auto& group = *parent->get_group();
          auto& entry = findings.get_entry(parent_id);
          if(is_layout) {
            entry.m_is_changed = true;
          } else if(is_copied && child == id) {
            entry.m_is_copied = true;
          }
          auto is_cell_changed = child == id ? !is_arrived &&
            is_set(mask, CONTENT_CHANGES) : !is_inside_arrival;
          if(group.m_repeat_grid && is_set(mask, ChangeMask::STYLE)) {
            entry.m_is_changed = true;
          }
          if(group.m_repeat_grid && (!is_kept || is_followed) &&
              (is_layout || is_set(mask, ChangeMask::STYLE))) {
            entry.m_is_measured = true;
          }
          if(group.m_repeat_grid && is_cell_changed && !is_inside_component &&
              !is_kept_root &&
              std::find(entry.m_cells.begin(), entry.m_cells.end(), child) ==
                entry.m_cells.end()) {
            entry.m_cells.push_back(child);
          }
          if(group.m_stack) {
            if(child == id) {
              if(!is_arrived && is_set(mask, ChangeMask::TRANSFORM) &&
                  !is_set(mask, CONTENT_CHANGES)) {
                entry.m_translated.insert(id);
              } else if(is_set(mask, CONTENT_CHANGES)) {
                entry.m_reshaped.insert(id);
              }
            } else if(is_layout) {
              entry.m_reshaped.insert(child);
            }
          }
        } else if(is_layout && is_own && mirrors_layout(document, *parent)) {
          findings.m_references.push_back(parent_id);
        }
        enter(*parent);
        child = parent_id;
        parent_id = parent->m_parent;
        is_inside_arrival =
          is_inside_arrival || analysis.m_arrived.contains(child);
        if(auto group = parent->get_group();
            group && group->m_component_instance) {
          is_inside_component = true;
        }
      }
      if(is_rooted) {
        rooted.insert(path.begin(), path.end());
      }
    }
  }

  void merge(const Findings& findings, Analysis& analysis) {
    for(auto& id : findings.m_order) {
      auto& found = findings.m_entries.at(id);
      auto [position, is_added] = analysis.m_entries.try_emplace(id, found);
      if(is_added) {
        continue;
      }
      auto& entry = position->second;
      entry.m_is_changed |= found.m_is_changed;
      entry.m_is_measured |= found.m_is_measured;
      entry.m_is_copied |= found.m_is_copied;
      auto cells = IdSet(entry.m_cells.begin(), entry.m_cells.end());
      std::ranges::copy_if(found.m_cells, std::back_inserter(entry.m_cells),
        [&] (const auto& cell) { return cells.insert(cell); });
      entry.m_translated.insert(
        found.m_translated.begin(), found.m_translated.end());
      entry.m_reshaped.insert(
        found.m_reshaped.begin(), found.m_reshaped.end());
    }
    for(auto& id : findings.m_contained) {
      analysis.m_containing.insert(id);
    }
    analysis.m_references.insert(analysis.m_references.end(),
      findings.m_references.begin(), findings.m_references.end());
  }

  Analysis analyze(const Document& document, const ChangeSet& changes,
      const LayoutOptions& options) {
    auto analysis = Analysis();
    analysis.m_masks.reserve(changes.m_modified.size());
    for(auto& change : changes.m_modified) {
      analysis.m_masks[change.m_id] |= change.m_mask;
    }
    auto& originals = document.index_original_records();
    auto expansions = Expansions(document, changes);
    for_each_entry(analysis.m_masks, [&] (auto& entry) {
      auto& [id, mask] = entry;
      auto original = originals.find(id);
      if(original != originals.end() && original->second &&
          is_set(mask, ChangeMask::REFERENCE | ChangeMask::ROLES)) {
        mask = find_layout_changes(
          document, originals, expansions, *original->second, mask);
      }
    });
    auto& inserted = analysis.m_inserted;
    inserted.reserve(changes.m_inserted.size());
    for(auto& id : changes.m_inserted) {
      if(auto mask = expansions.find_changes(id)) {
        analysis.m_masks[id] |= *mask;
      } else {
        inserted.insert(id);
      }
    }
    analysis.m_arrived = inserted;
    analysis.m_arrived.insert(changes.m_moved.begin(), changes.m_moved.end());
    auto touched = std::vector<NodeId>();
    touched.insert(
      touched.end(), changes.m_inserted.begin(), changes.m_inserted.end());
    touched.insert(
      touched.end(), changes.m_moved.begin(), changes.m_moved.end());
    for(auto& change : changes.m_modified) {
      touched.push_back(change.m_id);
    }
    auto ancestors = options.m_edited.empty() ?
      std::unordered_set<NodeId>() :
      find_ancestors(document, options.m_edited);
    auto findings = std::vector<Findings>(
      std::max<std::size_t>(1, touched.size() / PARALLEL_CHANGES));
    auto find = [&] (auto& part) {
      auto index = static_cast<std::size_t>(&part - findings.data());
      auto start = index * touched.size() / findings.size();
      auto end = (index + 1) * touched.size() / findings.size();
      find_layouts(document, originals, options, ancestors, analysis,
        std::span(touched).subspan(start, end - start), part);
    };
    if(findings.size() == 1) {
      find(findings.front());
      analysis.m_containing = std::move(findings.front().m_containing);
      analysis.m_entries = std::move(findings.front().m_entries);
      analysis.m_references = std::move(findings.front().m_references);
    } else {
      std::for_each(
        std::execution::par, findings.begin(), findings.end(), find);
      analysis.m_containing.reserve(touched.size());
      for(auto& part : findings) {
        merge(part, analysis);
      }
    }
    for_each_entry(analysis.m_entries, [&] (auto& entry) {
      auto depth = 0;
      auto node = document.find(entry.first);
      while(node && !node->m_parent.is_nil() && depth != MAXIMUM_DEPTH) {
        node = document.find(node->m_parent);
        ++depth;
      }
      entry.second.m_depth = depth;
    });
    return analysis;
  }

  class LayoutOrder {
    public:
      LayoutOrder(const Document& document, const Analysis& analysis)
          : m_document(&document),
            m_analysis(&analysis) {
        auto entries = std::vector<std::pair<int, NodeId>>();
        for(auto& entry : analysis.m_entries) {
          entries.emplace_back(entry.second.m_depth, entry.first);
        }
        std::sort(entries.begin(), entries.end(),
          [] (const auto& left, const auto& right) {
            if(left.first != right.first) {
              return left.first > right.first;
            }
            return left.second < right.second;
          });
        m_groups.reserve(entries.size());
        if(!has_sources()) {
          for(auto& entry : entries) {
            m_groups.push_back(entry.second);
          }
          return;
        }
        for(auto& entry : entries) {
          auto& node = document.get(entry.second);
          m_nested[find_holder(node)].push_back(entry.second);
          for(auto& child : node.m_children) {
            follow(document.get(child), entry.second);
          }
          if(auto source = find_grouped_source(entry.second);
              !source.is_nil()) {
            m_followed[entry.second].push_back(source);
          }
          if(auto source = find_mirrored_stack(entry.second);
              !source.is_nil()) {
            m_followed[entry.second].push_back(source);
          }
        }
        analysis.m_containing.for_each([&] (const auto& id) {
          auto node = document.find(id);
          if(node && node->get_reference()) {
            follow(*node, find_holder(*node));
          }
        });
        for(auto& entry : entries) {
          visit(entry.second, 0);
        }
      }

      const std::vector<NodeId>& get_groups() const {
        return m_groups;
      }

    private:
      const Document* m_document;
      const Analysis* m_analysis;
      std::unordered_map<NodeId, std::vector<NodeId>> m_nested;
      std::unordered_map<NodeId, std::vector<NodeId>> m_followed;
      std::unordered_map<NodeId, bool> m_visited;
      std::vector<NodeId> m_groups;

      bool has_sources() const {
        if(m_analysis->m_entries.size() < 2) {
          return false;
        }
        auto sources = IdSet();
        auto is_following = [&] (const Node& node) {
          auto reference = node.get_reference();
          if(!reference || !sources.insert(reference->m_source)) {
            return false;
          }
          auto resolution =
            resolve_reference(m_document->get_nodes(), node.get_id());
          if(!resolution) {
            return false;
          }
          auto& source = m_document->get(resolution->m_source);
          return m_analysis->m_entries.contains(source.get_id()) ||
            m_analysis->m_entries.contains(source.m_parent);
        };
        auto has_source = std::ranges::any_of(
          m_analysis->m_entries, [&] (const auto& entry) {
            return std::ranges::any_of(
              m_document->get(entry.first).m_children,
              [&] (const auto& child) {
                return is_following(m_document->get(child));
              });
          });
        if(!has_source) {
          m_analysis->m_containing.for_each([&] (const auto& id) {
            auto node = m_document->find(id);
            has_source = has_source || node && is_following(*node);
          });
        }
        return has_source || std::ranges::any_of(
          m_analysis->m_entries, [&] (const auto& entry) {
            return !find_grouped_source(entry.first).is_nil() ||
              !find_mirrored_stack(entry.first).is_nil();
          });
      }

      NodeId find_mirrored_stack(const NodeId& id) const {
        auto group = m_document->get(id).get_group();
        if(!group || !group->m_stack) {
          return NodeId();
        }
        auto source = find_mirrored_layout(*m_document, id);
        return source != id && m_analysis->m_entries.contains(source) ?
          source : NodeId();
      }

      NodeId find_holder(const Node& node) const {
        auto id = node.m_parent;
        for(auto depth = 0; !id.is_nil() && depth != MAXIMUM_DEPTH; ++depth) {
          if(m_analysis->m_entries.contains(id)) {
            return id;
          }
          auto parent = m_document->find(id);
          if(!parent) {
            break;
          }
          id = parent->m_parent;
        }
        return NodeId();
      }

      void follow(const Node& node, const NodeId& holder) {
        if(!node.get_reference() || holder.is_nil()) {
          return;
        }
        auto resolution =
          resolve_reference(m_document->get_nodes(), node.get_id());
        if(!resolution) {
          return;
        }
        auto source = resolution->m_source;
        if(!m_analysis->m_entries.contains(source)) {
          source = find_instance(*m_document, holder).is_nil() ?
            find_fitted_group(source) : NodeId();
        }
        if(!source.is_nil() && source != holder) {
          m_followed[holder].push_back(source);
        }
      }

      NodeId find_grouped_source(const NodeId& holder) const {
        auto& node = m_document->get(holder);
        auto group = node.get_group();
        if(!group || !has_background(*group) || node.m_children.empty()) {
          return NodeId();
        }
        auto layer = m_document->find(node.m_children.front());
        if(!layer || layer->get_reference()) {
          return NodeId();
        }
        for(auto depth = 0; layer && !layer->get_reference(); ++depth) {
          if(depth == MAXIMUM_DEPTH || layer->m_children.empty()) {
            return NodeId();
          }
          layer = m_document->find(layer->m_children.front());
        }
        auto resolution = layer ? resolve_reference(
          m_document->get_nodes(), layer->get_id()) : std::nullopt;
        if(!resolution) {
          return NodeId();
        }
        auto background = resolution->m_source;
        for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
          auto source = m_document->find(background);
          if(!source || source->m_parent.is_nil()) {
            return NodeId();
          }
          if(m_analysis->m_entries.contains(source->m_parent)) {
            auto fitted = find_fitted_group(background);
            return fitted == holder ? NodeId() : fitted;
          }
          background = source->m_parent;
        }
        return NodeId();
      }

      NodeId find_fitted_group(const NodeId& background) const {
        auto node = m_document->find(background);
        if(!node || !m_analysis->m_entries.contains(node->m_parent)) {
          return NodeId();
        }
        auto& parent = m_document->get(node->m_parent);
        auto group = parent.get_group();
        if(!group || !has_background(*group) ||
            parent.m_children.front() != background) {
          return NodeId();
        }
        return parent.get_id();
      }

      bool visit(const NodeId& id, int depth) {
        auto [entry, is_new] = m_visited.emplace(id, false);
        if(!is_new) {
          return entry->second;
        }
        if(auto nested = m_nested.find(id); nested != m_nested.end()) {
          for(auto& child : nested->second) {
            if(!visit(child, depth)) {
              m_visited.erase(id);
              return false;
            }
          }
        }
        if(auto followed = m_followed.find(id);
            followed != m_followed.end() && depth != MAXIMUM_DEPTH) {
          for(auto& source : followed->second) {
            visit(source, depth + 1);
          }
        }
        m_groups.push_back(id);
        m_visited[id] = true;
        return true;
      }
  };
}

bool Rellu::can_be_background(const Node& node) {
  if(node.m_header.m_transform_3d) {
    return false;
  }
  if(auto shape = node.get_shape()) {
    return !shape->m_video &&
      !std::holds_alternative<LineShape>(shape->m_geometry);
  } else if(auto group = node.get_group()) {
    return !group->m_repeat_grid && !group->m_scroll_group &&
      !group->m_stack && !group->m_padding && !group->m_component_instance;
  }
  return false;
}

int Rellu::count_repeat_cells(double size, double cell, double spacing) {
  auto pitch = cell + spacing;
  if(!(pitch > 0) || !(size > 0)) {
    return 1;
  }
  auto count = std::floor((size - TOLERANCE) / pitch) + 1;
  return static_cast<int>(std::clamp(count, 1.0, double(MAXIMUM_CELLS)));
}

RepeatCounts Rellu::limit_repeat_cells(RepeatCounts counts, int rows) {
  counts.m_columns = std::clamp(counts.m_columns, 1, MAXIMUM_REPEAT_LINES);
  counts.m_rows = std::clamp(counts.m_rows, 1, MAXIMUM_REPEAT_LINES);
  if(counts.m_columns * counts.m_rows > MAXIMUM_REPEAT_CELLS) {
    counts.m_columns = std::min(counts.m_columns,
      MAXIMUM_REPEAT_CELLS / std::clamp(rows, 1, counts.m_rows));
    counts.m_rows =
      std::min(counts.m_rows, MAXIMUM_REPEAT_CELLS / counts.m_columns);
  }
  return counts;
}

double Rellu::get_repeat_extent(int count, double cell, double spacing) {
  return count * cell + (count - 1) * spacing;
}

bool Rellu::reorder_children(const Document& document,
    Transaction& transaction, const NodeId& parent,
    const std::vector<NodeId>& order) {
  auto current = document.get(parent).m_children;
  auto is_moved = false;
  for(auto i = std::size_t(0); i != order.size(); ++i) {
    if(i < current.size() && current[i] == order[i]) {
      continue;
    }
    auto position = std::find(current.begin(), current.end(), order[i]);
    if(position == current.end()) {
      continue;
    }
    current.erase(position);
    current.insert(current.begin() + static_cast<std::ptrdiff_t>(i), order[i]);
    transaction.move(order[i], parent, i);
    is_moved = true;
  }
  return is_moved;
}

NodeId Rellu::copy_into(const Document& document, Transaction& transaction,
    const NodeId& source, const NodeId& parent) {
  auto duplicate =
    DuplicateCommand(std::vector{source}, Point(0, 0), DuplicateMode::CLONE);
  duplicate.apply(document, transaction);
  if(duplicate.get_copies().empty()) {
    return NodeId();
  }
  auto copy = duplicate.get_copies().front();
  auto count = document.get(parent).m_children.size();
  if(document.get(copy).m_parent == parent) {
    --count;
  }
  transaction.move(copy, parent, count);
  return copy;
}

StackLimits Rellu::get_stack_limits(
    const Document& document, const std::vector<NodeId>& nodes) {
  auto limits = StackLimits();
  auto node = nodes.empty() ? nullptr : document.find(nodes.front());
  if(!node) {
    return limits;
  }
  if(nodes.size() != 1) {
    node = node->m_parent.is_nil() ? nullptr : document.find(node->m_parent);
  }
  if(node && node->get_reference()) {
    auto resolution =
      resolve_reference(document.get_nodes(), node->get_id());
    node = resolution ? document.find(resolution->m_source) : nullptr;
  }
  auto group = node ? node->get_group() : nullptr;
  if(!group || !group->m_stack) {
    return limits;
  }
  limits.m_is_width_fixed =
    group->m_stack->m_orientation == Orientation::HORIZONTAL;
  limits.m_is_height_fixed =
    group->m_stack->m_orientation == Orientation::VERTICAL;
  limits.m_is_rotation_fixed = nodes.size() != 1;
  return limits;
}

std::vector<NodeId> Rellu::get_stack_items(
    const Document& document, const NodeId& id) {
  auto& node = document.get(id);
  auto items =
    std::vector<NodeId>(node.m_children.rbegin(), node.m_children.rend());
  if(auto group = node.get_group(); group && group->m_stack &&
      group->m_stack->m_has_background && !items.empty()) {
    items.pop_back();
  }
  return items;
}

double Rellu::get_stack_margin(
    const Document& document, const Stack& stack, const NodeId& item) {
  if(auto entry = stack.m_spacing.find(item); entry != stack.m_spacing.end()) {
    return entry->second;
  }
  auto node = document.find(item);
  for(auto depth = 0; node && depth != MAXIMUM_DEPTH; ++depth) {
    auto reference = node->get_reference();
    if(!reference) {
      break;
    }
    auto source = document.find(reference->m_source);
    if(!source) {
      break;
    }
    if(auto parent = document.find(source->m_parent)) {
      if(auto group = parent->get_group(); group && group->m_stack) {
        auto& spacing = group->m_stack->m_spacing;
        if(auto entry = spacing.find(source->get_id());
            entry != spacing.end()) {
          return entry->second;
        }
        if(source->m_header.m_stack_margin) {
          return *source->m_header.m_stack_margin;
        }
      }
    }
    node = source;
  }
  return 0;
}

std::optional<double> Rellu::get_item_margin(
    const Document& document, const NodeId& id) {
  auto node = document.find(id);
  for(auto depth = 0; node && depth != MAXIMUM_DEPTH; ++depth) {
    auto parent = document.find(node->m_parent);
    auto group = parent ? parent->get_group() : nullptr;
    if(group && group->m_stack) {
      auto& spacing = group->m_stack->m_spacing;
      if(auto entry = spacing.find(node->get_id()); entry != spacing.end()) {
        return entry->second;
      }
    }
    if(node->m_header.m_stack_margin) {
      return node->m_header.m_stack_margin;
    }
    auto reference = node->get_reference();
    if(!reference) {
      return std::nullopt;
    }
    node = document.find(reference->m_source);
  }
  return std::nullopt;
}

std::optional<double> Rellu::get_arrival_margin(
    const Document& document, const NodeId& id, bool has_background) {
  auto node = document.find(id);
  auto parent = node ? document.find(node->m_parent) : nullptr;
  auto rendered = parent ? find_rendered_node(document, parent->get_id()) :
    nullptr;
  auto group = rendered ? rendered->get_group() : nullptr;
  if(!group || !group->m_stack) {
    return std::nullopt;
  }
  auto children = parent->m_children;
  if(has_background && group->m_stack->m_has_background &&
      !children.empty()) {
    children.erase(children.begin());
  }
  auto entries = std::vector<NodeId>(children.rbegin(), children.rend());
  auto position = std::find(entries.begin(), entries.end(), id);
  if(position == entries.end() || position + 1 == entries.end()) {
    return std::nullopt;
  } else if(position == entries.begin()) {
    if(entries.size() == 2) {
      return DEFAULT_MARGIN;
    }
    return get_item_margin(document, entries[1]);
  }
  return get_item_margin(document, *(position - 1));
}

std::optional<double> Rellu::get_wrapper_margin(const Document& document,
    const NodeId& parent, const std::vector<NodeId>& nodes) {
  auto container = document.find(parent);
  auto rendered = find_rendered_node(document, parent);
  auto group = rendered ? rendered->get_group() : nullptr;
  if(!group || !group->m_stack || nodes.empty() ||
      container->m_children.empty() ||
      std::find(nodes.begin(), nodes.end(), container->m_children.front()) !=
        nodes.end()) {
    return std::nullopt;
  }
  return get_item_margin(document, nodes.front());
}

void Rellu::layout_stack(const Document& document, Transaction& transaction,
    const NodeId& id, const TextMeasurer& measurer) {
  auto context = Context(&document, &transaction, &measurer, false);
  arrange_stack(context, id, StackPlan());
}

void Rellu::layout_padding(const Document& document, Transaction& transaction,
    const NodeId& id, const TextMeasurer& measurer) {
  auto context = Context(&document, &transaction, &measurer, false);
  arrange_padding(context, id, nullptr);
}

void Rellu::layout_repeat_grid(
    const Document& document, Transaction& transaction, const NodeId& id) {
  auto measurer = TextMeasurer(estimate_text_bounds);
  auto context = Context(&document, &transaction, &measurer, false);
  arrange_grid(context, Originals(), id, false, std::nullopt);
}

bool Rellu::is_shared_by_cells(
    const Node& before, const Node& after, std::string_view property) {
  auto text = after.get_text();
  auto previous_text = before.get_text();
  if(text && previous_text) {
    if(property == "text") {
      return false;
    } else if(property == "name") {
      return after.m_header.m_has_custom_name &&
        *previous_text->m_content == *text->m_content;
    } else if(property == "rangedStyles") {
      return is_restyled(*previous_text, *text);
    }
  }
  auto shape = after.get_shape();
  auto previous_shape = before.get_shape();
  if(shape && previous_shape && property == "fill") {
    return is_shared(previous_shape->m_style.m_fill, shape->m_style.m_fill);
  }
  return true;
}

std::vector<NodeId> Rellu::get_changed_layouts(
    const Document& document, const ChangeSet& changes) {
  auto layouts = std::vector<NodeId>();
  if(changes.m_inserted.empty() && changes.m_moved.empty() &&
      changes.m_modified.empty()) {
    return layouts;
  }
  for(auto& [id, entry] :
      analyze(document, changes, LayoutOptions()).m_entries) {
    auto group = document.get(id).get_group();
    if(entry.m_is_changed && (group->m_stack || group->m_padding)) {
      layouts.push_back(id);
    }
  }
  return layouts;
}

bool Rellu::refresh_backgrounds(Document& document,
    const std::vector<NodeId>& layouts, const TextMeasurer& measurer) {
  auto transaction = Transaction(document, TransactionPurpose::AMEND);
  auto context = Context(&document, &transaction, &measurer, false);
  for(auto& id : layouts) {
    auto node = document.find(id);
    auto group = node ? node->get_group() : nullptr;
    if(!group || is_mirrored(document, id)) {
      continue;
    }
    if(has_background(*group)) {
      if(!node->m_children.empty() && !is_scrolled_background(document, id) &&
          !measure_padding(context, id, !group->m_stack)) {
        auto background = node->m_children.front();
        drop_background(context, id, background);
      }
    } else if(!group->m_stack && group->m_padding &&
        group->m_padding->m_is_content_aware) {
      if(auto padding = measure_padding(context, id, true)) {
        auto payload = *group;
        payload.m_padding->m_padding = *padding;
        payload.m_padding->m_has_background = true;
        transaction.replace_payload(id, std::move(payload));
        context.m_is_changed = true;
      }
    }
  }
  if(!context.m_is_changed) {
    return false;
  }
  transaction.amend();
  return true;
}

namespace {
  std::unordered_map<NodeId, NodeId> find_linked_grids(
      const Document& document, const std::unordered_map<NodeId, bool>& grids) {
    auto linked = std::vector<NodeId>();
    auto states = std::unordered_map<NodeId, const SyncMap*>();
    for(auto& component : document.get_resources().m_components) {
      for(auto& state : component.second.m_states) {
        states.emplace(state.m_tree, &state.m_sync_map);
      }
    }
    document.get_nodes().for_each([&] (const Node& node) {
      auto group = node.get_group();
      if(!group) {
        return;
      }
      if(group->m_repeat_grid && !grids.contains(node.get_id())) {
        linked.push_back(node.get_id());
      }
      if(auto role = get_instance_role(node)) {
        for(auto& state : role->m_states) {
          states.emplace(state.m_tree, &state.m_sync_map);
        }
      }
    });
    auto sources = std::unordered_map<NodeId, NodeId>();
    for(auto& id : linked) {
      auto source = find_mirror(document, id);
      if(source.is_nil()) {
        auto root = id;
        while(!document.get(root).m_parent.is_nil()) {
          root = document.get(root).m_parent;
        }
        if(auto state = states.find(root); state != states.end()) {
          if(auto entry = state->second->find(id);
              entry != state->second->end()) {
            source = entry->second;
          }
        }
      }
      if(!source.is_nil()) {
        sources.emplace(id, source);
      }
    }
    return sources;
  }
}

struct FormerState::State {
  FormerBounds m_bounds;
  KeptOriginals m_originals;
  bool m_is_keeping_bounds = true;

  FormerBounds* get_bounds() {
    if(!m_is_keeping_bounds) {
      return nullptr;
    }
    m_bounds.set_epoch(m_originals.m_epoch);
    return &m_bounds;
  }
};

FormerState::FormerState() = default;

FormerState::~FormerState() = default;

void FormerState::clear() {
  m_state = nullptr;
}

FormerStateMemo::FormerStateMemo(const Document& document, FormerState& state,
    bool is_keeping_bounds)
    : m_document(&document),
      m_state(&state),
      m_previous(active_memo) {
  if(!m_state->m_state) {
    m_state->m_state = std::make_unique<FormerState::State>();
  }
  m_state->m_state->m_is_keeping_bounds = is_keeping_bounds;
  active_memo = this;
}

FormerStateMemo::~FormerStateMemo() {
  active_memo = m_previous;
}

FormerState::State* FormerStateMemo::find(const Document& document) {
  for(auto memo = active_memo; memo; memo = memo->m_previous) {
    if(memo->m_document == &document) {
      return memo->m_state->m_state.get();
    }
  }
  return nullptr;
}

bool Rellu::refresh_cell_sizes(Document& document,
    const std::unordered_map<NodeId, bool>& grids,
    const TextMeasurer& measurer) {
  auto former = FormerStateMemo::find(document);
  auto kept_originals =
    make_originals(document, former ? &former->m_originals : nullptr);
  auto& originals = *kept_originals;
  auto transaction = Transaction(document, TransactionPurpose::AMEND);
  auto context = Context(&document, &transaction, &measurer, false);
  context.m_former_bounds = former ? former->get_bounds() : nullptr;
  auto resized = std::unordered_set<NodeId>();
  auto measure = [&] (const std::vector<NodeId>& ids) {
    auto fitted = std::vector<std::optional<RepeatGrid>>(ids.size());
    measure_items(context, ids.size(),
      [&] (const Context& context, std::size_t i) {
        fitted[i] = std::nullopt;
        auto node = document.find(ids[i]);
        auto group = node ? node->get_group() : nullptr;
        if(!group || !group->m_repeat_grid) {
          return;
        }
        if(auto original = get_original_cell(
            context, originals, ids[i], Following::DEEP)) {
          fitted[i] = fit_grid(context, originals, ids[i], *original);
        }
      });
    for(auto i = std::size_t(0); i != ids.size(); ++i) {
      if(resize_cells(context, ids[i], fitted[i])) {
        resized.insert(ids[i]);
      }
    }
  };
  auto arranged = std::vector<NodeId>();
  for(auto& grid : grids) {
    arranged.push_back(grid.first);
    if(grid.second) {
      resized.insert(grid.first);
    }
  }
  measure(arranged);
  if(!resized.empty()) {
    auto sources = find_linked_grids(document, grids);
    auto count = std::size_t(0);
    while(count != sources.size()) {
      count = sources.size();
      auto following = std::vector<NodeId>();
      std::erase_if(sources, [&] (const auto& entry) {
        if(!resized.contains(entry.second)) {
          return false;
        }
        following.push_back(entry.first);
        return true;
      });
      measure(following);
    }
  }
  if(!context.m_is_changed) {
    return false;
  }
  transaction.amend();
  return true;
}

bool Rellu::refresh_layouts(Document& document, const ChangeSet& changes,
    const LayoutOptions& options) {
  auto stacks = std::unordered_set<NodeId>();
  auto grids = std::unordered_map<NodeId, bool>();
  return refresh_layouts(document, changes, options, stacks, grids);
}

namespace {
  struct ShownLayout {
    Node m_reference;
    Node m_group;
    std::vector<std::optional<double>> m_margins;
    std::vector<std::optional<double>> m_shown_margins;
  };

  std::vector<std::optional<double>> get_child_margins(
      const Document& document, const Node& node) {
    auto margins = std::vector<std::optional<double>>();
    for(auto& child : node.m_children) {
      margins.push_back(document.get(child).m_header.m_stack_margin);
    }
    return margins;
  }

  IdSet find_edited(const Document& document, const ChangeSet& changes) {
    auto edited = IdSet();
    edited.reserve(changes.m_inserted.size() + changes.m_moved.size() +
      changes.m_modified.size());
    auto ancestors = IdSet();
    auto add = [&] (const NodeId& id) {
      edited.insert(id);
      auto node = document.find(id);
      while(node && !node->m_parent.is_nil() &&
          ancestors.insert(node->m_parent)) {
        node = document.find(node->m_parent);
      }
    };
    for(auto& id : changes.m_inserted) {
      add(id);
    }
    for(auto& id : changes.m_moved) {
      add(id);
    }
    for(auto& change : changes.m_modified) {
      add(change.m_id);
    }
    ancestors.for_each([&] (const auto& id) {
      edited.insert(id);
    });
    return edited;
  }

  bool is_same(const Document& document, const Node& original) {
    auto node = document.find(original.get_id());
    return node && node->m_header == original.m_header &&
      node->m_payload == original.m_payload &&
      node->m_children == original.m_children;
  }

  void restore_references(
      Document& document, const std::vector<ShownLayout>& shown) {
    auto transaction = Transaction(document, TransactionPurpose::AMEND);
    auto kept = std::vector<const ShownLayout*>();
    for(auto& layout : shown) {
      if(is_same(document, layout.m_group) &&
          get_child_margins(document, layout.m_group) ==
            layout.m_shown_margins) {
        kept.push_back(&layout);
      }
    }
    for(auto& layout : kept) {
      for(auto i = std::size_t(0); i != layout->m_margins.size(); ++i) {
        auto header = document.get(layout->m_group.m_children[i]).m_header;
        if(header.m_stack_margin != layout->m_margins[i]) {
          header.m_stack_margin = layout->m_margins[i];
          transaction.replace_header(std::move(header));
        }
      }
      auto header = layout->m_reference.m_header;
      if(auto parent = document.find(layout->m_group.m_parent);
          parent && parent->get_group() && parent->get_group()->m_stack) {
        header.m_stack_margin = std::nullopt;
      }
      transaction.replace_node(
        std::move(header), layout->m_reference.m_payload);
    }
    if(!kept.empty()) {
      transaction.amend();
    }
  }

  bool refresh_layouts(Document& document, const ChangeSet& changes,
      const LayoutOptions& options, std::unordered_set<NodeId>& stacks,
      std::unordered_map<NodeId, bool>& grids,
      const std::vector<NodeId>& cleared, const Analysis& analysis) {
    if(analysis.m_entries.empty() && cleared.empty()) {
      return false;
    }
    auto groups = LayoutOrder(document, analysis).get_groups();
    auto former = FormerStateMemo::find(document);
    auto kept_originals =
      make_originals(document, former ? &former->m_originals : nullptr);
    auto& originals = *kept_originals;
    auto floating = std::unordered_set<NodeId>(
      options.m_floating.begin(), options.m_floating.end());
    auto followed = find_followed_components(document, originals, options);
    auto edited = FollowedComponents(options.m_components);
    add_trees(document, edited);
    edited.m_has_mains = true;
    auto transaction = Transaction(document, TransactionPurpose::AMEND);
    auto context = Context(&document, &transaction, &options.m_measurer, false);
    context.m_components = &options.m_components;
    context.m_grids = &grids;
    context.m_restructured = &options.m_restructured;
    context.m_former_bounds = former ? former->get_bounds() : nullptr;
    auto sources = EditedSources(document, options.m_edited);
    try {
      for(auto& id : cleared) {
        auto margin = has_own_margin(document, id) ?
          get_original_margin(context, originals, id) : std::nullopt;
        auto header = document.get(id).m_header;
        if(header.m_stack_margin != margin) {
          header.m_stack_margin = margin;
          transaction.replace_header(std::move(header));
          context.m_is_changed = true;
        }
      }
      auto baselines = std::unordered_map<NodeId, Baseline>();
      auto shifted = std::vector<NodeId>();
      auto cells = std::unordered_map<NodeId, OriginalCell>();
      auto kept = std::vector<NodeId>();
      for(auto& id : groups) {
        auto node = document.find(id);
        if(!node || !node->get_group()) {
          continue;
        }
        auto& payload = *node->get_group();
        if(payload.m_repeat_grid) {
          auto& entry = analysis.m_entries.at(id);
          if(!entry.m_is_changed || !needs_original_cell(
              context, originals, *node, entry.m_is_measured)) {
            continue;
          }
          if(auto cell = get_original_cell(context, originals, id)) {
            cells.emplace(id, *cell);
          }
          continue;
        }
        auto mask = ChangeMask::NONE;
        if(auto entry = analysis.m_masks.find(id);
            entry != analysis.m_masks.end()) {
          mask = entry->second;
        }
        if(!is_set(mask, ChangeMask::ROLES) &&
            !is_new_layout(context, originals, id, payload)) {
          kept.push_back(id);
        }
      }
      auto holders = std::unordered_set<NodeId>();
      if(!edited.m_components.empty()) {
        for(auto& id : kept) {
          auto& node = document.get(id);
          if(node.get_group()->m_stack &&
              !is_followed_stack(document, edited, id)) {
            for(auto& child : node.m_children) {
              if(holds_followed_copy(document, edited, child, 0)) {
                holders.insert(child);
              }
            }
          }
        }
      }
      auto measured = std::vector<std::optional<Baseline>>(kept.size());
      measure_items(context, kept.size(),
        [&] (const Context& context, std::size_t i) {
          measured[i] = make_baseline(context, originals, kept[i],
            options.m_padded.contains(kept[i]), holders);
        });
      for(auto i = std::size_t(0); i != kept.size(); ++i) {
        if(measured[i]) {
          baselines.emplace(kept[i], std::move(*measured[i]));
        }
      }
      auto is_inserting =
        is_inserting_into_cells(document, changes, analysis);
      for(auto& id : groups) {
        auto& entry = analysis.m_entries.at(id);
        if(entry.m_reshaped.empty() &&
            is_recloned(document, options.m_recloned, id)) {
          continue;
        }
        auto is_dropped = refresh_background(
          context, analysis, originals, id, entry.m_is_changed);
        auto node = document.find(id);
        if(!node || !node->get_group()) {
          continue;
        }
        if(is_dropped && node->get_group()->m_padding) {
          baselines.erase(id);
        }
        auto& payload = *node->get_group();
        auto baseline = baselines.find(id);
        if(payload.m_repeat_grid) {
          auto original = std::optional<OriginalCell>();
          if(auto cell = cells.find(id); cell != cells.end()) {
            original = cell->second;
          }
          if(!entry.m_cells.empty() &&
              !(is_inserting && is_mirrored(context, id))) {
            auto& children = node->m_children;
            auto source = std::find_first_of(children.begin(), children.end(),
              entry.m_cells.begin(), entry.m_cells.end());
            if(source != children.end()) {
              synchronize_grids(context, analysis, originals, id, *source);
            }
          }
          if(entry.m_is_changed) {
            arrange_grid(
              context, originals, id, entry.m_is_measured, original);
          }
        } else if(payload.m_stack &&
            (entry.m_is_changed || entry.m_is_copied)) {
          if(entry.m_is_changed) {
            stacks.insert(id);
          }
          auto plan = StackPlan();
          plan.m_is_copied = !entry.m_is_changed;
          auto is_reordered = entry.m_is_changed &&
            follow_order(context, originals, id);
          auto is_hidden = false;
          if(!is_new_layout(context, originals, id, payload)) {
            is_hidden = entry.m_is_changed && !is_shown(document, id) &&
              !is_hidden_spacing_followed(context, originals, id);
            if(baseline != baselines.end()) {
              plan.m_baseline = baseline->second;
            }
            plan.m_margins = make_margin_plan(context, originals, id);
            plan.m_shift = get_emptied_shift(
              context, originals, id, payload.m_stack->m_orientation);
            plan.m_kept = find_vacated_item(context, originals, id);
            for(auto& shifted_stack : shifted) {
              auto holder = document.find(shifted_stack);
              for(auto depth = 0; holder && holder->m_parent != id &&
                  depth != MAXIMUM_DEPTH; ++depth) {
                holder = document.find(holder->m_parent);
              }
              if(holder) {
                plan.m_frozen.insert(holder->get_id());
              }
            }
            if(!is_reordered && !has_arrival(analysis, *node)) {
              for(auto& item : entry.m_translated) {
                if(!entry.m_reshaped.contains(item)) {
                  plan.m_moved.insert(item);
                }
              }
            }
            if(!followed.m_components.empty() && !is_shown(document, id) &&
                !is_followed_stack(document, followed, id)) {
              for(auto& child : node->m_children) {
                if(holds_followed_copy(document, followed, child, 0)) {
                  plan.m_frozen.insert(child);
                }
              }
            }
            if(plan.m_baseline && !edited.m_components.empty() &&
                !is_followed_stack(document, edited, id)) {
              plan.m_followed =
                find_followed_items(context, edited, id, *plan.m_baseline);
            }
            for(auto& child : node->m_children) {
              if(!floating.contains(child)) {
                continue;
              }
              plan.m_is_detached = options.m_is_detached;
              if(options.m_is_released) {
                plan.m_released.insert(child);
              } else {
                plan.m_floating.insert(child);
              }
              plan.m_moved.insert(child);
            }
          }
          if(is_hidden) {
            plan.m_is_copied = true;
            plan.m_moved.clear();
          }
          plan.m_has_lead = !plan.m_baseline;
          arrange_stack(context, id, plan);
          if(is_hidden) {
            keep_places(context, originals, options, sources, entry, id,
              plan.m_baseline ? &*plan.m_baseline : nullptr);
          } else if(plan.m_shift != 0) {
            shifted.push_back(id);
          }
        } else if(payload.m_padding && entry.m_is_changed) {
          if(is_background_edited(context, originals, options, id)) {
            derive_padding(context, id);
          } else if(!follow_main_padding(
              context, originals, options, sources, id) &&
              !is_rotation_followed(context, originals, options, id)) {
            arrange_padding(context, id,
              baseline != baselines.end() ? &baseline->second : nullptr);
          }
        }
      }
    } catch(const std::exception&) {
      return false;
    }
    if(!context.m_is_changed) {
      return false;
    }
    transaction.amend();
    return true;
  }
}

bool Rellu::refresh_layouts(Document& document, const ChangeSet& changes,
    const LayoutOptions& options, std::unordered_set<NodeId>& stacks,
    std::unordered_map<NodeId, bool>& grids) {
  if(changes.m_inserted.empty() && changes.m_moved.empty() &&
      changes.m_modified.empty()) {
    return false;
  }
  auto shown = std::vector<ShownLayout>();
  auto cleared = find_cleared_margins(document, changes, options.m_kept);
  auto analysis = analyze(document, changes, options);
  if(!analysis.m_references.empty()) {
    auto edited = std::optional<IdSet>();
    auto is_edited = [&] (const NodeId& id) {
      if(!edited) {
        edited = find_edited(document, changes);
      }
      return edited->contains(id);
    };
    auto transaction = Transaction(document, TransactionPurpose::AMEND);
    for(auto& id : analysis.m_references) {
      auto original = document.get(id);
      auto reference = original.get_reference();
      if(reference && reference->m_has_children) {
        auto resolution = resolve_reference(document.get_nodes(), id);
        if(resolution && !is_edited(resolution->m_source) &&
            !is_edited(reference->m_source)) {
          shown.push_back(ShownLayout(original, original,
            get_child_margins(document, original), {}));
        }
      }
      materialize_reference(document, transaction, id);
    }
    for(auto& layout : shown) {
      layout.m_group = document.get(layout.m_reference.get_id());
      layout.m_shown_margins = get_child_margins(document, layout.m_group);
    }
    transaction.amend();
    analysis = analyze(document, changes, options);
  }
  auto is_changed =
    refresh_layouts(
      document, changes, options, stacks, grids, cleared, analysis);
  restore_references(document, shown);
  return is_changed;
}
