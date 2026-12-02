enum RICON_EInfrastructurePanelCommand
{
	REFRESH,
	RELAY_POWER,
	RELAY_MODE,
	JAMMER_POWER,
	JAMMER_MODE,
	MESH_POWER,
	MESH_TRANSIT,
	GROUND_ROD,
	TELEGRAPH_TEST,
	SPECTRUM_SCAN,
	RACK_POWER,
	RACK_INSTALL,
	RACK_REMOVE,
	WIRE_PORT_POWER,
	WIRE_LINK_ENABLE,
	WIRE_CABLE_PICK_END,
	WIRE_CABLE_CONNECT_END,
	WIRE_CABLE_DISCONNECT,
	SATELLITE_CHECK,
	ATLAS
}

//! Выбор первого конца хранится у текущего контроллера на сервере.
class RICON_WiredPanelSelection
{
	ref RICON_AtlasView m_Atlas = new RICON_AtlasView();
	IEntity m_Actor;
	ref RICON_GameWiredLink m_Link;
	ref RICON_GameWiredPort m_Port;
	string m_sWitness;

	bool Matches(IEntity actor, RICON_GameWiredLink link, RICON_GameWiredPort port, string witness)
	{
		return m_Actor == actor && m_Link == link && m_Port == port && m_sWitness == witness;
	}

	void Set(IEntity actor, RICON_GameWiredLink link, RICON_GameWiredPort port, string witness)
	{
		m_Actor = actor; m_Link = link; m_Port = port; m_sWitness = witness;
	}
}

class RICON_InfrastructurePanel
{
	static const string OK = "Готово";
	static const string REFUSED = "Операция недоступна для этого объекта или состояния";
	static const string NO_ACCESS = "Подойдите к оборудованию или займите место экипажа";

	static bool Supports(IEntity device)
	{
		return device && !device.IsDeleted() && (device.FindComponent(RICON_RelayStationComponent) || device.FindComponent(RICON_JammerComponent)
			|| device.FindComponent(RICON_MeshNodeComponent) || device.FindComponent(RICON_SpectrumDfComponent)
			|| device.FindComponent(RICON_TelegraphTerminalComponent) || device.FindComponent(RICON_RadioRackComponent)
			|| device.FindComponent(RICON_RadioModuleItemComponent) || device.FindComponent(RICON_WiredPanelAnchorComponent)
			|| device.FindComponent(RICON_AtlasItemComponent));
	}

	static bool CanInteract(IEntity device, IEntity actor)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(actor);
		if (!Supports(device) || !character || character.IsDeleted() || character == device
			|| !character.GetCharacterController() || character.GetCharacterController().GetLifeState() != ECharacterLifeState.ALIVE
			|| !actor.GetWorld() || actor.GetWorld() != device.GetWorld()) return false;
		IEntity holder = device;
		while (holder)
		{
			if (holder.IsDeleted() || holder.GetWorld() != actor.GetWorld()) return false;
			if (holder == actor) return true;
			if (ChimeraCharacter.Cast(holder)) return false;
			if (Vehicle.Cast(holder))
				return RICON_GameRadioEquipment.CheckVehicleIntercom(actor, holder) == RICON_EVehicleIntercomAccess.CREW_INTERCOM;

			InventoryItemComponent item = InventoryItemComponent.Cast(holder.FindComponent(InventoryItemComponent));
			InventoryStorageSlot slot;
			if (item) slot = item.GetParentSlot();
			IEntity parent = holder.GetParent();
			if (slot)
			{
				BaseInventoryStorageComponent storage = slot.GetStorage();
				if (!storage) return false;
				parent = storage.GetOwner();
				if (!parent) return false;
			}
			if (parent == holder) return false;
			holder = parent;
		}
		return vector.Distance(actor.GetOrigin(), device.GetOrigin()) <= 4.0;
	}

	static void AddCommand(array<int> commands, array<string> labels, array<string> arguments,
		RICON_EInfrastructurePanelCommand command, string label, string argument = "")
	{
		commands.Insert(command); labels.Insert(label); arguments.Insert(argument);
	}

	static string OnOff(bool enabled)
	{
		if (enabled) return "включено";
		return "выключено";
	}

	static void Describe(IEntity device, out array<string> lines, out array<int> commands, out array<string> labels,
		out array<string> arguments, IEntity actor = null, RICON_WiredPanelSelection selection = null)
	{
		lines = {}; commands = {}; labels = {}; arguments = {};
		if (!Replication.IsServer() || !Supports(device)) return;
		if (selection && selection.m_Atlas.Active(device,actor))
		{
			selection.m_Atlas.Describe(lines,commands,labels,arguments);
			return;
		}
		RICON_RelayStationComponent relay = RICON_RelayStationComponent.Cast(device.FindComponent(RICON_RelayStationComponent));
		if (relay)
		{
			lines.Insert(string.Format("Реле: %1, вход %2 МГц, выход %3 МГц", OnOff(relay.IsGmEnabled()), relay.ReadInputMHz(), relay.ReadOutputMHz()));
			lines.Insert("Режим реле: " + typename.EnumToString(RICON_ERelayMode, relay.ReadRelayMode()));
			AddCommand(commands, labels, arguments, RICON_EInfrastructurePanelCommand.RELAY_POWER, "Переключить реле");
			AddCommand(commands, labels, arguments, RICON_EInfrastructurePanelCommand.RELAY_MODE, "Следующий режим реле");
		}
		RICON_JammerComponent jammer = RICON_JammerComponent.Cast(device.FindComponent(RICON_JammerComponent));
		if (jammer)
		{
			lines.Insert(string.Format("РЭП: %1, %2 МГц, %3 дБм", OnOff(jammer.IsLiveEnabled()), jammer.GetDefaultFreqMHz(), jammer.GetDefaultPowerDbm()));
			lines.Insert("Режим РЭП: " + typename.EnumToString(RICON_EJammerMode, jammer.GetLiveMode()));
			if (jammer.HasLivePowerControl())
				AddCommand(commands, labels, arguments, RICON_EInfrastructurePanelCommand.JAMMER_POWER, "Переключить РЭП");
			else lines.Insert("Для включения нужны питание стойки и установленный блок РЭП");
			AddCommand(commands, labels, arguments, RICON_EInfrastructurePanelCommand.JAMMER_MODE, "Следующий режим РЭП");
		}
		RICON_MeshNodeComponent mesh = RICON_MeshNodeComponent.Cast(device.FindComponent(RICON_MeshNodeComponent));
		if (mesh)
		{
			RICON_MeshNode state = mesh.ToPureNode();
			if (state)
			{
				lines.Insert(string.Format("Узел %1, сеть %2, питание %3", state.m_iNodeId, state.m_sMeshNetId, OnOff(state.IsOperational())));
				lines.Insert(string.Format("Транзит %1, пакетное радио %2, батарея %3%%", OnOff(state.m_bCanForward), OnOff(state.m_bHasPacketRadio),
					state.m_fBatteryPct.ToString(-1, 1)));
				AddCommand(commands, labels, arguments, RICON_EInfrastructurePanelCommand.MESH_POWER, "Переключить питание узла");
				AddCommand(commands, labels, arguments, RICON_EInfrastructurePanelCommand.MESH_TRANSIT, "Переключить транзит Mesh");
			}
		}
		RICON_TelegraphTerminalComponent telegraph = RICON_TelegraphTerminalComponent.Cast(device.FindComponent(RICON_TelegraphTerminalComponent));
		if (telegraph)
		{
			lines.Insert(string.Format("Телеграф: заземление %1, CW %2 слов/мин, RTTY %3 бод", OnOff(telegraph.HasGroundRod()),
				telegraph.ReadCwWpm(), telegraph.ReadRttyBaudRate()));
			AddCommand(commands, labels, arguments, RICON_EInfrastructurePanelCommand.GROUND_ROD, "Переключить заземление");
			AddCommand(commands, labels, arguments, RICON_EInfrastructurePanelCommand.TELEGRAPH_TEST, "Проверить тестовую линию CW/RTTY");
		}
		RICON_SpectrumDfComponent spectrum = RICON_SpectrumDfComponent.Cast(device.FindComponent(RICON_SpectrumDfComponent));
		if (spectrum)
		{
			string scan = spectrum.ReadLastScanSummary();
			if (scan.IsEmpty()) scan = "Ещё нет измерения спектра";
			lines.Insert(scan);
			AddCommand(commands, labels, arguments, RICON_EInfrastructurePanelCommand.SPECTRUM_SCAN, "Сканировать эфир");
		}
		RICON_RadioRackComponent rack = RICON_RadioRackComponent.Cast(device.FindComponent(RICON_RadioRackComponent));
		if (rack) rack.RICON_DescribeRackPanel(actor, lines, commands, labels, arguments);
		if (rack && rack.HasTerminalPanel()) RICON_ScenarioSatellitePairComponent.Panel(device, lines, commands, labels, arguments);
		RICON_RadioModuleItemComponent item = RICON_RadioModuleItemComponent.Cast(device.FindComponent(RICON_RadioModuleItemComponent));
		if (item)
		{
			RICON_PortableModuleDefinition definition = item.Definition();
			if (definition)
			{
				lines.Insert(string.Format("Блок %1, тип %2, каталог %3, разъём %4", definition.m_sId, definition.m_sKind, definition.m_sCatalog, definition.m_sSocket));
				if (definition.m_sKind == "battery") lines.Insert(string.Format("Заряд %1 из %2 Вт·ч", item.ChargeWh(), definition.m_fCapacityWh));
				if (definition.m_sKind == "gateway") lines.Insert(string.Format("Шлюз: %1 → %2, %3 бит/с", definition.m_sInputMedium, definition.m_sOutputMedium, definition.m_fCapacityBps));
			}
			else lines.Insert("Тип блока не задан в серверном каталоге");
		}
		RICON_GameMeshManager manager = MeshManager();
		if (manager) manager.RICON_DescribeWiredPanel(device, actor, selection, lines, commands, labels, arguments);
		if (RICON_AtlasItemComponent.Of(device)) AddCommand(commands,labels,arguments,RICON_EInfrastructurePanelCommand.ATLAS,"Атлас · разъёмы и оснастка","home");
	}

	static RICON_GameMeshManager MeshManager()
	{
		RICON_CommsManagerComponent comms = RICON_CommsManagerComponent.GetInstance();
		if (comms) return comms.RICON_GetMeshBackend();
		return null;
	}

	static string Execute(IEntity device, IEntity actor, int command, string argument = "", RICON_WiredPanelSelection selection = null)
	{
		if (!Replication.IsServer() || !CanInteract(device, actor)) return NO_ACCESS;
		if (command == RICON_EInfrastructurePanelCommand.ATLAS && selection)
			return selection.m_Atlas.Execute(RICON_AtlasItemComponent.Of(device),actor,argument);
		if (selection) selection.m_Atlas.Open(null,null);
		if (command == RICON_EInfrastructurePanelCommand.REFRESH) return "Состояние обновлено";
		if (command == RICON_EInfrastructurePanelCommand.SATELLITE_CHECK) return RICON_ScenarioSatellitePairComponent.SendCheck(device, argument);
		if (command == RICON_EInfrastructurePanelCommand.RELAY_POWER || command == RICON_EInfrastructurePanelCommand.RELAY_MODE)
		{
			RICON_RelayStationComponent relay = RICON_RelayStationComponent.Cast(device.FindComponent(RICON_RelayStationComponent));
			if (!relay) return REFUSED;
			if (command == RICON_EInfrastructurePanelCommand.RELAY_POWER)
			{
				bool wasEnabled = relay.IsGmEnabled();
				relay.ToggleGmEnabled();
				if (relay.IsGmEnabled() == wasEnabled) return REFUSED;
			}
			else
			{
				RICON_ERelayMode previousMode = relay.ReadRelayMode();
				if (relay.CycleRelayMode() == previousMode) return REFUSED;
			}
			return OK;
		}
		if (command == RICON_EInfrastructurePanelCommand.JAMMER_POWER || command == RICON_EInfrastructurePanelCommand.JAMMER_MODE)
		{
			RICON_JammerComponent jammer = RICON_JammerComponent.Cast(device.FindComponent(RICON_JammerComponent));
			if (!jammer) return REFUSED;
			if (command == RICON_EInfrastructurePanelCommand.JAMMER_POWER)
			{
				if (!jammer.ToggleLiveEnabled()) return REFUSED;
			}
			else
			{
				RICON_EJammerMode oldMode = jammer.GetLiveMode();
				if (jammer.CycleLiveMode() == oldMode) return REFUSED;
			}
			return OK;
		}
		if (command == RICON_EInfrastructurePanelCommand.MESH_POWER || command == RICON_EInfrastructurePanelCommand.MESH_TRANSIT)
		{
			RICON_MeshNodeComponent mesh = RICON_MeshNodeComponent.Cast(device.FindComponent(RICON_MeshNodeComponent));
			if (!mesh) return REFUSED;
			if (command == RICON_EInfrastructurePanelCommand.MESH_POWER)
			{
				if (!mesh.TogglePower()) return REFUSED;
			}
			else
			{
				RICON_MeshNode state = mesh.ToPureNode();
				if (!state || !mesh.SetServerMeshForwarding(!state.m_bCanForward)) return REFUSED;
			}
			return OK;
		}
		if (command == RICON_EInfrastructurePanelCommand.GROUND_ROD || command == RICON_EInfrastructurePanelCommand.TELEGRAPH_TEST)
		{
			RICON_TelegraphTerminalComponent telegraph = RICON_TelegraphTerminalComponent.Cast(device.FindComponent(RICON_TelegraphTerminalComponent));
			if (!telegraph) return REFUSED;
			if (command == RICON_EInfrastructurePanelCommand.GROUND_ROD) { telegraph.SetGroundRodInstalled(!telegraph.HasGroundRod()); return OK; }
			RICON_WiredLineState line = new RICON_WiredLineState();
			line.m_fLengthKm = 25.0;
			line.m_bWireBIntact = telegraph.HasGroundRod();
			line.m_bGroundRodA = telegraph.HasGroundRod(); line.m_bGroundRodB = telegraph.HasGroundRod();
			RICON_EWiredLineMode mode = RICON_EWiredLineMode.TWO_WIRE_TELEGRAPH;
			if (telegraph.HasGroundRod()) mode = RICON_EWiredLineMode.SINGLE_WIRE_GROUND_RETURN;
			RICON_WiredTelegraphResult test = RICON_WiredTelegraphEvaluator.Evaluate(line, mode);
			return string.Format("Тестовая линия 25 км: %1, %2 мА. CW: %3", test.m_sReason, test.m_fReceivedCurrentMa.ToString(-1, 1), RICON_MorseCodec.Encode("CQ RICON"));
		}
		if (command == RICON_EInfrastructurePanelCommand.SPECTRUM_SCAN)
		{
			RICON_SpectrumDfComponent spectrum = RICON_SpectrumDfComponent.Cast(device.FindComponent(RICON_SpectrumDfComponent));
			if (!spectrum) return REFUSED;
			spectrum.PerformLiveScan(device.GetWorld());
			string summary = spectrum.ReadLastScanSummary();
			if (summary.IsEmpty()) return REFUSED;
			return summary;
		}
		if (command >= RICON_EInfrastructurePanelCommand.RACK_POWER && command <= RICON_EInfrastructurePanelCommand.RACK_REMOVE)
		{
			RICON_RadioRackComponent rack = RICON_RadioRackComponent.Cast(device.FindComponent(RICON_RadioRackComponent));
			if (rack && rack.RICON_ExecuteRackPanel(actor, command, argument)) return OK;
			return REFUSED;
		}
		if (command >= RICON_EInfrastructurePanelCommand.WIRE_PORT_POWER && command <= RICON_EInfrastructurePanelCommand.WIRE_CABLE_DISCONNECT)
		{
			RICON_GameMeshManager manager = MeshManager();
			if (manager && manager.RICON_ExecuteWiredPanel(device, actor, selection, command, argument))
			{
				if (command == RICON_EInfrastructurePanelCommand.WIRE_CABLE_PICK_END) return "Первый конец выбран. Подтвердите второй порт";
				return OK;
			}
		}
		return REFUSED;
	}
}

//! Маркер на корпусе W11, который содержит именованные порты в дочерних сущностях.
class RICON_WiredPanelAnchorComponentClass : ScriptComponentClass {}
class RICON_WiredPanelAnchorComponent : ScriptComponent {}

class RICON_OpenInfrastructurePanelAction : SCR_ScriptedUserAction
{
	override bool CanBeShownScript(IEntity user) { return RICON_InfrastructurePanel.CanInteract(GetOwner(), user); }
	override bool CanBePerformedScript(IEntity user) { return RICON_InfrastructurePanel.CanInteract(GetOwner(), user); }
	override bool HasLocalEffectOnlyScript() { return true; }
	override bool GetActionNameScript(out string outName) { outName = "RICON: Панель оборудования"; return true; }

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (RICON_InfrastructurePanel.CanInteract(pOwnerEntity, pUserEntity)) RICON_DevicePanel.OpenInfrastructure(pOwnerEntity, pUserEntity);
	}
}

modded class RICON_RadioRackComponent
{
	protected void RICON_RackInventory(IEntity actor, array<IEntity> items)
	{
		if (!actor) return;
		SCR_InventoryStorageManagerComponent inventory = SCR_InventoryStorageManagerComponent.Cast(actor.FindComponent(SCR_InventoryStorageManagerComponent));
		if (inventory) inventory.GetItems(items, EStoragePurpose.PURPOSE_ANY);
	}

	protected RICON_RadioModuleItemComponent RICON_CompatibleRackItem(RICON_RackMount slot, array<IEntity> items)
	{
		foreach (IEntity entity : items)
		{
			if (!entity || entity.IsDeleted()) continue;
			RICON_RadioModuleItemComponent item = RICON_RadioModuleItemComponent.Cast(entity.FindComponent(RICON_RadioModuleItemComponent));
			if (item && item.RICON_IsAvailableForRack() && slot.m_Spec.Accepts(item.Definition())) return item;
		}
		return null;
	}

	void RICON_DescribeRackPanel(IEntity actor, array<string> lines, array<int> commands, array<string> labels, array<string> arguments)
	{
		if (!Live()) return;
		if (!m_bConfigured) { lines.Insert("Стойка: монтажные места не заданы"); return; }
		lines.Insert("Питание стойки: " + RICON_InfrastructurePanel.OnOff(m_bPowered));
		RICON_InfrastructurePanel.AddCommand(commands, labels, arguments, RICON_EInfrastructurePanelCommand.RACK_POWER, "Переключить питание стойки");
		array<IEntity> items = {};
		RICON_RackInventory(actor, items);
		foreach (string slotId, RICON_RackMount slot : m_Mounts)
		{
			string installed = "пусто";
			if (slot.m_Item) installed = slot.m_Item.ModuleId();
			lines.Insert(string.Format("Место %1 (%2): %3", slotId, slot.m_Spec.m_sKind, installed));
			string argument = RICON_RackPanelSlotKey(slotId, slot.m_iRevision);
			if (slot.m_Item)
				RICON_InfrastructurePanel.AddCommand(commands, labels, arguments, RICON_EInfrastructurePanelCommand.RACK_REMOVE, "Отключить блок " + slotId, argument);
			else
			{
				RICON_RadioModuleItemComponent candidate = RICON_CompatibleRackItem(slot, items);
				if (candidate) RICON_InfrastructurePanel.AddCommand(commands, labels, arguments, RICON_EInfrastructurePanelCommand.RACK_INSTALL,
					"Подключить " + candidate.ModuleId() + " к " + slotId, argument + "\t" + candidate.ModuleId());
			}
		}
	}

	protected string RICON_RackPanelSlotKey(string slotId, int revision)
	{
		return string.Format("%1:%2:%3", revision, slotId.Length(), slotId);
	}

	bool RICON_ExecuteRackPanel(IEntity actor, int command, string argument)
	{
		if (!Live() || !m_bConfigured || !RICON_InfrastructurePanel.CanInteract(GetOwner(), actor)) return false;
		if (command == RICON_EInfrastructurePanelCommand.RACK_POWER) return SetRackPower(!m_bPowered);
		if (command != RICON_EInfrastructurePanelCommand.RACK_INSTALL && command != RICON_EInfrastructurePanelCommand.RACK_REMOVE) return false;
		foreach (string slotId, RICON_RackMount slot : m_Mounts)
		{
			string current = RICON_RackPanelSlotKey(slotId, slot.m_iRevision);
			RICON_RadioModuleItemComponent previous;
			if (command == RICON_EInfrastructurePanelCommand.RACK_REMOVE)
			{
				if (argument == current && slot.m_Item) return SetModule(slotId, slot.m_iRevision, null, previous);
				continue;
			}
			if (!argument.StartsWith(current + "\t") || slot.m_Item) continue;
			array<IEntity> items = {};
			RICON_RackInventory(actor, items);
			RICON_RadioModuleItemComponent item = RICON_CompatibleRackItem(slot, items);
			if (item && argument == current + "\t" + item.ModuleId()) return SetModule(slotId, slot.m_iRevision, item, previous);
		}
		return false;
	}
}

modded class RICON_RadioModuleItemComponent
{
	bool RICON_IsAvailableForRack() { return !m_bDeleted && !m_Mount && m_Definition; }
}

modded class RICON_GameMeshManager
{
	protected bool RICON_OwnsWiredPanelLink(IEntity host, RICON_GameWiredLink link)
	{
		return link && PortAttached(link.m_From) && PortAttached(link.m_To)
			&& (link.m_From.m_Host == host || link.m_To.m_Host == host);
	}

	protected bool RICON_CanOperateWiredLink(RICON_GameWiredLink link, IEntity actor)
	{
		return RICON_InfrastructurePanel.CanInteract(link.m_From.m_Host, actor)
			&& RICON_InfrastructurePanel.CanInteract(link.m_To.m_Host, actor);
	}

	protected string RICON_WiredPanelPortKey(RICON_GameWiredPort port)
	{
		return string.Format("%1:%2:%3:%4:%5", port.m_Profile.Key(), port.m_iCableAttachment,
			NodeGeneration(port.m_Profile.m_iNode), port.m_Node.ReadMeshObservationRevision(), WiredHostRevision(port));
	}

	protected string RICON_WiredPanelLinkKey(RICON_GameWiredLink link)
	{
		return string.Format("%1/%2/%3", link.m_iRevision, RICON_WiredPanelPortKey(link.m_From), RICON_WiredPanelPortKey(link.m_To));
	}

	protected bool RICON_IsPhysicalPanelCable(RICON_GameWiredLink link)
	{
		return link.m_eKind == RICON_EGameWiredLinkKind.CABLE && link.m_bUsesCableEntity
			&& link.m_CableEntity && !link.m_CableEntity.IsDeleted() && link.m_CableEntity.GetWorld() == m_World;
	}

	protected void RICON_DescribePhysicalCableEnd(IEntity host, IEntity actor, RICON_WiredPanelSelection selection,
		RICON_GameWiredLink link, RICON_GameWiredPort end, RICON_GameWiredPort opposite, string witness,
		array<int> commands, array<string> labels, array<string> arguments)
	{
		if (host != end.m_Host || !selection) return;
		string argument = witness + "\t" + end.m_Profile.m_iPort.ToString() + "\t" + link.m_sId;
		if (selection.Matches(actor, link, opposite, witness) && RICON_CanOperateWiredLink(link, actor))
		{
			RICON_InfrastructurePanel.AddCommand(commands, labels, arguments, RICON_EInfrastructurePanelCommand.WIRE_CABLE_CONNECT_END,
				"Подключить второй конец к порту " + end.m_sName, argument);
		}
		if (!selection.Matches(actor, link, end, witness))
			RICON_InfrastructurePanel.AddCommand(commands, labels, arguments, RICON_EInfrastructurePanelCommand.WIRE_CABLE_PICK_END,
				"Выбрать конец на порту " + end.m_sName, argument);
	}

	void RICON_DescribeWiredPanel(IEntity host, IEntity actor, RICON_WiredPanelSelection selection,
		array<string> lines, array<int> commands, array<string> labels, array<string> arguments)
	{
		if (!Current() || !RICON_InfrastructurePanel.CanInteract(host, actor)) return;
		map<string, ref RICON_GameWiredPort> ports = m_WiredHosts.Get(host);
		if (!ports || ports.Count() == 0)
		{
			if (host.FindComponent(RICON_WiredPanelAnchorComponent)) lines.Insert("Именованные порты ещё не зарегистрированы на сервере");
			return;
		}
		Tick();
		if (!Current() || !RICON_InfrastructurePanel.CanInteract(host, actor) || !m_WiredHosts.Find(host, ports)) return;
		foreach (string portName, RICON_GameWiredPort port : ports)
		{
			if (!PortAttached(port)) continue;
			string type = "медь";
			if (port.m_Profile.m_Profile.m_eMedium == RICON_EInformationMedium.OPTICAL) type = "волокно";
			string effective = "недоступен";
			if (WiredPortReady(port)) effective = "доступен";
			lines.Insert(string.Format("Порт %1: %2, %3, питание %4, %5", portName, type, port.m_Profile.m_sConnector,
				RICON_InfrastructurePanel.OnOff(port.m_Profile.m_bPowered), effective));
			string argument = RICON_WiredPanelPortKey(port) + "\t" + portName;
			RICON_InfrastructurePanel.AddCommand(commands, labels, arguments, RICON_EInfrastructurePanelCommand.WIRE_PORT_POWER, "Переключить порт " + portName, argument);
		}
		foreach (string linkId, RICON_GameWiredLink link : m_WiredLinks)
		{
			if (!RICON_OwnsWiredPanelLink(host, link)) continue;
			string kind = "линия";
			if (link.m_eKind == RICON_EGameWiredLinkKind.SWITCH) kind = "коммутатор";
			if (link.m_eKind == RICON_EGameWiredLinkKind.ROUTER) kind = "маршрутизатор";
			string state = "отключено";
			if (link.m_bEnabled) state = "нет рабочего плеча";
			if (!link.m_sForwardKey.IsEmpty() || !link.m_sReverseKey.IsEmpty()) state = "связь есть";
			lines.Insert(string.Format("%1 %2: %3 → %4, %5", kind, linkId, link.m_From.m_sName, link.m_To.m_sName, state));
			string witness = RICON_WiredPanelLinkKey(link);
			string argument = witness + "\t" + linkId;
			if (!RICON_IsPhysicalPanelCable(link))
			{
				if (RICON_CanOperateWiredLink(link, actor))
					RICON_InfrastructurePanel.AddCommand(commands, labels, arguments, RICON_EInfrastructurePanelCommand.WIRE_LINK_ENABLE, "Переключить связь " + linkId, argument);
				continue;
			}
			if (link.m_bEnabled)
			{
				if (RICON_CanOperateWiredLink(link, actor))
					RICON_InfrastructurePanel.AddCommand(commands, labels, arguments, RICON_EInfrastructurePanelCommand.WIRE_CABLE_DISCONNECT, "Разъединить кабель " + linkId, argument);
				continue;
			}
			RICON_DescribePhysicalCableEnd(host, actor, selection, link, link.m_From, link.m_To, witness, commands, labels, arguments);
			RICON_DescribePhysicalCableEnd(host, actor, selection, link, link.m_To, link.m_From, witness, commands, labels, arguments);
		}
	}

	bool RICON_ExecuteWiredPanel(IEntity host, IEntity actor, RICON_WiredPanelSelection selection, int command, string argument)
	{
		if (!Current() || m_bPumping || !RICON_InfrastructurePanel.CanInteract(host, actor)) return false;
		Tick();
		if (!Current() || !RICON_InfrastructurePanel.CanInteract(host, actor)) return false;
		if (command == RICON_EInfrastructurePanelCommand.WIRE_PORT_POWER)
		{
			map<string, ref RICON_GameWiredPort> ports = m_WiredHosts.Get(host);
			if (!ports) return false;
			foreach (string name, RICON_GameWiredPort port : ports)
				if (PortAttached(port) && argument == RICON_WiredPanelPortKey(port) + "\t" + name)
					return SetWiredPortPower(host, name, !port.m_Profile.m_bPowered);
			return false;
		}
		foreach (string linkId, RICON_GameWiredLink link : m_WiredLinks)
		{
			if (!RICON_OwnsWiredPanelLink(host, link)) continue;
			string witness = RICON_WiredPanelLinkKey(link);
			bool physical = RICON_IsPhysicalPanelCable(link);
			if (argument == witness + "\t" + linkId && RICON_CanOperateWiredLink(link, actor))
			{
				if (!physical && command == RICON_EInfrastructurePanelCommand.WIRE_LINK_ENABLE)
					return SetWiredLinkEnabled(linkId, !link.m_bEnabled);
				if (physical && link.m_bEnabled && command == RICON_EInfrastructurePanelCommand.WIRE_CABLE_DISCONNECT)
					return SetWiredLinkEnabled(linkId, false);
			}
			if (!physical || link.m_bEnabled || !selection) continue;
			RICON_GameWiredPort end = link.m_From, opposite = link.m_To;
			if (argument != witness + "\t" + end.m_Profile.m_iPort.ToString() + "\t" + linkId)
			{
				end = link.m_To; opposite = link.m_From;
				if (argument != witness + "\t" + end.m_Profile.m_iPort.ToString() + "\t" + linkId) continue;
			}
			if (end.m_Host != host) continue;
			if (command == RICON_EInfrastructurePanelCommand.WIRE_CABLE_PICK_END)
			{
				selection.Set(actor, link, end, witness);
				return true;
			}
			if (command == RICON_EInfrastructurePanelCommand.WIRE_CABLE_CONNECT_END
				&& selection.Matches(actor, link, opposite, witness) && RICON_CanOperateWiredLink(link, actor)
				&& SetWiredLinkEnabled(linkId, true))
			{
				selection.Set(null, null, null, "");
				return true;
			}
		}
		return false;
	}
}

modded class SCR_PlayerController
{
	protected ref ScriptInvoker m_RICON_InfrastructurePanel = new ScriptInvoker();
	protected ref RICON_WiredPanelSelection m_RICON_WiredPanelSelection = new RICON_WiredPanelSelection();
	protected IEntity m_RICON_InfrastructureDevice, m_RICON_InfrastructureActor;
	protected int m_iRICON_InfrastructureRequest, m_iRICON_InfrastructureLastServerRequest, m_iRICON_InfrastructureNextServerMs;

	ScriptInvoker RICON_OnDevicePanelInfrastructure() { return m_RICON_InfrastructurePanel; }

	bool RICON_RequestDevicePanelInfrastructure(IEntity device, IEntity user, int command = 0, string argument = "")
	{
		if (!GetGame() || GetGame().GetPlayerController() != this || GetControlledEntity() != user
			|| !RICON_InfrastructurePanel.CanInteract(device, user) || m_iRICON_InfrastructureRequest == int.MAX || argument.Length() > 512) return false;
		if (Replication.IsServer() && RplSession.Mode() == RplMode.None)
		{
			string localResult = RICON_InfrastructurePanel.Execute(device, user, command, argument, m_RICON_WiredPanelSelection);
			array<string> localLines, localLabels, localArguments;
			array<int> localCommands;
			RICON_InfrastructurePanel.Describe(device, localLines, localCommands, localLabels, localArguments, user, m_RICON_WiredPanelSelection);
			m_RICON_InfrastructurePanel.Invoke(device, localResult, localLines, localCommands, localLabels, localArguments);
			return true;
		}
		RplComponent actorRpl = RplComponent.Cast(user.FindComponent(RplComponent));
		RplComponent deviceRpl = RplComponent.Cast(device.FindComponent(RplComponent));
		if (!actorRpl || !deviceRpl || !actorRpl.Id().IsValid() || !deviceRpl.Id().IsValid()) return false;
		m_iRICON_InfrastructureRequest++;
		m_RICON_InfrastructureDevice = device; m_RICON_InfrastructureActor = user;
		Rpc(RpcAsk_RICON_InfrastructurePanel, m_iRICON_InfrastructureRequest, actorRpl.Id(), deviceRpl.Id(), command, argument);
		return true;
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_RICON_InfrastructurePanel(int request, RplId actorId, RplId deviceId, int command, string argument)
	{
		if (!Replication.IsServer() || request <= m_iRICON_InfrastructureLastServerRequest || argument.Length() > 512) return;
		IEntity actor = RICON_DevicePanelAuthority.ResolveActor(this, actorId);
		IEntity device = RICON_DevicePanelAuthority.ResolveEntity(deviceId);
		m_iRICON_InfrastructureLastServerRequest = request;
		string result = RICON_InfrastructurePanel.NO_ACCESS;
		array<string> lines = {}, labels = {}, arguments = {};
		array<int> commands = {};
		if (RICON_InfrastructurePanel.CanInteract(device, actor))
		{
			int nowMs = System.GetTickCount();
			if (nowMs >= m_iRICON_InfrastructureNextServerMs && nowMs < int.MAX - 150)
			{
				m_iRICON_InfrastructureNextServerMs = nowMs + 150;
				result = RICON_InfrastructurePanel.Execute(device, actor, command, argument, m_RICON_WiredPanelSelection);
			}
			else result = "Подождите перед следующей командой";
			RICON_InfrastructurePanel.Describe(device, lines, commands, labels, arguments, actor, m_RICON_WiredPanelSelection);
		}
		Rpc(RpcDo_RICON_InfrastructurePanel, request, deviceId, result, lines, commands, labels, arguments);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_RICON_InfrastructurePanel(int request, RplId deviceId, string result, array<string> lines, array<int> commands,
		array<string> labels, array<string> arguments)
	{
		if (!GetGame() || GetGame().GetPlayerController() != this || request != m_iRICON_InfrastructureRequest
			|| !m_RICON_InfrastructureDevice || m_RICON_InfrastructureDevice.IsDeleted() || !m_RICON_InfrastructureActor
			|| m_RICON_InfrastructureActor != GetControlledEntity() || !commands || !labels || !arguments
			|| commands.Count() != labels.Count() || commands.Count() != arguments.Count()) return;
		RplComponent deviceRpl = RplComponent.Cast(m_RICON_InfrastructureDevice.FindComponent(RplComponent));
		if (!deviceRpl || deviceRpl.Id() != deviceId || Replication.FindItem(deviceId) != deviceRpl) return;
		m_RICON_InfrastructurePanel.Invoke(m_RICON_InfrastructureDevice, result, lines, commands, labels, arguments);
	}
}
