// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "strings.hpp"

#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTranslator>

namespace binguschat::ui {

namespace {

    class Strings : public QTranslator {
    public:
        Strings(const QString& path, QObject* parent)
            : QTranslator { parent }
        {
            QFile file { path };

            if (!file.open(QIODevice::ReadOnly)) {
                qCritical("Cannot open the texts in %s", qUtf8Printable(path));
                return;
            }

            QJsonParseError error;
            const QJsonObject groups = QJsonDocument::fromJson(file.readAll(), &error).object();

            if (error.error != QJsonParseError::NoError) {
                qCritical("Cannot read the texts in %s: %s", qUtf8Printable(path), qUtf8Printable(error.errorString()));
                return;
            }

            for (auto group = groups.begin(); group != groups.end(); ++group) {
                const QJsonObject texts = group->toObject();

                for (auto text = texts.begin(); text != texts.end(); ++text) {
                    add((group.key() + u'.' + text.key()).toLatin1(), *text);
                }
            }
        }

        [[nodiscard]] bool isEmpty() const override
        {
            return texts_.isEmpty();
        }

        [[nodiscard]] QString translate(const char* context, const char* id, const char*, int count) const override
        {
            // Qt's own texts have a context; ours have only an ID.
            if (id == nullptr || (context != nullptr && *context != '\0')) {
                return { };
            }

            auto found = texts_.constFind(QByteArray::fromRawData(id, static_cast<qsizetype>(qstrlen(id))));

            if (found == texts_.constEnd()) {
                qWarning("No text for \"%s\"", id);
                return { };
            }

            return count == 1 && !found->one.isNull() ? found->one : found->other;
        }

    private:
        struct Text {
            // Null for texts without a count.
            QString one;
            QString other;
        };

        void add(QByteArray id, const QJsonValue& value)
        {
            if (value.isObject()) {
                texts_.insert(std::move(id), Text { value[u"one"].toString(), value[u"other"].toString() });
            } else {
                texts_.insert(std::move(id), Text { { }, value.toString() });
            }
        }

        QHash<QByteArray, Text> texts_;
    };

} // namespace

void install_strings()
{
    auto* strings = new Strings { QStringLiteral(":/strings/en.json"), QCoreApplication::instance() };
    QCoreApplication::installTranslator(strings);
}

} // namespace binguschat::ui
