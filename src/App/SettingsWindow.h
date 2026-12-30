#ifndef VY_SETTINGSWINDOW_H
#define VY_SETTINGSWINDOW_H

#include <CZ/AK/Nodes/AKButton.h>
#include <CZ/AK/Nodes/AKFormRow.h>
#include <CZ/AK/Nodes/AKFormSection.h>
#include <CZ/AK/Nodes/AKScroll.h>
#include <CZ/AK/Nodes/AKSwitch.h>
#include <CZ/AK/Nodes/AKTextInput.h>
#include <CZ/Marco/MFileChooser.h>
#include <CZ/Marco/Nodes/MPopUpButton.h>
#include <CZ/Marco/Roles/MPanelWindow.h>
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace VY
{
    /// What can be chosen of the app, and what it keeps, to delete it. Changes apply right away, in all the windows.
    ///
    /// [ (icon) General   (icon) Privacy   (icon) Notifications ]
    /// [ the sections of the one chosen                         ]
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
        class Tab;
        class SiteRow;

        void select(size_t tab) noexcept;
        void fit() noexcept; ///< Always the size of its content
        void update() noexcept;
        void updateCache() noexcept;
        void updateNotifications() noexcept;
        void updatePasswords() noexcept;
        void keepHomepage() noexcept;
        void chooseDownloads(size_t index) noexcept;
        void confirm(const std::string &question, const std::string &message, const std::string &accept, std::function<void()> then) noexcept;

        CZ::AKContainer m_content { YGFlexDirectionColumn, false, this };

        CZ::AKContainer m_tabBar { YGFlexDirectionRow, false, &m_content };
        std::vector<std::unique_ptr<Tab>> m_tabButtons;
        std::array<CZ::AKContainer, 3> m_panes {
            CZ::AKContainer { YGFlexDirectionColumn, false, &m_content },
            CZ::AKContainer { YGFlexDirectionColumn, false, &m_content },
            CZ::AKContainer { YGFlexDirectionColumn, false, &m_content } };

        CZ::AKFormSection m_general { "", &m_panes[0] };
        CZ::AKFormRow m_windowsRow { "New windows open with", &m_general.card };
        CZ::MPopUpButton m_windows { { "Homepage", "Start Page" }, &m_windowsRow.trailing };
        CZ::AKFormRow m_tabsRow { "New tabs open with", &m_general.card };
        CZ::MPopUpButton m_tabs { { "Homepage", "Start Page" }, &m_tabsRow.trailing };
        CZ::AKFormRow m_homepageRow { "Homepage", &m_general.card };
        CZ::AKTextInput m_homepage { "Website address", &m_homepageRow.trailing };
        CZ::AKButton m_useCurrent { "Use Current Page", &m_homepageRow.trailing };
        CZ::AKFormRow m_downloadsRow { "Save downloads to", &m_general.card };
        CZ::MPopUpButton m_downloads { {}, &m_downloadsRow.trailing };

        CZ::AKFormSection m_search { "Search", &m_panes[0] };
        CZ::AKFormRow m_engineRow { "Search engine", &m_search.card };
        CZ::MPopUpButton m_engine { {}, &m_engineRow.trailing };

        CZ::AKFormSection m_privacy { "", &m_panes[1] };
        CZ::AKFormRow m_trackingRow { "Prevent cross-site tracking", &m_privacy.card };
        CZ::AKSwitch m_tracking { true, &m_trackingRow.trailing };
        CZ::AKFormRow m_passwordsRow { "Offer to save passwords", &m_privacy.card };
        CZ::AKButton m_forgetNever { "Reset", &m_passwordsRow.trailing };
        CZ::AKSwitch m_savePasswords { true, &m_passwordsRow.trailing };
        CZ::AKFormRow m_historyRow { "History", &m_privacy.card };
        CZ::AKButton m_clearHistory { "Clear…", &m_historyRow.trailing };
        CZ::AKFormRow m_cacheRow { "Cache", &m_privacy.card };
        CZ::AKButton m_clearCache { "Clear", &m_cacheRow.trailing };
        CZ::AKFormRow m_dataRow { "Cookies and website data", &m_privacy.card };
        CZ::AKButton m_clearData { "Remove…", &m_dataRow.trailing };

        CZ::AKFormSection m_notifications { "", &m_panes[2] };
        CZ::AKFormRow m_askRow { "Allow websites to ask for permission", &m_notifications.card };
        CZ::AKSwitch m_ask { true, &m_askRow.trailing };
        CZ::AKFormSection m_sites { "Websites", &m_panes[2] };
        CZ::AKScroll m_sitesScroll { &m_sites.card };
        CZ::AKContainer m_sitesList { YGFlexDirectionColumn, false, &m_sitesScroll };
        CZ::AKText m_noSites { "", &m_sites.card };
        std::vector<std::unique_ptr<SiteRow>> m_siteRows;
        CZ::AKContainer m_sitesFooter { YGFlexDirectionRow, false, &m_panes[2] };
        CZ::AKButton m_removeAll { "Remove All…", &m_sitesFooter };

        CZ::MFileChooser m_fileChooser;
    };
}

#endif // VY_SETTINGSWINDOW_H
