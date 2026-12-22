// Illuminated - Creature Lighting NG - SKSE plugin
// Copyright (C) 2026 izzydoingit
// GPL-3.0-or-later; see LICENSE.txt and the notice at the top of main.cpp.
//
// IlluminatedCreatureLightingNG\Settings.ini, written by the menu (settings live in the SKSE menu only): the live table (AnimaMath.h's
// Settings, read and written by the game-free reader and writer the off-game tests run) under one lock.

#include "Plugin.h"
#include "SettingsFile.h"

namespace Plugin
{
	namespace
	{
		constexpr const char* kPath = "Data/SKSE/Plugins/IlluminatedCreatureLightingNG/Settings.ini";
		// the Shadows choice kept apart too: 1.4 and older save Settings.ini with only the keys they know, so a player who went back to one and
		// saved its menu would come back with shadows on again; this file is read only when Settings.ini holds no Shadows line
		constexpr const char* kShadowsPath = "Data/SKSE/Plugins/IlluminatedCreatureLightingNG/Shadows Kept.ini";

		std::mutex               gLock;
		Anima::Settings          gS;                           // under gLock
		std::atomic_bool         gUnread{ false };             // the file is there and was not read whole: never written over this session
		std::atomic_bool         gDamaged{ false };            // held unread only for a few letters that are not UTF-8: its values are used
		std::atomic_bool         gAdvancedUnread{ false };     // set once, after gUnreadFiles: an Advanced Settings file was not read whole
		std::atomic_bool         gAdvancedDamaged{ false };    // an Advanced Settings file was read with a few letters that are not UTF-8 (cleared when its values go unused)
		std::atomic_bool         gAdvancedNoneUsed{ false };   // set once at kPostLoad when no Advanced value was taken (a throw before it)
		std::string              gUnreadFiles;                 // the files not read whole, by name, written once before gAdvancedUnread
		std::atomic_bool         gSettingsAbsent{ false };     // the load itself saw no Settings.ini (a first start)
		std::atomic_bool         gSettingsTaken{ false };      // gS took the file's values (a failure after that leaves them read, not held)
		std::atomic_bool         gAdvancedTaken{ false };      // gTuning took the Advanced Settings' values (likewise)
		std::string_view         gSettingsWhy;                 // why Settings.ini was not read whole (a fixed text), kept before its values are taken
		std::vector<std::string> gAdvancedWhy;                 // the Advanced Settings' warnings, kept before their values are taken
		std::atomic_bool         gSettingsWhyLogged{ false };  // Settings.ini's cause reached the log on the normal path
		std::atomic_size_t       gAdvancedWhyLogged{ 0 };      // how many of gAdvancedWhy reached the log on the normal path
		std::atomic_bool         gShadowsFresh{ false };       // the kept Shadows file may always be written over (it is ours alone) ...
		std::atomic_bool         gShadowsUnread{ false };      // ... but not one that was asked for and could not be read: its choice was never taken

		// clamped in the menu's steps of 5, whoever set it - the menu or the file; under gLock
		void Clamp(Anima::Settings& a_s)
		{
			a_s.brightness = Anima::SnapPercent(a_s.brightness, Anima::kBrightnessMin, Anima::kBrightnessMax);
			a_s.reach = Anima::SnapPercent(a_s.reach, Anima::kReachMin, Anima::kReachMax);
		}

		// the Shadows choice into its own file; false when it was not written (logged)
		bool KeepShadows(bool a_on)
		{
			if (gShadowsUnread) {
				return false;
			}
			std::ostringstream kept;
			kept << "; Illuminated - Creature Lighting NG - the Shadows choice, kept apart from Settings.ini (an older version saves that file without it)." << '\n'
				 << "Shadows=" << (a_on ? 1 : 0) << '\n';
			const int cause = SettingsFile::Save(kShadowsPath, kept, gShadowsFresh);
			if (cause != 0) {
				SKSE::log::warn("settings: {} could not be written ({})", kShadowsPath, SettingsFile::Cause(cause));
			}
			return cause == 0;
		}
	}

	void LoadSettings()
	{
		// a file that is there and could not be read whole keeps the defaults for this session (a damaged one its own values) and is
		// never written over
		const auto file = SettingsFile::Whole(kPath);
		gSettingsAbsent = file.state == SettingsFile::State::kAbsent;
		if (file.Unreadable()) {
			gUnread = true;
			gDamaged = file.Damaged();
			gSettingsWhy = file.why;
		}
		auto            in = SettingsFile::Lines(file.text);
		Anima::Settings read;
		// a Settings.ini an older version saved has no Shadows line: the choice kept apart stands until a line of its own says otherwise
		const bool named = Anima::NamesKey(file.text, "Shadows");
		bool       behind = false;  // the file kept apart does not hold the choice Settings.ini names
		if (file.state != SettingsFile::State::kAbsent && !file.Unreadable()) {
			const auto      kept = SettingsFile::Whole(kShadowsPath);
			auto            lines = SettingsFile::Lines(kept.text);
			Anima::Settings only;
			const bool      known = !kept.Unreadable() && Anima::ReadSettings(lines, only) > 0 && Anima::NamesKey(kept.text, "Shadows");
			if (known) {
				read.shadows = only.shadows;
			} else if (kept.Unreadable() && !named) {
				gShadowsUnread = true;
				SKSE::log::warn("settings: {} was not read whole ({}) - shadows on, and it is left as it is this session", kShadowsPath, kept.why);
			}
			if (known && !named) {
				SKSE::log::info("settings: {} has no Shadows line (saved by an older version) - shadows {} from {}", kPath, read.shadows ? "on" : "off", kShadowsPath);
			}
			behind = named && !known;
		}
		const bool before = read.shadows;
		const auto keys = Anima::ReadSettings(in, read);
		behind = behind || (named && read.shadows != before);
		{
			std::scoped_lock l{ gLock };
			gS = read;
			Clamp(gS);
		}
		gSettingsTaken = true;
		// logged after the take, so a failure in the line loses the line, never the values
		if (file.Unreadable()) {
			// marked first: a line that throws after it was written is lost, never written twice
			gSettingsWhyLogged = true;
			SKSE::log::warn("settings: {} is there but {}: {} this session and the file is left as it is", kPath, file.why,
				file.Damaged() ? "its values are used" : "the defaults are used");
		} else if (behind) {
			static_cast<void>(KeepShadows(read.shadows));  // a version before this one saved the line alone, or the last write failed
		}
		const auto  s = SettingsNow();
		std::string kinds;
		for (std::size_t i = 0; i < Anima::kKinds; ++i) {
			kinds += std::format("{}{} {}", i ? ", " : "", Anima::kKindNames[i], s.kinds[i] ? "on" : "off");
		}
		SKSE::log::info(
			"settings: lights {}, {}, natural elements {}, brightness {}%, reach {}%, shadows {}, flicker {}, death fade {}, cast surge {}, dark until "
			"noticed {}, flicker after fading up {} ({} key(s) read)",
			s.on ? "on" : "off", kinds, s.natural ? "on" : "off", s.brightness, s.reach, s.shadows ? "on" : "off", s.flicker ? "on" : "off", s.deathFade ? "on" : "off",
			s.surge ? "on" : "off", s.noticed ? "on" : "off", s.noticeFlicker ? "on" : "off", keys);
		std::string picks;
		for (std::size_t i = 0; i < Anima::kPickCount; ++i) {
			picks += std::format("{}{} {}", i ? ", " : "", Anima::kPicks[i], s.picks[i]);
		}
		SKSE::log::info("patches picked (0 = off): {}", picks);
	}

	// the Advanced Settings file (AdvancedSettings.h): the fine values the menu does not show, read once here before any light is made - the
	// shipped file, then the player's Custom file over it (no download carries that one, so an update never replaces a player's values)
	void LoadAdvanced()
	{
		bool       wrote = false;
		const auto folder = std::filesystem::path(kPath).parent_path();
		const auto r = AdvancedSettings::Load(folder, Anima::kAdvancedTitle, Anima::kAdvancedKnobs, wrote);
		// a failed copy loses only the causes, never the values; kept before anything else here can throw
		try {
			gAdvancedWhy = r.warnings;
		} catch (...) {
			gAdvancedWhy.clear();
		}
		if (r.failed) {
			for (const auto& file : r.unread) {
				gUnreadFiles += (gUnreadFiles.empty() ? "" : ", ") + file;
			}
			gAdvancedUnread.store(true, std::memory_order_release);
		}
		if (r.damaged) {
			gAdvancedDamaged.store(true, std::memory_order_release);
		}
		// taken before the log lines, as Settings.ini's values are: a failure before here leaves every value at its default, one after
		// only loses a log line (MarkAdvancedUnread tells the two apart)
		Anima::gTuning = Anima::TuningOf(r.values);
		gAdvancedTaken.store(true, std::memory_order_release);
		for (const auto& warning : r.warnings) {
			gAdvancedWhyLogged.fetch_add(1, std::memory_order_relaxed);
			SKSE::log::warn("advanced settings: {}", warning);
		}
		SKSE::log::info("advanced settings: {} value(s) of {} read in {}{}", r.read, Anima::kAdvancedKnobs.size(), folder.string(),
			wrote ? "; there was no file, so one was written at the defaults" : "");
		SKSE::log::info("advanced settings: {}", AdvancedSettings::Changed(Anima::kAdvancedKnobs, r.values));
	}

	bool SettingsUnread() noexcept { return gUnread.load(std::memory_order_relaxed); }

	const char* MarkSettingsUnread() noexcept
	{
		if (gSettingsTaken.load(std::memory_order_relaxed)) {
			// the values were taken; only the summary lines after failed. A file that was not read whole stays held (the menu says so)
			if (gUnread.load(std::memory_order_relaxed)) {
				return gSettingsWhy.empty() ? "the file was not read whole before it, so it is not saved over this session (the menu says so)" :
				                              "the file was not read whole before it, so it is not saved over this session (the log names its cause)";
			}
			return "the values it had taken stay in use (only the log lines after failed)";
		}
		// a file the load itself found not there holds nothing to keep (a first start): saving stays open. Never a new look: a file an
		// editor moved aside for a moment would read as gone and be saved over
		const bool there = !gSettingsAbsent.load(std::memory_order_relaxed);
		// the values are not used: a damaged file's "its readable values are used" no longer holds
		gDamaged.store(false, std::memory_order_relaxed);
		// a file already held (it could not be read) stays held even if it is gone by now: every save this session is refused
		if (!there && !gUnread.load(std::memory_order_relaxed)) {
			return "every setting keeps its default this session (there is no file yet, so a save writes one)";
		}
		gUnread.store(true, std::memory_order_relaxed);
		return "every setting keeps its default this session and the file is not saved over";
	}

	const char* MarkAdvancedUnread() noexcept
	{
		if (gAdvancedTaken.load(std::memory_order_acquire)) {
			if (gAdvancedUnread.load(std::memory_order_acquire)) {
				return gAdvancedWhy.empty() ? "its values were taken; a file that was not read whole is not used (the menu names it); only the log lines after failed" :
				                              "its values were taken; a file that was not read whole is not used (the menu names it, the log its cause); only the log lines after failed";
			}
			return "its values were read and are used (only their log lines failed)";
		}
		// the values are not used: a damaged file's "its readable values are used" no longer holds, and every file is unused, not only one
		// that failed to read - the menu names the whole Advanced Settings (AdvancedUnread)
		gAdvancedDamaged.store(false, std::memory_order_release);
		gAdvancedNoneUsed.store(true, std::memory_order_release);
		return "every value keeps its default this session";
	}

	// after the critical line: the cause the warning after the take would have named, unless it already reached the log
	void LogSettingsCause() noexcept
	{
		try {
			if (gUnread.load(std::memory_order_relaxed) && !gSettingsWhy.empty() && !gSettingsWhyLogged.load(std::memory_order_relaxed)) {
				SKSE::log::warn("settings: {} is there but {}", kPath, gSettingsWhy);
			}
		} catch (...) {
		}
	}

	// after the critical line: the Advanced warnings the normal path did not reach
	void LogAdvancedCause() noexcept
	{
		try {
			for (std::size_t i = gAdvancedWhyLogged.load(std::memory_order_relaxed); i < gAdvancedWhy.size(); ++i) {
				SKSE::log::warn("advanced settings: {}", gAdvancedWhy[i]);
			}
		} catch (...) {
		}
	}

	bool SettingsDamaged() noexcept { return gDamaged.load(std::memory_order_relaxed); }

	std::string AdvancedUnread()
	{
		if (gAdvancedNoneUsed.load(std::memory_order_acquire)) {
			auto title = std::string(Anima::kAdvancedTitle) + " - Advanced Settings";
			// the files that failed to read are named too: the read may fail before the take does
			// a read that could name no file names the title alone, which the title below already says
			const bool named = gAdvancedUnread.load(std::memory_order_acquire) && !gUnreadFiles.empty() && gUnreadFiles != title;
			return named ? gUnreadFiles + ", " + title : title;
		}
		if (!gAdvancedUnread.load(std::memory_order_acquire)) {
			return {};
		}
		// a failed read that could store no file name (no memory then) still names the Advanced Settings, so the menu keeps its warning
		return gUnreadFiles.empty() ? std::string(Anima::kAdvancedTitle) + " - Advanced Settings" : gUnreadFiles;
	}
	bool AdvancedDamaged() noexcept { return gAdvancedDamaged.load(std::memory_order_acquire); }

	// written beside the file and moved over it: a crash or a full disk mid-write leaves the old file, never half of one
	Saved SaveSettings()
	{
		static std::mutex writing;
		std::scoped_lock  w{ writing };  // before the look: the save ahead of this one may have just found the file unread
		if (gUnread) {
			static std::atomic_bool told{ false };
			if (!told.exchange(true)) {
				SKSE::log::warn("settings: not saved this session - {} was not read whole", kPath);
			}
			return {};
		}
		std::ostringstream out;
		bool               shadows = true;  // the Shadows choice of the same moment, for the file kept apart below
		{
			std::scoped_lock l{ gLock };
			Anima::WriteSettings(gS, out);
			shadows = gS.shadows;
		}
		std::error_code ec;
		std::filesystem::create_directories(std::filesystem::path(kPath).parent_path(), ec);
		const int cause = SettingsFile::Save(kPath, out, gSettingsAbsent);
		if (cause == EEXIST) {
			gUnread = true;
			SKSE::log::warn("settings: {} was made after the game started and was never read - it is left as it is, nothing is saved this session", kPath);
		} else if (cause != 0) {
			SKSE::log::warn("settings: {} could not be written ({})", kPath, SettingsFile::Cause(cause));
		}
		return { .settings = cause == 0, .shadows = cause == 0 && KeepShadows(shadows) };
	}

	Anima::Settings SettingsNow()
	{
		std::scoped_lock l{ gLock };
		return gS;
	}

	void UpdateSettings(const std::function<void(Anima::Settings&)>& a_change)
	{
		std::scoped_lock l{ gLock };
		a_change(gS);
		Clamp(gS);
	}
}
