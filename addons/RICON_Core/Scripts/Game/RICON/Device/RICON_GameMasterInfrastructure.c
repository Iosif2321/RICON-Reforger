enum RICON_EGmRfField
{
	JAMMER_ENABLED,
	JAMMER_FREQUENCY,
	JAMMER_BANDWIDTH,
	JAMMER_POWER,
	JAMMER_GAIN,
	JAMMER_RADIUS,
	RELAY_ENABLED,
	RELAY_INPUT,
	RELAY_OUTPUT,
	RELAY_POWER,
	RELAY_STOCK_RANGE,
	JAMMER_MODE,
	RELAY_MODE
}

//! Режимы работы постановщика помех РЭБ (Ф-09): прицельное, заградительное (мультидиапазон), скользящее.
enum RICON_EJammerMode
{
	SPOT = 0,
	BARRAGE = 1,
	SWEEP = 2
}

// One server-side role per selected entity. The entity remains the live position/ownership witness.
class RICON_GmJammerRole
{
	int m_iId;
	bool m_bEnabled;
	RICON_EJammerMode m_eMode = RICON_EJammerMode.SPOT;
	float m_fFrequencyMHz = 38;
	float m_fBandwidthKHz = 250;
	float m_fPowerDbm = 30;
	float m_fGainDbi;
	float m_fRadiusM;
	float m_fSweepMinMHz = 30;
	float m_fSweepMaxMHz = 88;
	int m_iSweepPeriodMs = 1000;
	ref array<ref RICON_RfNoiseBand> m_aExtraBands = {};

	void RICON_GmJammerRole(IEntity target)
	{
		if (target && target.FindComponent(RICON_JammerComponent)) m_fRadiusM = 500;
	}

	static bool IsTarget(IEntity entity)
	{
		if (!entity || entity.IsDeleted() || !entity.GetWorld() || entity.GetWorld().IsEditMode())
			return false;
		// Разрешаем пехотные рюкзаки РЭБ и носимые глушилки с явным RICON_JammerComponent (Ф-09)
		if (entity.FindComponent(RICON_JammerComponent))
			return true;
		return !ChimeraCharacter.Cast(entity) && !SCR_AIGroup.Cast(entity)
			&& (Vehicle.Cast(entity) || SCR_DestructibleBuildingEntity.Cast(entity) || !entity.FindComponent(InventoryItemComponent));
	}

	bool SetField(RICON_EGmRfField field, float value)
	{
		if (!RICON_Num.IsFinite(value)) return false;
		switch (field)
		{
			case RICON_EGmRfField.JAMMER_ENABLED: m_bEnabled = value >= 0.5; return true;
			case RICON_EGmRfField.JAMMER_FREQUENCY:
				if (value < 1.5 || value > 30000.0) return false;
				m_fFrequencyMHz = value; return true;
			case RICON_EGmRfField.JAMMER_BANDWIDTH:
				if (value < 1.0 || value > 500000.0) return false;
				m_fBandwidthKHz = value; return true;
			case RICON_EGmRfField.JAMMER_POWER:
				if (value < -30 || value > 70) return false;
				m_fPowerDbm = value; return true;
			case RICON_EGmRfField.JAMMER_GAIN:
				if (value < -20 || value > 30) return false;
				m_fGainDbi = value; return true;
			case RICON_EGmRfField.JAMMER_RADIUS:
				if (value < 0 || value > 50000) return false;
				m_fRadiusM = value; return true;
			case RICON_EGmRfField.JAMMER_MODE:
				int jm = Math.Round(value);
				if (jm == RICON_EJammerMode.BARRAGE)
				{
					m_eMode = RICON_EJammerMode.BARRAGE;
					if (m_aExtraBands.IsEmpty())
					{
						AddExtraBand(1575.42, 2000.0);
						AddExtraBand(2412.0, 20000.0);
						AddExtraBand(5800.0, 40000.0);
					}
					return true;
				}
				if (jm == RICON_EJammerMode.SWEEP)
					return ConfigureSweep(30.0, 88.0, Math.Max(5.0, m_fBandwidthKHz), 1000);
				m_eMode = RICON_EJammerMode.SPOT;
				return true;
		}
		return false;
	}

	bool AddExtraBand(float freqMHz, float bwKHz)
	{
		if (!RICON_Num.IsFinite(freqMHz) || freqMHz < 1.5 || freqMHz > 30000.0
			|| !RICON_Num.IsFinite(bwKHz) || bwKHz < 1.0 || bwKHz > 500000.0)
			return false;

		float bwHz = bwKHz * 1000.0;
		float dummyOverlap, dummyCentre;
		if (!RICON_RxEnvironmentService.TryOverlapHz(m_fFrequencyMHz, m_fBandwidthKHz * 1000.0, freqMHz, bwHz, dummyOverlap, dummyCentre)
			|| dummyOverlap > 0.0)
			return false;

		foreach (RICON_RfNoiseBand existing : m_aExtraBands)
		{
			if (!RICON_RxEnvironmentService.TryOverlapHz(existing.m_fFrequencyMHz, existing.m_fBandwidthHz, freqMHz, bwHz, dummyOverlap, dummyCentre)
				|| dummyOverlap > 0.0)
				return false;
		}

		RICON_RfNoiseBand extra = new RICON_RfNoiseBand();
		extra.m_fFrequencyMHz = freqMHz;
		extra.m_fBandwidthHz = bwHz;
		m_aExtraBands.Insert(extra);
		m_eMode = RICON_EJammerMode.BARRAGE;
		return true;
	}

	bool ConfigureSweep(float minMHz, float maxMHz, float bwKHz, int periodMs)
	{
		if (!RICON_Num.IsFinite(minMHz) || !RICON_Num.IsFinite(maxMHz) || minMHz < 1.5 || maxMHz <= minMHz || maxMHz > 30000.0
			|| !RICON_Num.IsFinite(bwKHz) || bwKHz < 1.0 || bwKHz > 500000.0 || periodMs < 50)
			return false;

		m_eMode = RICON_EJammerMode.SWEEP;
		m_fSweepMinMHz = minMHz;
		m_fSweepMaxMHz = maxMHz;
		m_fBandwidthKHz = bwKHz;
		m_iSweepPeriodMs = periodMs;
		m_fFrequencyMHz = minMHz;
		return true;
	}

	float ReadField(RICON_EGmRfField field)
	{
		switch (field)
		{
			case RICON_EGmRfField.JAMMER_ENABLED: return m_bEnabled;
			case RICON_EGmRfField.JAMMER_FREQUENCY: return m_fFrequencyMHz;
			case RICON_EGmRfField.JAMMER_BANDWIDTH: return m_fBandwidthKHz;
			case RICON_EGmRfField.JAMMER_POWER: return m_fPowerDbm;
			case RICON_EGmRfField.JAMMER_GAIN: return m_fGainDbi;
			case RICON_EGmRfField.JAMMER_RADIUS: return m_fRadiusM;
			case RICON_EGmRfField.JAMMER_MODE: return m_eMode;
		}
		return 0;
	}

	RICON_RfNoiseEmitter ReadEmission(vector origin, int nowMs = 0)
	{
		RICON_RfNoiseEmitter emission = new RICON_RfNoiseEmitter();
		emission.m_iEmissionId = m_iId;
		emission.m_bActive = m_bEnabled;
		emission.m_vAntennaPos = origin;
		emission.m_fTotalPowerDbm = m_fPowerDbm;
		emission.m_fTxGainDbi = m_fGainDbi;

		RICON_RfNoiseBand band = new RICON_RfNoiseBand();
		if (m_eMode == RICON_EJammerMode.SWEEP && m_iSweepPeriodMs > 0 && m_fSweepMaxMHz > m_fSweepMinMHz)
		{
			int safeNow = nowMs;
			if (safeNow < 0) safeNow = 0;
			int cycles = safeNow / m_iSweepPeriodMs;
			int rem = safeNow - cycles * m_iSweepPeriodMs;
			float phase = rem / (1.0 * m_iSweepPeriodMs);
			band.m_fFrequencyMHz = m_fSweepMinMHz + (m_fSweepMaxMHz - m_fSweepMinMHz) * phase;
		}
		else
		{
			band.m_fFrequencyMHz = m_fFrequencyMHz;
		}
		band.m_fBandwidthHz = m_fBandwidthKHz * 1000.0;
		emission.m_aBands.Insert(band);

		if (m_eMode == RICON_EJammerMode.BARRAGE)
		{
			foreach (RICON_RfNoiseBand extra : m_aExtraBands)
			{
				RICON_RfNoiseBand copyBand = new RICON_RfNoiseBand();
				copyBand.m_fFrequencyMHz = extra.m_fFrequencyMHz;
				copyBand.m_fBandwidthHz = extra.m_fBandwidthHz;
				emission.m_aBands.Insert(copyBand);
			}
		}
		return emission;
	}
}

[BaseContainerProps()]
class RICON_GmRfEditorAttribute : SCR_BaseValueListEditorAttribute
{
	[Attribute("0", UIWidgets.ComboBox, "RICON field", enums: ParamEnumArray.FromEnum(RICON_EGmRfField))]
	protected RICON_EGmRfField m_eField;

	override bool IsServer() { return true; }

	protected IEntity ReadEntity(Managed item)
	{
		SCR_EditableEntityComponent editable = SCR_EditableEntityComponent.Cast(item);
		if (!editable) return null;
		return editable.GetOwner();
	}

	override SCR_BaseEditorAttributeVar ReadVariable(Managed item, SCR_AttributesManagerEditorComponent manager)
	{
		if (!manager) return null;
		IEntity entity = ReadEntity(item);
		if (!RICON_GmJammerRole.IsTarget(entity)) return null;
		RICON_RelayStationComponent station = RICON_RelayStationComponent.Cast(entity.FindComponent(RICON_RelayStationComponent));
		bool isRelayField = (m_eField >= RICON_EGmRfField.RELAY_ENABLED && m_eField <= RICON_EGmRfField.RELAY_STOCK_RANGE)
			|| m_eField == RICON_EGmRfField.RELAY_MODE;
		if (isRelayField)
		{
			if (!station) return null;
			return SCR_BaseEditorAttributeVar.CreateFloat(station.ReadGmField(m_eField));
		}
		RICON_GameRadioManagerComponent radio = RICON_GameRadioManagerComponent.FindGmManager();
		if (!radio) return null;
		return SCR_BaseEditorAttributeVar.CreateFloat(radio.ReadGmJammerField(entity, m_eField));
	}

	override void WriteVariable(Managed item, SCR_BaseEditorAttributeVar var, SCR_AttributesManagerEditorComponent manager, int playerID)
	{
		if (!var || !manager || !RICON_CommsManagerComponent.IsAuthority()) return;
		SCR_EditorModeEntity mode = SCR_EditorModeEntity.Cast(manager.GetOwner());
		if (!mode || mode.GetModeType() != EEditorMode.EDIT || !mode.GetManager() || mode.GetManager().GetPlayerID() != playerID) return;
		IEntity entity = ReadEntity(item);
		if (!RICON_GmJammerRole.IsTarget(entity)) return;
		bool isRelayField = (m_eField >= RICON_EGmRfField.RELAY_ENABLED && m_eField <= RICON_EGmRfField.RELAY_STOCK_RANGE)
			|| m_eField == RICON_EGmRfField.RELAY_MODE;
		if (isRelayField)
		{
			RICON_RelayStationComponent station = RICON_RelayStationComponent.Cast(entity.FindComponent(RICON_RelayStationComponent));
			if (station) station.WriteGmField(m_eField, var.GetFloat());
			return;
		}
		RICON_GameRadioManagerComponent radio = RICON_GameRadioManagerComponent.FindGmManager();
		if (radio) radio.WriteGmJammerField(entity, m_eField, var.GetFloat());
	}
}

[BaseContainerProps()]
class RICON_GmJammerEnabledAttribute : RICON_GmRfEditorAttribute {}
[BaseContainerProps()]
class RICON_GmJammerFrequencyAttribute : RICON_GmRfEditorAttribute {}
[BaseContainerProps()]
class RICON_GmJammerBandwidthAttribute : RICON_GmRfEditorAttribute {}
[BaseContainerProps()]
class RICON_GmJammerPowerAttribute : RICON_GmRfEditorAttribute {}
[BaseContainerProps()]
class RICON_GmJammerGainAttribute : RICON_GmRfEditorAttribute {}
[BaseContainerProps()]
class RICON_GmJammerRadiusAttribute : RICON_GmRfEditorAttribute {}
[BaseContainerProps()]
class RICON_GmRelayEnabledAttribute : RICON_GmRfEditorAttribute {}
[BaseContainerProps()]
class RICON_GmRelayInputAttribute : RICON_GmRfEditorAttribute {}
[BaseContainerProps()]
class RICON_GmRelayOutputAttribute : RICON_GmRfEditorAttribute {}
[BaseContainerProps()]
class RICON_GmRelayPowerAttribute : RICON_GmRfEditorAttribute {}
[BaseContainerProps()]
class RICON_GmRelayStockRangeAttribute : RICON_GmRfEditorAttribute {}
[BaseContainerProps()]
class RICON_GmJammerModeAttribute : RICON_GmRfEditorAttribute {}
[BaseContainerProps()]
class RICON_GmRelayModeAttribute : RICON_GmRfEditorAttribute {}
