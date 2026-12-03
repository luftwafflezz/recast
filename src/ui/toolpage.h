#pragma once

#include "core/job.h"
#include "ui/appcontext.h"

#include <QIcon>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QWidget>

class CommandPreview;
class QPushButton;
class QTimer;
class QVBoxLayout;
struct CommandResult;

// Base class of the six tool pages (Convert, Trim, ...). It gives every page
// the same frame (heading, the page's own controls, the command preview, and
// a bottom row with the output chooser and the button that queues the work)
// and the shared rules for naming outputs without overwriting anything.
class ToolPage : public QWidget {
    Q_OBJECT
public:
    explicit ToolPage(const AppContext& context, QWidget* parent = nullptr);

    virtual QString title() const = 0;         // sidebar label, e.g. "Convert"
    virtual QString description() const = 0;   // one sentence under the heading
    virtual QIcon icon() const = 0;

    // Files dropped on the window or opened from the menu while this page shows.
    virtual void addFiles(const QStringList& paths) = 0;

    // Save / load this page's options with AppSettings::setValue / value,
    // using keys of the form "<page>/<option>".
    virtual void saveState() {}
    virtual void restoreState() {}

    // The button that queues this page's work. Enabled only when the page has
    // everything it needs, so tests and callers can use it as "ready".
    QPushButton* primaryButton() const { return m_primaryButton; }
    CommandPreview* commandPreview() const { return m_commandPreview; }

signals:
    void statusMessage(const QString& text);

protected:
    void showEvent(QShowEvent* event) override;

    const AppContext& ctx() const { return m_context; }
    // True when ffmpeg was found and can be used.
    bool engineReady() const;

    // Builds the page frame and returns the layout for the page's own
    // controls. `footerWidget` (an OutputPicker or OutputFolderPicker, may be
    // null) is placed left of the primary button. Call once, from the
    // subclass constructor.
    QVBoxLayout* buildPage(QWidget* footerWidget = nullptr);

    // Recomputes the command preview and the primary button's enabled state
    // and text. The base class calls it when ffmpeg's availability or
    // capabilities change; subclasses call it whenever an input changes.
    virtual void updateState() = 0;
    // Runs updateState() soon, once for a burst of calls: a folder of files
    // being read sends one result after another. The primary button is
    // disabled until then.
    void scheduleUpdate();

    // The command as built, or an error when this ffmpeg lacks an encoder or
    // filter it uses (see Toolchain::missingFor).
    CommandResult checkedByFfmpeg(CommandResult result) const;

    // Assembles a job from a successfully built command.
    Job makeJob(const CommandResult& result, const QStringList& inputs, const QString& outputPath) const;

    // Queues a job and reports it in the status bar. Returns the job id.
    int submit(Job job);

    // For tools that save one file to a path the user chose. Refuses to
    // write over a source file; if the path already exists, asks whether to
    // replace it, keep both (a number is added) or cancel. A file a queued
    // job reads or writes can't be replaced, so only keep both or cancel are
    // offered for it. Updates job.outputPath and job.overwrite. Returns false
    // when the user cancels.
    bool confirmOutput(Job& job);

    // The files no output of a batch may land on, whatever the "replace
    // existing files" preference says: every source of the batch and every
    // file an active job reads or writes. Start of a planBatchOutput() round.
    QSet<QString> protectedFiles(const QStringList& batchInputs) const;

    // For batch tools. Returns "<folder, or the input's folder>/<input name>.<extension>",
    // adjusted so it never lands on a file in `taken` (from protectedFiles();
    // the chosen output is added to it) or, unless the "replace existing
    // files" preference is on, on a file on disk.
    QString planBatchOutput(const QString& inputPath, const QString& folder, const QString& extension,
                            QSet<QString>& taken) const;

private:
    void moveFooterToEndOfTabOrder();

    AppContext m_context;
    QPushButton* m_primaryButton = nullptr;
    CommandPreview* m_commandPreview = nullptr;
    QWidget* m_footerWidget = nullptr;
    QTimer* m_updateTimer = nullptr;
    bool m_built = false;
    bool m_tabOrderDone = false;
};
