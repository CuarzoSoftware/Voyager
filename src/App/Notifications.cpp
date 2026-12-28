#include <App/Notifications.h>
#include <App/App.h>
#include <App/BrowserWindow.h>
#include <App/Library.h>
#include <CZ/AK/Web/AKWebPlatform.h>
#include <CZ/Core/CZWeak.h>
#include <algorithm>
#include <cstring>

using namespace CZ;
using namespace VY;
using AKWebPlatform::Callback;

static Notifications *s_notifications { nullptr };

/// "https://example.org", empty if it has none.
static std::string OriginOf(const char *uri) noexcept
{
    if (!uri || !*uri)
        return {};

    WebKitSecurityOrigin *origin { webkit_security_origin_new_for_uri(uri) };
    char *text { webkit_security_origin_to_string(origin) };
    const std::string result { text ? text : "" };
    g_free(text);
    webkit_security_origin_unref(origin);
    return result;
}

/// The notification center reads a little markup in it.
static std::string Escaped(const std::string &text) noexcept
{
    char *escaped { g_markup_escape_text(text.c_str(), -1) };
    const std::string result { escaped };
    g_free(escaped);
    return result;
}

Notifications::Notifications(WebKitNetworkSession *session) noexcept : m_session(session), m_center(SVNotificationsClient::GetOrMake())
{
    s_notifications = this;
    WebKitWebContext *context { webkit_web_context_get_default() };

    g_signal_connect(context, "initialize-notification-permissions", Callback(+[](WebKitWebContext*, Notifications *self){ self->tellPermissions(); }), this);
    g_signal_connect(context, "show-notification", Callback(+[](WebKitWebContext*, WebKitNotification *notification, Notifications *self) -> gboolean {
        return self->show(notification, nullptr);
    }), this);

    // The service worker of a site, after its notification was clicked
    g_signal_connect(session, "open-window", Callback(+[](WebKitNetworkSession*, const char *uri, Notifications *self) -> WebKitWebView* {
        BrowserWindow *window { App::Active() };

        if (!window)
            return nullptr;

        AKWebView &view { window->newTab(uri) };
        window->activate(std::exchange(self->m_openToken, {}));
        return view.webView();
    }), this);

    if (!m_center)
        return;

    m_center->onActivationToken.subscribe(this, [this](UInt32 id, const std::string &token){
        if (Shown *shown { find(id) })
            shown->token = token;
    });
    m_center->onActionInvoked.subscribe(this, [this](UInt32 id, const std::string&){ clicked(id); });
    m_center->onClosed.subscribe(this, [this](UInt32 id, SVNotification::CloseReason){
        Shown *shown { find(id) };

        if (!shown)
            return;

        WebKitNotification *handle { WEBKIT_NOTIFICATION(g_object_ref(shown->handle)) };
        forget(handle);
        webkit_notification_close(handle); // The page is told
        g_object_unref(handle);
    });
}

Notifications::~Notifications() noexcept
{
    while (!m_shown.empty())
        forget(m_shown.back()->handle);

    g_signal_handlers_disconnect_by_data(webkit_web_context_get_default(), this);
    g_signal_handlers_disconnect_by_data(m_session, this);
    s_notifications = nullptr;
}

Notifications *Notifications::Get() noexcept { return s_notifications; }

bool Notifications::show(WebKitNotification *notification, WebKitWebView *web) noexcept
{
    if (!m_center)
        return false;

    const char *origin { webkit_notification_get_origin(notification) }, *title { webkit_notification_get_title(notification) }, *body { webkit_notification_get_body(notification) };
    const auto &shown { m_shown.emplace_back(std::make_unique<Shown>()) };
    shown->handle = WEBKIT_NOTIFICATION(g_object_ref(notification));
    shown->web = web;
    shown->origin = origin ? origin : "";

    if (web)
        g_object_add_weak_pointer(G_OBJECT(web), reinterpret_cast<gpointer*>(&shown->web));

    // By the page, or replaced by another one with its tag
    g_signal_connect(notification, "closed", Callback(+[](WebKitNotification *notification, Notifications *self){
        for (const auto &shown : self->m_shown)
            if (shown->handle == notification && shown->id)
                self->m_center->close(shown->id);

        self->forget(notification);
    }), this);

    // Which site it's from: the app is always Voyager
    SVNotification n;
    n.appName = "Voyager";
    n.appIcon = n.desktopEntry = "org.cuarzo.Voyager";
    n.summary = title ? title : "";
    n.body = Escaped(App::HostOf(shown->origin) + (body && *body ? "\n" + std::string(body) : ""));
    n.actions = { { "default", "Show" } };

    m_center->send(n, [weak = CZWeak<Notifications>(this), notification](UInt32 id){
        if (!weak || !id)
            return;

        for (const auto &shown : weak->m_shown)
            if (shown->handle == notification && !shown->id)
                return void(shown->id = id);

        weak->m_center->close(id); // Closed by the page meanwhile
    });
    return true;
}

Notifications::Shown *Notifications::find(UInt32 id) noexcept
{
    const auto it { std::find_if(m_shown.begin(), m_shown.end(), [id](const auto &shown){ return id && shown->id == id; }) };
    return it == m_shown.end() ? nullptr : it->get();
}

void Notifications::forget(WebKitNotification *handle) noexcept
{
    const auto it { std::find_if(m_shown.begin(), m_shown.end(), [handle](const auto &shown){ return shown->handle == handle; }) };

    if (it == m_shown.end())
        return;

    const std::unique_ptr<Shown> shown { std::move(*it) };
    m_shown.erase(it);

    if (shown->web)
        g_object_remove_weak_pointer(G_OBJECT(shown->web), reinterpret_cast<gpointer*>(&shown->web));

    g_signal_handlers_disconnect_by_data(handle, this);
    g_object_unref(handle);
}

void Notifications::clicked(UInt32 id) noexcept
{
    Shown *shown { find(id) };

    if (!shown)
        return;

    WebKitNotification *handle { WEBKIT_NOTIFICATION(g_object_ref(shown->handle)) };
    m_openToken = shown->token;

    // Its page, or another one of the site
    App::ShowPage(shown->web, shown->origin, shown->token);

    // Out of the notification center already. The site closes it when it wants
    forget(handle);
    webkit_notification_clicked(handle);
    g_object_unref(handle);
}

/* ------------------------------------- Permissions ------------------------------------- */

void Notifications::tellPermissions() noexcept
{
    GList *allowed { nullptr }, *denied { nullptr };

    for (const auto &[origin, may] : Library::Get()->notificationSites())
    {
        GList *&list { may ? allowed : denied };
        list = g_list_prepend(list, webkit_security_origin_new_for_uri(origin.c_str()));
    }

    webkit_web_context_initialize_notification_permissions(webkit_web_context_get_default(), allowed, denied);

    for (GList *list : { allowed, denied })
        g_list_free_full(list, [](gpointer origin){ webkit_security_origin_unref(static_cast<WebKitSecurityOrigin*>(origin)); });
}

bool Notifications::answer(WebKitPermissionRequest *request, WebKitWebView *web) noexcept
{
    const auto &sites { Library::Get()->notificationSites() };
    const auto it { sites.find(OriginOf(webkit_web_view_get_uri(web))) };

    if (it == sites.end())
        return false;

    it->second ? webkit_permission_request_allow(request) : webkit_permission_request_deny(request);
    return true;
}

void Notifications::allow(const std::string &uri, bool allowed) noexcept
{
    if (const std::string origin { OriginOf(uri.c_str()) }; !origin.empty())
        Library::Get()->setNotificationSite(origin, allowed);

    tellPermissions();
}

void Notifications::reset() noexcept
{
    Library::Get()->forgetNotificationSites();
    tellPermissions();
}

bool Notifications::query(WebKitPermissionStateQuery *query) noexcept
{
    if (strcmp(webkit_permission_state_query_get_name(query), "notifications"))
        return false;

    char *origin { webkit_security_origin_to_string(webkit_permission_state_query_get_security_origin(query)) };
    const auto &sites { Library::Get()->notificationSites() };
    const auto it { sites.find(origin ? origin : "") };
    g_free(origin);
    webkit_permission_state_query_finish(query, it == sites.end() ? WEBKIT_PERMISSION_STATE_PROMPT : it->second ? WEBKIT_PERMISSION_STATE_GRANTED : WEBKIT_PERMISSION_STATE_DENIED);
    return true;
}
