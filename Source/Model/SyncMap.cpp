#include <algorithm>
#include <atomic>
#include <stdexcept>
#include "Rellu/Model/SyncMap.hpp"

using namespace Rellu;

namespace {
  constexpr auto SPARE_CAPACITY = std::size_t(4);
}

SyncMap::SyncMap(const std::map<NodeId, NodeId>& entries) {
  for(auto& entry : entries) {
    emplace(entry.first, entry.second);
  }
}

SyncMap::Iterator SyncMap::begin() const {
  return get_iterator(0, 0);
}

SyncMap::Iterator SyncMap::end() const {
  return get_iterator(m_data ? m_data->m_parts.size() : 0, 0);
}

bool SyncMap::empty() const {
  return size() == 0;
}

std::size_t SyncMap::size() const {
  return m_data ? m_data->m_size : 0;
}

SyncMap::Iterator SyncMap::find(const NodeId& id) const {
  auto [part, index] = locate(id);
  if(!m_data || part == m_data->m_parts.size()) {
    return end();
  }
  auto& chunk = *m_data->m_parts[part].m_chunk;
  if(index == chunk.size() || chunk[index].first != id) {
    return end();
  }
  return get_iterator(part, index);
}

bool SyncMap::contains(const NodeId& id) const {
  return find(id) != end();
}

const NodeId& SyncMap::at(const NodeId& id) const {
  auto entry = find(id);
  if(entry == end()) {
    throw std::out_of_range("Unknown layer: " + to_string(id));
  }
  return entry->second;
}

std::pair<SyncMap::Iterator, bool> SyncMap::emplace(
    const NodeId& id, const NodeId& source) {
  return insert(id, source, false);
}

std::pair<SyncMap::Iterator, bool> SyncMap::insert_or_assign(
    const NodeId& id, const NodeId& source) {
  return insert(id, source, true);
}

std::size_t SyncMap::erase(const NodeId& id) {
  if(!contains(id)) {
    return 0;
  }
  auto [part, index] = locate(id);
  auto& chunk = edit(part);
  chunk.erase(chunk.begin() + index);
  --m_data->m_size;
  if(chunk.empty()) {
    m_data->m_parts.erase(m_data->m_parts.begin() + part);
  } else {
    m_data->m_parts[part].m_first = chunk.front().first;
  }
  return 1;
}

void SyncMap::clear() {
  m_data = nullptr;
}

SyncMap& SyncMap::operator =(const std::map<NodeId, NodeId>& entries) {
  return *this = SyncMap(entries);
}

bool SyncMap::operator ==(const SyncMap& map) const {
  if(size() != map.size()) {
    return false;
  }
  auto is_equal = true;
  for_each_change(map, [&] (const auto& entry) { is_equal = false; });
  return is_equal;
}

bool SyncMap::operator ==(const std::map<NodeId, NodeId>& entries) const {
  return std::ranges::equal(*this, entries,
    [] (const auto& left, const auto& right) {
      return left.first == right.first && left.second == right.second;
    });
}

std::pair<std::size_t, std::size_t> SyncMap::locate(const NodeId& id) const {
  if(!m_data || m_data->m_parts.empty()) {
    return std::pair(std::size_t(0), std::size_t(0));
  }
  auto& parts = m_data->m_parts;
  auto next = std::ranges::upper_bound(parts, id, {}, &Part::m_first);
  auto part = next == parts.begin() ? next : next - 1;
  auto& chunk = *part->m_chunk;
  auto entry = std::ranges::lower_bound(chunk, id, {}, &Entry::first);
  return std::pair(static_cast<std::size_t>(part - parts.begin()),
    static_cast<std::size_t>(entry - chunk.begin()));
}

SyncMap::Iterator SyncMap::get_iterator(
    std::size_t part, std::size_t index) const {
  if(!m_data) {
    return Iterator();
  }
  return Iterator(m_data->m_parts.data() + part, index);
}

SyncMap::Data& SyncMap::edit() {
  if(!m_data) {
    m_data = std::make_shared<Data>();
  } else if(m_data.use_count() != 1) {
    m_data = std::make_shared<Data>(*m_data);
  } else {
    std::atomic_thread_fence(std::memory_order_acquire);
  }
  return *m_data;
}

SyncMap::Chunk& SyncMap::edit(std::size_t part) {
  auto& chunk = edit().m_parts[part].m_chunk;
  if(chunk.use_count() != 1) {
    chunk = std::make_shared<Chunk>(*chunk);
  } else {
    std::atomic_thread_fence(std::memory_order_acquire);
  }
  return *chunk;
}

std::pair<SyncMap::Iterator, bool> SyncMap::insert(
    const NodeId& id, const NodeId& source, bool is_assigned) {
  if(empty()) {
    auto& data = edit();
    data.m_parts.push_back(
      Part(id, std::make_shared<Chunk>(1, Entry(id, source))));
    data.m_size = 1;
    return std::pair(begin(), true);
  }
  auto [part, index] = locate(id);
  if(auto& chunk = *m_data->m_parts[part].m_chunk;
      index != chunk.size() && chunk[index].first == id) {
    if(is_assigned && chunk[index].second != source) {
      edit(part)[index].second = source;
    }
    return std::pair(get_iterator(part, index), false);
  }
  auto& parts = edit().m_parts;
  if(auto& shared = parts[part].m_chunk; shared.use_count() != 1) {
    auto copy = std::make_shared<Chunk>();
    copy->reserve(shared->size() + SPARE_CAPACITY);
    copy->assign(shared->begin(), shared->end());
    shared = std::move(copy);
  }
  auto& chunk = edit(part);
  chunk.insert(chunk.begin() + index, Entry(id, source));
  parts[part].m_first = chunk.front().first;
  ++m_data->m_size;
  if(chunk.size() > CAPACITY) {
    auto middle = index + 1 == chunk.size() ? index : chunk.size() / 2;
    auto rest = std::make_shared<Chunk>(chunk.begin() + middle, chunk.end());
    chunk.resize(middle);
    parts.insert(parts.begin() + part + 1, Part(rest->front().first, rest));
    if(index >= middle) {
      ++part;
      index -= middle;
    }
  }
  return std::pair(get_iterator(part, index), true);
}
