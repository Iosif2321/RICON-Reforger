//! Память хранится у одного экземпляра и не зависит от его текущего владельца.
class RICON_RadioMemoryChannel
{
	int m_iFrequencyKHz;
	bool m_bReadOnly;
}

class RICON_RadioPresetSeed
{
	int m_iBank, m_iChannel, m_iRadioOrdinal, m_iFrequencyKHz;
	bool m_bReadOnly;

	bool Read(JsonLoadContext json, int banks, int channelsPerBank, int minimumKHz, int maximumKHz)
	{
		if (!json.StartObject()) return false;
		bool valid = json.ReadValue("bank", m_iBank) && m_iBank >= 0 && m_iBank < banks
			&& json.ReadValue("channel", m_iChannel) && m_iChannel >= 0 && m_iChannel < channelsPerBank
			&& json.ReadValue("radioOrdinal", m_iRadioOrdinal) && m_iRadioOrdinal >= 0
			&& json.ReadValue("frequencyKHz", m_iFrequencyKHz) && m_iFrequencyKHz >= minimumKHz && m_iFrequencyKHz <= maximumKHz
			&& json.ReadValue("readOnly", m_bReadOnly);
		return json.EndObject() && valid;
	}
}

//! Настройки хоста из выбранной записи аппаратуры, общие для указанной политики.
class RICON_RadioChannelMemoryOptions
{
	static const int MAX_BANKS = 32;
	static const int MAX_CHANNELS_PER_BANK = 128;
	int m_iBanks, m_iChannelsPerBank, m_iMinimumKHz, m_iMaximumKHz;
	bool m_bWritable;
	ref array<ref RICON_RadioPresetSeed> m_Seeds = {};

	bool Read(JsonLoadContext json)
	{
		if (!json.StartObject("channelMemory")) return false;
		if (!json.ReadValue("banks", m_iBanks) || m_iBanks < 1 || m_iBanks > MAX_BANKS
			|| !json.ReadValue("channelsPerBank", m_iChannelsPerBank) || m_iChannelsPerBank < 1 || m_iChannelsPerBank > MAX_CHANNELS_PER_BANK
			|| !json.ReadValue("writable", m_bWritable) || !json.ReadValue("minKHz", m_iMinimumKHz) || m_iMinimumKHz < 1
			|| !json.ReadValue("maxKHz", m_iMaximumKHz) || m_iMaximumKHz < m_iMinimumKHz) return false;
		if (!json.DoesKeyExist("presets")) return json.EndObject();
		int count;
		if (!json.StartArray("presets", count) || count < 0 || count > m_iBanks * m_iChannelsPerBank) return false;
		set<string> cells = new set<string>();
		for (int i = 0; i < count; i++)
		{
			RICON_RadioPresetSeed seed = new RICON_RadioPresetSeed();
			if (!seed.Read(json, m_iBanks, m_iChannelsPerBank, m_iMinimumKHz, m_iMaximumKHz)) return false;
			string key = RICON_RadioChannelMemory.CellKey(seed.m_iBank, seed.m_iChannel);
			if (cells.Contains(key)) return false;
			cells.Insert(key);
			m_Seeds.Insert(seed);
		}
		return json.EndArray() && json.EndObject();
	}
}

class RICON_RadioChannelMemory
{
	protected int m_iBanks, m_iChannelsPerBank, m_iMinimumKHz, m_iMaximumKHz, m_iRevision;
	protected bool m_bWritable;
	protected ref map<string, ref RICON_RadioMemoryChannel> m_Channels = new map<string, ref RICON_RadioMemoryChannel>();

	bool Configure(int banks, int channelsPerBank, bool modelWritable, int modelMinimumKHz, int modelMaximumKHz,
		bool hostWritable, int hostMinimumKHz, int hostMaximumKHz)
	{
		if (m_iRevision || banks < 1 || channelsPerBank < 1 || modelMinimumKHz < 1 || modelMaximumKHz < modelMinimumKHz
			|| hostMinimumKHz < 1 || hostMaximumKHz < hostMinimumKHz) return false;
		int lower = modelMinimumKHz, upper = modelMaximumKHz;
		if (hostMinimumKHz > lower) lower = hostMinimumKHz;
		if (hostMaximumKHz < upper) upper = hostMaximumKHz;
		if (upper < lower) return false;
		m_iBanks = banks;
		m_iChannelsPerBank = channelsPerBank;
		m_iMinimumKHz = lower;
		m_iMaximumKHz = upper;
		m_bWritable = modelWritable && hostWritable;
		m_iRevision = 1;
		return true;
	}

	int Revision() { return m_iRevision; }
	int Banks() { return m_iBanks; }
	int ChannelsPerBank() { return m_iChannelsPerBank; }
	int MinimumKHz() { return m_iMinimumKHz; }
	int MaximumKHz() { return m_iMaximumKHz; }
	bool IsWritable() { return m_bWritable && m_iRevision < int.MAX; }

	protected bool HasCell(int bank, int channel)
	{
		return bank >= 0 && bank < m_iBanks && channel >= 0 && channel < m_iChannelsPerBank;
	}

	static string CellKey(int bank, int channel) { return string.Format("%1/%2", bank, channel); }

	bool Read(int bank, int channel, out int frequencyKHz, out bool readOnly)
	{
		frequencyKHz = 0;
		readOnly = false;
		if (!HasCell(bank, channel)) return false;
		RICON_RadioMemoryChannel value = m_Channels.Get(CellKey(bank, channel));
		if (!value) return false;
		frequencyKHz = value.m_iFrequencyKHz;
		readOnly = value.m_bReadOnly || !m_bWritable;
		return true;
	}

	protected bool CanStore(int expectedRevision, int bank, int channel, int frequencyKHz)
	{
		return m_iRevision && m_iRevision != int.MAX && expectedRevision == m_iRevision
			&& HasCell(bank, channel) && frequencyKHz >= m_iMinimumKHz && frequencyKHz <= m_iMaximumKHz;
	}

	//! Исходный канал сценария можно добавить только в свободную ячейку.
	bool Seed(int expectedRevision, int bank, int channel, int frequencyKHz, bool readOnly)
	{
		string key = CellKey(bank, channel);
		if (!CanStore(expectedRevision, bank, channel, frequencyKHz) || m_Channels.Contains(key)) return false;
		Store(key, frequencyKHz, readOnly);
		return true;
	}

	bool Program(int expectedRevision, int bank, int channel, int frequencyKHz)
	{
		if (!m_bWritable || !CanStore(expectedRevision, bank, channel, frequencyKHz)) return false;
		string key = CellKey(bank, channel);
		RICON_RadioMemoryChannel previous = m_Channels.Get(key);
		if (previous && previous.m_bReadOnly) return false;
		if (previous && previous.m_iFrequencyKHz == frequencyKHz) return true;
		Store(key, frequencyKHz, false);
		return true;
	}

	protected void Store(string key, int frequencyKHz, bool readOnly)
	{
		RICON_RadioMemoryChannel value = new RICON_RadioMemoryChannel();
		value.m_iFrequencyKHz = frequencyKHz;
		value.m_bReadOnly = readOnly;
		m_Channels.Set(key, value);
		m_iRevision++;
	}

	static bool FitsNativeGrid(int frequencyKHz, int minimumKHz, int maximumKHz, int stepKHz)
	{
		return minimumKHz > 0 && maximumKHz >= minimumKHz && stepKHz > 0 && frequencyKHz >= minimumKHz
			&& frequencyKHz <= maximumKHz && (frequencyKHz - minimumKHz) % stepKHz == 0;
	}
}
