//! Клиентская проверка доступности меню. Команды панели отдельно проверяются на сервере.
class RICON_OpenRadioPanelAction : SCR_ScriptedUserAction
{
	static bool CanOpen(IEntity target, IEntity actor)
	{
		if (!target || target.IsDeleted() || !actor || actor.IsDeleted() || !ChimeraCharacter.Cast(actor)
			|| actor.GetWorld() != target.GetWorld() || !target.FindComponent(RICON_GameRadioEquipmentComponent)) return false;
		BaseRadioComponent radio = RICON_GameRadioEquipment.ReadNativeRadio(target);
		if (!radio) return false;
		RICON_EGameRadioEquipment equipment = RICON_GameRadioEquipment.ReadType(radio);
		if (equipment == RICON_EGameRadioEquipment.VEHICLE)
		{
			BaseCompartmentSlot seat;
			return RICON_GameRadioEquipment.ReadVehicleCrewRadio(actor, seat) == radio;
		}
		if (equipment != RICON_EGameRadioEquipment.POCKET && equipment != RICON_EGameRadioEquipment.MANPACK) return false;
		SCR_InventoryStorageManagerComponent storage = SCR_InventoryStorageManagerComponent.Cast(actor.FindComponent(SCR_InventoryStorageManagerComponent));
		return storage && storage.GetOwner() == actor && storage.Contains(target);
	}

	static bool OpenForLocalActor(IEntity target, IEntity actor)
	{
		if (!GetGame() || !GetGame().GetWorkspace() || SCR_PlayerController.GetLocalControlledEntity() != actor || !CanOpen(target, actor)) return false;
		RICON_DevicePanel.Open(target, actor);
		return RICON_DevicePanel.GetOpenTarget() == target;
	}

	override bool CanBeShownScript(IEntity user) { return CanOpen(GetOwner(), user); }
	override bool CanBePerformedScript(IEntity user) { return CanOpen(GetOwner(), user); }
	override bool HasLocalEffectOnlyScript() { return true; }

	override bool GetActionNameScript(out string outName)
	{
		outName = "RICON: Управление радиостанцией";
		IEntity owner = GetOwner();
		if (!owner) return true;
		RICON_GameRadioEquipmentComponent equipment = RICON_GameRadioEquipmentComponent.Cast(owner.FindComponent(RICON_GameRadioEquipmentComponent));
		if (equipment && equipment.UsesModernUSPanel())
		{
			if (equipment.ReadEquipment() == RICON_EGameRadioEquipment.POCKET) outName = "RICON · Панель PRC-152A";
			if (equipment.ReadEquipment() == RICON_EGameRadioEquipment.MANPACK) outName = "RICON · Панель RT-1523";
			if (!equipment.PanelModel().IsEmpty()) outName = "RICON · Панель " + equipment.PanelModel();
		}
		return true;
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (pOwnerEntity == GetOwner()) OpenForLocalActor(pOwnerEntity, pUserEntity);
	}
}

modded class SCR_InventoryMenuUI
{
	override void Action_Inspect()
	{
		SCR_InventorySlotUI slot = GetSelectedSlotUI();
		if (!slot) slot = GetCurrentlyFocusedSlot();
		InventoryItemComponent item;
		if (slot) item = slot.GetInventoryItemComponent();
		if (item && RICON_OpenRadioPanelAction.OpenForLocalActor(item.GetOwner(), SCR_PlayerController.GetLocalControlledEntity())) return;
		if (item && RICON_AtlasItemComponent.Of(item.GetOwner()) && RICON_InfrastructurePanel.CanInteract(item.GetOwner(),SCR_PlayerController.GetLocalControlledEntity()))
		{
			RICON_DevicePanel.OpenAtlas(item.GetOwner(),SCR_PlayerController.GetLocalControlledEntity());
			return;
		}
		super.Action_Inspect();
	}
}
