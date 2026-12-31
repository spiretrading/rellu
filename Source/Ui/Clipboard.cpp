#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <QBuffer>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QUrl>
#include <QUuid>
#include "Rellu/Commands/ArtboardCommands.hpp"
#include "Rellu/Commands/ArtboardPlacement.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CompositeCommand.hpp"
#include "Rellu/Commands/CopyNames.hpp"
#include "Rellu/Commands/CreationCommands.hpp"
#include "Rellu/Commands/EffectCommands.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/Layouts.hpp"
#include "Rellu/Commands/Locks.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/StyleCommands.hpp"
#include "Rellu/Commands/TextCommands.hpp"
#include "Rellu/Io/SvgExport.hpp"
#include "Rellu/Io/SvgImport.hpp"
#include "Rellu/Io/TiffDecoder.hpp"
#include "Rellu/Io/XdClipboard.hpp"
#include "Rellu/Localization/Localization.hpp"
#include "Rellu/Model/ReferenceResolution.hpp"
#include "Rellu/Model/Transaction.hpp"
#include "Rellu/Text/FontLibrary.hpp"
#include "Rellu/Ui/Clipboard.hpp"
#include "NativeFormats.hpp"

using namespace Rellu;

namespace {
  using Mapping = std::unordered_map<NodeId, NodeId>;

  const auto DROP_EFFECT_TYPE = QStringLiteral(
    "application/x-qt-windows-mime;value=\"Preferred DropEffect\"");
  const auto XD_TYPE = QStringLiteral(
    "application/x-qt-windows-mime;value=\"%1\"").arg(QString::fromLatin1(
      XD_CLIPBOARD_FORMAT.data(),
      static_cast<qsizetype>(XD_CLIPBOARD_FORMAT.size())));
  const auto SVG_TYPE = QStringLiteral(
    "application/x-qt-windows-mime;value=\"Scalable Vector Graphics\"");
  const auto TEXT_TYPE = QStringLiteral("text/plain");
  const auto IMAGE_TYPE = QStringLiteral("application/x-qt-image");
  const auto IMAGE_DIRECTORY = QStringLiteral("Rellu Clipboard");
  constexpr auto TEXT_FRAME_SIZE = 300.0;
  constexpr auto SEQUENCE_PADDING = 10.0;
  constexpr auto MAXIMUM_LINKS = 64;
  constexpr auto MINIMUM_OVERLAP = 10.0;
  constexpr auto ROUNDING_TOLERANCE = 0.001;

  void remap(NodeId& id, const Mapping& mapping) {
    if(auto entry = mapping.find(id); entry != mapping.end()) {
      id = entry->second;
    }
  }

  void remap(std::vector<NodeId>& ids, const Mapping& mapping) {
    for(auto& id : ids) {
      remap(id, mapping);
    }
  }

  template<typename V>
  void remap_keys(std::map<NodeId, V>& map, const Mapping& mapping) {
    auto remapped = std::map<NodeId, V>();
    for(auto& entry : map) {
      auto key = entry.first;
      remap(key, mapping);
      remapped.emplace(key, std::move(entry.second));
    }
    map = std::move(remapped);
  }

  void remap(std::map<NodeId, NodeId>& map, const Mapping& mapping) {
    remap_keys(map, mapping);
    for(auto& entry : map) {
      remap(entry.second, mapping);
    }
  }

  void remap(SyncMap& map, const Mapping& mapping) {
    auto remapped = SyncMap();
    for(auto [id, source] : map) {
      remap(id, mapping);
      remap(source, mapping);
      remapped.emplace(id, source);
    }
    map = std::move(remapped);
  }

  void remap(Overrides& overrides, const Mapping& mapping) {
    remap(overrides.m_added, mapping);
    remap(overrides.m_removed, mapping);
    remap(overrides.m_reordered, mapping);
    remap_keys(overrides.m_properties, mapping);
    remap(overrides.m_owners, mapping);
  }

  void remap(Payload& payload, const Mapping& mapping) {
    if(auto reference = std::get_if<Reference>(&payload)) {
      remap(reference->m_source, mapping);
    } else if(auto group = std::get_if<Group>(&payload)) {
      if(group->m_stack) {
        remap_keys(group->m_stack->m_spacing, mapping);
      }
      if(group->m_mask) {
        for(auto& shape : group->m_mask->m_shapes) {
          remap(shape.m_id, mapping);
          auto ids = Mapping();
          for(auto& id : get_ids(shape.m_layers)) {
            auto renewed = id;
            remap(renewed, mapping);
            ids.emplace(id, renewed);
          }
          shape.m_layers = renew_ids(shape.m_layers, ids);
        }
      }
      if(auto& instance = group->m_component_instance) {
        remap(instance->m_component, mapping);
        remap(instance->m_sync_map, mapping);
        remap(instance->m_overrides, mapping);
        for(auto& state : instance->m_states) {
          remap(state.m_tree, mapping);
          remap(state.m_sync_map, mapping);
          remap(state.m_overrides, mapping);
        }
      }
    }
  }

  void add_new_ids(
      const NodeId& id, const Payload& payload, Mapping& mapping) {
    mapping.emplace(id, generate_node_id());
    auto group = std::get_if<Group>(&payload);
    if(!group || !group->m_mask) {
      return;
    }
    for(auto& shape : group->m_mask->m_shapes) {
      auto ids = get_ids(shape.m_layers);
      ids.push_back(shape.m_id);
      for(auto& id : ids) {
        if(!id.is_nil()) {
          mapping.emplace(id, generate_node_id());
        }
      }
    }
  }

  NodeId* get_destination(Action& action) {
    if(auto transition = std::get_if<ArtboardTransition>(&action)) {
      return &transition->m_destination;
    } else if(auto overlay = std::get_if<Overlay>(&action)) {
      return &overlay->m_destination;
    } else if(auto playback = std::get_if<VideoPlayback>(&action)) {
      return &playback->m_target;
    } else if(auto scroll = std::get_if<ScrollTransition>(&action)) {
      return &scroll->m_destination;
    }
    return nullptr;
  }

  QString decode_text(const QByteArray& bytes) {
    auto text = QString();
    if(bytes.size() >= 2 && bytes[1] == '\0') {
      text = QString::fromUtf16(reinterpret_cast<const char16_t*>(
        bytes.constData()), bytes.size() / 2);
    } else {
      text = QString::fromUtf8(bytes);
    }
    while(!text.isEmpty() && text.back() == QChar(0)) {
      text.chop(1);
    }
    return text;
  }

  Font to_installed(Font font) {
    auto resolution = get_default_font_library().resolve(font);
    if(resolution.m_match != FontMatch::POSTSCRIPT_NAME &&
        resolution.m_match != FontMatch::FAMILY_AND_STYLE &&
        resolution.m_match != FontMatch::FAMILY) {
      font.m_family = "Segoe UI";
      font.m_postscript_name.clear();
    }
    return font;
  }

  void resolve_font(Font& font) {
    if(!font.m_postscript_name.empty()) {
      return;
    }
    font = to_installed(std::move(font));
    auto resolution = get_default_font_library().resolve(font);
    if(resolution.m_typeface &&
        (resolution.m_match == FontMatch::POSTSCRIPT_NAME ||
          resolution.m_match == FontMatch::FAMILY_AND_STYLE)) {
      font.m_postscript_name =
        resolution.m_typeface->get_names().m_postscript_name;
    }
  }

  std::optional<SvgFontExtent> measure_font(const Font& font) {
    auto resolution = get_default_font_library().resolve(to_installed(font));
    if(!resolution.m_typeface) {
      return std::nullopt;
    }
    auto& metrics = resolution.m_typeface->get_metrics();
    return SvgFontExtent(
      metrics.m_line_ascent, metrics.m_line_descent, metrics.m_x_height);
  }

  std::optional<double> measure_width(
      const Font& font, const std::u16string& text) {
    auto resolution = get_default_font_library().resolve(to_installed(font));
    if(!resolution.m_typeface) {
      return std::nullopt;
    }
    auto& typeface = *resolution.m_typeface;
    auto pen = 0.0;
    auto left = 0.0;
    auto right = 0.0;
    for(auto& glyph : typeface.shape(text, 0, text.size())) {
      auto& outline = typeface.get_outline(glyph.m_index);
      if(!outline.get_segments().empty()) {
        auto bounds = get_bounds(outline);
        left = std::min(left, pen + glyph.m_offset.m_x + bounds.m_x);
        right = std::max(right,
          pen + glyph.m_offset.m_x + bounds.m_x + bounds.m_width);
      }
      pen += glyph.m_advance;
      right = std::max(right, pen);
    }
    return (right - left) * font.m_size;
  }

  void resolve_fonts(Document& document) {
    auto texts = std::vector<NodeId>();
    document.get_nodes().for_each([&] (const Node& node) {
      if(node.get_text()) {
        texts.push_back(node.get_id());
      }
    });
    if(texts.empty()) {
      return;
    }
    auto transaction = Transaction(document);
    for(auto& id : texts) {
      auto text = *document.get(id).get_text();
      resolve_font(text.m_base_style.m_font);
      for(auto& run : text.m_runs) {
        resolve_font(run.m_style.m_font);
      }
      transaction.replace_payload(id, Box<Text>(std::move(text)));
    }
    transaction.commit();
  }

  QString find_svg(const QMimeData& data) {
    if(data.hasFormat(SVG_TYPE)) {
      if(auto text = decode_text(data.data(SVG_TYPE)); is_svg(text)) {
        return text;
      }
    }
    if(data.hasText()) {
      if(auto text = data.text(); is_svg(text)) {
        return text;
      }
    }
    return QString();
  }

  std::vector<QByteArray> find_embedded_images(const QMimeData& data) {
    auto images = std::vector<QByteArray>();
    if(!data.hasFormat(SVG_TYPE)) {
      return images;
    }
    static const auto pattern = QRegularExpression(
      "data:image/[A-Za-z0-9.+-]+;base64,([A-Za-z0-9+/=\\s]+)");
    auto text = decode_text(data.data(SVG_TYPE));
    for(const auto& match : pattern.globalMatch(text)) {
      images.push_back(QByteArray::fromBase64(match.captured(1).toLatin1()));
    }
    return images;
  }

  QByteArray make_drop_effect() {
    return QByteArray("\x01\x00\x00\x00", 4);
  }

  QByteArray to_svg_data(const std::string& svg) {
    auto data = QByteArray::fromStdString(svg);
    data.append('\0');
    return data;
  }

  class DeferredMimeData : public QMimeData {
    public:
      using Producer = std::function<QVariant ()>;

      void defer(QString type, Producer producer) {
        m_entries.push_back(
          Entry(std::move(type), std::move(producer), false));
      }

      void defer_native(QString type, Producer producer) {
        m_entries.push_back(
          Entry(std::move(type), std::move(producer), true));
      }

      QStringList formats() const override {
        auto formats = QMimeData::formats();
        for(auto& entry : m_entries) {
          if(!formats.contains(entry.m_type)) {
            formats.append(entry.m_type);
          }
        }
        return formats;
      }

      bool hasFormat(const QString& type) const override {
        if(auto entry = find(type)) {
          return !entry->m_is_native;
        }
        return QMimeData::hasFormat(type);
      }

    protected:
      QVariant retrieveData(
          const QString& type, QMetaType preferred) const override {
        if(auto entry = find(type)) {
          if(!entry->m_value) {
            try {
              entry->m_value = entry->m_producer();
            } catch(const std::exception&) {
              entry->m_value = QVariant();
            }
          }
          return *entry->m_value;
        }
        return QMimeData::retrieveData(type, preferred);
      }

    private:
      struct Entry {
        QString m_type;
        Producer m_producer;
        bool m_is_native;
        std::optional<QVariant> m_value;
      };
      mutable std::vector<Entry> m_entries;

      Entry* find(const QString& type) const {
        for(auto& entry : m_entries) {
          if(entry.m_type == type) {
            return &entry;
          }
        }
        return nullptr;
      }
  };


  std::vector<std::filesystem::path>& get_image_folders() {
    static auto folders = std::vector<std::filesystem::path>();
    return folders;
  }

  std::filesystem::path to_folder_name(const QByteArray& mark) {
    auto id = QUuid::fromString(QString::fromLatin1(mark));
    return std::filesystem::path(
      id.toString(QUuid::WithoutBraces).toStdU16String());
  }

  bool is_inherited(const std::vector<Interaction>& interactions,
      const Interaction& interaction) {
    return std::ranges::any_of(interactions, [&] (const auto& source) {
      return source.m_owner != interaction.m_owner &&
        source.m_trigger == interaction.m_trigger &&
        source.m_action == interaction.m_action &&
        derive_inherited_id(source.m_id, interaction.m_owner) ==
          interaction.m_id;
    });
  }

  bool is_shown_locked(const Document& document, NodeId id) {
    while(!id.is_nil()) {
      auto header = find_rendered_header(document, id);
      if(!header || header->m_is_locked) {
        return true;
      }
      id = document.get(id).m_parent;
    }
    return false;
  }

  bool can_copy(const Document& document, const NodeId& id) {
    auto& node = document.get(id);
    return !is_shown_locked(document, id) &&
      (!node.m_parent.is_nil() || document.is_on_canvas(id));
  }

  std::vector<NodeId> get_copyable(
      const Document& document, const std::vector<NodeId>& nodes) {
    auto roots = get_top_level(document, nodes);
    std::erase_if(roots, [&] (const auto& id) {
      return !can_copy(document, id);
    });
    return roots;
  }

  std::vector<ImageId> get_images(const Payload& payload) {
    auto images = std::vector<ImageId>();
    auto add = [&] (const Fill& fill) {
      if(auto image = std::get_if<ImageFill>(&fill)) {
        images.push_back(image->m_image);
      }
    };
    if(auto shape = std::get_if<Box<Shape>>(&payload)) {
      add((*shape)->m_style.m_fill);
      for(auto& fill : (*shape)->m_repeat_fills) {
        add(fill);
      }
      if(auto& video = (*shape)->m_video) {
        images.push_back(video->m_poster.m_image);
        images.push_back(video->m_media);
      }
    } else if(auto artboard = std::get_if<Box<Artboard>>(&payload)) {
      add((*artboard)->m_background);
    } else if(auto group = std::get_if<Group>(&payload);
        group && group->m_mask) {
      for(auto& shape : group->m_mask->m_shapes) {
        if(shape.m_style) {
          add(shape.m_style->m_fill);
        }
        for(auto& layer : shape.m_layers.get_nodes()) {
          auto nested = get_images(layer.m_payload);
          images.insert(images.end(), nested.begin(), nested.end());
        }
      }
    }
    return images;
  }

  bool has_image_fill(const Payload& payload) {
    if(auto shape = std::get_if<Box<Shape>>(&payload)) {
      return std::holds_alternative<ImageFill>((*shape)->m_style.m_fill);
    }
    return false;
  }

  std::optional<Rect> unite_bounds(
      const std::optional<Rect>& left, const std::optional<Rect>& right) {
    if(!left) {
      return right;
    } else if(!right) {
      return left;
    }
    return Rellu::unite(*left, *right);
  }

  double round_delta(double delta) {
    auto floor = std::floor(delta);
    if(delta < floor + ROUNDING_TOLERANCE) {
      return floor;
    }
    return std::ceil(delta);
  }

  bool overlaps_view(const std::optional<Rect>& view, const Rect& region) {
    return !view || view->intersects(region);
  }

  Rect clip_to_view(const std::optional<Rect>& view, const Rect& region) {
    if(!view) {
      return region;
    } else if(!view->intersects(region)) {
      return Rect(region.m_x, region.m_y, 0, 0);
    }
    return intersect(region, *view);
  }

  bool is_visible(const std::optional<Rect>& view, const Rect& region) {
    if(!view || view->contains(region)) {
      return true;
    }
    auto overlap = intersect(region, *view);
    return overlap.m_width >= MINIMUM_OVERLAP &&
      overlap.m_height >= MINIMUM_OVERLAP;
  }

  enum class AppearanceKind : unsigned char {
    NONE,
    GROUP,
    SHAPE,
    RECTANGLE,
    LINE,
    TEXT,
    ARTBOARD
  };

  struct Appearance {
    AppearanceKind m_kind = AppearanceKind::NONE;
    double m_opacity = 1;
    BlendMode m_blend_mode = BlendMode::NORMAL;
    std::optional<Fill> m_fill;
    bool m_is_strokeless = false;
    StrokeEdit m_stroke;
    std::optional<std::vector<Effect>> m_effects;
    std::optional<CornerRadii> m_radii;
    std::optional<Text> m_text;
    bool m_is_image = false;
    std::vector<ImageResource> m_images;
  };

  template<typename T>
  struct Uniform {
    std::optional<T> m_value;
    bool m_is_uniform = false;

    void add(const T& value) {
      if(!m_value) {
        m_value = value;
        m_is_uniform = true;
      } else if(m_is_uniform && !(*m_value == value)) {
        m_is_uniform = false;
      }
    }

    bool is_set() const {
      return m_value && m_is_uniform;
    }
  };

  struct LeafStyles {
    Uniform<Fill> m_fill;
    Uniform<Color> m_color;
    Uniform<double> m_width;
    Uniform<StrokeAlignment> m_alignment;
    Uniform<std::vector<double>> m_dashes;
    Uniform<StrokeJoin> m_join;
    Uniform<StrokeCap> m_cap;

    bool is_any_set() const {
      return m_fill.is_set() || m_color.is_set() || m_width.is_set() ||
        m_alignment.is_set() || m_dashes.is_set() || m_join.is_set() ||
        m_cap.is_set();
    }
  };

  AppearanceKind get_appearance_kind(const Payload& payload) {
    if(std::holds_alternative<Group>(payload)) {
      return AppearanceKind::GROUP;
    } else if(std::holds_alternative<Box<Artboard>>(payload)) {
      return AppearanceKind::ARTBOARD;
    } else if(std::holds_alternative<Box<Text>>(payload)) {
      return AppearanceKind::TEXT;
    } else if(auto shape = std::get_if<Box<Shape>>(&payload)) {
      auto& geometry = (*shape)->m_geometry;
      if(std::holds_alternative<RectangleShape>(geometry)) {
        return AppearanceKind::RECTANGLE;
      } else if(std::holds_alternative<LineShape>(geometry)) {
        return AppearanceKind::LINE;
      }
      return AppearanceKind::SHAPE;
    }
    return AppearanceKind::NONE;
  }

  bool has_fill(AppearanceKind kind) {
    return kind == AppearanceKind::SHAPE ||
      kind == AppearanceKind::RECTANGLE || kind == AppearanceKind::TEXT ||
      kind == AppearanceKind::ARTBOARD;
  }

  bool has_stroke(AppearanceKind kind) {
    return kind == AppearanceKind::SHAPE ||
      kind == AppearanceKind::RECTANGLE || kind == AppearanceKind::LINE ||
      kind == AppearanceKind::TEXT;
  }

  bool has_inner_shadow(AppearanceKind kind) {
    return has_stroke(kind) && kind != AppearanceKind::LINE;
  }

  bool has_opacity(AppearanceKind kind) {
    return kind != AppearanceKind::NONE && kind != AppearanceKind::ARTBOARD;
  }

  bool is_enabled(const Fill& fill) {
    return !std::holds_alternative<NoFill>(fill);
  }

  bool is_open(const Payload& payload) {
    if(auto shape = std::get_if<Box<Shape>>(&payload)) {
      if(auto path = std::get_if<PathShape>(&(*shape)->m_geometry)) {
        auto& segments = path->m_path->get_segments();
        return !segments.empty() &&
          segments.back().m_type != SegmentType::CLOSE;
      }
    }
    return false;
  }

  const Fill* find_fill(const Payload& payload) {
    if(auto shape = std::get_if<Box<Shape>>(&payload)) {
      return &(*shape)->m_style.m_fill;
    } else if(auto text = std::get_if<Box<Text>>(&payload)) {
      return &(*text)->m_style.m_fill;
    } else if(auto artboard = std::get_if<Box<Artboard>>(&payload)) {
      return &(*artboard)->m_background;
    }
    return nullptr;
  }

  const Style* find_style(const Payload& payload) {
    if(auto shape = std::get_if<Box<Shape>>(&payload)) {
      return &(*shape)->m_style;
    } else if(auto text = std::get_if<Box<Text>>(&payload)) {
      return &(*text)->m_style;
    }
    return nullptr;
  }

  Style* find_editable_style(Payload& payload) {
    if(auto shape = std::get_if<Box<Shape>>(&payload)) {
      return &shape->edit().m_style;
    } else if(auto text = std::get_if<Box<Text>>(&payload)) {
      return &text->edit().m_style;
    }
    return nullptr;
  }

  std::optional<Fill> get_text_fill(const Text& text) {
    if(!std::holds_alternative<SolidFill>(text.m_style.m_fill)) {
      return text.m_style.m_fill;
    }
    auto runs = get_runs(text);
    auto color = runs.front().m_style.m_color;
    if(std::any_of(runs.begin(), runs.end(), [&] (const auto& run) {
        return run.m_style.m_color != color;
      })) {
      return std::nullopt;
    }
    return Fill(SolidFill(color));
  }

  StrokeEdit make_stroke_edit(const Stroke& stroke) {
    auto edit = StrokeEdit();
    edit.m_color = stroke.m_color;
    edit.m_width = stroke.m_width;
    edit.m_alignment = stroke.m_alignment;
    edit.m_cap = stroke.m_cap;
    edit.m_join = stroke.m_join;
    edit.m_miter_limit = stroke.m_miter_limit;
    edit.m_dashes = stroke.m_dashes;
    edit.m_is_enabled = stroke.m_is_enabled;
    return edit;
  }

  bool is_effect(const Effect& effect, EffectKind kind) {
    if(kind == EffectKind::DROP_SHADOW) {
      return std::holds_alternative<DropShadow>(effect);
    } else if(kind == EffectKind::INNER_SHADOW) {
      return std::holds_alternative<InnerShadow>(effect);
    }
    return std::holds_alternative<Blur>(effect);
  }

  void replace_effects(std::vector<Effect>& effects,
      const std::vector<Effect>& source, EffectKind kind) {
    std::erase_if(effects, [&] (const auto& effect) {
      return is_effect(effect, kind);
    });
    for(auto& effect : source) {
      if(is_effect(effect, kind)) {
        effects.push_back(effect);
      }
    }
  }

  TextStyleEdit make_text_edit(const Text& text) {
    auto runs = get_runs(text);
    auto is_uniform = [&] (auto get) {
      return std::all_of(runs.begin(), runs.end(), [&] (const auto& run) {
        return get(run) == get(runs.front());
      });
    };
    auto& style = runs.front().m_style;
    auto edit = TextStyleEdit();
    auto family = [] (const auto& run) { return run.m_style.m_font.m_family; };
    auto face = [] (const auto& run) { return run.m_style.m_font.m_style; };
    auto size = [] (const auto& run) { return run.m_style.m_font.m_size; };
    auto spacing = [] (const auto& run) {
      return run.m_style.m_letter_spacing;
    };
    auto underline = [] (const auto& run) {
      return run.m_style.m_is_underlined;
    };
    auto strikethrough = [] (const auto& run) {
      return run.m_style.m_is_struck_through;
    };
    auto transform = [] (const auto& run) { return run.m_style.m_transform; };
    auto script = [] (const auto& run) { return run.m_style.m_script; };
    auto hyperlink = [] (const auto& run) { return run.m_hyperlink; };
    if(is_uniform(family)) {
      edit.m_family = style.m_font.m_family;
      if(is_uniform(face)) {
        edit.m_style = style.m_font.m_style;
        edit.m_postscript_name = style.m_font.m_postscript_name;
      }
    }
    if(is_uniform(size)) {
      edit.m_size = style.m_font.m_size;
    }
    if(is_uniform(spacing)) {
      edit.m_letter_spacing = style.m_letter_spacing;
    }
    if(is_uniform(underline)) {
      edit.m_is_underlined = style.m_is_underlined;
    }
    if(is_uniform(strikethrough)) {
      edit.m_is_struck_through = style.m_is_struck_through;
    }
    if(is_uniform(transform)) {
      edit.m_transform = style.m_transform;
    }
    if(is_uniform(script)) {
      edit.m_script = style.m_script;
    }
    if(is_uniform(hyperlink)) {
      edit.m_hyperlink = runs.front().m_hyperlink;
    }
    return edit;
  }

  NodeId find_artboard_at(const Document& document, const Rect& bounds) {
    auto& canvas = document.get_canvas();
    for(auto i = canvas.rbegin(); i != canvas.rend(); ++i) {
      if(auto artboard = document.get(*i).get_artboard()) {
        if(artboard->m_frame.intersects(bounds) ||
            artboard->m_frame.contains(bounds.get_top_left())) {
          return *i;
        }
      }
    }
    return NodeId();
  }

  std::string to_document_path(const std::string& reference) {
    auto text = QString::fromStdString(reference);
    if(text.startsWith("data:")) {
      static const auto pattern = QRegularExpression(";path=([^;,]*)");
      if(auto match = pattern.match(text); match.hasMatch()) {
        return QUrl::fromPercentEncoding(
          match.captured(1).toUtf8()).toStdString();
      }
      return std::string();
    } else if(text.startsWith("file://")) {
      text.remove(0, 7);
      if(auto fragment = text.indexOf('#'); fragment >= 0) {
        text.truncate(fragment);
      }
      return text.toStdString();
    }
    return reference;
  }

  bool is_document_link(const ComponentLink& link) {
    auto reference = QByteArray::fromStdString(link.m_reference);
    if(reference.startsWith("xdcloud:///")) {
      reference = QByteArray::fromPercentEncoding(reference.mid(11));
    }
    if(reference.startsWith("cloud-asset://")) {
      return false;
    } else if(reference.startsWith('{')) {
      auto error = QJsonParseError();
      QJsonDocument::fromJson(reference, &error);
      return error.error != QJsonParseError::NoError;
    }
    return true;
  }

  void materialize_loose_references(
      const Document& document, Transaction& transaction, const NodeId& id) {
    auto node = document.find(id);
    if(!node || get_instance_role(*node)) {
      return;
    }
    if(node->get_reference()) {
      materialize_reference(document, transaction, id);
    }
    for(auto& child : std::vector<NodeId>(document.get(id).m_children)) {
      materialize_loose_references(document, transaction, child);
    }
  }
}

struct Clipboard::Content {
  struct Entry {
    NodeHeader m_header;
    Payload m_payload;
    NodeId m_parent;
  };

  struct Tree {
    NodeId m_artboard;
    Matrix m_transform;
    Matrix m_local;
    std::optional<Point> m_offset;
    std::optional<Rect> m_bounds;
    std::optional<double> m_margin;
    std::vector<Entry> m_nodes;
  };

  struct Stray {
    NodeId m_reference;
    NodeId m_instance;
    NodeId m_state;
  };

  struct InheritedState {
    NodeId m_instance;
    NodeId m_source;
    StateId m_state;
  };

  std::vector<Tree> m_trees;
  std::vector<std::vector<Entry>> m_states;
  std::vector<Component> m_components;
  std::vector<std::vector<Entry>> m_masters;
  std::vector<ImageResource> m_images;
  std::vector<Interaction> m_interactions;
  std::vector<Interaction> m_master_interactions;
  std::unordered_set<NodeId> m_instanced;
  std::unordered_set<NodeId> m_sources;
  std::shared_ptr<Content> m_detached;
  bool m_is_sequenced = false;
  std::unordered_set<NodeId> m_anchored;
  bool m_is_foreign = false;
  bool m_is_image = false;
  bool m_is_text = false;
  std::string m_prefix;
  std::string m_source;
  std::string m_path;
  QByteArray m_mark;
  QByteArray m_xd;
  TextMeasurer m_measurer;
  XdTextLayout m_layout;

  struct Snapshot {
    Document m_document;
    std::vector<NodeId> m_roots;
  };

  static void insert_tree(Transaction& transaction,
      const std::vector<Entry>& entries, bool is_root_on_canvas,
      std::optional<Matrix> transform = std::nullopt) {
    for(auto& entry : entries) {
      if(&entry != &entries.front()) {
        transaction.append(entry.m_parent, entry.m_header, entry.m_payload);
      } else if(is_root_on_canvas) {
        auto header = entry.m_header;
        if(transform) {
          header.m_transform = *transform;
        }
        transaction.append(NodeId(), std::move(header), entry.m_payload);
      } else {
        transaction.insert_root(entry.m_header, entry.m_payload);
      }
    }
  }

  std::shared_ptr<Snapshot> make_snapshot(bool is_detached) const {
    auto snapshot = std::make_shared<Snapshot>();
    auto transaction = Transaction(snapshot->m_document);
    for(auto& image : m_images) {
      transaction.add_image(image);
    }
    for(auto& tree : m_masters) {
      insert_tree(transaction, tree, false);
    }
    for(auto& component : m_components) {
      transaction.add_component(component);
    }
    for(auto& tree : m_states) {
      insert_tree(transaction, tree, false);
    }
    for(auto& tree : m_trees) {
      if(tree.m_nodes.empty()) {
        continue;
      }
      auto& root = tree.m_nodes.front();
      auto is_artboard = std::holds_alternative<Box<Artboard>>(root.m_payload);
      insert_tree(transaction, tree.m_nodes, true, is_artboard ?
        std::nullopt : std::optional(is_detached ? tree.m_local :
          tree.m_transform));
      snapshot->m_roots.push_back(root.m_header.m_id);
    }
    transaction.commit();
    return snapshot;
  }

  static std::vector<Entry> collect(const Document& document,
      const NodeId& root, std::unordered_set<NodeId>& visited,
      std::vector<NodeId>& states, std::vector<ComponentId>& components) {
    auto entries = std::vector<Entry>();
    auto pending = std::vector<NodeId>();
    pending.push_back(root);
    while(!pending.empty()) {
      auto id = pending.back();
      pending.pop_back();
      if(!visited.insert(id).second) {
        continue;
      }
      auto& node = document.get(id);
      entries.push_back(Entry(node.m_header, node.m_payload, node.m_parent));
      if(auto group = node.get_group(); group && group->m_component_instance) {
        components.push_back(group->m_component_instance->m_component);
        for(auto& state : group->m_component_instance->m_states) {
          if(document.find(state.m_tree)) {
            states.push_back(state.m_tree);
          }
        }
      }
      pending.insert(
        pending.end(), node.m_children.rbegin(), node.m_children.rend());
    }
    return entries;
  }

  void add_resources(const Document& document, std::vector<ComponentId> ids) {
    auto& resources = document.get_resources();
    auto added = std::unordered_set<ComponentId>();
    auto visited = std::unordered_set<NodeId>();
    for(auto i = std::size_t(0); i != ids.size(); ++i) {
      auto component = resources.m_components.find(ids[i]);
      if(component == resources.m_components.end() ||
          !added.insert(ids[i]).second) {
        continue;
      }
      m_components.push_back(component->second);
      auto trees = std::vector<NodeId>({component->second.m_master});
      for(auto& state : component->second.m_states) {
        trees.push_back(state.m_tree);
      }
      for(auto& tree : trees) {
        if(document.find(tree) && !visited.contains(tree)) {
          auto states = std::vector<NodeId>();
          m_masters.push_back(collect(document, tree, visited, states, ids));
          for(auto j = std::size_t(0); j != states.size(); ++j) {
            auto state = states[j];
            if(!visited.contains(state)) {
              m_masters.push_back(
                collect(document, state, visited, states, ids));
            }
          }
        }
      }
    }
    auto& interactions = document.get_prototype().m_interactions;
    for(auto& interaction : interactions) {
      if(visited.contains(interaction.m_owner) &&
          !is_inherited(interactions, interaction)) {
        m_master_interactions.push_back(interaction);
      }
    }
    auto images = std::unordered_set<ImageId>();
    auto add_images = [&] (const std::vector<Entry>& entries) {
      for(auto& entry : entries) {
        for(auto& image : get_images(entry.m_payload)) {
          if(!images.insert(image).second) {
            continue;
          }
          if(auto resource = resources.m_images.find(image);
              resource != resources.m_images.end()) {
            m_images.push_back(resource->second);
          }
        }
      }
    };
    for(auto& tree : m_trees) {
      add_images(tree.m_nodes);
    }
    for(auto& tree : m_states) {
      add_images(tree);
    }
    for(auto& tree : m_masters) {
      add_images(tree);
    }
  }

  static NodeId get_root(const Document& document, NodeId id) {
    while(!document.get(id).m_parent.is_nil()) {
      id = document.get(id).m_parent;
    }
    return id;
  }

  static std::vector<Stray> find_strays(
      const Document& document, const std::vector<NodeId>& roots) {
    auto& resources = document.get_resources().m_components;
    auto strays = std::vector<Stray>();
    auto components = std::vector<ComponentId>();
    auto trees = std::unordered_set<NodeId>();
    auto pending = std::vector<Stray>();
    for(auto& root : roots) {
      pending.push_back(Stray(root, NodeId(), NodeId()));
    }
    while(!pending.empty()) {
      auto entry = pending.back();
      pending.pop_back();
      auto node = document.find(entry.m_reference);
      if(!node) {
        continue;
      }
      if(node->get_reference()) {
        strays.push_back(entry);
      } else if(auto group = node->get_group();
          group && group->m_component_instance) {
        entry.m_instance = entry.m_reference;
        entry.m_state = NodeId();
        components.push_back(group->m_component_instance->m_component);
        for(auto& state : group->m_component_instance->m_states) {
          if(trees.insert(state.m_tree).second) {
            pending.push_back(
              Stray(state.m_tree, entry.m_instance, state.m_tree));
          }
        }
      }
      for(auto& child : node->m_children) {
        pending.push_back(Stray(child, entry.m_instance, entry.m_state));
      }
    }
    if(strays.empty()) {
      return strays;
    }
    auto added = std::unordered_set<ComponentId>();
    for(auto i = std::size_t(0); i != components.size(); ++i) {
      auto component = resources.find(components[i]);
      if(component == resources.end() ||
          !added.insert(component->first).second) {
        continue;
      }
      auto nested = std::vector<NodeId>({component->second.m_master});
      for(auto& state : component->second.m_states) {
        nested.push_back(state.m_tree);
      }
      while(!nested.empty()) {
        auto id = nested.back();
        nested.pop_back();
        auto node = document.find(id);
        if(!node || (node->m_parent.is_nil() && !trees.insert(id).second)) {
          continue;
        }
        if(auto group = node->get_group();
            group && group->m_component_instance) {
          components.push_back(group->m_component_instance->m_component);
          for(auto& state : group->m_component_instance->m_states) {
            nested.push_back(state.m_tree);
          }
        }
        nested.insert(
          nested.end(), node->m_children.begin(), node->m_children.end());
      }
    }
    std::erase_if(strays, [&] (const auto& stray) {
      auto& source = document.get(stray.m_reference).get_reference()->m_source;
      return !document.find(source) ||
        trees.contains(get_root(document, source));
    });
    return strays;
  }

  static void duplicate(const Document& document,
      const std::vector<NodeId>& roots,
      const std::vector<InheritedState>& inherited, Document& copy) {
    auto& resources = document.get_resources().m_components;
    auto components = std::unordered_set<ComponentId>();
    auto trees = std::vector<NodeId>();
    auto visited = std::unordered_set<NodeId>();
    auto pending = roots;
    for(auto& state : inherited) {
      pending.push_back(get_root(document, state.m_source));
    }
    while(!pending.empty()) {
      auto id = pending.back();
      pending.pop_back();
      auto node = document.find(id);
      if(!node || !visited.insert(id).second) {
        continue;
      }
      if(auto reference = node->get_reference()) {
        if(document.find(reference->m_source)) {
          pending.push_back(get_root(document, reference->m_source));
        }
      } else if(auto group = node->get_group();
          group && group->m_component_instance) {
        auto& instance = *group->m_component_instance;
        if(auto component = resources.find(instance.m_component);
            component != resources.end()) {
          components.insert(component->first);
          pending.push_back(component->second.m_master);
          for(auto& state : component->second.m_states) {
            pending.push_back(state.m_tree);
          }
        }
        for(auto& state : instance.m_states) {
          pending.push_back(state.m_tree);
        }
      }
      if(node->m_parent.is_nil() && !document.is_on_canvas(id)) {
        trees.push_back(id);
      }
      pending.insert(
        pending.end(), node->m_children.begin(), node->m_children.end());
    }
    auto transaction = Transaction(copy);
    for(auto& image : document.get_resources().m_images) {
      transaction.add_image(image.second);
    }
    auto collected = std::unordered_set<NodeId>();
    auto states = std::vector<NodeId>();
    auto ignored = std::vector<ComponentId>();
    for(auto& tree : trees) {
      insert_tree(transaction,
        collect(document, tree, collected, states, ignored), false);
    }
    for(auto& component : components) {
      transaction.add_component(resources.at(component));
    }
    for(auto& root : roots) {
      auto tree = get_root(document, root);
      if(!collected.contains(tree)) {
        insert_tree(transaction,
          collect(document, tree, collected, states, ignored),
          document.is_on_canvas(tree));
      }
    }
    for(auto& interaction : document.get_prototype().m_interactions) {
      if(collected.contains(interaction.m_owner)) {
        transaction.add_interaction(interaction);
      }
    }
    transaction.commit();
  }

  static const ComponentInstance* find_role(
      const Document& document, const NodeId& id) {
    if(id.is_nil()) {
      return nullptr;
    }
    auto group = document.get(id).get_group();
    return group && group->m_component_instance ?
      &*group->m_component_instance : nullptr;
  }

  static void inherit(const Document& document, Transaction& transaction,
      const Stray& stray, const NodeId& source,
      const std::vector<NodeId>& children) {
    auto target = find_role(document, stray.m_instance);
    auto mirrors = SyncMap();
    auto properties = std::map<NodeId, std::vector<std::string>>();
    if(auto role = find_role(document,
        find_instance(document, document.get(source).m_parent))) {
      if(!target || role->m_component != target->m_component) {
        return;
      }
      mirrors = role->m_sync_map;
      properties = role->m_overrides.m_properties;
    } else {
      auto root = get_root(document, source);
      document.get_nodes().for_each([&] (const auto& node) {
        if(auto role = find_role(document, node.get_id())) {
          for(auto& state : role->m_states) {
            if(state.m_tree == root) {
              mirrors = state.m_sync_map;
              properties = state.m_overrides.m_properties;
            }
          }
        }
      });
    }
    if(!target) {
      return;
    }
    auto payload = *document.get(stray.m_instance).get_group();
    auto edit = [&] (auto& sync_map, auto& overrides) {
      auto& sources = document.get(source).m_children;
      for(auto i = std::size_t(0);
          i != children.size() && i != sources.size(); ++i) {
        if(auto entry = mirrors.find(sources[i]); entry != mirrors.end()) {
          sync_map.insert_or_assign(children[i], entry->second);
        }
      }
      if(auto entry = properties.find(source); entry != properties.end()) {
        auto& names = overrides.m_properties[stray.m_reference];
        for(auto& name : entry->second) {
          if(std::find(names.begin(), names.end(), name) == names.end()) {
            names.push_back(name);
          }
        }
      }
    };
    auto& instance = *payload.m_component_instance;
    if(stray.m_state.is_nil()) {
      edit(instance.m_sync_map, instance.m_overrides);
    } else {
      for(auto& state : instance.m_states) {
        if(state.m_tree == stray.m_state) {
          edit(state.m_sync_map, state.m_overrides);
        }
      }
    }
    transaction.replace_payload(stray.m_instance, std::move(payload));
  }

  static void relink(const Document& document, Transaction& transaction,
      const NodeId& id, const Node& source) {
    auto reference = *document.get(id).get_reference();
    auto& linked = *source.get_reference();
    reference.m_source = linked.m_source;
    if(!reference.m_transform) {
      reference.m_transform = linked.m_transform;
    }
    auto children = std::vector<NodeId>();
    if(!reference.m_has_children && linked.m_has_children) {
      reference.m_has_children = true;
      children = source.m_children;
    }
    transaction.replace_payload(id, std::move(reference));
    for(auto& child : children) {
      transaction.append(id, NodeHeader(), Reference(child));
    }
  }

  static void release_instances(const Document& document,
      const NodeId& root, std::vector<Entry>& entries) {
    if(find_instance(document, document.get(root).m_parent).is_nil()) {
      return;
    }
    auto roles = std::unordered_map<NodeId, ComponentInstance*>();
    auto nearest = std::unordered_map<NodeId, NodeId>();
    auto outermost = std::unordered_map<NodeId, NodeId>();
    auto owners = std::unordered_map<NodeId, NodeId>();
    auto layers = std::unordered_map<NodeId, std::vector<NodeId>>();
    for(auto& entry : entries) {
      auto& id = entry.m_header.m_id;
      auto owner = NodeId();
      if(auto parent = nearest.find(entry.m_parent);
          parent != nearest.end()) {
        owner = parent->second;
      }
      if(!owner.is_nil()) {
        owners.emplace(id, owner);
        layers[outermost.at(owner)].push_back(id);
      }
      if(auto group = std::get_if<Group>(&entry.m_payload);
          group && group->m_component_instance) {
        roles.emplace(id, &*group->m_component_instance);
        nearest.emplace(id, id);
        outermost.emplace(id, owner.is_nil() ? id : outermost.at(owner));
        layers[outermost.at(id)];
      } else {
        nearest.emplace(id, owner);
      }
    }
    for(auto& layer : layers) {
      auto& instance = layer.first;
      for(auto& source : find_sources(document, instance, layer.second)) {
        roles.at(owners.at(source.first))->m_sync_map.insert_or_assign(
          source.first, source.second);
      }
      auto ids = layer.second;
      ids.push_back(instance);
      for(auto& entry : find_overridden(document, instance, ids)) {
        auto add = [&] (const NodeId& role) {
          roles.at(role)->m_overrides.m_properties.insert_or_assign(
            entry.first, entry.second);
        };
        add(instance);
        if(auto owner = owners.find(entry.first); owner != owners.end()) {
          add(owner->second);
        }
        if(roles.contains(entry.first)) {
          add(entry.first);
        }
      }
    }
  }

  static StateId get_shown_state(
      const Component& component, const ComponentInstance& role) {
    return role.m_state.is_nil() ? component.m_default_state : role.m_state;
  }

  static bool is_changed(const Overrides& overrides, const NodeId& root) {
    return !overrides.m_added.empty() || !overrides.m_removed.empty() ||
      !overrides.m_reordered.empty() ||
      std::ranges::any_of(overrides.m_properties, [&] (const auto& entry) {
        return entry.first != root;
      });
  }

  static std::vector<InheritedState> find_inherited_states(
      const Document& document, const std::vector<NodeId>& roots) {
    auto& components = document.get_resources().m_components;
    auto inherited = std::vector<InheritedState>();
    auto finder = std::optional<SourceFinder>();
    for(auto& root : roots) {
      auto hosts = std::vector<NodeId>();
      auto host = find_instance(document, document.get(root).m_parent);
      while(!host.is_nil() && !find_role(document, host)->m_is_main) {
        hosts.push_back(host);
        host = find_instance(document, document.get(host).m_parent);
      }
      if(hosts.empty()) {
        continue;
      }
      auto instances = std::vector<NodeId>();
      auto states = std::unordered_map<NodeId, std::vector<StateId>>();
      auto pending = std::vector<NodeId>({root});
      while(!pending.empty()) {
        auto id = pending.back();
        pending.pop_back();
        if(auto role = find_role(document, id);
            role && components.contains(role->m_component)) {
          instances.push_back(id);
          auto& held = states[id];
          held.push_back(
            get_shown_state(components.at(role->m_component), *role));
          for(auto& state : role->m_states) {
            held.push_back(state.m_id);
          }
        }
        auto& children = document.get(id).m_children;
        pending.insert(pending.end(), children.begin(), children.end());
      }
      if(instances.empty()) {
        continue;
      }
      if(!finder) {
        finder.emplace(document);
      }
      for(auto& host : hosts | std::views::reverse) {
        for(auto& entry : finder->find(host, instances)) {
          auto source = find_rendered_node(document, entry.second);
          auto role = source ? get_instance_role(*source) : nullptr;
          auto& component = find_role(document, entry.first)->m_component;
          if(!role || role->m_component != component) {
            continue;
          }
          auto& held = states.at(entry.first);
          auto add = [&] (const StateId& state, const Overrides& overrides,
              const NodeId& tree) {
            if(!std::ranges::contains(held, state) &&
                is_changed(overrides, tree)) {
              held.push_back(state);
              inherited.push_back(
                InheritedState(entry.first, source->get_id(), state));
            }
          };
          add(get_shown_state(components.at(component), *role),
            role->m_overrides, source->get_id());
          for(auto& state : role->m_states) {
            if(document.find(state.m_tree)) {
              add(state.m_id, state.m_overrides, state.m_tree);
            }
          }
        }
      }
    }
    return inherited;
  }

  static void add_inherited_states(const Document& document,
      Transaction& transaction, const std::vector<InheritedState>& states) {
    for(auto& inherited : states) {
      auto source = Node(document.get(inherited.m_source));
      auto& role = *get_instance_role(source);
      auto stored = std::ranges::find(
        role.m_states, inherited.m_state, &ComponentState::m_id);
      auto state = ComponentState();
      if(stored != role.m_states.end()) {
        state = *stored;
      } else {
        state.m_id = inherited.m_state;
        state.m_name = source.m_header.m_name;
        state.m_tree = inherited.m_source;
        state.m_sync_map = role.m_sync_map;
        state.m_overrides = role.m_overrides;
        state.m_size = role.m_size;
        state.m_overflow = role.m_overflow;
      }
      auto mapping = Mapping();
      auto tree = clone_tree(document, transaction, state.m_tree, mapping);
      remap(state.m_tree, mapping);
      remap(state.m_sync_map, mapping);
      remap(state.m_overrides, mapping);
      auto header = document.get(tree).m_header;
      header.m_transform =
        document.get(inherited.m_instance).m_header.m_transform;
      transaction.replace_header(std::move(header));
      auto group = *document.get(tree).get_group();
      group.m_component_instance = std::nullopt;
      transaction.replace_payload(tree, std::move(group));
      auto instance = *document.get(inherited.m_instance).get_group();
      instance.m_component_instance->m_states.push_back(std::move(state));
      transaction.replace_payload(inherited.m_instance, std::move(instance));
    }
  }

  static void detach(const Document& document,
      const std::vector<NodeId>& roots,
      const std::vector<InheritedState>& states, Document& scratch) {
    duplicate(document, roots, states, scratch);
    auto transaction = Transaction(scratch);
    add_inherited_states(scratch, transaction, states);
    for(auto i = 0; i != MAXIMUM_LINKS; ++i) {
      auto strays = find_strays(scratch, roots);
      if(strays.empty()) {
        break;
      }
      for(auto& stray : strays) {
        auto node = scratch.find(stray.m_reference);
        if(!node || !node->get_reference()) {
          continue;
        }
        auto id = node->get_reference()->m_source;
        auto source = scratch.find(id);
        if(!source) {
          continue;
        } else if(!stray.m_instance.is_nil() && source->get_reference()) {
          relink(scratch, transaction, stray.m_reference, Node(*source));
        } else {
          auto children =
            materialize_reference(scratch, transaction, stray.m_reference);
          if(!stray.m_instance.is_nil()) {
            inherit(scratch, transaction, stray, id, children);
          }
        }
      }
    }
    transaction.commit();
  }

  static std::shared_ptr<Content> make(const Document& document,
      const std::vector<NodeId>& roots, const TextMeasurer& measurer) {
    auto scratch = std::unique_ptr<Document>();
    return make(document, roots, measurer, scratch);
  }

  static std::shared_ptr<Content> make(const Document& document,
      const std::vector<NodeId>& roots, const TextMeasurer& measurer,
      std::unique_ptr<Document>& scratch) {
    auto content = collect_content(document, roots, measurer);
    for(auto& stray : find_strays(document, roots)) {
      content->m_sources.insert(
        document.get(stray.m_reference).get_reference()->m_source);
    }
    auto states = find_inherited_states(document, roots);
    if(!content->m_sources.empty() || !states.empty()) {
      scratch = std::make_unique<Document>();
      detach(document, roots, states, *scratch);
      content->m_detached = collect_content(*scratch, roots, measurer);
    }
    return content;
  }

  static std::shared_ptr<Content> collect_content(const Document& document,
      const std::vector<NodeId>& roots, const TextMeasurer& measurer) {
    auto content = std::make_shared<Content>();
    auto visited = std::unordered_set<NodeId>();
    auto states = std::vector<NodeId>();
    auto components = std::vector<ComponentId>();
    for(auto& root : roots) {
      auto& node = document.get(root);
      auto tree = Tree();
      tree.m_transform = get_world_transform(document, root);
      tree.m_local = get_transform(document, root);
      tree.m_bounds =
        get_world_bounds(document, root, BoundsType::GEOMETRY, measurer);
      if(!node.get_artboard()) {
        tree.m_artboard = find_artboard(document, root);
        if(!tree.m_artboard.is_nil()) {
          auto& frame = document.get(tree.m_artboard).get_artboard()->m_frame;
          auto origin = tree.m_bounds ? tree.m_bounds->get_top_left() :
            Point(tree.m_transform.m_tx, tree.m_transform.m_ty);
          tree.m_offset =
            Point(origin.m_x - frame.m_x, origin.m_y - frame.m_y);
        }
      }
      tree.m_margin = get_item_margin(document, root);
      tree.m_nodes = collect(document, root, visited, states, components);
      release_instances(document, root, tree.m_nodes);
      content->m_trees.push_back(std::move(tree));
    }
    for(auto i = std::size_t(0); i != states.size(); ++i) {
      auto state = states[i];
      if(!visited.contains(state)) {
        content->m_states.push_back(
          collect(document, state, visited, states, components));
      }
    }
    auto& interactions = document.get_prototype().m_interactions;
    for(auto& interaction : interactions) {
      if(visited.contains(interaction.m_owner) &&
          !is_inherited(interactions, interaction)) {
        content->m_interactions.push_back(interaction);
      }
    }
    for(auto& tree : content->m_trees) {
      for(auto& entry : tree.m_nodes) {
        auto group = std::get_if<Group>(&entry.m_payload);
        if((group && group->m_component_instance) ||
            content->m_instanced.contains(entry.m_parent)) {
          content->m_instanced.insert(entry.m_header.m_id);
        }
      }
    }
    for(auto& tree : content->m_states) {
      for(auto& entry : tree) {
        content->m_instanced.insert(entry.m_header.m_id);
      }
    }
    content->add_resources(document, std::move(components));
    content->m_mark = QUuid::createUuid().toByteArray();
    return content;
  }

  static std::shared_ptr<Content> make_node(
      NodeHeader header, Payload payload, const std::string& prefix) {
    auto content = std::make_shared<Content>();
    auto tree = Tree();
    tree.m_bounds = Rect(0, 0, 0, 0);
    if(auto shape = std::get_if<Box<Shape>>(&payload)) {
      if(auto rectangle =
          std::get_if<RectangleShape>(&(*shape)->m_geometry)) {
        tree.m_bounds = rectangle->m_bounds;
      }
    } else if(auto text = std::get_if<Box<Text>>(&payload)) {
      if(auto area = std::get_if<AreaFrame>(&(*text)->m_frame)) {
        tree.m_bounds = Rect(0, 0, area->m_size.m_width, area->m_size.m_height);
      }
    }
    header.m_id = generate_node_id();
    tree.m_nodes.push_back(
      Entry(std::move(header), std::move(payload), NodeId()));
    content->m_trees.push_back(std::move(tree));
    content->m_is_sequenced = true;
    content->m_prefix = prefix;
    content->m_mark = QUuid::createUuid().toByteArray();
    return content;
  }

  static std::string get_import_name(const QString& path) {
    auto name = QFileInfo(path).fileName();
    if(auto dot = name.lastIndexOf(u'.'); dot != -1) {
      name.truncate(dot);
    }
    return name.toStdString();
  }

  static void name_import(NodeHeader& header, const QString& path) {
    header.m_name = get_import_name(path);
    header.m_has_custom_name = true;
    header.m_has_external_name = true;
  }

  static std::shared_ptr<Content> read_svg_file(const QString& path,
      const QByteArray& bytes, const TextMeasurer& measurer,
      std::optional<ImportError>& error) {
    auto scratch = Document();
    auto anchored = std::vector<NodeId>();
    try {
      anchored = read_svg(QString::fromUtf8(bytes), scratch,
        SvgMeasurer(&measure_font, &measure_width));
    } catch(const std::invalid_argument&) {
      error = ImportError::INVALID_SVG;
      return nullptr;
    } catch(const std::exception&) {
      error = ImportError::SVG_CONVERSION;
      return nullptr;
    }
    resolve_fonts(scratch);
    auto& canvas = scratch.get_canvas();
    if(canvas.empty()) {
      return make_node(NodeHeader(), Group(), std::string());
    }
    auto& root = scratch.get(canvas.front());
    if(!root.m_header.m_has_custom_name) {
      auto header = root.m_header;
      name_import(header, path);
      auto transaction = Transaction(scratch);
      transaction.replace_header(std::move(header));
      transaction.commit();
    }
    auto content = make(scratch, canvas, measurer);
    content->m_anchored.insert(anchored.begin(), anchored.end());
    return content;
  }

  static ImageId make_image_id(const QByteArray& bytes) {
    auto digest = QCryptographicHash::hash(bytes, QCryptographicHash::Md5);
    auto id = std::array<std::uint8_t, NodeId::SIZE>();
    std::memcpy(id.data(), digest.constData(), id.size());
    return ImageId(id);
  }

  static QSize read_png_size(const QByteArray& bytes) {
    constexpr auto HEADER_SIZE = qsizetype(24);
    if(bytes.size() < HEADER_SIZE ||
        !bytes.startsWith(QByteArray::fromHex("89504e470d0a1a0a")) ||
        bytes.mid(12, 4) != "IHDR") {
      return QSize();
    }
    auto read = [&] (qsizetype offset) {
      auto value = 0;
      for(auto i = offset; i != offset + 4; ++i) {
        value = (value << 8) | static_cast<unsigned char>(bytes[i]);
      }
      return value;
    };
    return QSize(read(16), read(20));
  }

  static std::shared_ptr<Content> read_image_file(const QString& path,
      const QByteArray& bytes, std::optional<ImportError>& error) {
    auto buffer = QBuffer();
    buffer.setData(bytes);
    buffer.open(QIODevice::ReadOnly);
    auto reader = QImageReader(&buffer);
    auto format = QByteArray("png");
    auto dimensions = read_png_size(bytes);
    auto image = QImage();
    if(dimensions.isEmpty()) {
      format = reader.format();
      dimensions = reader.size();
    }
    if(dimensions.isEmpty() && is_tiff(bytes)) {
      image = decode_tiff(bytes);
      dimensions = image.size();
    }
    if(dimensions.isEmpty()) {
      image = reader.read();
      dimensions = image.size();
    }
    if(dimensions.isEmpty()) {
      error = ImportError::IMAGE;
      return nullptr;
    }
    auto resource = ImageResource();
    auto encoded = bytes;
    if(format == "png" || format == "jpeg" || format == "gif") {
      resource.m_media_type = "image/" + format.toStdString();
    } else {
      if(image.isNull()) {
        image = reader.read();
      }
      if(image.isNull()) {
        image = QImage(dimensions, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
      }
      encoded.clear();
      auto output = QBuffer(&encoded);
      output.open(QIODevice::WriteOnly);
      image.save(&output, "PNG");
      resource.m_media_type = "image/png";
    }
    resource.m_id = make_image_id(encoded);
    auto raw =
      std::vector<std::byte>(static_cast<std::size_t>(encoded.size()));
    std::memcpy(raw.data(), encoded.constData(), raw.size());
    resource.m_data = Shared(std::move(raw));
    auto size = Size(dimensions.width(), dimensions.height());
    auto info = QFileInfo(path);
    auto fill = ImageFill();
    fill.m_image = resource.m_id;
    fill.m_size = size;
    fill.m_href =
      QDir::toNativeSeparators(info.absoluteFilePath()).toStdString();
    fill.m_href_modified = info.lastModified().toSecsSinceEpoch();
    auto shape = Shape();
    shape.m_geometry = RectangleShape(Rect(0, 0, size.m_width, size.m_height));
    shape.m_style.m_fill = fill;
    auto header = NodeHeader();
    name_import(header, path);
    header.m_aspect_lock = size;
    auto content = make_node(std::move(header), shape, std::string());
    content->m_images.push_back(std::move(resource));
    return content;
  }

  static std::shared_ptr<Content> read_file(const std::filesystem::path& path,
      const TextMeasurer& measurer, std::optional<ImportError>& error) {
    auto name = QString::fromStdU16String(path.u16string());
    auto file = QFile(name);
    if(!file.open(QIODevice::ReadOnly)) {
      error = ImportError::IMAGE;
      return nullptr;
    }
    auto bytes = file.readAll();
    if(name.endsWith(QStringLiteral(".svg"), Qt::CaseInsensitive)) {
      return read_svg_file(name, bytes, measurer, error);
    } else if(Clipboard::is_text_file(path)) {
      auto text = QString::fromUtf8(bytes);
      text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
      text.replace(QChar('\r'), QChar('\n'));
      auto content = text.toStdU16String();
      if(content.empty()) {
        error = ImportError::IMAGE;
        return nullptr;
      }
      return make_text(content);
    }
    return read_image_file(name, bytes, error);
  }

  static std::shared_ptr<Content> make_text(const std::u16string& content) {
    auto style = get_default_text_style();
    auto text = Text();
    text.m_content = Shared(content);
    text.m_base_style = style;
    text.m_style.m_fill = SolidFill(style.m_color);
    text.m_frame = AreaFrame(Size(TEXT_FRAME_SIZE, TEXT_FRAME_SIZE));
    auto header = NodeHeader();
    header.m_name = make_text_name(content);
    auto pasted = make_node(std::move(header), text, std::string());
    pasted->m_is_text = true;
    return pasted;
  }

  std::optional<Rect> get_bounds() const {
    auto bounds = std::optional<Rect>();
    for(auto& tree : m_trees) {
      bounds = unite_bounds(bounds, get_bounds(tree));
    }
    return bounds;
  }

  static Rect get_bounds(const Tree& tree) {
    if(tree.m_bounds) {
      return *tree.m_bounds;
    }
    return Rect(tree.m_transform.m_tx, tree.m_transform.m_ty, 0, 0);
  }

  static bool is_artboard(const Tree& tree) {
    return std::holds_alternative<Box<Artboard>>(
      tree.m_nodes.front().m_payload);
  }
};

class Clipboard::PasteCommand : public Command {
  public:
    PasteCommand(std::shared_ptr<const Content> content,
        PasteTarget target, bool is_import) noexcept
      : m_content(std::move(content)),
        m_target(std::move(target)),
        m_is_import(is_import),
        m_is_detached(false) {}

    std::string get_label() const override {
      if(m_is_import) {
        return "Import";
      }
      return "Paste";
    }

    void apply(const Document& document, Transaction& transaction) override {
      m_copies.clear();
      m_pasted_masters.clear();
      m_localization.clear();
      m_roots.clear();
      m_kept.clear();
      m_mains.clear();
      if(m_content->m_detached) {
        m_content = m_content->m_detached;
        m_is_detached = true;
      }
      auto is_intact = m_content->m_anchored.empty() &&
        (!is_same_document() || (m_is_detached ?
          are_components_unchanged(document) :
          is_unchanged_since_copy(document)));
      if(!m_content->m_source.empty() && !m_target.m_document.empty() &&
          m_content->m_source != m_target.m_document) {
        for(auto& component : m_content->m_components) {
          m_localization.emplace(component.m_id, generate_node_id());
        }
        for(auto& tree : m_content->m_masters) {
          for(auto& entry : tree) {
            add_new_ids(
              entry.m_header.m_id, entry.m_payload, m_localization);
          }
        }
      }
      m_mains = find_mains(document);
      auto is_stale = std::ranges::any_of(m_mains, [&] (const auto& entry) {
          return document.get_resources().m_components.contains(entry.second);
        }) && !are_components_unchanged(document);
      add_resources(document, transaction);
      auto& trees = m_content->m_trees;
      if(std::any_of(trees.begin(), trees.end(), &Content::is_artboard)) {
        paste_artboards(document, transaction);
        settle_mains(document, transaction, is_stale);
      } else {
        if(auto container = document.find(m_target.m_container);
            container && container->get_reference() &&
            !container->get_reference()->m_has_children &&
            !find_instance(document, container->m_parent).is_nil()) {
          materialize_reference(document, transaction, m_target.m_container);
        }
        for(auto& artboard : find_targets(document)) {
          paste_artwork(document, transaction, artboard);
          settle_mains(document, transaction, is_stale);
          if(m_is_import) {
            break;
          }
        }
      }
      if(is_intact && (is_same_document() ? m_pasted_masters.empty() :
          m_content->m_components.empty() || !m_localization.empty())) {
        auto pasted = m_roots;
        pasted.insert(
          pasted.end(), m_pasted_masters.begin(), m_pasted_masters.end());
        m_kept = find_kept_interiors(document, pasted);
      }
      resync_dangling(document, transaction);
      for(auto& copy : m_copies) {
        if(auto node = document.find(copy);
            node && !find_instance(document, node->m_parent).is_nil()) {
          materialize_loose_references(document, transaction, copy);
        }
      }
    }

    std::vector<NodeId> get_kept_interiors() const override {
      return m_kept;
    }

    static bool is_dangling_state(
        const Document& document, const ComponentState& state) {
      return document.find(state.m_tree) &&
        has_dangling_reference(document, state.m_tree);
    }

    static bool has_dangling_children(
        const Document& document, const NodeId& id) {
      return std::ranges::any_of(document.get(id).m_children,
        [&] (const auto& child) {
          return has_dangling_reference(document, child);
        });
    }

    void resync_dangling(const Document& document, Transaction& transaction) {
      auto pending = m_copies;
      pending.insert(
        pending.end(), m_pasted_masters.begin(), m_pasted_masters.end());
      auto removed = std::unordered_set<NodeId>();
      while(!pending.empty()) {
        auto id = pending.back();
        pending.pop_back();
        auto node = document.find(id);
        if(!node || !has_dangling_reference(document, id)) {
          continue;
        }
        if(node->get_reference() &&
            !document.find(node->get_reference()->m_source)) {
          transaction.remove(id);
          removed.insert(id);
          continue;
        }
        auto role = get_instance_role(*node);
        if(role && !role->m_is_main &&
            document.get_resources().m_components.contains(
              role->m_component)) {
          auto states = std::vector<StateId>();
          for(auto& state : role->m_states) {
            if(is_dangling_state(document, state)) {
              states.push_back(state.m_id);
            }
          }
          for(auto& state : states) {
            resync_instance_state(document, transaction, id, state);
          }
          if(has_dangling_children(document, id)) {
            resync_instance(document, transaction, id);
          }
          continue;
        }
        if(role) {
          for(auto& state : role->m_states) {
            if(document.find(state.m_tree)) {
              pending.push_back(state.m_tree);
            }
          }
        }
        pending.insert(
          pending.end(), node->m_children.begin(), node->m_children.end());
      }
      if(!removed.empty()) {
        drop_removed_states(document, transaction, removed);
      }
    }

    void drop_removed_states(const Document& document,
        Transaction& transaction, const std::unordered_set<NodeId>& removed) {
      auto pending = m_copies;
      pending.insert(
        pending.end(), m_pasted_masters.begin(), m_pasted_masters.end());
      while(!pending.empty()) {
        auto id = pending.back();
        pending.pop_back();
        auto node = document.find(id);
        if(!node) {
          continue;
        }
        if(auto role = get_instance_role(*node);
            role && std::ranges::any_of(role->m_states,
              [&] (const auto& state) {
                return std::ranges::any_of(state.m_sync_map,
                  [&] (const auto& entry) {
                    return removed.contains(entry.first);
                  });
              })) {
          auto group = *node->get_group();
          for(auto& state : group.m_component_instance->m_states) {
            erase_if(state.m_sync_map, [&] (const auto& entry) {
              return removed.contains(entry.first);
            });
          }
          transaction.replace_payload(id, std::move(group));
        }
        pending.insert(
          pending.end(), node->m_children.begin(), node->m_children.end());
      }
    }

    std::optional<std::vector<NodeId>> get_selection() const override {
      if(m_target.m_drop_point && !m_copies.empty()) {
        return std::vector{m_copies.front()};
      }
      return m_copies;
    }

    bool is_selection_edit() const override {
      return false;
    }

  private:
    struct Placement {
      NodeId m_artboard;
      NodeId m_target;
      std::vector<Point> m_deltas;
      bool m_is_overflowing = false;
    };

    std::shared_ptr<const Content> m_content;
    PasteTarget m_target;
    bool m_is_import;
    bool m_is_detached;
    std::vector<NodeId> m_copies;
    std::vector<NodeId> m_pasted_masters;
    Mapping m_localization;
    std::vector<NodeId> m_roots;
    std::vector<NodeId> m_kept;
    std::unordered_map<NodeId, ComponentId> m_mains;

    std::unordered_map<NodeId, ComponentId> find_mains(
        const Document& document) const {
      auto mains = std::unordered_map<NodeId, ComponentId>();
      if(!is_same_document() && !m_content->m_path.empty()) {
        return mains;
      }
      auto components = std::unordered_set<ComponentId>();
      for(auto& component : m_content->m_components) {
        if(component.m_link) {
          components.insert(component.m_id);
        }
      }
      for(auto& tree : m_content->m_trees) {
        for(auto& entry : tree.m_nodes) {
          if(!is_main(entry)) {
            continue;
          }
          auto component = std::get<Group>(
            entry.m_payload).m_component_instance->m_component;
          if(!components.insert(component).second) {
            continue;
          }
          remap(component, m_localization);
          if(find_main_component(document, component).is_nil()) {
            mains.emplace(entry.m_header.m_id, component);
          }
        }
      }
      return mains;
    }

    void settle_mains(
        const Document& document, Transaction& transaction, bool is_stale) {
      if(is_stale) {
        for(auto& entry : m_mains) {
          if(auto main = find_main_component(document, entry.second);
              !main.is_nil()) {
            resync_instance(document, transaction, main);
          }
        }
      }
      m_mains.clear();
    }

    bool is_same_document() const {
      if(m_content->m_source.empty() || m_target.m_document.empty()) {
        return !m_content->m_is_foreign;
      }
      return m_content->m_source == m_target.m_document;
    }

    static bool is_unchanged(
        const Document& document, const std::vector<Content::Entry>& entries) {
      auto children = std::unordered_map<NodeId, std::size_t>();
      for(auto& entry : entries) {
        auto node = document.find(entry.m_header.m_id);
        if(!node || node->m_header != entry.m_header ||
            node->m_payload != entry.m_payload ||
            (&entry != &entries.front() && node->m_parent != entry.m_parent)) {
          return false;
        }
        ++children[entry.m_parent];
      }
      return std::ranges::all_of(entries, [&] (const auto& entry) {
        auto count = children.find(entry.m_header.m_id);
        return document.get(entry.m_header.m_id).m_children.size() ==
          (count == children.end() ? 0 : count->second);
      });
    }

    bool is_unchanged_since_copy(const Document& document) const {
      return std::ranges::all_of(m_content->m_trees, [&] (const auto& tree) {
          return is_unchanged(document, tree.m_nodes);
        }) &&
        std::ranges::all_of(m_content->m_states, [&] (const auto& tree) {
          return is_unchanged(document, tree);
        }) &&
        are_components_unchanged(document);
    }

    bool are_components_unchanged(const Document& document) const {
      auto& components = document.get_resources().m_components;
      return std::ranges::all_of(m_content->m_masters, [&] (const auto& tree) {
          return is_unchanged(document, tree);
        }) &&
        std::ranges::all_of(m_content->m_components,
          [&] (const auto& component) {
            auto entry = components.find(component.m_id);
            return entry != components.end() && entry->second == component;
          });
    }

    static bool is_in_instance_or_grid(
        const Document& document, const NodeId& id) {
      for(auto node = document.find(id); node;
          node = document.find(node->m_parent)) {
        if(auto group = node->get_group(); group &&
            (group->m_component_instance || group->m_repeat_grid)) {
          return true;
        }
      }
      return false;
    }

    static bool is_mapped(const Mapping& mapping, const NodeId& id) {
      return std::any_of(mapping.begin(), mapping.end(),
        [&] (const auto& entry) { return entry.second == id; });
    }

    static const Rect* get_frame(const Document& document, const NodeId& id) {
      if(auto node = document.find(id)) {
        if(auto artboard = node->get_artboard()) {
          return &artboard->m_frame;
        }
      }
      return nullptr;
    }

    std::vector<NodeId> find_targets(const Document& document) const {
      auto targets = std::vector<NodeId>();
      for(auto& id : m_target.m_selection) {
        if(auto frame = get_frame(document, id);
            frame && overlaps_view(m_target.m_view, *frame) &&
            std::find(targets.begin(), targets.end(), id) == targets.end()) {
          targets.push_back(id);
        }
      }
      if(targets.empty()) {
        if(get_frame(document, m_target.m_focus)) {
          targets.push_back(m_target.m_focus);
        } else {
          targets.push_back(NodeId());
        }
      }
      return targets;
    }

    Placement place(const Document& document, const NodeId& target) const {
      auto& trees = m_content->m_trees;
      auto placement = Placement();
      placement.m_artboard = target;
      placement.m_target = target;
      placement.m_deltas.assign(trees.size(), Point(0, 0));
      auto container = target;
      auto region = std::optional<Rect>();
      if(auto frame = get_frame(document, container)) {
        region = *frame;
      }
      auto is_offset = std::all_of(trees.begin(), trees.end(),
        [] (const auto& tree) { return static_cast<bool>(tree.m_offset); });
      if(!region || !overlaps_view(m_target.m_view, *region)) {
        container = NodeId();
        placement.m_artboard = NodeId();
        auto bounds = m_content->get_bounds();
        if(is_same_document() && !m_content->m_is_sequenced && bounds &&
            overlaps_view(m_target.m_view, *bounds)) {
          placement.m_target = NodeId();
          return placement;
        }
        is_offset = false;
        region = m_target.m_view;
      }
      if(!region) {
        return placement;
      }
      if(m_target.m_drop_point) {
        place_at_point(*m_target.m_drop_point, placement);
      } else if(m_content->m_is_sequenced) {
        place_in_sequence(document, container, *region, placement);
      } else {
        place_together(document, container, *region, is_offset, placement);
      }
      return placement;
    }

    void place_together(const Document& document, const NodeId& container,
        const Rect& region, bool is_offset, Placement& placement) const {
      auto& trees = m_content->m_trees;
      if(is_offset && !container.is_nil()) {
        auto visible = std::optional<Rect>();
        auto is_overlapping = false;
        auto is_contained = true;
        for(auto& tree : trees) {
          auto bounds = Content::get_bounds(tree);
          auto placed = Rect(region.m_x + tree.m_offset->m_x,
            region.m_y + tree.m_offset->m_y, bounds.m_width, bounds.m_height);
          visible = unite_bounds(visible, placed);
          if(placed.intersects(region)) {
            is_overlapping = true;
          } else {
            is_contained = false;
          }
        }
        if(is_overlapping && is_visible(m_target.m_view, *visible)) {
          placement.m_is_overflowing = !is_contained;
          for(auto i = std::size_t(0); i != trees.size(); ++i) {
            auto bounds = Content::get_bounds(trees[i]);
            placement.m_deltas[i] =
              Point(region.m_x + trees[i].m_offset->m_x - bounds.m_x,
                region.m_y + trees[i].m_offset->m_y - bounds.m_y);
          }
          return;
        }
      }
      auto all = *m_content->get_bounds();
      auto area = region;
      if(!container.is_nil()) {
        area = clip_to_view(m_target.m_view, region);
        placement.m_is_overflowing =
          all.m_width > area.m_width || all.m_height > area.m_height;
      }
      for(auto i = std::size_t(0); i != trees.size(); ++i) {
        auto bounds = Content::get_bounds(trees[i]);
        auto x = area.m_x + area.m_width / 2 +
          (bounds.m_x - all.m_x - all.m_width / 2);
        auto y = area.m_y + area.m_height / 2 +
          (bounds.m_y - all.m_y - all.m_height / 2);
        placement.m_deltas[i] = Point(x - bounds.m_x, y - bounds.m_y);
      }
    }

    void place_at_point(Point point, Placement& placement) const {
      auto& trees = m_content->m_trees;
      auto x = std::round(point.m_x);
      auto y = std::round(point.m_y);
      for(auto i = std::size_t(0); i != trees.size(); ++i) {
        auto bounds = Content::get_bounds(trees[i]);
        placement.m_deltas[i] = Point(x - bounds.m_x, y - bounds.m_y);
        x += std::ceil(bounds.m_width) + SEQUENCE_PADDING;
      }
    }

    void place_in_sequence(const Document& document, const NodeId& container,
        const Rect& region, Placement& placement) const {
      auto& trees = m_content->m_trees;
      auto area = region;
      if(!container.is_nil()) {
        area = clip_to_view(m_target.m_view, region);
      }
      auto advance = 0.0;
      auto top = 0.0;
      for(auto i = std::size_t(0); i != trees.size(); ++i) {
        auto bounds = Content::get_bounds(trees[i]);
        auto shift = advance != 0 ? advance : -bounds.m_width / 2;
        auto x = area.m_x + area.m_width / 2 + shift;
        auto y = top != 0 ? top :
          area.m_y + area.m_height / 2 - bounds.m_height / 2;
        placement.m_deltas[i] = Point(x - bounds.m_x, y - bounds.m_y);
        if(i == 0) {
          advance -= bounds.m_width / 2;
          top = y;
        }
        advance += bounds.m_width + SEQUENCE_PADDING;
      }
    }

    void paste_artwork(const Document& document, Transaction& transaction,
        const NodeId& target) {
      auto placement = place(document, target);
      auto mapping = make_mapping();
      auto& trees = m_content->m_trees;
      auto namer = CopyNamer();
      auto copies = std::vector<NodeId>();
      auto stacked = std::unordered_map<NodeId, std::size_t>();
      auto cells = std::unordered_map<NodeId, std::vector<NodeId>>();
      for(auto i = std::size_t(0); i != trees.size(); ++i) {
        auto& tree = trees[i];
        auto delta = Point(round_delta(placement.m_deltas[i].m_x),
          round_delta(placement.m_deltas[i].m_y));
        auto transform =
          make_translation(delta.m_x, delta.m_y) * tree.m_transform;
        auto container = find_container(document, placement.m_artboard,
          Content::get_bounds(tree), delta);
        if(!m_mains.empty() && is_in_instance_or_grid(document, container)) {
          for(auto& entry : tree.m_nodes) {
            m_mains.erase(entry.m_header.m_id);
          }
        }
        auto copy = make_copy(tree.m_nodes.front(), mapping);
        if(m_content->m_anchored.contains(tree.m_nodes.front().m_header.m_id)) {
          transform = Matrix();
        }
        if(auto inverse = invert(get_world_transform(document, container))) {
          copy.first.m_transform = *inverse * transform;
        }
        if(!m_content->m_prefix.empty()) {
          copy.first.m_name = make_node_name(document, m_content->m_prefix);
        }
        auto is_kept = (!tree.m_artboard.is_nil() &&
          !placement.m_target.is_nil() &&
          tree.m_artboard != placement.m_target) ||
          has_image_fill(copy.second);
        auto index = stacked.find(container);
        if(index == stacked.end()) {
          if(auto start = find_stack_index(document, container)) {
            index = stacked.emplace(container, *start).first;
          }
        }
        auto id = NodeId();
        if(index != stacked.end()) {
          copy.first.m_stack_margin = tree.m_margin;
          id = transaction.insert(container, index->second++,
            std::move(copy.first), std::move(copy.second));
          cells[container].push_back(id);
        } else {
          id = transaction.append(
            container, std::move(copy.first), std::move(copy.second));
        }
        if(m_content->m_anchored.empty()) {
          insert_descendants(transaction, tree.m_nodes, mapping);
        } else {
          insert_descendants(
            transaction, anchor(tree.m_nodes, transform), mapping);
        }
        namer.name(document, transaction, id, is_kept);
        copies.push_back(id);
        m_roots.push_back(id);
      }
      insert_states(transaction, mapping);
      add_interactions(document, transaction, mapping);
      for(auto& [stack, stacked_cells] : cells) {
        arrange_cells(document, transaction, stack, stacked_cells);
      }
      if(placement.m_is_overflowing && copies.size() > 1) {
        copies = {group(document, transaction, copies)};
      }
      m_copies.insert(m_copies.end(), copies.begin(), copies.end());
    }

    void arrange_cells(const Document& document, Transaction& transaction,
        const NodeId& stack, const std::vector<NodeId>& cells) const {
      if(cells.size() < 2) {
        return;
      }
      struct Span {
        NodeId m_id;
        double m_start;
        double m_end;
      };
      auto is_vertical = find_rendered_node(document, stack)->get_group()->
        m_stack->m_orientation == Orientation::VERTICAL;
      auto measurer = m_content->m_measurer ? m_content->m_measurer :
        TextMeasurer(estimate_text_bounds);
      auto spans = std::vector<Span>();
      for(auto& cell : cells) {
        auto bounds =
          get_local_bounds(document, cell, BoundsType::GEOMETRY, measurer);
        if(!bounds) {
          return;
        }
        auto placed = document.get(cell).m_header.m_transform.map(*bounds);
        if(is_vertical) {
          spans.emplace_back(cell, placed.m_y, placed.m_y + placed.m_height);
        } else {
          spans.emplace_back(cell, placed.m_x, placed.m_x + placed.m_width);
        }
      }
      std::ranges::stable_sort(spans, std::ranges::greater(), &Span::m_start);
      auto& children = document.get(stack).m_children;
      auto index = static_cast<std::size_t>(
        std::ranges::find(children, cells.front()) - children.begin());
      for(auto i = std::size_t(0); i != spans.size(); ++i) {
        if(document.get(stack).m_children[index + i] != spans[i].m_id) {
          transaction.move(spans[i].m_id, stack, index + i);
        }
      }
      for(auto i = std::size_t(1); i != spans.size(); ++i) {
        if(spans[i].m_end > spans[i - 1].m_start) {
          return;
        }
      }
      for(auto i = std::size_t(1); i != spans.size(); ++i) {
        auto header = document.get(spans[i].m_id).m_header;
        header.m_stack_margin = spans[i - 1].m_start - spans[i].m_end;
        transaction.replace_header(std::move(header));
      }
    }

    std::optional<std::size_t> find_stack_index(
        const Document& document, const NodeId& container) const {
      auto rendered = find_rendered_node(document, container);
      auto group = rendered ? rendered->get_group() : nullptr;
      if(!group || !group->m_stack) {
        return std::nullopt;
      }
      auto& selection = m_target.m_selection;
      auto& children = document.get(container).m_children;
      auto has_background =
        group->m_stack->m_has_background && !children.empty();
      if(selection.empty() || has_background &&
          std::ranges::contains(selection, children.front())) {
        return static_cast<std::size_t>(has_background);
      }
      auto first = document.find(selection.front());
      if(!first || first->m_parent != container) {
        return std::nullopt;
      }
      auto index = children.size();
      for(auto& id : selection) {
        auto position = std::ranges::find(children, id);
        if(position == children.end()) {
          return std::nullopt;
        }
        index = std::min(index,
          static_cast<std::size_t>(position - children.begin()));
      }
      return index;
    }

    NodeId find_container(const Document& document, const NodeId& artboard,
        const Rect& bounds, Point delta) const {
      if(!m_target.m_container.is_nil() &&
          document.find(m_target.m_container)) {
        return m_target.m_container;
      } else if(!artboard.is_nil()) {
        return artboard;
      }
      return find_artboard_at(document, Rect(bounds.m_x + delta.m_x,
        bounds.m_y + delta.m_y, bounds.m_width, bounds.m_height));
    }

    static NodeId group(const Document& document, Transaction& transaction,
        const std::vector<NodeId>& nodes) {
      auto parent = document.get(nodes.front()).m_parent;
      auto header = NodeHeader();
      header.m_name = make_node_name(
        document, std::string(localize("name", "Group")) + ' ');
      auto id = transaction.append(parent, std::move(header), Group());
      for(auto i = std::size_t(0); i != nodes.size(); ++i) {
        transaction.move(nodes[i], id, i);
      }
      return id;
    }

    void paste_artboards(const Document& document, Transaction& transaction) {
      auto& trees = m_content->m_trees;
      auto bounds = std::optional<Rect>();
      for(auto& tree : trees) {
        if(Content::is_artboard(tree)) {
          auto& artboard = std::get<Box<Artboard>>(
            tree.m_nodes.front().m_payload);
          bounds = unite_bounds(bounds, artboard->m_frame);
        }
      }
      auto offset = Point(0, 0);
      if(m_target.m_view && bounds) {
        auto placed = place_artboards(
          document, m_target.m_selection, *m_target.m_view, *bounds);
        offset = Point(placed.m_x - bounds->m_x, placed.m_y - bounds->m_y);
      }
      auto namer = CopyNamer();
      auto mapping = make_mapping();
      for(auto& tree : trees) {
        if(!Content::is_artboard(tree)) {
          continue;
        }
        auto copy = make_copy(tree.m_nodes.front(), mapping);
        auto artboard = *std::get<Box<Artboard>>(copy.second);
        artboard.m_frame.m_x += offset.m_x;
        artboard.m_frame.m_y += offset.m_y;
        if(!artboard.m_layout_grid && !m_target.m_is_prototyping) {
          artboard.m_layout_grid = make_initial_grid(
            artboard, document.get_resources().m_grid_defaults);
        }
        copy.second = std::move(artboard);
        copy.first.m_name =
          make_artboard_name(document, copy.first.m_name, true);
        auto id = transaction.insert(NodeId(), get_artboard_index(document),
          std::move(copy.first), std::move(copy.second));
        insert_descendants(transaction, tree.m_nodes, mapping);
        namer.name(document, transaction, id, false);
        m_copies.push_back(id);
        m_roots.push_back(id);
      }
      insert_states(transaction, mapping);
      add_interactions(document, transaction, mapping);
    }

    Mapping make_mapping() const {
      auto mapping = m_localization;
      for(auto& tree : m_content->m_trees) {
        for(auto& entry : tree.m_nodes) {
          add_new_ids(entry.m_header.m_id, entry.m_payload, mapping);
        }
      }
      for(auto& tree : m_content->m_states) {
        for(auto& entry : tree) {
          add_new_ids(entry.m_header.m_id, entry.m_payload, mapping);
        }
      }
      return mapping;
    }

    void insert_states(Transaction& transaction, const Mapping& mapping) {
      for(auto& tree : m_content->m_states) {
        auto copy = make_copy(tree.front(), mapping);
        transaction.insert_root(std::move(copy.first), std::move(copy.second));
        insert_descendants(transaction, tree, mapping);
      }
    }

    void add_interactions(const Document& document, Transaction& transaction,
        const Mapping& mapping) {
      for(auto interaction : m_content->m_interactions) {
        if(!m_target.m_is_prototyping &&
            !m_content->m_instanced.contains(interaction.m_owner)) {
          continue;
        }
        interaction.m_id = NodeId();
        remap(interaction.m_owner, mapping);
        if(auto destination = get_destination(interaction.m_action)) {
          remap(*destination, mapping);
          if(!destination->is_nil() && !document.find(*destination) &&
              !is_mapped(mapping, *destination)) {
            continue;
          }
        }
        transaction.add_interaction(std::move(interaction));
      }
    }

    void add_resources(const Document& document, Transaction& transaction) {
      auto& resources = document.get_resources();
      for(auto& image : m_content->m_images) {
        if(!resources.m_images.contains(image.m_id)) {
          transaction.add_image(image);
        }
      }
      auto& mapping = m_localization;
      auto missing = std::unordered_set<ComponentId>();
      for(auto& component : m_content->m_components) {
        auto id = component.m_id;
        remap(id, mapping);
        if(!resources.m_components.contains(id)) {
          missing.insert(id);
        }
      }
      if(missing.empty()) {
        return;
      }
      auto inserted = std::unordered_set<NodeId>();
      for(auto& tree : m_content->m_masters) {
        auto root = tree.front().m_header.m_id;
        remap(root, mapping);
        if(document.find(root)) {
          continue;
        }
        for(auto& entry : tree) {
          auto header = entry.m_header;
          remap(header.m_id, mapping);
          inserted.insert(header.m_id);
          auto payload = entry.m_payload;
          remap(payload, mapping);
          if(&entry == &tree.front()) {
            m_pasted_masters.push_back(header.m_id);
            transaction.insert_root(std::move(header), std::move(payload));
          } else {
            auto parent = entry.m_parent;
            remap(parent, mapping);
            transaction.append(parent, std::move(header), std::move(payload));
          }
        }
      }
      for(auto component : m_content->m_components) {
        remap(component.m_id, mapping);
        if(!missing.contains(component.m_id)) {
          continue;
        }
        if(!mapping.empty()) {
          remap(component.m_master, mapping);
          for(auto& state : component.m_states) {
            remap(state.m_tree, mapping);
            remap(state.m_sync_map, mapping);
            remap(state.m_overrides, mapping);
          }
          if(component.m_link && is_document_link(*component.m_link)) {
            component.m_link = std::nullopt;
          }
        }
        transaction.add_component(std::move(component));
      }
      for(auto interaction : m_content->m_master_interactions) {
        remap(interaction.m_owner, mapping);
        if(!inserted.contains(interaction.m_owner)) {
          continue;
        }
        interaction.m_id = NodeId();
        if(auto destination = get_destination(interaction.m_action)) {
          remap(*destination, mapping);
          if(!destination->is_nil() && !document.find(*destination) &&
              !inserted.contains(*destination)) {
            continue;
          }
        }
        transaction.add_interaction(std::move(interaction));
      }
    }

    std::pair<NodeHeader, Payload> make_copy(
        const Content::Entry& entry, const Mapping& mapping) const {
      auto header = entry.m_header;
      header.m_id = mapping.at(entry.m_header.m_id);
      auto payload = entry.m_payload;
      remap(payload, mapping);
      if(auto group = std::get_if<Group>(&payload)) {
        if(auto& instance = group->m_component_instance) {
          instance->m_is_main = m_mains.contains(entry.m_header.m_id);
        }
      }
      return std::pair(std::move(header), std::move(payload));
    }

    std::vector<Content::Entry> anchor(
        std::vector<Content::Entry> entries, const Matrix& transform) const {
      auto worlds = std::unordered_map<NodeId, Matrix>();
      worlds.emplace(entries.front().m_header.m_id, transform);
      for(auto i = std::size_t(1); i < entries.size(); ++i) {
        auto& entry = entries[i];
        auto& parent = worlds.at(entry.m_parent);
        if(m_content->m_anchored.contains(entry.m_header.m_id)) {
          if(auto inverse = invert(parent)) {
            entry.m_header.m_transform = *inverse;
          }
        }
        worlds.emplace(entry.m_header.m_id,
          parent * entry.m_header.m_transform);
      }
      return entries;
    }

    static bool is_main(const Content::Entry& entry) {
      auto group = std::get_if<Group>(&entry.m_payload);
      return group && group->m_component_instance &&
        group->m_component_instance->m_is_main;
    }

    static void clear_inherited(Payload& payload) {
      auto group = std::get_if<Group>(&payload);
      if(!group || !group->m_component_instance) {
        return;
      }
      auto& overrides = group->m_component_instance->m_overrides;
      overrides.m_added.clear();
      overrides.m_reordered.clear();
      std::erase_if(overrides.m_owners, [&] (const auto& entry) {
        return std::ranges::find(overrides.m_removed, entry.first) ==
          overrides.m_removed.end();
      });
    }

    bool is_demoted(const Content::Entry& entry) const {
      return is_main(entry) && !m_mains.contains(entry.m_header.m_id);
    }

    void insert_descendants(Transaction& transaction,
        const std::vector<Content::Entry>& entries,
        const Mapping& mapping) const {
      auto mirrored = std::unordered_set<NodeId>();
      if(!entries.empty() && is_demoted(entries.front())) {
        mirrored.insert(entries.front().m_header.m_id);
      }
      for(auto i = std::size_t(1); i < entries.size(); ++i) {
        auto copy = make_copy(entries[i], mapping);
        auto is_mirrored = mirrored.contains(entries[i].m_parent);
        if(is_mirrored) {
          clear_inherited(copy.second);
        }
        if(is_mirrored || is_demoted(entries[i])) {
          mirrored.insert(entries[i].m_header.m_id);
        }
        transaction.append(mapping.at(entries[i].m_parent),
          std::move(copy.first), std::move(copy.second));
      }
    }
};

class Clipboard::AppearanceCommand : public Command {
  public:
    AppearanceCommand(Appearance appearance, std::vector<NodeId> nodes)
      : m_appearance(std::move(appearance)),
        m_nodes(std::move(nodes)) {}

    static std::optional<Appearance> make_appearance(const Content& content) {
      if(content.m_is_text || content.m_trees.size() != 1) {
        return std::nullopt;
      }
      auto& entries = content.m_trees.front().m_nodes;
      auto& root = entries.front();
      auto appearance = Appearance();
      appearance.m_kind = get_appearance_kind(root.m_payload);
      appearance.m_images = content.m_images;
      if(content.m_is_image) {
        appearance.m_is_image = true;
        auto fill = *find_fill(root.m_payload);
        if(auto image = std::get_if<ImageFill>(&fill)) {
          image->m_scale_behavior = ScaleBehavior::COVER;
        }
        appearance.m_fill = std::move(fill);
        return appearance;
      }
      appearance.m_opacity = root.m_header.m_opacity;
      appearance.m_blend_mode = root.m_header.m_blend_mode;
      if(appearance.m_kind == AppearanceKind::GROUP) {
        merge_leaves(entries, appearance);
        return appearance;
      }
      auto payload = root.m_payload;
      if(auto text = std::get_if<Box<Text>>(&payload)) {
        appearance.m_fill = get_text_fill(**text);
        appearance.m_text = **text;
      } else if(auto fill = find_fill(payload)) {
        appearance.m_fill = *fill;
      }
      if(auto style = find_style(payload)) {
        if(style->m_stroke) {
          appearance.m_stroke = make_stroke_edit(*style->m_stroke);
        } else {
          appearance.m_is_strokeless = true;
        }
        appearance.m_effects = style->m_effects;
      }
      if(auto shape = std::get_if<Box<Shape>>(&payload)) {
        if(auto rectangle =
            std::get_if<RectangleShape>(&(*shape)->m_geometry)) {
          appearance.m_radii = rectangle->m_radii;
        }
      }
      return appearance;
    }

    std::string get_label() const override {
      return "Paste Appearance";
    }

    void apply(const Document& document, Transaction& transaction) override {
      auto& fill = m_appearance.m_fill;
      if(auto image = fill ? std::get_if<ImageFill>(&*fill) : nullptr) {
        auto& images = m_appearance.m_images;
        auto resource = std::find_if(images.begin(), images.end(),
          [&] (const auto& resource) {
            return resource.m_id == image->m_image;
          });
        if(resource != images.end() &&
            !document.get_resources().m_images.contains(image->m_image)) {
          transaction.add_image(*resource);
        }
      }
      for(auto& id : get_top_level(document, m_nodes)) {
        apply(document, transaction, id, true);
        add_children(document, transaction, id);
      }
    }

  private:
    Appearance m_appearance;
    std::vector<NodeId> m_nodes;

    static bool visit(const std::vector<Content::Entry>& entries,
        const NodeId& parent, LeafStyles& styles) {
      for(auto& entry : entries) {
        if(entry.m_parent != parent) {
          continue;
        }
        if(std::holds_alternative<Group>(entry.m_payload)) {
          if(visit(entries, entry.m_header.m_id, styles)) {
            return true;
          }
          continue;
        }
        auto kind = get_appearance_kind(entry.m_payload);
        auto payload = entry.m_payload;
        if(has_fill(kind)) {
          auto& fill = *find_fill(payload);
          if(is_enabled(fill) && !std::holds_alternative<ImageFill>(fill)) {
            styles.m_fill.add(fill);
          }
        }
        if(auto style = find_style(payload);
            style && style->m_stroke && style->m_stroke->m_is_enabled) {
          auto& stroke = *style->m_stroke;
          styles.m_color.add(stroke.m_color);
          styles.m_width.add(stroke.m_width);
          styles.m_alignment.add(stroke.m_alignment);
          styles.m_dashes.add(stroke.m_dashes);
          styles.m_join.add(stroke.m_join);
          styles.m_cap.add(stroke.m_cap);
        }
        if(!styles.is_any_set()) {
          return true;
        }
      }
      return false;
    }

    static void merge_leaves(
        const std::vector<Content::Entry>& entries, Appearance& appearance) {
      auto styles = LeafStyles();
      if(visit(entries, entries.front().m_header.m_id, styles)) {
        return;
      }
      appearance.m_kind = AppearanceKind::RECTANGLE;
      appearance.m_effects = std::vector<Effect>();
      appearance.m_radii = CornerRadii(0, 0, 0, 0);
      if(styles.m_fill.is_set()) {
        appearance.m_fill = *styles.m_fill.m_value;
      }
      auto& stroke = appearance.m_stroke;
      stroke.m_is_enabled = true;
      stroke.m_miter_limit = Stroke().m_miter_limit;
      if(styles.m_color.is_set()) {
        stroke.m_color = *styles.m_color.m_value;
      }
      if(styles.m_width.is_set()) {
        stroke.m_width = *styles.m_width.m_value;
      }
      if(styles.m_alignment.is_set()) {
        stroke.m_alignment = *styles.m_alignment.m_value;
      }
      if(styles.m_dashes.is_set()) {
        stroke.m_dashes = *styles.m_dashes.m_value;
      }
      if(styles.m_join.is_set()) {
        stroke.m_join = *styles.m_join.m_value;
      }
      if(styles.m_cap.is_set()) {
        stroke.m_cap = *styles.m_cap.m_value;
      }
    }

    void add_children(const Document& document, Transaction& transaction,
        const NodeId& id) {
      auto group = document.get(id).get_group();
      if(!group || group->m_repeat_grid || group->m_scroll_group ||
          group->m_mask || group->m_component_instance) {
        return;
      }
      auto children = document.get(id).m_children;
      for(auto& child : children) {
        apply(document, transaction, child, false);
        add_children(document, transaction, child);
      }
    }

    void apply(const Document& document, Transaction& transaction,
        const NodeId& id, bool is_selected) {
      auto& appearance = m_appearance;
      auto kind = get_appearance_kind(document.get(id).m_payload);
      if(kind == AppearanceKind::NONE) {
        return;
      }
      if(is_selected && !appearance.m_is_image &&
          has_opacity(kind) && has_opacity(appearance.m_kind)) {
        auto header = document.get(id).m_header;
        header.m_opacity = appearance.m_opacity;
        header.m_blend_mode = appearance.m_blend_mode;
        if(header != document.get(id).m_header) {
          transaction.replace_header(std::move(header));
        }
      }
      apply_fill(document, transaction, id, kind, is_selected);
      if(appearance.m_is_image) {
        return;
      }
      auto payload = document.get(id).m_payload;
      auto is_path_open = is_open(payload);
      if(auto style = find_editable_style(payload)) {
        apply_style(*style, kind, is_path_open, is_selected);
      }
      if(auto shape = std::get_if<Box<Shape>>(&payload);
          shape && appearance.m_radii &&
          appearance.m_kind == AppearanceKind::RECTANGLE) {
        if(auto rectangle =
            std::get_if<RectangleShape>(&shape->edit().m_geometry)) {
          rectangle->m_radii = *appearance.m_radii;
        }
      }
      if(auto text = std::get_if<Box<Text>>(&payload);
          text && appearance.m_text) {
        auto edited = edit_text_style(**text,
          TextRange(0, (*text)->m_content->size()),
          make_text_edit(*appearance.m_text));
        auto& paragraph = appearance.m_text->m_paragraph_style;
        auto paragraph_edit = ParagraphStyleEdit();
        paragraph_edit.m_alignment = paragraph.m_alignment;
        paragraph_edit.m_line_height = paragraph.m_line_height;
        paragraph_edit.m_paragraph_spacing = paragraph.m_paragraph_spacing;
        *text = edit_paragraph_style(edited, paragraph_edit);
      }
      if(payload != document.get(id).m_payload) {
        transaction.replace_payload(id, std::move(payload));
      }
    }

    void apply_fill(const Document& document, Transaction& transaction,
        const NodeId& id, AppearanceKind kind, bool is_selected) {
      auto& source = m_appearance.m_fill;
      auto target = find_fill(document.get(id).m_payload);
      if(!source || !target || !has_fill(kind) ||
          !has_fill(m_appearance.m_kind)) {
        return;
      }
      if(!is_selected && !(is_enabled(*target) && is_enabled(*source))) {
        return;
      } else if(kind == AppearanceKind::TEXT &&
          !std::holds_alternative<SolidFill>(*source)) {
        return;
      } else if(kind == AppearanceKind::ARTBOARD &&
          std::holds_alternative<ImageFill>(*source)) {
        return;
      }
      auto command = SetFillCommand(std::vector{id}, *source);
      command.apply(document, transaction);
    }

    void apply_style(Style& style, AppearanceKind kind, bool is_open,
        bool is_selected) const {
      auto& appearance = m_appearance;
      if(!has_stroke(kind) || !has_stroke(appearance.m_kind)) {
        return;
      }
      auto& source = appearance.m_stroke;
      auto is_source_enabled =
        !appearance.m_is_strokeless && source.m_is_enabled.value_or(true);
      auto is_target_enabled = style.m_stroke && style.m_stroke->m_is_enabled;
      if(is_selected || (is_target_enabled && is_source_enabled)) {
        apply_stroke(style.m_stroke, kind, is_open);
      } else if(style.m_stroke && !appearance.m_is_strokeless) {
        apply_stroke_shape(*style.m_stroke);
      }
      if(appearance.m_effects) {
        replace_effects(
          style.m_effects, *appearance.m_effects, EffectKind::DROP_SHADOW);
        replace_effects(
          style.m_effects, *appearance.m_effects, EffectKind::BLUR);
        if(has_inner_shadow(kind) && has_inner_shadow(appearance.m_kind)) {
          replace_effects(
            style.m_effects, *appearance.m_effects, EffectKind::INNER_SHADOW);
        }
      }
    }

    void apply_stroke(std::optional<Stroke>& target, AppearanceKind kind,
        bool is_open) const {
      auto& appearance = m_appearance;
      auto& source = appearance.m_stroke;
      if(appearance.m_is_strokeless) {
        if(kind == AppearanceKind::LINE) {
          auto stroke = target.value_or(Stroke());
          stroke.m_color = make_color(112, 112, 112);
          target = stroke;
        } else if(kind != AppearanceKind::TEXT || target) {
          target = std::nullopt;
        }
        return;
      }
      auto is_new = !target;
      auto stroke = target.value_or(Stroke());
      if(is_new) {
        stroke.m_is_enabled = false;
      }
      if(source.m_color) {
        stroke.m_color = *source.m_color;
      }
      if(source.m_width) {
        stroke.m_width = *source.m_width;
      }
      apply_stroke_shape(stroke);
      if(source.m_alignment && kind != AppearanceKind::TEXT &&
          kind != AppearanceKind::LINE && !is_open) {
        stroke.m_alignment = *source.m_alignment;
      }
      auto is_enabling = source.m_is_enabled &&
        !(kind == AppearanceKind::TEXT &&
          appearance.m_kind != AppearanceKind::TEXT) &&
        !(kind == AppearanceKind::LINE && !*source.m_is_enabled);
      if(is_enabling) {
        stroke.m_is_enabled = *source.m_is_enabled;
      }
      target = stroke;
    }

    void apply_stroke_shape(Stroke& stroke) const {
      auto& source = m_appearance.m_stroke;
      if(source.m_cap) {
        stroke.m_cap = *source.m_cap;
      }
      if(source.m_join) {
        stroke.m_join = *source.m_join;
      }
      if(source.m_miter_limit) {
        stroke.m_miter_limit = *source.m_miter_limit;
      }
      if(source.m_dashes) {
        stroke.m_dashes = *source.m_dashes;
      }
    }
};

std::shared_ptr<const Clipboard::Content>& Clipboard::get_published() {
  static auto published = std::shared_ptr<const Content>();
  return published;
}

Clipboard::Clipboard()
  : Clipboard(get_default_image_directory()) {}

Clipboard::Clipboard(std::filesystem::path directory)
  : m_directory(std::move(directory)) {}

Clipboard::~Clipboard() = default;

bool Clipboard::is_empty() const {
  return !m_content;
}

bool Clipboard::is_copyable(
    const Document& document, const std::vector<NodeId>& nodes) {
  return !get_copyable(document, nodes).empty();
}

bool Clipboard::copy(const Document& document,
    const std::vector<NodeId>& nodes, const TextMeasurer& measurer,
    const XdTextLayout& layout, const XdClipboardSource& source) {
  auto roots = get_copied_nodes(document, nodes, measurer);
  if(roots.empty()) {
    return false;
  }
  if(std::any_of(roots.begin(), roots.end(), [&] (const auto& id) {
      return document.get(id).get_reference();
    })) {
    auto scratch = Document();
    Content::duplicate(document, roots, {}, scratch);
    auto transaction = Transaction(scratch);
    for(auto& root : roots) {
      materialize_reference(scratch, transaction, root);
    }
    transaction.commit();
    return copy(scratch, roots, measurer, layout, source);
  }
  auto scratch = std::unique_ptr<Document>();
  auto content = Content::make(document, roots, measurer, scratch);
  content->m_measurer = measurer;
  content->m_layout = layout;
  auto items = std::vector<XdClipboardItem>();
  for(auto i = std::size_t(0); i != roots.size(); ++i) {
    items.push_back(XdClipboardItem(roots[i],
      content->m_trees[i].m_transform, content->m_trees[i].m_offset));
  }
  auto folder = std::filesystem::path();
  auto error = std::error_code();
  if(!m_directory.empty()) {
    folder = m_directory / to_folder_name(content->m_mark);
    if(!std::filesystem::create_directories(folder, error) || error) {
      folder.clear();
    }
  }
  content->m_source = source.m_id;
  content->m_path = source.m_path;
  if(auto& detached = content->m_detached) {
    detached->m_measurer = content->m_measurer;
    detached->m_layout = content->m_layout;
    detached->m_source = content->m_source;
    detached->m_path = content->m_path;
  }
  content->m_xd = write_xd_clipboard(scratch ? *scratch : document, items,
    content->get_bounds().value_or(Rect(0, 0, 0, 0)), layout, folder,
    source);
  auto& folders = get_image_folders();
  for(auto& earlier : folders) {
    std::filesystem::remove_all(earlier, error);
  }
  folders.clear();
  if(!folder.empty()) {
    if(std::filesystem::is_empty(folder, error)) {
      std::filesystem::remove(folder, error);
    } else {
      folders.push_back(folder);
    }
  }
  m_content = std::move(content);
  get_published() = m_content;
  return true;
}

std::vector<NodeId> Clipboard::get_copied_nodes(const Document& document,
    const std::vector<NodeId>& nodes, const TextMeasurer& measurer) {
  auto roots = get_copyable(document, nodes);
  if(roots.empty()) {
    return roots;
  }
  if(document.get(roots.front()).get_artboard()) {
    auto get_position = [&] (const NodeId& id) {
      return get_world_bounds(document, id, BoundsType::GEOMETRY,
        measurer).value_or(Rect(0, 0, 0, 0)).get_top_left();
    };
    std::stable_sort(roots.begin(), roots.end(),
      [&] (const auto& left, const auto& right) {
        auto first = get_position(left);
        auto second = get_position(right);
        return first.m_y < second.m_y ||
          (first.m_y == second.m_y && first.m_x < second.m_x);
      });
  } else {
    sort_by_z_order(document, roots);
  }
  return roots;
}

std::string Clipboard::make_svg_code(const Document& document,
    const std::vector<NodeId>& nodes, const TextMeasurer& measurer,
    const XdTextLayout& layout) {
  auto roots = get_copied_nodes(document, nodes, measurer);
  if(roots.empty()) {
    return std::string();
  }
  return Rellu::make_svg_code(
    document, roots, SvgTextServices(layout, measurer));
}

std::unique_ptr<QMimeData> Clipboard::make_svg_mime_data(
    const std::string& svg) {
  auto data = std::make_unique<DeferredMimeData>();
  data->setData(DROP_EFFECT_TYPE, make_drop_effect());
  data->setData(SVG_TYPE, to_svg_data(svg));
  auto text = QString::fromUtf8(svg);
  if(register_native_formats()) {
    data->defer_native(TEXT_TYPE, [text] {
      return QVariant(text);
    });
  } else {
    data->setText(text);
  }
  return data;
}

QByteArray Clipboard::make_bitmap(const QImage& image) {
  auto pixels =
    image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
  auto width = pixels.width();
  auto height = pixels.height();
  auto bytes = QByteArray();
  auto append = [&] (auto value) {
    bytes.append(reinterpret_cast<const char*>(&value), sizeof(value));
  };
  append(std::uint32_t(40));
  append(std::int32_t(width));
  append(std::int32_t(height));
  append(std::uint16_t(1));
  append(std::uint16_t(32));
  append(std::uint32_t(3));
  append(std::uint32_t(4 * width * height));
  append(std::int32_t(0));
  append(std::int32_t(0));
  append(std::uint32_t(0));
  append(std::uint32_t(0));
  append(std::uint32_t(0x00FF0000));
  append(std::uint32_t(0x0000FF00));
  append(std::uint32_t(0x000000FF));
  for(auto row = height - 1; row >= 0; --row) {
    auto line = pixels.constScanLine(row);
    for(auto column = 0; column != width; ++column) {
      auto pixel = reinterpret_cast<const QRgb*>(line)[column];
      bytes.append(static_cast<char>(qBlue(pixel)));
      bytes.append(static_cast<char>(qGreen(pixel)));
      bytes.append(static_cast<char>(qRed(pixel)));
      bytes.append(static_cast<char>(qAlpha(pixel)));
    }
  }
  return bytes;
}

std::optional<Rect> Clipboard::get_bitmap_bounds(const Document& document,
    const std::vector<NodeId>& nodes, const TextMeasurer& measurer) {
  auto bounds = std::optional<Rect>();
  for(auto& id : nodes) {
    if(auto drawn =
        get_world_bounds(document, id, BoundsType::DRAW, measurer)) {
      bounds = bounds ? unite(*bounds, *drawn) : *drawn;
    }
  }
  return bounds;
}

void Clipboard::clear() {
  m_content.reset();
}

std::filesystem::path Clipboard::get_default_image_directory() {
  return std::filesystem::path(
    QDir::temp().filePath(IMAGE_DIRECTORY).toStdU16String());
}

void Clipboard::remove_stale_images(
    const std::filesystem::path& directory, const QMimeData* data) {
  auto error = std::error_code();
  auto current = std::filesystem::path();
  auto time = std::optional<std::filesystem::file_time_type>();
  if(data && data->hasFormat(XD_TYPE)) {
    auto xd = decode_text(data->data(XD_TYPE));
    for(auto& entry :
        std::filesystem::directory_iterator(directory, error)) {
      if(xd.contains(QString::fromStdU16String(
          entry.path().filename().u16string()))) {
        current = entry.path();
        if(auto modified = std::filesystem::last_write_time(current, error);
            !error) {
          time = modified;
        }
        break;
      }
    }
  }
  auto stale = std::vector<std::filesystem::path>();
  for(auto& entry :
      std::filesystem::directory_iterator(directory, error)) {
    if(entry.path() == current) {
      continue;
    }
    auto modified = entry.last_write_time(error);
    if(error || !time || modified < *time) {
      stale.push_back(entry.path());
    }
  }
  for(auto& path : stale) {
    std::filesystem::remove_all(path, error);
  }
}

void Clipboard::release_system_data() {
  auto clipboard = QGuiApplication::clipboard();
  if(!clipboard || !clipboard->ownsClipboard()) {
    return;
  }
  if(auto data = clipboard->mimeData(); data && data->hasFormat(XD_TYPE)) {
    clipboard->clear();
  }
}

std::unique_ptr<QMimeData> Clipboard::make_mime_data(
    const BitmapRenderer& renderer) const {
  if(!m_content) {
    return nullptr;
  }
  auto data = std::make_unique<DeferredMimeData>();
  data->setData(DROP_EFFECT_TYPE, make_drop_effect());
  if(!m_content->m_xd.isEmpty()) {
    data->setData(XD_TYPE, m_content->m_xd);
  }
  if(m_content->m_measurer && !m_content->m_trees.empty()) {
    auto content = m_content;
    auto snapshot = std::make_shared<std::shared_ptr<Content::Snapshot>>();
    auto get_snapshot = [content, snapshot] {
      if(!*snapshot) {
        *snapshot = content->make_snapshot(false);
      }
      return *snapshot;
    };
    data->defer(SVG_TYPE, [content] {
      auto copied = content->make_snapshot(true);
      return QVariant(to_svg_data(Rellu::make_svg_code(copied->m_document,
        copied->m_roots, SvgTextServices(content->m_layout,
          content->m_measurer))));
    });
    if(renderer) {
      auto render = [content, get_snapshot, renderer] {
        auto copied = get_snapshot();
        auto bounds = get_bitmap_bounds(copied->m_document, copied->m_roots,
          content->m_measurer);
        if(!bounds) {
          return QImage();
        }
        return renderer(copied->m_document, copied->m_roots, *bounds);
      };
      if(register_native_formats()) {
        data->defer_native(get_native_bitmap_type(), [render] {
          auto image = render();
          if(image.isNull()) {
            return QVariant(QByteArray());
          }
          return QVariant(make_bitmap(image));
        });
      } else {
        data->defer(IMAGE_TYPE, [render] {
          return QVariant(render());
        });
      }
    }
  }
  return data;
}

bool Clipboard::is_loadable(const QMimeData& data) {
  return data.hasFormat(XD_TYPE) || data.hasImage() || data.hasText() ||
    !find_svg(data).isEmpty();
}

bool Clipboard::is_appearance_loadable(const QMimeData& data) {
  return data.hasFormat(XD_TYPE) || data.hasImage();
}

bool Clipboard::load(const QMimeData& data, const TextMeasurer& measurer) {
  if(data.hasFormat(XD_TYPE)) {
    auto xd = data.data(XD_TYPE);
    auto is_held = [&] (const std::shared_ptr<const Content>& content) {
      return content && !content->m_xd.isEmpty() &&
        xd.startsWith(content->m_xd);
    };
    if(is_held(m_content)) {
      return true;
    } else if(auto& published = get_published(); is_held(published)) {
      m_content = published;
      return true;
    }
    auto scratch = Document();
    try {
      auto read =
        read_xd_clipboard(xd, scratch, find_embedded_images(data));
      auto& canvas = scratch.get_canvas();
      if(!canvas.empty()) {
        auto content = Content::make(scratch, canvas, measurer);
        auto index = std::size_t(0);
        for(auto& tree : content->m_trees) {
          tree.m_artboard = NodeId();
          if(!Content::is_artboard(tree)) {
            if(index < read.m_offsets.size()) {
              tree.m_offset = read.m_offsets[index];
            }
            ++index;
          }
        }
        content->m_is_foreign = true;
        content->m_source = read.m_document;
        m_content = std::move(content);
        return true;
      }
    } catch(const std::exception&) {}
  }
  if(auto svg = find_svg(data); !svg.isEmpty()) {
    auto scratch = Document();
    try {
      auto anchored = read_svg(
        svg, scratch, SvgMeasurer(&measure_font, &measure_width));
      resolve_fonts(scratch);
      auto& canvas = scratch.get_canvas();
      if(!canvas.empty()) {
        auto content = Content::make(scratch, canvas, measurer);
        content->m_is_sequenced = true;
        content->m_is_foreign = true;
        content->m_anchored.insert(anchored.begin(), anchored.end());
        m_content = std::move(content);
        return true;
      }
    } catch(const std::runtime_error&) {
      m_content = nullptr;
      return false;
    } catch(const std::exception&) {}
  }
  if(data.hasImage()) {
    auto image = qvariant_cast<QImage>(data.imageData());
    if(!image.isNull()) {
      auto bytes = QByteArray();
      auto buffer = QBuffer(&bytes);
      buffer.open(QIODevice::WriteOnly);
      image.save(&buffer, "PNG");
      auto resource = ImageResource();
      resource.m_id = Content::make_image_id(bytes);
      resource.m_media_type = "image/png";
      auto raw = std::vector<std::byte>(static_cast<std::size_t>(bytes.size()));
      std::memcpy(raw.data(), bytes.constData(), raw.size());
      resource.m_data = Shared(std::move(raw));
      auto size = Size(image.width(), image.height());
      auto fill = ImageFill();
      fill.m_image = resource.m_id;
      fill.m_size = size;
      auto shape = Shape();
      shape.m_geometry =
        RectangleShape(Rect(0, 0, size.m_width, size.m_height));
      shape.m_style.m_fill = fill;
      auto header = NodeHeader();
      header.m_aspect_lock = size;
      auto content = Content::make_node(std::move(header), shape,
        std::string(localize("name", "Image")) + ' ');
      content->m_images.push_back(std::move(resource));
      content->m_is_image = true;
      m_content = std::move(content);
      return true;
    }
  }
  if(data.hasText()) {
    auto text = data.text();
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    auto content = text.toStdU16String();
    if(!content.empty()) {
      m_content = Content::make_text(content);
      return true;
    }
  }
  return static_cast<bool>(m_content);
}

std::unique_ptr<Command> Clipboard::make_paste_command(
    const PasteTarget& target) const {
  if(!m_content) {
    return nullptr;
  }
  return std::make_unique<PasteCommand>(m_content, target, false);
}

std::vector<ImportFailure> Clipboard::load_files(
    const std::vector<std::filesystem::path>& paths,
    const TextMeasurer& measurer) {
  auto failures = std::vector<ImportFailure>();
  auto contents = std::vector<std::shared_ptr<Content>>();
  for(auto& path : paths) {
    auto error = std::optional<ImportError>();
    if(auto content = Content::read_file(path, measurer, error)) {
      contents.push_back(std::move(content));
    } else if(error) {
      failures.push_back(ImportFailure(path, *error));
    }
  }
  if(contents.empty()) {
    m_content = nullptr;
    return failures;
  }
  auto content = std::make_shared<Content>();
  for(auto& file : contents) {
    std::move(file->m_trees.begin(), file->m_trees.end(),
      std::back_inserter(content->m_trees));
    for(auto& image : file->m_images) {
      if(std::ranges::none_of(content->m_images, [&] (const auto& held) {
          return held.m_id == image.m_id;
        })) {
        content->m_images.push_back(std::move(image));
      }
    }
    content->m_anchored.insert(
      file->m_anchored.begin(), file->m_anchored.end());
  }
  content->m_is_sequenced = true;
  content->m_is_foreign = true;
  content->m_mark = QUuid::createUuid().toByteArray();
  m_content = std::move(content);
  return failures;
}

std::unique_ptr<Command> Clipboard::make_import_command(
    const PasteTarget& target) const {
  if(!m_content) {
    return nullptr;
  }
  return std::make_unique<PasteCommand>(m_content, target, true);
}

bool Clipboard::is_text_file(const std::filesystem::path& path) {
  auto extension = QString::fromStdU16String(
    path.extension().u16string()).toLower();
  return extension == ".txt" || extension == ".csv";
}

std::unique_ptr<Command> Clipboard::make_drop_command(const Document& document,
    const std::vector<std::filesystem::path>& paths, const NodeId& target,
    Point position, const NodeId& artboard, const TextMeasurer& measurer,
    std::vector<ImportFailure>& failures) {
  if(paths.empty()) {
    return nullptr;
  }
  auto place = PasteTarget();
  place.m_focus = artboard;
  place.m_view = Rect(position.m_x - 0.5, position.m_y - 0.5, 1, 1);
  place.m_drop_point = position;
  if(is_text_file(paths.front())) {
    auto file = QFile(QString::fromStdU16String(paths.front().u16string()));
    if(!file.open(QIODevice::ReadOnly)) {
      failures.push_back(ImportFailure(paths.front(), ImportError::IMAGE));
      return nullptr;
    }
    auto content = QString::fromUtf8(file.readAll());
    content.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    content.replace(QChar('\r'), QChar('\n'));
    auto node = document.find(target);
    if(node && node->get_text()) {
      auto lines = std::vector<std::u16string>();
      for(auto& line : content.split(QChar('\n'))) {
        if(!line.isEmpty()) {
          lines.push_back(line.toStdU16String());
        }
      }
      if(lines.empty()) {
        return nullptr;
      }
      return std::make_unique<TextSeriesCommand>(target, std::move(lines));
    }
  }
  auto node = document.find(target);
  if(node && node->get_shape()) {
    auto fills = std::vector<Fill>();
    auto images = std::vector<ImageResource>();
    auto name = std::string();
    for(auto& path : paths) {
      auto file = QFile(QString::fromStdU16String(path.u16string()));
      auto extension = QString::fromStdU16String(
        path.extension().u16string()).toLower();
      if(is_text_file(path) || extension == ".svg" ||
          !file.open(QIODevice::ReadOnly)) {
        continue;
      }
      auto error = std::optional<ImportError>();
      auto read = Content::read_image_file(
        QString::fromStdU16String(path.u16string()), file.readAll(), error);
      if(!read || read->m_trees.empty() || read->m_images.empty()) {
        if(error) {
          failures.push_back(ImportFailure(path, *error));
        }
        continue;
      }
      auto fill = find_fill(read->m_trees.front().m_nodes.front().m_payload);
      if(!fill || !std::holds_alternative<ImageFill>(*fill)) {
        continue;
      }
      auto image = std::get<ImageFill>(*fill);
      image.m_scale_behavior = ScaleBehavior::COVER;
      fills.push_back(Fill(std::move(image)));
      images.insert(images.end(), read->m_images.begin(),
        read->m_images.end());
      if(name.empty()) {
        name = QString::fromStdU16String(
          path.stem().u16string()).toStdString();
      }
    }
    if(!fills.empty()) {
      return std::make_unique<ImageSeriesCommand>(
        target, std::move(fills), std::move(images), std::move(name));
    }
  }
  auto clipboard = Clipboard(std::filesystem::path());
  auto loaded = clipboard.load_files(paths, measurer);
  failures.insert(failures.end(), loaded.begin(), loaded.end());
  return clipboard.make_import_command(place);
}

bool Clipboard::is_from_other_document(const std::string& document) const {
  if(!m_content || m_content->m_is_text) {
    return false;
  } else if(m_content->m_source.empty()) {
    return m_content->m_is_foreign;
  }
  return m_content->m_source != document;
}

std::vector<std::string> Clipboard::get_linked_documents(
    const XdClipboardSource& target) const {
  auto documents = std::vector<std::string>();
  if(!m_content || m_content->m_source == target.m_id) {
    return documents;
  }
  for(auto& component : m_content->m_components) {
    auto reference = m_content->m_path;
    if(component.m_link) {
      if(!is_document_link(*component.m_link)) {
        continue;
      }
      reference = to_document_path(component.m_link->m_reference);
    }
    if(!reference.empty() && reference != target.m_path &&
        std::find(documents.begin(), documents.end(), reference) ==
          documents.end()) {
      documents.push_back(reference);
    }
  }
  return documents;
}

int Clipboard::count_missing_mains(
    const Document& document, const std::string& id) const {
  auto components = std::unordered_set<ComponentId>();
  auto is_other = is_from_other_document(id);
  if(m_content && (!is_other || m_content->m_path.empty())) {
    for(auto& tree : m_content->m_trees) {
      for(auto& entry : tree.m_nodes) {
        auto group = std::get_if<Group>(&entry.m_payload);
        if(group && group->m_component_instance &&
            group->m_component_instance->m_is_main &&
            (is_other || find_main_component(document,
              group->m_component_instance->m_component).is_nil())) {
          components.insert(group->m_component_instance->m_component);
        }
      }
    }
  }
  return static_cast<int>(components.size());
}

std::unique_ptr<Command> Clipboard::make_paste_appearance_command(
    std::vector<NodeId> nodes) const {
  if(!m_content || nodes.empty()) {
    return nullptr;
  }
  auto appearance = AppearanceCommand::make_appearance(*m_content);
  if(!appearance) {
    return nullptr;
  }
  return std::make_unique<AppearanceCommand>(
    std::move(*appearance), std::move(nodes));
}

std::unique_ptr<Command> Clipboard::make_replace_image_command(
    const NodeId& node) const {
  if(!m_content || m_content->m_is_text || m_content->m_trees.size() != 1) {
    return nullptr;
  }
  auto& root = m_content->m_trees.front().m_nodes.front();
  auto fill = find_fill(root.m_payload);
  if(!fill || !std::holds_alternative<ImageFill>(*fill)) {
    return nullptr;
  }
  auto appearance = Appearance();
  appearance.m_kind = get_appearance_kind(root.m_payload);
  appearance.m_images = m_content->m_images;
  appearance.m_is_image = true;
  auto image = std::get<ImageFill>(*fill);
  image.m_scale_behavior = ScaleBehavior::COVER;
  appearance.m_fill = Fill(std::move(image));
  auto commands = std::vector<std::unique_ptr<Command>>();
  commands.push_back(std::make_unique<AppearanceCommand>(
    std::move(appearance), std::vector{node}));
  return std::make_unique<CompositeCommand>(
    "Replace Image...", std::move(commands));
}
