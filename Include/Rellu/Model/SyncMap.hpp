#ifndef RELLU_MODEL_SYNC_MAP_HPP
#define RELLU_MODEL_SYNC_MAP_HPP
#include <cstddef>
#include <iterator>
#include <map>
#include <memory>
#include <utility>
#include <vector>
#include "Rellu/Model/NodeId.hpp"

namespace Rellu {

  /**
   * Maps the layers of a copy to the layers that they mirror, in the order of
   * their ids. Copies of a SyncMap share the entries that they have in common.
   */
  class SyncMap {
    public:

      /** A layer and the layer that it mirrors. */
      using Entry = std::pair<NodeId, NodeId>;

    private:
      using Chunk = std::vector<Entry>;
      struct Part {
        NodeId m_first;
        std::shared_ptr<Chunk> m_chunk;
      };
      struct Data {
        std::vector<Part> m_parts;
        std::size_t m_size = 0;
      };

    public:

      /** Iterates over the entries in the order of their layers' ids. */
      class Iterator {
        public:
          using iterator_category = std::forward_iterator_tag;
          using value_type = Entry;
          using difference_type = std::ptrdiff_t;
          using pointer = const Entry*;
          using reference = const Entry&;

          /** Constructs an Iterator over nothing. */
          Iterator() noexcept;

          reference operator *() const;
          pointer operator ->() const;
          Iterator& operator ++();
          Iterator operator ++(int);
          bool operator ==(const Iterator& iterator) const;

        private:
          friend class SyncMap;
          const Part* m_part;
          std::size_t m_index;

          Iterator(const Part* part, std::size_t index) noexcept;
      };

      using value_type = Entry;
      using const_iterator = Iterator;
      using iterator = Iterator;

      /** Constructs an empty SyncMap. */
      SyncMap() = default;

      /**
       * Constructs a SyncMap from a map's entries.
       * @param entries The layers and the layers that they mirror.
       */
      explicit SyncMap(const std::map<NodeId, NodeId>& entries);

      /** Returns an iterator to the first entry. */
      Iterator begin() const;

      /** Returns an iterator past the last entry. */
      Iterator end() const;

      /** Returns <code>true</code> iff there are no entries. */
      bool empty() const;

      /** Returns the number of entries. */
      std::size_t size() const;

      /**
       * Finds a layer's entry.
       * @param id The id of the layer.
       * @return The layer's entry or the end if it has none.
       */
      Iterator find(const NodeId& id) const;

      /**
       * Returns <code>true</code> iff a layer has an entry.
       * @param id The id of the layer.
       */
      bool contains(const NodeId& id) const;

      /**
       * Returns the layer that a layer mirrors.
       * @param id The id of the layer, which must have an entry.
       */
      const NodeId& at(const NodeId& id) const;

      /**
       * Calls a function with every entry that another map doesn't have.
       * @param previous The other map.
       * @param f The function to call with an Entry.
       */
      void for_each_change(const SyncMap& previous, auto&& f) const;

      /**
       * Adds a layer's entry unless it has one.
       * @param id The id of the layer.
       * @param source The id of the layer that it mirrors.
       * @return The layer's entry and whether it was added.
       */
      std::pair<Iterator, bool> emplace(
        const NodeId& id, const NodeId& source);

      /**
       * Adds or replaces a layer's entry.
       * @param id The id of the layer.
       * @param source The id of the layer that it mirrors.
       * @return The layer's entry and whether it was added.
       */
      std::pair<Iterator, bool> insert_or_assign(
        const NodeId& id, const NodeId& source);

      /**
       * Removes a layer's entry.
       * @param id The id of the layer.
       * @return The number of entries removed.
       */
      std::size_t erase(const NodeId& id);

      /** Removes all entries. */
      void clear();

      /**
       * Replaces the entries with a map's.
       * @param entries The layers and the layers that they mirror.
       */
      SyncMap& operator =(const std::map<NodeId, NodeId>& entries);

      bool operator ==(const SyncMap& map) const;
      bool operator ==(const std::map<NodeId, NodeId>& entries) const;

    private:
      static constexpr auto CAPACITY = std::size_t(128);
      std::shared_ptr<Data> m_data;

      friend std::size_t erase_if(SyncMap& map, auto&& predicate);
      std::pair<std::size_t, std::size_t> locate(const NodeId& id) const;
      Iterator get_iterator(std::size_t part, std::size_t index) const;
      Data& edit();
      Chunk& edit(std::size_t part);
      std::pair<Iterator, bool> insert(
        const NodeId& id, const NodeId& source, bool is_assigned);
  };

  /**
   * Removes the entries of a SyncMap that satisfy a predicate.
   * @param map The map to remove from.
   * @param predicate Returns <code>true</code> for an Entry to remove.
   * @return The number of entries removed.
   */
  std::size_t erase_if(SyncMap& map, auto&& predicate) {
    if(map.empty()) {
      return 0;
    }
    auto count = std::size_t(0);
    for(auto i = std::size_t(0); i != map.m_data->m_parts.size();) {
      auto kept = SyncMap::Chunk();
      auto& chunk = *map.m_data->m_parts[i].m_chunk;
      auto removed = std::size_t(0);
      for(auto j = std::size_t(0); j != chunk.size(); ++j) {
        if(predicate(std::as_const(chunk[j]))) {
          if(removed == 0) {
            kept.assign(chunk.begin(), chunk.begin() + j);
          }
          ++removed;
        } else if(removed != 0) {
          kept.push_back(chunk[j]);
        }
      }
      if(removed == 0) {
        ++i;
        continue;
      }
      count += removed;
      auto& data = map.edit();
      data.m_size -= removed;
      if(kept.empty()) {
        data.m_parts.erase(data.m_parts.begin() + i);
      } else {
        data.m_parts[i].m_first = kept.front().first;
        data.m_parts[i].m_chunk =
          std::make_shared<SyncMap::Chunk>(std::move(kept));
        ++i;
      }
    }
    return count;
  }

  inline SyncMap::Iterator::Iterator() noexcept
    : m_part(nullptr),
      m_index(0) {}

  inline SyncMap::Iterator::Iterator(
    const Part* part, std::size_t index) noexcept
    : m_part(part),
      m_index(index) {}

  inline SyncMap::Iterator::reference SyncMap::Iterator::operator *() const {
    return (*m_part->m_chunk)[m_index];
  }

  inline SyncMap::Iterator::pointer SyncMap::Iterator::operator ->() const {
    return &**this;
  }

  inline SyncMap::Iterator& SyncMap::Iterator::operator ++() {
    ++m_index;
    if(m_index == m_part->m_chunk->size()) {
      ++m_part;
      m_index = 0;
    }
    return *this;
  }

  inline SyncMap::Iterator SyncMap::Iterator::operator ++(int) {
    auto previous = *this;
    ++*this;
    return previous;
  }

  inline bool SyncMap::Iterator::operator ==(const Iterator& iterator) const {
    return m_part == iterator.m_part && m_index == iterator.m_index;
  }

  void SyncMap::for_each_change(const SyncMap& previous, auto&& f) const {
    if(!m_data || m_data == previous.m_data) {
      return;
    }
    auto entry = begin();
    auto end = this->end();
    auto kept = previous.begin();
    auto last = previous.end();
    auto skip = [&] {
      auto is_skipped = false;
      while(entry != end && kept != last && entry.m_index == 0 &&
          kept.m_index == 0 && entry.m_part->m_chunk == kept.m_part->m_chunk) {
        ++entry.m_part;
        ++kept.m_part;
        is_skipped = true;
      }
      return is_skipped;
    };
    skip();
    while(entry != end) {
      while(kept != last && kept->first < entry->first) {
        ++kept;
      }
      if(skip()) {
        continue;
      }
      if(kept == last || *kept != *entry) {
        f(*entry);
      }
      ++entry;
    }
  }
}

#endif
