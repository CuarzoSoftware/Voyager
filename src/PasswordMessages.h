#ifndef VY_PASSWORDMESSAGES_H
#define VY_PASSWORDMESSAGES_H

/// What Voyager and its extension, inside the process of each page, tell each other to fill and save the logins. The page's process
/// only gets a password once the user chooses it, and never decides which site it's of.
namespace VY::PasswordMessages
{
    /// To Voyager: the user clicked a field of a login. (field, x, y, width, height, whether there's a password to fill):
    /// the position is in the page's coordinates.
    inline constexpr const char *Field { "voyager-login-field" }, *FieldType { "(tddddb)" };

    /// To Voyager: the last field isn't being used anymore. No parameters.
    inline constexpr const char *Left { "voyager-login-left" };

    /// To the extension: fill the login of that field. (field, the origin it's for, user name, password).
    inline constexpr const char *Fill { "voyager-login-fill" }, *FillType { "(tsss)" };

    /// To Voyager: the user sent a login they typed. (origin, user name, password, name of the password's field): only the
    /// user name, if the site asks for it first.
    inline constexpr const char *Sent { "voyager-login-sent" }, *SentType { "(ssss)" };

    /// To Voyager: whether the last one sent seems to have worked.
    inline constexpr const char *Result { "voyager-login-result" }, *ResultType { "(b)" };

    /// To the extension: tell the Result, of a login sent by a previous document. (its origin, name of the password's field).
    inline constexpr const char *Check { "voyager-login-check" }, *CheckType { "(ss)" };
}

#endif // VY_PASSWORDMESSAGES_H
