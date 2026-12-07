#ifndef RELLU_PACKAGE_FONTS_HPP
#define RELLU_PACKAGE_FONTS_HPP
#include <filesystem>
#include <vector>

namespace Rellu {

  /**
   * Lists the font files Windows app packages share with the system, as
   * Adobe XD finds them, in the order Windows lists them.
   * @return The files, empty where the platform shares none.
   */
  std::vector<std::filesystem::path> list_package_fonts();
}

#endif
