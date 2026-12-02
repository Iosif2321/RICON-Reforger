//! Standalone training world, real inventory and the visible equipment menu's controls.
class RICON_AtlasWorldProbe : RICON_MeshBackendWorldProbe
{
	protected RICON_AtlasItemComponent m_Bench, m_Radio;
	protected IEntity m_Actor, m_Previous;
	protected SCR_PlayerController m_Controller;
	protected SCR_InventoryStorageManagerComponent m_Inventory;

	override void Run()
	{
		m_World = GetGame().GetWorld();
		RICON_AtlasCatalog cat = RICON_AtlasCatalog.Get();
		m_Bench = RICON_AtlasItemComponent.Of(m_World.FindEntityByName("RICON_AtlasBench"));
		if (!Check(cat && m_Bench && m_Bench.m_sType == "bench","catalog_resource_and_world_bench")) { Finish(); return; }
		int stations;
		bool complete = true;
		foreach (string id,RICON_AtlasType type : cat.m_Items)
		{
			if (!type.m_Group.IsEmpty()) stations++;
			foreach (int idx : type.m_Ports)
			{
				RICON_AtlasPort port = cat.m_Ports[idx];
				foreach (string option : port.m_Choices) if (!cat.m_Items.Contains(option)) complete = false;
				foreach (string other : port.m_RF2) if (!cat.m_Items.Contains(other)) complete = false;
			}
		}
		Check(stations == 206 && cat.m_Items.Count() >= 1398 && complete,"all_atlas_stations_and_compatible_parts_in_engine");
		m_Actor = Spawn("{26A9756790131354}Prefabs/Characters/Factions/BLUFOR/US_Army/Character_US_Rifleman.et",m_Bench.GetOwner().GetOrigin()+"0 0 1");
		m_Controller = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		if (m_Controller) m_Previous = m_Controller.GetControlledEntity();
		if (!Check(m_Actor && m_Controller && m_Controller.SetControlledEntity(m_Actor),"controlled_training_operator")) { Finish(); return; }
		m_Inventory = SCR_InventoryStorageManagerComponent.Cast(m_Actor.FindComponent(SCR_InventoryStorageManagerComponent));
		GetGame().GetCallqueue().CallLater(OpenBench,350,false);
	}

	protected bool Click(string caption)
	{
		Widget root = RICON_DevicePanel.GetRootWidget();
		if (!root) return false;
		for (int page = 0; page < 50; page++)
		{
			for (int i = 0; i < 6; i++)
			{
				string cmd = "Cmd"+i.ToString();
				TextWidget text = TextWidget.Cast(root.FindAnyWidget(cmd+"Label"));
				if (text && text.IsVisible() && text.GetText() == caption)
				{
					RICON_DevicePanel.Activate(cmd);
					return true;
				}
			}
			if (!root.FindAnyWidget("Next").IsEnabled()) return false;
			RICON_DevicePanel.Activate("Next");
		}
		return false;
	}

	protected void OpenBench()
	{
		ActionsManagerComponent manager = ActionsManagerComponent.Cast(m_Bench.GetOwner().FindComponent(ActionsManagerComponent));
		UserActionContext context;
		if (manager) context = manager.GetContext("ricon_atlas");
		array<BaseUserAction> actions = {};
		if (context) context.GetActionsList(actions);
		RICON_OpenAtlasAction use;
		foreach (BaseUserAction act : actions)
		{
			use = RICON_OpenAtlasAction.Cast(act);
			if (use) break;
		}
		if (!Check(use && use.CanBePerformedScript(m_Actor),"authored_bench_world_action_available")) { Finish(); return; }
		use.PerformAction(m_Bench.GetOwner(),m_Actor);
		if (!Check(Click("Ручные · клавиатура") && Click("AN/PRC-163 Falcon IV"),"issue_prc163_using_visible_menu_controls")) { Finish(); return; }
		m_Radio = m_Bench.m_LastIssued;
		if (!Check(m_Radio && m_Radio.m_sType == "station-prc163" && CorrectBody(m_Radio) && m_Inventory.TryInsertItem(m_Radio.GetOwner()),"bottle_radio_in_native_inventory")) { Finish(); return; }
		m_aSpawned.Insert(m_Radio.GetOwner());
		RICON_DevicePanel.Close();
		GetGame().GetCallqueue().CallLater(BuildAssembly,350,false);
	}

	protected bool CorrectBody(RICON_AtlasItemComponent item)
	{
		Resource mesh = Resource.Load(RICON_AtlasItemComponent.Body(item.AtlasType().m_Body));
		if (!mesh || !mesh.IsValid()) return false;
		vector low,high;
		item.GetOwner().GetBounds(low,high);
		PrintFormat("[RICON_ATLAS_SIZE] %1 %2 bounds=%3",item.m_sType,item.AtlasType().m_Body,high-low);
		return item.GetOwner().GetVObject() == mesh.GetResource().ToVObject();
	}

	protected bool MountUI(RICON_AtlasItemComponent host,string socket,string id)
	{
		int ordinal;
		RICON_AtlasPort port = host.Port(socket,ordinal);
		if (!port || !Click(port.m_Label) || !Click(RICON_AtlasCatalog.Get().m_Items.Get(id).m_Name)) return false;
		RICON_AtlasItemComponent child = host.Child(socket);
		return child && child.m_sType == id && child.ParentItem() == host && CorrectBody(child);
	}

	protected void BuildAssembly()
	{
		RICON_DevicePanel.OpenAtlas(m_Radio.GetOwner(),m_Actor);
		if (!Check(MountUI(m_Radio,"DATA","g457") && Click("Осмотреть установленный прибор"),"mounted_visible_glenair_adapter")) { Finish(); return; }
		RICON_AtlasItemComponent adapter = m_Radio.Child("DATA");
		if (!Check(MountUI(adapter,"hub","star-pan-vi") && Click("Осмотреть установленный прибор"),"hub_on_actual_adapter")) { Finish(); return; }
		RICON_AtlasItemComponent hub = adapter.Child("hub");
		if (!Check(MountUI(hub,"pan1","dagr"),"navigator_on_hub_third_depth")) { Finish(); return; }
		Check(Click("Дерево всей сборки") && Click("pan1 · "+hub.Child("pan1").AtlasType().m_Name)
			&& Click("К станции / прибору"),"overview_jumps_from_root_to_third_depth_then_back");
		Check(MountUI(m_Radio,"ADF","headset-01") && m_Radio.Child("DATA") == adapter,"audio_and_data_simultaneously");
		Click("Дерево всей сборки");
		GetGame().GetCallqueue().CallLater(InspectBuiltAssembly,550,false);
	}

	protected void InspectBuiltAssembly()
	{
		System.MakeScreenshot("$profile:atlas-assembly");
		RICON_AtlasItemComponent adapter = m_Radio.Child("DATA"), hub = adapter.Child("hub");
		Click("К станции / прибору");
		int ordinal;
		Check(Click(m_Radio.Port("DATA",ordinal).m_Label) && Click("Снять · оставить разъём пустым")
			&& !m_Radio.Child("DATA") && adapter.Child("hub") == hub && hub.Child("pan1") && m_Radio.Child("ADF"),"remove_whole_branch_without_touching_neighbor");
		Check(m_Inventory.Contains(adapter.GetOwner()) && Click("Из инвентаря · "+adapter.AtlasType().m_Name)
			&& m_Radio.Child("DATA") == adapter && hub.Child("pan1"),"refit_same_physical_branch_from_inventory");
		Click("Все разъёмы прибора");
		Check(MountUI(m_Radio,"MSN","dtcs") && m_Radio.MissionRack().AtlasTerminal(),"atlas_installs_working_dtcs_in_native_rack");
		Check(Click("Снять · оставить разъём пустым") && !m_Radio.MissionRack().AtlasTerminal() && !m_Radio.Child("MSN"),"atlas_removal_releases_native_rack");
		RICON_DevicePanel.Close();
		RICON_AtlasItemComponent pack = Make("station-prc77"), other = Make("station-prc113"), handset = Make("us-h250"), unknown = Make("station-psc");
		if (!Check(pack && other && handset && unknown && CorrectBody(pack),"additional_stations_and_loose_handset_spawn")) { Finish(); return; }
		Check(pack.Install(m_Actor,"h77",handset) && pack.TakeOff(m_Actor,"h77") && other.Install(m_Actor,"audio113",handset)
			&& other.Child("audio113") == handset,"same_handset_moves_between_two_compatible_models");
		Check(!unknown.Install(m_Actor,"audio",handset) && !RICON_GameRadioEquipment.ReadNativeRadio(unknown.GetOwner()),"unidentified_profile_has_no_invented_radio_or_mount");
		Finish();
	}

	protected RICON_AtlasItemComponent Make(string id)
	{
		RICON_AtlasItemComponent item = RICON_AtlasItemComponent.Spawn(id,id,m_Actor.GetOrigin()+"0.6 0.3 0");
		if (item) m_aSpawned.Insert(item.GetOwner());
		return item;
	}

	override protected void Finish()
	{
		RICON_DevicePanel.Close();
		if (m_Controller && m_Controller.GetControlledEntity() == m_Actor) m_Controller.SetControlledEntity(m_Previous);
		super.Finish();
	}
}

modded class ArmaReforgerScripted
{
	protected ref RICON_AtlasWorldProbe m_AtlasProbe;
	override bool OnGameStart()
	{
		bool started = super.OnGameStart();
		if (started && !m_AtlasProbe && System.IsCLIParam("riconAtlasWorld") && System.IsCLIParam("noBackend") && System.IsCLIParam("noSound"))
		{
			m_AtlasProbe = new RICON_AtlasWorldProbe();
			GetCallqueue().CallLater(m_AtlasProbe.Run,1500,false);
		}
		return started;
	}
}
