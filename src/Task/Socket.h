#ifndef VY_SOCKET_H
#define VY_SOCKET_H

#include <CZ/Core/CZEventSource.h>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace VY
{
    /// A WebSocket (RFC 6455) for text messages, in a thread of its own. The callbacks are called from CZCore's event loop.
    class Socket final
    {
    public:
        struct Callbacks
        {
            std::function<void()> opened;
            std::function<void(const std::string &text)> received;
            std::function<void(const std::string &reason)> closed; ///< Or couldn't connect. Nothing else is called after it
        };

        /// @param idle Text sent when nothing was received for a while, which the server has to answer.
        Socket(const std::string &uri, const std::string &idle, Callbacks callbacks) noexcept;
        ~Socket() noexcept; ///< Closes it, without calling anything

        void send(const std::string &text) noexcept;
        void check() noexcept; ///< Makes sure that it still works, e.g. after a change in the network

    private:
        struct Event { enum Type { Opened, Received, Closed } type; std::string text; };

        void run() noexcept;                    // The thread
        std::string talk(void *curl) noexcept;  // Returns why it ended
        bool write(void *curl, int fd, const std::string &data) noexcept;
        void tell(Event event) noexcept;
        void dispatch() noexcept;

        const std::string m_uri, m_idle;
        const Callbacks m_callbacks;
        std::mutex m_mutex;
        std::vector<std::string> m_sending;
        std::vector<Event> m_events;
        std::atomic<bool> m_quit { false }, m_check { false };
        int m_wake { -1 };                          // eventfd: there's something for the thread
        std::shared_ptr<CZ::CZEventSource> m_ready; // eventfd: there are events
        std::shared_ptr<bool> m_alive { std::make_shared<bool>(true) };
        std::thread m_thread;
    };
}

#endif // VY_SOCKET_H
