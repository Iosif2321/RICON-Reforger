//! Проверка двух штатных трактов и адресной доставки через два съёмных терминала.
class RICON_Prc163WorldProbe : RICON_RadioRackWorldProbe
{
	protected static const ResourceName RADIO_163 = "{A632BB790AC24BAD}Prefabs/Radios/RICON_PRC163.et";
	protected static const ResourceName DTCS = "{DEC731D82B214E60}Prefabs/Radios/RICON_DTCS.et";
	protected RICON_RadioRackComponent m_SourceRack, m_RemoteRack;
	protected RICON_RadioModuleItemComponent m_SourceModule, m_RemoteModule;
	protected BaseRadioComponent m_Native;
	protected ref RICON_PortLinkResult m_Visible;
	protected IEntity m_Operator, m_TrainingA, m_TrainingC, m_TrainingModule;
	protected RICON_RadioRackComponent m_TrainingRack;
	protected RICON_RadioModuleItemComponent m_TrainingRemoteModule;
	protected SCR_PlayerController m_Local;
	protected IEntity m_PreviousActor;

	protected RICON_MeshNodeComponent SpawnRadio(vector offset)
	{
		IEntity radio = Spawn(RADIO_163, m_vAnchor + offset);
		if (!radio) return null;
		return RICON_MeshNodeComponent.Cast(radio.FindComponent(RICON_MeshNodeComponent));
	}

	protected RICON_RadioModuleItemComponent SpawnTerminal(RICON_MeshNodeComponent station)
	{
		IEntity item = Spawn(DTCS, station.GetOwner().GetOrigin() + "0.5 0 0");
		if (!item || !item.FindComponent(InventoryItemComponent)) return null;
		return RICON_RadioModuleItemComponent.Cast(item.FindComponent(RICON_RadioModuleItemComponent));
	}

	override void Run()
	{
		RICON_CommsManagerComponent comms = RICON_CommsManagerComponent.GetInstance();
		m_World = GetGame().GetWorld();
		if (!Check(comms && m_World && Replication.IsServer() && RplSession.Mode() == RplMode.None, "prc163_standalone")) { Finish(); return; }
		m_Manager = comms.RICON_GetMeshBackend();
		m_vAnchor = comms.GetOwner().GetOrigin() + "0 120 0";
		m_A = SpawnRadio("0 0 0");
		m_B = SpawnRadio("3 0 0");
		m_C = SpawnRadio("50 0 0");
		if (!Check(m_Manager && m_A && m_B && m_C, "three_production_prc163_radios")) { Finish(); return; }
		m_SourceRack = RICON_RadioRackComponent.Cast(m_A.GetOwner().FindComponent(RICON_RadioRackComponent));
		m_RemoteRack = RICON_RadioRackComponent.Cast(m_C.GetOwner().FindComponent(RICON_RadioRackComponent));
		m_SourceModule = SpawnTerminal(m_A);
		m_RemoteModule = SpawnTerminal(m_C);
		m_Native = RICON_GameRadioEquipment.ReadNativeRadio(m_A.GetOwner());
		BaseRadioComponent remote = RICON_GameRadioEquipment.ReadNativeRadio(m_C.GetOwner());
		int aIndex = RICON_GameRadioEquipment.RadioSlotIndex(m_Native, 0), bIndex = RICON_GameRadioEquipment.RadioSlotIndex(m_Native, 1);
		if (!Check(aIndex >= 0 && bIndex >= 0 && aIndex != bIndex && remote && m_SourceRack && m_RemoteRack
			&& m_SourceModule && m_RemoteModule && m_SourceModule.ModuleId() == "prc163.dtcs", "native_radios_and_inventory_dtcs")) { Finish(); return; }
		BaseTransceiver a = m_Native.GetTransceiver(aIndex), b = m_Native.GetTransceiver(bIndex);
		Check(a.GetFrequency() == 38000 && b.GetFrequency() == 250000 && b.GetMinFrequency() == 225000, "independent_vhf_uhf");
		b.SetFrequency(251000);
		Check(b.GetFrequency() == 251000 && a.GetFrequency() == 38000, "retune_b_preserves_a");
		remote.GetTransceiver(RICON_GameRadioEquipment.RadioSlotIndex(remote, 0)).SetFrequency(44000);
		GetGame().GetCallqueue().CallLater(Begin, 350, false);
	}

	protected bool UpdateLink(int revision, RICON_PortLinkResult observation)
	{
		return m_Manager.UpdateSatelliteTerminals(m_A, m_C, "mission", revision, m_RemoteRack.Revision("mission"), observation, 4500);
	}

	protected void Begin()
	{
		m_AccessA = m_Manager.Bind(m_A, true, false);
		if (!Check(m_AccessA && m_Manager.Bind(m_B, false, true, m_BSink) && m_Manager.Bind(m_C, false, true, m_CSink),
			"three_endpoints_bound")) { Finish(); return; }
		m_Visible = RICON_RackWorldTransportFixture.ObserveOutput("satellite", m_A, m_C);
		int empty = m_SourceRack.Revision("mission");
		RICON_RadioModuleItemComponent previous;
		if (!Check(empty == 1 && m_Visible && m_Visible.m_Link && !UpdateLink(empty, m_Visible)
			&& m_RemoteRack.SetModule("mission", m_RemoteRack.Revision("mission"), m_RemoteModule, previous)
			&& !UpdateLink(empty, m_Visible), "visible_service_needs_both_modules")) { Finish(); return; }
		m_Manager.Offer(m_AccessA, m_C.ReadNodeId(), 1, 200, m_aData);
		m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 2, 800, m_aData);
		GetGame().GetCallqueue().CallLater(Connect, 500, false);
	}

	protected void Connect()
	{
		Check(m_CSink.m_iBytes == 0 && m_BSink.Has(2, m_aData), "local_data_passes_while_remote_is_silent");
		int empty = m_SourceRack.Revision("mission");
		RICON_RadioModuleItemComponent previous;
		if (!Check(m_SourceRack.SetModule("mission", empty, m_SourceModule, previous) && !previous && !UpdateLink(empty, m_Visible)
			&& UpdateLink(m_SourceRack.Revision("mission"), m_Visible), "mount_accepts_only_fresh_pair")) { Finish(); return; }
		Check(!m_SourceRack.GatewayCurrent("mission", m_SourceRack.Revision("mission")), "dtcs_terminal_has_no_transit_gateway_role");
		Check(Offers(m_C, 3), "addressed_satellite_payload_queued");
		GetGame().GetCallqueue().CallLater(Disconnect, 600, false);
	}

	protected void Disconnect()
	{
		Check(m_CSink.Has(3, m_aData) && m_CSink.m_Received.Count() == 1 && m_CSink.m_Received[0].m_aEdgeKeys.Count() == 1
			&& m_CSink.m_Received[0].m_aEdgeKeys[0].Contains("/terminal."), "satellite_exact_bytes_once");
		int rev = m_SourceRack.Revision("mission");
		Check(!UpdateLink(rev, RICON_PortLinkResult.Status("NO_SERVICE")), "service_loss_withdraws_link");
		m_Manager.Offer(m_AccessA, m_C.ReadNodeId(), 4, 200, m_aData);
		GetGame().GetCallqueue().CallLater(CutModule, 400, false);
	}

	protected void CutModule()
	{
		Check(m_CSink.m_Received.Count() == 1, "no_delivery_after_loss_of_service");
		int rev = m_SourceRack.Revision("mission");
		RICON_RadioModuleItemComponent previous;
		Check(UpdateLink(rev, m_Visible) && Offers(m_C, 5)
			&& m_SourceRack.SetModule("mission", rev, null, previous) && previous == m_SourceModule
			&& !UpdateLink(rev, m_Visible), "remove_same_item_with_packet_in_flight");
		m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 6, 800, m_aData);
		GetGame().GetCallqueue().CallLater(Verify, 1100, false);
	}

	protected void Verify()
	{
		Check(m_CSink.m_Received.Count() == 1 && m_BSink.Has(6, m_aData)
			&& m_Native.GetTransceiver(RICON_GameRadioEquipment.RadioSlotIndex(m_Native, 1)).GetFrequency() == 251000,
			"release_cancels_remote_delivery_retains_local_radio_and_tuning");
		m_TrainingA = m_World.FindEntityByName("RICON_PRC163_A");
		m_TrainingC = m_World.FindEntityByName("RICON_PRC163_C");
		m_TrainingModule = m_World.FindEntityByName("RICON_PRC163_DTCS_A");
		IEntity remoteItem = m_World.FindEntityByName("RICON_PRC163_DTCS_C");
		if (!Check(m_TrainingA && m_TrainingC && m_TrainingModule && remoteItem, "authored_training_pair_and_modules_found")) { Finish(); return; }
		m_TrainingRack = RICON_RadioRackComponent.Cast(m_TrainingA.FindComponent(RICON_RadioRackComponent));
		m_TrainingRemoteModule = RICON_RadioModuleItemComponent.Cast(remoteItem.FindComponent(RICON_RadioModuleItemComponent));
		RICON_RadioRackComponent remoteRack = RICON_RadioRackComponent.Cast(m_TrainingC.FindComponent(RICON_RadioRackComponent));
		RICON_RadioModuleItemComponent previous;
		BaseRadioComponent remote = RICON_GameRadioEquipment.ReadNativeRadio(m_TrainingC);
		int index = RICON_GameRadioEquipment.RadioSlotIndex(remote, 0);
		if (!Check(index >= 0 && remoteRack && m_TrainingRack && remoteRack.SetModule("mission", remoteRack.Revision("mission"), m_TrainingRemoteModule, previous),
			"remote_training_terminal_equipped")) { Finish(); return; }
		remote.GetTransceiver(index).SetFrequency(44000);
		Check(remote.GetTransceiver(index).GetFrequency() == 44000, "training_peer_retuned_to_separate_local_channel");
		m_Operator = Spawn("{26A9756790131354}Prefabs/Characters/Factions/BLUFOR/US_Army/Character_US_Rifleman.et", m_TrainingA.GetOrigin());
		m_Local = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		if (m_Local) m_PreviousActor = m_Local.GetControlledEntity();
		if (!Check(m_Local && m_Operator && m_Local.SetControlledEntity(m_Operator), "local_player_owns_training_operator")) { Finish(); return; }
		GetGame().GetCallqueue().CallLater(PickUp, 300, false);
	}

	protected void PickUp()
	{
		SCR_InventoryStorageManagerComponent inv = SCR_InventoryStorageManagerComponent.Cast(m_Operator.FindComponent(SCR_InventoryStorageManagerComponent));
		if (!Check(inv && inv.TryInsertItem(m_TrainingModule) && inv.TryInsertItem(m_TrainingA), "native_inventory_accepts_dtcs_and_radio"))
		{ Finish(); return; }
		GetGame().GetCallqueue().CallLater(OpenEquipment, 350, false);
	}

	protected void OpenEquipment()
	{
		RICON_GameRadioEquipmentComponent eq = RICON_GameRadioEquipmentComponent.Cast(m_TrainingA.FindComponent(RICON_GameRadioEquipmentComponent));
		RICON_RadioPanelSnapshot state = new RICON_RadioPanelSnapshot();
		if (!Check(eq && eq.ReadChannelMemoryPanel(m_Operator, 1, 0, 98, state) && state.m_iChannelsPerBank == 99
			&& state.m_bCellValid && eq.ProgramChannelMemory(m_Operator, state.m_iRevision, 0, 98, 1, 252000)
			&& eq.SelectChannelMemory(m_Operator, eq.ChannelMemoryRevision(m_Operator), 0, 98, 1)
			&& RICON_OpenRadioPanelAction.OpenForLocalActor(m_TrainingA, m_Operator), "inventory_inspect_99th_cell_and_panel")) { Finish(); return; }
		GetGame().GetCallqueue().CallLater(SwitchPanel, 350, false);
	}

	protected void SwitchPanel()
	{
		RICON_DevicePanel.Activate("Equipment");
		GetGame().GetCallqueue().CallLater(InstallFromPanel, 350, false);
	}

	protected void InstallFromPanel()
	{
		array<string> lines, labels, arguments;
		array<int> commands;
		RICON_InfrastructurePanel.Describe(m_TrainingA, lines, commands, labels, arguments, m_Operator);
		int install = commands.Find(RICON_EInfrastructurePanelCommand.RACK_INSTALL);
		if (!Check(RICON_DevicePanel.IsInfrastructure() && RICON_DevicePanel.GetOpenTarget() == m_TrainingA
			&& install >= 0 && install < 6, "equipment_panel_offers_inventory_module")) { Finish(); return; }
		RICON_DevicePanel.Activate("Cmd" + install.ToString());
		GetGame().GetCallqueue().CallLater(TrainingSend, 1600, false);
	}

	protected void TrainingSend()
	{
		array<string> lines, labels, arguments;
		array<int> commands;
		RICON_InfrastructurePanel.Describe(m_TrainingA, lines, commands, labels, arguments, m_Operator);
		int send = commands.Find(RICON_EInfrastructurePanelCommand.SATELLITE_CHECK);
		if (!Check(m_TrainingRack.Revision("mission") == 2 && send >= 0 && send < 6
			&& arguments[send] == m_TrainingC.GetName(), "panel_mount_and_authored_peer_control")) { Finish(); return; }
		RICON_DevicePanel.Activate("Cmd" + send.ToString());
		GetGame().GetCallqueue().CallLater(TrainingReceipt, 600, false);
	}

	protected void TrainingReceipt()
	{
		array<string> lines, labels, arguments;
		array<int> commands;
		RICON_InfrastructurePanel.Describe(m_TrainingC, lines, commands, labels, arguments);
		Check(lines.Find("Получена посылка 1 · DTCS · 4 байта") >= 0,
			"authored_service_delivers_exact_bytes_after_inventory_panel_mount");
		RICON_InfrastructurePanel.Describe(m_TrainingA, lines, commands, labels, arguments, m_Operator);
		int remove = commands.Find(RICON_EInfrastructurePanelCommand.RACK_REMOVE);
		if (!Check(remove >= 0 && remove < 6, "inventory_panel_offers_removal")) { Finish(); return; }
		RICON_DevicePanel.Activate("Cmd" + remove.ToString());
		GetGame().GetCallqueue().CallLater(TrainingReleased, 400, false);
	}

	protected void TrainingReleased()
	{
		Check(m_TrainingRack.Revision("mission") == 3 && RICON_InfrastructurePanel.Execute(m_TrainingA, m_Operator,
			RICON_EInfrastructurePanelCommand.SATELLITE_CHECK, m_TrainingC.GetName()) == "Спутниковая служба недоступна",
			"player_panel_detach_denies_next_satellite_check");
		Finish();
	}

	override protected void Finish()
	{
		RICON_DevicePanel.Close();
		if (m_Local && m_Operator && m_Local.GetControlledEntity() == m_Operator) m_Local.SetControlledEntity(m_PreviousActor);
		super.Finish();
	}
}

modded class ArmaReforgerScripted
{
	protected ref RICON_Prc163WorldProbe m_RICON_Prc163Probe;

	override bool OnGameStart()
	{
		bool started = super.OnGameStart();
		if (started && !m_RICON_Prc163Probe && System.IsCLIParam("riconPrc163World")
			&& System.IsCLIParam("noBackend") && System.IsCLIParam("noSound"))
		{
			m_RICON_Prc163Probe = new RICON_Prc163WorldProbe();
			GetCallqueue().CallLater(m_RICON_Prc163Probe.Run, 1500, false);
		}
		return started;
	}
}
