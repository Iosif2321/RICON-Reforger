class RICON_GameRadioEditorMove
{
	static bool HasChanged(IEntity entity, vector target[4])
	{
		if (!Replication.IsServer() || !entity || entity.IsDeleted()) return false;
		vector current[4];
		entity.GetWorldTransform(current);
		for (int i = 0; i < 4; i++)
			if (current[i] != target[i]) return true;
		return false;
	}

	static void Observe(IEntity entity, bool changedByUser)
	{
		RICON_GameRadioManagerComponent manager = RICON_GameRadioManagerComponent.Cast(RICON_CommsManagerComponent.GetInstance());
		if (manager) manager.ObserveEditorVoiceMove(entity, changedByUser);
	}
}

modded class SCR_EditableCharacterComponent
{
	override bool SetTransform(vector transform[4], bool changedByUser = false)
	{
		IEntity entity = GetOwner();
		bool cut = RICON_GameRadioEditorMove.HasChanged(entity, transform);
		bool changed = super.SetTransform(transform, changedByUser);
		if (changed && cut) RICON_GameRadioEditorMove.Observe(entity, changedByUser);
		return changed;
	}
}

modded class SCR_EditableVehicleComponent
{
	override bool SetTransform(vector transform[4], bool changedByUser = false)
	{
		IEntity entity = GetOwner();
		bool cut = RICON_GameRadioEditorMove.HasChanged(entity, transform);
		bool changed = super.SetTransform(transform, changedByUser);
		if (changed && cut) RICON_GameRadioEditorMove.Observe(entity, changedByUser);
		return changed;
	}
}
