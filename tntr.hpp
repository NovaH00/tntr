#pragma once

#include <iostream>
#include <ranges>
#include <format>
#include <chrono>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace tntr {

namespace detail {

using std::cout;
using std::chrono::seconds;
using std::chrono::milliseconds;
using Clock = std::chrono::steady_clock;
using Instant = std::chrono::time_point<Clock>;

inline std::string format_duration(std::chrono::seconds duration) {
    using namespace std::chrono;

    bool negative = duration.count() < 0;
    seconds d = negative ? seconds(-duration.count()) : duration;

    auto h = duration_cast<hours>(d);
    auto m = duration_cast<minutes>(d - h);
    auto s = duration_cast<seconds>(d - h - m);

    std::string sign = negative ? "-" : "";

    if (h.count() == 0)
        return std::format("{}{:02}:{:02}", sign, m.count(), s.count());

    return std::format("{}{:02}:{:02}:{:02}", sign, h.count(), m.count(), s.count());
}

inline std::string format_number(double value, int precision = 1) {
    constexpr std::array suffixes{
        "", "K", "M", "B", "T", "Q"
    };

    std::size_t suffix = 0;

    while (std::abs(value) >= 1000.0 && suffix < suffixes.size() - 1) {
        value /= 1000.0;
        ++suffix;
    }

    return std::format(
        "{:.{}f}{}",
        value,
        precision,
        suffixes[suffix]
    );
}

inline std::string format_progress_string(
    int64_t current_iterations,
    int64_t max_iterations,
    seconds current_duration,
    seconds remaining_duration,
    double item_per_seconds,
    int bar_size = 20
) {
    std::string result;

    double percentage = max_iterations > 0
        ? static_cast<double>(current_iterations) / static_cast<double>(max_iterations)
        : 0.0;

    result += std::format("{:3}% ", int(percentage * 100));

    int current_bar_size = int(percentage * bar_size);
    result += std::format(
        "[{}{}] ",
        std::string(current_bar_size, '#'),
        std::string(bar_size - current_bar_size, '-')
    );

    result += std::format(
        "{}/{} ",
        format_number(current_iterations, 2),
        format_number(max_iterations, 2)
    );

    result += std::format(
        "{}<{} ",
        format_duration(current_duration),
        format_duration(remaining_duration)
    );

    result += std::format(
        "({} items/s)",
        format_number(item_per_seconds, 4)
    );
    return result;
}

} // namespace detail

using detail::Clock;
using detail::Instant;
using detail::seconds;
using detail::cout;
using detail::format_progress_string;

template <typename V>
concept SizedView =
    std::ranges::view<V> &&
    std::ranges::sized_range<V>;

template<SizedView V>
class progress : public std::ranges::view_interface<progress<V>> {
    static constexpr int64_t LOG_INTERVAL_NS = 10'000'000; // 10 ms
    static constexpr int64_t CHECK_TARGET_NS = 1'000'000;  // aim to check clock ~1/ms
private:
    V m_base;
    std::optional<std::ranges::iterator_t<V>> m_end;

    int64_t m_base_length = 0;
    int64_t m_processed = 0;
    int64_t m_next_check = 0;
    int64_t m_last_check_processed = 0;
    std::optional<Instant> m_start_instant;
    std::optional<Instant> m_last_update;
    std::optional<Instant> m_last_check;
    bool m_finished = false;
public:
    progress() requires std::default_initializable<V> = default;

    explicit progress(V base);

    template <std::ranges::viewable_range R>
    progress(R&& range);

private:
    void render();
    void tick();
    void finish();
    void start();
    void prepare();

private:
    class Iterator {
        progress* m_parent;
        std::ranges::iterator_t<V> m_current;
    public:
        using Item = std::ranges::range_value_t<V>;

        Iterator(
            progress* parent,
            std::ranges::iterator_t<V> current
        ): m_parent(parent), m_current(current) {}

        decltype(auto) operator*() const {
            return *m_current;
        }

        Iterator& operator++() {
            ++m_current;
            ++m_parent->m_processed;

            if (m_current == *m_parent->m_end) {
                m_parent->finish();
            } else {
                m_parent->tick();
            }

            return *this;
        }

        void operator++(int) {
            ++(*this);
        }

        bool operator==(const Iterator& other) const {
            return m_current == other.m_current;
        }

    };

public:
    auto begin();
    auto end();
};

template <std::ranges::viewable_range R>
progress(R&&) -> progress<std::views::all_t<R>>;

template<SizedView V>
progress<V>::progress(V base)
: m_base(std::move(base))
{
    m_base_length = static_cast<int64_t>(std::ranges::size(m_base));
    m_end = std::ranges::end(m_base);
}

template<SizedView V>
template <std::ranges::viewable_range R>
progress<V>::progress(R&& range) :
    m_base(std::views::all(std::forward<R>(range)))
{
    m_base_length = static_cast<int64_t>(std::ranges::size(m_base));
    m_end = std::ranges::end(m_base);
}


template<SizedView V>
void progress<V>::render() {
    if (!m_start_instant)
        return;

    auto now = Clock::now();

    double elapsed_seconds =
        std::chrono::duration<double>(now - *m_start_instant).count();
    auto running_duration = seconds(static_cast<int64_t>(elapsed_seconds));

    auto processed = static_cast<double>(m_processed);
    auto remaining = static_cast<double>(m_base_length) - processed;

    seconds remaining_duration{0};
    double items_per_second = 0.0;

    if (processed > 0.0 && elapsed_seconds > 0.0) {
        items_per_second = processed / elapsed_seconds;
        remaining_duration = std::chrono::duration_cast<seconds>(
            std::chrono::duration<double>(remaining / items_per_second)
        );
    }

    auto out_str = format_progress_string(
        m_processed,
        m_base_length,
        running_duration,
        remaining_duration,
        items_per_second
    );

    cout << out_str << "\r" << std::flush;
    m_last_update = now;
}

template <SizedView V>
void progress<V>::tick() {
    if (m_processed < m_next_check)
        return;

    auto now = Clock::now();

    auto since_check_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
        now - *m_last_check
    ).count();

    auto since_render_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
        now - *m_last_update
    ).count();

    if (since_render_ns >= LOG_INTERVAL_NS)
        render();

    // Adapt how many items we skip between clock reads so we
    // measure the clock only about once per CHECK_TARGET_NS.
    auto items_since_check = m_processed - m_last_check_processed;
    int64_t stride = 1;
    if (since_check_ns > 0) {
        stride = items_since_check * CHECK_TARGET_NS / since_check_ns;
        if (stride < 1)
            stride = 1;
    } else {
        stride = items_since_check * 1000;
    }

    m_last_check = now;
    m_last_check_processed = m_processed;
    m_next_check = m_processed + stride;
}

template <SizedView V>
void progress<V>::finish() {
    if (m_finished)
        return;
    m_finished = true;
    render();
    cout << "\n\033[?25h" << std::flush;
}

template <SizedView V>
void progress<V>::start() {
    auto now = Clock::now();
    m_start_instant = now;
    m_last_update = now;
    m_last_check = now;
    m_last_check_processed = 0;
    m_next_check = 0;
    cout << "\033[?25l" << std::flush;
}

template <SizedView V>
void progress<V>::prepare() {
    if (!m_end) {
        m_base_length = static_cast<int64_t>(std::ranges::size(m_base));
        m_end = std::ranges::end(m_base);
    }
}

template <SizedView V>
auto progress<V>::begin() {
    prepare();
    m_processed = 0;
    m_finished = false;
    start();
    return Iterator(this, std::ranges::begin(m_base));
}

template <SizedView V>
auto progress<V>::end() {
    prepare();
    return Iterator(this, *m_end);
}

} // namespace tntr
