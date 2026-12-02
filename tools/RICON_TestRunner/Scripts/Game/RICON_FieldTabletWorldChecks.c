//! TOOL_ONLY. У штатной карты проверяются действие предмета, открытие и возврат к управлению.
class RICON_FieldTabletWorldChecks
{
	protected static const ResourceName PREFAB = "{A3566F7A450E14B1}PrefabsEditable/RICON/E_RICON_FieldTablet.et";
	protected IEntity m_Actor, m_Tablet;
	protected SCR_MapGadgetComponent m_Gadget;
	protected ref ScriptInvoker m_Complete;
	protected int m_iDeadline;

	void Start(IEntity actor, BaseWorld world, vector position, ScriptInvoker complete)
	{
		m_Actor = actor;
		m_Complete = complete;
		Resource asset = Resource.Load(PREFAB);
		if (!asset || !asset.IsValid() || !actor || SCR_PlayerController.GetLocalControlledEntity() != actor)
		{
			Finish(false, "tablet_prefab_and_local_actor");
			return;
		}
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		params.Transform[3] = position;
		m_Tablet = GetGame().SpawnEntityPrefab(asset, world, params);
		if (!m_Tablet || RICON_FieldTabletComponent.TryOpen(m_Tablet, actor))
		{
			Finish(false, "tablet_ground_item_rejects_player_without_possession");
			return;
		}
		m_Gadget = SCR_MapGadgetComponent.Cast(m_Tablet.FindComponent(SCR_MapGadgetComponent));
		SCR_InventoryStorageManagerComponent storage = SCR_InventoryStorageManagerComponent.Cast(actor.FindComponent(SCR_InventoryStorageManagerComponent));
		if (!m_Gadget || !storage || !storage.TryInsertItem(m_Tablet) || !storage.Contains(m_Tablet))
		{
			Finish(false, "tablet_inherits_map_gadget_and_enters_inventory");
			return;
		}
		GetGame().GetCallqueue().CallLater(OpenMap, 250, false);
	}

	protected void OpenMap()
	{
		SCR_MapEntity mapEntity = SCR_MapEntity.GetMapInstance();
		if (!mapEntity)
		{
			Finish(false, "tablet_scenario_map_entity_missing");
			return;
		}
		if (mapEntity.IsOpen())
		{
			Finish(false, "tablet_requires_initially_closed_scenario_map");
			return;
		}
		ActionsManagerComponent manager = ActionsManagerComponent.Cast(m_Tablet.FindComponent(ActionsManagerComponent));
		UserActionContext context;
		if (manager) context = manager.GetContext("ricon_tablet_map");
		array<BaseUserAction> actions = {};
		if (context) context.GetActionsList(actions);
		foreach (BaseUserAction baseAction : actions)
		{
			RICON_OpenFieldTabletAction action = RICON_OpenFieldTabletAction.Cast(baseAction);
			if (!action || !action.CanBeShownScript(m_Actor) || !action.CanBePerformedScript(m_Actor)) continue;
			action.PerformAction(m_Tablet, m_Actor);
			m_iDeadline = System.GetTickCount() + 5000;
			GetGame().GetCallqueue().CallLater(WaitOpen, 100, false);
			return;
		}
		Finish(false, "tablet_map_action_registered_on_owned_item");
	}

	protected void WaitOpen()
	{
		SCR_MapEntity mapEntity = SCR_MapEntity.GetMapInstance();
		Widget header = GetGame().GetWorkspace().FindAnyWidget("RICON_FieldTabletHeader");
		if (mapEntity && mapEntity.IsOpen() && mapEntity.GetMapWidget() && mapEntity.GetMapMenuRoot() && header && header.IsVisible())
		{
			if (System.IsCLIParam("riconPanelScreens")) GetGame().GetCallqueue().CallLater(CaptureMap, 400, false);
			else GetGame().GetCallqueue().CallLater(CloseMap, 100, false);
			return;
		}
		if (System.GetTickCount() < m_iDeadline)
		{
			GetGame().GetCallqueue().CallLater(WaitOpen, 100, false);
			return;
		}
		if (mapEntity && mapEntity.IsOpen()) Finish(false, "tablet_header_visible_on_native_map");
		else Finish(false, "tablet_action_opens_native_map_and_widgets");
	}

	protected void CaptureMap()
	{
		Print("[RICON_PANEL_SCREEN] tablet");
		GetGame().GetCallqueue().CallLater(CloseMap, 1400, false);
	}

	protected void CloseMap()
	{
		SCR_MapEntity mapEntity = SCR_MapEntity.GetMapInstance();
		if (!mapEntity || !mapEntity.IsOpen() || !ClickMapKey("MapFn1"))
		{
			Finish(false,"tablet_fn1_bound_to_native_zoom");
			return;
		}
		float zoomed = mapEntity.GetCurrentZoom();
		if (!ClickMapKey("MapFn2") || mapEntity.GetCurrentZoom() >= zoomed || !ClickMapKey("MapFn5") || !ClickMapKey("MapFn6"))
		{
			Finish(false,"tablet_bezel_native_zoom_center_close");
			return;
		}
		m_iDeadline = System.GetTickCount() + 5000;
		WaitClosed();
	}

	protected bool ClickMapKey(string name)
	{
		Widget key=GetGame().GetWorkspace().FindAnyWidget(name);
		if (!key || !key.IsVisibleInHierarchy()) return false;
		RICON_FieldTabletKey handler=RICON_FieldTabletKey.Cast(key.FindHandler(RICON_FieldTabletKey));
		return handler && handler.OnClick(key,0,0,0);
	}

	protected void WaitClosed()
	{
		SCR_MapEntity mapEntity = SCR_MapEntity.GetMapInstance();
		if (mapEntity && !mapEntity.IsOpen() && SCR_PlayerController.GetLocalControlledEntity() == m_Actor
			&& !GetGame().GetWorkspace().FindAnyWidget("RICON_FieldTabletHeader")
			&& !GetGame().GetWorkspace().FindAnyWidget("MapFn1") && !GetGame().GetWorkspace().FindAnyWidget("MapFn6"))
		{
			Finish(true, "tablet_owned_action_opens_native_map_and_restores_player");
			return;
		}
		if (System.GetTickCount() < m_iDeadline)
		{
			GetGame().GetCallqueue().CallLater(WaitClosed, 100, false);
			return;
		}
		Finish(false, "tablet_native_close_restores_player");
	}

	protected void Finish(bool passed, string label)
	{
		if (m_Tablet && !m_Tablet.IsDeleted()) SCR_EntityHelper.DeleteEntityAndChildren(m_Tablet);
		if (m_Complete) m_Complete.Invoke(passed, label);
	}
}
