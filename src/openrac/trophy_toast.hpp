#pragma once

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>

struct openrac_overlay;
struct openrac_api;
struct openrac_mod;

namespace achievements::runtime {

// A deliberately small, serial overlay for achievement unlock feedback.
class TrophyToast {
public:
    explicit TrophyToast(std::filesystem::path icon_directory, const openrac_api* api = nullptr, openrac_mod* mod = nullptr);
    ~TrophyToast();

    TrophyToast(const TrophyToast&) = delete;
    TrophyToast& operator=(const TrophyToast&) = delete;
    TrophyToast(TrophyToast&&) noexcept;
    TrophyToast& operator=(TrophyToast&&) noexcept;

    void enqueue(std::size_t trophy_index, bool preview = false);
    bool enqueue_preview_sequence();
    std::optional<std::size_t> active_index() const;
    void clear();
    // True on the first rendered frame of a toast.
    bool draw(const openrac_overlay& overlay,
              std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace achievements::runtime
