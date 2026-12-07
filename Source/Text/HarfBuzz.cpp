#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <QFile>
#include "HarfBuzz.hpp"

using namespace Rellu;
using namespace Rellu::Details;

namespace {
  constexpr auto STYLE_WORDS = std::array<std::string_view, 22>({"thin",
    "hairline", "extralight", "ultralight", "light", "semilight", "regular",
    "normal", "book", "medium", "semibold", "demibold", "bold", "extrabold",
    "ultrabold", "black", "heavy", "extrablack", "ultrablack", "italic",
    "oblique", "slanted"});

  constexpr auto WIDTH_WORDS = std::array<std::string_view, 9>({
    "ultracondensed", "extracondensed", "condensed", "semicondensed",
    "semiexpanded", "expanded", "extraexpanded", "ultraexpanded", "narrow"});

  constexpr auto PREFIX_WORDS =
    std::array<std::string_view, 4>({"extra", "ultra", "semi", "demi"});

  constexpr auto STYLE_AXES = std::array<hb_tag_t, 4>({
    HB_OT_TAG_VAR_AXIS_WEIGHT, HB_OT_TAG_VAR_AXIS_WIDTH,
    HB_OT_TAG_VAR_AXIS_ITALIC, HB_OT_TAG_VAR_AXIS_SLANT});

  struct WordPartition {
    std::vector<std::string> m_names;
    std::vector<std::string> m_styles;
  };

  struct MappedFile {
    QFile m_file;
    uchar* m_data = nullptr;

    ~MappedFile() {
      if(m_data) {
        m_file.unmap(m_data);
      }
    }
  };

  std::string read_name(hb_face_t* face, hb_ot_name_id_t id) {
    if(id == HB_OT_NAME_ID_INVALID) {
      return {};
    }
    auto size = hb_ot_name_get_utf8(
      face, id, HB_LANGUAGE_INVALID, nullptr, nullptr);
    if(size == 0) {
      return {};
    }
    auto name = std::string(size + 1, '\0');
    auto capacity = size + 1;
    hb_ot_name_get_utf8(face, id, HB_LANGUAGE_INVALID, &capacity, name.data());
    name.resize(capacity);
    return name;
  }

  std::string to_lower(std::string_view word) {
    auto lower = std::string(word);
    std::transform(lower.begin(), lower.end(), lower.begin(),
      [] (auto c) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      });
    return lower;
  }

  bool is_style_word(std::string_view word) {
    auto lower = to_lower(word);
    return std::find(STYLE_WORDS.begin(), STYLE_WORDS.end(), lower) !=
      STYLE_WORDS.end();
  }

  bool is_listed_style_word(std::string_view word) {
    auto lower = to_lower(word);
    return is_style_word(lower) ||
      std::find(WIDTH_WORDS.begin(), WIDTH_WORDS.end(), lower) !=
        WIDTH_WORDS.end();
  }

  bool is_compound(std::string_view prefix, std::string_view word) {
    return std::find(PREFIX_WORDS.begin(), PREFIX_WORDS.end(),
      to_lower(prefix)) != PREFIX_WORDS.end() &&
        is_listed_style_word(to_lower(prefix) + to_lower(word));
  }

  std::vector<std::string> split_words(std::string_view name) {
    auto words = std::vector<std::string>();
    auto start = std::size_t(0);
    while(start < name.size()) {
      auto end = name.find(' ', start);
      if(end == std::string_view::npos) {
        end = name.size();
      }
      if(end != start) {
        words.emplace_back(name.substr(start, end - start));
      }
      start = end + 1;
    }
    return words;
  }

  std::string join_words(const std::vector<std::string>& words) {
    auto result = std::string();
    for(auto& word : words) {
      if(!result.empty()) {
        result.push_back(' ');
      }
      result += word;
    }
    return result;
  }

  WordPartition partition_words(const std::vector<std::string>& words) {
    auto partition = WordPartition();
    for(auto i = std::size_t(0); i != words.size(); ++i) {
      if(i + 1 != words.size() && is_compound(words[i], words[i + 1])) {
        partition.m_styles.push_back(words[i] + ' ' + words[i + 1]);
        ++i;
      } else if(is_listed_style_word(words[i])) {
        partition.m_styles.push_back(words[i]);
      } else {
        partition.m_names.push_back(words[i]);
      }
    }
    return partition;
  }

  void split_instance(const std::string& name, std::string& family,
      std::string& style) {
    auto end = name.size();
    while(end != 0) {
      auto start = name.rfind(' ', end - 1);
      auto word_start = start == std::string::npos ? 0 : start + 1;
      if(!is_style_word(std::string_view(name).substr(
          word_start, end - word_start)) || word_start == 0) {
        break;
      }
      end = start;
    }
    family = name.substr(0, end);
    style = end == name.size() ? std::string() : name.substr(end + 1);
    if(style.empty()) {
      style = "Regular";
    }
  }

  bool is_normal_width(std::string_view style) {
    auto words = split_words(style);
    for(auto i = std::size_t(0); i != words.size(); ++i) {
      auto word = to_lower(words[i]);
      if(i + 1 != words.size() && is_compound(words[i], words[i + 1])) {
        word += to_lower(words[i + 1]);
        ++i;
      }
      if(std::find(WIDTH_WORDS.begin(), WIDTH_WORDS.end(), word) !=
          WIDTH_WORDS.end()) {
        return false;
      }
    }
    return true;
  }

  void list_static(TypefaceNames& names, hb_face_t* face) {
    if(auto family = read_name(face, HB_OT_NAME_ID_WWS_FAMILY);
        !family.empty()) {
      names.m_listed_family = family;
      names.m_listed_style = read_name(face, HB_OT_NAME_ID_WWS_SUBFAMILY);
      if(names.m_listed_style.empty()) {
        names.m_listed_style = names.m_typographic_style;
      }
      if(names.m_listed_style.empty()) {
        names.m_listed_style = "Regular";
      }
      return;
    }
    auto words = split_words(names.m_typographic_family);
    auto moved = std::vector<std::string>();
    while(words.size() > 1) {
      auto size = words.size();
      if(size > 2 && is_compound(words[size - 2], words[size - 1])) {
        moved.insert(moved.begin(), words[size - 2] + ' ' + words[size - 1]);
        words.resize(size - 2);
      } else if(is_listed_style_word(words.back())) {
        moved.insert(moved.begin(), words.back());
        words.pop_back();
      } else {
        break;
      }
    }
    names.m_listed_family = join_words(words);
    auto& style = names.m_typographic_style;
    if(!style.empty() && (moved.empty() || to_lower(style) != "regular")) {
      moved.push_back(style);
    }
    names.m_listed_style = moved.empty() ? "Regular" : join_words(moved);
  }

  std::string get_instance_suffix(hb_face_t* face, unsigned int instance) {
    auto subfamily = read_name(face,
      hb_ot_var_named_instance_get_subfamily_name_id(face, instance));
    return join_words(partition_words(split_words(subfamily)).m_names);
  }

  std::vector<float> get_shape_coordinates(
      hb_face_t* face, unsigned int instance) {
    auto count = hb_ot_var_get_axis_count(face);
    auto axes = std::vector<hb_ot_var_axis_info_t>(count);
    hb_ot_var_get_axis_infos(face, 0, &count, axes.data());
    auto values = std::vector<float>(axes.size());
    auto length = static_cast<unsigned int>(values.size());
    hb_ot_var_named_instance_get_design_coords(
      face, instance, &length, values.data());
    auto coordinates = std::vector<float>();
    for(auto i = std::size_t(0); i != axes.size() && i != length; ++i) {
      if(std::find(STYLE_AXES.begin(), STYLE_AXES.end(), axes[i].tag) ==
          STYLE_AXES.end()) {
        coordinates.push_back(values[i]);
      }
    }
    return coordinates;
  }

  std::string find_shared_suffix(hb_face_t* face, unsigned int instance) {
    auto coordinates = get_shape_coordinates(face, instance);
    auto suffixes = std::vector<std::pair<std::string, int>>();
    auto count = hb_ot_var_get_named_instance_count(face);
    for(auto other = 0u; other != count; ++other) {
      if(other == instance ||
          get_shape_coordinates(face, other) != coordinates) {
        continue;
      }
      auto suffix = get_instance_suffix(face, other);
      if(suffix.empty()) {
        continue;
      }
      auto entry = std::find_if(suffixes.begin(), suffixes.end(),
        [&] (const auto& candidate) {
          return candidate.first == suffix;
        });
      if(entry == suffixes.end()) {
        suffixes.emplace_back(std::move(suffix), 1);
      } else {
        ++entry->second;
      }
    }
    auto best = std::string();
    auto best_count = 0;
    for(auto& [suffix, occurrences] : suffixes) {
      if(occurrences > best_count) {
        best = suffix;
        best_count = occurrences;
      }
    }
    return best;
  }

  void list_instance(
      TypefaceNames& names, hb_face_t* face, unsigned int instance) {
    auto partition = partition_words(split_words(names.m_typographic_style));
    auto suffix = join_words(partition.m_names);
    if(suffix.empty()) {
      suffix = find_shared_suffix(face, instance);
    }
    names.m_listed_family = names.m_typographic_family;
    if(!suffix.empty()) {
      names.m_listed_family += ' ' + suffix;
    }
    names.m_listed_style = partition.m_styles.empty() ? "Regular" :
      join_words(partition.m_styles);
  }
}

hb_blob_t* Details::map_font_file(
    const std::filesystem::path& path, std::shared_ptr<const void>& owner) {
  auto file = std::make_shared<MappedFile>();
  file->m_file.setFileName(QString::fromStdU16String(path.u16string()));
  if(!file->m_file.open(QIODevice::ReadOnly)) {
    return nullptr;
  }
  auto size = file->m_file.size();
  if(size <= 0 || size > 0x7FFFFFFF) {
    return nullptr;
  }
  file->m_data = file->m_file.map(0, size);
  if(!file->m_data) {
    return nullptr;
  }
  owner = file;
  return hb_blob_create(reinterpret_cast<const char*>(file->m_data),
    static_cast<unsigned int>(size), HB_MEMORY_MODE_READONLY, nullptr,
    nullptr);
}

TypefaceNames Details::read_names(
    hb_face_t* face, hb_font_t* font, std::optional<unsigned int> instance) {
  auto names = TypefaceNames();
  names.m_family = read_name(face, HB_OT_NAME_ID_FONT_FAMILY);
  names.m_style = read_name(face, HB_OT_NAME_ID_FONT_SUBFAMILY);
  names.m_typographic_family =
    read_name(face, HB_OT_NAME_ID_TYPOGRAPHIC_FAMILY);
  if(names.m_typographic_family.empty()) {
    names.m_typographic_family = names.m_family;
  }
  names.m_typographic_style =
    read_name(face, HB_OT_NAME_ID_TYPOGRAPHIC_SUBFAMILY);
  if(names.m_typographic_style.empty()) {
    names.m_typographic_style = names.m_style;
  }
  names.m_postscript_name = read_name(face, HB_OT_NAME_ID_POSTSCRIPT_NAME);
  if(instance) {
    auto subfamily = read_name(face,
      hb_ot_var_named_instance_get_subfamily_name_id(face, *instance));
    names.m_typographic_style = subfamily;
    split_instance(names.m_typographic_family + ' ' + subfamily,
      names.m_family, names.m_style);
    names.m_postscript_name = read_name(face,
      hb_ot_var_named_instance_get_postscript_name_id(face, *instance));
    list_instance(names, face, *instance);
  } else {
    list_static(names, face);
  }
  names.m_is_normal_width = is_normal_width(names.m_listed_style);
  names.m_weight = hb_style_get_value(font, HB_STYLE_TAG_WEIGHT);
  names.m_is_italic = hb_style_get_value(font, HB_STYLE_TAG_ITALIC) > 0.5 ||
    hb_style_get_value(font, HB_STYLE_TAG_SLANT_ANGLE) != 0;
  return names;
}
