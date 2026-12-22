#include "cli.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>

#include "doccontrol.h"
#include "imageops.h"

namespace Cli {

namespace {

void printJson(const QJsonObject &obj) {
    QTextStream(stdout) << QJsonDocument(obj).toJson(QJsonDocument::Compact) << '\n';
}

void printHelp() {
    QTextStream(stdout) <<
        "OmaScan — AI-native Omarchy document scanner and DocControl filer\n\n"
        "Usage:\n"
        "  omascan [open] [file]                 Open OmaScan GUI (optionally importing a PDF/image)\n"
        "  omascan clean <input> [-o <out>] [--no-crop] [--no-rotate] [--json]\n"
        "                                        Auto-crop scanner backing & auto-rotate an image/PDF\n"
        "  omascan suggest <input> [--json]      Run OCR + DocControl filename/folder suggestion\n"
        "  omascan skill install                 Install the bundled OmaScan agent skill\n"
        "  omascan --version | --help\n";
}

QString bundledSkillMarkdown() {
    return QStringLiteral(
        "---\n"
        "name: omascan\n"
        "description: Operate OmaScan headlessly to clean scanned images/PDFs (auto-crop, auto-rotate) and generate DocControl filename/folder suggestions.\n"
        "---\n\n"
        "# OmaScan CLI\n\n"
        "- `omascan open [file]` — open OmaScan GUI (uses `saveDirectory` from `~/.config/omascan/config.json`, or `~/Documents`).\n"
        "- `omascan clean <input> -o <out.pdf> --json` — auto-crop ScanSnap backing and auto-rotate.\n"
        "- `omascan suggest <input> --json` — extract text and suggest DocControl 4-level code, filename, and OneDrive folder.\n");
}

int cmdSkillInstall() {
    const QString target = QDir::homePath() + "/.gemini/config/skills/omascan/SKILL.md";
    if (!QDir().mkpath(QFileInfo(target).absolutePath())) {
        QTextStream(stderr) << "Failed to create skill directory\n";
        return 1;
    }
    QSaveFile f(target);
    f.setDirectWriteFallback(false);
    if (!f.open(QIODevice::WriteOnly) || f.write(bundledSkillMarkdown().toUtf8()) < 0 || !f.commit()) {
        QTextStream(stderr) << "Failed to write " << target << '\n';
        return 1;
    }
    QTextStream(stdout) << "Installed OmaScan skill to " << target << '\n';
    return 0;
}

int cmdClean(const QStringList &args) {
    bool json = args.contains("--json");
    bool doCrop = !args.contains("--no-crop");
    bool doRotate = !args.contains("--no-rotate");
    QString input;
    QString output;

    for (int i = 2; i < args.size(); ++i) {
        if ((args[i] == "-o" || args[i] == "--output") && i + 1 < args.size()) {
            output = args[++i];
        } else if (!args[i].startsWith('-')) {
            input = args[i];
        }
    }
    if (input.isEmpty() || !QFileInfo::exists(input)) {
        QTextStream(stderr) << "Missing or invalid input file\n";
        return 1;
    }
    if (output.isEmpty())
        output = input;

    QImage img(input);
    if (img.isNull()) {
        QTextStream(stderr) << "Could not load image: " << input << '\n';
        return 1;
    }

    bool cropped = false;
    if (doCrop) {
        const auto res = ImageOps::autoCrop(img);
        img = res.image;
        cropped = res.cropped;
    }
    int rotated = 0;
    if (doRotate) {
        rotated = ImageOps::detectOrientationDegrees(img);
        if (rotated != 0)
            img = ImageOps::rotateDegrees(img, rotated);
    }

    bool ok = false;
    QString err;
    if (output.endsWith(".pdf", Qt::CaseInsensitive)) {
        ok = ImageOps::exportPagesToPdf({img}, 300, output, &err);
    } else {
        ok = img.save(output);
        if (!ok)
            err = "Failed to save image";
    }
    if (!ok) {
        QTextStream(stderr) << err << '\n';
        return 1;
    }

    if (json) {
        printJson({
            {"ok", true},
            {"output", output},
            {"cropped", cropped},
            {"rotated", rotated},
            {"width", img.width()},
            {"height", img.height()},
        });
    } else {
        QTextStream(stdout) << "Cleaned " << output << " (cropped=" << (cropped ? "yes" : "no")
                            << ", rotated=" << rotated << ")\n";
    }
    return 0;
}

int cmdSuggest(const QStringList &args) {
    QString input;
    for (int i = 2; i < args.size(); ++i) {
        if (!args[i].startsWith('-'))
            input = args[i];
    }
    if (input.isEmpty() || !QFileInfo::exists(input)) {
        QTextStream(stderr) << "Missing or invalid input file\n";
        return 1;
    }

    QString ocrText;
    if (input.endsWith(".pdf", Qt::CaseInsensitive)) {
        const QString pdftotext = QStandardPaths::findExecutable("pdftotext");
        if (!pdftotext.isEmpty()) {
            QProcess proc;
            proc.start(pdftotext, {input, "-"});
            if (proc.waitForFinished(10000))
                ocrText = QString::fromUtf8(proc.readAllStandardOutput());
        }
    } else {
        const QString tesseract = QStandardPaths::findExecutable("tesseract");
        if (!tesseract.isEmpty()) {
            QProcess proc;
            proc.start(tesseract, {input, "stdout", "-l", "eng"});
            if (proc.waitForFinished(15000))
                ocrText = QString::fromUtf8(proc.readAllStandardOutput());
        }
    }

    const FilingSuggestion s = DocControlClient::suggestLocally(ocrText, DocControlClient::defaultInboxDir());
    const QString fileName = DocControlClient::buildLocalFileName(
        s.level1, s.level2, s.level3, s.level4, "NNN", s.title, s.priceSuffix);

    printJson({
        {"level1", s.level1},
        {"level2", s.level2},
        {"level3", s.level3},
        {"level4", s.level4},
        {"title", s.title},
        {"priceSuffix", s.priceSuffix},
        {"suggestedFileName", fileName},
        {"destinationFolder", s.destinationFolder},
        {"piiWarning", s.piiWarning},
        {"source", s.source},
    });
    return 0;
}

} // namespace

bool isHeadlessCommand(const QStringList &args) {
    if (args.size() < 2)
        return false;
    const QString &cmd = args[1];
    return cmd == "--help" || cmd == "-h" || cmd == "--version" || cmd == "-v"
           || cmd == "clean" || cmd == "suggest" || cmd == "skill";
}

int runHeadless(const QStringList &args) {
    const QString &cmd = args[1];
    if (cmd == "--help" || cmd == "-h") {
        printHelp();
        return 0;
    }
    if (cmd == "--version" || cmd == "-v") {
        QTextStream(stdout) << "OmaScan 0.1.0\n";
        return 0;
    }
    if (cmd == "skill" && args.size() >= 3 && args[2] == "install")
        return cmdSkillInstall();
    if (cmd == "clean")
        return cmdClean(args);
    if (cmd == "suggest")
        return cmdSuggest(args);

    printHelp();
    return 1;
}

} // namespace Cli
