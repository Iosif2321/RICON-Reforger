class RICON_RackMount
{
	ref RICON_RackSlotSpec m_Spec;
	RICON_RadioModuleItemComponent m_Item;
	int m_iRevision = 1;
}

class RICON_RadioRackComponentClass : ScriptComponentClass {}

//! Серверный носитель. Вместимость и совместимость зависят от объявленных монтажных мест.
class RICON_RadioRackComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Переносной носитель сменных блоков")]
	protected bool m_bPortableHost;
	[Attribute("", UIWidgets.EditBox, "Заводской модуль расширения при отсутствии конфигурации сервера")]
	protected string m_sFactoryTerminalModule;
	protected ref map<string, ref RICON_RackMount> m_Mounts = new map<string, ref RICON_RackMount>();
	protected ref map<int, ref RICON_RackMount> m_Radios = new map<int, ref RICON_RackMount>();
	protected ref map<int, ref RICON_RackMount> m_Antennas = new map<int, ref RICON_RackMount>();
	protected bool m_bPowered = true, m_bClosed, m_bConfigured;
	protected RICON_GameMeshManager m_Manager;
	protected RICON_JammerComponent m_Emitter;
	protected ref RICON_RackMount m_EmitterSlot;
	protected static int s_iNextRack;
	protected static int s_iRadioRacks;
	protected int m_iSerial;

	bool IsMobileCarrier()
	{
		IEntity owner = GetOwner();
		if (!owner) return false;
		if (m_bPortableHost || Vehicle.Cast(owner) || owner.FindComponent(InventoryItemComponent)) return true;
		RICON_GameRadioEquipmentComponent equipment = RICON_GameRadioEquipmentComponent.Cast(owner.FindComponent(RICON_GameRadioEquipmentComponent));
		return equipment && (equipment.ReadEquipment() == RICON_EGameRadioEquipment.POCKET || equipment.ReadEquipment() == RICON_EGameRadioEquipment.MANPACK);
	}

	bool HasTerminalPanel() { return !m_sFactoryTerminalModule.IsEmpty(); }

	RICON_RadioModuleItemComponent AtlasTerminal()
	{
		RICON_RackMount slot = m_Mounts.Get("mission");
		if (slot) return slot.m_Item;
		return null;
	}

	protected bool Live()
	{
		IEntity owner = GetOwner();
		return !m_bClosed && Replication.IsServer() && owner && !owner.IsDeleted() && owner.GetWorld() && !owner.GetWorld().IsEditMode();
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (Live() && GetGame()) GetGame().GetCallqueue().CallLater(LoadDeclaredRack, 0, false);
	}

	protected void LoadDeclaredRack()
	{
		if (Live() && !m_bConfigured && !ConfigureFromServerProfile()) Print("[RICON_RACK] INVALID_RACK_CONFIG");
	}

	bool ConfigureFromServerProfile()
	{
		if (!Live()) return false;
		if (m_bConfigured) return true;
		RICON_RadioRackConfig config;
		if (!RICON_RadioRackConfig.ReadFor(GetOwner(), config)) return false;
		if (!config && !m_sFactoryTerminalModule.IsEmpty() && !FileIO.FileExists(RICON_GameRadioEquipment.HARDWARE_PATH))
		{
			RICON_RackSlotSpec slot = RICON_RackSlotSpec.TerminalSlot(RICON_PortableModuleDefinition.ResolveItem(m_sFactoryTerminalModule, "mobile"));
			if (!slot) return false;
			config = new RICON_RadioRackConfig();
			config.m_aSlots.Insert(slot);
		}
		return !config || Configure(config);
	}

	bool Configure(RICON_RadioRackConfig config)
	{
		if (!Live() || !config || m_bConfigured || s_iNextRack == int.MAX || config.m_aSlots.IsEmpty()) return false;
		string domain = RICON_PortableModuleDefinition.STATION_CATALOG;
		if (IsMobileCarrier()) domain = RICON_PortableModuleDefinition.MOBILE_CATALOG;
		if (config.m_sCatalog != domain) return false;
		BaseRadioComponent radio = RICON_GameRadioEquipment.ReadNativeRadio(GetOwner());
		RICON_JammerComponent emitter = RICON_JammerComponent.Cast(GetOwner().FindComponent(RICON_JammerComponent));
		foreach (RICON_RackSlotSpec spec : config.m_aSlots)
		{
			if (!spec || (spec.m_iRadioOrdinal >= 0 && RICON_GameRadioEquipment.RadioSlotIndex(radio, spec.m_iRadioOrdinal) < 0)
				|| (spec.m_sKind == "ew" && !emitter)) return false;
		}
		foreach (RICON_RackSlotSpec slot : config.m_aSlots)
		{
			RICON_RackMount mount = new RICON_RackMount();
			mount.m_Spec = slot;
			m_Mounts.Set(slot.m_sId, mount);
			if (slot.m_sKind == "radio") m_Radios.Set(slot.m_iRadioOrdinal, mount);
			if (slot.m_sKind == "antenna") m_Antennas.Set(slot.m_iRadioOrdinal, mount);
			if (slot.m_sKind == "ew") { m_Emitter = emitter; m_EmitterSlot = mount; m_Emitter.SetRackEmissionState(this, false); }
		}
		s_iNextRack++;
		m_iSerial = s_iNextRack;
		m_bConfigured = true;
		if (!m_Radios.IsEmpty() || !m_Antennas.IsEmpty()) s_iRadioRacks++;
		return true;
	}

	static bool HasManagedRadios() { return s_iRadioRacks > 0; }

	int Revision(string slotId)
	{
		RICON_RackMount slot = m_Mounts.Get(slotId);
		if (slot) return slot.m_iRevision;
		return 0;
	}

	bool SetModule(string slotId, int expectedRevision, RICON_RadioModuleItemComponent next, out RICON_RadioModuleItemComponent previous)
	{
		previous = null;
		RICON_RackMount slot = m_Mounts.Get(slotId);
		if (!Live() || !slot || slot.m_iRevision != expectedRevision || slot.m_iRevision == int.MAX || slot.m_Item == next) return false;
		RICON_AtlasItemComponent atlas = RICON_AtlasItemComponent.Of(GetOwner());
		if (atlas && atlas.MissionRack() != this) atlas = null;
		if (slotId == "mission" && atlas && next && atlas.Physical("MSN")) return false;
		if (slotId == "mission" && atlas && next)
		{
			int position;
			if (!atlas.Accepts(atlas.Port("MSN",position),"dtcs")) return false;
		}
		if (next && (!slot.m_Spec.Accepts(next.Definition()) || !next.Claim(this))) return false;
		previous = slot.m_Item;
		Change(slot, next);
		if (previous) previous.Release(this);
		if (slotId == "mission" && atlas && previous)
		{
			RICON_AtlasItemComponent removed = RICON_AtlasItemComponent.Of(previous.GetOwner());
			if (removed && removed.ParentItem() == atlas)
			{
				GetOwner().RemoveChild(removed.GetOwner(),true);
				removed.MarkSocket("",atlas.Station());
				RICON_AtlasItemComponent.PlaceLoose(removed.GetOwner(),GetOwner());
			}
		}
		return true;
	}

	protected void Change(RICON_RackMount slot, RICON_RadioModuleItemComponent item)
	{
		slot.m_Item = item;
		if (slot.m_iRevision < int.MAX) slot.m_iRevision++;
		if (slot.m_Spec.m_sKind == "gateway" && m_Manager) m_Manager.WithdrawRackSlot(this, slot.m_Spec.m_sId);
		if (slot.m_Spec.m_sKind == "ew" && m_Emitter) m_Emitter.SetRackEmissionState(this, false);
	}

	void OnRackItemDeleted(RICON_RadioModuleItemComponent item)
	{
		foreach (string key, RICON_RackMount slot : m_Mounts)
			if (slot.m_Item == item) { Change(slot, null); return; }
	}

	bool SetRackPower(bool powered)
	{
		if (!Live() || !m_bConfigured) return false;
		if (m_bPowered == powered) return true;
		m_bPowered = powered;
		foreach (string key, RICON_RackMount slot : m_Mounts) Change(slot, slot.m_Item);
		return true;
	}

	bool SetEwEnabled(string slotId, int expectedRevision, bool enabled)
	{
		RICON_RackMount slot = m_Mounts.Get(slotId);
		if (!Live() || !m_bPowered || !m_Emitter || !slot || !slot.m_Item || slot.m_Spec.m_sKind != "ew"
			|| expectedRevision != slot.m_iRevision || slot.m_iRevision == int.MAX) return false;
		if (m_Emitter.IsLiveEnabled() == enabled) return true;
		if (!m_Emitter.SetRackEmissionState(this, enabled)) return false;
		slot.m_iRevision++;
		return true;
	}

	bool CanPowerEmitter() { return Live() && m_bPowered && m_EmitterSlot && m_EmitterSlot.m_Item; }

	bool ToggleRackEmitter()
	{
		return CanPowerEmitter() && m_Emitter && SetEwEnabled(m_EmitterSlot.m_Spec.m_sId, m_EmitterSlot.m_iRevision, !m_Emitter.IsLiveEnabled());
	}

	bool RadioAvailable(int ordinal, float frequencyMHz, float widthHz)
	{
		RICON_RackMount radio = m_Radios.Get(ordinal), antenna = m_Antennas.Get(ordinal);
		if (!radio && !antenna) return true;
		if (!Live() || !m_bPowered || !RICON_Num.IsFinite(frequencyMHz) || !RICON_Num.IsFinite(widthHz) || widthHz <= 0) return false;
		if (antenna && (!antenna.m_Item || !antenna.m_Item.Definition().m_Antenna.Covers(frequencyMHz, widthHz))) return false;
		if (!radio) return true;
		if (!radio.m_Item) return false;
		RICON_PortableModuleDefinition def = radio.m_Item.Definition();
		float halfMHz = widthHz / 2000000.0;
		return frequencyMHz - halfMHz >= def.m_fMinMHz && frequencyMHz + halfMHz <= def.m_fMaxMHz;
	}

	void RadioRevisions(int ordinal, out int radioRevision, out int antennaRevision)
	{
		radioRevision = 0;
		antennaRevision = 0;
		RICON_RackMount radio = m_Radios.Get(ordinal), antenna = m_Antennas.Get(ordinal);
		if (radio) radioRevision = radio.m_iRevision;
		if (antenna) antennaRevision = antenna.m_iRevision;
	}

	bool ApplyRadioProfile(int ordinal, RICON_RadioRfProfile profile)
	{
		if (!profile || !RadioAvailable(ordinal, profile.m_fFrequencyMHz, profile.m_fRxBandwidthHz)) return false;
		RICON_RackMount radio = m_Radios.Get(ordinal), antenna = m_Antennas.Get(ordinal);
		if (radio)
		{
			RICON_PortableModuleDefinition def = radio.m_Item.Definition();
			profile.m_fTxPowerDbm = def.m_fTxPowerDbm;
			profile.m_fRxSensitivityDbm = def.m_fRxSensitivityDbm;
			profile.m_bHasRxSensitivity = true; profile.m_bHasRequiredSinr = false; profile.m_fRequiredSinrDb = 0;
		}
		if (antenna)
		{
			float gain = antenna.m_Item.Definition().m_Antenna.m_fGainDb;
			profile.m_fTxGainDbi += gain; profile.m_fRxGainDbi += gain;
		}
		return true;
	}

	static int Ordinal(BaseRadioComponent radio, int nativeIndex)
	{
		if (!radio || nativeIndex < 0 || nativeIndex >= radio.TransceiversCount() || !RadioTransceiver.Cast(radio.GetTransceiver(nativeIndex))) return -1;
		int ordinal;
		for (int i = 0; i < nativeIndex; i++) if (RadioTransceiver.Cast(radio.GetTransceiver(i))) ordinal++;
		return ordinal;
	}

	static bool NativeSlotAvailable(BaseRadioComponent radio, int index, float widthHz)
	{
		if (!radio || !radio.GetOwner()) return false;
		RICON_RadioRackComponent rack = RICON_RadioRackComponent.Cast(radio.GetOwner().FindComponent(RICON_RadioRackComponent));
		if (!rack || !rack.m_bConfigured) return true;
		int ordinal = Ordinal(radio, index);
		return ordinal < 0 || rack.RadioAvailable(ordinal, radio.GetTransceiver(index).GetFrequency() * 0.001, widthHz);
	}

	bool GatewayCurrent(string slotId, int revision)
	{
		if (!CurrentMount(slotId, revision, "gateway")) return false;
		RICON_RelayStationComponent relay = RICON_RelayStationComponent.Cast(GetOwner().FindComponent(RICON_RelayStationComponent));
		return !relay || relay.IsGmEnabled();
	}

	protected RICON_RackMount CurrentMount(string slotId, int revision, string kind)
	{
		RICON_RackMount slot = m_Mounts.Get(slotId);
		if (!Live() || !m_bPowered || !slot || !slot.m_Item || slot.m_Spec.m_sKind != kind || revision != slot.m_iRevision) return null;
		return slot;
	}

	RICON_PortableModuleDefinition SatelliteTerminalModule(string slotId, int revision)
	{
		RICON_RackMount slot = CurrentMount(slotId, revision, "terminal");
		if (!slot) return null;
		RICON_PortableModuleDefinition def = slot.m_Item.Definition();
		IEntity module = slot.m_Item.GetOwner();
		// В DEV переносной блок соединён коротким игровым кабелем.
		if (!def || def.m_sOutputMedium != "satellite" || !module || module.IsDeleted()
			|| vector.Distance(GetOwner().GetOrigin(), module.GetOrigin()) > 2.0) return null;
		return def;
	}

	//! Локальный порт находится на носителе, его дочернем объекте или у разъёма корпуса.
	bool OwnsPortLocation(RICON_MeshNodeComponent port)
	{
		IEntity owner = GetOwner();
		if (!Live() || !port || !port.GetOwner() || port.GetOwner().IsDeleted() || port.GetOwner().GetWorld() != owner.GetWorld()) return false;
		IEntity parent = port.GetOwner();
		while (parent)
		{
			if (parent == owner) return true;
			parent = parent.GetParent();
		}
		vector pos = port.GetOwner().GetOrigin(), low, high;
		owner.GetWorldBounds(low, high);
		if (!RICON_Num.IsFiniteVector(pos) || !RICON_Num.IsFiniteVector(low) || !RICON_Num.IsFiniteVector(high)) return false;
		for (int axis = 0; axis < 3; axis++) if (pos[axis] < low[axis] - 3 || pos[axis] > high[axis] + 3) return false;
		return true;
	}

	bool PublishGateway(string slotId, int revision, RICON_GameMeshManager manager, RICON_MeshNodeComponent input, RICON_MeshNodeComponent output,
		RICON_PortLinkResult ingress, RICON_PortLinkResult egress, RICON_TransportGateway policy, int validMs)
	{
		if (!GatewayCurrent(slotId, revision) || !input || !output || !manager || !policy || !ingress || !egress
			|| ingress.m_sReason != "OK" || egress.m_sReason != "OK" || !ingress.m_Link || !egress.m_Link) return false;
		if (!OwnsPortLocation(input) || !OwnsPortLocation(output)) return false;
		if (ingress.m_Link.m_iNodeB != input.ReadNodeId() || egress.m_Link.m_iNodeA != output.ReadNodeId()
			|| ingress.m_Link.m_eKind != RICON_EMeshBackboneKind.PACKET_RADIO || !ingress.m_Link.IsUsable() || !egress.m_Link.IsUsable()) return false;
		RICON_PortableModuleDefinition def = m_Mounts.Get(slotId).m_Item.Definition();
		if (!OutputMatches(def.m_sOutputMedium, egress.m_Link.m_eKind)) return false;
		string portKey = string.Format("rack.%1/%2/%3/%4.%5/%6.%7", m_iSerial, slotId, revision, policy.m_iOrigin,
			policy.m_iOriginGeneration, policy.m_iRecipient, policy.m_iRecipientGeneration);
		RICON_PortLinkResult bridge = policy.Bridge(input.ReadNodeId(), output.ReadNodeId(), portKey, def.m_fCapacityBps, def.m_fDelayMs);
		if (!bridge.m_Link || !manager.PublishRackBridge(this, slotId, revision, input, output, ingress, egress, bridge, policy, validMs)) return false;
		m_Manager = manager;
		return true;
	}

	protected static bool OutputMatches(string output, RICON_EMeshBackboneKind kind)
	{
		return (output == "ethernet" && kind == RICON_EMeshBackboneKind.ETHERNET_CABLE) || (output == "fiber" && kind == RICON_EMeshBackboneKind.FIBER_OPTIC)
			|| (output == "wifi" && kind == RICON_EMeshBackboneKind.WIFI_BRIDGE) || (output == "optical" && kind == RICON_EMeshBackboneKind.LASER_BRIDGE)
			|| (output == "satellite" && kind == RICON_EMeshBackboneKind.SATCOM_LINK);
	}

	override void OnDelete(IEntity owner)
	{
		m_bClosed = true;
		if (m_bConfigured && (!m_Radios.IsEmpty() || !m_Antennas.IsEmpty())) s_iRadioRacks--;
		if (GetGame()) GetGame().GetCallqueue().Remove(LoadDeclaredRack);
		foreach (string key, RICON_RackMount slot : m_Mounts)
		{
			if (slot.m_Item) slot.m_Item.Release(this);
			Change(slot, null);
		}
		super.OnDelete(owner);
	}
}
