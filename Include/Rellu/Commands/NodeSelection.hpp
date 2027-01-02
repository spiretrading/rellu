#ifndef RELLU_COMMANDS_NODE_SELECTION_HPP
#define RELLU_COMMANDS_NODE_SELECTION_HPP
#include <algorithm>
#include <cstddef>
#include <execution>
#include <iterator>
#include <vector>
#include "Rellu/Model/NodeId.hpp"

namespace Rellu {

  /**
   * Selects the ids satisfying a predicate, in their order.
   * @param ids The ids to select from.
   * @param predicate Returns whether to select an id. It may be called from
   *        several threads at once.
   * @return The selected ids.
   */
  std::vector<NodeId> select_nodes(
      const std::vector<NodeId>& ids, const auto& predicate) {
    constexpr auto PARALLEL_COUNT = std::size_t(2000);
    auto selection = std::vector<NodeId>();
    if(ids.size() < PARALLEL_COUNT) {
      std::ranges::copy_if(ids, std::back_inserter(selection), predicate);
      return selection;
    }
    auto marks = std::vector<char>(ids.size());
    std::transform(std::execution::par, ids.begin(), ids.end(), marks.begin(),
      [&] (const auto& id) { return static_cast<char>(predicate(id)); });
    for(auto i = std::size_t(0); i != ids.size(); ++i) {
      if(marks[i]) {
        selection.push_back(ids[i]);
      }
    }
    return selection;
  }
}

#endif
