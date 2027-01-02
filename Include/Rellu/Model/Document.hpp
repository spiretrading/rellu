#ifndef RELLU_MODEL_DOCUMENT_HPP
#define RELLU_MODEL_DOCUMENT_HPP
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include "Rellu/Model/ChangeSet.hpp"
#include "Rellu/Model/IdMap.hpp"
#include "Rellu/Model/Node.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Model/NodeStore.hpp"
#include "Rellu/Model/OpaqueData.hpp"
#include "Rellu/Model/Prototype.hpp"
#include "Rellu/Model/Resources.hpp"
#include "Rellu/Model/Subscription.hpp"

namespace Rellu {

  /**
   * A design document: the nodes on the canvas and in component trees, the
   * shared resources and the prototype. All changes are made through a
   * Transaction, and every committed change, undo and redo is published to
   * observers as a ChangeSet.
   */
  class Document {
    public:

      /** Constructs an empty Document. */
      Document();

      ~Document();

      /** Returns every node, on the canvas or in a component tree. */
      const NodeStore& get_nodes() const;

      /**
       * Finds a node.
       * @param id The node's id.
       * @return The node, or <code>nullptr</code> if there is none, valid
       *         until the document is next modified.
       */
      const Node* find(const NodeId& id) const;

      /**
       * Returns a node, throwing std::out_of_range if there is none.
       * @param id The node's id.
       * @return The node, valid until the document is next modified.
       */
      const Node& get(const NodeId& id) const;

      /** Returns the top-level canvas nodes in z order. */
      const std::vector<NodeId>& get_canvas() const;

      /**
       * Returns the children of a node, throwing std::out_of_range if there
       * is no such node.
       * @param parent The parent's id, or nil for the canvas.
       * @return The children in z order, valid until the document is next
       *         modified.
       */
      const std::vector<NodeId>& get_children(const NodeId& parent) const;

      /**
       * Tests whether a node is a top-level canvas node.
       * @param id The node's id.
       * @return <code>true</code> iff the node is on the canvas without a
       *         parent.
       */
      bool is_on_canvas(const NodeId& id) const;

      /** Returns the components, images, swatches and character styles. */
      const Resources& get_resources() const;

      /** Returns the interactions and flows. */
      const Prototype& get_prototype() const;

      /** Returns the data a document format keeps for the whole document. */
      const OpaqueData& get_opaque() const;

      /**
       * Replaces the data a document format keeps for the whole document,
       * outside of any transaction: the change is neither published nor
       * recorded for undo.
       * @param opaque The data.
       */
      void set_opaque(OpaqueData opaque);

      /**
       * Returns <code>true</code> iff changes are being published to the
       * observers.
       */
      bool is_publishing() const;

      /** Returns <code>true</code> iff a transaction is open. */
      bool has_transaction() const;

      /**
       * Returns a number that changes whenever a transaction opens or a
       * change is undone, redone or rolled back.
       */
      std::uint64_t get_version() const;

      /**
       * Returns the number of node modifications made, each insertion,
       * removal, edit or move of a node, each change to a node's children and
       * each node an undo, redo or rollback restores counting as one.
       */
      std::uint64_t get_modification_count() const;

      /**
       * Returns the ids of the nodes modified since a modification count, in
       * the order modified.
       * @param count The modification count.
       * @return The ids, or <code>std::nullopt</code> if they are no longer
       *         kept.
       */
      std::optional<std::span<const NodeId>> get_modified_since(
        std::uint64_t count) const;

      /**
       * Returns a number that changes whenever a node is added, removed,
       * moved or reordered, or a change is undone, redone or rolled back.
       */
      std::uint64_t get_structure_count() const;

      /** Returns <code>true</code> iff there is a change to undo. */
      bool can_undo() const;

      /** Returns <code>true</code> iff there is an undone change to redo. */
      bool can_redo() const;

      /** Returns the number of changes that can be undone. */
      std::size_t get_undo_count() const;

      /** Returns the number of undone changes that can be redone. */
      std::size_t get_redo_count() const;

      /**
       * Returns the records of the nodes the most recent change that can be
       * undone modified, as they were before it, each paired with its node's
       * id, a null record standing for a node the change inserted. The list
       * is empty if there is no change to undo.
       */
      const std::vector<std::pair<NodeId, std::shared_ptr<const Node>>>&
        get_original_records() const;

      /**
       * Returns the records <code>get_original_records</code> lists by the
       * ids of their nodes, valid until the document is next modified. It
       * must not be called by several threads at once.
       */
      const IdMap<const Node*>& index_original_records() const;

      /**
       * Returns the components the most recent change that can be undone
       * modified, as they were before it, each paired with its id, an empty
       * value standing for a component the change added. The list is empty
       * if there is no change to undo.
       */
      const std::vector<std::pair<ComponentId, std::optional<Component>>>&
        get_original_components() const;

      /**
       * Reverts the most recent committed or redone change, throwing
       * std::logic_error while a transaction is open.
       * @return <code>true</code> iff there was a change to undo.
       */
      bool undo();

      /**
       * Reapplies the most recently undone change, throwing std::logic_error
       * while a transaction is open.
       * @return <code>true</code> iff there was a change to redo.
       */
      bool redo();

      /** Discards the undo and redo history. */
      void clear_history();

      /**
       * Subscribes an observer to every ChangeSet published from now on, in
       * commit order, after the observers subscribed before it.
       * @param observer The function called with each ChangeSet.
       * @return The handle ending the subscription when released.
       */
      [[nodiscard]] Subscription subscribe(
        std::function<void (const ChangeSet&)> observer);

    private:
      friend class Transaction;
      struct Revision {
        std::vector<std::pair<NodeId, std::shared_ptr<const Node>>> m_nodes;
        std::optional<std::vector<NodeId>> m_canvas;
        std::vector<std::pair<ComponentId, std::optional<Component>>>
          m_components;
        std::vector<std::pair<ImageId, std::optional<ImageResource>>>
          m_images;
        std::optional<std::vector<ColorSwatch>> m_swatches;
        std::optional<std::vector<CharacterStyle>> m_character_styles;
        std::optional<std::vector<AssetGroup>> m_asset_groups;
        std::optional<GridDefaults> m_grid_defaults;
        std::optional<ColorProfile> m_color_profile;
        std::optional<std::vector<Color>> m_picker_swatches;
        std::optional<std::vector<Interaction>> m_interactions;
        std::optional<NodeId> m_home_artboard;
        std::optional<std::vector<Flow>> m_flows;
        ChangeSet m_changes;
        std::optional<std::vector<NodeId>> m_deferred_moves;
        mutable IdMap<const Node*> m_index;
        mutable std::size_t m_indexed_count = 0;

        const IdMap<const Node*>& index() const;
        void clear_index();
      };
      struct Observers;
      NodeStore m_nodes;
      std::vector<NodeId> m_canvas;
      std::unordered_set<NodeId> m_canvas_members;
      Resources m_resources;
      Prototype m_prototype;
      OpaqueData m_opaque;
      std::vector<Revision> m_undo;
      std::vector<Revision> m_redo;
      std::vector<Revision> m_discarded_redo;
      std::shared_ptr<Observers> m_observers;
      std::deque<ChangeSet> m_pending;
      std::uint64_t m_transactions;
      std::uint64_t m_version;
      std::vector<NodeId> m_modifications;
      std::uint64_t m_modification_base;
      std::uint64_t m_structure_count;
      bool m_is_publishing;
      bool m_has_transaction;

      Document(const Document&) = delete;
      Document& operator =(const Document&) = delete;
      void modify(const NodeId& id);
      void swap(Revision& revision);
      void publish(const ChangeSet& changes);
      void make_changes();
  };

  inline const OpaqueData& Document::get_opaque() const {
    return m_opaque;
  }

  inline void Document::set_opaque(OpaqueData opaque) {
    m_opaque = std::move(opaque);
  }
}

#endif
