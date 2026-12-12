using Microsoft.EntityFrameworkCore.Migrations;

#nullable disable

namespace Binguschat.Guild.Database.Migrations
{
    /// <inheritdoc />
    public partial class AddGuildIcon : Migration
    {
        /// <inheritdoc />
        protected override void Up(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.AddColumn<string>(
                name: "icon_hash",
                table: "guild_settings",
                type: "character varying(64)",
                maxLength: 64,
                nullable: true);
        }

        /// <inheritdoc />
        protected override void Down(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.DropColumn(
                name: "icon_hash",
                table: "guild_settings");
        }
    }
}
