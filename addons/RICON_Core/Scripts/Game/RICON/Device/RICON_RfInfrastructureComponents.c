//! Режимы работы ретранслятора (Ф-08): дуплексный разнос, кросс-диапазонный (напр. УКВ <-> КВ) и симплексный «попугай».
enum RICON_ERelayMode
{
	DUPLEX = 0,
	CROSS_BAND_DUPLEX = 1,
	SIMPLEX_PARROT = 2
}

//! Запрос на расчёт двуплечевого ретранслятора (TX -> Ретранслятор -> RX) (Ф-08).
class RICON_RelayHopRequest
{
	vector m_vTxPos;
	float m_fTxFreqMHz;
	float m_fTxPowerDbm;
	float m_fTxGainDbi;
	float m_fTxCtcssHz;
	string m_sTxKey;

	vector m_vRelayPos;
	float m_fRelayInputMHz;
	float m_fRelayOutputMHz;
	float m_fRelayPowerDbm;
	float m_fRelayRxGainDbi;
	float m_fRelayTxGainDbi;
	float m_fRelayRxSensDbm = -105.0;
	float m_fRequiredCtcssHz;
	string m_sRequiredKey;

	vector m_vRxPos;
	float m_fRxGainDbi;
	float m_fRxSensDbm = -105.0;

	string m_sUplinkBandId;
	string m_sUplinkModelId;
	string m_sDownlinkBandId;
	string m_sDownlinkModelId;
	float m_fMinOpenSinrDb = -2.0;
	RICON_ERelayMode m_eMode = RICON_ERelayMode.DUPLEX;
	float m_fUplinkJamDbm = -999.0;
	float m_fDownlinkJamDbm = -999.0;
}

//! Итог честного двуплечевого расчёта трассы TX -> Ретранслятор -> RX по рельефу и помехам (Ф-08).
class RICON_RelayHopResult
{
	bool m_bValid;
	bool m_bRelayOpened;
	bool m_bEndToEndReachable;
	string m_sRejectReason;
	float m_fUplinkRxDbm;
	float m_fUplinkSinrDb;
	float m_fDownlinkRxDbm;
	float m_fDownlinkSinrDb;
	bool m_bCrossBand;
	RICON_ERelayMode m_eMode;
}

//! Чистый буфер симплексного ретранслятора («попугая», Ф-08): запись, пауза и отложенный повтор реплики.
class RICON_SimplexParrotBuffer
{
	int m_iDelayMs = 250;
	int m_iMaxDurationMs = 15000;
	bool m_bRecording;
	bool m_bPlaying;
	int m_iRecordStartMs = -1;
	int m_iPlayStartMs = -1;
	int m_iDurationMs;
	int m_iSenderId;
	string m_sPayload;

	bool BeginRecord(int senderId, string payload, int nowMs)
	{
		if (m_bRecording || m_bPlaying || senderId <= 0 || nowMs < 0) return false;
		m_bRecording = true;
		m_iSenderId = senderId;
		m_sPayload = payload;
		m_iRecordStartMs = nowMs;
		m_iPlayStartMs = -1;
		m_iDurationMs = 0;
		return true;
	}

	bool EndRecord(int nowMs)
	{
		if (!m_bRecording || nowMs <= m_iRecordStartMs) return false;
		m_bRecording = false;
		m_iDurationMs = Math.Clamp(nowMs - m_iRecordStartMs, 50, m_iMaxDurationMs);
		m_iPlayStartMs = nowMs + m_iDelayMs;
		return true;
	}

	bool PollPlayback(int nowMs, out string outPayload)
	{
		outPayload = "";
		if (m_iPlayStartMs < 0 || m_iDurationMs <= 0) return false;
		if (nowMs < m_iPlayStartMs) return false;
		if (nowMs < m_iPlayStartMs + m_iDurationMs)
		{
			m_bPlaying = true;
			outPayload = m_sPayload;
			return true;
		}
		m_bPlaying = false;
		m_iPlayStartMs = -1;
		m_iDurationMs = 0;
		m_sPayload = "";
		return false;
	}
}

class RICON_RelayStationComponentClass : ScriptComponentClass {}

//! Explicit prefab classification. A generic WORLD radio is not a relay station.
class RICON_RelayStationComponent : ScriptComponent
{
	protected bool m_bDeleted;
	protected bool m_bRoleRevoked;
	protected bool m_bGmEnabled = true;
	protected RICON_ERelayMode m_eRelayMode = RICON_ERelayMode.DUPLEX;
	protected float m_fGmInputMHz = 38;
	protected float m_fGmOutputMHz = 38.2;
	protected float m_fGmPowerDbm = 30;
	protected float m_fGmStockRangeM = 1500;
	protected float m_fCtcssToneHz = 0.0;
	protected string m_sAccessKey = "";
	protected ref RICON_SimplexParrotBuffer m_Parrot = new RICON_SimplexParrotBuffer();
	protected static ref array<RICON_RelayStationComponent> s_aLiveRelays = {};

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (s_aLiveRelays.Find(this) < 0) s_aLiveRelays.Insert(this);
		SetEventMask(owner, EntityEvent.INIT);
	}

	static void CollectLiveRelays(BaseWorld world, notnull array<RICON_RelayStationComponent> outRelays)
	{
		outRelays.Clear();
		if (!world) return;
		for (int i = s_aLiveRelays.Count() - 1; i >= 0; i--)
		{
			RICON_RelayStationComponent st = s_aLiveRelays[i];
			if (!st || st.m_bDeleted || !st.GetOwner() || st.GetOwner().IsDeleted())
			{
				s_aLiveRelays.Remove(i);
				continue;
			}
			if (st.GetOwner().GetWorld() == world && st.m_bGmEnabled && !st.m_bRoleRevoked)
				outRelays.Insert(st);
		}
	}

	override void EOnInit(IEntity owner) { ApplyStockRelay(); }

	bool IsGmEnabled() { return m_bGmEnabled && !m_bDeleted && !m_bRoleRevoked; }

	void ToggleGmEnabled()
	{
		if (!RICON_CommsManagerComponent.IsAuthority() || m_bDeleted || m_bRoleRevoked) return;
		m_bGmEnabled = !m_bGmEnabled;
		ApplyStockRelay();
	}

	RICON_ERelayMode CycleRelayMode()
	{
		if (!RICON_CommsManagerComponent.IsAuthority() || m_bDeleted || m_bRoleRevoked) return m_eRelayMode;
		int nextMode = (m_eRelayMode + 1) % 3;
		m_eRelayMode = nextMode;
		ApplyStockRelay();
		return m_eRelayMode;
	}

	float ReadGmField(RICON_EGmRfField field)
	{
		switch (field)
		{
			case RICON_EGmRfField.RELAY_ENABLED: return m_bGmEnabled;
			case RICON_EGmRfField.RELAY_INPUT: return m_fGmInputMHz;
			case RICON_EGmRfField.RELAY_OUTPUT: return m_fGmOutputMHz;
			case RICON_EGmRfField.RELAY_POWER: return m_fGmPowerDbm;
			case RICON_EGmRfField.RELAY_STOCK_RANGE: return m_fGmStockRangeM;
			case RICON_EGmRfField.RELAY_MODE: return m_eRelayMode;
		}
		return 0;
	}

	void WriteGmField(RICON_EGmRfField field, float value)
	{
		if (!RICON_CommsManagerComponent.IsAuthority() || m_bDeleted || m_bRoleRevoked || !RICON_Num.IsFinite(value)) return;
		switch (field)
		{
			case RICON_EGmRfField.RELAY_ENABLED: m_bGmEnabled = value >= 0.5; break;
			case RICON_EGmRfField.RELAY_MODE:
				int rm = Math.Clamp(Math.Round(value), 0, 2);
				m_eRelayMode = rm;
				ApplyStockRelay();
				return;
			case RICON_EGmRfField.RELAY_INPUT:
				if (value >= 1.5 && value <= 30000.0) m_fGmInputMHz = value;
				break;
			case RICON_EGmRfField.RELAY_OUTPUT:
				if (value >= 1.5 && value <= 30000.0) m_fGmOutputMHz = value;
				break;
			case RICON_EGmRfField.RELAY_POWER:
				if (value >= -30 && value <= 70) m_fGmPowerDbm = value;
				break;
			case RICON_EGmRfField.RELAY_STOCK_RANGE:
				if (value >= 1 && value <= 12000) m_fGmStockRangeM = value;
				break;
		}
		if (RICON_RadioBandClassifier.Classify(m_fGmInputMHz) != RICON_RadioBandClassifier.Classify(m_fGmOutputMHz))
			m_eRelayMode = RICON_ERelayMode.CROSS_BAND_DUPLEX;
		ApplyStockRelay();
	}

	void ConfigureCrossBandAndAccess(RICON_ERelayMode mode, float inputMHz, float outputMHz, float powerDbm,
		float ctcssToneHz = 0.0, string accessKey = "")
	{
		if (inputMHz >= 1.5 && inputMHz <= 30000.0) m_fGmInputMHz = inputMHz;
		if (outputMHz >= 1.5 && outputMHz <= 30000.0) m_fGmOutputMHz = outputMHz;
		if (powerDbm >= -30.0 && powerDbm <= 70.0) m_fGmPowerDbm = powerDbm;
		m_eRelayMode = mode;
		if (ctcssToneHz >= 67.0 && ctcssToneHz <= 254.1) m_fCtcssToneHz = ctcssToneHz;
		else m_fCtcssToneHz = 0.0;
		m_sAccessKey = accessKey;
	}

	RICON_ERelayMode ReadRelayMode() { return m_eRelayMode; }
	float ReadInputMHz() { return m_fGmInputMHz; }
	float ReadOutputMHz() { return m_fGmOutputMHz; }
	float ReadCtcssToneHz() { return m_fCtcssToneHz; }

	//! Фильтрация входящего сигнала ретранслятора по частоте, субтону CTCSS и ключу (Ф-08).
	static bool MatchesAccessFilter(float inputMHz, float requiredCtcssHz, string requiredKey,
		float txFreqMHz, float txCtcssHz = 0.0, string txKey = "", float freqToleranceMHz = 0.015)
	{
		if (!RICON_Num.IsFinite(inputMHz) || !RICON_Num.IsFinite(txFreqMHz) || inputMHz <= 0.0)
			return false;
		if (Math.AbsFloat(txFreqMHz - inputMHz) > freqToleranceMHz)
			return false;
		if (requiredCtcssHz > 0.0 && Math.AbsFloat(txCtcssHz - requiredCtcssHz) > 1.0)
			return false;
		if (!requiredKey.IsEmpty() && txKey != requiredKey)
			return false;
		return true;
	}

	bool AcceptsInputSignal(float txFreqMHz, float txCtcssHz = 0.0, string txKey = "", float freqToleranceMHz = 0.015)
	{
		if (!m_bGmEnabled || m_bDeleted || m_bRoleRevoked) return false;
		return MatchesAccessFilter(m_fGmInputMHz, m_fCtcssToneHz, m_sAccessKey, txFreqMHz, txCtcssHz, txKey, freqToleranceMHz);
	}

	//! Честный расчёт двух плеч ретранслятора: (TX -> Ретранслятор) + (Ретранслятор -> RX) с рельефом и кросс-бэндом (Ф-08).
	static RICON_RelayHopResult EvaluateTwoLegRelay(RICON_RelayHopRequest req,
		RICON_LinkEvaluator uplinkEval, RICON_LinkEvaluator downlinkEval)
	{
		RICON_RelayHopResult res = new RICON_RelayHopResult();
		if (!req || !uplinkEval || !downlinkEval
			|| !RICON_Num.IsFiniteVector(req.m_vTxPos) || !RICON_Num.IsFiniteVector(req.m_vRelayPos)
			|| !RICON_Num.IsFiniteVector(req.m_vRxPos))
		{
			res.m_sRejectReason = "INVALID_INPUT";
			return res;
		}
		res.m_eMode = req.m_eMode;
		res.m_bCrossBand = (RICON_RadioBandClassifier.Classify(req.m_fRelayInputMHz) != RICON_RadioBandClassifier.Classify(req.m_fRelayOutputMHz));
		res.m_bValid = true;
		if (!MatchesAccessFilter(req.m_fRelayInputMHz, req.m_fRequiredCtcssHz, req.m_sRequiredKey,
			req.m_fTxFreqMHz, req.m_fTxCtcssHz, req.m_sTxKey))
		{
			res.m_sRejectReason = "ACCESS_DENIED";
			return res;
		}

		// Плечо 1: передатчик -> вход ретранслятора
		RICON_LinkQuery qUp = new RICON_LinkQuery();
		qUp.m_vTxPos = req.m_vTxPos;
		qUp.m_vRxPos = req.m_vRelayPos;
		qUp.m_fFrequencyMHz = req.m_fRelayInputMHz;
		qUp.m_fBandwidthHz = 25000.0;
		qUp.m_fTxPowerDbm = req.m_fTxPowerDbm;
		qUp.m_fTxGainDbi = req.m_fTxGainDbi;
		qUp.m_fRxGainDbi = req.m_fRelayRxGainDbi;
		qUp.m_fRxNoiseFigureDb = 6.0;
		qUp.m_bHasRxSensitivity = true;
		qUp.m_fRxSensitivityDbm = req.m_fRelayRxSensDbm;
		qUp.m_sBandId = req.m_sUplinkBandId;
		qUp.m_sModelId = req.m_sUplinkModelId;
		qUp.m_sNoiseEnvironmentId = "none";
		qUp.m_sIntelligibilityModelId = RICON_LinearTestIntelligibility.MODEL_ID;
		if (RICON_Num.IsFinite(req.m_fUplinkJamDbm) && req.m_fUplinkJamDbm > -300.0)
		{
			qUp.m_bHasInterference = true;
			qUp.m_fInterferenceDbm = req.m_fUplinkJamDbm;
		}

		RICON_LinkBudget bUp = uplinkEval.Evaluate(qUp);
		if (!bUp || !bUp.m_bValid)
		{
			res.m_sRejectReason = "UPLINK_EVAL_FAILED";
			return res;
		}
		res.m_fUplinkRxDbm = bUp.m_fRxPowerDbm;
		res.m_fUplinkSinrDb = bUp.m_fSinrDb;
		if (bUp.m_fRxPowerDbm < bUp.m_fSensitivityDbm || bUp.m_fSinrDb < req.m_fMinOpenSinrDb)
		{
			res.m_sRejectReason = "UPLINK_BELOW_THRESHOLD";
			return res;
		}
		res.m_bRelayOpened = true;

		// Плечо 2: выход ретранслятора -> приёмник
		RICON_LinkQuery qDown = new RICON_LinkQuery();
		qDown.m_vTxPos = req.m_vRelayPos;
		qDown.m_vRxPos = req.m_vRxPos;
		qDown.m_fFrequencyMHz = req.m_fRelayOutputMHz;
		qDown.m_fBandwidthHz = 25000.0;
		qDown.m_fTxPowerDbm = req.m_fRelayPowerDbm;
		qDown.m_fTxGainDbi = req.m_fRelayTxGainDbi;
		qDown.m_fRxGainDbi = req.m_fRxGainDbi;
		qDown.m_fRxNoiseFigureDb = 6.0;
		qDown.m_bHasRxSensitivity = true;
		qDown.m_fRxSensitivityDbm = req.m_fRxSensDbm;
		qDown.m_sBandId = req.m_sDownlinkBandId;
		qDown.m_sModelId = req.m_sDownlinkModelId;
		qDown.m_sNoiseEnvironmentId = "none";
		qDown.m_sIntelligibilityModelId = RICON_LinearTestIntelligibility.MODEL_ID;
		if (RICON_Num.IsFinite(req.m_fDownlinkJamDbm) && req.m_fDownlinkJamDbm > -300.0)
		{
			qDown.m_bHasInterference = true;
			qDown.m_fInterferenceDbm = req.m_fDownlinkJamDbm;
		}

		RICON_LinkBudget bDown = downlinkEval.Evaluate(qDown);
		if (!bDown || !bDown.m_bValid)
		{
			res.m_sRejectReason = "DOWNLINK_EVAL_FAILED";
			return res;
		}
		res.m_fDownlinkRxDbm = bDown.m_fRxPowerDbm;
		res.m_fDownlinkSinrDb = bDown.m_fSinrDb;
		if (bDown.m_fRxPowerDbm < bDown.m_fSensitivityDbm || bDown.m_fSinrDb < req.m_fMinOpenSinrDb)
		{
			res.m_sRejectReason = "DOWNLINK_BELOW_THRESHOLD";
			return res;
		}
		res.m_bEndToEndReachable = true;
		res.m_sRejectReason = "OK";
		return res;
	}

	//! Запуск записи реплики симплексным ретранслятором («попугай», Ф-08).
	bool ParrotBeginRecord(int senderId, string payload, int nowMs)
	{
		if (!m_bGmEnabled || m_bDeleted || m_bRoleRevoked || !m_Parrot) return false;
		if (!m_Parrot.BeginRecord(senderId, payload, nowMs)) return false;
		m_eRelayMode = RICON_ERelayMode.SIMPLEX_PARROT;
		return true;
	}

	//! Завершение записи: ставит буфер в очередь на отложенный повтор (delayMs).
	bool ParrotEndRecord(int nowMs)
	{
		return m_Parrot && m_Parrot.EndRecord(nowMs);
	}

	//! Опрос состояния воспроизведения «попугая» в момент nowMs.
	bool ParrotPollPlayback(int nowMs, out string outPayload)
	{
		outPayload = "";
		return m_Parrot && m_Parrot.PollPlayback(nowMs, outPayload);
	}

	protected void ApplyStockRelay()
	{
		IEntity owner = GetOwner();
		if (!RICON_CommsManagerComponent.IsAuthority() || m_bDeleted || !owner || !owner.GetWorld()
			|| owner.GetWorld().IsEditMode()) return;
		BaseRadioComponent radio = RICON_GameRadioEquipment.ReadNativeRadio(owner);
		if (!radio) return;
		bool active = m_bGmEnabled && !m_bRoleRevoked && !RICON_StartupStatusProtocol.InGameVoiceRequested();
		bool configuredInput = false;
		for (int i = 0; i < radio.TransceiversCount(); i++)
		{
			RelayTransceiver relay = RelayTransceiver.Cast(radio.GetTransceiver(i));
			if (!relay)
			{
				BaseTransceiver txSlot = radio.GetTransceiver(i);
				if (active && configuredInput && txSlot && Math.AbsFloat(m_fGmOutputMHz - m_fGmInputMHz) > 0.001)
				{
					int outTune = Math.Round(m_fGmOutputMHz * 1000);
					if (txSlot.GetFrequency() != outTune) txSlot.SetFrequency(outTune);
				}
				continue;
			}
			if (active && !configuredInput)
			{
				int tune = Math.Round(m_fGmInputMHz * 1000);
				if (relay.GetFrequency() != tune) relay.SetFrequency(tune);
				if (relay.GetRange() != m_fGmStockRangeM) relay.SetRange(m_fGmStockRangeM);
			}
			if (relay.IsMuted() == (active && !configuredInput)) relay.SetMuteState(!(active && !configuredInput));
			configuredInput = true;
		}
	}
	bool MatchesRadio(BaseRadioComponent radio)
	{
		IEntity owner = GetOwner();
		return m_bGmEnabled && !m_bDeleted && !m_bRoleRevoked && owner && !owner.IsDeleted() && owner.GetWorld() && !owner.GetWorld().IsEditMode()
			&& radio && radio.GetOwner() == owner && radio.IsPowered()
			&& owner.FindComponent(RICON_RelayStationComponent) == this;
	}

	bool RevokeRole()
	{
		if (!RICON_CommsManagerComponent.IsAuthority()) return false;
		m_bRoleRevoked = true;
		ApplyStockRelay();
		return true;
	}

	override void OnDelete(IEntity owner)
	{
		m_bDeleted = true;
		s_aLiveRelays.RemoveItem(this);
		super.OnDelete(owner);
	}
}

class RICON_JammerComponentClass : ScriptComponentClass {}

//! Only this explicitly classified game object projects an EW source into the pure RF model.
class RICON_JammerComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Включение от отдельного модуля стойки")]
	protected bool m_bRequiresRack;
	[Attribute("0", UIWidgets.CheckBox, "Активен при спавне в мире")]
	protected bool m_bStartActive;
	[Attribute("38", UIWidgets.EditBox, "Центральная частота РЭБ, МГц")]
	protected float m_fDefaultFreqMHz = 38.0;
	[Attribute("250", UIWidgets.EditBox, "Полоса РЭБ, кГц")]
	protected float m_fDefaultBwKHz = 250.0;
	[Attribute("38", UIWidgets.EditBox, "Мощность РЭБ, дБм")]
	protected float m_fDefaultPowerDbm = 38.0;

	[RplProp()]
	protected bool m_bLiveEnabled;
	[RplProp()]
	protected int m_iLiveMode;

	protected ref RICON_RfNoiseEmitter m_Settings;
	protected vector m_vSealedOrigin;
	protected bool m_bAllowMobile = true;
	protected RICON_EJammerMode m_eMode = RICON_EJammerMode.SPOT;
	protected float m_fSweepMinMHz = 30.0;
	protected float m_fSweepMaxMHz = 88.0;
	protected int m_iSweepPeriodMs = 1000;
	protected bool m_bDeleted;
	protected bool m_bRoleRevoked;

	protected static ref array<RICON_JammerComponent> s_aLiveJammers = {};

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (s_aLiveJammers.Find(this) < 0) s_aLiveJammers.Insert(this);
		if (m_bStartActive && RICON_CommsManagerComponent.IsAuthority())
			m_bLiveEnabled = true;
	}

	bool IsLiveEnabled()
	{
		if (m_bDeleted || m_bRoleRevoked) return false;
		if (m_bRequiresRack && !m_bRackManaged) return false;
		if (m_bRackManaged) return m_bLiveEnabled;
		if (m_Settings) return m_Settings.m_bActive;
		return m_bLiveEnabled;
	}

	[RplProp()]
	protected bool m_bRackManaged;

	bool SetRackEmissionState(RICON_RadioRackComponent rack, bool enabled)
	{
		if (!Replication.IsServer() || !rack || rack.GetOwner() != GetOwner() || (enabled && (!LiveObject() || !rack.CanPowerEmitter()))) return false;
		m_bRackManaged = true;
		m_bLiveEnabled = enabled;
		if (m_Settings) m_Settings.m_bActive = enabled;
		Replication.BumpMe();
		return true;
	}

	RICON_EJammerMode GetLiveMode()
	{
		if (m_Settings) return m_eMode;
		return m_iLiveMode;
	}

	float GetDefaultFreqMHz() { return m_fDefaultFreqMHz; }
	float GetDefaultPowerDbm() { return m_fDefaultPowerDbm; }

	bool HasLivePowerControl()
	{
		if (!m_bRackManaged && !m_bRequiresRack) return true;
		IEntity owner = GetOwner();
		if (!owner) return false;
		RICON_RadioRackComponent rack = RICON_RadioRackComponent.Cast(owner.FindComponent(RICON_RadioRackComponent));
		return rack && rack.CanPowerEmitter();
	}

	bool ToggleLiveEnabled()
	{
		if (m_bRackManaged || m_bRequiresRack)
		{
			IEntity owner = GetOwner();
			if (!owner || owner.IsDeleted()) return false;
			RICON_RadioRackComponent rack = RICON_RadioRackComponent.Cast(owner.FindComponent(RICON_RadioRackComponent));
			return rack && rack.ToggleRackEmitter();
		}
		if (!RICON_CommsManagerComponent.IsAuthority() || m_bDeleted || m_bRoleRevoked || !LiveObject()) return false;
		m_bLiveEnabled = !IsLiveEnabled();
		if (m_Settings) m_Settings.m_bActive = m_bLiveEnabled;
		Replication.BumpMe();
		return true;
	}

	RICON_EJammerMode CycleLiveMode()
	{
		if (!RICON_CommsManagerComponent.IsAuthority() || m_bDeleted || m_bRoleRevoked || !LiveObject()) return GetLiveMode();
		int nextMode = (GetLiveMode() + 1) % 3;
		m_iLiveMode = nextMode;
		m_eMode = nextMode;
		Replication.BumpMe();
		return m_eMode;
	}

	static bool HasAnyActiveJammer()
	{
		foreach (RICON_JammerComponent jc : s_aLiveJammers)
		{
			if (jc && jc.IsLiveEnabled() && jc.LiveObject()) return true;
		}
		return false;
	}

	RICON_RfNoiseEmitter ReadAnyLiveEmission(int nowMs = 0, int fallbackId = 100001)
	{
		if ((m_bRackManaged || m_bRequiresRack) && !IsLiveEnabled()) return null;
		RICON_RfNoiseEmitter explicitEm = ReadEmission(nowMs);
		if (explicitEm) return explicitEm;
		if (!m_bLiveEnabled || !LiveObject()) return null;

		vector liveOrigin = GetOwner().GetOrigin();
		RICON_RfNoiseEmitter em = new RICON_RfNoiseEmitter();
		em.m_iEmissionId = fallbackId;
		em.m_bActive = true;
		vector bMin, bMax;
		GetOwner().GetWorldBounds(bMin, bMax);
		float tipY = liveOrigin[1] + 1.5;
		if (RICON_Num.IsFiniteVector(bMax) && bMax[1] + 0.35 > tipY) tipY = bMax[1] + 0.35;
		em.m_vAntennaPos = Vector(liveOrigin[0], tipY, liveOrigin[2]);
		em.m_fTotalPowerDbm = m_fDefaultPowerDbm;
		em.m_fTxGainDbi = 0.0;

		RICON_RfNoiseBand b = new RICON_RfNoiseBand();
		if (m_iLiveMode == RICON_EJammerMode.SWEEP && m_iSweepPeriodMs > 0 && m_fSweepMaxMHz > m_fSweepMinMHz)
		{
			int safeNow = Math.Max(0, nowMs);
			int cycles = safeNow / m_iSweepPeriodMs;
			int rem = safeNow - cycles * m_iSweepPeriodMs;
			float phase = rem / (1.0 * m_iSweepPeriodMs);
			b.m_fFrequencyMHz = m_fSweepMinMHz + (m_fSweepMaxMHz - m_fSweepMinMHz) * phase;
		}
		else
		{
			b.m_fFrequencyMHz = m_fDefaultFreqMHz;
		}
		b.m_fBandwidthHz = Math.Max(1000.0, m_fDefaultBwKHz * 1000.0);
		em.m_aBands.Insert(b);

		if (m_iLiveMode == RICON_EJammerMode.BARRAGE)
		{
			array<float> extraFreqs = {1575.42, 2412.0, 5800.0};
			array<float> extraBws = {2000000.0, 20000000.0, 40000000.0};
			for (int k = 0; k < extraFreqs.Count(); k++)
			{
				RICON_RfNoiseBand eb = new RICON_RfNoiseBand();
				eb.m_fFrequencyMHz = extraFreqs[k];
				eb.m_fBandwidthHz = extraBws[k];
				em.m_aBands.Insert(eb);
			}
		}
		return em;
	}

	static void CollectLiveEmissions(BaseWorld world, int nowMs, notnull array<ref RICON_RfNoiseEmitter> outEmissions)
	{
		outEmissions.Clear();
		if (!world) return;
		for (int i = s_aLiveJammers.Count() - 1; i >= 0; i--)
		{
			RICON_JammerComponent jc = s_aLiveJammers[i];
			if (!jc || jc.m_bDeleted || !jc.GetOwner() || jc.GetOwner().IsDeleted())
			{
				s_aLiveJammers.Remove(i);
				continue;
			}
			if (jc.GetOwner().GetWorld() != world) continue;
			RICON_RfNoiseEmitter em = jc.ReadAnyLiveEmission(nowMs, 100001 + i);
			if (em && em.m_bActive) outEmissions.Insert(em);
		}
	}

	void SetAllowMobile(bool allow) { m_bAllowMobile = allow; }
	bool AllowsMobile() { return m_bAllowMobile; }

	bool ConfigureSweep(float minMHz, float maxMHz, float bwKHz, int periodMs)
	{
		if (!RICON_Num.IsFinite(minMHz) || !RICON_Num.IsFinite(maxMHz) || minMHz < 1.5 || maxMHz <= minMHz || maxMHz > 30000.0
			|| !RICON_Num.IsFinite(bwKHz) || bwKHz < 1.0 || periodMs < 50)
			return false;
		m_eMode = RICON_EJammerMode.SWEEP;
		m_fSweepMinMHz = minMHz;
		m_fSweepMaxMHz = maxMHz;
		m_iSweepPeriodMs = periodMs;
		return true;
	}

	bool Configure(RICON_RfNoiseEmitter settings)
	{
		if (!RICON_CommsManagerComponent.IsAuthority() || m_Settings || !LiveObject() || !settings) return false;
		if (settings.m_iEmissionId <= 0 || !settings.m_aBands || settings.m_aBands.Count() < 1 || settings.m_aBands.Count() > 64) return false;
		if (!RICON_Num.IsFinite(settings.m_fTotalPowerDbm) || !RICON_Num.IsFinite(settings.m_fTxGainDbi)) return false;
		RICON_RfNoiseEmitter copy = CopySettings(settings);
		if (!copy) return false;
		m_Settings = copy;
		m_vSealedOrigin = GetOwner().GetOrigin();
		return true;
	}

	RICON_RfNoiseEmitter ReadEmission(int nowMs = 0)
	{
		if ((m_bRackManaged || m_bRequiresRack) && !IsLiveEnabled()) return null;
		if (!RICON_CommsManagerComponent.IsAuthority() || !m_Settings || !LiveObject()) return null;
		vector liveOrigin = GetOwner().GetOrigin();
		if (!m_bAllowMobile && liveOrigin != m_vSealedOrigin) return null;

		RICON_RfNoiseEmitter copy = CopySettings(m_Settings);
		if (m_bRackManaged) copy.m_bActive = m_bLiveEnabled;
		copy.m_vAntennaPos = liveOrigin;
		if (m_eMode == RICON_EJammerMode.SWEEP && copy.m_aBands && !copy.m_aBands.IsEmpty()
			&& m_iSweepPeriodMs > 0 && m_fSweepMaxMHz > m_fSweepMinMHz)
		{
			int safeNow = nowMs;
			if (safeNow < 0) safeNow = 0;
			int cycles = safeNow / m_iSweepPeriodMs;
			int rem = safeNow - cycles * m_iSweepPeriodMs;
			float phase = rem / (1.0 * m_iSweepPeriodMs);
			copy.m_aBands[0].m_fFrequencyMHz = m_fSweepMinMHz + (m_fSweepMaxMHz - m_fSweepMinMHz) * phase;
		}
		return copy;
	}

	protected bool LiveObject()
	{
		IEntity owner = GetOwner();
		if (m_bDeleted || m_bRoleRevoked || !owner || owner.IsDeleted() || !owner.GetWorld() || owner.GetWorld().IsEditMode()
			|| owner.FindComponent(RICON_JammerComponent) != this) return false;
		if (m_bAllowMobile) return true;
		if (owner.GetParent()) return false;
		Physics body = owner.GetPhysics();
		return !body || (!body.IsKinematic() && body.GetSimulationState() != SimulationState.SIMULATION);
	}

	bool RevokeRole()
	{
		if (!RICON_CommsManagerComponent.IsAuthority()) return false;
		m_bRoleRevoked = true;
		m_bLiveEnabled = false;
		Replication.BumpMe();
		return true;
	}

	override void OnDelete(IEntity owner)
	{
		m_bDeleted = true;
		m_bLiveEnabled = false;
		m_Settings = null;
		s_aLiveJammers.RemoveItem(this);
		super.OnDelete(owner);
	}

	protected static RICON_RfNoiseEmitter CopySettings(RICON_RfNoiseEmitter source)
	{
		RICON_RfNoiseEmitter copy = new RICON_RfNoiseEmitter();
		copy.m_iEmissionId = source.m_iEmissionId;
		copy.m_bActive = source.m_bActive;
		copy.m_fTotalPowerDbm = source.m_fTotalPowerDbm;
		copy.m_fTxGainDbi = source.m_fTxGainDbi;
		foreach (RICON_RfNoiseBand band : source.m_aBands)
		{
			if (!band) return null;
			RICON_RfNoiseBand item = new RICON_RfNoiseBand();
			item.m_fFrequencyMHz = band.m_fFrequencyMHz;
			item.m_fBandwidthHz = band.m_fBandwidthHz;
			copy.m_aBands.Insert(item);
		}
		return copy;
	}
}
