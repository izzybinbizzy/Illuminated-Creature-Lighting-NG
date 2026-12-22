// Illuminated - Creature Lighting NG - SKSE plugin
// Copyright (C) 2026 izzydoingit
// GPL-3.0-or-later; see LICENSE.txt and the notice at the top of main.cpp.
//
// DevBench, when it is in the load order (it is optional; nothing here runs without it):
//   inspect kind=creaturelighting
//       the lighting found, the settings, the creatures files read, the other creature lighting mods found and the creatures
//       each lights too, every creature lit near the player now (its lights' color, fade, radius, death and cast
//       state), the lit abilities applied that the game's event announced, and the cost of the task that acts on what was noted
//   creaturelighting.control
//       action = set (setting + value: one menu setting changed the way the menu does - saved, then applied on the main thread;
//       the reply is the state after it) | rescan (light the creatures around the player again)

#include "Plugin.h"

#include "DevBenchGlue.h"

namespace Plugin
{
	namespace
	{
		using DevBenchGlue::json;

		constexpr const char* kKey = "creaturelighting";

		constexpr const char* kDescriptor =
			R"json({"description":"Illuminated - Creature Lighting NG - the lighting found (automatic), the settings (the creatures switched off one by one, each creature's own brightness and the creatures kept lit among them), the creatures files read, the creature switches by group, the other creature lighting mods installed and the creatures each one lights too (ours replaces it there unless its switch gives them back), every creature lit around the player now with each light's color, fade, radius and its death / cast state, how many abilities that carry a light the game's apply event announced, how many casting lights a creature left up as its 3D went were put out, how many art objects (a hit art, an enchantment's art) carry a light of ours now, how many impact splashes do, the stream rows (rows and row lights now, and hung since the game started), and the cost in microseconds and the call count of the task that acts on what was noted. Read only.","inputSchema":{"type":"object","properties":{}},"readOnly":true})json";

		constexpr const char* kTool =
			R"json({"description":"Illuminated - Creature Lighting NG (lights creatures): change its settings the way its menu does, or light the creatures around the player again. action=set changes one setting (applied on the main thread, and saved with the change unless the settings file could not be read or written - the reply's saved says whether it was, the log why not) and replies with the state after it: lights (0/1), glow / spell / burst / eyes / machines (0/1, the five kinds), natural (0/1, ice, wind, water and stone creatures), brightness (10-300, percent), reach (25-300, percent), shadows (0/1, what stands around a glowing creature casts a shadow from its light), flicker / deathFade / castSurge (0/1), darkUntilNoticed (0/1, a creature's lights wait until it notices the player, rising while it searches, full in combat), noticeFlicker (0/1, with darkUntilNoticed a light flickers once it has faded up; 0 holds it steady), noGlowUndead (0/1, draugr and skeletons are lit even where a replacer emptied the draugr eye art; inspect's blankGlowArt says whether one did), TheirsEmissive / TheirsElementals / TheirsDarenii / TheirsLuminous / TheirsEnhanced / TheirsIlluminatedAtronachs / TheirsEnbShaderLights / TheirsOther (0/1, that mod's creatures keep its own light and ours goes off on them; TheirsEnbShaderLights = powerofthree's ENB Lights For Effect Shaders on our ghost shaders; TheirsOther = every other mod that lights one of our creatures); CenturionSteam (0/1, the Dwarven Centurion's steam and the steam spells that use it); AshHand (0/1, the ash glow in the hands while the ash spells are cast); creature:<name> (0/1, one creature's own switch, a name from inspect's creatureList); brightness:<name> (10-300, percent of brightness, that creature's own lights); alwaysLit:<name> (0/1, that creature stays lit under darkUntilNoticed and asleep); menuPage (a test, never saved: 1 = the settings page in a window of its own for a picture, 0 = closed). action=rescan drops every light and lights the creatures around the player again at once. Read state with inspect kind=creaturelighting.","inputSchema":{"type":"object","properties":{"action":{"type":"string","enum":["set","rescan"]},"setting":{"anyOf":[{"type":"string","enum":["lights","glow","spell","burst","eyes","machines","natural","brightness","reach","shadows","flicker","deathFade","castSurge","darkUntilNoticed","noticeFlicker","noGlowUndead","TheirsEmissive","TheirsElementals","TheirsDarenii","TheirsLuminous","TheirsEnhanced","TheirsIlluminatedAtronachs","TheirsEnbShaderLights","TheirsOther","CenturionSteam","AshHand","menuPage"]},{"type":"string","pattern":"^(creature|brightness|alwaysLit):.+"}]},"value":{"type":"number"}},"required":["action"]}})json";

		// a creature's switch covers its spells: whether a creature is switched off, and the spell lights the switches culled on their casters since the game started
		json SwitchCullsJson()
		{
			const auto c = SwitchCulls();
			return json{ { "anyOff", AnyCreatureOff() }, { "projectiles", c[0] }, { "explosions", c[1] }, { "hazards", c[2] }, { "castingLights", c[3] }, { "beamRowLights", c[4] } };
		}

		json SettingsJson(const Anima::Settings& a_s)
		{
			json j{ { "lights", a_s.on }, { "natural", a_s.natural }, { "brightness", a_s.brightness }, { "reach", a_s.reach },
				{ "shadows", a_s.shadows }, { "flicker", a_s.flicker }, { "deathFade", a_s.deathFade }, { "castSurge", a_s.surge }, { "darkUntilNoticed", a_s.noticed },
				{ "noticeFlicker", a_s.noticeFlicker }, { "noGlowUndead", a_s.noGlowUndead } };
			for (std::size_t i = 0; i < Anima::kKinds; ++i) {
				j[std::string(Anima::kKindNames[i])] = a_s.kinds[i];
			}
			for (std::size_t i = 0; i < Anima::kOthers; ++i) {
				j[std::string(Anima::kOtherMods[i].key)] = a_s.theirs[i];
			}
			for (std::size_t i = 0; i < Anima::kExtraCount; ++i) {
				j[std::string(Anima::kExtras[i])] = a_s.extras[i];
			}
			// the menu's picks as saved now; inspect's picksRead holds the ones the creatures files were read with at game start
			json picks = json::object();
			for (std::size_t i = 0; i < Anima::kPickCount; ++i) {
				picks[std::string(Anima::kPicks[i])] = a_s.picks[i];
			}
			j["picks"] = std::move(picks);
			json off = json::array();
			if (a_s.creaturesOff) {
				for (const auto& creature : *a_s.creaturesOff) {
					off.push_back(creature);
				}
			}
			j["creaturesOff"] = std::move(off);
			json bright = json::object();
			if (a_s.creatureBrightness) {
				for (const auto& [creature, pct] : *a_s.creatureBrightness) {
					bright[creature] = pct;
				}
			}
			j["creatureBrightness"] = std::move(bright);
			json kept = json::array();
			if (a_s.alwaysLit) {
				for (const auto& creature : *a_s.alwaysLit) {
					kept.push_back(creature);
				}
			}
			j["alwaysLit"] = std::move(kept);
			return j;
		}

		json CreatureListJson()
		{
			json out = json::array();
			for (const auto& [group, creatures] : CreatureList()) {
				out.push_back({ { "group", group }, { "creatures", creatures } });
			}
			return out;
		}

		json OthersJson()
		{
			json       out = json::array();
			const auto found = OthersFound();
			for (std::size_t i = 0; i < Anima::kOthers; ++i) {
				if (found[i]) {
					out.push_back({ { "mod", std::string(Anima::kOtherMods[i].name) }, { "lights", AlsoLitBy(i) } });
				}
			}
			return out;
		}

		json StreamsJson()
		{
			const auto c = StreamCounts();
			return { { "rows", c[0] }, { "lights", c[1] }, { "rowsSeen", c[2] }, { "lightsSeen", c[3] } };
		}

		json CostJson()
		{
			json out = json::array();
			for (const auto& slot : LightKit::Cost::Slots()) {
				if (const char* name = slot.name.load(std::memory_order_relaxed)) {
					out.push_back({ { "pass", name }, { "usAvg", slot.usAvg.load(std::memory_order_relaxed) }, { "usMax", slot.usMax.load(std::memory_order_relaxed) }, { "calls", slot.calls.load(std::memory_order_relaxed) } });
				}
			}
			return out;
		}

		json PicksReadJson()
		{
			const auto read = PicksRead();
			json       j = json::object();
			for (std::size_t i = 0; i < Anima::kPickCount; ++i) {
				j[std::string(Anima::kPicks[i])] = read[i];
			}
			return j;
		}

		// everything, read on the main thread (the lights are the main thread's)
		json StateNow()
		{
			auto now = DevBenchGlue::OnMainThread([]() {
				return json{ { "lighting", LightingName(LightingFound()) }, { "inverseSquare", InverseSquare() }, { "settings", SettingsJson(SettingsNow()) },
					{ "creatureFiles", FilesRead() }, { "creatureRows", CreatureRowCount() }, { "creatureList", CreatureListJson() }, { "spellRecordsLit", SpellRecordCount() }, { "spellRecordsOurs", SpellRecordsOurs() }, { "switchedOffSpells", SwitchCullsJson() },
					{ "otherMods", OthersJson() }, { "eyesMod", EyesModLoaded() }, { "blankGlowArt", BlankGlowArt() }, { "lit", LitReport() },
					{ "loadEvents", { { "litAbilities", LitAbilitiesNoted() }, { "hungAgain", LightsHungAgain() }, { "castLightsOut", CastLightsPutOut() }, { "storesSeenMainThread", StoresSeen(true) }, { "storesSeenOtherThread", StoresSeen(false) } } }, { "artLit", ArtLitCount() }, { "impactLit", ImpactLitCount() }, { "objectsLit", ObjectLitCount() },
					{ "impactSeen", { { "particles", ImpactSeen().first }, { "lastRecord", std::format("{:08X}", ImpactSeen().second) }, { "models", ImpactModelsSeen() } } },
					{ "streams", StreamsJson() }, { "cost", CostJson() }, { "picksRead", PicksReadJson() } };
			});
			return now ? *now : DevBenchGlue::NotRunYet();
		}

		void Handler(void*, const char*, void* a_sink, DevBenchAPI::WriteFn a_write) noexcept
		{
			try {
				DevBenchGlue::Reply(a_sink, a_write, StateNow());
			} catch (...) {
				try {  // the refusal is JSON too and may throw (low memory) - never out of a noexcept function
					DevBenchGlue::Reply(a_sink, a_write, DevBenchGlue::Refusal("the Illuminated - Creature Lighting NG report could not be made"));
				} catch (...) {
				}
			}
		}

		// the one setting a_key names, as a change made under the settings lock; empty for an unknown key
		std::function<void(Anima::Settings&)> ChangeOf(const std::string& a_key, int a_v)
		{
			const bool                                                                on = a_v != 0;
			const std::array<std::pair<std::string_view, bool Anima::Settings::*>, 9> switches{ { { "lights", &Anima::Settings::on },
				{ "natural", &Anima::Settings::natural }, { "shadows", &Anima::Settings::shadows }, { "flicker", &Anima::Settings::flicker }, { "deathFade", &Anima::Settings::deathFade },
				{ "castSurge", &Anima::Settings::surge }, { "darkUntilNoticed", &Anima::Settings::noticed },
				{ "noticeFlicker", &Anima::Settings::noticeFlicker }, { "noGlowUndead", &Anima::Settings::noGlowUndead } } };
			for (const auto& [name, field] : switches) {
				if (a_key == name) {
					return [field, on](Anima::Settings& a_s) { a_s.*field = on; };
				}
			}
			if (a_key == "brightness") {
				return [a_v](Anima::Settings& a_s) { a_s.brightness = a_v; };
			}
			if (a_key == "reach") {
				return [a_v](Anima::Settings& a_s) { a_s.reach = a_v; };
			}
			for (std::size_t i = 0; i < Anima::kKinds; ++i) {
				if (a_key == Anima::kKindNames[i]) {
					return [i, on](Anima::Settings& a_s) { a_s.kinds[i] = on; };
				}
			}
			for (std::size_t i = 0; i < Anima::kOthers; ++i) {
				if (a_key == Anima::kOtherMods[i].key) {
					return [i, on](Anima::Settings& a_s) { a_s.theirs[i] = on; };
				}
			}
			for (std::size_t i = 0; i < Anima::kExtraCount; ++i) {
				if (a_key == Anima::kExtras[i]) {
					return [i, on](Anima::Settings& a_s) { a_s.extras[i] = on; };
				}
			}
			// creature:<name>, brightness:<name>, alwaysLit:<name> - one creature's menu row; only a creature the menu lists
			const auto listed = [](std::string_view a_name) {
				return std::ranges::any_of(CreatureList(), [&](const auto& a_group) { return std::ranges::find(a_group.second, a_name) != a_group.second.end(); });
			};
			if (constexpr std::string_view prefix = "creature:"; a_key.starts_with(prefix) && listed(a_key.substr(prefix.size()))) {
				return [creature = a_key.substr(prefix.size()), on](Anima::Settings& a_s) { Anima::SetCreatureOn(a_s, creature, on); };
			}
			if (constexpr std::string_view prefix = "brightness:"; a_key.starts_with(prefix) && listed(a_key.substr(prefix.size()))) {
				return [creature = a_key.substr(prefix.size()), a_v](Anima::Settings& a_s) { Anima::SetCreatureBrightness(a_s, creature, a_v); };
			}
			if (constexpr std::string_view prefix = "alwaysLit:"; a_key.starts_with(prefix) && listed(a_key.substr(prefix.size()))) {
				return [creature = a_key.substr(prefix.size()), on](Anima::Settings& a_s) { Anima::SetAlwaysLit(a_s, creature, on); };
			}
			return {};
		}

		json Act(const json& a_args)
		{
			const auto action = DevBenchGlue::Text(a_args, "action");
			if (action == "rescan") {
				auto now = DevBenchGlue::OnMainThread([]() {
					ApplyNow();
					return json{ { "ok", true }, { "lit", LitReport() } };
				});
				return now ? *now : DevBenchGlue::NotRunYet();
			}
			if (action != "set") {
				return DevBenchGlue::Refusal("unknown action '" + action + "'", json::array({ "set", "rescan" }));
			}
			const auto key = DevBenchGlue::Text(a_args, "setting");
			const auto value = DevBenchGlue::Number(a_args, "value");
			if (!value) {
				return DevBenchGlue::Refusal("set needs a number value");
			}
			const int v = static_cast<int>(std::clamp(*value, -100000.0, 100000.0));
			if (key == "menuPage") {
				// the menu framework draws that window on its own thread: the flag is set from the main thread, never this listener
				const bool open = v > 0;
				auto       shown = DevBenchGlue::OnMainThread([open]() {
					ShowTestPage(open);
					return json{ { "ok", true }, { "setting", "menuPage" }, { "saved", false }, { "menuPage", open } };
				});
				return shown ? *shown :
				               DevBenchGlue::NotRunYet(nullptr, true);
			}
			const auto change = ChangeOf(key, v);
			if (!change) {
				return DevBenchGlue::Refusal("unknown setting '" + key + "'");
			}
			const bool number = key == "brightness" || key == "reach" || key.starts_with("brightness:");
			if (!number && *value != 0.0 && *value != 1.0) {
				return DevBenchGlue::Refusal("'" + key + "' is a switch: its value is 0 or 1", json::array({ 0, 1 }));
			}
			UpdateSettings(change);
			const auto saved = SaveSettings();
			auto       now = DevBenchGlue::OnMainThread([]() {
				ApplyNow();
				return SettingsJson(SettingsNow());
			});
			if (now && DevBenchGlue::Refused(*now)) {
				// nothing was queued, or the change failed on the main thread: the refusal says which; the live table holds the change
				auto j = *now;
				j["setting"] = key;
				j["saved"] = saved.settings;
				j["shadowsKept"] = saved.shadows;
				return j;
			}
			if (!now) {
				// the live table holds the change already and the task is queued: only this answer did not wait for it
				return json{ { "ok", true }, { "setting", key }, { "saved", saved.settings }, { "shadowsKept", saved.shadows }, { "applied", "when the game runs its queued task" },
					{ "settings", SettingsJson(SettingsNow()) } };
			}
			return json{ { "ok", true }, { "setting", key }, { "saved", saved.settings }, { "shadowsKept", saved.shadows }, { "settings", *now } };
		}

		void Control(void*, const char* a_args, void* a_sink, DevBenchAPI::WriteFn a_write) noexcept
		{
			try {
				DevBenchGlue::Reply(a_sink, a_write, Act(DevBenchGlue::Args(a_args)));
			} catch (...) {
				try {
					DevBenchGlue::Reply(a_sink, a_write, DevBenchGlue::Refusal("Illuminated - Creature Lighting NG could not handle that"));
				} catch (...) {
				}
			}
		}
	}

	void OfferToDevBench()
	{
		auto* devbench = DevBenchGlue::Interface();
		if (!devbench) {
			SKSE::log::info("[DEVBENCH] DevBench is not in this load order");
			return;
		}
		const auto build = devbench->GetBuildNumber();
		if (build < DevBenchGlue::kNeedsBuild) {
			SKSE::log::warn("[DEVBENCH] DevBench build {} is older than {} and cannot take an inspect extension", build, DevBenchGlue::kNeedsBuild);
			return;
		}
		const bool fresh = devbench->RegisterToolExtension("inspect", kKey, kDescriptor, Handler, nullptr);
		devbench->RegisterTool("creaturelighting.control", kTool, Control, nullptr);
		SKSE::log::info("[DEVBENCH] offered to DevBench build {}: inspect kind={} ({}), the tool creaturelighting.control", build, kKey,
			fresh ? "a new entry" : "replacing one already registered");
	}
}
