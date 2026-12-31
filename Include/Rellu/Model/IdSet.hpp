#ifndef RELLU_MODEL_ID_SET_HPP
#define RELLU_MODEL_ID_SET_HPP
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <utility>
#include <vector>
#include "Rellu/Model/NodeId.hpp"

namespace Rellu {

  /** A set of node ids that is fast to fill and to look up. */
  class IdSet {
    public:

      /** Constructs an empty set. */
      IdSet() noexcept;

      /**
       * Constructs a set of the ids in a range.
       * @param first The start of the range.
       * @param last The end of the range.
       */
      IdSet(auto first, auto last);

      /**
       * Prepares the set for a number of ids.
       * @param count The number of ids.
       */
      void reserve(std::size_t count);

      /**
       * Adds an id.
       * @param id The id to add.
       * @return Whether the id was added, <code>false</code> if the set already
       *         contained it.
       */
      bool insert(const NodeId& id);

      /**
       * Adds the ids in a range.
       * @param first The start of the range.
       * @param last The end of the range.
       */
      void insert(auto first, auto last);

      /** Returns the number of ids that aren't nil. */
      std::size_t get_size() const;

      /**
       * Calls a function with each id that isn't nil, in no particular order.
       * @param f The function to call.
       */
      void for_each(auto f) const;

      /**
       * Returns whether the set contains an id.
       * @param id The id to look up.
       */
      bool contains(const NodeId& id) const;

    private:
      std::vector<NodeId> m_slots;
      std::size_t m_size;
      bool m_has_nil;

      std::size_t find(const NodeId& id) const;
      void rehash(std::size_t capacity);
  };

  inline IdSet::IdSet() noexcept
    : m_size(0),
      m_has_nil(false) {}

  IdSet::IdSet(auto first, auto last)
      : IdSet() {
    reserve(static_cast<std::size_t>(std::distance(first, last)));
    insert(first, last);
  }

  inline void IdSet::reserve(std::size_t count) {
    auto capacity = std::bit_ceil(std::max<std::size_t>(16, 2 * count));
    if(capacity > m_slots.size()) {
      rehash(capacity);
    }
  }

  inline bool IdSet::insert(const NodeId& id) {
    if(id.is_nil()) {
      return !std::exchange(m_has_nil, true);
    }
    if(2 * (m_size + 1) > m_slots.size()) {
      rehash(std::max<std::size_t>(16, 2 * m_slots.size()));
    }
    auto& slot = m_slots[find(id)];
    if(!slot.is_nil()) {
      return false;
    }
    slot = id;
    ++m_size;
    return true;
  }

  void IdSet::insert(auto first, auto last) {
    for(; first != last; ++first) {
      insert(*first);
    }
  }

  inline std::size_t IdSet::get_size() const {
    return m_size;
  }

  void IdSet::for_each(auto f) const {
    for(auto& id : m_slots) {
      if(!id.is_nil()) {
        f(id);
      }
    }
  }

  inline bool IdSet::contains(const NodeId& id) const {
    if(id.is_nil()) {
      return m_has_nil;
    }
    return !m_slots.empty() && !m_slots[find(id)].is_nil();
  }

  inline std::size_t IdSet::find(const NodeId& id) const {
    auto mask = m_slots.size() - 1;
    auto hash = static_cast<std::uint64_t>(std::hash<NodeId>()(id));
    auto i = static_cast<std::size_t>(
      (hash * 0x9E3779B97F4A7C15ULL) >> 32) & mask;
    while(!m_slots[i].is_nil() && m_slots[i] != id) {
      i = (i + 1) & mask;
    }
    return i;
  }

  inline void IdSet::rehash(std::size_t capacity) {
    auto slots = std::exchange(m_slots, std::vector<NodeId>(capacity));
    for(auto& id : slots) {
      if(!id.is_nil()) {
        m_slots[find(id)] = id;
      }
    }
  }
}

#endif
