#include <algorithm>
#include <string>
#include <vector>
#include <doctest/doctest.h>
#include <QFile>
#include <QTemporaryDir>
#include "Rellu/Text/FontLibrary.hpp"

using namespace Rellu;

namespace {
  const FontLibrary& get_library() {
    static auto library = FontLibrary(get_system_font_directories());
    return library;
  }

  Font make_font(std::string family, std::string style,
      std::string postscript_name = std::string()) {
    return Font(std::move(family), std::move(style),
      std::move(postscript_name), 16);
  }

  TypefaceNames make_names(double weight) {
    auto names = TypefaceNames();
    names.m_family = "Arial";
    names.m_typographic_family = "Arial";
    names.m_weight = weight;
    return names;
  }
}

TEST_SUITE("FontLibrary") {
  TEST_CASE("postscript_name") {
    auto resolution =
      get_library().resolve(make_font("Unknown", "Regular", "ArialMT"));
    REQUIRE(resolution.m_match == FontMatch::POSTSCRIPT_NAME);
    REQUIRE(resolution.m_typeface->get_names().m_postscript_name ==
      "ArialMT");
  }

  TEST_CASE("family_and_style") {
    auto resolution = get_library().resolve(make_font("Arial", "Bold"));
    REQUIRE(resolution.m_match == FontMatch::FAMILY_AND_STYLE);
    REQUIRE(resolution.m_typeface->get_names().m_postscript_name ==
      "Arial-BoldMT");
  }

  TEST_CASE("nearest_style") {
    auto resolution = get_library().resolve(make_font("Arial", "SemiBold"));
    REQUIRE(resolution.m_match == FontMatch::FAMILY);
    REQUIRE(resolution.m_typeface->get_names().m_postscript_name ==
      "Arial-BoldMT");
  }

  TEST_CASE("family_as_postscript_name") {
    auto resolution = get_library().resolve(make_font("Arial-BoldMT", ""));
    REQUIRE(resolution.m_match == FontMatch::POSTSCRIPT_NAME);
    REQUIRE(resolution.m_typeface->get_names().m_postscript_name ==
      "Arial-BoldMT");
  }

  TEST_CASE("substitute") {
    auto resolution = get_library().resolve(
      make_font("Rellu Helvetica Neue", "Bold", "RelluHelveticaNeue-Bold"));
    REQUIRE(resolution.m_match == FontMatch::FALLBACK);
    resolution = get_library().resolve(
      make_font("Helvetica Neue", "Bold", "HelveticaNeue-Bold"));
    REQUIRE(resolution.m_match == FontMatch::SUBSTITUTE);
    REQUIRE(resolution.m_typeface->get_names().m_postscript_name ==
      "Arial-BoldMT");
  }

  TEST_CASE("fallback") {
    auto resolution =
      get_library().resolve(make_font("No Such Family", "Regular"));
    REQUIRE(resolution.m_match == FontMatch::FALLBACK);
    REQUIRE(resolution.m_typeface);
    resolution = get_library().resolve(
      make_font("SF Mono", "Semibold", "SFMono-Semibold"));
    REQUIRE(resolution.m_match == FontMatch::FALLBACK);
    REQUIRE(resolution.m_typeface->get_names().m_postscript_name ==
      "SegoeUI-Semibold");
  }

  TEST_CASE("empty") {
    auto library = FontLibrary({});
    REQUIRE(library.get_faces().empty());
    auto resolution = library.resolve(make_font("Arial", "Regular"));
    REQUIRE(resolution.m_match == FontMatch::NONE);
    REQUIRE(!resolution.m_typeface);
  }

  TEST_CASE("default_directories") {
    auto resolution = get_default_font_library().resolve(
      make_font("Roboto", "Regular", "Roboto-Regular"));
    REQUIRE(resolution.m_match == FontMatch::POSTSCRIPT_NAME);
    REQUIRE(resolution.m_typeface->get_path().parent_path() ==
      std::filesystem::path(RELLU_FONTS_DIRECTORY));
  }

  TEST_CASE("prepared_library") {
    prepare_default_font_library();
    prepare_default_font_library();
    auto& library = get_default_font_library();
    auto faces = library.get_faces();
    auto expected =
      FontLibrary(library.get_directories(), library.get_files()).get_faces();
    REQUIRE(!faces.empty());
    REQUIRE(std::ranges::equal(faces, expected,
      [] (const auto& left, const auto& right) {
        return left.m_path == right.m_path &&
          left.m_index == right.m_index && left.m_instance == right.m_instance;
      }));
  }

  TEST_CASE("character_fallback") {
    auto fallback = get_library().find_fallback(U'\u2192', make_names(400));
    REQUIRE(fallback.m_typeface);
    REQUIRE(fallback.m_typeface->has_glyph(U'\u2192'));
    REQUIRE(!fallback.m_is_emboldened);
  }

  TEST_CASE("bold_character_fallback") {
    auto regular = get_library().find_fallback(U'\u2794', make_names(400));
    REQUIRE(regular.m_typeface->get_names().m_family == "Segoe UI Symbol");
    REQUIRE(!regular.m_is_emboldened);
    auto bold = get_library().find_fallback(U'\u2794', make_names(700));
    REQUIRE(bold.m_typeface == regular.m_typeface);
    REQUIRE(bold.m_is_emboldened);
    auto weighted = get_library().find_fallback(U'\u2192', make_names(700));
    REQUIRE(weighted.m_typeface->get_names().m_weight == 700);
    REQUIRE(!weighted.m_is_emboldened);
  }

  TEST_CASE("listed_names") {
    auto library = FontLibrary({RELLU_FONTS_DIRECTORY});
    auto resolution = library.resolve(make_font("Roboto", "Condensed Bold"));
    REQUIRE(resolution.m_match == FontMatch::FAMILY_AND_STYLE);
    auto& names = resolution.m_typeface->get_names();
    REQUIRE(names.m_postscript_name == "RobotoCondensed-Bold");
    REQUIRE(names.m_listed_family == "Roboto");
    REQUIRE(names.m_listed_style == "Condensed Bold");
    auto regular = library.resolve(make_font("Roboto", "Condensed"));
    REQUIRE(regular.m_typeface->get_names().m_postscript_name ==
      "RobotoCondensed-Regular");
    auto open_sans = library.resolve(
      make_font("Open Sans", "Condensed Regular", "OpenSansCondensed"));
    REQUIRE(open_sans.m_typeface->get_names().m_listed_family ==
      "Open Sans");
    REQUIRE(open_sans.m_typeface->get_names().m_listed_style ==
      "Condensed Regular");
  }

  TEST_CASE("list_families") {
    auto library = FontLibrary({RELLU_FONTS_DIRECTORY});
    REQUIRE(library.list_families() ==
      std::vector<std::vector<std::string>>({{"Open Sans", "Roboto"}}));
    REQUIRE(FontLibrary({}).list_families().empty());
  }

  TEST_CASE("list_styles") {
    auto library = FontLibrary({RELLU_FONTS_DIRECTORY});
    REQUIRE(library.list_styles("Roboto") == std::vector<std::string>({
      "Thin", "Thin Italic", "Light", "Condensed Light", "Light Italic",
      "Condensed Light Italic", "Regular", "Condensed", "Italic",
      "Condensed Italic", "Medium", "Medium Italic", "Bold",
      "Condensed Bold", "Bold Italic", "Condensed Bold Italic", "Black",
      "Black Italic"}));
    REQUIRE(library.list_styles("Open Sans") == std::vector<std::string>({
      "Light", "Condensed Light", "Light Italic", "Condensed Light Italic",
      "Regular", "Condensed Regular", "Italic", "Condensed Italic",
      "SemiBold", "Condensed SemiBold", "SemiBold Italic",
      "Condensed SemiBold Italic", "Bold", "Condensed Bold", "Bold Italic",
      "Condensed Bold Italic", "ExtraBold", "Condensed ExtraBold",
      "ExtraBold Italic", "Condensed ExtraBold Italic"}));
    REQUIRE(library.list_styles("Roboto Condensed").empty());
  }

  TEST_CASE("font_files") {
    auto directory = QTemporaryDir();
    REQUIRE(directory.isValid());
    auto fonts = std::filesystem::path(RELLU_FONTS_DIRECTORY);
    auto bold = fonts / "Roboto-Bold.ttf";
    auto copy = std::filesystem::path(directory.filePath("Copy.ttf").
      toStdU16String());
    REQUIRE(QFile::copy(QString::fromStdU16String(bold.u16string()),
      QString::fromStdU16String(copy.u16string())));
    auto files = FontLibrary({}, {bold});
    REQUIRE(files.get_files() == std::vector({bold}));
    REQUIRE(files.list_families() ==
      std::vector<std::vector<std::string>>({{"Roboto"}}));
    REQUIRE(files.list_styles("Roboto") == std::vector<std::string>({"Bold"}));
    auto merged = FontLibrary({fonts}, {bold, copy});
    auto styles = merged.list_styles("Roboto");
    REQUIRE(std::count(styles.begin(), styles.end(), "Bold") == 2);
    REQUIRE(merged.list_families() == FontLibrary({fonts}).list_families());
    auto resolution = merged.resolve(make_font("Roboto", "Bold"));
    REQUIRE(resolution.m_typeface->get_path().parent_path() == fonts);
    auto reversed = FontLibrary({}, {copy, bold});
    REQUIRE(reversed.resolve(make_font("Roboto", "Bold", "Roboto-Bold")).
      m_typeface->get_path() == copy);
  }

  TEST_CASE("list_variable_styles") {
    REQUIRE(get_library().list_styles("Bahnschrift") ==
      std::vector<std::string>({"Light", "Light Condensed",
        "Light SemiCondensed", "SemiLight", "SemiLight Condensed",
        "SemiLight SemiCondensed", "Regular", "Condensed", "SemiCondensed",
        "SemiBold", "SemiBold Condensed", "SemiBold SemiCondensed", "Bold",
        "Bold Condensed", "Bold SemiCondensed"}));
    REQUIRE(get_library().list_styles("Segoe UI Variable Text") ==
      std::vector<std::string>({
        "Light", "Semilight", "Regular", "Semibold", "Bold"}));
    REQUIRE(get_library().list_styles("Segoe UI Variable").empty());
    auto resolution = get_library().resolve(
      make_font("Cascadia Code", "Regular"));
    REQUIRE(resolution.m_match == FontMatch::FAMILY_AND_STYLE);
    REQUIRE(resolution.m_typeface->get_names().m_listed_style == "Regular");
  }

  TEST_CASE("list_language_groups") {
    auto families = get_library().list_families();
    REQUIRE(families.size() == 5);
    auto contains = [&] (std::size_t group, const std::string& family) {
      return std::find(families[group].begin(), families[group].end(),
        family) != families[group].end();
    };
    REQUIRE(contains(0, "Arial"));
    REQUIRE(contains(0, "Segoe UI Variable Display"));
    REQUIRE(!contains(0, "Franklin Gothic Medium"));
    REQUIRE(contains(0, "Franklin Gothic"));
    REQUIRE(contains(1, "MS Gothic"));
    REQUIRE(contains(1, "Microsoft YaHei"));
    REQUIRE(contains(2, "SimSun"));
    REQUIRE(families[3] == std::vector<std::string>({"Malgun Gothic"}));
    REQUIRE(contains(4, "Nirmala UI"));
  }

  TEST_CASE("emoji_fallback") {
    auto fallback = get_library().find_fallback(U'\u2705', make_names(400));
    REQUIRE(fallback.m_typeface->get_names().m_family == "Segoe UI Emoji");
  }
}
