#ifndef RELLU_FILE_DROP_HPP
#define RELLU_FILE_DROP_HPP
#include <functional>
#include <vector>
#include <QObject>
#include "Rellu/Editor/Editor.hpp"
#include "Rellu/Ui/Clipboard.hpp"
#include "DocumentView.hpp"

namespace Rellu {

  /**
   * Drops files on a document view as Adobe XD's canvas takes them, through
   * Clipboard::make_drop_command, outlining the text or shape they fill
   * while dragged over.
   */
  class FileDrop : public QObject {
    public:

      /**
       * Constructs a FileDrop accepting drops on a view.
       * @param view The view, which must outlive the FileDrop.
       */
      explicit FileDrop(DocumentView& view);

      /**
       * Sets the editor the files are dropped into.
       * @param editor The editor, or <code>nullptr</code> to refuse drops.
       */
      void set_editor(Editor* editor);

      /**
       * Sets the function told of the files a drop failed to import.
       * @param handler The function, given the failures.
       */
      void set_failure_handler(
        std::function<void (const std::vector<ImportFailure>&)> handler);

    protected:
      bool eventFilter(QObject* watched, QEvent* event) override;

    private:
      DocumentView* m_view;
      Editor* m_editor;
      std::function<void (const std::vector<ImportFailure>&)>
        m_failure_handler;
  };
}

#endif
