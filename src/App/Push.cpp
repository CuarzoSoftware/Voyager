#include <App/Push.h>
#include <App/App.h>
#include <App/Library.h>
#include <App/Notifications.h>
#include <PushBus.h>
#include <CZ/AK/Web/AKWebPlatform.h>
#include <CZ/Core/CZWeak.h>
#include <CZ/Marco/MApp.h>
#include <cstring>
#include <memory>

using namespace CZ;
using namespace VY;
using AKWebPlatform::Callback;

static Push *s_push { nullptr };

static constexpr int ReplyMs { 30000 };         // Longer than the task's own limit
static constexpr UInt32 IdleMs { 20000 };       // The sites may still be doing something
static constexpr UInt32 ShownMs { 3 * 60000 };  // To click a notification, handled by its site. Later its site is opened

/// Of this computer's user only: no service is started to answer.
static constexpr GDBusCallFlags Flags { G_DBUS_CALL_FLAGS_NO_AUTO_START };

Push::Push(WebKitNetworkSession *session) noexcept : m_session(session), m_bus(g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr))
{
    s_push = this;
    g_signal_connect(session, "push-request", Callback(+[](WebKitNetworkSession*, WebKitPushRequest *request, Push *self){ self->request(request); }), this);

    m_idle.setCallback([this](CZTimer*){
        if (!App::Active() && m_delivering == 0)
            MApp::Get()->exit();
    });

    if (m_bus)
        m_arrived = g_dbus_connection_signal_subscribe(m_bus, PushBus::Name, PushBus::Name, "Arrived", PushBus::Path, nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
            [](GDBusConnection*, const char*, const char*, const char*, const char*, GVariant*, gpointer self){ static_cast<Push*>(self)->deliver(); }, this, nullptr);
}

Push::~Push() noexcept
{
    g_signal_handlers_disconnect_by_data(m_session, this);

    if (m_bus)
    {
        g_dbus_connection_signal_unsubscribe(m_bus, m_arrived);
        g_dbus_connection_flush_sync(m_bus, nullptr, nullptr);
        g_object_unref(m_bus);
    }

    s_push = nullptr;
}

Push *Push::Get() noexcept { return s_push; }

void Push::call(const char *method, GVariant *parameters, GAsyncReadyCallback done, gpointer data) noexcept
{
    g_dbus_connection_call(m_bus, PushBus::Name, PushBus::Path, PushBus::Name, method, parameters, nullptr, Flags, ReplyMs, nullptr, done, data);
}

void Push::request(WebKitPushRequest *request) noexcept
{
    const char *scope { webkit_push_request_get_scope(request) };
    const auto type { webkit_push_request_get_request_type(request) };

    if (!m_bus)
        return;

    if (type == WEBKIT_PUSH_REQUEST_SUBSCRIBE && !Notifications::MayShow(scope))
        return webkit_push_request_fail(request, "The user doesn't allow it");

    const char *method { type == WEBKIT_PUSH_REQUEST_SUBSCRIBE ? "Subscribe" : type == WEBKIT_PUSH_REQUEST_UNSUBSCRIBE ? "Unsubscribe" : "GetSubscription" };
    GVariant *parameters { type == WEBKIT_PUSH_REQUEST_SUBSCRIBE ? g_variant_new("(ss)", scope, webkit_push_request_get_application_server_key(request)) : g_variant_new("(s)", scope) };

    call(method, parameters, [](GObject *bus, GAsyncResult *result, gpointer data){
        const std::unique_ptr<WebKitPushRequest, decltype(&webkit_push_request_unref)> request { static_cast<WebKitPushRequest*>(data), webkit_push_request_unref };
        GError *error { nullptr };
        GVariant *reply { g_dbus_connection_call_finish(G_DBUS_CONNECTION(bus), result, &error) };

        if (!reply)
        {
            // Without the task there are no subscriptions
            if (webkit_push_request_get_request_type(request.get()) == WEBKIT_PUSH_REQUEST_SUBSCRIBE)
            {
                g_dbus_error_strip_remote_error(error);
                g_warning("Push: %s", error->message);
                webkit_push_request_fail(request.get(), "The push service isn't available");
            }
            else
                webkit_push_request_finish(request.get(), nullptr, nullptr, nullptr, nullptr);

            g_error_free(error);
            return;
        }

        const char *endpoint { nullptr }, *key { nullptr }, *p256dh { nullptr }, *auth { nullptr };

        if (g_variant_is_of_type(reply, G_VARIANT_TYPE("(ssss)")))
            g_variant_get(reply, "(&s&s&s&s)", &endpoint, &key, &p256dh, &auth);
        else if (g_variant_is_of_type(reply, G_VARIANT_TYPE("(b)")))
        {
            // Only whether there was one
            gboolean removed { FALSE };
            g_variant_get(reply, "(b)", &removed);
            endpoint = key = p256dh = auth = removed ? "ended" : "";
        }

        webkit_push_request_finish(request.get(), endpoint && *endpoint ? endpoint : nullptr, key, p256dh, auth);
        g_variant_unref(reply);
    }, webkit_push_request_ref(request));
}

void Push::deliver() noexcept
{
    if (!m_bus)
        return;

    call("TakeMessages", nullptr, [](GObject *bus, GAsyncResult *result, gpointer data){
        const std::unique_ptr<CZWeak<Push>> self { static_cast<CZWeak<Push>*>(data) };
        GVariant *reply { g_dbus_connection_call_finish(G_DBUS_CONNECTION(bus), result, nullptr) };

        if (!reply)
            return;

        if (*self && g_variant_is_of_type(reply, G_VARIANT_TYPE("(a(ssbay))")))
        {
            Push &push { **self };
            GVariantIter *messages { nullptr };
            const char *id { nullptr }, *scope { nullptr };
            gboolean hasData { FALSE };
            GVariant *bytes { nullptr };
            g_variant_get(reply, "(a(ssbay))", &messages);

            while (g_variant_iter_next(messages, "(&s&sb@ay)", &id, &scope, &hasData, &bytes))
            {
                if (Notifications::MayShow(scope))
                {
                    struct Delivery { CZWeak<Push> push; std::string id; };
                    GBytes *message { hasData ? g_variant_get_data_as_bytes(bytes) : nullptr };
                    push.m_delivering++;
                    webkit_network_session_deliver_push_message(push.m_session, scope, message, nullptr, [](GObject *session, GAsyncResult *result, gpointer data){
                        const std::unique_ptr<Delivery> delivery { static_cast<Delivery*>(data) };
                        const gboolean shown { webkit_network_session_deliver_push_message_finish(WEBKIT_NETWORK_SESSION(session), result, nullptr) };

                        if (!delivery->push)
                            return;

                        delivery->push->m_delivering--;
                        delivery->push->call("Done", g_variant_new("(sb)", delivery->id.c_str(), shown));
                        delivery->push->quitWhenIdle();
                    }, new Delivery { CZWeak<Push>(&push), id });

                    if (message)
                        g_bytes_unref(message);
                }
                else
                {
                    push.call("Done", g_variant_new("(sb)", id, TRUE));
                    push.forget(Notifications::OriginOf(scope));
                }

                g_variant_unref(bytes);
            }

            g_variant_iter_free(messages);
        }

        g_variant_unref(reply);
    }, new CZWeak<Push>(this));
}

void Push::forget(const std::string &origin) noexcept
{
    if (m_bus)
        call("Forget", g_variant_new("(s)", origin.c_str()));
}

void Push::keepShown(const std::vector<std::pair<UInt32, std::string>> &shown) noexcept
{
    if (!m_bus || shown.empty())
        return;

    GVariantBuilder list;
    g_variant_builder_init(&list, G_VARIANT_TYPE("a(us)"));

    for (const auto &[id, origin] : shown)
        g_variant_builder_add(&list, "(us)", id, origin.c_str());

    call("KeepShown", g_variant_new("(a(us))", &list));
}

void Push::quitWhenIdle() noexcept
{
    if (!App::Active())
        m_idle.start(Notifications::Get()->anyShown() ? ShownMs : IdleMs);
}
