//! Pure configuration boundary. A type defines capabilities, an instance requests settings.
//! Mount, inventory placement and vehicle ownership are observations, outside this contract.
enum RICON_EInformationMedium
{
	RADIO = 1,
	WIFI,
	BLUETOOTH,
	WIRED,
	OPTICAL
}

enum RICON_EDeviceConfigurationCode
{
	INVALID_TYPE = 0,
	TYPE_MISMATCH,
	INVALID_SETTINGS,
	OUTSIDE_LIMITS,
	ALLOWED,
	OPTIMAL_BAND
}

class RICON_DeviceTypeProfile
{
	RICON_EInformationMedium m_eMedium;
	string m_sTypeId;
	float m_fMaxReachM; //!< Equipment ceiling, not a propagation result.
	float m_fMaxRateBps; //!< Configured data rate ceiling. Zero means no packet rate is configured.

	protected static bool Within(float value, float lower, float upper)
	{
		return RICON_Num.IsFinite(value) && value >= lower && value <= upper;
	}

	protected static bool ValidRange(float lower, float upper)
	{
		return RICON_Num.IsFinite(lower) && RICON_Num.IsFinite(upper) && lower <= upper;
	}

	protected RICON_EDeviceConfigurationCode CheckCommon(RICON_EInformationMedium medium, string typeId,
		float reachM, float rateBps)
	{
		if (m_sTypeId.IsEmpty() || !RICON_Num.IsFinite(m_fMaxReachM) || m_fMaxReachM <= 0
			|| !RICON_Num.IsFinite(m_fMaxRateBps) || m_fMaxRateBps < 0)
			return RICON_EDeviceConfigurationCode.INVALID_TYPE;
		if (medium != m_eMedium || typeId != m_sTypeId) return RICON_EDeviceConfigurationCode.TYPE_MISMATCH;
		if (!RICON_Num.IsFinite(reachM) || reachM <= 0 || !RICON_Num.IsFinite(rateBps) || rateBps < 0)
			return RICON_EDeviceConfigurationCode.INVALID_SETTINGS;
		if (reachM > m_fMaxReachM || rateBps > m_fMaxRateBps)
			return RICON_EDeviceConfigurationCode.OUTSIDE_LIMITS;
		return RICON_EDeviceConfigurationCode.ALLOWED;
	}
}

class RICON_RfDeviceTypeProfile : RICON_DeviceTypeProfile
{
	float m_fMinMHz, m_fMaxMHz, m_fOptimalMinMHz, m_fOptimalMaxMHz;
	float m_fMaxTxBandwidthHz, m_fMaxRxBandwidthHz;
	float m_fMaxTxPowerDbm, m_fMaxRxNoiseFigureDb;
	float m_fMinSensitivityDbm, m_fMaxSensitivityDbm;
	float m_fMinRequiredSinrDb, m_fMaxRequiredSinrDb;
	float m_fMaxAdjacentRejectionDb;

	RICON_EDeviceConfigurationCode Check(RICON_EInformationMedium medium, string typeId,
		RICON_RadioRfProfile rf, float txBandwidthHz, float reachM, float rateBps, float adjacentRejectionDb)
	{
		if ((m_eMedium != RICON_EInformationMedium.RADIO && m_eMedium != RICON_EInformationMedium.WIFI
			&& m_eMedium != RICON_EInformationMedium.BLUETOOTH) || !ValidRange(m_fMinMHz, m_fMaxMHz)
			|| m_fMinMHz <= 0 || m_fMaxMHz == m_fMinMHz
			|| !ValidRange(m_fOptimalMinMHz, m_fOptimalMaxMHz)
			|| m_fOptimalMinMHz < m_fMinMHz || m_fOptimalMaxMHz > m_fMaxMHz
			|| !RICON_Num.IsFinite(m_fMaxTxBandwidthHz) || m_fMaxTxBandwidthHz <= 0
			|| !RICON_Num.IsFinite(m_fMaxRxBandwidthHz) || m_fMaxRxBandwidthHz <= 0
			|| !RICON_Num.IsFinite(m_fMaxTxPowerDbm)
			|| !ValidRange(0, m_fMaxRxNoiseFigureDb) || !ValidRange(0, m_fMaxAdjacentRejectionDb)
			|| !ValidRange(m_fMinSensitivityDbm, m_fMaxSensitivityDbm)
			|| !ValidRange(m_fMinRequiredSinrDb, m_fMaxRequiredSinrDb))
			return RICON_EDeviceConfigurationCode.INVALID_TYPE;

		RICON_EDeviceConfigurationCode common = CheckCommon(medium, typeId, reachM, rateBps);
		if (common != RICON_EDeviceConfigurationCode.ALLOWED) return common;
		if (!rf || !RICON_RadioQueryBuilder.IsValidProfile(rf) || !RICON_Num.IsFinite(txBandwidthHz)
			|| txBandwidthHz <= 0 || !RICON_Num.IsFinite(adjacentRejectionDb) || adjacentRejectionDb < 0)
			return RICON_EDeviceConfigurationCode.INVALID_SETTINGS;
		float halfMHz = Math.Max(txBandwidthHz, rf.m_fRxBandwidthHz) / 2000000.0;
		float lowMHz = rf.m_fFrequencyMHz - halfMHz, highMHz = rf.m_fFrequencyMHz + halfMHz;
		if (!Within(lowMHz, m_fMinMHz, m_fMaxMHz) || !Within(highMHz, m_fMinMHz, m_fMaxMHz)
			|| txBandwidthHz > m_fMaxTxBandwidthHz || rf.m_fRxBandwidthHz > m_fMaxRxBandwidthHz
			|| rf.m_fTxPowerDbm > m_fMaxTxPowerDbm || rf.m_fRxNoiseFigureDb > m_fMaxRxNoiseFigureDb
			|| adjacentRejectionDb > m_fMaxAdjacentRejectionDb
			|| (rf.m_bHasRxSensitivity && !Within(rf.m_fRxSensitivityDbm, m_fMinSensitivityDbm, m_fMaxSensitivityDbm))
			|| (rf.m_bHasRequiredSinr && !Within(rf.m_fRequiredSinrDb, m_fMinRequiredSinrDb, m_fMaxRequiredSinrDb)))
			return RICON_EDeviceConfigurationCode.OUTSIDE_LIMITS;

		if (lowMHz >= m_fOptimalMinMHz && highMHz <= m_fOptimalMaxMHz)
			return RICON_EDeviceConfigurationCode.OPTIMAL_BAND;
		return RICON_EDeviceConfigurationCode.ALLOWED;
	}
}

class RICON_WiredDeviceTypeProfile : RICON_DeviceTypeProfile
{
	string m_sLineProfileId;

	RICON_EDeviceConfigurationCode Check(RICON_EInformationMedium medium, string typeId, string lineProfileId,
		float reachM, float rateBps)
	{
		if (m_eMedium != RICON_EInformationMedium.WIRED || m_sLineProfileId.IsEmpty())
			return RICON_EDeviceConfigurationCode.INVALID_TYPE;
		RICON_EDeviceConfigurationCode common = CheckCommon(medium, typeId, reachM, rateBps);
		if (common != RICON_EDeviceConfigurationCode.ALLOWED) return common;
		if (lineProfileId != m_sLineProfileId) return RICON_EDeviceConfigurationCode.TYPE_MISMATCH;
		return RICON_EDeviceConfigurationCode.ALLOWED;
	}
}

class RICON_OpticalDeviceTypeProfile : RICON_DeviceTypeProfile
{
	float m_fMinWavelengthNm, m_fMaxWavelengthNm;
	float m_fMaxTxPowerDbm, m_fMinSensitivityDbm, m_fMaxSensitivityDbm;

	RICON_EDeviceConfigurationCode Check(RICON_EInformationMedium medium, string typeId, float reachM, float rateBps,
		float wavelengthNm, float txPowerDbm, float sensitivityDbm)
	{
		if (m_eMedium != RICON_EInformationMedium.OPTICAL || m_fMinWavelengthNm <= 0
			|| !ValidRange(m_fMinWavelengthNm, m_fMaxWavelengthNm) || !RICON_Num.IsFinite(m_fMaxTxPowerDbm)
			|| !ValidRange(m_fMinSensitivityDbm, m_fMaxSensitivityDbm))
			return RICON_EDeviceConfigurationCode.INVALID_TYPE;
		RICON_EDeviceConfigurationCode common = CheckCommon(medium, typeId, reachM, rateBps);
		if (common != RICON_EDeviceConfigurationCode.ALLOWED) return common;
		if (!RICON_Num.IsFinite(wavelengthNm) || wavelengthNm <= 0 || !RICON_Num.IsFinite(txPowerDbm)
			|| !RICON_Num.IsFinite(sensitivityDbm))
			return RICON_EDeviceConfigurationCode.INVALID_SETTINGS;
		if (!Within(wavelengthNm, m_fMinWavelengthNm, m_fMaxWavelengthNm) || txPowerDbm > m_fMaxTxPowerDbm
			|| !Within(sensitivityDbm, m_fMinSensitivityDbm, m_fMaxSensitivityDbm))
			return RICON_EDeviceConfigurationCode.OUTSIDE_LIMITS;
		return RICON_EDeviceConfigurationCode.ALLOWED;
	}
}
