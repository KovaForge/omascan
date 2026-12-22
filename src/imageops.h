#pragma once

#include <QColor>
#include <QImage>
#include <QList>
#include <QRect>
#include <QString>
#include <optional>

namespace ImageOps {

// Pure geometry & raster cleanup functions. Isolated here so the detection
// and transform core can be swapped for a formally verified Rattle binary
// without changing the rest of OmaScan.

struct CropResult {
    QImage image;
    QRect cropRect;
    bool cropped = false;
};

std::optional<QColor> detectBackingColor(const QImage &image);
std::optional<QRect> detectPaperRect(const QImage &image);
CropResult autoCrop(const QImage &image);
QImage rotateDegrees(const QImage &image, int degrees);

// Detects 0/90/180/270 orientation via Tesseract OSD (--psm 0).
// Returns 0 when Tesseract is unavailable or confidence is low.
int detectOrientationDegrees(const QImage &image);

// Exports one or more page images into a multi-page PDF at exact physical page
// dimensions (derived from dpi), saved atomically via QSaveFile.
bool exportPagesToPdf(const QList<QImage> &pages, int dpi, const QString &outputPath, QString *errorOut = nullptr);

} // namespace ImageOps
