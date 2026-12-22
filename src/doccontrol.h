#pragma once

#include <QImage>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <functional>

struct FilingSuggestion {
    QString level1 = "GEN";
    QString level2 = "USR";
    QString level3 = "DOC";
    QString level4 = "LTR";
    QString title;
    QString priceSuffix;       // Only populated for INV / QTE, e.g. "_$100.00"
    QString destinationFolder; // Absolute path for saving
    QString notes;
    QString piiWarning;
    QString source;            // "gemini", "openai", or "heuristic"
    int suggestedRotation = 0; // 0, 90, 180, 270
};

struct DocControlConfig {
    QString baseUrl;
    QString token;
    int projectId = 1;

    bool isConfigured() const { return !baseUrl.trimmed().isEmpty() && !token.trimmed().isEmpty(); }
};

class DocControlClient : public QObject {
    Q_OBJECT

public:
    explicit DocControlClient(QObject *parent = nullptr);

    static DocControlConfig loadConfig();
    static QString defaultInboxDir();
    static QString oneDriveRoot();
    static QString sanitizeTitle(const QString &raw);
    static QString buildLocalFileName(const QString &level1,
                                      const QString &level2,
                                      const QString &level3,
                                      const QString &level4,
                                      const QString &seqNumber,
                                      const QString &title,
                                      const QString &priceSuffix);

    // Deterministic offline classifier + PII scanner (always available, unit-tested).
    static FilingSuggestion suggestLocally(const QString &ocrText, const QString &defaultInbox);

    // AI-native suggestion: uses Gemini/OpenAI vision+text when an API key is
    // available, falling back to suggestLocally() on missing key or network error.
    void suggestWithAi(const QString &ocrText,
                       const QImage &firstPage,
                       const QString &defaultInbox,
                       std::function<void(const FilingSuggestion &)> callback);

    // Non-mutating live sequence preview via POST /api/projects/<id>/documents/preview.
    void previewName(const QString &level1,
                     const QString &level2,
                     const QString &level3,
                     const QString &level4,
                     const QString &title,
                     std::function<void(bool ok, const QString &fileName, const QString &error)> callback);

    // Human-approved remote allocation via POST /api/projects/<id>/documents.
    void allocateName(const QString &level1,
                      const QString &level2,
                      const QString &level3,
                      const QString &level4,
                      const QString &title,
                      std::function<void(bool ok, const QString &fileName, const QString &error)> callback);

private:
    QString apiUrl(const QString &path) const;
    static QString detectPii(const QString &text);
    static bool parseAiJson(const QString &rawText, FilingSuggestion *out, const QString &defaultInbox);

    QNetworkAccessManager m_nam;
    DocControlConfig m_config;
};
