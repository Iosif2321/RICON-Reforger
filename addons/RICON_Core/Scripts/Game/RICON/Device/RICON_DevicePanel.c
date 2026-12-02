modded enum ChimeraMenuPreset
{
	RICON_DeviceControls
}

// Local menu selection. Operations and readback belong to the requesting player's controller.
class RICON_DevicePanel
{
	protected static IEntity s_Target, s_User;
	protected static bool s_Infrastructure;
	protected static bool s_Atlas;
	protected static RICON_EquipmentMenu s_Menu;

	static void Open(IEntity target, IEntity user) { Show(target, user, false); }
	static void OpenInfrastructure(IEntity target, IEntity user) { Show(target, user, true); }
	static void OpenAtlas(IEntity target, IEntity user) { Show(target, user, true,true); }
	static bool IsAtlas() { return s_Atlas; }

	protected static void Show(IEntity target, IEntity user, bool infrastructure,bool atlas = false)
	{
		if (!target || !user || !GetGame() || !GetGame().GetWorkspace()) return;
		PlayerController controller = GetGame().GetPlayerController();
		if (!controller || controller.GetControlledEntity() != user) return;
		if (s_Menu) { if (s_Target == target && s_Infrastructure == infrastructure && s_Atlas == atlas) return; s_Menu.Close(); }
		s_Target = target; s_User = user; s_Infrastructure = infrastructure; s_Atlas = atlas;
		MenuBase opened = GetGame().GetMenuManager().OpenMenu(ChimeraMenuPreset.RICON_DeviceControls);
		if (!opened) { s_Target = null; s_User = null; }
	}

	static IEntity GetOpenTarget() { return s_Target; }
	static IEntity GetUser() { return s_User; }
	static bool IsInfrastructure() { return s_Infrastructure; }
	static Widget GetRootWidget()
	{
		if (!s_Menu) return null;
		return s_Menu.GetRootWidget();
	}
	static void Close() { if (s_Menu) s_Menu.Close(); }
	static void Activate(string name) { if (s_Menu) s_Menu.ActivateControl(name); }
	static void Attach(RICON_EquipmentMenu menu) { s_Menu = menu; }
	static void Detach(RICON_EquipmentMenu menu)
	{
		if (s_Menu != menu) return;
		s_Menu = null; s_Target = null; s_User = null;
	}
}

class RICON_DevicePanelClick : ScriptedWidgetEventHandler
{
	override bool OnClick(Widget w, int x, int y, int button)
	{
		if (button != 0 || !w) return false;
		RICON_DevicePanel.Activate(w.GetName());
		return true;
	}
}

class RICON_EquipmentMenu : ChimeraMenuBase
{
	protected const int INFRA_ROWS = 6;
	protected IEntity m_Target, m_User;
	protected SCR_PlayerController m_Actor;
	protected bool m_Infra, m_Pocket, m_Vehicle, m_Legacy, m_Waiting;
	protected int m_Request, m_Bank, m_Cell, m_Ordinal, m_Page, m_StaticPaintCount;
	protected float m_Elapsed, m_Scale = 1;
	protected Widget m_Face;
	protected CanvasWidget m_Surface;
	protected ref array<ref CanvasWidgetCommand> m_Paint = {};
	protected WorkspaceWidget m_Workspace;
	protected TextWidget m_Status, m_Title, m_Display, m_CellValue, m_Detail, m_Range;
	protected EditBoxWidget m_Frequency;
	protected ref RICON_DevicePanelRadioState m_Data;
	protected ref RICON_DevicePanelClick m_Click = new RICON_DevicePanelClick();
	protected ref array<int> m_Commands = {};
	protected ref array<string> m_Labels = {}, m_Arguments = {};
	protected ref array<string> m_Lines = {};

	override protected void OnMenuOpen()
	{
		super.OnMenuOpen();
		m_Target = RICON_DevicePanel.GetOpenTarget(); m_User = RICON_DevicePanel.GetUser();
		m_Infra = RICON_DevicePanel.IsInfrastructure();
		m_Workspace = GetGame().GetWorkspace();
		m_Actor = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		if (!m_Target || !m_User || !m_Workspace || !m_Actor) { Close(); return; }
		RICON_DevicePanel.Attach(this);
		m_Actor.RICON_OnDevicePanelRadio().Insert(OnRadio);
		m_Actor.RICON_OnDevicePanelInfrastructure().Insert(OnInfrastructure);
		BaseRadioComponent radio = RICON_GameRadioEquipment.ReadNativeRadio(m_Target);
		RICON_EGameRadioEquipment kind = RICON_GameRadioEquipment.ReadType(radio);
		m_Pocket = !m_Infra && kind == RICON_EGameRadioEquipment.POCKET;
		m_Vehicle = !m_Infra && kind == RICON_EGameRadioEquipment.VEHICLE;
		RICON_GameRadioEquipmentComponent equipment = RICON_GameRadioEquipmentComponent.Cast(m_Target.FindComponent(RICON_GameRadioEquipmentComponent));
		m_Legacy = !m_Infra && !m_Vehicle && equipment && !equipment.UsesModernUSPanel();
		int width = 538, height = 486;
		if (m_Pocket && m_Legacy) { width = 550; height = 550; }
		else if (m_Pocket) { width = 410; height = 742; }
		else if (m_Legacy) { width = 730; height = 510; }
		else if (m_Vehicle) { width = 730; height = 490; }
		if (m_Infra) { width = 800; height = 514; }
		float sx, sy;
		m_Workspace.GetScreenSize(sx, sy);
		if (sx > 0 && sy > 0) m_Scale = Math.Min(1.85, Math.Min(m_Workspace.DPIUnscale(sx)*0.87/width, m_Workspace.DPIUnscale(sy)*0.88/height));
		m_Face = m_Workspace.CreateWidget(WidgetType.FrameWidgetTypeID, WidgetFlags.VISIBLE, Color.White, 1, GetRootWidget());
		FrameSlot.SetAnchor(m_Face, 0.5, 0.5);
		FrameSlot.SetAlignment(m_Face, 0.5, 0.5);
		FrameSlot.SetPos(m_Face, 0, 0);
		FrameSlot.SetSize(m_Face, width * m_Scale, height * m_Scale);
		m_Surface = CanvasWidget.Cast(Make(WidgetType.CanvasWidgetTypeID,"Chassis",0,0,width,height,0xFFFFFFFF,0));
		Plate(0,0,width,height,14,0xFF171B16);
		Plate(4,3,width-8,height-9,12,0xFF66725A);
		Plate(7,7,width-14,height-16,9,0xFF414D3B);
		Plate(15,15,width-30,height-32,5,0xFF303A2F);
		Fastener(10,10); Fastener(width-17,10); Fastener(10,height-21); Fastener(width-17,height-21);
		string title = "RICON   /   SINCGARS   ·   MANPACK";
		if (m_Legacy) title = "RICON   /   AN/PRC-77";
		if (m_Pocket) title = "RICON   /   AN/PRC-152A";
		if (m_Pocket && m_Legacy) title = "RICON   /   AN/PRC-68";
		if (m_Vehicle) title = "RICON   /   SINCGARS   ·   VEHICULAR";
		if (!m_Infra && equipment && !equipment.PanelModel().IsEmpty()) title = "RICON   /   " + equipment.PanelModel();
		RICON_AtlasItemComponent atlas = RICON_AtlasItemComponent.Of(m_Target);
		if (!m_Infra && atlas && atlas.AtlasType()) title = atlas.AtlasType().m_Name;
		if (m_Infra)
		{
			title = "ПУЛЬТ СЕТЕВОГО УЗЛА";
			if (m_Target.FindComponent(RICON_RelayStationComponent)) title = "ПУЛЬТ РЕТРАНСЛЯТОРА";
			else if (m_Target.FindComponent(RICON_JammerComponent)) title = "ПУЛЬТ РЭП";
			else if (m_Target.FindComponent(RICON_SpectrumDfComponent)) title = "ПРИЁМНЫЙ ПОСТ";
			else if (m_Target.FindComponent(RICON_TelegraphTerminalComponent)) title = "ТЕЛЕГРАФНЫЙ ТЕРМИНАЛ";
			else if (m_Target.FindComponent(RICON_RadioModuleItemComponent)) title = "СМЕННЫЙ БЛОК";
		}
		if (RICON_DevicePanel.IsAtlas()) title = "АТЛАС ОБОРУДОВАНИЯ";
		m_Title = Label("Title", title, 28, 25, width-125, 30, 19, 0xFFE5E9D7);
		Button("Close", "Закрыть", width-104, 20, 80, 32);
		if (m_Infra) BuildTerminal(width);
		else BuildRadio(width, height);
		m_Status = Label("Status", "Запрос состояния…", 28, height-49, width-56, 35, 15, 0xFFD9D8AE);
		m_Surface.SetDrawCommands(m_Paint);
		GetGame().GetInputManager().AddActionListener("MenuBack", EActionTrigger.DOWN, Back);
		if (RICON_DevicePanel.IsAtlas()) SendInfra(RICON_EInfrastructurePanelCommand.ATLAS,"home");
		else Refresh();
	}

	protected Widget Make(WidgetType type, string name, int x, int y, int w, int h, int color, int order, bool interactive = false)
	{
		WidgetFlags flags = WidgetFlags.VISIBLE | WidgetFlags.BLEND;
		if (!interactive) flags |= WidgetFlags.IGNORE_CURSOR | WidgetFlags.NOFOCUS;
		Widget item = m_Workspace.CreateWidget(type, flags, Color.FromIntSRGB(color), order, m_Face);
		item.SetName(name);
		FrameSlot.SetPos(item, x * m_Scale, y * m_Scale);
		FrameSlot.SetSize(item, w * m_Scale, h * m_Scale);
		return item;
	}

	protected void Box(int x, int y, int w, int h, int color)
	{
		Plate(x,y,w,h,0,color);
	}

	protected void Fastener(int x, int y)
	{
		Plate(x,y,8,8,2,0xFF1F251C);
		Box(x+2,y+4,4,1,0xFF879180);
	}

	protected void Plate(int x, int y, int w, int h, int cut, int color)
	{
		float px=m_Workspace.DPIScale(m_Scale);
		float left=x*px, top=y*px, right=(x+w)*px, bottom=(y+h)*px;
		PolygonDrawCommand fill = new PolygonDrawCommand();
		fill.m_iColor = Color.FromIntSRGB(color).PackToInt();
		float corner = cut*px;
		if (cut>0)
			fill.m_Vertices = {left+corner,top,right-corner,top,right,top+corner,right,bottom-corner,right-corner,bottom,left+corner,bottom,left,bottom-corner,left,top+corner};
		else fill.m_Vertices = {left,top,right,top,right,bottom,left,bottom};
		m_Paint.Insert(fill);
	}

	protected TextWidget Label(string name, string value, int x, int y, int w, int h, int size, int color)
	{
		TextWidget label = TextWidget.Cast(Make(WidgetType.TextWidgetTypeID,name,x,y,w,h,color,4));
		label.SetExactFontSize(Math.Max(12, Math.Round(size * m_Scale))); label.SetText(value);
		return label;
	}

	protected void Button(string name, string title, int x, int y, int w, int h)
	{
		if (!name.StartsWith("Cmd")) KeyCap(x,y,w,h);
		Widget key = Make(WidgetType.ButtonWidgetTypeID,name,x,y,w,h,0xFF596052,3,true);
		key.AddHandler(m_Click);
		Label(name+"Label",title,x+3,y+(h-21)/2,w-6,24,16,0xFFF1F2DD);
	}

	protected void KeyCap(int x,int y,int w,int h)
	{
		Plate(x,y,w,h,4,0xFF181D18);
		Plate(x+1,y+1,w-2,h-5,3,0xFF77816C);
		Plate(x+2,y+3,w-4,h-7,2,0xFF485342);
	}

	// Panel coordinates are in the same face-space as the native hit targets.
	protected void RadioDisc(int x, int y, int radius, int color)
	{
		float px = m_Workspace.DPIScale(m_Scale);
		PolygonDrawCommand disc = new PolygonDrawCommand();
		disc.m_iColor = Color.FromIntSRGB(color).PackToInt();
		disc.m_Vertices = {};
		for (int side = 0; side < 24; side++)
		{
			float angle = 2.0 * Math.PI * side / 24.0;
			disc.m_Vertices.Insert(px * (x + radius * Math.Cos(angle)));
			disc.m_Vertices.Insert(px * (y + radius * Math.Sin(angle)));
		}
		m_Paint.Insert(disc);
	}

	// Different connector faces distinguish an RF socket from a capped accessory port.
	protected void RadioSocket(int x, int y, int r, bool rf)
	{
		Plate(x-r-5,y-r-5,2*r+10,2*r+10,8,0xFF333B2D);
		RadioDisc(x,y,r,0xFF939582);
		RadioDisc(x,y,r-3,0xFF454C42);
		RadioDisc(x,y,r-6,0xFF171D18);
		if (rf)
		{
			RadioDisc(x,y,r-9,0xFFBCC1A9);
			RadioDisc(x,y,4,0xFF685233);
		}
		else
		{
			RadioDisc(x,y,r-9,0xFF3B4439);
			Box(x-r+10,y-2,2*r-20,4,0xFF606657);
		}
	}

	protected void RadioKnob(int x, int y, int r)
	{
		RadioDisc(x,y+2,r+2,0xFF171D18);
		RadioDisc(x,y,r,0xFF606B53);
		RadioDisc(x,y,r-4,0xFF31382C);
		// Ribs on the moulded grip. The live setting is shown by the native readback.
		for (int k=0; k<12; k++)
		{
			float a=2.0*Math.PI*k/12.0;
			Box(x+Math.Round((r-4)*Math.Cos(a))-1,y+Math.Round((r-4)*Math.Sin(a))-1,3,3,0xFF7B816B);
		}
		RadioDisc(x,y,r-8,0xFF414B39);
	}

	protected void RadioLegend(string caption, int x, int y, int width)
	{
		Label("Legend",caption,x,y,width,21,14,0xFFEAEDCA);
	}

	protected void RadioDialTarget(string name, int x, int y, int w, int h)
	{
		Widget dial = Make(WidgetType.ButtonWidgetTypeID,name,x,y,w,h,0x00FFFFFF,3,true);
		dial.AddHandler(m_Click);
	}

	protected void AdvanceFrequencyEntry(bool coarse)
	{
		if (!m_Data.m_bWritable || m_Data.m_iStepKHz<=0) return;
		// These tuning drums edit the pending frequency on the host's actual native grid.
		int step=m_Data.m_iStepKHz;
		int slots=(m_Data.m_iMaxKHz-m_Data.m_iMinKHz)/step+1;
		if (slots<=0) return;
		int value=m_Frequency.GetText().ToInt();
		if (m_Frequency.GetText().IsEmpty()) value=m_Data.m_iTunedKHz;
		value=Math.Clamp(value,m_Data.m_iMinKHz,m_Data.m_iMaxKHz);
		int pos=(value-m_Data.m_iMinKHz)/step;
		int advance=1;
		if (coarse) advance=Math.Max(1,Math.Round(1000.0/step));
		int next=m_Data.m_iMinKHz+((pos+advance)%slots)*step;
		m_Frequency.SetText(next.ToString());
	}

	protected void RadioInput(int x,int y,int width)
	{
		Box(x-2,y-2,width+4,36,0xFF718068);
		Box(x,y,width,32,0xFF121B16);
		m_Frequency=EditBoxWidget.Cast(Make(WidgetType.EditBoxWidgetTypeID,"Frequency",x+2,y+1,width-4,30,0xFFE3E6C2,3,true));
	}

	protected void RadioKeys(int x,int y,int keyW,int keyH,int gap)
	{
		array<string> digits={"1","2","3","4","5","6","7","8","9","CLR","0","<"};
		for (int i=0; i<digits.Count(); i++)
			Button("Key"+i.ToString(),digits[i],x+(i%3)*(keyW+gap),y+(i/3)*(keyH+gap),keyW,keyH);
	}

	protected void BuildAnalogFace(int width,int height)
	{
		// These radios predate front-panel digital memory. The editor below the receiver is a RICON accessory.
		int baseY=239;
		if (m_Pocket) baseY=271;
		Plate(28,59,width-56,baseY-66,12,0xFF171D16);
		Plate(32,63,width-64,baseY-77,9,0xFF596549);
		if (m_Pocket)
		{
			RadioLegend("ANT",46,73,64); RadioLegend("CHAN +",158,73,77);
			RadioLegend("VOL",280,73,77); RadioLegend("AUDIO",411,73,72);
			RadioSocket(79,123,21,true); RadioKnob(196,123,22);
			RadioDialTarget("DialChannel",169,98,54,51);
			RadioKnob(318,123,20); RadioSocket(448,123,21,false);
			Plate(74,161,401,76,6,0xFF46523C);
			for (int row=0;row<5;row++)
			{
				for (int col=0;col<3;col++)
					Plate(132+col*69,175+row*10,58,5,2,0xFF222C21);
			}
			// No frequency display on the original PRC-68. This readback lives on the service panel.
			m_Display=Label("Tuned","— МГц",width-174,baseY+5,134,30,20,0xFFE7EBCA);
		}
		else
		{
			// PRC-77 receiver top: guard handles, antenna base, mechanical tuning window and AUDIO connectors.
			Plate(41,83,14,125,5,0xFF3A4733); Plate(width-55,83,14,125,5,0xFF3A4733);
			RadioLegend("ANT",90,70,80); RadioSocket(130,129,25,true);
			RadioLegend("MC +",225,83,74); RadioKnob(261,145,25);
			RadioDialTarget("DialMC",233,117,56,56);
			Plate(305,113,120,52,6,0xFF354030);
			Box(311,118,108,40,0xFF171C17);
			m_Display=Label("Tuned","— МГц",312,122,106,32,20,0xFFE4DFBF);
			RadioLegend("KC +",433,83,72); RadioKnob(469,145,25);
			RadioDialTarget("DialKC",441,117,56,56);
			RadioLegend("AUDIO",543,70,105); RadioSocket(569,125,19,false); RadioSocket(623,125,19,false);
		}
		Plate(25,baseY,width-50,height-60-baseY,6,0xFF192722);
		RadioLegend("RICON   /   ПАМЯТЬ РАЦИИ",39,baseY+10,236);
		m_CellValue=Label("CellValue","",39,baseY+42,width-78,23,17,0xFFCDD9C7);
		int w=(width-94)/3;
		Button("BankNext","Банк  +",39,baseY+72,w,33);
		Button("CellNext","Канал  +",47+w,baseY+72,w,33);
		Button("SlotNext","Тракт  +",55+2*w,baseY+72,w,33);
		m_Detail=Label("Saved","Память —",39,baseY+113,width-78,23,16,0xFFD0D9C8);
		RadioInput(40,baseY+144,w);
		Button("Select","Выбрать",47+w,baseY+143,w,36);
		Button("Program","Записать",55+2*w,baseY+143,w,36);
		m_Range=Label("AllowedRange","",39,baseY+183,width-78,25,14,0xFFBCC9B5);
	}

	protected void BuildHandheldFace()
	{
		// Falcon III handheld proportions. The silhouette includes the antenna base and rotary control.
		Plate(63,73,37,61,7,0xFF20271E);
		Plate(68,59,25,38,3,0xFF333B30);
		Plate(158,76,48,45,7,0xFF282E25);
		for (int rib=0;rib<5;rib++) Box(163+rib*8,81,3,25,0xFF535C4A);
		RadioDialTarget("DialChannel",156,72,52,40);
		Plate(263,74,45,48,6,0xFF3D4638);
		Plate(48,111,312,394,14,0xFF20291F);
		Plate(52,114,304,387,10,0xFF536048);
		Plate(45,166,11,62,3,0xFF252D24);
		for (int row=0;row<5;row++)
		{
			for (int col=0;col<4;col++) Plate(116+col*45,137+row*11,35,6,2,0xFF1C261B);
		}
		Plate(69,208,270,96,6,0xFF293426);
		Box(75,214,258,84,0xFFADB378);
		m_CellValue=Label("CellValue","",78,217,252,24,15,0xFF273424);
		m_Display=Label("Tuned","— МГц",78,245,252,44,31,0xFF1A2A1A);
		Plate(68,318,272,171,7,0xFF394335);
		RadioKeys(78,328,56,32,6);
		Button("CellNext","CH +",265,328,61,32);
		Button("BankNext","BANK",265,366,61,32);
		Button("Select","ENT",265,404,61,32);
		Button("Program","STO",265,442,61,32);
		Plate(51,499,305,57,7,0xFF3D4936);
		Box(54,504,299,4,0xFF273024);
		RICON_RadioRackComponent rack = RICON_RadioRackComponent.Cast(m_Target.FindComponent(RICON_RadioRackComponent));
		if ((rack && rack.HasTerminalPanel()) || RICON_AtlasItemComponent.Of(m_Target)) Button("Equipment", "Оснастка", 91,517,229,32);
		else RadioLegend("RICON   /   MULTIBAND",91,523,229);
		Plate(24,570,362,113,6,0xFF1B2822);
		m_Detail=Label("Saved","",36,580,225,22,15,0xFFD3DDC9);
		Button("SlotNext","Тракт  +",278,579,87,32);
		RadioLegend("кГц",33,611,39);
		RadioInput(77,608,183);
		m_Range=Label("AllowedRange","",40,650,330,23,14,0xFFBCC9B5);
	}

	protected void BuildAsipFace(int width,int height)
	{
		int x=31, faceWidth=width-62;
		if (m_Vehicle)
		{
			// The mounted set retains the receiver controls inside a separate rack with side rails.
			Plate(20,64,width-40,293,7,0xFF20271F);
			Plate(24,69,width-48,281,5,0xFF69725B);
			for (int fin=0;fin<8;fin++)
			{
				Box(34,83+fin*32,36,5,0xFF384232);
				Box(width-70,83+fin*32,36,5,0xFF384232);
			}
			x=85; faceWidth=width-170;
		}
		Plate(x,69,faceWidth,275,10,0xFF252C23);
		Plate(x+4,73,faceWidth-8,265,7,0xFF566149);
		Plate(x+12,79,16,249,5,0xFF303A2B);
		Plate(x+faceWidth-28,79,16,249,5,0xFF303A2B);
		int center=x+faceWidth/2;
		RadioLegend("ANT",x+38,87,73);
		RadioSocket(x+75,149,23,true);
		RadioLegend("FCTN",x+38,216,75);
		RadioKnob(x+75,279,32);
		RadioLegend("AUD / FILL",x+faceWidth-135,87,102);
		RadioSocket(x+faceWidth-83,149,24,false);
		RadioLegend("AUD / DATA",x+faceWidth-135,216,102);
		RadioSocket(x+faceWidth-83,279,24,false);
		RadioLegend("PWR    MODE    CHAN",center-110,82,220);
		Plate(center-115,107,230,80,7,0xFF262E24);
		Box(center-109,113,218,68,0xFFA5AC78);
		m_CellValue=Label("CellValue","",center-105,114,210,22,14,0xFF293420);
		m_Display=Label("Tuned","— МГц",center-105,139,210,36,26,0xFF1E291A);
		Plate(center-115,194,230,135,6,0xFF35402F);
		RadioKeys(center-107,202,46,25,6);
		Button("CellNext","CH +",center+52,202,54,25);
		Button("BankNext","BANK",center+52,233,54,25);
		Button("Select","ENT",center+52,264,54,25);
		Button("Program","STO",center+52,295,54,25);
		Plate(28,363,width-56,69,5,0xFF1B2822);
		m_Detail=Label("Saved","",39,368,150,25,15,0xFFCED8C3);
		RadioLegend("кГц",192,372,32);
		RadioInput(229,370,122);
		Button("SlotNext","Тракт  +",width-162,369,110,34);
		m_Range=Label("AllowedRange","",40,403,width-80,22,14,0xFFBBC9B7);
	}

	protected void BuildRadio(int width, int height)
	{
		if (m_Legacy) BuildAnalogFace(width,height);
		else if (m_Pocket) BuildHandheldFace();
		else BuildAsipFace(width,height);
		if ((m_Legacy || !m_Pocket) && RICON_AtlasItemComponent.Of(m_Target)) Button("Equipment","Оснастка",width-218,20,104,32);
		SetKey("Program",false);
		SetKey("Select",false);
	}

	// The service display is an RICON readout. The front panels supply only visual conventions.
	protected const int FACE_RELAY = 1, FACE_ANALYZER = 2, FACE_MODEM = 3, FACE_SERVICE = 4, FACE_PACKET = 5;
	protected int m_TerminalFace;
	protected ItemPreviewWidget m_AtlasPreview;
	protected ItemPreviewManagerEntity m_AtlasPreviewManager;
	protected bool m_AtlasTree;
	protected ref array<TextWidget> m_AtlasTreeLabels = {};

	protected int TerminalFaceFor(IEntity device)
	{
		if (device.FindComponent(RICON_RelayStationComponent)) return FACE_RELAY;
		if (device.FindComponent(RICON_JammerComponent)) return FACE_SERVICE;
		if (device.FindComponent(RICON_SpectrumDfComponent)) return FACE_ANALYZER;
		if (device.FindComponent(RICON_TelegraphTerminalComponent)) return FACE_MODEM;
		return FACE_PACKET;
	}

	protected void BuildTerminal(int width)
	{
		m_TerminalFace = TerminalFaceFor(m_Target);
		int screenX = 38, screenY = 155, screenWidth = width-76, screenHeight = 139;
		int ink = 0xFFC4D7CB;

		if (RICON_DevicePanel.IsAtlas())
		{
			Plate(26,65,width-52,235,5,0xFF1E302F);
			Plate(36,75,231,214,3,0xFF52625C);
			screenX = 284; screenY = 82; screenWidth = width-333; screenHeight = 204;
			ChimeraWorld world = ChimeraWorld.CastFrom(GetGame().GetWorld());
			if (world) m_AtlasPreviewManager = world.GetItemPreviewManager();
			m_AtlasPreview = ItemPreviewWidget.Cast(Make(GameWidgetType.ItemPreviewWidgetTypeID,"AtlasModel",41,81,219,196,0xFFFFFFFF,4));
			for (int row = 0; row < INFRA_ROWS; row++)
				m_AtlasTreeLabels.Insert(Label("Branch"+row.ToString(),"",48,85+31*row,170,25,16,0xFFE6EBE1));
		}
		else if (m_TerminalFace == FACE_ANALYZER)
		{
			// HP 8590-series: CRT to the left, associated front-panel keys to the right.
			Plate(19,63,width-38,333,10,0xFF444A48);
			Plate(22,66,width-44,327,8,0xFFB8B8A6);
			Plate(33,80,418,295,12,0xFF535954);
			Plate(40,86,404,281,14,0xFF242E29);
			Plate(47,93,390,267,18,0xFF101D19);
			screenX=58; screenY=107; screenWidth=368; screenHeight=238; ink=0xFFCAEDAF;
			Box(465,85,2,284,0xFF868B7F);
		}
		else
		{
			TerminalEquipmentStrip(width);
			// Distinct operator display below the serviceable hardware.
			Plate(27,139,width-54,165,5,0xFF161B1C);
			Plate(30,142,width-60,159,3,0xFF202C2B);
			if (m_TerminalFace == FACE_MODEM)
			{
				Box(34,146,width-68,151,0xFF201F17);
				ink = 0xFFE2CC91;
			}
		}
		m_Display = Label("DeviceInfo","",screenX,screenY,screenWidth,screenHeight,19,ink);
		m_Display.SetTextWrapping(true);

		for (int i=0; i<INFRA_ROWS; i++)
		{
			int x,y,w,h;
			TerminalKeyRect(i,x,y,w,h);
			string id = "Cmd"+i.ToString();
			Widget key = Make(WidgetType.ButtonWidgetTypeID,id,x,y,w,h,0xFF596052,3,true);
			key.AddHandler(m_Click);
			TextWidget caption = Label(id+"Label","",x+7,y+3,w-14,h-5,16,0xFFF1F2DD);
			caption.SetTextWrapping(true);
		}
		Button("Previous","Назад",28,405,110,38);
		Button("Next","Далее",146,405,110,38);
		Button("Refresh","Обновить",width-159,405,131,38);
		m_StaticPaintCount=m_Paint.Count();
		PaintCommands();
	}

	protected void TerminalEquipmentStrip(int width)
	{
		// AN/TRC-170 shelter racking and ACU-T plug-in cards; TTC-56 entry-panel weather lip.
		if (m_TerminalFace == FACE_RELAY || m_TerminalFace == FACE_SERVICE)
		{
			Plate(23,64,width-46,68,4,0xFF141A16);
			Box(25,66,width-50,6,0xFF889080);
			int faceColor=0xFF59624F;
			if (m_TerminalFace == FACE_SERVICE) faceColor=0xFF5D6261;
			Box(31,75,258,50,faceColor);
			string legend="RADIO RELAY";
			if (m_TerminalFace == FACE_SERVICE) legend="SERVICE  /  CONTROL";
			Label("FaceLegend",legend,42,87,238,28,18,0xFFE8E8D7);
			for (int card=0; card<5; card++)
			{
				int cx=296+card*90;
				Box(cx,75,86,50,faceColor);
				Fastener(cx+3,78);
				Box(cx+20,87,48,9,0xFF242923);
				Box(cx+20,88,48,2,0xFFA3AA97);
				Box(cx+25,103,38,9,0xFF363D34);
			}
			return;
		}
		// Two slim front sections: a packet/TNC modem (KAM XL) or modular network I/O (PacStar).
		Plate(23,65,width-46,68,6,0xFF151819);
		Plate(26,68,width-52,60,4,0xFF353D3E);
		Fastener(31,76); Fastener(width-39,111);
		if (m_TerminalFace == FACE_MODEM)
		{
			Label("FaceLegend","DATA MODEM",52,84,226,28,20,0xFFE9E5D6);
			Box(301,78,418,40,0xFF252827);
			for (int vent=0; vent<22; vent++)
				Box(316+vent*18,87,8,21,0xFF131716);
			return;
		}
		string panelName="NETWORK I/O";
		if (m_Target.FindComponent(RICON_RadioModuleItemComponent)) panelName="INTERFACE MODULE";
		else if (m_Target.FindComponent(RICON_MeshNodeComponent) && !m_Target.FindComponent(RICON_WiredPanelAnchorComponent)) panelName="PACKET RADIO";
		Label("FaceLegend",panelName,50,86,272,26,19,0xFFE1E5DC);
		// Passive module divider and cooling fins. Port state and names are supplied by Describe.
		Box(332,76,2,45,0xFF101716);
		for (int fin=0; fin<13; fin++) Box(357+fin*27,83,6,32,0xFF151A19);
	}

	protected void TerminalKeyRect(int i, out int x, out int y, out int w, out int h)
	{
		if (m_TerminalFace == FACE_ANALYZER)
		{
			x=479; y=76+i*52; w=282; h=46;
			return;
		}
		x=29+(i%3)*250; y=311+(i/3)*44; w=242; h=40;
	}

	protected void PaintCommands()
	{
		m_Paint.Resize(m_StaticPaintCount);
		// Show port apertures only for actual named ports on the current page.
		int physicalPorts;
		for (int i=0; i<INFRA_ROWS; i++)
		{
			int idx = m_Page*INFRA_ROWS+i;
			string id = "Cmd"+i.ToString();
			bool available = idx < m_Labels.Count();
			GetRootWidget().FindAnyWidget(id).SetVisible(available);
			TextWidget label = TextWidget.Cast(GetRootWidget().FindAnyWidget(id+"Label"));
			label.SetVisible(available);
			if (!available) continue;
			label.SetText(m_Labels[idx]);
			int x,y,w,h;
			TerminalKeyRect(i,x,y,w,h);
			KeyCap(x,y,w,h);
			if (m_TerminalFace == FACE_PACKET && idx < m_Commands.Count()
				&& m_Commands[idx] == RICON_EInfrastructurePanelCommand.WIRE_PORT_POWER)
			{
				int socketX=351+physicalPorts*64;
				Plate(socketX,77,60,43,3,0xFF777D78);
				Plate(socketX+3,80,54,37,2,0xFF252A29);
				Box(socketX+9,87,42,21,0xFF101410);
				physicalPorts++;
			}
		}
		SetKey("Previous",m_Page>0);
		SetKey("Next",(m_Page+1)*INFRA_ROWS<Math.Max(m_Labels.Count(),m_Lines.Count()));
		string display;
		for (int line = m_Page*INFRA_ROWS; line < Math.Min((m_Page+1)*INFRA_ROWS,m_Lines.Count()); line++)
			display += m_Lines[line] + "\n";
		m_Display.SetText(display);
		if (RICON_DevicePanel.IsAtlas())
		{
			if (m_AtlasPreview) m_AtlasPreview.SetVisible(!m_AtlasTree);
			for (int row = 0; row < m_AtlasTreeLabels.Count(); row++)
			{
				int idx = m_Page*INFRA_ROWS+row;
				TextWidget tag = m_AtlasTreeLabels[row];
				tag.SetVisible(m_AtlasTree && idx<m_Lines.Count());
				if (!m_AtlasTree || idx>=m_Lines.Count()) continue;
				string line = m_Lines[idx], socket = "Корпус";
				int depth;
				while (line.StartsWith("   ")) { depth++; line = line.Substring(3,line.Length()-3); }
				if (idx>0 && idx<m_Labels.Count())
				{
					socket=m_Labels[idx];
					int cut=socket.IndexOf(" · ");
					if (cut>0) socket=socket.Substring(0,cut);
				}
				int x=49+Math.Min(depth+1,7)*13, y=85+31*row;
				if (idx==0) x=49;
				else { Box(x-10,y-12,2,25,0xFFBACDA7); Box(x-10,y+12,11,2,0xFFBACDA7); }
				Plate(x,y,Math.Min(120,248-x),25,3,0xFF263B38);
				FrameSlot.SetPos(tag,x*m_Scale,y*m_Scale);
				FrameSlot.SetSize(tag,Math.Min(120,248-x)*m_Scale,25*m_Scale);
				tag.SetText(socket);
			}
		}
		m_Surface.SetDrawCommands(m_Paint);
	}

	protected void SetKey(string name, bool enabled)
	{
		Widget w=GetRootWidget().FindAnyWidget(name);
		if (!w) return;
		w.SetEnabled(enabled);
		Widget caption=GetRootWidget().FindAnyWidget(name+"Label");
		if (caption) { if (enabled) caption.SetOpacity(1); else caption.SetOpacity(0.4); }
	}

	protected void Refresh()
	{
		if (RICON_DevicePanel.IsAtlas()) SendInfra(RICON_EInfrastructurePanelCommand.ATLAS,"show");
		else if (m_Infra) SendInfra(0,"");
		else SendRadio(RICON_EDevicePanelRadioOperation.READ);
	}

	protected void BeginWait()
	{
		m_Waiting=true; m_Elapsed=0;
		m_Status.SetText("Запрос состояния…");
	}

	protected void SendRadio(int command, int frequency = 0)
	{
		BeginWait();
		int rev;
		if (m_Data) rev=m_Data.m_iRevision;
		m_Request=m_Actor.RICON_RequestDevicePanelRadio(m_Target,m_Ordinal,m_Bank,m_Cell,command,rev,frequency);
		if (m_Request<=0) { m_Waiting=false; m_Status.SetText("Рация недоступна"); }
	}

	protected void SendInfra(int command, string argument)
	{
		BeginWait();
		if (!m_Actor.RICON_RequestDevicePanelInfrastructure(m_Target,m_User,command,argument))
		{ m_Waiting=false; m_Status.SetText("Оборудование недоступно"); }
	}

	protected void OnInfrastructure(IEntity device, string result, array<string> lines, array<int> commands, array<string> labels, array<string> arguments)
	{
		if (!m_Infra || device!=m_Target) return;
		m_Waiting=false;
		m_Commands.Copy(commands); m_Labels.Copy(labels); m_Arguments.Copy(arguments);
		m_Lines.Copy(lines);
		m_AtlasTree = RICON_DevicePanel.IsAtlas() && !m_Lines.IsEmpty() && m_Lines[0]=="@tree";
		if (!m_AtlasTree && RICON_DevicePanel.IsAtlas() && m_AtlasPreviewManager && m_AtlasPreview && !m_Lines.IsEmpty())
		{
			array<string> steps = {};
			m_Lines[0].Split("/",steps,true);
			RICON_AtlasItemComponent shown = RICON_AtlasItemComponent.Of(m_Target);
			foreach (string step : steps)
			{
				if (!shown) break;
				shown = shown.Child(step);
			}
			if (shown) m_AtlasPreviewManager.SetPreviewItem(m_AtlasPreview,shown.GetOwner(),null,true);
		}
		if (RICON_DevicePanel.IsAtlas() && !m_Lines.IsEmpty()) m_Lines.RemoveOrdered(0);
		if (m_Page*INFRA_ROWS>=Math.Max(labels.Count(),lines.Count())) m_Page=0;
		m_Status.SetText(result);
		PaintCommands();
	}

	protected void OnRadio(RICON_DevicePanelRadioState state)
	{
		if (m_Infra || !state || state.m_iRequestId!=m_Request) return;
		m_Waiting=false; m_Data=state;
		m_CellValue.SetText(string.Format("Банк %1    Канал %2    Тракт %3",m_Bank+1,m_Cell+1,m_Ordinal+1));
		if (state.m_iTunedKHz>0) m_Display.SetTextFormat("%1 МГц",state.m_iTunedKHz * 0.001);
		else m_Display.SetText("—  МГц");
		if (state.m_iFrequencyKHz>0) m_Detail.SetTextFormat("Память   %1 кГц", state.m_iFrequencyKHz);
		else m_Detail.SetText("Память   —");
		SetKey("Select",state.m_bSelectable);
		m_Frequency.SetEnabled(state.m_bWritable);
		if (state.m_iStepKHz>0 && state.m_bWritable)
			m_Range.SetTextFormat("%1–%2 кГц  ·  шаг %3 кГц",state.m_iMinKHz,state.m_iMaxKHz,state.m_iStepKHz);
		else if (state.m_bCellValid) m_Range.SetText("Ячейка только для чтения");
		else m_Range.SetText("");
		SetKey("Program",state.m_bWritable);
		SetKey("BankNext",state.m_iBanks>1);
		SetKey("CellNext",state.m_iChannelsPerBank>1);
		SetKey("SlotNext",state.m_iTransceivers>1);
		if (state.m_eResult==RICON_EDevicePanelRadioResult.OK)
		{
			if (state.m_bPowered) m_Status.SetText("Питание включено");
			else m_Status.SetText("Питание выключено");
		}
		else if (state.m_eResult==RICON_EDevicePanelRadioResult.DENIED) m_Status.SetText("Нет доступа к этой рации");
		else if (state.m_eResult==RICON_EDevicePanelRadioResult.UNAVAILABLE) m_Status.SetText("Программирование памяти недоступно");
		else if (state.m_eResult==RICON_EDevicePanelRadioResult.STALE) m_Status.SetText("Настройки изменились. Повторите операцию");
		else m_Status.SetText("Частота или операция отклонена");
	}

	void ActivateControl(string name)
	{
		if (name=="Close") { Close(); return; }
		if (!m_Target || !m_User || m_Waiting) return;
		if (!m_Infra && name == "Equipment")
		{
			RICON_RadioRackComponent rack = RICON_RadioRackComponent.Cast(m_Target.FindComponent(RICON_RadioRackComponent));
			if (rack && rack.HasTerminalPanel()) RICON_DevicePanel.OpenInfrastructure(m_Target, m_User);
			else RICON_DevicePanel.OpenAtlas(m_Target,m_User);
			return;
		}
		if (name=="Refresh") { Refresh(); return; }
		if (m_Infra)
		{
			if (name=="Next" && (m_Page+1)*INFRA_ROWS<Math.Max(m_Commands.Count(),m_Lines.Count())) m_Page++;
			else if (name=="Previous" && m_Page>0) m_Page--;
			else if (name.StartsWith("Cmd"))
			{
				int idx=m_Page*INFRA_ROWS+name.Substring(3,name.Length()-3).ToInt();
				if (idx>=0 && idx<m_Commands.Count() && idx<m_Arguments.Count())
				{
					if (m_Commands[idx] == RICON_EInfrastructurePanelCommand.ATLAS)
					{
						if (!RICON_DevicePanel.IsAtlas()) { RICON_DevicePanel.OpenAtlas(m_Target,m_User); return; }
						m_Page = 0;
					}
					SendInfra(m_Commands[idx],m_Arguments[idx]);
				}
				return;
			}
			PaintCommands(); return;
		}
		if (!m_Data) { Refresh(); return; }
		if (name=="DialChannel") name="CellNext";
		if (name=="DialMC" || name=="DialKC")
		{
			AdvanceFrequencyEntry(name=="DialMC");
			return;
		}
		if (name.StartsWith("Key") && m_Data.m_bWritable)
		{
			int index = name.Substring(3,name.Length()-3).ToInt();
			string value = m_Frequency.GetText();
			if (index == 9) m_Frequency.SetText("");
			else if (index == 11 && value.Length() > 0) m_Frequency.SetText(value.Substring(0,value.Length()-1));
			else if (index >= 0 && index < 11 && value.Length()<8)
			{
				if (index==10) m_Frequency.SetText(value+"0");
				else m_Frequency.SetText(value+(index+1).ToString());
			}
			return;
		}
		if (name=="BankNext" && m_Data.m_iBanks>0) m_Bank=(m_Bank+1)%m_Data.m_iBanks;
		else if (name=="CellNext" && m_Data.m_iChannelsPerBank>0) m_Cell=(m_Cell+1)%m_Data.m_iChannelsPerBank;
		else if (name=="SlotNext" && m_Data.m_iTransceivers>0) m_Ordinal=(m_Ordinal+1)%m_Data.m_iTransceivers;
		else if (name=="Select" && m_Data.m_iFrequencyKHz>0) { SendRadio(RICON_EDevicePanelRadioOperation.SELECT); return; }
		else if (name=="Program" && m_Data.m_bWritable)
		{
			string digits=m_Frequency.GetText();
			if (digits.IsEmpty() || digits.Length()>8 || digits.ToInt().ToString()!=digits || digits.ToInt()<=0)
			{ m_Status.SetText("Введите частоту целым числом в кГц"); return; }
			SendRadio(RICON_EDevicePanelRadioOperation.PROGRAM,digits.ToInt()); return;
		}
		else return;
		Refresh();
	}

	protected void Back() { Close(); }

	override protected void OnMenuUpdate(float tDelta)
	{
		super.OnMenuUpdate(tDelta);
		if (!m_Target || m_Target.IsDeleted() || !m_User || !m_Actor || m_Actor.GetControlledEntity()!=m_User) { Close(); return; }
		m_Elapsed+=tDelta;
		if (m_Waiting && m_Elapsed>3)
		{ m_Waiting=false; m_Status.SetText("Нет ответа. Повторите запрос"); }
		if (!m_Waiting && m_Elapsed>4) Refresh();
	}

	override protected void OnMenuClose()
	{
		m_AtlasPreviewManager = null;
		if (m_Actor)
		{
			m_Actor.RICON_OnDevicePanelRadio().Remove(OnRadio);
			m_Actor.RICON_OnDevicePanelInfrastructure().Remove(OnInfrastructure);
		}
		GetGame().GetInputManager().RemoveActionListener("MenuBack",EActionTrigger.DOWN,Back);
		RICON_DevicePanel.Detach(this);
		super.OnMenuClose();
	}
}
