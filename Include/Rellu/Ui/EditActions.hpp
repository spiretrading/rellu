#ifndef RELLU_UI_EDIT_ACTIONS_HPP
#define RELLU_UI_EDIT_ACTIONS_HPP
#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>
#include <QMetaObject>
#include <QMimeData>
#include <QString>
#include <QStringList>
#include <QWidget>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/CommandRegistry.hpp"
#include "Rellu/Editor/Editor.hpp"
#include "Rellu/Model/Prototype.hpp"
#include "Rellu/Model/Subscription.hpp"
#include "Rellu/Ui/ActionRegistry.hpp"
#include "Rellu/Ui/AppBar.hpp"
#include "Rellu/Ui/Clipboard.hpp"
#include "Rellu/Ui/XdAlert.hpp"

namespace Rellu {

  /**
   * Makes the message Adobe XD shows after pasting components linked to
   * other documents, in its toast markup, naming the document when there
   * is one.
   * @param documents The references to the documents, as
   *        Clipboard::get_linked_documents returns them.
   * @return The message, or empty if there are no documents.
   */
  QString make_linked_paste_message(const std::vector<std::string>& documents);

  /**
   * Makes the message Adobe XD shows after pasting into a document whose
   * colors are unmanaged something from outside it, in its toast markup.
   */
  QString make_color_profile_message();

  /** The ways a main component becomes an instance in another component. */
  enum class MainConversion {

    /** A new component is made within another one. */
    CREATED,

    /** A component is made around main components. */
    INNER,

    /** Main components are pasted into another component. */
    PASTED
  };

  /**
   * Makes the message Adobe XD shows after main components became
   * instances, in its toast markup.
   * @param conversion How they became instances.
   * @param count The number of main components.
   */
  QString make_conversion_message(MainConversion conversion, int count);

  /**
   * Makes the alert Adobe XD shows for files that failed to import: the
   * reason, the names of the files unless there are more than five, and a
   * link to help on resolving import errors.
   * @param failures The files that failed, at least one.
   * @return The alert's content.
   */
  XdAlertContent make_import_alert(const std::vector<ImportFailure>& failures);

  /**
   * Returns the file dialog filters of Adobe XD's Import: one per file type,
   * then one for every type, which the dialog chooses by default.
   */
  QStringList make_import_filters();

  /**
   * Returns the file dialog filters of Adobe XD's Replace Image...: one per
   * image type, then one for every type, which the dialog chooses by
   * default.
   */
  QStringList make_image_filters();

  /**
   * Shows the file dialog of Adobe XD's Replace Image..., opening in the
   * Documents folder, and waits for an image to be chosen.
   * @param parent The widget the dialog belongs to.
   * @return The image chosen, empty if none.
   */
  std::vector<std::filesystem::path> choose_image_file(QWidget* parent);

  /**
   * Shows the file dialog of Adobe XD's Import, opening in the Documents
   * folder, and waits for files to be chosen.
   * @param parent The widget the dialog belongs to.
   * @return The files chosen, empty if none.
   */
  std::vector<std::filesystem::path> choose_import_files(QWidget* parent);

  /**
   * Handles the edit, object and arrange actions of an ActionRegistry,
   * applied to the selection of an editor: the clipboard, history and
   * selection actions, Import, and every action named after a command of a
   * CommandRegistry. An action backed by a command is enabled only while
   * the command applies to the selection, Reset to Main State only while no
   * text is edited in place, as in Adobe XD. The Color Profile menu checks
   * the document's profile, Unmanaged when it records none, and its items
   * switch the profile with a SetColorProfileCommand. In the Prototype
   * workspace Paste Appearance acts as Adobe XD's Paste Interaction, pasting
   * the interactions of a single node copied in that workspace, and its
   * context menu entry reads Paste Interaction or Paste Interactions. It
   * also adds Adobe
   * XD's canvas keys outside the menus: the digits, named
   * <code>edit.opacity.</code> followed by the digit, set the opacity of
   * the selection, and Shift+Alt+Plus and Shift+Alt+Minus, named
   * <code>edit.blend_mode.next</code> and
   * <code>edit.blend_mode.previous</code>, step its blend mode.
   */
  class EditActions {
    public:

      /**
       * The type of function reporting an operation that failed.
       * @param message The description of the failure.
       */
      using ErrorHandler = std::function<void (const QString& message)>;

      /**
       * The type of function returning the region of the document in view,
       * or none when it is unknown.
       */
      using ViewProvider = std::function<std::optional<Rect> ()>;

      /**
       * The type of function bringing a region of the document into view.
       * @param region The region in document coordinates.
       */
      using RevealHandler = std::function<void (const Rect& region)>;

      /**
       * The type of function pasting system clipboard data ahead of the
       * clipboard, such as copied guides.
       * @param data The clipboard data.
       * @param is_applied Whether to paste rather than only test.
       * @return <code>true</code> iff the function pastes the data.
       */
      using PasteHandler =
        std::function<bool (const QMimeData& data, bool is_applied)>;

      /**
       * The type of function returning the document the editor's selection
       * is copied from.
       */
      using SourceProvider = std::function<XdClipboardSource ()>;

      /**
       * The type of function rendering the image Adobe XD puts on the
       * system clipboard for copied nodes.
       */
      using ImageRenderer = Clipboard::BitmapRenderer;

      /**
       * The type of function showing a message in a toast.
       * @param message The message, in Adobe XD's toast markup.
       */
      using NoticeHandler = std::function<void (const QString& message)>;

      /** The type of function returning the current time. */
      using Clock = std::function<std::chrono::steady_clock::time_point ()>;

      /** The type of function choosing the files Import imports. */
      using FileChooser = std::function<std::vector<std::filesystem::path> ()>;

      /**
       * The type of function showing an alert modally.
       * @param content The alert's content.
       * @return The index of the button pressed.
       */
      using AlertHandler = std::function<int (const XdAlertContent& content)>;

      /**
       * Sets the handlers of the actions, which are disabled until an
       * editor is set. The registry must already have Adobe XD's menus.
       * @param actions The registry holding the actions.
       * @param commands The registry naming the commands applied, which must
       *        outlive this object.
       */
      EditActions(ActionRegistry& actions, const CommandRegistry& commands);

      ~EditActions();

      /** Returns the editor acted on, if any. */
      Editor* get_editor() const;

      /**
       * Sets the editor acted on. What the clipboard holds stays available
       * to paste into the next editor's document.
       * @param editor The editor, or <code>nullptr</code> for none. It must
       *        outlive this object or be replaced first.
       */
      void set_editor(Editor* editor);

      /**
       * Returns the clipboard cut, copied and pasted through, which also
       * exchanges what it holds with the system clipboard.
       */
      Clipboard& get_clipboard();

      /**
       * Sets the function returning the region of the document in view,
       * which decides where content is pasted.
       * @param provider The function.
       */
      void set_view_provider(ViewProvider provider);

      /**
       * Sets the function bringing into view the artboards duplicated or
       * pasted, as Adobe XD scrolls to them.
       * @param handler The function.
       */
      void set_reveal_handler(RevealHandler handler);

      /**
       * Sets the workspace shown, which decides whether duplicating and
       * pasting copy interactions.
       * @param workspace The workspace.
       */
      void set_workspace(Workspace workspace);

      /**
       * Sets the function measuring text when what is copied is measured.
       * @param measurer The function.
       */
      void set_text_measurer(TextMeasurer measurer);

      /**
       * Sets the function laying out text without a stored layout when what
       * is copied is written.
       * @param layout The function.
       */
      void set_text_layout(XdTextLayout layout);

      /**
       * Sets the function rendering the image a copy puts on the system
       * clipboard, or none to put no image.
       * @param renderer The function.
       */
      void set_image_renderer(ImageRenderer renderer);

      /**
       * Sets the function identifying the document what is copied comes
       * from.
       * @param provider The function.
       */
      void set_source_provider(SourceProvider provider);

      /**
       * Sets the function reporting an operation that failed.
       * @param handler The function to call.
       */
      void set_error_handler(ErrorHandler handler);

      /**
       * Sets the function pasting system clipboard data ahead of the
       * clipboard.
       * @param handler The function.
       */
      void set_paste_handler(PasteHandler handler);

      /**
       * Sets the function showing the messages make_color_profile_message
       * and make_linked_paste_message make after a paste, as Adobe XD shows
       * them.
       * @param handler The function.
       */
      void set_notice_handler(NoticeHandler handler);

      /**
       * Sets the function showing the message make_conversion_message makes
       * after Make Component or a paste turned main components into
       * instances, called once at most, as Adobe XD shows the message once.
       * @param handler The function.
       */
      void set_conversion_handler(NoticeHandler handler);

      /**
       * Sets the function choosing the files Import imports, none disabling
       * Import.
       * @param chooser The function.
       */
      void set_file_chooser(FileChooser chooser);

      /**
       * Sets the function choosing the image Adobe XD's Replace Image...,
       * named <code>object.replace_image</code>, fills the selected image
       * with, none disabling it.
       * @param chooser The function.
       */
      void set_image_chooser(FileChooser chooser);

      /**
       * Sets the function showing the alert for files that failed to
       * import.
       * @param handler The function.
       */
      void set_alert_handler(AlertHandler handler);

      /**
       * Sets the function returning the current time, which decides whether
       * a digit typed follows the previous one.
       * @param clock The function.
       */
      void set_clock(Clock clock);

      /** Updates the text and enabled state of every action. */
      void update();

    private:
      ActionRegistry* m_actions;
      const CommandRegistry* m_commands;
      BoundsCache m_bounds_cache;
      Editor* m_editor;
      Clipboard m_clipboard;
      ErrorHandler m_error_handler;
      PasteHandler m_paste_handler;
      NoticeHandler m_notice_handler;
      NoticeHandler m_conversion_handler;
      FileChooser m_file_chooser;
      FileChooser m_image_chooser;
      AlertHandler m_alert_handler;
      ViewProvider m_view_provider;
      RevealHandler m_reveal_handler;
      Workspace m_workspace;
      TextMeasurer m_measurer;
      XdTextLayout m_layout;
      ImageRenderer m_image_renderer;
      SourceProvider m_source_provider;
      Clock m_clock;
      std::vector<Interaction> m_copied_interactions;
      std::string m_copied_document;
      int m_last_digit;
      std::optional<std::chrono::steady_clock::time_point> m_last_digit_time;
      QMetaObject::Connection m_clipboard_connection;
      Subscription m_selection_subscription;
      Subscription m_history_subscription;
      Subscription m_text_selection_subscription;
      Subscription m_context_subscription;
      std::vector<std::string> m_names;
      std::vector<std::string> m_command_actions;
      std::vector<std::string> m_stale;

      EditActions(const EditActions&) = delete;
      EditActions& operator =(const EditActions&) = delete;
      void set_action(
        const std::string& name, std::function<void ()> handler);
      void run(auto operation);
      void show_conversion(MainConversion conversion, int count);
      void make_component();
      bool remove_interactions();
      bool is_available(const std::string& name) const;
      void validate(const std::string& name);
      bool copy_selection();
      void cut();
      void copy();
      void copy_svg();
      void paste();
      void paste_appearance();
      void paste_interactions();
      void duplicate();
      void type_opacity(int digit);
      void step_blend_mode(bool is_forward);
      void import_files();
      NodeId find_replaced_image() const;
      void replace_image();
      PasteTarget make_target() const;
      std::optional<Rect> get_view() const;
      void reveal_artboards();
  };
}

#endif
