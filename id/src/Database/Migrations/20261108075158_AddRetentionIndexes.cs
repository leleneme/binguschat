// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Microsoft.EntityFrameworkCore.Migrations;

#nullable disable

namespace Binguschat.Id.Database.Migrations
{
    /// <inheritdoc />
    public partial class AddRetentionIndexes : Migration
    {
        /// <inheritdoc />
        protected override void Up(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.CreateIndex(
                name: "ix_users_state_activation_pending_updated_at",
                table: "users",
                columns: new[] { "state", "activation_pending", "updated_at" });

            migrationBuilder.CreateIndex(
                name: "ix_reserved_usernames_reserved_at",
                table: "reserved_usernames",
                column: "reserved_at");

            migrationBuilder.CreateIndex(
                name: "ix_invites_expires_at",
                table: "invites",
                column: "expires_at");

            migrationBuilder.CreateIndex(
                name: "ix_email_verifications_expires_at",
                table: "email_verifications",
                column: "expires_at");

            migrationBuilder.CreateIndex(
                name: "ix_email_changes_expires_at",
                table: "email_changes",
                column: "expires_at");

            migrationBuilder.CreateIndex(
                name: "ix_account_tokens_expires_at",
                table: "account_tokens",
                column: "expires_at");
        }

        /// <inheritdoc />
        protected override void Down(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.DropIndex(
                name: "ix_users_state_activation_pending_updated_at",
                table: "users");

            migrationBuilder.DropIndex(
                name: "ix_reserved_usernames_reserved_at",
                table: "reserved_usernames");

            migrationBuilder.DropIndex(
                name: "ix_invites_expires_at",
                table: "invites");

            migrationBuilder.DropIndex(
                name: "ix_email_verifications_expires_at",
                table: "email_verifications");

            migrationBuilder.DropIndex(
                name: "ix_email_changes_expires_at",
                table: "email_changes");

            migrationBuilder.DropIndex(
                name: "ix_account_tokens_expires_at",
                table: "account_tokens");
        }
    }
}
