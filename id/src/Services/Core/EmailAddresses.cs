using MimeKit;

namespace Binguschat.Id.Services.Core;

public static class EmailAddresses
{
    public static bool IsValid(string? value)
    {
        if (value is not { Length: > 0 and <= 254 } || value.Any(character => character < 32 || character >= 127))
        {
            return false;
        }

        if (!MailboxAddress.TryParse(value, out var mailbox))
        {
            return false;
        }

        return string.IsNullOrEmpty(mailbox.Name) && mailbox.Address == value && value.Contains('@');
    }
}
