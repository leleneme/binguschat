using System;
using Microsoft.EntityFrameworkCore.Migrations;

#nullable disable

namespace Binguschat.Guild.Database.Migrations
{
    /// <inheritdoc />
    public partial class AddRolesAndMembership : Migration
    {
        /// <inheritdoc />
        protected override void Up(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.AddColumn<string>(
                name: "membership_mode",
                table: "guild_settings",
                type: "character varying(16)",
                maxLength: 16,
                nullable: false,
                defaultValue: "invite_only");

            migrationBuilder.AddColumn<Guid>(
                name: "target_role_id",
                table: "audit_entries",
                type: "uuid",
                nullable: true);

            migrationBuilder.CreateTable(
                name: "roles",
                columns: table => new
                {
                    id = table.Column<Guid>(type: "uuid", nullable: false),
                    name = table.Column<string>(type: "character varying(100)", maxLength: 100, nullable: false),
                    color = table.Column<int>(type: "integer", nullable: false),
                    position = table.Column<int>(type: "integer", nullable: false),
                    manage_guild = table.Column<bool>(type: "boolean", nullable: false),
                    manage_roles = table.Column<bool>(type: "boolean", nullable: false),
                    manage_invites = table.Column<bool>(type: "boolean", nullable: false),
                    kick_members = table.Column<bool>(type: "boolean", nullable: false),
                    ban_members = table.Column<bool>(type: "boolean", nullable: false),
                    created_at = table.Column<DateTimeOffset>(type: "timestamp with time zone", nullable: false),
                    updated_at = table.Column<DateTimeOffset>(type: "timestamp with time zone", nullable: false)
                },
                constraints: table =>
                {
                    table.PrimaryKey("pk_roles", x => x.id);
                });

            migrationBuilder.CreateTable(
                name: "member_roles",
                columns: table => new
                {
                    member_id = table.Column<Guid>(type: "uuid", nullable: false),
                    role_id = table.Column<Guid>(type: "uuid", nullable: false)
                },
                constraints: table =>
                {
                    table.PrimaryKey("pk_member_roles", x => new { x.member_id, x.role_id });
                    table.ForeignKey(
                        name: "fk_member_roles_members_member_id",
                        column: x => x.member_id,
                        principalTable: "members",
                        principalColumn: "id",
                        onDelete: ReferentialAction.Restrict);
                    table.ForeignKey(
                        name: "fk_member_roles_roles_role_id",
                        column: x => x.role_id,
                        principalTable: "roles",
                        principalColumn: "id",
                        onDelete: ReferentialAction.Cascade);
                });

            migrationBuilder.CreateIndex(
                name: "ix_member_roles_role_id",
                table: "member_roles",
                column: "role_id");

            migrationBuilder.CreateIndex(
                name: "ix_roles_position",
                table: "roles",
                column: "position",
                unique: true);

            // Existing guilds get their everyone role, which shares the guild's ID and has no permissions.
            migrationBuilder.Sql("""
                INSERT INTO roles (id, name, color, position, manage_guild, manage_roles, manage_invites,
                    kick_members, ban_members, created_at, updated_at)
                SELECT guild_id, 'everyone', 0, 0, false, false, false, false, false, now(), now()
                FROM guild_settings;
                """);
        }

        /// <inheritdoc />
        protected override void Down(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.DropTable(
                name: "member_roles");

            migrationBuilder.DropTable(
                name: "roles");

            migrationBuilder.DropColumn(
                name: "membership_mode",
                table: "guild_settings");

            migrationBuilder.DropColumn(
                name: "target_role_id",
                table: "audit_entries");
        }
    }
}
