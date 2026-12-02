//! Порт принадлежит узлу Mesh. Ревизия меняется при замене порта, переподключении или смене его профиля.
class RICON_TransportPort
{
	int m_iNode, m_iPort, m_iRevision;
	bool m_bPowered = true, m_bTransmit = true, m_bReceive = true;
	string m_sConnector;
	float m_fRateBps, m_fWavelengthNm, m_fOpticalTxDbm, m_fOpticalRxDbm;
	ref RICON_DeviceTypeProfile m_Profile;

	bool IsValid()
	{
		return m_iNode > 0 && m_iPort > 0 && m_iRevision > 0 && m_Profile && !m_Profile.m_sTypeId.IsEmpty()
			&& !m_sConnector.IsEmpty() && RICON_Num.IsFinite(m_fRateBps) && m_fRateBps > 0
			&& RICON_Num.IsFinite(m_Profile.m_fMaxRateBps) && m_fRateBps <= m_Profile.m_fMaxRateBps;
	}

	string Key()
	{
		return string.Format("%1.%2.%3", m_iNode, m_iPort, m_iRevision);
	}

	RICON_TransportPort CopyWired(int nodeId, int portId)
	{
		RICON_TransportPort copy = new RICON_TransportPort();
		copy.m_iNode = nodeId; copy.m_iPort = portId; copy.m_iRevision = 1;
		copy.m_bPowered = m_bPowered; copy.m_bTransmit = m_bTransmit; copy.m_bReceive = m_bReceive;
		copy.m_sConnector = m_sConnector; copy.m_fRateBps = m_fRateBps;
		RICON_WiredDeviceTypeProfile copper = RICON_WiredDeviceTypeProfile.Cast(m_Profile);
		RICON_OpticalDeviceTypeProfile optical = RICON_OpticalDeviceTypeProfile.Cast(m_Profile);
		if (copper)
		{
			if (copper.Check(RICON_EInformationMedium.WIRED, copper.m_sTypeId, m_sConnector, copper.m_fMaxReachM, m_fRateBps)
				!= RICON_EDeviceConfigurationCode.ALLOWED) return null;
			RICON_WiredDeviceTypeProfile frozenCopper = new RICON_WiredDeviceTypeProfile();
			frozenCopper.m_sLineProfileId = copper.m_sLineProfileId;
			copy.m_Profile = frozenCopper;
		}
		else if (optical)
		{
			if (optical.Check(RICON_EInformationMedium.OPTICAL, optical.m_sTypeId, optical.m_fMaxReachM, m_fRateBps,
				m_fWavelengthNm, m_fOpticalTxDbm, m_fOpticalRxDbm) != RICON_EDeviceConfigurationCode.ALLOWED) return null;
			RICON_OpticalDeviceTypeProfile frozenOptical = new RICON_OpticalDeviceTypeProfile();
			frozenOptical.m_fMinWavelengthNm = optical.m_fMinWavelengthNm; frozenOptical.m_fMaxWavelengthNm = optical.m_fMaxWavelengthNm;
			frozenOptical.m_fMaxTxPowerDbm = optical.m_fMaxTxPowerDbm;
			frozenOptical.m_fMinSensitivityDbm = optical.m_fMinSensitivityDbm; frozenOptical.m_fMaxSensitivityDbm = optical.m_fMaxSensitivityDbm;
			copy.m_fWavelengthNm = m_fWavelengthNm; copy.m_fOpticalTxDbm = m_fOpticalTxDbm; copy.m_fOpticalRxDbm = m_fOpticalRxDbm;
			copy.m_Profile = frozenOptical;
		}
		else return null;
		copy.m_Profile.m_eMedium = m_Profile.m_eMedium; copy.m_Profile.m_sTypeId = m_Profile.m_sTypeId;
		copy.m_Profile.m_fMaxRateBps = m_Profile.m_fMaxRateBps; copy.m_Profile.m_fMaxReachM = m_Profile.m_fMaxReachM;
		if (!copy.IsValid() || (!copy.m_bTransmit && !copy.m_bReceive)) return null;
		return copy;
	}
}

class RICON_PortLinkResult
{
	string m_sReason;
	float m_fMarginDb;
	float m_fLengthM;
	ref RICON_MeshBackboneLink m_Link;

	static RICON_PortLinkResult Status(string reason)
	{
		RICON_PortLinkResult result = new RICON_PortLinkResult();
		result.m_sReason = reason;
		return result;
	}

	static RICON_PortLinkResult CheckPorts(RICON_TransportPort tx, RICON_TransportPort rx)
	{
		if (!tx || !rx || !tx.IsValid() || !rx.IsValid() || tx.m_iNode == rx.m_iNode) return Status("INVALID_PORT");
		if (!tx.m_bPowered || !rx.m_bPowered) return Status("POWER_OFF");
		if (!tx.m_bTransmit || !rx.m_bReceive) return Status("WRONG_DIRECTION");
		return Status("OK");
	}

	static RICON_PortLinkResult SwitchPorts(RICON_TransportPort ingress, RICON_TransportPort egress, float delayMs)
	{
		RICON_PortLinkResult result = CheckPorts(egress, ingress);
		if (result.m_sReason != "OK") return result;
		result.Open(ingress, egress, RICON_EMeshBackboneKind.MEDIA_GATEWAY, Math.Min(ingress.m_fRateBps, egress.m_fRateBps), delayMs);
		return result;
	}

	void Open(RICON_TransportPort tx, RICON_TransportPort rx, RICON_EMeshBackboneKind medium, float capacityBps, float delayMs)
	{
		if (!RICON_Num.IsFinite(capacityBps) || capacityBps <= 0 || !RICON_Num.IsFinite(delayMs) || delayMs <= 0)
		{
			m_sReason = "INVALID_BUDGET";
			return;
		}
		m_Link = new RICON_MeshBackboneLink();
		m_Link.m_iNodeA = tx.m_iNode;
		m_Link.m_iNodeB = rx.m_iNode;
		m_Link.m_eKind = medium;
		m_Link.m_bDirected = true;
		m_Link.m_sPortKey = tx.Key() + ">" + rx.Key();
		m_Link.m_fCapacityBps = Math.Min(capacityBps, Math.Min(tx.m_fRateBps, rx.m_fRateBps));
		m_Link.m_fLatencyMs = delayMs;
	}
}

class RICON_CableSegment
{
	float m_fLengthM, m_fLossDbPerKm, m_fJointLossDb, m_fDamageLossDb;
	int m_iStateRevision;
	bool m_bIntact = true;
}

class RICON_CablePath
{
	string m_sConnector;
	int m_iRevision;
	float m_fLossLimitDb;
	float m_fPropagationMPerMs = 200000;
	ref array<ref RICON_CableSegment> m_aSegments = {};

	RICON_CablePath CopyLine()
	{
		RICON_CablePath copy = new RICON_CablePath();
		copy.m_sConnector = m_sConnector; copy.m_iRevision = m_iRevision;
		copy.m_fLossLimitDb = m_fLossLimitDb; copy.m_fPropagationMPerMs = m_fPropagationMPerMs;
		foreach (RICON_CableSegment segment : m_aSegments)
		{
			if (!segment) return null;
			RICON_CableSegment frozen = new RICON_CableSegment();
			frozen.m_fLengthM = segment.m_fLengthM; frozen.m_fLossDbPerKm = segment.m_fLossDbPerKm;
			frozen.m_fJointLossDb = segment.m_fJointLossDb; frozen.m_fDamageLossDb = segment.m_fDamageLossDb;
			frozen.m_iStateRevision = segment.m_iStateRevision; frozen.m_bIntact = segment.m_bIntact;
			copy.m_aSegments.Insert(frozen);
		}
		return copy;
	}

	RICON_PortLinkResult Evaluate(RICON_TransportPort tx, RICON_TransportPort rx)
	{
		RICON_PortLinkResult result = RICON_PortLinkResult.CheckPorts(tx, rx);
		if (result.m_sReason != "OK") return result;
		if (m_sConnector.IsEmpty() || m_sConnector != tx.m_sConnector || m_sConnector != rx.m_sConnector
			|| tx.m_Profile.m_eMedium != rx.m_Profile.m_eMedium) return RICON_PortLinkResult.Status("INCOMPATIBLE_PORT");
		if (m_iRevision < 1 || m_aSegments.IsEmpty() || !RICON_Num.IsFinite(m_fPropagationMPerMs) || m_fPropagationMPerMs <= 0)
			return RICON_PortLinkResult.Status("INVALID_LINE");
		float length, loss;
		string segmentRevisions;
		foreach (RICON_CableSegment segment : m_aSegments)
		{
			if (!segment || segment.m_iStateRevision < 0 || !RICON_Num.IsFinite(segment.m_fLengthM) || segment.m_fLengthM <= 0
				|| !ValidLoss(segment.m_fLossDbPerKm) || !ValidLoss(segment.m_fJointLossDb) || !ValidLoss(segment.m_fDamageLossDb))
				return RICON_PortLinkResult.Status("INVALID_LINE");
			if (!segment.m_bIntact) return RICON_PortLinkResult.Status("LINE_CUT");
			length += segment.m_fLengthM;
			loss += segment.m_fLengthM * 0.001 * segment.m_fLossDbPerKm + segment.m_fJointLossDb + segment.m_fDamageLossDb;
			segmentRevisions += "." + segment.m_iStateRevision;
		}
		if (!RICON_Num.IsFinite(length) || !ValidLoss(loss)) return RICON_PortLinkResult.Status("INVALID_LINE");

		float rate = Math.Min(tx.m_fRateBps, rx.m_fRateBps);
		RICON_EMeshBackboneKind kind = RICON_EMeshBackboneKind.ETHERNET_CABLE;
		if (tx.m_Profile.m_eMedium == RICON_EInformationMedium.WIRED)
		{
			RICON_WiredDeviceTypeProfile copperTx = RICON_WiredDeviceTypeProfile.Cast(tx.m_Profile);
			RICON_WiredDeviceTypeProfile copperRx = RICON_WiredDeviceTypeProfile.Cast(rx.m_Profile);
			if (!copperTx || !copperRx || copperTx.Check(copperTx.m_eMedium, copperTx.m_sTypeId, m_sConnector, length, rate) != RICON_EDeviceConfigurationCode.ALLOWED
				|| copperRx.Check(copperRx.m_eMedium, copperRx.m_sTypeId, m_sConnector, length, rate) != RICON_EDeviceConfigurationCode.ALLOWED)
				return RICON_PortLinkResult.Status("LINE_PROFILE");
			if (!ValidLoss(m_fLossLimitDb)) return RICON_PortLinkResult.Status("INVALID_LINE");
			result.m_fMarginDb = m_fLossLimitDb - loss;
		}
		else if (tx.m_Profile.m_eMedium == RICON_EInformationMedium.OPTICAL)
		{
			if (!OpticalProfilesFit(tx, rx, length, rate)) return RICON_PortLinkResult.Status("OPTICAL_PROFILE");
			kind = RICON_EMeshBackboneKind.FIBER_OPTIC;
			result.m_fMarginDb = tx.m_fOpticalTxDbm - loss - rx.m_fOpticalRxDbm;
		}
		else return RICON_PortLinkResult.Status("INCOMPATIBLE_PORT");
		if (!RICON_Num.IsFinite(result.m_fMarginDb) || result.m_fMarginDb < 0)
		{
			result.m_sReason = "LOSS_BUDGET";
			return result;
		}
		result.Open(tx, rx, kind, rate, length / m_fPropagationMPerMs);
		result.m_fLengthM = length;
		if (result.m_Link) result.m_Link.m_sPortKey += "/line." + m_iRevision + segmentRevisions;
		return result;
	}

	static bool ValidLoss(float db) { return RICON_Num.IsFinite(db) && db >= 0; }

	static bool OpticalProfilesFit(RICON_TransportPort tx, RICON_TransportPort rx, float reachM, float rate)
	{
		RICON_OpticalDeviceTypeProfile opticalTx = RICON_OpticalDeviceTypeProfile.Cast(tx.m_Profile);
		RICON_OpticalDeviceTypeProfile opticalRx = RICON_OpticalDeviceTypeProfile.Cast(rx.m_Profile);
		return opticalTx && opticalRx
			&& opticalTx.Check(opticalTx.m_eMedium, opticalTx.m_sTypeId, reachM, rate, tx.m_fWavelengthNm, tx.m_fOpticalTxDbm,
				tx.m_fOpticalRxDbm) == RICON_EDeviceConfigurationCode.ALLOWED
			&& opticalRx.Check(opticalRx.m_eMedium, opticalRx.m_sTypeId, reachM, rate, tx.m_fWavelengthNm, rx.m_fOpticalTxDbm,
				rx.m_fOpticalRxDbm) == RICON_EDeviceConfigurationCode.ALLOWED;
	}
}

//! Разрешение на передачу датаграммы через сетевую границу выдаётся для конкретной пары поколений.
class RICON_TransportGateway
{
	bool m_bPowered = true, m_bIngressAllowed, m_bEgressAllowed;
	int m_iOrigin, m_iOriginGeneration, m_iRecipient, m_iRecipientGeneration;
	float m_fRateBps, m_fDelayMs;

	bool Permitted()
	{
		return m_bPowered && m_bIngressAllowed && m_bEgressAllowed && m_iOrigin > 0 && m_iRecipient > 0
			&& m_iOrigin != m_iRecipient && m_iOriginGeneration > 0 && m_iRecipientGeneration > 0;
	}

	protected void BindFlow(RICON_MeshBackboneLink link)
	{
		link.m_iOrigin = m_iOrigin; link.m_iOriginGeneration = m_iOriginGeneration;
		link.m_iRecipient = m_iRecipient; link.m_iRecipientGeneration = m_iRecipientGeneration;
	}

	RICON_PortLinkResult Bridge(int from, int to, string portKey, float moduleRate, float moduleDelay)
	{
		if (!Permitted()) return RICON_PortLinkResult.Status("ACCESS_DENIED");
		if (from <= 0 || to <= 0 || from == to || portKey.IsEmpty() || !RICON_Num.IsFinite(moduleRate) || moduleRate <= 0
			|| !RICON_Num.IsFinite(moduleDelay) || moduleDelay <= 0 || !RICON_Num.IsFinite(m_fRateBps) || m_fRateBps <= 0
			|| !RICON_Num.IsFinite(m_fDelayMs) || m_fDelayMs <= 0) return RICON_PortLinkResult.Status("INVALID_BUDGET");
		RICON_PortLinkResult result = RICON_PortLinkResult.Status("OK");
		result.m_Link = new RICON_MeshBackboneLink();
		result.m_Link.m_iNodeA = from; result.m_Link.m_iNodeB = to; result.m_Link.m_bDirected = true;
		result.m_Link.m_eKind = RICON_EMeshBackboneKind.MEDIA_GATEWAY; result.m_Link.m_sPortKey = portKey;
		result.m_Link.m_fCapacityBps = Math.Min(m_fRateBps, moduleRate); result.m_Link.m_fLatencyMs = Math.Max(m_fDelayMs, moduleDelay);
		BindFlow(result.m_Link);
		return result;
	}

	RICON_PortLinkResult Evaluate(RICON_TransportPort ingress, RICON_TransportPort egress)
	{
		RICON_PortLinkResult result = RICON_PortLinkResult.CheckPorts(ingress, egress);
		if (result.m_sReason != "OK") return result;
		if (!m_bPowered) return RICON_PortLinkResult.Status("POWER_OFF");
		if (!Permitted()) return RICON_PortLinkResult.Status("ACCESS_DENIED");
		result.Open(ingress, egress, RICON_EMeshBackboneKind.MEDIA_GATEWAY, m_fRateBps, m_fDelayMs);
		if (result.m_Link) BindFlow(result.m_Link);
		return result;
	}
}
