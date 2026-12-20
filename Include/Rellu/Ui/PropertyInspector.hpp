#ifndef RELLU_UI_PROPERTY_INSPECTOR_HPP
#define RELLU_UI_PROPERTY_INSPECTOR_HPP
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <QScrollArea>
#include <QString>
#include <QStringList>
#include <QVBoxLayout>
#include <QWidget>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Editor/Editor.hpp"
#include "Rellu/Model/ChangeSet.hpp"
#include "Rellu/Model/Document.hpp"
#include "Rellu/Model/Node.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Model/Subscription.hpp"
#include "Rellu/Ui/ActionRegistry.hpp"
#include "Rellu/Ui/AppBar.hpp"
#include "Rellu/Ui/ColorPicker.hpp"
#include "Rellu/Ui/GridActions.hpp"
#include "Rellu/Ui/PropertyDescriptor.hpp"
#include "Rellu/Ui/PropertyEditors.hpp"

namespace Rellu {

  /**
   * The property inspector at the right of the window, showing the
   * properties a document's inspected nodes share in Adobe XD's sections,
   * kept up to date as the document changes. With an editor, it inspects
   * the editor's selection and edits the properties that have a property
   * editor through commands, each field's successive entries merging into
   * one undoable step until the field is left; the other properties are
   * shown read-only, and every field is disabled while an inspected node is
   * locked. The text section of text being edited in place follows its caret
   * and selection, and its font family and style fields complete a name
   * typed with the first one offered starting with it, ignoring case,
   * applying only a name offered and otherwise restoring the value. Its
   * swatches open Adobe XD's color picker, whose edits
   * merge into one undoable step until it closes. Its buttons trigger the
   * actions of an ActionRegistry. As in Adobe XD, Enter and Tab apply a
   * field's value and Escape restores it, each giving up the keyboard focus,
   * and a property whose editor is live shows as it is typed without
   * recording a step, Escape restoring its value from before and entering
   * it recording one step from the value before.
   */
  class PropertyInspector : public QWidget {
    public:

      /**
       * The type of function called when a field gives up the keyboard
       * focus after Enter, Tab or Escape, or as the fields are rebuilt.
       */
      using ReleaseHandler = std::function<void ()>;

      /** The type of function ending the editing of text in place. */
      using EditEndHandler = std::function<void ()>;

      /**
       * The type of function called as the keyboard focus moves among the
       * fields.
       * @param path The path of the field focused, empty for none.
       */
      using FocusHandler = std::function<void (const std::string& path)>;

      /** The width of the inspector in device independent pixels. */
      static constexpr auto WIDTH = 290;

      /**
       * Constructs a PropertyInspector without a document.
       * @param parent The parent widget.
       */
      explicit PropertyInspector(QWidget* parent = nullptr);

      ~PropertyInspector() override;

      /**
       * Sets the document whose nodes are inspected, without an editor,
       * clearing the inspected nodes.
       * @param document The document, or <code>nullptr</code> for none. It
       *        must outlive this inspector or be replaced first.
       */
      void set_document(Document* document);

      /** Returns the editor whose selection is edited, if any. */
      Editor* get_editor() const;

      /**
       * Edits the selection of an editor, following it as it changes.
       * @param editor The editor, or <code>nullptr</code> for none. It must
       *        outlive this inspector or be replaced first.
       */
      void set_editor(Editor* editor);

      /**
       * Sets the editors of the properties that can be edited.
       * @param editors The property editors.
       */
      void set_property_editors(PropertyEditors editors);

      /**
       * Sets the function measuring text.
       * @param measurer The function measuring text.
       */
      void set_measurer(TextMeasurer measurer);

      /**
       * Sets the function listing the font families the font family field
       * offers, an empty name separating groups.
       * @param families The function returning the family names.
       */
      void set_font_families(std::function<QStringList ()> families);

      /**
       * Sets the function listing the styles of a font family the font style
       * field offers, the field being enabled only for a family of more than
       * one style.
       * @param styles The function returning the style names of a family.
       */
      void set_font_styles(
        std::function<QStringList (const QString& family)> styles);

      /**
       * Sets the registry whose actions the inspector's buttons trigger,
       * such as object.align.left, each button enabled while its action is.
       * @param actions The registry, or <code>nullptr</code> to disable the
       *        buttons. It must outlive this inspector or be replaced first.
       */
      void set_actions(ActionRegistry* actions);

      /**
       * Sets the grid settings the grid section shows and changes, its
       * checkbox toggling the kind of grid offered and its type showing only
       * the kind chosen.
       * @param actions The grid settings, or <code>nullptr</code> to show no
       *        grid as editable. They must outlive this inspector or be
       *        replaced first.
       */
      void set_grid_actions(GridActions* actions);

      /**
       * Shows the inspector of a workspace.
       * @param workspace The workspace.
       */
      void set_workspace(Workspace workspace);

      /**
       * Shows a widget below the sections of the design workspace, taking
       * ownership of it.
       * @param footer The widget, or <code>nullptr</code> for none.
       * @param is_exclusive Whether the sections are hidden while it shows.
       */
      void set_footer(QWidget* footer, bool is_exclusive);

      /**
       * Returns the id of the primary node inspected, or nil if there is
       * none.
       */
      const NodeId& get_current() const;

      /**
       * Inspects a single node.
       * @param id The node's id, or nil to inspect nothing.
       */
      void set_current(const NodeId& id);

      /** Returns the nodes inspected. */
      const std::vector<NodeId>& get_nodes() const;

      /**
       * Inspects nodes.
       * @param nodes The nodes, the last being the primary node.
       */
      void set_nodes(std::vector<NodeId> nodes);

      /**
       * Sets whether showing the changes made to the inspected nodes waits
       * until it is set false again, as it does during a gesture on the
       * canvas.
       * @param is_deferred <code>true</code> iff showing changes waits.
       */
      void set_refresh_deferred(bool is_deferred);

      /** Returns the properties of the inspected nodes. */
      const std::vector<PropertyDescriptor>& get_properties() const;

      /** Returns the paths of the sections shown, from top to bottom. */
      std::vector<std::string> get_sections() const;

      /**
       * Returns the widget showing a section.
       * @param path The section's path, such as transform.
       * @return The widget, or <code>nullptr</code> if the section is not
       *         shown.
       */
      QWidget* find_section(std::string_view path) const;

      /**
       * Returns the widget a property's value is entered in.
       * @param path The property's path.
       * @return The widget, or <code>nullptr</code> if the property is not
       *         shown as editable.
       */
      QWidget* find_field(std::string_view path) const;

      /**
       * Returns the widget showing a property's value, whether or not it is
       * editable.
       * @param path The property's path.
       * @return The widget, or <code>nullptr</code> if the property is not
       *         shown.
       */
      QWidget* find_display(std::string_view path) const;

      /** Returns the color picker the swatches open. */
      ColorPicker& get_color_picker();

      /**
       * Returns the conversion of the colors the swatches show to a
       * display's colors, or null.
       */
      const std::shared_ptr<const DisplayConversion>&
        get_display_conversion() const;

      /**
       * Sets the conversion of the colors the swatches and the color picker
       * show to a display's colors, leaving the values shown as they are.
       * @param conversion The conversion, or null to show colors as they
       *        are.
       */
      void set_display_conversion(
        std::shared_ptr<const DisplayConversion> conversion);

      /**
       * Returns the path of the property the color picker edits, or empty
       * if it is closed.
       */
      const std::string& get_picked_path() const;

      /**
       * Opens the color picker editing a property, as clicking its swatch
       * does.
       * @param path The property's path, such as fill.paint or stroke.color.
       * @return <code>true</code> iff the property is shown as editable.
       */
      bool open_color_picker(std::string_view path);

      /**
       * Starts picking a color from the screen as Adobe XD's I key does: for
       * the color picker while it is open, otherwise for the fill.
       * @return <code>true</code> iff picking started.
       */
      bool open_eyedropper();

      /**
       * Returns <code>true</code> iff the fields are disabled because an
       * inspected node is locked.
       */
      bool is_locked() const;

      /**
       * Sets the function called when a field gives up the keyboard focus
       * after Enter, Tab or Escape, or as the fields are rebuilt.
       * @param handler The function to call.
       */
      void set_release_handler(ReleaseHandler handler);

      /**
       * Sets the function ending the editing of text in place, called before
       * the text's frame changes from Auto Width, Auto Height or Fixed Size,
       * as Adobe XD ends it.
       * @param handler The function to call.
       */
      void set_edit_end_handler(EditEndHandler handler);

      /**
       * Sets the function called as the keyboard focus moves among the
       * fields.
       * @param handler The function to call.
       */
      void set_focus_handler(FocusHandler handler);

      /** Returns the path of the field focused, empty for none. */
      const std::string& get_focused_path() const;

    private:
      struct Field;
      struct Extraction {
        std::vector<NodeId> m_nodes;
        std::uint64_t m_version;
        std::vector<PropertyDescriptor> m_properties;
      };
      struct Content {
        QWidget* m_widget;
        QVBoxLayout* m_layout;
        std::vector<std::pair<std::string, QWidget*>> m_sections;
        std::vector<std::unique_ptr<Field>> m_fields;
        std::vector<PropertyDescriptor> m_properties;
        bool m_is_locked;
        int m_generation;
      };
      Document* m_document;
      Editor* m_editor;
      ActionRegistry* m_actions;
      GridActions* m_grid_actions;
      Workspace m_workspace;
      Subscription m_subscription;
      Subscription m_selection_subscription;
      Subscription m_text_selection_subscription;
      Subscription m_history_subscription;
      Subscription m_grid_subscription;
      PropertyEditors m_property_editors;
      TextMeasurer m_measurer;
      BoundsCache m_bounds_cache;
      std::function<QStringList ()> m_font_families;
      std::function<QStringList (const QString&)> m_font_styles;
      std::vector<NodeId> m_nodes;
      NodeId m_current;
      std::vector<NodeId> m_sources;
      std::vector<PropertyDescriptor> m_properties;
      std::vector<Extraction> m_extractions;
      GroupStyles m_group_styles;
      std::vector<std::pair<std::string, QWidget*>> m_sections;
      std::vector<std::unique_ptr<Field>> m_fields;
      std::vector<Content> m_contents;
      std::string m_edited_path;
      std::string m_preview_path;
      std::vector<Node> m_preview_nodes;
      ReleaseHandler m_release_handler;
      EditEndHandler m_edit_end_handler;
      FocusHandler m_focus_handler;
      std::string m_focused_path;
      std::string m_picked_path;
      int m_generation;
      int m_last_generation;
      bool m_is_committing;
      bool m_is_rebuild_pending;
      bool m_is_refresh_deferred;
      bool m_is_refresh_pending;
      bool m_is_locked;
      bool m_is_corner_split;
      bool m_is_padding_split;
      bool m_is_reusable;
      QScrollArea* m_scroll;
      QWidget* m_content;
      QVBoxLayout* m_layout;
      ColorPicker* m_picker;
      std::shared_ptr<const DisplayConversion> m_conversion;
      QWidget* m_footer;
      bool m_is_footer_exclusive;

      void attach(Document* document);
      void give_initial_grids();
      void show_grid_settings(
        std::vector<PropertyDescriptor>& properties) const;
      std::vector<PropertyDescriptor> extract();
      void refresh();
      void rebuild();
      void replace(
        std::vector<PropertyDescriptor> previous, bool was_locked);
      void build(int scroll);
      void forget_contents();
      void update_fields();
      void commit(
        int generation, const std::string& path, const PropertyValue& value);
      void finish(int generation, const std::string& path);
      void preview(
        int generation, const std::string& path, const PropertyValue& value);
      void cancel(int generation, const std::string& path);
      void discard_preview();
      void release();
      void apply(const std::string& path, const PropertyValue& value);
      void seal(const std::string& path);
      void open_picker(const QRect& anchor, const std::string& path);
      void add_swatch(const Color& color);
      bool find_lock() const;
      std::vector<NodeId> get_shown_nodes() const;
      bool is_affected(const ChangeSet& changes) const;
      void on_change(const ChangeSet& changes);
  };
}

#endif
