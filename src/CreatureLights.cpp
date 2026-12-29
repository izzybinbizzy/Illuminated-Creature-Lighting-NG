// Illuminated - Creature Lighting NG - SKSE plugin
// Copyright (C) 2026 izzydoingit
// GPL-3.0-or-later; see LICENSE.txt and the notice at the top of main.cpp.
//
// The lights. Nothing here runs on a clock (rule file 2 rule 19c, the plugin framework section 7). A character's own 3D slots say when
// a creature's 3D loads or goes, the game's events when it dies, casts or leaves combat and when her cell changes; each note reaches
// the main thread as ONE SKSE task per burst, and that task makes or drops the lights and starts their motion. A light's motion belongs to the game: each
// light has a dimmer controller (the game's own class) playing keys we build once, so its flicker, its death fade and a cast's surge
// run with no code of ours and end with the light. Which creatures are lit within the light cap is judged at those events, never
// while she walks inside one cell.
// Where another creature lighting mod lights a creature, ours is the light it gets and the other mod's is put out (its menu switch gives
// the creature back and ours goes off there). A mod's ability that carries a light can reach a creature at any time: the game's apply
// event says so, and what a creature wears is read once when it loads. A loading screen takes our lights out of the scene's lists and
// nothing says so, so a creature still lit when one ends has its lights made again.
//
// CREDIT: a light is made and registered the way ReLight by Truman does it (github.com/TrumanGIT/ReLight, GPL-3.0-or-later,
// used with his permission): LightKit.h CloneLight / Hang. The dimmer is the game's own; its addresses and how a light's fade is
// put on one were read off CommonLibSSE-NG #477 and Baked Goods by ItzIvy05 (MIT / GPL-3.0). The Character::Load3D hook, and hanging
// lights on the body it returns before the game stores it, follow Light Placer's Load3D hook (powerof3, GPL-3.0, with his permission).

#include "Plugin.h"
#include "Po3Tweaks.h"
#include "ShadowCut.h"

#include <utility>

namespace Plugin
{
	namespace
	{
		constexpr const char* kName = "IlluminatedCreatureLightingNGLight";
		constexpr std::size_t kCostSlot = 0;
		// the parts of one event's work, metered apart: the loaded notes and the whole re-pick (a per-actor scope was taken out: it
		// cost two clock reads per actor walked)
		constexpr std::size_t kCostLoaded = 1;
		constexpr std::size_t kCostPick = 2;
		constexpr std::size_t kCostTheirs = 3;

		using Clock = std::chrono::steady_clock;

		struct One
		{
			RE::NiPointer<RE::NiPointLight>        light;
			RE::NiPointer<RE::BSLight>             bs;
			RE::NiPointer<RE::NiInterpController>  dimmer;
			RE::NiPointer<RE::NiFloatInterpolator> loop;  // its flicker, kept to go back to after a cast's surge
			RE::NiPointer<RE::NiFloatInterpolator> cast;  // its surge and flicker, made at its first cast
			RE::NiPointer<RE::NiFloatInterpolator> half;  // its flicker at the search share, made the first time its fight searches
			std::size_t                            row{ 0 };
			float                                  fade{ 0.0f };     // what it shows at rest: the keys are built on this
			bool                                   waits{ false };   // dark until noticed: its ease plays, and its flicker follows at the end
			bool                                   shadow{ false };  // hung as a shadow light
			float                                  from{ 0.0f };     // a death's fade plays on it: the fade it fell from
		};

		struct Lit
		{
			RE::ActorHandle                  actor;
			RE::NiPointer<RE::NiAVObject>    root;
			std::vector<One>                 lights;
			std::uint32_t                    seed{ 0 };
			bool                             dying{ false };
			bool                             loading{ false };  // hung on a body the game has not stored yet
			std::optional<Clock::time_point> castAt;            // for the report only: no motion reads it
			float                            notice{ 1.0f };    // dark until noticed: the share of its lights its fight gives now
		};

		std::unordered_map<RE::FormID, Lit> gLit;  // main thread only

		// THE GLOW'S SHADOW. A creature glows over its whole body, so nothing of it stands between its light and the ground: its own body is
		// left out of that light's shadow (ShadowCut.h) and what stands around it casts. Where a shader mod gives many lights a shadow, each
		// creature's glow is a shadow light. Elsewhere the game draws four in all and leaves one past them dark, so one creature, the nearest
		// her, gets a second light at the same place that casts (the caster), and its plain light shows whenever the game drew no shadow for
		// that one: the engine's own calls on it say which (UpdateCamera asks whether it is in view, Accumulate comes only when it is drawn).
		// Those calls come on the main thread (Signatures 107137), our tasks may run beside them on a job thread (39092): only a task changes
		// which light it is, and each side holds gCasterLock while it touches the caster - never over a call into the game's scene
		struct Caster
		{
			RE::FormID                      id{ 0 };
			RE::NiPointer<RE::NiPointLight> plain;
			RE::NiPointer<RE::NiPointLight> light;
			Clock::time_point               drawn{};
			bool                            taken{ false };  // drawn, its maps not handed back yet
			int                             looks{ 0 };
		};
		std::mutex                          gCasterLock;
		Caster                              gCaster;
		std::atomic<const RE::BSLight*>     gCasterLight{ nullptr };
		constexpr float                     kCasterReach = 3000.0f;  // farther from her than this a creature's shadows are past seeing
		constexpr float                     kCasterNearer = 1.5f;    // another creature takes the caster when this much nearer
		constexpr int                       kCasterLooks = 30;       // how many of the caster's own frames between two such looks
		constexpr std::chrono::milliseconds kCasterDark{ 100 };      // not drawn for this long: its plain light shows

		// gCasterLock is held by the caller
		void ShowPlain(bool a_show)
		{
			if (gCaster.plain && gCaster.plain->GetAppCulled() == a_show) {
				gCaster.plain->SetAppCulled(!a_show);
			}
		}

		// the caster's light is leaving the scene: its creature's plain light is the one that shows again
		void ForgetCaster()
		{
			Caster           gone;  // let go after the lock
			std::scoped_lock l{ gCasterLock };
			ShowPlain(true);
			gCasterLight.store(nullptr, std::memory_order_relaxed);
			std::swap(gone, gCaster);
		}
		std::atomic<std::size_t> gLitCount{ 0 };
		// how many applied abilities that carry a light the event noted (the game check: does it announce a script's AddSpell); a sink writes it
		std::atomic<std::uint32_t> gLitAbilitiesNoted{ 0 };
		// how many creatures were still lit when a loading screen ended (the game check: does any keep its body through one); main thread only
		std::atomic<std::uint32_t> gHungAgain{ 0 };
		// how many casting lights a creature left up as its 3D went were put out (the game check for his 580); main thread only
		std::atomic<std::uint32_t> gCastLightsOut{ 0 };
		// creatures a row could light whose stored 3D Store3D's event call saw: [0] on the main thread, [1] on another (DevBench)
		std::array<std::atomic<std::uint32_t>, 2> gStoresSeen{};

		// dark until noticed: an ease that waits for its hand-over is looked at once a frame for the longest ease and two seconds more of
		// game time (unpaused frames' own seconds, whatever the frame rate) - a light nothing updates never runs its keys out
		[[nodiscard]] float HandOverSeconds() noexcept
		{
			return (std::max)(Anima::gTuning.noticeUpSeconds, Anima::gTuning.noticeDownSeconds) + 2.0f;
		}
		float             gHandOverRan{ 0.0f };  // main thread only: the seconds the looks have run since the last ease began
		std::atomic<bool> gHandOverQueued{ false };

		// a light of ours on an art object a row names (a hit art, an enchantment's art: no light record to point), on the node the art
		// attaches to, keyed by its effect's id - the effect itself is never kept (the plugin framework section 2); main thread only
		struct ArtOne
		{
			std::uint32_t                   effect{ 0 };
			RE::NiPointer<RE::NiPointLight> light;
			RE::NiPointer<RE::BSLight>      bs;
		};
		std::vector<ArtOne> gArtLit;
		// any thread: an art light is up or one is noted and not hung yet, so an art effect's end is noted; written under gNoted.lock
		std::atomic<bool> gArtArmed{ false };
		// the art-start hook also notes art on creatures for another mod's light (only when such a mod is installed)
		bool gWatchTheirArt{ false };

		// a light of ours on an impact's splash (an impact record names no light), under its particle's 3D, keyed by the particle, read
		// through the key only under gImpactLock while the entry stands. Judged once, at the game's call that sets its finished copy up; its
		// end (Detach, or a free with no Detach) takes the entry out and hands the light to the main-thread task
		struct ImpactOne
		{
			RE::NiPointer<RE::NiPointLight> light;
			RE::NiPointer<RE::BSLight>      bs;
			std::size_t                     row{ 0 };    // its row, kept so a settings change re-dresses or re-hangs it
			std::uint64_t                   claim{ 0 };  // which claim of this particle's address it is: a note of an earlier particle there is dropped
		};
		// a claimed particle whose light is hung later (its update ran off the main thread, or a settings change re-hangs it)
		struct ImpactHang
		{
			const RE::BSTempEffectParticle* particle{ nullptr };
			std::size_t                     row{ 0 };
			std::uint64_t                   claim{ 0 };
		};
		std::mutex                                                     gImpactLock;
		std::unordered_map<const RE::BSTempEffectParticle*, ImpactOne> gImpactLit;  // under gImpactLock; no light = judged, nothing hung
		std::atomic<std::size_t>                                       gImpactCount{ 0 };
		std::atomic<std::uint64_t>                                     gImpactClaims{ 0 };
		// the main thread, recorded at install (data load runs on it): a particle updated anywhere else has its light hung by the task
		std::uint32_t              gMainThread{ 0 };
		std::atomic<std::uint64_t> gImpactSeen{ 0 };        // splashes whose copy the game set up while an impact row exists
		std::atomic<RE::FormID>    gImpactLastRecord{ 0 };  // the impact record of the last one (0 = the particle held none)
		std::mutex                 gImpactModelsLock;
		std::vector<std::string>   gImpactModels;  // the newest model names of particles no row's impact record named (DevBench)

		// what a splash that stayed dark really wore: devbench lists these names
		void NoteImpactModel(std::string_view a_name)
		{
			std::scoped_lock l{ gImpactModelsLock };
			if (std::ranges::find(gImpactModels, a_name) != gImpactModels.end()) {
				return;
			}
			if (gImpactModels.size() >= 16) {
				gImpactModels.erase(gImpactModels.begin());
			}
			gImpactModels.emplace_back(a_name);
		}

		void TakeImpact(ImpactOne& a_one, RE::ShadowSceneNode* a_scene)
		{
			LightKit::TakeOff(a_scene, a_one.bs);
			if (a_one.light && a_one.light->parent) {
				a_one.light->parent->DetachChild(a_one.light.get());
			}
			a_one = {};
		}

		// lit creatures at once (the Advanced Settings file): Light Limit Fix's budget, linear or inverse square alike
		[[nodiscard]] std::size_t Cap() { return LightLimitFix() ? Anima::gTuning.litShaders : Anima::gTuning.litPlain; }

		// any thread: no light of ours in the scene as of the last task
		[[nodiscard]] bool NothingLit() noexcept { return gLitCount.load(std::memory_order_relaxed) == 0; }

		// ---------------------------------------------------------------- the game's dimmer controller (not in our pin of CommonLib)
		[[nodiscard]] RE::NiInterpController* NewDimmer()
		{
			using F = RE::NiInterpController* (*)();
			static REL::Relocation<F> make{ RELOCATION_ID(72049, 73695) };
			return make();
		}

		[[nodiscard]] RE::NiFloatInterpolator* NewInterpolator()
		{
			using F = RE::NiFloatInterpolator* (*)();
			static REL::Relocation<F> make{ RELOCATION_ID(71088, 72686) };
			return make();
		}

		[[nodiscard]] RE::NiFloatData* NewFloatData()
		{
			using F = RE::NiFloatData* (*)();
			static REL::Relocation<F> make{ RELOCATION_ID(71069, 72667) };
			return make();
		}

		[[nodiscard]] RE::NiFloatKey* NewLinearKeys(std::uint32_t a_count)
		{
			using F = RE::NiFloatKey* (*)(std::uint32_t);
			static REL::Relocation<F> make{ RELOCATION_ID(72540, 74222) };
			return make(a_count);
		}

		void ReplaceKeys(RE::NiFloatData* a_data, RE::NiFloatKey* a_keys, std::uint32_t a_count)
		{
			using F = void (*)(RE::NiFloatData*, RE::NiFloatKey*, std::uint32_t, RE::NiAnimationKey::KeyType);
			static REL::Relocation<F> replace{ RELOCATION_ID(71071, 72669) };
			replace(a_data, a_keys, a_count, RE::NiAnimationKey::KeyType::kLink);
		}

		// the dimmer's five ids are in the VR Address Library only from 0.295.0, and a missing id stops the game at its first use -
		// so with an older one no keys are made and each light holds its fade
		[[nodiscard]] bool DimmerReady()
		{
#ifdef ENABLE_SKYRIM_VR
			static const bool ready = [] {
				const bool ok = REL::IDDB::get().IsVRAddressLibraryAtLeastVersion("0.295.0");
				if (!ok) {
					SKSE::log::warn("VR Address Library older than 0.295.0: creature lights hold steady (no flicker, death fade or surge) until it is updated");
				}
				return ok;
			}();
			return ready;
#else
			return true;
#endif
		}

		// keys the game can play; empty when it would not make them (the light then simply holds its fade)
		[[nodiscard]] RE::NiPointer<RE::NiFloatInterpolator> MakeKeys(const std::vector<Anima::Key>& a_keys)
		{
			if (!DimmerReady()) {
				return {};
			}
			RE::NiPointer<RE::NiFloatInterpolator> interpolator(NewInterpolator());
			const RE::NiPointer<RE::NiFloatData>   data(NewFloatData());
			if (!interpolator || !data || a_keys.size() < 2) {
				return {};
			}
			const auto count = static_cast<std::uint32_t>(a_keys.size());
			auto*      keys = NewLinearKeys(count);
			if (!keys) {
				return {};
			}
			for (std::uint32_t i = 0; i < count; ++i) {
				keys[i].SetTime(a_keys[i].time);
				keys[i].SetValue(a_keys[i].value);
			}
			ReplaceKeys(data.get(), keys, count);
			interpolator->floatData = data;
			return interpolator;
		}

		// these keys on this light's dimmer from a_at seconds into them, made the first time; the game runs it from here on. Any keys played
		// end the wait for an ease's hand-over: the caller that wants one sets it after
		void Play(One& a_one, const RE::NiPointer<RE::NiFloatInterpolator>& a_keys, float a_seconds, bool a_loop, float a_at = 0.0f)
		{
			a_one.waits = false;
			if (!a_keys || !a_one.light) {
				return;
			}
			if (!a_one.dimmer) {
				a_one.dimmer.reset(NewDimmer());
				if (!a_one.dimmer) {
					return;
				}
				using Flag = RE::NiAVObject::Flag;
				a_one.light->GetFlags().set(Flag::kSelectiveUpdate, Flag::kSelectiveUpdateController);
				a_one.dimmer->SetTarget(a_one.light.get());
			}
			using Time = RE::NiTimeController::Flag;
			a_keys->lastIndex = 0;
			a_one.dimmer->SetInterpolator(a_keys.get(), 0);
			a_one.dimmer->flags.reset(Time::kCycleType_Mask);
			a_one.dimmer->flags.set(Time::kAnimType_AppInit, Time::kComputeScaledTime, a_loop ? Time::kCycleType_Loop : Time::kCycleType_Clamp);
			a_one.dimmer->frequency = 1.0f;
			a_one.dimmer->phase = a_at;
			a_one.dimmer->loKeyTime = 0.0f;
			a_one.dimmer->hiKeyTime = a_seconds;
			a_one.dimmer->Start(0.0f);
		}

		// how far into its keys a light's dimmer is, by the game's own count (Signatures 70824): a paused game moves neither
		[[nodiscard]] float RanFor(const One& a_one)
		{
			const auto* dimmer = a_one.dimmer.get();
			return !dimmer ? 0.0f : dimmer->phase + (dimmer->lastTime == Anima::kNotRunYet ? 0.0f : dimmer->weightedLastTime);
		}

		// its keys, played once, have come to their end (no dimmer: none play)
		[[nodiscard]] bool KeysOver(const One& a_one)
		{
			return !a_one.dimmer || Anima::KeysRunOut(a_one.dimmer->lastTime, RanFor(a_one), a_one.dimmer->hiKeyTime);
		}

		// keys a second light plays beside the first: each interpolator keeps its own place in them
		[[nodiscard]] RE::NiPointer<RE::NiFloatInterpolator> SameKeys(const RE::NiFloatInterpolator* a_keys)
		{
			RE::NiPointer<RE::NiFloatInterpolator> same(a_keys && a_keys->floatData ? NewInterpolator() : nullptr);
			if (same) {
				same->floatData = a_keys->floatData;
			}
			return same;
		}

		// a light plays what another of the same row plays now, from the same point: its flicker, or an ease or a surge under way
		void PlayAlong(One& a_one, const One& a_with)
		{
			a_one.loop = SameKeys(a_with.loop.get());
			if (!a_with.dimmer) {
				return;
			}
			const auto* keys = static_cast<const RE::NiFloatInterpolator*>(a_with.dimmer->GetInterpolator());  // Play put it there
			Play(a_one, SameKeys(keys), a_with.dimmer->hiKeyTime, !a_with.dimmer->flags.any(RE::NiTimeController::Flag::kCycleType_Clamp), RanFor(a_with));
			a_one.waits = a_with.waits;
		}

		[[nodiscard]] Pulse::Kind ShapeOf(const Anima::Row& a_row, const Anima::Settings& a_s)
		{
			return Anima::Flickers(a_s) ? Anima::PulseOf(a_row.element) : Pulse::Kind::kNone;
		}

		// ---------------------------------------------------------------- the lights
		void Drop(Lit& a_lit, RE::ShadowSceneNode* a_scene)
		{
			for (auto& one : a_lit.lights) {
				if (gCaster.light && one.light == gCaster.light) {
					ForgetCaster();
				}
				// one.bs is the BSLight the scene made for one.light (Promote converts that same object), so TakeOff removes our own light
				LightKit::TakeOff(a_scene, one.bs);
				if (one.light && one.light->parent) {
					one.light->parent->DetachChild(one.light.get());
				}
			}
			a_lit = {};
		}

		void TakeArt(ArtOne& a_one, RE::ShadowSceneNode* a_scene)
		{
			LightKit::TakeOff(a_scene, a_one.bs);
			if (a_one.light && a_one.light->parent) {
				a_one.light->parent->DetachChild(a_one.light.get());
			}
			a_one = {};
		}

		void DropArt()
		{
			auto* scene = LightKit::Scene();
			for (auto& one : gArtLit) {
				TakeArt(one, scene);
			}
			gArtLit.clear();
		}

		// the creatures' lights and the art lights; the splashes' keep their entries (a settings change re-dresses them, RedressImpacts)
		void DropCreatures()
		{
			auto* scene = LightKit::Scene();
			for (auto& [id, lit] : gLit) {
				Drop(lit, scene);
			}
			gLit.clear();
			gLitCount = 0;
			DropArt();
		}

		void DropAll()
		{
			DropCreatures();
			auto*            scene = LightKit::Scene();
			std::scoped_lock l{ gImpactLock };
			for (auto& [particle, one] : gImpactLit) {
				TakeImpact(one, scene);
			}
			gImpactLit.clear();
			gImpactCount = 0;
		}

		// the light's fields from the strength and reach (Illuminated's way: inverse-square words on Community Shaders, else a plain
		// light whose radius carries the reach, with a tenth of its color as ambient - RE::Light's rule)
		void Dress(RE::NiPointLight* a_light, const Anima::Row& a_row, float a_strength, const Anima::Settings& a_s, const std::optional<std::array<float, 3>>& a_picked)
		{
			auto&             data = a_light->GetLightRuntimeData();
			const RE::NiColor color = a_picked ? RE::NiColor{ (*a_picked)[0], (*a_picked)[1], (*a_picked)[2] } : RE::NiColor{ a_row.rgb[0] / 255.0f, a_row.rgb[1] / 255.0f, a_row.rgb[2] / 255.0f };
			const float       reach = a_row.reach * static_cast<float>(a_s.reach) / 100.0f;
			const float       strength = (std::max)(a_strength, 0.0f);
			data.diffuse = color;
			if (InverseSquare()) {
				data.fade = strength;
				if (data.radius.x != reach) {
					data.radius = { reach, reach, LightKit::kLightSize };
					a_light->SetLightAttenuation(reach);
				}
				LightKit::Isl::SetOwn(a_light);
				LightKit::Isl::SetCutoff(a_light, LightKit::CutoffFor((std::max)(strength, 0.001f), reach));
			} else {
				const auto plain = LightKit::PlainAt(strength, reach, reach);
				data.fade = plain.fade;
				if (data.radius.x != plain.radius) {
					data.radius = { plain.radius, plain.radius, LightKit::kLightSize };
					a_light->SetLightAttenuation(plain.radius);
				}
				// under Community Shaders with no inverse-square shader, Light Limit Fix reads these words as flags: its own linear words, no ambient
				if (LightLimitFix()) {
					LightKit::Isl::SetOwnLinear(a_light);
				} else {
					data.ambient = LightKit::Tenth(color);
				}
			}
		}

		// a glow hangs as a shadow light where the shader mod gives many lights a shadow
		[[nodiscard]] bool CastsItself(const Anima::Row& a_row, const Anima::Settings& a_s)
		{
			return a_s.shadows && ShadowSystem() && a_row.kind == Anima::Kind::kGlow;
		}

		// the bone a row's light hangs on: the first of its nodes the creature's skeleton has, nullptr when it has none of them
		[[nodiscard]] RE::NiNode* BoneFor(RE::NiAVObject* a_root, const Anima::Row& a_row)
		{
			for (const auto& name : a_row.nodes) {
				if (auto* found = a_root->GetObjectByName(name.c_str()); found && found->AsNode()) {
					return found->AsNode();
				}
			}
			return nullptr;
		}

		// the art effects whose art a row names, each with the node its art attaches to: a_effects names which (empty with a_all: every one,
		// after a load, a loading screen or a settings change). Read under the game's lock for its list, lit after it is let go
		void LightArt(const std::vector<std::uint32_t>& a_effects, bool a_all)
		{
			auto* lists = RE::ProcessLists::GetSingleton();
			auto* scene = LightKit::Scene();
			if (!lists || !scene || !AnyArtRows()) {
				return;
			}
			const auto s = SettingsNow();
			struct Found
			{
				std::uint32_t                 effect{ 0 };
				std::size_t                   row{ 0 };
				RE::NiPointer<RE::NiAVObject> root;
			};
			std::vector<Found> found;
			lists->ForEachModelEffect([&](RE::ModelReferenceEffect* a_effect) {
				if (!a_effect) {
					return RE::BSContainer::ForEachResult::kContinue;
				}
				const auto row = a_effect->finished ? std::nullopt : ArtRow(a_effect->artObject);
				const auto id = a_effect->effectID;
				const bool wanted = a_all || std::ranges::find(a_effects, id) != a_effects.end();
				if (row && wanted && RowShows(*row, s) && std::ranges::none_of(gArtLit, [id](const ArtOne& a_one) { return a_one.effect == id; })) {
					found.push_back({ id, *row, RE::NiPointer<RE::NiAVObject>(a_effect->GetAttachRoot()) });
				}
				return RE::BSContainer::ForEachResult::kContinue;
			});
			for (const auto& [id, i, root] : found) {
				auto* node = root ? root->AsNode() : nullptr;
				auto* light = node ? LightKit::CloneLight() : nullptr;
				if (!light) {
					continue;
				}
				const auto& row = Rows()[i];
				light->name = kName;
				light->local.translate = { row.points.front().x, row.points.front().y, row.points.front().z };
				light->GetLightRuntimeData().radius.x = -1.0f;  // the clone's own may equal ours: Dress attenuates it at once
				Dress(light, row, RowStrength(row, s), s, std::nullopt);
				RE::NiPointer<RE::BSLight> bs(LightKit::Hang(node, light, scene, 1.0f, true));
				if (bs) {
					gArtLit.push_back({ id, RE::NiPointer<RE::NiPointLight>(light), bs });
				}
			}
		}

		// any thread: the particle is judged once - an entry with its row claims it, and its end (Detach, a free) clears the entry
		[[nodiscard]] std::optional<std::uint64_t> ClaimImpact(const RE::BSTempEffectParticle* a_particle, std::size_t a_row)
		{
			const auto       claim = gImpactClaims.fetch_add(1, std::memory_order_relaxed) + 1;
			std::scoped_lock l{ gImpactLock };
			const bool       claimed = gImpactLit.try_emplace(a_particle, ImpactOne{ {}, {}, a_row, claim }).second;
			gImpactCount = gImpactLit.size();
			return claimed ? std::optional<std::uint64_t>(claim) : std::nullopt;
		}

		// main thread: one light of its row on a claimed particle still in the world; a particle that ended meanwhile (its entry cleared, or its
		// copy no longer in the scene) gets none, and one that ends while the light is made has it taken off at once
		void HangImpact(const RE::BSTempEffectParticle* a_particle, std::size_t a_row, std::uint64_t a_claim)
		{
			// the copy is read under the lock its end takes the entry out under: the detach and the free clear the entry before the game lets go
			// of the copy, so a copy read here is held by us from then on, or never read. Only this claim's entry counts: an ended particle's
			// address can be a new particle's by the time its note is read
			RE::NiPointer<RE::NiAVObject> object;
			{
				std::scoped_lock l{ gImpactLock };
				if (const auto it = gImpactLit.find(a_particle); it == gImpactLit.end() || it->second.claim != a_claim) {
					return;
				}
				object = a_particle->particleObject;
			}
			const auto s = SettingsNow();
			auto*      node = object && object->parent ? object->AsNode() : nullptr;
			auto*      scene = LightKit::Scene();
			ImpactOne  one;
			one.row = a_row;
			auto* light = node && scene && RowShows(a_row, s) ? LightKit::CloneLight() : nullptr;
			if (light) {
				const auto& row = Rows()[a_row];
				light->name = kName;
				light->local.translate = { row.points.front().x, row.points.front().y, row.points.front().z };
				light->GetLightRuntimeData().radius.x = -1.0f;  // the clone's own may equal ours: Dress attenuates it at once
				Dress(light, row, RowStrength(row, s), s, std::nullopt);
				RE::NiPointer<RE::BSLight> bs(LightKit::Hang(node, light, scene, 1.0f, true));
				if (bs) {
					one = { RE::NiPointer<RE::NiPointLight>(light), bs, a_row, a_claim };
				}
			}
			if (!one.bs) {
				return;
			}
			{
				std::scoped_lock l{ gImpactLock };
				if (const auto it = gImpactLit.find(a_particle); it != gImpactLit.end() && it->second.claim == a_claim) {
					// two hang tasks for one particle (a settings change re-hung it between them): one tracked light, never two
					TakeImpact(it->second, scene);
					it->second = std::move(one);
					return;
				}
			}
			TakeImpact(one, scene);
		}

		// main thread, a settings change: each splash still in the world is judged again - its light re-dressed in place, taken off when its
		// row no longer shows, or hung when its row shows now and it had none (the game sets each splash's copy up only once)
		void RedressImpacts(const Anima::Settings& a_s)
		{
			auto*                   scene = LightKit::Scene();
			std::vector<ImpactHang> hang;
			{
				std::scoped_lock l{ gImpactLock };
				for (auto& [particle, one] : gImpactLit) {
					const bool shows = one.row < Rows().size() && RowShows(one.row, a_s);
					if (one.light && shows) {
						Dress(one.light.get(), Rows()[one.row], RowStrength(Rows()[one.row], a_s), a_s, std::nullopt);
					} else if (one.light) {
						const auto row = one.row;
						const auto claim = one.claim;
						TakeImpact(one, scene);
						one.row = row;
						one.claim = claim;
					} else if (shows) {
						hang.push_back({ particle, one.row, one.claim });
					}
				}
			}
			// HangImpact reads each particle only under the lock, and only while its entry stands
			for (const auto& h : hang) {
				HangImpact(h.particle, h.row, h.claim);
			}
		}

		void ArtGone(const std::vector<std::uint32_t>& a_effects)
		{
			auto* scene = LightKit::Scene();
			std::erase_if(gArtLit, [&](ArtOne& a_one) {
				if (std::ranges::find(a_effects, a_one.effect) == a_effects.end()) {
					return false;
				}
				TakeArt(a_one, scene);
				return true;
			});
		}

		// creatures that got up from their furniture and have not lain down again (main thread): no longer judged asleep
		std::unordered_set<RE::FormID> gWoken;

		// an undead asleep in its furniture (a draugr in its coffin or on its slab) shows no light until it gets up - the game's own eye glow
		// does the same: DraugrFXScript plays none while the draugr sleeps and plays it at OnGetUp, the furniture's exit event. Lying down
		// counts already, as the furniture's enter event comes before the sleep state reads sleeping
		[[nodiscard]] bool AsleepUndead(RE::Actor* a_actor)
		{
			// ActorTypeUndead, Skyrim.esm: the keyword the game's eye glow effect asks for
			static auto* const undead = RE::TESForm::LookupByID<RE::BGSKeyword>(0x013796);
			using Seat = RE::SIT_SLEEP_STATE;
			const auto state = a_actor->AsActorState()->GetSitSleepState();
			const bool lying = state == Seat::kWantToSleep || state == Seat::kWaitingForSleepAnim || state == Seat::kIsSleeping;
			return undead && lying && !gWoken.contains(a_actor->GetFormID()) && a_actor->HasKeyword(undead);
		}

		// is a creature with these rows kept lit all the time in the menu (by the creature names its rows carry)
		[[nodiscard]] bool KeptLit(const std::vector<std::size_t>& a_rows, const Anima::Settings& a_s)
		{
			if (!a_s.alwaysLit) {
				return false;
			}
			std::vector<std::string_view> names;
			for (const auto i : a_rows) {
				if (i < Rows().size()) {
					names.emplace_back(Rows()[i].creature);
				}
			}
			return Anima::AnyAlwaysLit(names, a_s);
		}

		[[nodiscard]] bool KeptLit(const Lit& a_lit, const Anima::Settings& a_s)
		{
			if (!a_s.alwaysLit) {
				return false;
			}
			std::vector<std::size_t> rows;
			for (const auto& one : a_lit.lights) {
				rows.push_back(one.row);
			}
			return KeptLit(rows, a_s);
		}

		// the rows of this creature to light now: those the settings show, on remains only those that keep an ember, none on an undead
		// asleep in its furniture unless the menu keeps it lit, and none where its switch has given it back to another mod
		[[nodiscard]] std::vector<std::size_t> WantedRows(RE::Actor* a_actor, const Anima::Settings& a_s)
		{
			const bool dead = a_actor->IsDead();
			if (!dead && AsleepUndead(a_actor) && !KeptLit(RowsOf(a_actor), a_s)) {
				return {};
			}
			auto rows = RowsOf(a_actor);
			std::erase_if(rows, [&](std::size_t a_i) {
				return !RowShows(a_i, a_s) || (dead && !Rows()[a_i].ember);
			});
			if (!rows.empty() && GivenToThem(a_actor, a_s)) {
				rows.clear();
			}
			return rows;
		}

		void ApplyNotice(Lit& a_lit, float a_share, const Anima::Settings& a_s, bool a_snap);

		// the game's own three-state combat value, as Actor::GetCombatState (1.6.1170 id 38556, the Signatures sheet) works it out: out of
		// combat, searching (its combat group's search state above 0) or in combat - read through the same two calls it makes
		[[nodiscard]] int CombatStateOf(RE::Actor* a_actor)
		{
			if (!a_actor->IsInCombat()) {
				return Anima::StartState(false, false);
			}
			const auto* group = a_actor->GetCombatGroup();
			return Anima::StartState(true, group && group->searchState > 0);
		}

		// her own summons and followers have nothing to notice: dark until noticed is for the creatures she meets, so these stay lit
		[[nodiscard]] bool OnHerSide(const RE::Actor* a_actor)
		{
			if (!a_actor) {
				return false;
			}
			// a summon counts only when she commands it: an enemy mage's atronach is a creature she meets
			const auto commander = a_actor->IsCommandedActor() ? a_actor->GetCommandingActor() : RE::NiPointer<RE::Actor>();
			return (commander && commander.get() == RE::PlayerCharacter::GetSingleton()) || a_actor->IsPlayerTeammate();
		}

		// lights this creature when a row names it and the settings show it; drops its lights when not. a_loading: the body its load
		// just returned, which a queued load hands over before the game stores it
		void Consider(RE::Actor* a_actor, const Anima::Settings& a_s, RE::NiAVObject* a_loading = nullptr)
		{
			if (!a_actor) {
				return;
			}
			auto*      scene = LightKit::Scene();
			const auto id = a_actor->GetFormID();
			auto*      stored = a_actor->Is3DLoaded() ? a_actor->Get3D() : nullptr;
			auto*      root = stored ? stored : a_loading;
			auto       it = gLit.find(id);
			if (!root && it != gLit.end() && it->second.loading) {
				return;  // nothing to judge until the game stores the body it is lit on
			}
			if (it != gLit.end() && it->second.root.get() == root && a_actor->IsDead()) {
				return;  // its death fade or ember runs by itself; Pick lets it go
			}
			const auto rowIds = root ? WantedRows(a_actor, a_s) : std::vector<std::size_t>{};
			if (rowIds.empty() || !scene) {
				if (it != gLit.end()) {
					Drop(it->second, scene);
					gLit.erase(it);
				}
				return;
			}
			if (it != gLit.end() && it->second.root.get() == root && !it->second.dying) {
				return;  // already lit on this body
			}
			if (it != gLit.end()) {
				Drop(it->second, scene);
				gLit.erase(it);
			}
			if (gLit.size() >= Cap()) {
				return;  // the next event's Pick swaps in a nearer creature for the farthest
			}
			Lit lit;
			lit.actor = RE::ActorHandle(a_actor);
			lit.root.reset(root);
			lit.seed = id * 2654435761u;
			lit.dying = a_actor->IsDead();
			lit.loading = stored == nullptr;
			for (const auto i : rowIds) {
				const auto& row = Rows()[i];
				auto*       bone = BoneFor(root, row);
				auto*       node = bone ? bone : root->AsNode();
				float       strength = RowStrength(row, a_s);
				if (lit.dying) {
					// dead before we saw it: only an ember is left
					strength *= Anima::DeathShare(Anima::gTuning.deathFadeSeconds, a_s.deathFade, row.ember);
				}
				for (const auto& p : Anima::SpotsOn(row, bone != nullptr)) {
					auto* light = node ? LightKit::CloneLight() : nullptr;
					if (!light) {
						continue;
					}
					const RE::NiPointer<RE::NiPointLight> hold(light);  // a refused shadow light is let go by Hang; the plain one after it is the same light
					light->name = kName;
					light->local.translate = { p.x, p.y, p.z };
					light->GetLightRuntimeData().radius.x = -1.0f;  // the clone's own may equal ours: Dress attenuates it at once
					Dress(light, row, strength, a_s, PickedColor(i));
					// not portal strict: a creature's glow goes through doorways with it. A scene that refuses the shadow light still takes the
					// plain one
					bool                       shadow = CastsItself(row, a_s);
					RE::NiPointer<RE::BSLight> bs(LightKit::Hang(node, light, scene, 1.0f, false, shadow));
					if (!bs && shadow) {
						shadow = false;
						bs.reset(LightKit::Hang(node, light, scene, 1.0f, false));
					}
					if (!bs) {
						continue;
					}
					One one{ RE::NiPointer<RE::NiPointLight>(light), bs, {}, {}, {}, {}, i, light->GetLightRuntimeData().fade, false, shadow, 0.0f };
					if (const auto shape = ShapeOf(row, a_s); !lit.dying && shape != Pulse::Kind::kNone) {
						one.loop = MakeKeys(Anima::FadeKeys(one.fade, shape, lit.seed, Anima::kLoopSeconds, false));
						Play(one, one.loop, Anima::kLoopSeconds, true);
					}
					lit.lights.push_back(std::move(one));
				}
			}
			if (lit.lights.empty()) {
				return;
			}
			auto& placed = gLit.emplace(id, std::move(lit)).first->second;
			// dark until noticed: its lights start at the share its fight gives now - dark when calm, part way while it searches (a creature
			// already searching when a save loads included: the game's own value, not the last event)
			if (a_s.noticed && !placed.dying && !OnHerSide(a_actor) && !KeptLit(placed, a_s)) {
				if (const float share = Anima::NoticeShare(CombatStateOf(a_actor)); share < 1.0f) {
					ApplyNotice(placed, share, a_s, true);
				}
			}
		}

		// the light of a lit creature a caster would stand beside: its first body glow, none while it dies or waits dark to be noticed
		[[nodiscard]] const One* GlowOf(const Lit& a_lit)
		{
			if (a_lit.dying || a_lit.loading || a_lit.notice < 1.0f) {
				return nullptr;
			}
			for (const auto& one : a_lit.lights) {
				if (one.light && one.light->parent && one.light != gCaster.light && Rows()[one.row].kind == Anima::Kind::kGlow) {
					return &one;
				}
			}
			return nullptr;
		}

		// how far a lit creature stands from her; past the caster's reach when it has nothing to cast with
		[[nodiscard]] float CasterDistance(const Lit& a_lit, const RE::NiPoint3& a_her)
		{
			const auto* glow = GlowOf(a_lit);
			return glow ? glow->light->world.translate.GetDistance(a_her) : std::numeric_limits<float>::max();
		}

		void EndCaster()
		{
			const auto it = gLit.find(gCaster.id);
			const auto light = gCaster.light;
			if (it != gLit.end() && light) {
				std::erase_if(it->second.lights, [&](One& a_one) {
					if (a_one.light != light) {
						return false;
					}
					LightKit::TakeOff(LightKit::Scene(), a_one.bs);
					if (light->parent) {
						light->parent->DetachChild(light.get());
					}
					return true;
				});
			}
			ForgetCaster();
		}

		// the nearest glowing creature takes the caster: after every burst of notes, a settings change and a loading screen, and when the one
		// that has it sees another clearly nearer (CasterStep). Its light is one more of that creature's lights, so its flicker, surge and
		// death run on it as on the plain one
		void PickCaster(const Anima::Settings& a_s)
		{
			auto*      player = RE::PlayerCharacter::GetSingleton();
			auto*      scene = LightKit::Scene();
			RE::FormID best = 0;
			float      nearest = kCasterReach;
			// none on VR: the step that hides the plain light beside the caster is not there (InstallLights), so both would shine
			const bool wanted = a_s.shadows && !ShadowSystem() && !REL::Module::IsVR() && player && scene;
			if (wanted) {
				const auto her = player->GetPosition();
				for (const auto& [id, lit] : gLit) {
					const float real = CasterDistance(lit, her);
					if (real >= kCasterReach) {
						continue;  // past the reach, the one that has it too
					}
					// the one that has it keeps it until another is clearly nearer
					const float away = real / (id == gCaster.id ? kCasterNearer : 1.0f);
					if (away < nearest) {
						nearest = away;
						best = id;
					}
				}
			}
			if (best == gCaster.id) {
				return;
			}
			EndCaster();
			const auto it = gLit.find(best);
			if (best == 0 || it == gLit.end()) {
				return;
			}
			auto&       lit = it->second;
			const auto* glow = GlowOf(lit);
			auto*       light = glow ? LightKit::CloneLight() : nullptr;
			if (!light) {
				return;
			}
			const auto  row = glow->row;
			const auto  plain = glow->light;
			const auto& r = Rows()[row];
			light->name = kName;
			light->local = plain->local;
			light->GetLightRuntimeData().radius.x = -1.0f;  // the clone's own may equal ours: Dress attenuates it at once
			Dress(light, r, RowStrength(r, a_s), a_s, PickedColor(row));
			RE::NiPointer<RE::BSLight> bs(LightKit::Hang(plain->parent, light, scene, 1.0f, false, true));
			if (!bs) {
				return;
			}
			One one{ RE::NiPointer<RE::NiPointLight>(light), bs, {}, {}, {}, {}, row, light->GetLightRuntimeData().fade, false, true, 0.0f };
			// the glow it stands in for may be in the middle of an ease or a surge: the caster goes on from there with it. An ease that waits
			// for its hand-over has the glow's look running already (LookAtEases), which finds this one too
			light->GetLightRuntimeData().fade = plain->GetLightRuntimeData().fade;
			PlayAlong(one, *glow);
			{
				std::scoped_lock l{ gCasterLock };
				gCaster = { .id = best, .plain = plain, .light = one.light, .drawn = Clock::now(), .looks = 0 };
				gCasterLight.store(bs.get(), std::memory_order_relaxed);
			}
			lit.lights.push_back(std::move(one));
		}

		// a dying creature's lights have run out (no ember): nothing left to show
		[[nodiscard]] bool RunOut(const Lit& a_lit)
		{
			return a_lit.dying && std::ranges::all_of(a_lit.lights, [](const One& a_one) {
				return !a_one.light || a_one.light->GetLightRuntimeData().fade <= 0.001f;
			});
		}

		// the characters whose 3D just came, each with the body a queued load handed over (none when the game has stored it)
		using Arrivals = std::unordered_map<RE::FormID, RE::NiPointer<RE::NiAVObject>>;

		void LookAt(RE::FormID a_id);

		// the creatures lit within the cap, the living first, then the nearest; a creature whose body went or whose light has run out let
		// go: at an event that can change them, never on a clock. a_follow: a creature that gains or loses our light is looked at again
		// (false when the caller sets every creature's other lights itself)
		void Pick(const Anima::Settings& a_s, const Arrivals& a_arrivals, bool a_follow)
		{
			auto* scene = LightKit::Scene();
			auto* player = RE::PlayerCharacter::GetSingleton();
			// another mod's light follows ours: a creature that gains or loses our light is looked at again (TheirLights)
			std::unordered_set<RE::FormID> before;
			for (const auto& [id, lit] : gLit) {
				before.insert(id);
			}
			const auto lookAtChanged = [&]() {
				if (!a_follow) {
					return;
				}
				for (const auto id : before) {
					if (!gLit.contains(id)) {
						LookAt(id);
					}
				}
				for (const auto& [id, lit] : gLit) {
					if (!before.contains(id)) {
						LookAt(id);
					}
				}
			};
			std::erase_if(gLit, [&](auto& a_entry) {
				auto& lit = a_entry.second;
				auto  actor = lit.actor.get();
				auto* root = actor && actor->Is3DLoaded() ? actor->Get3D() : nullptr;
				// a body still on its way waits only while its cell is loaded: a cell gone before the store sends no note
				const auto* cell = actor ? actor->GetParentCell() : nullptr;
				const bool  keep = Anima::KeepsLights(root != nullptr, root == lit.root.get(), RunOut(lit), lit.loading && cell && cell->IsAttached());
				if (keep) {
					lit.loading = lit.loading && !root;
					return false;
				}
				Drop(lit, scene);
				return true;
			});
			auto* lists = RE::ProcessLists::GetSingleton();
			if (!player || !lists) {
				lookAtChanged();
				return;
			}
			const auto here = player->GetPosition();
			// who may have a light: the game's near actors that would show one (one that would not holds no place in the cap), and those
			// already lit, since one whose 3D has just attached is not on that list yet and no later event would bring it back
			std::vector<RE::Actor*>        actors;
			std::vector<Anima::Candidate>  candidates;
			std::unordered_set<RE::FormID> listed;
			// each actor's rows are worked out once
			const auto add = [&](RE::Actor* a_actor, const std::vector<std::size_t>& a_rows) {
				const bool faint = !a_rows.empty() && std::ranges::all_of(a_rows, [](std::size_t a_i) { return Rows()[a_i].kind == Anima::Kind::kEyes || Rows()[a_i].kind == Anima::Kind::kMachines; });
				candidates.push_back({ a_actor->IsDead(), here.GetDistance(a_actor->GetPosition()), actors.size(), faint });
				actors.push_back(a_actor);
				listed.insert(a_actor->GetFormID());
			};
			// a dead one lit shows no row any more but its fade still plays: it holds its place until that has run out
			const auto holds = [](RE::Actor* a_actor, const std::vector<std::size_t>& a_rows) {
				return !a_rows.empty() || (a_actor->IsDead() && gLit.contains(a_actor->GetFormID()));
			};
			for (auto& handle : lists->highActorHandles) {
				if (auto actor = handle.get(); actor && actor->Is3DLoaded()) {
					if (const auto rows = WantedRows(actor.get(), a_s); holds(actor.get(), rows)) {
						add(actor.get(), rows);
					}
				}
			}
			for (const auto& [id, lit] : gLit) {
				if (auto actor = lit.actor.get(); actor && !listed.contains(id)) {
					if (const auto rows = WantedRows(actor.get(), a_s); holds(actor.get(), rows)) {
						add(actor.get(), rows);
					}
				}
			}
			// a queued load's body is not stored yet, so no list names it, and it may well be the nearest
			for (const auto& [id, body] : a_arrivals) {
				auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
				if (!actor || listed.contains(id)) {
					continue;
				}
				if (const auto rows = WantedRows(actor, a_s); !rows.empty()) {
					add(actor, rows);
				}
			}
			const auto                     chosen = Anima::ChooseLit(std::move(candidates), Cap());
			std::unordered_set<RE::FormID> keep;
			for (const auto i : chosen) {
				keep.insert(actors[i]->GetFormID());
			}
			std::erase_if(gLit, [&](auto& a_entry) {
				if (keep.contains(a_entry.first)) {
					return false;
				}
				Drop(a_entry.second, scene);
				return true;
			});
			for (const auto i : chosen) {
				const auto body = a_arrivals.find(actors[i]->GetFormID());
				Consider(actors[i], a_s, body != a_arrivals.end() ? body->second.get() : nullptr);
			}
			gLitCount = gLit.size();
			lookAtChanged();
		}

		// a loading screen ended: a light kept under a body through one is in none of the scene's lists and lights nothing, so each lit
		// creature's lights are made again, on the stored body or on the one still on its way
		void HangAgain()
		{
			std::vector<std::pair<RE::NiPointer<RE::Actor>, RE::NiPointer<RE::NiAVObject>>> again;
			again.reserve(gLit.size());
			for (const auto& [id, lit] : gLit) {
				if (auto actor = lit.actor.get()) {
					again.emplace_back(std::move(actor), lit.loading ? lit.root : RE::NiPointer<RE::NiAVObject>{});
				}
			}
			DropAll();
			const auto s = SettingsNow();
			for (const auto& [actor, body] : again) {
				Consider(actor.get(), s, body.get());
			}
			PickCaster(s);
			gHungAgain += static_cast<std::uint32_t>(again.size());
			gLitCount = gLit.size();
		}

		// a creature's light falls to its ember, or out: the game plays it and it ends itself
		void StartDeath(Lit& a_lit, const Anima::Settings& a_s)
		{
			a_lit.dying = true;
			for (auto& one : a_lit.lights) {
				const auto& row = Rows()[one.row];
				const float end = one.fade * Anima::DeathShare(Anima::gTuning.deathFadeSeconds, a_s.deathFade, row.ember);
				const float now = one.light ? one.light->GetLightRuntimeData().fade : one.fade;
				if (const auto keys = MakeKeys(Anima::DeathKeys(now, end, a_s.deathFade))) {
					Play(one, keys, a_s.deathFade ? Anima::gTuning.deathFadeSeconds : 0.05f, false);
					one.from = now;
				} else if (one.light) {
					if (one.dimmer) {
						one.dimmer->Stop();  // its flicker would write over the end
					}
					one.light->GetLightRuntimeData().fade = end;  // no keys to play (an old VR Address Library): straight to its end
					one.waits = false;
				}
				one.loop.reset();
				one.cast.reset();
				one.half.reset();
			}
		}

		// a death's fade still on its way down, its rows still shown and its creature still ours to light: it plays on through a settings
		// change (RedressFall)
		[[nodiscard]] bool Falling(const Lit& a_lit, const Anima::Settings& a_s)
		{
			const auto actor = a_lit.actor.get();
			return a_lit.dying && a_s.deathFade && actor && !GivenToThem(actor.get(), a_s) && std::ranges::all_of(a_lit.lights, [&](const One& a_one) { return RowShows(a_one.row, a_s); }) &&
			       std::ranges::any_of(a_lit.lights, [](const One& a_one) { return a_one.from > 0.0f && !KeysOver(a_one); });
		}

		// its lights take the new strength, reach, color and shadow in the middle of the fall, which goes on from the same point; false when the
		// scene would not take one the way it has to hang now, or its fall cannot be played on, so the caller makes them anew
		[[nodiscard]] bool RedressFall(Lit& a_lit, const Anima::Settings& a_s)
		{
			auto* scene = LightKit::Scene();
			for (auto& one : a_lit.lights) {
				if (!one.light || one.light == gCaster.light) {
					continue;
				}
				const auto& row = Rows()[one.row];
				const float ran = RanFor(one);
				const float shown = one.light->GetLightRuntimeData().fade;
				const float was = one.fade;
				// a light is a shadow light or a plain one for as long as the scene has it
				if (const bool shadow = CastsItself(row, a_s); shadow != one.shadow && one.light->parent) {
					if (auto* light = LightKit::CloneLight()) {
						light->name = kName;
						light->local = one.light->local;
						light->GetLightRuntimeData().radius.x = -1.0f;  // the clone's own may equal ours: Dress attenuates it at once
						Dress(light, row, RowStrength(row, a_s), a_s, PickedColor(one.row));
						if (RE::NiPointer<RE::BSLight> bs(LightKit::Hang(one.light->parent, light, scene, 1.0f, false, shadow)); bs) {
							LightKit::TakeOff(scene, one.bs);
							one.light->parent->DetachChild(one.light.get());
							one.dimmer.reset();
							one.light.reset(light);
							one.bs = bs;
							one.shadow = shadow;
						}
					}
					if (one.shadow != shadow) {
						return false;
					}
				}
				Dress(one.light.get(), row, RowStrength(row, a_s), a_s, PickedColor(one.row));
				auto& fade = one.light->GetLightRuntimeData().fade;
				one.fade = fade;
				const float by = was > 0.0f ? one.fade / was : 1.0f;
				one.from *= by;
				fade = shown * by;
				const float end = one.fade * Anima::DeathShare(Anima::gTuning.deathFadeSeconds, true, row.ember);
				const auto  keys = MakeKeys(Anima::DeathKeys(one.from, end, true));
				Play(one, keys, Anima::gTuning.deathFadeSeconds, false, ran);
				if (!keys || !one.dimmer) {
					return false;  // nothing plays it down: the caller makes it anew
				}
			}
			return true;
		}

		// how far into a cast's surge its lights are, nothing when none plays
		[[nodiscard]] std::optional<float> SurgeRan(const Lit& a_lit)
		{
			for (const auto& one : a_lit.lights) {
				if (one.cast && one.dimmer && one.dimmer->GetInterpolator() == one.cast.get() && RanFor(one) < Anima::gTuning.surgeSeconds) {
					return RanFor(one);
				}
			}
			return std::nullopt;
		}

		// a cast's surge: up fast and back down, then the flicker it had (a light with no flicker just ends on its own fade). a_at: how far
		// into it a surge under way already was
		void StartSurge(Lit& a_lit, const Anima::Settings& a_s, float a_at = 0.0f)
		{
			// dark until noticed holds it below full: a cast out of a fight (a summon's buff, a spriggan's heal) leaves it as its fight has it
			if (a_lit.dying || !a_s.surge || (a_s.noticed && a_lit.notice < 1.0f)) {
				return;
			}
			a_lit.castAt = Clock::now() - std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(a_at));
			for (auto& one : a_lit.lights) {
				const auto shape = ShapeOf(Rows()[one.row], a_s);
				const bool loops = shape != Pulse::Kind::kNone;
				const auto seconds = loops ? Anima::kCastSeconds : Anima::gTuning.surgeSeconds;
				if (!one.cast) {
					one.cast = MakeKeys(Anima::FadeKeys(one.fade, shape, a_lit.seed, seconds, true));
				}
				Play(one, one.cast, seconds, loops, a_at);
			}
		}

		void HandOverSoon();

		// dark until noticed: its lights ease to the share its fight gives (the game's combat state) and hold there, or flicker on at it
		void ApplyNotice(Lit& a_lit, float a_share, const Anima::Settings& a_s, bool a_snap)
		{
			if (a_lit.dying || a_share == a_lit.notice) {
				return;
			}
			const float known = a_snap ? a_share : a_lit.notice;
			bool        waits = false;
			for (auto& one : a_lit.lights) {
				// a change part way through an ease starts at the fade the light shows, never at the share it was heading for
				const float start = a_snap || !one.light ? one.fade * known : Anima::StartFade(one.light->GetLightRuntimeData().fade, one.fade, known);
				const auto  shape = ShapeOf(Rows()[one.row], a_s);
				const auto  keys = Anima::NoticeKeys(one.fade, shape, a_lit.seed, start, a_share);
				if (const auto played = MakeKeys(keys)) {
					Play(one, played, keys.back().time, false);
					// one dimmer cannot play the ease and then loop (ComputeScaledTime 70824): its flicker is handed over at the ease's end
					one.waits = Anima::HandsOver(shape, a_share);
					waits = waits || one.waits;
				} else if (one.light) {
					// no keys to play (an old VR Address Library): straight to the share
					if (one.dimmer) {
						one.dimmer->Stop();
					}
					one.light->GetLightRuntimeData().fade = one.fade * a_share;
					one.waits = false;
				}
			}
			a_lit.notice = a_share;
			if (waits) {
				gHandOverRan = 0.0f;
				HandOverSoon();
			}
		}

		// each light whose ease has run out goes on to its endless flicker at the share it reached, the loop's first key where the ease ended:
		// nothing in the game says when a controller's keys run out, so a waiting ease is looked at once a frame (polling allowed.json)
		void LookAtEases()
		{
			// a paused game runs no dimmer, so its frames count nothing toward the cap
			if (auto* ui = RE::UI::GetSingleton(); !ui || !ui->GameIsPaused()) {
				gHandOverRan += RE::GetSecondsSinceLastFrame();
			}
			const bool                     last = gHandOverRan >= HandOverSeconds();
			bool                           waiting = false;
			std::optional<Anima::Settings> s;  // read only when a loop has to be made
			for (auto& [id, lit] : gLit) {
				for (auto& one : lit.lights) {
					if (!one.waits) {
						continue;
					}
					if (!one.dimmer || !KeysOver(one)) {
						one.waits = one.dimmer && !last;
						waiting = waiting || one.waits;
						continue;
					}
					// a fight's share is full or the search share (NoticeShare), each with keys of its own, made once
					auto& loop = lit.notice >= 1.0f ? one.loop : one.half;
					if (!loop) {
						if (!s) {
							s = SettingsNow();
						}
						loop = MakeKeys(Anima::FadeKeys(one.fade * lit.notice, ShapeOf(Rows()[one.row], *s), lit.seed, Anima::kLoopSeconds, false));
					}
					Play(one, loop, Anima::kLoopSeconds, true);
				}
			}
			if (waiting) {
				HandOverSoon();
			} else {
				gHandOverRan = 0.0f;
			}
		}

		// one more look a frame later, by way of the UI's queue (LookAgainSoon's way); armed by an ease that waits, it ends with the last one
		void HandOverSoon()
		{
			if (gHandOverQueued.exchange(true)) {
				return;
			}
			Guarded("notice flicker", []() {
				if (auto* tasks = SKSE::GetTaskInterface()) {
					tasks->AddUITask([]() {
						gHandOverQueued = false;
						static_cast<void>(Later("notice flicker", []() { LookAtEases(); }));
					});
				} else {
					gHandOverQueued = false;
				}
			});
		}

		// out of combat: back to the plain flicker, so a cast's keys do not come round again with no cast
		void EndSurge(Lit& a_lit)
		{
			if (a_lit.dying || !a_lit.castAt) {
				return;
			}
			a_lit.castAt.reset();
			for (auto& one : a_lit.lights) {
				Play(one, one.loop, Anima::kLoopSeconds, true);
			}
		}

		// a character's 3D came or went, by its form id: the task finds the actor and its stored body. node: only a queued load's body where
		// no store call is hooked (VR, a build not read), which the game stores later and announces nowhere - held until the task hangs lights on it
		struct Loaded
		{
			RE::FormID                    id{ 0 };
			bool                          on{ false };
			RE::NiPointer<RE::NiAVObject> node;
		};

		// a creature whose body went with casting lights up: it (null when it went in its own teardown) and those lights, held until the
		// main thread has looked, so none is freed and its address taken by another light meanwhile
		struct CastLeft
		{
			RE::NiPointer<RE::Character>              actor;
			std::array<RE::NiPointer<RE::BSLight>, 4> lights{};
		};

		// what the game's events noted for the main thread: a sink only writes a form id here (it may run on a job thread)
		struct Noted
		{
			std::mutex                              lock;
			std::vector<Loaded>                     loaded;
			std::vector<RE::FormID>                 died;
			std::vector<RE::FormID>                 cast;
			std::vector<RE::FormID>                 calm;
			std::vector<std::pair<RE::FormID, int>> notice;         // a combat state reached (0 none, 1 in combat, 2 searching): dark until noticed
			std::vector<RE::FormID>                 art;            // an art object started on it: another mod's light may hang on that
			std::vector<std::uint32_t>              artOn, artOff;  // art effects whose art a row names: started, ended (their ids)
			std::vector<ImpactOne>                  impactGone;     // an impact's light whose particle ended: taken off the scene here
			// a claimed particle whose update ran off the main thread, held until its light is hung here
			std::vector<ImpactHang>                        impactHang;
			std::vector<std::pair<RE::FormID, RE::FormID>> worn;       // id, the ability's effect that carries a light
			std::vector<std::pair<RE::FormID, bool>>       furniture;  // id, true = got up (AsleepUndead)
			// a casting light still up when its caster's 3D went: the game leaves it in the scene with nobody there
			std::vector<CastLeft> castLights;
			bool                  pick{ false };  // her cell changed, or a creature finished dying
			std::atomic<bool>     any{ false };
		};
		Noted gNoted;
		// gSaveLoading (Plugin.h): between a save's pre-load and its post-load a note that holds a game object (a carried body, an old
		// casting light) is not taken - it would outlive the old world. A note by form id needs no such gate: after the load its id is
		// the live actor's (its new body) or nothing, and the post-load look round lights every creature from its stored body

		// art effects' ends are noted only while an art light of ours is up or one waits to be hung (main thread, after every relight)
		void RearmArt()
		{
			std::scoped_lock l{ gNoted.lock };
			gArtArmed = !gArtLit.empty() || !gNoted.artOn.empty();
		}

		// another mod's lights on a creature of ours come at three game calls: Light Placer hangs a body's lights inside the call that adds
		// a part's addon nodes (PartAdded) and an art's in the effect's Init (ArtInit), and a lit ability's light is made by the Light
		// effect's own call (NoteLightMade). Where those and the store call are hooked, a note is one look. Where one is missing (no call
		// site at all on VR, none on a build whose sites were not read) a creature that just came, or wears something new, is looked at for a few
		// frames and then left alone. Only a stored body is walked: a body still loading may be another thread's
		constexpr int     kLooksWaiting = 120;  // while its body is not stored yet, about two seconds
		constexpr int     kLooksStored = 12;    // once it is
		std::atomic<bool> gPartsHooked{ false };
		std::atomic<bool> gWatchAbility{ false };

		// every light another mod can hang on a creature here is announced by a hooked call: one look per note is enough
		[[nodiscard]] bool TheirsAnnounced()
		{
			const bool bodies = !gWatchTheirArt || (gPartsHooked.load(std::memory_order_relaxed) && gStoreHooked.load(std::memory_order_relaxed));
			return bodies && (!gWatchAbility.load(std::memory_order_relaxed) || gLightSiteHooked.load(std::memory_order_relaxed));
		}

		struct Looking
		{
			int left{ kLooksWaiting };
			int stored{ 0 };
		};
		std::unordered_map<RE::FormID, Looking> gLooking;  // main thread only
		std::atomic<bool>                       gLookQueued{ false };

		void LookAgainSoon();

		void LookTheirs()
		{
			const LightKit::Cost::Scope cost(kCostTheirs, "creature events: their lights");
			const auto                  s = SettingsNow();
			std::erase_if(gLooking, [&](auto& a_entry) {
				auto& look = a_entry.second;
				auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_entry.first);
				if (!actor) {
					return true;
				}
				auto* body = actor->Is3DLoaded() ? actor->Get3D() : nullptr;
				TheirLights(actor, body, s, gLit.contains(a_entry.first));
				look.stored += body ? 1 : 0;
				return --look.left <= 0 || look.stored >= kLooksStored;
			});
			if (!gLooking.empty()) {
				LookAgainSoon();
			}
		}

		// one more look a frame later, by way of the UI's queue: a main-thread task queued from a main-thread task can run in the same pass
		// over SKSE's queue
		void LookAgainSoon()
		{
			if (gLookQueued.exchange(true)) {
				return;
			}
			Guarded("their lights", []() {
				if (auto* tasks = SKSE::GetTaskInterface()) {
					tasks->AddUITask([]() {
						gLookQueued = false;
						static_cast<void>(Later("their lights", []() { LookTheirs(); }));
					});
				} else {
					gLookQueued = false;
				}
			});
		}

		void LookAt(RE::FormID a_id)
		{
			gLooking.insert_or_assign(a_id, Looking{ .left = TheirsAnnounced() ? 1 : kLooksWaiting, .stored = 0 });
		}

		// every creature around her, after a load or a loading screen: those that came with it sent nothing of their own
		void LookAtEveryone()
		{
			if (auto* lists = RE::ProcessLists::GetSingleton()) {
				for (auto& handle : lists->highActorHandles) {
					if (auto actor = handle.get(); actor && CouldLight(actor.get())) {
						LookAt(actor->GetFormID());
					}
				}
			}
			if (!gLooking.empty() && !gLookQueued.load()) {
				LookTheirs();
			}
		}

		// a creature that went in the middle of a cast (a summon running out, Disable, its cell unloading) leaves its casting light in the
		// scene with nobody there, lighting the ground. Out of the scene first, then its caster lets go of it: a BSLight that is
		// still held keeps lighting the geometry it touched (the plugin framework section 7)
		// Main thread, where everything of its casters is read (Lingering Light Fix's way): a body back by now keeps what they hold. A caster
		// that casts again lets go of the old light with no word to the scene (34151 +0xF6), so each light noted at the body's end that no
		// caster holds any more is looked for in the scene's own lists, and taken off where it hangs under nothing in the world
		void PutOutCastLights(const CastLeft& a_left)
		{
			auto* scene = LightKit::Scene();
			if (!scene) {
				return;
			}
			const std::span<RE::ActorMagicCaster* const> casters = a_left.actor ? std::span<RE::ActorMagicCaster* const>(a_left.actor->GetActorRuntimeData().magicCasters) : std::span<RE::ActorMagicCaster* const>{};
			std::array<const RE::BSLight*, 4>            takenOff{};
			for (std::size_t i = 0; auto* caster : casters) {
				if (caster && caster->light && !a_left.actor->Is3DLoaded()) {
					LightKit::TakeOff(scene, caster->light);
					if (i < takenOff.size()) {
						takenOff[i++] = caster->light.get();
					}
					caster->light.reset();
					++gCastLightsOut;
				}
			}
			const auto held = [&](const RE::BSLight* a_light) {
				return std::ranges::any_of(casters, [&](const auto* a_caster) { return a_caster && a_caster->light.get() == a_light; });
			};
			const auto inTheWorld = [&](const RE::NiAVObject* a_light) {
				const RE::NiAVObject* at = a_light;
				while (at && at != scene) {
					at = at->parent;
				}
				return at != nullptr;
			};
			for (std::size_t n = 0; n < a_left.lights.size(); ++n) {
				const auto* light = a_left.lights[n].get();
				const bool  repeat = std::ranges::any_of(std::span(a_left.lights).first(n), [&](const auto& a_one) { return a_one.get() == light; });
				if (!light || repeat || held(light) || std::ranges::find(takenOff, light) != takenOff.end()) {
					continue;
				}
				// one already on its way out is left alone, unless the add queue still holds it: it would come back
				bool found = false;
				{
					auto&                     data = scene->GetRuntimeData();
					const RE::BSSpinLockGuard guard(data.lightQueueLock);
					const auto                in = [&](const auto& a_list) { return std::ranges::any_of(a_list, [&](const auto& a_one) { return static_cast<const RE::BSLight*>(a_one.get()) == light; }); };
					found = in(data.lightQueueAdd) || (!in(data.lightQueueRemove) && (in(data.activeLights) || in(data.activeShadowLights)));
				}
				if (found && !inTheWorld(light->light.get())) {
					LightKit::TakeOff(scene, a_left.lights[n]);
					++gCastLightsOut;
				}
			}
		}

		void Drain()
		{
			if (!gNoted.any.exchange(false)) {
				return;
			}
			const LightKit::Cost::Scope                    cost(kCostSlot, "creature events");
			const auto                                     s = SettingsNow();
			std::vector<Loaded>                            loaded;
			std::vector<RE::FormID>                        died, cast, calm, art;
			std::vector<std::pair<RE::FormID, bool>>       furniture;
			std::vector<std::pair<RE::FormID, int>>        notice;
			std::vector<std::pair<RE::FormID, RE::FormID>> worn;
			std::vector<CastLeft>                          castLights;
			std::vector<std::uint32_t>                     artOn, artOff;
			std::vector<ImpactOne>                         impactGone;
			std::vector<ImpactHang>                        impactHang;
			bool                                           pick = false;
			{
				std::scoped_lock l{ gNoted.lock };
				loaded.swap(gNoted.loaded);
				died.swap(gNoted.died);
				cast.swap(gNoted.cast);
				calm.swap(gNoted.calm);
				notice.swap(gNoted.notice);
				art.swap(gNoted.art);
				artOn.swap(gNoted.artOn);
				artOff.swap(gNoted.artOff);
				impactGone.swap(gNoted.impactGone);
				impactHang.swap(gNoted.impactHang);
				worn.swap(gNoted.worn);
				furniture.swap(gNoted.furniture);
				castLights.swap(gNoted.castLights);
				pick = std::exchange(gNoted.pick, false);
			}
			// up from its coffin or slab: lit now if a row names it, within the cap (the pick below swaps in the nearest); lying down in one:
			// an undead's lights go (Consider drops a creature whose rows are none)
			for (const auto& [id, up] : furniture) {
				if (up) {
					gWoken.insert(id);
				} else {
					gWoken.erase(id);
				}
				if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id)) {
					Consider(actor, s);
					// its light came or went here, before the pick's snapshot: the other mods' lights on it are judged again
					LookAt(id);
					pick = true;
				}
			}
			for (const auto& left : castLights) {
				PutOutCastLights(left);
			}
			for (auto& one : impactGone) {
				TakeImpact(one, LightKit::Scene());
			}
			for (const auto& h : impactHang) {
				HangImpact(h.particle, h.row, h.claim);
			}
			Arrivals                             arrivals;
			std::optional<LightKit::Cost::Scope> loadedCost;
			loadedCost.emplace(kCostLoaded, "creature events: loaded notes");
			for (const auto& [id, on, node] : loaded) {
				auto* actor = on ? RE::TESForm::LookupByID<RE::Actor>(id) : nullptr;
				if (actor) {
					if (!RowsOf(actor).empty()) {
						ReadWornLights(actor);
						arrivals.insert_or_assign(id, node);
						LookAt(id);
						pick = true;
					} else if (gLit.contains(id)) {
						// lit, but its new body is one no row names: the re-pick lets its lights go
						pick = true;
					}
					continue;
				}
				arrivals.erase(id);
				gLooking.erase(id);
				gWoken.erase(id);
				if (const auto it = gLit.find(id); it != gLit.end()) {
					Drop(it->second, LightKit::Scene());
					gLit.erase(it);
					pick = true;
				}
			}
			loadedCost.reset();
			for (const auto& [id, effect] : worn) {
				// an actor no row can name has nothing of ours to replace it with
				if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id); actor && !RowsOf(actor).empty()) {
					NoteWornLight(actor, effect);
					Consider(actor, s);
					LookAt(id);
				}
			}
			for (const auto id : art) {
				LookAt(id);
			}
			// started first: an art that began and ended within one burst is hung and taken off again here
			if (!artOn.empty()) {
				LightArt(artOn, false);
			}
			if (!artOff.empty()) {
				ArtGone(artOff);
			}
			RearmArt();
			for (const auto id : died) {
				if (const auto it = gLit.find(id); it != gLit.end() && !it->second.dying) {
					StartDeath(it->second, s);
				}
			}
			for (const auto id : cast) {
				if (const auto it = gLit.find(id); it != gLit.end()) {
					StartSurge(it->second, s);
				}
			}
			for (const auto id : calm) {
				if (const auto it = gLit.find(id); it != gLit.end()) {
					EndSurge(it->second);
				}
			}
			// after the calm ones' flicker is back: dark until noticed eases each to its fight's share
			if (s.noticed) {
				for (const auto& [id, state] : notice) {
					if (const auto it = gLit.find(id); it != gLit.end()) {
						// one that has come over to her side since it was lit, or that the menu keeps lit, is eased back to full, never left
						// at its last share
						const bool hers = OnHerSide(RE::TESForm::LookupByID<RE::Actor>(id)) || KeptLit(it->second, s);
						ApplyNotice(it->second, hers ? 1.0f : Anima::NoticeShare(state), s, false);
					}
				}
			}
			if (pick) {
				const LightKit::Cost::Scope pickCost(kCostPick, "creature events: pick");
				Pick(s, arrivals, true);
			}
			PickCaster(s);
			gLitCount = gLit.size();
			if (!gLooking.empty() && !gLookQueued.load()) {
				LookTheirs();
			}
		}

		// one note; the first of a burst queues the one task that acts on them all
		template <class F>
		void Note(F&& a_add) noexcept
		{
			Guarded("event note", [&]() {
				{
					std::scoped_lock l{ gNoted.lock };
					a_add();
				}
				if (!gNoted.any.exchange(true) && !Later("creature events", []() { Drain(); })) {
					gNoted.any = false;
				}
			});
		}

		// the shader mod's shadows switched off: a glow past the game's four shadow lights would stay dark, so they are made again as plain
		// ones. Its own window sends no event of the game as it closes, so a menu's close, a fight's change and her own cell change each ask
		void AskShadows()
		{
			if (!ShadowSystem()) {
				return;
			}
			static_cast<void>(Later("shader settings", []() {
				if (ShadowSystemSwitchedOff()) {
					ApplyNow(true);  // as a changed setting: a death's fade, a surge and a splash's light go on
				}
			}));
		}

		// BSShadowLight::UpdateCamera on the omni shadow light (slot 0x10): a creature's shadow light is filed under its rooms again as it
		// walks (LightKit::Rooms), and the caster is asked each frame it may be drawn. Idle: two reads.
		// Out of view or past the game's shadow distance it is not drawn, so the plain light shows. Its front axis is turned straight
		// down first: the game draws an omni shadow as two halves, split on the plane square to that axis (Signatures 231, 232), so the split
		// lies level with the light and never runs over the ground
		struct CasterStep
		{
			static bool thunk(RE::BSShadowParabolicLight* a_this, const RE::NiCamera* a_camera)
			{
				LightKit::Rooms::Look(a_this);
				const auto isCaster = [a_this]() { return gCasterLight.load(std::memory_order_relaxed) == static_cast<const RE::BSLight*>(a_this); };
				if (!isCaster()) {
					return func(a_this, a_camera);
				}
				constexpr std::array<std::array<float, 3>, 3> down{ { { 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f }, { -1.0f, 0.0f, 0.0f } } };
				if (std::scoped_lock l{ gCasterLock }; isCaster() && gCaster.light) {
					for (std::size_t r = 0; r < 3; ++r) {
						std::ranges::copy(down[r], gCaster.light->world.rotate.entry[r]);
					}
				}
				const bool drawn = func(a_this, a_camera);
				bool       look = false;
				if (std::scoped_lock l{ gCasterLock }; isCaster()) {
					if (!drawn) {
						ShowPlain(true);
					}
					look = ++gCaster.looks >= kCasterLooks;
					if (look) {
						gCaster.looks = 0;
					}
				}
				if (look) {
					// the pick leaves the caster where it is until another creature is clearly nearer
					static_cast<void>(Later("the caster's look round", []() { PickCaster(SettingsNow()); }));
				}
				return drawn;
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// BSShadowLight::ReturnShadowmaps on the omni shadow light (slot 0x0C): the game takes back the maps of every light its pick leaves out
		// (Signatures 107137 +0x490). With its four places taken it asks nothing else of the caster, and where spot lights took them no other
		// omni light has a turn. A light that was drawn hands its maps back too, once, at that frame's end (107141 +0x390). Idle: one read
		struct CasterHandedBack
		{
			static void thunk(RE::BSShadowParabolicLight* a_this)
			{
				func(a_this);
				const auto isCaster = [a_this]() { return gCasterLight.load(std::memory_order_relaxed) == static_cast<const RE::BSLight*>(a_this); };
				if (!isCaster()) {
					return;
				}
				if (std::scoped_lock l{ gCasterLock }; isCaster() && !std::exchange(gCaster.taken, false)) {
					ShowPlain(true);
				}
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// asked as the game draws each omni shadow light: the caster's own turn hides its plain light; another light's turn, with the caster
		// not drawn for a while, means the game's four are taken and the plain one shows. A light of ours leaves its creature's body out
		[[nodiscard]] ShadowCut::Parts LeftOut(const RE::BSLight* a_light)
		{
			static const RE::BSFixedString name{ kName };
			const auto*                    caster = gCasterLight.load(std::memory_order_relaxed);
			const auto*                    light = a_light->light.get();
			if (caster) {
				std::scoped_lock l{ gCasterLock };
				if (a_light == gCasterLight.load(std::memory_order_relaxed)) {
					gCaster.drawn = Clock::now();
					gCaster.taken = true;
					ShowPlain(false);
				} else if (Clock::now() - gCaster.drawn > kCasterDark) {
					ShowPlain(true);
				}
			}
			return light && light->name == name ? ShadowCut::OwnerOf(light) : ShadowCut::Parts{};
		}

		// a character's 3D arrives: every load comes through this slot, on a loader thread for a queued one, and the game's load event names
		// only a reference with a script, so most creatures send none. A queued load's body is stored later and announces nothing, so it
		// travels with the note. Every character in the world passes here: one that cannot be ours costs two reads
		struct Load3D
		{
			static RE::NiAVObject* thunk(RE::Character* a_this, bool a_background)
			{
				auto* node = func(a_this, a_background);
				// a queued load's body is noted at its store, on any thread, where that call is hooked (StoreEvent): nothing here then.
				// A load that is not queued is stored before the task runs, so its note carries only the id; a queued one where no store
				// call is hooked (VR, a build not read) carries its body, and not while a save loads (the post-load look round takes it from its store)
				const bool hooked = gStoreHooked.load(std::memory_order_relaxed);
				const bool carry = a_background && !hooked;
				if (node && !(a_background && hooked) && !(carry && gSaveLoading.load(std::memory_order_acquire)) && CouldLight(a_this)) {
					const auto                    id = a_this->GetFormID();
					RE::NiPointer<RE::NiAVObject> body(carry ? node : nullptr);
					Note([id, carry, &body]() {
						// read again under gNoted.lock, the lock a save's pre-load clears the notes under: a body carried past it would outlive its world
						if (carry && gSaveLoading.load(std::memory_order_acquire)) {
							return;
						}
						gNoted.loaded.push_back({ id, true, std::move(body) });
					});
				}
				return node;
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// every 3D a reference is given passes Store3D's (19730, 1.5.97 19303) call into its loaded event at +0x106 (19731 / 19304), whichever of Store3D's ten
		// callers stored it - a placed creature's queued load passes neither task call (13005 +0x24, 13015 +0xBD). A creature is noted on
		// any thread by its id alone after the game's call (Load3D's way for a load that is not queued), never off the main thread while a
		// save loads; a row's object the same way. Each thread's count reads in devbench. The event reads no third or fourth register and
		// Store3D never reads its return: the next instruction is another call (read in all three exes). Every reference passes here,
		// statics too, so the table reads that rule one out come
		// first; the notes themselves are guarded
		struct StoreEvent
		{
			static void thunk(RE::TESObjectREFR* a_ref, RE::NiAVObject* a_node)
			{
				func(a_ref, a_node);
				if (!a_ref || !a_node) {
					return;
				}
				auto* actor = a_ref->As<RE::Character>();
				if (actor ? !CouldLight(actor) : !ObjectCouldLight(a_ref)) {
					return;
				}
				const bool main = REX::W32::GetCurrentThreadId() == gMainThread;
				if (!main && gSaveLoading.load(std::memory_order_acquire)) {
					return;
				}
				if (!actor) {
					NoteObjectStored(a_ref);
					return;
				}
				++gStoresSeen[main ? 0 : 1];
				const auto id = actor->GetFormID();
				// stored already: the task reads it off the actor, so the note holds nothing
				Note([id]() { gNoted.loaded.push_back({ id, true, {} }); });
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// whether any of its casters still holds a light: the slots read straight off the actor, no caster made (the plugin framework section 2)
		[[nodiscard]] bool HasCastLight(RE::Character* a_actor)
		{
			return std::ranges::any_of(a_actor->GetActorRuntimeData().magicCasters, [](const auto* a_caster) { return a_caster && a_caster->light; });
		}

		// a creature of ours whose 3D goes while a caster still holds its casting light: noted and held with its lights, put out on the main
		// thread. This runs on any thread, so each light is held out of the scene's lists, never off its caster. The Character's destructor does not come through here (it puts Actor's table back first); should a count of zero ever reach it,
		// the actor is taken only while it is alive: a pointer taken then would delete it a second time
		void NoteCastLights(RE::Character* a_actor)
		{
			// an old world's casting light, while a save loads, goes with that world: no note holds it past the load
			if (gSaveLoading.load(std::memory_order_acquire)) {
				return;
			}
			CastLeft left{};
			if (a_actor->QRefCount() != 0) {
				left.actor.reset(a_actor);
			}
			for (std::size_t i = 0; const auto* caster : a_actor->GetActorRuntimeData().magicCasters) {
				if (caster && i < left.lights.size()) {
					left.lights[i++] = LightKit::HeldByScene(caster->light.get());
				}
			}
			Note([&]() {
				// read again under gNoted.lock, as Load3D's note is: a save's pre-load clears the notes under it
				if (!gSaveLoading.load(std::memory_order_acquire)) {
					gNoted.castLights.push_back(std::move(left));
				}
			});
		}

		// a character's 3D let go: Disable, a cell's unload and a replaced body come through this slot, a queued load's store does not
		struct Set3D
		{
			static void thunk(RE::Character* a_this, RE::NiAVObject* a_object, bool a_queue3DTasks)
			{
				func(a_this, a_object, a_queue3DTasks);
				// a body going matters only with a light in the scene or a load note not yet acted on; a race changed since it was lit still lets its lights go
				const bool on = a_object != nullptr;
				if (on ? CouldLight(a_this) : !NothingLit() || gNoted.any.load(std::memory_order_relaxed)) {
					const auto id = a_this->GetFormID();
					Note([id, on]() { gNoted.loaded.push_back({ id, on, {} }); });
				}
				// a casting light still up as a creature of ours goes is the game's leftover: the caster slots' light pointers are read
				// first (a few reads, the hook's idle path), the creature tables only for a body that leaves one up. Disable's 3D release runs off
				// the main thread, so it is noted on any thread (the 1.0 game check: gated to the main thread, the matron's glow stayed)
				if (!on && HasCastLight(a_this) && CouldLight(a_this)) {
					Guarded("cast light at a body's end", [a_this]() { NoteCastLights(a_this); });
				}
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// an art object started on a character: Light Placer hung its lights on it in the original call, and a wisp's look is such an art
		struct ArtInit
		{
			static bool thunk(RE::ModelReferenceEffect* a_this)
			{
				const bool started = func(a_this);
				if (started && a_this) {
					Guarded("art start", [a_this]() {
						// an art a row names: its id only, lit on the main thread (it may start on a job thread)
						if (ArtRow(a_this->artObject)) {
							const auto eid = a_this->effectID;
							Note([eid]() {
								gNoted.artOn.push_back(eid);
								gArtArmed = true;
							});
						}
						if (!gWatchTheirArt) {
							return;
						}
						const auto target = a_this->target.get();
						auto*      actor = target ? target->As<RE::Actor>() : nullptr;
						if (actor && CouldLight(actor)) {
							const auto id = actor->GetFormID();
							Note([id]() { gNoted.art.push_back(id); });
						}
					});
				}
				return started;
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// a creature of ours that another mod may have just lit, by its id alone (any thread): one look on the main thread
		void NoteTheirs(RE::TESObjectREFR* a_ref)
		{
			auto* actor = a_ref->As<RE::Actor>();
			if (actor && CouldLight(actor)) {
				const auto id = actor->GetFormID();
				Note([id]() { gNoted.art.push_back(id); });
			}
		}

		// a worn part's addon nodes added: Light Placer hung that part's lights inside the call, at its entry, so they are there when it
		// returns whichever plugin's hook went in first. The call returns nothing and no caller reads a result (the Signatures row 15704).
		// Every character's every part passes here, on a loader thread for a queued load: with no other mod's file to answer, one read
		template <std::size_t N>
		struct PartAdded
		{
			static void thunk(RE::NiAVObject* a_cloned, RE::NiAVObject* a_node, std::int32_t a_slot, RE::TESObjectREFR* a_ref,
				RE::BSTSmartPointer<RE::BipedAnim>& a_biped)
			{
				func(a_cloned, a_node, a_slot, a_ref, a_biped);
				if (gWatchTheirArt && a_ref) {
					Guarded("a body part added", [a_ref]() { NoteTheirs(a_ref); });
				}
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// the row of a splash's model name, per thread: the game's splashes come from a few models, so the last 16 names are kept with their
		// row. An entry is found by its address and then its text, since a freed name's address can come back holding another
		[[nodiscard]] std::optional<std::size_t> RowByModelCached(const char* a_model)
		{
			struct Seen
			{
				const char*                address{ nullptr };
				std::string                name;
				std::optional<std::size_t> row;
			};
			thread_local std::array<Seen, 16> seen{};
			thread_local std::size_t          next{ 0 };
			const std::string_view            name = a_model ? a_model : "";
			for (const auto& one : seen) {
				if (one.address == a_model && one.name == name) {
					return one.row;
				}
			}
			auto& slot = seen[next];
			next = (next + 1) % seen.size();
			slot = { a_model, std::string(name), ImpactRowByModel(a_model) };
			NoteImpactModel(std::string("model ").append(name));
			return slot.row;
		}

		// devbench's list also names the root node of a splash no row answered (its model's identity where the name says little): noted once
		// per name per thread, by the pooled name's address
		void NoteRootName(const char* a_name)
		{
			thread_local std::array<const char*, 16> noted{};
			thread_local std::size_t                 next{ 0 };
			if (!a_name || std::ranges::find(noted, a_name) != noted.end()) {
				return;
			}
			noted[next] = a_name;
			next = (next + 1) % noted.size();
			NoteImpactModel(std::string("root ").append(a_name));
		}

		// an impact particle's end: its light out of the table and to the main-thread task (a free may come on any thread)
		void EndImpact(const RE::BSTempEffectParticle* a_particle)
		{
			ImpactOne one;
			{
				std::scoped_lock l{ gImpactLock };
				const auto       it = gImpactLit.find(a_particle);
				if (it == gImpactLit.end()) {
					return;
				}
				one = std::move(it->second);
				gImpactLit.erase(it);
				gImpactCount = gImpactLit.size();
			}
			if (one.bs) {
				Note([&]() { gNoted.impactGone.push_back(std::move(one)); });
			}
		}

		// a splash whose copy the game just set up: judged once (a row by its impact record, else by its model name), and the light is hung on
		// the main thread - here when the particle's update ran there, else by the task (measured: its update runs off it)
		void AfterCopy(RE::BSTempEffectParticle* a_this, std::optional<std::size_t> a_named)
		{
			if (!a_this->particleObject) {
				return;
			}
			// devbench tells an empty impactData from a record that is not ours by these two
			gImpactSeen.fetch_add(1, std::memory_order_relaxed);
			gImpactLastRecord.store(a_this->impactData ? a_this->impactData->GetFormID() : 0, std::memory_order_relaxed);
			auto row = ImpactRow(a_this->impactData);
			if (!row) {
				row = a_named;
			}
			if (!row) {
				NoteRootName(a_this->particleObject->name.c_str());
				return;
			}
			// a save loading: nothing is claimed or hung, so no light of ours waits on a release whose note would be dropped
			if (gSaveLoading.load(std::memory_order_acquire)) {
				return;
			}
			const auto claim = ClaimImpact(a_this, *row);
			if (!claim) {
				return;
			}
			if (REX::W32::GetCurrentThreadId() == gMainThread) {
				HangImpact(a_this, *row, *claim);
			} else {
				Note([a_this, row, claim]() { gNoted.impactHang.push_back({ a_this, *row, *claim }); });
			}
		}

		// an impact's splash (BSTempEffectParticle, read in the 1.6.1170 exe): the particle's update checks its copy task first (30074, the
		// update's first call), and once the copy is finished it moves it into the particle and calls 30073 to set it up and attach it - once per
		// splash, its model name still held until that call returns. So the light comes at that call and every splash passes it once, never per
		// frame; its Detach or its destructor take it off
		struct ImpactCopied
		{
			static void thunk(RE::BSTempEffectParticle* a_this)
			{
				std::optional<std::size_t> named;
				if (a_this && a_this->modelName) {
					Guarded("impact name", [&]() { named = RowByModelCached(a_this->modelName); });
				}
				func(a_this);
				if (a_this) {
					Guarded("impact copied", [&]() { AfterCopy(a_this, named); });
				}
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// the code a_from points at, when it is the game's own: an address outside the exe's code (another plugin's hook in that place) gives 0
		[[nodiscard]] std::uintptr_t GameCode(std::uintptr_t a_from, std::size_t a_span)
		{
			const auto text = REL::Module::get().segment(REL::Segment::textx);
			return a_from >= text.address() && a_from + a_span <= text.address() + text.size() ? a_from : 0;
		}

		// in a_span bytes from a_fn: the call whose next instruction lets go of the particle's model name (mov qword ptr [reg + 0x40], 0) -
		// 30074 +0xAA on 1.6.1170; 0 when the code there has another shape
		[[nodiscard]] std::uintptr_t CallBeforeNameClear(std::uintptr_t a_fn, std::size_t a_span)
		{
			const auto* b = reinterpret_cast<const std::uint8_t*>(a_fn);
			for (std::size_t i = 0; i + 13 <= a_span; ++i) {
				const bool rex = b[i + 5] == 0x48 || b[i + 5] == 0x49;
				const bool store = b[i + 6] == 0xC7 && (b[i + 7] & 0xF8) == 0x40 && (b[i + 7] & 7) != 4 && b[i + 8] == 0x40;
				if (b[i] == 0xE8 && rex && store && b[i + 9] == 0 && b[i + 10] == 0 && b[i + 11] == 0 && b[i + 12] == 0) {
					return a_fn + i;
				}
			}
			return 0;
		}

		// the call that sets a splash's copy up. AE by its id; SE (its code not read here) found from the particle's update in the vtable: the
		// update's first call is the copy check (30081 +0x11 on 1.6.1170), and in it the call before the name is let go - taken only where its
		// code has that shape, and a splash there stays unlit otherwise (logged)
		[[nodiscard]] std::uintptr_t FindImpactCopiedSite()
		{
			// AE: the place read in the exe by its Address Library id (30074 +0xAA), taken only when the code there still has that shape - a
			// byte scan could take an operand byte for a call
			if (REL::Module::IsAE()) {
				// the id only on the builds read: one the Address Library lacks would stop the game
				if (!SitesRead()) {
					return 0;
				}
				const REL::Relocation<std::uintptr_t> check{ REL::ID(30074) };
				const auto                            site = CallBeforeNameClear(check.address() + 0xAA, 13);
				return site == check.address() + 0xAA ? site : 0;
			}
			const REL::Relocation<std::uintptr_t> table{ RE::BSTempEffectParticle::VTABLE[0] };
			const auto                            update = GameCode(*reinterpret_cast<const std::uintptr_t*>(table.address() + 0x28 * sizeof(std::uintptr_t)), 0x40);
			const auto*                           b = reinterpret_cast<const std::uint8_t*>(update);
			// an E8 byte may be an operand, not a call: every candidate is tried, and only one whose target has the copy check's shape is taken
			for (std::size_t i = 0; update && i + 5 <= 0x40; ++i) {
				if (b[i] != 0xE8) {
					continue;
				}
				std::int32_t rel = 0;
				std::memcpy(&rel, b + i + 1, sizeof(rel));
				const auto check = GameCode(update + i + 5 + static_cast<std::intptr_t>(rel), 0x140);
				if (const auto site = check ? CallBeforeNameClear(check, 0x140) : 0) {
					return site;
				}
			}
			return 0;
		}

		struct ImpactDetach
		{
			static void thunk(RE::BSTempEffectParticle* a_this)
			{
				if (a_this && gImpactCount.load(std::memory_order_relaxed)) {
					Guarded("impact end", [a_this]() { EndImpact(a_this); });
				}
				func(a_this);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		struct ImpactFree
		{
			static RE::BSTempEffectParticle* thunk(RE::BSTempEffectParticle* a_this, std::uint32_t a_flags)
			{
				if (a_this && gImpactCount.load(std::memory_order_relaxed)) {
					Guarded("impact freed", [a_this]() { EndImpact(a_this); });
				}
				return func(a_this, a_flags);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// an art effect's end (the slot Light Placer takes its art lights off at): every art effect passes here, so one read with no art light
		// of ours up or noted; its light is taken off on the main thread
		struct ArtDetach
		{
			static void thunk(RE::ModelReferenceEffect* a_this)
			{
				if (a_this && gArtArmed.load(std::memory_order_relaxed)) {
					const auto eid = a_this->effectID;
					Note([eid]() { gNoted.artOff.push_back(eid); });
				}
				func(a_this);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// the game's events: each sink only notes a form id (the plugin framework, section 2). A death, a cast or a fight's end changes
		// nothing with no light in the scene: anyone's in the loaded world comes through here, and those stop at one read
		class Events final :
			public RE::BSTEventSink<RE::TESDeathEvent>,
			public RE::BSTEventSink<RE::TESSpellCastEvent>,
			public RE::BSTEventSink<RE::TESMagicEffectApplyEvent>,
			public RE::BSTEventSink<RE::TESCombatEvent>,
			public RE::BSTEventSink<RE::TESFurnitureEvent>,
			public RE::BSTEventSink<RE::BGSActorCellEvent>,
			public RE::BSTEventSink<RE::MenuOpenCloseEvent>
		{
		public:
			// the first of the two death events (still dying): the fade starts as the creature falls. The second: the living come before
			// the dead in the cap, so a creature waiting for a light can have its place
			RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent* a_event, RE::BSTEventSource<RE::TESDeathEvent>*) override
			{
				if (NothingLit()) {
					return RE::BSEventNotifyControl::kContinue;
				}
				if (a_event && a_event->actorDying && !a_event->dead) {
					Note([a_event]() { gNoted.died.push_back(a_event->actorDying->GetFormID()); });
				} else if (a_event && a_event->actorDying) {
					Note([]() { gNoted.pick = true; });
				}
				return RE::BSEventNotifyControl::kContinue;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::TESSpellCastEvent* a_event, RE::BSTEventSource<RE::TESSpellCastEvent>*) override
			{
				if (!NothingLit() && a_event && a_event->object) {
					Note([a_event]() { gNoted.cast.push_back(a_event->object->GetFormID()); });
				}
				return RE::BSEventNotifyControl::kContinue;
			}

			// an ability that carries a light reached a creature (every other effect is passed over here, by a look in a table that no longer changes)
			RE::BSEventNotifyControl ProcessEvent(const RE::TESMagicEffectApplyEvent* a_event, RE::BSTEventSource<RE::TESMagicEffectApplyEvent>*) override
			{
				if (a_event && a_event->target && IsAbilityLight(a_event->magicEffect)) {
					++gLitAbilitiesNoted;
					Note([a_event]() { gNoted.worn.emplace_back(a_event->target->GetFormID(), a_event->magicEffect); });
				}
				return RE::BSEventNotifyControl::kContinue;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::TESCombatEvent* a_event, RE::BSTEventSource<RE::TESCombatEvent>*) override
			{
				if (!a_event || !a_event->actor) {
					return RE::BSEventNotifyControl::kContinue;
				}
				AskShadows();
				const auto state = a_event->newState.get();
				const auto id = a_event->actor->GetFormID();
				// every state is noted for dark until noticed (the task reads whether it is on); a calm one also ends a cast's keys. A creature
				// lit later starts at the game's own combat value (CombatStateOf), so nothing is kept with nothing lit
				if (!NothingLit()) {
					Note([id, state]() {
						gNoted.notice.emplace_back(id, static_cast<int>(state));
						if (state == RE::ACTOR_COMBAT_STATE::kNone) {
							gNoted.calm.push_back(id);
						}
					});
				}
				return RE::BSEventNotifyControl::kContinue;
			}

			// a creature lying down in its furniture or leaving it: an undead asleep there is dark (AsleepUndead), judged again at each. Rare,
			// so a creature no row can name costs two reads
			RE::BSEventNotifyControl ProcessEvent(const RE::TESFurnitureEvent* a_event, RE::BSTEventSource<RE::TESFurnitureEvent>*) override
			{
				if (!a_event || !a_event->actor) {
					return RE::BSEventNotifyControl::kContinue;
				}
				if (auto* actor = a_event->actor->As<RE::Actor>(); actor && CouldLight(actor)) {
					const auto id = actor->GetFormID();
					const bool up = a_event->type.get() == RE::TESFurnitureEvent::FurnitureEventType::kExit;
					Note([id, up]() { gNoted.furniture.emplace_back(id, up); });
				}
				return RE::BSEventNotifyControl::kContinue;
			}

			// her cell changed: the creatures nearest her may have too
			RE::BSEventNotifyControl ProcessEvent(const RE::BGSActorCellEvent* a_event, RE::BSTEventSource<RE::BGSActorCellEvent>*) override
			{
				if (a_event && a_event->flags.get() == RE::BGSActorCellEvent::CellFlag::kEnter) {
					AskShadows();
					Note([]() { gNoted.pick = true; });
				}
				return RE::BSEventNotifyControl::kContinue;
			}

			// Quit to Main Menu: the world our lights hang in is gone (Soul Gem Hub's way). A loading screen's end: HangAgain
			RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
			{
				if (!a_event) {
					return RE::BSEventNotifyControl::kContinue;
				}
				const std::string_view name(a_event->menuName.c_str());
				if (a_event->opening && name == RE::MainMenu::MENU_NAME) {
					static_cast<void>(Later("main menu", []() { DropLights(); }));
				} else if (!a_event->opening && name == RE::LoadingMenu::MENU_NAME) {
					static_cast<void>(Later("loading screen", []() {
						static_cast<void>(ReadShadowSystemAgain());
						if (!NothingLit()) {
							HangAgain();
						}
						// a loading screen takes our lights out of the scene's lists, the art ones too: made again on the art still playing
						DropArt();
						LightArt({}, true);
						RearmArt();
						LookAtEveryone();
					}));
				} else if (!a_event->opening) {
					AskShadows();
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	namespace
	{
		// the splash's copy call and the particle's two ends: none on VR, where this plugin asks for no trampoline; the ends only with the call
		void InstallImpactCopied()
		{
			if (REL::Module::IsVR()) {
				SKSE::log::info("impact rows: VR - a splash keeps no light of mine");
				return;
			}
			// an AE build whose splash call was not read stands down (plugin framework section 2), and no trampoline room is asked for it
			if (REL::Module::IsAE() && !SitesRead()) {
				SKSE::log::info(
					"impact rows: the splash call was read in Skyrim 1.6.1170 and 1.7.104 (AE), and this game is {}; a splash keeps "
					"no light of mine here",
					REL::Module::get().version().string("."));
				return;
			}
			auto&      trampoline = SKSE::GetTrampoline();
			const auto site = FindImpactCopiedSite();
			if (!site || !LightKit::IsCallAt(site) || trampoline.free_size() < kImpactSiteBytes) {
				SKSE::log::warn(
					"impact rows: the call that sets a splash up was not found (this game's code has another shape, or another plugin "
					"changed it) or the trampoline is full; a splash keeps no light of mine");
				return;
			}
			ImpactCopied::func = trampoline.write_call<5>(site, ImpactCopied::thunk);
			REL::Relocation<std::uintptr_t> particle{ RE::BSTempEffectParticle::VTABLE[0] };
			LightKit::HookVFunc(particle, 0x27, ImpactDetach::func, ImpactDetach::thunk);
			LightKit::HookVFunc(particle, 0x00, ImpactFree::func, ImpactFree::thunk);
			SKSE::log::info("impact rows: a splash is lit at the call that sets its copy up (+0x{:X} in the exe)", site - REL::Module::get().base());
		}

		// Store3D's one call into its loaded event (19730 +0x106 -> 19731; 1.5.97: 19303 +0x106 -> 19304 - the Signatures rows), checked
		// before it is written; the Load3D hooks stop noting a queued load only when it is in. Only the builds whose site was read take
		// it, judged before any id is looked up (a missing id would stop the game); VR and every other build note it at Load3D
		void InstallStoreSite()
		{
			if (REL::Module::IsVR() || !SitesRead()) {
				SKSE::log::info("bodies: noted at Load3D (the store call is read on 1.5.97, 1.6.1170 and 1.7.104 only)");
				return;
			}
			auto&      trampoline = SKSE::GetTrampoline();
			const auto event = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(19304, 19731) }.address();
			const auto site = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(19303, 19730) }.address() + 0x106;
			// Dynamic Wards hooks the same call: whichever comes second chains to the first
			if (!LightKit::IsCallTo(site, event) || trampoline.free_size() < kStoreSiteBytes) {
				SKSE::log::warn(
					"bodies: Store3D's call into its loaded event was not found as read (this game's code has another shape) or the "
					"trampoline is full; a queued load is noted at Load3D");
				return;
			}
			StoreEvent::func = trampoline.write_call<5>(site, StoreEvent::thunk);
			gStoreHooked = true;
			SKSE::log::info("bodies: a queued load is noted at its store, on any thread (Store3D's event call, +0x{:X} in the exe)",
				site - REL::Module::get().base());
		}
	}

	namespace
	{
		// the function that adds a worn part's addon nodes and its three callers, on the builds whose sites were read (the Signatures row
		// 15704, SE 15527): judged before any id is looked up, since an id finds a function in any build but never an offset inside it
		struct PartSitePlan
		{
			std::uint64_t                                           function{ 0 };
			std::array<std::pair<std::uint64_t, std::ptrdiff_t>, 3> sites{};
		};

		[[nodiscard]] std::optional<PartSitePlan> PartSitesRead()
		{
			// the shared table first (SitesRead, which the trampoline request asks too); this one keeps only each build's ids and offsets
			if (REL::Module::IsVR() || !SitesRead()) {
				return std::nullopt;
			}
			const auto version = REL::Module::get().version();
			if (version == REL::Version{ 1, 5, 97, 0 }) {
				return PartSitePlan{ 15527, { { { 15501, 0xCBF }, { 15524, 0x193 }, { 15526, 0x1D7 } } } };
			}
			if (version == REL::Version{ 1, 6, 1170, 0 }) {
				return PartSitePlan{ 15704, { { { 15678, 0xE11 }, { 15701, 0x193 }, { 15703, 0x1D7 } } } };
			}
			if (version == REL::Version{ 1, 7, 104, 0 }) {
				return PartSitePlan{ 15704, { { { 15678, 0xE21 }, { 15701, 0x193 }, { 15703, 0x1D7 } } } };
			}
			return std::nullopt;
		}

		// all three or none: each must still be the game's own call onto that function (Light Placer hooks the function's entry, never a
		// call site, so its hook leaves them as they are)
		void InstallPartSites()
		{
			if (!gWatchTheirArt) {
				return;
			}
			const auto plan = PartSitesRead();
			if (!plan) {
				SKSE::log::info("their lights: this game's part calls were not read; a creature that comes is looked at for a few frames");
				return;
			}
			auto&                         trampoline = SKSE::GetTrampoline();
			const auto                    function = REL::Relocation<std::uintptr_t>{ REL::ID(plan->function) }.address();
			std::array<std::uintptr_t, 3> at{};
			bool                          found = trampoline.free_size() >= kPartSiteBytes;
			for (std::size_t i = 0; i < at.size(); ++i) {
				at[i] = REL::Relocation<std::uintptr_t>{ REL::ID(plan->sites[i].first) }.address() + plan->sites[i].second;
				found = found && LightKit::IsCallTo(at[i], function);
			}
			if (!found) {
				SKSE::log::warn(
					"their lights: a part call was not found as read (this game's code has another shape) or the trampoline is full; a creature that "
					"comes is looked at for a few frames");
				return;
			}
			PartAdded<0>::func = trampoline.write_call<5>(at[0], PartAdded<0>::thunk);
			PartAdded<1>::func = trampoline.write_call<5>(at[1], PartAdded<1>::thunk);
			PartAdded<2>::func = trampoline.write_call<5>(at[2], PartAdded<2>::thunk);
			gPartsHooked = true;
			SKSE::log::info("their lights: another mod's lights on a body are noted as each part is added (three calls)");
		}
	}

	void NoteLightMade(RE::TESObjectREFR* a_ref) noexcept
	{
		if (gWatchAbility.load(std::memory_order_relaxed) && a_ref) {
			Guarded("a light made on a creature", [a_ref]() { NoteTheirs(a_ref); });
		}
	}

	void InstallLights()
	{
		static Events events;
		if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
			holder->AddEventSink<RE::TESDeathEvent>(&events);
			holder->AddEventSink<RE::TESSpellCastEvent>(&events);
			holder->AddEventSink<RE::TESMagicEffectApplyEvent>(&events);
			holder->AddEventSink<RE::TESCombatEvent>(&events);
			holder->AddEventSink<RE::TESFurnitureEvent>(&events);
		}
		if (auto* player = RE::PlayerCharacter::GetSingleton()) {
			player->AsBGSActorCellEventSource()->AddEventSink(&events);
		}
		if (auto* ui = RE::UI::GetSingleton()) {
			ui->AddEventSink<RE::MenuOpenCloseEvent>(&events);
		}
		REL::Relocation<std::uintptr_t> vtbl{ RE::Character::VTABLE[0] };
		LightKit::HookVFunc(vtbl, 0x6A, Load3D::func, Load3D::thunk);
		LightKit::HookVFunc(vtbl, 0x6C, Set3D::func, Set3D::thunk);
		InstallStoreSite();
		// after Light Placer's own hook of this slot (its hooks go in at plugin load, ours at data load), so its lights are there; none with no file to answer
		gWatchTheirArt = OthersLightBodies();
		gWatchAbility = AnyAbilityLights();
		InstallPartSites();
		REL::Relocation<std::uintptr_t> art{ RE::ModelReferenceEffect::VTABLE[0] };
		if (gWatchTheirArt || AnyArtRows()) {
			LightKit::HookVFunc(art, 0x36, ArtInit::func, ArtInit::thunk);
		}
		if (AnyArtRows()) {
			LightKit::HookVFunc(art, 0x27, ArtDetach::func, ArtDetach::thunk);
		}
		gMainThread = REX::W32::GetCurrentThreadId();
		ShadowCut::Install(LeftOut);
		// VR's slot and walk were not read: its creatures keep their plain lights
		if (!REL::Module::IsVR()) {
			REL::Relocation<std::uintptr_t> omni{ RE::VTABLE_BSShadowParabolicLight[0] };
			LightKit::HookVFunc(omni, 0x10, CasterStep::func, CasterStep::thunk);
			LightKit::HookVFunc(omni, 0x0C, CasterHandedBack::func, CasterHandedBack::thunk);
		}
		if (AnyImpactRows()) {
			InstallImpactCopied();
		}
		SKSE::log::info("lights follow the game's events; their motion is the game's own dimmer controllers (light cap {})", Cap());
		InstallObjectLights();
	}

	void SaveLoading(bool a_loading) noexcept
	{
		gSaveLoading.store(a_loading, std::memory_order_release);
		if (a_loading) {
			// devbench's store counts are per loaded game
			for (auto& seen : gStoresSeen) {
				seen.store(0);
			}
		}
	}

	void DropLights()
	{
		std::vector<CastLeft> leaving;  // let go after the lock: an actor's last hold ends in our own body hook
		DropObjectLights();
		DropAll();
		ForgetWornLights();
		{
			std::scoped_lock l{ gNoted.lock };
			gNoted.loaded.clear();
			gNoted.died.clear();
			gNoted.cast.clear();
			gNoted.calm.clear();
			gNoted.notice.clear();
			gNoted.art.clear();
			gNoted.artOn.clear();
			gNoted.artOff.clear();
			gNoted.impactHang.clear();
			for (auto& one : gNoted.impactGone) {
				TakeImpact(one, LightKit::Scene());  // a light handed on is still in the scene: off, never only forgotten
			}
			gNoted.impactGone.clear();
			gNoted.worn.clear();
			gNoted.furniture.clear();
			leaving.swap(gNoted.castLights);
			gNoted.pick = false;
		}
		gLooking.clear();
		gWoken.clear();
		LightKit::Cost::Reset();
	}

	void LookAround()
	{
		static_cast<void>(Later("look around", []() {
			// the creatures loaded with the save sent no load event: what they wear is read here, once
			if (auto* lists = RE::ProcessLists::GetSingleton()) {
				for (auto& handle : lists->highActorHandles) {
					if (auto actor = handle.get(); actor && !RowsOf(actor.get()).empty()) {
						ReadWornLights(actor.get());
					}
				}
			}
			const auto s = SettingsNow();
			Pick(s, {}, true);
			PickCaster(s);
			LightArt({}, true);
			RearmArt();
			LookAtEveryone();
		}));
	}

	void ApplyNow(bool a_othersToo)
	{
		const auto s = SettingsNow();
		ApplySpellRecords(s);
		ApplyEnbShaderLights(s);
		RefreshStreams();
		// a body a queued load handed over is in no list until the game stores it: carried, as HangAgain carries it
		Arrivals still;
		for (const auto& [id, lit] : gLit) {
			if (lit.loading && lit.root) {
				still.insert_or_assign(id, lit.root);
			}
		}
		// a surge under way goes on, from where it was, on the lights made with the new settings
		std::vector<std::pair<RE::FormID, float>> casting;
		for (const auto& [id, lit] : gLit) {
			if (const auto ran = SurgeRan(lit)) {
				casting.emplace_back(id, *ran);
			}
		}
		auto* scene = LightKit::Scene();
		std::erase_if(gLit, [&](auto& a_entry) {
			if (Falling(a_entry.second, s) && RedressFall(a_entry.second, s)) {
				return false;
			}
			Drop(a_entry.second, scene);
			return true;
		});
		gLitCount = gLit.size();
		DropArt();
		Pick(s, still, false);
		for (const auto& [id, ran] : casting) {
			if (const auto it = gLit.find(id); it != gLit.end()) {
				StartSurge(it->second, s, ran);
			}
		}
		PickCaster(s);
		LightArt({}, true);
		RearmArt();
		RedressImpacts(s);
		ApplyObjects();
		// a switch: every creature's other lights follow at once, those Pick does not hold a light for too
		if (auto* lists = a_othersToo ? RE::ProcessLists::GetSingleton() : nullptr) {
			for (const auto* handles : { &lists->highActorHandles, &lists->middleHighActorHandles }) {
				for (auto& handle : *handles) {
					if (auto actor = handle.get(); actor && actor->Is3DLoaded() && CouldLight(actor.get())) {
						TheirLights(actor.get(), actor->Get3D(), s, gLit.contains(actor->GetFormID()));
					}
				}
			}
		}
	}

	std::size_t LitCount() { return gLitCount.load(); }

	std::uint32_t LitAbilitiesNoted() { return gLitAbilitiesNoted.load(); }

	std::uint32_t LightsHungAgain() { return gHungAgain.load(); }

	std::uint32_t CastLightsPutOut() { return gCastLightsOut.load(); }
	std::uint32_t StoresSeen(bool a_mainThread) { return gStoresSeen[a_mainThread ? 0 : 1].load(); }

	std::size_t ArtLitCount() { return gArtLit.size(); }

	std::size_t ImpactLitCount() { return gImpactCount.load(); }

	std::pair<std::uint64_t, RE::FormID> ImpactSeen() { return { gImpactSeen.load(std::memory_order_relaxed), gImpactLastRecord.load(std::memory_order_relaxed) }; }

	std::vector<std::string> ImpactModelsSeen()
	{
		std::scoped_lock l{ gImpactModelsLock };
		return gImpactModels;
	}

	void DressRowLight(RE::NiPointLight* a_light, std::size_t a_row, const Anima::Settings& a_s)
	{
		const auto& row = Rows()[a_row];
		Dress(a_light, row, RowStrength(row, a_s), a_s, PickedColor(a_row));
	}

	nlohmann::json LitReport()
	{
		auto        out = nlohmann::json::array();
		const auto& rows = Rows();
		for (const auto& [id, lit] : gLit) {
			auto actor = lit.actor.get();
			auto lights = nlohmann::json::array();
			for (const auto& one : lit.lights) {
				if (!one.light) {
					continue;
				}
				const auto& d = one.light->GetLightRuntimeData();
				const auto  w = one.light->world.translate;
				lights.push_back({ { "row", one.row < rows.size() ? rows[one.row].name : std::string() },
					{ "color", { d.diffuse.red, d.diffuse.green, d.diffuse.blue } }, { "fade", d.fade }, { "radius", d.radius.x },
					{ "at", { w.x, w.y, w.z } }, { "easeWaits", one.waits }, { "caster", one.light == gCaster.light }, { "hidden", one.light->GetAppCulled() } });
			}
			const bool casting = lit.castAt && std::chrono::duration<float>(Clock::now() - *lit.castAt).count() < Anima::gTuning.surgeSeconds;
			out.push_back({ { "formID", std::format("{:08X}", id) }, { "name", actor ? actor->GetName() : "" },
				{ "editorID", Po3Tweaks::EditorID(actor ? actor->GetActorBase() : nullptr) }, { "dying", lit.dying }, { "casting", casting }, { "notice", lit.notice }, { "lights", std::move(lights) } });
		}
		return out;
	}
}
