#include "imageops.h"

#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTransform>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ImageOps {

namespace {

std::optional<std::pair<int, int>> bestContiguousRun(const std::vector<bool> &mask) {
    std::optional<std::pair<int, int>> best;
    int start = -1;
    const int n = static_cast<int>(mask.size());
    for (int i = 0; i < n; ++i) {
        if (mask[i] && start < 0) {
            start = i;
        } else if (!mask[i] && start >= 0) {
            if (!best || (i - start) > (best->second - best->first))
                best = {start, i - 1};
            start = -1;
        }
    }
    if (start >= 0) {
        if (!best || (n - start) > (best->second - best->first))
            best = {start, n - 1};
    }
    return best;
}

struct StripStats {
    int medR = 0;
    int medG = 0;
    int medB = 0;
    double maxStd = 999.0;
};

std::optional<StripStats> analyzeStrip(const QImage &rgb, int x0, int y0, int x1, int y1) {
    if (x1 <= x0 || y1 <= y0)
        return std::nullopt;

    std::vector<int> rs, gs, bs;
    const int stepX = std::max(1, (x1 - x0) / 32);
    const int stepY = std::max(1, (y1 - y0) / 64);
    rs.reserve(2048);
    gs.reserve(2048);
    bs.reserve(2048);

    for (int y = y0; y < y1; y += stepY) {
        const uchar *line = rgb.constScanLine(y);
        for (int x = x0; x < x1; x += stepX) {
            const uchar *px = line + x * 3;
            rs.push_back(px[0]);
            gs.push_back(px[1]);
            bs.push_back(px[2]);
        }
    }
    if (rs.empty())
        return std::nullopt;

    auto channelStats = [](std::vector<int> &vals) -> std::pair<int, double> {
        const size_t mid = vals.size() / 2;
        std::nth_element(vals.begin(), vals.begin() + static_cast<ptrdiff_t>(mid), vals.end());
        const int med = vals[mid];
        double sum = 0.0;
        for (int v : vals)
            sum += v;
        const double mean = sum / static_cast<double>(vals.size());
        double var = 0.0;
        for (int v : vals) {
            const double d = v - mean;
            var += d * d;
        }
        return {med, std::sqrt(var / static_cast<double>(vals.size()))};
    };

    const auto [mr, sr] = channelStats(rs);
    const auto [mg, sg] = channelStats(gs);
    const auto [mb, sb] = channelStats(bs);

    StripStats out;
    out.medR = mr;
    out.medG = mg;
    out.medB = mb;
    out.maxStd = std::max({sr, sg, sb});
    return out;
}

} // namespace

std::optional<QColor> detectBackingColor(const QImage &image) {
    if (image.isNull() || image.width() < 120 || image.height() < 120)
        return std::nullopt;

    const QImage rgb = image.format() == QImage::Format_RGB888 ? image : image.convertToFormat(QImage::Format_RGB888);
    const int w = rgb.width();
    const int h = rgb.height();

    // Sample interior margin strips on left, right, and bottom, skipping outer
    // deskew wedges that can introduce pure-white corner triangles.
    const QRect strips[3] = {
        QRect(15, h / 4, std::max(1, std::min(45, w / 6 - 15)), h / 2),
        QRect(std::max(w - 60, (5 * w) / 6), h / 4, std::max(1, w - 15 - std::max(w - 60, (5 * w) / 6)), h / 2),
        QRect(w / 4, std::max(h - 60, (5 * h) / 6), w / 2, std::max(1, h - 15 - std::max(h - 60, (5 * h) / 6))),
    };

    std::optional<QColor> best;
    double bestStd = 999.0;
    for (const QRect &r : strips) {
        const auto stats = analyzeStrip(rgb, r.left(), r.top(), r.right(), r.bottom());
        if (!stats)
            continue;
        const int chroma = std::max({stats->medR, stats->medG, stats->medB})
                           - std::min({stats->medR, stats->medG, stats->medB});
        const double mean = (stats->medR + stats->medG + stats->medB) / 3.0;
        // ScanSnap backing is flat mid-grey (~170 RGB, std < 2). Reject white
        // paper (>215) and dark photography (<80) so full-page scans stay intact.
        if (stats->maxStd < 8.0 && chroma <= 15 && mean >= 80.0 && mean <= 215.0) {
            if (stats->maxStd < bestStd) {
                bestStd = stats->maxStd;
                best = QColor(stats->medR, stats->medG, stats->medB);
            }
        }
    }
    return best;
}

std::optional<QRect> detectPaperRect(const QImage &image) {
    const auto bgOpt = detectBackingColor(image);
    if (!bgOpt)
        return std::nullopt;

    // Downscale large scans to ~1000px on the long side for fast, noise-resistant
    // edge detection, then map the box back to full resolution.
    const QImage fullRgb = image.format() == QImage::Format_RGB888 ? image : image.convertToFormat(QImage::Format_RGB888);
    const double scale = std::min(1.0, 1200.0 / static_cast<double>(std::max(fullRgb.width(), fullRgb.height())));
    const QImage work = scale < 1.0
                            ? fullRgb.scaled(static_cast<int>(std::round(fullRgb.width() * scale)),
                                             static_cast<int>(std::round(fullRgb.height() * scale)),
                                             Qt::IgnoreAspectRatio,
                                             Qt::SmoothTransformation)
                            : fullRgb;

    const int w = work.width();
    const int h = work.height();
    const int bgR = bgOpt->red();
    const int bgG = bgOpt->green();
    const int bgB = bgOpt->blue();

    std::vector<uint8_t> fg(static_cast<size_t>(w) * static_cast<size_t>(h), 0);
    for (int y = 0; y < h; ++y) {
        const uchar *line = work.constScanLine(y);
        uint8_t *rowOut = fg.data() + static_cast<size_t>(y) * static_cast<size_t>(w);
        for (int x = 0; x < w; ++x) {
            const uchar *px = line + x * 3;
            const int d = std::max({std::abs(int(px[0]) - bgR),
                                    std::abs(int(px[1]) - bgG),
                                    std::abs(int(px[2]) - bgB)});
            rowOut[x] = d > 8 ? 1 : 0;
        }
    }

    const int padX = std::max(8, static_cast<int>(w * 0.01));
    const int padY = std::max(8, static_cast<int>(h * 0.01));

    // Find rows with meaningful non-backing content so column coverage works
    // whether the slip sits at the top, middle, or bottom of the feed.
    std::vector<int> activeRows;
    activeRows.reserve(static_cast<size_t>(h));
    const int innerW = std::max(1, w - 2 * padX);
    for (int y = padY; y < h - padY; ++y) {
        const uint8_t *row = fg.data() + static_cast<size_t>(y) * static_cast<size_t>(w);
        int count = 0;
        for (int x = padX; x < w - padX; ++x)
            count += row[x];
        if (static_cast<double>(count) / static_cast<double>(innerW) > 0.15)
            activeRows.push_back(y);
    }
    if (static_cast<double>(activeRows.size()) < h * 0.15)
        return std::nullopt;

    std::vector<bool> colMask(static_cast<size_t>(w), false);
    for (int x = 0; x < w; ++x) {
        int count = 0;
        for (int y : activeRows)
            count += fg[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)];
        colMask[static_cast<size_t>(x)] = (static_cast<double>(count) / static_cast<double>(activeRows.size())) > 0.45;
    }

    const auto xRun = bestContiguousRun(colMask);
    if (!xRun)
        return std::nullopt;
    const int x0 = xRun->first;
    const int x1 = xRun->second;
    const int spanW = std::max(1, x1 - x0 + 1);

    int y0 = -1;
    int y1 = -1;
    for (int y = padY; y < h - padY; ++y) {
        const uint8_t *row = fg.data() + static_cast<size_t>(y) * static_cast<size_t>(w);
        int count = 0;
        for (int x = x0; x <= x1; ++x)
            count += row[x];
        if (static_cast<double>(count) / static_cast<double>(spanW) > 0.45) {
            if (y0 < 0)
                y0 = y;
            y1 = y;
        }
    }
    if (y0 < 0 || y1 <= y0)
        return std::nullopt;

    if ((x1 - x0) < w * 0.20 || (y1 - y0) < h * 0.20)
        return std::nullopt;

    // Map back to original image pixels.
    const double invX = static_cast<double>(fullRgb.width()) / static_cast<double>(w);
    const double invY = static_cast<double>(fullRgb.height()) / static_cast<double>(h);
    const int fx0 = std::clamp(static_cast<int>(std::round(x0 * invX)), 0, fullRgb.width() - 1);
    const int fy0 = std::clamp(static_cast<int>(std::round(y0 * invY)), 0, fullRgb.height() - 1);
    const int fx1 = std::clamp(static_cast<int>(std::round((x1 + 1) * invX)), fx0 + 1, fullRgb.width());
    const int fy1 = std::clamp(static_cast<int>(std::round((y1 + 1) * invY)), fy0 + 1, fullRgb.height());

    // Require at least ~2% trim on at least one edge so already-cropped pages stay untouched.
    const int minTrimX = std::max(15, fullRgb.width() / 50);
    const int minTrimY = std::max(15, fullRgb.height() / 50);
    if (fx0 < minTrimX && (fullRgb.width() - fx1) < minTrimX
        && fy0 < minTrimY && (fullRgb.height() - fy1) < minTrimY) {
        return std::nullopt;
    }

    return QRect(fx0, fy0, fx1 - fx0, fy1 - fy0);
}

CropResult autoCrop(const QImage &image) {
    CropResult result;
    result.image = image;
    result.cropRect = image.rect();
    if (const auto rect = detectPaperRect(image)) {
        result.image = image.copy(*rect);
        result.cropRect = *rect;
        result.cropped = true;
    }
    return result;
}

QImage rotateDegrees(const QImage &image, int degrees) {
    const int norm = ((degrees % 360) + 360) % 360;
    if (norm == 0 || image.isNull())
        return image;
    QTransform xf;
    xf.rotate(norm);
    return image.transformed(xf, Qt::SmoothTransformation);
}

int detectOrientationDegrees(const QImage &image) {
    const QString tesseract = QStandardPaths::findExecutable("tesseract");
    if (tesseract.isEmpty() || image.isNull())
        return 0;

    QTemporaryFile tmp("omascan-osd-XXXXXX.png");
    if (!tmp.open())
        return 0;
    const QString path = tmp.fileName();
    tmp.close();
    if (!image.save(path, "PNG"))
        return 0;

    QProcess proc;
    proc.start(tesseract, {path, "stdout", "--psm", "0"});
    if (!proc.waitForFinished(8000) || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0)
        return 0;

    const QString out = QString::fromUtf8(proc.readAllStandardOutput()) + "\n"
                        + QString::fromUtf8(proc.readAllStandardError());
    static const QRegularExpression rotRe(R"(Rotate:\s*(\d+))");
    static const QRegularExpression confRe(R"(Orientation confidence:\s*([0-9.]+))");
    const auto rotMatch = rotRe.match(out);
    const auto confMatch = confRe.match(out);
    if (!rotMatch.hasMatch())
        return 0;
    const double conf = confMatch.hasMatch() ? confMatch.captured(1).toDouble() : 0.0;
    if (conf < 1.5)
        return 0;
    const int deg = rotMatch.captured(1).toInt();
    return (deg == 90 || deg == 180 || deg == 270) ? deg : 0;
}

bool exportPagesToPdf(const QList<QImage> &pages, int dpi, const QString &outputPath, QString *errorOut) {
    if (pages.isEmpty()) {
        if (errorOut)
            *errorOut = "No pages to export";
        return false;
    }
    const int safeDpi = std::clamp(dpi, 72, 1200);

    QSaveFile file(outputPath);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorOut)
            *errorOut = "Could not open output file: " + file.errorString();
        return false;
    }

    QPdfWriter writer(&file);
    writer.setResolution(safeDpi);
    writer.setCreator("OmaScan");

    auto setLayoutForPage = [&](const QImage &img) {
        const double widthPts = (static_cast<double>(img.width()) * 72.0) / static_cast<double>(safeDpi);
        const double heightPts = (static_cast<double>(img.height()) * 72.0) / static_cast<double>(safeDpi);
        const QPageSize pageSize(QSizeF(widthPts, heightPts), QPageSize::Point, "Custom", QPageSize::ExactMatch);
        QPageLayout layout(pageSize, QPageLayout::Portrait, QMarginsF(0, 0, 0, 0));
        layout.setMode(QPageLayout::FullPageMode);
        writer.setPageLayout(layout);
    };

    setLayoutForPage(pages.first());
    QPainter painter(&writer);
    if (!painter.isActive()) {
        file.cancelWriting();
        if (errorOut)
            *errorOut = "Could not start PDF painter";
        return false;
    }

    for (int i = 0; i < pages.size(); ++i) {
        const QImage &img = pages[i];
        if (i > 0) {
            setLayoutForPage(img);
            writer.newPage();
        }
        painter.drawImage(QRect(0, 0, writer.width(), writer.height()), img);
    }
    painter.end();

    if (!file.commit()) {
        if (errorOut)
            *errorOut = "Could not finalize PDF: " + file.errorString();
        return false;
    }
    return true;
}

} // namespace ImageOps
