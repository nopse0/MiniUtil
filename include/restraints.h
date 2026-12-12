#pragma once

namespace restraints {
	void InstallHooks();

    struct UnequipObjectHook
    {
        static inline bool _bypass_lock = false;

        static bool thunk(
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
            const RE::BGSEquipSlot* a_slotToReplace);

        static inline REL::Relocation<decltype(thunk)> func;
    };
    struct BypassGuard
    {
        BypassGuard() { UnequipObjectHook::_bypass_lock = true; }
        ~BypassGuard() { UnequipObjectHook::_bypass_lock = false; }
    };


    class escape_system : public singleton<escape_system>
    {
        std::unordered_map<RE::FormID, float> _progress_map;
    public:
        float _base_gain = 1.f;
        float _level_mult = 0.125;
        float _gain_mult = 1.f;

        bool AttemptStruggle(RE::Actor* a_actor, RE::TESBoundObject* a_object);
    };


}
