#pragma once

#include "ui/appcontext.h"

#include <QHash>
#include <QList>
#include <QMainWindow>
#include <QStringList>

class JobsPanel;
class QFrame;
class QLabel;
class QListWidget;
class QSplitter;
class QStackedWidget;
class ToolPage;

// The application window: tool pages chosen from a sidebar, with the job
// queue underneath them so progress stays visible from every page.
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(const AppContext& context, QWidget* parent = nullptr);

    // Hands files to the page that is showing (drops, File > Add Files, command line).
    void addFiles(const QStringList& paths);

    int pageCount() const { return int(m_pages.size()); }
    ToolPage* page(int index) const { return m_pages.value(index); }
    int currentPage() const;
    void setCurrentPage(int index);
    JobsPanel* jobsPanel() const { return m_jobsPanel; }

protected:
    void closeEvent(QCloseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void addPage(ToolPage* page);
    void buildMenus();
    void openFiles();
    void showPreferences();
    void showAbout();
    void updateEngineStatus();
    void updateQueueStatus();
    void onQueueFinished();
    void saveLayout();
    void restoreLayout();

    AppContext m_context;
    QList<ToolPage*> m_pages;
    QListWidget* m_sidebar = nullptr;
    QStackedWidget* m_stack = nullptr;
    QSplitter* m_splitter = nullptr;
    JobsPanel* m_jobsPanel = nullptr;
    QFrame* m_banner = nullptr;
    QLabel* m_bannerText = nullptr;
    QLabel* m_queueStatus = nullptr;
    QLabel* m_engineStatus = nullptr;

    // Jobs of the current run that have ended, and whether each failed. Kept
    // here because the user can clear finished rows while the run goes on.
    QHash<int, bool> m_batchEnded;
};
