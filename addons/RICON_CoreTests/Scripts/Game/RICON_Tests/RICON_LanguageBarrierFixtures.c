//! Автотесты языкового барьера (Ф-35) и синтеза «белиберды» во всех 9 голосовых каналах (Ф-36).
class RICON_LanguageBarrierFixtures
{
	static int m_iChecks;
	static int m_iFailures;
	static string m_sFirstFailure;

	protected static void Expect(bool cond, string label)
	{
		m_iChecks++;
		if (!cond)
		{
			m_iFailures++;
			if (m_sFirstFailure.IsEmpty())
				m_sFirstFailure = label;
			PrintFormat("[RICON_LANG_TEST] FAIL: %1", label);
		}
	}

	protected static void Case1_LanguageProfileAndSwitch()
	{
		ref RICON_LanguageProfile pol = new RICON_LanguageProfile("ru, en", "ru, en, de", "ru");
		Expect(pol.CanSpeak("RU") && pol.CanSpeak("en") && !pol.CanSpeak("de"), "lang_can_speak_csv");
		Expect(pol.CanUnderstand("de") && !pol.CanUnderstand("pl"), "lang_can_understand_csv");
		Expect(pol.GetActiveLanguage() == "ru", "lang_initial_active");

		// Переключение на язык, которым боец владеет — успех; на чужой — отказ
		Expect(pol.SetActiveLanguage("en") && pol.GetActiveLanguage() == "en", "lang_switch_allowed");
		Expect(!pol.SetActiveLanguage("fr") && pol.GetActiveLanguage() == "en", "lang_switch_denied");
	}

	protected static void Case2_AllNineVoiceChannelsAndEnvelopeSync()
	{
		ref RICON_LanguageProfile speaker = new RICON_LanguageProfile("ru,en", "ru,en", "ru");
		ref RICON_LanguageProfile localAlly = new RICON_LanguageProfile("en", "ru,en", "en");
		ref RICON_LanguageProfile foreigner = new RICON_LanguageProfile("de", "de", "de");

		bool allNineOk = true;
		array<RICON_EVoiceChannelKind> channels = {
			RICON_EVoiceChannelKind.DIRECT_3D,
			RICON_EVoiceChannelKind.VEHICLE_INTERCOM,
			RICON_EVoiceChannelKind.RADIO_SHORT_RANGE,
			RICON_EVoiceChannelKind.RADIO_LONG_RANGE,
			RICON_EVoiceChannelKind.MEGAPHONE,
			RICON_EVoiceChannelKind.FIELD_PHONE,
			RICON_EVoiceChannelKind.AIRCRAFT_INTERCOM,
			RICON_EVoiceChannelKind.GROUND_SPEAKER_RADIO,
			RICON_EVoiceChannelKind.RELAY_OR_GROUP
		};
		foreach (RICON_EVoiceChannelKind ch : channels)
		{
			RICON_VoiceLanguageDecision dForeign = RICON_VoiceLanguageBarrierService.Evaluate(speaker, foreigner, ch, 0.72, false);
			RICON_VoiceLanguageDecision dAlly = RICON_VoiceLanguageBarrierService.Evaluate(speaker, localAlly, ch, 0.72, false);
			if (!dForeign.m_bValid || dForeign.m_bIsComprehensible || !dForeign.m_bMuteNativeVon || !dForeign.m_bPlayGibberishAcp)
				allNineOk = false;
			if (Math.AbsFloat(dForeign.m_fGibberishGain - 0.72) > 0.001 || !dForeign.m_sGibberishAcpPath.Contains("RU.acp"))
				allNineOk = false;
			if (!dAlly.m_bValid || !dAlly.m_bIsComprehensible || dAlly.m_bMuteNativeVon || dAlly.m_bPlayGibberishAcp)
				allNineOk = false;
		}
		Expect(allNineOk && channels.Count() == 9, "all_9_voice_channels_enforced");

		// Пауза речи или тишина ниже гейта 0.05 глушит VoN, но ставит генерацию белиберды на паузу
		RICON_VoiceLanguageDecision paused = RICON_VoiceLanguageBarrierService.Evaluate(
			speaker, foreigner, RICON_EVoiceChannelKind.RADIO_SHORT_RANGE, 0.65, true);
		RICON_VoiceLanguageDecision silent = RICON_VoiceLanguageBarrierService.Evaluate(
			speaker, foreigner, RICON_EVoiceChannelKind.RADIO_SHORT_RANGE, 0.02, false);
		Expect(paused.m_bValid && paused.m_bMuteNativeVon && !paused.m_bPlayGibberishAcp && paused.m_fGibberishGain == 0.0, "gibberish_pauses_on_speech_pause");
		Expect(silent.m_bValid && silent.m_bMuteNativeVon && !silent.m_bPlayGibberishAcp && silent.m_fGibberishGain == 0.0, "gibberish_stops_below_gate");

		// После переключения говорящего на английский — слушатель-британец/союзник без знания ru начинает понимать речь
		ref RICON_LanguageProfile ukListener = new RICON_LanguageProfile("en", "en", "en");
		Expect(speaker.SetActiveLanguage("en"), "speaker_switch_to_en");
		RICON_VoiceLanguageDecision nowUnderstood = RICON_VoiceLanguageBarrierService.Evaluate(
			speaker, ukListener, RICON_EVoiceChannelKind.DIRECT_3D, 0.8, false);
		Expect(nowUnderstood.m_bIsComprehensible && !nowUnderstood.m_bMuteNativeVon && !nowUnderstood.m_bPlayGibberishAcp, "speaker_switch_unlocks_comprehension");
	}

	protected static void Case3_TextObfuscatorAndInvalidInputs()
	{
		string orig = "ATTACK GRID 425 AT DAWN!";
		string obfRu = RICON_TextObfuscator.Obfuscate(orig, "ru");
		string obfRu2 = RICON_TextObfuscator.Obfuscate(orig, "ru");
		Expect(!obfRu.IsEmpty() && obfRu == obfRu2 && obfRu != orig, "text_obfuscator_deterministic");
		Expect(obfRu.Contains("425") && obfRu.Contains("!"), "text_obfuscator_keeps_digits_punct");
		Expect(RICON_TextObfuscator.Obfuscate("") == "", "text_obfuscator_empty_safe");

		RICON_VoiceLanguageDecision badNull = RICON_VoiceLanguageBarrierService.Evaluate(
			null, null, RICON_EVoiceChannelKind.DIRECT_3D, 0.5, false);
		RICON_VoiceLanguageDecision badChan = RICON_VoiceLanguageBarrierService.Evaluate(
			new RICON_LanguageProfile("ru", "ru", "ru"),
			new RICON_LanguageProfile("en", "en", "en"),
			99, 0.5, false);
		Expect(!badNull.m_bValid && !badChan.m_bValid, "barrier_rejects_invalid");
	}

	static bool RunAll()
	{
		m_iChecks = 0;
		m_iFailures = 0;
		m_sFirstFailure = "";

		Case1_LanguageProfileAndSwitch();
		Case2_AllNineVoiceChannelsAndEnvelopeSync();
		Case3_TextObfuscatorAndInvalidInputs();

		return m_iFailures == 0;
	}
}
