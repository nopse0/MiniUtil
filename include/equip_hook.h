#pragma once

namespace equip {
	bool PlayerCanCraftAmmo(RE::TESBoundObject* a_ammo);
	bool IsSurvivalModItem_ViaDataHandler(RE::TESForm* a_form);
	void UnequipHandItems(RE::Actor* a_actor);

	/*
	class equip_event_listener : public RE::BSTEventSink<RE::TESEquipEvent>, singleton<equip_event_listener>
	{
	public:
		virtual ~equip_event_listener() = default;

		virtual RE::BSEventNotifyControl ProcessEvent(const RE::TESEquipEvent* a_event, RE::BSTEventSource<RE::TESEquipEvent>*) override;

		static void Register();
	};
	*/

    class crafting_handler : public RE::BSTEventSink<RE::TESContainerChangedEvent>, singleton<crafting_handler>
    {
    public:
		virtual ~crafting_handler() = default;

        RE::BSEventNotifyControl ProcessEvent(
            const RE::TESContainerChangedEvent* a_event,
            RE::BSTEventSource<RE::TESContainerChangedEvent>*) override;
   
		static void Register();
    };

}
