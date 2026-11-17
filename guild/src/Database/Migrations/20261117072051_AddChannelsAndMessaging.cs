using System;
using Microsoft.EntityFrameworkCore.Migrations;

#nullable disable

namespace Binguschat.Guild.Database.Migrations
{
    /// <inheritdoc />
    public partial class AddChannelsAndMessaging : Migration
    {
        /// <inheritdoc />
        protected override void Up(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.AddColumn<bool>(
                name: "manage_channels",
                table: "roles",
                type: "boolean",
                nullable: false,
                defaultValue: false);

            migrationBuilder.AddColumn<bool>(
                name: "manage_messages",
                table: "roles",
                type: "boolean",
                nullable: false,
                defaultValue: false);

            migrationBuilder.AddColumn<bool>(
                name: "read_history",
                table: "roles",
                type: "boolean",
                nullable: false,
                defaultValue: false);

            migrationBuilder.AddColumn<bool>(
                name: "send_messages",
                table: "roles",
                type: "boolean",
                nullable: false,
                defaultValue: false);

            migrationBuilder.AddColumn<bool>(
                name: "view_channel",
                table: "roles",
                type: "boolean",
                nullable: false,
                defaultValue: false);

            migrationBuilder.AddColumn<DateTimeOffset>(
                name: "deleted_at",
                table: "channels",
                type: "timestamp with time zone",
                nullable: true);

            migrationBuilder.AddColumn<int>(
                name: "slowmode_seconds",
                table: "channels",
                type: "integer",
                nullable: false,
                defaultValue: 0);

            migrationBuilder.AddColumn<Guid>(
                name: "target_channel_id",
                table: "audit_entries",
                type: "uuid",
                nullable: true);

            migrationBuilder.CreateTable(
                name: "channel_role_overrides",
                columns: table => new
                {
                    channel_id = table.Column<Guid>(type: "uuid", nullable: false),
                    role_id = table.Column<Guid>(type: "uuid", nullable: false),
                    view_channel = table.Column<bool>(type: "boolean", nullable: true),
                    read_history = table.Column<bool>(type: "boolean", nullable: true),
                    send_messages = table.Column<bool>(type: "boolean", nullable: true),
                    manage_messages = table.Column<bool>(type: "boolean", nullable: true)
                },
                constraints: table =>
                {
                    table.PrimaryKey("pk_channel_role_overrides", x => new { x.channel_id, x.role_id });
                    table.ForeignKey(
                        name: "fk_channel_role_overrides_channels_channel_id",
                        column: x => x.channel_id,
                        principalTable: "channels",
                        principalColumn: "id",
                        onDelete: ReferentialAction.Cascade);
                    table.ForeignKey(
                        name: "fk_channel_role_overrides_roles_role_id",
                        column: x => x.role_id,
                        principalTable: "roles",
                        principalColumn: "id",
                        onDelete: ReferentialAction.Cascade);
                });

            migrationBuilder.CreateIndex(
                name: "ix_messages_author_member_id_created_at",
                table: "messages",
                columns: new[] { "author_member_id", "created_at" });

            migrationBuilder.CreateIndex(
                name: "ix_channel_role_overrides_role_id",
                table: "channel_role_overrides",
                column: "role_id");

            // Existing guilds: everyone can see, read and send in channels by default, as in new guilds.
            migrationBuilder.Sql("UPDATE roles SET view_channel = true, read_history = true, send_messages = true WHERE position = 0;");
        }

        /// <inheritdoc />
        protected override void Down(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.DropTable(
                name: "channel_role_overrides");

            migrationBuilder.DropIndex(
                name: "ix_messages_author_member_id_created_at",
                table: "messages");

            migrationBuilder.DropColumn(
                name: "manage_channels",
                table: "roles");

            migrationBuilder.DropColumn(
                name: "manage_messages",
                table: "roles");

            migrationBuilder.DropColumn(
                name: "read_history",
                table: "roles");

            migrationBuilder.DropColumn(
                name: "send_messages",
                table: "roles");

            migrationBuilder.DropColumn(
                name: "view_channel",
                table: "roles");

            migrationBuilder.DropColumn(
                name: "deleted_at",
                table: "channels");

            migrationBuilder.DropColumn(
                name: "slowmode_seconds",
                table: "channels");

            migrationBuilder.DropColumn(
                name: "target_channel_id",
                table: "audit_entries");
        }
    }
}
