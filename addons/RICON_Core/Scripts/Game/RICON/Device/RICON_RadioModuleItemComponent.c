class RICON_RadioModuleItemComponentClass : ScriptComponentClass {}

//! Состояние съёмного блока принадлежит его сущности, включая заряд снятой батареи.
class RICON_RadioModuleItemComponent : ScriptComponent
{
	[Attribute("", UIWidgets.EditBox, "Идентификатор типа сменного блока в каталоге")]
	protected string m_sAuthoredModule;
	[Attribute("mobile", UIWidgets.EditBox, "Каталог типа: mobile или station")]
	protected string m_sAuthoredCatalog;
	[Attribute("0", UIWidgets.EditBox, "Начальный остаток батареи, Вт·ч")]
	protected float m_fInitialChargeWh;
	protected ref RICON_PortableModuleDefinition m_Definition;
	protected ref RICON_PortableBattery m_Battery;
	protected ScriptComponent m_Mount;
	protected bool m_bDeleted;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (m_sAuthoredModule.IsEmpty() || !owner || !owner.GetWorld() || owner.GetWorld().IsEditMode() || !Replication.IsServer()) return;
		if (!ConfigureFromCatalog(m_sAuthoredModule, m_sAuthoredCatalog, m_fInitialChargeWh)) Print("[RICON_RACK] INVALID_MODULE_CONFIG");
	}

	bool ConfigureFromCatalog(string id, string catalog, float initialChargeWh = 0)
	{
		if (!Replication.IsServer() || m_bDeleted || m_Definition || id.IsEmpty()) return false;
		return Configure(RICON_PortableModuleDefinition.ResolveItem(id, catalog), initialChargeWh);
	}

	bool Configure(RICON_PortableModuleDefinition definition, float initialChargeWh = 0)
	{
		IEntity owner = GetOwner();
		if (!Replication.IsServer() || m_bDeleted || m_Definition || !owner || owner.IsDeleted() || !owner.GetWorld()
			|| owner.GetWorld().IsEditMode() || !definition || !definition.IsValid()) return false;
		if (definition.m_sKind == "battery")
		{
			if (!RICON_Num.IsFinite(initialChargeWh) || initialChargeWh < 0 || !RICON_Num.IsFinite(definition.m_fCapacityWh)
				|| definition.m_fCapacityWh <= 0 || initialChargeWh > definition.m_fCapacityWh) return false;
			m_Battery = new RICON_PortableBattery(definition.m_sSocket, definition.m_fCapacityWh, initialChargeWh, definition);
		}
		m_Definition = definition;
		return true;
	}

	RICON_PortableModuleDefinition Definition() { return m_Definition; }
	RICON_PortableBattery Battery() { return m_Battery; }

	string ModuleId()
	{
		string id;
		if (m_Definition) id = m_Definition.m_sId;
		return id;
	}

	float ChargeWh()
	{
		float charge;
		if (m_Battery) charge = m_Battery.ChargeWh();
		return charge;
	}

	bool Claim(ScriptComponent station)
	{
		IEntity owner = GetOwner();
		if (!Replication.IsServer() || m_bDeleted || m_Mount || !m_Definition || !owner || owner.IsDeleted()
			|| !station || !station.GetOwner() || station.GetOwner() == owner || station.GetOwner().GetWorld() != owner.GetWorld()) return false;
		m_Mount = station;
		return true;
	}

	void Release(ScriptComponent station)
	{
		if (m_Mount == station) m_Mount = null;
	}

	bool IsMountedOn(ScriptComponent station) { return !m_bDeleted && m_Mount == station; }

	override void OnDelete(IEntity owner)
	{
		m_bDeleted = true;
		RICON_GameRadioEquipmentComponent station = RICON_GameRadioEquipmentComponent.Cast(m_Mount);
		RICON_RadioRackComponent rack = RICON_RadioRackComponent.Cast(m_Mount);
		m_Mount = null;
		if (station) station.OnPortableModuleItemDeleted(this);
		if (rack) rack.OnRackItemDeleted(this);
		super.OnDelete(owner);
	}
}
