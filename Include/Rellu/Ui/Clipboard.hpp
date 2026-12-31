#ifndef RELLU_UI_CLIPBOARD_HPP
#define RELLU_UI_CLIPBOARD_HPP
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <QImage>
#include <QMimeData>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/Command.hpp"
#include "Rellu/Geometry/Rect.hpp"
#include "Rellu/Io/XdClipboard.hpp"
#include "Rellu/Io/XdGenerator.hpp"
#include "Rellu/Model/Document.hpp"
#include "Rellu/Model/NodeId.hpp"

namespace Rellu {

  /** Lists the reasons Adobe XD gives for failing to import a file. */
  enum class ImportError : unsigned char {

    /** The file holds invalid SVG markup. */
    INVALID_SVG,

    /** The file's SVG markup could not be converted. */
    SVG_CONVERSION,

    /** The file could not be read as an image. */
    IMAGE
  };

  /** A file that failed to import. */
  struct ImportFailure {

    /** The file's path. */
    std::filesystem::path m_path;

    /** The reason. */
    ImportError m_error;

    bool operator ==(const ImportFailure&) const = default;
  };

  /** Where a paste places what a Clipboard holds. */
  struct PasteTarget {

    /** The selected nodes. */
    std::vector<NodeId> m_selection;

    /** The artboard most recently worked in, or nil. */
    NodeId m_focus;

    /** The container entered for editing, or nil at the top level. */
    NodeId m_container;

    /**
     * The region of the document in view, or none to treat the whole
     * document as in view and keep content where it was copied.
     */
    std::optional<Rect> m_view;

    /**
     * Whether the prototype workspace is shown, where pasting copies every
     * interaction rather than only those within component instances and
     * leaves artboards lacking a grid without one.
     */
    bool m_is_prototyping = false;

    /**
     * The id of the document pasted into, or empty if unknown. Components
     * copied from another document are pasted as new local components.
     */
    std::string m_document;

    /**
     * The point in document space files are dropped at, where the first
     * item imported has its top left and each other follows to the right
     * of the one before, or none to place them in view.
     */
    std::optional<Point> m_drop_point;
  };

  /**
   * Holds copies of node subtrees, with the component instances' state
   * trees, the interactions, images and components they use, to paste into
   * any document, and exchanges them with the system clipboard in Adobe
   * XD's clipboard format.
   */
  class Clipboard {
    public:

      /**
       * The type of function rendering the image Adobe XD puts on the
       * system clipboard for copied nodes.
       * @param document The document holding the nodes.
       * @param nodes The nodes copied, in z order.
       * @param bounds The region rendered, in document coordinates.
       * @return The image at one pixel per document unit, or a null image.
       */
      using BitmapRenderer = std::function<QImage (const Document& document,
        const std::vector<NodeId>& nodes, const Rect& bounds)>;

      /**
       * Constructs an empty Clipboard keeping the files of copied images in
       * get_default_image_directory.
       */
      Clipboard();

      /**
       * Constructs an empty Clipboard.
       * @param directory The folder keeping the files of copied images, which
       *        other applications read, or empty to keep none.
       */
      explicit Clipboard(std::filesystem::path directory);

      ~Clipboard();

      /**
       * Returns the folder in the temporary directory keeping the files of
       * copied images.
       */
      static std::filesystem::path get_default_image_directory();

      /**
       * Deletes the files of copied images from a folder, except those of
       * what system clipboard data holds and of later copies.
       * @param directory The folder keeping the files of copied images.
       * @param data The system clipboard data, or <code>nullptr</code> if
       *        there is none.
       */
      static void remove_stale_images(
        const std::filesystem::path& directory, const QMimeData* data);

      /**
       * Empties the system clipboard if it holds copied nodes this
       * application placed there, as Adobe XD leaves nothing to paste once
       * it quits.
       */
      static void release_system_data();

      /** Returns <code>true</code> iff nothing is held. */
      bool is_empty() const;

      /**
       * Tests whether copying nodes would copy anything: those on the canvas
       * or in a container that are not references.
       * @param document The document holding the nodes.
       * @param nodes The nodes.
       */
      static bool is_copyable(
        const Document& document, const std::vector<NodeId>& nodes);

      /**
       * Replaces what is held with copies of nodes, keeping the clipboard
       * unchanged if none of them can be copied, and deletes the files of
       * the images this application copied before.
       * @param document The document holding the nodes.
       * @param nodes The nodes to copy.
       * @param measurer The function measuring text.
       * @param layout The function providing the stored layout of text.
       * @param source The document the nodes are copied from.
       * @return <code>true</code> iff anything was copied.
       */
      bool copy(const Document& document, const std::vector<NodeId>& nodes,
        const TextMeasurer& measurer = estimate_text_bounds,
        const XdTextLayout& layout = {},
        const XdClipboardSource& source = {});

      /**
       * Returns the nodes a copy copies: the copyable ones among nodes,
       * artboards ordered by their top and then their left, other nodes in
       * z order.
       * @param document The document holding the nodes.
       * @param nodes The nodes.
       * @param measurer The function measuring text.
       */
      static std::vector<NodeId> get_copied_nodes(const Document& document,
        const std::vector<NodeId>& nodes,
        const TextMeasurer& measurer = estimate_text_bounds);

      /**
       * Makes the SVG markup Adobe XD puts on the clipboard for nodes, the
       * copyable ones among them ordered as a copy orders them.
       * @param document The document holding the nodes.
       * @param nodes The nodes.
       * @param measurer The function measuring text.
       * @param layout The function laying out text without a stored layout.
       * @return The UTF-8 markup, empty if no node is copyable.
       */
      static std::string make_svg_code(const Document& document,
        const std::vector<NodeId>& nodes,
        const TextMeasurer& measurer = estimate_text_bounds,
        const XdTextLayout& layout = {});

      /**
       * Makes the data Adobe XD's Copy SVG Code puts on the system clipboard:
       * its preferred drop effect and the markup as Scalable Vector Graphics
       * and as text.
       * @param svg The UTF-8 markup.
       * @return The data.
       */
      static std::unique_ptr<QMimeData> make_svg_mime_data(
        const std::string& svg);

      /**
       * Makes the device-independent bitmap Adobe XD puts on the system
       * clipboard for an image: a bottom-up 32-bit bitfields bitmap of
       * premultiplied pixels.
       * @param image The image.
       * @return The bytes of the bitmap's header, masks and pixels.
       */
      static QByteArray make_bitmap(const QImage& image);

      /**
       * Returns the bounds in document coordinates of the image Adobe XD
       * puts on the clipboard for nodes, the union of their drawn bounds.
       * @param document The document holding the nodes.
       * @param nodes The nodes copied.
       * @param measurer The function measuring text.
       */
      static std::optional<Rect> get_bitmap_bounds(const Document& document,
        const std::vector<NodeId>& nodes,
        const TextMeasurer& measurer = estimate_text_bounds);

      /** Discards what is held. */
      void clear();

      /**
       * Makes the data offered to other applications and windows for what is
       * held, as Adobe XD offers it: its preferred drop effect, its clipboard
       * format, and the SVG markup and image, which are made from what is
       * held only once requested.
       * @param renderer The function rendering the image, or none to offer
       *        no image.
       * @return The data, or <code>nullptr</code> if nothing is held.
       */
      std::unique_ptr<QMimeData> make_mime_data(
        const BitmapRenderer& renderer = {}) const;

      /**
       * Tests whether system clipboard data holds content that load accepts.
       * @param data The clipboard data.
       */
      static bool is_loadable(const QMimeData& data);

      /**
       * Tests whether system clipboard data holds content whose appearance
       * Adobe XD's Paste Appearance applies: copied nodes or an image.
       * @param data The clipboard data.
       */
      static bool is_appearance_loadable(const QMimeData& data);

      /**
       * Replaces what is held with the content of system clipboard data,
       * unless the data offers what is held: Adobe XD's clipboard format, SVG
       * markup as shapes, an image as an image filled rectangle, or text as
       * a text object, as Adobe XD pastes them.
       * @param data The clipboard data.
       * @param measurer The function measuring text.
       * @return <code>true</code> iff something is held afterwards.
       */
      bool load(const QMimeData& data,
        const TextMeasurer& measurer = estimate_text_bounds);

      /**
       * Makes a command labelled Paste inserting what is held with fresh ids,
       * every id referring within the copied set replaced by its copy's,
       * along with the images and components the document lacks, placed and
       * named as Adobe XD pastes. Copies of a main component become
       * instances, and copies of artboards lacking a grid get the grid of
       * make_initial_grid for the document's grid defaults.
       * @param target Where to paste.
       * @return The command, or <code>nullptr</code> if nothing is held.
       */
      std::unique_ptr<Command> make_paste_command(
        const PasteTarget& target = {}) const;

      /**
       * Replaces what is held with the content of files as Adobe XD's Import
       * reads them: SVG files as shapes, other files as image filled
       * rectangles the size of their images, each named after its file and
       * placed in sequence.
       * @param paths The files, in order.
       * @param measurer The function measuring text.
       * @return The files that failed to import, in order.
       */
      std::vector<ImportFailure> load_files(
        const std::vector<std::filesystem::path>& paths,
        const TextMeasurer& measurer = estimate_text_bounds);

      /**
       * Makes a command labelled Import inserting what is held as
       * make_paste_command does, into only the first artboard it would
       * paste into, as Adobe XD's Import places what load_files reads.
       * @param target Where to import.
       * @return The command, or <code>nullptr</code> if nothing is held.
       */
      std::unique_ptr<Command> make_import_command(
        const PasteTarget& target = {}) const;

      /**
       * Tests whether a dropped file is read as lines of text, as Adobe XD
       * reads text files dropped on the canvas.
       * @param path The file's path.
       */
      static bool is_text_file(const std::filesystem::path& path);

      /**
       * Makes the command Adobe XD runs when files are dropped on the
       * canvas, labelled Import. When the first file is a text file, its
       * lines fill the text dropped on as TextSeriesCommand does, or it
       * becomes a text area. Otherwise the images dropped on a shape fill
       * it as ImageSeriesCommand does. Anything else is imported as
       * load_files reads it, placed in sequence from where the files are
       * dropped, into the artboard dropped on.
       * @param document The document dropped on.
       * @param paths The files dropped, in order.
       * @param target The text or shape dropped on, or nil.
       * @param position Where the files are dropped, in document space.
       * @param artboard The artboard dropped on, or nil.
       * @param measurer The function measuring text.
       * @param failures The files that failed to import, appended to.
       * @return The command, or <code>nullptr</code> if nothing is dropped.
       */
      static std::unique_ptr<Command> make_drop_command(
        const Document& document,
        const std::vector<std::filesystem::path>& paths, const NodeId& target,
        Point position, const NodeId& artboard, const TextMeasurer& measurer,
        std::vector<ImportFailure>& failures);

      /**
       * Returns the documents the components held are linked to that a
       * paste into another document leaves unlinked, as Adobe XD warns of
       * them after pasting: the document each was copied from, or the one
       * it is linked to, but not a library or the document pasted into.
       * @param target The document pasted into.
       * @return The references to the documents, each once, in the order
       *         of the components held, empty when pasting into the
       *         document copied from.
       */
      std::vector<std::string> get_linked_documents(
        const XdClipboardSource& target) const;

      /**
       * Returns <code>true</code> iff what is held comes from outside a
       * document, as Adobe XD tells before warning that the colors of a
       * paste may differ: anything copied from another document or another
       * application, except text pasted as plain text.
       * @param document The id of the document pasted into.
       */
      bool is_from_other_document(const std::string& document) const;

      /**
       * Returns the number of main components held that a paste outside any
       * component keeps as main components.
       * @param document The document pasted into.
       * @param id The id of the <i>document</i>.
       */
      int count_missing_mains(
        const Document& document, const std::string& id) const;

      /**
       * Makes a command labelled Paste Appearance giving nodes the
       * appearance of what is held, as Adobe XD's Paste Appearance does when
       * a single object or an image is held.
       * @param nodes The nodes to change.
       * @param measurer The function measuring text, used to keep where text
       *        appears when its alignment changes, or empty to keep where its
       *        origin is.
       * @return The command, or <code>nullptr</code> if nothing applies.
       */
      std::unique_ptr<Command> make_paste_appearance_command(
        std::vector<NodeId> nodes,
        TextMeasurer measurer = TextMeasurer()) const;

      /**
       * Makes a command labelled Replace Image... filling a node with the
       * single image held, scaled to cover it, as Adobe XD's Replace Image...
       * does.
       * @param node The node to fill.
       * @return The command, or <code>nullptr</code> unless an image is held.
       */
      std::unique_ptr<Command> make_replace_image_command(
        const NodeId& node) const;

    private:
      struct Content;
      class PasteCommand;
      class AppearanceCommand;
      std::filesystem::path m_directory;
      std::shared_ptr<const Content> m_content;

      Clipboard(const Clipboard&) = delete;
      Clipboard& operator =(const Clipboard&) = delete;
      static std::shared_ptr<const Content>& get_published();
  };
}

#endif
