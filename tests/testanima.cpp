// Illuminated - Creature Lighting NG - tests for src/AnimaMath.h (no game needed).
// Copyright (C) 2026 izzydoingit. GPL-3.0-or-later.
//
// PC Runner\plugin build.py builds and runs them (xmake target testanima), then again under clang's address and
// undefined-behavior checkers. The run fails when a check fails, AND when fewer checks ran than kFloor (a test that stopped
// part way proves nothing).

#include "AdvancedSettingsChecks.h"
#include "AnimaMath.h"
#include "EnbShaderLightsChecks.h"
#include "Po3TweaksChecks.h"
#include "SettingsFileChecks.h"
#include "LightMath.h"
#include "RowParkChecks.h"
#include "TranslationText.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace
{
	int gFailed = 0, gPassed = 0;

	void Check(bool a_ok, const char* a_what, int a_line)
	{
		if (a_ok) {
			++gPassed;
		} else {
			++gFailed;
			if (gFailed <= 30) {
				std::printf("FAIL line %d: %s\n", a_line, a_what);
			}
		}
	}
#define CHECK(x) Check((x), #x, __LINE__)

	// the fewest checks a whole run makes (raise it when checks are added; lower it only when checks are removed on purpose)
	constexpr int kFloor = 291 + 9 + 12 + 6 + EnbShaderLightsChecks::kCount + RowParkChecks::kCount + AdvancedSettingsChecks::kCount +
	                       AdvancedSettingsChecks::kTableCount + AdvancedSettingsChecks::kShippedCount + Po3TweaksChecks::kCount + SettingsFileChecks::kCount;

	[[nodiscard]] bool Near(float a, float b, float a_eps = 0.001f) { return std::fabs(a - b) <= a_eps; }

	void CreatureFiles()
	{
		std::istringstream in(
			"\xEF\xBB\xBF# a comment\n"
			"[creature]\n"
			"name=Flame Atronach\n"
			"race=AtronachFlameRace\n"
			"element=fire\n"
			"color=255,140,40\n"
			"point=0,-0.7,94.4\n"
			"reach=512\n"
			"ember=yes\n"
			"\n"
			"[creature]\n"
			"name=no creature named\n"
			"color=1,2,3\n"
			"[creature]\n"
			"name=bad color\n"
			"race=X\n"
			"color=red\n"
			"[creature]\n"
			"name=Familiar\n"
			"model=Meshes/Actors/Canine/Character Assets Wolf/WolfFire.nif ; a trailing comment\n"
			"kind=eyes\n"
			"element=ice\n"
			"color=300,-5,12.6\n"
			"reach=99999\n"
			"strength=abc\n"
			"point=1,2,3\n"
			"point=4,5,6\n"
			"[other]\n"
			"race=ignored\n");
		std::size_t skipped = 0;
		const auto  rows = Anima::ReadCreatures(in, skipped);
		CHECK(rows.size() == 2);
		CHECK(skipped == 2);
		if (rows.size() != 2) {
			return;
		}
		const auto& a = rows[0];
		CHECK(a.name == "Flame Atronach");
		CHECK(a.races.size() == 1 && a.races[0] == "atronachflamerace");
		CHECK(a.element == Anima::Element::kFire);
		CHECK(a.kind == Anima::Kind::kGlow);
		CHECK((a.rgb == Anima::Rgb{ 255, 140, 40 }));
		CHECK(a.points.size() == 1 && Near(a.points[0].z, 94.4f) && Near(a.points[0].y, -0.7f));
		CHECK(Near(a.reach, 512.0f));
		CHECK(a.ember);
		const auto& b = rows[1];
		CHECK(b.models.size() == 1 && b.models[0] == "actors\\canine\\character assets wolf\\wolffire.nif");
		CHECK(b.kind == Anima::Kind::kEyes);
		CHECK(b.element == Anima::Element::kIce);
		CHECK((b.rgb == Anima::Rgb{ 255, 0, 13 }));
		std::istringstream huge("[creature]\nrace=X\ncolor=1e30,-1e30,0\n");  // clamped before the cast to int
		std::size_t        hugeSkipped = 0;
		const auto         hugeRows = Anima::ReadCreatures(huge, hugeSkipped);
		CHECK(hugeRows.size() == 1 && (hugeRows[0].rgb == Anima::Rgb{ 255, 0, 0 }));
		CHECK(Near(b.reach, 2048.0f));
		CHECK(Near(b.strength, 1.0f));
		CHECK(b.points.size() == 2);
		CHECK(!b.ember);

		std::istringstream spell("[creature]\nkind=burst\nrecord=0x19531~Dragonborn.esm\nsize=99\ncolor=255,140,40\n[creature]\nkind=spell\nsize=1.98\n");
		std::size_t        s1 = 0;
		const auto         sp = Anima::ReadCreatures(spell, s1);
		CHECK(sp.size() == 1 && s1 == 1);  // a row naming no creature, model or record is left out
		CHECK(!sp.empty() && sp[0].kind == Anima::Kind::kBurst && sp[0].records.size() == 1 && sp[0].records[0] == "0x19531~Dragonborn.esm");
		CHECK(!sp.empty() && Near(sp[0].size, 8.0f));

		// an art row (a hit art, an enchantment's art) stands on its art= line alone; a burst's 7.1 flash is kept, 99 stops at the top
		std::istringstream arts("[creature]\nkind=spell\nart=DLC01\\Effects\\SummonUndeadTarget.nif\nstrength=7.1\ncolor=97,78,255\n[creature]\nrace=X\nstrength=99\n");
		std::size_t        s5 = 0;
		const auto         ar = Anima::ReadCreatures(arts, s5);
		CHECK(ar.size() == 2 && s5 == 0);
		if (ar.size() == 2) {
			CHECK(ar[0].arts.size() == 1 && ar[0].arts[0] == "dlc01\\effects\\summonundeadtarget.nif");
			CHECK(ar[0].models.empty() && ar[0].records.empty());
			CHECK(Near(ar[0].strength, 7.1f));
			CHECK(Near(ar[1].strength, 12.0f));
		}
		std::istringstream impacts("[creature]\nkind=burst\nimpact=Data\\Meshes\\DLC02\\Effects\\DLC2HMDaedraImpact01.nif\ncolor=255,255,255\n");
		std::size_t        sImpact = 0;
		const auto         im = Anima::ReadCreatures(impacts, sImpact);
		CHECK(im.size() == 1 && sImpact == 0 && im[0].impacts.size() == 1 && im[0].impacts[0] == "dlc02\\effects\\dlc2hmdaedraimpact01.nif");

		// on a bone: one light per offset, or one on the bone itself; on a body without it: the row's points
		std::istringstream bone("[creature]\nrace=X\nnode=FireAtronach_Spine2 [Spn2]\noffset=0,0,5.8\noffset=1,2,3\noffset=bad\npoint=0,-0.7,94.4\n[creature]\nrace=Y\nnode=Z\npoint=1,1,1\npoint=2,2,2\n");
		std::size_t        s4 = 0;
		const auto         bones = Anima::ReadCreatures(bone, s4);
		CHECK(bones.size() == 2 && s4 == 0);
		if (bones.size() == 2) {
			CHECK(bones[0].nodes.size() == 1 && bones[0].nodes[0] == "FireAtronach_Spine2 [Spn2]");
			CHECK(bones[0].offsets.size() == 2);
			const auto onIt = Anima::SpotsOn(bones[0], true);
			CHECK(onIt.size() == 2 && Near(onIt[0].z, 5.8f) && Near(onIt[1].y, 2.0f));
			const auto offIt = Anima::SpotsOn(bones[0], false);
			CHECK(offIt.size() == 1 && Near(offIt[0].z, 94.4f));
			const auto bare = Anima::SpotsOn(bones[1], true);
			CHECK(bare.size() == 1 && Near(bare[0].x, 0.0f) && Near(bare[0].z, 0.0f));
			CHECK(Anima::SpotsOn(bones[1], false).size() == 2);
		}

		std::istringstream none("[creature]\nrace=X\ncolor=1,2,3\n");
		std::size_t        s2 = 0;
		const auto         one = Anima::ReadCreatures(none, s2);
		CHECK(one.size() == 1 && one[0].points.size() == 1 && Near(one[0].points[0].z, 0.0f));
		std::istringstream empty("");
		std::size_t        s3 = 0;
		CHECK(Anima::ReadCreatures(empty, s3).empty() && s3 == 0);

		// nan and inf read as numbers, and clamp lets a nan through: they never reach a light
		std::istringstream notNumbers("[creature]\nrace=X\nstrength=nan\nreach=inf\n");
		std::size_t        s6 = 0;
		const auto         kept = Anima::ReadCreatures(notNumbers, s6);
		CHECK(kept.size() == 1 && Near(kept[0].strength, 1.0f) && Near(kept[0].reach, 256.0f));
	}

	void Paths()
	{
		CHECK(Anima::NormalPath("Data/Meshes/Actors/A.NIF") == "actors\\a.nif");
		CHECK(Anima::NormalPath("meshes\\x\\y.nif") == "x\\y.nif");
		CHECK(Anima::NormalPath("Actors\\Wisp\\wisp.nif") == "actors\\wisp\\wisp.nif");
		CHECK(Anima::Trim("  a b \r") == "a b");
		CHECK(Anima::Trim("\xEF\xBB\xBFkey") == "key");
		const auto n = Anima::Numbers("1, 2.5 ,-3", 3);
		CHECK(n && n->size() == 3 && Near((*n)[1], 2.5f) && Near((*n)[2], -3.0f));
		CHECK(!Anima::Numbers("1,x,3", 3));
		CHECK(!Anima::Numbers("nan", 1));
		CHECK(!Anima::Numbers("inf", 1));
		CHECK(!Anima::Numbers("1,-inf,3", 3));
		const std::vector<std::string> keys{ "AshProjectile01", "" };
		CHECK(Anima::MeshKeyNames("Meshes/Magic/AshProjectile01.nif", keys));
		CHECK(Anima::MeshKeyNames("magic\\xashprojectile01b.nif", keys));  // RE::Light matches by a part of the name
		CHECK(!Anima::MeshKeyNames("ashprojectile01\\other.nif", keys));   // never by a folder
		CHECK(!Anima::MeshKeyNames("", keys));
		CHECK(!Anima::MeshKeyNames("a.nif", {}));
	}

	void Elements()
	{
		CHECK(Anima::Natural(Anima::Element::kIce));
		CHECK(Anima::Natural(Anima::Element::kWind));
		CHECK(Anima::Natural(Anima::Element::kWater));
		CHECK(Anima::Natural(Anima::Element::kStone));
		CHECK(!Anima::Natural(Anima::Element::kFire));
		CHECK(!Anima::Natural(Anima::Element::kShock));
		CHECK(!Anima::Natural(Anima::Element::kSpirit));
		CHECK(Anima::PulseOf(Anima::Element::kFire) == Pulse::Kind::kFire);
		CHECK(Anima::PulseOf(Anima::Element::kShock) == Pulse::Kind::kShock);
		CHECK(Anima::PulseOf(Anima::Element::kStone) == Pulse::Kind::kNone);
		CHECK(Anima::PulseOf(Anima::Element::kSpirit) == Pulse::Kind::kHealing);
	}

	// the patches a player picks: a patch row is read only at its own choice, a row it replaces only with it off, a bad pick leaves the row
	// out; the choices go through the settings file; and the shipped files hold every choice's rows
	void Picks()
	{
		std::istringstream text(
			"[creature]\nrace=A\npick=PsBossStormAtronach:1\n"
			"[creature]\nrace=A\npick=PsBossStormAtronach:2\n"
			"[creature]\nrace=B\npick=DwemerGlowmapped\n"
			"[creature]\nrace=B\nunpick=DwemerGlowmapped\n"
			"[creature]\nrace=C\npick=NoSuchPatch\n"
			"[creature]\nrace=C\npick=PsBossStormAtronach:3\n"
			"[creature]\nrace=C\npick=PsBossStormAtronach:0\n"
			"[creature]\nrace=C\npick=PsBossFlameAtronach:2\n"
			"[creature]\nrace=C\npick=PsBossFlameAtronach:1.5\n"
			"[creature]\nrace=C\nunpick=Nope\n");
		std::size_t skipped = 0;
		const auto  rows = Anima::ReadCreatures(text, skipped);
		// the choice is the dropdown's place (Off 0): the Storm Atronach's 3 is past its last, as are the 0 and the 1.5
		CHECK(rows.size() == 4 && skipped == 6);
		if (rows.size() != 4) {
			return;
		}
		CHECK(rows[0].pick == std::optional<std::size_t>(4) && rows[0].pickChoice == 1 && rows[1].pickChoice == 2);
		CHECK(rows[2].pick == std::optional<std::size_t>(7) && rows[2].pickChoice == 1 && rows[3].unpick == std::optional<std::size_t>(7));
		Anima::Settings s;
		CHECK(!Anima::PickedIn(rows[0], s) && !Anima::PickedIn(rows[1], s) && !Anima::PickedIn(rows[2], s) && Anima::PickedIn(rows[3], s));
		s.picks[4] = 2;
		s.picks[7] = 1;
		CHECK(!Anima::PickedIn(rows[0], s) && Anima::PickedIn(rows[1], s) && Anima::PickedIn(rows[2], s) && !Anima::PickedIn(rows[3], s));
		std::ostringstream out;
		Anima::WriteSettings(s, out);
		std::istringstream in(out.str() + "PickPsBossFlameAtronach=7\n");
		Anima::Settings    r;
		Anima::ReadSettings(in, r);
		CHECK(r.picks[4] == 2 && r.picks[7] == 1 && r.picks[0] == 1);  // a choice past the dropdown stops at its last
		CHECK(std::ranges::all_of(Anima::Settings{}.picks, [](int a_v) { return a_v == 0; }));

		// the shipped files: every patch row reads, every choice of every patch has rows, and the Dwemer orange replaces the machines'
		// own four rows one for one
		std::array<std::array<std::size_t, 3>, Anima::kPickCount> perChoice{};
		std::size_t                                               unpicked = 0;
		std::size_t                                               fileSkips = 0;
		std::error_code                                           ec;
		const std::filesystem::path                               folder("package/SKSE/Plugins/IlluminatedCreatureLightingNG/Creatures");
		// the public repo holds the code, not the creatures files: there the shipped half is passed over and said, never failed
		if (!std::filesystem::is_directory(folder, ec)) {
			std::printf("    picks: no creatures folder beside the tests - the shipped files are not read here\n");
			return;
		}
		for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
			std::ifstream f(it->path());
			std::size_t   sk = 0;
			for (const auto& row : Anima::ReadCreatures(f, sk)) {
				if (row.pick) {
					++perChoice[*row.pick][static_cast<std::size_t>(row.pickChoice)];
				}
				unpicked += row.unpick ? 1 : 0;
			}
			fileSkips += sk;
		}
		CHECK(!ec && fileSkips == 0);
		for (std::size_t i = 0; i < Anima::kPickCount; ++i) {
			for (int c = 1; c < Anima::kPickChoices[i]; ++c) {
				CHECK(perChoice[i][static_cast<std::size_t>(c)] > 0);
			}
		}
		CHECK(unpicked == 4 && perChoice[7][1] == 4);
	}

	void SettingsText()
	{
		Anima::Settings d;
		CHECK(d.on && !d.natural && d.brightness == 100 && d.reach == 100 && d.flicker && d.deathFade && d.surge);
		CHECK(std::ranges::none_of(d.theirs, [](bool a_on) { return a_on; }));  // ours is the default on every other mod's creatures
		// the menu's steps of 5, inside the bounds: the slider and the settings file use the one snap
		CHECK(Anima::SnapPercent(102, Anima::kReachMin, Anima::kReachMax) == 100 && Anima::SnapPercent(103, Anima::kReachMin, Anima::kReachMax) == 105);
		CHECK(Anima::SnapPercent(0, Anima::kReachMin, Anima::kReachMax) == Anima::kReachMin);
		CHECK(Anima::SnapPercent(100000, Anima::kBrightnessMin, Anima::kBrightnessMax) == Anima::kBrightnessMax);
		CHECK(Anima::SnapPercent(-100000, Anima::kBrightnessMin, Anima::kBrightnessMax) == Anima::kBrightnessMin);
		// a skin's addons that count: those a wearing race takes; all of them with no wearer known, or none that fits
		const auto fits = [](int a_addon, int a_race) { return a_addon == a_race; };
		CHECK((Anima::AddonsWorn(std::vector{ 1, 2, 3 }, std::vector{ 2 }, fits) == std::vector{ 2 }));
		CHECK((Anima::AddonsWorn(std::vector{ 1, 2, 3 }, std::vector{ 3, 1 }, fits) == std::vector{ 1, 3 }));
		CHECK((Anima::AddonsWorn(std::vector{ 1, 2, 3 }, std::vector<int>{}, fits) == std::vector{ 1, 2, 3 }));
		CHECK((Anima::AddonsWorn(std::vector{ 1, 2, 3 }, std::vector{ 9 }, fits) == std::vector{ 1, 2, 3 }));
		// a null addon (0 here) never counts, on either path
		CHECK((Anima::AddonsWorn(std::vector{ 0, 1, 2 }, std::vector<int>{}, fits) == std::vector{ 1, 2 }));
		CHECK((Anima::AddonsWorn(std::vector{ 0, 1, 2 }, std::vector{ 9 }, fits) == std::vector{ 1, 2 }));
		CHECK((Anima::AddonsWorn(std::vector{ 0, 1, 2 }, std::vector{ 2 }, fits) == std::vector{ 2 }));
		CHECK(Anima::AddonsWorn(std::vector{ 0, 0 }, std::vector<int>{}, fits).empty());
		CHECK(d.kinds[0] && d.kinds[1] && d.kinds[2] && d.kinds[3]);

		Anima::Settings s;
		s.on = false;
		s.kinds[2] = false;
		s.natural = true;
		s.brightness = 150;
		s.reach = 75;
		s.shadows = false;
		s.flicker = false;
		s.theirs = { true, false, true, false };
		s.extras[0] = false;
		std::ostringstream out;
		Anima::WriteSettings(s, out);
		std::istringstream in(out.str());
		Anima::Settings    r;
		const auto         keys = Anima::ReadSettings(in, r);
		CHECK(keys == 16 + Anima::kOthers + Anima::kExtraCount + Anima::kPickCount);
		CHECK(!r.on && !r.kinds[2] && r.kinds[1] && r.natural && r.brightness == 150 && r.reach == 75 && !r.shadows && d.shadows && !r.flicker && r.deathFade);
		CHECK(r.theirs[0] && !r.theirs[1] && r.theirs[2] && !r.theirs[3]);
		CHECK(!r.extras[0]);                                                   // a light of its own switch keeps its off through the file
		CHECK(std::ranges::all_of(d.extras, [](bool a_on) { return a_on; }));  // every such light is on by default

		std::istringstream odd("\xEF\xBB\xBF[Settings]\nBrightness=99999\nReach=abc\nUnknown=1\nLights = off\n; Reach=10\n");
		Anima::Settings    o;
		CHECK(Anima::ReadSettings(odd, o) == 3);
		CHECK(o.brightness == Anima::kBrightnessMax);
		CHECK(o.reach == 100);
		CHECK(!o.on);

		// a file an older version saved has no Shadows line, so the choice kept apart is read; a comment naming it does not count
		CHECK(Anima::NamesKey(out.str(), "Shadows"));
		CHECK(!Anima::NamesKey("[Settings]\nLights=1\n; Shadows=0\nFlicker=1\n", "Shadows"));
		CHECK(Anima::NamesKey("  shadows = 0\r\n", "Shadows"));
		CHECK(!Anima::NamesKey("", "Shadows"));
		CHECK(Anima::NamesKey("\xEF\xBB\xBFShadows=0\n", "Shadows"));
		// both readers pass over the same marks: a line one of them cannot read is no line for the other
		const std::string  marks = "\xEF\xBB\xBF\xEF\xBB\xBF\xEF\xBB\xBFShadows=0\n";
		std::istringstream marked(marks);
		Anima::Settings    m;
		CHECK(Anima::ReadSettings(marked, m) == 0);
		CHECK(!Anima::NamesKey(marks, "Shadows"));

		// the choice kept apart: read off a whole file; one with a byte that is not text gives none and is never written over
		{
			const auto path = std::filesystem::temp_directory_path() / ("kept shadows check " + std::to_string(std::random_device{}()) + ".ini");
			const auto name = path.string();
			const auto kept = [&](std::string_view a_text) {
				std::ofstream(path, std::ios::binary | std::ios::trunc) << a_text;
				return Anima::ReadKeptShadows(name.c_str());
			};
			const auto none = Anima::ReadKeptShadows(name.c_str());
			CHECK(!none.choice && !none.unread);
			const auto off = kept("; kept apart\nShadows=0\n");
			CHECK(off.choice == false && !off.unread);
			CHECK(kept("Shadows=1\r\n").choice == true);
			const auto damaged = kept("\xEF\xBB\xBF; kept \x94 apart\nShadows=0\n");
			CHECK(!damaged.choice && damaged.unread && !damaged.why.empty());
			const auto zeros = kept(std::string_view("Shadows=0\n\0\0", 12));
			CHECK(!zeros.choice && zeros.unread && !zeros.why.empty());
			const auto silent = kept("Lights=1\n; Shadows=0\n");
			CHECK(!silent.choice && !silent.unread);
			std::error_code ec;
			std::filesystem::remove(path, ec);
		}

		// a creature's own switch: every creature is on until switched off; off ones go through the file one line each, and back on
		// leaves no line (an older file with no such line reads with every creature on)
		Anima::Settings c;
		CHECK(Anima::CreatureOn(c, "Flame Atronach") && !c.creaturesOff);
		Anima::SetCreatureOn(c, "Flame Atronach", false);
		Anima::SetCreatureOn(c, "Wisp (Soul Cairn)", false);
		CHECK(!Anima::CreatureOn(c, "Flame Atronach") && !Anima::CreatureOn(c, "Wisp (Soul Cairn)") && Anima::CreatureOn(c, "Spriggan"));
		const auto         held = c.creaturesOff;
		std::ostringstream cOut;
		Anima::WriteSettings(c, cOut);
		std::istringstream cIn(cOut.str());
		Anima::Settings    cr;
		Anima::ReadSettings(cIn, cr);
		CHECK(!Anima::CreatureOn(cr, "Flame Atronach") && !Anima::CreatureOn(cr, "Wisp (Soul Cairn)") && Anima::CreatureOn(cr, "Spriggan"));
		Anima::SetCreatureOn(c, "Flame Atronach", true);
		Anima::SetCreatureOn(c, "Wisp (Soul Cairn)", true);
		CHECK(!c.creaturesOff && held && held->size() == 2);  // a list already handed out never changes under its reader

		// dark until noticed: off by default, written and read back on
		Anima::Settings n;
		CHECK(!n.noticed);
		n.noticed = true;
		std::ostringstream nOut;
		Anima::WriteSettings(n, nOut);
		std::istringstream nIn(nOut.str());
		Anima::Settings    nr;
		Anima::ReadSettings(nIn, nr);
		CHECK(nr.noticed);

		// the flicker after the fade-up: on by default, its off written and read back; it stops the flicker only with dark until noticed on,
		// and the flicker switch still turns every flicker off
		CHECK(n.noticeFlicker && nr.noticeFlicker);
		n.noticeFlicker = false;
		std::ostringstream fOut;
		Anima::WriteSettings(n, fOut);
		std::istringstream fIn(fOut.str());
		Anima::Settings    fr;
		Anima::ReadSettings(fIn, fr);
		CHECK(!fr.noticeFlicker && fr.noticed && !Anima::Flickers(fr));
		fr.noticed = false;
		CHECK(Anima::Flickers(fr));
		fr.flicker = false;
		fr.noticed = true;
		fr.noticeFlicker = true;
		CHECK(!Anima::Flickers(fr));
		CHECK(Anima::Flickers(Anima::Settings{}));

		// the switch for glow art a replacer emptied: off by default, written and read back on
		Anima::Settings g;
		CHECK(!g.noGlowUndead);
		g.noGlowUndead = true;
		std::ostringstream gOut;
		Anima::WriteSettings(g, gOut);
		std::istringstream gIn(gOut.str());
		Anima::Settings    gr;
		Anima::ReadSettings(gIn, gr);
		CHECK(gr.noGlowUndead);

		// each creature's brightness (his 1149): 100 with no entry, snapped and kept in range, through the file and back; 100 again
		// leaves no entry, and a map already handed out never changes under its reader
		Anima::Settings b;
		CHECK(Anima::CreatureBrightness(b, "Wispmother") == 100 && !b.creatureBrightness);
		Anima::SetCreatureBrightness(b, "Wispmother", 252);
		Anima::SetCreatureBrightness(b, "Draugr", 1);
		Anima::SetCreatureBrightness(b, "Spriggan", 9999);
		CHECK(Anima::CreatureBrightness(b, "Wispmother") == 250 && Anima::CreatureBrightness(b, "Draugr") == Anima::kCreatureBrightnessMin);
		CHECK(Anima::CreatureBrightness(b, "Spriggan") == Anima::kCreatureBrightnessMax && Anima::CreatureBrightness(b, "Wisp") == 100);
		// the always-lit switch: off for all by default, through the file and back, and a creature's name with a bar in it read whole
		CHECK(!Anima::AlwaysLit(b, "Wispmother") && !b.alwaysLit);
		Anima::SetAlwaysLit(b, "Wispmother", true);
		Anima::SetCreatureBrightness(b, "Odd | Name", 40);
		std::ostringstream bOut;
		Anima::WriteSettings(b, bOut);
		std::istringstream bIn(bOut.str());
		Anima::Settings    br;
		Anima::ReadSettings(bIn, br);
		CHECK(Anima::CreatureBrightness(br, "Wispmother") == 250 && Anima::CreatureBrightness(br, "Draugr") == Anima::kCreatureBrightnessMin);
		CHECK(Anima::CreatureBrightness(br, "Odd | Name") == 40 && Anima::CreatureBrightness(br, "Wisp") == 100);
		CHECK(Anima::AlwaysLit(br, "Wispmother") && !Anima::AlwaysLit(br, "Draugr"));
		CHECK(Anima::AnyAlwaysLit({ "Draugr", "Wispmother" }, br) && !Anima::AnyAlwaysLit({ "Draugr" }, br) && !Anima::AnyAlwaysLit({}, br));
		const auto heldBright = b.creatureBrightness;
		for (const auto* name : { "Wispmother", "Draugr", "Spriggan", "Odd | Name" }) {
			Anima::SetCreatureBrightness(b, name, 100);
		}
		Anima::SetAlwaysLit(b, "Wispmother", false);
		CHECK(!b.creatureBrightness && !b.alwaysLit && heldBright && heldBright->size() == 4);
		// a line with no bar or no name sets nothing; a percent that is no number keeps the old one
		std::istringstream bOdd("CreatureBrightness=Draugr\nCreatureBrightness=|50\nCreatureBrightness=Wisp|abc\nCreatureAlwaysLit=\n");
		Anima::Settings    bo;
		CHECK(Anima::ReadSettings(bOdd, bo) == 1 && !bo.creatureBrightness && !bo.alwaysLit);
	}

	void Showing()
	{
		Anima::Row      fire;
		Anima::Row      ice;
		Anima::Settings s;
		fire.element = Anima::Element::kFire;
		ice.element = Anima::Element::kIce;
		CHECK(Anima::Shown(fire, s));
		CHECK(!Anima::Shown(ice, s));  // the elements that should not glow are off by default
		s.natural = true;
		CHECK(Anima::Shown(ice, s));
		s.kinds[0] = false;
		CHECK(!Anima::Shown(fire, s));
		s.kinds[0] = true;
		s.on = false;
		CHECK(!Anima::Shown(fire, s));

		// a creature's own switch: its body rows (glow, eyes, machines) go off with it, a spell row of the same name does not; a row names
		// its creature with creature=, else by its own name
		std::istringstream named(
			"[creature]\nname=Draugr eyes\nrace=DraugrRace\nkind=eyes\ncreature=Draugr\ncolor=80,218,255\n"
			"[creature]\nname=Draugr\nrace=DraugrRace\ncolor=80,218,255\n"
			"[creature]\nname=Draugr\nmodel=magic\\shout.nif\nkind=spell\ncolor=1,2,3\n");
		std::size_t sNamed = 0;
		const auto  nr = Anima::ReadCreatures(named, sNamed);
		CHECK(nr.size() == 3 && nr[0].creature == "Draugr" && nr[1].creature == "Draugr");
		Anima::Settings off;
		Anima::SetCreatureOn(off, "Draugr", false);
		CHECK(nr.size() == 3 && !Anima::Shown(nr[0], off) && !Anima::Shown(nr[1], off) && Anima::Shown(nr[2], off));

		// a creature's brightness (his 1149) reaches its own lights, eyes and glow, never a spell row of the same name
		Anima::Settings dim;
		Anima::SetCreatureBrightness(dim, "Draugr", 50);
		CHECK(nr.size() == 3 && Anima::CreatureShare(nr[0], dim) == 0.5f && Anima::CreatureShare(nr[1], dim) == 0.5f);
		CHECK(nr.size() == 3 && Anima::CreatureShare(nr[2], dim) == 1.0f && Anima::CreatureShare(nr[0], Anima::Settings{}) == 1.0f);

		// his "Spells too": a caster is switched off by the switch its body's first row names, one identity per caster; a second row under
		// another name (an eyes row named apart) neither keeps it lit nor switches it off; a body with no switch never is
		Anima::Settings sw;
		CHECK(!Anima::CasterSwitchedOff({}, sw) && !Anima::CasterSwitchedOff({ "Spriggan" }, sw));
		Anima::SetCreatureOn(sw, "Spriggan", false);
		CHECK(Anima::CasterSwitchedOff({ "Spriggan" }, sw) && Anima::CasterSwitchedOff({ "Spriggan", "Spriggan Eyes" }, sw));
		CHECK(!Anima::CasterSwitchedOff({ "Burnt Spriggan", "Spriggan" }, sw));
		Anima::SetCreatureOn(sw, "Burnt Spriggan", false);
		CHECK(Anima::CasterSwitchedOff({ "Burnt Spriggan", "Spriggan" }, sw) && !Anima::CasterSwitchedOff({}, sw));

		// a row of its own switch (his 575): read off switch=, shown only while that switch is on; a switch name no menu has leaves the row
		// out (counted), so no light is left on with nothing to turn it off
		std::istringstream steam(
			"[creature]\nname=Steam\nmodel=magic\\steam.nif\nkind=spell\nelement=fire\nswitch=CenturionSteam\ncolor=255,133,75\n"
			"[creature]\nname=Odd\nmodel=magic\\odd.nif\nkind=spell\nelement=fire\nswitch=NoSuchSwitch\ncolor=1,2,3\n");
		std::size_t skipped = 0;
		const auto  rows = Anima::ReadCreatures(steam, skipped);
		CHECK(rows.size() == 1 && skipped == 1);
		if (rows.size() == 1) {
			CHECK(rows[0].extra == std::optional<std::size_t>(0));
			Anima::Settings e;
			CHECK(Anima::Shown(rows[0], e));
			e.extras[0] = false;
			CHECK(!Anima::Shown(rows[0], e));
			e.extras[0] = true;
			e.kinds[static_cast<std::size_t>(Anima::Kind::kSpell)] = false;
			CHECK(!Anima::Shown(rows[0], e));  // its kind's switch still rules it
		}
		// glow art a replacer emptied (blankif=): read off the row, the model in its normal form; a row whose art draws nothing waits for its
		// switch, one whose art draws is lit as before, and a model file with no shape, strip or particle draws nothing
		std::istringstream eyes(
			"[creature]\nname=Draugr eyes\nrace=DraugrRace\nkind=eyes\ncolor=80,218,255\n"
			"blankif=Meshes\\Actors\\Draugr\\Character Assets\\FXDraugrMaleEyes.nif\n");
		std::size_t sEyes = 0;
		auto        er = Anima::ReadCreatures(eyes, sEyes);
		CHECK(er.size() == 1 && sEyes == 0);
		if (er.size() == 1) {
			CHECK(er[0].blankIf == std::vector<std::string>{ "actors\\draugr\\character assets\\fxdraugrmaleeyes.nif" } && !er[0].blank);
			Anima::Settings b;
			CHECK(Anima::Shown(er[0], b));
			er[0].blank = true;
			CHECK(!Anima::Shown(er[0], b));
			b.noGlowUndead = true;
			CHECK(Anima::Shown(er[0], b));
		}
		CHECK(!Anima::DrawsSomething("Gamebryo File Format, Version 20.2.0.7 BSFadeNode BSXFlags NiStringsExtraData NiNode NiNode"));
		CHECK(Anima::DrawsSomething("Gamebryo BSFadeNode NiNode BSTriShape BSEffectShaderProperty"));
		CHECK(Anima::DrawsSomething("Gamebryo NiNode NiParticleSystem") && Anima::DrawsSomething("Gamebryo NiNode NiTriStrips") && !Anima::DrawsSomething(""));

		Anima::Row stray;
		stray.extra = Anima::kExtraCount;  // never made by the reader; a bad index lights nothing rather than reading past the switches
		CHECK(!Anima::Shown(stray, Anima::Settings{}));

		// a stream row (the beams and breaths StreamRows draws): read off stream= with its records; an unknown kind of row, or one that names no
		// record, is left out and counted
		std::istringstream streams(
			"[creature]\nname=Bolt\nkind=spell\nstream=bolt\nrecord=0x4EFDF~Skyrim.esm\ncolor=81,111,255\n"
			"[creature]\nname=Odd\nkind=spell\nstream=laser\nrecord=0x1~Skyrim.esm\ncolor=1,2,3\n"
			"[creature]\nname=Bare\nkind=spell\nstream=spray\nmodel=magic\\x.nif\ncolor=1,2,3\n");
		std::size_t sStream = 0;
		const auto  sr = Anima::ReadCreatures(streams, sStream);
		CHECK(sr.size() == 1 && sStream == 2);
		CHECK(!sr.empty() && sr[0].stream == Anima::Stream::kBolt && sr[0].records.size() == 1);
		// a row's color where lights are drawn inverse square: color.isl= beside color=; none = the one color everywhere, a bad one leaves the
		// row out like a bad color=
		std::istringstream islIn(
			"[creature]\nname=Two\nkind=spell\nstream=bolt\nrecord=0x4EFDF~Skyrim.esm\ncolor=54,96,255\ncolor.isl=81,111,255\n"
			"[creature]\nname=Bad\nkind=spell\nstream=bolt\nrecord=0x4EFDF~Skyrim.esm\ncolor=1,2,3\ncolor.isl=1,2\n");
		std::size_t      sIsl = 0;
		const auto       isl = Anima::ReadCreatures(islIn, sIsl);
		const Anima::Rgb plain{ 54, 96, 255 };
		const Anima::Rgb drawnIsl{ 81, 111, 255 };
		CHECK(isl.size() == 1 && sIsl == 1 && isl[0].rgb == plain && isl[0].rgbIsl == drawnIsl && !sr[0].rgbIsl);

		// a moved row (lit by Illuminated / RELight before 1.1): moved=yes marks it, any other value leaves the row out (counted), and a row
		// without the line is not moved
		std::istringstream movedIn(
			"[creature]\nname=Moved\nmodel=magic\\a.nif\nkind=burst\nmoved=yes\ncolor=1,2,3\n"
			"[creature]\nname=Typo\nmodel=magic\\b.nif\nkind=burst\nmoved=yse\ncolor=1,2,3\n"
			"[creature]\nname=Own\nmodel=magic\\c.nif\nkind=burst\ncolor=1,2,3\n");
		std::size_t sMoved = 0;
		const auto  mv = Anima::ReadCreatures(movedIn, sMoved);
		CHECK(mv.size() == 2 && sMoved == 1);
		CHECK(mv.size() == 2 && mv[0].moved && !mv[1].moved);

		// on Vanilla a light Illuminated or RELight lit before keeps their third more: a moved row, a spell or burst row; a creature's own
		// glow, eyes and machines keep their strength, and off Vanilla nothing changes
		Anima::Row ownGlow{};
		Anima::Row movedGlow{};
		movedGlow.moved = true;
		Anima::Row spellRow{};
		spellRow.kind = Anima::Kind::kSpell;
		Anima::Row eyesRow{};
		eyesRow.kind = Anima::Kind::kEyes;
		Anima::Row burstRow{};
		burstRow.kind = Anima::Kind::kBurst;
		Anima::Row machinesRow{};
		machinesRow.kind = Anima::Kind::kMachines;
		CHECK(Near(Anima::TheirVanillaShare(burstRow, true), 1.35f) && Near(Anima::TheirVanillaShare(machinesRow, true), 1.0f));
		CHECK(Near(Anima::TheirVanillaShare(movedGlow, true), 1.35f) && Near(Anima::TheirVanillaShare(spellRow, true), 1.35f));
		CHECK(Near(Anima::TheirVanillaShare(ownGlow, true), 1.0f) && Near(Anima::TheirVanillaShare(eyesRow, true), 1.0f));
		CHECK(Near(Anima::TheirVanillaShare(movedGlow, false), 1.0f) && Near(Anima::TheirVanillaShare(spellRow, false), 1.0f));

		// an object row (a critter, a jar of bugs): object=yes on a glow row with a model; a misspelt value, a race-only row or a spell kind
		// leaves it out (counted), and a row without the line is no object
		std::istringstream objectIn(
			"[creature]\nname=Bug\nmodel=critters\\firefly\\firefly.nif\nobject=yes\ncolor=1,2,3\n"
			"[creature]\nname=Typo\nmodel=critters\\a.nif\nobject=yse\ncolor=1,2,3\n"
			"[creature]\nname=NoModel\nrace=FoxRace\nobject=yes\ncolor=1,2,3\n"
			"[creature]\nname=Spell\nmodel=magic\\a.nif\nkind=spell\nobject=yes\ncolor=1,2,3\n"
			"[creature]\nname=Body\nmodel=actors\\a.nif\ncolor=1,2,3\n");
		std::size_t sObject = 0;
		const auto  ob = Anima::ReadCreatures(objectIn, sObject);
		CHECK(ob.size() == 2 && sObject == 3);
		CHECK(ob.size() == 2 && ob[0].object && ob[0].models.front() == "critters\\firefly\\firefly.nif" && !ob[1].object);

		// a ghost row (his 573): read off shader= alone, it names a creature; it joins only a creature with no glow of its own
		std::istringstream ghost("[creature]\nname=Ghost\nshader=0x3B6CB~Skyrim.esm\nelement=spirit\ncolor=114,170,255\npoint=0,0,64\n");
		std::size_t        gs = 0;
		const auto         ghosts = Anima::ReadCreatures(ghost, gs);
		CHECK(ghosts.size() == 1 && gs == 0 && ghosts[0].shaders.size() == 1 && ghosts[0].shaders[0] == "0x3B6CB~Skyrim.esm");
		const auto glow = [](std::size_t a_i) { return a_i == 1; };  // row 1 a glow, row 2 eyes, row 9 the ghost
		CHECK((Anima::WithGhostRows(std::vector<std::size_t>{}, { 9 }, glow) == std::vector<std::size_t>{ 9 }));
		CHECK((Anima::WithGhostRows(std::vector<std::size_t>{ 2 }, { 9 }, glow) == std::vector<std::size_t>{ 2, 9 }));
		CHECK((Anima::WithGhostRows(std::vector<std::size_t>{ 1, 2 }, { 9 }, glow) == std::vector<std::size_t>{ 1, 2 }));
		CHECK((Anima::WithGhostRows(std::vector<std::size_t>{ 9 }, { 9 }, glow) == std::vector<std::size_t>{ 9 }));
	}

	void OtherMods()
	{
		CHECK(Anima::OtherModOf("illuminouselementals", "atronachflame") == std::optional<std::size_t>(1));
		CHECK(Anima::OtherModOf("dareniis creatures", "atronacharcane") == std::optional<std::size_t>(2));
		// the Emissive series by its exact folder and file; another mod's folder of the same plain name is not taken for it
		CHECK(Anima::OtherModOf("atronachs", "flame atronach") == std::optional<std::size_t>(Anima::kEmissive));
		CHECK(Anima::OtherModOf("spriggans", "spriggan") == std::optional<std::size_t>(Anima::kEmissive));
		CHECK(Anima::OtherModOf("netch", "emissive netch") == std::optional<std::size_t>(Anima::kEmissive));
		CHECK(Anima::OtherModOf("atronachs", "atronachflame") == std::optional<std::size_t>(Anima::kOtherUnnamed));
		CHECK(Anima::OtherModOf("soul gems", "emissive soul gems") == std::optional<std::size_t>(Anima::kOtherUnnamed));
		CHECK(!Anima::OtherModOf("illuminated", "explosions"));
		CHECK(!Anima::OtherModOf("illuminatedanima", "x"));
		CHECK(!Anima::OtherModOf("illuminatedcreaturelightingng", "x"));
		CHECK(Anima::OtherModOf("magic creatures of radiance", "atronachflame") == std::optional<std::size_t>(Anima::kOtherUnnamed));
	}

	// the mods that light a creature through an ability, Luminous Atronachs' route: its plugin overrides the creature's own effect, and a
	// script on that effect adds an ability of the plugin's whose effect carries the light
	void AbilityLights()
	{
		const auto luminous = Anima::NamedPluginMod("luminousatronachs.esp");
		CHECK(luminous && Anima::kOtherMods[*luminous].key == "TheirsLuminous");
		if (!luminous) {
			return;
		}
		CHECK(Anima::NamedPluginMod("luminousatronachs.esm") == luminous);
		CHECK(Anima::NamedPluginMod("luminousatronachs") == luminous);
		CHECK(!Anima::NamedPluginMod("skyrim.esm"));
		CHECK(!Anima::NamedPluginMod("luminousatronachs - patch.esp"));
		CHECK(!Anima::NamedPluginMod(""));

		Anima::Lighters none{};
		Anima::Lighters lit{};
		lit[*luminous] = true;
		const std::vector<std::string> game{ "skyrim.esm" };
		const std::vector<std::string> overridden{ "skyrim.esm", "unofficial skyrim special edition patch.esp", "luminousatronachs.esp" };
		const std::vector<std::string> made{ "luminousatronachs.esp" };
		const std::vector<std::string> stranger{ "skyrim.esm", "someonesmod.esp" };

		CHECK(!Anima::AbilityClaim(false, game, lit));                                                         // the game's own effect, no light of its own
		CHECK(Anima::AbilityClaim(false, overridden, lit) == luminous);                                        // the script's route: an override + a lit ability in that plugin
		CHECK(!Anima::AbilityClaim(false, overridden, none));                                                  // its download without lights overrides the effect and lights nothing
		CHECK(!Anima::AbilityClaim(false, stranger, lit));                                                     // another plugin overriding the effect claims nothing
		CHECK(Anima::AbilityClaim(true, made, none) == luminous);                                              // the effect itself carries the light: its maker's
		CHECK(Anima::AbilityClaim(true, stranger, none) == std::optional<std::size_t>(Anima::kOtherUnnamed));  // first file skyrim.esm: not named
		CHECK(Anima::AbilityClaim(true, {}, none) == std::optional<std::size_t>(Anima::kOtherUnnamed));
		CHECK(!Anima::AbilityClaim(false, {}, lit));

		// the same route in the other two: each plugin named by its own file, its download without lights claiming nothing
		const auto enhanced = Anima::NamedPluginMod("enhancedatronachs.esp");
		const auto illuminated = Anima::NamedPluginMod("lm_astronach.esp");
		CHECK(enhanced && Anima::kOtherMods[*enhanced].key == "TheirsEnhanced");
		CHECK(illuminated && Anima::kOtherMods[*illuminated].key == "TheirsIlluminatedAtronachs");
		CHECK(!Anima::NamedPluginMod("js emissive eyes se - johnskyrim.esp"));  // it takes over the eyes: no switch, no entry
		if (enhanced && illuminated) {
			Anima::Lighters withLights{};
			withLights[*enhanced] = true;
			const std::vector<std::string> effect{ "skyrim.esm", "enhancedatronachs.esp" };
			CHECK(Anima::AbilityClaim(false, effect, withLights) == enhanced);
			CHECK(!Anima::AbilityClaim(false, effect, none));
			CHECK(!Anima::AbilityClaim(false, std::vector<std::string>{ "skyrim.esm", "lm_astronach.esp" }, withLights));  // not that mod's light
		}
		// a row named only by the skin it wears (two looks of one body model) is a creature, not a block left out
		std::istringstream byskin("[creature]\nname=Elytra\nskin=0xA98~ccbgssse025-advdsgs.esm\ncolor=255,149,51\n");
		std::size_t        s6 = 0;
		const auto         skins = Anima::ReadCreatures(byskin, s6);
		CHECK(skins.size() == 1 && s6 == 0);
		CHECK(skins.size() == 1 && skins[0].skins.size() == 1 && skins[0].skins[0] == "0xA98~ccbgssse025-advdsgs.esm");

		Anima::Settings s;
		CHECK(!Anima::GivenBack(none, s));  // nobody lights it
		CHECK(!Anima::GivenBack(lit, s));   // ours is the default
		s.theirs[*luminous] = true;
		CHECK(Anima::GivenBack(lit, s));  // its switch gives the creature back
		CHECK(!Anima::GivenBack(none, s));
		lit[Anima::kOtherUnnamed] = true;
		CHECK(Anima::GivenBack(lit, s));  // a second mod lights it too and its switch is off: still given to the first
		s.theirs[*luminous] = false;
		CHECK(!Anima::GivenBack(lit, s));

		CHECK(Anima::TheirLightOut(true, false));    // ours shows, its switch off: put out
		CHECK(!Anima::TheirLightOut(true, true));    // its switch on: its own
		CHECK(!Anima::TheirLightOut(false, false));  // ours does not show there (ice, a kind off): theirs stays
	}

	// which rows go on Illuminated's or RELight's picker, and the line each saves under
	void Picker()
	{
		CHECK(Anima::OnThePicker(Anima::Kind::kGlow) && Anima::OnThePicker(Anima::Kind::kEyes) && Anima::OnThePicker(Anima::Kind::kMachines));
		CHECK(!Anima::OnThePicker(Anima::Kind::kSpell) && !Anima::OnThePicker(Anima::Kind::kBurst));
		CHECK(Anima::PickerKey("Flame Atronach") == "Creature|Flame Atronach");
		CHECK(Anima::PickerKey("Flame Atronach").find('=') == std::string::npos);
	}

	// glowing eyes and machines are two switches, and JS Emissive Eyes takes only the eyes
	void EyesAndMachines()
	{
		std::istringstream in("[creature]\nrace=A\nkind=eyes\n[creature]\nrace=B\nkind=machines\n");
		std::size_t        skipped = 0;
		const auto         rows = Anima::ReadCreatures(in, skipped);
		CHECK(rows.size() == 2 && skipped == 0);
		if (rows.size() != 2) {
			return;
		}
		CHECK(rows[0].kind == Anima::Kind::kEyes && rows[1].kind == Anima::Kind::kMachines);
		Anima::Settings s;
		CHECK(Anima::Shown(rows[0], s) && Anima::Shown(rows[1], s));  // both on by default
		s.kinds[static_cast<std::size_t>(Anima::Kind::kMachines)] = false;
		CHECK(Anima::Shown(rows[0], s) && !Anima::Shown(rows[1], s));
		s = {};
		s.kinds[static_cast<std::size_t>(Anima::Kind::kEyes)] = false;
		CHECK(!Anima::Shown(rows[0], s) && Anima::Shown(rows[1], s));

		std::ostringstream out;
		Anima::WriteSettings(s, out);
		std::istringstream back(out.str());
		Anima::Settings    r;
		Anima::ReadSettings(back, r);
		CHECK(!r.kinds[static_cast<std::size_t>(Anima::Kind::kEyes)] && r.kinds[static_cast<std::size_t>(Anima::Kind::kMachines)]);

		CHECK(Anima::TakenByEyesMod(Anima::Kind::kEyes, true));
		CHECK(!Anima::TakenByEyesMod(Anima::Kind::kMachines, true));  // its dwarven glow does not turn our machine lights off
		CHECK(!Anima::TakenByEyesMod(Anima::Kind::kGlow, true));
		CHECK(!Anima::TakenByEyesMod(Anima::Kind::kEyes, false));
	}

	// a Light Placer light's name and the word that hides it
	void TheirLights()
	{
		CHECK(Anima::LightPlacerFile("LP_Light[iLluminousElementals\\Wisp|MagicLightWhite01]#0") == std::optional<std::string>("illuminouselementals\\wisp"));
		CHECK(Anima::LightPlacerFile("LP_Light[Dareniis Creatures/AtronachArcane|L](3)#2") == std::optional<std::string>("dareniis creatures\\atronacharcane"));
		CHECK(!Anima::LightPlacerFile("IlluminatedCreatureLightingNGLight"));
		CHECK(!Anima::LightPlacerFile("LP_Node[x|1,2,3]#0"));
		CHECK(!Anima::LightPlacerFile("LP_Light[no bar]"));
		CHECK(!Anima::LightPlacerFile("LP_Light[|x]"));
		CHECK(!Anima::LightPlacerFile(""));
		CHECK(Anima::LightPlacerKey("Atronachs/Flame Atronach") == "atronachs\\flame atronach");

		constexpr std::uint32_t flags = 0x00000042u;
		const auto              out = Anima::CullWord(flags, true);
		CHECK((out & Anima::kCullMask) != 0 && (out & Anima::kCullScript) != 0 && (out & 0xFFu) == 0x42u);
		CHECK(Anima::CullWord(out, true) == out);       // out twice is out once
		CHECK(Anima::CullWord(out, false) == flags);    // back exactly as it was
		CHECK(Anima::CullWord(flags, false) == flags);  // nothing of ours to let go
		const std::uint32_t scripted = flags | Anima::kCullScript;
		CHECK(Anima::CullWord(scripted, true) == scripted);   // a script hid it by itself: no mark of ours
		CHECK(Anima::CullWord(scripted, false) == scripted);  // and it stays hidden
		const std::uint32_t conditions = flags | (1u << 24);  // hidden by its conditions too
		CHECK(Anima::CullWord(Anima::CullWord(conditions, true), false) == conditions);
	}

	void OverTime()
	{
		CHECK(Near(Anima::DeathShare(0.0f, true, false), 1.0f));
		CHECK(Near(Anima::DeathShare(Anima::kDeathFadeSeconds, true, false), 0.0f));
		CHECK(Near(Anima::DeathShare(100.0f, true, true), Anima::kEmberShare));
		CHECK(Near(Anima::DeathShare(0.0f, false, false), 0.0f));
		CHECK(Near(Anima::DeathShare(0.0f, false, true), Anima::kEmberShare));
		const float half = Anima::DeathShare(Anima::kDeathFadeSeconds / 2.0f, true, false);
		CHECK(half > 0.4f && half < 0.6f);
		float last = 2.0f;
		bool  falling = true;
		for (int i = 0; i <= 40; ++i) {
			const float v = Anima::DeathShare(Anima::kDeathFadeSeconds * static_cast<float>(i) / 40.0f, true, true);
			falling = falling && v <= last + 1e-6f;
			last = v;
		}
		CHECK(falling);
		CHECK(Near(Anima::SurgeLift(-1.0f), 1.0f));
		CHECK(Near(Anima::SurgeLift(Anima::kSurgeSeconds), 1.0f));
		CHECK(Near(Anima::SurgeLift(Anima::kSurgeSeconds * 0.15f), 1.0f + Anima::kSurgeLift));
		CHECK(Anima::SurgeLift(Anima::kSurgeSeconds * 0.5f) > 1.0f);
	}

	// who gets a light within the cap: a corpse with nothing left to show must not keep a living creature dark
	void TheCap()
	{
		using Chosen = std::vector<std::size_t>;
		CHECK(Anima::ChooseLit({}, 5).empty());
		CHECK((Anima::ChooseLit({ { false, 300.0f, 0 }, { false, 100.0f, 1 }, { false, 200.0f, 2 } }, 2) == Chosen{ 1, 2 }));  // the nearest
		CHECK((Anima::ChooseLit({ { true, 10.0f, 0 }, { false, 900.0f, 1 } }, 1) == Chosen{ 1 }));                             // the living first
		CHECK((Anima::ChooseLit({ { true, 10.0f, 0 }, { false, 900.0f, 1 } }, 2) == Chosen{ 1, 0 }));                          // an ember while there is room
		CHECK((Anima::ChooseLit({ { false, 10.0f, 0, true }, { false, 900.0f, 1, false } }, 1) == Chosen{ 1 }));               // a glow before a pair of eyes
		CHECK((Anima::ChooseLit({ { false, 10.0f, 0, true }, { true, 1.0f, 1, false } }, 1) == Chosen{ 0 }));                  // but the living first
		CHECK((Anima::ChooseLit({ { false, 1.0f, 0 } }, 0).empty()));                                                          // no room at all
		CHECK(Anima::KeepsLights(true, true, false, false));                                                                   // on the body it has
		CHECK(!Anima::KeepsLights(true, false, false, true));                                                                  // the game stored another body
		CHECK(!Anima::KeepsLights(true, true, true, false));                                                                   // its light has run out
		CHECK(Anima::KeepsLights(false, false, false, true));                                                                  // its body is still on its way from the loader thread
		CHECK(!Anima::KeepsLights(false, false, false, false));                                                                // its body has gone
		// a body's own row before its race's: a lich on the dragon priest race wears its own light, not the priest's eyes beside it
		CHECK((Anima::RowsFor({}, { 1, 2 }) == Chosen{ 1, 2 }));
		CHECK((Anima::RowsFor({ 5 }, { 1, 2 }) == Chosen{ 5 }));
		CHECK(Anima::RowsFor({}, {}).empty());
	}

	// the keys the game plays on a light's dimmer: no code of ours runs while they do, so each set has to be right alone
	void Keys()
	{
		const auto top = [](const std::vector<Anima::Key>& a_keys) {
			float most = 0.0f;
			for (const auto& k : a_keys) {
				most = (std::max)(most, k.value);
			}
			return most;
		};
		const auto steady = Anima::FadeKeys(2.0f, Pulse::Kind::kNone, 7u, Anima::kLoopSeconds, false);
		CHECK(steady.size() == 361);
		CHECK(Near(steady.front().time, 0.0f) && Near(steady.back().time, Anima::kLoopSeconds));
		CHECK(std::ranges::all_of(steady, [](const Anima::Key& k) { return Near(k.value, 2.0f); }));

		const auto fire = Anima::FadeKeys(2.0f, Pulse::Kind::kFire, 7u, Anima::kLoopSeconds, false);
		CHECK(Near(fire.front().value, fire.back().value));  // a loop never jumps at its seam
		CHECK(top(fire) > 2.0f && top(fire) <= 4.0f);
		CHECK(std::ranges::any_of(fire, [](const Anima::Key& k) { return k.value < 1.9f; }));  // it moves
		bool rising = true;
		for (std::size_t i = 1; i < fire.size(); ++i) {
			rising = rising && fire[i].time > fire[i - 1].time;  // the game plays keys in time order
		}
		CHECK(rising);
		const auto other = Anima::FadeKeys(2.0f, Pulse::Kind::kFire, 8u, Anima::kLoopSeconds, false);
		CHECK(!Near(fire[100].value, other[100].value) || !Near(fire[200].value, other[200].value));  // two creatures do not move together
		// every shape, its period dividing the loop or not: no jump at the seam, every key a number inside the flicker's range
		for (std::size_t k = 0; k < Pulse::kNames.size(); ++k) {
			const auto loop = Anima::FadeKeys(2.0f, static_cast<Pulse::Kind>(k), 7u, Anima::kLoopSeconds, false);
			CHECK(loop.size() == 361 && Near(loop.front().value, loop.back().value));
			CHECK(std::ranges::all_of(loop, [](const Anima::Key& a_k) { return std::isfinite(a_k.value) && a_k.value >= 0.1f - 0.001f && a_k.value <= 4.0f + 0.001f; }));
		}

		const auto surge = Anima::FadeKeys(1.0f, Pulse::Kind::kNone, 7u, Anima::kSurgeSeconds, true);
		CHECK(surge.size() == 19);
		CHECK(Near(surge.front().value, 1.0f) && Near(surge.back().value, 1.0f));  // from its fade, back to its fade
		CHECK(top(surge) > 1.0f + Anima::kSurgeLift * 0.9f && top(surge) <= 1.0f + Anima::kSurgeLift + 0.001f);

		const auto cast = Anima::FadeKeys(1.0f, Pulse::Kind::kFire, 7u, Anima::kCastSeconds, true);
		const auto calm = Anima::FadeKeys(1.0f, Pulse::Kind::kFire, 7u, Anima::kCastSeconds, false);
		CHECK(Near(cast.front().value, cast.back().value));
		CHECK(cast[3].value > calm[3].value * 1.4f);  // the surge is on top of the flicker
		CHECK(Near(cast[60].value, calm[60].value));  // and over by two seconds: only the flicker

		const auto ember = Anima::DeathKeys(1.5f, 0.25f, true);
		CHECK(Near(ember.front().value, 1.5f) && Near(ember.back().value, 0.25f));
		CHECK(Near(ember.back().time, Anima::kDeathFadeSeconds));
		bool falling = true;
		for (std::size_t i = 1; i < ember.size(); ++i) {
			falling = falling && ember[i].value <= ember[i - 1].value + 1e-5f;
		}
		CHECK(falling);
		const auto at2 = ember[20].value;
		CHECK(at2 > 0.5f && at2 < 1.3f);
		const auto out = Anima::DeathKeys(1.5f, 0.0f, true);
		CHECK(Near(out.back().value, 0.0f));
		const auto once = Anima::DeathKeys(1.5f, 0.25f, false);  // the fade switched off: straight to the end, the game needs two keys
		CHECK(once.size() == 2 && Near(once.front().value, 0.25f) && Near(once.back().value, 0.25f));

		// dark until noticed: the game's combat states give dark, part way and full; a steady light eases there and holds, rising faster than
		// it falls; a flickering one flickers on at the new share; dark stays dark
		CHECK(Near(Anima::NoticeShare(0), 0.0f) && Near(Anima::NoticeShare(1), 1.0f) && Near(Anima::NoticeShare(2), Anima::kSearchShare));
		const auto rise = Anima::NoticeKeys(1.5f, Pulse::Kind::kNone, 7u, 0.0f, 1.0f);
		CHECK(Near(rise.front().value, 0.0f) && Near(rise.back().value, 1.5f) && Near(rise.back().time, Anima::kNoticeUpSeconds, 0.05f));
		bool climbs = true;
		for (std::size_t i = 1; i < rise.size(); ++i) {
			climbs = climbs && rise[i].value >= rise[i - 1].value - 1e-5f;
		}
		CHECK(climbs);
		const auto calmDown = Anima::NoticeKeys(1.5f, Pulse::Kind::kNone, 7u, 1.5f, Anima::kSearchShare);
		CHECK(Near(calmDown.back().value, 1.5f * Anima::kSearchShare) && Near(calmDown.back().time, Anima::kNoticeDownSeconds, 0.05f));
		const auto dark = Anima::NoticeKeys(1.5f, Pulse::Kind::kFire, 7u, 0.0f, 0.0f);
		CHECK(std::ranges::all_of(dark, [](const Anima::Key& a_k) { return Near(a_k.value, 0.0f); }) && dark.back().time < 5.0f);
		// a flickering ease is only the ease: it ends on the first key of the endless flicker it is handed to at its share, so the light never
		// jumps at the hand-over, and its flicker is that loop's own last stretch
		const auto flame = Anima::NoticeKeys(1.5f, Pulse::Kind::kFire, 7u, 0.0f, 1.0f);
		const auto flameLoop = Anima::FadeKeys(1.5f, Pulse::Kind::kFire, 7u, Anima::kLoopSeconds, false);
		CHECK(Near(flame.back().time, Anima::kNoticeUpSeconds, 0.05f) && Near(flame.front().value, 0.0f));
		CHECK(Near(flame.back().value, flameLoop.front().value, 1e-4f));
		const auto searching = Anima::NoticeKeys(1.5f, Pulse::Kind::kShock, 9u, 1.5f, Anima::kSearchShare);
		const auto searchLoop = Anima::FadeKeys(1.5f * Anima::kSearchShare, Pulse::Kind::kShock, 9u, Anima::kLoopSeconds, false);
		CHECK(Near(searching.back().time, Anima::kNoticeDownSeconds, 0.05f) && Near(searching.back().value, searchLoop.front().value, 1e-4f));
		// the loop's fade at any moment is the key FadeKeys gives it there, its seam included
		bool same = true;
		for (std::size_t i = 0; i < flameLoop.size(); i += 7) {
			same = same && Near(Anima::LoopFade(1.5f, Pulse::Kind::kFire, 7u, flameLoop[i].time), flameLoop[i].value, 1e-4f);
		}
		CHECK(same && Near(Anima::LoopFade(1.5f, Pulse::Kind::kFire, 7u, Anima::kLoopSeconds), flameLoop.back().value, 1e-4f));
		// only a flickering light with something to show is handed over; a steady or dark one holds the ease's end
		CHECK(Anima::HandsOver(Pulse::Kind::kFire, 1.0f) && Anima::HandsOver(Pulse::Kind::kShock, Anima::kSearchShare));
		CHECK(!Anima::HandsOver(Pulse::Kind::kNone, 1.0f) && !Anima::HandsOver(Pulse::Kind::kFire, 0.0f));
		// the ease has run out once the dimmer's own run time reaches its last key; a dimmer just started still shows the run before it
		// (its last time is the game's start mark), and that is no answer
		CHECK(!Anima::KeysRunOut(Anima::kNotRunYet, 30.0f, Anima::kNoticeUpSeconds));
		CHECK(!Anima::KeysRunOut(0.4f, 1.0f, Anima::kNoticeUpSeconds) && Anima::KeysRunOut(2.0f, 1.5f, Anima::kNoticeUpSeconds));
		CHECK(Anima::KeysRunOut(9.0f, 3.2f, Anima::kNoticeDownSeconds) && !Anima::KeysRunOut(9.0f, 2.9f, Anima::kNoticeDownSeconds));
		// a creature lit part way through its fight starts at the state the game last announced for it; a change part way through an ease
		// starts at the fade the light shows - a flickering one included, and above full (a cast's surge) - and a fade that cannot be read
		// starts from the full fade at the share it knew
		CHECK(Anima::StartState(true, true) == 2 && Anima::StartState(true, false) == 1 && Anima::StartState(false, true) == 0 &&
			  Anima::StartState(false, false) == 0);
		CHECK(Near(Anima::NoticeShare(Anima::StartState(true, true)), Anima::kSearchShare));  // searching at a save's load: half, never full or dark
		CHECK(Near(Anima::StartFade(0.3f, 1.5f, 1.0f), 0.3f) && Near(Anima::StartFade(2.4f, 1.5f, 0.5f), 2.4f) &&
			  Near(Anima::StartFade(std::nanf(""), 1.5f, 0.5f), 0.75f) && Near(Anima::StartFade(-1.0f, 1.5f, 0.0f), 0.0f));
		const auto cutShort = Anima::NoticeKeys(1.5f, Pulse::Kind::kFire, 7u, 0.3f, 0.0f);                // a flickering rise ended at 0.3
		const auto inSurge = Anima::NoticeKeys(1.5f, Pulse::Kind::kFire, 7u, 2.4f, Anima::kSearchShare);  // a search starts mid-surge
		CHECK(Near(cutShort.front().value, 0.3f) && Near(cutShort.back().value, 0.0f) && Near(inSurge.front().value, 2.4f) &&
			  Near(inSurge.back().value, 1.5f * Anima::kSearchShare, 0.5f));
	}

	// the shared light numbers every light of this mod is dressed with (LightMath.h)
	void LightNumbers()
	{
		using namespace LightKit;
		// an inverse-square light's cutoff and the reach it gives back, clamped where Community Shaders reads a cutoff
		CHECK(Near(CutoffFor(1.0f, 100.0f), kK / (10000.0f + kLightSize * kLightSize)));
		CHECK(Near(IslReach(1.0f, CutoffFor(1.0f, 200.0f)), 200.0f, 0.01f));
		CHECK(CutoffFor(0.0001f, 5000.0f) == Isl::kLowestCutoff && CutoffFor(100.0f, 1.0f) == Isl::kHighestCutoff);
		CHECK(CutoffFor(1.0f, 0.0f) == Isl::kHighestCutoff && IslReach(0.0f, 0.5f) == 0.0f && IslReach(1.0f, 0.0f) == 0.0f);
		// the same light on ENB and Vanilla: reach 133 drawn at radius 178 with fade 1.14, never under the radius it states
		CHECK(Near(PlainAt(2.0f, 0.0f, 133.0f).fade, 2.28f) && Near(PlainAt(2.0f, 0.0f, 133.0f).radius, 178.0f, 0.01f));
		CHECK(Near(PlainAt(1.0f, 300.0f, 133.0f).radius, 300.0f));
		// a record's size as Light Placer reads it: 50 or more is a field of view, so the house size
		CHECK(LightPlacerSize(2.0f) == 2.0f && LightPlacerSize(0.0f) == 0.01f && LightPlacerSize(49.9f) == 49.9f);
		CHECK(LightPlacerSize(50.0f) == kLightSize && LightPlacerSize(90.0f) == kLightSize);
		// a fade controller's value: step, linear, cubic; held at its ends; no keys give 0
		const std::vector<std::pair<float, float>> keys{ { 0.0f, 0.0f }, { 1.0f, 1.0f }, { 2.0f, 0.0f } };
		CHECK(KeyAt(keys, 0, 0.5f) == 0.0f && Near(KeyAt(keys, 1, 0.5f), 0.5f) && Near(KeyAt(keys, 2, 0.25f), 0.15625f));
		CHECK(KeyAt(keys, 1, -1.0f) == 0.0f && KeyAt(keys, 1, 3.0f) == 0.0f && Near(KeyAt(keys, 1, 1.5f), 0.5f) && KeyAt({}, 1, 0.5f) == 0.0f);
		// linear light to the screen's color, clamped to 0..1
		CHECK(ToScreen(0.0f) == 0.0f && Near(ToScreen(0.5f), 0.7354f) && Near(ToScreen(2.0f), 1.0f) && ToScreen(-1.0f) == 0.0f);
		// an art's color off its shader layers: grey, white and near-black layers count for nothing
		const std::array<std::uint8_t, 3> orange{ 255, 128, 0 };
		CHECK(ChromaMean({ { 0.5f, 0.25f, 0.0f }, { 1.0f, 1.0f, 1.0f }, { 0.01f, 0.0f, 0.0f } }) == orange && !ChromaMean({ { 1.0f, 1.0f, 1.0f } }) &&
			  !ChromaMean({}));
	}

	// the Advanced Settings file: the shared reader and writer, this mod's knobs, the file the download ships, and what each value moves
	void Advanced()
	{
		AdvancedSettingsChecks::Run(Check);
		AdvancedSettingsChecks::Table(Check, Anima::kAdvancedKnobs);
		AdvancedSettingsChecks::Shipped(Check, "package/SKSE/Plugins/IlluminatedCreatureLightingNG", Anima::kAdvancedTitle, Anima::kAdvancedKnobs);
		// the file at its defaults is the mod as it was: every value the constant it replaced
		const auto          d = Anima::TuningOf(AdvancedSettings::Defaults(Anima::kAdvancedKnobs));
		const Anima::Tuning t{};
		CHECK(d.litShaders == Anima::kLitShaders && d.litPlain == Anima::kLitPlain && d.objectsShaders == Anima::kObjectsShaders &&
			  d.objectsPlain == Anima::kObjectsPlain);
		CHECK(Near(d.flickerSwing, 1.0f) && Near(d.deathFadeSeconds, Anima::kDeathFadeSeconds) && Near(d.emberShare, Anima::kEmberShare) &&
			  Near(d.surgeSeconds, Anima::kSurgeSeconds) && Near(d.surgeLift, Anima::kSurgeLift) && Near(d.searchShare, Anima::kSearchShare) &&
			  Near(d.noticeUpSeconds, Anima::kNoticeUpSeconds) && Near(d.noticeDownSeconds, Anima::kNoticeDownSeconds));
		CHECK(t.litShaders == d.litShaders && Near(t.noticeDownSeconds, d.noticeDownSeconds) && Near(t.flickerSwing, d.flickerSwing));
		// each value reaches what it names: the fade-up's length, the search share, the death fade, no flicker at 0, a longer surge
		Anima::gTuning.noticeUpSeconds = 4.0f;
		Anima::gTuning.searchShare = 0.25f;
		Anima::gTuning.deathFadeSeconds = 8.0f;
		Anima::gTuning.flickerSwing = 0.0f;
		Anima::gTuning.surgeSeconds = 1.2f;
		const auto rise = Anima::NoticeKeys(1.5f, Pulse::Kind::kFire, 7u, 0.0f, 1.0f);
		CHECK(Near(rise.back().time, 4.0f, 0.05f) && Near(Anima::NoticeShare(2), 0.25f));
		const auto dying = Anima::DeathKeys(1.5f, 0.0f, true);
		CHECK(Near(dying.back().time, 8.0f) && Near(Anima::DeathShare(4.0f, true, false), 0.5f, 0.01f));
		const auto flat = Anima::FadeKeys(2.0f, Pulse::Kind::kFire, 7u, Anima::kLoopSeconds, false);
		CHECK(std::ranges::all_of(flat, [](const Anima::Key& a_k) { return Near(a_k.value, 2.0f); }));
		// a time off the key grid still ends exactly on its target: dark is reached, the ember is reached
		Anima::gTuning.noticeDownSeconds = 0.23f;
		Anima::gTuning.deathFadeSeconds = 0.59f;
		const auto offGrid = Anima::NoticeKeys(1.5f, Pulse::Kind::kNone, 7u, 1.5f, 0.0f);
		CHECK(Near(offGrid.back().time, 0.23f, 1e-4f) && Near(offGrid.back().value, 0.0f, 1e-5f));
		const auto offGridDeath = Anima::DeathKeys(1.5f, 0.0f, true);
		CHECK(Near(offGridDeath.back().time, 0.59f, 1e-4f) && Near(offGridDeath.back().value, 0.0f, 1e-5f));
		// the shared files' CodeRabbit fixes: a line shown as text may carry a plain percent sign but no conversion of its own
		// ("%ige" reads as %i); not knowing how a line is shown, any stray percent is refused (printf reads every one)
		CHECK(TranslationText::Usable("Brightness", "100 % Helligkeit", TranslationText::Shown::kText) &&
			  !TranslationText::Usable("Brightness", "100 % Helligkeit") && !TranslationText::Usable("Brightness", "100%ige Helligkeit") &&
			  !TranslationText::Usable("Lit %d", "%s beleuchtet"));
		// a menu name stays one level whatever slashes and backslashes its translation brings
		CHECK(TranslationText::MenuName("Configs", "A/B") == "A\\/B" && TranslationText::MenuName("Configs", "A\\B") == "A\\B" && TranslationText::MenuName("Configs", "A\\/B") == "A\\\\/B");
		CHECK(TranslationText::MenuName("Items/Spells", "A/B") == "A/B" && TranslationText::MenuName("Items/Spells", "A\\\\/B") == "Items/Spells" && TranslationText::MenuName("Items/Spells", "/B") == "Items/Spells" && TranslationText::MenuName("Items/Spells", "A/") == "Items/Spells");
		CHECK(TranslationText::Usable("100%.\r\nMore", "%100.\r\nDaha") && TranslationText::Usable("100%-\r\nMore", "100%-\nDaha"));
		// a conversion after an unmatched brace is still read: a swapped one is refused both ways, a kept one taken
		CHECK(!TranslationText::Usable("Count {%d", "Count {%s", TranslationText::Shown::kPrintf) &&
			  !TranslationText::Usable("Count {%d", "Count {%s") && TranslationText::Usable("Count {%d", "Zahl {%d"));
		// a bad run time reads fully lit
		CHECK(Near(LightKit::DimmerShare(0.0f, 1.0f, 1.0f, 0.0f, std::nanf(""), false), 1.0f) &&
			  Near(LightKit::DimmerShare(0.0f, 1.0f, 1.0f, 0.0f, std::nanf(""), true), 1.0f));
		CHECK(Anima::SurgeLift(0.9f) > 1.0f && Near(Anima::SurgeLift(1.2f), 1.0f));
		// a Light Placer light's blackList / whiteList (the claim reader): a blackListed creature is not claimed by that light, a
		// whiteList claims only its forms (none when its forms are all missing), and no light read claims every creature
		{
			const Anima::LightFilter              plain{};
			const Anima::LightFilter              black{ false, {}, { 0x60DAFu } };
			const Anima::LightFilter              white{ true, { 0x23AA6u }, {} };
			const Anima::LightFilter              whiteMissing{ true, {}, {} };
			const std::vector<std::uint32_t>      burst{ 0xFF000A75u, 0x60DAFu };
			const std::vector<std::uint32_t>      flame{ 0xFF0008E2u, 0x23AA6u };
			const std::vector<Anima::LightFilter> onlyBlack{ black };
			CHECK(!Anima::ClaimsForm(onlyBlack, burst) && Anima::ClaimsForm(onlyBlack, flame));
			CHECK(Anima::ClaimsForm({ black, plain }, burst) && Anima::ClaimsForm({}, burst));
			CHECK(Anima::FilterLights(white, flame) && !Anima::FilterLights(white, burst) && !Anima::FilterLights(whiteMissing, flame));
			// the last creature switched back on leaves no list, so nothing reads as switched off (ApplySpellRecords' flag)
			{
				Anima::Settings s;
				Anima::SetCreatureOn(s, "Spriggan Matron", false);
				Anima::SetCreatureOn(s, "Dwarven Spider", false);
				const bool two = s.creaturesOff && s.creaturesOff->size() == 2;
				Anima::SetCreatureOn(s, "Dwarven Spider", true);
				const bool one = s.creaturesOff && s.creaturesOff->size() == 1 && !Anima::CreatureOn(s, "Spriggan Matron");
				Anima::SetCreatureOn(s, "Spriggan Matron", true);
				CHECK(two && one && !s.creaturesOff && Anima::CreatureOn(s, "Spriggan Matron"));
			}
			// the reader's way (Light Placer 5.2.0): an empty whiteList filters nothing, one that resolved to some forms keeps filtering, and one
			// that named forms of which none is installed reaches nothing
			CHECK(!Anima::MakeFilter({}, {}).hasOnly && Anima::FilterLights(Anima::MakeFilter({}, {}), flame) &&
				  Anima::MakeFilter({ 0x23AA6u }, {}).hasOnly && !Anima::FilterLights(Anima::MakeFilter({ 0x23AA6u }, {}), burst));
			CHECK(!Anima::FilterLights(Anima::MakeFilter({}, {}, true), flame) && !Anima::ClaimsForm({ Anima::MakeFilter({}, {}, true) }, flame) &&
				  Anima::FilterLights(Anima::MakeFilter({ 0x23AA6u }, {}, true), flame));
		}
		// values read off the file set the tuning, a count rounded and never below 0
		const std::array<float, 12> mine{ 4.0f, 2.0f, 0.0f, 1.0f, 0.5f, 6.0f, 0.1f, 1.0f, 1.5f, 0.75f, 2.0f, 5.0f };
		const auto                  m = Anima::TuningOf(mine);
		CHECK(m.litShaders == 4 && m.objectsShaders == 0 && Near(m.flickerSwing, 0.5f) && Near(m.noticeDownSeconds, 5.0f) && Near(m.searchShare, 0.75f));
		Anima::gTuning = {};
		CHECK(Near(Anima::NoticeShare(2), Anima::kSearchShare) && Near(Anima::NoticeKeys(1.5f, Pulse::Kind::kNone, 7u, 0.0f, 1.0f).back().time, 1.5f, 0.05f));
	}
}

int main()
{
	CreatureFiles();
	Paths();
	Elements();
	SettingsText();
	Picks();
	Showing();
	OtherMods();
	AbilityLights();
	TheirLights();
	EyesAndMachines();
	Picker();
	TheCap();
	OverTime();
	Keys();
	Advanced();
	LightNumbers();
	EnbShaderLightsChecks::Run(Check);  // ENB Lights For Effect Shaders: its ini, its shader test, its models
	Po3TweaksChecks::Run(Check);        // powerofthree's Tweaks: a form key's two spellings, its ini switch, the verdict, both paths
	RowParkChecks::Run(Check);
	SettingsFileChecks::Run(Check);  // a settings file there but unreadable is never "no file"
	std::printf("%d passed, %d failed\n", gPassed, gFailed);
	if (gPassed + gFailed < kFloor) {
		std::printf("FAIL: only %d checks ran, fewer than the floor %d\n", gPassed + gFailed, kFloor);
		return 1;
	}
	return gFailed ? 1 : 0;
}
