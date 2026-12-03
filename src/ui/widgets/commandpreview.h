#pragma once

#include <QString>
#include <QStringList>
#include <QWidget>

class QLabel;
class QPlainTextEdit;
class QToolButton;
struct CommandResult;

// Shows the exact ffmpeg command a page is about to queue, so nothing the
// application does is hidden. Also the place where a page explains why it
// cannot build a command yet.
class CommandPreview : public QWidget {
    Q_OBJECT
public:
    explicit CommandPreview(QWidget* parent = nullptr);

    // A ready command line, with optional remarks listed underneath.
    void setCommand(const QString& command, const QStringList& notes = {});
    // Why there is no command, e.g. "MP4 can't hold VP9 video without re-encoding".
    void setProblem(const QString& message);
    // Neutral text for the empty state, e.g. "Add a file to see the command".
    void setPlaceholder(const QString& message);
    // Convenience for the outcome of a Commands:: builder. `outputPath` is
    // appended to the displayed command.
    void showResult(const CommandResult& result, const QString& outputPath);

    QString command() const { return m_command; }
    bool hasProblem() const { return m_hasProblem; }
    QString problem() const { return m_problem; }

private:
    void setRemark(const QString& text, bool warning);

    QString m_command;
    bool m_hasProblem = false;
    QString m_problem;
    QPlainTextEdit* m_text = nullptr;
    QToolButton* m_copyButton = nullptr;
    QLabel* m_remarkIcon = nullptr;
    QLabel* m_remarkText = nullptr;
};
