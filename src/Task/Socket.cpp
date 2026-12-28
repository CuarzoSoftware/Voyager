#include <Task/Socket.h>
#include <Task/Crypto.h>
#include <curl/curl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>
#include <algorithm>
#include <chrono>
#include <optional>

using namespace CZ;
using namespace VY;
using Clock = std::chrono::steady_clock;
using std::chrono::seconds;

static constexpr seconds IdleTime { 8 * 60 }, AnswerTime { 20 }; // Some routers forget connections that are quiet for longer
static constexpr size_t MaxMessage { 1024 * 1024 };

enum Opcode : uint8_t { More = 0, Text = 1, Binary = 2, Close = 8, Ping = 9, Pong = 10 };

static void Signal(int fd) noexcept
{
    const uint64_t one { 1 };
    [[maybe_unused]] const ssize_t written { ::write(fd, &one, sizeof(one)) };
}

static void Clear(int fd) noexcept
{
    uint64_t count;
    [[maybe_unused]] const ssize_t read { ::read(fd, &count, sizeof(count)) };
}

/// What clients send is masked.
static std::string Frame(Opcode opcode, const std::string &data) noexcept
{
    std::string frame { char(0x80 | opcode) };
    const size_t size { data.size() };

    if (size < 126)
        frame += char(0x80 | size);
    else
    {
        const int bytes { size < 65536 ? 2 : 8 };
        frame += char(0x80 | (bytes == 2 ? 126 : 127));

        for (int i = bytes - 1; i >= 0; i--)
            frame += char(uint64_t(size) >> (8 * i) & 0xFF);
    }

    Crypto::Bytes mask { Crypto::Random(4) };
    mask.resize(4);
    frame.append(mask.begin(), mask.end());

    for (size_t i = 0; i < size; i++)
        frame += char(uint8_t(data[i]) ^ mask[i % 4]);

    return frame;
}

Socket::Socket(const std::string &uri, const std::string &idle, Callbacks callbacks) noexcept :
    m_uri(uri), m_idle(idle), m_callbacks(std::move(callbacks)), m_wake(eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK))
{
    m_ready = CZEventSource::Make(eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK), EPOLLIN, CZOwn::Own, [this](int fd, UInt32, CZEventSource*){
        Clear(fd);
        dispatch();
    });
    m_thread = std::thread([this]{ run(); });
}

Socket::~Socket() noexcept
{
    *m_alive = false;
    m_quit = true;
    Signal(m_wake);
    m_thread.join();
    close(m_wake);
}

void Socket::send(const std::string &text) noexcept
{
    {
        const std::lock_guard lock { m_mutex };
        m_sending.emplace_back(text);
    }
    Signal(m_wake);
}

void Socket::check() noexcept
{
    m_check = true;
    Signal(m_wake);
}

void Socket::tell(Event event) noexcept
{
    {
        const std::lock_guard lock { m_mutex };
        m_events.emplace_back(std::move(event));
    }

    if (m_ready)
        Signal(m_ready->fd());
}

void Socket::dispatch() noexcept
{
    std::vector<Event> events;
    {
        const std::lock_guard lock { m_mutex };
        events.swap(m_events);
    }

    // It may be destroyed by any of them
    const auto alive { m_alive };

    for (const Event &event : events)
    {
        const Callbacks callbacks { m_callbacks };

        switch (event.type)
        {
        case Event::Opened: callbacks.opened(); break;
        case Event::Received: callbacks.received(event.text); break;
        case Event::Closed: callbacks.closed(event.text); break;
        }

        if (!*alive)
            return;
    }
}

/* ------------------------------------- The thread ------------------------------------- */

void Socket::run() noexcept
{
    // Only to connect: proxies, TLS and certificates. libcurl's own WebSockets aren't in all the distros yet
    CURL *curl { curl_easy_init() };
    const std::string address { "http" + m_uri.substr(std::min<size_t>(2, m_uri.size())) }; // From ws:// or wss://
    curl_easy_setopt(curl, CURLOPT_URL, address.c_str());
    curl_easy_setopt(curl, CURLOPT_CONNECT_ONLY, 1L);
    curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, long(CURL_HTTP_VERSION_1_1));
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_TCP_KEEPALIVE, 1L);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, this);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, +[](void *self, curl_off_t, curl_off_t, curl_off_t, curl_off_t) -> int { return static_cast<Socket*>(self)->m_quit; });

    const CURLcode result { curl_easy_perform(curl) };
    const std::string reason { result == CURLE_OK ? talk(curl) : curl_easy_strerror(result) };
    curl_easy_cleanup(curl);
    tell({ Event::Closed, reason });
}

bool Socket::write(void *curl, int fd, const std::string &data) noexcept
{
    const auto limit { Clock::now() + AnswerTime };

    for (size_t at = 0; at < data.size();)
    {
        size_t sent { 0 };
        const CURLcode result { curl_easy_send(curl, data.data() + at, data.size() - at, &sent) };
        at += sent;

        if (result == CURLE_AGAIN)
        {
            pollfd wait { fd, POLLOUT, 0 };

            if (m_quit || Clock::now() > limit)
                return false;

            poll(&wait, 1, 500);
        }
        else if (result != CURLE_OK)
            return false;
    }
    return true;
}

std::string Socket::talk(void *curl) noexcept
{
    curl_socket_t fd { CURL_SOCKET_BAD };
    curl_easy_getinfo(curl, CURLINFO_ACTIVESOCKET, &fd);

    if (fd == CURL_SOCKET_BAD)
        return "no connection";

    /* Asks for a WebSocket */

    const size_t hostStart { m_uri.find("://") + 3 }, hostEnd { std::min(m_uri.find('/', hostStart), m_uri.size()) };
    const std::string path { hostEnd < m_uri.size() ? m_uri.substr(hostEnd) : "/" };
    Crypto::Bytes nonce { Crypto::Random(16) };
    std::string key { Crypto::Base64(nonce) + "==" };
    std::replace(key.begin(), key.end(), '-', '+');
    std::replace(key.begin(), key.end(), '_', '/');

    if (!write(curl, fd, "GET " + path + " HTTP/1.1\r\nHost: " + m_uri.substr(hostStart, hostEnd - hostStart) +
                             "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + key + "\r\nSec-WebSocket-Version: 13\r\n\r\n"))
        return "couldn't send the request";

    bool open { false };
    std::string in, message;
    auto heard { Clock::now() };
    std::optional<Clock::time_point> asked; // Waiting for an answer since then
    asked = heard;

    while (!m_quit)
    {
        /* Reads all there is */

        for (;;)
        {
            char buffer[16384];
            size_t size { 0 };
            const CURLcode result { curl_easy_recv(curl, buffer, sizeof(buffer), &size) };

            if (result == CURLE_AGAIN)
                break;

            if (result != CURLE_OK)
                return curl_easy_strerror(result);

            if (size == 0)
                return "closed by the server";

            in.append(buffer, size);
            heard = Clock::now();
            asked.reset();

            if (in.size() > MaxMessage + 64)
                return "too much data";
        }

        if (!open)
        {
            const size_t end { in.find("\r\n\r\n") };

            if (end != std::string::npos)
            {
                if (!in.starts_with("HTTP/1.1 101"))
                    return "refused: " + in.substr(0, in.find("\r\n"));

                in.erase(0, end + 4);
                open = true;
                tell({ Event::Opened, {} });
            }
        }

        while (open && in.size() >= 2)
        {
            const auto byte { [&in](size_t i){ return uint8_t(in[i]); } };
            const bool last { (byte(0) & 0x80) != 0 };
            const uint8_t opcode = byte(0) & 0x0F;
            uint64_t size = byte(1) & 0x7F;
            const size_t extra { size == 126 ? 2u : size == 127 ? 8u : 0u };

            if (byte(1) & 0x80)
                return "wrong frame"; // Servers don't mask

            if (in.size() < 2 + extra)
                break;

            if (extra)
            {
                size = 0;

                for (size_t i = 0; i < extra; i++)
                    size = size << 8 | byte(2 + i);
            }

            if (size > MaxMessage || message.size() + size > MaxMessage)
                return "message too long";

            if (in.size() < 2 + extra + size)
                break;

            const std::string data { in.substr(2 + extra, size) };
            in.erase(0, 2 + extra + size);

            if (opcode == Close)
                return "closed by the server" + (data.size() > 2 ? ": " + data.substr(2) : std::string());

            if (opcode == Ping && !write(curl, fd, Frame(Pong, data)))
                return "couldn't write";

            if (opcode > Binary)
                continue;

            message += data;

            if (last)
                tell({ Event::Received, std::exchange(message, {}) });
        }

        /* Sends */

        if (open)
        {
            std::vector<std::string> sending;
            {
                const std::lock_guard lock { m_mutex };
                sending.swap(m_sending);
            }

            if (!asked && (m_check.exchange(false) || Clock::now() - heard >= IdleTime))
            {
                sending.emplace_back(m_idle);
                asked = Clock::now();
            }

            for (const std::string &text : sending)
                if (!write(curl, fd, Frame(Text, text)))
                    return "couldn't write";
        }

        /* Waits */

        if (asked && Clock::now() - *asked >= AnswerTime)
            return "the server doesn't answer";

        const auto until { asked ? *asked + AnswerTime : heard + IdleTime };
        const auto wait { std::chrono::duration_cast<std::chrono::milliseconds>(until - Clock::now()).count() + 1 };
        pollfd fds[] { { fd, POLLIN, 0 }, { m_wake, POLLIN, 0 } };
        poll(fds, 2, int(std::max<long>(wait, 0)));

        if (fds[1].revents)
            Clear(m_wake);
    }

    write(curl, fd, Frame(Close, "\x03\xE8"));
    return {};
}
