using Microsoft.EntityFrameworkCore.Migrations;

#nullable disable

namespace Binguschat.Guild.Database.Migrations
{
    /// <inheritdoc />
    public partial class AddVoicePermissions : Migration
    {
        /// <inheritdoc />
        protected override void Up(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.AddColumn<bool>(
                name: "connect",
                table: "roles",
                type: "boolean",
                nullable: false,
                defaultValue: false);

            migrationBuilder.AddColumn<bool>(
                name: "moderate_voice",
                table: "roles",
                type: "boolean",
                nullable: false,
                defaultValue: false);

            migrationBuilder.AddColumn<bool>(
                name: "speak",
                table: "roles",
                type: "boolean",
                nullable: false,
                defaultValue: false);

            migrationBuilder.AddColumn<bool>(
                name: "stream",
                table: "roles",
                type: "boolean",
                nullable: false,
                defaultValue: false);

            migrationBuilder.AddColumn<bool>(
                name: "video",
                table: "roles",
                type: "boolean",
                nullable: false,
                defaultValue: false);

            migrationBuilder.AddColumn<bool>(
                name: "connect",
                table: "channel_role_overrides",
                type: "boolean",
                nullable: true);

            migrationBuilder.AddColumn<bool>(
                name: "speak",
                table: "channel_role_overrides",
                type: "boolean",
                nullable: true);

            migrationBuilder.AddColumn<bool>(
                name: "stream",
                table: "channel_role_overrides",
                type: "boolean",
                nullable: true);

            migrationBuilder.AddColumn<bool>(
                name: "video",
                table: "channel_role_overrides",
                type: "boolean",
                nullable: true);

            // Existing roles get connect and speak, as new roles do.
            migrationBuilder.Sql("UPDATE roles SET connect = true, speak = true;");
        }

        /// <inheritdoc />
        protected override void Down(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.DropColumn(
                name: "connect",
                table: "roles");

            migrationBuilder.DropColumn(
                name: "moderate_voice",
                table: "roles");

            migrationBuilder.DropColumn(
                name: "speak",
                table: "roles");

            migrationBuilder.DropColumn(
                name: "stream",
                table: "roles");

            migrationBuilder.DropColumn(
                name: "video",
                table: "roles");

            migrationBuilder.DropColumn(
                name: "connect",
                table: "channel_role_overrides");

            migrationBuilder.DropColumn(
                name: "speak",
                table: "channel_role_overrides");

            migrationBuilder.DropColumn(
                name: "stream",
                table: "channel_role_overrides");

            migrationBuilder.DropColumn(
                name: "video",
                table: "channel_role_overrides");
        }
    }
}
