// Our plugins' Advanced Settings file - shared word for word (master: Tools\Shared Plugin Code; shared code sync.py keeps the copies)
// Copyright (C) 2026 izzydoingit
// GPL-3.0-or-later; see the LICENSE file and the notice at the top of main.cpp.
//
// One ini per mod of the fine values its SKSE menu does not show, laid out by the shared AdvancedLayout.h like every mod's (a boxed
// header, the contents, the values most people change, a banner per section; each value's note above it, its default and range beside it). The download ships it at the defaults; a second file beside it ("... - Custom.ini") that no download
// carries keeps a player's own lines through updates, and its lines win - Illuminated's and RELight's way (FadeTuningText.h), after SSE
// Display Tweaks' _custom.ini (its method only, no code of it). A plugin reads both once when the game starts. A value outside its range
// is clamped, one that does not read keeps the value it had, a key that is no setting is named (with the setting it is most likely a
// misspelling of), a key under an older or misspelled section is still read. A shipped file that is there is never written again: a
// value it lacks keeps its default and the log names it. Nothing here touches the game: the off-game tests run all of it.

#pragma once

#include <algorithm>
#include <cerrno>
#include <array>
#include <limits>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <format>
#include <fstream>
#include <istream>
#include <map>
#include <new>
#include <ostream>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "AdvancedLayout.h"
#include "SettingsFile.h"

namespace AdvancedSettings
{
	// one value: where it sits, its note (one short plain sentence) and its range; a whole one is a count, a common one is listed under "most
	// people only change these"
	struct Knob
	{
		std::string_view section;
		std::string_view key;
		std::string_view note;
		float            def{ 0.0f };
		float            lo{ 0.0f };
		float            hi{ 0.0f };
		bool             whole{ false };
		bool             common{ false };
	};

	struct Result
	{
		std::vector<float>       values;               // one per knob, in the table's order
		std::vector<std::string> warnings;             // each value that did not read, was clamped, or is no setting
		std::size_t              read{ 0 };            // the values taken from the file (or files)
		bool                     complete{ false };    // every knob stood in the file and nothing else did
		bool                     failed{ false };      // the file could not be read whole: it is never written over
		std::vector<std::string> unread{};             // Load: the name of each file not read whole, so the menu can name it
		bool                     damaged{ false };     // a file with bytes that are not UTF-8 (SettingsFile's kDamaged): values used, never written
		std::string              customText{};         // Load: the Custom file's text as this read took it (one read for its values and what it sets)
		bool                     customRead{ false };  // ... and whether it was read (its values taken)
		std::vector<bool>        clamped{};            // the knobs whose line was outside its range and clamped: a player's own value even
													   // where the clamp lands on the shipped default (empty: none)
		std::vector<std::size_t> absent{};             // ReadJudged: the knobs the text holds no line for, in the table's order
	};

	// past this many warnings one more line says the rest are not named, so a file of nonsense keeps the log short (every line is still read)
	inline constexpr std::size_t kMostWarnings = 64;
	// the most letters of a name or value a warning quotes from the file (a 15 MB section name is no name to quote 64 times)
	inline constexpr std::size_t kMostQuoted = 64;

	namespace Detail
	{
		[[nodiscard]] inline std::string_view Trim(std::string_view a_s) noexcept
		{
			while (!a_s.empty() && std::isspace(static_cast<unsigned char>(a_s.front()))) {
				a_s.remove_prefix(1);
			}
			while (!a_s.empty() && std::isspace(static_cast<unsigned char>(a_s.back()))) {
				a_s.remove_suffix(1);
			}
			return a_s;
		}

		[[nodiscard]] inline std::string Lower(std::string_view a_s)
		{
			std::string out(a_s);
			std::ranges::transform(out, out.begin(), [](unsigned char a_c) { return static_cast<char>(std::tolower(a_c)); });
			return out;
		}

		// a float as the number the file writes it as: 0.1f is 0.1, not 0.10000000149; a whole one is written in full
		[[nodiscard]] inline double AsWritten(float a_v, bool a_whole) noexcept
		{
			if (a_whole) {
				return std::round(static_cast<double>(a_v));
			}
			char   text[64]{};
			double out = a_v;
			if (const auto made = std::to_chars(text, text + sizeof(text), a_v); made.ec == std::errc{}) {
				static_cast<void>(std::from_chars(text, made.ptr, out));
			}
			return out;
		}

		// a number as a warning shows it: the file's own way (AdvancedLayout::Number)
		[[nodiscard]] inline std::string Shown(float a_v, bool a_whole) { return AdvancedLayout::Number(a_v, a_whole); }

		// how many single letters must be added, taken out or changed to turn one word into the other
		[[nodiscard]] inline std::size_t Distance(std::string_view a_a, std::string_view a_b)
		{
			std::vector<std::size_t> row(a_b.size() + 1);
			for (std::size_t j = 0; j < row.size(); ++j) {
				row[j] = j;
			}
			for (std::size_t i = 1; i <= a_a.size(); ++i) {
				std::size_t diagonal = row[0];
				row[0] = i;
				for (std::size_t j = 1; j <= a_b.size(); ++j) {
					const std::size_t above = row[j];
					const std::size_t change = a_a[i - 1] == a_b[j - 1] ? std::size_t{ 0 } : std::size_t{ 1 };
					row[j] = std::min({ above + 1, row[j - 1] + 1, diagonal + change });
					diagonal = above;
				}
			}
			return row.back();
		}

		// a text quoted from the file, cut to kMostQuoted bytes at the end of a whole UTF-8 letter (never inside one)
		[[nodiscard]] inline std::string Quoted(std::string_view a_text)
		{
			if (a_text.size() <= kMostQuoted) {
				return std::string(a_text);
			}
			std::size_t cut = kMostQuoted;
			while (cut > 0 && (static_cast<unsigned char>(a_text[cut]) & 0xC0) == 0x80) {
				--cut;
			}
			return std::string(a_text.substr(0, cut)) + "...";
		}

		// the power of ten of a number's first nonzero digit (digits, an optional point, an optional exponent; checked as a number before
		// this is asked): below 0 the number is under 1, at 0 or above it is 1 or more; a number of only zeros is very small. The
		// exponent is held at a million million either way: past the most digits a file under its size cap can hold (16 MiB), so the
		// digits still move the answer, and a long exponent cannot overflow
		inline constexpr long long kTenCap = 1000000000000;

		[[nodiscard]] inline long long TenPower(std::string_view a_number) noexcept
		{
			if (!a_number.empty() && (a_number.front() == '-' || a_number.front() == '+')) {
				a_number.remove_prefix(1);
			}
			const auto e = a_number.find_first_of("eE");
			const auto digits = a_number.substr(0, e);
			long long  exponent = 0;
			if (e != std::string_view::npos) {
				auto       rest = a_number.substr(e + 1);
				const bool down = !rest.empty() && rest.front() == '-';
				if (!rest.empty() && (rest.front() == '-' || rest.front() == '+')) {
					rest.remove_prefix(1);
				}
				for (const char c : rest) {
					exponent = std::min<long long>(exponent * 10 + (c - '0'), kTenCap);
				}
				exponent = down ? -exponent : exponent;
			}
			const auto point = digits.find('.');
			const auto whole = digits.substr(0, point);
			if (const auto first = whole.find_first_not_of('0'); first != std::string_view::npos) {
				return static_cast<long long>(whole.size() - first) - 1 + exponent;
			}
			if (point != std::string_view::npos) {
				const auto part = digits.substr(point + 1);
				if (const auto first = part.find_first_not_of('0'); first != std::string_view::npos) {
					return -static_cast<long long>(first) - 1 + exponent;
				}
			}
			return -kTenCap;
		}

		// a number that reads as a limit, as it was written against that limit: below 0 under it, 0 the limit itself, above 0 over it (a limit
		// other than 0, so both have the same sign)
		[[nodiscard]] inline int AgainstLimit(std::string_view a_number, float a_limit, bool a_whole = false)
		{
			const std::string limit = AdvancedLayout::Number(a_limit, a_whole);
			const auto        digits = [](std::string_view a_n) {
				std::string out;
				for (const char c : a_n.substr(0, a_n.find_first_of("eE"))) {
					if (c >= '0' && c <= '9' && !(out.empty() && c == '0')) {
						out += c;
					}
				}
				out.erase(out.find_last_not_of('0') + 1);
				return out;
			};
			const auto power = TenPower(a_number), limitPower = TenPower(limit);
			const int  size = power != limitPower ? (power < limitPower ? -1 : 1) : digits(a_number).compare(digits(limit));
			return a_limit < 0.0f ? -size : size;
		}

		// a key that is no setting, named; with the setting it is most likely a misspelling of (a few letters off, the nearer section first)
		// when exactly one is nearest
		[[nodiscard]] inline std::string NoSetting(std::string_view a_shownSection, std::string_view a_section, std::string_view a_key,
			std::span<const Knob> a_knobs)
		{
			// a misspelling is a short name: a key or section past kMostQuoted letters gets no search, whose cost grows with both lengths
			if (a_key.size() > kMostQuoted || a_section.size() > kMostQuoted) {
				return std::format("[{}] {} is no setting; it is left out", Quoted(a_shownSection), Quoted(a_key));
			}
			const auto  key = Lower(a_key);
			std::size_t limit = 1;  // the letters a misspelling may be off by: more for a longer key
			if (key.size() >= 9) {
				limit = 3;
			} else if (key.size() >= 5) {
				limit = 2;
			}
			const Knob* best = nullptr;
			std::pair   bestScore{ limit + 1, std::size_t{ 0 } };
			bool        tie = false;
			for (const auto& k : a_knobs) {
				const auto keyOff = Distance(key, Lower(k.key));
				if (keyOff > limit) {
					continue;
				}
				const std::pair score{ keyOff, Distance(a_section, Lower(k.section)) };
				if (!best || score < bestScore) {
					best = &k;
					bestScore = score;
					tie = false;
				} else if (score == bestScore) {
					tie = true;
				}
			}
			if (!best || tie) {
				return std::format("[{}] {} is no setting; it is left out", a_shownSection, a_key);
			}
			return std::format("[{}] {} is no setting; it is left out - the nearest setting is [{}] {}", a_shownSection, a_key, best->section, best->key);
		}
	}

	[[nodiscard]] inline std::vector<float> Defaults(std::span<const Knob> a_knobs)
	{
		std::vector<float> out;
		out.reserve(a_knobs.size());
		for (const auto& k : a_knobs) {
			out.push_back(k.def);
		}
		return out;
	}

	// the file's values over a_base (one per knob): sections and keys in any case, a UTF-8 mark, blank lines and notes (; or #, a whole line
	// or after a value) passed over; a key written twice keeps its first value. A key under another section (an older file, a section
	// renamed or misspelled) is read where it belongs when no other section has that key, and named; a key that is no setting is named
	// with the setting it is most likely a misspelling of
	// a_judged: the text as SettingsFile judged it (Judge, or Whole for a file read whole) - read once, never judged again
	[[nodiscard]] inline Result ReadJudged(const SettingsFile::Read& a_judged, std::span<const Knob> a_knobs, std::span<const float> a_base)
	{
		Result r{ std::vector<float>(a_base.begin(), a_base.end()), {}, 0, true };
		r.values.resize(a_knobs.size());
		std::map<std::string, std::size_t>              index;
		std::map<std::string, std::vector<std::size_t>> byKey;
		std::size_t                                     longest = 0;  // the longest declared section name: a longer one is never looked up
		for (std::size_t i = 0; i < a_knobs.size(); ++i) {
			index.emplace(Detail::Lower(a_knobs[i].section) + "|" + Detail::Lower(a_knobs[i].key), i);
			byKey[Detail::Lower(a_knobs[i].key)].push_back(i);
			longest = std::max(longest, a_knobs[i].section.size());
		}
		// the text as SettingsFile judges it: UTF-16 (Notepad's "Unicode") is turned into UTF-8 and read like any file; bytes that are
		// no text fail the file, so it is never written over
		const auto fail = [&r](std::string a_why) {
			r.warnings.push_back("the file " + std::move(a_why) + "; it is left as it is");
			r.complete = false;
			r.failed = true;
			return r;
		};
		const auto& judged = a_judged;
		if (judged.Unreadable() && !judged.Damaged()) {
			return fail("could not be read: " + std::string(judged.why));
		}
		if (judged.Damaged()) {
			r.warnings.push_back(std::string(judged.why) + "; its values are read, and it is not written over this session - save it again as UTF-8 text to clear this");
			r.damaged = true;
		}
		std::vector<bool> seen(a_knobs.size(), false);
		std::vector<bool> taken(a_knobs.size(), false);  // a number was read: a later line of the same key changes nothing
		std::string       section, shownSection;
		// past kMostWarnings lines one more says the rest are not named, so a file of nonsense cannot grow the list without end; once
		// full, no warning is even made (room)
		const auto room = [&r]() { return r.warnings.size() <= kMostWarnings; };
		const auto warn = [&](std::string a_text) {
			if (r.warnings.size() < kMostWarnings) {
				r.warnings.push_back(std::move(a_text));
			} else if (r.warnings.size() == kMostWarnings) {
				r.warnings.emplace_back("more lines are not settings and are not named here");
			}
		};
		// a heading with no closing ] ends the section before it: its lines are passed over until the next heading
		bool             lost = false;
		std::string_view rest = judged.text;
		if (rest.starts_with("\xEF\xBB\xBF")) {
			rest.remove_prefix(3);
		}
		while (!rest.empty()) {
			const auto       cut = rest.find('\n');
			std::string_view l = rest.substr(0, cut);
			rest = cut == std::string_view::npos ? std::string_view{} : rest.substr(cut + 1);
			const auto t = Detail::Trim(l.substr(0, l.find_first_of(";#")));
			if (t.empty()) {
				continue;
			}
			if (t.front() == '[' && t.back() == ']') {
				shownSection = std::string(Detail::Trim(t.substr(1, t.size() - 2)));
				section = Detail::Lower(shownSection);
				lost = false;
				continue;
			}
			if (t.front() == '[') {
				if (room()) {
					warn(std::format("\"{}\" is a heading with no closing ]; the lines under it are passed over until the next heading", Detail::Quoted(t)));
				}
				lost = true;
				r.complete = false;
				continue;
			}
			if (lost) {
				r.complete = false;
				continue;
			}
			const auto eq = t.find('=');
			if (eq == std::string_view::npos) {
				if (room()) {
					warn(std::format("[{}] \"{}\" is no setting (no =)", Detail::Quoted(shownSection), Detail::Quoted(t)));
				}
				r.complete = false;
				continue;
			}
			const auto  key = Detail::Trim(t.substr(0, eq));
			const auto  value = Detail::Trim(t.substr(eq + 1));
			const auto  lowKey = Detail::Lower(key);
			std::size_t i = 0;
			const auto  it = section.size() <= longest ? index.find(section + "|" + lowKey) : index.end();
			if (it != index.end()) {
				i = it->second;
			} else if (const auto moved = byKey.find(lowKey); moved != byKey.end() && moved->second.size() == 1) {
				i = moved->second.front();
				if (room()) {
					warn(std::format("[{}] {} is read as [{}] {}", Detail::Quoted(shownSection), Detail::Quoted(key), a_knobs[i].section, a_knobs[i].key));
				}
				r.complete = false;
			} else {
				if (room()) {
					warn(Detail::NoSetting(shownSection, section, key, a_knobs));
				}
				r.complete = false;
				continue;
			}
			const auto& k = a_knobs[i];
			if (taken[i]) {
				if (room()) {
					warn(std::format("[{}] {} is written twice; the first stays", k.section, k.key));
				}
				r.complete = false;
				continue;
			}
			seen[i] = true;
			// one leading + before a digit or a point is the number itself ("+0.5" is 0.5); from_chars takes no + of its own
			std::string_view number = value;
			if (number.size() > 1 && number.front() == '+' && (std::isdigit(static_cast<unsigned char>(number[1])) != 0 || number[1] == '.')) {
				number.remove_prefix(1);
			}
			// read in double, so the range is judged on the number as written: in float 32.000001 is 32
			double wide = 0.0;
			bool   underZero = false;  // a negative number too small for a double: 0 here, and still below a range that starts at 0
			bool   overZero = false;   // ... a positive one, and a range that ends at 0
			auto [end, ec] = std::from_chars(number.data(), number.data() + number.size(), wide);
			// a number past the range is held at the nearest limit, a tiny one is 0 (the file's notes: out of range is clamped);
			// which of the two it is comes from the whole number - its first digit's place and its exponent together
			if (ec == std::errc::result_out_of_range && end == number.data() + number.size()) {
				const bool       tiny = Detail::TenPower(number) < 0;
				const bool       below = !number.empty() && number.front() == '-';
				constexpr double kMost = std::numeric_limits<double>::max();
				wide = tiny ? 0.0 : (below ? -kMost : kMost);
				underZero = tiny && below;
				overZero = tiny && !below;
				ec = std::errc{};
			}
			if (number.empty() || ec != std::errc{} || end != number.data() + number.size() || !std::isfinite(wide)) {
				if (room()) {
					warn(std::format("[{}] {}={} is not a number; {} stays", k.section, k.key, Detail::Quoted(value), Detail::Shown(r.values[i], k.whole)));
				}
				r.complete = false;
				continue;
			}
			// the range is judged on the value as written: one a whole knob would round back inside it (-0.25 for 0 to 2) is still clamped,
			// and still the player's own line. A limit with no exact float (0.1) is taken as it is written
			const double lo = Detail::AsWritten(k.lo, k.whole), hi = Detail::AsWritten(k.hi, k.whole);
			const bool   outside = wide < lo || wide > hi || (underZero && lo >= 0.0) || (overZero && hi <= 0.0) || (wide == lo && lo != 0.0 && Detail::AgainstLimit(number, k.lo, k.whole) < 0) ||
			                       (wide == hi && hi != 0.0 && Detail::AgainstLimit(number, k.hi, k.whole) > 0);
			// rounded before it becomes a float, which could lift a value just under a half onto it
			const double kept = std::clamp(wide, lo, hi);
			double       rounded = k.whole ? std::round(kept) : kept;
			// a number written a hair nearer to zero than a half reads as the half itself in double: the number as written decides
			if (const auto half = static_cast<float>(kept); k.whole && kept == wide && static_cast<double>(half) == kept && std::abs(kept - std::trunc(kept)) == 0.5) {
				const int side = Detail::AgainstLimit(number, half);
				if (kept > 0.0 ? side < 0 : side > 0) {
					rounded = std::trunc(kept);
				}
			}
			const float v = static_cast<float>(rounded);
			if (outside) {
				if (room()) {
					warn(std::format("[{}] {}={} is outside {} to {}; clamped", k.section, k.key, Detail::Quoted(value), Detail::Shown(k.lo, k.whole),
						Detail::Shown(k.hi, k.whole)));
				}
				r.clamped.resize(a_knobs.size(), false);
				r.clamped[i] = true;
			}
			r.values[i] = v;
			taken[i] = true;
			++r.read;
		}
		for (std::size_t i = 0; i < seen.size(); ++i) {
			if (!seen[i]) {
				r.absent.push_back(i);
			}
		}
		r.complete = r.complete && r.absent.empty();
		return r;
	}

	// the same from bytes: judged by SettingsFile first (UTF-16 turned into UTF-8, bytes that are no text failing the file)
	[[nodiscard]] inline Result ReadBytes(std::string a_bytes, std::span<const Knob> a_knobs, std::span<const float> a_base)
	{
		return ReadJudged(SettingsFile::Judge(std::move(a_bytes)), a_knobs, a_base);
	}

	// the same from a stream: its bytes taken whole first (past 16 MiB, a read that breaks off or a lack of memory fail the file, so it
	// is never written over), then read as ReadBytes reads them
	[[nodiscard]] inline Result Read(std::istream& a_in, std::span<const Knob> a_knobs, std::span<const float> a_base)
	{
		const auto fail = [&](std::string a_why) {
			Result r{ std::vector<float>(a_base.begin(), a_base.end()), {}, 0, false };
			r.values.resize(a_knobs.size());
			r.warnings.push_back("the file " + std::move(a_why) + "; it is left as it is");
			r.failed = true;
			return r;
		};
		std::string bytes;
		// a stream set to throw on failbit would throw at a clean end (read sets eofbit and failbit on the last short chunk): only a
		// bad stream may throw while it is read, and the caller's mask comes back after
		struct Mask
		{
			explicit Mask(std::istream& a_stream) :
				in(a_stream), was(a_stream.exceptions()) {}
			Mask(const Mask&) = delete;
			Mask&                  operator=(const Mask&) = delete;
			std::istream&          in;
			std::ios_base::iostate was;
			// the mask is set back even where the stream's end state would throw at once: that throw is the caller's mask meeting a
			// read already judged here, and is not let out of a destructor
			~Mask()
			{
				try {
					in.exceptions(was);
				} catch (...) {
				}
			}
		} mask{ a_in };
		try {
			a_in.exceptions(mask.was & std::ios::badbit);
			std::array<char, 16384> chunk{};
			for (;;) {
				a_in.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
				if (const auto got = a_in.gcount(); got > 0) {
					// an advanced settings file is kilobytes: past 16 MiB the read stops before the bytes grow further
					if (bytes.size() + static_cast<std::size_t>(got) > (std::size_t{ 16 } << 20)) {
						return fail("is larger than 16 MB, which no settings file is");
					}
					bytes.append(chunk.data(), static_cast<std::size_t>(got));
				}
				if (!a_in) {
					break;
				}
			}
		} catch (const std::bad_alloc&) {
			return fail("could not be read: there was not enough memory");
		} catch (const std::length_error&) {
			return fail("could not be read: there was not enough memory");
		} catch (...) {
			// a stream set to throw on a read error: the read broke off, so none of it is used
			return fail("could not be read to its end");
		}
		// a stream gone bad is a failed read even where it also reached its end
		if (!a_in.eof() || a_in.bad()) {
			return fail("could not be read to its end");
		}
		// the judging and the parsing take memory of their own: a lack of it there fails the file the same way
		try {
			return ReadBytes(std::move(bytes), a_knobs, a_base);
		} catch (const std::bad_alloc&) {
			return fail("could not be read: there was not enough memory");
		} catch (const std::length_error&) {
			return fail("could not be read: there was not enough memory");
		}
	}

	[[nodiscard]] inline Result Read(std::istream& a_in, std::span<const Knob> a_knobs)
	{
		return Read(a_in, a_knobs, Defaults(a_knobs));
	}

	// for the log, so a bug report shows a player's own values: each value that differs from its default, or that none does
	[[nodiscard]] inline std::string Changed(std::span<const Knob> a_knobs, std::span<const float> a_values)
	{
		std::string out;
		for (std::size_t i = 0; i < a_knobs.size() && i < a_values.size(); ++i) {
			const auto& k = a_knobs[i];
			if (a_values[i] == k.def) {
				continue;
			}
			out += std::format("{}[{}] {}={} (default {})", out.empty() ? "" : ", ", k.section, k.key, Detail::Shown(a_values[i], k.whole),
				Detail::Shown(k.def, k.whole));
		}
		return out.empty() ? std::string("every value at its default") : "changed from the default: " + out;
	}

	// the layout's version (AdvancedLayout's title line); the reader needs none: a value a file lacks keeps its default
	inline constexpr int kLayoutVersion = 1;

	// the whole file through the shared layout: every knob with its value
	// a_resetNote: the mod's own lines under TO RESET A VALUE, a_liveReload: its menu reads the file again (AdvancedLayout::Render)
	[[nodiscard]] inline std::string Text(std::string_view a_title, std::span<const Knob> a_knobs, std::span<const float> a_values,
		std::string_view a_resetNote = {}, bool a_liveReload = false)
	{
		std::vector<AdvancedLayout::Row> rows;
		rows.reserve(a_knobs.size());
		for (std::size_t i = 0; i < a_knobs.size(); ++i) {
			const auto& k = a_knobs[i];
			rows.push_back({ std::string(k.section), std::string(k.key), std::string(k.note), k.def, k.lo, k.hi, i < a_values.size() ? a_values[i] : k.def,
				k.whole, k.common });
		}
		return AdvancedLayout::Render(a_title, std::string(a_title) + " - Advanced Settings - Custom.ini", kLayoutVersion, rows, a_resetNote, a_liveReload);
	}

	// "<folder>\<title> - Advanced Settings.ini" and the player's "... - Custom.ini" beside it
	[[nodiscard]] inline std::filesystem::path MainPath(const std::filesystem::path& a_folder, std::string_view a_title)
	{
		return a_folder / (std::string(a_title) + " - Advanced Settings.ini");
	}

	[[nodiscard]] inline std::filesystem::path CustomPath(const std::filesystem::path& a_folder, std::string_view a_title)
	{
		return a_folder / (std::string(a_title) + " - Advanced Settings - Custom.ini");
	}

	// both files when the game starts: the shipped file, written whole at the defaults only when it is missing - one that is there is never
	// written again, so a player's save can never be overwritten by a rewrite of older numbers; a value it lacks keeps its default and is
	// named. Then the player's Custom file over it, never written. a_wrote says whether the shipped file was made; a write that fails is a
	// warning, and the values read still hold
	// a_reload: the game is running (a reload from the menu); kept for the hosts' calls - with no rewrite of a file that is there, a reload
	// needs no rule of its own
	[[nodiscard]] inline Result LoadFiles(const std::filesystem::path& a_folder, std::string_view a_title, std::span<const Knob> a_knobs, bool& a_wrote,
		std::string_view a_resetNote = {}, [[maybe_unused]] bool a_reload = false, bool a_liveReload = false)
	{
		a_wrote = false;
		const auto main = MainPath(a_folder, a_title);
		const auto custom = CustomPath(a_folder, a_title);
		Result     r{ Defaults(a_knobs), {}, 0, false };
		// a file that is there but cannot be read whole is never written over and none of its values is used (a damaged one's values
		// are, SettingsFile's kDamaged): only a missing file is made
		// whether the shipped file was there and read: one that is there is never written
		bool       mainThere = false;
		const auto readFile = [&](const std::filesystem::path& a_path, Result& a_into) {
			std::error_code look;
			if (!std::filesystem::exists(a_path, look) && !look) {
				// a link whose target is gone is there, as SettingsFile::Whole judges it: named unread, and the main file not made over it
				std::error_code link;
				if (!std::filesystem::is_symlink(std::filesystem::symlink_status(a_path, link)) || link) {
					return;
				}
				look = std::make_error_code(std::errc::no_such_file_or_directory);
			}
			// a folder or anything else in the file's place is there but no file to read
			const bool file = !look && std::filesystem::is_regular_file(a_path, look);
			// read whole through SettingsFile, where a read error is told from the file's end: a failed read is never parsed as a prefix
			const auto whole = file && !look ? SettingsFile::Whole(a_path) : SettingsFile::Read{};
			if (!file || look || whole.state == SettingsFile::State::kAbsent || whole.state == SettingsFile::State::kUnreadable) {
				// Whole's own reason where it gave one (too big, could not be opened, no memory); a folder in its place has none
				a_into.warnings.push_back(whole.why.empty() ? std::format("{} could not be read; it is left as it is", a_path.filename().string()) :
															  std::format("{} could not be read ({}); it is left as it is", a_path.filename().string(), whole.why));
				a_into.complete = false;
				a_into.failed = true;
				a_into.unread.push_back(a_path.filename().string());
				return;
			}
			if (a_path == main) {
				mainThere = true;
			}
			// the text Whole took and judged is read as it is, never judged again: a damaged file's verdict is Whole's, and it keeps the file
			// unwritten
			auto got = ReadJudged(whole, a_knobs, a_into.values);
			// the shipped file is never completed by a rewrite: each value it lacks is named, at the default it keeps (the Custom file
			// lacking a value is its normal state)
			if (a_path == main && !got.failed) {
				for (const auto i : got.absent) {
					const auto& k = a_knobs[i];
					got.warnings.push_back(std::format("[{}] {} is not in the file; its default {} is used unless the Custom file sets it", k.section, k.key, Detail::Shown(k.def, k.whole)));
				}
			}
			for (auto& w : got.warnings) {
				a_into.warnings.push_back(a_path.filename().string() + ": " + w);
			}
			a_into.complete = got.complete;
			if (got.failed) {
				a_into.failed = true;
				a_into.unread.push_back(a_path.filename().string());
				return;
			}
			a_into.values = std::move(got.values);
			a_into.read += got.read;
			for (std::size_t i = 0; i < got.clamped.size(); ++i) {
				if (got.clamped[i]) {
					a_into.clamped.resize(got.clamped.size(), false);
					a_into.clamped[i] = true;
				}
			}
			a_into.damaged = a_into.damaged || got.damaged;
			if (a_path == custom) {
				a_into.customText = whole.text;
				a_into.customRead = true;
			}
		};
		readFile(main, r);
		// only a missing shipped file is made, and only while it is still missing (WriteText never replaces a file that appeared since)
		if (!mainThere && !r.failed) {
			std::error_code ec;
			std::filesystem::create_directories(a_folder, ec);
			const int cause = SettingsFile::WriteText(main, Text(a_title, a_knobs, r.values, a_resetNote, a_liveReload), false, false);
			if (cause != 0) {
				readFile(main, r);  // one that appeared since the look counts this session too, whatever stopped ours
				if (!mainThere && !r.failed) {
					r.warnings.push_back(std::format("{} could not be written ({})", main.string(), SettingsFile::Cause(cause)));
				}
			} else {
				a_wrote = true;
			}
		}
		// the player's file over it, never written; one that cannot be read whole is named and its values stay out
		const bool whole = r.complete;
		const bool failed = r.failed;
		readFile(custom, r);
		r.complete = whole;
		r.failed = failed || r.failed;
		return r;
	}

	// what Load returns when LoadFiles threw (its own function, so the off-game checks run it): every value at its default, failed, the
	// cause in the warnings (a_cause: the exception's own words, when it had any), and named for the menu each file that is there and was
	// not just written by this read (the player's file is in no download), else the Advanced Settings by the mod's title, as the hosts
	// name them when no name could be kept. Only Defaults can throw out
	[[nodiscard]] inline Result Failed(const std::filesystem::path& a_folder, std::string_view a_title, std::span<const Knob> a_knobs, bool a_wrote = false,
		std::string_view a_cause = {})
	{
		Result r{ Defaults(a_knobs), {}, 0, false };
		r.failed = true;
		// each part on its own, so one that cannot be made (no memory) never takes the others with it; r.failed reaches the menu regardless
		try {
			r.warnings.push_back(std::string("the settings files could not be read (") + (a_cause.empty() ? "a file system or memory failure" : std::string(a_cause)) +
								 "); every value keeps its default this session");
		} catch (...) {
			r.warnings = {};
		}
		try {
			std::error_code ec;
			const auto      main = MainPath(a_folder, a_title);
			const auto      custom = CustomPath(a_folder, a_title);
			// there as readFile judges it: a link whose target is gone and a file that cannot be looked at count
			const auto there = [&ec](const std::filesystem::path& a_path) {
				return std::filesystem::exists(a_path, ec) || ec || std::filesystem::is_symlink(std::filesystem::symlink_status(a_path, ec));
			};
			if (!a_wrote && there(main)) {
				r.unread.push_back(main.filename().string());
			}
			if (there(custom)) {
				r.unread.push_back(custom.filename().string());
			}
		} catch (...) {
			r.unread = {};
		}
		try {
			if (r.unread.empty()) {
				r.unread.push_back(std::string(a_title) + " - Advanced Settings");
			}
		} catch (...) {
			r.unread = {};
		}
		return r;
	}

	// what the hosts call from their game messages: anything that throws on the way (a stream, the file system, no memory) leaves every
	// value at its default for this session and says so - in the log and, through each file there named as unread, in the menu - and
	// writes nothing more (a_wrote still says whether the shipped file was written before the failure); only a failure to make even the
	// defaults reaches the host's own guard
	[[nodiscard]] inline Result Load(const std::filesystem::path& a_folder, std::string_view a_title, std::span<const Knob> a_knobs, bool& a_wrote,
		std::string_view a_resetNote = {}, bool a_reload = false, bool a_liveReload = false)
	{
		try {
			return LoadFiles(a_folder, a_title, a_knobs, a_wrote, a_resetNote, a_reload, a_liveReload);
		} catch (const std::exception& e) {
			return Failed(a_folder, a_title, a_knobs, a_wrote, e.what());
		} catch (...) {
			return Failed(a_folder, a_title, a_knobs, a_wrote);
		}
	}
}
