// Illuminated - Creature Lighting NG - SKSE plugin
// Copyright (C) 2026 izzydoingit
//
// This program is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. It is distributed WITHOUT ANY WARRANTY; see the
// GNU General Public License in LICENSE.txt for details.
//
// Creatures glow in their own light - atronachs, wisps, spriggans, ice wraiths, ash spawn, chaurus, familiars and the creatures
// of the mods its creatures files name - with lights made in memory, on Community Shaders (with or without Light Placer), ENB and
// Vanilla, the lighting found by itself. No plugin file, nothing in the save; the settings live in its SKSE Menu Framework page.
// Where another creature lighting mod's config lights a creature, ours is the light it gets and that mod's is put out; the menu says
// which mod lights which creatures, and each mod's switch gives its creatures back to its own light and turns ours off on them.
//
// CREDITS: a light is made and registered the way ReLight by Truman does it (github.com/TrumanGIT/ReLight, GPL-3.0-or-later,
// used with his permission): a master NiPointLight cloned for every use and handed to the shadow scene node. Light spots and
// relative colors after iLluminous Elementals (RogueUnicorn00); Darenii's creatures after Darenii's Spells - Creatures - CS
// Lights Addon (ShreditTES, with permission). The Character::Load3D hook follows Light Placer's (powerof3, GPL-3.0, used with
// permission); the game's light dimmer was read off CommonLibSSE-NG #477 and Baked Goods by ItzIvy05 (MIT / GPL-3.0).
//
// THE FILES
//   main.cpp            this file - the order of the data-load work, and the SKSE messages
//   Plugin.h            what the files share; PCH.h what every file includes
//   AnimaMath.h         game-free: the creatures files, the settings file, the light over time - tested off the game
//   Creatures.cpp       the creatures files, the races and body models they name, what the other creature lighting mods light
//   CreatureLights.cpp  the lights: made when a creature's 3D loads, dropped when it unloads; their flicker, death fade and cast surge
//                       are keys the game's own dimmer controllers play - no pass of ours runs while they do
//   ObjectLights.cpp    placed objects an object row names (torchbugs, jars of bugs), lit when their 3D loads, the nearest few
//   SpellLights.cpp     the spells creatures use and their explosions, lit through the game's own record lights
//   Lighting.cpp        Community Shaders, ENB or Vanilla: the shared GameLighting.h finds it
//   Settings.cpp        the settings file, read at load and saved after each change
//   Menu.cpp            the SKSE Menu Framework page        DevBench.cpp  DevBench's inspect and control (optional)
//   LightKit.h, LightMath.h, Pulse.h, MenuStyle.h, Translation.h, RuntimeGuard.h, DevBenchGlue.h, SKSEMenuFramework.h, FadePickerAPI.h,
//                       DevBenchAPI.*: shared word for word with our other plugins (master: Tools\Shared Plugin Code)
//   tests\testanima.cpp the off-game tests of AnimaMath.h

#include "EngineFixesCheck.h"
#include "Plugin.h"
#include "Po3Tweaks.h"
#include "RuntimeGuard.h"
#include "StreamRows.h"
#include "Translation.h"

using namespace Plugin;

namespace
{
	void LoadEverything()
	{
		const auto started = std::chrono::steady_clock::now();
		ReadLighting();
		ReadCreatures();
		OfferToPicker();
		ReadSpellRecords();
		ApplySpellRecords(SettingsNow());
		InstallStreams();
		InstallLights();  // before the menu's steps: a throw in them leaves the creatures lit
		SKSE::log::info("{}", Translation::Load("IlluminatedCreatureLightingNG"));
		RegisterMenu();
		SKSE::log::info("ready in {:.1f} ms", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
	}

	// an exception never leaves into the game: one thrown by the load work is logged, and the steps before it keep what they did
	void OnDataLoaded()
	{
		try {
			Po3Tweaks::Judge(Anima::kAdvancedTitle);  // the mod's name; before any creatures file names a record by editor ID
			LoadEverything();
			WarnIfNoLightPlacer(Anima::kAdvancedTitle);  // after the lighting is found
			// as a task: ENB Lights For Effect Shaders gives the shaders their light in its own data-load pass, which must have run first
			if (!Later("ENB Lights For Effect Shaders", []() { ApplyEnbShaderLights(SettingsNow()); })) {
				SKSE::log::warn("ENB Lights For Effect Shaders: the step that takes its light off our ghost shaders could not be queued");
			}
		} catch (const std::exception& e) {
			SKSE::log::critical("the data-load work stopped part way: {} - the steps before it keep their work, the rest is not done this session",
				e.what());
		}
	}

	void Handle(SKSE::MessagingInterface::Message* a_msg)
	{
		switch (a_msg->type) {
		case SKSE::MessagingInterface::kPostLoad:
			EngineFixesCheck::Judge("Illuminated - Creature Lighting NG");
			// the settings files are read inside SKSE's message: nothing that throws on the way (a stream, no memory) may leave it. Each
			// file on its own, so a failed Settings.ini still lets the Advanced Settings be read; a failed one is never saved over this
			// session (DevBench and the menu save through SaveSettings, which refuses an unread file). A log line that throws inside a catch
			// would leave the message, so each is caught on its own, the unread mark taken first
			try {
				LoadSettings();  // before DevBench can change one and save the rest
			} catch (const std::exception& e) {
				const char* held = MarkSettingsUnread();
				try {
					SKSE::log::critical("Settings.ini could not be read: {} - {}", e.what(), held);
				} catch (...) {
				}
				LogSettingsCause();
			} catch (...) {
				const char* held = MarkSettingsUnread();
				try {
					SKSE::log::critical("Settings.ini could not be read - {}", held);
				} catch (...) {
				}
				LogSettingsCause();
			}
			try {
				LoadAdvanced();
			} catch (const std::exception& e) {
				const char* held = MarkAdvancedUnread();
				try {
					SKSE::log::critical("the Advanced Settings could not be read: {} - {}", e.what(), held);
				} catch (...) {
				}
				LogAdvancedCause();
			} catch (...) {
				const char* held = MarkAdvancedUnread();
				try {
					SKSE::log::critical("the Advanced Settings could not be read - {}", held);
				} catch (...) {
				}
				LogAdvancedCause();
			}
			OfferToDevBench();
			break;
		case SKSE::MessagingInterface::kDataLoaded:
			OnDataLoaded();
			break;
		case SKSE::MessagingInterface::kPreLoadGame:
		case SKSE::MessagingInterface::kNewGame:
			// the old world's loads still finishing are not noted until the save has loaded (a new game has no old world here)
			SaveLoading(a_msg->type == SKSE::MessagingInterface::kPreLoadGame);
			StreamRows::SaveLoading(a_msg->type == SKSE::MessagingInterface::kPreLoadGame);
			DropLights();  // the creatures they hang on are the old game's
			DropStreams();
			break;
		case SKSE::MessagingInterface::kPostLoadGame:
			SaveLoading(false);
			StreamRows::SaveLoading(false);
			LookAround();  // the creatures loaded with the save sent no load event of their own
			break;
		default:
			break;
		}
	}

	void OnMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		if (a_msg) {
			Guarded("SKSE message", [a_msg]() { Handle(a_msg); });
		}
	}
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
	// the trampoline holds the six spell-light call sites (SpellLights.cpp; the casting art's is AE only), a splash's copy call and the
	// store call (CreatureLights.cpp) and the three part calls; none on VR, where none is installed - each game asks for what it writes
	SKSE::InitInfo info{};
	using Plugin::kAeOnlySpellSiteBytes;
	using Plugin::kImpactSiteBytes;
	using Plugin::kPartSiteBytes;
	using Plugin::kSpellSiteBytes;
	using Plugin::kStoreSiteBytes;
	const bool vr = REL::Module::IsVR();
	const bool ae = REL::Module::IsAE();
	// only what this game writes: on a build whose sites were not read (Plugin::SitesRead) only SE's impact site, found from the vtable
	const bool read = Plugin::SitesRead();
	info.trampolineSize = vr          ? 0 :
	                      !read && ae ? 0 :
	                      !read       ? kImpactSiteBytes :
	                      ae          ? kSpellSiteBytes + kImpactSiteBytes + kStoreSiteBytes + kPartSiteBytes :
	                                    kSpellSiteBytes - kAeOnlySpellSiteBytes + kImpactSiteBytes + kStoreSiteBytes + kPartSiteBytes;
	info.trampoline = info.trampolineSize > 0;
	SKSE::Init(a_skse, info);
	// the wrong game: loaded but idle - a false here makes SKSE add its own "exit game?" box over the guard's
	if (!RuntimeGuard::RightGame("Illuminated - Creature Lighting NG", "Illuminated - Creature Lighting NG", "Illuminated - Creature Lighting NG - VR")) {
		return true;
	}
	// the start line is the only work here that can throw (low memory): it never leaves the plugin
	try {
		const auto* decl = SKSE::PluginDeclaration::GetSingleton();
		const auto  ver = decl ? std::format("{}.{}", decl->GetVersion().major(), decl->GetVersion().minor()) : std::string("?");
		SKSE::log::info("Illuminated - Creature Lighting NG {} - creatures glow in their own light, on any lighting", ver);
	} catch (...) {
	}
	// a refused listener means no moment ever comes: the log says so rather than the plugin idling without a word
	if (const auto* messaging = SKSE::GetMessagingInterface(); !messaging || !messaging->RegisterListener(OnMessage)) {
		try {
			SKSE::log::critical("SKSE's messages could not be listened to: no creature is lit this session");
		} catch (...) {
		}
	}
	return true;
}
