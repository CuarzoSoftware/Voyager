#include <App/LoginSaver.h>
#include <App/App.h>
#include <App/BrowserWindow.h>
#include <App/Library.h>
#include <App/LoginPanel.h>
#include <PasswordMessages.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/Core/CZTimer.h>
#include <CZ/Marco/Roles/MDialog.h>
#include <algorithm>
#include <cstring>

using namespace CZ;
using namespace VY;
using Status = SVPasswords::Status;

static constexpr gint64 MaxAge { 5 * G_TIME_SPAN_MINUTE };
static constexpr UInt32 SettleTime { 800 }; // For the page's scripts to show its fields, or to go on to another page
static constexpr UInt32 BusyTime { 1000 };

static void Wipe(std::string &text) noexcept
{
    explicit_bzero(text.data(), text.size());
    text.clear();
}

void LoginSaver::forget() noexcept
{
    m_web = nullptr;
    m_number++;
    m_moved = false;
    Wipe(m_password);
    m_origin.clear();
    m_username.clear();
    m_field.clear();
}

/* ------------------------------------------ Page ------------------------------------------ */

bool LoginSaver::messageReceived(WebKitWebView *web, WebKitUserMessage *message) noexcept
{
    const std::string name { webkit_user_message_get_name(message) };
    GVariant *parameters { webkit_user_message_get_parameters(message) };
    const auto is { [&](const char *wanted, const char *type){
        return name == wanted && parameters && g_variant_is_of_type(parameters, G_VARIANT_TYPE(type));
    } };

    if (is(PasswordMessages::Result, PasswordMessages::ResultType))
    {
        gboolean ok;
        g_variant_get(parameters, PasswordMessages::ResultType, &ok);

        if (web == m_web && !m_password.empty())
            ok ? worked() : forget();

        return true;
    }

    if (!is(PasswordMessages::Sent, PasswordMessages::SentType))
        return false;

    const char *origin, *username, *password, *field;
    g_variant_get(parameters, "(&s&s&s&s)", &origin, &username, &password, &field);
    const std::string site { LoginPanel::OriginOf(web) };

    // The page's process doesn't decide the site, it must only agree
    if (site.empty() || site != origin || !Library::Get()->settings().savePasswords || Library::Get()->neverSavesPasswords(site))
        return true;

    const gint64 now { g_get_monotonic_time() };

    if (!*password)
    {
        m_nameOrigin = site;
        m_name = username;
        m_nameTime = now;
        return true;
    }

    forget();
    m_web = web;
    m_origin = site;
    m_username = username;
    m_password = password;
    m_field = field;
    m_time = now;

    if (m_username.empty() && m_nameOrigin == site && now - m_nameTime < MaxAge)
        m_username = m_name;

    return true;
}

void LoginSaver::loadChanged(WebKitWebView *web, WebKitLoadEvent event) noexcept
{
    if (web != m_web || m_password.empty())
        return;

    if (event == WEBKIT_LOAD_COMMITTED)
    {
        m_moved = true;
        m_number++;
    }

    // The document that sent it could have been loading still
    if (event != WEBKIT_LOAD_FINISHED || !m_moved)
        return;

    CZTimer::OneShot(SettleTime, [this, alive = std::weak_ptr(m_alive), number = m_number](CZTimer*){
        if (alive.expired() || number != m_number || !m_web)
            return;

        webkit_web_view_send_message_to_page(m_web, webkit_user_message_new(PasswordMessages::Check,
            g_variant_new(PasswordMessages::CheckType, m_origin.c_str(), m_field.c_str())), nullptr, nullptr, nullptr);
    });
}

void LoginSaver::pageClosed(WebKitWebView *web, bool byItself) noexcept
{
    if (web != m_web || m_password.empty())
        return;

    if (byItself)
        worked();
    else
        forget();
}

/* ------------------------------------------ Save ------------------------------------------ */

void LoginSaver::worked() noexcept
{
    m_web = nullptr;
    m_number++;

    if (g_get_monotonic_time() - m_time > MaxAge)
        return forget();

    if (!m_passwords)
        m_passwords = SVPasswords::GetOrMake();

    const auto current { [this, alive = std::weak_ptr(m_alive), number = m_number]{ return !alive.expired() && number == m_number; } };

    m_passwords->find(m_origin, [this, current](Status status, const std::vector<SVLogin> &logins){
        if (!current())
            return;

        // Nothing to save it in, or locked: they can't be compared
        if (status != Status::Ok)
            return status == Status::Locked ? offer(false) : forget();

        auto saved { std::find_if(logins.begin(), logins.end(), [this](const SVLogin &login){ return login.username == m_username; }) };

        // A form to change it, that doesn't say whose it is
        if (saved == logins.end() && m_username.empty() && logins.size() == 1)
            saved = logins.begin();

        if (saved == logins.end())
            return offer(false);

        m_username = saved->username;
        m_passwords->password(*saved, [this, current](Status, const std::optional<std::string> &password){
            if (!current())
                return;

            if (password && *password == m_password)
                forget();
            else
                offer(true);
        });
    });
}

void LoginSaver::offer(bool update) noexcept
{
    const auto alive { std::weak_ptr(m_alive) };

    // It'd replace what the page is asking
    if (m_window.dialog() && m_window.dialog()->mapped())
    {
        CZTimer::OneShot(BusyTime, [this, alive, update, number = m_number](CZTimer*){
            if (alive.expired() || number != m_number)
                return;

            if (g_get_monotonic_time() - m_time > MaxAge)
                forget();
            else
                offer(update);
        });
        return;
    }

    // The dialog is kept by the window until the next one, so it only has the password through this
    const std::shared_ptr<std::string> password { new std::string(m_password), [](std::string *text){ Wipe(*text); delete text; } };
    const std::string origin { m_origin }, username { m_username }, host { App::HostOf(m_origin) }, site { host.empty() ? m_origin : host };
    forget();

    const std::string whose { username.empty() ? "" : " for “" + username + "”" };
    const std::string title { update ? "Update the password" + whose + "?" : "Save the password" + whose + "?" };
    const std::string message { update ? "The one saved for " + site + " is another one." : "Voyager will fill it in when you log in to " + site + " again. It’s kept encrypted, in your keyring." };
    std::vector<std::string> buttons { "Not Now", update ? "Update Password" : "Save Password" };

    if (!update)
        buttons.insert(buttons.begin() + 1, "Never for This Website");

    m_window.ask(title, message, buttons, [this, alive, origin, username, password, last = buttons.size() - 1](size_t button){
        if (!alive.expired() && button == last)
            save(origin, username, *password);
        else if (button == 1 && button != last)
            Library::Get()->setNeverSavesPasswords(origin);

        Wipe(*password);
    });
    m_window.dialog()->setIcon("key", AKTheme::SystemGray);
}

void LoginSaver::save(const std::string &origin, const std::string &username, const std::string &password) noexcept
{
    m_passwords->save(origin, username, password, [this, alive = std::weak_ptr(m_alive)](Status status){
        if (!alive.expired() && status != Status::Ok && status != Status::Dismissed)
            m_window.tell("The password wasn’t saved", status == Status::Unavailable ? "There’s no keyring to save it in. Install one, like GNOME Keyring." : "The keyring didn’t accept it.");
    });
}
