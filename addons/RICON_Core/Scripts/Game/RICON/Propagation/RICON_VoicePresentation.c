enum RICON_EVoiceEvidence
{
	NONE,
	ROUTE,
	SYNTHETIC_PCM,
	EXACT_NATIVE_PCM
}

class RICON_RxVoiceFrame
{
	int m_iEpoch, m_iSource, m_iSourceGeneration, m_iReceiver, m_iReceiverGeneration, m_iSequence, m_iNowMs;
	RICON_EVoiceChannelKind m_eChannel;
	ref RICON_LinkBudget m_Rf;
	bool m_bAuthorized, m_bLanguageUnderstood = true, m_bPaused;
	float m_fEnvelope = 1;
}

//! Свидетельство относится к одной паре поколений и каналу. Ядро не объявляет наличие движкового адаптера.
class RICON_VoicePlaybackEvidence
{
	RICON_EVoiceEvidence m_eGrade;
	RICON_EVoiceChannelKind m_eChannel;
	int m_iEpoch, m_iSource, m_iSourceGeneration, m_iReceiver, m_iReceiverGeneration, m_iUntilMs;
	bool m_bSiblingControlPassed, m_bDirectControlPassed;

	bool Allows(RICON_RxVoiceFrame frame)
	{
		return m_eGrade == RICON_EVoiceEvidence.EXACT_NATIVE_PCM && m_bSiblingControlPassed && m_bDirectControlPassed
			&& frame.m_iEpoch == m_iEpoch && frame.m_iSource == m_iSource && frame.m_iSourceGeneration == m_iSourceGeneration
			&& frame.m_iReceiver == m_iReceiver && frame.m_iReceiverGeneration == m_iReceiverGeneration
			&& frame.m_eChannel == m_eChannel && frame.m_iNowMs < m_iUntilMs
			&& frame.m_eChannel != RICON_EVoiceChannelKind.DIRECT_3D && frame.m_eChannel != RICON_EVoiceChannelKind.VEHICLE_INTERCOM
			&& frame.m_eChannel != RICON_EVoiceChannelKind.AIRCRAFT_INTERCOM;
	}
}

class RICON_RxVoiceEffect
{
	int m_iEpoch, m_iSource, m_iReceiver, m_iReceiverGeneration;
	RICON_ELinkState m_eState;
	bool m_bCalculated, m_bCanApply, m_bDigitalSync;
	float m_fSpeech, m_fNoise, m_fBer, m_fLanguageReplacement;
}

//! История принадлежит одной направленной голосовой паре и одному каналу.
class RICON_RxVoicePresentation
{
	static const int CONTRACT_VERSION = 1;
	protected int m_iEpoch, m_iSource, m_iSourceGeneration, m_iReceiver, m_iReceiverGeneration;
	protected int m_iLastSequence = -1, m_iNowMs;
	protected RICON_EVoiceChannelKind m_eChannel;
	protected ref RICON_AnalogIntelligibilityModel m_Analog;
	protected ref RICON_DigitalIntelligibilityModel m_Digital;
	protected float m_fSpeech, m_fNoise;

	void RICON_RxVoicePresentation(int epoch, int source, int sg, int receiver, int rg,
		RICON_EVoiceChannelKind channel, RICON_EModulationType modulation)
	{
		m_iEpoch = epoch; m_iSource = source; m_iSourceGeneration = sg; m_iReceiver = receiver; m_iReceiverGeneration = rg;
		m_eChannel = channel;
		if (modulation >= RICON_EModulationType.FM && modulation <= RICON_EModulationType.CW)
			m_Analog = new RICON_AnalogIntelligibilityModel(modulation);
		else if (modulation == RICON_EModulationType.DIGITAL_VOICE) m_Digital = new RICON_DigitalIntelligibilityModel();
	}

	RICON_RxVoiceEffect Step(RICON_RxVoiceFrame frame, RICON_VoicePlaybackEvidence evidence = null)
	{
		RICON_RxVoiceEffect effect = new RICON_RxVoiceEffect();
		if (!frame || (!m_Analog && !m_Digital) || m_iEpoch <= 0 || m_iSource <= 0 || m_iReceiver <= 0
			|| m_iSourceGeneration <= 0 || m_iReceiverGeneration <= 0 || !RICON_VoiceLanguageBarrierService.IsValidChannel(m_eChannel)
			|| frame.m_iEpoch != m_iEpoch || frame.m_iSource != m_iSource || frame.m_iSourceGeneration != m_iSourceGeneration
			|| frame.m_iReceiver != m_iReceiver || frame.m_iReceiverGeneration != m_iReceiverGeneration || frame.m_eChannel != m_eChannel
			|| frame.m_iSequence <= m_iLastSequence || frame.m_iNowMs < m_iNowMs) return effect;
		int elapsed = frame.m_iNowMs - m_iNowMs;
		bool first = m_iLastSequence < 0;
		m_iNowMs = frame.m_iNowMs;
		m_iLastSequence = frame.m_iSequence;
		if (!frame.m_bAuthorized || !frame.m_Rf || !frame.m_Rf.m_bValid || !RICON_Num.IsFinite(frame.m_fEnvelope)
			|| !RICON_Num.IsFinite(frame.m_Rf.m_fRxPowerDbm) || !RICON_Num.IsFinite(frame.m_Rf.m_fSensitivityDbm)
			|| !RICON_Num.IsFinite(frame.m_Rf.m_fSinrDb))
		{
			m_fSpeech = 0;
			m_fNoise = 0;
			return effect;
		}
		effect.m_bCalculated = true;
		effect.m_bCanApply = evidence && evidence.Allows(frame);
		effect.m_iEpoch = m_iEpoch; effect.m_iSource = m_iSource; effect.m_iReceiver = m_iReceiver; effect.m_iReceiverGeneration = m_iReceiverGeneration;
		RICON_LinkBudget rf = frame.m_Rf;
		float speech, noise;
		if (rf.m_eState != RICON_ELinkState.LOST)
		{
			if (m_Digital)
			{
				effect.m_eState = m_Digital.EffectiveLinkState(rf.m_fRxPowerDbm, rf.m_fSensitivityDbm, rf.m_fSinrDb);
				effect.m_bDigitalSync = effect.m_eState != RICON_ELinkState.LOST && m_Digital.IsFrameSyncLocked(rf.m_fSinrDb);
				effect.m_fBer = m_Digital.EstimateBer(rf.m_fSinrDb);
				if (effect.m_bDigitalSync) speech = m_Digital.Intelligibility(rf.m_fSinrDb);
			}
			else
			{
				effect.m_eState = m_Analog.EffectiveLinkState(rf.m_fRxPowerDbm, rf.m_fSensitivityDbm, rf.m_fSinrDb);
				noise = m_Analog.NoiseMixLevel(rf.m_fSinrDb);
				if (effect.m_eState != RICON_ELinkState.LOST) speech = m_Analog.Intelligibility(rf.m_fSinrDb);
			}
		}
		float interpolation = Math.Min(1.0, elapsed / 120.0);
		if (first || m_Digital || effect.m_eState == RICON_ELinkState.LOST) interpolation = 1;
		m_fSpeech += (speech - m_fSpeech) * interpolation;
		m_fNoise += (noise - m_fNoise) * interpolation;
		effect.m_fNoise = m_fNoise;
		if (frame.m_bPaused) return effect;
		float envelope = Math.Clamp(frame.m_fEnvelope, 0, 1);
		if (frame.m_bLanguageUnderstood) effect.m_fSpeech = m_fSpeech * envelope;
		else if (envelope > RICON_VoiceLanguageBarrierService.SPEECH_ENVELOPE_GATE) effect.m_fLanguageReplacement = m_fSpeech * envelope;
		return effect;
	}
}

class RICON_RxVoiceMix
{
	//! Общая доля сигнала и один вклад фона для одного RX. Разные RX не суммируются.
	static float Headroom(array<ref RICON_RxVoiceEffect> streams, int epoch, int receiver, int generation)
	{
		if (!streams || streams.IsEmpty()) return 0;
		set<int> seen = new set<int>();
		float speech, noise;
		foreach (RICON_RxVoiceEffect stream : streams)
		{
			if (!stream || !stream.m_bCalculated || stream.m_iEpoch != epoch || stream.m_iReceiver != receiver
				|| stream.m_iReceiverGeneration != generation || seen.Contains(stream.m_iSource)) return 0;
			seen.Insert(stream.m_iSource);
			speech += stream.m_fSpeech + stream.m_fLanguageReplacement;
			noise = Math.Max(noise, stream.m_fNoise);
		}
		return 1.0 / Math.Max(1.0, speech + noise);
	}
}

class RICON_ParrotOriginMark
{
	int m_iGeneration, m_iSequence;
}

//! Однократное чтение допустимого игрового сообщения из существующего буфера «попугая».
class RICON_ParrotDatagram
{
	protected int m_iStation, m_iNowMs, m_iPermit, m_iDeadline;
	protected ref RICON_SimplexParrotBuffer m_Buffer;
	protected ref map<int, ref RICON_ParrotOriginMark> m_mOrigins = new map<int, ref RICON_ParrotOriginMark>();

	void RICON_ParrotDatagram(int station) { m_iStation = station; }

	bool Begin(int source, int sourceGeneration, int sequence, int permit, bool priorRelay, string payload, int nowMs, int deadlineMs)
	{
		if (nowMs < m_iNowMs) return false;
		m_iNowMs = nowMs;
		if (m_Buffer && nowMs >= m_iDeadline) m_Buffer = null;
		if (m_Buffer || m_iStation <= 0 || source <= 0 || source == m_iStation || sourceGeneration <= 0 || sequence <= 0
			|| priorRelay || permit <= 0 || payload.IsEmpty() || payload.Length() > RICON_MessageInput.MAX_BYTES || deadlineMs <= nowMs
			|| deadlineMs - nowMs > RICON_MeshDeliveryQueue.MAX_TTL_MS || deadlineMs > int.MAX - 16000) return false;
		RICON_ParrotOriginMark mark = m_mOrigins.Get(source);
		if (mark && (sourceGeneration < mark.m_iGeneration || (sourceGeneration == mark.m_iGeneration && sequence <= mark.m_iSequence)))
			return false;
		m_Buffer = new RICON_SimplexParrotBuffer();
		if (!m_Buffer.BeginRecord(source, payload, nowMs)) { m_Buffer = null; return false; }
		m_iPermit = permit;
		m_iDeadline = deadlineMs;
		if (!mark) mark = new RICON_ParrotOriginMark();
		mark.m_iGeneration = sourceGeneration;
		mark.m_iSequence = sequence;
		m_mOrigins.Set(source, mark);
		return true;
	}

	bool Finish(int permit, int nowMs)
	{
		if (!Current(permit, nowMs)) return false;
		if (m_iDeadline - nowMs <= m_Buffer.m_iDelayMs) { m_Buffer = null; return false; }
		return m_Buffer.EndRecord(nowMs);
	}

	string Take(int permit, int nowMs)
	{
		if (!Current(permit, nowMs)) return "";
		string payload;
		if (!m_Buffer.PollPlayback(nowMs, payload))
		{
			if (!m_Buffer.m_bRecording && m_Buffer.m_iPlayStartMs < 0) m_Buffer = null;
			return "";
		}
		m_Buffer = null;
		return payload;
	}

	void Cancel(int permit, int nowMs)
	{
		if (nowMs < m_iNowMs || m_iPermit != permit) return;
		m_iNowMs = nowMs;
		m_Buffer = null;
	}

	protected bool Current(int permit, int nowMs)
	{
		if (nowMs < m_iNowMs) return false;
		m_iNowMs = nowMs;
		if (nowMs >= m_iDeadline) m_Buffer = null;
		return m_Buffer && permit == m_iPermit;
	}
}
