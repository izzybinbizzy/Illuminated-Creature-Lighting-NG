// Illuminated - Creature Lighting NG - SKSE plugin
// Copyright (C) 2026 izzydoingit
// GPL-3.0-or-later; see LICENSE.txt and the notice at the top of main.cpp.
//
// Which lighting the game draws with: the shared GameLighting.h finds it once, at data load (Community Shaders, ENB or Vanilla,
// never picked); this file keeps the answer for the rest of the plugin. On Community Shaders a light's reach comes from its fade
// and cutoff where a shader draws inverse square; elsewhere, and on a Community Shaders with no such shader, every light of ours
// is drawn plain, reaching its own radius (Dress, LightKit::Isl::SetOwnLinear where Light Limit Fix still reads its words).

#include "Plugin.h"

#include "GameLighting.h"

#include <filesystem>
#include <system_error>

namespace Plugin
{
	static_assert(static_cast<int>(Lighting::kShaders) == static_cast<int>(GameLighting::Lighting::kShaders) &&
				  static_cast<int>(Lighting::kEnb) == static_cast<int>(GameLighting::Lighting::kEnb) &&
				  static_cast<int>(Lighting::kVanilla) == static_cast<int>(GameLighting::Lighting::kVanilla));

	namespace
	{
		std::atomic<Lighting> gFound{ Lighting::kVanilla };
		std::atomic<bool>     gLightLimitFix{ false };  // CommunityShaders.dll loaded: Light Limit Fix reads every light's first words
		std::atomic<bool>     gInverseSquare{ false };  // ... and a shader of it draws inverse square
		std::atomic<bool>     gShadowSystem{ false };   // ... and it gives many lights a shadow of their own
	}

	void ReadLighting()
	{
		// Community Shaders writes its log to the same folder as every SKSE plugin: its own word on loading the 1.4.6 add-on
		const auto logs = SKSE::log::log_directory();
		const auto found = GameLighting::Read(logs ? *logs / "CommunityShaders.log" : std::filesystem::path{});
		gLightLimitFix = found.communityShaders;
		gInverseSquare = found.inverseSquare;
		// not on VR: the step that leaves the glowing thing out of its own light's shadow is not there (ShadowCut.h), so a shadow light would
		// be walled in by the very thing it glows from
		gShadowSystem = found.shadowSystem && !REL::Module::IsVR();
		gFound = static_cast<Lighting>(found.lighting);
		const auto lines = GameLighting::Describe(found);
		SKSE::log::info("{}", lines.info);
		for (const auto& warning : lines.warnings) {
			SKSE::log::warn("{}", warning);
		}
	}

	Lighting LightingFound()
	{
		return gFound.load();
	}

	const char* LightingName(Lighting a_lighting)
	{
		return GameLighting::Name(static_cast<GameLighting::Lighting>(a_lighting));
	}

	bool InverseSquare()
	{
		return gInverseSquare.load();
	}

	bool LightLimitFix()
	{
		return gLightLimitFix.load();
	}

	// a shader mod that gives many lights a shadow of their own (Open Shaders, or Community Shaders and Bottled Shaders with Local Light
	// Shadows on) takes each creature's glow as a shadow light; elsewhere the game has four shadow lights in all (CreatureLights.cpp, Caster)
	bool ShadowSystem()
	{
		return gShadowSystem.load();
	}

	// a player who switched the shader mod's shadows off and saved: from here on a light past the game's four would go dark
	bool ReadShadowSystemAgain()
	{
		if (!gShadowSystem.load() || GameLighting::ShadowSystemStill()) {
			return false;
		}
		gShadowSystem = false;
		SKSE::log::info("lighting: the shader mod's local light shadows are switched off - the nearest creature's light casts from here on");
		return true;
	}

	// the same question as a menu closes, asked only once the shader mod's settings were saved since
	bool ShadowSystemSwitchedOff() { return gShadowSystem.load() && GameLighting::SettingsSaved() && ReadShadowSystemAgain(); }

	float RowStrength(const Anima::Row& a_row, const Anima::Settings& a_s)
	{
		return a_row.strength * static_cast<float>(a_s.brightness) / 100.0f * Anima::CreatureShare(a_row, a_s) *
		       Anima::TheirVanillaShare(a_row, LightingFound() == Lighting::kVanilla);
	}
}
