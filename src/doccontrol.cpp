#include "doccontrol.h"

#include <QBuffer>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

namespace {

QString xdgConfigHome() {
    return qEnvironmentVariable("XDG_CONFIG_HOME", QDir::homePath() + "/.config");
}

QString docControlConfigPath() {
    if (const QString explicitPath = qEnvironmentVariable("DOCCONTROL_CONFIG"); !explicitPath.isEmpty())
        return explicitPath;
    return xdgConfigHome() + "/doccontrol/config.json";
}

QString omaScanConfigPath() {
    return xdgConfigHome() + "/omascan/config.json";
}

QString extractFirstJsonObject(const QString &text) {
    const int start = text.indexOf('{');
    const int end = text.lastIndexOf('}');
    if (start < 0 || end <= start)
        return {};
    return text.mid(start, end - start + 1);
}

QString buildAiPrompt(const QString &ocrText, const QString &defaultInbox) {
    return QString(
        "You are OmaScan's document triage assistant for a 4-level DocControl register.\n"
        "Inspect the scanned page image and OCR text. Return ONLY a compact JSON object with keys:\n"
        "  level1: 3-letter Entity code (e.g. FAM, ORG, GEN)\n"
        "  level2: 3-letter Owner code (e.g. USR, ADM)\n"
        "  level3: 3-letter Discipline code (e.g. HSE, FIN, GOV, HLT, EDU, JOB, BNK)\n"
        "  level4: 3-letter Document type code (INV=invoice, QTE=quote, CNT=contract, CRT=certificate, RCT=receipt, LTR=letter, RPT=report, FRM=form, INF=info, LBD=legal)\n"
        "  title: Concise Title_With_Underscores (NO personal IDs, card numbers, TFNs, Medicare or licence numbers)\n"
        "  priceSuffix: \"_$123.45\" ONLY if level4 is INV or QTE (total incl tax), otherwise \"\"\n"
        "  destinationSubfolder: relative subfolder under %1 (or empty to use the default folder)\n"
        "  piiWarning: short warning if full card/TFN/SSN/Medicare/licence number appears, otherwise \"\"\n"
        "  suggestedRotation: 0, 90, 180, or 270 if the page appears rotated\n"
        "  notes: one-line summary (issuer, reference number, date, amount)\n\n"
        "OCR text:\n%2")
        .arg(defaultInbox, ocrText.left(4000));
}

} // namespace

DocControlClient::DocControlClient(QObject *parent)
    : QObject(parent)
    , m_config(loadConfig()) {}

DocControlConfig DocControlClient::loadConfig() {
    DocControlConfig cfg;
    QFile file(docControlConfigPath());
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonObject obj = QJsonDocument::fromJson(file.readAll()).object();
        if (const QString url = obj.value("baseUrl").toString().trimmed(); !url.isEmpty())
            cfg.baseUrl = url;
        if (const QString tok = obj.value("token").toString().trimmed(); !tok.isEmpty())
            cfg.token = tok;
        if (const int pid = obj.value("projectId").toInt(0); pid > 0)
            cfg.projectId = pid;
    }
    if (const QString envUrl = qEnvironmentVariable("DOCCONTROL_BASE_URL").trimmed(); !envUrl.isEmpty())
        cfg.baseUrl = envUrl;
    if (const QString envTok = qEnvironmentVariable("DOCCONTROL_TOKEN").trimmed(); !envTok.isEmpty())
        cfg.token = envTok;
    while (cfg.baseUrl.endsWith('/'))
        cfg.baseUrl.chop(1);
    return cfg;
}

QString DocControlClient::oneDriveRoot() {
    return QDir::homePath() + "/OneDrive";
}

QString DocControlClient::defaultInboxDir() {
    QFile cfgFile(omaScanConfigPath());
    if (cfgFile.open(QIODevice::ReadOnly)) {
        const QString dir = QJsonDocument::fromJson(cfgFile.readAll()).object().value("saveDirectory").toString().trimmed();
        if (!dir.isEmpty())
            return dir;
    }
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return docs.isEmpty() ? QDir::homePath() : docs;
}

QString DocControlClient::sanitizeTitle(const QString &raw) {
    QString s = raw.trimmed();
    s.replace(QRegularExpression(R"([^A-Za-z0-9]+)"), "_");
    s.replace(QRegularExpression(R"(^_+|_+$)"), "");
    if (s.size() > 80)
        s = s.left(80).replace(QRegularExpression(R"(_+$)"), "");
    return s.isEmpty() ? QStringLiteral("Scanned_Document") : s;
}

QString DocControlClient::buildLocalFileName(const QString &level1,
                                             const QString &level2,
                                             const QString &level3,
                                             const QString &level4,
                                             const QString &seqNumber,
                                             const QString &title,
                                             const QString &priceSuffix) {
    const QString cleanTitle = sanitizeTitle(title);
    const QString seq = seqNumber.isEmpty() ? QStringLiteral("NNN") : seqNumber;
    const QString code = QString("%1-%2-%3-%4-%5")
                             .arg(level1.trimmed().toUpper(),
                                  level2.trimmed().toUpper(),
                                  level3.trimmed().toUpper(),
                                  level4.trimmed().toUpper(),
                                  seq);
    QString suffix;
    const QString l4 = level4.trimmed().toUpper();
    if ((l4 == "INV" || l4 == "QTE") && !priceSuffix.trimmed().isEmpty()) {
        suffix = priceSuffix.trimmed();
        if (!suffix.startsWith("_$")) {
            suffix.remove(QRegularExpression(R"([^0-9.])"));
            if (!suffix.isEmpty())
                suffix = "_$" + suffix;
        }
    }
    return code + "_" + cleanTitle + suffix + ".pdf";
}

QString DocControlClient::detectPii(const QString &text) {
    QStringList flags;
    static const QRegularExpression cardRe(R"(\b(?:\d[ -]*?){15,16}\b)");
    static const QRegularExpression tfnRe(R"(\bTFN[:\s]*\d{3}[\s-]?\d{3}[\s-]?\d{3}\b)", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression medicareRe(R"(\bMedicare[:\s#]*\d{4}[\s-]?\d{5}[\s-]?\d\b)", QRegularExpression::CaseInsensitiveOption);

    if (cardRe.match(text).hasMatch())
        flags << "Possible card number";
    if (tfnRe.match(text).hasMatch())
        flags << "Tax File Number (TFN)";
    if (medicareRe.match(text).hasMatch())
        flags << "Medicare number";
    return flags.isEmpty() ? QString() : ("Sensitive data detected (" + flags.join(", ") + ") — redact before sharing.");
}

FilingSuggestion DocControlClient::suggestLocally(const QString &ocrText, const QString &defaultInbox) {
    FilingSuggestion s;
    s.source = "heuristic";
    s.level1 = "FAM";
    s.level2 = "USR";
    s.destinationFolder = defaultInbox;
    s.piiWarning = detectPii(ocrText);

    const QString lower = ocrText.toLower();
    QStringList titleParts;

    if (lower.contains("infringement") || lower.contains("modified penalty") || lower.contains("parking local law")) {
        s.level3 = "GOV";
        s.level4 = "INV";
        titleParts << "Parking_Infringement";
        static const QRegularExpression noticeRe(R"(\b([A-Z]\d{4,7})\b)");
        if (const auto m = noticeRe.match(ocrText); m.hasMatch())
            titleParts << m.captured(1);
    } else if (lower.contains("tax invoice") || lower.contains("invoice")) {
        s.level3 = "FIN";
        s.level4 = "INV";
        titleParts << "Invoice";
    } else if (lower.contains("quotation") || lower.contains("quote")) {
        s.level3 = "FIN";
        s.level4 = "QTE";
        titleParts << "Quote";
    } else if (lower.contains("receipt")) {
        s.level3 = "FIN";
        s.level4 = "RCT";
        titleParts << "Receipt";
    } else if (lower.contains("certificate")) {
        s.level3 = "EDU";
        s.level4 = "CRT";
        titleParts << "Certificate";
    } else if (lower.contains("medical") || lower.contains("hospital") || lower.contains("pathology") || lower.contains("doctor")) {
        s.level3 = "HLT";
        s.level4 = "RPT";
        titleParts << "Medical_Report";
    } else {
        s.level3 = "DOC";
        s.level4 = "LTR";
        for (const QString &line : ocrText.split('\n')) {
            const QString trimmed = line.trimmed();
            if (trimmed.size() >= 4 && trimmed.size() <= 48) {
                titleParts << trimmed;
                break;
            }
        }
    }

    // Price suffix for INV / QTE only.
    if (s.level4 == "INV" || s.level4 == "QTE") {
        static const QRegularExpression totalRe(R"(\$\s*([0-9]+(?:,[0-9]{3})*(?:\.[0-9]{2})?))");
        QString lastAmount;
        for (auto it = totalRe.globalMatch(ocrText); it.hasNext();)
            lastAmount = it.next().captured(1);
        if (!lastAmount.isEmpty()) {
            lastAmount.remove(',');
            if (!lastAmount.contains('.'))
                lastAmount += ".00";
            s.priceSuffix = "_$" + lastAmount;
        }
    }

    s.title = sanitizeTitle(titleParts.isEmpty() ? QStringLiteral("Scanned_Document") : titleParts.join('_'));
    return s;
}

bool DocControlClient::parseAiJson(const QString &rawText, FilingSuggestion *out, const QString &defaultInbox) {
    const QString jsonStr = extractFirstJsonObject(rawText);
    if (jsonStr.isEmpty())
        return false;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonStr.toUtf8());
    if (!doc.isObject())
        return false;
    const QJsonObject obj = doc.object();

    auto str = [&](const char *k) { return obj.value(QLatin1String(k)).toString().trimmed(); };
    if (!str("level1").isEmpty())
        out->level1 = str("level1").toUpper();
    if (!str("level2").isEmpty())
        out->level2 = str("level2").toUpper();
    if (!str("level3").isEmpty())
        out->level3 = str("level3").toUpper();
    if (!str("level4").isEmpty())
        out->level4 = str("level4").toUpper();
    if (!str("title").isEmpty())
        out->title = sanitizeTitle(str("title"));
    out->priceSuffix = str("priceSuffix");
    out->notes = str("notes");
    if (!str("piiWarning").isEmpty())
        out->piiWarning = str("piiWarning");

    const QString sub = str("destinationSubfolder");
    if (!sub.isEmpty() && !sub.contains("..")) {
        out->destinationFolder = sub.startsWith('/') ? sub : (QDir(defaultInbox).filePath(sub));
    } else if (out->destinationFolder.isEmpty()) {
        out->destinationFolder = defaultInbox;
    }

    const int rot = obj.value("suggestedRotation").toInt(0);
    out->suggestedRotation = (rot == 90 || rot == 180 || rot == 270) ? rot : 0;
    return true;
}

void DocControlClient::suggestWithAi(const QString &ocrText,
                                     const QImage &firstPage,
                                     const QString &defaultInbox,
                                     std::function<void(const FilingSuggestion &)> callback) {
    FilingSuggestion fallback = suggestLocally(ocrText, defaultInbox);

    const QString geminiKey = qEnvironmentVariable("GEMINI_API_KEY").trimmed();
    const QString openaiKey = qEnvironmentVariable("OPENAI_API_KEY").trimmed();
    if (geminiKey.isEmpty() && openaiKey.isEmpty()) {
        callback(fallback);
        return;
    }

    QByteArray jpegB64;
    if (!firstPage.isNull()) {
        const QImage thumb = firstPage.scaled(1024, 1024, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QByteArray bytes;
        QBuffer buf(&bytes);
        buf.open(QIODevice::WriteOnly);
        if (thumb.save(&buf, "JPEG", 78))
            jpegB64 = bytes.toBase64();
    }

    const QString prompt = buildAiPrompt(ocrText, defaultInbox);

    if (!geminiKey.isEmpty()) {
        QNetworkRequest req(QUrl("https://generativelanguage.googleapis.com/v1beta/models/gemini-2.5-flash:generateContent?key=" + geminiKey));
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        req.setTransferTimeout(20000);

        QJsonArray parts;
        parts.append(QJsonObject{{"text", prompt}});
        if (!jpegB64.isEmpty()) {
            parts.append(QJsonObject{
                {"inline_data", QJsonObject{
                    {"mime_type", "image/jpeg"},
                    {"data", QString::fromLatin1(jpegB64)},
                }},
            });
        }
        const QJsonObject payload{
            {"contents", QJsonArray{QJsonObject{{"parts", parts}}}},
            {"generationConfig", QJsonObject{{"responseMimeType", "application/json"}}},
        };

        QNetworkReply *reply = m_nam.post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));
        connect(reply, &QNetworkReply::finished, this, [reply, fallback, defaultInbox, callback]() mutable {
            reply->deleteLater();
            if (reply->error() == QNetworkReply::NoError) {
                const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
                const QString text = root.value("candidates").toArray().first().toObject()
                                         .value("content").toObject()
                                         .value("parts").toArray().first().toObject()
                                         .value("text").toString();
                if (parseAiJson(text, &fallback, defaultInbox))
                    fallback.source = "gemini";
            }
            callback(fallback);
        });
        return;
    }

    QNetworkRequest req(QUrl("https://api.openai.com/v1/chat/completions"));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req.setRawHeader("Authorization", ("Bearer " + openaiKey).toUtf8());
    req.setTransferTimeout(20000);

    QJsonArray content;
    content.append(QJsonObject{{"type", "text"}, {"text", prompt}});
    if (!jpegB64.isEmpty()) {
        content.append(QJsonObject{
            {"type", "image_url"},
            {"image_url", QJsonObject{{"url", "data:image/jpeg;base64," + QString::fromLatin1(jpegB64)}}},
        });
    }
    const QJsonObject payload{
        {"model", "gpt-4o-mini"},
        {"response_format", QJsonObject{{"type", "json_object"}}},
        {"messages", QJsonArray{QJsonObject{{"role", "user"}, {"content", content}}}},
    };

    QNetworkReply *reply = m_nam.post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [reply, fallback, defaultInbox, callback]() mutable {
        reply->deleteLater();
        if (reply->error() == QNetworkReply::NoError) {
            const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
            const QString text = root.value("choices").toArray().first().toObject()
                                     .value("message").toObject()
                                     .value("content").toString();
            if (parseAiJson(text, &fallback, defaultInbox))
                fallback.source = "openai";
        }
        callback(fallback);
    });
}

QString DocControlClient::apiUrl(const QString &path) const {
    QString base = m_config.baseUrl;
    if (!base.endsWith("/api"))
        base += "/api";
    return base + path;
}

void DocControlClient::previewName(const QString &level1,
                                   const QString &level2,
                                   const QString &level3,
                                   const QString &level4,
                                   const QString &title,
                                   std::function<void(bool, const QString &, const QString &)> callback) {
    m_config = loadConfig();
    if (!m_config.isConfigured()) {
        callback(false, {}, "DocControl not configured");
        return;
    }

    QNetworkRequest req(QUrl(apiUrl(QString("/projects/%1/documents/preview").arg(m_config.projectId))));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req.setRawHeader("Accept", "application/json");
    req.setRawHeader("X-DocControl-Token", m_config.token.toUtf8());
    req.setTransferTimeout(15000);

    const QJsonObject payload{
        {"level1", level1.trimmed().toUpper()},
        {"level2", level2.trimmed().toUpper()},
        {"level3", level3.trimmed().toUpper()},
        {"level4", level4.trimmed().toUpper()},
        {"freeText", sanitizeTitle(title)},
        {"extension", "pdf"},
    };

    QNetworkReply *reply = m_nam.post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [reply, callback] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            callback(false, {}, reply->errorString());
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(reply->readAll()).object();
        const QString name = obj.value("fileName").toString(obj.value("filename").toString());
        if (name.isEmpty())
            callback(false, {}, "Preview response missing fileName");
        else
            callback(true, name, {});
    });
}

void DocControlClient::allocateName(const QString &level1,
                                    const QString &level2,
                                    const QString &level3,
                                    const QString &level4,
                                    const QString &title,
                                    std::function<void(bool, const QString &, const QString &)> callback) {
    m_config = loadConfig();
    if (!m_config.isConfigured()) {
        callback(false, {}, "DocControl not configured");
        return;
    }

    QNetworkRequest req(QUrl(apiUrl(QString("/projects/%1/documents").arg(m_config.projectId))));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req.setRawHeader("Accept", "application/json");
    req.setRawHeader("X-DocControl-Token", m_config.token.toUtf8());
    req.setTransferTimeout(15000);

    const QJsonObject payload{
        {"level1", level1.trimmed().toUpper()},
        {"level2", level2.trimmed().toUpper()},
        {"level3", level3.trimmed().toUpper()},
        {"level4", level4.trimmed().toUpper()},
        {"freeText", sanitizeTitle(title)},
        {"extension", "pdf"},
    };

    QNetworkReply *reply = m_nam.post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [reply, callback] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            callback(false, {}, reply->errorString());
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(reply->readAll()).object();
        const QString name = obj.value("fileName").toString(obj.value("filename").toString());
        if (name.isEmpty())
            callback(false, {}, "Allocation response missing fileName");
        else
            callback(true, name, {});
    });
}
