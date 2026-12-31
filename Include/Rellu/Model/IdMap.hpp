#ifndef RELLU_MODEL_ID_MAP_HPP
#define RELLU_MODEL_ID_MAP_HPP
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>
#include "Rellu/Model/NodeId.hpp"

namespace Rellu {

  /**
   * Values by node id, fast to fill and to look up. Adding or erasing an entry
   * invalidates iterators and references to the others.
   * @tparam T The type of the values.
   */
  template<typename T>
  class IdMap {
    public:

      /** The type of an entry, an id and its value. */
      using Entry = std::pair<NodeId, T>;

      /** Iterates over the entries. */
      using Iterator = typename std::vector<Entry>::iterator;

      /** Iterates over constant entries. */
      using ConstIterator = typename std::vector<Entry>::const_iterator;

      /** Returns the number of entries. */
      std::size_t size() const;

      /** Returns whether the map has no entries. */
      bool empty() const;

      /** Returns an iterator to the first entry. */
      Iterator begin();

      /** Returns an iterator to the first entry. */
      ConstIterator begin() const;

      /** Returns an iterator past the last entry. */
      Iterator end();

      /** Returns an iterator past the last entry. */
      ConstIterator end() const;

      /**
       * Prepares the map for a number of entries.
       * @param count The number of entries.
       */
      void reserve(std::size_t count);

      /**
       * Returns whether the map has an entry for an id.
       * @param id The id to look up.
       */
      bool contains(const NodeId& id) const;

      /**
       * Finds the entry of an id.
       * @param id The id to look up.
       * @return An iterator to the entry, or past the last one if there is
       *         none.
       */
      Iterator find(const NodeId& id);

      /**
       * Finds the entry of an id.
       * @param id The id to look up.
       * @return An iterator to the entry, or past the last one if there is
       *         none.
       */
      ConstIterator find(const NodeId& id) const;

      /**
       * Returns the value of an id, throwing an exception if it has none.
       * @param id The id to look up.
       */
      const T& at(const NodeId& id) const;

      /**
       * Returns the value of an id, adding a default one if it has none.
       * @param id The id to look up.
       */
      T& operator [](const NodeId& id);

      /**
       * Adds an entry unless the id has one.
       * @param id The entry's id.
       * @param value The entry's value.
       * @return An iterator to the id's entry and whether it was added.
       */
      std::pair<Iterator, bool> emplace(const NodeId& id, T value);

      /**
       * Adds an entry or replaces the value of the id's entry.
       * @param id The entry's id.
       * @param value The entry's value.
       */
      void insert_or_assign(const NodeId& id, T value);

      /**
       * Erases the entry of an id.
       * @param id The entry's id.
       * @return The number of entries erased.
       */
      std::size_t erase(const NodeId& id);

    private:
      static constexpr auto EMPTY = std::numeric_limits<std::uint32_t>::max();
      std::vector<Entry> m_entries;
      std::vector<std::uint32_t> m_slots;

      std::size_t get_home(const NodeId& id) const;
      std::size_t find_slot(const NodeId& id) const;
      void rehash(std::size_t capacity);
  };

  template<typename T>
  std::size_t IdMap<T>::size() const {
    return m_entries.size();
  }

  template<typename T>
  bool IdMap<T>::empty() const {
    return m_entries.empty();
  }

  template<typename T>
  typename IdMap<T>::Iterator IdMap<T>::begin() {
    return m_entries.begin();
  }

  template<typename T>
  typename IdMap<T>::ConstIterator IdMap<T>::begin() const {
    return m_entries.begin();
  }

  template<typename T>
  typename IdMap<T>::Iterator IdMap<T>::end() {
    return m_entries.end();
  }

  template<typename T>
  typename IdMap<T>::ConstIterator IdMap<T>::end() const {
    return m_entries.end();
  }

  template<typename T>
  void IdMap<T>::reserve(std::size_t count) {
    if(count > m_entries.capacity()) {
      m_entries.reserve(std::max(count, 2 * m_entries.capacity()));
    }
    auto capacity = std::bit_ceil(std::max<std::size_t>(16, 2 * count));
    if(capacity > m_slots.size()) {
      rehash(capacity);
    }
  }

  template<typename T>
  bool IdMap<T>::contains(const NodeId& id) const {
    return find(id) != end();
  }

  template<typename T>
  typename IdMap<T>::Iterator IdMap<T>::find(const NodeId& id) {
    if(m_slots.empty()) {
      return end();
    }
    auto index = m_slots[find_slot(id)];
    return index == EMPTY ? end() : begin() + index;
  }

  template<typename T>
  typename IdMap<T>::ConstIterator IdMap<T>::find(const NodeId& id) const {
    if(m_slots.empty()) {
      return end();
    }
    auto index = m_slots[find_slot(id)];
    return index == EMPTY ? end() : begin() + index;
  }

  template<typename T>
  const T& IdMap<T>::at(const NodeId& id) const {
    auto entry = find(id);
    if(entry == end()) {
      throw std::out_of_range("Id not found: " + to_string(id));
    }
    return entry->second;
  }

  template<typename T>
  T& IdMap<T>::operator [](const NodeId& id) {
    return emplace(id, T()).first->second;
  }

  template<typename T>
  std::pair<typename IdMap<T>::Iterator, bool> IdMap<T>::emplace(
      const NodeId& id, T value) {
    if(2 * (m_entries.size() + 1) > m_slots.size()) {
      rehash(std::max<std::size_t>(16, 2 * m_slots.size()));
    }
    auto& slot = m_slots[find_slot(id)];
    if(slot != EMPTY) {
      return std::pair(begin() + slot, false);
    }
    m_entries.emplace_back(id, std::move(value));
    slot = static_cast<std::uint32_t>(m_entries.size() - 1);
    return std::pair(begin() + slot, true);
  }

  template<typename T>
  void IdMap<T>::insert_or_assign(const NodeId& id, T value) {
    (*this)[id] = std::move(value);
  }

  template<typename T>
  std::size_t IdMap<T>::erase(const NodeId& id) {
    if(m_slots.empty()) {
      return 0;
    }
    auto hole = find_slot(id);
    auto index = m_slots[hole];
    if(index == EMPTY) {
      return 0;
    }
    if(index != m_entries.size() - 1) {
      m_slots[find_slot(m_entries.back().first)] = index;
      m_entries[index] = std::move(m_entries.back());
    }
    m_entries.pop_back();
    auto mask = m_slots.size() - 1;
    for(auto i = (hole + 1) & mask; m_slots[i] != EMPTY; i = (i + 1) & mask) {
      auto home = get_home(m_entries[m_slots[i]].first);
      if(((i - home) & mask) >= ((i - hole) & mask)) {
        m_slots[hole] = m_slots[i];
        hole = i;
      }
    }
    m_slots[hole] = EMPTY;
    return 1;
  }

  template<typename T>
  std::size_t IdMap<T>::get_home(const NodeId& id) const {
    auto hash = static_cast<std::uint64_t>(std::hash<NodeId>()(id));
    return static_cast<std::size_t>((hash * 0x9E3779B97F4A7C15ULL) >> 32) &
      (m_slots.size() - 1);
  }

  template<typename T>
  std::size_t IdMap<T>::find_slot(const NodeId& id) const {
    auto mask = m_slots.size() - 1;
    auto i = get_home(id);
    while(m_slots[i] != EMPTY && m_entries[m_slots[i]].first != id) {
      i = (i + 1) & mask;
    }
    return i;
  }

  template<typename T>
  void IdMap<T>::rehash(std::size_t capacity) {
    m_slots.assign(capacity, EMPTY);
    auto mask = capacity - 1;
    for(auto i = std::size_t(0); i != m_entries.size(); ++i) {
      auto slot = get_home(m_entries[i].first);
      while(m_slots[slot] != EMPTY) {
        slot = (slot + 1) & mask;
      }
      m_slots[slot] = static_cast<std::uint32_t>(i);
    }
  }
}

#endif
