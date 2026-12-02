//! Пересечение частот, взаимные помехи передатчиков (Ф-04), поляризация, поза бойца и согласование КСВ (Ф-05).

enum RICON_EModulationType
{
	FM = 1,
	AM = 2,
	SSB = 3,
	CW = 4,
	DIGITAL_VOICE = 5,
	DIGITAL_DATA_WIFI = 6
}

enum RICON_EAntennaPolarization
{
	VERTICAL = 0,
	HORIZONTAL = 1,
	CIRCULAR_RHCP = 2,
	CIRCULAR_LHCP = 3
}

class RICON_CompetingTransmitter
{
	int m_iSenderId;
	float m_fFrequencyMHz;
	float m_fBandwidthHz;
	float m_fRxPowerDbm;
	RICON_EModulationType m_eModulation;

	void RICON_CompetingTransmitter(int senderId, float freqMHz, float bwHz, float rxPowerDbm, RICON_EModulationType mod)
	{
		m_iSenderId = senderId;
		m_fFrequencyMHz = freqMHz;
		m_fBandwidthHz = bwHz;
		m_fRxPowerDbm = rxPowerDbm;
		m_eModulation = mod;
	}
}

class RICON_CoChannelResult
{
	bool m_bValid;
	bool m_bHasSignal;
	bool m_bCaptured;
	int m_iWinnerSenderId;
	float m_fWinnerRxPowerDbm;
	float m_fEffectiveSinrDb;
	float m_fHeterodyneBeatHz;
	bool m_bLinearSuperposition;
	bool m_bPacketCollision;
	float m_fThroughputMultiplier = 1.0;
	float m_fAdjacentDesenseDb;
	int m_iCoChannelCount;
}

//! Расчёт ко-канального захвата ЧМ, линейного суммирования AM/SSB/CW, коллизий в цифре и забития соседнего канала (Ф-04).
class RICON_CoChannelInterferenceEvaluator
{
	static const float FM_CAPTURE_THRESHOLD_DB = 6.0;

	static RICON_CoChannelResult Evaluate(
		float rxFreqMHz,
		float rxBandwidthHz,
		float receiverNoiseDbm,
		float adjacentRejectionDb,
		RICON_EModulationType rxModulation,
		array<ref RICON_CompetingTransmitter> transmitters)
	{
		RICON_CoChannelResult res = new RICON_CoChannelResult();
		if (!RICON_Num.IsFinite(rxFreqMHz) || rxFreqMHz <= 0 || !RICON_Num.IsFinite(rxBandwidthHz) || rxBandwidthHz <= 0
			|| !RICON_Num.IsFinite(receiverNoiseDbm) || !RICON_Num.IsFinite(adjacentRejectionDb) || adjacentRejectionDb < 0
			|| !transmitters)
			return res;

		res.m_bValid = true;
		array<ref RICON_CompetingTransmitter> coChannel = {};
		array<float> adjDesensePowers = {};

		foreach (RICON_CompetingTransmitter tx : transmitters)
		{
			if (!tx || !RICON_Num.IsFinite(tx.m_fFrequencyMHz) || tx.m_fFrequencyMHz <= 0
				|| !RICON_Num.IsFinite(tx.m_fBandwidthHz) || tx.m_fBandwidthHz <= 0
				|| !RICON_Num.IsFinite(tx.m_fRxPowerDbm))
				continue;

			float overlapHz, centreMHz;
			if (!RICON_RxEnvironmentService.TryOverlapHz(rxFreqMHz, rxBandwidthHz, tx.m_fFrequencyMHz, tx.m_fBandwidthHz, overlapHz, centreMHz))
				continue;

			if (overlapHz > 0.0)
			{
				coChannel.Insert(tx);
			}
			else
			{
				// Проверка забития приёмника мощным передатчиком на соседнем канале
				float deltaHz = Math.AbsFloat(tx.m_fFrequencyMHz - rxFreqMHz) * 1000000.0;
				if (deltaHz <= rxBandwidthHz * 6.0)
				{
					float rolloffDb = adjacentRejectionDb;
					if (deltaHz <= rxBandwidthHz * 1.5)
						rolloffDb = Math.Max(10.0, adjacentRejectionDb * 0.65);
					float leakedDbm = tx.m_fRxPowerDbm - rolloffDb;
					adjDesensePowers.Insert(leakedDbm);
				}
			}
		}

		// Накопленное забитие по соседним каналам
		float effectiveNoiseDbm = receiverNoiseDbm;
		if (!adjDesensePowers.IsEmpty())
		{
			array<float> noisePlusAdj = {receiverNoiseDbm};
			foreach (float adj : adjDesensePowers) noisePlusAdj.Insert(adj);
			float sumAdj;
			if (RICON_Num.TryPowerSumDbm(noisePlusAdj, sumAdj))
			{
				res.m_fAdjacentDesenseDb = Math.Max(0.0, sumAdj - receiverNoiseDbm);
				effectiveNoiseDbm = sumAdj;
			}
		}

		res.m_iCoChannelCount = coChannel.Count();
		if (coChannel.IsEmpty())
		{
			res.m_fEffectiveSinrDb = -res.m_fAdjacentDesenseDb;
			return res;
		}

		// Поиск самого сильного и второго по силе передатчиков в канале
		RICON_CompetingTransmitter strongest = coChannel[0];
		float secondDbm = -1000.0;
		for (int i = 1; i < coChannel.Count(); i++)
		{
			if (coChannel[i].m_fRxPowerDbm > strongest.m_fRxPowerDbm)
				strongest = coChannel[i];
		}

		array<float> interferers = {effectiveNoiseDbm};
		bool hasSecond = false;
		foreach (RICON_CompetingTransmitter other : coChannel)
		{
			if (other == strongest) continue;
			hasSecond = true;
			secondDbm = Math.Max(secondDbm, other.m_fRxPowerDbm);
			interferers.Insert(other.m_fRxPowerDbm);
		}

		res.m_bHasSignal = true;
		res.m_iWinnerSenderId = strongest.m_iSenderId;
		res.m_fWinnerRxPowerDbm = strongest.m_fRxPowerDbm;

		float totalInterferenceDbm = effectiveNoiseDbm;
		if (!interferers.IsEmpty())
			RICON_Num.TryPowerSumDbm(interferers, totalInterferenceDbm);

		res.m_fEffectiveSinrDb = strongest.m_fRxPowerDbm - totalInterferenceDbm;

		if (rxModulation == RICON_EModulationType.FM)
		{
			if (!hasSecond || (strongest.m_fRxPowerDbm - secondDbm) >= FM_CAPTURE_THRESHOLD_DB)
			{
				res.m_bCaptured = true;
				res.m_fEffectiveSinrDb = strongest.m_fRxPowerDbm - effectiveNoiseDbm;
			}
			else
			{
				res.m_bCaptured = false;
			}
			return res;
		}

		if (rxModulation == RICON_EModulationType.AM || rxModulation == RICON_EModulationType.SSB
			|| rxModulation == RICON_EModulationType.CW)
		{
			res.m_bLinearSuperposition = hasSecond;
			if (hasSecond)
			{
				float minBeatHz = 1e9;
				foreach (RICON_CompetingTransmitter bTx : coChannel)
				{
					if (bTx == strongest) continue;
					float beat = Math.AbsFloat(bTx.m_fFrequencyMHz - strongest.m_fFrequencyMHz) * 1000000.0;
					if (beat < minBeatHz) minBeatHz = beat;
				}
				if (minBeatHz < 1e8) res.m_fHeterodyneBeatHz = minBeatHz;
			}
			return res;
		}

		// Цифра и Wi-Fi: коллизия пакетов и падение пропускной способности
		if (hasSecond)
		{
			float ratioDb = strongest.m_fRxPowerDbm - secondDbm;
			if (ratioDb < 10.0)
			{
				res.m_bPacketCollision = true;
				float penalty = Math.Clamp((10.0 - ratioDb) / 10.0, 0.1, 0.9);
				res.m_fThroughputMultiplier = Math.Clamp(1.0 - penalty, 0.05, 1.0);
			}
		}
		return res;
	}
}

class RICON_VswrResult
{
	bool m_bValid;
	float m_fVswr = 1.0;
	float m_fReflectionGamma;
	float m_fMismatchLossDb;
	float m_fThermalOverheatRate;
	bool m_bOverheatWarning;
}

//! Поляризация, штраф позы бойца (лёжа/присев) и рассогласование антенны по КСВ (Ф-05).
class RICON_AntennaMismatchAndPosture
{
	static float PolarizationLossDb(RICON_EAntennaPolarization txPol, RICON_EAntennaPolarization rxPol)
	{
		if (txPol == rxPol) return 0.0;
		bool txCirc = (txPol == RICON_EAntennaPolarization.CIRCULAR_RHCP || txPol == RICON_EAntennaPolarization.CIRCULAR_LHCP);
		bool rxCirc = (rxPol == RICON_EAntennaPolarization.CIRCULAR_RHCP || rxPol == RICON_EAntennaPolarization.CIRCULAR_LHCP);

		// Взаимно ортогональные линейные (V <-> H) или встречные круговые (RHCP <-> LHCP)
		if (!txCirc && !rxCirc) return 20.0;
		if (txCirc && rxCirc) return 20.0;
		// Линейная <-> круговая поляризация: теоретическая потеря 3 дБ
		return 3.01;
	}

	static float StancePenaltyDb(ECharacterStance stance, bool bodyOrArmorShielded = false)
	{
		float penalty = 0.0;
		if (stance == ECharacterStance.CROUCH) penalty = 3.0;
		else if (stance == ECharacterStance.PRONE) penalty = 9.0; // В диапазоне 6–12 дБ по ТЗ

		if (bodyOrArmorShielded) penalty += 6.0;
		return penalty;
	}

	static ECharacterStance ReadCharacterStance(IEntity character)
	{
		if (!character || character.IsDeleted()) return ECharacterStance.STAND;
		CharacterControllerComponent ctrl = CharacterControllerComponent.Cast(character.FindComponent(CharacterControllerComponent));
		if (!ctrl) return ECharacterStance.STAND;
		return ctrl.GetStance();
	}

	static RICON_VswrResult ComputeVswr(float operatingMHz, float resonantMHz, float halfBandwidthMHz)
	{
		RICON_VswrResult r = new RICON_VswrResult();
		if (!RICON_Num.IsFinite(operatingMHz) || operatingMHz <= 0
			|| !RICON_Num.IsFinite(resonantMHz) || resonantMHz <= 0
			|| !RICON_Num.IsFinite(halfBandwidthMHz) || halfBandwidthMHz <= 0)
			return r;

		r.m_bValid = true;
		float detune = Math.AbsFloat(operatingMHz - resonantMHz) / halfBandwidthMHz;
		float vswr = 1.0 + 1.5 * detune * detune;
		vswr = Math.Clamp(vswr, 1.0, 20.0);
		float gamma = (vswr - 1.0) / (vswr + 1.0);
		float transmitted = Math.Clamp(1.0 - gamma * gamma, 0.001, 1.0);
		float lossDb = -10.0 * Math.Log10(transmitted);

		r.m_fVswr = vswr;
		r.m_fReflectionGamma = gamma;
		r.m_fMismatchLossDb = Math.Max(0.0, lossDb);
		if (vswr > 3.0)
		{
			r.m_bOverheatWarning = true;
			r.m_fThermalOverheatRate = Math.Clamp((vswr - 3.0) / 7.0, 0.1, 1.0);
		}
		return r;
	}
}
