#pragma once

#include "ui/appcontext.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;

// Application preferences: where ffmpeg lives, how many jobs run at once,
// process priority, what to do when a batch output already exists, and a
// read-out of the hardware encoders that were found to work.
//
// Accepting the dialog only writes AppSettings; AppServices notices the
// change and applies it (including looking ffmpeg up again).
class PreferencesDialog : public QDialog {
    Q_OBJECT
public:
    explicit PreferencesDialog(const AppContext& context, QWidget* parent = nullptr);

    void accept() override;

private:
    void refreshToolStatus();
    void updatePlaceholders();
    void browse(QLineEdit* edit, const QString& program);
    // False (after telling the user) when a hand-entered location cannot be run.
    bool checkProgram(QLineEdit* edit);

    AppContext m_context;
    QLineEdit* m_ffmpegEdit = nullptr;
    QLineEdit* m_ffprobeEdit = nullptr;
    QLabel* m_toolStatusIcon = nullptr;
    QLabel* m_toolStatus = nullptr;
    QSpinBox* m_parallelSpin = nullptr;
    QCheckBox* m_lowPriorityCheck = nullptr;
    QComboBox* m_existingCombo = nullptr;
    QLabel* m_hardwareLabel = nullptr;
    QPushButton* m_testButton = nullptr;
};
