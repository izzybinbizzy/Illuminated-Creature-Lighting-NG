// Our plugins' Advanced Settings file - its off-game checks (master: Tools\Shared Plugin Code, every copy kept equal by shared code sync.py)
// Copyright (C) 2026 izzydoingit
// GPL-3.0-or-later; see the LICENSE file.
//
// Run by each carrying plugin's own tests: Run (the reader and writer on a made-up table) adds kCount to the test's floor, Table (the
// plugin's own knobs) kTableCount, Shipped (the file in its package equals the file at the defaults) kShippedCount. With the environment
// variable ADVANCED_DEFAULTS_WRITE set, Shipped writes the package's file first: it is made from the table, never by hand.
#pragma once

#include "AdvancedSettings.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <istream>
#include <iterator>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <string_view>
#include <utility>

namespace AdvancedSettingsChecks
{
	using Check = void (*)(bool a_ok, const char* a_what, int a_line);

	// the checks each call makes (raise them when checks are added)
	inline constexpr int kCount = 76;
	inline constexpr int kTableCount = 5;
	inline constexpr int kShippedCount = 2;

	namespace Detail
	{
		inline constexpr std::array<AdvancedSettings::Knob, 3> kSample{ {
			{ "Lights", "Count", "How many lights.", 16.0f, 1.0f, 32.0f, true, true },
			{ "Lights", "Swing", "How much it swings.", 1.0f, 0.0f, 2.0f, false, false },
			{ "Fade", "Seconds", "How long it fades.", 4.0f, 0.5f, 20.0f, false, false },
		} };

		[[nodiscard]] inline AdvancedSettings::Result ReadText(const std::string& a_text)
		{
			std::istringstream in(a_text);
			return AdvancedSettings::Read(in, kSample);
		}

		[[nodiscard]] inline std::string FileText(const std::filesystem::path& a_path)
		{
			std::ifstream in(a_path, std::ios::binary);
			return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
		}

		inline void Put(const std::filesystem::path& a_path, std::string_view a_text)
		{
			std::ofstream out(a_path, std::ios::binary | std::ios::trunc);
			out << a_text;
		}

		// text as UTF-16 little-endian with its mark, as Notepad's "Unicode" saves it (ASCII text only)
		[[nodiscard]] inline std::string Wide(std::string_view a_text)
		{
			std::string out("\xFF\xFE", 2);
			for (const char c : a_text) {
				out.push_back(c);
				out.push_back('\0');
			}
			return out;
		}

		// a stream whose text ends in a read that breaks: the next read after its text throws, which the stream reads as a failure
		struct BreaksAfter : std::streambuf
		{
			explicit BreaksAfter(std::string a_text) :
				text(std::move(a_text))
			{
				setg(text.data(), text.data(), text.data() + text.size());
			}
			int_type underflow() override { throw std::runtime_error("the read broke"); }

			std::string text;
		};

		// whether an environment variable is set: MSVC refuses getenv as unsafe (C4996, an error under /WX), so its own _dupenv_s there
		[[nodiscard]] inline bool EnvSet(const char* a_name)
		{
#if defined(_MSC_VER)
			char*       value = nullptr;
			std::size_t size = 0;
			const bool  set = _dupenv_s(&value, &size, a_name) == 0 && value != nullptr;
			std::free(value);
			return set;
#else
			return std::getenv(a_name) != nullptr;
#endif
		}
	}

#define ADVANCED_CHECK(x) a_check((x), #x, __LINE__)

	inline void Run(Check a_check)
	{
		// a reset note's CR LF is one line end in the file; a lone CR stays in its line
		const auto withNote = [](std::string_view a_note) {
			return AdvancedSettings::Text("Sample", Detail::kSample, AdvancedSettings::Defaults(Detail::kSample), a_note, false);
		};
		ADVANCED_CHECK(withNote("first\r\nsecond") == withNote("first\nsecond"));
		ADVANCED_CHECK(withNote("first\rsecond").find("first\rsecond") != std::string::npos);
		using Detail::kSample;
		using Detail::ReadText;
		const auto defaults = AdvancedSettings::Defaults(kSample);
		// nothing read: every default, and the file needs writing
		const auto none = ReadText("");
		ADVANCED_CHECK(none.values == defaults);
		ADVANCED_CHECK(!none.complete && none.read == 0 && none.warnings.empty());
		// a UTF-8 mark, notes, other cases, a note after a value: read; a whole value rounded
		const auto good = ReadText("\xEF\xBB\xBF; a note\n[lights]\n  COUNT = 7.6 ; seven\nswing=0.5\n\n# another\n[FADE]\nseconds=2.25\n");
		ADVANCED_CHECK(good.complete && good.read == 3 && good.warnings.empty());
		ADVANCED_CHECK(good.values[0] == 8.0f && good.values[1] == 0.5f && good.values[2] == 2.25f);
		// out of range: clamped and named; not a number: named, the value it had stays until a later line of the same key gives one; the same
		// key twice with a number: the first
		const auto bad = ReadText("[Lights]\nCount=99\nCount=4\nSwing=fast\nSwing=1.5\n[Fade]\nSeconds=-3\n");
		ADVANCED_CHECK(bad.values[0] == 32.0f && bad.values[1] == 1.5f && bad.values[2] == 0.5f);
		ADVANCED_CHECK(bad.warnings.size() == 4 && bad.read == 3 && ReadText("[Lights]\nSwing=fast\n").values[1] == 1.0f);
		// a key in the wrong section (read where it belongs, the same key again later is written twice), and a line with no =: named, and
		// the file is written again
		const auto odd = ReadText("[Fade]\nCount=3\n[Lights]\nCount=5\nSwing=1\nWhat\n[Fade]\nSeconds=4\n");
		ADVANCED_CHECK(!odd.complete && odd.warnings.size() == 3 && odd.values[0] == 3.0f);
		// an older file's section (renamed or misspelled): its keys still read, each named, and the file written again in today's sections
		const auto moved = ReadText("[Old Lights]\nCount=5\nSwing=0.5\n[Fade]\nSeconds=4\n");
		ADVANCED_CHECK(!moved.complete && moved.read == 3 && moved.values[0] == 5.0f && moved.values[1] == 0.5f && moved.warnings.size() == 2);
		ADVANCED_CHECK(moved.warnings[0] == "[Old Lights] Count is read as [Lights] Count");
		// a misspelled key: named with the setting it most likely is; one too far off from any: named alone; nothing of theirs read
		const auto spelt = ReadText("[Lights]\nCuont=5\nswign=0\n[Fade]\nSecs=2\nZebra=1\n");
		ADVANCED_CHECK(!spelt.complete && spelt.read == 0 && spelt.values == defaults && spelt.warnings.size() == 4);
		ADVANCED_CHECK(spelt.warnings[0] == "[Lights] Cuont is no setting; it is left out - the nearest setting is [Lights] Count" &&
					   spelt.warnings[1] == "[Lights] swign is no setting; it is left out - the nearest setting is [Lights] Swing" &&
					   spelt.warnings[2] == "[Fade] Secs is no setting; it is left out" && spelt.warnings[3] == "[Fade] Zebra is no setting; it is left out");
		// a comma, a unit, nan and inf are not numbers
		for (const char* text : { "[Fade]\nSeconds=0,5\n", "[Fade]\nSeconds=3s\n", "[Fade]\nSeconds=nan\n", "[Fade]\nSeconds=inf\n" }) {
			const auto r = ReadText(text);
			ADVANCED_CHECK(r.values[2] == 4.0f && r.warnings.size() == 1);
		}
		// a leading + is the number; a number past every range is held at the limit its size names (400 nines then e-1 is huge, a 0.
		// with 400 zeros then 1 is tiny), whatever sign its exponent has
		const auto plus = ReadText("[Lights]\nSwing=+0.5\n");
		ADVANCED_CHECK(plus.values[1] == 0.5f && plus.warnings.empty() && plus.read == 1);
		const auto huge = ReadText("[Lights]\nSwing=" + std::string(400, '9') + "e-1\n");
		ADVANCED_CHECK(huge.values[1] == 2.0f && huge.read == 1);
		const auto tinyText = ReadText("[Lights]\nSwing=0." + std::string(400, '0') + "1\n");
		ADVANCED_CHECK(tinyText.values[1] == 0.0f && tinyText.read == 1);
		// too small for a float and below zero: under a range that starts at 0, so clamped and named; its positive twin is neither
		const auto under = ReadText("[Lights]\nSwing=-1e-400\n");
		ADVANCED_CHECK(under.values[1] == 0.0f && under.warnings.size() == 1 && tinyText.warnings.empty());
		// ... and the same the other way round, over a range that ends at 0; 0 itself is in it
		constexpr std::array<AdvancedSettings::Knob, 1> kUnder{ { { "Lights", "Dip", "How far it dips.", -0.5f, -1.0f, 0.0f, false, false } } };
		const auto                                      dip = [&kUnder](const char* a_text) {
			std::istringstream in(a_text);
			return AdvancedSettings::Read(in, kUnder);
		};
		ADVANCED_CHECK(dip("[Lights]\nDip=1e-400\n").warnings.size() == 1 && dip("[Lights]\nDip=1e-400\n").clamped.at(0));
		ADVANCED_CHECK(dip("[Lights]\nDip=0\n").warnings.empty() && dip("[Lights]\nDip=-1e-400\n").warnings.empty());
		// a whole value just under a half rounds down, as it is written
		ADVANCED_CHECK(ReadText("[Lights]\nCount=7.4999997615814208\n").values[0] == 7.0f && ReadText("[Lights]\nCount=7.5\n").values[0] == 8.0f);
		// ... also when it is so close that it reads as the half itself, above zero and below it
		ADVANCED_CHECK(ReadText("[Lights]\nCount=7.49999999999999999\n").values[0] == 7.0f && ReadText("[Lights]\nCount=7.50000000000000001\n").values[0] == 8.0f);
		constexpr std::array<AdvancedSettings::Knob, 1> kSteps{ { { "Lights", "Steps", "How many steps.", 0.0f, -20.0f, 20.0f, true, false } } };
		const auto                                      steps = [&kSteps](const char* a_text) {
			std::istringstream in(a_text);
			return AdvancedSettings::Read(in, kSteps).values[0];
		};
		ADVANCED_CHECK(steps("[Lights]\nSteps=-7.49999999999999999\n") == -7.0f && steps("[Lights]\nSteps=-7.5\n") == -8.0f);
		// a whole limit past a float's whole numbers: the value the file writes for it is inside, one less is not
		constexpr std::array<AdvancedSettings::Knob, 1> kHuge{ { { "Lights", "Huge", "A very large count.", 1e12f, 1e12f, 2e12f, true, false } } };
		std::istringstream                              atLimit("[Lights]\nHuge=999999995904\n"), underLimit("[Lights]\nHuge=999999995903\n");
		ADVANCED_CHECK(AdvancedSettings::Read(atLimit, kHuge).warnings.empty());
		ADVANCED_CHECK(AdvancedSettings::Read(underLimit, kHuge).warnings.size() == 1);
		// every setting there and one of them no number: the read is not whole
		ADVANCED_CHECK(dip("[Lights]\nDip=0\n").complete && !dip("[Lights]\nDip=deep\n").complete && dip("[Lights]\nDip=deep\n").absent.empty());
		// just past a limit is past it, though a float rounds it onto the limit; the limit itself is not
		const auto past = ReadText("[Lights]\nCount=32.000001\nSwing=2\n");
		ADVANCED_CHECK(past.values[0] == 32.0f && past.values[1] == 2.0f && past.warnings.size() == 1 && past.clamped.at(0) && !past.clamped.at(1));
		// also when the number is so close that it reads as the limit: over and under it named, the limit written any way not
		const auto onto = ReadText("[Lights]\nSwing=2.0000000000000001\n");
		ADVANCED_CHECK(onto.values[1] == 2.0f && onto.warnings.size() == 1 && onto.clamped.at(1));
		for (const char* exact : { "2", "2.000", "+2", "0.2e1", "20e-1", "1.9999999999999999999" }) {
			ADVANCED_CHECK(ReadText("[Lights]\nSwing=" + std::string(exact) + "\n").warnings.empty());
		}
		ADVANCED_CHECK(AdvancedSettings::Detail::AgainstLimit("0.99999999999999999999", 1.0f) < 0 && AdvancedSettings::Detail::AgainstLimit("-1.00000000000000000001", -1.0f) < 0);
		ADVANCED_CHECK(AdvancedSettings::Detail::AgainstLimit("1.00", 1.0f) == 0 && AdvancedSettings::Detail::AgainstLimit("0.1", 0.1f) == 0);
		// a quote cut short ends at a whole letter: an e with an accent after 63 letters is left out whole, never half
		const auto accent = ReadText("[Lights]\nSwing=" + std::string(63, 'a') + "\xC3\xA9x\n");
		ADVANCED_CHECK(accent.warnings.size() == 1 && accent.warnings[0].find(std::string(63, 'a') + "...") != std::string::npos);
		// past the warning cap a key written twice makes no more warnings
		std::string twice = "[Lights]\nCount=3\n";
		for (int i = 0; i < 200; ++i) {
			twice += "Count=4\n";
		}
		ADVANCED_CHECK(ReadText(twice).warnings.size() == AdvancedSettings::kMostWarnings + 1);
		// a missing value: the rest read, the missing one listed (its default kept)
		const auto part = ReadText("[Lights]\nCount=2\nSwing=0\n");
		ADVANCED_CHECK(!part.complete && part.read == 2 && part.values[2] == 4.0f && !part.failed && part.absent == std::vector<std::size_t>{ 2 });
		// a read that breaks off part way (a stream whose next read throws): failed, so the file is never written over and none of it is used
		{
			Detail::BreaksAfter broken("[Lights]\nCount=3\n");
			std::istream        in(&broken);
			const auto          r = AdvancedSettings::Read(in, kSample);
			ADVANCED_CHECK(r.failed && !r.complete && r.values == defaults && !r.warnings.empty());
		}
		// the same after a whole first chunk (Count=3 in it): a read that breaks later still fails the file, and nothing of it is used
		{
			Detail::BreaksAfter broken("[Lights]\nCount=3\n" + std::string(20000, ';') + "\n");
			std::istream        in(&broken);
			const auto          r = AdvancedSettings::Read(in, kSample);
			ADVANCED_CHECK(r.failed && r.read == 0 && r.values == defaults);
		}
		// a line of any length is read (no cap hides a file); a file of nonsense names at most kMostWarnings and one more
		const auto longLine = ReadText("[Lights]\nCount=" + std::string(5000, '0') + "7\n");
		ADVANCED_CHECK(!longLine.failed && longLine.values[0] == 7.0f && longLine.read == 1);
		// UTF-16 ("Unicode") is read like UTF-8; a zero byte inside UTF-8 text is no text: failed, nothing of it used, never written over
		const auto wide = ReadText(Detail::Wide("[Lights]\r\nCount=3\r\nSwing=0.5\r\n[Fade]\r\nSeconds=2\r\n"));
		ADVANCED_CHECK(!wide.failed && wide.complete && wide.values[0] == 3.0f && wide.values[1] == 0.5f && wide.values[2] == 2.0f);
		const auto zero = ReadText(std::string("[Lights]\nCount=3\nSwing\0=1\n", 26));
		ADVANCED_CHECK(zero.failed && !zero.complete && zero.values == defaults && zero.warnings.size() == 1);
		// a UTF-8 file with a stray byte that is not UTF-8 (a Windows quote in a note): damaged, its values read, named once, never failed
		const auto quote = ReadText("\xEF\xBB\xBF; a \x93note\x94\n[Lights]\nCount=3\nSwing=0.5\n[Fade]\nSeconds=2\n");
		ADVANCED_CHECK(quote.damaged && !quote.failed && quote.values[0] == 3.0f && quote.values[2] == 2.0f && quote.warnings.size() == 1);
		std::string nonsense = "[Lights]\n";
		for (int i = 0; i < 100; ++i) {
			nonsense += "Nope" + std::to_string(i) + "=1\n";
		}
		const auto many = ReadText(nonsense);
		ADVANCED_CHECK(!many.failed && many.warnings.size() == AdvancedSettings::kMostWarnings + 1);
		// the written file reads back to the same values, complete, with each note, range and default above its value
		const std::array<float, 3> values{ 9.0f, 0.25f, 12.5f };
		const auto                 text = AdvancedSettings::Text("A Mod", kSample, values);
		// a mod's reset note sits under TO RESET A VALUE, one line each, and no note leaves the text as it was
		const auto noted = AdvancedSettings::Text("A Mod", kSample, values, "first line\nsecond line");
		ADVANCED_CHECK(noted.find(";  there too.\n;  first line\n;  second line\n;\n") != std::string::npos);
		ADVANCED_CHECK(text.find(";  there too.\n;\n") != std::string::npos);
		const auto back = ReadText(text);
		ADVANCED_CHECK(back.complete && back.warnings.empty() && back.values == std::vector<float>(values.begin(), values.end()));
		ADVANCED_CHECK(text.find("; How many lights.\nCount = 9     ; default 16 - range 1 to 32\n") != std::string::npos);
		ADVANCED_CHECK(text.find("; How much it swings.\nSwing = 0.25  ; default 1 - range 0 to 2\n") != std::string::npos);
		ADVANCED_CHECK(text.find("A Mod - Advanced Settings (file version 1)") != std::string::npos &&
					   text.find("A Mod - Advanced Settings - Custom.ini") != std::string::npos && text.find("MOST PEOPLE ONLY CHANGE THESE") != std::string::npos);
		ADVANCED_CHECK(text.find("\n[Lights]\n") != std::string::npos && text.find("\n[Fade]\n") != std::string::npos);
		// the log's line: each value a player changed with its default, or that none was
		ADVANCED_CHECK(AdvancedSettings::Changed(kSample, defaults) == "every value at its default");
		ADVANCED_CHECK(AdvancedSettings::Changed(kSample, values) ==
					   "changed from the default: [Lights] Count=9 (default 16), [Lights] Swing=0.25 (default 1), [Fade] Seconds=12.5 (default 4)");
		// both files: the shipped one missing is written whole at the defaults; one that is there is read and never written (a player's
		// edit stays), a value it lacks keeps its default and is named; the Custom file's lines win and it is never written
		// a folder this run made itself, so two runs at once never share or remove each other's files
		std::filesystem::path dir;
		std::random_device    seed;
		for (int i = 0; i < 100 && dir.empty(); ++i) {
			const auto      tryDir = std::filesystem::temp_directory_path() / ("advanced settings check " + std::to_string(seed()));
			std::error_code made;
			if (std::filesystem::create_directory(tryDir, made)) {
				dir = tryDir;
			}
		}
		ADVANCED_CHECK(!dir.empty());
		if (dir.empty()) {
			return;  // no folder of its own: nothing is written into the working directory
		}
		const auto      main = AdvancedSettings::MainPath(dir, "A Mod");
		const auto      custom = AdvancedSettings::CustomPath(dir, "A Mod");
		std::error_code ec;
		bool            wrote = false;
		const auto      first = AdvancedSettings::Load(dir, "A Mod", kSample, wrote);
		ADVANCED_CHECK(wrote && first.values == defaults && Detail::FileText(main) == AdvancedSettings::Text("A Mod", kSample, defaults));
		const auto edited = AdvancedSettings::Text("A Mod", kSample, values) + "; my own note\n";
		Detail::Put(main, edited);
		const auto again = AdvancedSettings::Load(dir, "A Mod", kSample, wrote);
		ADVANCED_CHECK(!wrote && again.values[2] == 12.5f && Detail::FileText(main) == edited);
		// the shipped file sets Seconds itself (2) and lacks Swing: the Custom file's 6 still wins, Swing keeps its default and is named,
		// and the shipped file is left exactly as it is (never completed by a rewrite, his checklist 1308)
		Detail::Put(main, "[Lights]\nCount=3\n[Fade]\nSeconds=2\n");
		Detail::Put(custom, "[Fade]\nSeconds=6\n[Lights]\nNope=1\n");
		const auto mixed = AdvancedSettings::Load(dir, "A Mod", kSample, wrote);
		ADVANCED_CHECK(!wrote && Detail::FileText(main) == "[Lights]\nCount=3\n[Fade]\nSeconds=2\n");
		ADVANCED_CHECK(mixed.values[0] == 3.0f && mixed.values[1] == defaults[1] && mixed.values[2] == 6.0f && mixed.warnings.size() == 2 &&
					   Detail::FileText(custom) == "[Fade]\nSeconds=6\n[Lights]\nNope=1\n");
		ADVANCED_CHECK(std::ranges::count_if(mixed.warnings, [](const std::string& a_w) {
			return a_w.find("[Lights] Swing is not in the file; its default") != std::string::npos;
		}) == 1);
		// the Custom file's text handed on as this read took it, so what it sets is judged on the same text as its values
		ADVANCED_CHECK(mixed.customRead && mixed.customText == "[Fade]\nSeconds=6\n[Lights]\nNope=1\n");
		// an incomplete shipped file is not written at a game start nor while the game runs; each value it lacks is named once
		Detail::Put(main, "[Lights]\nCount=4\n");
		for (const bool reload : { false, true }) {
			const auto reloaded = AdvancedSettings::Load(dir, "A Mod", kSample, wrote, {}, reload);
			ADVANCED_CHECK(!wrote && reloaded.values[0] == 4.0f && Detail::FileText(main) == "[Lights]\nCount=4\n" &&
						   std::ranges::count_if(reloaded.warnings, [](const std::string& a_w) { return a_w.find("is not in the file") != std::string::npos; }) == 2);
		}
		// a shipped file that is there but cannot be read (here a folder in its place): left as it is, never replaced by the defaults
		std::filesystem::remove(main, ec);
		std::filesystem::create_directory(main, ec);
		const auto locked = AdvancedSettings::Load(dir, "A Mod", kSample, wrote);
		ADVANCED_CHECK(!wrote && locked.failed && std::filesystem::is_directory(main) &&
					   std::ranges::any_of(locked.warnings, [](const std::string& a_w) { return a_w.find("could not be read") != std::string::npos; }));
		// the file not read is named for the menu, and only that one
		ADVANCED_CHECK(locked.unread == std::vector<std::string>{ main.filename().string() });
		// a shipped file a player saved as UTF-16 ("Unicode"): its values are read, and a whole one is left as it is
		std::filesystem::remove(main, ec);
		const auto wideText = Detail::Wide("[Lights]\r\nCount=3\r\nSwing=0.5\r\n[Fade]\r\nSeconds=2\r\n");
		Detail::Put(main, wideText);
		const auto wideFile = AdvancedSettings::Load(dir, "A Mod", kSample, wrote);
		ADVANCED_CHECK(!wrote && !wideFile.failed && wideFile.values[0] == 3.0f && wideFile.values[1] == 0.5f && Detail::FileText(main) == wideText);
		// a damaged shipped file that lacks a value: its values used, and it is left as it is, never written again
		const std::string quoteText = "\xEF\xBB\xBF; a \x93note\x94\n[Lights]\nCount=5\n";
		Detail::Put(main, quoteText);
		const auto quoteFile = AdvancedSettings::Load(dir, "A Mod", kSample, wrote);
		ADVANCED_CHECK(!wrote && quoteFile.damaged && !quoteFile.failed && quoteFile.values[0] == 5.0f && Detail::FileText(main) == quoteText);
		// a Custom file that cannot be read: named, its values stay out, the shipped file's stand
		Detail::Put(main, AdvancedSettings::Text("A Mod", kSample, values));
		std::filesystem::remove(custom, ec);
		std::filesystem::create_directory(custom, ec);
		const auto mineLocked = AdvancedSettings::Load(dir, "A Mod", kSample, wrote);
		ADVANCED_CHECK(!wrote && mineLocked.failed && mineLocked.values == std::vector<float>(values.begin(), values.end()) && mineLocked.warnings.size() == 1);
		ADVANCED_CHECK(mineLocked.unread == std::vector<std::string>{ custom.filename().string() } && wideFile.unread.empty());
		// Load's answer when its read threw: the defaults, failed, the cause, each file there named
		const auto thrown = AdvancedSettings::Failed(dir, "A Mod", kSample, false, "no room");
		ADVANCED_CHECK(thrown.failed && thrown.values == defaults && thrown.warnings.size() == 1 && thrown.read == 0 &&
					   thrown.warnings[0].find("(no room)") != std::string::npos &&
					   thrown.unread == (std::vector<std::string>{ main.filename().string(), custom.filename().string() }));
		std::filesystem::remove_all(dir, ec);
		// ... and with no file there (or only the one this read wrote), the Advanced Settings by the mod's title, as the hosts name them
		const auto noFile = AdvancedSettings::Failed(dir, "A Mod", kSample, true);
		ADVANCED_CHECK(noFile.failed && noFile.unread == std::vector<std::string>{ "A Mod - Advanced Settings" });
		ADVANCED_CHECK(!ec);
	}

	// a plugin's own table: every default inside its range, a whole default a whole number, the keys unique, each note one short sentence
	template <std::size_t N>
	inline void Table(Check a_check, const std::array<AdvancedSettings::Knob, N>& a_knobs)
	{
		bool inside = true, whole = true, notes = true;
		for (const auto& k : a_knobs) {
			inside = inside && k.lo <= k.def && k.def <= k.hi && k.lo < k.hi;
			whole = whole && (!k.whole || (k.def == std::round(k.def) && k.lo == std::round(k.lo) && k.hi == std::round(k.hi)));
			notes = notes && !k.note.empty() && k.note.size() <= 140 && k.note.ends_with('.') && k.note.find('\n') == std::string_view::npos &&
			        k.note.find(';') == std::string_view::npos && k.note.find('#') == std::string_view::npos;
		}
		std::set<std::string> keys;
		for (const auto& k : a_knobs) {
			keys.insert(AdvancedSettings::Detail::Lower(k.section) + "|" + AdvancedSettings::Detail::Lower(k.key));
		}
		ADVANCED_CHECK(inside);
		ADVANCED_CHECK(whole);
		ADVANCED_CHECK(notes);
		ADVANCED_CHECK(keys.size() == N);
		const auto         text = AdvancedSettings::Text("t", a_knobs, AdvancedSettings::Defaults(a_knobs));
		std::istringstream in(text);
		const auto         r = AdvancedSettings::Read(in, a_knobs);
		ADVANCED_CHECK(r.complete && r.warnings.empty() && r.values == AdvancedSettings::Defaults(a_knobs));
	}

	// the file the download carries equals the file at the defaults (written first with ADVANCED_DEFAULTS_WRITE set). The tests run from the
	// plugin's own folder (plugin build.py, clang check.py), so a_folder is the package's folder from there
	template <std::size_t N>
	inline void Shipped(Check a_check, const std::filesystem::path& a_folder, std::string_view a_title, const std::array<AdvancedSettings::Knob, N>& a_knobs,
		std::string_view a_resetNote = {}, bool a_liveReload = false)
	{
		const auto path = AdvancedSettings::MainPath(a_folder, a_title);
		const auto want = AdvancedSettings::Text(a_title, a_knobs, AdvancedSettings::Defaults(a_knobs), a_resetNote, a_liveReload);
		if (Detail::EnvSet("ADVANCED_DEFAULTS_WRITE")) {
			std::error_code ec;
			std::filesystem::create_directories(a_folder, ec);
			// written as the plugin writes it, and judged: a file that could not be written fails here, even one that already matched
			ADVANCED_CHECK(SettingsFile::WriteText(path, want, false) == 0);
		}
		ADVANCED_CHECK(std::filesystem::exists(path));
		// a Windows checkout writes the shipped file with CRLF: each CRLF pair becomes LF before the text is compared, as the game's
		// reader takes line ends; a lone carriage return (inside a key) stays and fails the compare
		// (both sides: a reset note may end in a carriage return of its own)
		const auto plain = [](const std::string& a_raw) {
			std::string out;
			out.reserve(a_raw.size());
			for (std::size_t i = 0; i < a_raw.size(); ++i) {
				if (a_raw[i] == '\r' && i + 1 < a_raw.size() && a_raw[i + 1] == '\n') {
					continue;
				}
				out.push_back(a_raw[i]);
			}
			return out;
		};
		ADVANCED_CHECK(plain(Detail::FileText(path)) == plain(want));
	}

#undef ADVANCED_CHECK
}
