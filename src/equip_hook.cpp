#include "equip_hook.h"

namespace equip {

	RE::ExtraDataList* create_ExtraDataList()
	{
		const bool isNewAE = REL::Module::IsAE() &&
			REL::Module::get().version() >= SKSE::RUNTIME_SSE_1_6_629;
		const std::size_t size = isNewAE ? 0x20 : 0x18;

		auto* mem = RE::MemoryManager::GetSingleton()->Allocate(size, 0, false);
		std::memset(mem, 0, size);

		auto* list = static_cast<RE::ExtraDataList*>(mem);

		// Ruft den nativen Engine-Konstruktor auf (setzt auf AE 1.6.629+ den VTable-Pointer an Offset 0x00)
		using ctor_t = RE::ExtraDataList* (*)(RE::ExtraDataList*);
		static REL::Relocation<ctor_t> ctor{ RELOCATION_ID(11437, 11583) };
		return ctor(list);
	}

	void crafting_handler::Register() {
		if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
			holder->AddEventSink(&get_instance());
		}
	}

	RE::BSEventNotifyControl crafting_handler::ProcessEvent(
		const RE::TESContainerChangedEvent* a_event,
		RE::BSTEventSource<RE::TESContainerChangedEvent>*)
	{
		if (!a_event) {
			return RE::BSEventNotifyControl::kContinue;
		}

		// 1. Wurde das Item dem Spieler (0x14) aus dem Nichts (0x0) hinzugefügt?
		if (a_event->newContainer != 0x14 || a_event->oldContainer != 0) {
			return RE::BSEventNotifyControl::kContinue;
		}

		// 2. Ist gerade das Crafting Menu (Schmiede, Gerbgestell, etc.) offen?
		auto* ui = RE::UI::GetSingleton();
		if (!ui || !ui->IsMenuOpen(RE::CraftingMenu::MENU_NAME)) {
			return RE::BSEventNotifyControl::kContinue;
		}

		auto* form = RE::TESForm::LookupByID(a_event->baseObj);
		if (!form || (!form->Is(RE::FormType::Weapon) && !form->Is(RE::FormType::Armor))) {
			return RE::BSEventNotifyControl::kContinue;
		}

		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* invChanges = player ? player->GetInventoryChanges() : nullptr;
		if (!invChanges || !invChanges->entryList) {
			return RE::BSEventNotifyControl::kContinue;
		}

		// 3. Passenden Eintrag im Inventar suchen und ExtraOwnership setzen
		auto* playerBase = player->GetActorBase();
		for (auto* entry : *invChanges->entryList) {
			if (!entry || entry->object != form) {
				continue;
			}

			if (!entry->extraLists) {
				entry->extraLists = new RE::BSSimpleList<RE::ExtraDataList*>();
			}

			// Prüfen, ob bereits eine ExtraDataList ohne Ownership existiert (das frisch geschmiedete Item)
			RE::ExtraDataList* targetList = nullptr;
			for (auto* xList : *entry->extraLists) {
				if (xList && !xList->HasType(RE::ExtraDataType::kOwnership)) {
					targetList = xList;
					break;
				}
			}

			// Falls der Stack bisher gar keine ExtraDataList hatte, eine neue anlegen
			if (!targetList) {
				targetList = create_ExtraDataList();
				entry->extraLists->push_front(targetList);
			}

			//if (!targetList) {
			//	// 1. Laufzeit-Größe bestimmen: AE (ab 1.6.629) = 0x20, SE (1.5.97) & VR = 0x18
			//	const std::size_t size = (REL::Module::IsAE() && REL::Module::get().version() >= REL::Version(1, 6, 629, 0))
			//		? 0x20
			//		: 0x18;

			//	auto* mem = RE::MemoryManager::GetSingleton()->Allocate(size, 0, false);
			//	std::memset(mem, 0, size);
			//	targetList = static_cast<RE::ExtraDataList*>(mem);

			//	// 2. Auf AE (1.6.629+) den virtuellen Destruktor-VTable-Pointer an Offset 0x00 setzen
			//	if (size == 0x20) {
			//		RE::stl::emplace_vtable(reinterpret_cast<RE::BaseExtraList*>(targetList));
			//	}

			//	entry->extraLists->push_front(targetList);
			//}

			targetList->SetOwner(playerBase);
			break;
		}

		return RE::BSEventNotifyControl::kContinue;
	}


	// Check via NEIF didn't work (I don't understand this), so we check via TESDataHandler instead
	bool IsSurvivalModItem_ViaDataHandler(RE::TESForm* a_form)
	{
		if (!a_form) return false;

		auto* dataHandler = RE::TESDataHandler::GetSingleton();
		if (!dataHandler) return false;

		// 1. Extrahiere den Mod-Index aus der FormID (oberstes Byte)
		// Bei einer ID wie 0x1204103d schiebt das den Wert um 24 Bits nach rechts -> 0x12
		uint8_t modIndex = static_cast<uint8_t>((a_form->formID & 0xFF000000) >> 24);

		// 2. Spezialfall: Dynamische Laufzeit-Objekte (z.B. In-Game geschmiedet) beginnen mit 0xFF
		if (modIndex == 0xFF) return false;

		// 3. Spezialfall: Light-Plugins (FE:XXX). Falls Campfire/Hunterborn als ESL laufen würden:
		if (modIndex == 0xFE) {
			// Bei ESLs sind die nächsten 12 Bits (Bits 12-23) der Light-Mod-Index
			uint16_t lightModIndex = static_cast<uint16_t>((a_form->formID & 0x00FFF000) >> 12);

			// Prüfe, ob dieser Index zu Campfire oder Hunterborn gehört
			auto campfireIndex = dataHandler->GetLoadedLightModIndex("Campfire.esm");
			if (campfireIndex && *campfireIndex == lightModIndex) return true;

			auto hunterbornIndex = dataHandler->GetLoadedLightModIndex("Hunterborn.esp");
			if (hunterbornIndex && *hunterbornIndex == lightModIndex) return true;

			// Also allow cc fishing (fishing rod)
			auto fishingIndex = dataHandler->GetLoadedLightModIndex("ccBGSSSE001-Fish.esm");
			if (fishingIndex && *fishingIndex == lightModIndex) return true;

			return false;
		}

		// 4. Standardfall für normale ESM/ESP (wie deine 0x12):
		// Hole die Indizes, an denen Campfire und Hunterborn in DIESEM Savegame geladen sind
		auto campfireIndex = dataHandler->GetLoadedModIndex("Campfire.esm");
		if (campfireIndex && *campfireIndex == modIndex) {
			return true;
		}

		auto hunterbornIndex = dataHandler->GetLoadedModIndex("Hunterborn.esp");
		if (hunterbornIndex && *hunterbornIndex == modIndex) {
			return true;
		}

		// Also allow cc fishing (fishing rod)
		auto fishingIndex = dataHandler->GetLoadedModIndex("ccBGSSSE001-Fish.esm");
		if (fishingIndex && *fishingIndex == modIndex) return true;

		// DD Devices (device is equipped two times, first the inventory item, and second the rendered item, both checks must pass)
		auto ddIndex = dataHandler->GetLoadedModIndex("Devious Devices - Assets.esm");
		logger::info("IsSurvivalModItem_ViaDataHandler ddIndex = {}, modIndex = {}", ddIndex.has_value() ? ddIndex.value() : 0, modIndex);
		if (ddIndex && *ddIndex == modIndex) return true;

		ddIndex = dataHandler->GetLoadedModIndex("Devious Devices - Integration.esm");
		logger::info("IsSurvivalModItem_ViaDataHandler ddIndex = {}, modIndex = {}", ddIndex.has_value() ? ddIndex.value() : 0, modIndex);
		if (ddIndex && *ddIndex == modIndex) return true;

		ddIndex = dataHandler->GetLoadedModIndex("Devious Devices - Expansion.esm");
		logger::info("IsSurvivalModItem_ViaDataHandler ddIndex = {}, modIndex = {}", ddIndex.has_value() ? ddIndex.value() : 0, modIndex);
		if (ddIndex && *ddIndex == modIndex) return true;

		ddIndex = dataHandler->GetLoadedModIndex("Devious Devices - Contraptions.esm");
		logger::info("IsSurvivalModItem_ViaDataHandler ddIndex = {}, modIndex = {}", ddIndex.has_value() ? ddIndex.value() : 0, modIndex);
		if (ddIndex && *ddIndex == modIndex) return true;

		return false;
	}

	bool PlayerCanCraftAmmo(RE::TESBoundObject* a_ammo)
	{
		if (!a_ammo || !a_ammo->IsAmmo()) return false;

		auto* dataHandler = RE::TESDataHandler::GetSingleton();
		if (!dataHandler) return false;

		auto* player = RE::PlayerCharacter::GetSingleton();

		// Wir holen uns das Array als generische TESForm-Pointer, um den Linker zu umgehen
		// BGSConstructibleObject hat den nativer FormType 47 (kCOBJ)
		const auto& genericForms = dataHandler->GetFormArray(RE::FormType::ConstructibleObject);

		for (auto* form : genericForms) {
			if (!form) continue;

			// Wir casten den Pointer manuell (ohne dynamic_cast, um vtable-Lookups zu vermeiden)
			// Da wir vorher nach FormType::ConstructibleObject gefiltert haben, ist das absolut sicher.
			auto* recipe = reinterpret_cast<RE::BGSConstructibleObject*>(form);

			if (recipe && recipe->createdItem == a_ammo) {

				// Wenn das Rezept keine Bedingungen hat, darf es jeder herstellen
				// Wir greifen direkt auf das struct-Mitglied "conditions" zu
				if (!recipe->conditions.head) {
					return true;
				}

				// Um den Linker-Fehler bei conditions.IsTrue(...) zu umgehen, 
				// nutzen wir den manuellen Weg, den IsTrue intern aufruft, 
				// oder weichen (falls vorhanden) auf den rohen Node-Check aus.
				// Falls das immer noch linkt, evaluieren wir die Nodes direkt:
				auto* currentNode = recipe->conditions.head;
				bool conditionsMet = true;
				//RE::TESConditionItem
				while (currentNode) {
					// Wir rufen die Node-eigene vtable-Funktion auf, die fast immer exportiert ist,
					// oder lassen die Engine die Auswertung machen.
					// Falls du auf Nummer sicher gehen willst, rufen wir hier die native Funktion auf:
					RE::ConditionCheckParams parms(player, player);
					if (!currentNode->IsTrue(parms)) {
						conditionsMet = false;
						break;
					}
					currentNode = currentNode->next;
				}

				if (conditionsMet) {
					return true;
				}
			}
		}

		return false;
	}

	/*
	RE::BSEventNotifyControl equip_event_listener::ProcessEvent(const RE::TESEquipEvent* a_event, RE::BSTEventSource<RE::TESEquipEvent>*)
	{
		logger::info("EquipEventListener called");
		if (!a_event || !a_event->actor || !a_event->actor->IsPlayerRef()) {
			return RE::BSEventNotifyControl::kContinue;
		}

		// a_event->equipped ist true, wenn das Item GERADE angelegt wurde
		if (a_event->equipped) {
			auto* player = RE::PlayerCharacter::GetSingleton();
			release_assert(player);
			auto* boundObj = RE::TESForm::LookupByID<RE::TESBoundObject>(a_event->baseObject);
			if (!boundObj) return RE::BSEventNotifyControl::kContinue;

			// Only allow ammo the player can craft itself
			if (boundObj->IsAmmo()) {
				if (!PlayerCanCraftAmmo(boundObj)) {
					auto* equipManager = RE::ActorEquipManager::GetSingleton();
					if (equipManager) {
						equipManager->UnequipObject(player, boundObj, nullptr, 1, nullptr, true, false, false, false);
						RE::SendHUDMessage::ShowHUDMessage("You are too unexperienced to use these ammo!");
					}
				}
			}
			else if (boundObj->IsWeapon() || boundObj->IsArmor() || boundObj->Is(RE::FormType::AlchemyItem)) {

				// Hier greift deine Heuristik! 
				// ACHTUNG: Bei diesem Event müssen wir die ExtraData über das Inventar des Players holen,
				// da das Event selbst leider keine ExtraDataList mitliefert:
				bool isAllowed = false;
				auto inventory = player->GetInventory();

				for (const auto& [item, data] : inventory) {
					if (item != boundObj)
						continue;

					auto* entryData = data.second.get();

					// 1. Check für die Alchemie (Tränke/Gifte) greift direkt über das Objekt (keine ExtraData nötig)
					if (boundObj->Is(RE::FormType::AlchemyItem)) {
						std::uint32_t formID = boundObj->GetFormID();
						if ((formID & 0xFF000000) == 0xFF000000) {
							isAllowed = true; // Selbst gebrauter Trank (Runtime ID)
						}
					}

					// 2. Check für Waffen und Rüstungen ohne ExtraDataList
					if (entryData && !entryData->extraLists) {
						// Kleidung ohne Rüstungswert immer zulassen, sofern ohne Basis Verzauberung (nur Spieler Verzauberungen zulässig)
						auto* armor = boundObj->As<RE::TESObjectARMO>();
						if (armor && armor->GetArmorRating() == 0 && armor->formEnchanting == nullptr) {
							isAllowed = true;
						}
					}

					// 2. Check für Waffen und Rüstungen über die ExtraDataList
					if (entryData && entryData->extraLists) {

						for (auto* extraList : *entryData->extraLists) {
							if (!extraList) continue;

							// A) Schleifstein / Werktisch (Bereits erfolgreich getestet!)
							if (extraList->HasType(RE::ExtraDataType::kHealth)) {
								auto* extraHealth = extraList->GetByType<RE::ExtraHealth>();
								if (extraHealth && extraHealth->health > 1.0f) {
									isAllowed = true;
									break;
								}
							}

							// B) Arkaner Verzauberer (Spieler-Verzauberung)
							if (extraList->HasType(RE::ExtraDataType::kEnchantment)) {
								auto* extraEnchant = extraList->GetByType<RE::ExtraEnchantment>();
								if (extraEnchant && extraEnchant->enchantment) {
									std::uint32_t enchantFormID = extraEnchant->enchantment->GetFormID();

									// Wenn die Verzauberung selbst vom Spieler erstellt wurde, beginnt ihre ID mit 0xFF
									if ((enchantFormID & 0xFF000000) == 0xFF000000) {
										isAllowed = true;
										break;
									}
								}
							}
							else {
								// Kleidung ohne Rüstungswert immer zulassen, sofern ohne Basis Verzauberung (nur Spieler Verzauberungen zulässig)
								auto* armor = boundObj->As<RE::TESObjectARMO>();
								if (armor && armor->GetArmorRating() == 0 && armor->formEnchanting == nullptr) {
									isAllowed = true;
								}
							}

							// C) Frisch geschmiedet (Deine kTextDisplayData-Heuristik)
							if (extraList->HasType(RE::ExtraDataType::kTextDisplayData)) {
								auto* extraText = extraList->GetByType<RE::ExtraTextDisplayData>();
								if (extraText) {
									if (extraText->customNameLength > 0 ||
										extraText->displayName == nullptr ||
										std::strcmp(extraText->displayName.c_str(), boundObj->GetName()) == 0) {
										isAllowed = true;
										break;
									}
								}
							}
						}
					}
					
					// Check for Campfire or Hunterborn items based on Editor ID
					logger::info("Checking for Campfire or Hunterborn item");
					if (IsSurvivalModItem_ViaDataHandler(boundObj)) {
						logger::info("Detected Campfire or Hunterborn item");
						isAllowed = true;
					}
					
					break; // was item == boundObj, can stop loop
				}

				// Wenn nicht erlaubt, ziehen wir es dem Spieler sofort wieder aus!
				if (!isAllowed) {
					auto* equipManager = RE::ActorEquipManager::GetSingleton();
					if (equipManager) {
						// Unequip-Befehl erzwingen
						equipManager->UnequipObject(player, boundObj, nullptr, 1, nullptr, true, false, false, false);
						RE::SendHUDMessage::ShowHUDMessage("You don't know how to use this!");
					}
				}
			}
		}

		return RE::BSEventNotifyControl::kContinue;
	}
	*/

RE::BSEventNotifyControl equip_event_listener::ProcessEvent(const RE::TESEquipEvent* a_event, RE::BSTEventSource<RE::TESEquipEvent>*)
{
	logger::info("EquipEventListener called");
	if (!a_event || !a_event->actor || !a_event->actor->IsPlayerRef()) {
		return RE::BSEventNotifyControl::kContinue;
	}

	// a_event->equipped ist true, wenn das Item GERADE angelegt wurde
	if (a_event->equipped) {
		auto* player = RE::PlayerCharacter::GetSingleton();
		release_assert(player);
		auto* boundObj = RE::TESForm::LookupByID<RE::TESBoundObject>(a_event->baseObject);
		if (!boundObj) return RE::BSEventNotifyControl::kContinue;

		// Only allow ammo the player can craft itself
		if (boundObj->IsAmmo()) {
			if (!PlayerCanCraftAmmo(boundObj)) {
				auto* equipManager = RE::ActorEquipManager::GetSingleton();
				if (equipManager) {
					equipManager->UnequipObject(player, boundObj, nullptr, 1, nullptr, true, false, false, false);
					RE::SendHUDMessage::ShowHUDMessage("You are too unexperienced to use these ammo!");
				}
			}
		}
		else if (boundObj->IsWeapon() || boundObj->IsArmor() || boundObj->Is(RE::FormType::AlchemyItem)) {

			bool isAllowed = false;
			auto* playerBase = player->GetActorBase();
			auto inventory = player->GetInventory();

			for (const auto& [item, data] : inventory) {
				if (item != boundObj)
					continue;

				auto* entryData = data.second.get();

				// 1. Check für die Alchemie (Tränke/Gifte)
				if (boundObj->Is(RE::FormType::AlchemyItem)) {
					std::uint32_t formID = boundObj->GetFormID();
					if ((formID & 0xFF000000) == 0xFF000000) {
						isAllowed = true;
					}
				}

				// 2. Check für Kleidung ohne Rüstungswert und ohne Basis-Verzauberung (gilt mit & ohne ExtraDataList)
				if (auto* armor = boundObj->As<RE::TESObjectARMO>()) {
					if (armor->GetArmorRating() == 0 && armor->formEnchanting == nullptr) {
						isAllowed = true;
					}
				}

				// 3. Check für Waffen und Rüstungen über die ExtraDataList
				if (!isAllowed && entryData && entryData->extraLists) {
					logger::info("[EquipCheck] Item '{}' ({:08X}) hat {} ExtraDataList(s)",
						boundObj->GetName(), boundObj->GetFormID(), entryData->extraLists->size());

					for (auto* extraList : *entryData->extraLists) {
						if (!extraList) continue;

						// Nur die ExtraDataList prüfen, die tatsächlich gerade getragen/angelegt wird!
						if (!extraList->GetWorn()) {
							logger::info("[EquipCheck]  -> ExtraDataList übersprungen (nicht GetWorn)");
							continue;
						}

						// NEU: Selbst geschmiedet / hergestellt (ExtraOwnership == PlayerBase)
						if (extraList->HasType(RE::ExtraDataType::kOwnership)) {
							auto* owner = extraList->GetOwner();
							logger::info("[EquipCheck]  -> kOwnership gefunden! Owner={:08X} (PlayerBase={:08X})",
								owner ? owner->GetFormID() : 0,
								playerBase ? playerBase->GetFormID() : 0);

							if (owner && owner == playerBase) {
								logger::info("[EquipCheck]  -> ERLAUBT via ExtraOwnership!");
								isAllowed = true;
								break;
							}
						}
						else {
							logger::info("[EquipCheck]  -> GetWorn()-ExtraDataList hat KEIN kOwnership");
						}

						// A) Schleifstein / Werktisch (Bereits erfolgreich getestet!)
						if (extraList->HasType(RE::ExtraDataType::kHealth)) {
							auto* extraHealth = extraList->GetByType<RE::ExtraHealth>();
							if (extraHealth && extraHealth->health > 1.0f) {
								isAllowed = true;
								break;
							}
						}

						// B) Arkaner Verzauberer (Spieler-Verzauberung)
						if (extraList->HasType(RE::ExtraDataType::kEnchantment)) {
							auto* extraEnchant = extraList->GetByType<RE::ExtraEnchantment>();
							if (extraEnchant && extraEnchant->enchantment) {
								std::uint32_t enchantFormID = extraEnchant->enchantment->GetFormID();
								if ((enchantFormID & 0xFF000000) == 0xFF000000) {
									isAllowed = true;
									break;
								}
							}
						}
					}
				}
				else if (!isAllowed) {
					logger::info("[EquipCheck] Item '{}' ({:08X}) hat KEINE ExtraDataList",
						boundObj->GetName(), boundObj->GetFormID());
				}

				// 4. Check for Campfire or Hunterborn items based on Editor ID
				if (!isAllowed) {
					logger::info("Checking for Campfire or Hunterborn item");
					if (IsSurvivalModItem_ViaDataHandler(boundObj)) {
						logger::info("Detected Campfire or Hunterborn item");
						isAllowed = true;
					}
				}

				break;
			}

			// Wenn nicht erlaubt, ziehen wir es dem Spieler sofort wieder aus!
			if (!isAllowed) {
				auto* equipManager = RE::ActorEquipManager::GetSingleton();
				if (equipManager) {
					equipManager->UnequipObject(player, boundObj, nullptr, 1, nullptr, true, false, false, false);
					RE::SendHUDMessage::ShowHUDMessage("You don't know how to use this!");
				}
			}
		}
	}

	return RE::BSEventNotifyControl::kContinue;
}



	void equip_event_listener::Register()
	{
		auto* scriptEventSourceHolder = RE::ScriptEventSourceHolder::GetSingleton();
		if (scriptEventSourceHolder) {
			scriptEventSourceHolder->AddEventSink<RE::TESEquipEvent>(&get_instance());
		}
	}



}
