enum RICON_EEquipmentMode { IDLE, RECEIVE, TRANSMIT, RELAY, PORT }
enum RICON_EEquipmentSupply { BATTERY, VEHICLE, GENERATOR, POE }
enum RICON_EEquipmentPart { WIRE_A, WIRE_B, FIBER, ANTENNA, OPTICAL_HEAD, PORT }
enum RICON_EMaintenanceAction { REPAIR, REPLACE_BATTERY, ALIGN }
enum RICON_EEquipmentRole { NONE = 0, RELAY = 1, JAMMER = 2, GATEWAY = 4, CELL_SITE = 8 }

class RICON_EquipmentPowerProfile
{
	float m_fBatteryCapacityWh, m_fReserveWh, m_fIdleW, m_fRxW, m_fTxW, m_fRelayW, m_fPortW;
	bool IsValid()
	{
		return RICON_CablePath.ValidLoss(m_fBatteryCapacityWh) && RICON_CablePath.ValidLoss(m_fReserveWh)
			&& m_fReserveWh < m_fBatteryCapacityWh && RICON_CablePath.ValidLoss(m_fIdleW) && RICON_CablePath.ValidLoss(m_fRxW)
			&& RICON_CablePath.ValidLoss(m_fTxW) && RICON_CablePath.ValidLoss(m_fRelayW) && RICON_CablePath.ValidLoss(m_fPortW);
	}

	float DrawW(RICON_EEquipmentMode mode)
	{
		if (mode == RICON_EEquipmentMode.RECEIVE) return m_fRxW;
		if (mode == RICON_EEquipmentMode.TRANSMIT) return m_fTxW;
		if (mode == RICON_EEquipmentMode.RELAY) return m_fRelayW;
		if (mode == RICON_EEquipmentMode.PORT) return m_fPortW;
		return m_fIdleW;
	}

	static float RemainingBatteryWh(float chargeWh, float drawW, int elapsedMs)
	{
		return Math.Max(0.0, chargeWh - drawW * (elapsedMs / 3600000.0));
	}

	RICON_EquipmentPowerProfile Copy()
	{
		RICON_EquipmentPowerProfile profile = new RICON_EquipmentPowerProfile();
		profile.m_fBatteryCapacityWh = m_fBatteryCapacityWh; profile.m_fReserveWh = m_fReserveWh;
		profile.m_fIdleW = m_fIdleW; profile.m_fRxW = m_fRxW; profile.m_fTxW = m_fTxW;
		profile.m_fRelayW = m_fRelayW; profile.m_fPortW = m_fPortW;
		return profile;
	}
}

class RICON_EquipmentPartState
{
	RICON_EEquipmentPart m_eKind;
	int m_iRevision = 1, m_iRepairUnits;
	float m_fHealth = 1, m_fMinimumHealth, m_fMaximumLossDb, m_fAngle, m_fConeDeg;
	bool m_bConnected = true;

	bool Usable()
	{
		return m_bConnected && m_fHealth > 0 && m_fHealth >= m_fMinimumHealth
			&& (m_eKind != RICON_EEquipmentPart.OPTICAL_HEAD || Math.AbsFloat(m_fAngle) <= m_fConeDeg);
	}
}

class RICON_MaintenanceStock
{
	protected int m_iRepairUnits, m_iBatteryPacks, m_iRevision = 1;
	protected float m_fRepairKg, m_fRepairLitres, m_fBatteryKg, m_fBatteryLitres;

	void RICON_MaintenanceStock(int repairUnits, int batteries, float repairKg = 0, float repairLitres = 0,
		float batteryKg = 0, float batteryLitres = 0)
	{
		if (repairUnits < 0 || batteries < 0 || !RICON_CablePath.ValidLoss(repairKg) || !RICON_CablePath.ValidLoss(repairLitres)
			|| !RICON_CablePath.ValidLoss(batteryKg) || !RICON_CablePath.ValidLoss(batteryLitres)) return;
		m_iRepairUnits = repairUnits; m_iBatteryPacks = batteries;
		m_fRepairKg = repairKg; m_fRepairLitres = repairLitres; m_fBatteryKg = batteryKg; m_fBatteryLitres = batteryLitres;
	}

	int Revision() { return m_iRevision; }
	int RepairUnits() { return m_iRepairUnits; }
	int Batteries() { return m_iBatteryPacks; }
	float MassKg() { return m_iRepairUnits * m_fRepairKg + m_iBatteryPacks * m_fBatteryKg; }
	float VolumeLitres() { return m_iRepairUnits * m_fRepairLitres + m_iBatteryPacks * m_fBatteryLitres; }

	bool Consume(int revision, int repair, int batteries)
	{
		if (revision != m_iRevision || m_iRevision == int.MAX || repair < 0 || batteries < 0
			|| (repair == 0 && batteries == 0) || repair > m_iRepairUnits || batteries > m_iBatteryPacks) return false;
		m_iRepairUnits -= repair;
		m_iBatteryPacks -= batteries;
		m_iRevision++;
		return true;
	}
}

class RICON_MaintenanceCommand
{
	int m_iActor, m_iDevice, m_iExpectedRevision, m_iExpectedStockRevision, m_iPart, m_iNowMs, m_iWorkMs;
	RICON_EMaintenanceAction m_eAction;
	bool m_bAllowed, m_bInReach, m_bToolReady;
}

//! Единственный владелец состояния устройства. Инвентарь меняется только после проверки обеих ревизий.
class RICON_EquipmentMaintenance
{
	static const int CONTRACT_VERSION = 1;
	protected int m_iDevice, m_iNowMs, m_iRevision = 1, m_iGeneration = 1, m_iSupplyId;
	protected int m_iAllowedRoles;
	protected bool m_bPowered, m_bRemoved;
	protected RICON_EEquipmentRole m_eRole;
	protected float m_fBatteryWh, m_fSupplyW;
	protected RICON_EEquipmentMode m_eMode;
	protected RICON_EEquipmentSupply m_eSupply;
	protected ref RICON_EquipmentPowerProfile m_Profile;
	protected ref map<int, ref RICON_EquipmentPartState> m_Parts = new map<int, ref RICON_EquipmentPartState>();

	bool Configure(int device, int nowMs, RICON_EquipmentPowerProfile profile, float batteryWh, int allowedRoles = 0)
	{
		if (m_Profile || device <= 0 || nowMs < 0 || !profile || !profile.IsValid() || !RICON_CablePath.ValidLoss(batteryWh)
			|| batteryWh > profile.m_fBatteryCapacityWh || allowedRoles < 0 || allowedRoles > 15) return false;
		m_iDevice = device;
		m_iNowMs = nowMs;
		m_Profile = profile.Copy();
		m_fBatteryWh = batteryWh;
		m_iAllowedRoles = allowedRoles;
		m_bPowered = batteryWh > m_Profile.m_fReserveWh;
		return true;
	}

	bool AddPart(int id, RICON_EEquipmentPart kind, float minimumHealth, float maximumLossDb, float coneDeg, int repairUnits)
	{
		if (!m_Profile || id <= 0 || !Mutable() || m_Parts.Contains(id) || kind < RICON_EEquipmentPart.WIRE_A || kind > RICON_EEquipmentPart.PORT
			|| !RICON_CablePath.ValidLoss(minimumHealth) || minimumHealth > 1 || !RICON_CablePath.ValidLoss(maximumLossDb)
			|| !RICON_CablePath.ValidLoss(coneDeg) || coneDeg > 180 || repairUnits <= 0) return false;
		RICON_EquipmentPartState part = new RICON_EquipmentPartState();
		part.m_eKind = kind; part.m_fMinimumHealth = minimumHealth; part.m_fMaximumLossDb = maximumLossDb;
		part.m_fConeDeg = coneDeg; part.m_iRepairUnits = repairUnits;
		m_Parts.Set(id, part);
		m_iRevision++;
		return true;
	}

	bool Advance(int nowMs)
	{
		if (!m_Profile || nowMs < m_iNowMs) return false;
		int elapsed = nowMs - m_iNowMs;
		m_iNowMs = nowMs;
		if (elapsed > 0 && m_bPowered && !ExternalReady())
			m_fBatteryWh = RICON_EquipmentPowerProfile.RemainingBatteryWh(m_fBatteryWh, m_Profile.DrawW(m_eMode), elapsed);
		RefreshPower();
		return true;
	}

	bool SetRole(int expectedRevision, RICON_EEquipmentRole role, bool scenarioAuthority, int nowMs)
	{
		if (!scenarioAuthority || !Advance(nowMs) || !Mutable() || expectedRevision != m_iRevision) return false;
		if (!IsRoleValid(role)) return false;
		if (role != RICON_EEquipmentRole.NONE && (m_iAllowedRoles & role) == 0) return false;
		if (role == m_eRole) return true;
		m_eRole = role;
		m_iRevision++;
		m_iGeneration++;
		return true;
	}

	static bool IsRoleValid(RICON_EEquipmentRole role)
	{
		return role == RICON_EEquipmentRole.NONE || role == RICON_EEquipmentRole.RELAY || role == RICON_EEquipmentRole.JAMMER
			|| role == RICON_EEquipmentRole.GATEWAY || role == RICON_EEquipmentRole.CELL_SITE;
	}

	bool Remove(int expectedRevision, bool scenarioAuthority, int nowMs)
	{
		if (!scenarioAuthority || !Advance(nowMs) || !Mutable() || expectedRevision != m_iRevision) return false;
		m_bRemoved = true;
		m_bPowered = false;
		m_eRole = RICON_EEquipmentRole.NONE;
		m_iRevision++;
		m_iGeneration++;
		return true;
	}

	bool SetMode(int expectedRevision, RICON_EEquipmentMode mode, int nowMs)
	{
		if (!Advance(nowMs) || expectedRevision != m_iRevision || !Mutable()
			|| mode < RICON_EEquipmentMode.IDLE || mode > RICON_EEquipmentMode.PORT) return false;
		if (mode == m_eMode) return true;
		m_eMode = mode;
		m_iRevision++;
		RefreshPower();
		return true;
	}

	bool SetSupply(int expectedRevision, RICON_EEquipmentSupply supply, int sourceId, float watts, int nowMs)
	{
		if (!Advance(nowMs) || expectedRevision != m_iRevision || !Mutable() || !RICON_CablePath.ValidLoss(watts)
			|| supply < RICON_EEquipmentSupply.BATTERY || supply > RICON_EEquipmentSupply.POE
			|| (supply == RICON_EEquipmentSupply.BATTERY && (sourceId != 0 || watts != 0))
			|| (supply != RICON_EEquipmentSupply.BATTERY && (sourceId <= 0 || watts <= 0))) return false;
		if (m_eSupply == supply && m_iSupplyId == sourceId && m_fSupplyW == watts) return true;
		m_eSupply = supply; m_iSupplyId = sourceId; m_fSupplyW = watts;
		m_iRevision++;
		RefreshPower();
		return true;
	}

	bool ObservePart(int expectedRevision, int partId, float health, float angleDeg, bool connected, int nowMs)
	{
		if (!Advance(nowMs) || expectedRevision != m_iRevision || !Mutable() || !RICON_CablePath.ValidLoss(health)
			|| health > 1 || !RICON_Num.IsFinite(angleDeg) || Math.AbsFloat(angleDeg) > 180) return false;
		RICON_EquipmentPartState part = m_Parts.Get(partId);
		if (!part || part.m_iRevision == int.MAX) return false;
		if (part.m_fHealth == health && part.m_fAngle == angleDeg && part.m_bConnected == connected) return true;
		part.m_fHealth = health; part.m_fAngle = angleDeg; part.m_bConnected = connected;
		ChangedPart(part);
		return true;
	}

	string Apply(RICON_MaintenanceCommand command, RICON_MaintenanceStock stock)
	{
		if (!command || command.m_iDevice != m_iDevice || !command.m_bAllowed || command.m_iActor <= 0) return "DENIED";
		if (!Advance(command.m_iNowMs) || command.m_iExpectedRevision != m_iRevision || !Mutable()) return "STALE";
		if (!command.m_bInReach || !command.m_bToolReady || command.m_iWorkMs < 1) return "NOT_READY";
		if (command.m_eAction == RICON_EMaintenanceAction.REPLACE_BATTERY)
		{
			if (m_fBatteryWh == m_Profile.m_fBatteryCapacityWh) return "NO_WORK";
			if (!stock || !stock.Consume(command.m_iExpectedStockRevision, 0, 1)) return "STOCK_CONFLICT";
			m_fBatteryWh = m_Profile.m_fBatteryCapacityWh;
			m_iRevision++;
			RefreshPower();
			return "OK";
		}
		RICON_EquipmentPartState part = m_Parts.Get(command.m_iPart);
		if (!part || part.m_iRevision == int.MAX) return "UNKNOWN_PART";
		if (command.m_eAction == RICON_EMaintenanceAction.ALIGN)
		{
			if (part.m_eKind != RICON_EEquipmentPart.OPTICAL_HEAD || !part.m_bConnected || part.m_fHealth <= 0) return "NOT_READY";
			if (part.m_fAngle == 0) return "NO_WORK";
			part.m_fAngle = 0;
		}
		else if (command.m_eAction == RICON_EMaintenanceAction.REPAIR)
		{
			if (part.m_fHealth == 1 && part.m_bConnected) return "NO_WORK";
			if (!stock || !stock.Consume(command.m_iExpectedStockRevision, part.m_iRepairUnits, 0)) return "STOCK_CONFLICT";
			part.m_fHealth = 1;
			part.m_bConnected = true;
		}
		else return "INVALID_ACTION";
		ChangedPart(part);
		return "OK";
	}

	int Device() { return m_iDevice; }
	int Revision() { return m_iRevision; }
	int Generation() { return m_iGeneration; }
	int NowMs() { return m_iNowMs; }
	bool Powered() { return m_bPowered; }
	bool Removed() { return m_bRemoved; }
	RICON_EEquipmentRole ActiveRole()
	{
		if (!m_bPowered) return RICON_EEquipmentRole.NONE;
		return m_eRole;
	}
	float BatteryWh() { return m_fBatteryWh; }
	int SupplyId()
	{
		int id;
		if (ExternalReady()) id = m_iSupplyId;
		return id;
	}

	bool ProjectNode(RICON_MeshNode node)
	{
		if (!m_Profile || !node || node.m_iNodeId != m_iDevice) return false;
		node.m_iGeneration = m_iGeneration;
		node.m_bPowered = m_bPowered;
		node.m_bAlive = !m_bRemoved;
		return true;
	}

	int PartRevision(int id)
	{
		RICON_EquipmentPartState part = m_Parts.Get(id);
		if (part) return part.m_iRevision;
		return 0;
	}

	bool PartUsable(int id)
	{
		RICON_EquipmentPartState part = m_Parts.Get(id);
		return !m_bRemoved && part && part.Usable();
	}

	bool AntennaLoss(int id, out float lossDb)
	{
		lossDb = 0;
		RICON_EquipmentPartState part = m_Parts.Get(id);
		if (!m_bPowered || !part || part.m_eKind != RICON_EEquipmentPart.ANTENNA || !part.Usable()) return false;
		lossDb = (1 - part.m_fHealth) * part.m_fMaximumLossDb;
		return true;
	}

	bool ApplyCablePart(int id, RICON_CableSegment segment)
	{
		RICON_EquipmentPartState part = m_Parts.Get(id);
		if (!segment || !part || part.m_eKind != RICON_EEquipmentPart.FIBER) return false;
		segment.m_bIntact = !m_bRemoved && part.Usable();
		segment.m_fDamageLossDb = (1 - part.m_fHealth) * part.m_fMaximumLossDb;
		segment.m_iStateRevision = part.m_iRevision;
		return true;
	}

	bool ApplyWirePair(int idA, int idB, RICON_WiredLineState line)
	{
		RICON_EquipmentPartState a = m_Parts.Get(idA), b = m_Parts.Get(idB);
		if (!line || !a || !b || a.m_eKind != RICON_EEquipmentPart.WIRE_A || b.m_eKind != RICON_EEquipmentPart.WIRE_B) return false;
		line.m_bWireAIntact = !m_bRemoved && a.Usable();
		line.m_bWireBIntact = !m_bRemoved && b.Usable();
		return true;
	}

	protected bool Mutable() { return !m_bRemoved && m_iRevision < int.MAX - 1 && m_iGeneration < int.MAX - 1; }
	protected bool ExternalReady() { return !m_bRemoved && m_Profile && m_iSupplyId > 0 && m_fSupplyW >= m_Profile.DrawW(m_eMode); }

	protected void RefreshPower()
	{
		bool powered = !m_bRemoved && (ExternalReady() || m_fBatteryWh > m_Profile.m_fReserveWh);
		if (powered == m_bPowered) return;
		m_bPowered = powered;
		if (m_iRevision < int.MAX) m_iRevision++;
		if (m_iGeneration < int.MAX) m_iGeneration++;
	}

	protected void ChangedPart(RICON_EquipmentPartState part)
	{
		part.m_iRevision++;
		m_iRevision++;
	}
}

class RICON_ReflectometerReading
{
	bool m_bKnown;
	int m_iLineRevision;
	float m_fFromM, m_fToM;

	static RICON_ReflectometerReading Estimate(bool allowed, int observedRevision, int currentRevision,
		float roundTripMs, float propagationMPerMs, float uncertaintyM, float lineLengthM)
	{
		RICON_ReflectometerReading result = new RICON_ReflectometerReading();
		if (!allowed || observedRevision <= 0 || currentRevision != observedRevision || !RICON_CablePath.ValidLoss(roundTripMs)
			|| !RICON_CablePath.ValidLoss(propagationMPerMs) || propagationMPerMs == 0 || !RICON_CablePath.ValidLoss(uncertaintyM)
			|| uncertaintyM <= 0 || !RICON_CablePath.ValidLoss(lineLengthM) || lineLengthM <= 0) return result;
		float distance = roundTripMs * 0.5 * propagationMPerMs;
		if (!RICON_Num.IsFinite(distance) || distance - uncertaintyM > lineLengthM) return result;
		result.m_bKnown = true;
		result.m_iLineRevision = observedRevision;
		result.m_fFromM = Math.Max(0.0, distance - uncertaintyM);
		result.m_fToM = Math.Min(lineLengthM, distance + uncertaintyM);
		return result;
	}
}
