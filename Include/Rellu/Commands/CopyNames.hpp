#ifndef RELLU_COMMANDS_COPY_NAMES_HPP
#define RELLU_COMMANDS_COPY_NAMES_HPP
#include <string>
#include <string_view>
#include <unordered_map>
#include "Rellu/Model/Document.hpp"
#include "Rellu/Model/Group.hpp"
#include "Rellu/Model/Node.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Model/Transaction.hpp"

namespace Rellu {

  /**
   * Names the copies an edit makes as Adobe XD names what it duplicates or
   * pastes.
   */
  class CopyNamer {
    public:

      /**
       * Names a copy of a node and its descendants.
       * @param document The document holding the copy.
       * @param transaction The transaction the copy was inserted by.
       * @param id The copy's id.
       * @param is_kept Whether every name is kept except those of component
       *        instances and unnamed nodes, as when pasting into another
       *        artboard.
       */
      void name(const Document& document, Transaction& transaction,
        const NodeId& id, bool is_kept);

    private:
      std::unordered_map<std::string, long long> m_highest;

      void count(const Document& document, const NodeId& id);
      std::string make_instance_name(
        const Document& document, const Node& node, std::string_view name);
      void name_instance(const Document& document, Transaction& transaction,
        const Node& node, const ComponentInstance& instance);
      bool name_subtree(const Document& document, Transaction& transaction,
        const NodeId& id, bool is_kept);
  };
}

#endif
