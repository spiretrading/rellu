#ifndef RELLU_COMMANDS_INSTANCE_INDEX_HPP
#define RELLU_COMMANDS_INSTANCE_INDEX_HPP
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>
#include "Rellu/Model/Document.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Model/Resources.hpp"

namespace Rellu {

  /** The component instances a document held at one time. */
  struct Instances {

    /** The ids of the instances, in the order the document stores them. */
    std::vector<NodeId> m_ids;

    /** The ids of the instances by the root of each of their state trees. */
    std::unordered_map<NodeId, NodeId> m_owners;

    /** The ids of the instances by the component they are instances of. */
    std::unordered_map<ComponentId, std::vector<NodeId>> m_users;
  };

  /**
   * Keeps the component instances of a document until a node is added,
   * removed, moved or reordered, or an instance shows another component or
   * has other state trees. Can be used from several threads at once while
   * the document isn't modified.
   */
  class InstanceIndex {
    public:

      /** Constructs an empty InstanceIndex. */
      InstanceIndex();

      /**
       * Returns the component instances of a document.
       * @param document The document holding the instances.
       * @return The instances, left unchanged by later edits.
       */
      std::shared_ptr<const Instances> get(const Document& document);

    private:
      struct Role {
        ComponentId m_component;
        std::vector<NodeId> m_trees;

        bool operator ==(const Role&) const = default;
      };
      std::mutex m_mutex;
      const Document* m_document;
      std::uint64_t m_position;
      std::uint64_t m_structure_count;
      std::shared_ptr<const Instances> m_instances;
      std::unordered_map<NodeId, Role> m_roles;

      static Role make_role(const ComponentInstance& instance);
      bool is_current(const Document& document) const;
      void build(const Document& document);
  };

  /**
   * Lets the functions refreshing component instances on the thread
   * constructing it use an InstanceIndex while it exists.
   */
  class InstanceMemo {
    public:

      /**
       * Constructs an InstanceMemo.
       * @param document The document whose instances are refreshed.
       * @param index The index to use.
       */
      InstanceMemo(const Document& document, InstanceIndex& index);

      ~InstanceMemo();

      /**
       * Finds the index to use on the calling thread.
       * @param document The document whose instances are refreshed.
       * @return The index, or <code>nullptr</code> if there is none.
       */
      static InstanceIndex* find(const Document& document);

    private:
      const Document* m_document;
      InstanceIndex* m_index;
      InstanceMemo* m_previous;

      InstanceMemo(const InstanceMemo&) = delete;
      InstanceMemo& operator =(const InstanceMemo&) = delete;
  };
}

#endif
