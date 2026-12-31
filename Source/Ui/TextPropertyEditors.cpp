#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <variant>
#include <QRegularExpression>
#include <QUrl>
#include "Rellu/Commands/CompositeCommand.hpp"
#include "Rellu/Text/TextLayout.hpp"
#include "Rellu/Ui/TextPropertyEditors.hpp"

using namespace Rellu;

namespace {
  constexpr auto MINIMUM_SIZE = 1.0;
  constexpr auto MAXIMUM_SIZE = 1000.0;
  constexpr auto MINIMUM_LETTER_SPACING = -299.0;
  constexpr auto MAXIMUM_LETTER_SPACING = 9999.0;
  constexpr auto MAXIMUM_SPACING = 999999.0;
  constexpr auto MINIMUM_BOLD_WEIGHT = 600.0;
  constexpr auto REGULAR_WEIGHT = 400.0;
  constexpr auto BOLD_WEIGHT = 700.0;

  std::optional<double> get_number(const PropertyValue& value) {
    if(auto number = std::get_if<double>(&value); number &&
        std::isfinite(*number)) {
      return *number;
    } else if(auto integer = std::get_if<int>(&value)) {
      return static_cast<double>(*integer);
    }
    return std::nullopt;
  }

  bool is_label_character(QChar c) {
    return c == '-' || (c.unicode() < 0x80 ?
      (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') : c.isLetterOrNumber());
  }

  bool is_valid_domain(const QString& domain) {
    auto labels = domain.split('.');
    if(labels.size() < 2) {
      return false;
    }
    for(auto& label : labels) {
      if(label.isEmpty() || label.startsWith('-') || label.endsWith('-') ||
          !std::all_of(label.begin(), label.end(), is_label_character)) {
        return false;
      }
    }
    auto& top = labels.back();
    return top.size() >= 2 && std::all_of(top.begin(), top.end(),
      [] (const auto& c) { return c.isLetter(); });
  }

  std::optional<int> get_index(const PropertyValue& value, int count) {
    auto choice = std::get_if<Choice>(&value);
    if(!choice || choice->m_index < 0 || choice->m_index >= count) {
      return std::nullopt;
    }
    return choice->m_index;
  }

  bool is_edited(const Document& document, const std::vector<NodeId>& nodes,
      const TextSelection* selection) {
    if(!selection || nodes.size() != 1 || !selection->is_editing() ||
        selection->get_node() != nodes.front()) {
      return false;
    }
    auto node = document.find(nodes.front());
    return node && node->get_text();
  }

  TextSelection* find_selection(const TextSelectionSource& source) {
    if(!source) {
      return nullptr;
    }
    return source();
  }

  const Text* find_first_text(
      const Document& document, const std::vector<NodeId>& nodes) {
    for(auto& id : nodes) {
      if(auto node = document.find(id); node && node->get_text()) {
        return node->get_text();
      }
    }
    return nullptr;
  }

  void remember(const Document& document, const std::vector<NodeId>& nodes,
      TextSelection* selection, const TextStyleEdit& edit) {
    if(!selection || edit.m_hyperlink) {
      return;
    }
    auto text = find_first_text(document, nodes);
    auto style = find_text_style(document, nodes, selection);
    if(text && style) {
      selection->set_last_style(
        edit_style(*style, edit), text->m_paragraph_style);
      selection->remember_appearance(*text);
    }
  }

  TextRange get_range(const Text& text, const TextSelection& selection) {
    auto size = text.m_content->size();
    auto range = selection.get_range();
    return TextRange(
      std::min(range.m_start, size), std::min(range.m_end, size));
  }

  bool is_caret(const Text& text, const TextSelection& selection) {
    auto range = get_range(text, selection);
    return range.m_start == range.m_end && !text.m_content->empty();
  }

  bool is_found(FontMatch match) {
    return match == FontMatch::POSTSCRIPT_NAME ||
      match == FontMatch::FAMILY_AND_STYLE || match == FontMatch::FAMILY;
  }

  TextStyleEdit make_font_edit(const FontLibrary& library, Font font) {
    auto edit = TextStyleEdit();
    font.m_postscript_name.clear();
    auto resolution = library.resolve(font);
    if(resolution.m_typeface && is_found(resolution.m_match)) {
      auto& names = resolution.m_typeface->get_names();
      edit.m_family = names.m_listed_family;
      edit.m_style = names.m_listed_style;
      edit.m_postscript_name = names.m_postscript_name;
    } else {
      edit.m_family = font.m_family;
      edit.m_style = font.m_style;
    }
    return edit;
  }

  const TypefaceNames* find_weight(const std::vector<TypefaceNames>& faces,
      double weight, auto is_candidate) {
    auto best = static_cast<const TypefaceNames*>(nullptr);
    for(auto& face : faces) {
      if(!is_candidate(face)) {
        continue;
      }
      if(!best) {
        best = &face;
        continue;
      }
      auto distance = std::abs(face.m_weight - weight);
      auto best_distance = std::abs(best->m_weight - weight);
      if(distance < best_distance ||
          (distance == best_distance && face.m_weight > best->m_weight)) {
        best = &face;
      }
    }
    return best;
  }

  std::string find_closest_style(const FontLibrary& library, const Font& font,
      const std::string& family) {
    auto faces = std::vector<TypefaceNames>();
    auto name = QString::fromStdString(family);
    for(auto& face : library.get_faces()) {
      if(face.m_is_listed && QString::fromStdString(
          face.m_names.m_listed_family).compare(name, Qt::CaseInsensitive) ==
            0) {
        faces.push_back(face.m_names);
      }
    }
    if(faces.empty()) {
      return font.m_style;
    }
    for(auto& face : faces) {
      if(face.m_listed_style == font.m_style) {
        return font.m_style;
      }
    }
    auto is_bold = false;
    auto is_italic = false;
    if(auto resolution = library.resolve(font); resolution.m_typeface) {
      auto& names = resolution.m_typeface->get_names();
      is_bold = names.m_weight >= MINIMUM_BOLD_WEIGHT;
      is_italic = names.m_is_italic;
    }
    auto regular = find_weight(faces, REGULAR_WEIGHT, [] (const auto& face) {
      return !face.m_is_italic && face.m_is_normal_width;
    });
    if(regular && (regular->m_weight >= MINIMUM_BOLD_WEIGHT) == is_bold &&
        !is_italic) {
      return regular->m_listed_style;
    }
    auto has_italic = std::any_of(faces.begin(), faces.end(),
      [] (const auto& face) {
        return face.m_is_italic;
      });
    auto closest = find_weight(faces, is_bold ? BOLD_WEIGHT : REGULAR_WEIGHT,
      [&] (const auto& face) {
        return (!has_italic || face.m_is_italic == is_italic) &&
          face.m_is_normal_width;
      });
    if(!closest) {
      return font.m_style;
    }
    return closest->m_listed_style;
  }

  PropertySetter make_style_setter(TextSelectionSource source,
      TextLayouter layouter, auto make_edit, std::string label = {},
      bool is_unlinking = true) {
    return [=] (const Document& document, const std::vector<NodeId>& nodes,
        const PropertyValue& value) -> std::unique_ptr<Command> {
      auto selection = find_selection(source);
      auto edit = make_edit(document, nodes, selection, value);
      if(!edit) {
        return nullptr;
      }
      if(is_unlinking) {
        edit->m_character_style = CharacterStyleId();
      }
      return make_text_style_command(
        document, nodes, selection, std::move(*edit), layouter, label);
    };
  }

  PropertySetter make_simple_style_setter(TextSelectionSource source,
      TextLayouter layouter, auto make_edit, bool is_unlinking = true) {
    return make_style_setter(std::move(source), std::move(layouter),
      [=] (const Document&, const std::vector<NodeId>&,
          const TextSelection*, const PropertyValue& value) {
        return make_edit(value);
      }, std::string(), is_unlinking);
  }

  PropertySetter make_paragraph_setter(TextSelectionSource source,
      TextLayouter layouter, auto make_edit, bool is_unlinking = false,
      TextMeasurer measurer = TextMeasurer()) {
    return [=] (const Document& document, const std::vector<NodeId>& nodes,
        const PropertyValue& value) -> std::unique_ptr<Command> {
      if(nodes.empty()) {
        return nullptr;
      }
      auto edit = make_edit(value);
      if(!edit) {
        return nullptr;
      }
      if(auto selection = find_selection(source)) {
        if(auto text = find_first_text(document, nodes)) {
          selection->set_last_style(
            *find_text_style(document, nodes, selection),
            edit_paragraph_style(*text, *edit).m_paragraph_style);
          selection->remember_appearance(*text);
        }
      }
      auto command = std::make_unique<SetParagraphStyleCommand>(
        nodes, std::move(*edit), layouter, measurer);
      if(!is_unlinking) {
        return command;
      }
      auto label = command->get_label();
      auto unlink = TextStyleEdit();
      unlink.m_character_style = CharacterStyleId();
      auto commands = std::vector<std::unique_ptr<Command>>();
      commands.push_back(std::move(command));
      commands.push_back(std::make_unique<SetTextStyleCommand>(
        nodes, std::move(unlink), layouter));
      return std::make_unique<CompositeCommand>(
        std::move(label), std::move(commands));
    };
  }

  TextMeasurer make_frame_measurer(
      const FontLibrary& library, TextMeasurer measurer) {
    return [library = &library, measurer = std::move(measurer)] (
        const Text& text) {
      auto bounds = measurer(text);
      if(!std::holds_alternative<PositionedFrame>(text.m_frame)) {
        return bounds;
      }
      auto left = std::numeric_limits<double>::infinity();
      auto right = -std::numeric_limits<double>::infinity();
      for(auto& line : measure_lines(text, *library)) {
        left = std::min(left, line.m_carets.front());
        right = std::max(right, line.m_carets.back());
      }
      bounds.m_width = std::max(bounds.m_width, std::ceil(right - left));
      return bounds;
    };
  }

  PropertyEditor make_editor(PropertySetter setter,
      std::optional<double> minimum = std::nullopt,
      std::optional<double> maximum = std::nullopt) {
    auto editor = PropertyEditor();
    editor.m_setter = std::move(setter);
    editor.m_minimum = minimum;
    editor.m_maximum = maximum;
    return editor;
  }
}

void Rellu::add_text_property_editors(PropertyEditors& editors,
    const FontLibrary& library, TextMeasurer measurer,
    TextSelectionSource selection) {
  auto layouter = make_text_layouter(library);
  editors.add("text.family", make_editor(make_style_setter(selection,
    layouter, [library = &library] (const Document& document,
        const std::vector<NodeId>& nodes, const TextSelection* selection,
        const PropertyValue& value) -> std::optional<TextStyleEdit> {
      auto family = std::get_if<QString>(&value);
      auto style = find_text_style(document, nodes, selection);
      if(!family || family->trimmed().isEmpty() || !style) {
        return std::nullopt;
      }
      auto font = style->m_font;
      font.m_family = family->trimmed().toStdString();
      font.m_style = find_closest_style(*library, style->m_font, font.m_family);
      return make_font_edit(*library, std::move(font));
    }, "Font Family")));
  editors.add("text.style", make_editor(make_style_setter(selection,
    layouter, [library = &library] (const Document& document,
        const std::vector<NodeId>& nodes, const TextSelection* selection,
        const PropertyValue& value) -> std::optional<TextStyleEdit> {
      auto name = std::get_if<QString>(&value);
      auto style = find_text_style(document, nodes, selection);
      if(!name || name->trimmed().isEmpty() || !style) {
        return std::nullopt;
      }
      auto font = style->m_font;
      font.m_style = name->trimmed().toStdString();
      return make_font_edit(*library, std::move(font));
    }, "Font Style")));
  editors.add("text.size", make_editor(make_simple_style_setter(selection,
    layouter, [] (const PropertyValue& value) -> std::optional<TextStyleEdit> {
      auto size = get_number(value);
      if(!size || !(*size > 0)) {
        return std::nullopt;
      }
      auto edit = TextStyleEdit();
      edit.m_size = std::min(*size, MAXIMUM_SIZE);
      return edit;
    }), MINIMUM_SIZE, MAXIMUM_SIZE));
  editors.add("text.letter_spacing", make_editor(make_simple_style_setter(
    selection, layouter,
    [] (const PropertyValue& value) -> std::optional<TextStyleEdit> {
      auto spacing = get_number(value);
      if(!spacing) {
        return std::nullopt;
      }
      auto edit = TextStyleEdit();
      edit.m_letter_spacing = std::clamp(
        std::round(*spacing), MINIMUM_LETTER_SPACING, MAXIMUM_LETTER_SPACING);
      return edit;
    }), MINIMUM_LETTER_SPACING, MAXIMUM_LETTER_SPACING));
  editors.add("text.color", make_editor(make_simple_style_setter(selection,
    layouter, [] (const PropertyValue& value) -> std::optional<TextStyleEdit> {
      auto color = std::get_if<Color>(&value);
      if(!color) {
        return std::nullopt;
      }
      auto edit = TextStyleEdit();
      edit.m_color = *color;
      return edit;
    }, false)));
  editors.add("text.underline", make_editor(make_simple_style_setter(
    selection, layouter,
    [] (const PropertyValue& value) -> std::optional<TextStyleEdit> {
      auto is_set = std::get_if<bool>(&value);
      if(!is_set) {
        return std::nullopt;
      }
      auto edit = TextStyleEdit();
      edit.m_is_underlined = *is_set;
      return edit;
    })));
  editors.add("text.strikethrough", make_editor(make_simple_style_setter(
    selection, layouter,
    [] (const PropertyValue& value) -> std::optional<TextStyleEdit> {
      auto is_set = std::get_if<bool>(&value);
      if(!is_set) {
        return std::nullopt;
      }
      auto edit = TextStyleEdit();
      edit.m_is_struck_through = *is_set;
      return edit;
    })));
  editors.add("text.transform", make_editor(make_simple_style_setter(
    selection, layouter,
    [] (const PropertyValue& value) -> std::optional<TextStyleEdit> {
      auto index = get_index(value, 4);
      if(!index) {
        return std::nullopt;
      }
      auto edit = TextStyleEdit();
      edit.m_transform = static_cast<TextTransform>(*index);
      return edit;
    })));
  editors.add("text.script", make_editor(make_simple_style_setter(selection,
    layouter, [] (const PropertyValue& value) -> std::optional<TextStyleEdit> {
      auto index = get_index(value, 3);
      if(!index) {
        return std::nullopt;
      }
      auto edit = TextStyleEdit();
      edit.m_script = static_cast<TextScript>(*index);
      return edit;
    })));
  editors.add("text.hyperlink", make_editor(make_simple_style_setter(
    selection, layouter,
    [] (const PropertyValue& value) -> std::optional<TextStyleEdit> {
      auto url = std::get_if<QString>(&value);
      if(!url) {
        return std::nullopt;
      }
      auto edit = TextStyleEdit();
      edit.m_hyperlink = url->toStdString();
      edit.m_is_underlined = !url->isEmpty();
      return edit;
    })));
  editors.add("text.alignment", make_editor(make_paragraph_setter(selection,
    layouter,
    [] (const PropertyValue& value) -> std::optional<ParagraphStyleEdit> {
      auto index = get_index(value, 3);
      if(!index) {
        return std::nullopt;
      }
      auto edit = ParagraphStyleEdit();
      edit.m_alignment = static_cast<TextAlignment>(*index);
      return edit;
    }, false, measurer)));
  editors.add("text.line_height", make_editor(make_paragraph_setter(selection,
    layouter,
    [] (const PropertyValue& value) -> std::optional<ParagraphStyleEdit> {
      auto height = get_number(value);
      if(!height) {
        return std::nullopt;
      }
      auto edit = ParagraphStyleEdit();
      if(*height > 0) {
        edit.m_line_height = std::optional<double>(*height);
      } else {
        edit.m_line_height = std::optional<double>();
      }
      return edit;
    }, true), 0.0, MAXIMUM_SPACING));
  editors.add("text.paragraph_spacing", make_editor(make_paragraph_setter(
    selection, layouter,
    [] (const PropertyValue& value) -> std::optional<ParagraphStyleEdit> {
      auto spacing = get_number(value);
      if(!spacing || *spacing < 0) {
        return std::nullopt;
      }
      auto edit = ParagraphStyleEdit();
      edit.m_paragraph_spacing = *spacing;
      return edit;
    }, true), 0.0, MAXIMUM_SPACING));
  editors.add("text.frame", make_editor(
    [measurer = make_frame_measurer(library, std::move(measurer)),
        library = &library] (const Document& document,
        const std::vector<NodeId>& nodes,
        const PropertyValue& value) -> std::unique_ptr<Command> {
      auto index = get_index(value, 3);
      if(!index || nodes.empty()) {
        return nullptr;
      }
      if(nodes.size() == 1) {
        auto node = document.find(nodes.front());
        if(!node || node->get_text() && node->get_text()->m_content->empty()) {
          return nullptr;
        }
      }
      auto kind = TextFrameKind::AUTO_WIDTH;
      if(*index == 1) {
        kind = TextFrameKind::AUTO_HEIGHT;
      } else if(*index == 2) {
        kind = TextFrameKind::FIXED_SIZE;
      }
      return std::make_unique<SetTextFrameCommand>(nodes, kind, measurer,
        [=] (const Text& text) {
          return find_wraps(text, *library);
        });
    }));
}

std::optional<TextStyle> Rellu::find_text_style(const Document& document,
    const std::vector<NodeId>& nodes, const TextSelection* selection) {
  if(!is_edited(document, nodes, selection)) {
    selection = nullptr;
  }
  for(auto& id : nodes) {
    if(auto node = document.find(id); node && node->get_text()) {
      auto& text = *node->get_text();
      if(!selection) {
        return get_style(text, TextRange(0, text.m_content->size()));
      }
      if(auto& pending = selection->get_pending_style();
          pending && is_caret(text, *selection)) {
        return *pending;
      }
      return get_style(text, get_range(text, *selection));
    }
  }
  return std::nullopt;
}

std::unique_ptr<Command> Rellu::make_text_style_command(
    const Document& document, const std::vector<NodeId>& nodes,
    TextSelection* selection, TextStyleEdit edit, TextLayouter layouter,
    std::string label) {
  if(nodes.empty()) {
    return nullptr;
  }
  remember(document, nodes, selection, edit);
  if(is_edited(document, nodes, selection)) {
    auto& text = *document.get(nodes.front()).get_text();
    if(is_caret(text, *selection)) {
      selection->set_pending_style(edit_style(
        *find_text_style(document, nodes, selection), edit));
      if(edit.m_hyperlink) {
        selection->set_pending_hyperlink(*edit.m_hyperlink);
      }
      return nullptr;
    }
    auto range = get_range(text, *selection);
    if(range.m_start != range.m_end) {
      return std::make_unique<SetTextStyleCommand>(nodes.front(), range,
        std::move(edit), std::move(layouter), std::move(label));
    }
  }
  return std::make_unique<SetTextStyleCommand>(
    nodes, std::move(edit), std::move(layouter), std::move(label));
}

std::unique_ptr<Command> Rellu::make_text_style_command(
    const Document& document, const std::vector<NodeId>& nodes,
    TextSelection* selection, std::string label, TextStyleEditor editor,
    TextLayouter layouter) {
  if(nodes.empty()) {
    return nullptr;
  }
  if(auto style = find_text_style(document, nodes, selection)) {
    remember(document, nodes, selection, editor(*style));
  }
  if(is_edited(document, nodes, selection)) {
    auto& text = *document.get(nodes.front()).get_text();
    if(is_caret(text, *selection)) {
      auto style = *find_text_style(document, nodes, selection);
      selection->set_pending_style(edit_style(style, editor(style)));
      return nullptr;
    }
    auto range = get_range(text, *selection);
    if(range.m_start != range.m_end) {
      return std::make_unique<RestyleTextCommand>(nodes.front(), range,
        std::move(label), std::move(editor), std::move(layouter));
    }
  }
  return std::make_unique<RestyleTextCommand>(nodes, std::move(label),
    std::move(editor), std::move(layouter));
}

TextLayouter Rellu::make_text_layouter(const FontLibrary& library) {
  return [library = &library] (const Text& text) {
    return store_layout(text, *library);
  };
}

QStringList Rellu::list_font_families(const FontLibrary& library) {
  auto families = QStringList();
  for(auto& group : library.list_families()) {
    if(!families.isEmpty()) {
      families.push_back(QString());
    }
    for(auto& family : group) {
      families.push_back(QString::fromStdString(family));
    }
  }
  return families;
}

HyperlinkValidity Rellu::check_hyperlink(const QString& url) {
  auto start = qsizetype(0);
  while(start != url.size() && (url[start].isSpace() || url[start] == ',' ||
      url[start] == '#')) {
    ++start;
  }
  auto trimmed = url.mid(start).trimmed();
  if(trimmed.isEmpty()) {
    return HyperlinkValidity::EMPTY;
  }
  auto domain = QString();
  if(trimmed.startsWith("https://")) {
    domain = trimmed.mid(8);
    auto end = domain.indexOf(QRegularExpression("[/?#]"));
    if(end != -1) {
      domain.truncate(end);
    }
  } else if(trimmed.startsWith("mailto:")) {
    auto address = trimmed.mid(7);
    if(auto end = address.indexOf('?'); end != -1) {
      address.truncate(end);
    }
    auto at = address.lastIndexOf('@');
    if(at <= 0) {
      return HyperlinkValidity::INVALID_DOMAIN;
    }
    domain = address.mid(at + 1);
  } else {
    return HyperlinkValidity::INVALID_PROTOCOL;
  }
  if(!is_valid_domain(domain)) {
    return HyperlinkValidity::INVALID_DOMAIN;
  } else if(!QUrl(trimmed).isValid()) {
    return HyperlinkValidity::INVALID;
  }
  return HyperlinkValidity::VALID;
}

bool Rellu::is_valid_hyperlink(const QString& url) {
  auto validity = check_hyperlink(url);
  return validity == HyperlinkValidity::EMPTY ||
    validity == HyperlinkValidity::VALID;
}

QStringList Rellu::list_font_styles(
    const FontLibrary& library, const QString& family) {
  auto styles = QStringList();
  for(auto& style : library.list_styles(family.toStdString())) {
    styles.push_back(QString::fromStdString(style));
  }
  return styles;
}
