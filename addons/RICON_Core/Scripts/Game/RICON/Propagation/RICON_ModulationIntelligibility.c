//! Плавная деградация аналоговых и обрыв цифровых радиоканалов (Ф-10, Ф-32).
//! Наследует единый контракт RICON_IntelligibilityModel: неубывающая разборчивость в [0, 1].

//! Модель аналоговой радиосвязи (FM / AM / SSB / CW) с плавной S-кривой деградации без резкого обрыва.
class RICON_AnalogIntelligibilityModel : RICON_IntelligibilityModel
{
	protected string m_sModelId;
	protected RICON_EModulationType m_eModulation;
	protected float m_fMidpointSinrDb;
	protected float m_fSlope;

	void RICON_AnalogIntelligibilityModel(RICON_EModulationType modulation = RICON_EModulationType.FM,
		float midpointSinrDb = -9999.0, float slope = -9999.0)
	{
		m_eModulation = modulation;
		if (modulation == RICON_EModulationType.AM)
		{
			m_sModelId = "ricon.intel.analog_am";
			m_fMidpointSinrDb = 7.0;
			m_fSlope = 0.30;
		}
		else if (modulation == RICON_EModulationType.SSB)
		{
			m_sModelId = "ricon.intel.analog_ssb";
			m_fMidpointSinrDb = 2.0;
			m_fSlope = 0.28;
		}
		else if (modulation == RICON_EModulationType.CW)
		{
			m_sModelId = "ricon.intel.analog_cw";
			m_fMidpointSinrDb = -9.0;
			m_fSlope = 0.35;
		}
		else
		{
			m_sModelId = "ricon.intel.analog_fm";
			m_fMidpointSinrDb = 5.5;
			m_fSlope = 0.42;
		}

		if (RICON_Num.IsFinite(midpointSinrDb) && midpointSinrDb > -500.0)
			m_fMidpointSinrDb = midpointSinrDb;
		if (RICON_Num.IsFinite(slope) && slope > -500.0)
			m_fSlope = slope;
	}

	override string GetModelId()
	{
		return m_sModelId;
	}

	override bool IsConfigValid()
	{
		return !m_sModelId.IsEmpty()
			&& RICON_Num.IsFinite(m_fMidpointSinrDb)
			&& RICON_Num.IsFinite(m_fSlope) && m_fSlope > 0.0 && m_fSlope <= 2.0;
	}

	override float Intelligibility(float sinrDb)
	{
		if (!IsConfigValid() || !RICON_Num.IsFinite(sinrDb))
			return 0.0;

		float arg = Math.Clamp(-m_fSlope * (sinrDb - m_fMidpointSinrDb), -40.0, 40.0);
		float q = 1.0 / (1.0 + Math.Pow(2.718281828459, arg));
		return Math.Clamp(q, 0.0, 1.0);
	}

	override RICON_ELinkState StateFor(float intelligibility)
	{
		// По контракту REQ-LE-75 StateFor возвращает только WEAK/DEGRADED/CLEAN; LOST решает evaluator по порогу
		if (!RICON_Num.IsFinite(intelligibility) || intelligibility < 0.35)
			return RICON_ELinkState.WEAK;
		if (intelligibility < 0.80)
			return RICON_ELinkState.DEGRADED;
		return RICON_ELinkState.CLEAN;
	}

	//! Итоговое состояние с учётом порога чувствительности и полного срыва в шумах (для Ф-10).
	RICON_ELinkState EffectiveLinkState(float rxPowerDbm, float sensitivityDbm, float sinrDb)
	{
		if (!RICON_Num.IsFinite(rxPowerDbm) || !RICON_Num.IsFinite(sensitivityDbm) || rxPowerDbm < sensitivityDbm)
			return RICON_ELinkState.LOST;
		float q = Intelligibility(sinrDb);
		if (q <= 0.05) return RICON_ELinkState.LOST;
		return StateFor(q);
	}

	//! Уровень эфирного шума/шипения в выходном аудиопотоке [0..1] (для аналога обратно пропорционален разборчивости).
	float NoiseMixLevel(float sinrDb)
	{
		if (!IsConfigValid() || !RICON_Num.IsFinite(sinrDb))
			return 1.0;
		return Math.Clamp(1.0 - Intelligibility(sinrDb), 0.0, 1.0);
	}

	//! Вероятность открытия шумоподавителя при заданном пороге squelchThresholdDb.
	float SquelchOpenProbability(float sinrDb, float squelchThresholdDb = 2.0)
	{
		if (!RICON_Num.IsFinite(sinrDb) || !RICON_Num.IsFinite(squelchThresholdDb))
			return 0.0;
		float arg = Math.Clamp(-1.5 * (sinrDb - squelchThresholdDb), -40.0, 40.0);
		return Math.Clamp(1.0 / (1.0 + Math.Pow(2.718281828459, arg)), 0.0, 1.0);
	}
}

//! Модель цифровой голосовой связи (DMR / P25 / SDR с вокодером) с эффектом «обрыва» (Cliff Effect) и оценкой BER.
class RICON_DigitalIntelligibilityModel : RICON_IntelligibilityModel
{
	protected string m_sModelId;
	protected float m_fCliffThresholdDb;
	protected float m_fCliffSlope;
	protected float m_fCodingGainDb;

	void RICON_DigitalIntelligibilityModel(string modelId = "ricon.intel.digital_dmr",
		float cliffThresholdDb = 8.5, float cliffSlope = 3.5, float codingGainDb = 3.5)
	{
		m_sModelId = modelId;
		m_fCliffThresholdDb = cliffThresholdDb;
		m_fCliffSlope = cliffSlope;
		m_fCodingGainDb = codingGainDb;
	}

	override string GetModelId()
	{
		return m_sModelId;
	}

	override bool IsConfigValid()
	{
		return !m_sModelId.IsEmpty()
			&& RICON_Num.IsFinite(m_fCliffThresholdDb)
			&& RICON_Num.IsFinite(m_fCliffSlope) && m_fCliffSlope >= 1.5
			&& RICON_Num.IsFinite(m_fCodingGainDb) && m_fCodingGainDb >= 0.0;
	}

	//! Оценка вероятности битовой ошибки (BER) в диапазоне [0, 0.5]; монотонно убывает с ростом SINR.
	float EstimateBer(float sinrDb)
	{
		if (!IsConfigValid() || !RICON_Num.IsFinite(sinrDb))
			return 0.5;

		float effSnrDb = Math.Clamp(sinrDb + m_fCodingGainDb, -30.0, 50.0);
		float gamma = Math.Pow(10.0, effSnrDb * 0.1);
		float x = Math.Sqrt(Math.Max(0.0, gamma));
		// Гладкая и строго монотонная верхне-экспоненциальная аппроксимация Q-функции: 0.5 в нуле
		float ber = 0.5 * Math.Pow(2.718281828459, -0.54 * x * x - 0.56 * x);
		return Math.Clamp(ber, 0.0, 0.5);
	}

	override float Intelligibility(float sinrDb)
	{
		if (!IsConfigValid() || !RICON_Num.IsFinite(sinrDb))
			return 0.0;

		float arg = Math.Clamp(-m_fCliffSlope * (sinrDb - m_fCliffThresholdDb), -40.0, 40.0);
		float q = 1.0 / (1.0 + Math.Pow(2.718281828459, arg));
		return Math.Clamp(q, 0.0, 1.0);
	}

	override RICON_ELinkState StateFor(float intelligibility)
	{
		// По контракту REQ-LE-75 StateFor возвращает только WEAK/DEGRADED/CLEAN
		if (!RICON_Num.IsFinite(intelligibility) || intelligibility < 0.50)
			return RICON_ELinkState.WEAK;
		if (intelligibility < 0.88)
			return RICON_ELinkState.DEGRADED;
		return RICON_ELinkState.CLEAN;
	}

	//! Итоговое состояние с учётом порога чувствительности и эффекта «обрыва» (Cliff Effect, Ф-10/Ф-32).
	RICON_ELinkState EffectiveLinkState(float rxPowerDbm, float sensitivityDbm, float sinrDb)
	{
		if (!RICON_Num.IsFinite(rxPowerDbm) || !RICON_Num.IsFinite(sensitivityDbm) || rxPowerDbm < sensitivityDbm)
			return RICON_ELinkState.LOST;
		float q = Intelligibility(sinrDb);
		if (q <= 0.10) return RICON_ELinkState.LOST;
		return StateFor(q);
	}

	//! Доля выпадающих/«булькающих» кадров вокодера — максимальна в узкой кромке обрыва.
	float VocoderDropoutRate(float sinrDb)
	{
		if (!IsConfigValid() || !RICON_Num.IsFinite(sinrDb))
			return 0.0;
		float q = Intelligibility(sinrDb);
		return Math.Clamp(4.0 * q * (1.0 - q), 0.0, 1.0);
	}

	//! Сохраняется ли кадровая синхронизация цифрового декодера.
	bool IsFrameSyncLocked(float sinrDb)
	{
		if (!IsConfigValid() || !RICON_Num.IsFinite(sinrDb))
			return false;
		return sinrDb >= (m_fCliffThresholdDb - 1.5);
	}
}

class RICON_ThroughputResult
{
	bool m_bValid;
	float m_fShannonCapacityBps;
	float m_fEffectiveGoodputBps;
	float m_fBer;
	float m_fPacketLossRatio;
}

//! Расчёт пропускной способности цифровых радиолиний и Wi-Fi по Шеннону–Хартли с учётом BER и коллизий.
class RICON_LinkThroughputModel
{
	static RICON_ThroughputResult Evaluate(
		float bandwidthHz,
		float sinrDb,
		float spectralEfficiency = 0.65,
		float codingGainDb = 3.5,
		int packetBits = 1200,
		float collisionMultiplier = 1.0)
	{
		RICON_ThroughputResult res = new RICON_ThroughputResult();
		if (!RICON_Num.IsFinite(bandwidthHz) || bandwidthHz <= 0.0
			|| !RICON_Num.IsFinite(sinrDb)
			|| !RICON_Num.IsFinite(spectralEfficiency) || spectralEfficiency <= 0.0 || spectralEfficiency > 1.0
			|| !RICON_Num.IsFinite(codingGainDb) || codingGainDb < 0.0
			|| packetBits <= 0
			|| !RICON_Num.IsFinite(collisionMultiplier) || collisionMultiplier < 0.0 || collisionMultiplier > 1.0)
		{
			return res;
		}

		res.m_bValid = true;
		float sinrClampedDb = Math.Clamp(sinrDb, -40.0, 60.0);
		float sinrLin = Math.Pow(10.0, sinrClampedDb * 0.1);
		// log2(x) = ln(x) / ln(2)
		float shannon = bandwidthHz * (Math.Log(1.0 + sinrLin) / 0.69314718056);
		res.m_fShannonCapacityBps = Math.Max(0.0, shannon);

		ref RICON_DigitalIntelligibilityModel berHelper = new RICON_DigitalIntelligibilityModel("ricon.ber.helper", 8.5, 3.5, codingGainDb);
		float ber = berHelper.EstimateBer(sinrDb);
		res.m_fBer = ber;

		float bitSuccess = Math.Clamp(1.0 - ber, 0.0, 1.0);
		float pktSuccess = Math.Pow(bitSuccess, packetBits);
		res.m_fPacketLossRatio = Math.Clamp(1.0 - pktSuccess, 0.0, 1.0);

		float goodput = res.m_fShannonCapacityBps * spectralEfficiency * pktSuccess * collisionMultiplier;
		res.m_fEffectiveGoodputBps = Math.Max(0.0, goodput);
		return res;
	}
}

//! Итог энергетического расчёта SINR под РЭБ: плавная деградация в аналоге и рассыпание пакетов в цифре (Ф-10).
class RICON_JammingDegradationResult
{
	bool m_bValid;
	bool m_bSignalAboveSensitivity;
	bool m_bLinkBroken;
	bool m_bBurnThrough;
	float m_fSinrDb;
	float m_fJamToSignalDb;
	float m_fIntelligibility;
	float m_fJammerHowlMix;
	float m_fBer;
	float m_fVocoderDropoutRate;
	float m_fEffectiveGoodputBps;
	RICON_ELinkState m_eEffectiveState = RICON_ELinkState.LOST;
}

class RICON_JammingSinrEvaluator
{
	static RICON_JammingDegradationResult EvaluateUnderJamming(
		float wantedRxDbm,
		float noiseDbm,
		float jammerDbm,
		float sensitivityDbm,
		RICON_EModulationType mod = RICON_EModulationType.FM,
		float bandwidthHz = 25000.0)
	{
		RICON_JammingDegradationResult res = new RICON_JammingDegradationResult();
		if (!RICON_Num.IsFinite(wantedRxDbm) || !RICON_Num.IsFinite(noiseDbm)
			|| !RICON_Num.IsFinite(sensitivityDbm) || !RICON_Num.IsFinite(bandwidthHz) || bandwidthHz <= 0.0)
			return res;

		res.m_bValid = true;
		res.m_bSignalAboveSensitivity = wantedRxDbm >= sensitivityDbm;

		bool hasJammer = RICON_Num.IsFinite(jammerDbm) && jammerDbm > -300.0;
		float totalNoisePlusJamDbm = noiseDbm;
		if (hasJammer)
		{
			array<float> powers = {noiseDbm, jammerDbm};
			float summed;
			if (RICON_Num.TryPowerSumDbm(powers, summed))
				totalNoisePlusJamDbm = summed;
			res.m_fJamToSignalDb = jammerDbm - wantedRxDbm;
		}
		else
		{
			res.m_fJamToSignalDb = -100.0;
		}

		res.m_fSinrDb = wantedRxDbm - totalNoisePlusJamDbm;

		bool isDigital = (mod == RICON_EModulationType.DIGITAL_VOICE || mod == RICON_EModulationType.DIGITAL_DATA_WIFI);
		if (isDigital)
		{
			ref RICON_DigitalIntelligibilityModel dig = new RICON_DigitalIntelligibilityModel();
			res.m_fBer = dig.EstimateBer(res.m_fSinrDb);
			res.m_fVocoderDropoutRate = dig.VocoderDropoutRate(res.m_fSinrDb);
			float qDig = 0.0;
			if (res.m_bSignalAboveSensitivity)
				qDig = dig.Intelligibility(res.m_fSinrDb);
			res.m_fIntelligibility = qDig;
			res.m_eEffectiveState = dig.EffectiveLinkState(wantedRxDbm, sensitivityDbm, res.m_fSinrDb);
			res.m_bLinkBroken = !res.m_bSignalAboveSensitivity || qDig < 0.10;
			res.m_bBurnThrough = res.m_bSignalAboveSensitivity && qDig >= 0.85;
			if (hasJammer) res.m_fJammerHowlMix = res.m_fVocoderDropoutRate;

			RICON_ThroughputResult tp = RICON_LinkThroughputModel.Evaluate(bandwidthHz, res.m_fSinrDb);
			if (tp && tp.m_bValid)
				res.m_fEffectiveGoodputBps = tp.m_fEffectiveGoodputBps;
		}
		else
		{
			ref RICON_AnalogIntelligibilityModel ana = new RICON_AnalogIntelligibilityModel(mod);
			float qAna = 0.0;
			if (res.m_bSignalAboveSensitivity)
				qAna = ana.Intelligibility(res.m_fSinrDb);
			res.m_fIntelligibility = qAna;
			res.m_eEffectiveState = ana.EffectiveLinkState(wantedRxDbm, sensitivityDbm, res.m_fSinrDb);
			res.m_bLinkBroken = !res.m_bSignalAboveSensitivity || qAna < 0.08;
			res.m_bBurnThrough = res.m_bSignalAboveSensitivity && qAna >= 0.45;
			if (hasJammer) res.m_fJammerHowlMix = Math.Clamp(1.0 - qAna, 0.0, 1.0);
		}
		return res;
	}
}
