/*
 * cz-voyager-task: the messages that sites push, received even while Voyager isn't running.
 *
 * A task of cz-taskd (installed in its tasks directory). It's connected to Mozilla's push service (the one of Firefox),
 * only while some site is subscribed: Voyager asks for the subscriptions by D-Bus, their servers send messages to the
 * service, and this task decrypts them and hands them over to Voyager, which runs the site's service worker. If it's
 * closed, it's started without windows (cz-voyager --push) and quits by itself.
 *
 * The service only knows a random id, the addresses it made up for each subscription and when messages are sent: they're
 * encrypted by the sites with a key that never leaves this computer.
 */

#include <PushBus.h>
#include <Task/Crypto.h>
#include <Task/Json.h>
#include <Task/Socket.h>
#include <CZ/Core/CZBus.h>
#include <CZ/Core/CZEventSource.h>
#include <CZ/Core/CZTimer.h>
#include <CZ/Core/Utils/CZProcess.h>
#include <CZ/Taskd/TDTask.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <sys/socket.h>
#include <systemd/sd-bus.h>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <utility>

using namespace CZ;
using namespace VY;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

static constexpr const char *Server { "wss://push.services.mozilla.com/" };
static constexpr UInt32 ReplyMs { 20000 };       // For the subscriptions asked
static constexpr UInt32 LingerMs { 30000 };      // Connected after the last one ends
static constexpr UInt32 DeliverMs { 45000 };     // For Voyager to handle what it took
static constexpr int MaxTries { 3 };             // To deliver a message
static constexpr int MaxSilent { 3 };            // Messages in a row without a notification: the subscription ends
static constexpr size_t MaxMessages { 100 };     // Not delivered yet
static constexpr int Retry[] { 5, 15, 60, 300, 900 }; // Seconds

/// "https://example.org" for its scopes.
static std::string OriginOf(const std::string &scope) noexcept
{
    const size_t host { scope.find("://") };
    return host == std::string::npos ? scope : scope.substr(0, scope.find('/', host + 3));
}

class PushTask final : public CZObject
{
public:
    PushTask(TDTask &task, std::shared_ptr<CZBus> bus) noexcept : m_task(task), m_bus(std::move(bus))
    {
        m_retry.setCallback([this](CZTimer*){ connect(); });
        m_linger.setCallback([this](CZTimer*){ update(true); });
        m_reply.setCallback([this](CZTimer*){ failWaiting("The push service didn't answer"); });
        m_deliver.setCallback([this](CZTimer*){ deliver(); });
        load();
        watchNetwork();
        update();
    }

    ~PushTask() noexcept
    {
        m_socket.reset();
        failWaiting("The push service is stopping");

        for (sd_bus_slot *slot : { m_object, m_owner, m_action, m_token, m_closed })
            sd_bus_slot_unref(slot);

        if (m_object)
            sd_bus_release_name(m_bus->bus(), PushBus::Name);

        save();
    }

    bool start() noexcept;

private:
    struct Subscription
    {
        std::string scope, channel, endpoint, serverKey;
        Crypto::Keys keys;
        int silent { 0 };
    };

    struct Waiting
    {
        Subscription subscription;
        sd_bus_message *call; // To be replied
    };

    struct Message
    {
        std::string version, channel, scope;
        std::optional<Crypto::Bytes> data;
        int tries { 0 };
        bool taken { false };
    };

    /* ---------------------------------- Subscriptions ---------------------------------- */

    fs::path file() const noexcept { return m_task.stateDir() / "subscriptions"; }

    void load() noexcept
    {
        std::ifstream in { file() };
        std::getline(in, m_uaid);

        for (std::string line; std::getline(in, line);)
        {
            Subscription s;
            std::string secret, publicKey, auth;
            std::istringstream fields { line };

            if (!(fields >> s.scope >> s.channel >> s.endpoint >> s.serverKey >> secret >> publicKey >> auth >> s.silent))
                continue;

            const auto a { Crypto::FromBase64(secret) }, b { Crypto::FromBase64(publicKey) }, c { Crypto::FromBase64(auth) };

            if (!a || !b || !c)
                continue;

            s.keys = { *a, *b, *c };
            m_subscriptions.emplace_back(std::move(s));
        }
    }

    void save() noexcept
    {
        const fs::path path { file() }, temporary { path.string() + ".new" };
        std::error_code error;
        std::ofstream out { temporary };
        fs::permissions(temporary, fs::perms::owner_read | fs::perms::owner_write, error); // It has the private keys
        out << m_uaid << '\n';

        for (const Subscription &s : m_subscriptions)
            out << s.scope << ' ' << s.channel << ' ' << s.endpoint << ' ' << s.serverKey << ' ' << Crypto::Base64(s.keys.secret) << ' '
                << Crypto::Base64(s.keys.publicKey) << ' ' << Crypto::Base64(s.keys.auth) << ' ' << s.silent << '\n';

        out.close();

        if (out)
            fs::rename(temporary, path, error);
        else
            m_task.log()(CZError, "Couldn't save the subscriptions");
    }

    Subscription *find(const std::string &scope) noexcept
    {
        const auto it { std::find_if(m_subscriptions.begin(), m_subscriptions.end(), [&](const auto &s){ return s.scope == scope; }) };
        return it == m_subscriptions.end() ? nullptr : &*it;
    }

    template<class Match>
    size_t remove(const Match &match) noexcept
    {
        const size_t removed { std::erase_if(m_subscriptions, [&](const Subscription &s){
            if (!match(s))
                return false;

            unregister(s.channel);
            std::erase_if(m_messages, [&s](const Message &m){ return m.channel == s.channel; });
            return true;
        }) };

        if (removed)
        {
            save();
            update();
        }
        return removed;
    }

    void failWaiting(const char *why) noexcept
    {
        for (auto &[channel, waiting] : std::exchange(m_waiting, {}))
            fail(waiting, why);

        update();
    }

    static void fail(Waiting &waiting, const char *why) noexcept
    {
        sd_bus_reply_method_errorf(waiting.call, SD_BUS_ERROR_FAILED, "%s", why);
        sd_bus_message_unref(waiting.call);
    }

    static int reply(sd_bus_message *call, const Subscription &s) noexcept
    {
        return sd_bus_reply_method_return(call, "ssss", s.endpoint.c_str(), s.serverKey.c_str(), Crypto::Base64(s.keys.publicKey).c_str(), Crypto::Base64(s.keys.auth).c_str());
    }

    /* ------------------------------------ The service ------------------------------------ */

    void send(const std::string &text) noexcept
    {
        if (m_socket && m_online)
            m_socket->send(text);
    }

    void registerChannel(const Subscription &s) noexcept
    {
        send("{\"messageType\":\"register\",\"channelID\":" + Json::Quoted(s.channel) + ",\"key\":" + Json::Quoted(s.serverKey) + "}");
    }

    void unregister(const std::string &channel) noexcept
    {
        // Offline: once a message arrives for it
        send("{\"messageType\":\"unregister\",\"channelID\":" + Json::Quoted(channel) + ",\"code\":200}");
    }

    /// @param code 100: delivered, 101: couldn't be decrypted, 102: not delivered
    void acknowledge(const std::string &channel, const std::string &version, int code) noexcept
    {
        send("{\"messageType\":\"ack\",\"updates\":[{\"channelID\":" + Json::Quoted(channel) + ",\"version\":" + Json::Quoted(version) + ",\"code\":" + std::to_string(code) + "}]}");
    }

    /// Connects or disconnects, depending on whether there's something to wait for.
    void update(bool lingered = false) noexcept
    {
        if (!m_subscriptions.empty() || !m_waiting.empty())
        {
            m_linger.stop();

            if (!m_socket && !m_retry.running())
                connect();
        }
        else if (lingered || !m_socket)
        {
            m_retry.stop();
            m_socket.reset();
            m_online = false;
        }
        else if (!m_linger.running())
            m_linger.start(LingerMs); // The last messages have to be sent, and it's usual to subscribe again
    }

    void connect() noexcept
    {
        if (m_subscriptions.empty() && m_waiting.empty())
            return;

        m_retry.stop();
        m_online = false;
        const char *server { std::getenv("CZ_VOYAGER_PUSH_SERVER") }; // For tests
        m_socket = std::make_unique<Socket>(server ? server : Server, "{}", Socket::Callbacks {
            .opened = [this]{
                m_socket->send("{\"messageType\":\"hello\",\"use_webpush\":true,\"broadcasts\":{}" + (m_uaid.empty() ? std::string() : ",\"uaid\":" + Json::Quoted(m_uaid)) + "}");
            },
            .received = [this](const std::string &text){ received(text); },
            .closed = [this](const std::string &reason){
                m_socket.reset();
                m_online = false;
                failWaiting("Couldn't connect to the push service");

                if (m_subscriptions.empty())
                    return;

                const int delay { Retry[std::min<size_t>(m_failures++, std::size(Retry) - 1)] };
                m_task.log()(CZInfo, "Disconnected ({}), trying again in {} s", reason, delay);
                m_retry.start(UInt32(delay) * 1000);
            } });
    }

    void received(const std::string &text) noexcept
    {
        const auto message { Json::Parse(text) };

        if (!message)
            return m_task.log()(CZWarning, "Wrong message from the push service");

        const std::string &type { (*message)["messageType"] };

        if (type == "hello")
            greeted(*message);
        else if (type == "register")
            registered(*message);
        else if (type == "notification")
            notified(*message);
    }

    void greeted(const Json &message) noexcept
    {
        const std::string &uaid { message["uaid"] };

        if (message.number("status") != 200 || uaid.empty())
        {
            // Tries as a new one next time
            m_task.log()(CZWarning, "Refused by the push service (status {})", message.number("status"));
            m_uaid.clear();
            m_socket.reset();
            m_retry.start(UInt32(Retry[std::min<size_t>(m_failures++, std::size(Retry) - 1)]) * 1000);
            return;
        }

        m_failures = 0;
        m_online = true;

        if (uaid != m_uaid)
        {
            // It forgot this computer (e.g. off for a month): the addresses the sites have don't work anymore. They
            // subscribe again when they're visited
            if (!m_subscriptions.empty())
                m_task.log()(CZWarning, "The push service forgot the subscriptions ({})", m_subscriptions.size());

            m_subscriptions.clear();
            m_messages.clear();
            m_uaid = uaid;
            save();
        }

        m_task.log()(CZInfo, "Connected to the push service, {} subscriptions", m_subscriptions.size());

        for (const auto &[channel, waiting] : m_waiting)
            registerChannel(waiting.subscription);

        update();
    }

    void registered(const Json &message) noexcept
    {
        const auto it { m_waiting.find(message["channelID"]) };

        if (it == m_waiting.end())
            return;

        Waiting waiting { std::move(it->second) };
        m_waiting.erase(it);
        waiting.subscription.endpoint = message["pushEndpoint"];

        if (message.number("status") != 200 || waiting.subscription.endpoint.empty() || waiting.subscription.endpoint.find_first_of(" \n") != std::string::npos)
        {
            fail(waiting, "Refused by the push service");
            return update();
        }

        // Asked twice at once
        remove([&waiting](const Subscription &s){ return s.scope == waiting.subscription.scope; });
        reply(waiting.call, m_subscriptions.emplace_back(std::move(waiting.subscription)));
        sd_bus_message_unref(waiting.call);
        save();
    }

    void notified(const Json &message) noexcept
    {
        const std::string &channel { message["channelID"] }, &version { message["version"] };
        const auto it { std::find_if(m_subscriptions.begin(), m_subscriptions.end(), [&channel](const auto &s){ return s.channel == channel; }) };

        if (it == m_subscriptions.end())
        {
            acknowledge(channel, version, 102);
            return unregister(channel);
        }

        // Sent again after a reconnection
        if (std::any_of(m_messages.begin(), m_messages.end(), [&version](const Message &m){ return m.version == version; }))
            return;

        Message added { .version = version, .channel = channel, .scope = it->scope, .data = {} };

        if (message.has("data"))
        {
            const auto data { Crypto::FromBase64(message["data"]) };
            const std::string &encoding { message["headers.encoding"] };

            if (data && encoding == "aes128gcm")
                added.data = Crypto::Decrypt(it->keys, *data);
            else if (data && encoding == "aesgcm")
            {
                const auto salt { Crypto::FromBase64(Crypto::HeaderValue(message["headers.encryption"], "salt")) };
                const auto key { Crypto::FromBase64(Crypto::HeaderValue(message["headers.crypto_key"], "dh")) };

                if (salt && key)
                    added.data = Crypto::DecryptDraft(it->keys, *salt, *key, *data);
            }

            if (!added.data)
            {
                m_task.log()(CZWarning, "A message couldn't be decrypted");
                return acknowledge(channel, version, 101);
            }
        }

        if (m_messages.size() >= MaxMessages)
        {
            acknowledge(m_messages.front().channel, m_messages.front().version, 102);
            m_messages.erase(m_messages.begin());
        }

        m_messages.emplace_back(std::move(added));
        deliver();
    }

    /* ------------------------------------- To Voyager ------------------------------------- */

    /// Tells it there are messages, or starts it. Again after a while, until they're done.
    void deliver() noexcept
    {
        // Taken long ago, but not done: it crashed
        const bool again { !m_deliver.running() };

        std::erase_if(m_messages, [&](Message &m){
            if (!again && m.taken)
                return false;

            m.taken = false;

            if (m.tries < MaxTries)
                return false;

            m_task.log()(CZWarning, "A message couldn't be delivered");
            acknowledge(m.channel, m.version, 102);
            return true;
        });

        if (m_messages.empty())
            return m_deliver.stop();

        if (!again)
            return askVoyager(false);

        for (Message &m : m_messages)
            m.tries++;

        m_deliver.start(DeliverMs);
        askVoyager(true);
    }

    void askVoyager(bool start) noexcept
    {
        sd_bus_emit_signal(m_bus->bus(), PushBus::Path, PushBus::Name, "Arrived", "");

        if (!start)
            return;

        // If it's already running this only asks it
        const char *voyager { std::getenv("CZ_VOYAGER") }; // For tests
        CZProcess::SpawnDetached({ voyager ? voyager : VOYAGER_PATH, "--push" });
    }

    void done(const std::string &version, bool shown) noexcept
    {
        const auto it { std::find_if(m_messages.begin(), m_messages.end(), [&version](const Message &m){ return m.version == version; }) };

        if (it == m_messages.end())
            return;

        const Message message { std::move(*it) };
        m_messages.erase(it);
        acknowledge(message.channel, message.version, 100);

        if (m_messages.empty())
            m_deliver.stop();

        if (Subscription *s { find(message.scope) }; s && (!shown || s->silent))
        {
            s->silent = shown ? 0 : s->silent + 1;

            // They promise to show one for each message: they can't be used to run in the background, nor to track
            if (s->silent < MaxSilent)
                save();
            else
            {
                m_task.log()(CZWarning, "A site doesn't show notifications for its messages: unsubscribed");
                remove([&message](const Subscription &s){ return s.channel == message.channel; });
            }
        }
    }

    /* --------------------------------------- D-Bus --------------------------------------- */

    static PushTask &Self(void *data) noexcept { return *static_cast<PushTask*>(data); }
    static int Subscribe(sd_bus_message *m, void *data, sd_bus_error *error) noexcept;
    static int GetSubscription(sd_bus_message *m, void *data, sd_bus_error *) noexcept;
    static int Unsubscribe(sd_bus_message *m, void *data, sd_bus_error *) noexcept;
    static int Forget(sd_bus_message *m, void *data, sd_bus_error *) noexcept;
    static int TakeMessages(sd_bus_message *m, void *data, sd_bus_error *) noexcept;
    static int Done(sd_bus_message *m, void *data, sd_bus_error *) noexcept;
    static int KeepShown(sd_bus_message *m, void *data, sd_bus_error *) noexcept;
    static const sd_bus_vtable VTable[];

    /* -------------------------------------- Network -------------------------------------- */

    void watchNetwork() noexcept
    {
        const int fd { socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_ROUTE) };
        sockaddr_nl address {};
        address.nl_family = AF_NETLINK;
        address.nl_groups = RTMGRP_IPV4_IFADDR | RTMGRP_IPV6_IFADDR;

        if (fd < 0)
            return;

        m_network = CZEventSource::Make(fd, EPOLLIN, CZOwn::Own, [this](int fd, UInt32, CZEventSource*){
            char buffer[8192];

            while (recv(fd, buffer, sizeof(buffer), 0) > 0);

            m_settled.start(3000); // They come several at once
        });

        if (bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0)
            m_network.reset();

        // Another network, or back from sleep: a connection may be dead, or possible again
        m_settled.setCallback([this](CZTimer*){
            if (m_socket)
                m_socket->check();
            else if (m_retry.running())
                connect();
        });
    }

    TDTask &m_task;
    std::shared_ptr<CZBus> m_bus;
    std::string m_uaid;                          // Who we are for the service
    std::vector<Subscription> m_subscriptions;
    std::map<std::string, Waiting> m_waiting;    // By channel
    std::vector<Message> m_messages;
    std::unique_ptr<Socket> m_socket;
    bool m_online { false };                     // Greeted
    size_t m_failures { 0 };
    CZTimer m_retry, m_linger, m_reply, m_deliver, m_settled;
    std::shared_ptr<CZEventSource> m_network;
    sd_bus_slot *m_object {}, *m_owner {}, *m_action {}, *m_token {}, *m_closed {};

    // Notifications that outlived Voyager: the site, by their id. Clicking them opens it
    std::map<UInt32, std::string> m_shown;
    std::string m_activation;
};

int PushTask::Subscribe(sd_bus_message *m, void *data, sd_bus_error *error) noexcept
{
    PushTask &self { Self(data) };
    const char *scope {}, *key {};

    if (const int r { sd_bus_message_read(m, "ss", &scope, &key) }; r < 0)
        return r;

    // It's saved in a line
    if (std::string(scope).find_first_of(" \n") != std::string::npos || !*key || strspn(key, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") != strlen(key))
        return sd_bus_error_set(error, SD_BUS_ERROR_INVALID_ARGS, "Wrong scope or key");

    if (const Subscription *s { self.find(scope) })
        return s->serverKey == key ? reply(m, *s) : sd_bus_error_set(error, SD_BUS_ERROR_FAILED, "There's already a subscription with another applicationServerKey");

    auto keys { Crypto::Keys::Make() };

    if (!keys)
        return sd_bus_error_set(error, SD_BUS_ERROR_FAILED, "Couldn't make the keys");

    Waiting waiting { { .scope = scope, .channel = Crypto::Uuid(), .endpoint = {}, .serverKey = key, .keys = std::move(*keys) }, sd_bus_message_ref(m) };
    const auto &added { self.m_waiting.emplace(waiting.subscription.channel, std::move(waiting)).first->second };

    // The user is waiting
    if (!self.m_socket)
        self.connect();
    else
        self.registerChannel(added.subscription);

    self.m_linger.stop();
    self.m_reply.start(ReplyMs);
    return 1;
}

int PushTask::GetSubscription(sd_bus_message *m, void *data, sd_bus_error *) noexcept
{
    const char *scope {};

    if (const int r { sd_bus_message_read(m, "s", &scope) }; r < 0)
        return r;

    const Subscription *s { Self(data).find(scope) };
    return s ? reply(m, *s) : sd_bus_reply_method_return(m, "ssss", "", "", "", "");
}

int PushTask::Unsubscribe(sd_bus_message *m, void *data, sd_bus_error *) noexcept
{
    const char *scope {};

    if (const int r { sd_bus_message_read(m, "s", &scope) }; r < 0)
        return r;

    const size_t removed { Self(data).remove([&scope](const Subscription &s){ return s.scope == scope; }) };
    return sd_bus_reply_method_return(m, "b", int(removed > 0));
}

int PushTask::Forget(sd_bus_message *m, void *data, sd_bus_error *) noexcept
{
    const char *origin {};

    if (const int r { sd_bus_message_read(m, "s", &origin) }; r < 0)
        return r;

    Self(data).remove([&origin](const Subscription &s){ return !*origin || OriginOf(s.scope) == origin; });
    return sd_bus_reply_method_return(m, "");
}

int PushTask::TakeMessages(sd_bus_message *m, void *data, sd_bus_error *) noexcept
{
    sd_bus_message *answer { nullptr };

    if (const int r { sd_bus_message_new_method_return(m, &answer) }; r < 0)
        return r;

    sd_bus_message_open_container(answer, 'a', "(ssbay)");

    for (Message &message : Self(data).m_messages)
        if (!std::exchange(message.taken, true))
        {
            sd_bus_message_open_container(answer, 'r', "ssbay");
            sd_bus_message_append(answer, "ssb", message.version.c_str(), message.scope.c_str(), int(message.data.has_value()));
            sd_bus_message_append_array(answer, 'y', message.data ? message.data->data() : nullptr, message.data ? message.data->size() : 0);
            sd_bus_message_close_container(answer);
        }

    sd_bus_message_close_container(answer);
    const int r { sd_bus_send(nullptr, answer, nullptr) };
    sd_bus_message_unref(answer);
    return r < 0 ? r : 1;
}

int PushTask::Done(sd_bus_message *m, void *data, sd_bus_error *) noexcept
{
    const char *version {};
    int shown { 0 };

    if (const int r { sd_bus_message_read(m, "sb", &version, &shown) }; r < 0)
        return r;

    Self(data).done(version, shown);
    return sd_bus_reply_method_return(m, "");
}

int PushTask::KeepShown(sd_bus_message *m, void *data, sd_bus_error *) noexcept
{
    if (const int r { sd_bus_message_enter_container(m, 'a', "(us)") }; r < 0)
        return r;

    UInt32 id { 0 };
    const char *origin {};

    while (sd_bus_message_read(m, "(us)", &id, &origin) > 0)
        Self(data).m_shown[id] = origin;

    sd_bus_message_exit_container(m);
    return sd_bus_reply_method_return(m, "");
}

const sd_bus_vtable PushTask::VTable[]
{
    SD_BUS_VTABLE_START(0),
    // Scope, key of the site's server -> endpoint, key, p256dh, auth. Empty if there's no subscription
    SD_BUS_METHOD("Subscribe", "ss", "ssss", PushTask::Subscribe, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("GetSubscription", "s", "ssss", PushTask::GetSubscription, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("Unsubscribe", "s", "b", PushTask::Unsubscribe, SD_BUS_VTABLE_UNPRIVILEGED),
    // All the ones of an origin, or all of them if it's empty
    SD_BUS_METHOD("Forget", "s", "", PushTask::Forget, SD_BUS_VTABLE_UNPRIVILEGED),
    // Id, scope, whether it has data, data. Each one has to be told once it's done, and whether it showed a notification
    SD_BUS_METHOD("TakeMessages", "", "a(ssbay)", PushTask::TakeMessages, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("Done", "sb", "", PushTask::Done, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_SIGNAL("Arrived", "", 0),
    // The notifications still there when Voyager quits, and their origins
    SD_BUS_METHOD("KeepShown", "a(us)", "", PushTask::KeepShown, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_VTABLE_END
};

bool PushTask::start() noexcept
{
    static constexpr const char *Center { "org.freedesktop.Notifications" }, *CenterPath { "/org/freedesktop/Notifications" };
    sd_bus *bus { m_bus->bus() };

    if (const int r { sd_bus_add_object_vtable(bus, &m_object, PushBus::Path, PushBus::Name, VTable, this) }; r < 0)
    {
        m_task.log()(CZError, "Couldn't publish the D-Bus service: {}", strerror(-r));
        return false;
    }

    sd_bus_request_name_async(bus, &m_owner, PushBus::Name, 0, [](sd_bus_message *m, void *data, sd_bus_error *) -> int {
        if (sd_bus_message_is_method_error(m, nullptr))
            Self(data).m_task.log()(CZError, "Couldn't own {}", PushBus::Name);
        return 0;
    }, this);

    sd_bus_match_signal_async(bus, &m_token, nullptr, CenterPath, Center, "ActivationToken", [](sd_bus_message *m, void *data, sd_bus_error *) -> int {
        UInt32 id { 0 };
        const char *token {};

        if (sd_bus_message_read(m, "us", &id, &token) >= 0 && Self(data).m_shown.contains(id))
            Self(data).m_activation = token;
        return 0;
    }, nullptr, this);

    sd_bus_match_signal_async(bus, &m_action, nullptr, CenterPath, Center, "ActionInvoked", [](sd_bus_message *m, void *data, sd_bus_error *) -> int {
        PushTask &self { Self(data) };
        UInt32 id { 0 };

        if (sd_bus_message_read(m, "u", &id) < 0)
            return 0;

        if (const auto it { self.m_shown.find(id) }; it != self.m_shown.end())
        {
            const char *voyager { std::getenv("CZ_VOYAGER") };
            CZProcess::SpawnDetached({ voyager ? voyager : VOYAGER_PATH, it->second }, { "XDG_ACTIVATION_TOKEN=" + std::exchange(self.m_activation, {}) });
            self.m_shown.erase(it);
        }
        return 0;
    }, nullptr, this);

    sd_bus_match_signal_async(bus, &m_closed, nullptr, CenterPath, Center, "NotificationClosed", [](sd_bus_message *m, void *data, sd_bus_error *) -> int {
        UInt32 id { 0 };

        if (sd_bus_message_read(m, "u", &id) >= 0)
            Self(data).m_shown.erase(id);
        return 0;
    }, nullptr, this);

    return true;
}

static bool Load(TDTask &task)
{
    auto bus { CZBus::GetOrMakeUser() };

    if (!bus)
    {
        task.log()(CZError, "No session bus");
        return false;
    }

    auto push { std::make_shared<PushTask>(task, std::move(bus)) };

    if (!push->start())
        return false;

    task.setData(push);
    return true;
}

static void Unload(TDTask &)
{
    // PushTask saves its state when destroyed (right after this)
}

CZ_TASKD_TASK("org.cuarzo.Voyager", "Receives the messages that sites push, even while Voyager is closed", Load, Unload);
