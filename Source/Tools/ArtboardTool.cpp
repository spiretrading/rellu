#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "Rellu/Commands/ArtboardCommands.hpp"
#include "Rellu/Commands/ArtboardPlacement.hpp"
#include "Rellu/Commands/CreationCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Localization/Localization.hpp"
#include "Rellu/Tools/ArtboardCreation.hpp"
#include "Rellu/Tools/ArtboardTool.hpp"

using namespace Rellu;

namespace {
  class DrawArtboardCommand : public Command {
    public:
      DrawArtboardCommand(
          NodeHeader header, Artboard artboard, bool is_capturing)
        : m_insert("Draw Artboard", NodeId(), std::move(header),
            std::move(artboard)),
          m_is_capturing(is_capturing) {}

      std::string get_label() const override {
        return m_insert.get_label();
      }

      void apply(const Document& document, Transaction& transaction) override {
        m_insert.apply(document, transaction);
        if(m_is_capturing) {
          update_artboard_contents(document, transaction, m_insert.get_node());
        }
      }

      bool merge(const Command& command) override {
        auto draw = dynamic_cast<const DrawArtboardCommand*>(&command);
        if(!draw || !m_insert.merge(draw->m_insert)) {
          return false;
        }
        m_is_capturing = draw->m_is_capturing;
        return true;
      }

      std::optional<std::vector<NodeId>> get_selection() const override {
        return m_insert.get_selection();
      }

      bool is_selection_edit() const override {
        return false;
      }

    private:
      InsertNodeCommand m_insert;
      bool m_is_capturing;
  };
}

ArtboardTool::ArtboardTool()
  : DrawTool(std::string(localize("name", "Artboard")) + " \xE2\x80\x93 ",
      CursorKind::ARTBOARD) {}

std::unique_ptr<Command> ArtboardTool::make_command(ToolContext& context,
    NodeHeader header, Point start, Point end,
    Qt::KeyboardModifiers modifiers) {
  auto box = make_box(context, start, end, modifiers);
  if(!(box.m_width > 0) || !(box.m_height > 0)) {
    return nullptr;
  }
  if(auto node = context.get_document().find(header.m_id)) {
    header.m_name = node->m_header.m_name;
  } else {
    header.m_name = make_artboard_name(
      context.get_document(), localize("name", "Artboard"), false);
  }
  header.m_constraints.m_is_enabled = false;
  auto artboard = Artboard();
  artboard.m_frame = box;
  artboard.m_background = SolidFill(make_color(255, 255, 255));
  artboard.m_layout_grid = make_initial_grid(
    artboard, context.get_document().get_resources().m_grid_defaults);
  return std::make_unique<DrawArtboardCommand>(
    std::move(header), std::move(artboard), false);
}

void ArtboardTool::complete(ToolContext& context, const NodeId& id) {
  auto node = context.get_document().find(id);
  if(!node || !node->get_artboard()) {
    return;
  }
  context.get_editor().merge(std::make_unique<DrawArtboardCommand>(
    node->m_header, *node->get_artboard(), true));
}

NodeId ArtboardTool::find_parent(
    const ToolContext& context, Point point) const {
  return NodeId();
}

void ArtboardTool::click(ToolContext& context, Point point) {
  auto& editor = context.get_editor();
  auto artboard = context.get_titles().find(context.to_view(point));
  if(artboard.is_nil()) {
    create_clicked_artboard(context, point);
    return;
  }
  auto& edit = editor.get_context();
  while(!edit.get_container().is_nil()) {
    edit.exit();
  }
  editor.get_selection().select(artboard);
}
