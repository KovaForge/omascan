#pragma once

#include <QStringList>

namespace Cli {

// Returns true if argv is a headless CLI command (handled without starting a
// GUI window). Sets exitCode and runs the command with QT_QPA_PLATFORM=offscreen.
bool isHeadlessCommand(const QStringList &args);
int runHeadless(const QStringList &args);

} // namespace Cli
