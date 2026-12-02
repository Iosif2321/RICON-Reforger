class RICON_RfTransportEnd
{
	ref RICON_TransportPort m_Port;
	ref RICON_RadioObservation m_Observation;
	ref RICON_RadioRfProfile m_Rf;
	float m_fTxBandwidthHz, m_fAdjacentRejectionDb;
	vector m_vBoresight;
	float m_fConeDeg = 180;

	bool Fits(float distanceM)
	{
		if (!m_Port || !m_Port.IsValid() || !m_Observation || m_Observation.m_iDeviceId != m_Port.m_iNode
			|| m_Observation.m_iTransceiverIndex != m_Port.m_iPort - 1) return false;
		RICON_RfDeviceTypeProfile profile = RICON_RfDeviceTypeProfile.Cast(m_Port.m_Profile);
		if (!profile) return false;
		RICON_EDeviceConfigurationCode code = profile.Check(profile.m_eMedium, profile.m_sTypeId, m_Rf,
			m_fTxBandwidthHz, distanceM, m_Port.m_fRateBps, m_fAdjacentRejectionDb);
		return code == RICON_EDeviceConfigurationCode.ALLOWED || code == RICON_EDeviceConfigurationCode.OPTIMAL_BAND;
	}
}

class RICON_ShortRangeLink
{
	static bool InCone(vector boresight, vector toward, float maxOffAxisDeg)
	{
		if (!RICON_Num.IsFinite(maxOffAxisDeg) || maxOffAxisDeg < 0 || maxOffAxisDeg > 180
			|| !RICON_Num.IsFiniteVector(toward) || !RICON_Num.IsFinite(toward.Length()) || toward.Length() <= 0) return false;
		if (maxOffAxisDeg == 180) return true;
		float length = boresight.Length();
		if (!RICON_Num.IsFiniteVector(boresight) || !RICON_Num.IsFinite(length) || length <= 0) return false;
		return vector.Dot(boresight / length, toward / toward.Length()) >= Math.Cos(maxOffAxisDeg * Math.PI / 180.0);
	}

	static RICON_PortLinkResult EvaluateRf(RICON_RfTransportEnd tx, RICON_RfTransportEnd rx,
		RICON_RadioQueryContext context, RICON_LinkEvaluator evaluator, float delayMs)
	{
		if (!tx || !rx || !tx.m_Observation || !rx.m_Observation || !evaluator) return RICON_PortLinkResult.Status("INVALID_RF_INPUT");
		RICON_PortLinkResult result = RICON_PortLinkResult.CheckPorts(tx.m_Port, rx.m_Port);
		if (result.m_sReason != "OK") return result;
		RICON_EInformationMedium medium = tx.m_Port.m_Profile.m_eMedium;
		if (medium != rx.m_Port.m_Profile.m_eMedium || tx.m_Port.m_sConnector != rx.m_Port.m_sConnector
			|| (medium != RICON_EInformationMedium.WIFI && medium != RICON_EInformationMedium.BLUETOOTH && medium != RICON_EInformationMedium.RADIO))
			return RICON_PortLinkResult.Status("NETWORK_PROFILE");
		vector toward = rx.m_Observation.m_vAntennaPos - tx.m_Observation.m_vAntennaPos;
		float distance = toward.Length();
		if (!tx.Fits(distance) || !rx.Fits(distance)) return RICON_PortLinkResult.Status("RF_PROFILE_OR_REACH");
		if (!InCone(tx.m_vBoresight, toward, tx.m_fConeDeg) || !InCone(rx.m_vBoresight, toward * -1, rx.m_fConeDeg))
			return RICON_PortLinkResult.Status("POINTING");
		RICON_LinkQuery query;
		RICON_ERadioQueryCode code = RICON_RadioQueryBuilder.Build(tx.m_Observation, tx.m_Rf, rx.m_Observation, rx.m_Rf, context, query);
		if (code != RICON_ERadioQueryCode.READY) return RICON_PortLinkResult.Status("RF_" + code);
		if (tx.m_fTxBandwidthHz > query.m_fBandwidthHz) return RICON_PortLinkResult.Status("INCOMPATIBLE_BANDWIDTH");
		RICON_LinkBudget budget = evaluator.Evaluate(query);
		if (!budget || !budget.m_bValid || budget.m_fRxPowerDbm < budget.m_fSensitivityDbm || budget.m_eState == RICON_ELinkState.LOST)
			return RICON_PortLinkResult.Status("RF_BUDGET");
		RICON_ThroughputResult rate = RICON_LinkThroughputModel.Evaluate(tx.m_fTxBandwidthHz, budget.m_fSinrDb, 0.55);
		if (!rate || !rate.m_bValid || rate.m_fEffectiveGoodputBps <= 0) return RICON_PortLinkResult.Status("RF_BUDGET");
		RICON_EMeshBackboneKind kind = RICON_EMeshBackboneKind.WIFI_BRIDGE;
		if (medium == RICON_EInformationMedium.RADIO) kind = RICON_EMeshBackboneKind.PACKET_RADIO;
		if (medium == RICON_EInformationMedium.BLUETOOTH) kind = RICON_EMeshBackboneKind.BLUETOOTH_LINK;
		result.Open(tx.m_Port, rx.m_Port, kind, rate.m_fEffectiveGoodputBps, delayMs);
		result.m_fMarginDb = budget.m_fRxPowerDbm - budget.m_fSensitivityDbm;
		return result;
	}

	static RICON_PortLinkResult EvaluateOptical(RICON_TransportPort tx, RICON_TransportPort rx, vector toward,
		vector txAxis, vector rxAxis, float coneDeg, bool clear, float fixedLossDb, float extinctionDbPerKm,
		float beamSlope, float apertureM, float delayMs)
	{
		RICON_PortLinkResult result = RICON_PortLinkResult.CheckPorts(tx, rx);
		if (result.m_sReason != "OK") return result;
		float distance = toward.Length();
		float rate = Math.Min(tx.m_fRateBps, rx.m_fRateBps);
		if (tx.m_sConnector != rx.m_sConnector || !RICON_CablePath.OpticalProfilesFit(tx, rx, distance, rate))
			return RICON_PortLinkResult.Status("OPTICAL_PROFILE");
		if (!clear) return RICON_PortLinkResult.Status("OBSTRUCTED");
		if (!InCone(txAxis, toward, coneDeg) || !InCone(rxAxis, toward * -1, coneDeg)) return RICON_PortLinkResult.Status("POINTING");
		if (!RICON_CablePath.ValidLoss(fixedLossDb) || !RICON_CablePath.ValidLoss(extinctionDbPerKm)
			|| !RICON_Num.IsFinite(beamSlope) || beamSlope <= 0 || !RICON_Num.IsFinite(apertureM) || apertureM <= 0)
			return RICON_PortLinkResult.Status("INVALID_OPTICAL_BUDGET");
		float geometricDb = 20 * Math.Log10(Math.Max(1.0, distance * beamSlope / apertureM));
		result.m_fMarginDb = tx.m_fOpticalTxDbm - rx.m_fOpticalRxDbm - fixedLossDb - extinctionDbPerKm * distance * 0.001 - geometricDb;
		if (!RICON_Num.IsFinite(result.m_fMarginDb) || result.m_fMarginDb < 0) { result.m_sReason = "LOSS_BUDGET"; return result; }
		result.Open(tx, rx, RICON_EMeshBackboneKind.LASER_BRIDGE, rate, delayMs);
		return result;
	}
}

//! Авторизованная привязка аксессуара. При потере Bluetooth вызывающий получает прежний hold для освобождения.
class RICON_BlePairing
{
	protected string m_sAccessory, m_sHost;
	protected int m_iUntilMs, m_iNowMs, m_iHold;

	bool Pair(RICON_TransportPort accessory, RICON_TransportPort host, bool ownerAllowed, int nowMs, int untilMs)
	{
		if (nowMs < m_iNowMs || untilMs <= nowMs || !ownerAllowed || m_iHold > 0 || !accessory || !host
			|| !accessory.IsValid() || !host.IsValid() || accessory.m_iNode == host.m_iNode
			|| accessory.m_Profile.m_eMedium != RICON_EInformationMedium.BLUETOOTH
			|| host.m_Profile.m_eMedium != RICON_EInformationMedium.BLUETOOTH) return false;
		m_sAccessory = accessory.Key();
		m_sHost = host.Key();
		m_iUntilMs = untilMs;
		m_iNowMs = nowMs;
		return true;
	}

	bool BeginHold(RICON_PortLinkResult link, int nowMs, int hold)
	{
		if (hold <= 0 || m_iHold > 0 || nowMs < m_iNowMs || !Matches(link, nowMs)) return false;
		m_iNowMs = nowMs;
		m_iHold = hold;
		return true;
	}

	int Update(RICON_PortLinkResult link, int nowMs)
	{
		if (nowMs < m_iNowMs) return 0;
		m_iNowMs = nowMs;
		if (Matches(link, nowMs)) return 0;
		int released = m_iHold;
		m_iHold = 0;
		return released;
	}

	protected bool Matches(RICON_PortLinkResult result, int nowMs)
	{
		return nowMs < m_iUntilMs && result && result.m_Link && result.m_Link.m_eKind == RICON_EMeshBackboneKind.BLUETOOTH_LINK
			&& result.m_Link.m_sPortKey == m_sAccessory + ">" + m_sHost;
	}
}
