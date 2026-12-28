#ifndef VY_SUGGESTIONS_H
#define VY_SUGGESTIONS_H

#include <App/Library.h>
#include <CZ/AK/Effects/AKBackgroundBlurEffect.h>
#include <CZ/AK/Nodes/AKRoundSolidColor.h>
#include <CZ/Core/CZSignal.h>
#include <memory>
#include <string>
#include <vector>

namespace VY
{
    /// The panel under the address field while it's typed in: a search, and the bookmarks and pages visited that match.
    class Suggestions final : public CZ::AKRoundSolidColor
    {
    public:
        Suggestions(CZ::AKNode *parent) noexcept;
        ~Suggestions() noexcept;

        /// Shows the ones for @p text. Hidden if it's empty.
        void setText(const std::string &text) noexcept;

        void step(int by) noexcept;                 ///< Selects the next one (or a previous one)
        std::string selected() const noexcept;      ///< Its address, empty if none is selected
        CZ::CZSignal<const std::string&> onChosen;  ///< Clicked: its address

    private:
        class Row;
        void select(int index) noexcept;
        void addTitle(const std::string &title) noexcept;

        CZ::AKBackgroundBlurEffect m_blur;
        std::vector<std::unique_ptr<CZ::AKNode>> m_titles;
        std::vector<std::unique_ptr<Row>> m_rows;
        int m_selected { -1 };
    };
}

#endif // VY_SUGGESTIONS_H
