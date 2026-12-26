"""Tests for graphics.py: reading the Video rows from the feature registry and the Lua option blocks."""

import unittest

import graphics

SOURCE = """
namespace {
    constexpr int kGlowDefault = 2;

    void SupportOn(Feature& feature, const bool d3d9, const bool d3d11, const bool d3d12, const bool vulkan,
                   const char* const reasonWhenNot)
    {
    }

    void RegisterSwitch(const char* key, const char* title, const char* console)
    {
      Feature feature;
      feature.key = key;
      feature.title = title;
      feature.console = console;
      feature.states = {{"<LOC _On>", "1", "1"}, {"<LOC _Off>", "0", "0"}};
      feature.defaultLevel = 0;
      SupportOn(feature, false, true, true, true, "no");
      RegisterFeature(feature);
    }

    const bool gRegistered = [] {
      {
        Feature feature;
        feature.key = "glow";
        feature.title = "Wide glow";
        feature.tip = "Light spills; "
                      "wide.";
        feature.console = "ren_Glow";
        feature.states = {{"<LOC _Off>", "off"}, {"Normal", "normal"}, {"<LOC opt_1>Strong", "strong"}};
        feature.defaultLevel = kGlowDefault;
        feature.needsRestart = true;
        feature.apis[static_cast<int>(Api::D3D11)].defaultLevel = 0;
        SupportOn(feature, false, true, false, true, "needs more");
        RegisterFeature(feature);
      }
      RegisterSwitch("foam", "Simulated foam", "ren_Foam");
      {
        Feature feature;
        feature.key = "scale";
        feature.title = "Render resolution";
        feature.states = {{"Default", "-1", "-1", &DefaultText}, {"100%", "100", "1"}};
        const std::string_view start = StartingStateKey(feature.key, DeviceClass::High);
        feature.defaultLevel =
          static_cast<int>(std::ranges::find(feature.states, start, &FeatureState::key) - feature.states.begin());
        RegisterFeature(feature);
      }
      render::Feature hills;
      hills.key = "hills";
      hills.title = "Hill Shadows";
      hills.states = {{"<LOC _Off>", "0", "0"}, {"<LOC _On>", "1", "1"}};
      hills.defaultLevel = 1;
      hills.apis[static_cast<int>(Api::Vulkan)].supported = true;
      render::RegisterFeature(hills);
      return true;
    }();
}
"""

LUA = """
-- FAF's own rows stay; this one's ours
do
    table.insert(video.items, position, {
        title = 'HDR lighting',
        key = 'hdr',
        type = 'toggle',
        default = 0,
        presetKeys = { original = 0, balanced = 0, enhanced = 0, high = 1 }, -- High: Film
        tip = 'The world is lit with room above white, '
            .. 'so the sun keeps its detail.',
        set = function(key, value)
            ConExecute('ren_HdrCurve 2')
            ConExecute('ren_Hdr ' .. value)
        end,
        custom = {
            states = {
                { text = 'Soft', key = 2 },
                { text = 'Film', key = 1 },
                { text = '<LOC _Off>', key = 0 },
            },
        },
    })
    table.insert(video.items, { title = "Weather", key = 'weather', type = 'toggle', default = 1, restart = true })
end
"""


class Registry(unittest.TestCase):
    def setUp(self):
        self.rows = {row["key"]: row for row in graphics.registered(SOURCE, {"kGlowDefault": 2}.get, {"scale": "-1"}.get)}

    def test_a_feature_has_its_texts_states_and_the_default_a_constant_names(self):
        glow = self.rows["glow"]
        self.assertEqual(
            (glow["title"], glow["tip"], glow["console"]), ("Wide glow", "Light spills; wide.", "ren_Glow")
        )
        self.assertEqual([state["text"] for state in glow["states"]], ["Off", "Normal", "Strong"])
        self.assertEqual((glow["default"], glow["restart"]), ("strong", True))

    def test_the_renderers_come_from_the_support_call_and_another_default_is_kept_by_renderer(self):
        self.assertEqual(self.rows["glow"]["renderers"], ["D3D11", "Vulkan"])
        self.assertEqual(self.rows["glow"]["defaults"], {"D3D11": "off"})
        self.assertEqual(self.rows["hills"]["renderers"], ["Vulkan"])

    def test_a_state_with_a_function_for_its_text_and_a_default_named_elsewhere_are_read(self):
        scale = self.rows["scale"]
        self.assertEqual([(s["text"], s["key"]) for s in scale["states"]], [("Default", "-1"), ("100%", "100")])
        self.assertEqual(scale["default"], "-1")

    def test_a_feature_filled_by_a_helper_is_read_from_the_helper_s_call(self):
        foam = self.rows["foam"]
        self.assertEqual((foam["title"], foam["console"], foam["default"]), ("Simulated foam", "ren_Foam", "1"))
        self.assertEqual(foam["renderers"], ["D3D11", "D3D12", "Vulkan"])


class LuaRows(unittest.TestCase):
    def setUp(self):
        self.rows = {row["key"]: row for row in graphics.lua_rows(LUA)}

    def test_a_row_has_its_joined_tip_states_default_presets_and_console_variables(self):
        hdr = self.rows["hdr"]
        self.assertEqual(hdr["tip"], "The world is lit with room above white, so the sun keeps its detail.")
        self.assertEqual(
            [(state["text"], state["key"]) for state in hdr["states"]], [("Soft", "2"), ("Film", "1"), ("Off", "0")]
        )
        self.assertEqual((hdr["default"], hdr["presets"]["high"]), ("0", "1"))
        self.assertEqual(hdr["consoles"], ["ren_HdrCurve", "ren_Hdr"])

    def test_a_toggle_is_on_or_off_and_a_state_is_no_row(self):
        self.assertEqual([state["text"] for state in self.rows["weather"]["states"]], ["On", "Off"])
        self.assertTrue(self.rows["weather"]["restart"])
        self.assertEqual(sorted(self.rows), ["hdr", "weather"])


class Page(unittest.TestCase):
    def test_groups_help_and_presets_are_read(self):
        titles, listed = graphics.groups(
            "local scfaVideoGroups = {\n    { name = 'water', keys = { 'water_sim',\n        'foam' } },\n}\n"
            "local scfaGroupTitles = {\n    screen = 'Screen', water = 'Water',\n}\n"
        )
        self.assertEqual((titles["screen"], listed), ("Screen", [("water", "Water", ["water_sim", "foam"])]))
        helps = graphics.help_texts(
            "local texts = {\n    foam = {\n        us = 'Foam on waves.',\n        ru = 'x',\n    },\n}"
        )
        self.assertEqual(helps, {"foam": "Foam on waves."})
        choices = graphics.preset_choices(
            '    constexpr PresetChoice kChoices[] = {\n      {"foam", "0", "0", "1"},\n    };'
        )
        self.assertEqual(choices, {"foam": {"original": "0", "balanced": "0", "high": "1"}})

    def test_more_is_the_section_named_like_the_row_or_the_document_that_names_it_most(self):
        texts = {"A.md": "# Renderer\n\n## Soft particles\n\ntext", "B.md": "# Water\n\n`ren_Foam` `ren_Foam` `foam`"}
        self.assertEqual(graphics.more_of({"key": "soft", "title": "Soft Particles"}, texts), "A.md#soft-particles")
        self.assertEqual(graphics.more_of({"key": "foam", "title": "Foam", "console": "ren_Foam"}, texts), "B.md")
        self.assertIsNone(graphics.more_of({"key": "x", "title": "Nothing"}, texts))

    def test_a_row_shows_its_default_in_bold_with_switch_renderers_and_link(self):
        row = {
            "key": "glow",
            "title": "Wide glow",
            "help": "Light spills.",
            "states": [{"text": "Off", "key": "off"}, {"text": "Strong", "key": "strong"}],
            "default": "strong",
            "defaults": {"D3D11": "off"},
            "console": "ren_Glow",
            "renderers": ["D3D11", "Vulkan"],
            "restart": True,
            "more": "A.md#glow",
            "presets": {"original": "off", "balanced": "off", "enhanced": "strong", "high": "strong"},
        }
        text = graphics.render_page(
            {"groups": [{"name": "glow", "title": "Glow", "rows": [row]}], "game": ["fidelity"]}
        )
        self.assertIn(
            "| Wide glow<br>`glow` | Light spills.<br><sub>Choices: Off, **Strong** · Switch: `ren_Glow` · "
            "On: Direct3D 11, Vulkan · Starts at Off on Direct3D 11 · Needs a restart · "
            "More: [A.md](../A.md#glow)</sub> |",
            text,
        )
        self.assertIn("| Wide glow | Off | Off | Strong | Strong |", text)
        self.assertIn("`fidelity`", text)


if __name__ == "__main__":
    unittest.main()
