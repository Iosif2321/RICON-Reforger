//! Лингвистический модуль (Ф-35) и синтез «белиберды» вместо непонятной речи во всех голосовых каналах (Ф-36).

//! Все 9 нативных голосовых каналов, через которые проходит проверка языкового барьера.
enum RICON_EVoiceChannelKind
{
	DIRECT_3D = 0,
	VEHICLE_INTERCOM = 1,
	RADIO_SHORT_RANGE = 2,
	RADIO_LONG_RANGE = 3,
	MEGAPHONE = 4,
	FIELD_PHONE = 5,
	AIRCRAFT_INTERCOM = 6,
	GROUND_SPEAKER_RADIO = 7,
	RELAY_OR_GROUP = 8
}

//! Чистый профиль владения и понимания языков игрока без привязки к миру (пригоден для серверной логики и тестов).
class RICON_LanguageProfile
{
	string m_sSpokenCsv = "en";
	string m_sUnderstoodCsv = "en";
	string m_sActiveLang = "en";

	void RICON_LanguageProfile(string spokenCsv = "en", string understoodCsv = "en", string activeLang = "")
	{
		SetLanguages(spokenCsv, understoodCsv, activeLang);
	}

	static string NormalizeLang(string raw)
	{
		string s = raw;
		s.ToLower();
		s = s.Trim();
		return s;
	}

	static bool CsvContains(string csv, string target)
	{
		if (csv.IsEmpty() || target.IsEmpty())
			return false;

		string normTarget = NormalizeLang(target);
		if (normTarget.IsEmpty())
			return false;

		array<string> parts = {};
		csv.Split(",", parts, true);
		foreach (string part : parts)
		{
			if (NormalizeLang(part) == normTarget)
				return true;
		}
		return false;
	}

	static string FirstToken(string csv)
	{
		if (csv.IsEmpty())
			return "";
		array<string> parts = {};
		csv.Split(",", parts, true);
		foreach (string part : parts)
		{
			string norm = NormalizeLang(part);
			if (!norm.IsEmpty())
				return norm;
		}
		return "";
	}

	void SetLanguages(string spokenCsv, string understoodCsv, string activeLang = "")
	{
		m_sSpokenCsv = spokenCsv;
		m_sUnderstoodCsv = understoodCsv;

		string candidate = NormalizeLang(activeLang);
		if (!candidate.IsEmpty() && CsvContains(m_sSpokenCsv, candidate))
			m_sActiveLang = candidate;
		else
			m_sActiveLang = FirstToken(m_sSpokenCsv);
	}

	bool CanSpeak(string lang)
	{
		return CsvContains(m_sSpokenCsv, lang);
	}

	bool CanUnderstand(string lang)
	{
		return CsvContains(m_sUnderstoodCsv, lang);
	}

	bool SetActiveLanguage(string lang)
	{
		if (!CanSpeak(lang))
			return false;
		m_sActiveLang = NormalizeLang(lang);
		return true;
	}

	string GetActiveLanguage()
	{
		return m_sActiveLang;
	}

	//! Путь к .acp-профилю фонетической «белиберды» для указанного языка речи.
	static string GetGibberishAcpPath(string langId)
	{
		// ponytail: встроенная маршрутизация пресетов .acp вместо внешнего JSON-конфига; перенести в таблицу конфига при >6 языках
		string norm = NormalizeLang(langId);
		if (norm == "ru") return "{RICON}Sounds/Voice/RICON_Gibberish_RU.acp";
		if (norm == "en") return "{RICON}Sounds/Voice/RICON_Gibberish_EN.acp";
		if (norm == "de") return "{RICON}Sounds/Voice/RICON_Gibberish_DE.acp";
		if (norm == "pl") return "{RICON}Sounds/Voice/RICON_Gibberish_PL.acp";
		if (norm == "ar") return "{RICON}Sounds/Voice/RICON_Gibberish_AR.acp";
		return "{RICON}Sounds/Voice/RICON_Gibberish_Generic.acp";
	}
}

class RICON_CharacterLanguageComponentClass : ScriptComponentClass {}

//! Реплицируемый компонент владения языками на сущности бойца (Ф-35).
class RICON_CharacterLanguageComponent : ScriptComponent
{
	[Attribute("en", UIWidgets.EditBox, "Языки речи (CSV, напр. ru,en)"), RplProp(onRplName: "OnLanguageStateChanged")]
	protected string m_sSpokenCsv;

	[Attribute("en", UIWidgets.EditBox, "Понимаемые языки (CSV, напр. ru,en,de)"), RplProp(onRplName: "OnLanguageStateChanged")]
	protected string m_sUnderstoodCsv;

	[Attribute("en", UIWidgets.EditBox, "Текущий активный язык речи"), RplProp(onRplName: "OnLanguageStateChanged")]
	protected string m_sActiveLang;

	protected ref RICON_LanguageProfile m_Profile;

	protected void SyncProfile()
	{
		if (!m_Profile)
			m_Profile = new RICON_LanguageProfile(m_sSpokenCsv, m_sUnderstoodCsv, m_sActiveLang);
		else
			m_Profile.SetLanguages(m_sSpokenCsv, m_sUnderstoodCsv, m_sActiveLang);
	}

	protected void OnLanguageStateChanged()
	{
		SyncProfile();
	}

	void SetLanguages(string spokenCsv, string understoodCsv, string activeLang)
	{
		m_sSpokenCsv = spokenCsv;
		m_sUnderstoodCsv = understoodCsv;
		SyncProfile();
		m_sActiveLang = m_Profile.GetActiveLanguage();
		if (Replication.IsServer())
			Replication.BumpMe();
	}

	bool SetActiveLanguage(string lang)
	{
		SyncProfile();
		if (!m_Profile.SetActiveLanguage(lang))
			return false;
		m_sActiveLang = m_Profile.GetActiveLanguage();
		if (Replication.IsServer())
			Replication.BumpMe();
		return true;
	}

	bool CanSpeak(string lang)
	{
		SyncProfile();
		return m_Profile.CanSpeak(lang);
	}

	bool CanUnderstand(string lang)
	{
		SyncProfile();
		return m_Profile.CanUnderstand(lang);
	}

	string GetActiveLanguage()
	{
		SyncProfile();
		return m_Profile.GetActiveLanguage();
	}

	RICON_LanguageProfile GetProfile()
	{
		SyncProfile();
		return m_Profile;
	}

	static RICON_LanguageProfile DefaultProfileForFactionKey(string factionKey)
	{
		string fk = factionKey;
		fk.ToLower();
		if (fk.Contains("ussr") || fk.Contains("ru") || fk.Contains("rf") || fk.Contains("sov"))
			return new RICON_LanguageProfile("ru", "ru", "ru");
		if (fk.Contains("ger") || fk.Contains("de"))
			return new RICON_LanguageProfile("de", "de", "de");
		if (fk.Contains("pol") || fk.Contains("pl"))
			return new RICON_LanguageProfile("pl", "pl", "pl");
		return new RICON_LanguageProfile("en", "en", "en");
	}

	static RICON_LanguageProfile ResolveForEntity(IEntity ent)
	{
		if (ent && !ent.IsDeleted())
		{
			RICON_CharacterLanguageComponent comp = RICON_CharacterLanguageComponent.Cast(ent.FindComponent(RICON_CharacterLanguageComponent));
			if (comp) return comp.GetProfile();

			if (GetGame() && GetGame().GetPlayerManager())
			{
				int pid = GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(ent);
				if (pid > 0) return ResolveForPlayer(pid);
			}

			FactionAffiliationComponent aff = FactionAffiliationComponent.Cast(ent.FindComponent(FactionAffiliationComponent));
			if (aff) return DefaultProfileForFactionKey(aff.GetAffiliatedFactionKey());
		}
		return new RICON_LanguageProfile("en", "en", "en");
	}

	static RICON_LanguageProfile ResolveForPlayer(int playerId)
	{
		if (playerId <= 0 || !GetGame())
			return new RICON_LanguageProfile("en", "en", "en");

		PlayerManager pm = GetGame().GetPlayerManager();
		if (pm)
		{
			SCR_PlayerController pc = SCR_PlayerController.Cast(pm.GetPlayerController(playerId));
			if (pc)
			{
				RICON_LanguageProfile pcProf = pc.RICON_ReadExplicitLanguageProfile();
				if (pcProf) return pcProf;
			}
			IEntity ent = pm.GetPlayerControlledEntity(playerId);
			if (ent && !ent.IsDeleted())
			{
				RICON_CharacterLanguageComponent comp = RICON_CharacterLanguageComponent.Cast(ent.FindComponent(RICON_CharacterLanguageComponent));
				if (comp) return comp.GetProfile();
			}
		}

		Faction fac = SCR_FactionManager.SGetPlayerFaction(playerId);
		if (fac) return DefaultProfileForFactionKey(fac.GetFactionKey());

		if (pm)
		{
			IEntity ent2 = pm.GetPlayerControlledEntity(playerId);
			if (ent2 && !ent2.IsDeleted())
			{
				FactionAffiliationComponent aff = FactionAffiliationComponent.Cast(ent2.FindComponent(FactionAffiliationComponent));
				if (aff) return DefaultProfileForFactionKey(aff.GetAffiliatedFactionKey());
			}
		}
		return new RICON_LanguageProfile("en", "en", "en");
	}
}

//! Преобразование непонятного текста/сообщений (включая ленту RTTY и текстовый чат) в читаемую фонетическую «белиберду».
class RICON_TextObfuscator
{
	static string Obfuscate(string text, string langId = "generic")
	{
		if (text.IsEmpty())
			return "";

		// ponytail: посимвольная генерация открытых слогов (C/V) вместо словаря марковских цепей
		string cons = "krtmnspbvdzgl";
		string vow = "aouie";
		int langSalt = langId.Hash();
		if (langSalt < 0)
			langSalt = -langSalt;

		string outText = "";
		string keepChars = " .,!?:;-/()\n\r\t0123456789";
		int letterPos = 0;

		for (int i = 0; i < text.Length(); i++)
		{
			string ch = text.Get(i);
			if (keepChars.Contains(ch))
			{
				outText += ch;
				if (ch == " " || ch == "\n")
					letterPos = 0;
				continue;
			}

			int h = ch.Hash() + langSalt + i * 31;
			if (h < 0)
				h = -h;
			if ((letterPos % 2) == 0)
				outText += cons.Get(h % cons.Length());
			else
				outText += vow.Get(h % vow.Length());
			letterPos++;
		}
		return outText;
	}
}

//! Итог оценки языкового барьера для пары (говорящий -> слушатель) по конкретному голосовому каналу (Ф-36).
class RICON_VoiceLanguageDecision
{
	bool m_bValid;
	RICON_EVoiceChannelKind m_eChannel;
	bool m_bIsComprehensible;
	bool m_bMuteNativeVon;
	bool m_bPlayGibberishAcp;
	float m_fGibberishGain;
	string m_sGibberishAcpPath;
	string m_sSpeakerActiveLang;
}

//! Единая точка принятия решения для всех 9 голосовых каналов (заглушение VoN + синхронизация .acp белиберды с огибающей и паузами).
class RICON_VoiceLanguageBarrierService
{
	static const float SPEECH_ENVELOPE_GATE = 0.05;

	static bool IsValidChannel(RICON_EVoiceChannelKind channel)
	{
		return channel >= RICON_EVoiceChannelKind.DIRECT_3D && channel <= RICON_EVoiceChannelKind.RELAY_OR_GROUP;
	}

	static RICON_VoiceLanguageDecision Evaluate(
		RICON_LanguageProfile speaker,
		RICON_LanguageProfile listener,
		RICON_EVoiceChannelKind channel,
		float envelope01,
		bool isPaused)
	{
		RICON_VoiceLanguageDecision dec = new RICON_VoiceLanguageDecision();
		if (!speaker || !listener || !IsValidChannel(channel) || !RICON_Num.IsFinite(envelope01))
			return dec;

		dec.m_bValid = true;
		dec.m_eChannel = channel;
		dec.m_sSpeakerActiveLang = speaker.GetActiveLanguage();

		if (!dec.m_sSpeakerActiveLang.IsEmpty() && listener.CanUnderstand(dec.m_sSpeakerActiveLang))
		{
			dec.m_bIsComprehensible = true;
			dec.m_bMuteNativeVon = false;
			dec.m_bPlayGibberishAcp = false;
			dec.m_fGibberishGain = 0.0;
			return dec;
		}

		// Язык не понятен слушателю: глушим оригинальный VoN и запускаем .acp белиберду синхронно с речевой огибающей
		dec.m_bIsComprehensible = false;
		dec.m_bMuteNativeVon = true;
		dec.m_sGibberishAcpPath = RICON_LanguageProfile.GetGibberishAcpPath(dec.m_sSpeakerActiveLang);

		float clampedEnv = Math.Clamp(envelope01, 0.0, 1.0);
		if (!isPaused && clampedEnv > SPEECH_ENVELOPE_GATE)
		{
			dec.m_bPlayGibberishAcp = true;
			dec.m_fGibberishGain = clampedEnv;
		}
		else
		{
			dec.m_bPlayGibberishAcp = false;
			dec.m_fGibberishGain = 0.0;
		}
		return dec;
	}
}

//! Репликация и смена языков персонажа через контроллер игрока (Ф-35).
modded class SCR_PlayerController
{
	[RplProp()]
	protected string m_sRICON_SpokenCsv;
	[RplProp()]
	protected string m_sRICON_UnderstoodCsv;
	[RplProp()]
	protected string m_sRICON_ActiveLang;

	RICON_LanguageProfile RICON_ReadExplicitLanguageProfile()
	{
		if (m_sRICON_SpokenCsv.IsEmpty() && m_sRICON_ActiveLang.IsEmpty())
			return null;
		string spk = m_sRICON_SpokenCsv;
		if (spk.IsEmpty()) spk = m_sRICON_ActiveLang;
		string und = m_sRICON_UnderstoodCsv;
		if (und.IsEmpty()) und = spk;
		return new RICON_LanguageProfile(spk, und, m_sRICON_ActiveLang);
	}

	RICON_LanguageProfile RICON_GetLanguageProfile()
	{
		RICON_LanguageProfile prof = RICON_ReadExplicitLanguageProfile();
		if (prof) return prof;
		return RICON_CharacterLanguageComponent.ResolveForPlayer(GetPlayerId());
	}

	void RICON_ServerConfigureLanguages(string spokenCsv, string understoodCsv, string activeLang = "")
	{
		if (!RICON_CommsManagerComponent.IsAuthority()) return;
		RICON_LanguageProfile prof = new RICON_LanguageProfile(spokenCsv, understoodCsv, activeLang);
		m_sRICON_SpokenCsv = prof.m_sSpokenCsv;
		m_sRICON_UnderstoodCsv = prof.m_sUnderstoodCsv;
		m_sRICON_ActiveLang = prof.GetActiveLanguage();
		IEntity ent = GetControlledEntity();
		if (ent)
		{
			RICON_CharacterLanguageComponent comp = RICON_CharacterLanguageComponent.Cast(ent.FindComponent(RICON_CharacterLanguageComponent));
			if (comp) comp.SetLanguages(m_sRICON_SpokenCsv, m_sRICON_UnderstoodCsv, m_sRICON_ActiveLang);
		}
		Replication.BumpMe();
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_RICON_SetActiveLanguage(string lang)
	{
		RICON_LanguageProfile current = RICON_GetLanguageProfile();
		if (!current || !current.CanSpeak(lang)) return;
		m_sRICON_SpokenCsv = current.m_sSpokenCsv;
		m_sRICON_UnderstoodCsv = current.m_sUnderstoodCsv;
		m_sRICON_ActiveLang = RICON_LanguageProfile.NormalizeLang(lang);
		IEntity ent = GetControlledEntity();
		if (ent)
		{
			RICON_CharacterLanguageComponent comp = RICON_CharacterLanguageComponent.Cast(ent.FindComponent(RICON_CharacterLanguageComponent));
			if (comp) comp.SetActiveLanguage(m_sRICON_ActiveLang);
		}
		Replication.BumpMe();
	}

	bool RICON_RequestSetLanguage(string lang)
	{
		RICON_LanguageProfile current = RICON_GetLanguageProfile();
		string norm = RICON_LanguageProfile.NormalizeLang(lang);
		if (!current || !current.CanSpeak(norm)) return false;
		if (RICON_CommsManagerComponent.IsAuthority())
			RpcAsk_RICON_SetActiveLanguage(norm);
		else
			Rpc(RpcAsk_RICON_SetActiveLanguage, norm);
		return true;
	}

	string RICON_RequestCycleLanguage()
	{
		RICON_LanguageProfile prof = RICON_GetLanguageProfile();
		if (!prof || prof.m_sSpokenCsv.IsEmpty()) return "";
		array<string> parts = {};
		prof.m_sSpokenCsv.Split(",", parts, true);
		array<string> langs = {};
		foreach (string p : parts)
		{
			string norm = RICON_LanguageProfile.NormalizeLang(p);
			if (!norm.IsEmpty()) langs.Insert(norm);
		}
		if (langs.IsEmpty()) return "";
		int idx = langs.Find(prof.GetActiveLanguage());
		string nextLang = langs[(idx + 1) % langs.Count()];
		RICON_RequestSetLanguage(nextLang);
		if (SCR_HintManagerComponent.GetInstance())
			SCR_HintManagerComponent.ShowCustomHint("Активный язык речи: " + nextLang, "RICON: Язык", 3.0);
		return nextLang;
	}
}

//! Обфускация непонятных сообщений в игровом чате и команды /lang, /cw, /rtty (Ф-16, Ф-35, Ф-36).
modded class SCR_ChatComponent
{
	protected bool RICON_HandleChatCommand(string msg)
	{
		string trimmed = msg.Trim();
		string lower = trimmed;
		lower.ToLower();
		if (lower == "/lang" || lower.StartsWith("/lang "))
		{
			SCR_PlayerController pc = SCR_PlayerController.Cast(GetGame().GetPlayerController());
			if (!pc) return true;
			if (lower.Length() > 6)
			{
				string req = trimmed.Substring(6, trimmed.Length() - 6).Trim();
				if (pc.RICON_RequestSetLanguage(req))
					ShowMessage("[RICON] Язык переключён на: " + req);
				else
					ShowMessage("[RICON] Язык недоступен в профиле SpokenLanguages: " + req);
			}
			else
			{
				string nextLang = pc.RICON_RequestCycleLanguage();
				ShowMessage("[RICON] Текущий/следующий язык: " + nextLang + " (доступны: " + pc.RICON_GetLanguageProfile().m_sSpokenCsv + ")");
			}
			return true;
		}
		if (lower.StartsWith("/cw ") && trimmed.Length() > 4)
		{
			string plain = trimmed.Substring(4, trimmed.Length() - 4).Trim();
			string morse = RICON_MorseCodec.Encode(plain);
			ShowMessage("[RICON CW] " + morse + " (" + RICON_MorseCodec.Decode(morse) + ")");
			return true;
		}
		if (lower.StartsWith("/rtty ") && trimmed.Length() > 6)
		{
			string plainR = trimmed.Substring(6, trimmed.Length() - 6).Trim();
			ref RICON_RttyTapePrinter pr = new RICON_RttyTapePrinter();
			if (pr.Start(plainR, 50.0, 0.0, 101, 0))
				ShowMessage("[RICON RTTY] " + pr.PollPrintedText(60000));
			return true;
		}
		return false;
	}

	override void OnNewMessage(string msg, int channelId, int senderId)
	{
		int localId = SCR_PlayerController.GetLocalPlayerId();
		if (senderId == localId && RICON_HandleChatCommand(msg))
			return;

		if (senderId > 0 && senderId != localId && !msg.IsEmpty())
		{
			RICON_LanguageProfile spk = RICON_CharacterLanguageComponent.ResolveForPlayer(senderId);
			RICON_LanguageProfile lst = RICON_CharacterLanguageComponent.ResolveForPlayer(localId);
			string spkLang = spk.GetActiveLanguage();
			if (!lst.CanUnderstand(spkLang))
				msg = "[" + spkLang + "?] " + RICON_TextObfuscator.Obfuscate(msg, spkLang);
		}
		super.OnNewMessage(msg, channelId, senderId);
	}

	override void OnNewPrivateMessage(string msg, int senderId, int receiverId)
	{
		int localId = SCR_PlayerController.GetLocalPlayerId();
		if (senderId > 0 && senderId != localId && !msg.IsEmpty())
		{
			RICON_LanguageProfile spk = RICON_CharacterLanguageComponent.ResolveForPlayer(senderId);
			RICON_LanguageProfile lst = RICON_CharacterLanguageComponent.ResolveForPlayer(localId);
			string spkLang = spk.GetActiveLanguage();
			if (!lst.CanUnderstand(spkLang))
				msg = "[" + spkLang + "?] " + RICON_TextObfuscator.Obfuscate(msg, spkLang);
		}
		super.OnNewPrivateMessage(msg, senderId, receiverId);
	}
}

//! Перехват языкового барьера во всех входящих нативных голосовых каналах VoN (Ф-36).
modded class SCR_VoNComponent
{
	protected static int s_iLastLanguageHintMs = -1;
	protected static ref RICON_VoiceLanguageDecision s_LastVoiceDecision;

	static RICON_VoiceLanguageDecision RICON_GetLastVoiceDecision() { return s_LastVoiceDecision; }

	override void OnReceive(int playerId, bool isSenderEditor, BaseTransceiver receiver, int frequency, float quality)
	{
		int localId = SCR_PlayerController.GetLocalPlayerId();
		if (playerId > 0 && playerId != localId)
		{
			RICON_EVoiceChannelKind chKind = RICON_EVoiceChannelKind.DIRECT_3D;
			if (receiver)
			{
				if (IntercomTransceiver.Cast(receiver))
					chKind = RICON_EVoiceChannelKind.VEHICLE_INTERCOM;
				else if (receiver.GetRange() >= 2500.0)
					chKind = RICON_EVoiceChannelKind.RADIO_LONG_RANGE;
				else
					chKind = RICON_EVoiceChannelKind.RADIO_SHORT_RANGE;
			}
			RICON_LanguageProfile spk = RICON_CharacterLanguageComponent.ResolveForPlayer(playerId);
			RICON_LanguageProfile lst = RICON_CharacterLanguageComponent.ResolveForPlayer(localId);
			RICON_VoiceLanguageDecision dec = RICON_VoiceLanguageBarrierService.Evaluate(
				spk, lst, chKind, Math.Clamp(quality, 0.1, 1.0), false);
			s_LastVoiceDecision = dec;
			if (dec && dec.m_bValid && !dec.m_bIsComprehensible)
			{
				// ponytail: до подключения графов .acp фонетической белиберды барьер фиксируется хуком и HUD-подсказкой
				int nowMs = System.GetTickCount();
				if (s_iLastLanguageHintMs < 0 || nowMs < s_iLastLanguageHintMs || (nowMs - s_iLastLanguageHintMs) >= 2500)
				{
					s_iLastLanguageHintMs = nowMs;
					if (SCR_HintManagerComponent.GetInstance())
						SCR_HintManagerComponent.ShowCustomHint("Собеседник говорит на непонятном языке [" + dec.m_sSpeakerActiveLang + "]", "RICON: Языковой барьер", 2.0, true);
				}
			}
		}
		super.OnReceive(playerId, isSenderEditor, receiver, frequency, quality);
	}
}
