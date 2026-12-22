#pragma once

#include <QImage>
#include <QObject>
#include <QString>
#include <QTemporaryDir>
#include <QVariantList>

#include "doccontrol.h"

struct ScanPage {
    int id = 0;
    QImage original;
    QImage current;
    int rotation = 0;
    bool cropped = false;
    QString previewPath;
    int revision = 0;
};

class Backend : public QObject {
    Q_OBJECT

    Q_PROPERTY(QVariantList pages READ pages NOTIFY pagesChanged)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY pagesChanged)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentIndexChanged)
    Q_PROPERTY(QString currentPreviewUrl READ currentPreviewUrl NOTIFY currentPreviewChanged)

    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY stateChanged)

    Q_PROPERTY(QString scannerDevice READ scannerDevice NOTIFY scannerChanged)
    Q_PROPERTY(int dpi READ dpi WRITE setDpi NOTIFY settingsChanged)
    Q_PROPERTY(QString colorMode READ colorMode WRITE setColorMode NOTIFY settingsChanged)
    Q_PROPERTY(bool autoCropEnabled READ autoCropEnabled WRITE setAutoCropEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool autoRotateEnabled READ autoRotateEnabled WRITE setAutoRotateEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool ocrEnabled READ ocrEnabled WRITE setOcrEnabled NOTIFY settingsChanged)
    Q_PROPERTY(QString saveDirectory READ saveDirectory WRITE setSaveDirectory NOTIFY settingsChanged)

    Q_PROPERTY(bool docControlEnabled READ docControlEnabled WRITE setDocControlEnabled NOTIFY filingChanged)
    Q_PROPERTY(bool docControlConnected READ docControlConnected NOTIFY filingChanged)
    Q_PROPERTY(QString level1 READ level1 WRITE setLevel1 NOTIFY filingChanged)
    Q_PROPERTY(QString level2 READ level2 WRITE setLevel2 NOTIFY filingChanged)
    Q_PROPERTY(QString level3 READ level3 WRITE setLevel3 NOTIFY filingChanged)
    Q_PROPERTY(QString level4 READ level4 WRITE setLevel4 NOTIFY filingChanged)
    Q_PROPERTY(QString suggestedTitle READ suggestedTitle WRITE setSuggestedTitle NOTIFY filingChanged)
    Q_PROPERTY(QString priceSuffix READ priceSuffix WRITE setPriceSuffix NOTIFY filingChanged)
    Q_PROPERTY(QString previewFileName READ previewFileName NOTIFY filingChanged)
    Q_PROPERTY(QString destinationFolder READ destinationFolder WRITE setDestinationFolder NOTIFY filingChanged)
    Q_PROPERTY(QString aiSource READ aiSource NOTIFY filingChanged)
    Q_PROPERTY(QString aiNotes READ aiNotes NOTIFY filingChanged)
    Q_PROPERTY(QString piiWarning READ piiWarning NOTIFY filingChanged)
    Q_PROPERTY(QString ocrText READ ocrText NOTIFY ocrTextChanged)
    Q_PROPERTY(QString lastSavedPath READ lastSavedPath NOTIFY stateChanged)

public:
    explicit Backend(QObject *parent = nullptr);

    QVariantList pages() const;
    int pageCount() const { return m_pages.size(); }
    int currentIndex() const { return m_currentIndex; }
    void setCurrentIndex(int index);
    QString currentPreviewUrl() const;

    bool busy() const { return m_busy; }
    QString statusText() const { return m_statusText; }
    QString errorText() const { return m_errorText; }

    QString scannerDevice() const { return m_scannerDevice; }
    int dpi() const { return m_dpi; }
    void setDpi(int dpi);
    QString colorMode() const { return m_colorMode; }
    void setColorMode(const QString &mode);
    bool autoCropEnabled() const { return m_autoCropEnabled; }
    void setAutoCropEnabled(bool enabled);
    bool autoRotateEnabled() const { return m_autoRotateEnabled; }
    void setAutoRotateEnabled(bool enabled);
    bool ocrEnabled() const { return m_ocrEnabled; }
    void setOcrEnabled(bool enabled);
    QString saveDirectory() const { return m_saveDirectory; }
    void setSaveDirectory(const QString &dir);

    bool docControlEnabled() const { return m_docControlEnabled; }
    void setDocControlEnabled(bool enabled);
    bool docControlConnected() const { return m_docControlConnected; }
    QString level1() const { return m_level1; }
    void setLevel1(const QString &v);
    QString level2() const { return m_level2; }
    void setLevel2(const QString &v);
    QString level3() const { return m_level3; }
    void setLevel3(const QString &v);
    QString level4() const { return m_level4; }
    void setLevel4(const QString &v);
    QString suggestedTitle() const { return m_suggestedTitle; }
    void setSuggestedTitle(const QString &v);
    QString priceSuffix() const { return m_priceSuffix; }
    void setPriceSuffix(const QString &v);
    QString previewFileName() const { return m_previewFileName; }
    QString destinationFolder() const { return m_destinationFolder; }
    void setDestinationFolder(const QString &v);
    QString aiSource() const { return m_aiSource; }
    QString aiNotes() const { return m_aiNotes; }
    QString piiWarning() const { return m_piiWarning; }
    QString ocrText() const { return m_ocrText; }
    QString lastSavedPath() const { return m_lastSavedPath; }

    Q_INVOKABLE void discoverScanner();
    Q_INVOKABLE void scanPage();
    Q_INVOKABLE bool importFile(const QString &path);
    Q_INVOKABLE void rotateCurrent(int deltaDegrees);
    Q_INVOKABLE void autoCropCurrent();
    Q_INVOKABLE void resetCurrentPage();
    Q_INVOKABLE void removeCurrentPage();
    Q_INVOKABLE void clearPages();
    Q_INVOKABLE void runAiTriage();
    Q_INVOKABLE void approveAndSave();

    // Direct helper for tests and headless callers.
    void addPageImage(const QImage &image, bool applyAutoCleanup = true);

signals:
    void pagesChanged();
    void currentIndexChanged();
    void currentPreviewChanged();
    void stateChanged();
    void scannerChanged();
    void settingsChanged();
    void filingChanged();
    void ocrTextChanged();

private:
    void setBusy(bool busy, const QString &status = {});
    void setError(const QString &error);
    void writePreview(ScanPage &page);
    void refreshLocalPreviewName();
    void requestDocControlPreview();
    void runQuickOcrForTriage();
    void finalizeAndWritePdf(const QString &destFolder, const QString &fileName);
    void applySuggestion(const FilingSuggestion &s);

    QTemporaryDir m_workDir;
    QList<ScanPage> m_pages;
    int m_nextPageId = 1;
    int m_currentIndex = -1;

    bool m_busy = false;
    QString m_statusText;
    QString m_errorText;
    QString m_lastSavedPath;

    QString m_scannerDevice;
    int m_dpi = 300;
    QString m_colorMode = "Color";
    bool m_autoCropEnabled = true;
    bool m_autoRotateEnabled = true;
    bool m_ocrEnabled = true;
    QString m_saveDirectory;

    DocControlClient m_docControl;
    bool m_docControlEnabled = true;
    bool m_docControlConnected = false;
    QString m_level1 = "FAM";
    QString m_level2 = "USR";
    QString m_level3 = "DOC";
    QString m_level4 = "LTR";
    QString m_suggestedTitle = "Scanned_Document";
    QString m_priceSuffix;
    QString m_remotePreviewName;
    QString m_previewFileName;
    QString m_destinationFolder;
    QString m_aiSource;
    QString m_aiNotes;
    QString m_piiWarning;
    QString m_ocrText;
};
