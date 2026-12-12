#include "state_all.h"
#include "fsm.h"
#include "controller.h"
#include "spdlog/cfg/helpers.h"
#include "struggle_game.h"
#include "form_cache.h"
#include "actor_util.h"
#include "sl_scenes.h"
#include "random.h"
#include "events.h"
#include "equip_hook.h"
#include "skyrim_util.h"
#include "console.h"
#include "serialization.h"
#include "restraints.h"
#include "spdlog/sinks/sink.h"

// Clean start, don't load data from save game (this is only guaranteed to work, if the player was in the idle state, when saving the game, otherwise
// ai packages may already have been assigned to npcs, which are not removed, if starting in the idle state) 
bool ModReset = false;
// Player cannot use objects, it didn't craft itself
bool SelfMadeEquipOnly = false;
// Reset all skills to 1
bool ResetSkills = false;

class RaceSexMenuCloseHook : public RE::BSTEventSink<RE::MenuOpenCloseEvent>, public singleton<RaceSexMenuCloseHook>
{
public:
	// Das Event wird gefeuert, wenn ein Menü geöffnet oder geschlossen wird
	virtual RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>* a_source) override
	{
		// Wir suchen nach dem "RaceSexMenu" und prüfen, ob es GESCHLOSSEN wird (a_event->opening ist false)
		if (a_event && a_event->menuName == RE::RaceSexMenu::MENU_NAME && !a_event->opening) {
			skyrim_util::reset_skills();
			if (a_source) {
				a_source->RemoveEventSink(this); // one time hook, only at new game
				logger::info("RaceSexMenuCloseHook hook removed");
			}
			logger::info("RaceSexMenuCloseHook reset all skills to 1");
		}
		return RE::BSEventNotifyControl::kContinue;
	}
};

class MenuOpenCloseHook : public RE::BSTEventSink<RE::MenuOpenCloseEvent>, public singleton<MenuOpenCloseHook>
{
public:
	// Das Event wird gefeuert, wenn ein Menü geöffnet oder geschlossen wird
	virtual RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>* a_source) override
	{
		if (!a_event)
			return RE::BSEventNotifyControl::kContinue;

		// Menu open
		if (a_event->opening) {
			if (a_event->menuName == RE::DialogueMenu::MENU_NAME) {
				auto* topicManager = RE::MenuTopicManager::GetSingleton();
				release_assert(topicManager);				
				if (auto refPtr = topicManager->speaker.get()) {
					if (auto* actor = refPtr->As<RE::Actor>()) {
						controller::controller::get_instance().on_dialogmenu_open(actor);
					}
				}
			}
		}
		else {
			if (a_event->menuName == RE::DialogueMenu::MENU_NAME) {
				logger::info("MenuOpenCloseHook dialog closed");
				controller::controller::get_instance().on_dialogmenu_close();
			}
		}

		return RE::BSEventNotifyControl::kContinue;
	}
};

class TopicInfoEventHandler : public RE::BSTEventSink<RE::TESTopicInfoEvent>, public singleton<TopicInfoEventHandler> {
public:
	RE::BSEventNotifyControl ProcessEvent(
		const RE::TESTopicInfoEvent* a_event,
		RE::BSTEventSource<RE::TESTopicInfoEvent>*) override {

		logger::trace("TopicInfoEventHandler::ProcessEvent");

		if (!a_event) {
			return RE::BSEventNotifyControl::kContinue;
		}

		// 1. Prüfen, ob das Topic gerade gestartet wurde (entspricht TIF Begin)
		if (a_event->type == RE::TESTopicInfoEvent::TopicInfoEventType::kTopicBegin) {
			logger::trace("TopicInfoEventHandler::ProcessEvent kTopicBegin");
			auto actor = a_event->speakerRef ? a_event->speakerRef->As<RE::Actor>() : nullptr;
			if (actor) {
				logger::trace("TopicInfoEventHandler::ProcessEvent calling controller, actor id {:08X} actor name {}, form id {:08X}", actor->GetFormID(),
					actor->GetActorBase() ? actor->GetActorBase()->GetName() : "", a_event->topicInfoFormID);
				controller::controller::get_instance().fn_topicinfo_begin(actor, a_event->topicInfoFormID);
			}
		}

		return RE::BSEventNotifyControl::kContinue;
	}
};



namespace main_loop {
	void install();
}

void LoggingTest() {
	/*auto logger = spdlog::get(a_logger_name);
	if (!logger) {
		auto def_logger = spdlog::default_logger();
		if (def_logger) {
			logger = std::make_shared<spdlog::logger>(a_logger_name,
				def_logger->sinks().begin(),
				def_logger->sinks().end());
			spdlog::initialize_logger(logger);
			//spdlog::register_logger(logger);
		}
	}*/
	event_chain::logger_custom::debug("event_chain::logger_custom");
}

void MiniUtil_OnDialogEnd(RE::StaticFunctionTag*, RE::Actor* akSpeaker)
{
	if (ModDisabled)
		return;
	//controller::controller::get_instance().on_dialog_end(akSpeaker);
}

bool MiniMolest_GetSceneParameters(RE::TESQuest* thisInstance, float handle)
{
	if (ModDisabled)
		return false;
	return controller::controller::get_instance().on_get_scene_parameters(thisInstance, handle);
}

bool MiniUtil_SetSceneThreadID(RE::StaticFunctionTag*, float handle, int32_t threadId)
{
	if (ModDisabled)
		return false;
	return controller::controller::get_instance().on_set_scene_thread_id(handle, threadId);
}

bool RegisterPapyrusFunctions(RE::BSScript::IVirtualMachine* vm)
{
	if (!vm) return false;

	vm->RegisterFunction("OnDialogEnd", "MiniUtil_Script", MiniUtil_OnDialogEnd);
	vm->RegisterFunction("GetSceneParameters", "MiniMolestMain_Script", MiniMolest_GetSceneParameters);
	vm->RegisterFunction("SetSceneThreadID", "MiniUtil_Script", MiniUtil_SetSceneThreadID);

	return true;
}

// ImGui
void __stdcall render_minigame() {
	minigame::struggle_game::get_instance().render();
}

bool __stdcall on_input_minigame(RE::InputEvent* a_event) {
	return minigame::struggle_game::get_instance().on_input(a_event);
}

void InitializeMCP() {
	if (!SKSEMenuFramework::IsInstalled()) {
		return;
	}

	SKSEMenuFramework::AddHudElement(render_minigame);
	SKSEMenuFramework::AddInputEvent(on_input_minigame);

	//SKSEMenuFramework::SetSection("MiniMolest");
	//SKSEMenuFramework::AddSectionItem("MiniMolest", render_ui);
}

// Skyrim Forms (to be exceuted after data loaded)
void InitializeForms() {
	auto dataHandler = RE::TESDataHandler::GetSingleton();
	if (!dataHandler) return;

	const char* modName = "MiniMolest.esp";

	form_cache::MiniMolestForceGreetOutcome = dataHandler->LookupForm<RE::TESGlobal>(0x00031354, modName);
	form_cache::MiniMolestForceGreetType = dataHandler->LookupForm<RE::TESGlobal>(0x00017E46, modName);
	form_cache::MiniMolestForceGreetPackage = dataHandler->LookupForm<RE::TESPackage>(0x000036CC, modName);
	form_cache::MiniMolestDoNothingPackage = dataHandler->LookupForm<RE::TESPackage>(0x0001CF49, modName);
	form_cache::MiniMolestAnimMarker = dataHandler->LookupForm<RE::TESObjectREFR>(0x0001CF48, modName);
	form_cache::MiniMolestForceGreetWithOneFollower = dataHandler->LookupForm<RE::TESPackage>(0x00054A62, modName);
	form_cache::MiniMolestForceGreetFollowerPackage = dataHandler->LookupForm<RE::TESPackage>(0x00054A61, modName);

	if (!form_cache::MiniMolestForceGreetOutcome
		|| !form_cache::MiniMolestForceGreetType
		|| !form_cache::MiniMolestForceGreetPackage
		|| !form_cache::MiniMolestDoNothingPackage
		|| !form_cache::MiniMolestAnimMarker
		|| !form_cache::MiniMolestForceGreetFollowerPackage
		|| !form_cache::MiniMolestForceGreetWithOneFollower
		)
	{
		logger::critical("Failed to load some forms from {}!", modName);
		ModDisabled = true;
	}
	else {
		logger::info("Successfully loaded forms from {}.", modName);
	}

	const char* sexLab = "SexLab.esm";
	form_cache::SexLabAnimatingFaction = dataHandler->LookupForm<RE::TESFaction>(0x0000E50F, sexLab);
	form_cache::SexLabPlayerSexFaction = dataHandler->LookupForm<RE::TESFaction>(0x0004E12F, sexLab);

	const char* sexLabAroused = "SexLabAroused.esm";
	form_cache::SLAArousalFaction = dataHandler->LookupForm<RE::TESFaction>(0x0003FC36, sexLabAroused);

	const char* ddAssets = "Devious Devices - Assets.esm";
	form_cache::g_zadLockable = dataHandler->LookupForm<RE::BGSKeyword>(0x003894, ddAssets);
	form_cache::g_zadGag = dataHandler->LookupForm<RE::BGSKeyword>(0x007EB8, ddAssets);
	form_cache::g_zadArmbinder = dataHandler->LookupForm<RE::BGSKeyword>(0x00CA3A, ddAssets);
	form_cache::g_zadYoke = dataHandler->LookupForm<RE::BGSKeyword>(0x02C531, ddAssets);

}

void InitializeSerialization(bool a_reset)
{
	// Deine internen Subtypes (als 4-Byte-Integers deklariert)
	enum class module_id_t : std::uint32_t {
		RandomGenerator = 'RNDM',
		Controller = 'CTRL',
	};

	auto serialization = SKSE::GetSerializationInterface();
	if (!serialization) {
		logger::error("Serialization Interface konnte nicht geladen werden!");
		return;
	}

	serialization->SetUniqueID('MMST');

	serialization->SetRevertCallback([](SKSE::SerializationInterface*) {
		if (ModDisabled)
			return;
		logger::debug("SKSE::RevertCallback");
		random::random::get_instance().reset();
		controller::controller::get_instance().revert();
	});

	serialization->SetSaveCallback([](SKSE::SerializationInterface* a_serde) {
		if (ModDisabled)
			return;

		logger::debug("SKSE::SaveCallback");
		if (!a_serde->OpenRecord('MMST', 1)) {
			logger::error("Konnte Haupt-Record nicht öffnen!");
			return;
		}

		auto module = module_id_t::RandomGenerator;
		a_serde->WriteRecordData(&module, sizeof(module));
		random::random::get_instance().serialize(a_serde);

		module = module_id_t::Controller;
		a_serde->WriteRecordData(&module, sizeof(module));
		controller::controller::get_instance().serialize(a_serde);
	});

	if (a_reset) {
		logger::info("Clean start, save game data ignored");
	} else {
		serialization->SetLoadCallback([](SKSE::SerializationInterface* a_serde) {
			if (ModDisabled)
				return;

			// assertion test
			//release_assert(a_serde == nullptr);

			//std::thread t1
			//{
			//	[] {
			//      // Breakpoint here, to examine spdlog initialization
			//		LoggingTest();
			//	}
			//};
			//t1.join();

			std::uint32_t type;
			std::uint32_t version;
			std::uint32_t length;

			logger::debug("SKSE::LoadCallback");
			// SKSE sucht nach unserem Haupt-Eintrag
			while (a_serde->GetNextRecordInfo(type, version, length)) {
				if (type == 'MMST' && version == 1) {
					logger::debug("Found record info of type 'MMST', length = {}", length);

					std::uint32_t bytesRead = 0;

					bool randomGeneratorRead = false;
					bool controllerRead = false;

					// Schleife läuft, solange wir noch nicht die gesamte 'length' des Records gelesen haben
					while (bytesRead < length) {
						std::uint32_t subTypeRaw = 0;
						if (!a_serde->ReadRecordData(&subTypeRaw, sizeof(subTypeRaw))) {
							break; // Fehler oder Ende des Records erreicht
						}
						bytesRead += sizeof(subTypeRaw);

						module_id_t currentSub = static_cast<module_id_t>(subTypeRaw);

						switch (currentSub) {
						case module_id_t::RandomGenerator:
							if (randomGeneratorRead) {
								logger::error("Save game contains multiple RandomGenerator records!");
							}
							bytesRead += random::random::get_instance().deserialize(a_serde);
							randomGeneratorRead = true;
							break;

						case module_id_t::Controller:
							if (controllerRead) {
								logger::error("Save game contains multiple Controller records!");
							}
							bytesRead += controller::controller::get_instance().deserialize(a_serde);
							controllerRead = true;
							break;

						default:
							logger::error("Unbekannter Subtype im MMST-Record gefunden!  bytesRead={},  randomGeneratorRead={}, controllerRead={}",
								bytesRead, randomGeneratorRead, controllerRead);
							return;
						}
					}
					if (bytesRead != length || randomGeneratorRead == false || controllerRead == false) {
						logger::error("Save game corruption! bytesRead={},  randomGeneratorRead={}, controllerRead={}",
							bytesRead, randomGeneratorRead, controllerRead);
					}
					logger::info("Record 'MMST' read from save game.");
				}
			}

			});
	}
}

void RegisterForModEvents() {
	if (ModDisabled)
		return;
	auto eventSource = SKSE::GetModCallbackEventSource();
	if (eventSource) {
		// Wir fügen unseren Callback hinzu.
		// Wichtig: Die Engine löscht diese Zuweisung bei jedem Ladebildschirm!
		eventSource->AddEventSink(&controller::controller::get_instance());
		logger::info("Erfolgreich für Framework Mod Events registriert.");
	}
}

// 3. Der Message Listener
void OnSKSEMessage(SKSE::MessagingInterface::Message* a_msg)
{
	switch (a_msg->type) {
	case SKSE::MessagingInterface::kPostLoad: { // after plugin (.dll) has been loaded
		InitializeSerialization(ModReset);
		RegisterForModEvents();
		Frontier1 = FrontierAPI::Get();
		logger::info("Frontier1 = {}", (Frontier1 ? "available" : "not available"));
	}
		break;

	case SKSE::MessagingInterface::kDataLoaded: // after all esm/esp/etc. have been loaded
		InitializeForms();
		actor_util::internal::initialize();
		main_loop::install();
		console::RegisterFreezeTimeCommand();
		if (SelfMadeEquipOnly) {
			//equip::equip_event_listener::Register();
			equip::crafting_handler::Register();
			logger::info("Installed crafting_handler");
		}
		if (auto ui = RE::UI::GetSingleton()) {
			ui->GetEventSource<RE::MenuOpenCloseEvent>()->AddEventSink(&MenuOpenCloseHook::get_instance());
			logger::info("MenuOpenCloseHook installed");
		}
		if (auto* eventSourceHolder = RE::ScriptEventSourceHolder::GetSingleton()) {
			eventSourceHolder->GetEventSource<RE::TESTopicInfoEvent>()->AddEventSink(&TopicInfoEventHandler::get_instance());
			SKSE::log::info("TopicInfoEventHandler erfolgreich registriert.");
		}
		serialization::save_blocker::detail::install_hook();
		break;

	case SKSE::MessagingInterface::kNewGame: {
		random::random::get_instance().new_game();
		RegisterForModEvents();
		auto ui = RE::UI::GetSingleton();
		if (ui && ResetSkills) {
			ui->GetEventSource<RE::MenuOpenCloseEvent>()->AddEventSink(&RaceSexMenuCloseHook::get_instance());
			logger::info("RaceSexMenuCloseHook hook installed");
		}}
		break;
	case SKSE::MessagingInterface::kPreLoadGame: {
		auto ui = RE::UI::GetSingleton();
		if (ui) {
			ui->GetEventSource<RE::MenuOpenCloseEvent>()->RemoveEventSink(&RaceSexMenuCloseHook::get_instance());
			logger::info("RaceSexMenuCloseHook remove hook called");
		}}
		break;
	}
}

void InitializeLogging(std::optional<CSimpleIniA*> a_ini)
{
	event_chain::logger_custom::init_logger();
	fsm::logger_custom::init_logger();
	animation::logger_custom::init_logger();
	controller::logger_custom::init_logger();
	scanner::logger_custom::init_logger();

	spdlog::level::level_enum global_level = spdlog::level::info;
	std::string cfg_string = "";

	if (a_ini.has_value()) {
		CSimpleIniA& ini = *a_ini.value();
		const char* global_level_str = ini.GetValue("Config", "LogLevel", "info");
		logger::info("global_level_str = {}", global_level_str);
		cfg_string = global_level_str;

		const char* default_pattern = "[%T.%f] [%=5t] [%n] [%L] %v";
		const char* custom_pattern = ini.GetValue("Config", "LogPatternFormat", default_pattern);

		//if (auto def_logger = spdlog::default_logger()) {
		//	for (auto& sink : def_logger->sinks()) {
		//		sink->set_pattern(custom_pattern);
		//	}
		//}
		spdlog::set_pattern(custom_pattern);

		// 2. Alle Custom-Logger aus der Sektion [LogLevels] auslesen
		CSimpleIniA::TNamesDepend keys;
		if (ini.GetAllKeys("LogLevels", keys)) {
			for (const auto& key : keys) {
				const char* custom_level = ini.GetValue("LogLevels", key.pItem, "info");
				// Format anfügen: ,logger_name=level
				cfg_string += std::format(",{}={}", key.pItem, custom_level);
			}
		}
	}
	else {
		logger::info("InitializeLogging no ini, using defaults");
		cfg_string = "info"; // Fallback

		// Fallback-Pattern für den Fehlerfall
		if (auto def_logger = spdlog::default_logger()) {
			for (auto& sink : def_logger->sinks()) {
				sink->set_pattern("[%T.%f] [%n] [%L] %v");
			}
		}
	}

	// 3. Magierunde: spdlog konfigurieren!
	// Übergibt z.B.: "info,event_chain=debug,network=err"
	logger::info("InitializeLogging cfg_string = {}", cfg_string);
	spdlog::cfg::helpers::load_levels(cfg_string);

	event_chain::logger_custom::debug("event_chain::logger_custom");
	fsm::logger_custom::debug("fsm::logger_custom");
	animation::logger_custom::debug("animation::logger_custom");
	controller::logger_custom::debug("controller::logger_custom");
	scanner::logger_custom::debug("scanner::logger_custom");
}


// Der SKSE Einstiegspunkt
extern "C" __declspec(dllexport) bool SKSEPlugin_Load(const SKSE::LoadInterface* a_skse) {
	SKSE::Init(a_skse, SKSE::InitInfo{.logRotate=1});

	const char* const ini_name = "data/skse/plugins/MiniUtil.ini";
	CSimpleIniA ini;
	SI_Error err = ini.LoadFile(ini_name);
	if (err == SI_OK) {
		InitializeLogging(&ini);
		ModDisabled = ini.GetLongValue("Config", "ModDisabled", 0);
		ModReset = ini.GetLongValue("Config", "ModReset", 0);
		logger::info("ModReset = {}", ModReset);
		ResetSkills = ini.GetLongValue("Config", "ResetSkills", 0);
		logger::info("ResetSkills = {}", ResetSkills);
		SelfMadeEquipOnly = ini.GetLongValue("Config", "SelfMadeEquipOnly", 0);
		logger::info("SelfMadeEquipOnly = {}", SelfMadeEquipOnly);
		ModTesting = ini.GetLongValue("Config", "ModTesting", 0);
		logger::info("ModTesting = {}", ModTesting);

		float& baseGain = restraints::escape_system::get_instance()._base_gain;
		baseGain = ini.GetDoubleValue("Restraints", "EscapeBaseGain", (float)baseGain);
		float& levelMult = restraints::escape_system::get_instance()._level_mult;
		levelMult = ini.GetDoubleValue("Restraints", "EscapeLevelMult", (float)levelMult);
		float& gainMult = restraints::escape_system::get_instance()._gain_mult;
		gainMult = ini.GetDoubleValue("Restraints", "EscapeGainMult", (float)gainMult);
	}
	else
		InitializeLogging(std::nullopt);

	auto* messaging = SKSE::GetMessagingInterface();
	if (messaging) {
		messaging->RegisterListener(OnSKSEMessage);
	}

	InitializeMCP();

	auto* papyrus = SKSE::GetPapyrusInterface();
	if (papyrus) {
		papyrus->Register(RegisterPapyrusFunctions);
	}

	// Memory for hooks
	SKSE::AllocTrampoline(1400);

	restraints::InstallHooks();

	return true;
}
