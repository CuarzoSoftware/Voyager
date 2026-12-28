#ifndef VY_DOWNLOADSPOPOVER_H
#define VY_DOWNLOADSPOPOVER_H

#include <CZ/AK/Nodes/AKButton.h>
#include <CZ/AK/Nodes/AKContainer.h>
#include <CZ/AK/Nodes/AKScroll.h>
#include <CZ/AK/Nodes/AKText.h>
#include <CZ/Marco/Roles/MPopover.h>
#include <memory>
#include <vector>

namespace VY
{
    /// The downloads, with their progress.
    class DownloadsPopover final : public CZ::MPopover
    {
    public:
        DownloadsPopover() noexcept;
        ~DownloadsPopover() noexcept;
        void update() noexcept; ///< They changed

    private:
        class Row;
        CZ::AKContainer m_header { YGFlexDirectionRow, false, &content };
        CZ::AKText m_title { "Downloads", &m_header };
        CZ::AKContainer m_space { YGFlexDirectionRow, false, &m_header };
        CZ::AKButton m_clear { "Clear", &m_header };
        CZ::AKScroll m_scroll { &content };
        CZ::AKContainer m_list { YGFlexDirectionColumn, false, &m_scroll };
        std::vector<std::unique_ptr<Row>> m_rows;
    };
}

#endif // VY_DOWNLOADSPOPOVER_H
