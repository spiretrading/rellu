#include <algorithm>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/History.hpp"
#include "Rellu/Commands/ResponsiveResize.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Model/IdSet.hpp"
#include "Rellu/Model/Transaction.hpp"

using namespace Rellu;

namespace {
  const auto MAXIMUM_DEPTH = 8;

  bool is_in_main_or_grid(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    auto payload = node ? node->get_group() : nullptr;
    auto is_padded = payload && payload->m_padding && !payload->m_stack;
    for(; node; node = document.find(node->m_parent)) {
      if(auto role = get_instance_role(*node); role && role->m_is_main) {
        return true;
      } else if(auto group = node->get_group();
          !is_padded && group && group->m_repeat_grid) {
        return true;
      }
    }
    return false;
  }

  bool has_own_cells(const Document& document, const Node& grid) {
    for(auto node = &grid; node; node = document.find(node->m_parent)) {
      auto role = get_instance_role(*node);
      if(role && std::ranges::any_of(role->m_overrides.m_added,
          [&] (const auto& id) {
            auto layer = document.find(id);
            return layer && layer->m_parent == grid.get_id();
          })) {
        return true;
      }
    }
    return false;
  }

  void keep_changes_beside_own_cells(
      const Document& document, ChangeSet& changes) {
    auto grids = std::unordered_map<NodeId, bool>();
    auto is_apart = [&] (const NodeId& id) {
      auto node = document.find(id);
      while(node && !node->m_parent.is_nil()) {
        node = document.find(node->m_parent);
        auto group = node ? node->get_group() : nullptr;
        if(!group || !group->m_repeat_grid) {
          continue;
        }
        auto [entry, is_added] = grids.try_emplace(node->get_id(), false);
        if(is_added) {
          entry->second = has_own_cells(document, *node);
        }
        if(entry->second) {
          return false;
        }
      }
      return true;
    };
    std::erase_if(changes.m_inserted, is_apart);
    std::erase_if(changes.m_moved, is_apart);
    std::erase_if(changes.m_modified, [&] (const auto& change) {
      return is_apart(change.m_id);
    });
  }

  void add_restructured_cells(const Document& document,
      const ChangeSet& changes, std::unordered_set<NodeId>& cells) {
    auto add = [&] (const NodeId& id) {
      auto node = document.find(id);
      while(node && !node->m_parent.is_nil()) {
        auto parent = document.find(node->m_parent);
        auto group = parent ? parent->get_group() : nullptr;
        if(group && group->m_repeat_grid) {
          cells.insert(node->get_id());
        }
        node = parent;
      }
    };
    std::ranges::for_each(changes.m_inserted, add);
    std::ranges::for_each(changes.m_moved, add);
    for(auto& change : changes.m_modified) {
      if(is_set(change.m_mask, ChangeMask::CHILDREN)) {
        add(change.m_id);
      }
    }
  }

  class Guard {
    public:
      explicit Guard(bool& flag)
          : m_flag(&flag),
            m_previous(flag) {
        flag = true;
      }

      ~Guard() {
        *m_flag = m_previous;
      }

    private:
      bool* m_flag;
      bool m_previous;

      Guard(const Guard&) = delete;
      Guard& operator =(const Guard&) = delete;
  };

  void append(ChangeSet& changes, const ChangeSet& addition) {
    changes.m_inserted.insert(changes.m_inserted.end(),
      addition.m_inserted.begin(), addition.m_inserted.end());
    changes.m_removed.insert(changes.m_removed.end(),
      addition.m_removed.begin(), addition.m_removed.end());
    changes.m_moved.insert(changes.m_moved.end(), addition.m_moved.begin(),
      addition.m_moved.end());
    changes.m_modified.insert(changes.m_modified.end(),
      addition.m_modified.begin(), addition.m_modified.end());
  }

  void add_state_copies(const Document& document, const ComponentId& component,
      const std::vector<NodeId>& inserted, std::unordered_set<NodeId>& known,
      std::vector<NodeId>& nodes) {
    auto entry = document.get_resources().m_components.find(component);
    if(entry == document.get_resources().m_components.end()) {
      return;
    }
    for(auto& state : entry->second.m_states) {
      for(auto& id : inserted) {
        auto source = state.m_sync_map.find(id);
        if(source != state.m_sync_map.end() &&
            known.contains(source->second) && known.insert(id).second) {
          nodes.push_back(id);
        }
      }
    }
  }

  void add_counterparts(const Document& document,
      const std::vector<NodeId>& inserted, std::vector<NodeId>& nodes) {
    auto known = std::unordered_set<NodeId>(nodes.begin(), nodes.end());
    auto components = std::unordered_set<ComponentId>();
    for(auto i = std::size_t(0); i != nodes.size(); ++i) {
      auto id = nodes[i];
      auto node = document.find(id);
      auto scope = node ? find_instance(document, node->m_parent) : NodeId();
      while(!scope.is_nil()) {
        auto& instance = document.get(scope);
        auto& sources = get_instance_role(instance)->m_sync_map;
        if(auto source = sources.find(id); source != sources.end() &&
            document.find(source->second) &&
            known.insert(source->second).second) {
          nodes.push_back(source->second);
          components.insert(get_instance_role(instance)->m_component);
        }
        scope = find_instance(document, instance.m_parent);
      }
    }
    for(auto& component : components) {
      add_state_copies(document, component, inserted, known, nodes);
    }
  }

  std::vector<NodeId> remove_interiors(const Document& document,
      const std::vector<NodeId>& roots, ChangeSet& changes) {
    if(roots.empty()) {
      return {};
    }
    auto interior = std::unordered_set<NodeId>();
    auto pending = std::vector<NodeId>();
    for(auto& root : roots) {
      if(auto node = document.find(root)) {
        pending.insert(
          pending.end(), node->m_children.begin(), node->m_children.end());
      }
    }
    while(!pending.empty()) {
      auto id = pending.back();
      pending.pop_back();
      auto node = document.find(id);
      if(!node || !interior.insert(id).second) {
        continue;
      }
      pending.insert(
        pending.end(), node->m_children.begin(), node->m_children.end());
    }
    auto removed = std::vector<NodeId>();
    auto inserted = std::vector<NodeId>();
    for(auto& id : changes.m_inserted) {
      if(interior.contains(id)) {
        removed.push_back(id);
      } else {
        inserted.push_back(id);
      }
    }
    changes.m_inserted = std::move(inserted);
    std::erase_if(changes.m_moved, [&] (const auto& id) {
      return interior.contains(id);
    });
    std::erase_if(changes.m_modified, [&] (const auto& change) {
      return interior.contains(change.m_id);
    });
    return removed;
  }

  void remove_placed(const Document& document,
      const std::vector<NodeId>& roots, ChangeSet& changes) {
    remove_interiors(document, roots, changes);
    auto placed = std::unordered_set<NodeId>();
    for(auto& root : roots) {
      if(auto node = document.find(root)) {
        placed.insert(root);
        placed.insert(node->m_parent);
      }
    }
    std::erase_if(changes.m_inserted, [&] (const auto& id) {
      return placed.contains(id);
    });
    std::erase_if(changes.m_modified, [&] (const auto& change) {
      return placed.contains(change.m_id);
    });
  }

  void add_arranged(const Document& document, NodeId id,
      std::unordered_set<NodeId>& groups) {
    auto parent = document.get(id).m_parent;
    auto rendered = find_rendered_node(document, parent);
    if(auto group = rendered ? rendered->get_group() : nullptr;
        group && group->m_padding && group->m_padding->m_has_background) {
      groups.insert(parent);
    }
    while(auto node = document.find(id)) {
      if(auto group = node->get_group(); group && group->m_stack) {
        groups.insert(id);
      }
      id = node->m_parent;
    }
  }

  void without_roots(ChangeSet& changes,
      const std::unordered_set<NodeId>& roots, auto refresh) {
    if(roots.empty()) {
      refresh(changes);
      return;
    }
    auto inserted = std::vector<std::pair<std::size_t, NodeId>>();
    for(auto i = std::size_t(0); i != changes.m_inserted.size(); ++i) {
      if(roots.contains(changes.m_inserted[i])) {
        inserted.emplace_back(i, changes.m_inserted[i]);
      }
    }
    auto modified = std::vector<std::pair<std::size_t, NodeChange>>();
    for(auto i = std::size_t(0); i != changes.m_modified.size(); ++i) {
      if(roots.contains(changes.m_modified[i].m_id)) {
        modified.emplace_back(i, changes.m_modified[i]);
      }
    }
    std::erase_if(changes.m_inserted, [&] (const auto& id) {
      return roots.contains(id);
    });
    std::erase_if(changes.m_modified, [&] (const auto& change) {
      return roots.contains(change.m_id);
    });
    refresh(changes);
    for(auto& entry : inserted) {
      changes.m_inserted.insert(
        changes.m_inserted.begin() + entry.first, entry.second);
    }
    for(auto& entry : modified) {
      changes.m_modified.insert(
        changes.m_modified.begin() + entry.first, entry.second);
    }
  }
}

History::History(Document& document)
    : m_document(&document),
      m_clean(0),
      m_base(document.get_undo_count()),
      m_external(0),
      m_is_open(false),
      m_is_applying(false),
      m_is_recording(false),
      m_measurer(estimate_text_bounds),
      m_hold(0) {
  m_layout.m_measurer = [this] (const Text& text) {
    return measure(text);
  };
  m_subscription = document.subscribe([this] (const auto& changes) {
    on_change(changes);
  });
}

Document& History::get_document() const {
  return *m_document;
}

void History::set_compound_filter(CompoundFilter filter) {
  m_filter = std::move(filter);
}

void History::set_text_measurer(TextMeasurer measurer) {
  m_measurer = std::move(measurer);
  forget_measurements();
  m_bounds_cache.clear();
  m_former_state.clear();
}

void History::set_text_outliner(TextOutliner outliner) {
  m_outliner = std::move(outliner);
}

void History::set_pointer(std::optional<Point> pointer) {
  m_pointer = pointer;
}

void History::set_settle_provider(SettleProvider provider) {
  m_settle_provider = std::move(provider);
}

void History::set_settle_observer(SettleObserver observer) {
  m_settle_observer = std::move(observer);
}

void History::set_settle_exemption(SettleExemption exemption) {
  m_settle_exemption = std::move(exemption);
}

void History::hold_settling() {
  if(m_settle_hold) {
    return;
  }
  synchronize();
  m_settle_hold = get_depth();
  m_pending.clear();
  m_pending_layouts.clear();
  m_pending_inserts.clear();
  m_pending_sizes.clear();
  m_pending_moves.clear();
  m_held_inserts.clear();
  m_held_sizes.clear();
  m_held_moves.clear();
}

void History::release_settling() {
  if(!m_settle_hold) {
    return;
  }
  auto hold = *std::exchange(m_settle_hold, std::nullopt);
  auto nodes = std::exchange(m_pending, std::vector<NodeId>());
  auto layouts = std::exchange(m_pending_layouts, {});
  synchronize();
  auto is_extended = get_depth() > hold;
  auto is_merged = get_depth() == hold && m_redo.empty() &&
    !(m_pending_inserts.empty() && m_pending_sizes.empty() &&
      m_pending_moves.empty());
  if(m_document->get_undo_count() != get_depth() ||
      !is_extended && !is_merged) {
    return;
  }
  std::erase_if(nodes, [&] (const auto& id) {
    return !m_document->find(id);
  });
  {
    auto guard = Guard(m_is_applying);
    auto recording = Guard(m_is_recording);
    forget_measurements();
    auto memo = BoundsMemo(*m_document, m_bounds_cache, m_layout.m_measurer);
    auto instances = InstanceMemo(*m_document, m_instance_index);
    release_sizes();
    if(is_extended && m_document->get_undo_count() == get_depth()) {
      finish(std::vector<NodeId>(layouts.begin(), layouts.end()));
      measure_grids();
      settle(std::move(nodes));
    }
    m_changes = ChangeSet();
  }
  if(m_document->get_undo_count() < get_depth()) {
    m_undo.pop_back();
    m_is_open = false;
  }
  m_signal();
}

void History::hold_layout(std::vector<NodeId> nodes, bool is_detached) {
  synchronize();
  m_layout.m_floating = std::move(nodes);
  m_layout.m_is_detached = is_detached;
  m_hold = get_depth();
  if(is_detached && m_hold != 0) {
    --m_hold;
  }
}

void History::release_layout() {
  auto nodes = std::exchange(m_layout.m_floating, std::vector<NodeId>());
  auto is_detached = std::exchange(m_layout.m_is_detached, false);
  if(nodes.empty()) {
    return;
  }
  synchronize();
  if(get_depth() <= m_hold ||
      m_document->get_undo_count() != get_depth()) {
    return;
  }
  auto changes = ChangeSet();
  for(auto& id : nodes) {
    if(m_document->find(id)) {
      changes.m_modified.push_back(NodeChange(id, ChangeMask::TRANSFORM));
    }
  }
  {
    auto guard = Guard(m_is_applying);
    auto recording = Guard(m_is_recording);
    forget_measurements();
    auto memo = BoundsMemo(*m_document, m_bounds_cache, m_layout.m_measurer);
    auto instances = InstanceMemo(*m_document, m_instance_index);
    auto options = m_layout;
    options.m_floating = nodes;
    options.m_is_detached = is_detached;
    options.m_is_released = true;
    auto stacks = std::unordered_set<NodeId>();
    if(refresh_layouts(*m_document, changes, options, stacks, m_grids)) {
      refresh_compounds(*m_document,
        std::exchange(m_changes, ChangeSet()), m_filter, m_outliner);
    }
    measure_grids();
    m_changes = ChangeSet();
  }
  if(m_document->get_undo_count() < get_depth()) {
    m_undo.pop_back();
    m_is_open = false;
  }
  m_signal();
}

const Command* History::execute(std::unique_ptr<Command> command) {
  synchronize();
  if(m_settle_hold && get_depth() == *m_settle_hold) {
    m_held_inserts = m_pending_inserts;
    m_held_sizes = m_pending_sizes;
    m_held_moves = m_pending_moves;
  }
  auto is_changed = [&] {
    auto guard = Guard(m_is_applying);
    auto transaction = Transaction(*m_document);
    command->apply(*m_document, transaction);
    record_added_constraints(
      *m_document, transaction, m_layout.m_measurer);
    auto recording = Guard(m_is_recording);
    return transaction.commit();
  }();
  if(!is_changed) {
    m_changes = ChangeSet();
    synchronize();
    return nullptr;
  }
  m_kept = command->get_kept_interiors();
  m_placed = command->get_placed();
  auto mains = command->get_unedited_mains();
  m_unedited_mains.insert(mains.begin(), mains.end());
  auto edited = command->get_edited();
  m_layout.m_edited.insert(edited.begin(), edited.end());
  auto is_settled = refresh(false);
  m_layout.m_edited.clear();
  if(m_document->get_undo_count() <= get_depth()) {
    synchronize();
    return nullptr;
  }
  auto label = command->get_label();
  auto result = command.get();
  push(Step(std::move(label), std::move(command), std::any()));
  m_is_open = !is_settled;
  m_signal();
  synchronize();
  return result;
}

const Command* History::merge(std::unique_ptr<Command> command) {
  synchronize();
  if(!m_is_open || m_undo.empty() || !m_undo.back().m_command ||
      !m_undo.back().m_command->merge(*command)) {
    return execute(std::move(command));
  }
  auto is_recorded = [&] {
    auto guard = Guard(m_is_applying);
    try {
      auto transaction = Transaction(
        *m_document, TransactionPurpose::AMEND);
      command->apply(*m_document, transaction);
      record_added_constraints(
        *m_document, transaction, m_layout.m_measurer);
      auto recording = Guard(m_is_recording);
      return transaction.amend();
    } catch(...) {
      m_is_open = false;
      throw;
    }
  }();
  auto is_settled = false;
  if(is_recorded) {
    auto edited = command->get_edited();
    m_layout.m_edited.insert(edited.begin(), edited.end());
    is_settled = refresh(true);
    m_layout.m_edited.clear();
    is_recorded = m_document->get_undo_count() == get_depth();
  } else {
    m_changes = ChangeSet();
  }
  if(m_clean == m_undo.size()) {
    m_clean = std::nullopt;
  }
  auto result = static_cast<const Command*>(nullptr);
  if(is_recorded) {
    auto& step = m_undo.back();
    step.m_label = step.m_command->get_label();
    result = step.m_command.get();
    if(is_settled) {
      m_is_open = false;
    }
  } else {
    m_undo.pop_back();
    m_is_open = false;
    if(m_settle_hold && get_depth() <= *m_settle_hold) {
      m_pending_inserts = m_held_inserts;
      m_pending_sizes = m_held_sizes;
      m_pending_moves = m_held_moves;
    }
  }
  m_signal();
  synchronize();
  return result;
}

void History::record(std::string label, std::function<void ()> revert,
    std::function<void ()> reapply) {
  synchronize();
  auto step = Step(std::move(label), nullptr, std::any());
  step.m_is_external = true;
  step.m_revert = std::move(revert);
  step.m_reapply = std::move(reapply);
  push(std::move(step));
  ++m_external;
  m_is_open = false;
  m_signal();
}

bool History::attach(
    std::function<void ()> revert, std::function<void ()> reapply) {
  synchronize();
  if(m_undo.empty()) {
    return false;
  }
  auto& step = m_undo.back();
  step.m_revert = [first = std::move(revert),
      second = std::move(step.m_revert)] {
    if(first) {
      first();
    }
    if(second) {
      second();
    }
  };
  step.m_reapply = [first = std::move(step.m_reapply),
      second = std::move(reapply)] {
    if(first) {
      first();
    }
    if(second) {
      second();
    }
  };
  return true;
}

void History::seal() {
  m_is_open = false;
}

bool History::can_undo() const {
  return !m_undo.empty();
}

bool History::can_redo() const {
  return !m_redo.empty();
}

std::size_t History::get_undo_count() const {
  return m_undo.size();
}

std::size_t History::get_redo_count() const {
  return m_redo.size();
}

std::string History::get_undo_label() const {
  if(m_undo.empty()) {
    return std::string();
  }
  return m_undo.back().m_label;
}

std::string History::get_redo_label() const {
  if(m_redo.empty()) {
    return std::string();
  }
  return m_redo.back().m_label;
}

std::any* History::get_undo_annotation() {
  if(m_undo.empty()) {
    return nullptr;
  }
  return &m_undo.back().m_annotation;
}

std::any* History::get_redo_annotation() {
  if(m_redo.empty()) {
    return nullptr;
  }
  return &m_redo.back().m_annotation;
}

bool History::undo() {
  synchronize();
  if(m_undo.empty()) {
    return false;
  }
  if(m_undo.back().m_is_external) {
    --m_external;
    if(m_undo.back().m_revert) {
      m_undo.back().m_revert();
    }
  } else {
    {
      auto guard = Guard(m_is_applying);
      m_document->undo();
    }
    if(m_undo.back().m_revert) {
      m_undo.back().m_revert();
    }
  }
  m_redo.push_back(std::move(m_undo.back()));
  m_undo.pop_back();
  m_is_open = false;
  m_signal();
  return true;
}

bool History::redo() {
  synchronize();
  if(m_redo.empty()) {
    return false;
  }
  if(m_redo.back().m_is_external) {
    ++m_external;
    if(m_redo.back().m_reapply) {
      m_redo.back().m_reapply();
    }
  } else {
    {
      auto guard = Guard(m_is_applying);
      m_document->redo();
    }
    if(m_redo.back().m_reapply) {
      m_redo.back().m_reapply();
    }
  }
  m_undo.push_back(std::move(m_redo.back()));
  m_redo.pop_back();
  m_is_open = false;
  m_signal();
  return true;
}

bool History::is_dirty() const {
  return m_clean != m_undo.size();
}

void History::mark_clean() {
  if(m_clean == m_undo.size()) {
    return;
  }
  m_clean = m_undo.size();
  m_signal();
}

void History::clear() {
  auto is_clean = !is_dirty();
  m_document->clear_history();
  m_base = 0;
  m_external = 0;
  m_undo.clear();
  m_redo.clear();
  if(is_clean) {
    m_clean = 0;
  } else {
    m_clean = std::nullopt;
  }
  m_is_open = false;
  m_signal();
}

Subscription History::subscribe(std::function<void ()> observer) {
  return m_signal.subscribe(std::move(observer));
}

std::size_t History::get_depth() const {
  return m_base + m_undo.size() - m_external;
}

void History::push(Step step) {
  if(m_clean && *m_clean > m_undo.size()) {
    m_clean = std::nullopt;
  }
  m_redo.clear();
  m_undo.push_back(std::move(step));
}

void History::synchronize() {
  auto redos = std::count_if(m_redo.begin(), m_redo.end(),
    [] (const auto& step) { return !step.m_is_external; });
  if(static_cast<std::size_t>(redos) > m_document->get_redo_count()) {
    m_redo.clear();
    m_signal();
  }
  auto count = m_document->get_undo_count();
  if(get_depth() >= count) {
    return;
  }
  while(get_depth() < count) {
    push(Step(std::string(), nullptr, std::any()));
  }
  m_is_open = false;
  m_signal();
}

void History::follow_component_layouts(ChangeSet& laid_out,
    const std::unordered_set<NodeId>& stacks, const ChangeSet& changes,
    int depth) {
  m_changes = ChangeSet();
  auto inserted = laid_out.m_inserted.size();
  auto moved = laid_out.m_moved.size();
  auto modified = laid_out.m_modified.size();
  auto padded = std::unordered_set<NodeId>();
  auto fitted = std::unordered_set<NodeId>();
  if(!refresh_component_layouts(*m_document, laid_out, m_layout.m_measurer,
      m_layout.m_edited, stacks, padded, fitted) && padded.empty() &&
      fitted.empty()) {
    return;
  }
  auto pushed = ChangeSet();
  pushed.m_inserted.assign(
    laid_out.m_inserted.begin() + inserted, laid_out.m_inserted.end());
  pushed.m_moved.assign(
    laid_out.m_moved.begin() + moved, laid_out.m_moved.end());
  pushed.m_modified.assign(
    laid_out.m_modified.begin() + modified, laid_out.m_modified.end());
  keep_changes_beside_own_cells(*m_document, pushed);
  auto is_beside_own_cells = !pushed.m_inserted.empty() ||
    !pushed.m_moved.empty() || !pushed.m_modified.empty();
  if(is_beside_own_cells) {
    add_restructured_cells(*m_document, changes, m_layout.m_restructured);
    add_restructured_cells(*m_document, laid_out, m_layout.m_restructured);
  }
  for(auto& change : std::exchange(m_changes, ChangeSet()).m_modified) {
    if(is_set(change.m_mask, ChangeMask::ROLES) &&
        !is_in_main_or_grid(*m_document, change.m_id)) {
      pushed.m_modified.push_back(NodeChange(change.m_id, ChangeMask::ROLES));
      padded.erase(change.m_id);
    }
  }
  for(auto& id : padded) {
    pushed.m_modified.push_back(
      NodeChange(id, ChangeMask::CHILDREN | ChangeMask::ROLES));
  }
  for(auto& id : fitted) {
    pushed.m_modified.push_back(NodeChange(id, ChangeMask::CHILDREN));
  }
  padded.merge(fitted);
  m_layout.m_padded = std::move(padded);
  auto ignored = std::unordered_set<NodeId>();
  auto is_laid_out =
    refresh_layouts(*m_document, pushed, m_layout, ignored, m_grids);
  m_layout.m_restructured.clear();
  m_layout.m_padded.clear();
  if(is_laid_out) {
    auto again = std::exchange(m_changes, ChangeSet());
    refresh_compounds(*m_document, again, m_filter, m_outliner);
    if(is_beside_own_cells) {
      refresh_sync_maps(*m_document, again);
      if(depth != MAXIMUM_DEPTH) {
        auto previous = changes;
        append(previous, laid_out);
        follow_component_layouts(
          again, std::unordered_set<NodeId>(), previous, depth + 1);
      }
    }
    append(laid_out, again);
  }
}

bool History::refresh(bool is_merged) {
  auto changes = std::exchange(m_changes, ChangeSet());
  auto count = m_document->get_undo_count();
  auto is_reverted = [&] {
    if(m_document->get_undo_count() >= count) {
      return false;
    }
    m_changes = ChangeSet();
    return true;
  };
  auto guard = Guard(m_is_applying);
  forget_measurements();
  auto memo = BoundsMemo(*m_document, m_bounds_cache, m_layout.m_measurer);
  auto instances = InstanceMemo(*m_document, m_instance_index);
  auto former = std::optional<FormerStateMemo>();
  if(is_merged) {
    former.emplace(*m_document, m_former_state);
  } else {
    m_former_state.clear();
  }
  m_grids.clear();
  m_layout.m_recloned.clear();
  m_layout.m_components = find_edited_components(*m_document, changes);
  auto reshaped = std::unordered_set<NodeId>();
  refresh_components(*m_document, changes, m_layout.m_measurer,
    std::exchange(m_unedited_mains, std::unordered_set<NodeId>()),
    m_layout.m_recloned, reshaped);
  auto placed_groups = std::exchange(m_placed, std::vector<NodeId>());
  auto kept = std::exchange(m_kept, std::vector<NodeId>());
  auto roots = std::unordered_set<NodeId>(kept.begin(), kept.end());
  add_counterparts(*m_document, changes.m_inserted, kept);
  auto interior = remove_interiors(*m_document, kept, changes);
  m_layout.m_recloned.insert(kept.begin(), kept.end());
  m_layout.m_kept = std::unordered_set<NodeId>(kept.begin(), kept.end());
  auto with_placed = [&] (auto refresh) {
    if(placed_groups.empty()) {
      return refresh(changes);
    }
    auto remaining = changes;
    remove_placed(*m_document, placed_groups, remaining);
    return refresh(remaining);
  };
  auto recording = Guard(m_is_recording);
  if(refresh_compounds(*m_document, changes, m_filter, m_outliner)) {
    append(changes, std::exchange(m_changes, ChangeSet()));
  }
  if(is_reverted()) {
    m_layout.m_recloned.clear();
    m_layout.m_kept.clear();
    return false;
  }
  auto stacks = std::unordered_set<NodeId>();
  auto is_laid_out = with_placed([&] (const auto& changes) {
    if(reshaped.empty()) {
      return refresh_layouts(*m_document, changes, m_layout, stacks, m_grids);
    }
    auto arranged = changes;
    for(auto& id : reshaped) {
      arranged.m_modified.push_back(NodeChange(id, ChangeMask::GEOMETRY));
      add_arranged(*m_document, id, m_layout.m_padded);
    }
    auto is_arranged =
      refresh_layouts(*m_document, arranged, m_layout, stacks, m_grids);
    m_layout.m_padded.clear();
    return is_arranged;
  });
  m_layout.m_recloned.clear();
  m_layout.m_kept.clear();
  if(is_laid_out || !stacks.empty()) {
    auto laid_out = std::exchange(m_changes, ChangeSet());
    if(is_reverted()) {
      return false;
    }
    refresh_compounds(*m_document, laid_out, m_filter, m_outliner);
    follow_component_layouts(laid_out, stacks, changes);
    append(changes, laid_out);
  }
  m_changes = ChangeSet();
  if(is_reverted()) {
    return false;
  }
  auto trees = roots;
  std::erase_if(trees, [&] (const auto& id) {
    auto node = m_document->find(id);
    return node && !node->m_parent.is_nil();
  });
  auto is_resized = false;
  without_roots(changes, trees, [&] (auto& changes) {
    is_resized = refresh_resized_instances(
      *m_document, changes, m_layout.m_measurer, m_layout.m_edited, is_merged);
  });
  if(is_resized) {
    auto placed = std::exchange(m_changes, ChangeSet());
    if(is_reverted()) {
      return false;
    }
    for(auto& change : placed.m_modified) {
      if(is_set(change.m_mask, ChangeMask::TRANSFORM)) {
        change.m_mask |= ChangeMask::GEOMETRY;
      }
    }
    refresh_compounds(*m_document, placed, m_filter, m_outliner);
    stacks.clear();
    if(refresh_layouts(*m_document, placed, m_layout, stacks, m_grids)) {
      auto laid_out = std::exchange(m_changes, ChangeSet());
      if(is_reverted()) {
        return false;
      }
      refresh_compounds(*m_document, laid_out, m_filter, m_outliner);
      follow_component_layouts(laid_out, stacks, changes);
      append(changes, laid_out);
    }
    m_changes = ChangeSet();
    if(is_reverted()) {
      return false;
    }
  }
  if(interior.empty()) {
    refresh_mask_ids(*m_document, changes);
  } else {
    auto masked = changes;
    masked.m_inserted.insert(
      masked.m_inserted.end(), interior.begin(), interior.end());
    refresh_mask_ids(*m_document, masked);
  }
  m_changes = ChangeSet();
  if(is_reverted()) {
    return false;
  }
  without_roots(changes, roots, [&] (auto& changes) {
    if(m_settle_hold) {
      hold_sizes(changes);
    } else {
      refresh_component_sizes(*m_document, changes, m_layout.m_measurer);
      m_changes = ChangeSet();
    }
  });
  if(!m_settle_hold && is_reverted()) {
    return false;
  }
  auto layouts = with_placed([&] (const auto& changes) {
    return get_changed_layouts(*m_document, changes);
  });
  auto nodes = get_settled_nodes(*m_document, changes);
  if(m_settle_hold) {
    measure_grids();
    m_pending_layouts.insert(layouts.begin(), layouts.end());
    auto pending = IdSet(m_pending.begin(), m_pending.end());
    for(auto& id : nodes) {
      if(pending.insert(id)) {
        m_pending.push_back(id);
      }
    }
    return false;
  }
  finish(layouts);
  measure_grids();
  if(is_reverted()) {
    return false;
  }
  auto is_settled = settle(std::move(nodes));
  m_changes = ChangeSet();
  return is_settled;
}

Rect History::measure(const Text& text) {
  auto lock = std::lock_guard(m_measured_mutex);
  auto& entries =
    m_measured[std::hash<std::u16string_view>()(*text.m_content)];
  for(auto& entry : entries) {
    if(entry.first == text) {
      return entry.second;
    }
  }
  auto bounds = m_measurer(text);
  entries.emplace_back(text, bounds);
  return bounds;
}

void History::forget_measurements() {
  auto lock = std::lock_guard(m_measured_mutex);
  m_measured.clear();
}

void History::hold_sizes(const ChangeSet& changes) {
  m_pending_moves.insert(changes.m_moved.begin(), changes.m_moved.end());
  m_pending_inserts.insert(
    changes.m_inserted.begin(), changes.m_inserted.end());
  for(auto& change : changes.m_modified) {
    m_pending_sizes[change.m_id] |= change.m_mask;
  }
}

void History::release_sizes() {
  auto inserts = std::exchange(m_pending_inserts, {});
  auto sizes = std::exchange(m_pending_sizes, {});
  auto moves = std::exchange(m_pending_moves, {});
  auto changes = ChangeSet();
  changes.m_inserted.assign(inserts.begin(), inserts.end());
  for(auto& size : sizes) {
    changes.m_modified.push_back(NodeChange(size.first, size.second));
  }
  changes.m_moved.assign(moves.begin(), moves.end());
  refresh_component_sizes(*m_document, changes, m_layout.m_measurer);
}

void History::finish(const std::vector<NodeId>& layouts) {
  m_changes = ChangeSet();
  if(layouts.empty() || !refresh_backgrounds(
      *m_document, layouts, m_layout.m_measurer)) {
    return;
  }
  auto changes = std::exchange(m_changes, ChangeSet());
  auto stacks = std::unordered_set<NodeId>();
  if(refresh_layouts(*m_document, changes, m_layout, stacks, m_grids)) {
    append(changes, std::exchange(m_changes, ChangeSet()));
  }
  auto padded = std::unordered_set<NodeId>();
  auto fitted = std::unordered_set<NodeId>();
  refresh_component_layouts(*m_document, changes, m_layout.m_measurer,
    m_layout.m_edited, stacks, padded, fitted);
  refresh_component_sizes(*m_document, changes, m_layout.m_measurer);
  m_changes = ChangeSet();
}

void History::measure_grids() {
  auto grids = std::exchange(m_grids, {});
  if(!grids.empty()) {
    refresh_cell_sizes(*m_document, grids, m_layout.m_measurer);
    m_changes = ChangeSet();
  }
}

bool History::settle(std::vector<NodeId> nodes) {
  if(m_settle_provider) {
    auto known = std::unordered_set<NodeId>(nodes.begin(), nodes.end());
    for(auto& id : m_settle_provider()) {
      if(m_document->find(id) && known.insert(id).second) {
        nodes.push_back(id);
      }
    }
  }
  if(nodes.empty()) {
    return false;
  }
  auto transaction = Transaction(*m_document, TransactionPurpose::AMEND);
  auto moved = settle_nodes(*m_document, transaction, nodes, m_pointer,
    m_layout.m_measurer, m_settle_exemption);
  if(moved.empty()) {
    return false;
  }
  transaction.amend();
  if(m_settle_observer) {
    m_settle_observer(moved);
  }
  return true;
}

void History::on_change(const ChangeSet& changes) {
  if(m_is_recording) {
    m_changes = changes;
  }
  if(!m_is_applying) {
    synchronize();
  }
}
