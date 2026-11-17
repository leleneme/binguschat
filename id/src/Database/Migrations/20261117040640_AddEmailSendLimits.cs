using System;
using Microsoft.EntityFrameworkCore.Migrations;

#nullable disable

namespace Binguschat.Id.Database.Migrations
{
    /// <inheritdoc />
    public partial class AddEmailSendLimits : Migration
    {
        /// <inheritdoc />
        protected override void Up(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.CreateTable(
                name: "email_send_limits",
                columns: table => new
                {
                    user_id = table.Column<Guid>(type: "uuid", nullable: false),
                    purpose = table.Column<string>(type: "character varying(32)", maxLength: 32, nullable: false),
                    next_send_at = table.Column<DateTimeOffset>(type: "timestamp with time zone", nullable: false),
                    window_started_at = table.Column<DateTimeOffset>(type: "timestamp with time zone", nullable: false),
                    send_count = table.Column<int>(type: "integer", nullable: false)
                },
                constraints: table =>
                {
                    table.PrimaryKey("pk_email_send_limits", x => new { x.user_id, x.purpose });
                    table.ForeignKey(
                        name: "fk_email_send_limits_users_user_id",
                        column: x => x.user_id,
                        principalTable: "users",
                        principalColumn: "id",
                        onDelete: ReferentialAction.Cascade);
                });

            migrationBuilder.CreateIndex(
                name: "ix_email_send_limits_window_started_at",
                table: "email_send_limits",
                column: "window_started_at");

            // Carry existing verification cooldowns and hourly budgets over before dropping their columns.
            migrationBuilder.Sql("""
                INSERT INTO email_send_limits (user_id, purpose, next_send_at, window_started_at, send_count)
                SELECT user_id, 'verification', next_send_at, send_window_started_at, send_count
                FROM email_verifications;
                """);

            migrationBuilder.DropColumn(
                name: "next_send_at",
                table: "email_verifications");

            migrationBuilder.DropColumn(
                name: "send_count",
                table: "email_verifications");

            migrationBuilder.DropColumn(
                name: "send_window_started_at",
                table: "email_verifications");
        }

        /// <inheritdoc />
        protected override void Down(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.DropTable(
                name: "email_send_limits");

            migrationBuilder.AddColumn<DateTimeOffset>(
                name: "next_send_at",
                table: "email_verifications",
                type: "timestamp with time zone",
                nullable: false,
                defaultValue: new DateTimeOffset(new DateTime(1, 1, 1, 0, 0, 0, 0, DateTimeKind.Unspecified), new TimeSpan(0, 0, 0, 0, 0)));

            migrationBuilder.AddColumn<int>(
                name: "send_count",
                table: "email_verifications",
                type: "integer",
                nullable: false,
                defaultValue: 0);

            migrationBuilder.AddColumn<DateTimeOffset>(
                name: "send_window_started_at",
                table: "email_verifications",
                type: "timestamp with time zone",
                nullable: false,
                defaultValue: new DateTimeOffset(new DateTime(1, 1, 1, 0, 0, 0, 0, DateTimeKind.Unspecified), new TimeSpan(0, 0, 0, 0, 0)));
        }
    }
}
