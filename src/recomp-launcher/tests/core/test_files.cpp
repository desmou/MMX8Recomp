// Settings kept in a game's own TOML files (core/toml.h, Store::File), with a made-up table: how each value is found
// and written, and that the rest of a file stays as it was. tests/test_core.py builds and runs it.
#include "settings.h"
#include "toml.h"
#include <cstdio>
#include <string>
#include <vector>

// The tables below leave out the fields they do not use, as the generated ones never do.
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"

static int checks = 0, failures = 0;
#define CHECK(x) do { ++checks; if (!(x)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); ++failures; } } while (0)

namespace {
using core::Assign;
using core::Choice;
using core::Setting;
using core::Store;

// [video] in "settings", a feature block in "state", as a runtime keeps them.
constexpr Choice renderer_choices[] = {
    {"Hardware", "1", "", "", "", "opengl", "\"opengl\""},
    {"Software", "0", "", "", "", "software", "\"software\""},
    {"Other hardware", "2", "", "", "", "vulkan", "\"vulkan\"", {}, {}, true},
};
constexpr Choice window_choices[] = {
    {"Windowed", "0", "", "", "", "--windowed", "0"},
    {"Fullscreen", "1", "true", "", "", "--fullscreen", "1"},
    {"Exclusive", "2", "", "", "", "--fullscreen", "2"},
};
constexpr Choice scale_choices[] = {
    {"The window's", "0", "", "", "", "display", "\"display\""},
    {"1x", "1"}, {"2x", "2"}, {"3x", "3"}, {"4x", "4"},
};
// Four keys for one setting: the choice whose conditions all hold and are the most wins.
constexpr Assign g_false[] = {{"settings", "video.geometry", "false"}};
constexpr Assign g_p_false[] = {{"settings", "video.geometry", "!false"}, {"settings", "video.perspective", "false"}};
constexpr Assign g_p[] = {{"settings", "video.geometry", "!false"}, {"settings", "video.perspective", "!false"}};
constexpr Assign all4[] = {{"settings", "video.geometry", "!false"}, {"settings", "video.perspective", "!false"},
                           {"settings", "video.cpu", "true"}, {"settings", "video.culling", "true"}};
constexpr Assign set0[] = {{"settings", "video.geometry", "false"}, {"settings", "video.perspective", "false"},
                           {"settings", "video.cpu", "false"}, {"settings", "video.culling", "false"}};
constexpr Assign set1[] = {{"settings", "video.geometry", "true"}, {"settings", "video.perspective", "false"},
                           {"settings", "video.cpu", "false"}, {"settings", "video.culling", "false"}};
constexpr Assign set2[] = {{"settings", "video.geometry", "true"}, {"settings", "video.perspective", "true"},
                           {"settings", "video.cpu", "false"}, {"settings", "video.culling", "false"}};
constexpr Assign set3[] = {{"settings", "video.geometry", "true"}, {"settings", "video.perspective", "true"},
                           {"settings", "video.cpu", "true"}, {"settings", "video.culling", "true"}};
constexpr Choice steady_choices[] = {
    {"All", "3", "", "", "", "full", "", set3, all4},
    {"Both", "2", "", "", "", "on", "", set2, g_p},
    {"Geometry", "1", "", "", "", "geometry", "", set1, g_p_false},
    {"Off", "0", "", "", "", "off", "", set0, g_false},
};
// A feature that is on when the file does not say, with a strength that is medium when it does not say.
constexpr Assign rumble_absent[] = {{"state", "@test.rumble/rumble.enabled", "true"},
                                    {"state", "@test.rumble/rumble.values.strength", "\"medium\""}};
constexpr Assign r_off[] = {{"state", "@test.rumble/rumble.enabled", "!true"}};
constexpr Assign r_on[] = {{"state", "@test.rumble/rumble.enabled", "true"}};
constexpr Assign r_low[] = {{"state", "@test.rumble/rumble.enabled", "true"}, {"state", "@test.rumble/rumble.values.strength", "low"}};
constexpr Assign r_high[] = {{"state", "@test.rumble/rumble.enabled", "true"}, {"state", "@test.rumble/rumble.values.strength", "high"}};
constexpr Assign w_off[] = {{"state", "@test.rumble/rumble.enabled", "false"}};
constexpr Assign w_low[] = {{"state", "@test.rumble/rumble.enabled", "true"}, {"state", "@test.rumble/rumble.values.strength", "\"low\""}};
constexpr Assign w_medium[] = {{"state", "@test.rumble/rumble.enabled", "true"}, {"state", "@test.rumble/rumble.values.strength", "\"medium\""}};
constexpr Assign w_high[] = {{"state", "@test.rumble/rumble.enabled", "true"}, {"state", "@test.rumble/rumble.values.strength", "\"high\""}};
constexpr Choice rumble_choices[] = {
    {"Medium", "2", "", "", "", "medium", "", w_medium, r_on},
    {"High", "3", "", "", "", "high", "", w_high, r_high},
    {"Low", "1", "", "", "", "low", "", w_low, r_low},
    {"Off", "0", "", "", "", "off", "", w_off, r_off},
};
// A rate in a feature, with threads in the other file following it.
constexpr Assign f_absent[] = {{"state", "@test.rate/rate.values.frame-rate", "\"display\""}};
constexpr Assign f_off[] = {{"state", "@test.rate/rate.enabled", "!true"}};
constexpr Assign f_display[] = {{"state", "@test.rate/rate.enabled", "true"}, {"state", "@test.rate/rate.values.frame-rate", "display"}};
constexpr Assign f_120[] = {{"state", "@test.rate/rate.enabled", "true"}, {"state", "@test.rate/rate.values.frame-rate", "120"}};
constexpr Assign fw_off[] = {{"state", "@test.rate/rate.enabled", "false"}, {"settings", "video.render_thread", "false"},
                             {"settings", "video.present_thread", "false"}};
constexpr Assign fw_display[] = {{"state", "@test.rate/rate.enabled", "true"}, {"state", "@test.rate/rate.values.frame-rate", "\"display\""},
                                 {"settings", "video.render_thread", "true"}, {"settings", "video.present_thread", "true"}};
constexpr Assign fw_120[] = {{"state", "@test.rate/rate.enabled", "true"}, {"state", "@test.rate/rate.values.frame-rate", "\"120\""},
                             {"settings", "video.render_thread", "true"}, {"settings", "video.present_thread", "true"}};
constexpr Choice rate_choices[] = {
    {"Original", "0", "", "", "", "off", "", fw_off, f_off},
    {"The screen's", "-1", "", "", "", "display", "", fw_display, f_display},
    {"120 fps", "120", "", "", "", "", "", fw_120, f_120},
};
constexpr Choice lines_choices[] = {{"Off", "0", "", "", "", "off", "false"}, {"On", "1", "", "", "", "on", "true"}};

constexpr Setting table[] = {
    {"window", "Window mode", core::Page(1), 0, Store::File, "video.fullscreen", window_choices, 0, {}, core::Automatic::None,
     true, false, "settings"},
    {"renderer", "Renderer", core::Page(1), 1, Store::File, "video.renderer", renderer_choices, 0, {}, core::Automatic::None,
     true, true, "settings"},
    {"resolution", "Resolution", core::Page(1), 2, Store::File, "video.internal_resolution", scale_choices, 4,
     {1, 32, 0, 0, "", "{}x", 12}, core::Automatic::Scale, true, true, "settings", "{}x", true},
    {"steady", "Steady", core::Page(2), 0, Store::File, "", steady_choices, 1, {}, core::Automatic::None, true, true, "settings"},
    {"rumble", "Rumble", core::Page(4), 0, Store::File, "", rumble_choices, 0, {}, core::Automatic::None, true, true, "state",
     "", false, rumble_absent},
    {"fps", "Frame rate", core::Page(1), 3, Store::File, "@test.rate/rate.values.frame-rate", rate_choices, 0,
     {1, 1000, 0, 0, "", "{} fps", 0, {}, 1}, core::Automatic::None, true, true, "state", "", true, f_absent},
    {"lines", "Scanlines", core::Page(2), 1, Store::File, "video.scanlines", lines_choices, 0, {}, core::Automatic::None,
     true, true, "settings"},
};

core::Values values(std::vector<std::string> v) { return core::Values{std::move(v)}; }
core::Values standard() { return core::defaults(table, {}, 240); }
core::Values read(const std::string& settings, const std::string& state) {
    return core::read(table, core::Texts{{"settings", settings}, {"state", state}}, standard());
}
}

int main() {
    using core::toml::get;
    using core::toml::set;
    // Tables, comments, quotes and the last line that says it.
    const std::string video = "# made by the game\nsettings_format = 2\n\n[video]\nrenderer = \"software\" # kept\nscale = 3\n"
                              "scale = 4\n\n[audio]\nvolume = 7 # loud\n";
    CHECK(get(video, "video.renderer") == "software");
    CHECK(get(video, "video.scale") == "4");
    CHECK(get(video, "audio.volume") == "7");
    CHECK(get(video, "settings_format") == "2");
    CHECK(!get(video, "video.volume"));
    CHECK(!get(video, "other.scale"));
    CHECK(set(video, "video.renderer", "\"opengl\"") ==
          "# made by the game\nsettings_format = 2\n\n[video]\nrenderer = \"opengl\"\nscale = 3\nscale = 4\n\n[audio]\nvolume = 7 # loud\n");
    CHECK(set(video, "video.vsync", "\"on\"") ==
          "# made by the game\nsettings_format = 2\n\n[video]\nrenderer = \"software\" # kept\nscale = 3\nscale = 4\nvsync = \"on\"\n"
          "\n[audio]\nvolume = 7 # loud\n");
    CHECK(set("a = 1\r\n", "video.vsync", "\"on\"") == "a = 1\n\n[video]\nvsync = \"on\"\n");
    CHECK(set("", "video.vsync", "\"on\"") == "[video]\nvsync = \"on\"\n");
    CHECK(set("[video]\n", "video.vsync", "\"on\"") == "[video]\nvsync = \"on\"\n");
    CHECK(set("[video]\n# a note\n[audio]\n", "video.vsync", "\"on\"") == "[video]\nvsync = \"on\"\n# a note\n[audio]\n");
    CHECK(set("x = 1\n[video]\n", "y", "2") == "x = 1\ny = 2\n[video]\n");
    CHECK(core::toml::normal("a\r\nb") == "a\nb\n");
    // [[feature]] blocks: found by package and id, their own keys before their subtables.
    const std::string state = "format_version = 2\n\n[[feature]]\npackage_id = \"test.wide\"\nid = \"wide\"\nenabled = true\n\n"
                              "[[feature]]\npackage_id = \"test.rate\"\nid = \"rate\"\nenabled = false\n[feature.values]\n"
                              "frame-rate = \"144\"\n[feature.resources]\nx = 1\n";
    CHECK(get(state, "@test.wide/wide.enabled") == "true");
    CHECK(get(state, "@test.rate/rate.enabled") == "false");
    CHECK(get(state, "@test.rate/rate.values.frame-rate") == "144");
    CHECK(!get(state, "@test.rate/rate.values.x"));
    CHECK(!get(state, "@test.wide/wide.values.frame-rate"));
    CHECK(!get(state, "@test.none/none.enabled"));
    CHECK(set(state, "@test.rate/rate.enabled", "true") ==
          "format_version = 2\n\n[[feature]]\npackage_id = \"test.wide\"\nid = \"wide\"\nenabled = true\n\n"
          "[[feature]]\npackage_id = \"test.rate\"\nid = \"rate\"\nenabled = true\n[feature.values]\n"
          "frame-rate = \"144\"\n[feature.resources]\nx = 1\n");
    CHECK(set(state, "@test.wide/wide.values.strength", "\"low\"") ==
          "format_version = 2\n\n[[feature]]\npackage_id = \"test.wide\"\nid = \"wide\"\nenabled = true\n\n[feature.values]\n"
          "strength = \"low\"\n[[feature]]\npackage_id = \"test.rate\"\nid = \"rate\"\nenabled = false\n[feature.values]\n"
          "frame-rate = \"144\"\n[feature.resources]\nx = 1\n");
    {
        auto added = set(set("format_version = 2\n", "@test.new/new.enabled", "true"), "@test.new/new.values.frame-rate", "\"120\"");
        CHECK(added == "format_version = 2\n\n[[feature]]\npackage_id = \"test.new\"\nid = \"new\"\nenabled = true\n"
                       "[feature.values]\nframe-rate = \"120\"\n");
    }

    // Reading: the defaults where the files say nothing, the choices by their literal or their words.
    CHECK(read("", "") == standard());
    CHECK(standard() == values({"0", "1", "4", "2", "2", "0", "0"}));
    CHECK(read("[video]\nfullscreen = true\nrenderer = \"vulkan\"\ninternal_resolution = \"12x\"\nscanlines = true\n", "") ==
          values({"1", "2", "12", "2", "2", "0", "1"}));
    CHECK(read("[video]\nfullscreen = 2\ninternal_resolution = \"display\"\n", "") == values({"2", "1", "0", "2", "2", "0", "0"}));
    CHECK(read("[video]\ninternal_resolution = \"33x\"\n", "").value[2] == "4");  // beyond what the game takes
    CHECK(read("[video]\ninternal_resolution = \"3\"\n", "").value[2] == "4");    // not in the setting's form
    CHECK(read("[video]\nrenderer = \"other\"\n", "").value[1] == "1");
    // Several keys: the most conditions that hold.
    CHECK(read("[video]\ngeometry = false\nperspective = false\n", "").value[3] == "0");
    CHECK(read("[video]\nperspective = false\n", "").value[3] == "1");
    CHECK(read("[video]\ncpu = true\nculling = true\n", "").value[3] == "3");
    CHECK(read("[video]\ncpu = true\n", "").value[3] == "2");
    // Defaults the game takes when the file is silent (absent), and a value that is no choice.
    CHECK(read("", "[[feature]]\npackage_id = \"test.rumble\"\nid = \"rumble\"\nenabled = yes\n").value[4] == "0");
    CHECK(read("", "[[feature]]\npackage_id = \"test.rumble\"\nid = \"rumble\"\n[feature.values]\nstrength = \"high\"\n").value[4] == "3");
    CHECK(read("", "[[feature]]\npackage_id = \"test.rumble\"\nid = \"rumble\"\n[feature.values]\nstrength = \"wild\"\n").value[4] == "2");
    CHECK(read("", "[[feature]]\npackage_id = \"test.rate\"\nid = \"rate\"\nenabled = true\n").value[5] == "-1");
    CHECK(read("", "[[feature]]\npackage_id = \"test.rate\"\nid = \"rate\"\nenabled = true\n[feature.values]\nframe-rate = \"120\"\n").value[5] == "120");
    CHECK(read("", "[[feature]]\npackage_id = \"test.rate\"\nid = \"rate\"\nenabled = true\n[feature.values]\nframe-rate = \"100\"\n").value[5] == "100");
    CHECK(read("", "[[feature]]\npackage_id = \"test.rate\"\nid = \"rate\"\nenabled = false\n[feature.values]\nframe-rate = \"100\"\n").value[5] == "0");
    CHECK(core::label_of(table[5], "100") == "100 fps");
    // (a rate the feature cannot take, as a number below the floor or no number, is read as the floor: 1 fps)
    for (auto rate : {"abc", "0", "-5", ""})
        CHECK(read("", std::string("[[feature]]\npackage_id = \"test.rate\"\nid = \"rate\"\nenabled = true\n[feature.values]\n"
                                   "frame-rate = \"") + rate + "\"\n").value[5] == "1");

    // Writing: only what changed, in the setting's form, in order.
    {
        core::Texts texts{{"settings", "settings_format = 2\n\n[video]\ninternal_resolution = \"4x\"\n"}, {"state", "format_version = 2\n"}};
        auto was = core::read(table, texts, standard());
        auto now = was;
        now.value[2] = "0";
        now.value[3] = "3";
        now.value[5] = "120";
        now.value[4] = "0";
        auto out = core::write(table, texts, was, now);
        CHECK(out["settings"] == "settings_format = 2\n\n[video]\ninternal_resolution = \"display\"\ngeometry = true\nperspective = true\n"
                                 "cpu = true\nculling = true\nrender_thread = true\npresent_thread = true\n");
        CHECK(out["state"] == "format_version = 2\n\n[[feature]]\npackage_id = \"test.rumble\"\nid = \"rumble\"\nenabled = false\n\n"
                              "[[feature]]\npackage_id = \"test.rate\"\nid = \"rate\"\nenabled = true\n[feature.values]\nframe-rate = \"120\"\n");
        CHECK(core::read(table, out, standard()) == now);
        auto back = was;
        back.value[2] = "7";
        CHECK(core::write(table, out, now, back)["settings"].find("internal_resolution = \"7x\"\n") != std::string::npos);
        CHECK(core::write(table, texts, was, was) == texts);
        CHECK(core::literal_of(table[1], "0") == "\"software\"" && core::literal_of(table[2], "3") == "\"3x\"" &&
              core::literal_of(table[0], "2") == "2");
    }

    // Play: two words, numbers past the list up to play_most, and a whole word the value's own choice has keeps it.
    {
        auto was = read("[video]\nfullscreen = 2\n", "");
        auto kept = was, run = was;
        std::vector<std::string> ignored;
        std::vector<std::string> args{"--renderer", "software", "--resolution=12", "--fullscreen"};
        CHECK(core::apply_play(table, args, kept, run, false, ignored).empty());
        CHECK(kept == values({"2", "0", "12", "2", "2", "0", "0"}));
        CHECK(run == values({"2", "0", "12", "2", "2", "0", "0"}));
        std::vector<std::string> windowed{"--windowed"};
        CHECK(core::apply_play(table, windowed, kept, run, false, ignored).empty());
        CHECK(kept.value[0] == "2" && run.value[0] == "0");
        std::vector<std::string> fullscreen{"--fullscreen"};
        CHECK(core::apply_play(table, fullscreen, kept, run, false, ignored).empty());
        CHECK(run.value[0] == "1");
        std::vector<std::string> beyond{"--resolution=13"};
        CHECK(core::apply_play(table, beyond, kept, run, false, ignored) == "--resolution=13");
        std::vector<std::string> leading{"--resolution=05"};
        CHECK(core::apply_play(table, leading, kept, run, false, ignored) == "--resolution=05");
        std::vector<std::string> words{"--resolution=display", "--steady=geometry", "--rumble=off", "--fps=display", "--lines=on"};
        CHECK(core::apply_play(table, words, kept, run, false, ignored).empty());
        CHECK(kept == values({"2", "0", "0", "1", "0", "-1", "1"}));
    }
    // Automatic: the screen's scale, from `least` to `most`.
    CHECK(core::defaults(table, {1920, 1080, 60}, 240, 2, 9).value[2] == "4");  // 5 is no choice of this table: the standard stays
    CHECK(core::defaults(table, {800, 600, 60}, 240, 2, 9).value[2] == "3");
    CHECK(core::defaults(table, {320, 240, 60}, 240, 2, 9).value[2] == "2");

    // settings.ini (a file whose name ends in .ini) as recomp-common's Ini class reads and writes it.
    {
        CHECK(core::ini::set("", "features.smooth_motion", "2") == "[features]\nsmooth_motion=2\n");
        const std::string text = "; made by the game\r\npreset=pure\r\n[features]\r\nsmooth_motion = 1\r\nsmooth_motion=2\r\n\r\n[menu]\r\nx=1";
        CHECK(core::ini::get(text, "features.smooth_motion") == "1");  // the first line counts
        CHECK(core::ini::get(text, "preset") == "pure");
        CHECK(!core::ini::get(text, "features.widescreen"));
        CHECK(!core::ini::get("[features]\nwidescreen=\n", "features.widescreen"));  // empty is none
        CHECK(core::ini::set(text, "features.smooth_motion", "0") ==
              "; made by the game\npreset=pure\n[features]\nsmooth_motion=0\nsmooth_motion=2\n\n[menu]\nx=1\n");
        // a new key after the section's last line (its empty line too, as Ini::set has it)
        CHECK(core::ini::set(text, "features.widescreen", "1") ==
              "; made by the game\npreset=pure\n[features]\nsmooth_motion = 1\nsmooth_motion=2\n\nwidescreen=1\n[menu]\nx=1\n");
        CHECK(core::ini::set("[menu]\nx=1\n", "features.widescreen", "1") == "[menu]\nx=1\n\n[features]\nwidescreen=1\n");
        CHECK(core::ini::set("[ features ]\n", "features.widescreen", "1") == "[ features ]\nwidescreen=1\n");
        CHECK(core::file_get("settings.ini", "[features]\nanalog_pad=2\n", "features.analog_pad") == "2");
        CHECK(core::file_get("settings", "[features]\nanalog_pad = 2\n", "features.analog_pad") == "2");  // TOML
        // a File setting of an INI file, with arguments for the game and words that leave it as it is
        static constexpr Choice wide_choices[] = {{"Original", "0"}, {"Widescreen", "1", "", "--widescreen", "", "--aspect=16:9"}};
        static constexpr Choice motion_choices[] = {{"Off", "0", "", "", "", "off"}, {"60", "1", "", "", "", "60"}, {"120", "2", "", "", "", "120"}};
        static constexpr Setting ini_table[] = {
            {"aspect", "Aspect ratio", 3, 0, Store::File, "features.widescreen", wide_choices, 0, {}, core::Automatic::None, true,
             true, "settings.ini"},
            {"smooth_motion", "Smooth motion", 3, 1, Store::File, "features.smooth_motion", motion_choices, 0, {},
             core::Automatic::None, true, true, "settings.ini", "", false, {}, "menu"},
        };
        core::Texts files{{"settings.ini", "[features]\nwidescreen=1\n"}};
        auto was = core::read(ini_table, files, values({"0", "0"}));
        CHECK(was == values({"1", "0"}));
        CHECK(core::game_arguments(ini_table, was) == std::vector<std::string>{"--widescreen"});
        auto kept = was, run = was;
        std::vector<std::string> ignored, play{"--smooth-motion=menu", "--aspect=16:9"};
        CHECK(core::apply_play(ini_table, play, kept, run, false, ignored).empty());
        CHECK(kept == was);
        std::vector<std::string> sixty{"--smooth-motion=60"};
        CHECK(core::apply_play(ini_table, sixty, kept, run, false, ignored).empty());
        auto out = core::write(ini_table, files, was, kept);
        CHECK(out["settings.ini"] == "[features]\nwidescreen=1\nsmooth_motion=1\n");
        // what an earlier launcher kept in launcher.ini goes to the file once, a value the choices lack leaving it as it is
        static constexpr Setting moved_table[] = {
            {"aspect", "Aspect ratio", 3, 0, Store::File, "features.widescreen", wide_choices, 0, {}, core::Automatic::None, true,
             true, "settings.ini", "", false, {}, "", "widescreen"},
            {"smooth", "Smooth motion", 3, 1, Store::File, "features.smooth_motion", motion_choices, 0, {},
             core::Automatic::None, true, true, "settings.ini", "", false, {}, "menu", "smooth_motion"},
        };
        core::Texts old{{"launcher", "disc=C:\\x.cue\r\nwidescreen=1\r\nsmooth_motion=-1\r\nfullscreen=1\r\n"}, {"settings.ini", ""}};
        CHECK(core::move_settings(moved_table, old));
        CHECK(old["launcher"] == "disc=C:\\x.cue\r\nfullscreen=1\r\n");
        CHECK(old["settings.ini"] == "[features]\nwidescreen=1\n");
        CHECK(!core::move_settings(moved_table, old));
        core::Texts both{{"launcher", "smooth_motion=2\n"}, {"settings.ini", "[features]\nsmooth_motion=0\n"}};
        CHECK(core::move_settings(moved_table, both) && both["launcher"].empty() && both["settings.ini"] == "[features]\nsmooth_motion=0\n");
        // an earlier launcher's values that are not the game's: its 1 (on) is the game's 0 (on)
        static constexpr Choice on_choices[] = {{"On", "0"}, {"Off", "1"}};
        static constexpr Setting inverted[] = {
            {"movies", "Movies", 3, 2, Store::File, "features.movie_pictures", on_choices, 0, {}, core::Automatic::None, true,
             true, "settings.ini", "", false, {}, "", "playstation_movies", "1=0|0=1"},
        };
        core::Texts on{{"launcher", "playstation_movies=1\n"}, {"settings.ini", ""}}, off{{"launcher", "playstation_movies=0\n"}, {"settings.ini", ""}};
        CHECK(core::move_settings(inverted, on) && on["settings.ini"] == "[features]\nmovie_pictures=0\n");
        CHECK(core::move_settings(inverted, off) && off["settings.ini"] == "[features]\nmovie_pictures=1\n");
        // an earlier version's keys of the game's own file, taken once (moves): the first that holds, while the setting's
        // own key has no value (an empty literal), and the key it came from emptied
        static constexpr Choice mode_choices[] = {{"Fit", "0"}, {"Whole pixels", "1"}, {"Stretch", "2"}};
        static constexpr core::Assign from_shape[] = {{"settings.ini", "features.display_shape", "2"}, {"settings.ini", "features.scaling_mode", ""}};
        static constexpr core::Assign from_scaling[] = {{"settings.ini", "features.display_scaling", "1"}, {"settings.ini", "features.scaling_mode", ""}};
        static constexpr core::Assign empty_shape[] = {{"settings.ini", "features.display_shape", ""}};
        static constexpr core::Assign empty_scaling[] = {{"settings.ini", "features.display_scaling", ""}, {"settings.ini", "features.display_gone", ""}};
        static constexpr core::Move mode_moves[] = {{from_shape, "2", empty_shape}, {from_scaling, "1", empty_scaling}};
        static constexpr Setting moving[] = {
            {"scaling_mode", "Scaling mode", 3, 0, Store::File, "features.scaling_mode", mode_choices, 0, {}, core::Automatic::None,
             true, true, "settings.ini", "", false, {}, "", "", "", mode_moves},
        };
        core::Texts both_old{{"launcher", ""}, {"settings.ini", "[features]\ndisplay_scaling=1\ndisplay_shape=2\n"}};
        CHECK(core::move_settings(moving, both_old) &&
              both_old["settings.ini"] == "[features]\ndisplay_scaling=1\ndisplay_shape=\nscaling_mode=2\n");
        CHECK(!core::move_settings(moving, both_old));
        // (an empty literal is not added where the file has no such key)
        core::Texts scaled{{"launcher", ""}, {"settings.ini", "[features]\ndisplay_scaling=1\n"}};
        CHECK(core::move_settings(moving, scaled) && scaled["settings.ini"] == "[features]\ndisplay_scaling=\nscaling_mode=1\n");
        core::Texts chosen{{"launcher", ""}, {"settings.ini", "[features]\ndisplay_shape=2\nscaling_mode=0\n"}};
        CHECK(!core::move_settings(moving, chosen));
        core::Texts none{{"launcher", ""}, {"settings.ini", ""}};
        CHECK(!core::move_settings(moving, none) && none["settings.ini"].empty());
    }

    std::printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
