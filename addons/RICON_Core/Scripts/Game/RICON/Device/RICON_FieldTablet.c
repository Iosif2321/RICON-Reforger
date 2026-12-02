class RICON_FieldTabletComponentClass : ScriptComponentClass {}

class RICON_FieldTabletKey : ScriptedWidgetEventHandler
{
	RICON_FieldTabletComponent m_Tablet;

	override bool OnClick(Widget w, int x, int y, int button)
	{
		return button == 0 && w && m_Tablet && m_Tablet.UseMapKey(w.GetName());
	}
}

//! Карта, управление и доступные метки определяются настройками игрового сценария.
class RICON_FieldTabletComponent : ScriptComponent
{
	protected static const int EQUIP_INTERVAL_MS = 125;
	protected static const int EQUIP_ATTEMPTS = 12;
	protected static const int MAP_INTERVAL_MS = 200;
	protected IEntity m_PendingActor, m_MapActor;
	protected CanvasWidget m_MapHeader;
	protected ref array<ref CanvasWidgetCommand> m_MapHeaderPaint = {};
	protected ref array<Widget> m_MapKeys = {};
	protected ref RICON_FieldTabletKey m_KeyHandler = new RICON_FieldTabletKey();
	protected TextWidget m_MapTitle, m_MapScale;
	protected int m_iMapReadyBy;
	protected bool m_bMapCentered;

	static RICON_FieldTabletComponent ForItem(IEntity tablet, IEntity actor)
	{
		if (!tablet || tablet.IsDeleted() || !actor || actor.IsDeleted() || tablet.GetWorld() != actor.GetWorld()) return null;
		ChimeraCharacter character = ChimeraCharacter.Cast(actor);
		if (!character || !character.GetCharacterController()
			|| character.GetCharacterController().GetLifeState() != ECharacterLifeState.ALIVE) return null;
		SCR_InventoryStorageManagerComponent inventory = SCR_InventoryStorageManagerComponent.Cast(actor.FindComponent(SCR_InventoryStorageManagerComponent));
		if (!inventory || inventory.GetOwner() != actor || !inventory.Contains(tablet)) return null;
		return RICON_FieldTabletComponent.Cast(tablet.FindComponent(RICON_FieldTabletComponent));
	}

	static bool TryOpen(IEntity tablet, IEntity actor)
	{
		if (!GetGame() || !GetGame().GetWorkspace() || SCR_PlayerController.GetLocalControlledEntity() != actor) return false;
		RICON_FieldTabletComponent component = ForItem(tablet, actor);
		SCR_MapEntity mapEntity = SCR_MapEntity.GetMapInstance();
		if (!component || !mapEntity || mapEntity.IsOpen()) return false;
		return component.ScheduleOpen(actor);
	}

	protected bool ScheduleOpen(IEntity actor)
	{
		if (m_PendingActor) return m_PendingActor == actor;
		m_PendingActor = actor;
		GetGame().GetCallqueue().CallLater(OpenWhenHeld, 1, false, EQUIP_ATTEMPTS);
		return true;
	}

	protected void OpenWhenHeld(int attempts)
	{
		IEntity actor = m_PendingActor;
		IEntity tablet = GetOwner();
		if (!GetGame() || SCR_PlayerController.GetLocalControlledEntity() != actor || ForItem(tablet, actor) != this)
		{
			m_PendingActor = null;
			return;
		}
		SCR_GadgetManagerComponent manager = SCR_GadgetManagerComponent.GetGadgetManager(actor);
		SCR_MapGadgetComponent gadget = SCR_MapGadgetComponent.Cast(tablet.FindComponent(SCR_MapGadgetComponent));
		SCR_MapEntity mapEntity = SCR_MapEntity.GetMapInstance();
		if (!manager || !gadget || !mapEntity || mapEntity.IsOpen())
		{
			m_PendingActor = null;
			return;
		}
		if (manager.GetHeldGadget() == tablet && gadget.GetMode() == EGadgetMode.IN_HAND)
		{
			m_PendingActor = null;
			m_MapActor = actor;
			m_iMapReadyBy = System.GetTickCount() + 3000;
			SCR_MapEntity.GetOnMapClose().Insert(OnNativeMapClosed);
			gadget.SetMapMode(true);
			GetGame().GetCallqueue().CallLater(UpdateMapHeader, MAP_INTERVAL_MS, false);
			return;
		}
		if (attempts == EQUIP_ATTEMPTS) manager.SetGadgetMode(tablet, EGadgetMode.IN_HAND);
		if (attempts > 0) GetGame().GetCallqueue().CallLater(OpenWhenHeld, EQUIP_INTERVAL_MS, false, attempts - 1);
		else m_PendingActor = null;
	}

	protected void UpdateMapHeader()
	{
		if (!GetGame() || !m_MapActor || SCR_PlayerController.GetLocalControlledEntity() != m_MapActor
			|| ForItem(GetOwner(), m_MapActor) != this)
		{
			RemoveMapHeader();
			return;
		}
		SCR_MapEntity mapEntity = SCR_MapEntity.GetMapInstance();
		if (!mapEntity || !mapEntity.IsOpen() || !mapEntity.GetMapMenuRoot())
		{
			if (m_MapHeader || System.GetTickCount() >= m_iMapReadyBy) RemoveMapHeader();
			else GetGame().GetCallqueue().CallLater(UpdateMapHeader, MAP_INTERVAL_MS, false);
			return;
		}
		if (!m_MapHeader && !CreateMapHeader())
		{
			RemoveMapHeader();
			return;
		}
		float pixelsPerMetre = mapEntity.GetCurrentZoom();
		if (pixelsPerMetre > 0)
		{
			if (!m_bMapCentered)
			{
				mapEntity.CenterMap();
				m_bMapCentered = true;
			}
			m_MapScale.SetTextFormat("Карта   ·   %1 м / 100 пикс.", Math.Round(100.0 / pixelsPerMetre));
		}
		GetGame().GetCallqueue().CallLater(UpdateMapHeader, MAP_INTERVAL_MS, false);
	}

	protected bool CreateMapHeader()
	{
		WorkspaceWidget workspace = GetGame().GetWorkspace();
		if (!workspace) return false;
		float screenWidth, screenHeight;
		workspace.GetScreenSize(screenWidth, screenHeight);
		if (screenWidth <= 0 || screenHeight <= 0) return false;
		float widthPx = Math.Min(screenWidth * 0.66, Math.Clamp(screenWidth * 0.36, 196, 340));
		float titlePx = Math.Clamp(screenHeight * 0.035, 13, 20);
		float scalePx = Math.Clamp(screenHeight * 0.033, 12, 18);
		float heightPx = titlePx + scalePx + 15;
		float left = workspace.DPIUnscale((screenWidth - widthPx) * 0.5), top = workspace.DPIUnscale(7);
		float inset = workspace.DPIUnscale(10), width = workspace.DPIUnscale(widthPx);
		WidgetFlags flags = WidgetFlags.VISIBLE | WidgetFlags.IGNORE_CURSOR | WidgetFlags.NOFOCUS | WidgetFlags.BLEND;
		m_MapHeader = CanvasWidget.Cast(workspace.CreateWidgetInWorkspace(WidgetType.CanvasWidgetTypeID, 0, 0,
			workspace.DPIUnscale(screenWidth), workspace.DPIUnscale(screenHeight), flags, Color.White, 181));
		if (!m_MapHeader) return false;
		m_MapHeader.SetName("RICON_FieldTabletHeader");
		// MRT104 II bezel translated to a narrow border around the native map.
		float edge = Math.Clamp(screenHeight * 0.007, 2, 6);
		DrawMapHeaderPlate(0, 0, screenWidth, edge, 0, 0xFFB89E78);
		DrawMapHeaderPlate(0, edge, edge, screenHeight-edge, 0, 0xFF9D8562);
		DrawMapHeaderPlate(screenWidth-edge, edge, screenWidth, screenHeight-edge, 0, 0xFF87765C);
		DrawMapHeaderPlate(0, screenHeight-edge, screenWidth, screenHeight, 0, 0xFF7D705A);
		float capLeft = (screenWidth-widthPx)*0.5;
		DrawMapHeaderPlate(capLeft, 0, capLeft+widthPx, heightPx+9, 6, 0xFF51483B);
		DrawMapHeaderPlate(capLeft+2, 0, capLeft+widthPx-2, heightPx+7, 5, 0xFFBFA781);
		DrawMapHeaderPlate(capLeft+6, 5, capLeft+widthPx-6, heightPx+4, 2, 0xFF292A25);
		m_KeyHandler.m_Tablet = this;
		float keyWidth = Math.Clamp(screenWidth*0.085, 52, 90);
		float keyHeight = Math.Clamp(screenHeight*0.07, 22, 38);
		float bankTop = screenHeight * 0.57;
		for (int side = 0; side < 2; side++)
		{
			float bankLeft = 0;
			if (side == 1) bankLeft = screenWidth-keyWidth-2*edge;
			DrawMapHeaderPlate(bankLeft,bankTop-edge,bankLeft+keyWidth+2*edge,bankTop+2*keyHeight+2*edge,edge,0xFFBFA781);
			float x = bankLeft+edge;
			float y2 = bankTop+keyHeight+edge;
			if (side == 0)
			{
				if (!AddMapKey(workspace,x,bankTop,keyWidth,keyHeight,"MapFn1","FN1 +")) return false;
				if (!AddMapKey(workspace,x,y2,keyWidth,keyHeight,"MapFn2","FN2 -")) return false;
			}
			else
			{
				if (!AddMapKey(workspace,x,bankTop,keyWidth,keyHeight,"MapFn5","Центр")) return false;
				if (!AddMapKey(workspace,x,y2,keyWidth,keyHeight,"MapFn6","Выход")) return false;
			}
		}
		m_MapHeader.SetDrawCommands(m_MapHeaderPaint);
		m_MapTitle = TextWidget.Cast(workspace.CreateWidgetInWorkspace(WidgetType.TextWidgetTypeID, left + inset, top + workspace.DPIUnscale(4),
			width - 2 * inset, workspace.DPIUnscale(titlePx + 5), flags, Color.FromRGBA(237, 243, 229, 255), 182));
		m_MapScale = TextWidget.Cast(workspace.CreateWidgetInWorkspace(WidgetType.TextWidgetTypeID, left + inset,
			top + workspace.DPIUnscale(titlePx + 8), width - 2 * inset, workspace.DPIUnscale(scalePx + 4),
			flags, Color.FromRGBA(208, 222, 200, 255), 182));
		if (!m_MapTitle || !m_MapScale) return false;
		m_MapTitle.SetText("RICON  /  ПОЛЕВАЯ КАРТА");
		m_MapTitle.SetExactFontSize(Math.Round(workspace.DPIUnscale(titlePx)));
		m_MapTitle.SetBold(true);
		m_MapScale.SetExactFontSize(Math.Round(workspace.DPIUnscale(scalePx)));
		return true;
	}

	protected bool AddMapKey(WorkspaceWidget space, float x, float y, float width, float height, string name, string caption)
	{
		DrawMapHeaderPlate(x,y,x+width,y+height,3,0xFFC9B86D);
		DrawMapHeaderPlate(x+1,y+1,x+width-1,y+height-1,2,0xFF2E302A);
		WidgetFlags flags = WidgetFlags.VISIBLE | WidgetFlags.BLEND;
		int left=space.DPIUnscale(x), top=space.DPIUnscale(y);
		int w=space.DPIUnscale(width), h=space.DPIUnscale(height);
		Widget key=space.CreateWidgetInWorkspace(WidgetType.ButtonWidgetTypeID,left,top,w,h,flags,Color.White,182);
		if (!key) return false;
		key.SetName(name);
		key.AddHandler(m_KeyHandler);
		m_MapKeys.Insert(key);
		TextWidget label=TextWidget.Cast(space.CreateWidgetInWorkspace(WidgetType.TextWidgetTypeID,left,top+space.DPIUnscale(3),w,h,
			flags | WidgetFlags.IGNORE_CURSOR | WidgetFlags.NOFOCUS,Color.FromRGBA(241,224,150,255),183));
		if (!label) return false;
		m_MapKeys.Insert(label);
		label.SetText(caption);
		label.SetExactFontSize(Math.Round(space.DPIUnscale(Math.Clamp(height*0.43,11,14))));
		return true;
	}

	bool UseMapKey(string name)
	{
		SCR_MapEntity mapEntity=SCR_MapEntity.GetMapInstance();
		if (!mapEntity || !mapEntity.IsOpen() || !m_MapActor || SCR_PlayerController.GetLocalControlledEntity()!=m_MapActor
			|| ForItem(GetOwner(),m_MapActor)!=this) return false;
		if (name=="MapFn5") { mapEntity.CenterMap(); return true; }
		if (name=="MapFn6")
		{
			SCR_MapGadgetComponent gadget=SCR_MapGadgetComponent.Cast(GetOwner().FindComponent(SCR_MapGadgetComponent));
			if (!gadget) return false;
			gadget.SetMapMode(false);
			return true;
		}
		float zoom=mapEntity.GetCurrentZoom();
		if (zoom<=0) return false;
		if (name=="MapFn1") zoom*=2.0;
		else if (name=="MapFn2") zoom*=0.5;
		else return false;
		mapEntity.SetZoom(Math.Clamp(zoom,mapEntity.GetMinZoom(),mapEntity.GetMaxZoom()),true);
		return true;
	}

	protected void DrawMapHeaderPlate(float left, float top, float right, float bottom, float corner, int color)
	{
		PolygonDrawCommand plate = new PolygonDrawCommand();
		plate.m_iColor = Color.FromIntSRGB(color).PackToInt();
		plate.m_Vertices = {left + corner, top, right - corner, top, right, top + corner, right, bottom - corner,
			right - corner, bottom, left + corner, bottom, left, bottom - corner, left, top + corner};
		m_MapHeaderPaint.Insert(plate);
	}

	protected void OnNativeMapClosed(MapConfiguration config) { RemoveMapHeader(); }

	protected void RemoveMapHeader()
	{
		SCR_MapEntity.GetOnMapClose().Remove(OnNativeMapClosed);
		if (GetGame()) GetGame().GetCallqueue().Remove(UpdateMapHeader);
		m_MapActor = null;
		foreach (Widget key : m_MapKeys)
			if (key) key.RemoveFromHierarchy();
		m_MapKeys.Clear();
		m_KeyHandler.m_Tablet=null;
		if (m_MapTitle) m_MapTitle.RemoveFromHierarchy();
		if (m_MapScale) m_MapScale.RemoveFromHierarchy();
		if (m_MapHeader) m_MapHeader.RemoveFromHierarchy();
		m_MapTitle = null;
		m_MapScale = null;
		m_MapHeader = null;
		m_MapHeaderPaint.Clear();
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame()) GetGame().GetCallqueue().Remove(OpenWhenHeld);
		if (m_MapActor || m_MapHeader) RemoveMapHeader();
		super.OnDelete(owner);
	}
}

class RICON_OpenFieldTabletAction : SCR_ScriptedUserAction
{
	override bool CanBeShownScript(IEntity user) { return RICON_FieldTabletComponent.ForItem(GetOwner(), user) != null; }
	override bool CanBePerformedScript(IEntity user) { return CanBeShownScript(user); }
	override bool HasLocalEffectOnlyScript() { return true; }

	override bool GetActionNameScript(out string outName)
	{
		outName = "Карта планшета";
		return true;
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (pOwnerEntity == GetOwner()) RICON_FieldTabletComponent.TryOpen(pOwnerEntity, pUserEntity);
	}
}

modded class SCR_InventoryMenuUI
{
	override void Action_Inspect()
	{
		SCR_InventorySlotUI slot = GetSelectedSlotUI();
		if (!slot) slot = GetCurrentlyFocusedSlot();
		InventoryItemComponent item;
		if (slot) item = slot.GetInventoryItemComponent();
		if (item && RICON_FieldTabletComponent.TryOpen(item.GetOwner(), SCR_PlayerController.GetLocalControlledEntity()))
		{
			Action_CloseInventory();
			return;
		}
		super.Action_Inspect();
	}
}
