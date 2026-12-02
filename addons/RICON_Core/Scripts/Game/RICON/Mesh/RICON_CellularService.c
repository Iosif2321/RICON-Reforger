enum RICON_ECellRadioGeneration
{
	PROFILE_2G = 1,
	PROFILE_3G = 2,
	PROFILE_4G = 4,
	PROFILE_5G = 8
}

class RICON_CellSector
{
	ref RICON_TransportPort m_Port;
	string m_sProvider;
	int m_iGenerationMask, m_iSlots;
	float m_fRateBps, m_fDelayMs, m_fMinQualityDb;
	bool m_bBackhaul;

	bool IsValid()
	{
		return m_Port && m_Port.IsValid() && m_Port.m_Profile.m_eMedium == RICON_EInformationMedium.RADIO
			&& m_Port.m_bPowered && m_Port.m_bTransmit && m_Port.m_bReceive && !m_sProvider.IsEmpty()
			&& m_iGenerationMask > 0 && m_iSlots > 0 && RICON_Num.IsFinite(m_fMinQualityDb)
			&& RICON_Num.IsFinite(m_fRateBps) && m_fRateBps > 0 && RICON_Num.IsFinite(m_fDelayMs) && m_fDelayMs > 0;
	}
}

class RICON_CellMeasurement
{
	ref RICON_CellSector m_Sector;
	float m_fQualityDb;
}

class RICON_CellSubscriber
{
	ref RICON_TransportPort m_Port;
	int m_iGeneration, m_iGenerationMask;
	string m_sProvider;
	bool m_bAdmitted;
}

class RICON_CellRegistration
{
	string m_sEndpoint, m_sSector, m_sProvider;
	int m_iGeneration, m_iLastSample = -1;
	bool m_bRevoked;
	ref RICON_TransportPort m_Terminal;
	ref RICON_CellSector m_Serving;
	ref map<string, int> m_mCandidateSince = new map<string, int>();

	void DropServing()
	{
		m_Serving = null;
		m_sSector = "";
		m_mCandidateSince.Clear();
	}
}

//! Профили поколений задаёт сценарий. Ядро сравнивает измерения и владеет регистрацией и квотой сектора.
class RICON_CellularService
{
	protected ref map<int, ref RICON_CellRegistration> m_mSubscribers = new map<int, ref RICON_CellRegistration>();
	protected int m_iNow, m_iFreshMs, m_iTriggerMs;
	protected float m_fHysteresisDb;

	void RICON_CellularService(int freshnessMs = 500, int triggerMs = 150, float hysteresisDb = 3)
	{
		m_iFreshMs = freshnessMs;
		m_iTriggerMs = triggerMs;
		m_fHysteresisDb = hysteresisDb;
	}

	string Step(RICON_CellSubscriber subscriber, array<ref RICON_CellMeasurement> measurements, int observedMs, int nowMs)
	{
		if (nowMs < m_iNow) return "STALE_TIME";
		m_iNow = nowMs;
		Expire();
		if (!subscriber || !subscriber.m_Port || subscriber.m_Port.m_iNode <= 0 || subscriber.m_iGeneration <= 0) return "INVALID_SUBSCRIBER";
		int id = subscriber.m_Port.m_iNode;
		RICON_CellRegistration lease = m_mSubscribers.Get(id);
		if (lease && subscriber.m_iGeneration < lease.m_iGeneration) return "STALE_GENERATION";
		if (!lease || subscriber.m_iGeneration > lease.m_iGeneration)
		{
			lease = new RICON_CellRegistration();
			lease.m_sEndpoint = subscriber.m_Port.Key();
			lease.m_iGeneration = subscriber.m_iGeneration;
			lease.m_sProvider = subscriber.m_sProvider;
			m_mSubscribers.Set(id, lease);
		}
		if (lease.m_sEndpoint != subscriber.m_Port.Key() || lease.m_sProvider != subscriber.m_sProvider) return "STALE_PORT";
		if (!subscriber.m_bAdmitted || subscriber.m_sProvider.IsEmpty() || subscriber.m_iGenerationMask <= 0)
		{
			lease.m_bRevoked = true;
			lease.DropServing();
			return "ACCESS_DENIED";
		}
		if (lease.m_bRevoked) return "ACCESS_DENIED";
		if (!subscriber.m_Port.IsValid() || subscriber.m_Port.m_Profile.m_eMedium != RICON_EInformationMedium.RADIO
			|| !subscriber.m_Port.m_bPowered || !subscriber.m_Port.m_bTransmit || !subscriber.m_Port.m_bReceive)
		{
			lease.DropServing();
			return "TERMINAL_DOWN";
		}
		if (m_iFreshMs <= 0 || m_iTriggerMs < 0 || !RICON_Num.IsFinite(m_fHysteresisDb) || m_fHysteresisDb < 0) return "INVALID_POLICY";
		if (!measurements || observedMs < 0 || observedMs > nowMs || nowMs - observedMs >= m_iFreshMs) return "STALE_MEASUREMENT";
		if (observedMs <= lease.m_iLastSample) return "STALE_MEASUREMENT";
		RICON_CellMeasurement current;
		foreach (RICON_CellMeasurement measurement : measurements)
		{
			if (Compatible(subscriber, measurement) && measurement.m_Sector.m_Port.Key() == lease.m_sSector) current = measurement;
		}
		RICON_CellMeasurement best;
		bool full;
		map<string, int> candidateSince = new map<string, int>();
		foreach (RICON_CellMeasurement candidate : measurements)
		{
			if (candidate == current || !Compatible(subscriber, candidate)) continue;
			string key = candidate.m_Sector.m_Port.Key();
			if (Occupancy(key, id) >= candidate.m_Sector.m_iSlots) { full = true; continue; }
			if (current)
			{
				if (candidate.m_fQualityDb <= current.m_fQualityDb + m_fHysteresisDb) continue;
				int since;
				if (!lease.m_mCandidateSince.Find(key, since)) since = observedMs;
				candidateSince.Set(key, since);
				if (observedMs - since < m_iTriggerMs) continue;
			}
			if (!best || candidate.m_fQualityDb > best.m_fQualityDb || (candidate.m_fQualityDb == best.m_fQualityDb
				&& candidate.m_Sector.m_Port.m_iNode < best.m_Sector.m_Port.m_iNode)) best = candidate;
		}
		lease.m_iLastSample = observedMs;
		lease.m_Terminal = subscriber.m_Port;
		lease.m_mCandidateSince = candidateSince;
		if (best)
		{
			lease.m_Serving = best.m_Sector;
			lease.m_sSector = best.m_Sector.m_Port.Key();
			lease.m_mCandidateSince.Clear();
		}
		else if (current) lease.m_Serving = current.m_Sector;
		else
		{
			lease.DropServing();
			if (full) return "SECTOR_FULL";
			return "NO_COVERAGE";
		}
		if (!lease.m_Serving.m_bBackhaul) return "LOCAL_ONLY";
		return "REGISTERED";
	}

	int ServingNode(int subscriberId, int generation, int nowMs)
	{
		RICON_CellRegistration lease = Current(subscriberId, generation, nowMs);
		if (!lease) return 0;
		return lease.m_Serving.m_Port.m_iNode;
	}

	RICON_PortLinkResult Link(int subscriberId, int generation, int nowMs, bool uplink)
	{
		RICON_CellRegistration lease = Current(subscriberId, generation, nowMs);
		if (!lease) return RICON_PortLinkResult.Status("NOT_REGISTERED");
		RICON_CellSector sector = lease.m_Serving;
		RICON_TransportPort sender = lease.m_Terminal, receiver = sector.m_Port;
		if (!uplink) { sender = sector.m_Port; receiver = lease.m_Terminal; }
		RICON_PortLinkResult result = RICON_PortLinkResult.CheckPorts(sender, receiver);
		if (result.m_sReason != "OK") return result;
		float rate = Math.Min(sector.m_fRateBps, sector.m_Port.m_fRateBps) / Occupancy(lease.m_sSector, 0);
		result.Open(sender, receiver, RICON_EMeshBackboneKind.CELLULAR_LINK, rate, sector.m_fDelayMs);
		if (result.m_Link) result.m_Link.m_sPortKey += "/cell." + generation;
		return result;
	}

	bool HasBackhaul(int subscriberId, int generation, int nowMs)
	{
		RICON_CellRegistration lease = Current(subscriberId, generation, nowMs);
		return lease && lease.m_Serving.m_bBackhaul;
	}

	bool CanExchange(int sender, int senderGeneration, int recipient, int recipientGeneration, int nowMs)
	{
		if (sender == recipient) return false;
		RICON_CellRegistration tx = Current(sender, senderGeneration, nowMs);
		RICON_CellRegistration rx = Current(recipient, recipientGeneration, nowMs);
		return tx && rx && tx.m_Serving.m_sProvider == rx.m_Serving.m_sProvider;
	}

	void Revoke(int subscriberId, int generation)
	{
		RICON_CellRegistration lease = m_mSubscribers.Get(subscriberId);
		if (lease && lease.m_iGeneration == generation)
		{
			lease.m_bRevoked = true;
			lease.DropServing();
		}
	}

	protected RICON_CellRegistration Current(int id, int generation, int nowMs)
	{
		if (nowMs < m_iNow) return null;
		m_iNow = nowMs;
		Expire();
		RICON_CellRegistration lease = m_mSubscribers.Get(id);
		if (!lease || !lease.m_Serving || lease.m_iGeneration != generation) return null;
		return lease;
	}

	protected void Expire()
	{
		foreach (int id, RICON_CellRegistration lease : m_mSubscribers)
		{
			if (lease.m_Serving && (m_iNow - lease.m_iLastSample >= m_iFreshMs || !lease.m_Terminal.m_bPowered || lease.m_Terminal.Key() != lease.m_sEndpoint
				|| !lease.m_Serving.IsValid() || lease.m_Serving.m_Port.Key() != lease.m_sSector
				|| lease.m_Serving.m_sProvider != lease.m_sProvider)) lease.DropServing();
		}
	}

	protected int Occupancy(string sector, int excluding)
	{
		int count;
		foreach (int id, RICON_CellRegistration lease : m_mSubscribers)
			if (id != excluding && lease.m_sSector == sector) count++;
		return count;
	}

	protected static bool Compatible(RICON_CellSubscriber subscriber, RICON_CellMeasurement observation)
	{
		if (!observation || !observation.m_Sector || !observation.m_Sector.IsValid()) return false;
		RICON_CellSector sector = observation.m_Sector;
		return sector.m_Port.m_iNode != subscriber.m_Port.m_iNode && sector.m_sProvider == subscriber.m_sProvider
			&& (sector.m_iGenerationMask & subscriber.m_iGenerationMask) != 0 && RICON_Num.IsFinite(observation.m_fQualityDb)
			&& observation.m_fQualityDb >= sector.m_fMinQualityDb;
	}
}
