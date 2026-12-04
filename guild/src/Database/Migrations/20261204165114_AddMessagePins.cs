using System;
using Microsoft.EntityFrameworkCore.Migrations;

#nullable disable

namespace Binguschat.Guild.Database.Migrations
{
    /// <inheritdoc />
    public partial class AddMessagePins : Migration
    {
        /// <inheritdoc />
        protected override void Up(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.AddColumn<string>(
                name: "data",
                table: "messages",
                type: "jsonb",
                nullable: true);

            migrationBuilder.AddColumn<string>(
                name: "kind",
                table: "messages",
                type: "character varying(32)",
                maxLength: 32,
                nullable: false,
                defaultValue: "default");

            migrationBuilder.CreateTable(
                name: "message_pins",
                columns: table => new
                {
                    message_id = table.Column<Guid>(type: "uuid", nullable: false),
                    channel_id = table.Column<Guid>(type: "uuid", nullable: false),
                    pinned_by_member_id = table.Column<Guid>(type: "uuid", nullable: false),
                    sequence = table.Column<long>(type: "bigint", nullable: false),
                    pinned_at = table.Column<DateTimeOffset>(type: "timestamp with time zone", nullable: false)
                },
                constraints: table =>
                {
                    table.PrimaryKey("pk_message_pins", x => x.message_id);
                    table.ForeignKey(
                        name: "fk_message_pins_members_pinned_by_member_id",
                        column: x => x.pinned_by_member_id,
                        principalTable: "members",
                        principalColumn: "id",
                        onDelete: ReferentialAction.Restrict);
                    table.ForeignKey(
                        name: "fk_message_pins_messages_message_id",
                        column: x => x.message_id,
                        principalTable: "messages",
                        principalColumn: "id",
                        onDelete: ReferentialAction.Cascade);
                });

            migrationBuilder.CreateIndex(
                name: "ix_message_pins_channel_id_sequence",
                table: "message_pins",
                columns: new[] { "channel_id", "sequence" },
                unique: true);

            migrationBuilder.CreateIndex(
                name: "ix_message_pins_pinned_by_member_id",
                table: "message_pins",
                column: "pinned_by_member_id");
        }

        /// <inheritdoc />
        protected override void Down(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.DropTable(
                name: "message_pins");

            migrationBuilder.DropColumn(
                name: "data",
                table: "messages");

            migrationBuilder.DropColumn(
                name: "kind",
                table: "messages");
        }
    }
}
