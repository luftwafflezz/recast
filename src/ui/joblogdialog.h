#pragma once

#include "ui/appcontext.h"

#include <QDialog>

class QLabel;
class QPlainTextEdit;

// Details of one job: its state, the exact command, and ffmpeg's log, which
// keeps updating while the job runs. Not modal, so several can be open.
class JobLogDialog : public QDialog {
    Q_OBJECT
public:
    JobLogDialog(const AppContext& context, int jobId, QWidget* parent = nullptr);

private:
    void refreshStatus();
    void appendLog(const QString& text);
    void onJobChanged();
    void onRowsRemoved();

    AppContext m_context;
    int m_jobId = 0;
    bool m_removed = false;
    QString m_outputPath;   // kept so "Open folder" still works once the job is gone
    QLabel* m_statusLabel = nullptr;
    QPlainTextEdit* m_commandEdit = nullptr;
    QPlainTextEdit* m_logEdit = nullptr;
};
