#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <execution>
#include <future>
#include <limits>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <QCollator>
#include <QDir>
#include <QLocale>
#include <QStandardPaths>
#include <QString>
#include "Rellu/Text/FontLibrary.hpp"
#include "HarfBuzz.hpp"
#include "SystemFontFallback.hpp"

using namespace Rellu;
using namespace Rellu::Details;

namespace {
  struct Substitute {
    std::string_view m_prefix;
    std::string_view m_family;
  };

  constexpr auto SUBSTITUTES = std::array<Substitute, 2>({
    {"helvetica", "Arial"}, {"arialmt", "Arial"}});

  constexpr auto FALLBACK_FAMILIES =
    std::array<std::string_view, 3>({"Segoe UI", "Arial", "Roboto"});

  constexpr auto MINIMUM_BOLD_WEIGHT = 600.0;

  constexpr auto CHARACTER_FALLBACKS = std::array<std::string_view, 7>({
    "Segoe UI", "Segoe UI Symbol", "Segoe UI Emoji", "Segoe MDL2 Assets",
    "Arial", "Microsoft YaHei", "Roboto"});

  constexpr auto HANGUL_SYLLABLE = hb_codepoint_t(0xAC00);
  constexpr auto HALFWIDTH_KATAKANA = hb_codepoint_t(0xFF71);
  constexpr auto CJK_IDEOGRAPH = hb_codepoint_t(0x4E00);
  constexpr auto DEVANAGARI_LETTER = hb_codepoint_t(0x0905);

  struct Weight {
    std::string_view m_word;
    double m_weight;
  };

  constexpr auto WEIGHTS = std::array<Weight, 19>({{"thin", 100},
    {"hairline", 100}, {"extralight", 200}, {"ultralight", 200},
    {"semilight", 350}, {"light", 300}, {"regular", 400}, {"normal", 400},
    {"book", 400}, {"medium", 500}, {"semibold", 600}, {"demibold", 600},
    {"extrabold", 800}, {"ultrabold", 800}, {"extrablack", 950},
    {"ultrablack", 950}, {"bold", 700}, {"black", 900}, {"heavy", 900}});

  std::string normalize(std::string_view name) {
    auto result = std::string();
    result.reserve(name.size());
    for(auto c : name) {
      if(c != ' ' && c != '-' && c != '_') {
        result.push_back(static_cast<char>(
          std::tolower(static_cast<unsigned char>(c))));
      }
    }
    return result;
  }

  std::string normalize_style(std::string_view style) {
    auto result = normalize(style);
    if(result.empty()) {
      return "regular";
    }
    if(result != "regular") {
      if(auto position = result.find("regular");
          position != std::string::npos) {
        result.erase(position, 7);
      }
    }
    if(result == "oblique") {
      return "italic";
    }
    return result;
  }

  double to_weight(std::string_view style) {
    auto name = normalize(style);
    for(auto& weight : WEIGHTS) {
      if(name.find(weight.m_word) != std::string::npos) {
        return weight.m_weight;
      }
    }
    return 400;
  }

  bool is_italic(std::string_view style) {
    auto name = normalize(style);
    return name.find("italic") != std::string::npos ||
      name.find("oblique") != std::string::npos;
  }

  std::filesystem::path::string_type to_lower(
      std::filesystem::path::string_type name) {
    for(auto& c : name) {
      if(c >= 'A' && c <= 'Z') {
        c = static_cast<std::filesystem::path::value_type>(c - 'A' + 'a');
      }
    }
    return name;
  }

  bool is_font_file(const std::filesystem::path& path) {
    auto extension = normalize(path.extension().string());
    return extension == ".ttf" || extension == ".otf" ||
      extension == ".ttc" || extension == ".otc";
  }

  bool is_match(const TypefaceNames& names, const std::string& family,
      const std::string& style) {
    return (normalize(names.m_family) == family &&
      normalize_style(names.m_style) == style) ||
      (normalize(names.m_typographic_family) == family &&
      normalize_style(names.m_typographic_style) == style) ||
      (normalize(names.m_listed_family) == family &&
      normalize_style(names.m_listed_style) == style);
  }

  FontLanguage find_language(hb_font_t* font) {
    auto has = [&] (hb_codepoint_t character) {
      auto glyph = hb_codepoint_t(0);
      return hb_font_get_nominal_glyph(font, character, &glyph) != 0;
    };
    if(has(HANGUL_SYLLABLE)) {
      return FontLanguage::KOREAN;
    } else if(has(HALFWIDTH_KATAKANA)) {
      return FontLanguage::JAPANESE;
    } else if(has(CJK_IDEOGRAPH)) {
      return FontLanguage::CHINESE;
    } else if(has(DEVANAGARI_LETTER)) {
      return FontLanguage::INDIC;
    }
    return FontLanguage::ENGLISH;
  }

  std::vector<FontFace> read_faces(const std::filesystem::path& file) {
    auto faces = std::vector<FontFace>();
    auto owner = std::shared_ptr<const void>();
    auto blob = map_font_file(file, owner);
    if(!blob) {
      return faces;
    }
    auto count = hb_face_count(blob);
    for(auto index = 0u; index != count; ++index) {
      auto face = hb_face_create(blob, index);
      auto font = hb_font_create(face);
      auto language = find_language(font);
      auto instances = hb_ot_var_get_named_instance_count(face);
      faces.push_back(FontFace(file, index, std::nullopt,
        read_names(face, font, std::nullopt), language, instances == 0));
      for(auto instance = 0u; instance != instances; ++instance) {
        hb_font_set_var_named_instance(font, instance);
        faces.push_back(FontFace(file, index, instance,
          read_names(face, font, instance), language));
      }
      hb_font_destroy(font);
      hb_face_destroy(face);
    }
    hb_blob_destroy(blob);
    return faces;
  }

  QCollator make_collator() {
    return QCollator(QLocale(QLocale::English, QLocale::UnitedStates));
  }

  std::filesystem::path to_path(const QString& path) {
    return std::filesystem::path(QDir::toNativeSeparators(path).toStdWString());
  }

  std::optional<std::vector<std::filesystem::path>>&
      get_default_directories() {
    static auto directories =
      std::optional<std::vector<std::filesystem::path>>();
    return directories;
  }

  std::vector<std::filesystem::path>& get_default_files() {
    static auto files = std::vector<std::filesystem::path>();
    return files;
  }
}

FontLibrary::FontLibrary(std::vector<std::filesystem::path> directories)
  : FontLibrary(
      std::move(directories), std::vector<std::filesystem::path>()) {}

FontLibrary::FontLibrary(std::vector<std::filesystem::path> directories,
  std::vector<std::filesystem::path> files)
  : m_directories(std::move(directories)),
    m_files(std::move(files)),
    m_is_scanned(false) {}

const std::vector<std::filesystem::path>&
    FontLibrary::get_directories() const {
  return m_directories;
}

const std::vector<std::filesystem::path>& FontLibrary::get_files() const {
  return m_files;
}

std::vector<FontFace> FontLibrary::get_faces() const {
  auto lock = std::lock_guard(m_mutex);
  scan();
  return m_faces;
}

std::vector<std::vector<std::string>> FontLibrary::list_families() const {
  auto lock = std::lock_guard(m_mutex);
  scan();
  auto groups = std::vector<std::vector<QString>>(
    static_cast<std::size_t>(FontLanguage::INDIC) + 1);
  auto listed = std::unordered_set<std::string>();
  for(auto& face : m_faces) {
    auto& family = face.m_names.m_listed_family;
    if(!face.m_is_listed || family.empty() ||
        !listed.insert(family).second) {
      continue;
    }
    groups[static_cast<std::size_t>(face.m_language)].push_back(
      QString::fromStdString(family));
  }
  auto collator = make_collator();
  auto families = std::vector<std::vector<std::string>>();
  for(auto& group : groups) {
    if(group.empty()) {
      continue;
    }
    std::stable_sort(group.begin(), group.end(),
      [&] (const auto& left, const auto& right) {
        return collator.compare(left, right) < 0;
      });
    auto& names = families.emplace_back();
    for(auto& family : group) {
      names.push_back(family.toStdString());
    }
  }
  return families;
}

std::vector<std::string> FontLibrary::list_styles(
    const std::string& family) const {
  auto lock = std::lock_guard(m_mutex);
  scan();
  struct Entry {
    double m_weight;
    bool m_is_italic;
    bool m_is_normal_width;
    QString m_style;
  };
  auto entries = std::vector<Entry>();
  auto name = normalize(family);
  for(auto& face : m_faces) {
    auto& names = face.m_names;
    if(face.m_is_listed && normalize(names.m_listed_family) == name) {
      entries.push_back(Entry(names.m_weight, names.m_is_italic,
        names.m_is_normal_width,
        QString::fromStdString(names.m_listed_style)));
    }
  }
  auto collator = make_collator();
  std::stable_sort(entries.begin(), entries.end(),
    [&] (const auto& left, const auto& right) {
      if(left.m_weight != right.m_weight) {
        return left.m_weight < right.m_weight;
      } else if(left.m_is_italic != right.m_is_italic) {
        return right.m_is_italic;
      } else if(left.m_is_normal_width != right.m_is_normal_width) {
        return left.m_is_normal_width;
      }
      return collator.compare(left.m_style, right.m_style) < 0;
    });
  auto styles = std::vector<std::string>();
  for(auto& entry : entries) {
    styles.push_back(entry.m_style.toStdString());
  }
  return styles;
}

FontResolution FontLibrary::resolve(const Font& font) const {
  auto lock = std::lock_guard(m_mutex);
  scan();
  auto key =
    std::tuple(font.m_family, font.m_style, font.m_postscript_name);
  auto resolution = m_resolutions.find(key);
  if(resolution != m_resolutions.end()) {
    return resolution->second;
  }
  return m_resolutions.emplace(key, find(font)).first->second;
}

FontFallback FontLibrary::find_fallback(
    char32_t character, const TypefaceNames& names) const {
  auto lock = std::lock_guard(m_mutex);
  scan();
  auto family = normalize(names.m_listed_family);
  if(auto faces = m_families.find(family); faces != m_families.end()) {
    auto style = normalize_style(names.m_listed_style);
    for(auto index : faces->second) {
      auto& face = m_faces[index];
      if(face.m_is_listed &&
          normalize(face.m_names.m_listed_family) == family &&
          normalize_style(face.m_names.m_listed_style) == style) {
        if(auto typeface = load(index);
            typeface && typeface->has_glyph(character)) {
          return FontFallback(std::move(typeface), false);
        }
      }
    }
  }
  auto weight = names.m_weight;
  auto is_italic = names.m_is_italic;
  auto system_key =
    std::tuple(character, names.m_typographic_family, weight, is_italic);
  auto system = m_system_fallbacks.find(system_key);
  if(system == m_system_fallbacks.end()) {
    auto fallback = FontFallback();
    if(auto face = find_system_fallback(
        character, names.m_typographic_family, weight, is_italic)) {
      if(auto typeface = load(face->m_path, face->m_index);
          typeface && typeface->has_glyph(character)) {
        fallback = FontFallback(std::move(typeface), face->m_is_emboldened);
      }
    }
    system = m_system_fallbacks.emplace(system_key, std::move(fallback)).first;
  }
  if(system->second.m_typeface) {
    return system->second;
  }
  auto key = std::pair(weight, is_italic);
  auto fallbacks = m_fallbacks.find(key);
  if(fallbacks == m_fallbacks.end()) {
    fallbacks = m_fallbacks.emplace(key, std::vector<FontFallback>()).first;
    for(auto family : CHARACTER_FALLBACKS) {
      auto faces = m_families.find(normalize(family));
      if(faces == m_families.end()) {
        continue;
      }
      if(auto face = find_nearest(faces->second, weight, is_italic)) {
        if(auto typeface = load(*face)) {
          auto is_emboldened = weight >= MINIMUM_BOLD_WEIGHT &&
            typeface->get_names().m_weight < MINIMUM_BOLD_WEIGHT;
          fallbacks->second.push_back(
            FontFallback(std::move(typeface), is_emboldened));
        }
      }
    }
  }
  for(auto& fallback : fallbacks->second) {
    if(fallback.m_typeface->has_glyph(character)) {
      return fallback;
    }
  }
  return FontFallback();
}

void FontLibrary::scan() const {
  if(m_is_scanned) {
    return;
  }
  m_is_scanned = true;
  auto scanned = std::unordered_set<std::filesystem::path::string_type>();
  auto paths = std::vector<std::filesystem::path>();
  auto append = [&] (const std::vector<std::filesystem::path>& files) {
    for(auto& file : files) {
      if(scanned.insert(to_lower(file.lexically_normal().native())).second) {
        paths.push_back(file);
      }
    }
  };
  for(auto& directory : m_directories) {
    auto files = std::vector<std::filesystem::path>();
    auto error = std::error_code();
    for(auto i = std::filesystem::recursive_directory_iterator(directory,
        std::filesystem::directory_options::skip_permission_denied, error);
        !error && i != std::filesystem::recursive_directory_iterator();
        i.increment(error)) {
      if(i->is_regular_file(error) && is_font_file(i->path())) {
        files.push_back(i->path());
      }
    }
    std::sort(files.begin(), files.end());
    append(files);
  }
  append(m_files);
  auto faces = std::vector<std::vector<FontFace>>(paths.size());
  std::transform(std::execution::par, paths.begin(), paths.end(),
    faces.begin(), read_faces);
  for(auto& file : faces) {
    for(auto& face : file) {
      add(std::move(face));
    }
  }
}

void FontLibrary::add(FontFace face) const {
  auto& names = face.m_names;
  if(names.m_family.empty() && names.m_postscript_name.empty()) {
    return;
  }
  auto index = m_faces.size();
  if(!names.m_postscript_name.empty()) {
    m_postscript_names[normalize(names.m_postscript_name)].push_back(index);
  }
  auto family = normalize(names.m_family);
  m_families[family].push_back(index);
  auto typographic_family = normalize(names.m_typographic_family);
  if(typographic_family != family) {
    m_families[typographic_family].push_back(index);
  }
  auto listed_family = normalize(names.m_listed_family);
  if(!listed_family.empty() && listed_family != family &&
      listed_family != typographic_family) {
    m_families[listed_family].push_back(index);
  }
  m_faces.push_back(std::move(face));
  m_typefaces.emplace_back();
}

std::shared_ptr<const Typeface> FontLibrary::load(std::size_t index) const {
  auto& typeface = m_typefaces[index];
  if(!typeface) {
    auto& face = m_faces[index];
    typeface = Typeface::load(face.m_path, face.m_index, face.m_instance);
  }
  return typeface;
}

std::shared_ptr<const Typeface> FontLibrary::load(
    const std::filesystem::path& path, unsigned int index) const {
  auto name = to_lower(path.native());
  for(auto i = std::size_t(0); i != m_faces.size(); ++i) {
    auto& face = m_faces[i];
    if(face.m_index == index && !face.m_instance &&
        to_lower(face.m_path.native()) == name) {
      return load(i);
    }
  }
  auto& typeface = m_system_faces[std::pair(path, index)];
  if(!typeface) {
    typeface = Typeface::load(path, index);
  }
  return typeface;
}

std::optional<std::size_t> FontLibrary::find_face(const std::string& family,
    const std::string& style, bool is_nearest) const {
  auto faces = m_families.find(family);
  if(faces == m_families.end()) {
    return std::nullopt;
  }
  auto normalized_style = normalize_style(style);
  for(auto is_listed : {true, false}) {
    for(auto index : faces->second) {
      auto& face = m_faces[index];
      if(face.m_is_listed == is_listed &&
          is_match(face.m_names, family, normalized_style)) {
        return index;
      }
    }
  }
  if(!is_nearest) {
    return std::nullopt;
  }
  return find_nearest(faces->second, to_weight(style), is_italic(style));
}

std::optional<std::size_t> FontLibrary::find_nearest(
    const std::vector<std::size_t>& faces, double weight,
    bool is_italic) const {
  auto best = std::optional<std::size_t>();
  auto best_score = std::numeric_limits<double>::infinity();
  for(auto index : faces) {
    auto& names = m_faces[index].m_names;
    auto score = std::abs(names.m_weight - weight) +
      (names.m_is_italic != is_italic ? 1000 : 0);
    if(score < best_score) {
      best_score = score;
      best = index;
    }
  }
  return best;
}

FontResolution FontLibrary::find(const Font& font) const {
  auto family = normalize(font.m_family);
  auto style = normalize_style(font.m_style);
  auto from_postscript_name = [&] (const std::string& name) {
    auto faces = m_postscript_names.find(normalize(name));
    if(faces == m_postscript_names.end()) {
      return std::optional<std::size_t>();
    }
    for(auto index : faces->second) {
      if(is_match(m_faces[index].m_names, family, style)) {
        return std::optional(index);
      }
    }
    return std::optional(faces->second.front());
  };
  auto make = [&] (std::optional<std::size_t> index, FontMatch match) {
    if(!index) {
      return FontResolution();
    }
    auto typeface = load(*index);
    if(!typeface) {
      return FontResolution();
    }
    return FontResolution(std::move(typeface), match);
  };
  if(!font.m_postscript_name.empty()) {
    if(auto resolution = make(from_postscript_name(font.m_postscript_name),
        FontMatch::POSTSCRIPT_NAME); resolution.m_typeface) {
      return resolution;
    }
  }
  if(auto resolution = make(find_face(family, font.m_style, false),
      FontMatch::FAMILY_AND_STYLE); resolution.m_typeface) {
    return resolution;
  }
  if(auto resolution = make(from_postscript_name(font.m_family),
      FontMatch::POSTSCRIPT_NAME); resolution.m_typeface) {
    return resolution;
  }
  if(auto resolution = make(find_face(family, font.m_style, true),
      FontMatch::FAMILY); resolution.m_typeface) {
    return resolution;
  }
  for(auto& substitute : SUBSTITUTES) {
    if(family.starts_with(substitute.m_prefix)) {
      if(auto resolution = make(find_face(normalize(substitute.m_family),
          font.m_style, true), FontMatch::SUBSTITUTE); resolution.m_typeface) {
        return resolution;
      }
      break;
    }
  }
  for(auto fallback : FALLBACK_FAMILIES) {
    if(auto resolution = make(find_face(normalize(fallback), font.m_style,
        true), FontMatch::FALLBACK); resolution.m_typeface) {
      return resolution;
    }
  }
  for(auto index = std::size_t(0); index != m_faces.size(); ++index) {
    if(auto resolution = make(index, FontMatch::FALLBACK);
        resolution.m_typeface) {
      return resolution;
    }
  }
  return FontResolution();
}

std::vector<std::filesystem::path> Rellu::get_system_font_directories() {
  auto directories = std::vector<std::filesystem::path>();
  auto add = [&] (const QString& directory) {
    if(directory.isEmpty()) {
      return;
    }
    auto path = to_path(directory);
    if(std::find(directories.begin(), directories.end(), path) ==
        directories.end()) {
      directories.push_back(std::move(path));
    }
  };
  for(auto& directory :
      QStandardPaths::standardLocations(QStandardPaths::FontsLocation)) {
    add(directory);
  }
#ifdef Q_OS_WIN
  add(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
    "/Microsoft/Windows/Fonts");
#endif
  return directories;
}

void Rellu::set_default_font_directories(
    std::vector<std::filesystem::path> directories) {
  get_default_directories() = std::move(directories);
}

void Rellu::set_default_font_files(std::vector<std::filesystem::path> files) {
  get_default_files() = std::move(files);
}

const FontLibrary& Rellu::get_default_font_library() {
  static auto library = [] {
    auto directories = std::vector<std::filesystem::path>();
    if(auto& defaults = get_default_directories()) {
      directories = *defaults;
    }
    for(auto& directory : get_system_font_directories()) {
      if(std::find(directories.begin(), directories.end(), directory) ==
          directories.end()) {
        directories.push_back(std::move(directory));
      }
    }
    return FontLibrary(std::move(directories), get_default_files());
  }();
  return library;
}

void Rellu::prepare_default_font_library() {
  auto& library = get_default_font_library();
  static auto preparation = std::async(
    std::launch::async, [&] { library.get_faces(); });
}

const char* Rellu::to_string(FontMatch match) {
  if(match == FontMatch::POSTSCRIPT_NAME) {
    return "postscript_name";
  } else if(match == FontMatch::FAMILY_AND_STYLE) {
    return "family_and_style";
  } else if(match == FontMatch::FAMILY) {
    return "family";
  } else if(match == FontMatch::SUBSTITUTE) {
    return "substitute";
  } else if(match == FontMatch::FALLBACK) {
    return "fallback";
  }
  return "none";
}
