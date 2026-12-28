#ifndef VY_PUSH_H
#define VY_PUSH_H

#include <CZ/Core/CZObject.h>
#include <CZ/Core/CZTimer.h>
#include <gio/gio.h>
#include <string>
#include <utility>
#include <vector>
#include <wpe/webkit.h>

namespace VY
{
    /// The messages that sites push. Their subscriptions and the connection to the push service are of Voyager's task
    /// (see src/Task), which works while Voyager is closed: here they're asked to it and given to the sites.
    class Push final : public CZ::CZObject
    {
    public:
        Push(WebKitNetworkSession *session) noexcept;
        ~Push() noexcept;

        static Push *Get() noexcept;

        void deliver() noexcept; ///< The messages the task has

        /// Ends the subscriptions of a site, or all of them if it's empty.
        void forget(const std::string &origin) noexcept;

        /// Voyager quits: clicking these notifications opens their sites.
        /// @param shown Their ids and origins.
        void keepShown(const std::vector<std::pair<CZ::UInt32, std::string>> &shown) noexcept;

        /// Quits once there's nothing else to do, if there are no windows.
        void quitWhenIdle() noexcept;

    private:
        void request(WebKitPushRequest *request) noexcept;
        void call(const char *method, GVariant *parameters, GAsyncReadyCallback done = nullptr, gpointer data = nullptr) noexcept;

        WebKitNetworkSession *m_session;
        GDBusConnection *m_bus { nullptr };
        guint m_arrived { 0 };
        size_t m_delivering { 0 };
        CZ::CZTimer m_idle;
    };
}

#endif // VY_PUSH_H
