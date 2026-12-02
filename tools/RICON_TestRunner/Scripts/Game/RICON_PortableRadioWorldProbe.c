//! TOOL_ONLY. Серверная проба сменных модулей на двух настоящих переносных рациях.
class RICON_PortableRadioWorldProbe
{
	protected static const ResourceName POCKET = "{40B8B559FB29ADCA}Prefabs/Radios/RICON_DemoPocket.et";
	protected static const ResourceName MANPACK = "{44735C29D1FEA086}Prefabs/Radios/RICON_DemoManpack.et";
	protected static const ResourceName MODULE_ANTENNA = "{B03E22E4F1BD486A}Prefabs/RICON_Portable/RICON_TestAntenna.et";
	protected static const ResourceName MODULE_BATTERY = "{57CD797BEEEA4937}Prefabs/RICON_Portable/RICON_TestBattery.et";
	protected static const string ANTENNA_SOCKET = "test-whip";
	protected static const string BATTERY_SOCKET = "test-pack";
	protected static const float NO_ANTENNA_LOSS_DB = 20;
	protected static const float SHORT_PACK_CHARGE_WH = 0.002;
	protected static const float SHORT_PACK_RESERVE_WH = 0.001;

	protected IEntity m_PocketEntity, m_ManpackEntity;
	protected BaseRadioComponent m_PocketRadio, m_ManpackRadio;
	protected RICON_GameRadioEquipmentComponent m_Pocket, m_Manpack;
	protected ref RICON_PortableBattery m_Standard, m_Extended, m_ShortPack;
	protected ref array<int> m_aPocketFrequencies = {}, m_aManpackFrequencies = {};
	protected string m_sPocketKey, m_sManpackKey;
	protected int m_iChecks, m_iFailures;
	protected float m_fRemovedChargeWh;
	protected IEntity m_ModuleRadioA, m_ModuleRadioB, m_TestAntenna, m_TestBattery;
	protected BaseRadioComponent m_ModuleNativeA, m_ModuleNativeB;
	protected RICON_GameRadioEquipmentComponent m_ModuleStationA, m_ModuleStationB;
	protected RICON_RadioModuleItemComponent m_AntennaItem, m_BatteryItem;
	protected int m_iBeforeDeletion;

	void Run()
	{
		BaseWorld world = GetGame().GetWorld();
		RICON_CommsManagerComponent comms = RICON_CommsManagerComponent.GetInstance();
		if (!Check(world && !world.IsEditMode() && comms && comms.GetOwner() && Replication.IsServer() && !Replication.IsClient()
			&& RplSession.Mode() == RplMode.None, "authority_standalone_world")) { Finish(); return; }
		vector anchor = comms.GetOwner().GetOrigin() + "0 2 0";
		m_PocketEntity = Spawn(POCKET, world, anchor);
		m_ManpackEntity = Spawn(MANPACK, world, anchor + "3 0 0");
		m_PocketRadio = RICON_GameRadioEquipment.ReadNativeRadio(m_PocketEntity);
		m_ManpackRadio = RICON_GameRadioEquipment.ReadNativeRadio(m_ManpackEntity);
		if (!Check(m_PocketRadio && m_ManpackRadio && m_PocketRadio != m_ManpackRadio, "two_live_native_radios")) { Finish(); return; }
		m_Pocket = RICON_GameRadioEquipmentComponent.Cast(m_PocketEntity.FindComponent(RICON_GameRadioEquipmentComponent));
		m_Manpack = RICON_GameRadioEquipmentComponent.Cast(m_ManpackEntity.FindComponent(RICON_GameRadioEquipmentComponent));
		if (!Check(m_Pocket && m_Manpack && m_Pocket.ReadEquipment() == RICON_EGameRadioEquipment.POCKET
			&& m_Manpack.ReadEquipment() == RICON_EGameRadioEquipment.MANPACK, "authored_pocket_and_manpack_classes")) { Finish(); return; }
		if (!Check(ReadFrequencies(m_PocketRadio, m_aPocketFrequencies) && ReadFrequencies(m_ManpackRadio, m_aManpackFrequencies)
			&& m_aPocketFrequencies[0] != m_aPocketFrequencies[1], "known_native_main_and_neighbor_slots")) { Finish(); return; }
		m_sPocketKey = m_PocketRadio.GetEncryptionKey();
		m_sManpackKey = m_ManpackRadio.GetEncryptionKey();

		Check(m_Pocket.PortableModuleRevision() == 0 && m_Manpack.PortableModuleRevision() == 0, "portable_modules_opt_in");
		bool manpackPowered = m_ManpackRadio.IsPowered();
		if (!Check(m_Pocket.ConfigurePortableModules(ANTENNA_SOCKET, BATTERY_SOCKET, 0, 12, NO_ANTENNA_LOSS_DB),
			"enable_pocket_modules")) { Finish(); return; }
		Check(m_Manpack.PortableModuleRevision() == 0 && m_ManpackRadio.IsPowered() == manpackPowered, "neighbor_unconfigured_state_unchanged");
		CheckAntenna();
		// Дополнительный отказ при попытке вручную включить станцию с пустым гнездом.
		m_PocketRadio.SetPower(true);
		GetGame().GetCallqueue().CallLater(InstallPacks, 550, false);
	}

	protected void CheckAntenna()
	{
		float centerMHz = m_aPocketFrequencies[0] * 0.001;
		RICON_PortableAntennaProfile antenna = new RICON_PortableAntennaProfile();
		antenna.m_sSocket = "test-incompatible-whip";
		antenna.m_fLowMHz = centerMHz - 0.05;
		antenna.m_fHighMHz = centerMHz + 0.05;
		antenna.m_fGainDb = 3;
		int before = m_Pocket.PortableModuleRevision();
		Check(!m_Pocket.SetPortableAntenna(before, antenna) && m_Pocket.PortableModuleRevision() == before,
			"incompatible_antenna_preserves_revision");
		antenna.m_sSocket = ANTENNA_SOCKET;
		Check(m_Pocket.SetPortableAntenna(before, antenna) && !m_Pocket.SetPortableAntenna(before, null), "installed_antenna_rejects_stale_remove");
		antenna.m_fGainDb = 10;
		RICON_RadioRfProfile onBand = Project(m_Pocket, m_aPocketFrequencies[0]);
		RICON_RadioRfProfile offBand = Project(m_Pocket, m_aPocketFrequencies[1]);
		RICON_RadioRfProfile unconfigured = Project(m_Manpack, m_aManpackFrequencies[0]);
		Check(onBand.m_fTxGainDbi == 3 && onBand.m_fRxGainDbi == 3 && offBand.m_fTxGainDbi == -NO_ANTENNA_LOSS_DB
			&& offBand.m_fRxGainDbi == -NO_ANTENNA_LOSS_DB && unconfigured.m_fTxGainDbi == 0 && unconfigured.m_fRxGainDbi == 0,
			"antenna_profile_projects_by_slot_band_and_copies_input");
		int installed = m_Pocket.PortableModuleRevision();
		Check(m_Pocket.SetPortableAntenna(installed, null) && Project(m_Pocket, m_aPocketFrequencies[0]).m_fRxGainDbi == -NO_ANTENNA_LOSS_DB,
			"antenna_removal_applies_missing_antenna_loss");
	}

	protected void InstallPacks()
	{
		if (!Check(!m_PocketRadio.IsPowered(), "native_power_off_without_battery")) { Finish(); return; }
		RICON_PortableBattery previous;
		RICON_PortableBattery incompatible = new RICON_PortableBattery("test-incompatible-pack", 3, 2);
		int before = m_Pocket.PortableModuleRevision();
		Check(!m_Pocket.SwapPortableBattery(before, incompatible, previous) && !previous && m_Pocket.PortableModuleRevision() == before,
			"incompatible_battery_preserves_revision");
		m_Standard = new RICON_PortableBattery(BATTERY_SOCKET, 3, 2);
		m_Extended = new RICON_PortableBattery(BATTERY_SOCKET, 6, 5);
		if (!Check(m_Pocket.SwapPortableBattery(before, m_Standard, previous) && !previous && !m_PocketRadio.IsPowered(),
			"charged_insert_requires_explicit_power_on")) { Finish(); return; }
		Check(!m_Pocket.SwapPortableBattery(before, m_Extended, previous) && !previous, "stale_battery_command_rejected");
		// Ускоренный разряд нужен только для наблюдения срабатывания порога на одном живом тике.
		if (!Check(m_Manpack.ConfigurePortableModules(ANTENNA_SOCKET, BATTERY_SOCKET, SHORT_PACK_RESERVE_WH, 36, NO_ANTENNA_LOSS_DB),
			"enable_manpack_modules")) { Finish(); return; }
		int manpackRevision = m_Manpack.PortableModuleRevision();
		Check(!m_Manpack.SwapPortableBattery(manpackRevision, m_Standard, previous) && !previous
			&& m_Manpack.PortableModuleRevision() == manpackRevision, "same_battery_cannot_feed_two_radios");
		m_ShortPack = new RICON_PortableBattery(BATTERY_SOCKET, 1, SHORT_PACK_CHARGE_WH);
		if (!Check(m_Manpack.SwapPortableBattery(manpackRevision, m_ShortPack, previous), "install_test_only_short_charge")) { Finish(); return; }
		m_PocketRadio.SetPower(true);
		m_ManpackRadio.SetPower(true);
		Check(m_PocketRadio.IsPowered() && m_ManpackRadio.IsPowered(), "native_power_on_with_charged_pack");
		GetGame().GetCallqueue().CallLater(VerifyDrain, 950, false);
	}

	protected void VerifyDrain()
	{
		Check(m_Standard.ChargeWh() < 2 && m_Standard.ChargeWh() > 0 && m_PocketRadio.IsPowered(), "powered_pocket_consumes_its_own_charge");
		Check(m_ShortPack.ChargeWh() <= SHORT_PACK_RESERVE_WH && !m_ManpackRadio.IsPowered(), "depleted_manpack_shuts_native_power_off");
		RICON_PortableBattery previous;
		int before = m_Pocket.PortableModuleRevision();
		Check(!m_Pocket.SwapPortableBattery(before - 1, m_Extended, previous) && !previous && m_PocketRadio.IsPowered(),
			"rejected_live_swap_keeps_native_power");
		if (!Check(m_Pocket.SwapPortableBattery(before, m_Extended, previous) && previous == m_Standard && !m_PocketRadio.IsPowered(),
			"live_swap_releases_same_pack_and_switches_radio_off")) { Finish(); return; }
		m_fRemovedChargeWh = previous.ChargeWh();
		Check(m_fRemovedChargeWh > 0 && m_fRemovedChargeWh < 2 && m_Extended.CapacityWh() == 6 && m_Extended.ChargeWh() == 5,
			"different_capacity_and_removed_pack_keep_charge");
		m_PocketRadio.SetPower(true);
		GetGame().GetCallqueue().CallLater(VerifyPreservation, 550, false);
	}

	protected void VerifyPreservation()
	{
		Check(m_PocketRadio.IsPowered() && m_Extended.ChargeWh() < 5 && m_Standard.ChargeWh() == m_fRemovedChargeWh,
			"removed_pack_does_not_drain_while_replacement_is_active");
		RICON_PortableBattery previous;
		Check(m_Manpack.SwapPortableBattery(m_Manpack.PortableModuleRevision(), m_Standard, previous) && previous == m_ShortPack,
			"detached_pack_can_feed_other_compatible_radio");
		m_ManpackRadio.SetPower(true);
		Check(m_ManpackRadio.IsPowered() && m_PocketRadio.IsPowered(), "power_restored_after_replacing_depleted_pack");
		Check(SameTuning(m_PocketRadio, m_aPocketFrequencies, m_sPocketKey)
			&& SameTuning(m_ManpackRadio, m_aManpackFrequencies, m_sManpackKey), "native_frequencies_and_keys_preserved");
		CheckChannelMemory();
		CheckConfiguredStations();
	}

	protected void CheckChannelMemory()
	{
		string failure;
		bool ok = RICON_RadioChannelMemoryWorldChecks.Run(m_PocketEntity.GetWorld(), m_PocketEntity.GetOrigin() + "12 2 0", failure);
		if (!ok) Print("[RICON_RADIO_CHANNEL_MEMORY] FAIL " + failure);
		Check(ok, "channel_memory_native_transfer_and_policy");
	}

	protected void CheckConfiguredStations()
	{
		ref map<string, ref RICON_GameRadioHardwareSettings> published;
		if (System.IsCLIParam("riconPortableVerifyExample"))
		{
			RICON_GameRadioHardwareSettings pocketEntry, manpackEntry;
			if (RICON_GameRadioEquipment.ReadHardwareProfiles(published) && published)
			{
				pocketEntry = published.Get("id:RICON_Pocket_1");
				manpackEntry = published.Get("id:RICON_Manpack_1");
			}
			Check(published && published.Count() == 11
				&& published.Get("prefab:{1D4C9F20B87A6E35}Prefabs/Radios/RICON_PanelPRC152A.et")
				&& published.Get("prefab:{A64BD21590FE378C}Prefabs/Radios/RICON_PanelRT1523.et")
				&& pocketEntry && pocketEntry.m_PortableModules
				&& manpackEntry && manpackEntry.m_PortableModules,
				"documented_example_loaded_from_profile");
		}
		JsonLoadContext catalogJson = new JsonLoadContext();
		JsonLoadContext json = new JsonLoadContext();
		ref map<string, ref RICON_PortableModuleDefinition> catalog;
		ref map<string, ref RICON_GameRadioHardwareSettings> profiles;
		if (!Check(catalogJson.LoadFromString(RICON_MeshNetworkFixtures.PortableModuleCatalogFixture())
			&& RICON_PortableModuleDefinition.ParseCatalog(catalogJson, catalog)
			&& json.LoadFromString(RICON_MeshNetworkFixtures.PortableHardwareFixture())
			&& RICON_GameRadioEquipment.ParseHardwareProfiles(json, catalog, profiles), "separate_module_catalog_and_radio_profiles_parse_in_game")) { Finish(); return; }
		RICON_GameRadioHardwareSettings entry = profiles.Get("id:Portable");
		if (!Check(entry && entry.m_PortableModules, "catalog_module_options_for_test_station")) { Finish(); return; }
		RICON_PortableModuleOptions options = entry.m_PortableModules;
		BaseWorld world = m_ManpackEntity.GetWorld();
		vector anchor = m_ManpackEntity.GetOrigin() + "6 1 0";
		m_ModuleRadioA = Spawn(MANPACK, world, anchor);
		m_ModuleRadioB = Spawn(MANPACK, world, anchor + "3 0 0");
		m_ModuleNativeA = RICON_GameRadioEquipment.ReadNativeRadio(m_ModuleRadioA);
		m_ModuleNativeB = RICON_GameRadioEquipment.ReadNativeRadio(m_ModuleRadioB);
		if (!Check(m_ModuleNativeA && m_ModuleNativeB && m_ModuleNativeA != m_ModuleNativeB, "two_configured_native_stations_spawned")) { Finish(); return; }
		m_ModuleStationA = RICON_GameRadioEquipmentComponent.Cast(m_ModuleRadioA.FindComponent(RICON_GameRadioEquipmentComponent));
		m_ModuleStationB = RICON_GameRadioEquipmentComponent.Cast(m_ModuleRadioB.FindComponent(RICON_GameRadioEquipmentComponent));
		if (!Check(m_ModuleStationA && m_ModuleStationB && m_ModuleStationA.ConfigurePortableModuleOptions(options)
			&& m_ModuleStationB.ConfigurePortableModuleOptions(options), "same_profile_applied_to_two_native_stations")) { Finish(); return; }

		int revision = m_ModuleStationA.PortableModuleRevision();
		Check(!m_ModuleStationA.SetPortableAntennaById(revision, "b") && m_ModuleStationA.SetPortableAntennaById(revision, "a")
			&& Project(m_ModuleStationA, 38000).m_fRxGainDbi == 4, "configured_antenna_requires_allowed_typed_id");
		RICON_PortableBattery raw = new RICON_PortableBattery("pack", 12, 5);
		RICON_PortableBattery previous;
		int packRevision = m_ModuleStationA.PortableModuleRevision();
		Check(!m_ModuleStationA.SwapPortableBattery(packRevision, raw, previous) && m_ModuleStationA.SwapPortableBattery(packRevision,
			options.CreateBattery("b", 5), previous), "configured_station_accepts_only_catalog_pack_instance");
		Check(m_ModuleStationA.SetPortableAntennaById(m_ModuleStationA.PortableModuleRevision(), "")
			&& m_ModuleStationA.SwapPortableBattery(m_ModuleStationA.PortableModuleRevision(), null, previous), "empty_module_slots_before_entity_test");

		m_TestAntenna = Spawn(MODULE_ANTENNA, world, anchor + "0 1 1");
		m_TestBattery = Spawn(MODULE_BATTERY, world, anchor + "0 1 2");
		if (!Check(m_TestAntenna && m_TestBattery && m_TestAntenna != m_TestBattery && !m_TestAntenna.GetParent() && !m_TestBattery.GetParent(),
			"antenna_and_battery_spawn_as_separate_world_entities")) { Finish(); return; }
		m_AntennaItem = RICON_RadioModuleItemComponent.Cast(m_TestAntenna.FindComponent(RICON_RadioModuleItemComponent));
		m_BatteryItem = RICON_RadioModuleItemComponent.Cast(m_TestBattery.FindComponent(RICON_RadioModuleItemComponent));
		if (!Check(m_AntennaItem && m_BatteryItem && m_AntennaItem.Configure(catalog.Get("a")) && m_BatteryItem.Configure(catalog.Get("b"), 5)
			&& m_AntennaItem.ModuleId() == "a" && m_BatteryItem.ModuleId() == "b" && m_BatteryItem.ChargeWh() == 5,
			"standalone_module_entities_take_catalog_definitions")) { Finish(); return; }
		TestModuleMounts();
	}

	protected void TestModuleMounts()
	{
		RICON_RadioModuleItemComponent previous;
		Check(!m_ModuleStationA.SetPortableModuleItem(m_ModuleStationA.PortableModuleRevision(), "battery", m_AntennaItem, previous) && !previous,
			"antenna_entity_rejected_as_battery");
		if (!Check(m_ModuleStationA.SetPortableModuleItem(m_ModuleStationA.PortableModuleRevision(), "antenna", m_AntennaItem, previous)
			&& !previous && m_ModuleStationA.SetPortableModuleItem(m_ModuleStationA.PortableModuleRevision(), "battery", m_BatteryItem, previous)
			&& !previous && Project(m_ModuleStationA, 38000).m_fRxGainDbi == 4, "physical_modules_mount_on_first_station")) { Finish(); return; }
		int secondRevision = m_ModuleStationB.PortableModuleRevision();
		bool deniedAntenna = !m_ModuleStationB.SetPortableModuleItem(secondRevision, "antenna", m_AntennaItem, previous) && !previous;
		bool deniedBattery = !m_ModuleStationB.SetPortableModuleItem(secondRevision, "battery", m_BatteryItem, previous) && !previous;
		Check(deniedAntenna && deniedBattery && m_ModuleStationB.PortableModuleRevision() == secondRevision,
			"same_physical_modules_cannot_mount_on_second_station");
		m_ModuleNativeA.SetPower(true);
		Check(m_ModuleNativeA.IsPowered() && !m_ModuleNativeB.IsPowered(), "physical_pack_powers_only_its_host");
		GetGame().GetCallqueue().CallLater(MovePhysicalModules, 550, false);
	}

	protected void MovePhysicalModules()
	{
		Check(m_BatteryItem.ChargeWh() < 5 && m_BatteryItem.ChargeWh() > 1, "physical_battery_retains_its_live_charge");
		RICON_RadioModuleItemComponent previous;
		bool antennaMoved = m_ModuleStationA.SetPortableModuleItem(m_ModuleStationA.PortableModuleRevision(), "antenna", null, previous)
			&& previous == m_AntennaItem && m_ModuleStationB.SetPortableModuleItem(m_ModuleStationB.PortableModuleRevision(), "antenna", m_AntennaItem, previous)
			&& !previous;
		Check(antennaMoved && Project(m_ModuleStationA, 38000).m_fRxGainDbi == -NO_ANTENNA_LOSS_DB
			&& Project(m_ModuleStationB, 38000).m_fRxGainDbi == 4, "antenna_entity_moves_and_reprojects_only_new_host");
		if (!Check(m_ModuleStationA.SetPortableModuleItem(m_ModuleStationA.PortableModuleRevision(), "battery", null, previous)
			&& previous == m_BatteryItem && !m_ModuleNativeA.IsPowered(), "battery_detach_returns_same_entity_and_revokes_old_power")) { Finish(); return; }
		float removedCharge = previous.ChargeWh();
		Check(removedCharge > 1 && removedCharge < 5 && m_ModuleStationB.SetPortableModuleItem(m_ModuleStationB.PortableModuleRevision(), "battery", m_BatteryItem, previous)
			&& !previous && m_BatteryItem.ChargeWh() == removedCharge && !m_ModuleNativeB.IsPowered(), "battery_entity_moves_without_resetting_charge");
		m_ModuleNativeB.SetPower(true);
		Check(!m_ModuleNativeA.IsPowered() && m_ModuleNativeB.IsPowered(), "moved_battery_powers_new_host_only");
		m_iBeforeDeletion = m_ModuleStationB.PortableModuleRevision();
		SCR_EntityHelper.DeleteEntityAndChildren(m_TestAntenna);
		SCR_EntityHelper.DeleteEntityAndChildren(m_TestBattery);
		GetGame().GetCallqueue().CallLater(VerifyModuleDeletion, 550, false);
	}

	protected void VerifyModuleDeletion()
	{
		Check((!m_TestAntenna || m_TestAntenna.IsDeleted()) && (!m_TestBattery || m_TestBattery.IsDeleted()), "installed_module_entities_deleted_in_world");
		Check(m_ModuleStationB.PortableModuleRevision() > m_iBeforeDeletion && !m_ModuleNativeB.IsPowered()
			&& Project(m_ModuleStationB, 38000).m_fRxGainDbi == -NO_ANTENNA_LOSS_DB,
			"entity_deletion_revokes_antenna_gain_and_native_battery_power");
		Finish();
	}

	protected IEntity Spawn(ResourceName resource, BaseWorld world, vector position)
	{
		Resource prefab = Resource.Load(resource);
		if (!prefab || !prefab.IsValid()) return null;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		params.Transform[3] = position;
		return GetGame().SpawnEntityPrefab(prefab, world, params);
	}

	protected bool ReadFrequencies(BaseRadioComponent radio, array<int> frequencies)
	{
		for (int ordinal = 0; ordinal < 2; ordinal++)
		{
			int index = RICON_GameRadioEquipment.RadioSlotIndex(radio, ordinal);
			if (index < 0) return false;
			BaseTransceiver slot = radio.GetTransceiver(index);
			if (!slot || slot.GetFrequency() <= 0) return false;
			frequencies.Insert(slot.GetFrequency());
		}
		return true;
	}

	protected bool SameTuning(BaseRadioComponent radio, array<int> frequencies, string key)
	{
		array<int> observed = {};
		return ReadFrequencies(radio, observed) && observed[0] == frequencies[0] && observed[1] == frequencies[1]
			&& radio.GetEncryptionKey() == key;
	}

	protected RICON_RadioRfProfile Project(RICON_GameRadioEquipmentComponent equipment, int tuneKHz)
	{
		RICON_RadioRfProfile profile = new RICON_RadioRfProfile();
		profile.m_fFrequencyMHz = tuneKHz * 0.001;
		profile.m_fRxBandwidthHz = 25000;
		equipment.ApplyPortableAntenna(profile);
		return profile;
	}

	protected bool Check(bool ok, string label)
	{
		m_iChecks++;
		if (!ok) m_iFailures++;
		PrintFormat("[RICON_PORTABLE_RADIO_WORLD] check=%1 ok=%2 label=%3", m_iChecks, ok, label);
		return ok;
	}

	protected void Finish()
	{
		if (m_PocketEntity && !m_PocketEntity.IsDeleted()) SCR_EntityHelper.DeleteEntityAndChildren(m_PocketEntity);
		if (m_ManpackEntity && !m_ManpackEntity.IsDeleted()) SCR_EntityHelper.DeleteEntityAndChildren(m_ManpackEntity);
		if (m_ModuleRadioA && !m_ModuleRadioA.IsDeleted()) SCR_EntityHelper.DeleteEntityAndChildren(m_ModuleRadioA);
		if (m_ModuleRadioB && !m_ModuleRadioB.IsDeleted()) SCR_EntityHelper.DeleteEntityAndChildren(m_ModuleRadioB);
		if (m_TestAntenna && !m_TestAntenna.IsDeleted()) SCR_EntityHelper.DeleteEntityAndChildren(m_TestAntenna);
		if (m_TestBattery && !m_TestBattery.IsDeleted()) SCR_EntityHelper.DeleteEntityAndChildren(m_TestBattery);
		PrintFormat("[RICON_PORTABLE_RADIO_WORLD] checks=%1 failures=%2", m_iChecks, m_iFailures);
		if (m_iFailures == 0) Print("[RICON_PORTABLE_RADIO_WORLD] done: PASS");
		else Print("[RICON_PORTABLE_RADIO_WORLD] done: FAIL");
	}
}

modded class ArmaReforgerScripted
{
	protected ref RICON_PortableRadioWorldProbe m_RICON_PortableRadioWorldProbe;

	override bool OnGameStart()
	{
		bool started = super.OnGameStart();
		string flag;
		if (started && !m_RICON_PortableRadioWorldProbe && System.IsCLIParam("noBackend") && System.IsCLIParam("noSound")
			&& System.GetCLIParam("riconPortableRadioWorld", flag) && flag == "1")
		{
			m_RICON_PortableRadioWorldProbe = new RICON_PortableRadioWorldProbe();
			GetCallqueue().CallLater(m_RICON_PortableRadioWorldProbe.Run, 1500, false);
		}
		return started;
	}
}
