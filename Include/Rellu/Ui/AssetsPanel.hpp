#ifndef RELLU_UI_ASSETS_PANEL_HPP
#define RELLU_UI_ASSETS_PANEL_HPP
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include <QAction>
#include <QFontMetrics>
#include <QFrame>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QPixmap>
#include <QPointer>
#include <QResizeEvent>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>
#include "Rellu/Commands/Command.hpp"
#include "Rellu/Editor/Editor.hpp"
#include "Rellu/Model/Document.hpp"
#include "Rellu/Model/Resources.hpp"
#include "Rellu/Model/Subscription.hpp"
#include "Rellu/Ui/ActionRegistry.hpp"
#include "Rellu/Ui/ColorPicker.hpp"

namespace Rellu {

  /** Lists the sections of the Document Assets panel. */
  enum class AssetSection : unsigned char {

    /** The document's color swatches. */
    COLORS,

    /** The document's character styles. */
    CHARACTER_STYLES,

    /** The document's components. */
    COMPONENTS,

    /** The document's videos. */
    VIDEOS
  };

  /** The orders of the Document Assets panel's Sort menu. */
  enum class AssetSort : unsigned char {

    /** By name, assets before groups. */
    NAME,

    /** In the order the assets were arranged in. */
    CUSTOM,

    /** By date modified, which lists the assets as CUSTOM does. */
    MODIFIED
  };

  /** The filters of the Document Assets panel's Filter menu. */
  struct AssetFilter {

    /** The sections chosen, every section being listed when none is. */
    std::vector<AssetSection> m_sections;

    /** Whether the Local assets source is chosen. */
    bool m_is_local = false;

    /** Returns <code>true</code> iff a filter is chosen. */
    bool is_active() const;

    bool operator ==(const AssetFilter&) const = default;
  };

  /** A font the document's text uses that is not installed. */
  struct MissingFont {

    /** The font's family. */
    std::string m_family;

    /** The font's style. */
    std::string m_style;

    /** The number of text layers using the font. */
    int m_instances = 0;

    /**
     * The number of text layers using the font in text not linked to a
     * character style.
     */
    int m_unlinked_instances = 0;

    bool operator ==(const MissingFont&) const = default;
  };

  /**
   * Lists the installed styles of a font family.
   * @param family The family.
   * @return The styles, empty if the family is not installed.
   */
  using FontStyleLister = std::function<QStringList (const QString& family)>;

  /**
   * Returns the fonts a document's text uses that are not installed, in the
   * order Adobe XD lists them.
   * @param document The document.
   * @param styles Lists the installed styles of a font family.
   */
  std::vector<MissingFont> find_missing_fonts(
    const Document& document, const FontStyleLister& styles);

  /**
   * Returns the label Adobe XD lists a missing font under, such as
   * <code>Roboto Bold - 2 instances</code> with an em dash.
   * @param font The missing font.
   */
  QString get_missing_font_label(const MissingFont& font);

  /**
   * Renders a component's master into a square image.
   * @param document The document holding the component.
   * @param component The component.
   * @param size The width and height of the image in pixels.
   * @return The image, or a null image if nothing was rendered.
   */
  using ComponentThumbnailer = std::function<
    QImage (const Document& document, const ComponentId& component, int size)>;

  /** The answer to a confirmation the Document Assets panel asks for. */
  struct AssetConfirmation {

    /** Whether the action confirmed goes ahead. */
    bool m_is_accepted = false;

    /** Whether the confirmation is no longer to be asked for. */
    bool m_is_dismissed = false;
  };

  /**
   * Asks for a confirmation with Adobe XD's confirm dialog.
   * @param title The dialog's title.
   * @param message The message.
   * @param ok The text of the button going ahead.
   * @param cancel The text of the button cancelling.
   * @param dismissal The label of the check box no longer asking, or empty
   *        for none.
   */
  using AssetConfirmationHandler = std::function<AssetConfirmation (
    const QString& title, const QString& message, const QString& ok,
    const QString& cancel, const QString& dismissal)>;

  /** The MIME type of a component dragged out of the Document Assets panel. */
  inline const auto COMPONENT_MIME_TYPE =
    QString("application/x-rellu-component");

  /**
   * The MIME type of assets dragged within the Document Assets panel, the
   * ids of their color swatches, character styles or components' masters,
   * one per line.
   */
  inline const auto ASSETS_MIME_TYPE = QString("application/x-rellu-assets");

  /**
   * The Document Assets panel, listing a document's colors, character styles
   * and components, kept up to date as the document changes, each in their
   * groups in Adobe XD's order. With an editor,
   * colors and character styles are added from the selection, applied to it
   * by a click (a color to the border with Alt) unless Shift is held or the
   * asset was clicked less than half a second before, selected with Ctrl or
   * Shift, and with the keyboard as Adobe XD's panel does (arrows move the
   * selection, Shift extends it, Ctrl moves the focus that Space toggles,
   * Alt moves the selected assets, Enter applies, Ctrl+A selects all and
   * Escape deselects), dragged among the assets of their section, into and
   * out of its groups, a drop placing them where it falls with the Custom
   * order and at the end of the group otherwise, renamed by a
   * double-click, edited, grouped, highlighted on the canvas and deleted,
   * and components can be selected and dragged as they are, dragged onto
   * the canvas, renamed, also by a double-click, grouped, moved to groups,
   * deleted, swapped for the selected instances and their main components
   * edited. Its search field searches the assets as typed,
   * its clear button and Escape clearing the search.
   */
  class AssetsPanel : public QWidget {
    public:

      /**
       * Constructs an AssetsPanel without a document.
       * @param parent The parent widget.
       */
      explicit AssetsPanel(QWidget* parent = nullptr);

      /** Returns the document listed, or <code>nullptr</code> if none. */
      Document* get_document() const;

      /**
       * Lists a document's assets.
       * @param document The document, or <code>nullptr</code> for none. It
       *        must outlive this panel or be replaced first.
       */
      void set_document(Document* document);

      /** Returns the editor acting on the assets, or <code>nullptr</code>. */
      Editor* get_editor() const;

      /**
       * Lists the assets of an editor's document and acts on them through
       * the editor.
       * @param editor The editor, or <code>nullptr</code> for none. It must
       *        outlive this panel or be replaced first.
       */
      void set_editor(Editor* editor);

      /**
       * Sets the actions that the add buttons of the Colors, Character
       * Styles and Components sections trigger and take their state from.
       * @param actions The actions, or <code>nullptr</code> for none.
       */
      void set_actions(ActionRegistry* actions);

      /**
       * Sets the function rendering the thumbnails of components.
       * @param thumbnailer The function, or empty for placeholders.
       */
      void set_thumbnailer(ComponentThumbnailer thumbnailer);

      /**
       * Sets the function editing a component's main component.
       * @param handler The function.
       */
      void set_main_component_handler(
        std::function<void (const ComponentId& component)> handler);

      /**
       * Returns the labels of the entries listed in a section.
       * @param section The section.
       */
      std::vector<QString> get_entries(AssetSection section) const;

      /** Returns the components listed, in order. */
      std::vector<ComponentId> get_components() const;

      /**
       * Returns the thumbnail shown for a component.
       * @param component The component.
       * @return The thumbnail, a null pixmap until it is rendered.
       */
      QPixmap get_thumbnail(const ComponentId& component) const;

      /** Renders the thumbnails waiting to be rendered. */
      void render_thumbnails();

      /**
       * Returns the image dragged with a component: its row, thumbnail and
       * name, on the background of a selected row.
       * @param component The component.
       * @return The image, its thumbnail if it has no row.
       */
      QPixmap make_drag_pixmap(const ComponentId& component);

      /**
       * Sets the function asking for confirmations, without which the
       * actions go ahead unasked.
       * @param handler The function.
       */
      void set_confirmation_handler(AssetConfirmationHandler handler);

      /**
       * Returns whether deleting a group with its contents asks for a
       * confirmation first, as it does until the confirmation is dismissed.
       */
      bool is_group_deletion_confirmed() const;

      /**
       * Sets whether deleting a group with its contents asks for a
       * confirmation first.
       * @param is_confirmed Whether the confirmation is asked for.
       */
      void set_group_deletion_confirmed(bool is_confirmed);

      /**
       * Sets the number of assets above which deleting them at once asks
       * for Adobe XD's Permanently delete confirmation, 2000 by default.
       * @param limit The number of assets.
       */
      void set_removal_limit(std::size_t limit);

      /**
       * Deletes a group of assets with its contents, as the group's Delete
       * does: Adobe XD's Permanently delete confirmation is asked for first
       * when the group holds more assets than the removal limit, and
       * otherwise its Delete group and contents confirmation unless
       * dismissed.
       * @param group The group's id.
       * @return <code>true</code> iff the group was deleted.
       */
      bool delete_group(const std::string& group);

      /**
       * Deletes components, as their Delete does, their instances becoming
       * groups, the selection following them, after Adobe XD's Permanently
       * delete confirmation when they are more than the removal limit.
       * @param components The components.
       * @return <code>true</code> iff a component was deleted.
       */
      bool delete_components(const std::vector<ComponentId>& components);

      /**
       * Makes the menu of a component: Edit Main Component | New group from
       * element | Move to... | Rename, Delete.
       * @param component The component.
       * @param parent The menu's parent.
       * @return The menu.
       */
      QMenu* make_component_menu(const ComponentId& component, QWidget* parent);

      /**
       * Renames a component.
       * @param component The component.
       * @param name The new name.
       * @return <code>true</code> iff the component was renamed.
       */
      bool rename_component(const ComponentId& component, const QString& name);

      /**
       * Scrolls a component into view and highlights it.
       * @param component The component.
       */
      void reveal(const ComponentId& component);

      /**
       * Highlights components, scrolling the first into view.
       * @param components The components.
       */
      void reveal(const std::vector<ComponentId>& components);

      /**
       * Returns <code>true</code> iff the panel shows the invitation to add
       * assets that an empty document shows.
       */
      bool is_empty_shown() const;

      /** Returns the text the assets are searched for, empty if none. */
      const QString& get_search_text() const;

      /**
       * Searches the assets as Adobe XD's Search document assets field does,
       * clearing the assets selected. An asset is found when each word of
       * the text, the words separated by spaces and slashes, or the whole
       * text within double quotes, is part of its name, of the name of a
       * group holding it or of its section, or for a color of the hex code
       * of a color of it, ignoring case. The assets found are listed under
       * their sections outside of their groups, after their number, and
       * stay listed as the document changes until the text changes, unless
       * none was found.
       * @param text The text, leading spaces ignored, or empty to list every
       *        asset.
       */
      void set_search_text(const QString& text);

      /**
       * Returns <code>true</code> iff the panel shows that a search found no
       * asset.
       */
      bool is_no_result_shown() const;

      /** Returns the filters chosen in the Filter menu. */
      const AssetFilter& get_filter() const;

      /**
       * Chooses the filters of the Filter menu, which narrow the assets
       * listed, searching or not, to the sections chosen.
       * @param filter The filters.
       */
      void set_filter(AssetFilter filter);

      /** Returns the Filter button. */
      QToolButton& get_filter_button();

      /** Returns the order chosen in the Sort menu. */
      AssetSort get_sort() const;

      /**
       * Chooses the order of the Sort menu, listing the assets and groups
       * of each group by name or in their arranged order.
       * @param sort The order.
       */
      void set_sort(AssetSort sort);

      /** Returns whether the Sort menu's Reverse order is chosen. */
      bool is_sort_reversed() const;

      /**
       * Sets the Sort menu's Reverse order, which, as in Adobe XD, leaves
       * the assets listed by group unchanged.
       * @param is_reversed Whether the order is reversed.
       */
      void set_sort_reversed(bool is_reversed);

      /**
       * Sets the function called when the Sort menu's choices change.
       * @param handler The function, given the order and whether it is
       *        reversed.
       */
      void set_sort_handler(
        std::function<void (AssetSort sort, bool is_reversed)> handler);

      /** Returns the Sort button. */
      QToolButton& get_sort_button();

      /** Returns whether the assets are shown in a grid rather than a list. */
      bool is_grid_view() const;

      /**
       * Shows the assets in a grid of tiles, as Adobe XD's grid view does,
       * or in a list.
       * @param is_grid Whether the assets are shown in a grid.
       */
      void set_grid_view(bool is_grid);

      /**
       * Sets the function called when the view changes between the list and
       * the grid.
       * @param handler The function, given whether the grid is shown.
       */
      void set_view_handler(std::function<void (bool is_grid)> handler);

      /** Returns the button switching between the list and the grid. */
      QToolButton& get_view_button();

      /**
       * Returns the lines of the tooltip Adobe XD shows over an asset: a
       * color's name unless it is its hex value, its hex value, groups, RGB
       * values and opacity; a gradient's name, groups and Linear or Radial;
       * a character style's name, groups, properties and whether its font is
       * missing; and a component's name, groups and number of instances on
       * the canvas.
       * @param asset The id of a color swatch, a character style or a
       *        component's main component.
       */
      QStringList get_tooltip(const NodeId& asset) const;

      /** Returns the recent searches, the most recent first. */
      const QStringList& get_recent_searches() const;

      /**
       * Sets the recent searches offered by the search field.
       * @param searches The searches, the most recent first.
       */
      void set_recent_searches(QStringList searches);

      /**
       * Sets the function called when the recent searches change.
       * @param handler The function.
       */
      void set_recent_search_handler(
        std::function<void (const QStringList& searches)> handler);

      /**
       * Sets how long a search text stays unchanged before becoming a recent
       * search, 3 seconds by default.
       * @param delay The time.
       */
      void set_recent_search_delay(std::chrono::milliseconds delay);

      /** Returns <code>true</code> iff the recent searches are shown. */
      bool is_recent_searches_shown() const;

      /**
       * Returns the fonts listed in the Missing Fonts section, which is
       * shown above the other sections unless searching.
       */
      const std::vector<MissingFont>& get_missing_fonts() const;

      /** Returns <code>true</code> iff the Missing Fonts section is closed. */
      bool is_missing_fonts_collapsed() const;

      /**
       * Opens or closes the Missing Fonts section, closed by default.
       * @param is_collapsed Whether the section is closed.
       */
      void set_missing_fonts_collapsed(bool is_collapsed);

      /**
       * Sets how long after the document's text changes the missing fonts
       * are listed again, 2 seconds by default.
       * @param delay The time.
       */
      void set_missing_font_delay(std::chrono::milliseconds delay);

      /**
       * Makes the menu of a missing font: Replace font, Highlight on canvas.
       * @param font The missing font.
       * @param parent The menu's parent.
       * @return The menu.
       */
      QMenu* make_missing_font_menu(const MissingFont& font, QWidget* parent);

      /**
       * Outlines the visible text layers using a missing font on the canvas,
       * clearing the selection, as its Highlight on canvas does.
       * @param font The missing font.
       * @return <code>true</code> iff a layer was found.
       */
      bool highlight_missing_font(const MissingFont& font);

      /**
       * Replaces a missing font in the document's text and character
       * styles, as one step labelled Replace Font.
       * @param font The missing font.
       * @param family The family replacing it.
       * @param style The style replacing it.
       * @return <code>true</code> iff the document changed.
       */
      bool replace_missing_font(const MissingFont& font,
        const std::string& family, const std::string& style);

      /**
       * Opens Adobe XD's Replace Missing Font popover for a missing font.
       * @param font The missing font.
       */
      void edit_missing_font(const MissingFont& font);

      /** Returns the color swatches listed, in order. */
      std::vector<SwatchId> get_swatches() const;

      /** Returns the character styles listed, in order. */
      std::vector<CharacterStyleId> get_character_styles() const;

      /**
       * Sets the function listing the font families offered when editing a
       * character style.
       * @param families The function returning the family names.
       */
      void set_font_families(std::function<QStringList ()> families);

      /**
       * Returns the color picker editing color swatches, whose color model
       * the picker of a character style shares.
       */
      ColorPicker& get_color_picker();

      /**
       * Returns the conversion of the colors the color swatches show to a
       * display's colors, or null.
       */
      const std::shared_ptr<const DisplayConversion>&
        get_display_conversion() const;

      /**
       * Sets the conversion of the colors the color swatches and the color
       * pickers show to a display's colors, leaving character styles' colors
       * as they are, as Adobe XD's Assets panel converts only colors and
       * gradients.
       * @param conversion The conversion, or null to show colors as they
       *        are.
       */
      void set_display_conversion(
        std::shared_ptr<const DisplayConversion> conversion);

      /**
       * Sets the function listing the font styles of a family offered when
       * editing a character style.
       * @param styles The function returning the style names of a family.
       */
      void set_font_styles(
        std::function<QStringList (const QString& family)> styles);

      /**
       * Sets the function outlining nodes on the canvas, called with the
       * instances of an asset highlighted, or with none to stop.
       * @param handler The function.
       */
      void set_highlight_handler(
        std::function<void (const std::vector<NodeId>& nodes)> handler);

      /**
       * Sets the function showing a brief message, such as when an asset
       * highlighted has no instance.
       * @param handler The function.
       */
      void set_message_handler(
        std::function<void (const QString& message)> handler);

      /** Returns the colors and character styles selected, in order. */
      const std::vector<NodeId>& get_selected_assets() const;

      /**
       * Selects colors and character styles.
       * @param assets The ids of the assets.
       */
      void set_selected_assets(std::vector<NodeId> assets);

      /**
       * Outlines the visible nodes on the canvas using a color or character
       * style, clearing the selection, as Highlight on canvas does.
       * @param asset The id of the swatch or style.
       * @return <code>true</code> iff an instance was found.
       */
      bool highlight_instances(const NodeId& asset);

      /**
       * Places colors, character styles or components in a new group named
       * New group, as New group from element and New group from selection
       * do.
       * @param assets The ids of the assets, a component's being its
       *        master's, all of one section.
       * @return The id of the group made, or empty if none was.
       */
      std::string group_assets(const std::vector<NodeId>& assets);

      /**
       * Moves colors, character styles or components to a group of their
       * section.
       * @param assets The ids of the assets, a component's being its
       *        master's, all of one section.
       * @param group The id of the group, or of the section.
       * @return <code>true</code> iff an asset moved.
       */
      bool move_assets(
        const std::vector<NodeId>& assets, const std::string& group);

      /**
       * Renames a group of assets.
       * @param group The group's id.
       * @param name The new name.
       * @return <code>true</code> iff the group was renamed.
       */
      bool rename_group(const std::string& group, const QString& name);

      /**
       * Deletes colors and character styles, after Adobe XD's Permanently
       * delete confirmation when they are more than the removal limit.
       * @param assets The ids of the assets.
       * @return <code>true</code> iff an asset was deleted.
       */
      bool delete_assets(const std::vector<NodeId>& assets);

      /**
       * Returns the names of the groups of a section in the order listed.
       * @param section The section.
       */
      std::vector<QString> get_group_names(AssetSection section) const;

      /**
       * Adds the distinct fill and border colors of the selection to the
       * assets, as Object &gt; Add Color to Assets does.
       * @return <code>true</code> iff a color was added.
       */
      bool add_colors();

      /**
       * Adds the distinct character styles of the selected text to the
       * assets, as Object &gt; Add Character Style to Assets does.
       * @return <code>true</code> iff a style was added.
       */
      bool add_character_styles();

      /**
       * Applies a color swatch to the selection, as clicking it does,
       * through an ApplySwatchCommand: as a fill unless the first node
       * selected is a line, a gradient only while a node selected is
       * neither a line nor text, and as a border unless the first node
       * selected is an artboard, a gradient always applying as a fill.
       * While text is edited in place, only a plain color applies, as a
       * fill of the range selected or of the text typed at the caret.
       * @param swatch The swatch's id.
       * @param is_border Whether the color is applied to the border rather
       *        than the fill.
       * @return <code>true</code> iff the selection changed.
       */
      bool apply_swatch(const SwatchId& swatch, bool is_border);

      /**
       * Applies a character style to the selected text, as clicking it does:
       * while text is edited in place, to the range selected, or to the text
       * typed at the caret.
       * @param style The style's id.
       * @return <code>true</code> iff the selection changed.
       */
      bool apply_character_style(const CharacterStyleId& style);

      /**
       * Replaces a color swatch, recoloring the fills linked to it, the
       * replacements made while its picker is open making one step.
       * @param swatch The new swatch.
       * @return <code>true</code> iff the swatch changed.
       */
      bool replace_swatch(const ColorSwatch& swatch);

      /**
       * Replaces a character style, restyling the text linked to it, the
       * replacements made while its editor is open merging into one step.
       * @param style The new style.
       * @return <code>true</code> iff the style changed.
       */
      bool replace_character_style(const CharacterStyle& style);

      /**
       * Renames a color swatch.
       * @param swatch The swatch's id.
       * @param name The new name.
       * @return <code>true</code> iff the swatch was renamed.
       */
      bool rename_swatch(const SwatchId& swatch, const QString& name);

      /**
       * Renames a character style.
       * @param style The style's id.
       * @param name The new name.
       * @return <code>true</code> iff the style was renamed.
       */
      bool rename_character_style(
        const CharacterStyleId& style, const QString& name);

      /**
       * Deletes a color swatch, the fills linked to it keeping their color.
       * @param swatch The swatch's id.
       * @return <code>true</code> iff the swatch was deleted.
       */
      bool delete_swatch(const SwatchId& swatch);

      /**
       * Deletes a character style, the text linked to it keeping its style.
       * @param style The style's id.
       * @return <code>true</code> iff the style was deleted.
       */
      bool delete_character_style(const CharacterStyleId& style);

      /**
       * Opens the color picker editing a color swatch.
       * @param swatch The swatch's id.
       */
      void edit_swatch(const SwatchId& swatch);

      /**
       * Opens the editor of a character style.
       * @param style The style's id.
       */
      void edit_character_style(const CharacterStyleId& style);

      /**
       * Makes the menu of a color swatch: Apply fill color and Apply border
       * color while the selection takes them, Copy with its hex value, Edit
       * | Highlight on canvas | New group from element | Move to... |
       * Rename, Delete, a gradient offering Apply gradient instead of the
       * apply and copy items.
       * @param swatch The swatch's id.
       * @param parent The menu's parent.
       * @return The menu.
       */
      QMenu* make_swatch_menu(const SwatchId& swatch, QWidget* parent);

      /**
       * Makes the menu of a character style: Remove font | Edit | Highlight
       * on canvas | New group from element | Move to... | Rename, Delete.
       * @param style The style's id.
       * @param parent The menu's parent.
       * @return The menu.
       */
      QMenu* make_character_style_menu(
        const CharacterStyleId& style, QWidget* parent);

      /**
       * Makes the menu of several colors and character styles selected: New
       * group from selection | Move selected items to | Delete.
       * @param parent The menu's parent.
       * @return The menu.
       */
      QMenu* make_selection_menu(QWidget* parent);

      /**
       * Makes the menu of a group of assets: Create subgroup | Rename group,
       * Ungroup, Delete.
       * @param group The group's id.
       * @param parent The menu's parent.
       * @return The menu.
       */
      QMenu* make_group_menu(const std::string& group, QWidget* parent);

      /**
       * Scrolls a color swatch into view and highlights it.
       * @param swatch The swatch's id.
       */
      void reveal_swatch(const SwatchId& swatch);

      /**
       * Scrolls a character style into view and highlights it.
       * @param style The style's id.
       */
      void reveal_character_style(const CharacterStyleId& style);

      /**
       * Highlights color swatches or character styles, scrolling the first
       * into view.
       * @param assets The ids of the swatches or styles.
       */
      void reveal_assets(const std::vector<NodeId>& assets);

    protected:
      void resizeEvent(QResizeEvent* event) override;
      bool event(QEvent* event) override;
      void keyPressEvent(QKeyEvent* event) override;
      bool eventFilter(QObject* watched, QEvent* event) override;

    private:
      class StyleEditor;
      Document* m_document;
      Editor* m_editor;
      ActionRegistry* m_actions;
      Subscription m_subscription;
      Subscription m_selection_subscription;
      QTimer m_action_timer;
      std::vector<std::vector<QString>> m_entries;
      std::vector<SwatchId> m_swatches;
      std::vector<CharacterStyleId> m_character_styles;
      std::unordered_map<NodeId, QPointer<QWidget>> m_asset_rows;
      std::unordered_map<NodeId, std::chrono::steady_clock::time_point>
        m_click_times;
      NodeId m_focused;
      NodeId m_range_end;
      QFrame* m_drop_indicator;
      std::unordered_map<std::string, QPointer<QWidget>> m_group_rows;
      std::vector<std::vector<QString>> m_group_names;
      std::vector<NodeId> m_selected;
      std::function<QStringList ()> m_font_families;
      std::function<QStringList (const QString&)> m_font_styles;
      std::function<void (const std::vector<NodeId>&)> m_highlight_handler;
      std::function<void (const QString&)> m_message_handler;
      AssetConfirmationHandler m_confirmation_handler;
      bool m_is_group_deletion_confirmed;
      std::size_t m_removal_limit;
      ColorPicker* m_picker;
      std::shared_ptr<const DisplayConversion> m_conversion;
      SwatchId m_edited_swatch;
      std::optional<std::uint64_t> m_edit_version;
      QPointer<StyleEditor> m_style_editor;
      std::vector<ComponentId> m_components;
      QWidget* m_content;
      QVBoxLayout* m_content_layout;
      QVBoxLayout* m_missing_layout;
      bool m_is_empty_shown;
      ComponentThumbnailer m_thumbnailer;
      std::function<void (const ComponentId&)> m_main_component_handler;
      std::unordered_map<ComponentId, QPixmap> m_thumbnails;
      std::unordered_map<ComponentId, QPointer<QLabel>> m_thumbnail_labels;
      std::unordered_map<ComponentId, QPointer<QWidget>> m_component_rows;
      std::unordered_set<ComponentId> m_pending;
      QTimer m_thumbnail_timer;
      QLabel* m_title;
      QToolButton* m_back;
      QToolButton* m_share;
      QToolButton* m_sort;
      QLineEdit* m_search;
      QAction* m_clear;
      QString m_search_text;
      std::optional<std::unordered_set<NodeId>> m_found;
      bool m_is_no_result_shown;
      QToolButton* m_filter_button;
      QFrame* m_filter_popup;
      QFrame* m_sort_popup;
      bool m_is_grid;
      std::function<void (bool)> m_view_handler;
      QToolButton* m_view_button;
      std::unordered_map<ComponentId, QPixmap> m_tiles;
      AssetSort m_sort_order;
      bool m_is_sort_reversed;
      std::function<void (AssetSort, bool)> m_sort_handler;
      AssetFilter m_filter;
      QStringList m_recent_searches;
      std::function<void (const QStringList&)> m_recent_search_handler;
      QTimer m_recent_timer;
      QString m_pending_search;
      QWidget* m_recent;
      std::vector<MissingFont> m_missing_fonts;
      bool m_is_missing_fonts_collapsed;
      QTimer m_missing_font_timer;
      QPointer<QWidget> m_font_editor;

      void attach(Document* document);
      void rebuild();
      void update_actions();
      void add_section(AssetSection section, const QString& title);
      void add_missing_fonts();
      void update_missing_fonts();
      void find_assets();
      void add_search_result_header(int count);
      void add_no_result();
      void update_search_controls();
      void update_view_button();
      void make_grid_cell(QWidget& row, AssetSection section,
        const NodeId& asset);
      QPixmap get_tile(const ComponentId& component, QSize size);
      void show_sort_popup();
      void fill_sort_popup();
      bool is_listed(AssetSection section) const;
      bool has_assets(AssetSection section) const;
      void update_filter_button();
      void show_filter_popup();
      void fill_filter_popup();
      void toggle_section_filter(AssetSection section);
      void record_search();
      void remove_recent_search(const QString& search);
      void show_recent_searches();
      void hide_recent_searches();
      std::pair<QString, QStringList> get_detail(const NodeId& asset) const;
      QWidget* make_component_row(const Component& component);
      QWidget* make_swatch_row(const ColorSwatch& swatch);
      QWidget* make_character_style_row(const CharacterStyle& style);
      void add_entries(AssetSection section, const std::string& group,
        QVBoxLayout& layout, int depth);
      QWidget* make_group_row(const AssetGroup& group, QWidget& members,
        int depth);
      void click_asset(const NodeId& id, Qt::KeyboardModifiers modifiers);
      std::vector<NodeId> get_view_order() const;
      struct AssetDrop;
      QByteArray get_drag_data(const NodeId& id);
      void start_asset_drag(const NodeId& id, QWidget& row);
      std::optional<AssetDrop> find_drop(
        QPoint position, const std::vector<NodeId>& assets) const;
      bool navigate(int key, Qt::KeyboardModifiers modifiers);
      std::ptrdiff_t find_next(const std::vector<NodeId>& order,
        std::ptrdiff_t pivot, int key) const;
      void reorder_selection(int key);
      QMenu* make_asset_menu(const NodeId& id, QWidget* parent);
      void add_move_menu(QMenu& menu, const QString& title,
        const std::vector<NodeId>& assets);
      void start_rename(const NodeId& id, std::function<void (QString)> done);
      void start_group_rename(const std::string& group);
      void start_component_rename(const ComponentId& component);
      void update_selection();
      void highlight(const std::vector<NodeId>& ids);
      bool run(std::unique_ptr<Command> command, bool is_merged = false);
      bool confirm_removal(std::size_t count);
      void invalidate_thumbnails(const ChangeSet& changes);
  };

  /**
   * Makes the data of a component dragged out of the Document Assets panel.
   * @param component The component.
   */
  QMimeData* make_component_mime_data(const ComponentId& component);

  /**
   * Reads the component dragged out of the Document Assets panel.
   * @param data The data dragged.
   * @return The component, or <code>std::nullopt</code> if the data holds
   *         none.
   */
  std::optional<ComponentId> read_component_mime_data(const QMimeData& data);

  /**
   * The drop action of a component dragged out of the Document Assets panel
   * over an instance it replaces, shown with the swap pointer.
   */
  inline constexpr auto SWAP_DROP_ACTION = Qt::LinkAction;

  /**
   * Returns the pointer Adobe XD shows while a component dragged out of the
   * Document Assets panel is over an instance it replaces: an arrow with
   * two arrows turning about each other, its tip at the top left corner.
   */
  QPixmap make_swap_cursor();

  /**
   * Returns the standard arrow pointer Adobe XD shows while a component
   * dragged out of the Document Assets panel is over anything but an
   * instance it replaces, its tip at the top left corner.
   */
  QPixmap make_arrow_cursor();

  /**
   * Returns the pointer shown while a component dragged out of the Document
   * Assets panel is dropped with an action: the swap pointer for
   * SWAP_DROP_ACTION, otherwise the arrow.
   * @param action The drop action.
   */
  QPixmap make_drag_cursor(Qt::DropAction action);

  /**
   * Returns the drop action of a component dragged out of the Document
   * Assets panel.
   * @param target The instance the component replaces where it is, or nil.
   * @return SWAP_DROP_ACTION over an instance replaced, otherwise
   *         Qt::CopyAction.
   */
  Qt::DropAction get_component_drop_action(const NodeId& target);

  /**
   * Returns the label XD lists a color swatch under: its name, or the hex
   * value of its color when it has none.
   * @param swatch The swatch.
   */
  QString get_swatch_label(const ColorSwatch& swatch);

  /**
   * Returns the label XD lists a character style under, its font and size
   * such as <code>Roboto - 12pt</code> with an em dash.
   * @param style The character style.
   */
  QString get_character_style_label(const CharacterStyle& style);

  /**
   * Returns the path of groups XD shows under a search result within a
   * width, shortened to <code>A / ... / D</code>, then to
   * <code>... / D</code>, when it does not fit.
   * @param groups The names of the groups, the outermost first.
   * @param metrics The metrics of the font the path is shown in.
   * @param width The width available in pixels.
   */
  QString shorten_group_path(
    const QStringList& groups, const QFontMetrics& metrics, int width);
}

#endif
