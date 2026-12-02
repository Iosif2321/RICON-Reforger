//! Каталог описывает типы блоков. Заряд и установка относятся к конкретному экземпляру.
class RICON_PortableModuleDefinition
{
	static const string CATALOG_PATH = "$profile:ricon-radio-modules.json";
	static const string STATION_CATALOG_PATH = "$profile:ricon-station-modules.json";
	static const string MOBILE_CATALOG = "mobile";
	static const string STATION_CATALOG = "station";
	string m_sId, m_sKind, m_sSocket;
	string m_sCatalog = MOBILE_CATALOG;
	float m_fCapacityWh;
	ref RICON_PortableAntennaProfile m_Antenna;
	float m_fMinMHz, m_fMaxMHz, m_fTxPowerDbm, m_fRxSensitivityDbm;
	string m_sInputMedium, m_sOutputMedium;
	float m_fCapacityBps, m_fDelayMs;

	static bool IsCatalogDomain(string domain)
	{
		return domain == MOBILE_CATALOG || domain == STATION_CATALOG;
	}

	// Заводской игровой профиль используется в сценариях без серверного каталога.
	static RICON_PortableModuleDefinition FactoryTerminal(string id)
	{
		if (id != "prc163.dtcs") return null;
		RICON_PortableModuleDefinition def = new RICON_PortableModuleDefinition();
		def.m_sId = id;
		def.m_sKind = "terminal";
		def.m_sSocket = "prc163.mission";
		def.m_sOutputMedium = "satellite";
		def.m_fCapacityBps = 16000;
		def.m_fDelayMs = 120;
		return def;
	}

	static RICON_PortableModuleDefinition ResolveItem(string id, string domain)
	{
		ref map<string, ref RICON_PortableModuleDefinition> catalog;
		if (!ReadCatalog(catalog, domain)) return null;
		if (catalog) return catalog.Get(id);
		if (domain == MOBILE_CATALOG) return FactoryTerminal(id);
		return null;
	}

	bool IsValid()
	{
		if (m_sId.IsEmpty() || m_sSocket.IsEmpty() || !IsCatalogDomain(m_sCatalog)) return false;
		if (m_sKind == "antenna") return m_Antenna && m_Antenna.m_sSocket == m_sSocket && m_Antenna.IsValid();
		if (m_sKind == "battery") return RICON_Num.IsFinite(m_fCapacityWh) && m_fCapacityWh > 0;
		if (m_sKind == "radio")
			return RICON_Num.IsFinite(m_fMinMHz) && RICON_Num.IsFinite(m_fMaxMHz) && m_fMinMHz > 0 && m_fMaxMHz > m_fMinMHz
				&& RICON_Num.IsFinite(m_fTxPowerDbm) && RICON_Num.IsFinite(m_fRxSensitivityDbm);
		if (m_sKind == "gateway" || m_sKind == "terminal")
		{
			if (!RICON_Num.IsFinite(m_fCapacityBps) || m_fCapacityBps <= 0 || !RICON_Num.IsFinite(m_fDelayMs) || m_fDelayMs <= 0) return false;
			if (m_sKind == "terminal") return m_sInputMedium.IsEmpty() && m_sOutputMedium == "satellite";
			return m_sInputMedium == "radio" && (m_sOutputMedium == "ethernet" || m_sOutputMedium == "fiber"
				|| m_sOutputMedium == "wifi" || m_sOutputMedium == "optical" || m_sOutputMedium == "satellite");
		}
		return m_sKind == "ew";
	}

	bool Matches(RICON_PortableModuleDefinition other)
	{
		if (!other || !IsValid() || !other.IsValid() || m_sCatalog != other.m_sCatalog || m_sId != other.m_sId
			|| m_sKind != other.m_sKind || m_sSocket != other.m_sSocket) return false;
		if (m_sKind == "battery") return m_fCapacityWh == other.m_fCapacityWh;
		if (m_sKind == "antenna")
			return m_Antenna.m_fLowMHz == other.m_Antenna.m_fLowMHz && m_Antenna.m_fHighMHz == other.m_Antenna.m_fHighMHz
				&& m_Antenna.m_fGainDb == other.m_Antenna.m_fGainDb;
		if (m_sKind == "radio")
			return m_fMinMHz == other.m_fMinMHz && m_fMaxMHz == other.m_fMaxMHz && m_fTxPowerDbm == other.m_fTxPowerDbm
				&& m_fRxSensitivityDbm == other.m_fRxSensitivityDbm;
		if (m_sKind == "ew") return true;
		return m_sInputMedium == other.m_sInputMedium && m_sOutputMedium == other.m_sOutputMedium
			&& m_fCapacityBps == other.m_fCapacityBps && m_fDelayMs == other.m_fDelayMs;
	}

	bool Read(JsonLoadContext json)
	{
		if (!json.StartObject()) return false;
		bool valid = json.ReadValue("id", m_sId) && json.ReadValue("kind", m_sKind) && json.ReadValue("socket", m_sSocket);
		if (valid && m_sKind == "antenna")
		{
			m_Antenna = new RICON_PortableAntennaProfile();
			m_Antenna.m_sSocket = m_sSocket;
			valid = json.ReadValue("minMHz", m_Antenna.m_fLowMHz) && json.ReadValue("maxMHz", m_Antenna.m_fHighMHz)
				&& json.ReadValue("gainDb", m_Antenna.m_fGainDb);
		}
		else if (valid && m_sKind == "battery")
			valid = json.ReadValue("capacityWh", m_fCapacityWh);
		else if (valid && m_sKind == "radio")
			valid = json.ReadValue("minMHz", m_fMinMHz) && json.ReadValue("maxMHz", m_fMaxMHz)
				&& json.ReadValue("txPowerDbm", m_fTxPowerDbm) && json.ReadValue("rxSensitivityDbm", m_fRxSensitivityDbm);
		else if (valid && (m_sKind == "gateway" || m_sKind == "terminal"))
		{
			if (m_sKind == "gateway") valid = json.ReadValue("inputMedium", m_sInputMedium);
			else valid = !json.DoesKeyExist("inputMedium");
			valid = valid && json.ReadValue("outputMedium", m_sOutputMedium) && json.ReadValue("capacityBps", m_fCapacityBps) && json.ReadValue("delayMs", m_fDelayMs);
		}
		else valid = valid && m_sKind == "ew";
		return json.EndObject() && valid && IsValid();
	}

	static bool ParseCatalog(JsonLoadContext json, out map<string, ref RICON_PortableModuleDefinition> catalog, string domain = "mobile")
	{
		catalog = null;
		int schema, entries;
		if (!IsCatalogDomain(domain) || !json || !json.ReadValue("schema", schema) || schema != 1
			|| !json.StartArray("moduleCatalog", entries) || entries < 1) return false;
		map<string, ref RICON_PortableModuleDefinition> result = new map<string, ref RICON_PortableModuleDefinition>();
		for (int item = 0; item < entries; item++)
		{
			RICON_PortableModuleDefinition definition = new RICON_PortableModuleDefinition();
			definition.m_sCatalog = domain;
			if (!definition.Read(json) || result.Contains(definition.m_sId)) return false;
			result.Insert(definition.m_sId, definition);
		}
		if (!json.EndArray()) return false;
		catalog = result;
		return true;
	}

	static bool ReadCatalog(out map<string, ref RICON_PortableModuleDefinition> catalog, string domain = "mobile")
	{
		catalog = null;
		if (!IsCatalogDomain(domain)) return false;
		string path = CATALOG_PATH;
		if (domain == STATION_CATALOG) path = STATION_CATALOG_PATH;
		if (!FileIO.FileExists(path)) return true;
		JsonLoadContext json = new JsonLoadContext();
		return json.LoadFromFile(path) && ParseCatalog(json, catalog, domain);
	}
}

class RICON_PortableModuleOptions
{
	string m_sAntennaSocket, m_sBatterySocket;
	float m_fReserveWh, m_fReceiveW, m_fUnmatchedLossDb;
	protected ref map<string, ref RICON_PortableModuleDefinition> m_Allowed = new map<string, ref RICON_PortableModuleDefinition>();

	bool Read(JsonLoadContext json, map<string, ref RICON_PortableModuleDefinition> catalog)
	{
		if (!catalog || !json.StartObject("modules")) return false;
		array<string> ids = {};
		if (!json.ReadValue("antennaSocket", m_sAntennaSocket) || m_sAntennaSocket.IsEmpty()
			|| !json.ReadValue("batterySocket", m_sBatterySocket) || m_sBatterySocket.IsEmpty()
			|| !json.ReadValue("reserveWh", m_fReserveWh) || !RICON_Num.IsFinite(m_fReserveWh) || m_fReserveWh < 0
			|| !json.ReadValue("receiveW", m_fReceiveW) || !RICON_Num.IsFinite(m_fReceiveW) || m_fReceiveW <= 0
			|| !json.ReadValue("unmatchedLossDb", m_fUnmatchedLossDb) || !RICON_Num.IsFinite(m_fUnmatchedLossDb) || m_fUnmatchedLossDb <= 0
			|| !json.ReadValue("allowed", ids) || ids.IsEmpty()) return false;
		foreach (string moduleId : ids)
		{
			RICON_PortableModuleDefinition definition = catalog.Get(moduleId);
			if (!definition || !definition.IsValid() || definition.m_sCatalog != RICON_PortableModuleDefinition.MOBILE_CATALOG || m_Allowed.Contains(moduleId)
				|| (definition.m_sKind != "antenna" && definition.m_sKind != "battery")) return false;
			if (definition.m_sKind == "antenna" && definition.m_sSocket != m_sAntennaSocket) return false;
			if (definition.m_sKind == "battery" && (definition.m_sSocket != m_sBatterySocket || definition.m_fCapacityWh <= m_fReserveWh)) return false;
			m_Allowed.Insert(moduleId, definition);
		}
		return json.EndObject();
	}

	RICON_PortableModuleDefinition Find(string moduleId) { return m_Allowed.Get(moduleId); }

	bool Accepts(RICON_PortableModuleDefinition definition)
	{
		return definition && definition.Matches(Find(definition.m_sId));
	}

	RICON_PortableBattery CreateBattery(string moduleId, float chargeWh)
	{
		RICON_PortableModuleDefinition definition = Find(moduleId);
		if (!definition || definition.m_sKind != "battery" || !RICON_Num.IsFinite(chargeWh) || chargeWh < 0 || chargeWh > definition.m_fCapacityWh) return null;
		return new RICON_PortableBattery(definition.m_sSocket, definition.m_fCapacityWh, chargeWh, definition);
	}
}
