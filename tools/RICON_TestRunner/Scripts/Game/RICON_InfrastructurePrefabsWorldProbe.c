//! TOOL_ONLY. Проверяет загрузку всех префабов панели и штатное действие на экземплярах мира.
class RICON_InfrastructurePrefabsWorldProbe : RICON_MeshBackendWorldProbe
{
	protected static const ResourceName ACTOR = "{26A9756790131354}Prefabs/Characters/Factions/BLUFOR/US_Army/Character_US_Rifleman.et";
	protected ref array<ResourceName> m_aPrefabs = {
		"{5DE11A79A03DC901}Prefabs/Radios/RICON_WiredNode.et",
		"{92D16E79D3AF4B10}Prefabs/Radios/RICON_RelayANPRC68.et",
		"{C94FE266B213400C}Prefabs/Radios/RICON_PortablePacketRelayPocket.et",
		"{CA96D7424FFF406F}Prefabs/Radios/RICON_PortablePacketRelayManpack.et",
		"{5A7F6D9C291C4E03}Prefabs/Radios/RICON_PortablePacketRadio.et",
		"{61A5CFD2A16C457B}Prefabs/Radios/RICON_PortableEwPocket.et",
		"{0ED5EA298C294E61}Prefabs/Radios/RICON_PortableEwManpack.et",
		"{BF5548EF11A94728}PrefabsEditable/RICON/E_RICON_Jammer_ControlTower.et",
		"{BD03116B994A5FC6}PrefabsEditable/RICON/E_RICON_JammerZone.et",
		"{EE56E0F7D22A4E10}Prefabs/Radios/RICON_Jammer.et",
		"{30C2AE53E9A45E30}PrefabsEditable/RICON/E_RICON_Jammer_CommandTruck.et",
		"{5C3F908B68BC4BBC}Prefabs/Radios/RICON_ExpansionModule.et",
		"{5978412DAD443AF9}PrefabsEditable/RICON/E_RICON_Relay_Mast.et",
		"{9C4E7A11B3020011}PrefabsEditable/RICON/E_RICON_TelegraphTerminal.et",
		"{0C9D0412FD58064F}PrefabsEditable/RICON/E_RICON_Relay_CommandTruck.et",
		"{9C4E7A11B3020001}PrefabsEditable/RICON/E_RICON_MeshBeacon.et",
		"{8C5427624904BEDB}PrefabsEditable/RICON/E_RICON_Relay_ControlTower.et",
		"{9C4E7A11B3020021}PrefabsEditable/RICON/E_RICON_SpectrumDfPost.et",
		"{A8C50E144DC9DD3A}PrefabsEditable/RICON/E_RICON_Relay_RadioSite.et"
	};
	protected int m_iPrefab, m_iSeatDeadline;
	protected IEntity m_Device, m_Operator;
	protected RICON_OpenInfrastructurePanelAction m_Action;
	protected ref array<string> m_aContexts = {"ricon_infrastructure_panel", "ricon_relay_panel", "ricon_jammer_panel",
		"ricon_ew_panel", "ricon_telegraph_panel", "ricon_mesh_panel", "ricon_df_panel"};

	override void Run()
	{
		RICON_CommsManagerComponent comms = RICON_CommsManagerComponent.GetInstance();
		m_World = GetGame().GetWorld();
		if (!Check(comms && comms.GetOwner() && m_World && !m_World.IsEditMode() && Replication.IsServer(), "authority_live_world"))
		{
			Finish();
			return;
		}
		m_vAnchor = comms.GetOwner().GetOrigin() + "0 1 0";
		NextPrefab();
	}

	protected void NextPrefab()
	{
		if (m_Operator && !m_Operator.IsDeleted()) SCR_EntityHelper.DeleteEntityAndChildren(m_Operator);
		if (m_Device && !m_Device.IsDeleted()) SCR_EntityHelper.DeleteEntityAndChildren(m_Device);
		m_Action = null; m_Operator = null; m_Device = null;
		if (m_iPrefab >= m_aPrefabs.Count())
		{
			Finish();
			return;
		}
		ResourceName prefab = m_aPrefabs[m_iPrefab];
		m_iPrefab++;
		PrintFormat("[RICON_INFRASTRUCTURE_PREFABS] prefab=%1/%2 resource=%3", m_iPrefab, m_aPrefabs.Count(), prefab);
		m_Device = Spawn(prefab, m_vAnchor);
		if (Check(m_Device != null, "spawned"))
		{
			m_Operator = Spawn(ACTOR, m_Device.GetOrigin() + "2.5 0.2 0");
			GetGame().GetCallqueue().CallLater(CheckDevice, 200, false);
			return;
		}
		GetGame().GetCallqueue().CallLater(NextPrefab, 100, false);
	}

	protected void CheckDevice()
	{
		array<Managed> managers = {}, replicas = {};
		m_Device.FindComponents(ActionsManagerComponent, managers);
		m_Device.FindComponents(RplComponent, replicas);
		Check(managers.Count() == 1, "one_actions_manager");
		Check(replicas.Count() == 1, "one_root_replication_component");
		array<BaseUserAction> actions = {};
		ActionsManagerComponent manager = ActionsManagerComponent.Cast(m_Device.FindComponent(ActionsManagerComponent));
		if (manager)
		{
			foreach (string name : m_aContexts)
			{
				UserActionContext context = manager.GetContext(name);
				if (!context) continue;
				array<BaseUserAction> inContext = {};
				context.GetActionsList(inContext);
				foreach (BaseUserAction entry : inContext) actions.Insert(entry);
			}
		}
		int matching;
		foreach (BaseUserAction action : actions)
		{
			RICON_OpenInfrastructurePanelAction panel = RICON_OpenInfrastructurePanelAction.Cast(action);
			if (!panel || panel.GetOwner() != m_Device) continue;
			m_Action = panel;
			matching++;
		}
		Check(matching == 1, "one_infrastructure_action_in_authored_context");
		if (!Check(m_Action && m_Operator, "action_and_live_operator"))
		{
			NextPrefab();
			return;
		}
		if (!Vehicle.Cast(m_Device))
		{
			if (Check(m_Action.CanBeShownScript(m_Operator) && m_Action.CanBePerformedScript(m_Operator), "action_available_near_object"))
				CheckPanelBackend();
			NextPrefab();
			return;
		}
		Check(!m_Action.CanBeShownScript(m_Operator) && !m_Action.CanBePerformedScript(m_Operator), "no_action_outside_crew");
		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(m_Operator.FindComponent(SCR_CompartmentAccessComponent));
		BaseCompartmentSlot seat;
		if (access) seat = access.FindFreeAndAccessibleCompartment(m_Device, ECompartmentType.PILOT);
		if (!Check(seat && access.MoveInVehicle(m_Device, ECompartmentType.PILOT, false, seat), "crew_seat_requested"))
		{
			NextPrefab();
			return;
		}
		m_iSeatDeadline = System.GetTickCount() + 4000;
		CheckCrew();
	}

	protected void CheckCrew()
	{
		bool ready = m_Action.CanBeShownScript(m_Operator) && m_Action.CanBePerformedScript(m_Operator);
		if (!ready && System.GetTickCount() < m_iSeatDeadline)
		{
			GetGame().GetCallqueue().CallLater(CheckCrew, 200, false);
			return;
		}
		if (Check(ready, "action_available_to_crew")) CheckPanelBackend();
		NextPrefab();
	}

	protected bool ExecuteListed(array<int> commands, array<string> arguments, RICON_EInfrastructurePanelCommand command)
	{
		int index = commands.Find(command);
		return index >= 0 && RICON_InfrastructurePanel.Execute(m_Device, m_Operator, command, arguments[index]) == RICON_InfrastructurePanel.OK;
	}

	protected void CheckPanelBackend()
	{
		array<string> lines, labels, arguments;
		array<int> commands;
		RICON_InfrastructurePanel.Describe(m_Device, lines, commands, labels, arguments, m_Operator);
		if (!Check(lines && !lines.IsEmpty() && commands && labels && arguments
			&& commands.Count() == labels.Count() && commands.Count() == arguments.Count(), "panel_backend_consistent_snapshot")) return;

		RICON_RelayStationComponent relay = RICON_RelayStationComponent.Cast(m_Device.FindComponent(RICON_RelayStationComponent));
		if (relay)
		{
			bool beforeRelay = relay.IsGmEnabled();
			RICON_ERelayMode relayMode = relay.ReadRelayMode();
			Check(ExecuteListed(commands, arguments, RICON_EInfrastructurePanelCommand.RELAY_POWER)
				&& relay.IsGmEnabled() != beforeRelay, "panel_backend_relay_power_committed");
			Check(ExecuteListed(commands, arguments, RICON_EInfrastructurePanelCommand.RELAY_MODE)
				&& relay.ReadRelayMode() != relayMode, "panel_backend_relay_mode_committed");
		}
		RICON_JammerComponent jammer = RICON_JammerComponent.Cast(m_Device.FindComponent(RICON_JammerComponent));
		if (jammer)
		{
			bool beforeJammer = jammer.IsLiveEnabled();
			RICON_EJammerMode jammerMode = jammer.GetLiveMode();
			bool changedJammer = ExecuteListed(commands, arguments, RICON_EInfrastructurePanelCommand.JAMMER_POWER);
			if (!jammer.HasLivePowerControl())
				Check(!commands.Contains(RICON_EInfrastructurePanelCommand.JAMMER_POWER) && !jammer.IsLiveEnabled()
					&& RICON_InfrastructurePanel.Execute(m_Device, m_Operator, RICON_EInfrastructurePanelCommand.JAMMER_POWER, "") == RICON_InfrastructurePanel.REFUSED, "panel_backend_jammer_without_installed_module_refused");
			else
				Check(changedJammer && jammer.IsLiveEnabled() != beforeJammer, "panel_backend_jammer_power_committed");
			Check(ExecuteListed(commands, arguments, RICON_EInfrastructurePanelCommand.JAMMER_MODE)
				&& jammer.GetLiveMode() != jammerMode, "panel_backend_jammer_mode_committed");
		}
		RICON_MeshNodeComponent mesh = RICON_MeshNodeComponent.Cast(m_Device.FindComponent(RICON_MeshNodeComponent));
		if (mesh)
		{
			bool beforeMesh = mesh.IsPowered();
			Check(ExecuteListed(commands, arguments, RICON_EInfrastructurePanelCommand.MESH_POWER)
				&& mesh.IsPowered() != beforeMesh, "panel_backend_mesh_power_committed");
		}
		RICON_TelegraphTerminalComponent telegraph = RICON_TelegraphTerminalComponent.Cast(m_Device.FindComponent(RICON_TelegraphTerminalComponent));
		if (telegraph)
		{
			bool wasGrounded = telegraph.HasGroundRod();
			Check(ExecuteListed(commands, arguments, RICON_EInfrastructurePanelCommand.GROUND_ROD)
				&& telegraph.HasGroundRod() != wasGrounded, "panel_backend_ground_rod_committed");
		}
		// Экземпляры без заданных концов кабеля не проверяют мутацию линии.
		if (m_Device.FindComponent(RICON_WiredPanelAnchorComponent))
			Check(commands.Find(RICON_EInfrastructurePanelCommand.WIRE_PORT_POWER) < 0, "panel_backend_unconfigured_wired_ports_no_command");
	}

	override protected bool Check(bool ok, string label)
	{
		m_iChecks++;
		if (!ok) m_iFailures++;
		PrintFormat("[RICON_INFRASTRUCTURE_PREFABS] check=%1 ok=%2 label=%3", m_iChecks, ok, label);
		return ok;
	}

	override protected void Finish()
	{
		PrintFormat("[RICON_INFRASTRUCTURE_PREFABS] prefabs=%1 checks=%2 failures=%3", m_iPrefab, m_iChecks, m_iFailures);
		if (m_iFailures == 0) Print("[RICON_INFRASTRUCTURE_PREFABS] done: PASS");
		else Print("[RICON_INFRASTRUCTURE_PREFABS] done: FAIL");
	}
}

modded class ArmaReforgerScripted
{
	protected ref RICON_InfrastructurePrefabsWorldProbe m_RICON_InfrastructurePrefabsWorldProbe;

	override bool OnGameStart()
	{
		bool started = super.OnGameStart();
		string flag;
		if (started && !m_RICON_InfrastructurePrefabsWorldProbe && System.IsCLIParam("noBackend") && System.IsCLIParam("noSound")
			&& System.GetCLIParam("riconInfrastructurePrefabsWorld", flag) && flag == "1")
		{
			m_RICON_InfrastructurePrefabsWorldProbe = new RICON_InfrastructurePrefabsWorldProbe();
			GetCallqueue().CallLater(m_RICON_InfrastructurePrefabsWorldProbe.Run, 1500, false);
		}
		return started;
	}
}
