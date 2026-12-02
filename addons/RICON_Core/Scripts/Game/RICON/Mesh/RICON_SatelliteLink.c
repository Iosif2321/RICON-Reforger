enum RICON_ESatelliteMode
{
	NARROWBAND,
	LEO,
	GEO
}

//! Сценарный круговой пролёт в локальной системе координат. Для GEO направление задано сценарием.
class RICON_SatelliteTrack
{
	static const float EARTH_RADIUS_M = 6371000;
	RICON_ESatelliteMode m_eMode;
	int m_iId, m_iRevision, m_iPeriodMs, m_iPhaseMs, m_iAcquireMs;
	float m_fAltitudeM, m_fProcessingMs, m_fUplinkBps, m_fDownlinkBps;
	float m_fUplinkMarginDb, m_fDownlinkMarginDb;
	vector m_vReference, m_vAzimuth = "1 0 0", m_vFixedDirection = "0 1 0";
	bool m_bBackhaul = true;

	bool PositionAt(int nowMs, out vector position)
	{
		if (nowMs < 0 || m_iId <= 0 || m_iRevision <= 0 || m_iAcquireMs < 0
			|| !RICON_Num.IsFinite(m_fAltitudeM) || m_fAltitudeM <= 0 || !RICON_Num.IsFiniteVector(m_vReference)) return false;
		if (m_eMode == RICON_ESatelliteMode.LEO)
		{
			vector horizontal = Vector(m_vAzimuth[0], 0, m_vAzimuth[2]);
			float length = horizontal.Length();
			if (m_iPeriodMs <= 0 || m_iPhaseMs < 0 || !RICON_Num.IsFinite(length) || length <= 0) return false;
			int elapsed = nowMs % m_iPeriodMs;
			int offset = m_iPhaseMs % m_iPeriodMs;
			float angle = 2 * Math.PI * (elapsed / (float)m_iPeriodMs + offset / (float)m_iPeriodMs);
			float radius = EARTH_RADIUS_M + m_fAltitudeM;
			position = m_vReference + horizontal / length * (radius * Math.Sin(angle))
				+ Vector(0, radius * Math.Cos(angle) - EARTH_RADIUS_M, 0);
		}
		else
		{
			if (m_eMode != RICON_ESatelliteMode.NARROWBAND && m_eMode != RICON_ESatelliteMode.GEO) return false;
			if (!RICON_Num.IsFiniteVector(m_vFixedDirection) || m_vFixedDirection[1] <= 0) return false;
			position = m_vReference + m_vFixedDirection * (m_fAltitudeM / m_vFixedDirection[1]);
		}
		return RICON_Num.IsFiniteVector(position);
	}
}

class RICON_SatelliteTerminal
{
	ref RICON_TransportPort m_Port;
	vector m_vPosition, m_vBoresight = "0 1 0";
	float m_fMinElevationDeg = 5, m_fConeDeg = 90, m_fSkewErrorDeg, m_fMaxSkewDeg = 10;
	int m_iSupportedModes = 7;
	bool m_bMoving, m_bMobility;
}

//! Независимые наблюдения двух лучей полезной линии и помех у их приёмников.
class RICON_SatelliteObservation
{
	ref RICON_SatelliteTrack m_Track;
	bool m_bUplinkVisible = true, m_bDownlinkVisible = true;
	bool m_bUplinkInterferenceVisible, m_bDownlinkInterferenceVisible;
	float m_fUplinkWeatherDb, m_fDownlinkWeatherDb, m_fUplinkJammerToNoiseDb, m_fDownlinkJammerToNoiseDb;
}

class RICON_SatelliteLink
{
	static const float LIGHT_M_PER_MS = 299792.458;
	protected int m_iTrack, m_iRevision, m_iSince, m_iNow;
	protected string m_sTerminals;

	RICON_PortLinkResult Step(RICON_SatelliteTerminal tx, RICON_SatelliteTerminal rx,
		array<ref RICON_SatelliteObservation> observations, int nowMs)
	{
		if (nowMs < m_iNow) return RICON_PortLinkResult.Status("STALE_TIME");
		m_iNow = nowMs;
		if (!tx || !rx || !observations) return Lose("INVALID_TERMINAL");
		RICON_PortLinkResult result = RICON_PortLinkResult.CheckPorts(tx.m_Port, rx.m_Port);
		if (result.m_sReason != "OK") return Lose(result.m_sReason);
		if (tx.m_Port.m_Profile.m_eMedium != RICON_EInformationMedium.RADIO
			|| rx.m_Port.m_Profile.m_eMedium != RICON_EInformationMedium.RADIO
			|| tx.m_Port.m_sConnector != rx.m_Port.m_sConnector) return Lose("SATELLITE_PROFILE");
		if ((tx.m_bMoving && !tx.m_bMobility) || (rx.m_bMoving && !rx.m_bMobility)) return Lose("MOVEMENT");

		RICON_SatelliteTrack chosen;
		float delay, margin;
		bool visible;
		foreach (RICON_SatelliteObservation observation : observations)
		{
			if (!observation || !observation.m_Track || !observation.m_bUplinkVisible || !observation.m_bDownlinkVisible) continue;
			RICON_SatelliteTrack track = observation.m_Track;
			vector position;
			if (!track.PositionAt(nowMs, position) || !RICON_Num.IsFinite(track.m_fProcessingMs) || track.m_fProcessingMs < 0
				|| !RICON_Num.IsFinite(track.m_fUplinkBps) || track.m_fUplinkBps <= 0
				|| !RICON_Num.IsFinite(track.m_fDownlinkBps) || track.m_fDownlinkBps <= 0) continue;
			vector up = position - tx.m_vPosition, down = position - rx.m_vPosition;
			if (!Sees(tx, up, track.m_eMode) || !Sees(rx, down, track.m_eMode)
				|| up.Length() > tx.m_Port.m_Profile.m_fMaxReachM || down.Length() > rx.m_Port.m_Profile.m_fMaxReachM) continue;
			visible = true;
			float upMargin = LegMargin(track, up.Length(), track.m_fUplinkMarginDb, observation.m_fUplinkWeatherDb,
				observation.m_bUplinkInterferenceVisible, observation.m_fUplinkJammerToNoiseDb);
			float downMargin = LegMargin(track, down.Length(), track.m_fDownlinkMarginDb, observation.m_fDownlinkWeatherDb,
				observation.m_bDownlinkInterferenceVisible, observation.m_fDownlinkJammerToNoiseDb);
			if (upMargin < 0 || downMargin < 0) continue;
			float candidate = (up.Length() + down.Length()) / LIGHT_M_PER_MS + track.m_fProcessingMs;
			if (!RICON_Num.IsFinite(candidate)) continue;
			if (chosen && chosen.m_bBackhaul && !track.m_bBackhaul) continue;
			if (chosen && track.m_bBackhaul == chosen.m_bBackhaul)
			{
				bool keep = chosen.m_iId == m_iTrack && chosen.m_iRevision == m_iRevision;
				bool resume = track.m_iId == m_iTrack && track.m_iRevision == m_iRevision;
				if (keep || (!resume && (candidate > delay || (candidate == delay && track.m_iId >= chosen.m_iId)))) continue;
			}
			chosen = track;
			delay = candidate;
			margin = Math.Min(upMargin, downMargin);
		}
		if (!chosen)
		{
			if (visible) return Lose("SATELLITE_BUDGET");
			return Lose("NO_SKY_PATH");
		}
		string terminals = tx.m_Port.Key() + ">" + rx.m_Port.Key();
		if (chosen.m_iId != m_iTrack || chosen.m_iRevision != m_iRevision || terminals != m_sTerminals)
		{
			m_iTrack = chosen.m_iId;
			m_iRevision = chosen.m_iRevision;
			m_sTerminals = terminals;
			m_iSince = nowMs;
		}
		if (nowMs - m_iSince < chosen.m_iAcquireMs) return RICON_PortLinkResult.Status("ACQUIRING");
		if (!chosen.m_bBackhaul) return RICON_PortLinkResult.Status("NO_BACKHAUL");
		result.Open(tx.m_Port, rx.m_Port, RICON_EMeshBackboneKind.SATCOM_LINK, Math.Min(chosen.m_fUplinkBps, chosen.m_fDownlinkBps), delay);
		if (result.m_Link) result.m_Link.m_sPortKey += string.Format("/sat.%1.%2", m_iTrack, m_iRevision);
		result.m_fMarginDb = margin;
		return result;
	}

	protected RICON_PortLinkResult Lose(string reason)
	{
		m_iTrack = 0;
		return RICON_PortLinkResult.Status(reason);
	}

	protected static bool Sees(RICON_SatelliteTerminal terminal, vector toward, RICON_ESatelliteMode mode)
	{
		if ((terminal.m_iSupportedModes & (1 << mode)) == 0 || !RICON_Num.IsFinite(terminal.m_Port.m_Profile.m_fMaxReachM)
			|| terminal.m_fMinElevationDeg < 0 || terminal.m_fMinElevationDeg > 90
			|| !RICON_ShortRangeLink.InCone("0 1 0", toward, 90 - terminal.m_fMinElevationDeg)
			|| !RICON_ShortRangeLink.InCone(terminal.m_vBoresight, toward, terminal.m_fConeDeg)) return false;
		return mode != RICON_ESatelliteMode.GEO || (RICON_Num.IsFinite(terminal.m_fSkewErrorDeg)
			&& Math.AbsFloat(terminal.m_fSkewErrorDeg) <= terminal.m_fMaxSkewDeg);
	}

	protected static float LegMargin(RICON_SatelliteTrack track, float distance, float clearMargin, float weather,
		bool jamVisible, float jammerToNoise)
	{
		if (!RICON_Num.IsFinite(clearMargin) || !RICON_CablePath.ValidLoss(weather)) return -1;
		float noiseRise;
		if (jamVisible)
		{
			array<float> power = {0, jammerToNoise};
			if (!RICON_Num.TryPowerSumDbm(power, noiseRise)) return -1;
		}
		float margin = clearMargin - 20 * Math.Log10(distance / track.m_fAltitudeM) - weather - noiseRise;
		if (!RICON_Num.IsFinite(margin)) return -1;
		return margin;
	}

	static string NavigationStatus(int fixes, bool antennaPowered, bool navigationBudgetUsable)
	{
		if (!antennaPowered) return "POWER_OFF";
		if (!navigationBudgetUsable) return "NAVIGATION_BUDGET";
		if (fixes < 4) return "NO_FIX";
		return "FIX";
	}
}
