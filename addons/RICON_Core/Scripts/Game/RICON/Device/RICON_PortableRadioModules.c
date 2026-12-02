//! Расчётный профиль антенны. При установке станция сохраняет собственный снимок.
class RICON_PortableAntennaProfile
{
	string m_sSocket;
	float m_fLowMHz, m_fHighMHz, m_fGainDb;

	bool IsValid()
	{
		return !m_sSocket.IsEmpty() && RICON_Num.IsFinite(m_fLowMHz) && RICON_Num.IsFinite(m_fHighMHz)
			&& m_fLowMHz > 0 && m_fHighMHz > m_fLowMHz && RICON_Num.IsFinite(m_fGainDb);
	}

	bool Covers(float frequencyMHz, float widthHz)
	{
		if (!RICON_Num.IsFinite(frequencyMHz) || !RICON_Num.IsFinite(widthHz) || widthHz <= 0) return false;
		float halfMHz = widthHz / 2000000.0;
		return frequencyMHz - halfMHz >= m_fLowMHz && frequencyMHz + halfMHz <= m_fHighMHz;
	}
}

//! Одна батарея хранит свой заряд и может питать только одну станцию одновременно.
class RICON_PortableBattery
{
	protected string m_sSocket;
	protected float m_fCapacityWh, m_fChargeWh;
	protected RICON_PortableRadioModules m_Holder;
	protected ref RICON_PortableModuleDefinition m_Definition;

	void RICON_PortableBattery(string socket, float capacityWh, float chargeWh, RICON_PortableModuleDefinition definition = null)
	{
		if (socket.IsEmpty() || !RICON_Num.IsFinite(capacityWh) || !RICON_Num.IsFinite(chargeWh)
			|| capacityWh <= 0 || chargeWh < 0 || chargeWh > capacityWh) return;
		m_sSocket = socket; m_fCapacityWh = capacityWh; m_fChargeWh = chargeWh; m_Definition = definition;
	}

	float ChargeWh() { return m_fChargeWh; }
	float CapacityWh() { return m_fCapacityWh; }
	RICON_PortableModuleDefinition Definition() { return m_Definition; }

	bool Claim(RICON_PortableRadioModules holder, string socket)
	{
		if (!holder || m_Holder || m_sSocket.IsEmpty() || m_sSocket != socket) return false;
		m_Holder = holder;
		return true;
	}

	void Release(RICON_PortableRadioModules holder)
	{
		if (m_Holder == holder) m_Holder = null;
	}

	void Discharge(RICON_PortableRadioModules holder, float drawW, int elapsedMs, float reserveWh)
	{
		if (holder && m_Holder == holder && elapsedMs > 0 && RICON_Num.IsFinite(drawW) && drawW >= 0)
			m_fChargeWh = Math.Max(reserveWh, RICON_EquipmentPowerProfile.RemainingBatteryWh(m_fChargeWh, drawW, elapsedMs));
	}
}

class RICON_PortableRadioModules
{
	protected string m_sAntennaSocket, m_sBatterySocket;
	protected float m_fReserveWh, m_fUnmatchedLossDb, m_fReceiveW;
	protected int m_iRevision = 1, m_iNowMs;
	protected bool m_bPowered;
	protected ref RICON_PortableAntennaProfile m_Antenna;
	protected ref RICON_PortableBattery m_Battery;
	protected ref RICON_PortableBattery m_ReservedBattery;
	protected bool m_bSwapReserved;

	bool Configure(string antennaSocket, string batterySocket, float reserveWh, float receiveW, float unmatchedLossDb, int nowMs)
	{
		if (!m_sAntennaSocket.IsEmpty() || antennaSocket.IsEmpty() || batterySocket.IsEmpty() || nowMs < 0
			|| !RICON_Num.IsFinite(reserveWh) || reserveWh < 0 || !RICON_Num.IsFinite(receiveW) || receiveW <= 0
			|| !RICON_Num.IsFinite(unmatchedLossDb) || unmatchedLossDb <= 0) return false;
		m_sAntennaSocket = antennaSocket; m_sBatterySocket = batterySocket;
		m_fReserveWh = reserveWh; m_fReceiveW = receiveW; m_fUnmatchedLossDb = unmatchedLossDb; m_iNowMs = nowMs;
		return true;
	}

	int Revision() { return m_iRevision; }
	bool HasEnergy() { return m_Battery && m_Battery.ChargeWh() > m_fReserveWh; }

	bool ObservePower(int nowMs, bool nativePowered)
	{
		if (m_sBatterySocket.IsEmpty() || nowMs < m_iNowMs) return false;
		if (m_Battery && m_bPowered && HasEnergy()) m_Battery.Discharge(this, m_fReceiveW, nowMs - m_iNowMs, m_fReserveWh);
		m_iNowMs = nowMs;
		m_bPowered = nativePowered && HasEnergy();
		return true;
	}

	bool SetAntenna(int expectedRevision, RICON_PortableAntennaProfile antenna)
	{
		if (m_sAntennaSocket.IsEmpty() || m_bSwapReserved || expectedRevision != m_iRevision || m_iRevision == int.MAX) return false;
		if (antenna && (!antenna.IsValid() || antenna.m_sSocket != m_sAntennaSocket)) return false;
		m_Antenna = null;
		if (antenna)
		{
			m_Antenna = new RICON_PortableAntennaProfile();
			m_Antenna.m_sSocket = antenna.m_sSocket; m_Antenna.m_fLowMHz = antenna.m_fLowMHz;
			m_Antenna.m_fHighMHz = antenna.m_fHighMHz; m_Antenna.m_fGainDb = antenna.m_fGainDb;
		}
		m_iRevision++;
		return true;
	}

	bool ReserveBatterySwap(int expectedRevision, RICON_PortableBattery next)
	{
		if (m_sBatterySocket.IsEmpty() || m_bSwapReserved || expectedRevision != m_iRevision || m_iRevision == int.MAX || next == m_Battery)
			return false;
		if (next && (next.CapacityWh() <= m_fReserveWh || !next.Claim(this, m_sBatterySocket))) return false;
		m_ReservedBattery = next;
		m_bSwapReserved = true;
		return true;
	}

	bool FinishBatterySwap(bool confirmedOff, out RICON_PortableBattery previous)
	{
		previous = null;
		if (!m_bSwapReserved) return false;
		if (confirmedOff)
		{
			previous = m_Battery;
			if (previous) previous.Release(this);
			m_Battery = m_ReservedBattery;
			m_bPowered = false;
			m_iRevision++;
		}
		else if (m_ReservedBattery) m_ReservedBattery.Release(this);
		m_ReservedBattery = null;
		m_bSwapReserved = false;
		return confirmedOff;
	}

	void Close()
	{
		DropBattery();
		m_sBatterySocket = "";
		m_sAntennaSocket = "";
		m_Antenna = null;
	}

	void DropBattery()
	{
		RICON_PortableBattery discarded;
		FinishBatterySwap(false, discarded);
		if (m_Battery) m_Battery.Release(this);
		m_Battery = null;
		m_bPowered = false;
		if (m_iRevision < int.MAX) m_iRevision++;
	}

	void DropAntenna()
	{
		m_Antenna = null;
		if (m_iRevision < int.MAX) m_iRevision++;
	}

	void ApplyAntenna(RICON_RadioRfProfile profile)
	{
		float gainDb = -m_fUnmatchedLossDb;
		if (AntennaCovers(profile.m_fFrequencyMHz, profile.m_fRxBandwidthHz)) gainDb = m_Antenna.m_fGainDb;
		profile.m_fTxGainDbi += gainDb;
		profile.m_fRxGainDbi += gainDb;
	}

	bool AntennaCovers(float frequencyMHz, float widthHz)
	{
		return m_Antenna && m_Antenna.Covers(frequencyMHz, widthHz);
	}
}
