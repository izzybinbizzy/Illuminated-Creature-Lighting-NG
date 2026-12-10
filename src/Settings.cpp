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

		std::mutex       gLock;
		Anima::Settings  gS;                         // under gLock
		std::atomic_bool gUnread{ false };           // the file is there and was not read whole: never written over this session
		std::atomic_bool gDamaged{ false };          // held unread only for a few letters that are not UTF-8: its values are used
		std::atomic_bool gAdvancedUnread{ false };   // set once, after gUnreadFiles: an Advanced Settings file was not read whole
		std::atomic_bool gAdvancedDamaged{ false };  // set once: an Advanced Settings file was read with a few letters that are not UTF-8
		std::string      gUnreadFiles;               // the files not read whole, by name, written once before gAdvancedUnread
		std::atomic_bool gSettingsTaken{ false };    // gS took the file's values (a failure after that leaves them read, not held)

		// clamped in the menu's steps of 5, whoever set it - the menu or the file; under gLock
		void Clamp(Anima::Settings& a_s)
		{
			a_s.brightness = Anima::SnapPercent(a_s.brightness, Anima::kBrightnessMin, Anima::kBrightnessMax);
			a_s.reach = Anima::SnapPercent(a_s.reach, Anima::kReachMin, Anima::kReachMax);
		}
	}

	void LoadSettings()
	{
		// a file that is there and could not be read whole keeps the defaults for this session (a damaged one its own values) and is
		// never written over
		const auto file = SettingsFile::Whole(kPath);
		if (file.Unreadable()) {
			gUnread = true;
			gDamaged = file.Damaged();
			SKSE::log::warn("settings: {} is there but {}: {} this session and the file is left as it is", kPath, file.why,
				file.Damaged() ? "its values are used" : "the defaults are used");
		}
		std::istringstream in(file.text);
		Anima::Settings    read;
		const auto         keys = Anima::ReadSettings(in, read);
		{
			std::scoped_lock l{ gLock };
			gS = read;
			Clamp(gS);
		}
		gSettingsTaken = true;
		const auto  s = SettingsNow();
		std::string kinds;
		for (std::size_t i = 0; i < Anima::kKinds; ++i) {
			kinds += std::format("{}{} {}", i ? ", " : "", Anima::kKindNames[i], s.kinds[i] ? "on" : "off");
		}
		SKSE::log::info(
			"settings: lights {}, {}, natural elements {}, brightness {}%, reach {}%, flicker {}, death fade {}, cast surge {}, dark until "
			"noticed {}, flicker after fading up {} ({} key(s) read)",
			s.on ? "on" : "off", kinds, s.natural ? "on" : "off", s.brightness, s.reach, s.flicker ? "on" : "off", s.deathFade ? "on" : "off",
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
		for (const auto& warning : r.warnings) {
			SKSE::log::warn("advanced settings: {}", warning);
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
		SKSE::log::info("advanced settings: {} value(s) of {} read in {}{}", r.read, Anima::kAdvancedKnobs.size(), folder.string(),
			wrote ? "; the file was missing a value and was written whole" : "");
		SKSE::log::info("advanced settings: {}", AdvancedSettings::Changed(Anima::kAdvancedKnobs, r.values));
		// last, so a failure anywhere before leaves every value at its default (main.cpp's message says so)
		Anima::gTuning = Anima::TuningOf(r.values);
	}

	bool SettingsUnread() noexcept { return gUnread.load(std::memory_order_relaxed); }

	bool MarkSettingsUnread() noexcept
	{
		if (gSettingsTaken.load(std::memory_order_relaxed)) {
			return false;  // the file was read whole; only its summary lines failed
		}
		// a file that is not there holds nothing to keep (a first start): saving stays open. One that cannot even be looked at counts as there
		bool there = true;
		try {
			std::error_code ec;
			there = std::filesystem::exists(kPath, ec) || ec;
		} catch (...) {
		}
		if (there) {
			gUnread.store(true, std::memory_order_relaxed);
		}
		return true;
	}

	void MarkAdvancedUnread() noexcept
	{
		if (gAdvancedUnread.load(std::memory_order_acquire)) {
			return;
		}
		try {
			gUnreadFiles += (gUnreadFiles.empty() ? "" : ", ") + std::string(Anima::kAdvancedTitle) + " - Advanced Settings";
		} catch (...) {
		}
		gAdvancedUnread.store(true, std::memory_order_release);
	}

	bool SettingsDamaged() noexcept { return gDamaged.load(std::memory_order_relaxed); }

	std::string AdvancedUnread() { return gAdvancedUnread.load(std::memory_order_acquire) ? gUnreadFiles : std::string{}; }
	bool        AdvancedDamaged() noexcept { return gAdvancedDamaged.load(std::memory_order_acquire); }

	// written beside the file and moved over it: a crash or a full disk mid-write leaves the old file, never half of one
	bool SaveSettings()
	{
		if (gUnread) {
			static std::atomic_bool told{ false };
			if (!told.exchange(true)) {
				SKSE::log::warn("settings: not saved this session - {} was not read whole", kPath);
			}
			return false;
		}
		static std::mutex  writing;
		std::scoped_lock   w{ writing };
		std::ostringstream out;
		{
			std::scoped_lock l{ gLock };
			Anima::WriteSettings(gS, out);
		}
		const std::string tmp = std::string(kPath) + ".tmp";
		std::error_code   ec;
		std::filesystem::create_directories(std::filesystem::path(kPath).parent_path(), ec);
		if (const int cause = SettingsFile::WriteText(tmp, out.str(), true); cause != 0) {
			SKSE::log::warn("settings: {} could not be written ({})", kPath, SettingsFile::Cause(cause));
			std::filesystem::remove(tmp, ec);
			return false;
		}
		if (std::filesystem::rename(tmp, kPath, ec); ec) {
			SKSE::log::warn("settings: {} could not be replaced ({})", kPath, ec.message());
			std::filesystem::remove(tmp, ec);
			return false;
		}
		return true;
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
