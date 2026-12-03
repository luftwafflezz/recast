#pragma once

#include <QIcon>

// Icons for the six tools, drawn in the palette's text colour. Used where the
// desktop has no icon theme (Windows, macOS, bare Linux desktops), so a tool
// never borrows a misleading standard picture such as a trash can.
namespace ToolIcons {

enum class Tool { Convert, Trim, Gif, ExtractAudio, Merge, Subtitles };

QIcon icon(Tool tool);

} // namespace ToolIcons
