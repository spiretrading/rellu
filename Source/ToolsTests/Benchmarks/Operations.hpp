#ifndef RELLU_TOOLS_TESTS_OPERATIONS_HPP
#define RELLU_TOOLS_TESTS_OPERATIONS_HPP
#include <filesystem>

namespace Rellu {

  void run_operations(
    const std::filesystem::path& path, const std::filesystem::path& folder);

  void run_layers(const std::filesystem::path& path);
}

#endif
