#pragma once

#include <memory>
#include <string>
#include <string_view>

struct ImGuiTextFilter;

namespace scoof::ui {
    // A box to type a filter in, and what passes it: words separated by commas, of which a
    // text must hold one, each but those of a leading '-', which it must hold none of, as
    // "BTC,ETH" or "-SWAP". Nothing typed passes everything.
    class TextFilter final {
    public:
        TextFilter();
        TextFilter(TextFilter&&) noexcept;
        TextFilter& operator=(TextFilter&&) noexcept;
        ~TextFilter();

        // Draws the box, the rest of the line wide, showing `hint` while it is empty: true the
        // frame what is typed in it changes.
        bool draw(std::string_view hint);

        [[nodiscard]]
        bool passes(std::string_view text) const;

        // What is typed in it, as if it were typed, cut at what its box holds, 255 bytes.
        void set(std::string_view typed);

        [[nodiscard]]
        std::string typed() const;

    private:
        std::unique_ptr<ImGuiTextFilter> _filter;
    };
}
