#pragma once

#include "ui/appcontext.h"

#include <QHash>
#include <QPointer>
#include <QSet>
#include <QWidget>

class QAction;
class QLabel;
class QTableView;

// The queue at the bottom of the window: every job from every page, with a
// progress bar while it runs, and the controls to pause the queue, cancel,
// retry or remove jobs, open the result's folder and read a job's log.
class JobsPanel : public QWidget {
    Q_OBJECT
public:
    explicit JobsPanel(const AppContext& context, QWidget* parent = nullptr);

    // Actions for the main window's Queue menu (owned by the panel).
    QAction* pauseAction() const { return m_pauseAction; }
    QAction* cancelAllAction() const { return m_cancelAllAction; }
    QAction* clearFinishedAction() const { return m_clearFinishedAction; }

    // One line for the status bar, e.g. "1 running · 2 waiting · 3 done", or
    // an empty string when the queue is empty.
    QString summary() const;

    QTableView* view() const { return m_view; }

signals:
    void statusMessage(const QString& text);

private:
    void buildActions();
    void refresh();
    void updateActions();
    void syncPauseAction();
    void showContextMenu(const QPoint& position);
    void showLog(int jobId);
    void copyCommand(int jobId);
    void onJobChanged(int jobId);
    QList<int> selectedIds() const;
    bool eventFilter(QObject* watched, QEvent* event) override;

    AppContext m_context;
    QTableView* m_view = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QLabel* m_emptyHint = nullptr;
    QAction* m_pauseAction = nullptr;
    QAction* m_cancelAction = nullptr;
    QAction* m_cancelAllAction = nullptr;
    QAction* m_retryAction = nullptr;
    QAction* m_removeAction = nullptr;
    QAction* m_clearFinishedAction = nullptr;
    QAction* m_openFolderAction = nullptr;
    QAction* m_logAction = nullptr;
    QAction* m_copyCommandAction = nullptr;
    QAction* m_openFileAction = nullptr;
    QHash<int, QPointer<QWidget>> m_logWindows;   // open log windows by job id
    QSet<int> m_running;   // jobs seen running, to notice the moment one starts
};
