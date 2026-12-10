// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

// Before Qt's headers, whose keywords are macros.
#include <winrt/windows.data.xml.dom.h>
#include <winrt/windows.foundation.h>
#include <winrt/windows.ui.notifications.h>

#include "notifications.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QPointer>
#include <QRegularExpression>
#include <QSettings>
#include <QUrl>

namespace binguschat::ui {

namespace {

    namespace toasts = winrt::Windows::UI::Notifications;

    // A program without a package shows toasts under an application ID registered for the user.
    const QString APP_ID = QStringLiteral("Binguschat");
    const QString GROUP = QStringLiteral("messages");

    winrt::hstring text_of(const QString& text)
    {
        return { reinterpret_cast<const wchar_t*>(text.utf16()), static_cast<winrt::hstring::size_type>(text.size()) };
    }

    // XML text: escaped, and without the control characters XML cannot hold.
    QString xml_text(QString text)
    {
        static const QRegularExpression CONTROL { QStringLiteral("[\\x{0}-\\x{8}\\x{B}\\x{C}\\x{E}-\\x{1F}]") };
        return text.remove(CONTROL).toHtmlEscaped();
    }

    // A tag holds 64 characters at most; a key (an origin and a channel) can be longer.
    QString tag_of(const QString& key)
    {
        QByteArray hash = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256);
        return QString::fromLatin1(hash.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
    }

    class WindowsNotifier : public Notifier {
    public:
        explicit WindowsNotifier(QObject* parent)
            : Notifier { parent }
        {
            QSettings registration { QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\AppUserModelId\\") + APP_ID, QSettings::NativeFormat };
            registration.setValue(QStringLiteral("DisplayName"), QStringLiteral("Binguschat"));
            registration.sync();

            try {
                notifier_ = toasts::ToastNotificationManager::CreateToastNotifier(text_of(APP_ID));
            } catch (const winrt::hresult_error&) {
                notifier_ = nullptr;
            }
        }

        [[nodiscard]] bool available() const override
        {
            return notifier_ != nullptr;
        }

        void show(const QString& key, const DesktopNotification& notification) override
        {
            if (!notifier_) {
                return;
            }

            QString image;

            if (!notification.image.isEmpty()) {
                image = QStringLiteral(R"(<image placement="appLogoOverride" hint-crop="circle" src="%1"/>)")
                            .arg(xml_text(QUrl::fromLocalFile(notification.image).toString(QUrl::FullyEncoded)));
            }

            QString xml = QStringLiteral(R"(<toast><visual><binding template="ToastGeneric"><text>%1</text><text>%2</text>%3</binding></visual></toast>)")
                              .arg(xml_text(notification.summary), xml_text(notification.body), image);

            try {
                winrt::Windows::Data::Xml::Dom::XmlDocument document;
                document.LoadXml(text_of(xml));

                // The same tag replaces the channel's earlier toast.
                toasts::ToastNotification toast { document };
                toast.Tag(text_of(tag_of(key)));
                toast.Group(text_of(GROUP));

                // Raised on a thread of the system's.
                toast.Activated([self = QPointer { this }, key](const auto&, const auto&) {
                    if (QCoreApplication* app = QCoreApplication::instance()) {
                        QMetaObject::invokeMethod(
                            app,
                            [self, key] {
                                if (self) {
                                    emit self->activated(key);
                                }
                            },
                            Qt::QueuedConnection);
                    }
                });

                notifier_.Show(toast);
            } catch (const winrt::hresult_error&) {
                return;
            }
        }

        void close(const QString& key) override
        {
            if (!notifier_) {
                return;
            }

            try {
                toasts::ToastNotificationManager::History().Remove(text_of(tag_of(key)), text_of(GROUP), text_of(APP_ID));
            } catch (const winrt::hresult_error&) {
                return;
            }
        }

    private:
        toasts::ToastNotifier notifier_ { nullptr };
    };

} // namespace

std::unique_ptr<Notifier> make_windows_notifier(QObject* parent)
{
    return std::make_unique<WindowsNotifier>(parent);
}

} // namespace binguschat::ui
