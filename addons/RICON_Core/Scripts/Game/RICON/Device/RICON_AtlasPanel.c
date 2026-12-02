//! One navigation cursor per requesting player. Every mutation is re-offered against live server entities.
class RICON_AtlasView
{
	RICON_AtlasItemComponent m_Root, m_Node;
	IEntity m_User;
	string m_Group, m_Key;
	protected bool m_Tree;
	protected ref array<RICON_AtlasItemComponent> m_Parents = {};
	protected ref array<string> m_Keys = {};

	void Open(RICON_AtlasItemComponent root,IEntity actor)
	{
		m_Root = root; m_Node = root; m_User = actor;
		m_Group = ""; m_Key = ""; m_Tree = false; m_Parents.Clear(); m_Keys.Clear();
	}

	bool Active(IEntity target,IEntity actor)
	{
		return m_Root && m_Root.GetOwner() == target && m_User == actor;
	}

	protected bool NearBench()
	{
		IEntity bench = m_User.GetWorld().FindEntityByName("RICON_AtlasBench");
		RICON_AtlasItemComponent item = RICON_AtlasItemComponent.Of(bench);
		return item && item.m_sType == "bench" && RICON_InfrastructurePanel.CanInteract(bench,m_User);
	}

	protected void Choice(array<int> commands,array<string> labels,array<string> arguments,string action,string label,string param = "")
	{
		string token = action+"|"+param+"|"+m_Node.Witness(m_Key)+"|"+m_Key+"|"+m_Group;
		RICON_InfrastructurePanel.AddCommand(commands,labels,arguments,RICON_EInfrastructurePanelCommand.ATLAS,label,token);
	}

	protected void ValidatePath()
	{
		RICON_AtlasItemComponent current = m_Root;
		foreach (int i,string key : m_Keys)
		{
			if (current != m_Parents[i]) { Open(m_Root,m_User); return; }
			current = current.Child(key);
			if (!current) { Open(m_Root,m_User); return; }
		}
		if (current != m_Node) Open(m_Root,m_User);
	}

	protected void DrawTree(RICON_AtlasItemComponent device,string prefix,string path,array<string> lines,array<int> commands,array<string> labels,array<string> arguments)
	{
		RICON_AtlasCatalog cat = RICON_AtlasCatalog.Get();
		foreach (int idx : cat.Ports(device.Station(),device.AtlasType()))
		{
			RICON_AtlasPort port = cat.m_Ports[idx];
			if (!device.VisiblePort(port)) continue;
			RICON_AtlasItemComponent child = device.Child(port.m_Key);
			string route = path+port.m_Key;
			if (!child) continue;
			lines.Insert(prefix+"└ "+port.m_Key+" · "+child.AtlasType().m_Name);
			Choice(commands,labels,arguments,"jump",port.m_Key+" · "+child.AtlasType().m_Name,route);
			DrawTree(child,prefix+"   ",route+"/",lines,commands,labels,arguments);
		}
	}

	void Describe(array<string> lines,array<int> commands,array<string> labels,array<string> arguments)
	{
		ValidatePath();
		// First field of an atlas reply addresses the entity rendered by the local preview.
		string previewPath;
		foreach (string step : m_Keys) previewPath += "/"+step;
		if (!m_Tree && !m_Key.IsEmpty() && m_Node.Child(m_Key)) previewPath += "/"+m_Key;
		if (m_Tree) lines.Insert("@tree");
		else lines.Insert(previewPath);
		RICON_AtlasCatalog cat = RICON_AtlasCatalog.Get();
		if (!cat) { lines.Insert("Каталог оборудования недоступен"); return; }
		if (m_Root.m_sType == "bench")
		{
			lines.Insert("Учебный ящик · выдача оборудования");
			if (m_Group.IsEmpty())
			{
				lines.Insert("Выберите семейство или исполнение станции.");
				foreach (string id,string name : cat.m_Groups) Choice(commands,labels,arguments,"group",name,id);
			}
			else
			{
				lines.Insert(cat.m_Groups.Get(m_Group));
				lines.Insert("Выданный корпус появится рядом с ящиком.");
				Choice(commands,labels,arguments,"up","К группам");
				foreach (string typeId,RICON_AtlasType station : cat.m_Items)
					if (station.m_Group == m_Group) Choice(commands,labels,arguments,"issue",station.m_Name,typeId);
			}
			return;
		}
		RICON_AtlasType type = m_Node.AtlasType();
		if (!type) { lines.Insert("Профиль оборудования недоступен"); return; }
		if (m_Tree)
		{
			lines.Insert("Сборка · "+m_Root.AtlasType().m_Name);
			Choice(commands,labels,arguments,"root","К станции / прибору");
			DrawTree(m_Root,"","",lines,commands,labels,arguments);
			return;
		}
		lines.Insert(type.m_Name);
		if (m_Node != m_Root)
		{
			string path = m_Root.AtlasType().m_Name;
			foreach (string key : m_Keys) path += " / "+key;
			lines.Insert(path);
		}
		int position;
		RICON_AtlasPort port = m_Node.Port(m_Key,position);
		if (!port)
		{
			m_Key = "";
			if (!m_Parents.IsEmpty()) Choice(commands,labels,arguments,"up","К родительскому разъёму");
			foreach (int index : cat.Ports(m_Node.Station(),type))
			{
				RICON_AtlasPort socket = cat.m_Ports[index];
				if (!m_Node.VisiblePort(socket)) continue;
				string state = "свободно";
				RICON_AtlasItemComponent fitted = m_Node.Child(socket.m_Key);
				if (fitted && fitted.AtlasType()) state = fitted.AtlasType().m_Name;
				lines.Insert(socket.m_Key+" · "+state);
				Choice(commands,labels,arguments,"port",socket.m_Label,socket.m_Key);
			}
			if (cat.Ports(m_Node.Station(),type).IsEmpty()) lines.Insert("У этого прибора нет дополнительных разъёмов в атласе.");
			Choice(commands,labels,arguments,"tree","Дерево всей сборки");
			if (m_Node != m_Root) Choice(commands,labels,arguments,"root","К станции / прибору");
			return;
		}
		lines.Insert(port.m_Label+" · "+port.m_Type);
		if (!port.m_Proof.IsEmpty()) lines.Insert(port.m_Proof);
		Choice(commands,labels,arguments,"back","Все разъёмы прибора");
		Choice(commands,labels,arguments,"tree","Дерево всей сборки");
		Choice(commands,labels,arguments,"root","К станции / прибору");
		RICON_AtlasItemComponent child = m_Node.Child(m_Key);
		if (child)
		{
			lines.Insert("Установлено · "+child.AtlasType().m_Name);
			Choice(commands,labels,arguments,"enter","Осмотреть установленный прибор");
			Choice(commands,labels,arguments,"remove","Снять · оставить разъём пустым");
			return;
		}
		lines.Insert("Ничего не подключено");
		SCR_InventoryStorageManagerComponent inv = SCR_InventoryStorageManagerComponent.Cast(m_User.FindComponent(SCR_InventoryStorageManagerComponent));
		array<IEntity> items = {};
		if (inv) inv.GetItems(items,EStoragePurpose.PURPOSE_ANY);
		foreach (IEntity entity : items)
		{
			RICON_AtlasItemComponent candidate = RICON_AtlasItemComponent.Of(entity);
			if (candidate && !candidate.ParentItem() && m_Node.Accepts(port,candidate.m_sType))
				Choice(commands,labels,arguments,"fit","Из инвентаря · "+candidate.AtlasType().m_Name,candidate.m_iSerial.ToString());
		}
		bool atBench = NearBench();
		foreach (string allowed : port.Choices(m_Node.Branch()))
		{
			if (!m_Node.Accepts(port,allowed)) continue;
			string part = cat.m_Items.Get(allowed).m_Name;
			if (atBench) Choice(commands,labels,arguments,"make",part,allowed);
			else lines.Insert("Подходит · "+part);
		}
		if (port.Choices(m_Node.Branch()).IsEmpty()) lines.Insert("В каталоге для этой позиции нет доступных изделий.");
		else if (!atBench) lines.Insert("Учебные макеты выдаются у ящика.");
	}

	string Execute(RICON_AtlasItemComponent root,IEntity actor,string argument)
	{
		if (!root || !RICON_InfrastructurePanel.CanInteract(root.GetOwner(),actor)) return RICON_InfrastructurePanel.NO_ACCESS;
		if (argument == "home") { Open(root,actor); return "Атлас оборудования"; }
		if (!Active(root.GetOwner(),actor)) return RICON_InfrastructurePanel.REFUSED;
		if (argument == "show") return "Состояние обновлено";
		array<string> lines = {}, labels = {}, offered = {}, fields = {};
		array<int> commands = {};
		Describe(lines,commands,labels,offered);
		if (!offered.Contains(argument)) return "Сборка изменилась. Выберите доступное действие.";
		argument.Split("|",fields,false);
		string action = fields[0], param = fields[1];
		if (action == "root") Open(root,actor);
		else if (action == "tree") { Open(root,actor); m_Tree = true; }
		else if (action == "jump")
		{
			Open(root,actor);
			array<string> steps = {};
			param.Split("/",steps,true);
			foreach (int pos,string step : steps)
			{
				m_Key = step;
				if (pos == steps.Count()-1) break;
				m_Parents.Insert(m_Node); m_Keys.Insert(step); m_Node = m_Node.Child(step);
			}
		}
		else if (action == "group") m_Group = param;
		else if (action == "issue")
		{
			RICON_AtlasItemComponent station = RICON_AtlasItemComponent.Spawn(param,param,root.GetOwner().GetOrigin()+"0.8 0.5 0");
			if (!station) return "Не удалось выдать корпус";
			root.m_LastIssued = station; root.m_iRevision++;
			return "Выдано · "+station.AtlasType().m_Name;
		}
		else if (action == "port") m_Key = param;
		else if (action == "back") m_Key = "";
		else if (action == "up")
		{
			if (root.m_sType == "bench") m_Group = "";
			else { m_Node = m_Parents[m_Parents.Count()-1]; m_Key = m_Keys[m_Keys.Count()-1]; m_Parents.Remove(m_Parents.Count()-1); m_Keys.Remove(m_Keys.Count()-1); }
		}
		else if (action == "enter") { m_Parents.Insert(m_Node); m_Keys.Insert(m_Key); m_Node = m_Node.Child(m_Key); m_Key = ""; }
		else if (action == "remove")
		{
			if (!m_Node.TakeOff(actor,m_Key)) return RICON_InfrastructurePanel.REFUSED;
			return "Снято · разъём свободен";
		}
		else
		{
			RICON_AtlasItemComponent item;
			if (action == "make") item = RICON_AtlasItemComponent.Spawn(param,m_Node.Station(),actor.GetOrigin()+"0.4 0.4 0");
			else if (action == "fit")
			{
				SCR_InventoryStorageManagerComponent inv = SCR_InventoryStorageManagerComponent.Cast(actor.FindComponent(SCR_InventoryStorageManagerComponent));
				array<IEntity> held = {};
				if (inv) inv.GetItems(held,EStoragePurpose.PURPOSE_ANY);
				foreach (IEntity entity : held)
				{
					item = RICON_AtlasItemComponent.Of(entity);
					if (item && item.m_iSerial.ToString() == param) break;
					item = null;
				}
			}
			if (!item || !m_Node.Install(actor,m_Key,item))
			{
				if (item && action == "make") SCR_EntityHelper.DeleteEntityAndChildren(item.GetOwner());
				return RICON_InfrastructurePanel.REFUSED;
			}
			return "Установлено · "+item.AtlasType().m_Name;
		}
		return "Выбор обновлён";
	}
}

class RICON_OpenAtlasAction : SCR_ScriptedUserAction
{
	override bool CanBeShownScript(IEntity user) { return RICON_InfrastructurePanel.CanInteract(GetOwner(),user); }
	override bool CanBePerformedScript(IEntity user) { return CanBeShownScript(user); }
	override bool HasLocalEffectOnlyScript() { return true; }
	override bool GetActionNameScript(out string outName)
	{
		RICON_AtlasItemComponent item = RICON_AtlasItemComponent.Of(GetOwner());
		outName = "RICON · Выдать станцию";
		if (item && item.AtlasType()) outName = "Оснастка · "+item.AtlasType().m_Name;
		return true;
	}
	override void PerformAction(IEntity pOwnerEntity,IEntity pUserEntity)
	{
		if (CanBePerformedScript(pUserEntity)) RICON_DevicePanel.OpenAtlas(pOwnerEntity,pUserEntity);
	}
}

modded class SCR_InventoryUIInfo
{
	override string GetInventoryItemName(InventoryItemComponent item)
	{
		if (item)
		{
			RICON_AtlasItemComponent atlas = RICON_AtlasItemComponent.Of(item.GetOwner());
			if (atlas && atlas.AtlasType()) return atlas.AtlasType().m_Name;
		}
		return super.GetInventoryItemName(item);
	}
}
