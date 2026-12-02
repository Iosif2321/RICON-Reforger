class RICON_StockJammerRadio
{
	int m_iDeviceId, m_iPlayerId;
	BaseRadioComponent m_Radio;
}

//! A stock mute belongs to the exact native slot until RICON releases it.
class RICON_StockJammerSlot
{
	int m_iPlayerId;
	BaseRadioComponent m_Radio;
	BaseTransceiver m_Slot;
	ref RICON_PairEndpoint m_Endpoint;
	float m_fLastSinrDb;
	float m_fLastIntelligibility;
	float m_fLastJammerMix;

	bool SameSlot(bool checkTune)
	{
		if (!m_Radio || !m_Slot || !m_Radio.GetOwner() || m_Radio.GetOwner().IsDeleted()) return false;
		RICON_RadioObservation rx = m_Endpoint.m_Observation;
		int index = rx.m_iTransceiverIndex;
		return index < m_Radio.TransceiversCount() && m_Radio.GetTransceiver(index) == m_Slot
			&& m_Slot.GetRadio() == m_Radio && (!checkTune || m_Slot.GetFrequency() == rx.m_iTuningValue);
	}

	//! Энергетическая оценка SINR и плавной деградации вместо слепого бинарного мьюта (Ф-10 + радиотень за рельефом).
	bool DominatedBy(RICON_RxEnvironment environment, RICON_RadioQueryContext context, RICON_LinkEvaluator evaluator,
		array<ref RICON_StockJammerSlot> sources, inout int budget)
	{
		RICON_RadioObservation rx = m_Endpoint.m_Observation;
		RICON_RadioRfProfile rxProf = m_Endpoint.m_Profile;
		RICON_LinkQuery query = new RICON_LinkQuery();
		query.m_sBandId = context.m_sBandId;
		query.m_sModelId = context.m_sModelId;
		query.m_fFrequencyMHz = rxProf.m_fFrequencyMHz;
		query.m_vRxPos = rx.m_vAntennaPos;
		query.m_fRxGainDbi = rxProf.m_fRxGainDbi;
		RICON_LinkBudget wanted = new RICON_LinkBudget();

		float bestIntel = 0.0;
		float bestSinr = -100.0;
		float bestMix = 1.0;
		bool hasReachableCarrier = false;
		bool anyBrokenCarrier = false;
		float sensDbm = -115.0;
		if (rxProf.m_bHasRxSensitivity) sensDbm = rxProf.m_fRxSensitivityDbm;

		foreach (RICON_StockJammerSlot source : sources)
		{
			RICON_RadioObservation tx = source.m_Endpoint.m_Observation;
			if (source.m_iPlayerId == m_iPlayerId || tx.m_iTuningValue != rx.m_iTuningValue || tx.m_sNetworkKey != rx.m_sNetworkKey) continue;
			if (vector.Distance(tx.m_vAntennaPos, rx.m_vAntennaPos) > source.m_Slot.GetRange()) continue;
			budget--;
			if (budget < 0) return false;
			query.m_vTxPos = tx.m_vAntennaPos;
			query.m_fTxPowerDbm = source.m_Endpoint.m_Profile.m_fTxPowerDbm;
			query.m_fTxGainDbi = source.m_Endpoint.m_Profile.m_fTxGainDbi;
			if (evaluator.FillReceivedPower(query, wanted) != RICON_EReason.OK)
				return false;

			// Сигнал за рельефом или вне радиуса ниже чувствительности недоступен и без РЭБ — пропускаем
			if (rxProf.m_bHasRxSensitivity && wanted.m_fRxPowerDbm < rxProf.m_fRxSensitivityDbm)
				continue;

			RICON_JammingDegradationResult deg = RICON_JammingSinrEvaluator.EvaluateUnderJamming(
				wanted.m_fRxPowerDbm, environment.m_fNoiseDbm, environment.m_fInterferenceDbm,
				sensDbm, RICON_EModulationType.FM, rxProf.m_fRxBandwidthHz);
			if (!deg || !deg.m_bValid) continue;

			hasReachableCarrier = true;
			if (deg.m_fIntelligibility > bestIntel || bestSinr < -90.0)
			{
				bestIntel = deg.m_fIntelligibility;
				bestSinr = deg.m_fSinrDb;
				bestMix = deg.m_fJammerHowlMix;
			}
			// Если хотя бы один передатчик уверенно пробивает помеху или сохраняет разборчивость, мьют не включаем
			if (!deg.m_bLinkBroken)
			{
				m_fLastSinrDb = deg.m_fSinrDb;
				m_fLastIntelligibility = deg.m_fIntelligibility;
				m_fLastJammerMix = deg.m_fJammerHowlMix;
				return false;
			}
			anyBrokenCarrier = true;
		}
		m_fLastSinrDb = bestSinr;
		m_fLastIntelligibility = bestIntel;
		m_fLastJammerMix = bestMix;
		return hasReachableCarrier && anyBrokenCarrier;
	}

	//! Блокировка стокового канала, если все собеседники на частоте экранированы рельефом/преградами ниже чувствительности.
	bool BlockedByTerrainShadow(RICON_RadioQueryContext context, RICON_LinkEvaluator evaluator,
		array<ref RICON_StockJammerSlot> sources, inout int budget)
	{
		if (!context || !evaluator || !sources) return false;
		RICON_RadioObservation rx = m_Endpoint.m_Observation;
		RICON_RadioRfProfile rxProf = m_Endpoint.m_Profile;
		RICON_LinkQuery query = new RICON_LinkQuery();
		query.m_sBandId = context.m_sBandId;
		query.m_sModelId = context.m_sModelId;
		query.m_fFrequencyMHz = rxProf.m_fFrequencyMHz;
		query.m_vRxPos = rx.m_vAntennaPos;
		query.m_fRxGainDbi = rxProf.m_fRxGainDbi;
		RICON_LinkBudget wanted = new RICON_LinkBudget();

		float sensDbm = -115.0;
		if (rxProf.m_bHasRxSensitivity) sensDbm = rxProf.m_fRxSensitivityDbm;

		bool hasSameChannelPeer = false;
		foreach (RICON_StockJammerSlot source : sources)
		{
			RICON_RadioObservation tx = source.m_Endpoint.m_Observation;
			if (source.m_iPlayerId == m_iPlayerId || tx.m_iTuningValue != rx.m_iTuningValue || tx.m_sNetworkKey != rx.m_sNetworkKey) continue;
			if (vector.Distance(tx.m_vAntennaPos, rx.m_vAntennaPos) > source.m_Slot.GetRange()) continue;
			hasSameChannelPeer = true;
			budget--;
			if (budget < 0) return false;
			query.m_vTxPos = tx.m_vAntennaPos;
			query.m_fTxPowerDbm = source.m_Endpoint.m_Profile.m_fTxPowerDbm;
			query.m_fTxGainDbi = source.m_Endpoint.m_Profile.m_fTxGainDbi;
			if (evaluator.FillReceivedPower(query, wanted) != RICON_EReason.OK)
				return false;
			if (wanted.m_fRxPowerDbm >= sensDbm)
				return false;
		}
		return hasSameChannelPeer;
	}

	void Trace(bool blocked)
	{
		if (!RICON_RadioDev.Enabled()) return;
		RICON_RadioObservation rx = m_Endpoint.m_Observation;
		PrintFormat("[RICON_DEV] STOCK_JAM device=%1 slot=%2 tune=%3 type=%4 blocked=%5", rx.m_iDeviceId,
			rx.m_iTransceiverIndex, rx.m_iTuningValue, typename.EnumToString(RICON_EGameRadioEquipment, RICON_GameRadioEquipment.ReadType(m_Radio)), blocked);
	}
}
