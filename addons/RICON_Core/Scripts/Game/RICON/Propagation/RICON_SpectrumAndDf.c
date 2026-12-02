//! Спектроанализ и радиопеленгация всех радиоизлучающих стандартов (Ф-11).
//! Проводные и оптические каналы (WIRED_OR_OPTICAL) полностью радиопрозрачны и не обнаруживаются.

enum RICON_EEmissionStandard
{
	RADIO_HF_VHF_UHF = 0,
	CW_RTTY_TELEGRAPH = 1,
	MESH_MANET = 2,
	CELLULAR_4G_5G = 3,
	WIFI_AP = 4,
	BLUETOOTH_BLE = 5,
	SATCOM_UPLINK = 6,
	EW_JAMMER = 7,
	WIRED_OR_OPTICAL = 8
}

//! Описание излучателя (или защищённой проводной/ВОЛС линии) для пассивного сканера спектра и пеленгатора.
class RICON_RadioEmitterDescriptor
{
	int m_iEmitterId;
	RICON_EEmissionStandard m_eStandard;
	vector m_vPos;
	float m_fFrequencyMHz;
	float m_fBandwidthHz = 25000.0;
	float m_fTxPowerDbm;
	float m_fTxGainDbi;
	bool m_bActive = true;

	void RICON_RadioEmitterDescriptor(int id = 0, RICON_EEmissionStandard std = RICON_EEmissionStandard.RADIO_HF_VHF_UHF,
		vector pos = "0 0 0", float freqMHz = 38.0, float bwHz = 25000.0, float txPowerDbm = 30.0,
		float txGainDbi = 0.0, bool active = true)
	{
		m_iEmitterId = id;
		m_eStandard = std;
		m_vPos = pos;
		m_fFrequencyMHz = freqMHz;
		m_fBandwidthHz = bwHz;
		m_fTxPowerDbm = txPowerDbm;
		m_fTxGainDbi = txGainDbi;
		m_bActive = active;
	}
}

//! Одна отметка на спектрограмме и азимут пеленга на источник.
class RICON_SpectrumDetection
{
	int m_iEmitterId;
	RICON_EEmissionStandard m_eStandard;
	float m_fFrequencyMHz;
	float m_fBandwidthHz;
	float m_fRxPowerDbm;
	float m_fSnrDb;
	float m_fTrueAzimuthDeg;
	float m_fMeasuredAzimuthDeg;
	float m_fBearingErrorDeg;
	bool m_bTerrainShadowed;
}

//! Спектроанализатор и радиопеленгатор с учётом затухания по рельефу/преградам и триангуляцией по двум постам (Ф-11).
class RICON_SpectrumAnalyzerAndDf
{
	static float NormalizeDeg(float deg)
	{
		if (!RICON_Num.IsFinite(deg)) return 0.0;
		float res = deg;
		while (res < 0.0) res += 360.0;
		while (res >= 360.0) res -= 360.0;
		return res;
	}

	//! Истинный азимут на горизонтальной плоскости XZ (0° = +Z / Север, 90° = +X / Восток).
	static float ComputeAzimuthDeg(vector fromPos, vector toPos)
	{
		if (!RICON_Num.IsFiniteVector(fromPos) || !RICON_Num.IsFiniteVector(toPos)) return 0.0;
		float dx = toPos[0] - fromPos[0];
		float dz = toPos[2] - fromPos[2];
		if (dx * dx + dz * dz < 1e-6) return 0.0;
		return NormalizeDeg(Math.Atan2(dx, dz) * Math.RAD2DEG);
	}

	static array<ref RICON_SpectrumDetection> Scan(
		vector sensorPos,
		float sensorRxGainDbi,
		float minFreqMHz,
		float maxFreqMHz,
		float detectionFloorDbm,
		RICON_LinkEvaluator evaluator,
		string bandId,
		string modelId,
		array<ref RICON_RadioEmitterDescriptor> emitters,
		RICON_CompositePropagationModel compositeModel = null,
		int seed = 101)
	{
		array<ref RICON_SpectrumDetection> detections = {};
		if (!RICON_Num.IsFiniteVector(sensorPos) || !RICON_Num.IsFinite(sensorRxGainDbi)
			|| !RICON_Num.IsFinite(minFreqMHz) || !RICON_Num.IsFinite(maxFreqMHz) || maxFreqMHz < minFreqMHz
			|| !RICON_Num.IsFinite(detectionFloorDbm) || !evaluator || !emitters)
			return detections;

		int rngState = seed;
		if (rngState < 0) rngState = -rngState;
		rngState = rngState % 65537;
		if (rngState <= 0) rngState = 1;

		RICON_LinkQuery q = new RICON_LinkQuery();
		q.m_vRxPos = sensorPos;
		q.m_fRxGainDbi = sensorRxGainDbi;
		q.m_sBandId = bandId;
		q.m_sModelId = modelId;
		q.m_sNoiseEnvironmentId = "none";
		q.m_fRxNoiseFigureDb = 6.0;
		RICON_LinkBudget budget = new RICON_LinkBudget();

		foreach (RICON_RadioEmitterDescriptor em : emitters)
		{
			if (!em || !em.m_bActive || em.m_eStandard == RICON_EEmissionStandard.WIRED_OR_OPTICAL)
				continue;
			if (!RICON_Num.IsFinite(em.m_fFrequencyMHz) || em.m_fFrequencyMHz < minFreqMHz || em.m_fFrequencyMHz > maxFreqMHz)
				continue;
			if (!RICON_Num.IsFiniteVector(em.m_vPos) || !RICON_Num.IsFinite(em.m_fTxPowerDbm)
				|| !RICON_Num.IsFinite(em.m_fTxGainDbi) || !RICON_Num.IsFinite(em.m_fBandwidthHz) || em.m_fBandwidthHz <= 0.0)
				continue;

			float rxPowerDbm;
			bool shadowed = false;
			if (vector.Distance(sensorPos, em.m_vPos) < 0.05)
			{
				rxPowerDbm = em.m_fTxPowerDbm + em.m_fTxGainDbi + sensorRxGainDbi;
			}
			else
			{
				q.m_vTxPos = em.m_vPos;
				q.m_fFrequencyMHz = em.m_fFrequencyMHz;
				q.m_fBandwidthHz = em.m_fBandwidthHz;
				q.m_fTxPowerDbm = em.m_fTxPowerDbm;
				q.m_fTxGainDbi = em.m_fTxGainDbi;
				if (evaluator.FillReceivedPower(q, budget) != RICON_EReason.OK || !RICON_Num.IsFinite(budget.m_fRxPowerDbm))
					continue;
				rxPowerDbm = budget.m_fRxPowerDbm;
				if (compositeModel && compositeModel.GetLastShadowInfo() && compositeModel.GetLastShadowInfo().m_bInRadioShadow)
					shadowed = true;
			}

			if (rxPowerDbm < detectionFloorDbm)
				continue;

			float noiseDbm = RICON_WirelessLinkEvaluator.ThermalNoiseDbm(em.m_fBandwidthHz) + 6.0;
			float snrDb = rxPowerDbm - noiseDbm;
			float maxErrDeg = Math.Clamp(18.0 - 0.55 * snrDb, 1.5, 18.0);
			if (shadowed) maxErrDeg = Math.Min(25.0, maxErrDeg + 4.0);

			// ponytail: детерминированный LCG mod 65537 вместо гауссовского генератора шума пеленга
			rngState = (rngState * 75 + 74) % 65537;
			float signedUnit = (rngState / 32768.5) - 1.0;
			float trueAz = ComputeAzimuthDeg(sensorPos, em.m_vPos);
			float measuredAz = NormalizeDeg(trueAz + signedUnit * maxErrDeg);

			RICON_SpectrumDetection det = new RICON_SpectrumDetection();
			det.m_iEmitterId = em.m_iEmitterId;
			det.m_eStandard = em.m_eStandard;
			det.m_fFrequencyMHz = em.m_fFrequencyMHz;
			det.m_fBandwidthHz = em.m_fBandwidthHz;
			det.m_fRxPowerDbm = rxPowerDbm;
			det.m_fSnrDb = snrDb;
			det.m_fTrueAzimuthDeg = trueAz;
			det.m_fMeasuredAzimuthDeg = measuredAz;
			det.m_fBearingErrorDeg = maxErrDeg;
			det.m_bTerrainShadowed = shadowed;
			detections.Insert(det);
		}
		return detections;
	}

	//! Геометрическая триангуляция источника по двум постам пеленгации (плоскость XZ).
	static bool TriangulateTwoBearings(vector pos1, float az1Deg, vector pos2, float az2Deg, out vector outFixPos)
	{
		outFixPos = "0 0 0";
		if (!RICON_Num.IsFiniteVector(pos1) || !RICON_Num.IsFiniteVector(pos2)
			|| !RICON_Num.IsFinite(az1Deg) || !RICON_Num.IsFinite(az2Deg))
			return false;

		float r1 = NormalizeDeg(az1Deg) * 0.01745329252;
		float r2 = NormalizeDeg(az2Deg) * 0.01745329252;
		float d1x = Math.Sin(r1);
		float d1z = Math.Cos(r1);
		float d2x = Math.Sin(r2);
		float d2z = Math.Cos(r2);

		float det = d1z * d2x - d1x * d2z;
		if (Math.AbsFloat(det) < 0.05)
			return false;

		float rhsX = pos2[0] - pos1[0];
		float rhsZ = pos2[2] - pos1[2];
		float t1 = (-rhsX * d2z + rhsZ * d2x) / det;
		float t2 = (d1x * rhsZ - d1z * rhsX) / det;
		if (!RICON_Num.IsFinite(t1) || !RICON_Num.IsFinite(t2) || t1 <= 0.0 || t2 <= 0.0
			|| t1 > 200000.0 || t2 > 200000.0)
			return false;

		outFixPos = Vector(pos1[0] + d1x * t1, (pos1[1] + pos2[1]) * 0.5, pos1[2] + d1z * t1);
		return RICON_Num.IsFiniteVector(outFixPos);
	}
}
