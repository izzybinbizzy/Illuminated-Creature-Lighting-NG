// Illuminated - Creature Lighting NG - SKSE plugin
// Copyright (C) 2026 izzydoingit
// GPL-3.0-or-later; see LICENSE.txt and the notice at the top of main.cpp.
//
// What the files share. Each block names the file that defines it.

#pragma once

#include "AnimaMath.h"
#include "FloorLightMath.h"
#include "LightKit.h"

namespace Plugin
{
	using Anima::Lower;
	using LightKit::Guarded;

	// a_job on the game's main thread at the next chance (SKSE's task interface); false when it could not be queued
	template <class F>
	[[nodiscard]] bool Later(const char* a_where, F&& a_job) noexcept
	{
		try {
			if (auto* tasks = SKSE::GetTaskInterface()) {
				tasks->AddTask([a_where, job = std::forward<F>(a_job)]() { Guarded(a_where, job); });
				return true;
			}
		} catch (...) {
		}
		return false;
	}

	// ------------------------------------------------------------------ Lighting.cpp: which lighting the game draws with
	enum class Lighting : int
	{
		kShaders = 0,  // Community Shaders: inverse square lights
		kEnb = 1,      // an ENB: the game's own lighting, every light drawn plain
		kVanilla = 2,  // the game's own lighting, every light drawn plain
	};
	void                      ReadLighting();   // data load, before any light is made
	[[nodiscard]] Lighting    LightingFound();  // found by itself, never picked by the player
	[[nodiscard]] const char* LightingName(Lighting a_lighting);
	[[nodiscard]] bool        InverseSquare();
	[[nodiscard]] bool        LightLimitFix();
	[[nodiscard]] bool        ShadowSystem();             // the shader mod gives many lights a shadow of their own: every lit creature's glow casts
	[[nodiscard]] bool        ReadShadowSystemAgain();    // asked again after a loading screen; whether it was switched off since
	[[nodiscard]] bool        ShadowSystemSwitchedOff();  // a menu closed, on the main thread: the same, once the shader mod's settings were saved
	// a row's strength under the Brightness slider, with the Vanilla share of the mods its numbers came from (Anima::TheirVanillaShare)
	[[nodiscard]] float RowStrength(const Anima::Row& a_row, const Anima::Settings& a_s);

	// ------------------------------------------------------------------ Settings.cpp: IlluminatedCreatureLightingNG\Settings.ini, written by the menu
	void LoadSettings();
	void LoadAdvanced();  // the Advanced Settings file, once at game start, before any light (Anima::gTuning)
	struct Saved
	{
		bool settings{ false };  // Settings.ini
		bool shadows{ false };   // the Shadows choice kept apart, for a save by an older version
	};
	Saved                         SaveSettings();                 // any thread; false for a file that was not written (logged)
	[[nodiscard]] bool            SettingsUnread() noexcept;      // the file is there and was not read whole: nothing saved this session
	const char*                   MarkSettingsUnread() noexcept;  // its read failed (a throw): a file there whose values were not taken is held; gives what holds, for the log
	const char*                   MarkAdvancedUnread() noexcept;  // the Advanced Settings read failed (a throw): unless their values were taken the menu names them unread; gives what holds
	void                          LogSettingsCause() noexcept;    // after the critical line: why Settings.ini was not read, unless logged already
	void                          LogAdvancedCause() noexcept;    // after the critical line: the Advanced warnings not logged yet
	[[nodiscard]] bool            SettingsDamaged() noexcept;     // held unread only for a few letters that are not UTF-8: its values are used
	[[nodiscard]] std::string     AdvancedUnread();               // the Advanced Settings files not read whole, by name (with the title when none was used), or empty
	[[nodiscard]] bool            AdvancedDamaged() noexcept;     // an Advanced Settings file read with a few letters that are not UTF-8: its readable values used
	[[nodiscard]] Anima::Settings SettingsNow();
	void                          UpdateSettings(const std::function<void(Anima::Settings&)>& a_change);  // under the lock, clamped

	// ------------------------------------------------------------------ Creatures.cpp: the creature files and who lights what
	[[nodiscard]] std::array<int, Anima::kPickCount> PicksRead();      // the menu's patch picks the creatures files were read with at game start
	void                                             ReadCreatures();  // data load: every creatures file, the races and body models they name, the other mods' claims
	[[nodiscard]] const std::vector<Anima::Row>&     Rows();
	// the menu's creature switches: each group (a creatures file) with its creatures' names, sorted; fixed after data load
	using CreatureGroup = std::pair<std::string, std::vector<std::string>>;
	[[nodiscard]] const std::vector<CreatureGroup>& CreatureList();
	// the rows that light this actor (those of a model its body wears or its skin, else its race's), empty for none
	[[nodiscard]] std::vector<std::size_t> RowsOf(RE::Actor* a_actor);
	// any thread once data load is done: a row may name this character (its race, or a skin holding a row's model); two reads
	[[nodiscard]] bool CouldLight(RE::Actor* a_actor);
	// any thread once data load is done: the menu switched this creature off (every switch its body's rows name)
	[[nodiscard]] bool SwitchedOff(RE::Actor* a_actor, const Anima::Settings& a_s);
	// a record named "0x<id>~<plugin>"; nullptr when the plugin is not loaded or the text does not read
	[[nodiscard]] RE::TESForm* FormOfKey(std::string_view a_key);
	// another mod's Light Placer file names a model of this row
	[[nodiscard]] bool RowModelsLitByOthers(std::size_t a_row);
	// an object row (ObjectLights.cpp): its model's other mod has its switch on, so the object is that mod's; ours replaces theirs otherwise
	[[nodiscard]] bool ObjectGivenToThem(std::size_t a_row, const Anima::Settings& a_s);
	// main thread: another mod's Light Placer lights on a placed object of the row out where ours shows, back where it does not
	void TheirObjectLights(RE::NiAVObject* a_root, std::size_t a_row, const Anima::Settings& a_s, bool a_oursShows);
	// main thread: another creature lighting mod lights this actor and its switch gives the creature back to it
	[[nodiscard]] bool                                GivenToThem(RE::Actor* a_actor, const Anima::Settings& a_s);
	void                                              OfferToPicker();                 // data load, after the creatures files: joins Illuminated's or RELight's Choose Your Own Color page, when there is one
	[[nodiscard]] const char*                         PickerOwner();                   // whose page that is, nullptr for none
	[[nodiscard]] std::optional<std::array<float, 3>> PickedColor(std::size_t a_row);  // main thread: the color the player picked for this row, none on Auto
	// main thread: the settings show this row, no other mod has taken it over and the player has not switched it off on the page
	[[nodiscard]] bool RowShows(std::size_t a_row, const Anima::Settings& a_s);
	[[nodiscard]] bool EyesModLoaded();  // any thread once data load is done: JS Emissive Eyes handles the eyes
	[[nodiscard]] bool BlankGlowArt();   // any thread: a replacer emptied glow art some rows stand for (the draugr eye art)
	// main thread: every other mod's light on this actor put out or given back by the settings; a_root its stored body, nullptr when it has none yet
	void               TheirLights(RE::Actor* a_actor, RE::NiAVObject* a_root, const Anima::Settings& a_s, bool a_oursHung);
	[[nodiscard]] bool OthersLightBodies();  // any thread once data load is done: another mod's Light Placer file names a body or art model
	// any thread once data load is done: does this magic effect belong to an ability that carries a light
	[[nodiscard]] bool IsAbilityLight(RE::FormID a_effect);
	[[nodiscard]] bool AnyAbilityLights();
	void               NoteWornLight(RE::Actor* a_actor, RE::FormID a_effect);  // main thread: the game's apply event said such an effect reached it
	void               ReadWornLights(RE::Actor* a_actor);                      // main thread: what it wears now, read when it loads
	void               ForgetWornLights();                                      // a game loads, or a new one starts: the marks are the old game's
	// which other mods are installed (the menu offers those) and, for each, the names of our creatures it lights too (the menu's list,
	// empty for none). Any thread: a creature met in play can add a name.
	[[nodiscard]] Anima::Lighters          OthersFound();
	[[nodiscard]] std::vector<std::string> AlsoLitBy(std::size_t a_mod);
	void                                   ApplyEnbShaderLights(const Anima::Settings& a_s);  // main thread: ENB Lights For Effect Shaders' light off our ghost shaders, or back by its switch
	[[nodiscard]] std::size_t              CreatureRowCount();
	[[nodiscard]] std::size_t              FilesRead();

	// ------------------------------------------------------------------ SpellLights.cpp: the spells creatures use, the game's own way
	void                                       InstallStreams();      // data load, after the creatures files: the stream rows handed to StreamRows, the player-update hook when there is one
	void                                       RefreshStreams();      // main thread: the settings moved, a row switched off goes
	void                                       DropStreams();         // a game loads, or a new one starts
	[[nodiscard]] std::array<std::uint64_t, 4> StreamCounts();        // rows and row lights now, then hung since the game started (DevBench)
	[[nodiscard]] bool                         OlderCarrierLoaded();  // an Illuminated below 3.1 or a RELight below 4.1 is loaded (they light the moved rows)
	// StreamRows hooks only beams, flames and cones: a stream row's record of another type (a mod can retype it - the vanilla ice volley is a
	// missile, a cone under ExpertPierce) gets a light of ours on the record instead
	[[nodiscard]] inline bool RowDrawn(const RE::BGSProjectile* a_proj)
	{
		return a_proj && (a_proj->IsBeam() || a_proj->IsFlamethrower() || a_proj->IsCone());
	}

	void                      ReadSpellRecords();                             // data load: the records the spell and burst rows name get a light of ours
	[[nodiscard]] bool        ArtLeftToLightPlacer();                         // Light Placer loaded: it lights the art rows from our own file
	void                      WarnIfNoLightPlacer(std::string_view a_mod);    // data load: one log line on Community Shaders without Light Placer
	void                      ApplySpellRecords(const Anima::Settings& a_s);  // the settings onto them (data load, the menu)
	[[nodiscard]] std::size_t SpellRecordCount();
	// the records whose light slot holds a light of ours now, as "<form id hex>" (a test reads one record by its form id)
	[[nodiscard]] std::vector<std::string> SpellRecordsOurs();
	// a creature's switch covers its spells: any creature switched off now (any thread); the spell lights the switches culled on their casters since the
	// game started: projectiles, explosions, hazards, casting lights, beam row lights (DevBench)
	[[nodiscard]] bool                         AnyCreatureOff();
	[[nodiscard]] std::array<std::uint64_t, 5> SwitchCulls();
	// the trampoline room the spell-light call sites take (SpellLights.cpp): four light-making calls and two updates, 14 bytes each
	inline constexpr std::size_t kSpellSiteBytes = 6 * 14;
	// the AE-only casting art site's share of kSpellSiteBytes
	inline constexpr std::size_t kAeOnlySpellSiteBytes = 14;
	// the builds whose call sites were read at the offsets the code uses (the Signatures rows; plugin framework section 2) - the spell,
	// store, part and impact sites and the floor light fix's, one table: elsewhere they stand down and take no trampoline room. Asked
	// before any id is looked up
	[[nodiscard]] inline bool SitesRead()
	{
		const auto v = REL::Module::get().version();
		return FloorLightMath::SitesRead(v.major(), v.minor(), v.patch());
	}
	// the call that sets a splash's copy up (CreatureLights.cpp InstallImpactCopied), one 5-byte call
	inline constexpr std::size_t kImpactSiteBytes = 14;
	// Store3D's call into its loaded event, which every stored 3D passes (CreatureLights.cpp InstallStoreSite), one 5-byte call
	inline constexpr std::size_t kStoreSiteBytes = 14;
	// set once at data load when that call is hooked: a queued load's body is then noted at its store, on any thread, and the two
	// Load3D hooks note no queued load
	inline std::atomic<bool> gStoreHooked{ false };
	// the three calls that add a worn part's addon nodes (CreatureLights.cpp InstallPartSites), 5-byte calls
	inline constexpr std::size_t kPartSiteBytes = 3 * 14;
	// set once at data load when a Light effect's light call is wrapped - only on the builds whose call was read (SitesRead), and
	// only when the sites go in at all: a spell target or a stream row in the creatures files (SpellLights.cpp). A lit ability's light is
	// then noted as it is made, one look per note; otherwise the few-frame look covers it
	inline std::atomic<bool> gLightSiteHooked{ false };
	// any thread: the game's light call made a light for this reference - a lit ability's on a creature is another mod's (one read when none is)
	void NoteLightMade(RE::TESObjectREFR* a_ref) noexcept;
	// between a save's pre-load and its post-load (SaveLoading): a note that would hold a game object past the old world is not taken
	inline std::atomic<bool> gSaveLoading{ false };
	// any thread: a row names this reference's base and the object route is armed (two reads; the store hook's first test)
	[[nodiscard]] bool ObjectCouldLight(RE::TESObjectREFR* a_ref) noexcept;
	// a placed object's 3D stored, on any thread: the object route notes its id (ObjectLights.cpp)
	void NoteObjectStored(RE::TESObjectREFR* a_ref) noexcept;
	// the row that lights this art object (a row's art= line: a hit art, an enchantment's art); fixed after data load, any thread
	[[nodiscard]] std::optional<std::size_t> ArtRow(const RE::BGSArtObject* a_art);
	[[nodiscard]] bool                       AnyArtRows();
	// the row that lights this impact record (a row's impact= line: an impact's splash); fixed after data load, any thread
	[[nodiscard]] std::optional<std::size_t> ImpactRow(const RE::BGSImpactData* a_impact);
	[[nodiscard]] bool                       AnyImpactRows();
	// the same by the particle's model name (its file name, any case), for a particle that holds no impact record
	[[nodiscard]] std::optional<std::size_t> ImpactRowByModel(const char* a_model);

	// ------------------------------------------------------------------ CreatureLights.cpp: the lights
	void                                               InstallLights();                       // data load: a character's two 3D slots and the game's events
	void                                               DropLights();                          // a game loads, or a new one starts
	void                                               SaveLoading(bool a_loading) noexcept;  // between a save's pre-load and post-load: no note holds a game object
	void                                               LookAround();                          // main thread: light every creature already loaded (after a game loads)
	void                                               ApplyNow(bool a_othersToo = true);     // main thread: the settings onto every creature now (the menu); false while a slider moves: whose light shows cannot change
	[[nodiscard]] std::size_t                          LitCount();
	[[nodiscard]] nlohmann::json                       LitReport();                    // main thread: every creature lit now and its lights (DevBench)
	[[nodiscard]] std::uint32_t                        LitAbilitiesNoted();            // how many applied abilities that carry a light the game's event announced (DevBench)
	[[nodiscard]] std::uint32_t                        LightsHungAgain();              // how many creatures were still lit when a loading screen ended (DevBench)
	[[nodiscard]] std::uint32_t                        CastLightsPutOut();             // how many casting lights a creature left up as its 3D went were put out (DevBench)
	[[nodiscard]] std::uint32_t                        StoresSeen(bool a_mainThread);  // creatures whose stored 3D the store hook saw, per thread (DevBench)
	[[nodiscard]] std::size_t                          ArtLitCount();                  // how many art objects carry a light of ours now (DevBench)
	[[nodiscard]] std::size_t                          ImpactLitCount();               // how many impact particles were judged and not yet ended (DevBench)
	[[nodiscard]] std::pair<std::uint64_t, RE::FormID> ImpactSeen();                   // particles the impact hook looked at, the last one's impact record (DevBench)
	[[nodiscard]] std::vector<std::string>             ImpactModelsSeen();             // the newest model names of particles no row's impact record named (DevBench)
	// main thread: a light of ours dressed from its row, the settings and the player's picked color (the object lights share it)
	void DressRowLight(RE::NiPointLight* a_light, std::size_t a_row, const Anima::Settings& a_s);

	// ------------------------------------------------------------------ ObjectLights.cpp: placed objects an object row names (critters, jars of bugs)
	void                      InstallObjectLights();  // data load, from InstallLights: the base objects the rows name, a reference's two 3D slots
	void                      DropObjectLights();     // a game loads, or a new one starts
	void                      ApplyObjects();         // main thread: the settings onto every object light now (from ApplyNow)
	[[nodiscard]] std::size_t ObjectLitCount();       // how many placed objects carry a light of ours now (DevBench)

	// ------------------------------------------------------------------ Menu.cpp / DevBench.cpp
	void RegisterMenu();
	void ShowTestPage(bool a_open);  // devbench only, never saved: the settings page in a window of its own, for a picture
	void OfferToDevBench();
}
