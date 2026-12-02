//! Автотесты радиотелеграфа CW (Морзе) и телетайпа RTTY / Бодо ITA2 (Ф-16).
class RICON_RadioTelegraphFixtures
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
			PrintFormat("[RICON_TELEGRAPH_TEST] FAIL: %1", label);
		}
	}

	protected static void Case1_MorseRoundTripAndTiming()
	{
		string encoded = RICON_MorseCodec.Encode("SOS 73");
		Expect(encoded == "... --- ... / --... ...--", "morse_encode_sos_73");
		Expect(RICON_MorseCodec.Decode(encoded) == "SOS 73", "morse_decode_sos_73");
		Expect(RICON_MorseCodec.Encode("") == "" && RICON_MorseCodec.Decode("") == "", "morse_empty_safe");

		Expect(Math.AbsFloat(RICON_MorseCodec.DotDurationMs(20.0) - 60.0) < 0.01, "morse_dot_20wpm_60ms");
		Expect(RICON_MorseCodec.DotDurationMs(0.0) == 0.0 && RICON_MorseCodec.DotDurationMs(-5.0) == 0.0, "morse_invalid_wpm");
	}

	protected static void Case2_CwJammerPenetrationVsAutoDecoder()
	{
		float gainDb = RICON_CwReceiverModel.FilterGainDb(12500.0, 500.0);
		Expect(Math.AbsFloat(gainDb - 13.9794) < 0.05, "cw_narrow_filter_gain_14db");
		Expect(Math.AbsFloat(RICON_CwReceiverModel.BfoToneHz(700.0, 150.0) - 850.0) < 0.1, "cw_bfo_tone_offset");

		// На -14 дБ под РЭБ автодекодер уже отвалился, но оператор уверенно разбирает ключ на слух
		Expect(!RICON_CwReceiverModel.CanAutoDecode(-14.0), "cw_autodecoder_drops_at_minus14");
		Expect(RICON_CwReceiverModel.CanCopyByEar(-14.0, 12500.0, 500.0), "cw_ear_breaks_jammer_at_minus14");

		// На -3 дБ работает и автодекодер, а на -20 дБ теряет уже и ухо
		Expect(RICON_CwReceiverModel.CanAutoDecode(-3.0) && RICON_CwReceiverModel.CanCopyByEar(-3.0), "cw_clean_at_minus3");
		Expect(!RICON_CwReceiverModel.CanCopyByEar(-20.0, 12500.0, 500.0), "cw_ear_lost_at_minus20");
	}

	protected static void Case3_RttyBaudotAndTapeErrors()
	{
		string msg = "GRID 425/18";
		array<int> codes = RICON_RttyBaudotCodec.Encode(msg);
		Expect(!codes.IsEmpty() && RICON_RttyBaudotCodec.Decode(codes) == msg, "rtty_ita2_roundtrip");

		// Чистая лента при BER = 0 на 50 бод (150 мс на знак)
		Expect(Math.AbsFloat(RICON_RttyTerminal.CharacterDurationMs(50.0) - 150.0) < 0.01, "rtty_50baud_150ms");
		Expect(Math.AbsFloat(RICON_RttyTerminal.CharacterDurationMs(100.0) - 75.0) < 0.01, "rtty_100baud_75ms");
		Expect(RICON_RttyTerminal.ReceiveTape(codes, 0.0, 42) == msg, "rtty_clean_tape");

		// Высокий BER гарантированно портит ленту телетайпа
		string corrupted = RICON_RttyTerminal.ReceiveTape(codes, 0.25, 42);
		Expect(corrupted != msg, "rtty_noisy_tape_corrupts");
	}

	protected static void Case4_F15_WiredTelegraphAndGroundReturn()
	{
		// Линия 30 км "полёвка": голос уже затух (> 24 дБ), а двухпроводный телеграф работает на 48 В
		RICON_WiredLineState line = new RICON_WiredLineState();
		line.m_fLengthKm = 30.0;
		line.m_fOhmsPerKm = 65.0;
		line.m_fVoiceAttenDbPerKm = 1.2;
		line.m_fExternalJamDbm = 60.0; // Даже экстремальная РЭБ рядом с проводом

		RICON_WiredTelegraphResult voiceRes = RICON_WiredTelegraphEvaluator.Evaluate(line, RICON_EWiredLineMode.TWO_WIRE_VOICE, 48.0, 4.0);
		RICON_WiredTelegraphResult twTelRes = RICON_WiredTelegraphEvaluator.Evaluate(line, RICON_EWiredLineMode.TWO_WIRE_TELEGRAPH, 48.0, 4.0);
		Expect(voiceRes.m_bValid && !voiceRes.m_bOperational && !voiceRes.m_bVoiceOperational, "f15_voice_fails_at_30km");
		Expect(twTelRes.m_bValid && twTelRes.m_bOperational && twTelRes.m_bImmuneToEw && twTelRes.m_fReceivedCurrentMa > 10.0, "f15_two_wire_telegraph_works_30km");

		// Осколком перебита жила B: 2-проводный режим падает, а однопроводный без штырей заземления отказывает
		line.m_bWireBIntact = false;
		RICON_WiredTelegraphResult brokenTwo = RICON_WiredTelegraphEvaluator.Evaluate(line, RICON_EWiredLineMode.TWO_WIRE_TELEGRAPH, 48.0, 4.0);
		RICON_WiredTelegraphResult noRods = RICON_WiredTelegraphEvaluator.Evaluate(line, RICON_EWiredLineMode.SINGLE_WIRE_GROUND_RETURN, 48.0, 4.0);
		Expect(!brokenTwo.m_bOperational && brokenTwo.m_sReason == "ONE_WIRE_CUT_USE_GROUND_RETURN", "f15_broken_wire_breaks_two_wire");
		Expect(!noRods.m_bOperational && noRods.m_sReason == "MISSING_GROUND_ROD", "f15_requires_ground_rods");

		// Вбиты штыри заземления на обоих концах: аварийный однопроводный режим через землю работает по 1 жиле!
		line.m_bGroundRodA = true;
		line.m_bGroundRodB = true;
		RICON_WiredTelegraphResult singleWire = RICON_WiredTelegraphEvaluator.Evaluate(line, RICON_EWiredLineMode.SINGLE_WIRE_GROUND_RETURN, 48.0, 4.0);
		Expect(singleWire.m_bValid && singleWire.m_bOperational && singleWire.m_bSingleWireFallback && singleWire.m_bImmuneToEw, "f15_single_wire_ground_return_works");

		// Перебиты обе жилы: линия мертва
		line.m_bWireAIntact = false;
		RICON_WiredTelegraphResult bothCut = RICON_WiredTelegraphEvaluator.Evaluate(line, RICON_EWiredLineMode.SINGLE_WIRE_GROUND_RETURN, 48.0, 4.0);
		Expect(!bothCut.m_bOperational && bothCut.m_sReason == "BOTH_WIRES_CUT", "f15_both_wires_cut");
	}

	protected static void Case5_F16_ManualKeyerAndRttyTapePrinter()
	{
		// Ручной ключ Морзе на 20 WPM (точка = 60 мс, тире = 180 мс, межбуквенная пауза = 180 мс) отбивает "SOS"
		ref RICON_CwManualKeyer keyer = new RICON_CwManualKeyer(20.0);
		// S: . . .
		keyer.KeyDown(0); keyer.KeyUp(60);
		keyer.KeyDown(120); keyer.KeyUp(180);
		keyer.KeyDown(240); keyer.KeyUp(300);
		// Пауза 180 мс -> O: - - -
		keyer.KeyDown(480); keyer.KeyUp(660);
		keyer.KeyDown(720); keyer.KeyUp(900);
		keyer.KeyDown(960); keyer.KeyUp(1140);
		// Пауза 180 мс -> S: . . .
		keyer.KeyDown(1320); keyer.KeyUp(1380);
		keyer.KeyDown(1440); keyer.KeyUp(1500);
		keyer.KeyDown(1560); keyer.KeyUp(1620);

		Expect(keyer.GetMorseBuffer() == "... --- ...", "f16_manual_keyer_morse_buffer");
		Expect(keyer.GetDecodedText() == "SOS", "f16_manual_keyer_decoded_sos");

		// Автопередача: проверка временной шкалы импульсов
		array<int> pulses;
		RICON_CwManualKeyer.BuildAutoSchedule("E T", 20.0, pulses);
		Expect(pulses && pulses.Count() >= 4 && pulses[0] == 60 && pulses[pulses.Count() - 2] == 180, "f16_auto_schedule_timings");

		// Побуквенная печать ленты RTTY 50 бод (150 мс/знак)
		ref RICON_RttyTapePrinter printer = new RICON_RttyTapePrinter();
		Expect(printer.Start("FIRE", 50.0, 0.0, 1, 1000), "f16_rtty_printer_start");
		Expect(printer.PollPrintedText(1050) == "", "f16_rtty_printer_not_yet");
		Expect(printer.PollPrintedText(1310) == "FI", "f16_rtty_printer_partial_2chars");
		Expect(printer.PollPrintedText(2000) == "FIRE", "f16_rtty_printer_full");
	}

	static bool RunAll()
	{
		m_iChecks = 0;
		m_iFailures = 0;
		m_sFirstFailure = "";

		Case1_MorseRoundTripAndTiming();
		Case2_CwJammerPenetrationVsAutoDecoder();
		Case3_RttyBaudotAndTapeErrors();
		Case4_F15_WiredTelegraphAndGroundReturn();
		Case5_F16_ManualKeyerAndRttyTapePrinter();

		return m_iFailures == 0;
	}
}
