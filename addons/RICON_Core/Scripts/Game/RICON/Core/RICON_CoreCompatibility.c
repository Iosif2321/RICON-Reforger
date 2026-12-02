enum RICON_ECoreFamily
{
	MESH_TRANSPORT = 1,
	MESSAGE_POLICY = 2,
	VOICE_PRESENTATION = 4,
	EQUIPMENT = 8
}

class RICON_CoreContractRow
{
	RICON_ECoreFamily m_eFamily;
	int m_iVersion;

	void RICON_CoreContractRow(RICON_ECoreFamily family, int version)
	{
		m_eFamily = family;
		m_iVersion = version;
	}
}

//! Семейства проверяются независимо от версии пакета мода и нумерации ранее принятых RPC.
class RICON_CoreCompatibility
{
	static const int REQUIRED_CORE_FAMILIES = 15;

	static int Version(RICON_ECoreFamily family)
	{
		switch (family)
		{
			case RICON_ECoreFamily.MESH_TRANSPORT: return RICON_MeshDeliveryQueue.CONTRACT_VERSION;
			case RICON_ECoreFamily.MESSAGE_POLICY: return RICON_MessagePolicy.CONTRACT_VERSION;
			case RICON_ECoreFamily.VOICE_PRESENTATION: return RICON_RxVoicePresentation.CONTRACT_VERSION;
			case RICON_ECoreFamily.EQUIPMENT: return RICON_EquipmentMaintenance.CONTRACT_VERSION;
		}
		return 0;
	}
	static string CheckManifest(array<ref RICON_CoreContractRow> contracts, int required = REQUIRED_CORE_FAMILIES)
	{
		if (!contracts || required <= 0 || (required & REQUIRED_CORE_FAMILIES) != required) return "INVALID_MANIFEST";
		int seen;
		foreach (RICON_CoreContractRow contract : contracts)
		{
			if (!contract) return "INVALID_MANIFEST";
			int version = Version(contract.m_eFamily);
			if (version == 0) return "UNKNOWN_FAMILY";
			if ((seen & contract.m_eFamily) != 0) return "DUPLICATE_FAMILY";
			if (version != contract.m_iVersion) return "UNSUPPORTED_VERSION";
			seen = seen | contract.m_eFamily;
		}
		if ((seen & required) != required) return "MISSING_FAMILY";
		return "OK";
	}
}

class RICON_EquipmentSnapshot
{
	int m_iVersion, m_iEpoch, m_iDevice, m_iRevision, m_iGeneration, m_iTimeMs, m_iSupply;
	bool m_bPowered, m_bRemoved;
	float m_fBatteryWh;
	RICON_EEquipmentRole m_eActiveRole;

	static RICON_EquipmentSnapshot Capture(int epoch, RICON_EquipmentMaintenance equipment)
	{
		if (epoch <= 0 || !equipment || equipment.Device() <= 0) return null;
		RICON_EquipmentSnapshot snapshot = new RICON_EquipmentSnapshot();
		snapshot.m_iVersion = RICON_EquipmentMaintenance.CONTRACT_VERSION;
		snapshot.m_iEpoch = epoch;
		snapshot.m_iDevice = equipment.Device();
		snapshot.m_iRevision = equipment.Revision();
		snapshot.m_iGeneration = equipment.Generation();
		snapshot.m_iTimeMs = equipment.NowMs();
		snapshot.m_iSupply = equipment.SupplyId();
		snapshot.m_bPowered = equipment.Powered();
		snapshot.m_bRemoved = equipment.Removed();
		snapshot.m_fBatteryWh = equipment.BatteryWh();
		snapshot.m_eActiveRole = equipment.ActiveRole();
		return snapshot;
	}

	RICON_EquipmentSnapshot Copy()
	{
		RICON_EquipmentSnapshot copy = new RICON_EquipmentSnapshot();
		copy.m_iVersion = m_iVersion; copy.m_iEpoch = m_iEpoch; copy.m_iDevice = m_iDevice;
		copy.m_iRevision = m_iRevision; copy.m_iGeneration = m_iGeneration; copy.m_iTimeMs = m_iTimeMs; copy.m_iSupply = m_iSupply;
		copy.m_bPowered = m_bPowered; copy.m_bRemoved = m_bRemoved; copy.m_fBatteryWh = m_fBatteryWh; copy.m_eActiveRole = m_eActiveRole;
		return copy;
	}
}

//! Снимок для позднего читателя. Отказ оставляет последнее полностью принятое состояние.
class RICON_EquipmentSnapshotView
{
	protected int m_iEpoch, m_iDevice;
	protected ref RICON_EquipmentSnapshot m_Current;

	void RICON_EquipmentSnapshotView(int epoch, int device) { m_iEpoch = epoch; m_iDevice = device; }

	string Apply(RICON_EquipmentSnapshot incoming)
	{
		if (!incoming || m_iEpoch <= 0 || m_iDevice <= 0 || incoming.m_iEpoch != m_iEpoch || incoming.m_iDevice != m_iDevice) return "SCOPE_MISMATCH";
		if (incoming.m_iVersion != RICON_CoreCompatibility.Version(RICON_ECoreFamily.EQUIPMENT)) return "UNSUPPORTED_VERSION";
		if (incoming.m_iRevision <= 0 || incoming.m_iGeneration <= 0 || incoming.m_iGeneration > incoming.m_iRevision
			|| incoming.m_iTimeMs < 0 || incoming.m_iSupply < 0 || !RICON_CablePath.ValidLoss(incoming.m_fBatteryWh)
			|| !RICON_EquipmentMaintenance.IsRoleValid(incoming.m_eActiveRole)
			|| (!incoming.m_bPowered && (incoming.m_iSupply > 0 || incoming.m_eActiveRole != RICON_EEquipmentRole.NONE))
			|| (incoming.m_bRemoved && incoming.m_bPowered)) return "INVALID_STATE";
		if (m_Current)
		{
			if (incoming.m_iTimeMs < m_Current.m_iTimeMs || incoming.m_iRevision < m_Current.m_iRevision
				|| incoming.m_iGeneration < m_Current.m_iGeneration || (m_Current.m_bRemoved && !incoming.m_bRemoved)) return "STALE";
			if (incoming.m_iGeneration == m_Current.m_iGeneration
				&& (incoming.m_bPowered != m_Current.m_bPowered || incoming.m_bRemoved != m_Current.m_bRemoved
					|| incoming.m_eActiveRole != m_Current.m_eActiveRole)) return "CONFLICT";
			if (incoming.m_iRevision == m_Current.m_iRevision)
			{
				if (incoming.m_iGeneration != m_Current.m_iGeneration || incoming.m_bPowered != m_Current.m_bPowered
					|| incoming.m_bRemoved != m_Current.m_bRemoved || incoming.m_iSupply != m_Current.m_iSupply
					|| incoming.m_eActiveRole != m_Current.m_eActiveRole || incoming.m_fBatteryWh > m_Current.m_fBatteryWh) return "CONFLICT";
				if (incoming.m_iTimeMs == m_Current.m_iTimeMs)
				{
					if (incoming.m_fBatteryWh != m_Current.m_fBatteryWh) return "CONFLICT";
					return "DUPLICATE";
				}
			}
		}
		m_Current = incoming.Copy();
		return "OK";
	}

	RICON_EquipmentSnapshot Read()
	{
		if (!m_Current) return null;
		return m_Current.Copy();
	}
}
