#include "backend.h"

#include <QDateTime>
#include <QDir>
#include <QEventLoopLocker>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

#include "imageops.h"

namespace {

QString findOcrMyPdf() {
    if (const QString env = qEnvironmentVariable("SCANSNAP_OCRMYPDF"); !env.isEmpty() && QFileInfo(env).isExecutable())
        return env;
    const QString local = QDir::homePath() + "/.local/opt/ocrmypdf/bin/ocrmypdf";
    if (QFileInfo(local).isExecutable())
        return local;
    return QStandardPaths::findExecutable("ocrmypdf");
}

QString parseEpjitsuDevice(const QString &scanimageOut) {
    // Prefer Fujitsu ScanSnap (epjitsu), fall back to the first SANE device.
    static const QRegularExpression devRe(R"(device [`']([^`']+)[`'])");
    QString first;
    for (auto it = devRe.globalMatch(scanimageOut); it.hasNext();) {
        const QString dev = it.next().captured(1);
        if (dev.startsWith("epjitsu:"))
            return dev;
        if (first.isEmpty())
            first = dev;
    }
    return first;
}

} // namespace

Backend::Backend(QObject *parent)
    : QObject(parent)
    , m_saveDirectory(DocControlClient::defaultInboxDir())
    , m_docControl(this)
    , m_docControlConnected(DocControlClient::loadConfig().isConfigured())
    , m_destinationFolder(m_saveDirectory) {
    refreshLocalPreviewName();
}

QVariantList Backend::pages() const {
    QVariantList list;
    list.reserve(m_pages.size());
    for (const ScanPage &p : m_pages) {
        list.append(QVariantMap{
            {"id", p.id},
            {"previewUrl", p.previewPath.isEmpty() ? QString()
                                                   : QUrl::fromLocalFile(p.previewPath).toString() + "?r=" + QString::number(p.revision)},
            {"width", p.current.width()},
            {"height", p.current.height()},
            {"rotation", p.rotation},
            {"cropped", p.cropped},
        });
    }
    return list;
}

void Backend::setCurrentIndex(int index) {
    if (m_pages.isEmpty())
        index = -1;
    else
        index = std::clamp(index, 0, static_cast<int>(m_pages.size()) - 1);
    if (m_currentIndex == index)
        return;
    m_currentIndex = index;
    emit currentIndexChanged();
    emit currentPreviewChanged();
}

QString Backend::currentPreviewUrl() const {
    if (m_currentIndex < 0 || m_currentIndex >= m_pages.size())
        return {};
    const ScanPage &p = m_pages[m_currentIndex];
    if (p.previewPath.isEmpty())
        return {};
    return QUrl::fromLocalFile(p.previewPath).toString() + "?r=" + QString::number(p.revision);
}

void Backend::setDpi(int dpi) {
    dpi = std::clamp(dpi, 150, 600);
    if (m_dpi == dpi)
        return;
    m_dpi = dpi;
    emit settingsChanged();
}

void Backend::setColorMode(const QString &mode) {
    if (m_colorMode == mode)
        return;
    m_colorMode = mode;
    emit settingsChanged();
}

void Backend::setAutoCropEnabled(bool enabled) {
    if (m_autoCropEnabled == enabled)
        return;
    m_autoCropEnabled = enabled;
    emit settingsChanged();
}

void Backend::setAutoRotateEnabled(bool enabled) {
    if (m_autoRotateEnabled == enabled)
        return;
    m_autoRotateEnabled = enabled;
    emit settingsChanged();
}

void Backend::setOcrEnabled(bool enabled) {
    if (m_ocrEnabled == enabled)
        return;
    m_ocrEnabled = enabled;
    emit settingsChanged();
}

void Backend::setSaveDirectory(const QString &dir) {
    if (m_saveDirectory == dir || dir.trimmed().isEmpty())
        return;
    m_saveDirectory = dir.trimmed();
    if (!m_docControlEnabled)
        m_destinationFolder = m_saveDirectory;
    emit settingsChanged();
    emit filingChanged();
}

void Backend::setDocControlEnabled(bool enabled) {
    if (m_docControlEnabled == enabled)
        return;
    m_docControlEnabled = enabled;
    refreshLocalPreviewName();
    emit filingChanged();
}

void Backend::setLevel1(const QString &v) {
    const QString up = v.trimmed().toUpper();
    if (m_level1 == up)
        return;
    m_level1 = up;
    m_remotePreviewName.clear();
    refreshLocalPreviewName();
    requestDocControlPreview();
}

void Backend::setLevel2(const QString &v) {
    const QString up = v.trimmed().toUpper();
    if (m_level2 == up)
        return;
    m_level2 = up;
    m_remotePreviewName.clear();
    refreshLocalPreviewName();
    requestDocControlPreview();
}

void Backend::setLevel3(const QString &v) {
    const QString up = v.trimmed().toUpper();
    if (m_level3 == up)
        return;
    m_level3 = up;
    m_remotePreviewName.clear();
    refreshLocalPreviewName();
    requestDocControlPreview();
}

void Backend::setLevel4(const QString &v) {
    const QString up = v.trimmed().toUpper();
    if (m_level4 == up)
        return;
    m_level4 = up;
    m_remotePreviewName.clear();
    refreshLocalPreviewName();
    requestDocControlPreview();
}

void Backend::setSuggestedTitle(const QString &v) {
    if (m_suggestedTitle == v)
        return;
    m_suggestedTitle = v;
    m_remotePreviewName.clear();
    refreshLocalPreviewName();
}

void Backend::setPriceSuffix(const QString &v) {
    if (m_priceSuffix == v)
        return;
    m_priceSuffix = v;
    refreshLocalPreviewName();
}

void Backend::setDestinationFolder(const QString &v) {
    if (m_destinationFolder == v)
        return;
    m_destinationFolder = v;
    emit filingChanged();
}

void Backend::setBusy(bool busy, const QString &status) {
    m_busy = busy;
    if (!status.isEmpty() || !busy)
        m_statusText = status;
    emit stateChanged();
}

void Backend::setError(const QString &error) {
    m_errorText = error;
    emit stateChanged();
}

void Backend::writePreview(ScanPage &page) {
    if (!m_workDir.isValid() || page.current.isNull())
        return;
    const QString path = m_workDir.filePath(QString("page-%1.png").arg(page.id));
    if (page.current.save(path, "PNG")) {
        page.previewPath = path;
        page.revision++;
    }
}

void Backend::refreshLocalPreviewName() {
    if (!m_docControlEnabled) {
        const QString base = DocControlClient::sanitizeTitle(m_suggestedTitle);
        m_previewFileName = base + ".pdf";
    } else if (!m_remotePreviewName.isEmpty()) {
        QString name = m_remotePreviewName;
        const QString l4 = m_level4.trimmed().toUpper();
        if ((l4 == "INV" || l4 == "QTE") && !m_priceSuffix.trimmed().isEmpty() && name.endsWith(".pdf")) {
            QString suffix = m_priceSuffix.trimmed();
            if (!suffix.startsWith("_$")) {
                suffix.remove(QRegularExpression(R"([^0-9.])"));
                if (!suffix.isEmpty())
                    suffix = "_$" + suffix;
            }
            if (!suffix.isEmpty() && !name.contains(suffix))
                name.insert(name.size() - 4, suffix);
        }
        m_previewFileName = name;
    } else {
        m_previewFileName = DocControlClient::buildLocalFileName(
            m_level1, m_level2, m_level3, m_level4, "NNN", m_suggestedTitle, m_priceSuffix);
    }
    emit filingChanged();
}

void Backend::requestDocControlPreview() {
    if (!m_docControlEnabled || !m_docControlConnected)
        return;
    m_docControl.previewName(m_level1, m_level2, m_level3, m_level4, m_suggestedTitle,
                             [this](bool ok, const QString &name, const QString &) {
                                 if (ok && !name.isEmpty()) {
                                     m_remotePreviewName = name;
                                     refreshLocalPreviewName();
                                 }
                             });
}

void Backend::discoverScanner() {
    const QString scanimage = QStandardPaths::findExecutable("scanimage");
    if (scanimage.isEmpty()) {
        setError(tr("scanimage not found — install sane"));
        return;
    }

    auto *proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, proc](int, QProcess::ExitStatus) {
                proc->deleteLater();
                const QString out = QString::fromUtf8(proc->readAllStandardOutput());
                const QString dev = parseEpjitsuDevice(out);
                if (!dev.isEmpty() && dev != m_scannerDevice) {
                    m_scannerDevice = dev;
                    emit scannerChanged();
                }
            });
    proc->start(scanimage, {"-L"});
}

void Backend::scanPage() {
    if (m_busy)
        return;
    const QString scanimage = QStandardPaths::findExecutable("scanimage");
    if (scanimage.isEmpty()) {
        setError(tr("scanimage not found — install sane"));
        return;
    }
    if (!m_workDir.isValid()) {
        setError(tr("Could not create temporary workspace"));
        return;
    }

    setError({});
    setBusy(true, tr("Scanning page..."));

    auto startScan = [this, scanimage](const QString &dev) {
        if (dev.isEmpty()) {
            setBusy(false, {});
            setError(tr("No scanner found — check USB connection"));
            return;
        }
        const QString outPath = m_workDir.filePath(QString("raw-%1.png").arg(m_nextPageId));
        auto *proc = new QProcess(this);
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this, proc, outPath](int code, QProcess::ExitStatus status) {
                    proc->deleteLater();
                    if (status != QProcess::NormalExit || code != 0) {
                        const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
                        setBusy(false, {});
                        setError(err.isEmpty() ? tr("Scan failed") : err);
                        return;
                    }
                    QImage img(outPath);
                    if (img.isNull()) {
                        setBusy(false, {});
                        setError(tr("Scanner returned an unreadable image"));
                        return;
                    }
                    addPageImage(img, true);
                    setBusy(false, tr("Page scanned"));
                    if (m_pages.size() == 1)
                        runAiTriage();
                });
        proc->start(scanimage, {
            "-d", dev,
            "--mode", m_colorMode,
            "--resolution", QString::number(m_dpi),
            "--format=png",
            "-o", outPath,
        });
    };

    if (!m_scannerDevice.isEmpty()) {
        startScan(m_scannerDevice);
        return;
    }

    auto *probe = new QProcess(this);
    connect(probe, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, probe, startScan](int, QProcess::ExitStatus) {
                probe->deleteLater();
                const QString dev = parseEpjitsuDevice(QString::fromUtf8(probe->readAllStandardOutput()));
                if (!dev.isEmpty()) {
                    m_scannerDevice = dev;
                    emit scannerChanged();
                }
                startScan(dev);
            });
    probe->start(scanimage, {"-L"});
}

bool Backend::importFile(const QString &path) {
    QFileInfo info(path);
    if (!info.isFile()) {
        setError(tr("File not found: %1").arg(path));
        return false;
    }
    setError({});

    const QString ext = info.suffix().toLower();
    if (ext == "pdf") {
        const QString pdftoppm = QStandardPaths::findExecutable("pdftoppm");
        if (pdftoppm.isEmpty()) {
            setError(tr("pdftoppm not found — install poppler"));
            return false;
        }
        setBusy(true, tr("Importing PDF..."));
        const QString prefix = m_workDir.filePath(QString("import-%1").arg(m_nextPageId));
        auto *proc = new QProcess(this);
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this, proc, prefix, path](int code, QProcess::ExitStatus status) {
                    proc->deleteLater();
                    if (status != QProcess::NormalExit || code != 0) {
                        setBusy(false, {});
                        setError(tr("Could not render PDF pages"));
                        return;
                    }
                    QDir dir(m_workDir.path());
                    const QString base = QFileInfo(prefix).fileName();
                    const QStringList imgs = dir.entryList({base + "*.png"}, QDir::Files, QDir::Name);
                    for (const QString &f : imgs) {
                        QImage img(dir.filePath(f));
                        if (!img.isNull())
                            addPageImage(img, true);
                    }
                    setBusy(false, tr("Imported %1").arg(QFileInfo(path).fileName()));
                    if (!m_pages.isEmpty())
                        runAiTriage();
                });
        proc->start(pdftoppm, {"-png", "-r", "200", path, prefix});
        return true;
    }

    QImage img(path);
    if (img.isNull()) {
        setError(tr("Unsupported image: %1").arg(path));
        return false;
    }
    addPageImage(img, true);
    setBusy(false, tr("Imported %1").arg(info.fileName()));
    if (m_pages.size() == 1)
        runAiTriage();
    return true;
}

void Backend::addPageImage(const QImage &image, bool applyAutoCleanup) {
    if (image.isNull())
        return;

    ScanPage page;
    page.id = m_nextPageId++;
    page.original = image;
    page.current = image;

    if (applyAutoCleanup && m_autoCropEnabled) {
        const auto cropped = ImageOps::autoCrop(page.current);
        page.current = cropped.image;
        page.cropped = cropped.cropped;
    }
    if (applyAutoCleanup && m_autoRotateEnabled) {
        const int deg = ImageOps::detectOrientationDegrees(page.current);
        if (deg != 0) {
            page.current = ImageOps::rotateDegrees(page.current, deg);
            page.rotation = (page.rotation + deg) % 360;
        }
    }

    writePreview(page);
    m_pages.append(page);
    m_currentIndex = m_pages.size() - 1;
    emit pagesChanged();
    emit currentIndexChanged();
    emit currentPreviewChanged();
}

void Backend::rotateCurrent(int deltaDegrees) {
    if (m_currentIndex < 0 || m_currentIndex >= m_pages.size())
        return;
    ScanPage &page = m_pages[m_currentIndex];
    page.current = ImageOps::rotateDegrees(page.current, deltaDegrees);
    page.rotation = ((page.rotation + deltaDegrees) % 360 + 360) % 360;
    writePreview(page);
    emit pagesChanged();
    emit currentPreviewChanged();
}

void Backend::autoCropCurrent() {
    if (m_currentIndex < 0 || m_currentIndex >= m_pages.size())
        return;
    ScanPage &page = m_pages[m_currentIndex];
    const auto res = ImageOps::autoCrop(page.current);
    if (res.cropped) {
        page.current = res.image;
        page.cropped = true;
        writePreview(page);
        emit pagesChanged();
        emit currentPreviewChanged();
        setBusy(false, tr("Cropped scanner margins"));
    } else {
        setBusy(false, tr("Page already fits cleanly"));
    }
}

void Backend::resetCurrentPage() {
    if (m_currentIndex < 0 || m_currentIndex >= m_pages.size())
        return;
    ScanPage &page = m_pages[m_currentIndex];
    page.current = page.original;
    page.rotation = 0;
    page.cropped = false;
    writePreview(page);
    emit pagesChanged();
    emit currentPreviewChanged();
}

void Backend::removeCurrentPage() {
    if (m_currentIndex < 0 || m_currentIndex >= m_pages.size())
        return;
    m_pages.removeAt(m_currentIndex);
    if (m_pages.isEmpty())
        m_currentIndex = -1;
    else if (m_currentIndex >= m_pages.size())
        m_currentIndex = m_pages.size() - 1;
    emit pagesChanged();
    emit currentIndexChanged();
    emit currentPreviewChanged();
}

void Backend::clearPages() {
    m_pages.clear();
    m_currentIndex = -1;
    m_ocrText.clear();
    m_piiWarning.clear();
    m_aiNotes.clear();
    m_remotePreviewName.clear();
    refreshLocalPreviewName();
    emit pagesChanged();
    emit currentIndexChanged();
    emit currentPreviewChanged();
    emit ocrTextChanged();
}

void Backend::runAiTriage() {
    if (m_pages.isEmpty())
        return;
    setError({});
    runQuickOcrForTriage();
}

void Backend::runQuickOcrForTriage() {
    const ScanPage &first = m_pages.first();
    const QString tesseract = QStandardPaths::findExecutable("tesseract");

    auto runSuggest = [this, firstImg = first.current](const QString &text) {
        m_ocrText = text;
        emit ocrTextChanged();
        setBusy(true, tr("AI analyzing document..."));
        m_docControl.suggestWithAi(text, firstImg, m_saveDirectory, [this](const FilingSuggestion &s) {
            applySuggestion(s);
            setBusy(false, tr("AI suggestion ready (%1)").arg(s.source));
        });
    };

    if (tesseract.isEmpty() || first.previewPath.isEmpty()) {
        runSuggest({});
        return;
    }

    setBusy(true, tr("Reading text for AI triage..."));
    auto *proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [proc, runSuggest](int, QProcess::ExitStatus) {
                proc->deleteLater();
                runSuggest(QString::fromUtf8(proc->readAllStandardOutput()).trimmed());
            });
    proc->start(tesseract, {first.previewPath, "stdout", "-l", "eng"});
}

void Backend::applySuggestion(const FilingSuggestion &s) {
    m_level1 = s.level1;
    m_level2 = s.level2;
    m_level3 = s.level3;
    m_level4 = s.level4;
    m_suggestedTitle = s.title;
    m_priceSuffix = s.priceSuffix;
    m_destinationFolder = s.destinationFolder.isEmpty() ? m_saveDirectory : s.destinationFolder;
    m_aiSource = s.source;
    m_aiNotes = s.notes;
    m_piiWarning = s.piiWarning;
    m_remotePreviewName.clear();

    if (m_autoRotateEnabled && s.suggestedRotation != 0 && !m_pages.isEmpty()) {
        ScanPage &first = m_pages[0];
        if (first.rotation == 0) {
            first.current = ImageOps::rotateDegrees(first.current, s.suggestedRotation);
            first.rotation = s.suggestedRotation;
            writePreview(first);
            emit pagesChanged();
            emit currentPreviewChanged();
        }
    }

    refreshLocalPreviewName();
    requestDocControlPreview();
}

void Backend::approveAndSave() {
    if (m_busy || m_pages.isEmpty())
        return;

    setError({});
    const QString destDir = m_docControlEnabled && !m_destinationFolder.trimmed().isEmpty()
                                ? m_destinationFolder.trimmed()
                                : m_saveDirectory;

    if (m_docControlEnabled && m_docControlConnected) {
        setBusy(true, tr("Allocating DocControl code..."));
        m_docControl.allocateName(
            m_level1, m_level2, m_level3, m_level4, m_suggestedTitle,
            [this, destDir](bool ok, const QString &allocatedName, const QString &err) {
                if (!ok || allocatedName.isEmpty()) {
                    setBusy(false, {});
                    setError(tr("DocControl allocation failed: %1").arg(err));
                    return;
                }
                m_remotePreviewName = allocatedName;
                refreshLocalPreviewName();
                finalizeAndWritePdf(destDir, m_previewFileName);
            });
        return;
    }

    QString fileName = m_previewFileName;
    if (!m_docControlEnabled) {
        const QString stamp = QDateTime::currentDateTime().toString("yyyy-MM-dd_HHmmss");
        const QString clean = DocControlClient::sanitizeTitle(m_suggestedTitle);
        fileName = (clean == "Scanned_Document") ? (stamp + "_Scan.pdf") : (clean + ".pdf");
    }
    finalizeAndWritePdf(destDir, fileName);
}

void Backend::finalizeAndWritePdf(const QString &destFolder, const QString &fileName) {
    if (!QDir().mkpath(destFolder)) {
        setBusy(false, {});
        setError(tr("Could not create folder: %1").arg(destFolder));
        return;
    }

    const QString finalPath = QDir(destFolder).filePath(fileName);
    const QString rawPdf = m_workDir.filePath("export-raw.pdf");

    QList<QImage> imgs;
    imgs.reserve(m_pages.size());
    for (const ScanPage &p : m_pages)
        imgs.append(p.current);

    QString err;
    if (!ImageOps::exportPagesToPdf(imgs, m_dpi, rawPdf, &err)) {
        setBusy(false, {});
        setError(err);
        return;
    }

    auto commitFile = [this, finalPath](const QString &sourcePdf) {
        QFile in(sourcePdf);
        if (!in.open(QIODevice::ReadOnly)) {
            setBusy(false, {});
            setError(tr("Could not read generated PDF"));
            return;
        }
        QSaveFile out(finalPath);
        out.setDirectWriteFallback(false);
        if (!out.open(QIODevice::WriteOnly) || out.write(in.readAll()) < 0 || !out.commit()) {
            setBusy(false, {});
            setError(tr("Could not save PDF to %1").arg(finalPath));
            return;
        }
        m_lastSavedPath = finalPath;
        setBusy(false, tr("Saved %1").arg(QFileInfo(finalPath).fileName()));
    };

    const QString ocrmypdf = findOcrMyPdf();
    if (!m_ocrEnabled || ocrmypdf.isEmpty()) {
        commitFile(rawPdf);
        return;
    }

    setBusy(true, tr("Running OCR..."));
    const QString ocrPdf = m_workDir.filePath("export-ocr.pdf");
    auto *locker = new QEventLoopLocker();
    auto *proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, proc, locker, ocrPdf, rawPdf, commitFile](int code, QProcess::ExitStatus status) {
                proc->deleteLater();
                delete locker;
                if (status == QProcess::NormalExit && code == 0 && QFileInfo::exists(ocrPdf)) {
                    commitFile(ocrPdf);
                } else {
                    // Fall back to image-only PDF rather than losing the scan.
                    commitFile(rawPdf);
                    setError(tr("OCR failed — saved image-only PDF"));
                }
            });
    proc->start(ocrmypdf, {"--skip-text", "--deskew", "--optimize", "1", "-l", "eng", rawPdf, ocrPdf});
}
