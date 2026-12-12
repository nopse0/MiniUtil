#include "detours/detours.h"
#include "form_cache.h"
#include "equip_hook.h"
#include "restraints.h"

namespace restraints
{
    bool IsLockedRestraint(RE::Actor* a_actor, RE::TESBoundObject* a_object)
    {
        if (!a_actor || !a_object || !form_cache::g_zadLockable) {
            return false;
        }

        if (const auto* kwForm = a_object->As<RE::BGSKeywordForm>()) {
            return kwForm->HasKeyword(form_cache::g_zadLockable);
        }

        return false;
    }

    bool UnequipObjectHook::thunk(
        RE::ActorEquipManager* a_self,
        RE::Actor* a_actor,
        RE::TESBoundObject* a_object,
        RE::ExtraDataList* a_extraData,
        std::uint32_t a_count,
        const RE::BGSEquipSlot* a_slot,
        bool a_queueEquip,
        bool a_forceEquip,
        bool a_playSounds,
        bool a_applyNow,
        const RE::BGSEquipSlot* a_slotToReplace)
    {
        if (!a_forceEquip && !_bypass_lock && IsLockedRestraint(a_actor, a_object)) {
            if (!escape_system::get_instance().AttemptStruggle(a_actor, a_object)) {
                return false;  // Still bound -> cancel unequip
            }
            //if (a_actor->IsPlayerRef()) {
            //    RE::SendHUDMessage::ShowHUDMessage("You cannot remove this restraint.");
            //}
            //return false;  // Return false to indicate unequip failed/was rejected
        }

        return func(a_self, a_actor, a_object, a_extraData, a_count, a_slot,
            a_queueEquip, a_forceEquip, a_playSounds, a_applyNow, a_slotToReplace);
    }

    bool HasWornKeyword(RE::Actor* a_actor, RE::BGSKeyword* a_keyword)
    {
        if (!a_actor || !a_keyword) {
            return false;
        }

        // Check worn armor/clothing efficiently via BipedAnim or inventory changes
        const auto inv = a_actor->GetInventory([](RE::TESBoundObject& a_obj) {
            return a_obj.IsArmor();
            });

        for (const auto& [obj, data] : inv) {
            if (data.second && data.second->IsWorn()) {
                if (const auto* kwForm = obj->As<RE::BGSKeywordForm>(); kwForm && kwForm->HasKeyword(a_keyword)) {
                    return true;
                }
            }
        }
        return false;
    }

    bool CanEquipWithRestraints(RE::Actor* a_actor, RE::TESBoundObject* a_object, const RE::BGSEquipSlot* a_slot)
    {
        if (!a_actor || !a_object) {
            return true;
        }

        // Always allow equipping another restraint (so belts/gags/collars can still be put on a bound actor)
        if (const auto* kwForm = a_object->As<RE::BGSKeywordForm>(); kwForm && kwForm->HasKeyword(form_cache::g_zadLockable)) {
            return true;
        }

        // Rule 1: Heavy Bondage (Armbinder, Yoke, Straitjacket, etc.)
        if (HasWornKeyword(a_actor, form_cache::g_zadArmbinder) || HasWornKeyword(a_actor, form_cache::g_zadYoke)) {
            // Block weapons, torches, scrolls, potions/food (optional), and hand spells
            if (a_object->IsWeapon() || a_object->Is(RE::FormType::Light) || a_object->Is(RE::FormType::Scroll)) {
                return false;
            }
            if (a_object->Is(RE::FormType::Spell)) {
                // Allow Voice/Shout powers if not gagged, block Left/Right hand spells
                const auto* voiceSlot = RE::TESForm::LookupByID<RE::BGSEquipSlot>(0x00025BEE);
                if (a_slot != voiceSlot) {
                    return false;
                }
            }
            // Block equipping any standard clothing/armor (including slot 32 Body) while hands are bound
            if (a_object->IsArmor()) {
                return false;
            }
        }

        // Rule 2: Gag blocks Shouts / Voice powers and Alchemy (potions/food)
        if (HasWornKeyword(a_actor, form_cache::g_zadGag)) {
            const auto* voiceSlot = RE::TESForm::LookupByID<RE::BGSEquipSlot>(0x00025BEE);
            if (a_object->Is(RE::FormType::Shout) || a_slot == voiceSlot || a_object->Is(RE::FormType::AlchemyItem)) {
                return false;
            }
        }

        return true;
    }




    struct EquipObjectHook
    {
        static void thunk(
            RE::ActorEquipManager* a_self,
            RE::Actor* a_actor,
            RE::TESBoundObject* a_object,
            RE::ExtraDataList* a_extraData,
            std::uint32_t a_count,
            const RE::BGSEquipSlot* a_slot,
            bool a_queueEquip,
            bool a_forceEquip,
            bool a_playSounds,
            bool a_applyNow)
        {
            //logger::info("In EquipObjectHook");

            if (a_actor && a_actor->IsPlayerRef() && a_object && !a_forceEquip) {
                // 1. Restraint checks first (Armbinder, Gag, etc.)
                if (!restraints::CanEquipWithRestraints(a_actor, a_object, a_slot)) {
                    RE::SendHUDMessage::ShowHUDMessage("You cannot equip this while restrained!");
                    return;  // Cancels equip cleanly before anything happens
                }
                //logger::info("CanEquipWithRestraints returned true");

                // 2. Your existing ammo restriction
                if (a_object->IsAmmo()) {
                    if (!equip::PlayerCanCraftAmmo(a_object)) {
                        RE::SendHUDMessage::ShowHUDMessage("You are too unexperienced to use these ammo!");
                        return;
                    }
                }
                // 3. Your existing weapon / armor / alchemy restriction
                else if (a_object->IsWeapon() || a_object->IsArmor() || a_object->Is(RE::FormType::AlchemyItem)) {
                    bool isAllowed = false;

                    // Always allow lockable restraints (so armbinders/gags can be equipped)
                    if (const auto* kwForm = a_object->As<RE::BGSKeywordForm>();
                        kwForm && form_cache::g_zadLockable && kwForm->HasKeyword(form_cache::g_zadLockable)) {
                        isAllowed = true;
                    }

                    // Check 1: Player-crafted Alchemy (FormID starts with 0xFF)
                    if (!isAllowed && a_object->Is(RE::FormType::AlchemyItem)) {
                        if ((a_object->GetFormID() & 0xFF000000) == 0xFF000000) {
                            isAllowed = true;
                        }
                    }

                    // Check 2: Unarmored, unenchanted clothing
                    if (!isAllowed) {
                        if (auto* armor = a_object->As<RE::TESObjectARMO>()) {
                            if (armor->GetArmorRating() == 0 && armor->formEnchanting == nullptr) {
                                isAllowed = true;
                            }
                        }
                    }

                    // Check 3: Instance ExtraDataList (passed directly via a_extraData!)
                    if (!isAllowed && a_extraData) {
                        auto* playerBase = a_actor->GetActorBase();

                        if (a_extraData->HasType(RE::ExtraDataType::kOwnership)) {
                            if (const auto* owner = a_extraData->GetOwner(); owner && owner == playerBase) {
                                isAllowed = true;
                            }
                        }
                        if (!isAllowed && a_extraData->HasType(RE::ExtraDataType::kHealth)) {
                            if (const auto* extraHealth = a_extraData->GetByType<RE::ExtraHealth>();
                                extraHealth && extraHealth->health > 1.0f) {
                                isAllowed = true;
                            }
                        }
                        if (!isAllowed && a_extraData->HasType(RE::ExtraDataType::kEnchantment)) {
                            if (const auto* extraEnchant = a_extraData->GetByType<RE::ExtraEnchantment>();
                                extraEnchant && extraEnchant->enchantment &&
                                (extraEnchant->enchantment->GetFormID() & 0xFF000000) == 0xFF000000) {
                                isAllowed = true;
                            }
                        }
                    }

                    // Check 4: Campfire / Hunterborn items
                    if (!isAllowed && equip::IsSurvivalModItem_ViaDataHandler(a_object)) {
                        isAllowed = true;
                    }

                    if (!isAllowed) {
                        RE::SendHUDMessage::ShowHUDMessage("You don't know how to use this!");
                        return;  // Cancels equip cleanly—no UnequipObject call needed!
                    }
                }
            }

            if (a_actor && a_object) {
                if (const auto* kwForm = a_object->As<RE::BGSKeywordForm>()) {
                    const bool isHeavyBondage =
                        (form_cache::g_zadArmbinder && kwForm->HasKeyword(form_cache::g_zadArmbinder)) ||
                        (form_cache::g_zadYoke && kwForm->HasKeyword(form_cache::g_zadYoke));

                    if (isHeavyBondage) {
                        equip::UnequipHandItems(a_actor);
                    }
                }
            }

            func(a_self, a_actor, a_object, a_extraData, a_count, a_slot,
                a_queueEquip, a_forceEquip, a_playSounds, a_applyNow);
        }

        static inline REL::Relocation<decltype(thunk)> func;
    };


    void InstallHooks()
    {
        REL::Relocation<std::uintptr_t> equipTarget{ RELOCATION_ID(37938, 38894) };
        EquipObjectHook::func = equipTarget.address();

        REL::Relocation<std::uintptr_t> unequipTarget{ RELOCATION_ID(37945, 38901) };
        UnequipObjectHook::func = unequipTarget.address();

        DetourTransactionBegin();
        DetourUpdateThread(GetCurrentThread());
        DetourAttach(reinterpret_cast<PVOID*>(&EquipObjectHook::func), EquipObjectHook::thunk);
        DetourAttach(reinterpret_cast<PVOID*>(&UnequipObjectHook::func), UnequipObjectHook::thunk);
        DetourTransactionCommit();
    }
}

