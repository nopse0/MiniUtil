#include "restraints.h"

namespace restraints {

    bool escape_system::AttemptStruggle(RE::Actor* a_actor, RE::TESBoundObject* a_object)
    {
        if (!a_actor || !a_object || !a_actor->IsPlayerRef()) {
            return false;
        }

        auto* avOwner = a_actor->AsActorValueOwner();
        if (!avOwner) {
            return false;
        }

        constexpr float kStaminaCost = 25.0f;
        const float currentStamina = avOwner->GetActorValue(RE::ActorValue::kStamina);

        if (currentStamina < kStaminaCost) {
            RE::SendHUDMessage::ShowHUDMessage("You are too exhausted to struggle!");
            return false;
        }

        // Drain stamina
        avOwner->DamageActorValue(RE::ActorValue::kStamina, kStaminaCost);

        // Calculate progress from player's physical strength + agility
        const float strength = (avOwner->GetActorValue(RE::ActorValue::kOneHanded) +
            avOwner->GetActorValue(RE::ActorValue::kTwoHanded)) * 0.5f;
        const float agility = (avOwner->GetActorValue(RE::ActorValue::kSneak) +
            avOwner->GetActorValue(RE::ActorValue::kLockpicking)) * 0.5f;

        static std::mt19937 rng{ std::random_device{}() };
        // std::uniform_real_distribution<float> dist(0.8f, 1.25f);
        std::uniform_real_distribution<float> dist(-1.0f, 2.0f);

        // Level 15 skills: 2.0 + 30 * 0.025 = 2.75% avg (~36 attempts)
        // Level 100 skills: 2.0 + 200 * 0.025 = 7.00% avg (~14-15 attempts, max 8.75% RNG)
        // float gain = (2.0f + (strength + agility) * 0.025f) * dist(rng) * g_struggleGainMultiplier;
        float gain = (_base_gain + (strength + agility) * _level_mult) * dist(rng) * _gain_mult;

        // Optional: halve progress for metal/heavy restraints (e.g., if ArmorRating > 0)
        //if (auto* armor = a_object->As<RE::TESObjectARMO>(); armor && armor->GetArmorRating() > 0) {
        //    gain *= 0.5f;
        //}

        const RE::FormID formID = a_object->GetFormID();
        float& progress = _progress_map[formID];
        progress = std::clamp(progress + gain, 0.0f, 100.0f);

        // Physical feedback: play leather/armor sound and subtle stagger
        RE::PlaySound("ITMGenericArmorDown");
        a_actor->SetGraphVariableFloat("staggerMagnitude", 0.25f);
        a_actor->NotifyAnimationGraph("staggerStart");

        if (progress >= 100.0f) {
            _progress_map.erase(formID);
            RE::SendHUDMessage::ShowHUDMessage("With a final heave, you break free from the restraint!");
            return true;
        }
        else if (gain <= 0.0f) {
            RE::SendHUDMessage::ShowHUDMessage(
                std::format("You strain in vain—the bindings hold fast! ({:.0f}%)", progress).c_str());
        }
        else {
            RE::SendHUDMessage::ShowHUDMessage(
                std::format("You struggle against the bindings... ({:.0f}%)", progress).c_str());
        }
        return false;
    }

}