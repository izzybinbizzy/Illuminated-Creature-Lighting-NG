// Illuminated - Creature Lighting NG - SKSE plugin
// Copyright (C) 2026 izzydoingit
// GPL-3.0-or-later; see LICENSE.txt and the notice at the top of main.cpp.
//
// The SKSE Menu Framework page - every setting this mod has (settings live in the SKSE menu only). One page: what was found, the lights' switch,
// the kinds, the one switch for elements that should not glow, the lights of their own switch, Brightness, Reach, the three ways a light moves,
// a switch, brightness and Always lit per creature, Other Mods' Lights - one switch per other creature lighting mod that is installed - and Advanced.
// A change is saved and applied on the game's main thread when it is let go.

#ifndef WIN32_LEAN_AND_MEAN
#	define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#	define NOMINMAX  // the build defines it too (xmake.lua)
#endif
#include "Plugin.h"

// SKSE Menu Framework's own header (theirs, MIT): its warnings are not ours, and ours are errors (xmake.lua) - under MSVC and
// under clang-cl, which checks every file too
#pragma warning(push, 0)
#if defined(__clang__)
#	pragma clang diagnostic push
#	pragma clang diagnostic ignored "-Weverything"
#endif
#include "SKSEMenuFramework.h"
#if defined(__clang__)
#	pragma clang diagnostic pop
#endif
#pragma warning(pop)
#include "MenuStyle.h"
#include "Translation.h"

// a line the translation file carries though it is not written inside T( ) here (Soul Gem Hub's mark, read by translation file.py)
#define TR_MARK(x) x

namespace Plugin
{
	namespace
	{
		using namespace ImGuiMCP;
		using MenuStyle::Header;
		using Translation::T;
		namespace Icon = MenuStyle::Icon;

		// the menu draws on the RENDER thread: the save and the lights follow in ONE task on the main thread
		void Changed()
		{
			static std::atomic<bool> queued{ false };
			if (queued.exchange(true)) {
				return;
			}
			if (!Later("menu change", []() {
					queued = false;
					SaveSettings();
					ApplyNow();
				})) {
				queued = false;
				SKSE::log::warn("menu: the change could not reach the main thread - it is kept for this session but not saved");
			}
		}

		// a checkbox: true when ticked or unticked now (the caller writes the setting, then Changed() saves and applies it)
		[[nodiscard]] bool Switch(const char* a_label, bool& a_value, const char* a_tip)
		{
			const bool moved = Checkbox(a_label, &a_value);
			MenuStyle::Tip(a_tip);
			return moved;
		}

		// while a slider moves: the lights follow at once, at most one task a frame; the file is saved when it is let go
		void AppliedLive()
		{
			static std::atomic<bool> queued{ false };
			if (!queued.exchange(true) && !Later("menu slider", []() {
					queued = false;
					ApplyNow(false);
				})) {
				queued = false;
			}
		}

		// a percent slider in steps of 5: live while dragged, saved when let go
		void Percent(const char* a_label, int Anima::Settings::* a_field, int a_min, int a_max, const char* a_tip)
		{
			const int current = SettingsNow().*a_field;
			int       v = current;
			SetNextItemWidth(260.0f);
			if (SliderInt(a_label, &v, a_min, a_max, "%d%%")) {
				v = Anima::SnapPercent(v, a_min, a_max);
				// a drag that snaps back to the stored step changes nothing, so the lights are not dropped and picked again for it
				if (v != current) {
					UpdateSettings([&](Anima::Settings& a_s) { a_s.*a_field = v; });
					AppliedLive();
				}
			}
			if (IsItemDeactivatedAfterEdit()) {
				Changed();
			}
			MenuStyle::Tip(a_tip);
		}

		// a switch bound to one settings field: read now, written under the settings lock
		void Field(const char* a_label, bool Anima::Settings::* a_field, const char* a_tip)
		{
			bool v = SettingsNow().*a_field;
			if (Switch(a_label, v, a_tip)) {
				UpdateSettings([&](Anima::Settings& a_s) { a_s.*a_field = v; });
				Changed();
			}
		}

		void RenderSettings()
		{
			const MenuStyle::Page page;
			// the settings file held unread: a change works this session and is not saved, and the player is told so here as in the log
			if (SettingsDamaged()) {
				MenuStyle::Warning(T("A settings file of this mod has a few letters that are not UTF-8 text (the log names it). Its readable values are used, and a damaged value is skipped, so that setting keeps the value it already had (its default when nothing set it before). Changes made here work only for this session and are not saved, and the file is left as it was. Fix those letters, save the file as UTF-8 and restart the game to save changes again."));
			} else if (SettingsUnread()) {
				MenuStyle::Warning(T("A settings file of this mod could not be read (the log names it). Changes made here work for this session but are not saved, and the file is left as it was."));
			}
			if (AdvancedDamaged()) {
				MenuStyle::Warning(T("An Advanced Settings file of this mod has a few letters that are not UTF-8 text (the log names it). Its readable values are used, and a damaged value is skipped, so that setting keeps the value it already had (its default when nothing set it before). The file is left as it was. Fix those letters, save the file as UTF-8 and restart the game to clear this."));
			}
			if (const auto unread = AdvancedUnread(); !unread.empty()) {
				MenuStyle::Warning(Translation::Fill(T("An Advanced Settings file of this mod could not be read: {}. Its values are not used this session, and the file is left as it was."), unread).c_str());
			}
			Header(Icon::kBulb, T("Illuminated - Creature Lighting NG"));
			TextWrapped("%s", T("Creatures give off light: atronachs, wisps, spriggans, ash spawn, chaurus, familiars and more, on "
								"Community Shaders, ENB and Vanilla."));
			MenuStyle::Note(Translation::Fill(T("Lighting found: {}. Creatures lit nearby: {}."), LightingName(LightingFound()),
				std::to_string(LitCount()))
					.c_str());
			{
				const auto s = SettingsNow();
				for (std::size_t i = 0; i < Anima::kOthers; ++i) {
					if (!AlsoLitBy(i).empty() && s.theirs[i]) {
						PushStyleColor(ImGuiCol_Text, MenuStyle::kBad);
						TextWrapped("%s", T("Warning: another mod's lights replace this mod's lights on some creatures. See Other Mods' Lights below."));
						PopStyleColor();
						break;
					}
				}
			}

			Header(Icon::kBulb, T("Lights"));
			Field(T("Creature lights"), &Anima::Settings::on, T("Turns all of this mod's creature lights on or off; off gives other mods' lights back."));
			constexpr std::array<std::array<const char*, 2>, Anima::kKinds> kKinds{ {
				{ TR_MARK("Creature glow"), TR_MARK("Atronachs, wisps, spriggans and other glowing creatures.") },
				{ TR_MARK("Spells creatures use"), TR_MARK("Breaths, casting glow, swarms and other attacks creatures throw.") },
				{ TR_MARK("Explosions and deaths"), TR_MARK("Exploding spiders, their bombs, and the burst when a creature dies.") },
				{ TR_MARK("Glowing eyes"), TR_MARK("A faint glow in the eyes of the undead and death hounds.") },
				{ TR_MARK("Machines"), TR_MARK("Dwarven spiders, spheres, ballistas and centurions.") },
			} };
			for (std::size_t i = 0; i < Anima::kKinds; ++i) {
				bool v = SettingsNow().kinds[i];
				if (Switch(T(kKinds[i][0]), v, T(kKinds[i][1]))) {
					UpdateSettings([&](Anima::Settings& a_s) { a_s.kinds[i] = v; });
					Changed();
				}
			}
			if (EyesModLoaded()) {
				MenuStyle::Note(T("JS Emissive Eyes handles the eyes while it's installed, so the glowing eyes here stay off."));
			}
			// shown only when a replacer emptied the draugr eye art these lights stand for
			if (BlankGlowArt()) {
				Field(T("Draugr and skeletons with no eye glow"), &Anima::Settings::noGlowUndead,
					T("Lights draugr and skeletons even when a draugr replacer has removed their eye glow (off by default)."));
			}
			Field(T("Ice, wind, water and stone creatures"), &Anima::Settings::natural,
				T("Lights frost atronachs, ice wraiths and other creatures that wouldn't give off light, and their frost and ice spells (off by default)."));
			// each light of its own switch (Anima::kExtras, in that order): on by default, off here for a player who does not want it
			constexpr std::array<std::array<const char*, 2>, Anima::kExtraCount> kExtraText{ {
				{ TR_MARK("Dwarven Centurion steam"), TR_MARK("Lights the steam Dwarven Centurions breathe, and the steam spells that use it.") },
				{ TR_MARK("Ash in the hands"), TR_MARK("Lights the ash glow in the hands while ash spells are cast, like Ash Shell and the ash spawn and ash guardian conjurations.") },
			} };
			for (std::size_t i = 0; i < Anima::kExtraCount; ++i) {
				bool v = SettingsNow().extras[i];
				if (Switch(T(kExtraText[i][0]), v, T(kExtraText[i][1]))) {
					UpdateSettings([&](Anima::Settings& a_s) { a_s.extras[i] = v; });
					Changed();
				}
			}

			Header(Icon::kBulb, T("Strength"));
			Percent(T("Brightness"), &Anima::Settings::brightness, Anima::kBrightnessMin, Anima::kBrightnessMax, T("How bright all creature lights are."));
			Percent(T("Reach"), &Anima::Settings::reach, Anima::kReachMin, Anima::kReachMax, T("How far all creature lights reach."));
			Field(T("Shadows"), &Anima::Settings::shadows, T("What stands around a glowing creature casts a shadow from its light. Without a shader mod that adds shadows, only the nearest creature's light does."));

			if (const char* owner = PickerOwner()) {
				MenuStyle::Note(Translation::Fill(T("Each creature's color can be picked on {}'s Choose Your Own Color page."), owner).c_str());
			}

			Header(Icon::kBulb, T("Movement"));
			Field(T("Flicker and pulse"), &Anima::Settings::flicker, T("Flame creatures flicker, storm creatures crackle, and wisps and spirits breathe."));
			Field(T("Fade on death"), &Anima::Settings::deathFade, T("A dying creature's light fades over a few seconds, leaving an ember on flame creatures."));
			Field(T("Glow when casting"), &Anima::Settings::surge, T("A creature's light brightens briefly while it casts or breathes."));
			Field(T("Dark until noticed"), &Anima::Settings::noticed, T("A creature stays dark until it notices the player, then its light fades up (off by default)."));

			// one dropdown, a sub-dropdown per creatures file; beside each creature its checkbox, its own brightness and its Always lit
			if (const auto& list = CreatureList(); !list.empty()) {
				Header(Icon::kBulb, T("Creatures"));
				if (CollapsingHeader(T("Creature switches"))) {
					MenuStyle::Note(T("Untick a creature to turn off its lights and the lights of the spells it casts."));
					const auto s = SettingsNow();
					for (const auto& [group, creatures] : list) {
						PushID(group.c_str());
						if (TreeNode(group.c_str())) {
							for (const auto& creature : creatures) {
								PushID(creature.c_str());
								bool v = Anima::CreatureOn(s, creature);
								if (Switch(creature.c_str(), v, T("Ticked: this creature and its spells are lit."))) {
									UpdateSettings([&](Anima::Settings& a_s) { Anima::SetCreatureOn(a_s, creature, v); });
									Changed();
								}
								SameLine();
								const int current = Anima::CreatureBrightness(s, creature);
								int       pct = current;
								SetNextItemWidth(160.0f);
								if (SliderInt(T("Brightness"), &pct, Anima::kCreatureBrightnessMin, Anima::kCreatureBrightnessMax, "%d%%")) {
									pct = Anima::SnapPercent(pct, Anima::kCreatureBrightnessMin, Anima::kCreatureBrightnessMax);
									if (pct != current) {
										UpdateSettings([&](Anima::Settings& a_s) { Anima::SetCreatureBrightness(a_s, creature, pct); });
										AppliedLive();
									}
								}
								if (IsItemDeactivatedAfterEdit()) {
									Changed();
								}
								MenuStyle::Tip(T("How bright this creature's own light is, as a share of Brightness (100% by default)."));
								SameLine();
								bool kept = Anima::AlwaysLit(s, creature);
								if (Switch(T("Always lit"), kept, T("Keeps this creature lit all the time, even with Dark until noticed on or while it sleeps (off by default)."))) {
									UpdateSettings([&](Anima::Settings& a_s) { Anima::SetAlwaysLit(a_s, creature, kept); });
									Changed();
								}
								PopID();
							}
							TreePop();
						}
						PopID();
					}
				}
			}

			const auto found = OthersFound();
			if (std::ranges::any_of(found, [](bool a_b) { return a_b; })) {
				Header(Icon::kBulb, T("Other Mods' Lights"));
				// a mod's switch on: the warning, its config replaces ours on these creatures. Off: ours replaces its light on them
				const auto s = SettingsNow();
				for (std::size_t i = 0; i < Anima::kOthers; ++i) {
					const auto names = AlsoLitBy(i);
					if (names.empty()) {
						continue;
					}
					std::string list;
					for (std::size_t n = 0; n < names.size(); ++n) {
						list += (n ? ", " : "") + names[n];
					}
					if (s.theirs[i]) {
						PushStyleColor(ImGuiCol_Text, MenuStyle::kBad);
						TextWrapped("%s", Translation::Fill(T("Warning: {} is lighting these creatures instead of this mod: {}."),
											  Anima::kOtherMods[i].name, list)
											  .c_str());
						PopStyleColor();
					} else {
						MenuStyle::Note(Translation::Fill(T("This mod's lights replace {}'s on these creatures: {}."), Anima::kOtherMods[i].name, list).c_str());
					}
				}
				TextWrapped("%s", T("When another mod lights one of these creatures, this mod's light replaces it. Tick a mod below to give its "
									"creatures back to it and turn this mod's lights off on those creatures."));
				for (std::size_t i = 0; i < Anima::kOthers; ++i) {
					if (!found[i]) {
						continue;
					}
					bool v = s.theirs[i];
					if (Switch(std::string(Anima::kOtherMods[i].name).c_str(), v, T("Ticked: that mod lights its creatures, and this mod's lights turn off on those creatures."))) {
						UpdateSettings([&](Anima::Settings& a_s) { a_s.theirs[i] = v; });
						Changed();
					}
				}
			}

			// one dropdown per patch (Anima::kPicks, in that order), off by default: each changes the game's own creatures, so only a player
			// with that mod picks it. The creatures files are read at game start, so a pick takes effect then
			Header(Icon::kBulb, T("Patches for Other Mods"));
			MenuStyle::Note(T("Pick only the patches for mods in the load order. A change takes effect the next time the game starts."));
			{
				struct PickText
				{
					const char*                label;
					const char*                tip;
					std::array<const char*, 3> choices;
				};
				constexpr std::array<PickText, Anima::kPickCount> kPickText{ {
					{ TR_MARK("PsBoss - New Flame Atronach"), TR_MARK("Flame atronachs take the yellower orange of PsBoss's version."), { TR_MARK("Off"), TR_MARK("On"), nullptr } },
					{ TR_MARK("PsBoss - New Dwarven Centurion Female"), TR_MARK("Adds a light for the glowing core on her chest."), { TR_MARK("Off"), TR_MARK("On"), nullptr } },
					{ TR_MARK("PsBoss - New Spriggan Matron"), TR_MARK("Adds lights for her glowing eyes."), { TR_MARK("Off"), TR_MARK("On"), nullptr } },
					{ TR_MARK("PsBoss - New Burnt Spriggan Female"), TR_MARK("Adds lights for her glowing eyes."), { TR_MARK("Off"), TR_MARK("On"), nullptr } },
					{ TR_MARK("PsBoss - New Storm Atronach Female"), TR_MARK("Version 1 is lit right with this off. Pick the version installed."), { TR_MARK("Off or version 1"), TR_MARK("Version 2 (violet)"), TR_MARK("Version 3 (green)") } },
					{ TR_MARK("PsBoss - New Spriggans"), TR_MARK("Versions 1 and 3 are lit right with this off. Version 2 turns their light orange."), { TR_MARK("Off, version 1 or 3"), TR_MARK("Version 2 (orange)"), nullptr } },
					{ TR_MARK("PsBoss - New Female Draugr, Remove Eye Glow"), TR_MARK("Female draugr go dark like their eyes when that option is used."), { TR_MARK("Off"), TR_MARK("On"), nullptr } },
					{ TR_MARK("Dwemer Automatons Glowmapped"), TR_MARK("Dwarven machines take that mod's orange glow."), { TR_MARK("Off"), TR_MARK("On"), nullptr } },
				} };
				const auto                                        s = SettingsNow();
				for (std::size_t i = 0; i < Anima::kPickCount; ++i) {
					std::array<const char*, 3> items{};
					for (std::size_t c = 0; c < items.size(); ++c) {
						items[c] = kPickText[i].choices[c] ? T(kPickText[i].choices[c]) : "";
					}
					int v = s.picks[i];
					SetNextItemWidth(260.0f);
					if (Combo(T(kPickText[i].label), &v, items.data(), Anima::kPickChoices[i]) && v != s.picks[i]) {
						UpdateSettings([&](Anima::Settings& a_s) { a_s.picks[i] = std::clamp(v, 0, Anima::kPickChoices[i] - 1); });
						Changed();
					}
					MenuStyle::Tip(T(kPickText[i].tip));
				}
			}

			Header(Icon::kBulb, T("Advanced"));
			Field(T("Flicker after fading up"), &Anima::Settings::noticeFlicker,
				T("A creature's light flickers after Dark until noticed fades it up; off keeps it steady (on by default)."));
		}
	}

	namespace
	{
		// devbench only, never saved: the settings page in a window of its own for a test's picture (DevBench.cpp's menuPage,
		// Dynamic Wards' way)
		std::atomic<bool>                          gTestOpen{ false };
		SKSEMenuFramework::Model::WindowInterface* gTestWindow = nullptr;

		void __stdcall DrawTestWindow()
		{
			SetNextWindowPos(ImVec2(40.0f, 20.0f), ImGuiCond_Always);
			SetNextWindowSize(ImVec2(820.0f, 1040.0f), ImGuiCond_Always);
			if (Begin("Illuminated - Creature Lighting NG (test)", nullptr, ImGuiWindowFlags_NoCollapse) && gTestOpen.load()) {
				LightKit::GuardedDraw<RenderSettings>();
			}
			End();
		}
	}

	void ShowTestPage(bool a_open)
	{
		gTestOpen = a_open;
		if (gTestWindow) {
			gTestWindow->IsOpen = a_open;
		}
	}

	void RegisterMenu()
	{
		// its file on the drive is not enough: a framework that did not load takes every page and shows none
		if (!SKSEMenuFramework::IsInstalled() || !GetMenuFrameworkModule()) {
			SKSE::log::warn("SKSE Menu Framework is not installed or did not load, so there is no settings page; the settings file still applies");
			return;
		}
		MenuStyle::gTheme = MenuStyle::MakeTheme(0x6FE3B4);
		// on the main thread, where the page names are read off the game's translator
		Translation::WhenReady([]() {
			SKSEMenuFramework::SetSection(Translation::MenuName("Illuminated - Creature Lighting NG"));
			SKSEMenuFramework::AddSectionItem(Translation::MenuName("Settings"), LightKit::GuardedDraw<RenderSettings>);
		});
		gTestWindow = SKSEMenuFramework::AddWindow(DrawTestWindow, false);
		SKSE::log::info("settings page added to SKSE Menu Framework {}", SKSEMenuFramework::GetMenuFrameworkVersion());
	}
}
