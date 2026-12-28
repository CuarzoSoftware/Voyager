#ifndef VY_SETTINGSWINDOW_H
#define VY_SETTINGSWINDOW_H

#include <CZ/AK/Nodes/AKButton.h>
#include <CZ/AK/Nodes/AKFormRow.h>
#include <CZ/AK/Nodes/AKFormSection.h>
#include <CZ/AK/Nodes/AKSwitch.h>
#include <CZ/AK/Nodes/AKTextInput.h>
#include <CZ/Marco/MFileChooser.h>
#include <CZ/Marco/Nodes/MPopUpButton.h>
#include <CZ/Marco/Roles/MPanelWindow.h>
#include <functional>
#include <string>

namespace VY
{
    /// What can be chosen of the app, and what it keeps, to delete it. Changes apply right away, in all the windows.
    class SettingsWindow final : public CZ::MPanelWindow
    {
    public:
        static constexpr float Width { 560.f };

        SettingsWindow() noexcept;
        ~SettingsWindow() noexcept;

        /// Shows it, or brings it to the front.
        /// @param activationToken Of the app that asked for it (e.g. the desktop's menu bar), if any.
        void open(const std::string &activationToken = {}) noexcept;

    protected:
        void keyboardKeyEvent(const CZ::CZKeyboardKeyEvent &e) override;

    private:
        void update() noexcept;
        void updateCache() noexcept;
        void updateNotifications() noexcept;
        void keepHomepage() noexcept;
        void chooseDownloads(size_t index) noexcept;
        void confirm(const std::string &question, const std::string &message, const std::string &accept, std::function<void()> then) noexcept;

        CZ::AKContainer m_content { YGFlexDirectionColumn, false, this };

        CZ::AKFormSection m_general { "General", &m_content };
        CZ::AKFormRow m_windowsRow { "New windows open with", &m_general.card };
        CZ::MPopUpButton m_windows { { "Homepage", "Start Page" }, &m_windowsRow.trailing };
        CZ::AKFormRow m_tabsRow { "New tabs open with", &m_general.card };
        CZ::MPopUpButton m_tabs { { "Homepage", "Start Page" }, &m_tabsRow.trailing };
        CZ::AKFormRow m_homepageRow { "Homepage", &m_general.card };
        CZ::AKTextInput m_homepage { "Website address", &m_homepageRow.trailing };
        CZ::AKButton m_useCurrent { "Use Current Page", &m_homepageRow.trailing };
        CZ::AKFormRow m_downloadsRow { "Save downloads to", &m_general.card };
        CZ::MPopUpButton m_downloads { {}, &m_downloadsRow.trailing };

        CZ::AKFormSection m_search { "Search", &m_content };
        CZ::AKFormRow m_engineRow { "Search engine", &m_search.card };
        CZ::MPopUpButton m_engine { {}, &m_engineRow.trailing };

        CZ::AKFormSection m_privacy { "Privacy", &m_content };
        CZ::AKFormRow m_trackingRow { "Prevent cross-site tracking", &m_privacy.card };
        CZ::AKSwitch m_tracking { true, &m_trackingRow.trailing };
        CZ::AKFormRow m_notificationsRow { "Notifications", &m_privacy.card };
        CZ::AKButton m_resetNotifications { "Reset…", &m_notificationsRow.trailing };
        CZ::AKFormRow m_historyRow { "History", &m_privacy.card };
        CZ::AKButton m_clearHistory { "Clear…", &m_historyRow.trailing };
        CZ::AKFormRow m_cacheRow { "Cache", &m_privacy.card };
        CZ::AKButton m_clearCache { "Clear", &m_cacheRow.trailing };
        CZ::AKFormRow m_dataRow { "Cookies and website data", &m_privacy.card };
        CZ::AKButton m_clearData { "Remove…", &m_dataRow.trailing };

        CZ::MFileChooser m_fileChooser;
    };
}

#endif // VY_SETTINGSWINDOW_H
