//! TOOL_ONLY. В качестве модулей используются самостоятельные сущности тестового аддона.
class RICON_RackWorldTransportFixture : RICON_TransportFixtures
{
	static RICON_PortLinkResult ObserveRadio(RICON_MeshNodeComponent a, RICON_MeshNodeComponent b)
	{
		return ObserveRf(a, b, RICON_EInformationMedium.RADIO);
	}

	protected static RICON_PortLinkResult ObserveRf(RICON_MeshNodeComponent a, RICON_MeshNodeComponent b, RICON_EInformationMedium medium)
	{
		RICON_RfDeviceTypeProfile profile = Rf(medium, 100);
		RICON_RfTransportEnd tx = RfEnd(a.ReadNodeId(), profile, a.GetOwner().GetOrigin());
		RICON_RfTransportEnd rx = RfEnd(b.ReadNodeId(), profile, b.GetOwner().GetOrigin());
		RICON_RadioQueryContext context = new RICON_RadioQueryContext();
		context.m_sBandId = "mesh_uhf";
		context.m_sModelId = "free_space";
		context.m_sNoiseEnvironmentId = "none";
		context.m_sIntelligibilityModelId = "linear_test";
		return RICON_ShortRangeLink.EvaluateRf(tx, rx, context, FreeSpaceEvaluator(), 1);
	}

	static RICON_PortLinkResult ObserveFiber(RICON_MeshNodeComponent a, RICON_MeshNodeComponent b)
	{
		float length = vector.Distance(a.GetOwner().GetOrigin(), b.GetOwner().GetOrigin());
		RICON_OpticalDeviceTypeProfile profile = Optical();
		return Cable("LC", length).Evaluate(Port(a.ReadNodeId(), profile, "LC"), Port(b.ReadNodeId(), profile, "LC"));
	}

	static RICON_PortLinkResult ObserveOutput(string output, RICON_MeshNodeComponent a, RICON_MeshNodeComponent b)
	{
		vector origin = a.GetOwner().GetOrigin(), target = b.GetOwner().GetOrigin();
		if (output == "ethernet")
		{
			RICON_WiredDeviceTypeProfile copper = Copper();
			return Cable("RJ45", vector.Distance(origin, target)).Evaluate(Port(a.ReadNodeId(), copper, "RJ45"), Port(b.ReadNodeId(), copper, "RJ45"));
		}
		if (output == "wifi") return ObserveRf(a, b, RICON_EInformationMedium.WIFI);
		if (output == "optical")
		{
			RICON_OpticalDeviceTypeProfile optical = Optical();
			vector toward = target - origin;
			// Сценарные условия видимости и атмосферы, с координатами существующих портов.
			return RICON_ShortRangeLink.EvaluateOptical(Port(a.ReadNodeId(), optical, "FSO"), Port(b.ReadNodeId(), optical, "FSO"),
				toward, toward, toward * -1, 3, true, 2, 1, 0.001, 0.1, 1);
		}
		if (output != "satellite") return RICON_PortLinkResult.Status("UNSUPPORTED_TEST_OUTPUT");

		// Сценарный прозрачный спутниковый тракт. Терминалы привязаны к координатам сцены.
		RICON_RfDeviceTypeProfile radio = Rf(RICON_EInformationMedium.RADIO, 40000000);
		RICON_SatelliteTerminal tx = new RICON_SatelliteTerminal(), rx = new RICON_SatelliteTerminal();
		tx.m_Port = Port(a.ReadNodeId(), radio, "sat-backhaul");
		rx.m_Port = Port(b.ReadNodeId(), radio, "sat-backhaul");
		tx.m_vPosition = origin; rx.m_vPosition = target;
		RICON_SatelliteObservation observation = new RICON_SatelliteObservation();
		observation.m_Track = Track(10, RICON_ESatelliteMode.NARROWBAND, 1000000);
		observation.m_Track.m_vReference = origin;
		observation.m_Track.m_iAcquireMs = 0;
		array<ref RICON_SatelliteObservation> visible = {observation};
		RICON_SatelliteLink virtualBackhaul = new RICON_SatelliteLink();
		return virtualBackhaul.Step(tx, rx, visible, 110);
	}
}

class RICON_RadioRackWorldProbe : RICON_MeshBackendWorldProbe
{
	protected static const ResourceName VEHICLE_RACK = "{FD1338A6D0E6FE85}Prefabs/Radios/RICON_DemoVehicle.et";
	protected static const ResourceName RELAY_RACK = "{5978412DAD443AF9}PrefabsEditable/RICON/E_RICON_Relay_Mast.et";
	protected static const ResourceName JAMMER_RACK = "{BD03116B994A5FC6}PrefabsEditable/RICON/E_RICON_JammerZone.et";
	protected static const ResourceName PORTABLE_EW_POCKET = "{61A5CFD2A16C457B}Prefabs/Radios/RICON_PortableEwPocket.et";
	protected static const ResourceName PORTABLE_EW_MANPACK = "{0ED5EA298C294E61}Prefabs/Radios/RICON_PortableEwManpack.et";
	protected static const ResourceName RACK_MODULE = "{B8B7CA10EB894B40}Prefabs/RICON_Portable/RICON_TestRackModule.et";
	protected static const int GATEWAY_WITNESS_MS = 6000;

	protected ref map<string, ref RICON_PortableModuleDefinition> m_Catalog;
	protected ref map<string, ref RICON_PortableModuleDefinition> m_StationCatalog;
	protected ref map<string, ref RICON_RadioRackConfig> m_Configs;
	protected IEntity m_Vehicle, m_Mast, m_JammerSite;
	protected RICON_RadioRackComponent m_VehicleRack, m_MastRack, m_JammerRack;
	protected RICON_RelayStationComponent m_RelayRole;
	protected RICON_JammerComponent m_JammerRole;
	protected RICON_RadioModuleItemComponent m_GatewayItem;
	protected ref RICON_PortLinkResult m_Ingress, m_Egress;
	protected ref RICON_TransportGateway m_Policy;
	protected IEntity m_ExampleVehicle, m_ExamplePocket, m_ExampleManpack;
	protected ref array<string> m_aOutputs = {"ethernet", "wifi", "optical", "satellite"};
	protected ref array<RICON_EMeshBackboneKind> m_aOutputKinds = {RICON_EMeshBackboneKind.ETHERNET_CABLE,
		RICON_EMeshBackboneKind.WIFI_BRIDGE, RICON_EMeshBackboneKind.LASER_BRIDGE, RICON_EMeshBackboneKind.SATCOM_LINK};
	protected int m_iOutputIndex;
	protected ref array<int> m_aOutputPayload = {};

	override void Run()
	{
		RICON_CommsManagerComponent comms = RICON_CommsManagerComponent.GetInstance();
		m_World = GetGame().GetWorld();
		if (!Check(comms && comms.GetOwner() && m_World && !m_World.IsEditMode() && Replication.IsServer()
			&& !Replication.IsClient() && RplSession.Mode() == RplMode.None, "authority_standalone_world")) { Finish(); return; }
		m_Manager = comms.RICON_GetMeshBackend();
		if (!Check(m_Manager != null && LoadConfigs(), "rack_and_module_example_parsed")) { Finish(); return; }
		m_vAnchor = comms.GetOwner().GetOrigin() + "0 120 0";
		m_Vehicle = Spawn(VEHICLE_RACK, m_vAnchor + "0 0 25");
		m_Mast = Spawn(RELAY_RACK, m_vAnchor + "10 0 2");
		m_JammerSite = Spawn(JAMMER_RACK, m_vAnchor + "38 0 25");
		if (!Check(m_Vehicle && m_Mast && m_JammerSite, "native_uaz_relay_mast_and_rc292_spawned")) { Finish(); return; }
		m_VehicleRack = RICON_RadioRackComponent.Cast(m_Vehicle.FindComponent(RICON_RadioRackComponent));
		m_MastRack = RICON_RadioRackComponent.Cast(m_Mast.FindComponent(RICON_RadioRackComponent));
		m_JammerRack = RICON_RadioRackComponent.Cast(m_JammerSite.FindComponent(RICON_RadioRackComponent));
		m_RelayRole = RICON_RelayStationComponent.Cast(m_Mast.FindComponent(RICON_RelayStationComponent));
		m_JammerRole = RICON_JammerComponent.Cast(m_JammerSite.FindComponent(RICON_JammerComponent));
		if (!Check(m_VehicleRack && m_MastRack && m_JammerRack && m_RelayRole && m_JammerRole
			&& m_VehicleRack.Configure(m_Configs.Get("id:carrier")) && m_MastRack.Configure(m_Configs.Get("id:mast"))
			&& m_JammerRack.Configure(m_Configs.Get("id:ew")), "rack_configuration_on_each_authored_host")) { Finish(); return; }
		TestVehicleSlots();
		CheckPortableRelay("{C94FE266B213400C}Prefabs/Radios/RICON_PortablePacketRelayPocket.et", m_vAnchor + "0 0 55", "pocket_packet_relay");
		CheckPortableRelay("{CA96D7424FFF406F}Prefabs/Radios/RICON_PortablePacketRelayManpack.et", m_vAnchor + "4 0 55", "manpack_packet_relay");
		TestPortableCarrier(PORTABLE_EW_POCKET, RICON_EGameRadioEquipment.POCKET, "pocket", m_vAnchor + "0 0 32");
		TestPortableCarrier(PORTABLE_EW_MANPACK, RICON_EGameRadioEquipment.MANPACK, "manpack", m_vAnchor + "4 0 32");
		TestJammerService();
		SetupGateway();
	}

	protected void CheckPortableRelay(ResourceName prefab, vector pos, string label)
	{
		IEntity carrier = Spawn(prefab, pos);
		if (!Check(carrier && RICON_GameRadioEquipment.ReadNativeRadio(carrier), label + "_native_radio")) return;
		RICON_RadioRackComponent rack = RICON_RadioRackComponent.Cast(carrier.FindComponent(RICON_RadioRackComponent));
		RICON_MeshNodeComponent node = RICON_MeshNodeComponent.Cast(carrier.FindComponent(RICON_MeshNodeComponent));
		RICON_MeshNode initial;
		if (node) initial = node.ToPureNode();
		Check(rack && rack.IsMobileCarrier() && initial && initial.m_bCanForward, label + "_mobile_forwarding_role");
		BaseRadioComponent radio = RICON_GameRadioEquipment.ReadNativeRadio(carrier);
		radio.SetPower(false);
		Check(node && !node.IsPowered() && !node.ToPureNode().IsOperational(), label + "_native_power_disconnects_mesh");
		radio.SetPower(true);
		Check(node && node.IsPowered() && node.ToPureNode().IsOperational(), label + "_native_power_restores_mesh");
		Check(node && node.SetServerMeshForwarding(false) && !node.ToPureNode().m_bCanForward && rack.IsMobileCarrier(), label + "_revoke_keeps_domain");
	}

	protected bool LoadConfigs()
	{
		string gateway = "{\"id\":\"fiberGw\",\"kind\":\"gateway\",\"socket\":\"g\",\"inputMedium\":\"radio\",\"outputMedium\":\"fiber\",\"capacityBps\":40000,\"delayMs\":2}";
		string outputModules, outputIds;
		foreach (string output : m_aOutputs)
		{
			outputModules += string.Format(",{\"id\":\"%1Gw\",\"kind\":\"gateway\",\"socket\":\"g\",\"inputMedium\":\"radio\",\"outputMedium\":\"%1\",\"capacityBps\":40000,\"delayMs\":2}", output);
			outputIds += ",\"" + output + "Gw\"";
		}
		string moduleText = "{\"schema\":1,\"moduleCatalog\":["
			+ "{\"id\":\"radio1\",\"kind\":\"radio\",\"socket\":\"r\",\"minMHz\":37,\"maxMHz\":39,\"txPowerDbm\":34,\"rxSensitivityDbm\":-100},"
			+ "{\"id\":\"radio2\",\"kind\":\"radio\",\"socket\":\"r\",\"minMHz\":37,\"maxMHz\":39,\"txPowerDbm\":35,\"rxSensitivityDbm\":-105},"
			+ "{\"id\":\"radio3\",\"kind\":\"radio\",\"socket\":\"r\",\"minMHz\":37,\"maxMHz\":39,\"txPowerDbm\":37,\"rxSensitivityDbm\":-110},"
			+ "{\"id\":\"whip\",\"kind\":\"antenna\",\"socket\":\"a\",\"minMHz\":37,\"maxMHz\":39,\"gainDb\":4},"
			+ "{\"id\":\"ewMobile\",\"kind\":\"ew\",\"socket\":\"e\"}," + gateway + "]}";
		string stationText = "{\"schema\":1,\"moduleCatalog\":[" + gateway + outputModules + ",{\"id\":\"ewBlock\",\"kind\":\"ew\",\"socket\":\"e\"}]}";
		string rackText = "{\"schema\":1,\"radios\":[],\"racks\":[{\"id\":\"carrier\",\"slots\":["
			+ "{\"id\":\"primary\",\"kind\":\"radio\",\"socket\":\"r\",\"radioOrdinal\":0,\"allowed\":[\"radio1\",\"radio3\"]},"
			+ "{\"id\":\"secondary\",\"kind\":\"radio\",\"socket\":\"r\",\"radioOrdinal\":1,\"allowed\":[\"radio2\"]},"
			+ "{\"id\":\"main_antenna\",\"kind\":\"antenna\",\"socket\":\"a\",\"radioOrdinal\":0,\"allowed\":[\"whip\"]},"
			+ "{\"id\":\"ew\",\"kind\":\"ew\",\"socket\":\"e\",\"allowed\":[\"ewMobile\"]}]},"
			+ "{\"id\":\"portable\",\"slots\":[{\"id\":\"ew\",\"kind\":\"ew\",\"socket\":\"e\",\"allowed\":[\"ewMobile\"]}]},"
			+ "{\"id\":\"mast\",\"catalog\":\"station\",\"slots\":[{\"id\":\"forward\",\"kind\":\"gateway\",\"socket\":\"g\",\"allowed\":[\"fiberGw\"" + outputIds + "]}]},"
			+ "{\"id\":\"ew\",\"catalog\":\"station\",\"slots\":[{\"id\":\"service\",\"kind\":\"gateway\",\"socket\":\"g\",\"allowed\":[\"fiberGw\"]},"
			+ "{\"id\":\"emitter\",\"kind\":\"ew\",\"socket\":\"e\",\"allowed\":[\"ewBlock\"]}]}]}";
		JsonLoadContext modules = new JsonLoadContext(), station = new JsonLoadContext(), racks = new JsonLoadContext();
		return modules.LoadFromString(moduleText) && RICON_PortableModuleDefinition.ParseCatalog(modules, m_Catalog)
			&& station.LoadFromString(stationText) && RICON_PortableModuleDefinition.ParseCatalog(station, m_StationCatalog, "station")
			&& racks.LoadFromString(rackText) && RICON_RadioRackConfig.ParseRacks(racks, m_Catalog, m_Configs, m_StationCatalog);
	}

	protected RICON_RadioModuleItemComponent SpawnModule(string definition, vector position, bool stationary = false)
	{
		IEntity item = Spawn(RACK_MODULE, position);
		if (!item) return null;
		RICON_RadioModuleItemComponent component = RICON_RadioModuleItemComponent.Cast(item.FindComponent(RICON_RadioModuleItemComponent));
		RICON_PortableModuleDefinition config;
		if (stationary) config = m_StationCatalog.Get(definition);
		else config = m_Catalog.Get(definition);
		if (!component || !component.Configure(config)) return null;
		return component;
	}

	protected RICON_RadioRfProfile FixtureProfile(int tuneKHz)
	{
		RICON_RadioRfProfile profile = new RICON_RadioRfProfile();
		profile.m_sProfileId = "world-rack-fixture";
		profile.m_sProvenance = RICON_RadioRfProfile.PROVENANCE_TEST_ONLY;
		profile.m_iDeviceId = 1;
		profile.m_iTransceiverIndex = 1;
		profile.m_iExpectedTuningValue = tuneKHz;
		profile.m_fFrequencyMHz = tuneKHz * 0.001;
		profile.m_fRxBandwidthHz = 25000;
		profile.m_fTxPowerDbm = 30;
		profile.m_bHasRxSensitivity = true;
		profile.m_fRxSensitivityDbm = -90;
		return profile;
	}

	protected bool RadioProfileEquals(RICON_RadioRackComponent rack, int ordinal, int tuneKHz, float txPowerDbm, float sensitivityDbm, float gainDbi)
	{
		RICON_RadioRfProfile profile = FixtureProfile(tuneKHz);
		profile.m_iTransceiverIndex = ordinal + 1;
		return rack.ApplyRadioProfile(ordinal, profile) && profile.m_fTxPowerDbm == txPowerDbm
			&& profile.m_fRxSensitivityDbm == sensitivityDbm && profile.m_fRxGainDbi == gainDbi && profile.m_fTxGainDbi == gainDbi;
	}

	protected void TestVehicleSlots()
	{
		BaseRadioComponent nativeRadio = RICON_GameRadioEquipment.ReadNativeRadio(m_Vehicle);
		int primaryIndex = RICON_GameRadioEquipment.RadioSlotIndex(nativeRadio, 0);
		int secondaryIndex = RICON_GameRadioEquipment.RadioSlotIndex(nativeRadio, 1);
		if (!Check(nativeRadio && primaryIndex > 0 && secondaryIndex > primaryIndex && IntercomTransceiver.Cast(nativeRadio.GetTransceiver(0)),
			"uaz_native_two_radio_ordinals_after_intercom")) return;
		BaseTransceiver main = nativeRadio.GetTransceiver(primaryIndex), neighbor = nativeRadio.GetTransceiver(secondaryIndex), intercom = nativeRadio.GetTransceiver(0);
		int mainTune = main.GetFrequency(), neighborTune = neighbor.GetFrequency();
		bool nativePower = nativeRadio.IsPowered();
		bool intercomMute = intercom.IsMuted();
		string key = nativeRadio.GetEncryptionKey();
		vector position = m_Vehicle.GetOrigin() + "0 2 1";
		RICON_RadioModuleItemComponent radio1 = SpawnModule("radio1", position);
		RICON_RadioModuleItemComponent radio2 = SpawnModule("radio2", position + "0 0 1");
		RICON_RadioModuleItemComponent radio3 = SpawnModule("radio3", position + "0 0 2");
		RICON_RadioModuleItemComponent whip = SpawnModule("whip", position + "0 0 3");
		if (!Check(radio1 && radio2 && radio3 && whip && radio1.GetOwner() != m_Vehicle && radio2.GetOwner() != radio1.GetOwner(),
			"radio_and_antenna_are_separate_world_items")) return;
		int primaryEmpty = m_VehicleRack.Revision("primary");
		RICON_RadioModuleItemComponent previous;
		Check(!m_VehicleRack.ApplyRadioProfile(0, FixtureProfile(mainTune)), "declared_empty_radio_slot_rejects_profile");
		Check(!m_VehicleRack.SetModule("primary", primaryEmpty, radio2, previous) && !previous
			&& !m_VehicleRack.SetModule("primary", primaryEmpty, whip, previous) && m_VehicleRack.Revision("primary") == primaryEmpty,
			"wrong_module_and_kind_do_not_change_slot");
		Check(m_VehicleRack.SetModule("primary", primaryEmpty, radio1, previous) && !previous
			&& !m_VehicleRack.SetModule("primary", primaryEmpty, radio3, previous) && !previous, "mounted_radio_rejects_stale_revision");
		Check(m_VehicleRack.SetModule("secondary", m_VehicleRack.Revision("secondary"), radio2, previous) && !previous,
			"second_native_ordinal_has_its_own_module");
		Check(m_VehicleRack.SetModule("main_antenna", m_VehicleRack.Revision("main_antenna"), whip, previous) && !previous
			&& RadioProfileEquals(m_VehicleRack, 0, mainTune, 34, -100, 4) && RadioProfileEquals(m_VehicleRack, 1, neighborTune, 35, -105, 0),
			"primary_and_secondary_project_different_parameters");
		CheckVehicleEw(nativeRadio, main, neighbor, intercom, position + "0 0 4");
		int neighborRevision = m_VehicleRack.Revision("secondary");
		RICON_MediaNativeRxWatch primaryWatch = new RICON_MediaNativeRxWatch(), secondaryWatch = new RICON_MediaNativeRxWatch();
		bool boundWatches = primaryWatch.Bind(nativeRadio, primaryIndex) && secondaryWatch.Bind(nativeRadio, secondaryIndex);
		int priorPrimary = primaryWatch.GetVersion(), priorSecondary = secondaryWatch.GetVersion();
		Check(m_VehicleRack.SetModule("primary", m_VehicleRack.Revision("primary"), radio3, previous) && previous == radio1
			&& m_VehicleRack.Revision("secondary") == neighborRevision && RadioProfileEquals(m_VehicleRack, 0, mainTune, 37, -110, 4)
			&& RadioProfileEquals(m_VehicleRack, 1, neighborTune, 35, -105, 0), "primary_replacement_retains_neighbor_generation_and_rf_parameters");
		Check(boundWatches && primaryWatch.GetVersion() > priorPrimary && secondaryWatch.GetVersion() == priorSecondary,
			"only_replaced_radio_invalidates_native_receiver_witness");
		primaryWatch.Stop(); secondaryWatch.Stop();
		int beforeAntennaDeletion = m_VehicleRack.Revision("main_antenna");
		SCR_EntityHelper.DeleteEntityAndChildren(whip.GetOwner());
		Check(m_VehicleRack.Revision("main_antenna") > beforeAntennaDeletion && !m_VehicleRack.ApplyRadioProfile(0, FixtureProfile(mainTune))
			&& RadioProfileEquals(m_VehicleRack, 1, neighborTune, 35, -105, 0), "antenna_entity_deletion_revokes_its_rf_ordinal");
		Check(m_VehicleRack.SetModule("secondary", neighborRevision, null, previous) && previous == radio2
			&& !m_VehicleRack.ApplyRadioProfile(1, FixtureProfile(neighborTune)), "secondary_module_can_be_removed_as_same_object");
		Check(nativeRadio.GetTransceiver(0) == intercom && intercom.IsMuted() == intercomMute && nativeRadio.IsPowered() == nativePower
			&& nativeRadio.GetTransceiver(primaryIndex) == main && main.GetFrequency() == mainTune
			&& nativeRadio.GetTransceiver(secondaryIndex) == neighbor && neighbor.GetFrequency() == neighborTune && nativeRadio.GetEncryptionKey() == key,
			"rack_preserves_native_radio_slots_intercom_and_tuning");
	}

	protected void CheckVehicleEw(BaseRadioComponent nativeRadio, BaseTransceiver main, BaseTransceiver neighbor,
		BaseTransceiver intercom, vector position)
	{
		RICON_JammerComponent role = RICON_JammerComponent.Cast(m_Vehicle.FindComponent(RICON_JammerComponent));
		RICON_RadioModuleItemComponent item = SpawnModule("ewMobile", position);
		if (!Check(role && item && !role.IsLiveEnabled(), "uaz_separate_mobile_ew_slot_starts_disabled")) return;
		int mainTune = main.GetFrequency(), neighborTune = neighbor.GetFrequency();
		int primaryRevision = m_VehicleRack.Revision("primary"), secondaryRevision = m_VehicleRack.Revision("secondary");
		bool nativePower = nativeRadio.IsPowered(), intercomMute = intercom.IsMuted();
		RICON_RadioModuleItemComponent previous;
		if (!Check(m_VehicleRack.SetModule("ew", m_VehicleRack.Revision("ew"), item, previous) && !previous
			&& m_VehicleRack.SetEwEnabled("ew", m_VehicleRack.Revision("ew"), true) && role.IsLiveEnabled(), "uaz_ew_module_enables_emitter")) return;
		Check(RadioProfileEquals(m_VehicleRack, 0, mainTune, 34, -100, 4) && RadioProfileEquals(m_VehicleRack, 1, neighborTune, 35, -105, 0),
			"uaz_active_ew_does_not_change_other_rf_profiles");
		Check(m_VehicleRack.SetEwEnabled("ew", m_VehicleRack.Revision("ew"), false) && !role.IsLiveEnabled()
			&& m_VehicleRack.Revision("primary") == primaryRevision && m_VehicleRack.Revision("secondary") == secondaryRevision
			&& nativeRadio.IsPowered() == nativePower && nativeRadio.GetTransceiver(0) == intercom && intercom.IsMuted() == intercomMute
			&& main.GetFrequency() == mainTune && neighbor.GetFrequency() == neighborTune,
			"uaz_ew_stop_keeps_native_and_abstract_radio_states");
	}

	protected void TestPortableCarrier(ResourceName prefab, RICON_EGameRadioEquipment expected, string label, vector position)
	{
		IEntity entity = Spawn(prefab, position);
		if (!Check(entity != null, label + "_ew_authored_prefab_spawned")) return;
		RICON_RadioRackComponent rack = RICON_RadioRackComponent.Cast(entity.FindComponent(RICON_RadioRackComponent));
		RICON_JammerComponent role = RICON_JammerComponent.Cast(entity.FindComponent(RICON_JammerComponent));
		BaseRadioComponent radio = RICON_GameRadioEquipment.ReadNativeRadio(entity);
		int ordinal = RICON_GameRadioEquipment.RadioSlotIndex(radio, 0);
		if (!Check(rack && role && ordinal >= 0 && RICON_GameRadioEquipment.ReadType(radio) == expected && rack.IsMobileCarrier()
			&& rack.Configure(m_Configs.Get("id:portable")), label + "_ew_uses_mobile_catalog_with_native_radio")) return;
		RICON_RadioModuleItemComponent item = SpawnModule("ewMobile", position + "0 1 1");
		BaseTransceiver tx = radio.GetTransceiver(ordinal);
		int tune = tx.GetFrequency();
		bool powered = radio.IsPowered();
		RICON_RadioModuleItemComponent previous;
		if (!Check(item && !role.IsLiveEnabled() && rack.SetModule("ew", rack.Revision("ew"), item, previous) && !previous
			&& rack.SetEwEnabled("ew", rack.Revision("ew"), true) && role.IsLiveEnabled(), label + "_separate_ew_item_enables_emitter")) return;
		Check(RadioProfileEquals(rack, 0, tune, 30, -90, 0), label + "_ew_only_rack_preserves_native_radio_profile");
		Check(rack.SetModule("ew", rack.Revision("ew"), null, previous) && previous == item && !role.IsLiveEnabled()
			&& radio.IsPowered() == powered && radio.GetTransceiver(ordinal) == tx && tx.GetFrequency() == tune,
			label + "_ew_removal_keeps_native_radio_usable");
	}

	protected void TestJammerService()
	{
		RICON_EJammerMode mode = m_JammerRole.GetLiveMode();
		RICON_RadioModuleItemComponent item = SpawnModule("fiberGw", m_JammerSite.GetOrigin() + "0 2 1", true);
		RICON_RadioModuleItemComponent ew = SpawnModule("ewBlock", m_JammerSite.GetOrigin() + "0 2 2", true);
		if (!Check(item && ew && item.GetOwner() != ew.GetOwner(), "jammer_gateway_and_emitter_are_independent_entities")) return;
		RICON_RadioModuleItemComponent previous;
		int emptyEw = m_JammerRack.Revision("emitter");
		Check(!m_JammerRack.SetEwEnabled("emitter", emptyEw, true) && !m_JammerRole.IsLiveEnabled(), "missing_ew_module_cannot_enable_emitter");
		if (!Check(m_JammerRack.SetModule("emitter", emptyEw, ew, previous) && !previous
			&& !m_JammerRack.SetEwEnabled("emitter", emptyEw, true)
			&& m_JammerRack.SetEwEnabled("emitter", m_JammerRack.Revision("emitter"), true) && m_JammerRole.IsLiveEnabled(),
			"mounted_ew_module_enables_native_role_and_rejects_stale_command")) return;
		RICON_RfNoiseEmitter before = m_JammerRole.ReadAnyLiveEmission();
		Check(m_JammerRack.SetModule("service", m_JammerRack.Revision("service"), item, previous) && !previous, "jammer_service_module_mounted");
		Check(m_JammerRack.SetModule("service", m_JammerRack.Revision("service"), null, previous) && previous == item,
			"jammer_service_module_returns_as_same_entity");
		RICON_RfNoiseEmitter after = m_JammerRole.ReadAnyLiveEmission();
		Check(m_JammerRole.IsLiveEnabled() && m_JammerRole.GetLiveMode() == mode && before && after && after.m_bActive
			&& before.m_fTotalPowerDbm == after.m_fTotalPowerDbm, "service_module_removal_does_not_change_jammer_role");
		Check(m_JammerRack.SetModule("service", m_JammerRack.Revision("service"), item, previous) && !previous,
			"jammer_service_module_remounted");
		int serviceRevision = m_JammerRack.Revision("service");
		Check(m_JammerRack.SetEwEnabled("emitter", m_JammerRack.Revision("emitter"), false) && !m_JammerRole.IsLiveEnabled()
			&& m_JammerRack.Revision("service") == serviceRevision && m_JammerRack.SetModule("service", serviceRevision, null, previous)
			&& previous == item, "ew_stop_preserves_service_module_mount_and_generation");
	}

	protected RICON_MeshNodeComponent GatewayNode(vector offset, string network, float reach, bool forwarding)
	{
		RICON_MeshNodeComponent node = SpawnMeshBeacon(offset, forwarding);
		if (!node || !node.SetServerMeshTuning(network, 2450, reach)) return null;
		return node;
	}

	protected void SetupGateway()
	{
		m_A = GatewayNode("0 0 0", "rack-west", 1, false);
		m_M = GatewayNode("10 0 0", "rack-west", 1, true);
		m_C = GatewayNode("11 0 0", "rack-east", 20, true);
		m_B = GatewayNode("60 0 0", "rack-east", 1, false);
		m_D = GatewayNode("22 0 0", "rack-east", 20, false);
		if (!Check(m_A && m_M && m_C && m_B && m_D, "two_mesh_networks_with_qualified_gateway_ports")) { Finish(); return; }
		m_AccessA = m_Manager.Bind(m_A, true, false);
		RICON_GameMeshEndpoint recipient = m_Manager.Bind(m_B, false, true, m_BSink);
		RICON_GameMeshEndpoint notAllowed = m_Manager.Bind(m_D, false, true, m_DSink);
		if (!Check(m_AccessA && recipient && notAllowed, "both_allowed_and_disallowed_destinations_bound_to_observers")) { Finish(); return; }
		m_Ingress = RICON_RackWorldTransportFixture.ObserveRadio(m_A, m_M);
		m_Egress = RICON_RackWorldTransportFixture.ObserveFiber(m_C, m_B);
		if (!Check(m_Ingress.m_Link && m_Egress.m_Link && m_Manager.PublishMedium(m_Ingress, m_A, m_M, GATEWAY_WITNESS_MS)
			&& m_Manager.PublishMedium(m_Egress, m_C, m_B, GATEWAY_WITNESS_MS), "live_graph_has_evaluated_rf_ingress_and_fiber_egress")) { Finish(); return; }
		m_Policy = new RICON_TransportGateway();
		m_Policy.m_iOrigin = m_A.ReadNodeId(); m_Policy.m_iOriginGeneration = m_Manager.NodeGeneration(m_A.ReadNodeId());
		m_Policy.m_iRecipient = m_B.ReadNodeId(); m_Policy.m_iRecipientGeneration = m_Manager.NodeGeneration(m_B.ReadNodeId());
		m_Policy.m_bIngressAllowed = true; m_Policy.m_bEgressAllowed = true;
		m_Policy.m_fRateBps = 40000; m_Policy.m_fDelayMs = 2;
		m_GatewayItem = SpawnModule("fiberGw", m_Mast.GetOrigin() + "0 2 1", true);
		if (!Check(m_GatewayItem != null && m_RelayRole.IsGmEnabled(), "standalone_bridge_module_and_enabled_native_relay_role")) { Finish(); return; }
		int unmounted = m_MastRack.Revision("forward");
		Check(!PublishGateway(unmounted) && !Offers(m_B, 709), "no_cross_network_route_before_gateway_module");
		RICON_RadioModuleItemComponent previous;
		RICON_RadioModuleItemComponent wrongDomain = SpawnModule("fiberGw", m_Mast.GetOrigin() + "0 2 2");
		Check(wrongDomain && wrongDomain.ModuleId() == m_GatewayItem.ModuleId()
			&& !m_MastRack.SetModule("forward", unmounted, wrongDomain, previous) && !previous
			&& m_MastRack.Revision("forward") == unmounted, "same_id_and_socket_from_mobile_catalog_rejected_by_station");
		if (!Check(m_MastRack.SetModule("forward", unmounted, m_GatewayItem, previous) && !previous && !PublishGateway(unmounted),
			"gateway_module_mount_rejects_stale_publication")) { Finish(); return; }
		m_Policy.m_bEgressAllowed = false;
		Check(!PublishGateway(m_MastRack.Revision("forward")) && !Offers(m_B, 710), "gateway_policy_denies_output_without_grant");
		m_Policy.m_bEgressAllowed = true;
		if (!Check(PublishGateway(m_MastRack.Revision("forward")) && Offers(m_B, 711), "gateway_authorized_datagram_queued")) { Finish(); return; }
		Check(!Offers(m_D, 712), "gateway_binding_rejects_unpermitted_destination");
		GetGame().GetCallqueue().CallLater(VerifyDeliveryAndRemove, 380, false);
	}

	protected bool PublishGateway(int revision)
	{
		return m_MastRack.PublishGateway("forward", revision, m_Manager, m_M, m_C, m_Ingress, m_Egress, m_Policy, GATEWAY_WITNESS_MS);
	}

	protected bool Offers(RICON_MeshNodeComponent target, int sequence)
	{
		return m_Manager.Offer(m_AccessA, target.ReadNodeId(), sequence, 1000, m_aData) == RICON_EMeshOffer.ACCEPTED;
	}

	protected void VerifyDeliveryAndRemove()
	{
		Check(m_BSink.Has(711, m_aData) && m_BSink.m_Received.Count() == 1 && m_BSink.m_iBytes == m_aData.Count()
			&& m_BSink.m_Received[0].m_aEdgeKeys.Count() == 3 && m_BSink.m_Received[0].m_aEdgeKeys[2].Contains("/line."),
			"exact_datagram_traverses_rf_gateway_and_fiber_once");
		Check(m_DSink.m_Received.IsEmpty() && m_DSink.m_iBytes == 0, "bound_but_unpermitted_receiver_has_zero_bytes");
		bool withdrew = m_Manager.WithdrawMedium(m_Egress.m_Link.m_sPortKey);
		bool restored = m_Manager.PublishMedium(m_Egress, m_C, m_B, GATEWAY_WITNESS_MS);
		Check(withdrew && restored && !Offers(m_B, 717), "fiber_reconnect_cannot_revive_old_gateway_authority");
		Check(PublishGateway(m_MastRack.Revision("forward")), "both_current_legs_authorize_new_gateway_publication");
		RICON_RadioModuleItemComponent previous;
		Check(m_MastRack.SetModule("forward", m_MastRack.Revision("forward"), null, previous) && previous == m_GatewayItem
			&& !Offers(m_B, 713), "gateway_removal_withdraws_cross_network_route");
		if (!Check(m_MastRack.SetModule("forward", m_MastRack.Revision("forward"), m_GatewayItem, previous)
			&& PublishGateway(m_MastRack.Revision("forward")) && Offers(m_B, 714), "returned_gateway_restores_route")) { Finish(); return; }
		m_MastRack.SetRackPower(false);
		Check(!Offers(m_B, 715) && m_RelayRole.IsGmEnabled(), "rack_cutoff_withdraws_route_but_preserves_native_relay_role");
		m_MastRack.SetRackPower(true);
		if (!Check(PublishGateway(m_MastRack.Revision("forward")), "gateway_edge_republishes_after_power_restore")) { Finish(); return; }
		SCR_EntityHelper.DeleteEntityAndChildren(m_GatewayItem.GetOwner());
		Check(!Offers(m_B, 716) && m_RelayRole.IsGmEnabled(), "gateway_entity_deletion_retracts_edge_without_disabling_relay");
		GetGame().GetCallqueue().CallLater(VerifyNoStaleDelivery, 380, false);
	}

	protected void VerifyNoStaleDelivery()
	{
		Check(m_BSink.m_Received.Count() == 1 && m_BSink.m_iBytes == m_aData.Count() && m_DSink.m_iBytes == 0,
			"no_stale_or_duplicate_payload_after_gateway_changes");
		// Истечение TTL посылки прежней фазы изолирует следующие испытания транспорта.
		GetGame().GetCallqueue().CallLater(StartNextOutput, 700, false);
	}

	protected void StartNextOutput()
	{
		if (m_iOutputIndex >= m_aOutputs.Count()) { FinishOutputTests(); return; }
		string output = m_aOutputs[m_iOutputIndex];
		RICON_RadioModuleItemComponent item = SpawnModule(output + "Gw", m_Mast.GetOrigin() + "0 2 1", true);
		RICON_RadioModuleItemComponent previous;
		if (!Check(item && m_MastRack.SetModule("forward", m_MastRack.Revision("forward"), item, previous), output + "_gateway_module_mounted")) { Finish(); return; }
		int revision = m_MastRack.Revision("forward");
		Check(!PublishGateway(revision) && !Offers(m_B, 780 + m_iOutputIndex), output + "_foreign_egress_rejected");
		if (!Check(m_Manager.WithdrawMedium(m_Egress.m_Link.m_sPortKey), output + "_old_egress_removed_before_send")) { Finish(); return; }
		m_Egress = RICON_RackWorldTransportFixture.ObserveOutput(output, m_C, m_B);
		if (!Check(m_Egress.m_Link && m_Egress.m_Link.m_eKind == m_aOutputKinds[m_iOutputIndex]
			&& m_Manager.PublishMedium(m_Egress, m_C, m_B, GATEWAY_WITNESS_MS) && PublishGateway(revision), output + "_typed_egress_added_to_live_gateway")) { Finish(); return; }
		array<int> payload = {37, m_iOutputIndex, 201, 255};
		m_aOutputPayload = payload;
		Check(m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 790 + m_iOutputIndex, 1000, m_aOutputPayload) == RICON_EMeshOffer.ACCEPTED
			&& !Offers(m_D, 780 + m_iOutputIndex), output + "_only_authorized_recipient_enqueued");
		GetGame().GetCallqueue().CallLater(VerifyOutput, 380, false);
	}

	protected void VerifyOutput()
	{
		int sequence = 790 + m_iOutputIndex;
		int count = m_BSink.m_Received.Count();
		RICON_MeshDelivery delivery;
		if (count > 0) delivery = m_BSink.m_Received[count - 1];
		Check(m_BSink.Has(sequence, m_aOutputPayload) && count == m_iOutputIndex + 2 && delivery && delivery.m_iSequence == sequence
			&& delivery.m_iSource == m_A.ReadNodeId() && delivery.m_iDestination == m_B.ReadNodeId() && delivery.m_aEdgeKeys.Count() == 3
			&& delivery.m_aEdgeKeys[0].Contains("/" + m_Ingress.m_Link.m_sPortKey + "/") && delivery.m_aEdgeKeys[1].Contains("/rack.")
			&& delivery.m_aEdgeKeys[2].Contains("/" + m_Egress.m_Link.m_sPortKey + "/") && m_DSink.m_iBytes == 0,
			m_aOutputs[m_iOutputIndex] + "_exact_bytes_via_selected_medium_only");
		m_iOutputIndex++;
		StartNextOutput();
	}

	protected void FinishOutputTests()
	{
		if (System.IsCLIParam("riconRackExamples"))
		{
			m_ExampleVehicle = Spawn(VEHICLE_RACK, m_vAnchor + "60 0 30");
			m_ExamplePocket = Spawn(PORTABLE_EW_POCKET, m_vAnchor + "65 0 32");
			m_ExampleManpack = Spawn(PORTABLE_EW_MANPACK, m_vAnchor + "69 0 32");
			GetGame().GetCallqueue().CallLater(VerifyExampleAutoBinding, 300, false);
			return;
		}
		Finish();
	}

	protected void VerifyExampleAutoBinding()
	{
		if (!Check(m_ExampleVehicle && m_ExamplePocket && m_ExampleManpack, "fresh_example_carriers_spawned")) { Finish(); return; }
		RICON_RadioRackComponent vehicle = RICON_RadioRackComponent.Cast(m_ExampleVehicle.FindComponent(RICON_RadioRackComponent));
		RICON_RadioRackComponent pocket = RICON_RadioRackComponent.Cast(m_ExamplePocket.FindComponent(RICON_RadioRackComponent));
		RICON_RadioRackComponent manpack = RICON_RadioRackComponent.Cast(m_ExampleManpack.FindComponent(RICON_RadioRackComponent));
		Check(vehicle && vehicle.Revision("radio0") == 1 && vehicle.Revision("antenna0") == 1 && vehicle.Revision("radio1") == 1
			&& vehicle.Revision("antenna1") == 1 && vehicle.Revision("service") == 1 && vehicle.Revision("ew") == 1,
			"server_profile_automatically_configures_fresh_uaz_by_prefab");
		Check(pocket && pocket.Revision("ew") == 1 && manpack && manpack.Revision("ew") == 1,
			"server_profile_automatically_configures_fresh_portable_ew_prefabs");
		IEntity fieldItem = Spawn("{5C3F908B68BC4BBC}Prefabs/Radios/RICON_ExpansionModule.et", m_ExamplePocket.GetOrigin());
		RICON_RadioModuleItemComponent module;
		if (fieldItem) module = RICON_RadioModuleItemComponent.Cast(fieldItem.FindComponent(RICON_RadioModuleItemComponent));
		RICON_RadioModuleItemComponent previous;
		Check(module && module.ConfigureFromCatalog("rack.pocket.ew", "mobile") && pocket
			&& pocket.SetModule("ew", pocket.Revision("ew"), module, previous)
			&& pocket.SetEwEnabled("ew", pocket.Revision("ew"), true), "production_module_prefab_uses_installed_catalog");
		if (fieldItem) SCR_EntityHelper.DeleteEntityAndChildren(fieldItem);
		RICON_JammerComponent emitter = RICON_JammerComponent.Cast(m_ExamplePocket.FindComponent(RICON_JammerComponent));
		Check(emitter && !emitter.IsLiveEnabled(), "deleting_production_module_stops_only_its_emitter");
		Finish();
	}

	override protected bool Check(bool ok, string label)
	{
		m_iChecks++;
		if (!ok) m_iFailures++;
		PrintFormat("[RICON_RADIO_RACK_WORLD] check=%1 ok=%2 label=%3", m_iChecks, ok, label);
		return ok;
	}

	override protected void Finish()
	{
		foreach (IEntity spawned : m_aSpawned)
			if (spawned && !spawned.IsDeleted()) SCR_EntityHelper.DeleteEntityAndChildren(spawned);
		m_aSpawned.Clear();
		PrintFormat("[RICON_RADIO_RACK_WORLD] checks=%1 failures=%2", m_iChecks, m_iFailures);
		if (m_iFailures == 0) Print("[RICON_RADIO_RACK_WORLD] done: PASS");
		else Print("[RICON_RADIO_RACK_WORLD] done: FAIL");
	}
}

modded class ArmaReforgerScripted
{
	protected ref RICON_RadioRackWorldProbe m_RICON_RadioRackWorldProbe;

	override bool OnGameStart()
	{
		bool started = super.OnGameStart();
		string flag;
		if (started && !m_RICON_RadioRackWorldProbe && System.IsCLIParam("noBackend") && System.IsCLIParam("noSound")
			&& System.GetCLIParam("riconRadioRackWorld", flag) && flag == "1")
		{
			m_RICON_RadioRackWorldProbe = new RICON_RadioRackWorldProbe();
			GetCallqueue().CallLater(m_RICON_RadioRackWorldProbe.Run, 1500, false);
		}
		return started;
	}
}
