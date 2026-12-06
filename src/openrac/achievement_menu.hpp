#pragma once

#include "achievements/core.hpp"

#include <tuple>
#include <type_traits>

namespace openrac { class Mod; }

namespace achievements {

class AchievementMenu {
public:
    AchievementMenu(openrac::Mod& mod, const char* mod_id) : mod_(mod), mod_id_(mod_id) {}

    void start(const Profile& profile, const std::filesystem::path& summary_path);
    void observe(const Profile& profile, const Snapshot& snapshot, const std::string& campaign);

private:
    static constexpr std::size_t trophy_count = std::tuple_size_v<
        std::remove_reference_t<decltype(catalog())>>;
    using Counters = std::array<std::optional<Progress>, trophy_count>;
    using Unlocks = std::bitset<trophy_count>;

    static Counters read_counters(const std::filesystem::path& path);
    void refresh();
    void set_look(std::size_t index);
    std::string label(std::size_t index) const;

    openrac::Mod& mod_;
    const char* mod_id_;
    std::array<std::string, 3> icons_;
    Unlocks earned_, shown_earned_;
    Counters counters_{}, shown_counters_{};
    bool active_ = false;
    bool styled_ = false;
    bool pending_ = false;
};

} // namespace achievements
