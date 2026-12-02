class RICON_AtlasItemComponentClass : ScriptComponentClass {}

//! The prefab owns native inventory/radio behaviour. Its atlas identity selects the prototype housing and sockets.
class RICON_AtlasItemComponent : ScriptComponent
{
	static const ResourceName PART = "{A4F047F5B751B272}Prefabs/Radios/Atlas/RICON_AtlasItem.et";
	static const ResourceName HAND = "{5A44C83EDBA82215}Prefabs/Radios/Atlas/RICON_AtlasHand.et";
	static const ResourceName PACK = "{8C699894DF421C60}Prefabs/Radios/Atlas/RICON_AtlasPack.et";
	[Attribute("", UIWidgets.EditBox)] protected string m_sFactoryType;
	[RplProp(onRplName: "RefreshBody")] string m_sType;
	[RplProp()] string m_sSource;
	[RplProp()] string m_sSocket;
	protected static int s_iSerial;
	int m_iSerial, m_iRevision;
	RICON_AtlasItemComponent m_LastIssued;
	protected ref Resource m_Body;

	static RICON_AtlasItemComponent Of(IEntity entity)
	{
		if (!entity || entity.IsDeleted()) return null;
		return RICON_AtlasItemComponent.Cast(entity.FindComponent(RICON_AtlasItemComponent));
	}

	RICON_AtlasType AtlasType()
	{
		RICON_AtlasCatalog catalog = RICON_AtlasCatalog.Get();
		if (catalog) return catalog.m_Items.Get(m_sType);
		return null;
	}

	static ResourceName Body(string shape)
	{
		switch (shape)
		{
			case "bottle": return "{1B98D6F1E0135F12}Assets/Props/Civilian/SodaBottle_01/SodaBottle_01.xob";
			case "small": return "{7905A5B454EB15BD}Assets/Props/Garbage/Generic/LitterInterior_01/LitterInterior_01_matches.xob";
			case "rod": return "{30664C42D09E1831}Assets/Items/Equipment/Flashlights/Flashlight_Soviet_01/Flashlight_Soviet_01.xob";
			case "box": return "{2C2903391E74AAC9}Assets/Props/Crates/CardboardBox_01.xob";
			case "crate": return "{62A30D148D0D93B0}Assets/Props/Military/AmmoBox/EquipmentBoxWooden_Equipment_01.xob";
		}
		return "{B32EA6335333A273}Assets/Props/Debris/Brick/Brick_dbr_01.xob";
	}

	void RefreshBody()
	{
		string body = "crate";
		if (m_sType != "bench")
		{
			RICON_AtlasType type = AtlasType();
			if (!type) return;
			body = type.m_Body;
		}
		m_Body = Resource.Load(Body(body));
		if (m_Body && m_Body.IsValid()) GetOwner().SetObject(m_Body.GetResource().ToVObject(),"");
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (m_sType.IsEmpty()) m_sType = m_sFactoryType;
		if (Replication.IsServer()) { s_iSerial++; m_iSerial = s_iSerial; }
		if (!m_sType.IsEmpty()) RefreshBody();
	}

	static RICON_AtlasItemComponent Spawn(string id, string source, vector location)
	{
		if (!Replication.IsServer()) return null;
		RICON_AtlasCatalog catalog = RICON_AtlasCatalog.Get();
		if (!catalog) return null;
		RICON_AtlasType type = catalog.m_Items.Get(id);
		if (!type) return null;
		ResourceName name = PART;
		switch (id)
		{
			case "dtcs": name = "{DEC731D82B214E60}Prefabs/Radios/RICON_DTCS.et"; break;
			case "station-psc": break;
			case "station-prc163": name = "{A632BB790AC24BAD}Prefabs/Radios/RICON_PRC163.et"; break;
			case "station-prc152a": name = "{1D4C9F20B87A6E35}Prefabs/Radios/RICON_PanelPRC152A.et"; break;
			case "station-rt1523": name = "{A64BD21590FE378C}Prefabs/Radios/RICON_PanelRT1523.et"; break;
			default:
				switch (type.m_Group)
				{
					case "keypad": case "knob": case "handlcd": case "personal": case "marine": name = HAND; break;
					case "packdial": case "packdigital": case "desktop": case "vehicle": case "air": case "rack": name = PACK; break;
				}
		}
		Resource resource = Resource.Load(name);
		if (!resource || !resource.IsValid()) return null;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		params.Transform[3] = location;
		IEntity entity = GetGame().SpawnEntityPrefab(resource,GetGame().GetWorld(),params);
		RICON_AtlasItemComponent item = Of(entity);
		if (!item)
		{
			if (entity) SCR_EntityHelper.DeleteEntityAndChildren(entity);
			return null;
		}
		item.SetIdentity(id,source);
		return item;
	}

	protected void SetIdentity(string id,string source)
	{
		m_sType = id; m_sSource = source; RefreshBody(); Replication.BumpMe();
	}

	RICON_AtlasItemComponent ParentItem()
	{
		if (m_sSocket.IsEmpty()) return null;
		return Of(GetOwner().GetParent());
	}

	string Station()
	{
		if (m_sType.StartsWith("station-")) return m_sType;
		RICON_AtlasItemComponent parent = ParentItem();
		if (parent) return parent.Station();
		return m_sSource;
	}

	string Branch()
	{
		RICON_AtlasItemComponent parent = ParentItem();
		if (!parent) return "";
		if (parent.m_sType.StartsWith("station-") || parent.m_sType == "peer163") return m_sSocket;
		return parent.Branch();
	}

	bool VisiblePort(RICON_AtlasPort port)
	{
		RICON_AtlasItemComponent parent = ParentItem();
		return !parent || !port.m_Blocked.Contains(parent.m_sType);
	}

	RICON_AtlasPort Port(string key, out int position)
	{
		RICON_AtlasType type = AtlasType();
		if (!type) return null;
		RICON_AtlasCatalog catalog = RICON_AtlasCatalog.Get();
		foreach (int i, int index : catalog.Ports(Station(),type))
		{
			RICON_AtlasPort port = catalog.m_Ports[index];
			if (port.m_Key == key && VisiblePort(port)) { position = i; return port; }
		}
		return null;
	}

	RICON_AtlasItemComponent Physical(string key)
	{
		for (IEntity entity = GetOwner().GetChildren(); entity; entity = entity.GetSibling())
		{
			RICON_AtlasItemComponent item = Of(entity);
			if (item && item.m_sSocket == key) return item;
		}
		return null;
	}

	RICON_RadioRackComponent MissionRack()
	{
		if (m_sType != "station-prc163") return null;
		return RICON_RadioRackComponent.Cast(GetOwner().FindComponent(RICON_RadioRackComponent));
	}

	RICON_AtlasItemComponent Child(string key)
	{
		RICON_RadioRackComponent rack = MissionRack();
		if (key == "MSN" && rack && rack.AtlasTerminal()) return Of(rack.AtlasTerminal().GetOwner());
		return Physical(key);
	}

	string Witness(string key)
	{
		RICON_AtlasItemComponent child = Child(key);
		int serial, rackRev;
		if (child) serial = child.m_iSerial;
		RICON_RadioRackComponent rack = MissionRack();
		if (key == "MSN" && rack) rackRev = rack.Revision("mission");
		return string.Format("%1:%2:%3:%4",m_iSerial,m_iRevision,serial,rackRev);
	}

	bool Accepts(RICON_AtlasPort port, string id)
	{
		if (!port || !port.Choices(Branch()).Contains(id)) return false;
		RICON_AtlasItemComponent station = this;
		while (station.ParentItem() && station.m_sType != "peer163") station = station.ParentItem();
		if (id == "cradle" && station.Child("MSN")) return false;
		RICON_AtlasItemComponent power = station.Child("PWR");
		return port.m_Key != "MSN" || !power || !power.Child("cradle");
	}

	// A detached assembly can be transferred only if its occupied sockets also fit the new host.
	bool FitsTree(string station, string branch, string parentType, int depth)
	{
		if (depth > 14 || !AtlasType()) return false;
		RICON_AtlasCatalog catalog = RICON_AtlasCatalog.Get();
		foreach (IEntity entity : AttachedEntities())
		{
			RICON_AtlasItemComponent child = Of(entity);
			bool fits = false;
			foreach (int index : catalog.Ports(station,AtlasType()))
			{
				RICON_AtlasPort port = catalog.m_Ports[index];
				if (port.m_Key != child.m_sSocket || port.m_Blocked.Contains(parentType) || !port.Choices(branch).Contains(child.m_sType)) continue;
				string nextBranch = branch;
				if (m_sType == "peer163") nextBranch = port.m_Key;
				fits = child.FitsTree(station,nextBranch,m_sType,depth+1);
				break;
			}
			if (!fits) return false;
		}
		return true;
	}

	array<IEntity> AttachedEntities()
	{
		array<IEntity> children = {};
		for (IEntity e = GetOwner().GetChildren(); e; e = e.GetSibling())
		{
			RICON_AtlasItemComponent child = Of(e);
			if (child && child.ParentItem() == this) children.Insert(e);
		}
		return children;
	}

	bool Install(IEntity actor, string key, RICON_AtlasItemComponent item)
	{
		int position, depth;
		RICON_AtlasPort port = Port(key,position);
		if (!Replication.IsServer() || !item || !RICON_InfrastructurePanel.CanInteract(GetOwner(),actor)
			|| !RICON_InfrastructurePanel.CanInteract(item.GetOwner(),actor) || Child(key) || !Accepts(port,item.m_sType) || item.ParentItem()) return false;
		for (RICON_AtlasItemComponent p = this; p; p = p.ParentItem()) { depth++; if (p == item || depth > 14) return false; }
		string branch = Branch();
		if (m_sType.StartsWith("station-") || m_sType == "peer163") branch = key;
		if (!item.FitsTree(Station(),branch,m_sType,depth)) return false;
		IEntity entity = item.GetOwner();
		RICON_RadioModuleItemComponent module = RICON_RadioModuleItemComponent.Cast(entity.FindComponent(RICON_RadioModuleItemComponent));
		if (module && !module.RICON_IsAvailableForRack()) return false;
		SCR_InventoryStorageManagerComponent inv = SCR_InventoryStorageManagerComponent.Cast(actor.FindComponent(SCR_InventoryStorageManagerComponent));
		bool carried = inv && inv.Contains(entity);
		if (carried && (!inv.TryRemoveItemFromInventory(entity) || inv.Contains(entity))) return false;
		if (entity.GetParent()) return false;
		Physics body = entity.GetPhysics();
		if (body && body.IsDynamic()) body.ChangeSimulationState(SimulationState.NONE);
		GetOwner().AddChild(entity,-1,EAddChildFlags.AUTO_TRANSFORM);
		if (entity.GetParent() != GetOwner()) { PlaceLoose(entity,actor); return false; }
		vector mat[4];
		Math3D.MatrixIdentity4(mat);
		// Stagger sockets on opposite sides so adjacent proxy housings can be distinguished.
		float side = 1;
		if (position % 2 == 0) side = -1;
		mat[3] = Vector(side * 0.18, 0.12 + Math.Floor(position / 2) * 0.15, 0);
		entity.SetLocalTransform(mat);
		RICON_RadioRackComponent rack = MissionRack();
		if (key == "MSN" && item.m_sType == "dtcs" && rack)
		{
			RICON_RadioModuleItemComponent old;
			if (!rack.SetModule("mission",rack.Revision("mission"),module,old))
			{
				GetOwner().RemoveChild(entity,true); PlaceLoose(entity,actor); return false;
			}
		}
		item.MarkSocket(key,Station());
		m_iRevision++;
		return true;
	}

	void MarkSocket(string key,string station) { m_sSocket = key; m_sSource = station; Replication.BumpMe(); }

	static void PlaceLoose(IEntity entity,IEntity actor)
	{
		entity.SetOrigin(actor.GetOrigin()+"0.45 0.45 0.25");
		Physics body = entity.GetPhysics();
		if (body && body.IsDynamic()) body.ChangeSimulationState(SimulationState.SIMULATION);
	}

	bool TakeOff(IEntity actor,string key)
	{
		RICON_AtlasItemComponent item = Child(key);
		if (!Replication.IsServer() || !item || !RICON_InfrastructurePanel.CanInteract(GetOwner(),actor)) return false;
		RICON_RadioRackComponent rack = MissionRack();
		if (key == "MSN" && rack && rack.AtlasTerminal())
		{
			RICON_RadioModuleItemComponent old;
			if (!rack.SetModule("mission",rack.Revision("mission"),null,old)) return false;
		}
		if (item.ParentItem() == this)
		{
			GetOwner().RemoveChild(item.GetOwner(),true);
			item.MarkSocket("",Station());
			PlaceLoose(item.GetOwner(),actor);
		}
		SCR_InventoryStorageManagerComponent inv = SCR_InventoryStorageManagerComponent.Cast(actor.FindComponent(SCR_InventoryStorageManagerComponent));
		if (inv && !item.GetOwner().GetParent() && !inv.Contains(item.GetOwner())) inv.TryInsertItem(item.GetOwner());
		m_iRevision++;
		return true;
	}
}
