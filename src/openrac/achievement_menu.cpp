#include "achievement_menu.hpp"
#include "launcher_summary.hpp"

#include <openrac/mod.hpp>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <fstream>
#include <string_view>

namespace achievements {
namespace {

constexpr std::array<const char*, 3> icon_names{"earned", "locked", "hidden"};
constexpr std::array<const char*, 3> icon_art{
    R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24"><path fill="#ff8000" d="M12 1.5l3.2 6.8 7.4 1-5.3 5.2 1.3 7.5-6.6-3.6-6.6 3.6 1.3-7.5-5.3-5.2 7.4-1z"/></svg>)svg",
    R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24"><path fill="none" stroke="#ffffff" stroke-width="2" d="M12 3l9 9-9 9-9-9z"/></svg>)svg",
    R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24"><path fill="none" stroke="#ffffff" stroke-width="2" d="M8 10V7a4 4 0 0 1 8 0v3"/><rect x="5" y="10" width="14" height="11" rx="2" fill="#ffffff"/></svg>)svg",
};
struct Tier { Grade grade; const char* label; };
constexpr Tier tiers[] = {
    {Grade::bronze, "Bronze"}, {Grade::silver, "Silver"},
    {Grade::gold, "Gold"}, {Grade::platinum, "Platinum"},
};

bool same_counter(const std::optional<Progress>& a, const std::optional<Progress>& b) {
    if (!a || !b) return a.has_value() == b.has_value();
    return a->current == b->current && a->total == b->total;
}

std::string tally(const Progress& count) {
    return std::to_string(count.current) + '/' + std::to_string(count.total);
}

bool consume(std::string_view& input, std::string_view prefix) {
    if (input.substr(0, prefix.size()) != prefix) return false;
    input.remove_prefix(prefix.size());
    return true;
}

bool read_number(std::string_view& input, std::uint64_t& number) {
    const auto end = input.data() + input.size();
    const auto parsed = std::from_chars(input.data(), end, number);
    if (parsed.ec != std::errc{}) return false;
    input.remove_prefix(static_cast<std::size_t>(parsed.ptr - input.data()));
    return true;
}

} // namespace

AchievementMenu::Counters AchievementMenu::read_counters(const std::filesystem::path& path) {
    Counters counters{};
    std::error_code error;
    if (path.empty() || std::filesystem::file_size(path, error) > 64 * 1024 || error) return counters;
    std::ifstream file(path);
    std::string line;
    if (!std::getline(file, line) || line != R"({"version":1,"trophies":[)") return counters;

    // The version-1 writer emits one trophy per line, with progress as its last field.
    // Trust the profile for unlocks and use this cache only until the first live snapshot.
    const auto& trophies = catalog();
    while (std::getline(file, line)) {
        std::string_view row(line);
        if (!consume(row, R"({"id":")")) continue;
        const auto id = row.substr(0, row.find('"'));
        constexpr std::string_view prefix = R"(,"progress":{"current":)";
        const auto start = row.rfind(prefix);
        if (start == std::string_view::npos) continue;
        row.remove_prefix(start + prefix.size());
        Progress count;
        if (!read_number(row, count.current) || !consume(row, R"(,"total":)")
            || !read_number(row, count.total) || (row != "}}" && row != "}},")
            || count.total == 0 || count.current > count.total) continue;
        const auto trophy = std::find_if(trophies.begin(), trophies.end(), [id](const Trophy& entry) {
            return id == entry.id;
        });
        if (trophy != trophies.end()) counters[static_cast<std::size_t>(trophy - trophies.begin())] = count;
    }
    return counters;
}

void AchievementMenu::start(const Profile& profile, const std::filesystem::path& summary_path) {
    const auto& api = mod_.api();
    // Keep the manifest's existing ABI floor. Check the table bounds before reading optional slots.
    if (api.api_minor < 10 || api.size < offsetof(openrac_api, developer_menu_set_label)
            + sizeof(api.developer_menu_set_label)
        || !api.developer_menu || !api.developer_menu_set_label || !api.on_tick_boundary) return;

    styled_ = mod_.has_menu_look() && api.developer_menu_look;
    try {
        mod_.on_tick_boundary([this](std::uint32_t) { refresh(); });
    } catch (const openrac::Error&) {
        return;
    }

    earned_ = profile.unlocked;
    counters_ = read_counters(summary_path);
    for (std::size_t i = 0; i < trophy_count; ++i) {
        if (earned_[i] && counters_[i]) counters_[i]->current = counters_[i]->total;
    }

    std::array<std::string, trophy_count + 1> labels;
    std::array<openrac_developer_menu_item, trophy_count + 1> items{};
    labels[0] = label(trophy_count);
    items[0] = {labels[0].c_str(), nullptr, trophy_count + 1, nullptr};
    std::size_t next = 1;
    for (const auto& tier : tiers) {
        for (std::size_t i = 0; i < trophy_count; ++i) {
            if (catalog()[i].grade != tier.grade) continue;
            labels[next] = label(i);
            items[next] = {labels[next].c_str(), nullptr, static_cast<std::uint32_t>(i + 1), tier.label};
            ++next;
        }
    }
    if (api.developer_menu(mod_.handle(), "Achievements", items.data(),
                           static_cast<std::uint32_t>(items.size())) != OPENRAC_HOOK_OK) return;
    active_ = true;

    if (styled_ && api.api_minor >= 13 && api.size >= offsetof(openrac_api, touch_icon) + sizeof(api.touch_icon)
        && api.touch_icon) {
        for (std::size_t i = 0; i < icons_.size(); ++i) {
            const std::string name = std::string(mod_id_) + '-' + icon_names[i];
            if (mod_.touch_icon(name.c_str(), icon_art[i])) icons_[i] = name;
        }
    }
    if (styled_) {
        for (std::size_t i = 0; i <= trophy_count; ++i) set_look(i);
    }
    shown_earned_ = earned_;
    shown_counters_ = counters_;
}

void AchievementMenu::observe(const Profile& profile, const Snapshot& snapshot, const std::string& campaign) {
    if (!active_) return;
    earned_ = profile.unlocked;
    for (std::size_t i = 0; i < trophy_count; ++i) {
        counters_[i] = display_progress(profile, &snapshot, campaign, i);
    }
    pending_ = true;
}

std::string AchievementMenu::label(std::size_t index) const {
    if (index == trophy_count) {
        return std::to_string(earned_.count()) + " of " + std::to_string(trophy_count) + " trophies earned";
    }
    const auto& trophy = catalog()[index];
    const bool hidden = trophy.hidden && !earned_[index];
    std::string label;
    if (!styled_) {
        label = earned_[index] ? "Earned" : "Locked";
        if (!hidden && counters_[index]) label += " " + tally(*counters_[index]);
        label += " | ";
    }
    if (hidden) return label + "Hidden trophy";
    label += trophy.name;
    label += " - ";
    label += trophy.description;
    return label;
}

void AchievementMenu::set_look(std::size_t index) {
    const auto action = static_cast<std::uint32_t>(index + 1);
    if (index == trophy_count) {
        const auto earned = earned_.count();
        const auto percent = std::to_string(earned * 100 / trophy_count) + '%';
        mod_.menu_look(action, OPENRAC_DEVELOPER_MENU_INFO, percent.c_str(),
                       static_cast<float>(earned) / trophy_count);
        return;
    }
    const bool earned = earned_[index];
    const bool hidden = catalog()[index].hidden && !earned;
    const auto count = hidden ? std::nullopt : counters_[index];
    std::string status = earned ? "Earned" : "Locked";
    if (count) status += "  " + tally(*count);
    const float bar = count ? static_cast<float>(count->current) / static_cast<float>(count->total) : -1.0f;
    const auto flags = OPENRAC_DEVELOPER_MENU_INFO | (earned ? 0u : OPENRAC_DEVELOPER_MENU_LOCKED);
    mod_.menu_look(action, flags, status.c_str(), bar, icons_[earned ? 0 : hidden ? 2 : 1].c_str());
}

void AchievementMenu::refresh() {
    if (!active_) return;
    const auto& api = mod_.api();
    if (!styled_ && api.take_developer_menu_action) {
        // Older menus queue presses on plain rows. This collection has no actions.
        while (api.take_developer_menu_action(mod_.handle()) != 0) {}
    }
    if (!pending_) return;
    if (earned_.count() != shown_earned_.count()) {
        api.developer_menu_set_label(mod_.handle(), trophy_count + 1, label(trophy_count).c_str());
        if (styled_) set_look(trophy_count);
    }
    for (std::size_t i = 0; i < trophy_count; ++i) {
        const bool earned_changed = earned_[i] != shown_earned_[i];
        if (!earned_changed && same_counter(counters_[i], shown_counters_[i])) continue;
        if (!styled_ || (earned_changed && catalog()[i].hidden)) {
            api.developer_menu_set_label(mod_.handle(), static_cast<std::uint32_t>(i + 1), label(i).c_str());
        }
        if (styled_) set_look(i);
    }
    shown_earned_ = earned_;
    shown_counters_ = counters_;
    pending_ = false;
}

} // namespace achievements
