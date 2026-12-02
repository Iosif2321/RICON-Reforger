//! Радиотелеграф CW (ключ Морзе, узкий фильтр/BFO) и буквопечатающий телетайп RTTY / Бодо ITA2 (Ф-16).

//! Кодек азбуки Морзе (латиница A-Z, цифры 0-9, пробел и базовые знаки) + расчёт длительности точки.
class RICON_MorseCodec
{
	protected static ref map<string, string> s_Encode;
	protected static ref map<string, string> s_Decode;

	protected static void EnsureInit()
	{
		if (s_Encode)
			return;

		s_Encode = new map<string, string>();
		s_Decode = new map<string, string>();

		// ponytail: базовый латинский + цифровой алфавит; кириллицу/редкие знаки добавить в AddPair при необходимости
		AddPair("A", ".-");    AddPair("B", "-...");  AddPair("C", "-.-.");  AddPair("D", "-..");
		AddPair("E", ".");     AddPair("F", "..-.");  AddPair("G", "--.");   AddPair("H", "....");
		AddPair("I", "..");    AddPair("J", ".---");  AddPair("K", "-.-");   AddPair("L", ".-..");
		AddPair("M", "--");    AddPair("N", "-.");    AddPair("O", "---");   AddPair("P", ".--.");
		AddPair("Q", "--.-");  AddPair("R", ".-.");   AddPair("S", "...");   AddPair("T", "-");
		AddPair("U", "..-");   AddPair("V", "...-");  AddPair("W", ".--");   AddPair("X", "-..-");
		AddPair("Y", "-.--");  AddPair("Z", "--..");
		AddPair("0", "-----"); AddPair("1", ".----"); AddPair("2", "..---"); AddPair("3", "...--");
		AddPair("4", "....-"); AddPair("5", "....."); AddPair("6", "-...."); AddPair("7", "--...");
		AddPair("8", "---.."); AddPair("9", "----.");
		AddPair(".", ".-.-.-"); AddPair("/", "-..-."); AddPair("?", "..--..");
	}

	protected static void AddPair(string ch, string code)
	{
		s_Encode.Set(ch, code);
		s_Decode.Set(code, ch);
	}

	//! Длительность элементарной точки (мс) по стандарту PARIS: 1200 / WPM.
	static float DotDurationMs(float wpm)
	{
		if (!RICON_Num.IsFinite(wpm) || wpm <= 0.0 || wpm > 100.0)
			return 0.0;
		return 1200.0 / wpm;
	}

	//! Кодирование текста в строку Морзе (буквы через пробел, слова через " / ").
	static string Encode(string text)
	{
		if (text.IsEmpty())
			return "";

		EnsureInit();
		string upper = text;
		upper.ToUpper();
		string result = "";
		bool prevSpace = false;

		for (int i = 0; i < upper.Length(); i++)
		{
			string ch = upper.Get(i);
			if (ch == " ")
			{
				if (!result.IsEmpty() && !prevSpace)
				{
					result += " /";
					prevSpace = true;
				}
				continue;
			}
			string code;
			if (s_Encode.Find(ch, code))
			{
				if (!result.IsEmpty())
					result += " ";
				result += code;
				prevSpace = false;
			}
		}
		return result;
	}

	//! Декодирование строки Морзе обратно в текст.
	static string Decode(string morse)
	{
		if (morse.IsEmpty())
			return "";

		EnsureInit();
		array<string> tokens = {};
		morse.Split(" ", tokens, true);
		string result = "";
		foreach (string tok : tokens)
		{
			if (tok == "/")
			{
				if (!result.IsEmpty())
					result += " ";
				continue;
			}
			string ch;
			if (s_Decode.Find(tok, ch))
				result += ch;
			else
				result += "?";
		}
		return result;
	}
}

//! Узкополосный CW-приёмник (500 Гц фильтр + BFO): пробивает РЭБ при SINR -12..-16 дБ на слух после отказа автодекодера.
class RICON_CwReceiverModel
{
	static const float AUTO_DECODER_MIN_SINR_DB = -5.0;
	static const float EAR_COPY_MIN_EFF_SINR_DB = -2.0;

	//! Выигрыш узкополосного CW-фильтра (дБ) относительно речевого тракта.
	static float FilterGainDb(float voiceBwHz = 12500.0, float cwBwHz = 500.0)
	{
		if (!RICON_Num.IsFinite(voiceBwHz) || !RICON_Num.IsFinite(cwBwHz) || cwBwHz <= 0.0 || voiceBwHz < cwBwHz)
			return 0.0;
		return 10.0 * Math.Log10(voiceBwHz / cwBwHz);
	}

	static float EffectiveCwSinrDb(float channelSinrDb, float voiceBwHz = 12500.0, float cwBwHz = 500.0)
	{
		if (!RICON_Num.IsFinite(channelSinrDb))
			return -100.0;
		return channelSinrDb + FilterGainDb(voiceBwHz, cwBwHz);
	}

	//! Оператор слышит тон BFO на слух и разбирает ключ (работает до ~ -16 дБ при полосе 12.5 кГц -> 500 Гц).
	static bool CanCopyByEar(float channelSinrDb, float voiceBwHz = 12500.0, float cwBwHz = 500.0)
	{
		if (!RICON_Num.IsFinite(channelSinrDb))
			return false;
		return EffectiveCwSinrDb(channelSinrDb, voiceBwHz, cwBwHz) >= EAR_COPY_MIN_EFF_SINR_DB;
	}

	//! Автоматический CW-декодер отключается раньше уха (порог -5 дБ канального SINR).
	static bool CanAutoDecode(float channelSinrDb)
	{
		return RICON_Num.IsFinite(channelSinrDb) && channelSinrDb >= AUTO_DECODER_MIN_SINR_DB;
	}

	//! Высота тона BFO (Гц) в зависимости от расстройки приёмника относительно несущей.
	static float BfoToneHz(float nominalPitchHz = 700.0, float tuningOffsetHz = 0.0)
	{
		if (!RICON_Num.IsFinite(nominalPitchHz) || !RICON_Num.IsFinite(tuningOffsetHz))
			return 0.0;
		return Math.Clamp(nominalPitchHz + tuningOffsetHz, 200.0, 2500.0);
	}
}

//! 5-битный телетайпный кодек Бодо (ITA2) со сдвигами регистров LTRS (31) и FIGS (27).
class RICON_RttyBaudotCodec
{
	static const int CODE_SPACE = 4;
	static const int CODE_FIGS = 27;
	static const int CODE_LTRS = 31;

	protected static ref array<string> s_Ltrs;
	protected static ref array<string> s_Figs;

	protected static void EnsureInit()
	{
		if (s_Ltrs)
			return;

		// ponytail: фиксированные 32-элементные таблицы ITA2 вместо конфига; расширить при поддержке национальных МТК-2 алфавитов
		s_Ltrs = {
			"", "E", "\n", "A", " ", "S", "I", "U",
			"\r", "D", "R", "J", "N", "F", "C", "K",
			"T", "Z", "L", "W", "H", "Y", "P", "Q",
			"O", "B", "G", "", "M", "X", "V", ""
		};
		s_Figs = {
			"", "3", "\n", "-", " ", "", "8", "7",
			"\r", "", "4", "'", ",", "!", ":", "(",
			"5", "+", ")", "2", "#", "6", "0", "1",
			"9", "?", "&", "", ".", "/", "=", ""
		};
	}

	static array<int> Encode(string text)
	{
		array<int> outCodes = {};
		if (text.IsEmpty())
			return outCodes;

		EnsureInit();
		string upper = text;
		upper.ToUpper();
		bool inFigs = false;
		outCodes.Insert(CODE_LTRS);

		for (int i = 0; i < upper.Length(); i++)
		{
			string ch = upper.Get(i);
			if (ch == " ")
			{
				outCodes.Insert(CODE_SPACE);
				continue;
			}
			int idx = s_Ltrs.Find(ch);
			if (idx >= 0)
			{
				if (inFigs)
				{
					outCodes.Insert(CODE_LTRS);
					inFigs = false;
				}
				outCodes.Insert(idx);
				continue;
			}
			idx = s_Figs.Find(ch);
			if (idx >= 0)
			{
				if (!inFigs)
				{
					outCodes.Insert(CODE_FIGS);
					inFigs = true;
				}
				outCodes.Insert(idx);
			}
		}
		return outCodes;
	}

	static string Decode(array<int> codes)
	{
		if (!codes || codes.IsEmpty())
			return "";

		EnsureInit();
		bool inFigs = false;
		string result = "";
		foreach (int raw : codes)
		{
			int c = raw & 31;
			if (c == CODE_LTRS)
			{
				inFigs = false;
				continue;
			}
			if (c == CODE_FIGS)
			{
				inFigs = true;
				continue;
			}
			string mapped;
			if (inFigs)
				mapped = s_Figs[c];
			else
				mapped = s_Ltrs[c];
			if (!mapped.IsEmpty())
				result += mapped;
		}
		return result;
	}
}

//! Приёмная «лента» RTTY (50–100 бод FSK): моделирует битовые ошибки и сбой переключения LTRS/FIGS по BER.
class RICON_RttyTerminal
{
	static float CharacterDurationMs(float baudRate = 50.0)
	{
		// Стандартный старт-стопный кадр RTTY: 1 старт + 5 данных + 1.5 стоп = 7.5 бит
		if (!RICON_Num.IsFinite(baudRate) || baudRate <= 0.0)
			return 0.0;
		return (7.5 * 1000.0) / baudRate;
	}

	static string ReceiveTape(array<int> txCodes, float ber, int seed = 1337)
	{
		if (!txCodes || txCodes.IsEmpty())
			return "";
		if (!RICON_Num.IsFinite(ber) || ber <= 0.0)
			return RICON_RttyBaudotCodec.Decode(txCodes);

		float clampedBer = Math.Clamp(ber, 0.0, 0.5);
		int state = seed;
		if (state < 0)
			state = -state;
		state = state % 65537;
		if (state <= 0)
			state = 1;

		array<int> rxCodes = {};
		foreach (int code : txCodes)
		{
			int noisy = code & 31;
			for (int b = 0; b < 5; b++)
			{
				// ponytail: LCG mod 65537 вместо крипто-PRNG — потолок 16-бит периода, для тестов BER достаточно
				state = (state * 75 + 74) % 65537;
				float u = state / 65537.0;
				if (u < clampedBer)
					noisy = noisy ^ (1 << b);
			}
			rxCodes.Insert(noisy);
		}
		return RICON_RttyBaudotCodec.Decode(rxCodes);
	}
}

//! Режимы проводной линии (Ф-15): голос по двухпроводной линии, проводной телеграф и аварийный однопроводный режим через землю.
enum RICON_EWiredLineMode
{
	TWO_WIRE_VOICE = 0,
	TWO_WIRE_TELEGRAPH = 1,
	SINGLE_WIRE_GROUND_RETURN = 2
}

//! Физическое состояние полевой кабельной / воздушной линии (Ф-15).
class RICON_WiredLineState
{
	float m_fLengthKm = 10.0;
	bool m_bWireAIntact = true;
	bool m_bWireBIntact = true;
	bool m_bGroundRodA;
	bool m_bGroundRodB;
	float m_fOhmsPerKm = 65.0;       //!< Полевая "полёвка" П-274М (~65 Ом/км на жилу)
	float m_fGroundOhms = 120.0;     //!< Сопротивление одного штыря заземления (Ом)
	float m_fVoiceAttenDbPerKm = 1.2;
	float m_fExternalJamDbm = -999.0; //!< Проверка 100% иммунитета проводной линии к РЭБ
}

class RICON_WiredTelegraphResult
{
	bool m_bValid;
	bool m_bOperational;
	bool m_bVoiceOperational;
	bool m_bSingleWireFallback;
	bool m_bImmuneToEw = true;
	string m_sReason;
	float m_fLoopResistanceOhm;
	float m_fReceivedCurrentMa;
	float m_fVoiceLossDb;
}

//! Расчёт дальности проводного телеграфа (20–50 км) и аварийного режима «провод — земля» по одной жиле (Ф-15).
class RICON_WiredTelegraphEvaluator
{
	static RICON_WiredTelegraphResult Evaluate(RICON_WiredLineState line, RICON_EWiredLineMode mode,
		float batteryVolts = 24.0, float minTelegraphMa = 4.0)
	{
		RICON_WiredTelegraphResult res = new RICON_WiredTelegraphResult();
		if (!line || !RICON_Num.IsFinite(line.m_fLengthKm) || line.m_fLengthKm <= 0.0
			|| !RICON_Num.IsFinite(line.m_fOhmsPerKm) || line.m_fOhmsPerKm <= 0.0
			|| !RICON_Num.IsFinite(line.m_fGroundOhms) || line.m_fGroundOhms < 0.0
			|| !RICON_Num.IsFinite(line.m_fVoiceAttenDbPerKm) || line.m_fVoiceAttenDbPerKm < 0.0
			|| !RICON_Num.IsFinite(batteryVolts) || batteryVolts <= 0.0
			|| !RICON_Num.IsFinite(minTelegraphMa) || minTelegraphMa <= 0.0)
		{
			res.m_sReason = "INVALID_LINE";
			return res;
		}

		res.m_bValid = true;
		res.m_bImmuneToEw = true;
		res.m_fVoiceLossDb = line.m_fLengthKm * line.m_fVoiceAttenDbPerKm;
		bool bothWires = line.m_bWireAIntact && line.m_bWireBIntact;
		bool oneWire = line.m_bWireAIntact || line.m_bWireBIntact;
		res.m_bVoiceOperational = bothWires && res.m_fVoiceLossDb <= 24.0;

		if (!oneWire)
		{
			res.m_sReason = "BOTH_WIRES_CUT";
			return res;
		}

		if (mode == RICON_EWiredLineMode.TWO_WIRE_VOICE)
		{
			res.m_bOperational = res.m_bVoiceOperational;
			if (!bothWires) res.m_sReason = "WIRE_BROKEN_VOICE_LOST";
			else if (!res.m_bVoiceOperational) res.m_sReason = "VOICE_ATTENUATED_USE_TELEGRAPH";
			else res.m_sReason = "OK";
			return res;
		}

		if (mode == RICON_EWiredLineMode.TWO_WIRE_TELEGRAPH)
		{
			if (!bothWires)
			{
				res.m_sReason = "ONE_WIRE_CUT_USE_GROUND_RETURN";
				return res;
			}
			res.m_fLoopResistanceOhm = Math.Max(1.0, 2.0 * line.m_fLengthKm * line.m_fOhmsPerKm);
			res.m_fReceivedCurrentMa = (batteryVolts / res.m_fLoopResistanceOhm) * 1000.0;
			res.m_bOperational = res.m_fReceivedCurrentMa >= minTelegraphMa;
			if (res.m_bOperational) res.m_sReason = "OK_TWO_WIRE_TELEGRAPH";
			else res.m_sReason = "LOOP_CURRENT_TOO_LOW";
			return res;
		}

		// Аварийный однопроводный режим («провод — земля») при вбитых штырях заземления на обоих концах (Ф-15)
		if (!line.m_bGroundRodA || !line.m_bGroundRodB)
		{
			res.m_sReason = "MISSING_GROUND_ROD";
			return res;
		}

		res.m_bSingleWireFallback = !bothWires;
		res.m_fLoopResistanceOhm = Math.Max(1.0, line.m_fLengthKm * line.m_fOhmsPerKm + 2.0 * line.m_fGroundOhms);
		res.m_fReceivedCurrentMa = (batteryVolts / res.m_fLoopResistanceOhm) * 1000.0;
		res.m_bOperational = res.m_fReceivedCurrentMa >= minTelegraphMa;
		if (res.m_bOperational) res.m_sReason = "OK_SINGLE_WIRE_GROUND_RETURN";
		else res.m_sReason = "GROUND_LOOP_CURRENT_TOO_LOW";
		return res;
	}
}

//! Ручной ключ Морзе и генератор шкалы автоматической передачи при 15–25 WPM (Ф-16).
class RICON_CwManualKeyer
{
	protected float m_fWpm = 20.0;
	protected bool m_bKeyHeld;
	protected int m_iLastDownMs = -1;
	protected int m_iLastUpMs = -1;
	protected string m_sMorseBuffer;

	void RICON_CwManualKeyer(float wpm = 20.0)
	{
		if (RICON_Num.IsFinite(wpm) && wpm > 0.0 && wpm <= 100.0) m_fWpm = wpm;
	}

	void Reset()
	{
		m_bKeyHeld = false;
		m_iLastDownMs = -1;
		m_iLastUpMs = -1;
		m_sMorseBuffer = "";
	}

	void KeyDown(int nowMs)
	{
		if (m_bKeyHeld || nowMs < 0) return;
		float dotMs = RICON_MorseCodec.DotDurationMs(m_fWpm);
		if (m_iLastUpMs >= 0 && !m_sMorseBuffer.IsEmpty() && dotMs > 0.0)
		{
			int gapMs = nowMs - m_iLastUpMs;
			if (gapMs >= dotMs * 5.5) m_sMorseBuffer += " / ";
			else if (gapMs >= dotMs * 2.2) m_sMorseBuffer += " ";
		}
		m_bKeyHeld = true;
		m_iLastDownMs = nowMs;
	}

	void KeyUp(int nowMs)
	{
		if (!m_bKeyHeld || nowMs < m_iLastDownMs) return;
		float dotMs = RICON_MorseCodec.DotDurationMs(m_fWpm);
		int durMs = nowMs - m_iLastDownMs;
		if (durMs >= dotMs * 2.0) m_sMorseBuffer += "-";
		else m_sMorseBuffer += ".";
		m_bKeyHeld = false;
		m_iLastUpMs = nowMs;
	}

	string GetMorseBuffer() { return m_sMorseBuffer; }
	string GetDecodedText() { return RICON_MorseCodec.Decode(m_sMorseBuffer); }

	//! Построение временной шкалы автопередачи радиограммы: +мс = тон ON, -мс = пауза OFF (Ф-16).
	static void BuildAutoSchedule(string text, float wpm, out array<int> outPulseMs)
	{
		outPulseMs = {};
		int dotMs = Math.Round(RICON_MorseCodec.DotDurationMs(wpm));
		if (dotMs <= 0) return;
		string morse = RICON_MorseCodec.Encode(text);
		for (int i = 0; i < morse.Length(); i++)
		{
			string ch = morse.Get(i);
			if (ch == ".")
			{
				outPulseMs.Insert(dotMs);
				outPulseMs.Insert(-dotMs);
			}
			else if (ch == "-")
			{
				outPulseMs.Insert(dotMs * 3);
				outPulseMs.Insert(-dotMs);
			}
			else if (ch == " ")
			{
				outPulseMs.Insert(-dotMs * 2);
			}
			else if (ch == "/")
			{
				outPulseMs.Insert(-dotMs * 4);
			}
		}
	}
}

//! Побуквенный телетайпный принтер бумажной ленты RTTY FSK (50–100 бод, Mark 2125 Гц / Space 2295 Гц) (Ф-16).
class RICON_RttyTapePrinter
{
	static const float MARK_HZ = 2125.0;
	static const float SPACE_HZ = 2295.0;

	protected string m_sFullTape;
	protected float m_fCharMs = 150.0;
	protected int m_iStartMs = -1;

	bool Start(string text, float baudRate = 50.0, float ber = 0.0, int seed = 1337, int startMs = 0)
	{
		float charMs = RICON_RttyTerminal.CharacterDurationMs(baudRate);
		if (charMs <= 0.0 || startMs < 0) return false;
		array<int> txCodes = RICON_RttyBaudotCodec.Encode(text);
		m_sFullTape = RICON_RttyTerminal.ReceiveTape(txCodes, ber, seed);
		m_fCharMs = charMs;
		m_iStartMs = startMs;
		return true;
	}

	string PollPrintedText(int nowMs)
	{
		if (m_iStartMs < 0 || nowMs < m_iStartMs || m_sFullTape.IsEmpty()) return "";
		int count = Math.Floor((nowMs - m_iStartMs) / m_fCharMs);
		if (count <= 0) return "";
		if (count >= m_sFullTape.Length()) return m_sFullTape;
		return m_sFullTape.Substring(0, count);
	}
}

class RICON_TelegraphTerminalComponentClass : ScriptComponentClass {}

//! Компонент телеграфного терминала (проводной + однопроводной Ф-15, CW ключ и RTTY Ф-16).
class RICON_TelegraphTerminalComponent : ScriptComponent
{
	[Attribute("20", UIWidgets.EditBox, "Скорость автопередачи CW Морзе (15–25 WPM)")]
	protected float m_fCwWpm;

	[Attribute("700", UIWidgets.EditBox, "Тон биений BFO при приёме CW (600–800 Гц)")]
	protected float m_fBfoPitchHz;

	[Attribute("250", UIWidgets.EditBox, "Полоса узкого телеграфного фильтра CW (100–300 Гц)")]
	protected float m_fCwFilterBwHz;

	[Attribute("50", UIWidgets.EditBox, "Скорость телетайпа RTTY FSK (50–100 бод)")]
	protected float m_fRttyBaudRate;

	[Attribute("0", UIWidgets.CheckBox, "Установлен штырь заземления для аварийного однопроводного режима (Ф-15)")]
	protected bool m_bGroundRodInstalled;

	float ReadCwWpm() { return m_fCwWpm; }
	float ReadBfoPitchHz() { return m_fBfoPitchHz; }
	float ReadCwFilterBwHz() { return m_fCwFilterBwHz; }
	float ReadRttyBaudRate() { return m_fRttyBaudRate; }
	bool HasGroundRod() { return m_bGroundRodInstalled; }
	void SetGroundRodInstalled(bool installed) { m_bGroundRodInstalled = installed; }
}
