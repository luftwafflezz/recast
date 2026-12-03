#pragma once

#include <QFont>
#include <QColor>
#include <QIcon>
#include <QPalette>
#include <QString>
#include <QStringList>
#include <QStyle>

class QLabel;
class QMimeData;
class QPlainTextEdit;
class QWidget;

// Small helpers shared by the widgets. Nothing here hard-codes colours: the
// interface takes its look from the desktop theme, light or dark.
namespace UiUtil {

// The first of `names` that the desktop icon theme provides, else a standard Qt icon.
QIcon themeIcon(const QStringList& names, QStyle::StandardPixmap fallback = QStyle::SP_FileIcon);
// The same with an icon of the application's own as the fallback.
QIcon themeIcon(const QStringList& names, const QIcon& fallback);

// QFileDialog filters.
QString mediaFilter();
QString subtitleFilter();

// True when the file extension is a common audio or video type.
bool looksLikeMedia(const QString& path);

// Replaces folders by the media files inside them (recursively, sorted);
// plain files are kept as they are, whatever their type.
QStringList expandFolders(const QStringList& paths);

// Local paths carried by a drag-and-drop or clipboard payload, folders expanded.
QStringList droppedPaths(const QMimeData* mimeData);
bool hasLocalFiles(const QMimeData* mimeData);

QFont monospaceFont();

// A small, muted, word-wrapping label for explanatory text.
QLabel* hintLabel(const QString& text, QWidget* parent = nullptr);
// Gives an existing label that muted look.
void styleAsHint(QLabel* label);

// WCAG contrast ratio of two colours, from 1 (same) to 21 (black on white).
double contrastRatio(const QColor& a, const QColor& b);
// Muted text colour for hints: the palette's text colour moved towards
// `background` (Window or Base), but never below 4.5:1 contrast with it.
QColor hintColor(const QPalette& palette, QPalette::ColorGroup group, QPalette::ColorRole background = QPalette::Window);
// Draws a widget's text in hintColor() and follows later palette changes.
void useHintColor(QWidget* widget, QPalette::ColorRole background = QPalette::Window);

// Makes a text box exactly `lines` lines of its font tall, with no part of the
// next line showing, and keeps it so when its font or frame changes.
void fitToLines(QPlainTextEdit* edit, int lines);

// Opens the folder that contains the file in the desktop's file manager.
void showInFolder(const QString& filePath);

} // namespace UiUtil
