#include "achievement_menu.hpp"
#include "launcher_summary.hpp"

#include <openrac/mod.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace achievements;

void require(bool pass, const char* message) {
    if (!pass) throw std::runtime_error(message);
}

struct Row {
    std::uint32_t action;
    std::string label, group, value, icon;
    std::uint32_t flags = 0;
    float bar = -1;
};

struct Host {
    std::vector<Row> rows;
    std::set<std::string> icons;
    openrac_tick_boundary_fn tick = nullptr;
    void* tick_user = nullptr;
    bool loading = true;
    bool in_tick = false;
    unsigned queued = 0;
    unsigned label_calls = 0;
    unsigned look_calls = 0;

    Row& row(std::size_t index) {
        const auto entry = std::find_if(rows.begin(), rows.end(), [index](const Row& r) {
            return r.action == index + 1;
        });
        require(entry != rows.end(), "missing trophy action");
        return *entry;
    }
    void refresh() {
        loading = false;
        in_tick = true;
        tick(tick_user, 1);
        in_tick = false;
    }
} host;

openrac_api menu_api() {
    openrac_api api{};
    api.size = sizeof(api);
    api.api_major = 1;
    api.api_minor = 42;
    api.on_tick_boundary = [](openrac_mod*, openrac_tick_boundary_fn callback, void* user) {
        require(host.loading, "tick registered outside load");
        host.tick = callback;
        host.tick_user = user;
        return OPENRAC_HOOK_OK;
    };
    api.developer_menu = [](openrac_mod*, const char* title, const openrac_developer_menu_item* items,
                            std::uint32_t count) {
        require(host.loading && std::string_view(title) == "Achievements" && host.rows.empty(),
                "invalid tab registration");
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto& item = items[i];
            host.rows.push_back({item.action, item.label, item.group ? item.group : "", {}, {}});
        }
        return OPENRAC_HOOK_OK;
    };
    api.take_developer_menu_action = [](openrac_mod*) -> std::uint32_t {
        require(host.in_tick, "action read outside tick");
        if (!host.queued) return 0;
        --host.queued;
        return 1;
    };
    api.developer_menu_set_label = [](openrac_mod*, std::uint32_t action, const char* text) {
        require(host.in_tick, "label written outside tick");
        host.row(action - 1).label = text;
        ++host.label_calls;
        return OPENRAC_HOOK_OK;
    };
    api.touch_icon = [](openrac_mod*, const char* name, const char* svg) {
        require(host.loading && std::string_view(svg).find("<svg") == 0, "invalid icon");
        require(host.icons.insert(name).second, "duplicate icon");
        return OPENRAC_HOOK_OK;
    };
    api.developer_menu_look = [](openrac_mod*, std::uint32_t action, const openrac_developer_menu_look* look) {
        require((host.loading || host.in_tick) && look && look->size == sizeof(*look), "invalid row look");
        auto& row = host.row(action - 1);
        row.flags = look->flags;
        row.value = look->value ? look->value : "";
        row.icon = look->icon ? look->icon : "";
        row.bar = look->progress;
        require(row.icon.empty() || host.icons.count(row.icon) == 1, "unregistered icon");
        ++host.look_calls;
        return OPENRAC_HOOK_OK;
    };
    return api;
}

void check_order() {
    const auto& trophies = catalog();
    require(host.rows.size() == trophies.size() + 1 && host.rows[0].group.empty(),
            "wrong number of trophy rows or missing summary");
    constexpr const char* groups[] = {"Bronze", "Silver", "Gold", "Platinum"};
    std::size_t row = 1;
    for (std::size_t tier = 0; tier < std::size(groups); ++tier) {
        for (std::size_t i = 0; i < trophies.size(); ++i) {
            if (trophies[i].grade != static_cast<Grade>(tier)) continue;
            require(host.rows[row].group == groups[tier] && host.rows[row].action == i + 1,
                    "viewer tier or trophy order changed");
            ++row;
        }
    }
}

void exercise(const std::filesystem::path& cache, std::size_t measured, std::size_t reveal, bool hidden,
              openrac_api api, bool styled) {
    host = {};
    openrac::Mod mod(&api, nullptr);
    AchievementMenu menu(mod, "test-achievements");
    Profile profile;
    menu.start(profile, cache);
    const auto& trophies = catalog();
    check_order();
    auto& count = host.row(trophies.size());
    auto& skill = host.row(measured);
    auto& target = host.row(reveal);
    require(host.tick && count.label == "0 of 35 trophies earned", "wrong starting completion");
    require(target.label.find(trophies[reveal].name) != std::string::npos || hidden,
            "ordinary locked trophy title omitted");
    if (hidden) {
        require(target.label.find("Hidden trophy") != std::string::npos
                    && target.label.find(trophies[reveal].name) == std::string::npos
                    && target.label.find(trophies[reveal].description) == std::string::npos,
                "hidden trophy leaked before earning");
    }
    if (styled) {
        require(count.value == "0%" && count.flags == OPENRAC_DEVELOPER_MENU_INFO && count.bar == 0,
                "completion meter setup");
        require(skill.value == "Locked  3/30" && std::abs(skill.bar - 0.1F) < 0.001F,
                "saved partial progress missing");
        require(target.flags == (OPENRAC_DEVELOPER_MENU_INFO | OPENRAC_DEVELOPER_MENU_LOCKED)
                    && target.icon == (hidden ? "test-achievements-hidden" : "test-achievements-locked"),
                "locked trophy styling");
    } else {
        require(skill.label.find("Locked 3/30") == 0 && host.look_calls == 0 && host.icons.empty(),
                "legacy progress fallback");
        host.queued = 2;
    }

    profile.unlocked.set(reveal);
    Snapshot snapshot;
    snapshot.skills.set(0).set(1).set(2).set(3).set(4).set(5);
    menu.observe(profile, snapshot, "fixture");
    require(count.label == "0 of 35 trophies earned", "row changed before tick boundary");
    host.refresh();
    require(target.label.find(trophies[reveal].name) != std::string::npos && host.queued == 0,
            "earned trophy was not revealed or legacy press was not drained");
    require(count.label == "1 of 35 trophies earned", "completion did not refresh");
    if (styled) {
        require(skill.value == "Locked  6/30" && std::abs(skill.bar - 0.2F) < 0.001F,
                "live progress missing");
        require(target.value == "Earned" && target.flags == OPENRAC_DEVELOPER_MENU_INFO
                    && target.icon == "test-achievements-earned",
                "earned trophy styling");
    } else {
        require(target.label.find("Earned") == 0 && skill.label.find("Locked 6/30") == 0,
                "legacy progress did not refresh");
    }
    const auto changes = host.look_calls + host.label_calls;
    menu.observe(profile, snapshot, "fixture");
    host.refresh();
    require(host.look_calls + host.label_calls == changes, "unchanged trophy rows were rebuilt");

    profile.unlocked.set(measured);
    menu.observe(profile, snapshot, "fixture");
    host.refresh();
    require(styled ? skill.bar == 1.0F && skill.value == "Earned  30/30"
                   : skill.label.find("Earned 30/30") == 0,
            "earned counter did not display complete");
}

} // namespace

int main(int argc, char** argv) try {
    require(argc == 2, "pass expected hidden-trophy count");
    const auto& trophies = catalog();
    const auto hidden_count = std::count_if(trophies.begin(), trophies.end(), [](const Trophy& trophy) {
        return trophy.hidden;
    });
    require(hidden_count == std::stoi(argv[1]), "PS3 hidden trophy count");
    const auto measured = std::find_if(trophies.begin(), trophies.end(), [](const Trophy& trophy) {
        return std::string_view(trophy.id) == "skillful" || std::string_view(trophy.id) == "super-skilled";
    });
    const auto reveal = std::find_if(trophies.begin(), trophies.end(), [hidden_count](const Trophy& trophy) {
        return hidden_count ? trophy.hidden : std::string_view(trophy.id) == "more-vandalism";
    });
    require(measured != trophies.end() && reveal != trophies.end(), "no fixture trophy");
    const auto measured_index = static_cast<std::size_t>(measured - trophies.begin());
    const auto reveal_index = static_cast<std::size_t>(reveal - trophies.begin());
    const auto token = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto cache = std::filesystem::path("achievement-menu-fixture-" + std::to_string(token) + ".json");
    struct RemoveFixture {
        std::filesystem::path path;
        ~RemoveFixture() { std::error_code error; std::filesystem::remove(path, error); }
    } cleanup{cache};
    Snapshot snapshot;
    snapshot.skills.set(0).set(1).set(2);
    {
        std::ofstream out(cache);
        require(static_cast<bool>(out << trophy_summary(Profile{}, &snapshot, "fixture")), "fixture write failed");
    }
    auto api = menu_api();
    exercise(cache, measured_index, reveal_index, reveal->hidden, api, true);
    api.size = offsetof(openrac_api, developer_menu_look);
    api.api_minor = 20;
    exercise(cache, measured_index, reveal_index, reveal->hidden, api, false);
    api = menu_api();
    api.developer_menu_look = nullptr;
    exercise(cache, measured_index, reveal_index, reveal->hidden, api, false);
    host = {};
    api.size = offsetof(openrac_api, developer_menu_set_label);
    openrac::Mod mod(&api, nullptr);
    AchievementMenu menu(mod, "test-achievements");
    menu.start(Profile{}, cache);
    require(!host.tick && host.rows.empty(), "truncated interface attempted menu registration");
    std::cout << "Tier order, completion, locked and earned trophies, cached and live progress, "
                 "and guarded menu API fallback passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
