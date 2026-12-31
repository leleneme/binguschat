// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "settings_dialog.hpp"
#include "settings_common.hpp"

namespace binguschat::ui {

bool SettingsDialog::can_end_session() const noexcept
{
    return selected_session_ >= 0 && end_request_ == 0;
}

void SettingsDialog::select_session(int row)
{
    selected_session_ = row;
    emit sessions_changed();
}

void SettingsDialog::refresh_sessions()
{
    load_sessions();
}

void SettingsDialog::load_sessions()
{
    sessions_status_.clear();
    sessions_request_ = bridge_.list_sessions();
    emit sessions_changed();
}

void SettingsDialog::show_sessions(const QList<IdSessionRow>& sessions)
{
    sessions_ = sessions;
    session_rows_.clear();

    for (const IdSessionRow& session : sessions) {
        QString name = session.current ? qtTrId("devices.this_device") : qtTrId("devices.device_number").arg(session.id.left(8));

        session_rows_.append(QVariantMap {
            { QStringLiteral("name"), name },
            { QStringLiteral("created"), date_text(session.created_at) },
            { QStringLiteral("active"), date_text(session.last_activity_at) },
            { QStringLiteral("expires"), date_text(session.expires_at) },
            { QStringLiteral("current"), session.current },
        });
    }

    selected_session_ = -1;
    emit sessions_changed();
}

void SettingsDialog::end_session()
{
    if (selected_session_ < 0 || selected_session_ >= sessions_.size() || end_request_ != 0) {
        return;
    }

    const IdSessionRow& session = sessions_[selected_session_];

    // Ending this device's own session is the same as Log Out.
    if (session.current) {
        confirm_sign_out();
        return;
    }

    end_request_ = bridge_.revoke_session(session.id);
    emit sessions_changed();
}

} // namespace binguschat::ui
