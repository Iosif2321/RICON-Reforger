//! TOOL_ONLY. Память физического экземпляра проверяется при передаче через штатные инвентари.
class RICON_RadioChannelMemoryWorldChecks
{
	protected static const ResourceName CHARACTER = "{26A9756790131354}Prefabs/Characters/Factions/BLUFOR/US_Army/Character_US_Rifleman.et";
	protected static const ResourceName POCKET = "{40B8B559FB29ADCA}Prefabs/Radios/RICON_DemoPocket.et";
	protected static const ResourceName PACKET_RADIO = "{5A7F6D9C291C4E03}Prefabs/Radios/RICON_PortablePacketRadio.et";

	protected static IEntity Spawn(ResourceName prefab, BaseWorld world, vector position)
	{
		Resource resource = Resource.Load(prefab);
		if (!resource || !resource.IsValid()) return null;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		params.Transform[3] = position;
		return GetGame().SpawnEntityPrefab(resource, world, params);
	}

	protected static bool Fail(string reason, out string failure)
	{
		failure = reason;
		return false;
	}

	protected static bool CoreChecks(out string failure)
	{
		failure = "";
		RICON_RadioChannelMemory memory = new RICON_RadioChannelMemory();
		if (!memory.Configure(2, 2, true, 36000, 40000, true, 38000, 38200)
			|| !memory.Seed(1, 0, 0, 38000, true) || !memory.Program(2, 1, 1, 38200))
			return Fail("core_configure_two_banks", failure);
		int frequencyKHz;
		bool readOnly;
		if (memory.Program(3, 1, 1, 38400) || memory.Program(3, 0, 0, 38200)
			|| memory.Program(3, 2, 0, 38000) || memory.Program(2, 1, 1, 38000)
			|| memory.Seed(3, 1, 1, 38000, false) || memory.Revision() != 3
			|| !memory.Read(1, 1, frequencyKHz, readOnly) || frequencyKHz != 38200 || readOnly)
			return Fail("core_rejections_preserve_revision_and_channel", failure);
		RICON_RadioChannelMemory locked = new RICON_RadioChannelMemory();
		if (!locked.Configure(1, 1, true, 37000, 39500, false, 38000, 38500) || !locked.Seed(1, 0, 0, 38000, false)
			|| locked.Program(2, 0, 0, 38200) || !locked.Read(0, 0, frequencyKHz, readOnly) || !readOnly)
			return Fail("core_host_read_only_override", failure);
		if (!ParseHostFixture()) return Fail("host_profile_parse_and_rejections", failure);
		return true;
	}

	protected static string HardwareFixture(string selector, string additions)
	{
		return "{" + selector + ",\"txPowerDbm\":30,\"txGainDbi\":0,\"rxGainDbi\":0,\"rxNoiseFigureDb\":6,\"rxSensitivityDbm\":-100" + additions + "}";
	}

	protected static bool ParseFixture(string rows, out map<string, ref RICON_GameRadioHardwareSettings> profiles)
	{
		JsonLoadContext json = new JsonLoadContext();
		profiles = null;
		return json.LoadFromString("{\"schema\":1,\"radios\":[" + rows + "]}")
			&& RICON_GameRadioEquipment.ParseHardwareProfiles(json, null, profiles);
	}

	protected static bool ParseHostFixture()
	{
		string label = "\"id\":\"MemoryTest\"";
		string seed = "{\"bank\":0,\"channel\":0,\"radioOrdinal\":0,\"frequencyKHz\":38000,\"readOnly\":true}";
		string valid = ",\"channelMemory\":{\"banks\":2,\"channelsPerBank\":4,\"writable\":false,\"minKHz\":38000,\"maxKHz\":38200,\"presets\":[";
		ref map<string, ref RICON_GameRadioHardwareSettings> profiles;
		if (!ParseFixture(HardwareFixture(label, valid + seed + "]}") + "," + HardwareFixture("\"id\":\"Legacy\"", ""), profiles)
			|| !profiles || profiles.Count() != 2) return false;
		RICON_GameRadioHardwareSettings current = profiles.Get("id:MemoryTest"), legacy = profiles.Get("id:Legacy");
		if (!current || !current.m_ChannelMemoryOptions || !legacy || legacy.m_ChannelMemoryOptions) return false;
		if (current.m_ChannelMemoryOptions.m_bWritable || current.m_ChannelMemoryOptions.m_iBanks != 2
			|| current.m_ChannelMemoryOptions.m_Seeds.Count() != 1 || !current.m_ChannelMemoryOptions.m_Seeds[0].m_bReadOnly) return false;
		return !ParseFixture(HardwareFixture(label, valid + seed + "," + seed + "]}"), profiles) && !profiles
			&& !ParseFixture(HardwareFixture(label, ",\"channelMemory\":{\"banks\":33,\"channelsPerBank\":4,\"writable\":true,\"minKHz\":38000,\"maxKHz\":38200}"), profiles)
			&& !profiles;
	}

	static bool Run(BaseWorld world, vector anchor, out string failure)
	{
		if (!CoreChecks(failure)) return false;
		IEntity first = Spawn(CHARACTER, world, anchor);
		IEntity second = Spawn(CHARACTER, world, anchor + "2 0 2");
		IEntity target = Spawn(PACKET_RADIO, world, anchor + "2 0 0");
		IEntity sibling = Spawn(POCKET, world, anchor + "0 0 2");
		bool ok = Exercise(first, second, target, sibling, failure);
		if (ok && System.IsCLIParam("riconPortableVerifyExample"))
		{
			IEntity configured = Spawn(POCKET, world, anchor + "5 0 0");
			ok = CheckLazyHostProfile(first, configured, failure);
			if (configured && !configured.IsDeleted()) SCR_EntityHelper.DeleteEntityAndChildren(configured);
		}
		if (ok && !FileIO.FileExists(RICON_GameRadioEquipment.HARDWARE_PATH))
		{
			IEntity builtIn = Spawn(POCKET, world, anchor + "5 0 0");
			ok = CheckBuiltInPanelProfile(first, builtIn, failure);
			if (builtIn && !builtIn.IsDeleted()) SCR_EntityHelper.DeleteEntityAndChildren(builtIn);
		}
		if (target && !target.IsDeleted()) SCR_EntityHelper.DeleteEntityAndChildren(target);
		if (sibling && !sibling.IsDeleted()) SCR_EntityHelper.DeleteEntityAndChildren(sibling);
		if (first && !first.IsDeleted()) SCR_EntityHelper.DeleteEntityAndChildren(first);
		if (second && !second.IsDeleted()) SCR_EntityHelper.DeleteEntityAndChildren(second);
		return ok;
	}

	protected static bool CheckLazyHostProfile(IEntity actor, IEntity item, out string failure)
	{
		failure = "";
		if (!actor || !item) return Fail("host_example_native_spawn", failure);
		item.SetName("RICON_Pocket_1");
		BaseRadioComponent radio = RICON_GameRadioEquipment.ReadNativeRadio(item);
		RICON_GameRadioEquipmentComponent memory = RICON_GameRadioEquipmentComponent.Cast(item.FindComponent(RICON_GameRadioEquipmentComponent));
		SCR_InventoryStorageManagerComponent inventory = SCR_InventoryStorageManagerComponent.Cast(actor.FindComponent(SCR_InventoryStorageManagerComponent));
		if (!radio || !memory || !inventory || !inventory.TryInsertItem(item) || !inventory.Contains(item))
			return Fail("host_example_native_inventory", failure);
		ref map<string, ref RICON_GameRadioHardwareSettings> policies;
		string samePrefab = "\"prefab\":\"" + POCKET + "\"";
		if (!ParseFixture(HardwareFixture(samePrefab, "") + "," + HardwareFixture("\"id\":\"RICON_Pocket_1\"", ""), policies) || !policies
			|| RICON_GameRadioEquipment.ReadOverride(radio, policies) != policies.Get("id:RICON_Pocket_1"))
			return Fail("host_id_precedes_prefab", failure);
		int frequencyKHz;
		bool readOnly;
		// При первом разрешённом чтении экземпляр сам загружает запись из профиля.
		if (memory.ChannelMemoryRevision(actor) != 3 || !memory.ReadChannelMemory(actor, 0, 0, frequencyKHz, readOnly)
			|| frequencyKHz != 38000 || !readOnly || memory.ProgramChannelMemory(actor, 3, 0, 0, 0, 38200)
			|| !memory.ReadChannelMemory(actor, 1, 0, frequencyKHz, readOnly) || frequencyKHz != 38200 || readOnly
			|| memory.ProgramChannelMemory(actor, 3, 2, 0, 0, 38000) || memory.ChannelMemoryRevision(actor) != 3)
			return Fail("host_example_lazy_readonly_and_bounds", failure);
		return true;
	}

	protected static bool CheckBuiltInPanelProfile(IEntity actor, IEntity item, out string failure)
	{
		if (!actor || !item) return Fail("panel_default_native_spawn", failure);
		SCR_InventoryStorageManagerComponent inventory = SCR_InventoryStorageManagerComponent.Cast(actor.FindComponent(SCR_InventoryStorageManagerComponent));
		RICON_GameRadioEquipmentComponent equipment = RICON_GameRadioEquipmentComponent.Cast(item.FindComponent(RICON_GameRadioEquipmentComponent));
		RICON_RadioPanelSnapshot state = new RICON_RadioPanelSnapshot();
		if (!inventory || !equipment || !inventory.TryInsertItem(item) || !equipment.ReadChannelMemoryPanel(actor, 0, 0, 0, state)
			|| state.m_iRevision <= 1 || state.m_iBanks != 2 || state.m_iChannelsPerBank != 8 || !state.m_bCellValid
			|| !state.m_bWritable || state.m_iFrequencyKHz <= 0 || state.m_iFrequencyKHz != state.m_iTunedKHz)
			return Fail("panel_default_enabled_without_host_file", failure);
		return true;
	}

	protected static bool Exercise(IEntity first, IEntity second, IEntity target, IEntity sibling, out string failure)
	{
		failure = "";
		if (!first || !second || !target || !sibling) return Fail("native_spawn", failure);
		SCR_InventoryStorageManagerComponent inventoryA = SCR_InventoryStorageManagerComponent.Cast(first.FindComponent(SCR_InventoryStorageManagerComponent));
		SCR_InventoryStorageManagerComponent inventoryB = SCR_InventoryStorageManagerComponent.Cast(second.FindComponent(SCR_InventoryStorageManagerComponent));
		RICON_GameRadioEquipmentComponent memory = RICON_GameRadioEquipmentComponent.Cast(target.FindComponent(RICON_GameRadioEquipmentComponent));
		RICON_GameRadioEquipmentComponent independent = RICON_GameRadioEquipmentComponent.Cast(sibling.FindComponent(RICON_GameRadioEquipmentComponent));
		BaseRadioComponent radio = RICON_GameRadioEquipment.ReadNativeRadio(target);
		BaseRadioComponent independentRadio = RICON_GameRadioEquipment.ReadNativeRadio(sibling);
		if (!inventoryA || !inventoryB || !memory || !independent || !radio || !independentRadio || radio.TransceiversCount() < 2)
			return Fail("native_components", failure);
		BaseTransceiver transceiver = radio.GetTransceiver(RICON_GameRadioEquipment.RadioSlotIndex(radio, 0));
		BaseTransceiver adjacent = radio.GetTransceiver(RICON_GameRadioEquipment.RadioSlotIndex(radio, 1));
		if (!transceiver || !adjacent || !radio.IsPowered()) return Fail("native_radio_slots", failure);
		int original = transceiver.GetFrequency(), neighbor = adjacent.GetFrequency();
		int independentOriginal = independentRadio.GetTransceiver(0).GetFrequency();
		int minimum = transceiver.GetMinFrequency(), maximum = transceiver.GetMaxFrequency(), step = transceiver.GetFrequencyResolution();
		if (!RICON_RadioChannelMemory.FitsNativeGrid(original, minimum, maximum, step) || original > maximum - step)
			return Fail("native_known_grid", failure);
		int alternate = original + step;
		if (!inventoryA.TryInsertItem(target) || !inventoryA.Contains(target) || !inventoryB.TryInsertItem(sibling) || !inventoryB.Contains(sibling))
			return Fail("native_initial_inventory", failure);
		if (!memory.ConfigureChannelMemory(2, 2, true, minimum, maximum, true, original, alternate)
			|| !independent.ConfigureChannelMemory(1, 1, false, minimum, maximum, true, original, alternate))
			return Fail("native_memory_profile", failure);
		if (!memory.ProgramChannelMemory(first, 1, 0, 0, 0, original) || !memory.ProgramChannelMemory(first, 2, 1, 0, 0, alternate)
			|| !independent.SeedChannelMemory(1, 0, 0, 0, original, false))
			return Fail("native_program_and_factory_seed", failure);
		if (memory.ProgramChannelMemory(first, 3, 1, 0, 0, alternate + step)
			|| memory.ProgramChannelMemory(second, 3, 1, 0, 0, original) || independent.ProgramChannelMemory(second, 2, 0, 0, 0, alternate)
			|| memory.ChannelMemoryRevision(first) != 3 || transceiver.GetFrequency() != original)
			return Fail("native_write_rejection_preserves_memory_and_tuning", failure);
		if (!inventoryA.TryRemoveItemFromInventory(target) || inventoryA.Contains(target)
			|| !inventoryB.TryInsertItem(target) || !inventoryB.Contains(target))
			return Fail("native_transfer_same_item", failure);
		int frequencyKHz;
		bool readOnly;
		if (memory.ChannelMemoryRevision(first) != 0 || memory.ProgramChannelMemory(first, 3, 1, 0, 0, original)
			|| memory.SelectChannelMemory(first, 3, 1, 0, 0)
			|| memory.ChannelMemoryRevision(second) != 3 || !memory.ReadChannelMemory(second, 0, 0, frequencyKHz, readOnly)
			|| frequencyKHz != original || !memory.ReadChannelMemory(second, 1, 0, frequencyKHz, readOnly) || frequencyKHz != alternate)
			return Fail("native_new_holder_inherits_both_channels", failure);
		if (!CheckPanelReadback(first, second, memory, original, alternate)) return Fail("panel_readback_and_wire", failure);
		if (!memory.SelectChannelMemory(second, 3, 1, 0, 0) || transceiver.GetFrequency() != alternate
			|| adjacent.GetFrequency() != neighbor || !independent.ReadChannelMemory(second, 0, 0, frequencyKHz, readOnly)
			|| frequencyKHz != original || !readOnly || independentRadio.GetTransceiver(0).GetFrequency() != independentOriginal)
			return Fail("native_select_preserves_neighbor_and_other_instance", failure);
		return CheckNativeMeshSnapshot(target, radio, memory, alternate, failure);
	}

	protected static bool CheckPanelReadback(IEntity prior, IEntity holder, RICON_GameRadioEquipmentComponent equipment, int current, int stored)
	{
		RICON_DevicePanelRadioState state = new RICON_DevicePanelRadioState();
		state.m_iRequestId = 1;
		if (equipment.ReadChannelMemoryPanel(prior, 0, 1, 0, state) || state.m_iRevision != 0
			|| !equipment.ReadChannelMemoryPanel(holder, 0, 1, 0, state)) return false;
		array<int> encoded = state.Encode();
		RICON_DevicePanelRadioState copy = RICON_DevicePanelRadioState.Decode(RplId.Invalid(), encoded);
		if (!copy || copy.m_iRevision != 3 || copy.m_iTunedKHz != current || copy.m_iFrequencyKHz != stored
			|| copy.m_iBanks != 2 || copy.m_iChannelsPerBank != 2 || copy.m_iTransceivers < 2
			|| !copy.m_bCellValid || !copy.m_bPowered || !copy.m_bSelectable || !copy.m_bWritable) return false;
		encoded.RemoveOrdered(0);
		return !RICON_DevicePanelRadioState.Decode(RplId.Invalid(), encoded);
	}

	protected static bool CheckNativeMeshSnapshot(IEntity target, BaseRadioComponent radio,
		RICON_GameRadioEquipmentComponent equipment, int frequencyKHz, out string failure)
	{
		failure = "";
		RICON_MeshNodeComponent mesh = RICON_MeshNodeComponent.Cast(target.FindComponent(RICON_MeshNodeComponent));
		if (!mesh) return Fail("native_mesh_component", failure);
		RICON_MeshNode tuned = mesh.ToPureNode();
		float frequencyMHz = frequencyKHz * 0.001;
		if (!tuned || !tuned.IsOperational() || !tuned.m_bHasPacketRadio || !tuned.m_NativePacketRadio
			|| tuned.m_fFrequencyMHz != frequencyMHz || tuned.m_fBandwidthHz != 25000 || tuned.m_fTxPowerDbm != 30
			|| tuned.m_fRxSensDbm != -105 || tuned.PacketRxNoiseFigureDb() != 8)
			return Fail("native_mesh_reflects_programmed_slot_and_hardware", failure);
		radio.SetPower(false);
		RICON_MeshNode noPower = mesh.ToPureNode();
		if (radio.IsPowered() || !noPower || !noPower.IsOperational() || noPower.m_bHasPacketRadio || noPower.m_fFrequencyMHz != frequencyMHz)
			return Fail("native_mesh_power_loss_restricts_only_radio", failure);
		if (!equipment.ConfigurePortableModules("mesh-whip", "mesh-power", 0, 2, 20)) return Fail("native_mesh_portable_config", failure);
		RICON_PortableBattery battery = new RICON_PortableBattery("mesh-power", 8, 6);
		RICON_PortableBattery previous;
		if (!equipment.SwapPortableBattery(equipment.PortableModuleRevision(), battery, previous)) return Fail("native_mesh_power_install", failure);
		RICON_PortableAntennaProfile antenna = new RICON_PortableAntennaProfile();
		antenna.m_sSocket = "mesh-whip"; antenna.m_fLowMHz = frequencyMHz - 0.1;
		antenna.m_fHighMHz = frequencyMHz + 0.1; antenna.m_fGainDb = 4;
		if (!equipment.SetPortableAntenna(equipment.PortableModuleRevision(), antenna)) return Fail("native_mesh_antenna_install", failure);
		radio.SetPower(true);
		RICON_MeshNode mounted = mesh.ToPureNode();
		if (!radio.IsPowered() || !mounted || !mounted.IsOperational() || !mounted.m_bHasPacketRadio
			|| Math.AbsFloat(mounted.PacketTxGainDbi() - tuned.PacketTxGainDbi() - 4) > 0.0001
			|| Math.AbsFloat(mounted.PacketRxGainDbi() - tuned.PacketRxGainDbi() - 4) > 0.0001)
			return Fail("native_mesh_projects_installed_antenna", failure);
		if (!equipment.SetPortableAntenna(equipment.PortableModuleRevision(), null)) return Fail("native_mesh_antenna_remove", failure);
		RICON_MeshNode removed = mesh.ToPureNode();
		if (!radio.IsPowered() || !removed || !removed.IsOperational() || removed.m_bHasPacketRadio || removed.m_fFrequencyMHz != frequencyMHz)
			return Fail("native_mesh_antenna_loss_restricts_only_radio", failure);
		return true;
	}
}
