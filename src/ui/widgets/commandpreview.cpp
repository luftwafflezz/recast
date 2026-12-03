#include "ui/widgets/commandpreview.h"

#include "core/commands.h"
#include "ui/uiutil.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

CommandPreview::CommandPreview(QWidget* parent)
    : QWidget(parent)
{
    auto* title = new QLabel(tr("FFmpeg command"), this);
    UiUtil::styleAsHint(title);

    m_copyButton = new QToolButton(this);
    m_copyButton->setObjectName(QStringLiteral("copyCommandButton"));
    m_copyButton->setText(tr("Copy"));
    m_copyButton->setIcon(UiUtil::themeIcon({QStringLiteral("edit-copy")}, QStyle::SP_FileDialogDetailedView));
    m_copyButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_copyButton->setAutoRaise(true);
    m_copyButton->setToolTip(tr("Copy the command to the clipboard"));
    m_copyButton->setEnabled(false);
    connect(m_copyButton, &QToolButton::clicked, this, [this] {
        QGuiApplication::clipboard()->setText(m_command);
        m_copyButton->setText(tr("Copied"));
        QTimer::singleShot(1500, m_copyButton, [this] { m_copyButton->setText(tr("Copy")); });
    });

    m_text = new QPlainTextEdit(this);
    m_text->setObjectName(QStringLiteral("commandText"));
    m_text->setReadOnly(true);
    m_text->setFont(UiUtil::monospaceFont());
    m_text->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    m_text->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    m_text->setTabChangesFocus(true);
    // Four lines; long commands scroll.
    UiUtil::fitToLines(m_text, 4);

    m_remarkIcon = new QLabel(this);
    m_remarkText = new QLabel(this);
    m_remarkText->setObjectName(QStringLiteral("commandRemark"));
    m_remarkText->setWordWrap(true);
    m_remarkText->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_remarkIcon->hide();
    m_remarkText->hide();

    auto* header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->addWidget(title);
    header->addStretch(1);
    header->addWidget(m_copyButton);

    auto* remark = new QHBoxLayout;
    remark->setContentsMargins(0, 0, 0, 0);
    remark->addWidget(m_remarkIcon, 0, Qt::AlignTop);
    remark->addWidget(m_remarkText, 1);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    layout->addLayout(header);
    layout->addWidget(m_text);
    layout->addLayout(remark);

    setPlaceholder(QString());
}

void CommandPreview::setRemark(const QString& text, bool warning)
{
    const bool show = !text.isEmpty();
    m_remarkIcon->setVisible(show);
    m_remarkText->setVisible(show);
    if (!show)
        return;
    const QIcon icon = warning
        ? UiUtil::themeIcon({QStringLiteral("dialog-warning")}, QStyle::SP_MessageBoxWarning)
        : UiUtil::themeIcon({QStringLiteral("dialog-information")}, QStyle::SP_MessageBoxInformation);
    const int size = style()->pixelMetric(QStyle::PM_SmallIconSize, nullptr, this);
    m_remarkIcon->setPixmap(icon.pixmap(size, size));
    m_remarkText->setText(text);
}

void CommandPreview::setCommand(const QString& command, const QStringList& notes)
{
    m_command = command;
    m_hasProblem = false;
    m_problem.clear();
    m_text->setPlainText(command);
    m_copyButton->setEnabled(!command.isEmpty());
    setRemark(notes.join(QLatin1Char('\n')), false);
}

void CommandPreview::setProblem(const QString& message)
{
    m_command.clear();
    m_hasProblem = true;
    m_problem = message;
    m_text->clear();
    m_text->setPlaceholderText(tr("No command yet."));
    m_copyButton->setEnabled(false);
    setRemark(message, true);
}

void CommandPreview::setPlaceholder(const QString& message)
{
    m_command.clear();
    m_hasProblem = false;
    m_problem.clear();
    m_text->clear();
    m_text->setPlaceholderText(message.isEmpty() ? tr("The command will appear here.") : message);
    m_copyButton->setEnabled(false);
    setRemark(QString(), false);
}

void CommandPreview::showResult(const CommandResult& result, const QString& outputPath)
{
    if (result.ok())
        setCommand(Commands::displayCommand(QStringLiteral("ffmpeg"), result.args, outputPath), result.notes);
    else
        setProblem(result.error);
}
