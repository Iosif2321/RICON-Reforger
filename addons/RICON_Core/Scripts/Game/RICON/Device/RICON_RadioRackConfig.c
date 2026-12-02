//! Разъём и разрешённые типы предметов одного монтажного слота.
class RICON_RackSlotSpec
{
	string m_sId, m_sKind, m_sSocket;
	int m_iRadioOrdinal = -1;
	protected ref map<string, ref RICON_PortableModuleDefinition> m_Allowed = new map<string, ref RICON_PortableModuleDefinition>();

	bool Accepts(RICON_PortableModuleDefinition definition)
	{
		return definition && definition.m_sKind == m_sKind && definition.m_sSocket == m_sSocket
			&& definition.Matches(m_Allowed.Get(definition.m_sId));
	}

	static RICON_RackSlotSpec TerminalSlot(RICON_PortableModuleDefinition def)
	{
		if (!def || !def.IsValid() || def.m_sKind != "terminal") return null;
		RICON_RackSlotSpec slot = new RICON_RackSlotSpec();
		slot.m_sId = "mission";
		slot.m_sKind = def.m_sKind;
		slot.m_sSocket = def.m_sSocket;
		slot.m_Allowed.Insert(def.m_sId, def);
		return slot;
	}

	bool Read(JsonLoadContext json, map<string, ref RICON_PortableModuleDefinition> catalog, string domain)
	{
		if (!json || !catalog || !json.StartObject()) return false;
		array<string> ids = {};
		if (!json.ReadValue("id", m_sId) || m_sId.IsEmpty() || !json.ReadValue("kind", m_sKind)
			|| !json.ReadValue("socket", m_sSocket) || m_sSocket.IsEmpty() || !json.ReadValue("allowed", ids) || ids.IsEmpty()) return false;
		if (m_sKind == "radio" || m_sKind == "antenna")
		{
			if (!json.ReadValue("radioOrdinal", m_iRadioOrdinal) || m_iRadioOrdinal < 0) return false;
		}
		else if ((m_sKind != "gateway" && m_sKind != "terminal" && m_sKind != "ew") || json.DoesKeyExist("radioOrdinal")) return false;
		foreach (string moduleId : ids)
		{
			RICON_PortableModuleDefinition definition = catalog.Get(moduleId);
			if (!definition || !definition.IsValid() || definition.m_sCatalog != domain || definition.m_sId != moduleId || definition.m_sKind != m_sKind
				|| definition.m_sSocket != m_sSocket || m_Allowed.Contains(moduleId)) return false;
			m_Allowed.Insert(moduleId, definition);
		}
		return json.EndObject();
	}
}

//! Стойка выбирается по имени сущности, затем по префабу. До разбора всей секции вывод остаётся пустым.
class RICON_RadioRackConfig
{
	string m_sCatalog = "mobile";
	ref array<ref RICON_RackSlotSpec> m_aSlots = {};

	RICON_RackSlotSpec Find(string id)
	{
		foreach (RICON_RackSlotSpec slot : m_aSlots)
			if (slot.m_sId == id) return slot;
		return null;
	}

	protected bool ReadSelector(JsonLoadContext json, out string key)
	{
		if (!json.StartObject()) return false;
		bool hasId = json.DoesKeyExist("id");
		bool hasPrefab = json.DoesKeyExist("prefab");
		if (hasId == hasPrefab) return false;
		string selector, field = "prefab";
		if (hasId) field = "id";
		if (!json.ReadValue(field, selector) || selector.IsEmpty()) return false;
		if (json.DoesKeyExist("catalog") && (!json.ReadValue("catalog", m_sCatalog) || !RICON_PortableModuleDefinition.IsCatalogDomain(m_sCatalog)))
			return false;
		key = field + ":" + selector;
		return true;
	}

	protected bool ReadSlots(JsonLoadContext json, map<string, ref RICON_PortableModuleDefinition> catalog)
	{
		int slotCount;
		if (!catalog || !json.StartArray("slots", slotCount) || slotCount < 1) return false;
		for (int index = 0; index < slotCount; index++)
		{
			RICON_RackSlotSpec slot = new RICON_RackSlotSpec();
			if (!slot.Read(json, catalog, m_sCatalog)) return false;
			// Индекс привязан к типу, поэтому радиоблок и антенна могут обслуживать один тракт.
			foreach (RICON_RackSlotSpec previous : m_aSlots)
			{
				if (previous.m_sId == slot.m_sId) return false;
				if (previous.m_sKind == slot.m_sKind && (slot.m_sKind == "ew"
					|| (slot.m_iRadioOrdinal >= 0 && previous.m_iRadioOrdinal == slot.m_iRadioOrdinal))) return false;
			}
			m_aSlots.Insert(slot);
		}
		return json.EndArray() && json.EndObject();
	}

	static bool ParseRacks(JsonLoadContext json, map<string, ref RICON_PortableModuleDefinition> mobile,
		out map<string, ref RICON_RadioRackConfig> records, map<string, ref RICON_PortableModuleDefinition> station = null)
	{
		return ReadRackRecords(json, mobile, station, "", records);
	}

	protected static bool ReadRackRecords(JsonLoadContext json, map<string, ref RICON_PortableModuleDefinition> mobile,
		map<string, ref RICON_PortableModuleDefinition> station, string profileDomain, out map<string, ref RICON_RadioRackConfig> records)
	{
		records = null;
		int schema, count;
		if (!json || !json.ReadValue("schema", schema) || schema != 1 || json.DoesKeyExist("moduleCatalog")) return false;
		if (!json.DoesKeyExist("racks")) return true;
		if (!json.StartArray("racks", count) || count < 0) return false;
		ref map<string, ref RICON_PortableModuleDefinition> mobileCatalog = mobile;
		ref map<string, ref RICON_PortableModuleDefinition> stationCatalog = station;
		map<string, ref RICON_RadioRackConfig> candidate = new map<string, ref RICON_RadioRackConfig>();
		for (int index = 0; index < count; index++)
		{
			RICON_RadioRackConfig rack = new RICON_RadioRackConfig();
			string key;
			if (!rack.ReadSelector(json, key) || candidate.Contains(key)) return false;
			if (!profileDomain.IsEmpty() && rack.m_sCatalog != profileDomain)
			{
				// Селектор сохраняется для проверки приоритета id, чужой каталог носителю не требуется.
				if (!json.EndObject()) return false;
			}
			else if (rack.m_sCatalog == RICON_PortableModuleDefinition.STATION_CATALOG)
			{
				if (!profileDomain.IsEmpty() && !stationCatalog && !RICON_PortableModuleDefinition.ReadCatalog(stationCatalog, rack.m_sCatalog)) return false;
				if (!rack.ReadSlots(json, stationCatalog)) return false;
			}
			else
			{
				if (!profileDomain.IsEmpty() && !mobileCatalog && !RICON_PortableModuleDefinition.ReadCatalog(mobileCatalog, rack.m_sCatalog)) return false;
				if (!rack.ReadSlots(json, mobileCatalog)) return false;
			}
			candidate.Insert(key, rack);
		}
		if (!json.EndArray()) return false;
		records = candidate;
		return true;
	}

	static bool ReadFor(IEntity owner, out RICON_RadioRackConfig config)
	{
		config = null;
		if (!owner || owner.IsDeleted()) return false;
		if (!FileIO.FileExists(RICON_GameRadioEquipment.HARDWARE_PATH)) return true;
		JsonLoadContext json = new JsonLoadContext();
		if (!json.LoadFromFile(RICON_GameRadioEquipment.HARDWARE_PATH)) return false;
		ref map<string, ref RICON_RadioRackConfig> records;
		string domain = CarrierCatalog(owner);
		if (!ReadRackRecords(json, null, null, domain, records)) return false;
		if (!records) return true;
		RICON_RadioRackConfig selected = records.Get("id:" + owner.GetName());
		if (!selected)
		{
			EntityPrefabData data = owner.GetPrefabData();
			if (data) selected = records.Get("prefab:" + data.GetPrefabName());
		}
		if (!selected) return true;
		if (selected.m_sCatalog != domain) return false;
		config = selected;
		return true;
	}

	protected static string CarrierCatalog(IEntity owner)
	{
		RICON_RadioRackComponent rack = RICON_RadioRackComponent.Cast(owner.FindComponent(RICON_RadioRackComponent));
		if (rack)
		{
			if (rack.IsMobileCarrier()) return RICON_PortableModuleDefinition.MOBILE_CATALOG;
		}
		else if (Vehicle.Cast(owner) || owner.FindComponent(InventoryItemComponent)) return RICON_PortableModuleDefinition.MOBILE_CATALOG;
		return RICON_PortableModuleDefinition.STATION_CATALOG;
	}
}
