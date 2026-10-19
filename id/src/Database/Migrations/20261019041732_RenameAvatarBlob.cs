using Microsoft.EntityFrameworkCore.Migrations;

#nullable disable

namespace Binguschat.Id.Database.Migrations
{
    /// <inheritdoc />
    public partial class RenameAvatarBlob : Migration
    {
        /// <inheritdoc />
        protected override void Up(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.RenameColumn(
                name: "avatar_filename",
                table: "users",
                newName: "avatar_blob");
        }

        /// <inheritdoc />
        protected override void Down(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.RenameColumn(
                name: "avatar_blob",
                table: "users",
                newName: "avatar_filename");
        }
    }
}
