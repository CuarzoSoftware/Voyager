#ifndef VY_TABBAR_H
#define VY_TABBAR_H

#include <App/TabButton.h>
#include <CZ/AK/Nodes/AKContainer.h>
#include <CZ/AK/Nodes/AKSolidColor.h>
#include <CZ/Core/CZLinearAnimation.h>
#include <CZ/Core/CZSpringAnimation.h>
#include <memory>
#include <vector>

namespace VY
{
    /// Where the tabs go: the pinned ones first, all of the same width, and the others share the rest. They move and stretch
    /// to their places, except the one being dragged: it follows the pointer over the others, and bounces when it changes its
    /// size or is dropped. The ones it covers don't change.
    class TabBar final : public CZ::AKContainer
    {
    public:
        TabBar(CZ::AKNode *parent) noexcept;

        CZ::AKContainer tabs { YGFlexDirectionRow, false, this }; ///< Their parent: what separates them is over it

        /// @param buttons From left to right. It must be called again before any of them is destroyed, or see forget()
        /// @param width   The bar's, as it may not be laid out yet
        void arrange(std::vector<TabButton*> buttons, float width) noexcept;
        void forget(TabButton *tab) noexcept;

        /// @param x    The pointer's, in the bar
        /// @param grab Where the tab is held, from 0 (its left) to 1
        void drag(TabButton *tab, float x, float grab) noexcept;
        void drop() noexcept;

        bool dragging() const noexcept { return m_held; }

        size_t pinnedCount() const noexcept;
        float width() const noexcept { return m_width; }
        float wideWidth() const noexcept; ///< Of the ones that aren't pinned

    protected:
        void layoutEvent(const CZ::CZLayoutEvent &e) override;

    private:
        struct Span { float left { 0.f }, right { 0.f }; };
        struct Part { Span span; bool selected; }; ///< Of the bar: a tab, or where there's none
        struct Place { TabButton *tab; Span from, now, to; };

        Span target(size_t index) const noexcept;
        void retarget(bool animated) noexcept;
        void place() noexcept;
        Place *lifted() noexcept;
        Span aim(const Place &place) const noexcept;
        void bounce(const Place &place) noexcept;
        void restart() noexcept;
        void separate(const std::vector<Part> &parts) noexcept;

        std::vector<Place> m_places;
        /// Sunken, like the tabs that aren't selected.
        struct Gap
        {
            Gap(CZ::AKNode *parent) noexcept;
            CZ::AKSolidColor color;
            std::vector<std::unique_ptr<CZ::AKSolidColor>> shadow;
        };

        std::vector<std::unique_ptr<Gap>> m_gaps; // Where there's no tab
        std::vector<std::unique_ptr<CZ::AKSolidColor>> m_shadows; // The selected tab's over the ones at its sides, from the outside in on the left
        std::vector<std::unique_ptr<CZ::AKSolidColor>> m_lines;   // Between two that aren't selected
        CZ::CZLinearAnimation m_animation;

        CZ::CZSpringAnimation m_spring { 0., 1., 0., 40000., 0.6 }; // Of the lifted one
        TabButton *m_lifted { nullptr }; // Over the others: dragged, or on its way to its place
        bool m_held { false };           // Dragged
        Span m_aim, m_off;               // Where the lifted one goes, and how far from there it was when its spring started
        float m_width { 0.f }, m_dragX { 0.f }, m_grab { 0.f };
    };
}

#endif // VY_TABBAR_H
