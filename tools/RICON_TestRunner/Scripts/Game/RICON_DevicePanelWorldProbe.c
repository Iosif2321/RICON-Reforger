//! TOOL_ONLY. Проверка регистрации штатного действия, формы и обработчика меню с живым персонажем.
class RICON_DevicePanelWorldProbe : RICON_MeshBackendWorldProbe
{
	protected static const ResourceName CHARACTER = "{26A9756790131354}Prefabs/Characters/Factions/BLUFOR/US_Army/Character_US_Rifleman.et";
	protected static const ResourceName POCKET = "{40B8B559FB29ADCA}Prefabs/Radios/RICON_DemoPocket.et";
	protected static const ResourceName MANPACK = "{44735C29D1FEA086}Prefabs/Radios/RICON_DemoManpack.et";
	protected static const ResourceName MODERN_POCKET = "{1D4C9F20B87A6E35}Prefabs/Radios/RICON_PanelPRC152A.et";
	protected static const ResourceName MODERN_MANPACK = "{A64BD21590FE378C}Prefabs/Radios/RICON_PanelRT1523.et";
	protected static const ResourceName VEHICLE = "{FD1338A6D0E6FE85}Prefabs/Radios/RICON_DemoVehicle.et";
	protected static const ResourceName RELAY = "{5978412DAD443AF9}PrefabsEditable/RICON/E_RICON_Relay_Mast.et";
	protected IEntity m_Actor, m_OriginalActor, m_OwnedActor, m_Pocket, m_Manpack, m_Vehicle, m_Relay;
	protected SCR_PlayerController m_Controller;
	protected ref RICON_FieldTabletWorldChecks m_TabletCheck;
	protected ref ScriptInvoker m_TabletDone = new ScriptInvoker();
	protected RICON_RelayStationComponent m_RelayControl;
	protected int m_iDeadline, m_iCase, m_iSelectKHz, m_iProgramKHz;
	protected bool m_bRelayWasEnabled;
	protected string m_sFirstCell;
	protected ref array<string> m_aCaseNames = {"pocket", "manpack", "vehicle"};
	protected ref array<bool> m_aReady = {false, false, false};

	override void Run()
	{
		RICON_CommsManagerComponent comms = RICON_CommsManagerComponent.GetInstance();
		m_World = GetGame().GetWorld();
		if (!Check(comms && comms.GetOwner() && m_World && !m_World.IsEditMode() && Replication.IsServer(), "authority_live_world")) { Finish(); return; }
		if (!Check(GetGame().GetWorkspace() != null, "local_workspace_available")) { Finish(); return; }
		m_vAnchor = comms.GetOwner().GetOrigin() + "0 1 0";
		m_iDeadline = System.GetTickCount() + 12000;
		WaitForActor();
	}

	protected void WaitForActor()
	{
		m_Controller = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		if (m_Controller)
		{
			m_Actor = SCR_PlayerController.GetLocalControlledEntity();
			if (m_Actor && m_Controller.GetControlledEntity() == m_Actor && ChimeraCharacter.Cast(m_Actor))
			{
				Check(true, "local_character_ready");
				m_TabletDone.Insert(OnTabletChecked);
				m_TabletCheck = new RICON_FieldTabletWorldChecks();
				m_TabletCheck.Start(m_Actor, m_World, m_Actor.GetOrigin() + "0 0 2", m_TabletDone);
				return;
			}
			if (!m_Actor && !m_OwnedActor)
			{
				m_OwnedActor = Spawn(CHARACTER, m_vAnchor);
				if (!Check(m_OwnedActor && m_Controller.SetControlledEntity(m_OwnedActor), "fixture_character_assigned_to_local_controller")) { Finish(); return; }
			}
		}
		if (System.GetTickCount() >= m_iDeadline) { Check(false, "local_character_ready"); Finish(); return; }
		GetGame().GetCallqueue().CallLater(WaitForActor, 250, false);
	}

	protected void OnTabletChecked(bool ok, string label)
	{
		Check(ok, label);
		if (System.IsCLIParam("riconFieldTabletOnly"))
		{
			Finish();
			return;
		}
		GetGame().GetCallqueue().CallLater(PrepareRadioActor, 250, false);
	}

	protected void PrepareRadioActor()
	{
		// Отдельный персонаж стенда оставляет карту и исходный инвентарь игрока вне подготовки раций.
		if (!m_OwnedActor)
		{
			m_OriginalActor = m_Actor;
			m_OwnedActor = Spawn(CHARACTER, m_Actor.GetOrigin() + "3 0 -2");
			if (!Check(m_OwnedActor && m_Controller.SetControlledEntity(m_OwnedActor), "radio_fixture_actor_assigned")) { Finish(); return; }
		}
		m_iDeadline = System.GetTickCount() + 5000;
		WaitForRadioActor();
	}

	protected void WaitForRadioActor()
	{
		bool controlled = m_Controller.GetControlledEntity() == m_OwnedActor && SCR_PlayerController.GetLocalControlledEntity() == m_OwnedActor;
		if (!controlled && System.GetTickCount() < m_iDeadline)
		{
			GetGame().GetCallqueue().CallLater(WaitForRadioActor, 250, false);
			return;
		}
		if (!Check(controlled, "radio_fixture_actor_controls_confirmed")) { Finish(); return; }
		m_Actor = m_OwnedActor;
		EquipedLoadoutStorageComponent loadout = EquipedLoadoutStorageComponent.Cast(m_Actor.FindComponent(EquipedLoadoutStorageComponent));
		SCR_InventoryStorageManagerComponent inventory = SCR_InventoryStorageManagerComponent.Cast(m_Actor.FindComponent(SCR_InventoryStorageManagerComponent));
		if (!Check(loadout && inventory && loadout.GetSlotFromArea(LoadoutBackpackArea), "radio_fixture_native_backpack_slot")) { Finish(); return; }
		IEntity startingPack = loadout.GetClothFromArea(LoadoutBackpackArea);
		if (startingPack)
		{
			if (!Check(inventory.TryRemoveItemFromInventory(startingPack), "radio_fixture_initial_backpack_removal_requested")) { Finish(); return; }
			m_aSpawned.Insert(startingPack);
		}
		GetGame().GetCallqueue().CallLater(PrepareDevices, 250, false);
	}

	protected void PrepareDevices()
	{
		vector pos = m_Actor.GetOrigin();
		bool modern = System.IsCLIParam("riconModernRadioPanels");
		ResourceName pocketPrefab = POCKET, manpackPrefab = MANPACK;
		if (modern)
		{
			pocketPrefab = MODERN_POCKET;
			manpackPrefab = MODERN_MANPACK;
			m_aCaseNames[0] = "modern_pocket";
			m_aCaseNames[1] = "modern_manpack";
		}
		m_Pocket = Spawn(pocketPrefab, pos + "0 0 1");
		m_Manpack = Spawn(manpackPrefab, pos + "0 0 2");
		m_Vehicle = Spawn(VEHICLE, pos + "10 0 6");
		if (!Check(m_Pocket && m_Manpack && m_Vehicle, "native_devices_spawned")) { Finish(); return; }
		RICON_GameRadioEquipmentComponent pocketEquipment = RICON_GameRadioEquipmentComponent.Cast(m_Pocket.FindComponent(RICON_GameRadioEquipmentComponent));
		RICON_GameRadioEquipmentComponent manpackEquipment = RICON_GameRadioEquipmentComponent.Cast(m_Manpack.FindComponent(RICON_GameRadioEquipmentComponent));
		if (!Check(pocketEquipment && manpackEquipment && pocketEquipment.UsesModernUSPanel() == modern
			&& manpackEquipment.UsesModernUSPanel() == modern, "authored_panel_family_matches_spawned_devices")) { Finish(); return; }
		m_Pocket.SetName("RICON_PanelProbe_Pocket");
		m_Manpack.SetName("RICON_PanelProbe_Manpack");
		m_Vehicle.SetName("RICON_PanelProbe_Vehicle");
		m_iDeadline = System.GetTickCount() + 5000;
		GetGame().GetCallqueue().CallLater(PrepareInventory, 250, false);
	}

	protected void PrepareInventory()
	{
		SCR_InventoryStorageManagerComponent inventory = SCR_InventoryStorageManagerComponent.Cast(m_Actor.FindComponent(SCR_InventoryStorageManagerComponent));
		EquipedLoadoutStorageComponent loadout = EquipedLoadoutStorageComponent.Cast(m_Actor.FindComponent(EquipedLoadoutStorageComponent));
		LoadoutSlotInfo back = loadout.GetSlotFromArea(LoadoutBackpackArea);
		bool empty = back && !back.GetAttachedEntity();
		if (!empty && System.GetTickCount() < m_iDeadline)
		{
			GetGame().GetCallqueue().CallLater(PrepareInventory, 250, false);
			return;
		}
		if (Check(empty, "radio_fixture_native_backpack_slot_empty"))
			Check(inventory.TryInsertItemInStorage(m_Manpack, loadout, back.GetID()), "manpack_insert_into_native_backpack_slot_requested");
		Check(inventory.TryInsertItem(m_Pocket), "pocket_inventory_insert_requested");
		m_iDeadline = System.GetTickCount() + 5000;
		GetGame().GetCallqueue().CallLater(VerifyInventory, 250, false);
	}

	protected void VerifyInventory()
	{
		SCR_InventoryStorageManagerComponent inventory = SCR_InventoryStorageManagerComponent.Cast(m_Actor.FindComponent(SCR_InventoryStorageManagerComponent));
		EquipedLoadoutStorageComponent loadout = EquipedLoadoutStorageComponent.Cast(m_Actor.FindComponent(EquipedLoadoutStorageComponent));
		bool storedPocket = inventory.Contains(m_Pocket);
		bool storedManpack = inventory.Contains(m_Manpack) && loadout.GetClothFromArea(LoadoutBackpackArea) == m_Manpack;
		if ((!storedPocket || !storedManpack) && System.GetTickCount() < m_iDeadline)
		{
			GetGame().GetCallqueue().CallLater(VerifyInventory, 250, false);
			return;
		}
		Check(storedPocket, "pocket_in_live_inventory");
		Check(storedManpack, "manpack_in_live_inventory");
		m_aReady[0] = SeedMemory(m_Pocket, "pocket") && storedPocket;
		m_aReady[1] = SeedMemory(m_Manpack, "manpack") && storedManpack;
		m_aReady[2] = SeedMemory(m_Vehicle, "vehicle");
		Check(!RICON_OpenRadioPanelAction.CanOpen(m_Vehicle, m_Actor), "board_panel_not_available_outside_crew");
		GetGame().GetCallqueue().CallLater(OpenCase, 350, false);
	}

	protected bool SeedMemory(IEntity target, string label)
	{
		BaseRadioComponent radio = RICON_GameRadioEquipment.ReadNativeRadio(target);
		RICON_GameRadioEquipmentComponent memory = RICON_GameRadioEquipmentComponent.Cast(target.FindComponent(RICON_GameRadioEquipmentComponent));
		RadioTransceiver slot = ReadFirstTransceiver(target);
		int count;
		if (radio) count = radio.TransceiversCount();
		EntityPrefabData data = target.GetPrefabData();
		string actualPrefab;
		if (data) actualPrefab = data.GetPrefabName();
		PrintFormat("[RICON_DEVICE_PANEL_WORLD] device=%1 instance=%2 radio=%3 memory=%4 radioSlot=%5 nativeSlots=%6",
			label, actualPrefab, radio != null, memory != null, slot != null, count);
		if (!Check(radio && slot && memory, label + "_native_slot_and_memory_component")) return false;
		if (!radio.IsPowered()) radio.SetPower(true);
		int current = slot.GetFrequency();
		int minimum = slot.GetMinFrequency();
		int maximum = slot.GetMaxFrequency();
		int step = slot.GetFrequencyResolution();
		PrintFormat("[RICON_DEVICE_PANEL_WORLD] seed=%1 power=%2 tunedKHz=%3 min=%4 max=%5 step=%6",
			label, radio.IsPowered(), current, minimum, maximum, step);
		if (!Check(radio.IsPowered() && RICON_RadioChannelMemory.FitsNativeGrid(current, minimum, maximum, step),
			label + "_first_native_tune_matches_native_grid")) return false;
		int alternate = current + step;
		if (alternate > maximum) alternate = current - step;
		if (!Check(memory.ConfigureChannelMemory(1, 2, true, minimum, maximum, true, minimum, maximum), label + "_fixture_memory_configured")) return false;
		if (!Check(memory.SeedChannelMemory(1, 0, 0, 0, current, false), label + "_fixture_seed_first_cell")) return false;
		return Check(memory.SeedChannelMemory(2, 0, 1, 0, alternate, false), label + "_fixture_seed_second_cell");
	}

	protected RadioTransceiver ReadFirstTransceiver(IEntity target)
	{
		BaseRadioComponent radio = RICON_GameRadioEquipment.ReadNativeRadio(target);
		int index = RICON_GameRadioEquipment.RadioSlotIndex(radio, 0);
		if (index < 0) return null;
		return RadioTransceiver.Cast(radio.GetTransceiver(index));
	}

	protected IEntity CurrentTarget()
	{
		if (m_iCase == 0) return m_Pocket;
		if (m_iCase == 1) return m_Manpack;
		return m_Vehicle;
	}

	protected BaseUserAction FindAction(IEntity target, string contextName)
	{
		ActionsManagerComponent manager = ActionsManagerComponent.Cast(target.FindComponent(ActionsManagerComponent));
		if (!manager) return null;
		UserActionContext context = manager.GetContext(contextName);
		if (!context) return null;
		array<BaseUserAction> actions = {};
		context.GetActionsList(actions);
		foreach (BaseUserAction action : actions)
			if (action && action.GetOwner() == target) return action;
		return null;
	}

	protected void OpenCase()
	{
		if (!m_aReady[m_iCase]) { AdvanceCase(); return; }
		IEntity target = CurrentTarget();
		RICON_OpenRadioPanelAction action = RICON_OpenRadioPanelAction.Cast(FindAction(target, "ricon_radio_panel"));
		string label = m_aCaseNames[m_iCase];
		if (!Check(action && action.CanBeShownScript(m_Actor) && action.CanBePerformedScript(m_Actor), label + "_authored_action_available_to_owner")) { SkipCase(); return; }
		RICON_GameRadioEquipmentComponent memory = RICON_GameRadioEquipmentComponent.Cast(target.FindComponent(RICON_GameRadioEquipmentComponent));
		bool readOnly;
		if (!Check(memory && memory.ReadChannelMemory(m_Actor, 0, 0, m_iProgramKHz, readOnly)
			&& memory.ReadChannelMemory(m_Actor, 0, 1, m_iSelectKHz, readOnly) && m_iSelectKHz != m_iProgramKHz,
			label + "_eligible_player_readback_from_two_distinct_presets")) { SkipCase(); return; }
		action.PerformAction(target, m_Actor);
		m_iDeadline = System.GetTickCount() + 5000;
		GetGame().GetCallqueue().CallLater(VerifyForm, 250, false);
	}

	protected void VerifyForm()
	{
		Widget root = RICON_DevicePanel.GetRootWidget();
		if ((!root || RICON_DevicePanel.GetOpenTarget() != CurrentTarget()) && System.GetTickCount() < m_iDeadline)
		{
			GetGame().GetCallqueue().CallLater(VerifyForm, 250, false);
			return;
		}
		string label = m_aCaseNames[m_iCase];
		if (!Check(root && RICON_DevicePanel.GetOpenTarget() == CurrentTarget(), label + "_main_form_opened_on_exact_target")) { SkipCase(); return; }
		TextWidget cell = TextWidget.Cast(root.FindAnyWidget("CellValue"));
		if (!Check(cell && EditBoxWidget.Cast(root.FindAnyWidget("Frequency")) && root.FindAnyWidget("Status") && root.FindAnyWidget("CellNext")
			&& root.FindAnyWidget("Select") && root.FindAnyWidget("Program") && root.FindAnyWidget("Close"),
			label + "_form_contract_contains_expected_controls")) { SkipCase(); return; }
		m_iDeadline = System.GetTickCount() + 5000;
		GetGame().GetCallqueue().CallLater(WaitForInitialPreset, 250, false);
	}

	protected string ReadLabel(string name)
	{
		Widget root = RICON_DevicePanel.GetRootWidget();
		if (!root) return "";
		TextWidget label = TextWidget.Cast(root.FindAnyWidget(name));
		if (!label) return "";
		return label.GetText();
	}

	protected bool ActivateCommand(string name, string scope)
	{
		Widget root = RICON_DevicePanel.GetRootWidget();
		ButtonWidget button;
		if (root) button = ButtonWidget.Cast(root.FindAnyWidget(name));
		RICON_DevicePanelClick handler;
		if (button && button.IsEnabledInHierarchy() && button.IsVisibleInHierarchy())
			handler = RICON_DevicePanelClick.Cast(button.FindHandler(RICON_DevicePanelClick));
		return Check(handler && handler.OnClick(button, 6, 6, 0), scope + "_bound_button_" + name);
	}

	protected bool ReadyWithPreset(int expectedKHz)
	{
		return RICON_DevicePanel.GetOpenTarget() == CurrentTarget() && ReadLabel("Saved").Contains(expectedKHz.ToString())
			&& ReadLabel("Status") == "Питание включено";
	}

	protected int ScreenDelay(string name)
	{
		if (!System.IsCLIParam("riconPanelScreens")) return 0;
		Print("[RICON_PANEL_SCREEN] " + name);
		return 1200;
	}

	protected void WaitForInitialPreset()
	{
		bool ready = ReadyWithPreset(m_iProgramKHz);
		if (!ready && System.GetTickCount() < m_iDeadline)
		{
			GetGame().GetCallqueue().CallLater(WaitForInitialPreset, 250, false);
			return;
		}
		string label = m_aCaseNames[m_iCase];
		if (!Check(ready, label + "_initial_read_reaches_visible_preset")) { SkipCase(); return; }
		m_sFirstCell = ReadLabel("CellValue");
		GetGame().GetCallqueue().CallLater(AdvanceCell, ScreenDelay(label), false);
	}

	protected void AdvanceCell()
	{
		string selector = "CellNext";
		if (m_iCase == 0) selector = "DialChannel";
		if (m_iCase == 1 && !System.IsCLIParam("riconModernRadioPanels") && !CheckAnalogTuningDrums()) { SkipCase(); return; }
		if (!ActivateCommand(selector, m_aCaseNames[m_iCase])) { SkipCase(); return; }
		m_iDeadline = System.GetTickCount() + 5000;
		GetGame().GetCallqueue().CallLater(VerifyNextCell, 250, false);
	}

	protected bool CheckAnalogTuningDrums()
	{
		IEntity target = CurrentTarget();
		EditBoxWidget input = EditBoxWidget.Cast(RICON_DevicePanel.GetRootWidget().FindAnyWidget("Frequency"));
		RadioTransceiver slot = ReadFirstTransceiver(target);
		RICON_GameRadioEquipmentComponent memory = RICON_GameRadioEquipmentComponent.Cast(target.FindComponent(RICON_GameRadioEquipmentComponent));
		if (!Check(input && slot && memory, "analog_tuning_operator_and_native_slot")) return false;
		input.SetText(m_iProgramKHz.ToString());
		if (!ActivateCommand("DialKC","manpack")) return false;
		int saved;
		bool readOnly;
		if (!Check(input.GetText().ToInt()==m_iSelectKHz && slot.GetFrequency()==m_iProgramKHz
			&& memory.ReadChannelMemory(m_Actor,0,0,saved,readOnly) && saved==m_iProgramKHz,
			"analog_fine_drum_changes_only_pending_frequency")) return false;
		input.SetText(m_iProgramKHz.ToString());
		if (!ActivateCommand("DialMC","manpack")) return false;
		int coarseKHz=input.GetText().ToInt();
		return Check(coarseKHz>m_iSelectKHz && coarseKHz<=slot.GetMaxFrequency()
			&& (coarseKHz-m_iProgramKHz)%slot.GetFrequencyResolution()==0 && slot.GetFrequency()==m_iProgramKHz
			&& memory.ReadChannelMemory(m_Actor,0,0,saved,readOnly) && saved==m_iProgramKHz,
			"analog_coarse_drum_obeys_grid_without_writing_or_retuning");
	}

	protected void VerifyNextCell()
	{
		bool ready = ReadyWithPreset(m_iSelectKHz) && ReadLabel("CellValue") != m_sFirstCell;
		if (!ready && System.GetTickCount() < m_iDeadline)
		{
			GetGame().GetCallqueue().CallLater(VerifyNextCell, 250, false);
			return;
		}
		if (!Check(ready, m_aCaseNames[m_iCase] + "_cell_command_changes_visible_preset")) { SkipCase(); return; }
		if (m_iCase==0 && !Check(ReadFirstTransceiver(CurrentTarget()).GetFrequency()==m_iProgramKHz,
			"portable_selector_previews_without_retuning")) { SkipCase(); return; }
		if (!ActivateCommand("Select", m_aCaseNames[m_iCase])) { SkipCase(); return; }
		m_iDeadline = System.GetTickCount() + 5000;
		GetGame().GetCallqueue().CallLater(VerifySelection, 250, false);
	}

	protected void VerifySelection()
	{
		RadioTransceiver slot = ReadFirstTransceiver(CurrentTarget());
		bool selected = slot && slot.GetFrequency() == m_iSelectKHz && ReadyWithPreset(m_iSelectKHz);
		if (!selected && System.GetTickCount() < m_iDeadline)
		{
			GetGame().GetCallqueue().CallLater(VerifySelection, 250, false);
			return;
		}
		if (!Check(selected, m_aCaseNames[m_iCase] + "_select_command_retunes_native_transceiver")) { SkipCase(); return; }
		EditBoxWidget frequency = EditBoxWidget.Cast(RICON_DevicePanel.GetRootWidget().FindAnyWidget("Frequency"));
		frequency.SetText(m_iProgramKHz.ToString());
		if (!ActivateCommand("Program", m_aCaseNames[m_iCase])) { SkipCase(); return; }
		m_iDeadline = System.GetTickCount() + 5000;
		GetGame().GetCallqueue().CallLater(VerifyProgram, 250, false);
	}

	protected void VerifyProgram()
	{
		IEntity target = CurrentTarget();
		RICON_GameRadioEquipmentComponent memory = RICON_GameRadioEquipmentComponent.Cast(target.FindComponent(RICON_GameRadioEquipmentComponent));
		RadioTransceiver slot = ReadFirstTransceiver(target);
		int saved;
		bool readOnly;
		bool programmed = memory && memory.ReadChannelMemory(m_Actor, 0, 1, saved, readOnly)
			&& saved == m_iProgramKHz && ReadyWithPreset(m_iProgramKHz);
		if (!programmed && System.GetTickCount() < m_iDeadline)
		{
			GetGame().GetCallqueue().CallLater(VerifyProgram, 250, false);
			return;
		}
		Check(programmed, m_aCaseNames[m_iCase] + "_program_command_persists_new_preset");
		Check(slot && slot.GetFrequency() == m_iSelectKHz, m_aCaseNames[m_iCase] + "_programming_leaves_live_frequency");
		if (!ActivateCommand("Close", m_aCaseNames[m_iCase])) { SkipCase(); return; }
		GetGame().GetCallqueue().CallLater(VerifyClose, 250, false);
	}

	protected void VerifyClose()
	{
		Check(!RICON_DevicePanel.GetOpenTarget() && !RICON_DevicePanel.GetRootWidget(), m_aCaseNames[m_iCase] + "_close_command_releases_form");
		AdvanceCase();
	}

	protected void SkipCase()
	{
		RICON_DevicePanel.Close();
		GetGame().GetCallqueue().CallLater(AdvanceCase, 250, false);
	}

	protected void AdvanceCase()
	{
		m_iCase++;
		if (m_iCase == 1) { OpenCase(); return; }
		if (m_iCase >= m_aCaseNames.Count() || !m_aReady[m_iCase]) { OpenInfrastructure(); return; }
		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(m_Actor.FindComponent(SCR_CompartmentAccessComponent));
		BaseCompartmentSlot seat;
		if (access) seat = access.FindFreeAndAccessibleCompartment(m_Vehicle, ECompartmentType.PILOT);
		if (!Check(seat && access.MoveInVehicle(m_Vehicle, ECompartmentType.PILOT, false, seat), "vehicle_driver_entry_requested")) { SkipCase(); return; }
		m_iDeadline = System.GetTickCount() + 5000;
		GetGame().GetCallqueue().CallLater(WaitForVehicleSeat, 250, false);
	}

	protected void WaitForVehicleSeat()
	{
		if (!RICON_OpenRadioPanelAction.CanOpen(m_Vehicle, m_Actor) && System.GetTickCount() < m_iDeadline)
		{
			GetGame().GetCallqueue().CallLater(WaitForVehicleSeat, 250, false);
			return;
		}
		OpenCase();
	}

	protected void OpenInfrastructure()
	{
		m_Relay = Spawn(RELAY, m_Actor.GetOrigin() + "0 0 2");
		if (m_Relay) m_RelayControl = RICON_RelayStationComponent.Cast(m_Relay.FindComponent(RICON_RelayStationComponent));
		if (!Check(m_RelayControl != null, "infra_native_relay_spawned")) { Finish(); return; }
		RICON_OpenInfrastructurePanelAction action = RICON_OpenInfrastructurePanelAction.Cast(FindAction(m_Relay, "ricon_relay_panel"));
		if (!Check(action && action.CanBeShownScript(m_Actor) && action.CanBePerformedScript(m_Actor), "infra_authored_action_available_near_relay")) { Finish(); return; }
		action.PerformAction(m_Relay, m_Actor);
		m_iDeadline = System.GetTickCount() + 5000;
		GetGame().GetCallqueue().CallLater(VerifyInfrastructure, 250, false);
	}

	protected void VerifyInfrastructure()
	{
		Widget root = RICON_DevicePanel.GetRootWidget();
		bool ready = root && RICON_DevicePanel.GetOpenTarget() == m_Relay && RICON_DevicePanel.IsInfrastructure()
			&& root.FindAnyWidget("Refresh") && root.FindAnyWidget("Close") && ReadLabel("DeviceInfo").Contains("Реле:");
		if (!ready && System.GetTickCount() < m_iDeadline)
		{
			GetGame().GetCallqueue().CallLater(VerifyInfrastructure, 250, false);
			return;
		}
		if (!Check(ready, "infra_form_displays_confirmed_relay_state")) { Finish(); return; }
		GetGame().GetCallqueue().CallLater(RefreshInfrastructure, ScreenDelay("infra"), false);
	}

	protected void RefreshInfrastructure()
	{
		if (!ActivateCommand("Refresh", "infra")) { Finish(); return; }
		GetGame().GetCallqueue().CallLater(ToggleInfrastructure, 300, false);
	}

	protected void ToggleInfrastructure()
	{
		if (!Check(ReadLabel("Status") == "Состояние обновлено" && ReadLabel("Cmd0Label") == "Переключить реле",
			"infra_refresh_returns_relay_controls")) { Finish(); return; }
		m_bRelayWasEnabled = m_RelayControl.IsGmEnabled();
		if (!ActivateCommand("Cmd0", "infra")) { Finish(); return; }
		m_iDeadline = System.GetTickCount() + 5000;
		GetGame().GetCallqueue().CallLater(VerifyRelayCommand, 250, false);
	}

	protected void VerifyRelayCommand()
	{
		bool changed = m_RelayControl.IsGmEnabled() != m_bRelayWasEnabled && ReadLabel("Status") == RICON_InfrastructurePanel.OK;
		if (!changed && System.GetTickCount() < m_iDeadline)
		{
			GetGame().GetCallqueue().CallLater(VerifyRelayCommand, 250, false);
			return;
		}
		Check(changed, "infra_equipment_command_changes_live_relay_role");
		if (!ActivateCommand("Close", "infra")) { Finish(); return; }
		GetGame().GetCallqueue().CallLater(VerifyInfrastructureClose, 250, false);
	}

	protected void VerifyInfrastructureClose()
	{
		Check(!RICON_DevicePanel.GetOpenTarget() && !RICON_DevicePanel.GetRootWidget(), "infra_close_command_releases_form");
		if (System.IsCLIParam("riconReferenceFaces")) ShowNextReference();
		else Finish();
	}

	protected ref array<ResourceName> m_ReferenceDevices = {
		"{9C4E7A11B3020021}PrefabsEditable/RICON/E_RICON_SpectrumDfPost.et",
		"{9C4E7A11B3020011}PrefabsEditable/RICON/E_RICON_TelegraphTerminal.et",
		"{BD03116B994A5FC6}PrefabsEditable/RICON/E_RICON_JammerZone.et",
		"{9C4E7A11B3020001}PrefabsEditable/RICON/E_RICON_MeshBeacon.et",
		"{5C3F908B68BC4BBC}Prefabs/Radios/RICON_ExpansionModule.et",
		"{5DE11A79A03DC901}Prefabs/Radios/RICON_WiredNode.et"
	};
	protected ref array<string> m_ReferenceNames = {"receiver","telegraph","service","mesh","module","switch"};
	protected int m_ReferenceIndex;
	protected IEntity m_ReferenceTarget;

	protected void ShowNextReference()
	{
		if (m_ReferenceIndex >= m_ReferenceDevices.Count()) { Finish(); return; }
		m_ReferenceTarget = Spawn(m_ReferenceDevices[m_ReferenceIndex], m_Actor.GetOrigin() + "2 0 0");
		if (!Check(m_ReferenceTarget != null, "spawn_" + m_ReferenceNames[m_ReferenceIndex])) { Finish(); return; }
		RICON_DevicePanel.OpenInfrastructure(m_ReferenceTarget,m_Actor);
		GetGame().GetCallqueue().CallLater(CheckReferenceScreen, 650, false);
	}

	protected void CheckReferenceScreen()
	{
		Widget form = RICON_DevicePanel.GetRootWidget();
		string name = m_ReferenceNames[m_ReferenceIndex];
		if (!Check(form && RICON_DevicePanel.GetOpenTarget() == m_ReferenceTarget && ReadLabel("Status") == "Состояние обновлено", "server_readback_" + name)) { Finish(); return; }
		GetGame().GetCallqueue().CallLater(CloseReferenceScreen, ScreenDelay(name), false);
	}

	protected void CloseReferenceScreen()
	{
		if (!ActivateCommand("Close",m_ReferenceNames[m_ReferenceIndex])) { Finish(); return; }
		m_ReferenceIndex++;
		GetGame().GetCallqueue().CallLater(ShowNextReference, 250, false);
	}

	override protected bool Check(bool ok, string label)
	{
		m_iChecks++;
		if (!ok) m_iFailures++;
		PrintFormat("[RICON_DEVICE_PANEL_WORLD] check=%1 ok=%2 label=%3", m_iChecks, ok, label);
		return ok;
	}

	override protected void Finish()
	{
		RICON_DevicePanel.Close();
		if (m_OwnedActor && m_Controller && m_Controller.GetControlledEntity() == m_OwnedActor)
			m_Controller.SetControlledEntity(m_OriginalActor);
		for (int i = m_aSpawned.Count() - 1; i >= 0; i--)
		{
			IEntity entity = m_aSpawned[i];
			if (entity && !entity.IsDeleted()) SCR_EntityHelper.DeleteEntityAndChildren(entity);
		}
		m_aSpawned.Clear();
		PrintFormat("[RICON_DEVICE_PANEL_WORLD] checks=%1 failures=%2", m_iChecks, m_iFailures);
		if (m_iFailures == 0) Print("[RICON_DEVICE_PANEL_WORLD] done: PASS");
		else Print("[RICON_DEVICE_PANEL_WORLD] done: FAIL");
	}
}

modded class ArmaReforgerScripted
{
	protected ref RICON_DevicePanelWorldProbe m_RICON_DevicePanelWorldProbe;

	override bool OnGameStart()
	{
		bool started = super.OnGameStart();
		string flag;
		if (started && !m_RICON_DevicePanelWorldProbe && System.IsCLIParam("noBackend") && System.IsCLIParam("noSound")
			&& System.GetCLIParam("riconDevicePanelWorld", flag) && flag == "1")
		{
			m_RICON_DevicePanelWorldProbe = new RICON_DevicePanelWorldProbe();
			GetCallqueue().CallLater(m_RICON_DevicePanelWorldProbe.Run, 1500, false);
		}
		return started;
	}
}
