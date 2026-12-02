enum RICON_EGameRadioEquipment
{
	POCKET = 1,
	MANPACK = 2,
	VEHICLE = 3
}

//! Доступ к внутриобъектовой связи техники (СПУ / Intercom) и внешнему телефону на броне (Ф-07).
enum RICON_EVehicleIntercomAccess
{
	NONE = 0,
	CREW_INTERCOM = 1,
	EXTERNAL_ARMOR_PHONE = 2
}

//! Параметры подключаемого ВЧ-усилителя мощности (бустер 25–50 Вт) и мачтового МШУ/LNA (Ф-07).
class RICON_RfAmplifierConfig
{
	bool m_bHasPowerBooster;
	float m_fBoosterOutputWatts = 50.0;
	bool m_bHasMastLna;
	float m_fLnaGainDb = 12.0;
	float m_fLnaNoiseFigureDb = 2.0;
	float m_fFeederLossDb = 2.0;
}

class RICON_GameRadioEquipmentComponentClass : ScriptComponentClass {}

class RICON_RadioPanelSnapshot
{
	int m_iRevision, m_iBanks, m_iChannelsPerBank, m_iTransceivers;
	int m_iFrequencyKHz, m_iTunedKHz, m_iMinKHz, m_iMaxKHz, m_iStepKHz;
	bool m_bPowered, m_bWritable, m_bCellValid, m_bSelectable;
}

//! Scenario classification on the entity that owns the native radio.
class RICON_GameRadioEquipmentComponent : ScriptComponent
{
	[Attribute("1", UIWidgets.EditBox, "Radio equipment: 1 pocket, 2 manpack, 3 vehicle")]
	protected RICON_EGameRadioEquipment m_eEquipment;

	[Attribute("0", UIWidgets.CheckBox, "Современная американская лицевая панель RICON")]
	protected bool m_bModernUSPanel;
	[Attribute("", UIWidgets.EditBox, "Обозначение модели на игровой панели")]
	protected string m_sPanelModel;

	[Attribute("0", UIWidgets.CheckBox, "Подключён автомобильный/стационарный усилитель мощности (Ф-07)")]
	protected bool m_bHasPowerBooster;

	[Attribute("50", UIWidgets.EditBox, "Выходная мощность ВЧ-бустера, Вт (25–50 Вт)")]
	protected float m_fBoosterOutputWatts;

	[Attribute("0", UIWidgets.CheckBox, "Установлен мачтовый МШУ/LNA приёмника (Ф-07)")]
	protected bool m_bHasMastLna;

	[Attribute("12", UIWidgets.EditBox, "Усиление МШУ, дБ")]
	protected float m_fLnaGainDb;

	[Attribute("2", UIWidgets.EditBox, "Коэффициент шума МШУ, дБ")]
	protected float m_fLnaNoiseFigureDb;

	[Attribute("2", UIWidgets.EditBox, "Потери коаксиального фидера после МШУ, дБ")]
	protected float m_fFeederLossDb;

	[Attribute("0", UIWidgets.CheckBox, "На броне установлен внешний телефонный аппарат для связи с экипажем (Ф-07)")]
	protected bool m_bHasExternalArmorPhone;

	[Attribute("0", UIWidgets.EditBox, "Число банков памяти модели, 0 = память из конфигурации отключена")]
	protected int m_iChannelMemoryModelBanks;
	[Attribute("0", UIWidgets.EditBox, "Число ячеек памяти на банк у модели")]
	protected int m_iChannelMemoryModelChannels;
	[Attribute("0", UIWidgets.CheckBox, "Модель допускает программирование памяти каналов")]
	protected bool m_bChannelMemoryModelWritable;
	[Attribute("0", UIWidgets.CheckBox, "Включить память модели при отсутствии файла настроек радиостанций")]
	protected bool m_bChannelMemoryDefaultWithoutConfig;

	protected ref RICON_PortableRadioModules m_PortableModules;
	protected ref RICON_PortableModuleOptions m_PortableModuleOptions;
	protected RICON_RadioModuleItemComponent m_PortableAntennaItem, m_PortableBatteryItem;
	protected BaseRadioComponent m_PortableRadio;
	protected bool m_bPortableSwap;
	protected bool m_bPortableCutoffQueued;
	protected ref RICON_RadioChannelMemory m_ChannelMemory;
	protected bool m_bChannelMemoryHostRead;
	protected bool m_bApplyingChannel;

	RICON_EGameRadioEquipment ReadEquipment() { return m_eEquipment; }
	bool UsesModernUSPanel() { return m_bModernUSPanel; }
	string PanelModel() { return m_sPanelModel; }
	bool HasExternalArmorPhone() { return m_bHasExternalArmorPhone; }

	//! Доверенный сценарий задаёт возможности модели и отдельные ограничения хоста.
	bool ConfigureChannelMemory(int banks, int channelsPerBank, bool modelWritable, int modelMinimumKHz, int modelMaximumKHz,
		bool hostWritable, int hostMinimumKHz, int hostMaximumKHz)
	{
		if (m_ChannelMemory || !ChannelMemoryRadio()) return false;
		RICON_RadioChannelMemory memory = new RICON_RadioChannelMemory();
		if (!memory.Configure(banks, channelsPerBank, modelWritable, modelMinimumKHz, modelMaximumKHz,
			hostWritable, hostMinimumKHz, hostMaximumKHz)) return false;
		m_ChannelMemory = memory;
		return true;
	}

	bool SeedChannelMemory(int expectedRevision, int bank, int channel, int ordinal, int frequencyKHz, bool readOnly)
	{
		BaseRadioComponent radio = ChannelMemoryRadio();
		return !m_bApplyingChannel && EnsureHostChannelMemory(radio) && ChannelTuneFits(ChannelMemoryTransceiver(radio, ordinal), frequencyKHz)
			&& m_ChannelMemory.Seed(expectedRevision, bank, channel, frequencyKHz, readOnly);
	}

	int ChannelMemoryRevision(IEntity operatorEntity)
	{
		BaseRadioComponent radio = ChannelMemoryRadio();
		if (CanOperateChannelMemory(operatorEntity, radio) && EnsureHostChannelMemory(radio)) return m_ChannelMemory.Revision();
		return 0;
	}

	bool ReadChannelMemory(IEntity operatorEntity, int bank, int channel, out int frequencyKHz, out bool readOnly)
	{
		frequencyKHz = 0;
		readOnly = false;
		BaseRadioComponent radio = ChannelMemoryRadio();
		return CanOperateChannelMemory(operatorEntity, radio) && EnsureHostChannelMemory(radio)
			&& m_ChannelMemory.Read(bank, channel, frequencyKHz, readOnly);
	}

	bool ReadChannelMemoryPanel(IEntity operatorEntity, int ordinal, int bank, int channel, RICON_RadioPanelSnapshot state)
	{
		BaseRadioComponent radio = ChannelMemoryRadio();
		if (!state || !CanOperateChannelMemory(operatorEntity, radio)) return false;
		state.m_iTransceivers = 0;
		state.m_bPowered = radio.IsPowered();
		for (int index = 0; index < radio.TransceiversCount(); index++)
		{
			if (RadioTransceiver.Cast(radio.GetTransceiver(index))) state.m_iTransceivers++;
		}
		RadioTransceiver transceiver = ChannelMemoryTransceiver(radio, ordinal);
		if (transceiver) state.m_iTunedKHz = transceiver.GetFrequency();
		if (!EnsureHostChannelMemory(radio)) return true;
		state.m_iRevision = m_ChannelMemory.Revision();
		state.m_iBanks = m_ChannelMemory.Banks();
		state.m_iChannelsPerBank = m_ChannelMemory.ChannelsPerBank();
		state.m_bCellValid = bank >= 0 && bank < state.m_iBanks && channel >= 0 && channel < state.m_iChannelsPerBank;
		if (!transceiver || !state.m_bCellValid) return true;
		bool readOnly;
		int frequencyKHz;
		m_ChannelMemory.Read(bank, channel, frequencyKHz, readOnly);
		state.m_iFrequencyKHz = frequencyKHz;
		state.m_bSelectable = state.m_bPowered && ChannelTuneFits(transceiver, frequencyKHz);
		state.m_iMinKHz = Math.Max(transceiver.GetMinFrequency(), m_ChannelMemory.MinimumKHz());
		state.m_iMaxKHz = Math.Min(transceiver.GetMaxFrequency(), m_ChannelMemory.MaximumKHz());
		state.m_iStepKHz = transceiver.GetFrequencyResolution();
		if (state.m_iStepKHz <= 0 || state.m_iMinKHz > state.m_iMaxKHz) return true;
		int offset = (state.m_iMinKHz - transceiver.GetMinFrequency()) % state.m_iStepKHz;
		int adjustment;
		if (offset) adjustment = state.m_iStepKHz - offset;
		if (adjustment > state.m_iMaxKHz - state.m_iMinKHz) return true;
		state.m_iMinKHz += adjustment;
		state.m_iMaxKHz -= (state.m_iMaxKHz - state.m_iMinKHz) % state.m_iStepKHz;
		state.m_bWritable = !readOnly && m_ChannelMemory.IsWritable();
		return true;
	}

	bool ProgramChannelMemory(IEntity operatorEntity, int expectedRevision, int bank, int channel, int ordinal, int frequencyKHz)
	{
		BaseRadioComponent radio = ChannelMemoryRadio();
		return !m_bApplyingChannel && CanOperateChannelMemory(operatorEntity, radio) && EnsureHostChannelMemory(radio)
			&& ChannelTuneFits(ChannelMemoryTransceiver(radio, ordinal), frequencyKHz)
			&& m_ChannelMemory.Program(expectedRevision, bank, channel, frequencyKHz);
	}

	bool SelectChannelMemory(IEntity operatorEntity, int expectedRevision, int bank, int channel, int ordinal)
	{
		BaseRadioComponent radio = ChannelMemoryRadio();
		if (m_bApplyingChannel || !CanOperateChannelMemory(operatorEntity, radio) || !EnsureHostChannelMemory(radio)
			|| expectedRevision != m_ChannelMemory.Revision() || !radio.IsPowered()) return false;
		int frequencyKHz;
		bool readOnly;
		RadioTransceiver transceiver = ChannelMemoryTransceiver(radio, ordinal);
		if (!m_ChannelMemory.Read(bank, channel, frequencyKHz, readOnly) || !ChannelTuneFits(transceiver, frequencyKHz)) return false;
		int previousKHz = transceiver.GetFrequency();
		if (previousKHz == frequencyKHz) return true;
		if (!ChannelTuneFits(transceiver, previousKHz)) return false;
		// Используем серверный нативный setter с подтверждением фактической настройки.
		m_bApplyingChannel = true;
		transceiver.SetFrequency(frequencyKHz);
		bool current = ChannelMemoryRadio() == radio && ChannelMemoryTransceiver(radio, ordinal) == transceiver;
		bool applied = current && transceiver.GetFrequency() == frequencyKHz;
		if (!applied && current && transceiver.GetFrequency() != previousKHz) transceiver.SetFrequency(previousKHz);
		m_bApplyingChannel = false;
		return applied;
	}

	protected bool EnsureHostChannelMemory(BaseRadioComponent radio)
	{
		if (!radio) return false;
		if (m_ChannelMemory) return true;
		if (m_bChannelMemoryHostRead || m_iChannelMemoryModelBanks < 1 || m_iChannelMemoryModelChannels < 1) return false;
		// Политика загружается один раз для физического экземпляра в этом матче.
		m_bChannelMemoryHostRead = true;
		RICON_RadioChannelMemoryOptions options;
		if (FileIO.FileExists(RICON_GameRadioEquipment.HARDWARE_PATH))
		{
			ref map<string, ref RICON_GameRadioHardwareSettings> profiles;
			if (!RICON_GameRadioEquipment.ReadHardwareProfiles(profiles)) return false;
			RICON_GameRadioHardwareSettings row = RICON_GameRadioEquipment.ReadOverride(radio, profiles);
			if (!row || !row.m_ChannelMemoryOptions) return false;
			options = row.m_ChannelMemoryOptions;
		}
		else if (!m_bChannelMemoryDefaultWithoutConfig) return false;

		int minimum = int.MAX, maximum = 0;
		for (int i = 0; i < radio.TransceiversCount(); i++)
		{
			RadioTransceiver transceiver = RadioTransceiver.Cast(radio.GetTransceiver(i));
			if (!transceiver || transceiver.GetFrequencyResolution() <= 0) continue;
			int lower = transceiver.GetMinFrequency(), upper = transceiver.GetMaxFrequency();
			if (lower < 1 || upper < lower) continue;
			if (lower < minimum) minimum = lower;
			if (upper > maximum) maximum = upper;
		}
		int banks = m_iChannelMemoryModelBanks, channels = m_iChannelMemoryModelChannels;
		int hostMinimum = minimum, hostMaximum = maximum;
		bool hostWritable = true;
		if (options)
		{
			banks = Math.Min(banks, options.m_iBanks);
			channels = Math.Min(channels, options.m_iChannelsPerBank);
			hostWritable = options.m_bWritable;
			hostMinimum = options.m_iMinimumKHz;
			hostMaximum = options.m_iMaximumKHz;
		}
		RICON_RadioChannelMemory memory = new RICON_RadioChannelMemory();
		if (!memory.Configure(banks, channels, m_bChannelMemoryModelWritable, minimum, maximum,
			hostWritable, hostMinimum, hostMaximum)) return false;
		if (options)
		{
			foreach (RICON_RadioPresetSeed seed : options.m_Seeds)
			{
				if (!ChannelTuneFits(ChannelMemoryTransceiver(radio, seed.m_iRadioOrdinal), seed.m_iFrequencyKHz)
					|| !memory.Seed(memory.Revision(), seed.m_iBank, seed.m_iChannel, seed.m_iFrequencyKHz, seed.m_bReadOnly)) return false;
			}
		}
		else
		{
			for (int ordinal = 0; ordinal < channels; ordinal++)
			{
				RadioTransceiver transceiver = ChannelMemoryTransceiver(radio, ordinal);
				if (!transceiver) break;
				int tunedKHz = transceiver.GetFrequency();
				if (ChannelTuneFits(transceiver, tunedKHz)) memory.Seed(memory.Revision(), 0, ordinal, tunedKHz, false);
			}
		}
		m_ChannelMemory = memory;
		return true;
	}

	protected BaseRadioComponent ChannelMemoryRadio()
	{
		IEntity owner = GetOwner();
		if (!Replication.IsServer() || !owner || owner.IsDeleted() || !owner.GetWorld() || owner.GetWorld().IsEditMode()) return null;
		return RICON_GameRadioEquipment.ReadNativeRadio(owner);
	}

	protected bool CanOperateChannelMemory(IEntity operatorEntity, BaseRadioComponent radio)
	{
		return RICON_GameRadioEquipment.CanOperateChannelMemory(operatorEntity, radio);
	}

	protected static RadioTransceiver ChannelMemoryTransceiver(BaseRadioComponent radio, int ordinal)
	{
		int index = RICON_GameRadioEquipment.RadioSlotIndex(radio, ordinal);
		if (index < 0) return null;
		return RadioTransceiver.Cast(radio.GetTransceiver(index));
	}

	protected static bool ChannelTuneFits(RadioTransceiver transceiver, int frequencyKHz)
	{
		return transceiver && RICON_RadioChannelMemory.FitsNativeGrid(frequencyKHz, transceiver.GetMinFrequency(),
			transceiver.GetMaxFrequency(), transceiver.GetFrequencyResolution());
	}

	//! Включается авторитетным сценарием на конкретной переносной станции.
	bool ConfigurePortableModules(string antennaSocket, string batterySocket, float reserveWh, float receiveW, float unmatchedLossDb)
	{
		if (m_PortableModules || !Replication.IsServer() || !GetGame()
			|| (m_eEquipment != RICON_EGameRadioEquipment.POCKET && m_eEquipment != RICON_EGameRadioEquipment.MANPACK)) return false;
		BaseRadioComponent radio = RICON_GameRadioEquipment.ReadNativeRadio(GetOwner());
		if (!radio || !GetOwner().GetWorld() || GetOwner().GetWorld().IsEditMode()) return false;
		RICON_PortableRadioModules modules = new RICON_PortableRadioModules();
		if (!modules.Configure(antennaSocket, batterySocket, reserveWh, receiveW, unmatchedLossDb, System.GetTickCount())) return false;
		m_PortableRadio = radio;
		m_PortableModules = modules;
		radio.m_OnPowerChanged.Insert(OnPortablePowerChanged);
		GetGame().GetCallqueue().CallLater(PollPortablePower, 250, true);
		PollPortablePower();
		NotifyPortableRfChanged();
		return true;
	}

	int PortableModuleRevision()
	{
		if (m_PortableModules) return m_PortableModules.Revision();
		return 0;
	}

	bool SetPortableAntenna(int expectedRevision, RICON_PortableAntennaProfile antenna)
	{
		if (m_PortableModuleOptions || !Replication.IsServer() || !m_PortableModules
			|| !m_PortableModules.SetAntenna(expectedRevision, antenna)) return false;
		NotifyPortableRfChanged();
		return true;
	}

	bool ConfigurePortableModuleOptions(RICON_PortableModuleOptions options)
	{
		if (!options || !ConfigurePortableModules(options.m_sAntennaSocket, options.m_sBatterySocket,
			options.m_fReserveWh, options.m_fReceiveW, options.m_fUnmatchedLossDb)) return false;
		if (!m_PortableModules) return false;
		m_PortableModuleOptions = options;
		return true;
	}

	bool SetPortableAntennaById(int expectedRevision, string moduleId)
	{
		if (!Replication.IsServer() || !m_PortableModuleOptions || !m_PortableModules || m_PortableAntennaItem) return false;
		RICON_PortableAntennaProfile antenna;
		if (!moduleId.IsEmpty())
		{
			RICON_PortableModuleDefinition definition = m_PortableModuleOptions.Find(moduleId);
			if (!definition || !definition.m_Antenna) return false;
			antenna = definition.m_Antenna;
		}
		if (!m_PortableModules.SetAntenna(expectedRevision, antenna)) return false;
		NotifyPortableRfChanged();
		return true;
	}

	bool SwapPortableBattery(int expectedRevision, RICON_PortableBattery battery, out RICON_PortableBattery previous)
	{
		previous = null;
		return !m_PortableBatteryItem && SwapPortablePower(expectedRevision, battery, previous);
	}

	bool SetPortableModuleItem(int expectedRevision, string kind, RICON_RadioModuleItemComponent item, out RICON_RadioModuleItemComponent previous)
	{
		previous = null;
		if (!Replication.IsServer() || !m_PortableModules || !m_PortableModuleOptions || m_bPortableSwap
			|| expectedRevision != m_PortableModules.Revision() || (kind != "antenna" && kind != "battery")) return false;
		RICON_PortableModuleDefinition definition;
		if (item)
		{
			definition = item.Definition();
			if (!definition || kind != definition.m_sKind || !m_PortableModuleOptions.Accepts(definition) || !item.Claim(this)) return false;
		}
		bool installed;
		if (kind == "antenna")
		{
			RICON_PortableAntennaProfile antenna;
			if (definition) antenna = definition.m_Antenna;
			installed = m_PortableModules.SetAntenna(expectedRevision, antenna);
			if (installed) { previous = m_PortableAntennaItem; m_PortableAntennaItem = item; }
		}
		else
		{
			RICON_PortableBattery battery, removed;
			if (item) battery = item.Battery();
			installed = SwapPortablePower(expectedRevision, battery, removed, item);
			if (installed) { previous = m_PortableBatteryItem; m_PortableBatteryItem = item; }
		}
		if (previous) previous.Release(this);
		if (!installed && item) item.Release(this);
		if (installed && kind == "antenna") NotifyPortableRfChanged();
		return installed;
	}

	void OnPortableModuleItemDeleted(RICON_RadioModuleItemComponent item)
	{
		if (!Replication.IsServer() || !item || !m_PortableModules) return;
		if (item == m_PortableAntennaItem)
		{
			m_PortableAntennaItem = null;
			m_PortableModules.DropAntenna();
			NotifyPortableRfChanged();
		}
		if (item == m_PortableBatteryItem)
		{
			m_PortableBatteryItem = null;
			m_PortableModules.DropBattery();
			QueuePortableCutoff();
		}
	}

	protected bool SwapPortablePower(int expectedRevision, RICON_PortableBattery battery, out RICON_PortableBattery previous,
		RICON_RadioModuleItemComponent witness = null)
	{
		previous = null;
		if (!Replication.IsServer() || m_bPortableSwap || !m_PortableRadio || !m_PortableModules) return false;
		if (m_PortableModuleOptions && battery)
		{
			RICON_PortableModuleDefinition definition = battery.Definition();
			if (!definition || definition.m_sKind != "battery" || !m_PortableModuleOptions.Accepts(definition)) return false;
		}
		m_bPortableSwap = true;
		PollPortablePower();
		bool swapped;
		ref RICON_PortableRadioModules modules = m_PortableModules;
		if (m_PortableRadio && modules && (!witness || witness.IsMountedOn(this)) && modules.ReserveBatterySwap(expectedRevision, battery))
		{
			if (m_PortableRadio.IsPowered()) m_PortableRadio.SetPower(false);
			bool confirmedOff = m_PortableRadio && m_PortableModules == modules && !m_PortableRadio.IsPowered()
				&& (!witness || witness.IsMountedOn(this));
			swapped = modules.FinishBatterySwap(confirmedOff, previous);
		}
		m_bPortableSwap = false;
		return swapped;
	}

	void ApplyPortableAntenna(RICON_RadioRfProfile profile)
	{
		if (m_PortableModules && profile) m_PortableModules.ApplyAntenna(profile);
	}

	bool PortablePacketAntennaReady(float frequencyMHz, float widthHz)
	{
		return !m_PortableModules || m_PortableModules.AntennaCovers(frequencyMHz, widthHz);
	}

	protected void NotifyPortableRfChanged()
	{
		IEntity owner = GetOwner();
		if (owner && owner.FindComponent(RICON_MeshNodeComponent)) RICON_GameMeshManager.NotifyNodeChanged(owner);
	}

	protected void PollPortablePower()
	{
		if (!Replication.IsServer() || !m_PortableRadio || !m_PortableModules) return;
		bool powered = m_PortableRadio.IsPowered();
		bool current = m_PortableModules.ObservePower(System.GetTickCount(), powered);
		if (powered && (!current || !m_PortableModules.HasEnergy())) m_PortableRadio.SetPower(false);
	}

	protected void OnPortablePowerChanged(bool powered)
	{
		if (!Replication.IsServer() || !m_PortableRadio || !m_PortableModules) return;
		bool current = m_PortableModules.ObservePower(System.GetTickCount(), powered);
		if (powered && (!current || !m_PortableModules.HasEnergy())) QueuePortableCutoff();
	}

	protected void QueuePortableCutoff()
	{
		if (m_bPortableCutoffQueued || !GetGame()) return;
		// SetPower вызывает тот же invoker. Выключение выполняется после возврата из события.
		m_bPortableCutoffQueued = true;
		GetGame().GetCallqueue().CallLater(EnforcePortableCutoff, 0, false);
	}

	protected void EnforcePortableCutoff()
	{
		m_bPortableCutoffQueued = false;
		PollPortablePower();
	}

	override void OnDelete(IEntity owner)
	{
		if (m_PortableRadio) m_PortableRadio.m_OnPowerChanged.Remove(OnPortablePowerChanged);
		if (m_PortableAntennaItem) m_PortableAntennaItem.Release(this);
		if (m_PortableBatteryItem) m_PortableBatteryItem.Release(this);
		if (m_PortableModules)
		{
			if (GetGame())
			{
				GetGame().GetCallqueue().Remove(PollPortablePower);
				GetGame().GetCallqueue().Remove(EnforcePortableCutoff);
			}
			m_PortableModules.Close();
		}
		m_PortableModules = null;
		m_PortableModuleOptions = null;
		m_PortableRadio = null;
		super.OnDelete(owner);
	}

	RICON_RfAmplifierConfig ReadAmplifierConfig()
	{
		if (!m_bHasPowerBooster && !m_bHasMastLna) return null;
		RICON_RfAmplifierConfig cfg = new RICON_RfAmplifierConfig();
		cfg.m_bHasPowerBooster = m_bHasPowerBooster;
		cfg.m_fBoosterOutputWatts = m_fBoosterOutputWatts;
		cfg.m_bHasMastLna = m_bHasMastLna;
		cfg.m_fLnaGainDb = m_fLnaGainDb;
		cfg.m_fLnaNoiseFigureDb = m_fLnaNoiseFigureDb;
		cfg.m_fFeederLossDb = m_fFeederLossDb;
		return cfg;
	}
}

class RICON_GameRadioHardwareSettings
{
	float m_fTxPowerDbm, m_fTxGainDbi, m_fRxGainDbi, m_fRxNoiseFigureDb, m_fRxSensitivityDbm;
	ref RICON_PortableModuleOptions m_PortableModules;
	ref RICON_RadioChannelMemoryOptions m_ChannelMemoryOptions;

	bool Read(JsonLoadContext json, map<string, ref RICON_PortableModuleDefinition> catalog, out string key)
	{
		if (!json.StartObject()) return false;
		bool hasId = json.DoesKeyExist("id");
		bool hasPrefab = json.DoesKeyExist("prefab");
		string selector;
		string field = "prefab";
		if (hasId) field = "id";
		bool valid = hasId != hasPrefab && json.ReadValue(field, selector) && !selector.IsEmpty()
			&& json.ReadValue("txPowerDbm", m_fTxPowerDbm) && json.ReadValue("txGainDbi", m_fTxGainDbi)
			&& json.ReadValue("rxGainDbi", m_fRxGainDbi) && json.ReadValue("rxNoiseFigureDb", m_fRxNoiseFigureDb)
			&& json.ReadValue("rxSensitivityDbm", m_fRxSensitivityDbm)
			&& RICON_Num.IsFinite(m_fTxPowerDbm) && RICON_Num.IsFinite(m_fTxGainDbi)
			&& RICON_Num.IsFinite(m_fRxGainDbi) && RICON_Num.IsFinite(m_fRxNoiseFigureDb) && m_fRxNoiseFigureDb >= 0
			&& RICON_Num.IsFinite(m_fRxSensitivityDbm);
		key = field + ":" + selector;
		if (valid && json.DoesKeyExist("modules"))
		{
			m_PortableModules = new RICON_PortableModuleOptions();
			if (!m_PortableModules.Read(json, catalog)) return false;
		}
		if (valid && json.DoesKeyExist("channelMemory"))
		{
			m_ChannelMemoryOptions = new RICON_RadioChannelMemoryOptions();
			if (!m_ChannelMemoryOptions.Read(json)) return false;
		}
		return json.EndObject() && valid;
	}
}

class RICON_GameRadioEquipment
{
	static const string HARDWARE_PATH = "$profile:ricon-radio-hardware.json";

	static bool ReadHardwareProfiles(out map<string, ref RICON_GameRadioHardwareSettings> profiles)
	{
		profiles = null;
		if (!FileIO.FileExists(HARDWARE_PATH)) return true;
		JsonLoadContext json = new JsonLoadContext();
		ref map<string, ref RICON_PortableModuleDefinition> catalog;
		if (!RICON_PortableModuleDefinition.ReadCatalog(catalog)) return false;
		return json.LoadFromFile(HARDWARE_PATH) && ParseHardwareProfiles(json, catalog, profiles);
	}

	static bool ParseHardwareProfiles(JsonLoadContext json, map<string, ref RICON_PortableModuleDefinition> catalog,
		out map<string, ref RICON_GameRadioHardwareSettings> profiles)
	{
		profiles = null;
		int schema, count;
		if (!json || !json.ReadValue("schema", schema) || schema != 1 || json.DoesKeyExist("moduleCatalog")) return false;
		if (!json.StartArray("radios", count) || count < 0) return false;
		map<string, ref RICON_GameRadioHardwareSettings> candidate = new map<string, ref RICON_GameRadioHardwareSettings>();
		for (int index = 0; index < count; index++)
		{
			RICON_GameRadioHardwareSettings hardware = new RICON_GameRadioHardwareSettings();
			string key;
			if (!hardware.Read(json, catalog, key) || candidate.Contains(key)) return false;
			candidate.Insert(key, hardware);
		}
		if (!json.EndArray()) return false;
		profiles = candidate;
		foreach (string key, RICON_GameRadioHardwareSettings hardware : candidate)
			PrintFormat("[RICON_RADIO_HARDWARE] entry=%1 txDbm=%2", key, hardware.m_fTxPowerDbm);
		return true;
	}

	static RICON_GameRadioHardwareSettings ReadOverride(BaseRadioComponent radio, map<string, ref RICON_GameRadioHardwareSettings> profiles)
	{
		if (!radio || !profiles) return null;
		IEntity owner = radio.GetOwner();
		if (!owner || owner.IsDeleted()) return null;
		RICON_GameRadioHardwareSettings instance = profiles.Get("id:" + owner.GetName());
		if (instance) return instance;
		EntityPrefabData data = owner.GetPrefabData();
		if (!data) return null;
		return profiles.Get("prefab:" + data.GetPrefabName());
	}

	static BaseRadioComponent ReadNativeRadio(IEntity owner)
	{
		if (!owner || owner.IsDeleted()) return null;
		return BaseRadioComponent.Cast(owner.FindComponent(BaseRadioComponent));
	}

	//! Единая проверка доступа к физической станции для действий и серверного API.
	static bool CanOperateChannelMemory(IEntity operatorEntity, BaseRadioComponent radio)
	{
		if (!radio || !operatorEntity || operatorEntity.IsDeleted() || !ChimeraCharacter.Cast(operatorEntity)) return false;
		IEntity owner = radio.GetOwner();
		if (ReadNativeRadio(owner) != radio || operatorEntity.GetWorld() != owner.GetWorld()) return false;
		RICON_EGameRadioEquipment equipment = ReadType(radio);
		if (equipment == RICON_EGameRadioEquipment.VEHICLE)
		{
			BaseCompartmentSlot seat;
			return ReadVehicleCrewRadio(operatorEntity, seat) == radio && vector.Distance(operatorEntity.GetOrigin(), owner.GetOrigin()) <= 8.0;
		}
		if (equipment != RICON_EGameRadioEquipment.POCKET && equipment != RICON_EGameRadioEquipment.MANPACK) return false;
		SCR_InventoryStorageManagerComponent inventory = SCR_InventoryStorageManagerComponent.Cast(
			operatorEntity.FindComponent(SCR_InventoryStorageManagerComponent));
		return inventory && inventory.GetOwner() == operatorEntity && inventory.Contains(owner);
	}

	//! Общая проекция установленного оборудования для штатного и пакетного RF-профиля.
	static bool ApplyMountedRadioProfile(BaseRadioComponent radio, int index, RICON_RadioRfProfile profile, bool requirePacketAntenna = false)
	{
		if (!radio || !profile) return false;
		IEntity owner = radio.GetOwner();
		if (!owner || owner.IsDeleted()) return false;
		RICON_RadioRackComponent rack = RICON_RadioRackComponent.Cast(owner.FindComponent(RICON_RadioRackComponent));
		if (rack && !rack.ApplyRadioProfile(RICON_RadioRackComponent.Ordinal(radio, index), profile)) return false;
		RICON_GameRadioEquipmentComponent equipment = RICON_GameRadioEquipmentComponent.Cast(owner.FindComponent(RICON_GameRadioEquipmentComponent));
		if (equipment)
		{
			if (requirePacketAntenna && !equipment.PortablePacketAntennaReady(profile.m_fFrequencyMHz, profile.m_fRxBandwidthHz)) return false;
			RICON_RfAmplifierConfig amplifier = equipment.ReadAmplifierConfig();
			if (amplifier && !ApplyAmplifier(profile, amplifier) && requirePacketAntenna) return false;
			equipment.ApplyPortableAntenna(profile);
		}
		IEntity holder = owner;
		int depth = 0;
		while (holder && holder.GetParent() && depth < 4)
		{
			holder = holder.GetParent();
			depth++;
		}
		if (ChimeraCharacter.Cast(holder))
		{
			ECharacterStance stance = RICON_AntennaMismatchAndPosture.ReadCharacterStance(holder);
			float penalty = RICON_AntennaMismatchAndPosture.StancePenaltyDb(stance);
			if (penalty > 0.0)
			{
				profile.m_fTxGainDbi -= penalty * 0.5;
				profile.m_fRxGainDbi -= penalty * 0.5;
			}
		}
		return true;
	}

	static RICON_EGameRadioEquipment ReadType(BaseRadioComponent radio)
	{
		if (!radio) return 0;
		IEntity owner = radio.GetOwner();
		if (ReadNativeRadio(owner) != radio) return 0;
		RICON_GameRadioEquipmentComponent authored = RICON_GameRadioEquipmentComponent.Cast(owner.FindComponent(RICON_GameRadioEquipmentComponent));
		if (authored) return authored.ReadEquipment();
		EntityPrefabData prefab = owner.GetPrefabData();
		if (prefab)
		{
			ResourceName name = prefab.GetPrefabName();
			if (name == "{9B6B61BB3FE3DFB0}Prefabs/Items/Equipment/Radios/Radio_ANPRC77.et"
				|| name == "{54C68E438DD34265}Prefabs/Items/Equipment/Radios/Radio_R107M.et") return RICON_EGameRadioEquipment.MANPACK;
		}
		return RICON_EGameRadioEquipment.POCKET;
	}

	static BaseRadioComponent ReadDriverRadio(IEntity character, out BaseCompartmentSlot seat)
	{
		seat = null;
		if (!character || character.IsDeleted()) return null;
		CompartmentAccessComponent access = CompartmentAccessComponent.Cast(character.FindComponent(CompartmentAccessComponent));
		if (!access) return null;
		BaseCompartmentSlot occupied = access.GetCompartment();
		if (!PilotCompartmentSlot.Cast(occupied) || occupied.GetOccupant() != character) return null;
		IEntity vehicle = occupied.GetVehicle();
		if (!vehicle || vehicle.IsDeleted() || vehicle.GetWorld() != character.GetWorld()) return null;
		BaseVehicleControllerComponent controller = BaseVehicleControllerComponent.Cast(vehicle.FindComponent(BaseVehicleControllerComponent));
		if (!controller) return null;
		PilotCompartmentSlot designated = controller.GetPilotCompartmentSlot();
		if (designated && designated != occupied) return null;
		BaseRadioComponent radio = ReadNativeRadio(vehicle);
		if (ReadType(radio) != RICON_EGameRadioEquipment.VEHICLE || RadioSlotIndex(radio, 0) < 0) return null;
		seat = occupied;
		return radio;
	}

	//! Расширение Ф-07: доступ к бортовым радиостанциям и КШМ для всех членов экипажа и операторов, а не только мехвода.
	static BaseRadioComponent ReadVehicleCrewRadio(IEntity character, out BaseCompartmentSlot seat, bool allowAllCrew = true)
	{
		if (!allowAllCrew) return ReadDriverRadio(character, seat);
		seat = null;
		if (!character || character.IsDeleted()) return null;
		CompartmentAccessComponent access = CompartmentAccessComponent.Cast(character.FindComponent(CompartmentAccessComponent));
		if (!access) return null;
		BaseCompartmentSlot occupied = access.GetCompartment();
		if (!occupied || occupied.GetOccupant() != character) return null;
		IEntity vehicle = occupied.GetVehicle();
		if (!vehicle || vehicle.IsDeleted() || vehicle.GetWorld() != character.GetWorld()) return null;
		BaseRadioComponent radio = ReadNativeRadio(vehicle);
		if (ReadType(radio) != RICON_EGameRadioEquipment.VEHICLE || RadioSlotIndex(radio, 0) < 0) return null;
		seat = occupied;
		return radio;
	}

	//! Проверка подключения бойца к СПУ техники (внутри) или к внешнему телефонному аппарату на броне (снаружи, Ф-07).
	static RICON_EVehicleIntercomAccess CheckVehicleIntercom(IEntity character, IEntity vehicle,
		float maxArmorPhoneDistM = 3.5, bool forcePhoneEnabled = false)
	{
		if (!character || character.IsDeleted() || !vehicle || vehicle.IsDeleted()
			|| character.GetWorld() != vehicle.GetWorld())
			return RICON_EVehicleIntercomAccess.NONE;

		CompartmentAccessComponent access = CompartmentAccessComponent.Cast(character.FindComponent(CompartmentAccessComponent));
		if (access)
		{
			BaseCompartmentSlot seat = access.GetCompartment();
			if (seat && seat.GetOccupant() == character && seat.GetVehicle() == vehicle)
				return RICON_EVehicleIntercomAccess.CREW_INTERCOM;
		}

		if (!RICON_Num.IsFinite(maxArmorPhoneDistM) || maxArmorPhoneDistM <= 0.0)
			return RICON_EVehicleIntercomAccess.NONE;

		bool hasPhone = forcePhoneEnabled;
		if (!hasPhone)
		{
			RICON_GameRadioEquipmentComponent eq = RICON_GameRadioEquipmentComponent.Cast(vehicle.FindComponent(RICON_GameRadioEquipmentComponent));
			if (eq && eq.HasExternalArmorPhone()) hasPhone = true;
		}
		if (!hasPhone) return RICON_EVehicleIntercomAccess.NONE;

		if (vector.Distance(character.GetOrigin(), vehicle.GetOrigin()) <= maxArmorPhoneDistM)
			return RICON_EVehicleIntercomAccess.EXTERNAL_ARMOR_PHONE;
		return RICON_EVehicleIntercomAccess.NONE;
	}

	//! Проводное соединение СПУ / бронетелефона нечувствительно к радиопомехам и РЭБ.
	static bool CanUseVehicleIntercomLink(RICON_EVehicleIntercomAccess a, RICON_EVehicleIntercomAccess b)
	{
		return a != RICON_EVehicleIntercomAccess.NONE && b != RICON_EVehicleIntercomAccess.NONE;
	}

	//! Применение ВЧ-бустера мощности (25–50 Вт) и мачтового МШУ/LNA по каскадной формуле Фрииса (Ф-07).
	static bool ApplyAmplifier(RICON_RadioRfProfile profile, RICON_RfAmplifierConfig amp)
	{
		if (!profile || !amp) return false;

		if (amp.m_bHasPowerBooster)
		{
			if (!RICON_Num.IsFinite(amp.m_fBoosterOutputWatts) || amp.m_fBoosterOutputWatts < 1.0 || amp.m_fBoosterOutputWatts > 200.0)
				return false;
			float boosterDbm = 10.0 * Math.Log10(amp.m_fBoosterOutputWatts * 1000.0);
			profile.m_fTxPowerDbm = Math.Max(profile.m_fTxPowerDbm, boosterDbm);
		}

		if (amp.m_bHasMastLna)
		{
			if (!RICON_Num.IsFinite(amp.m_fLnaGainDb) || amp.m_fLnaGainDb < 0.0 || amp.m_fLnaGainDb > 30.0
				|| !RICON_Num.IsFinite(amp.m_fLnaNoiseFigureDb) || amp.m_fLnaNoiseFigureDb < 0.2 || amp.m_fLnaNoiseFigureDb > 15.0
				|| !RICON_Num.IsFinite(amp.m_fFeederLossDb) || amp.m_fFeederLossDb < 0.0 || amp.m_fFeederLossDb > 20.0)
				return false;

			float oldNfDb = profile.m_fRxNoiseFigureDb;
			float fLna = Math.Pow(10.0, amp.m_fLnaNoiseFigureDb * 0.1);
			float gLna = Math.Pow(10.0, amp.m_fLnaGainDb * 0.1);
			float fFeeder = Math.Pow(10.0, amp.m_fFeederLossDb * 0.1);
			float fRx = Math.Pow(10.0, oldNfDb * 0.1);
			// Формула Фрииса: F_tot = F_lna + (F_feeder * F_rx - 1) / G_lna
			float fTotal = Math.Max(1.01, fLna + (fFeeder * fRx - 1.0) / Math.Max(1.0, gLna));
			float newNfDb = 10.0 * Math.Log10(fTotal);

			profile.m_fRxNoiseFigureDb = Math.Max(0.2, newNfDb);
			float netGain = Math.Max(0.0, amp.m_fLnaGainDb - amp.m_fFeederLossDb);
			profile.m_fRxGainDbi += netGain;
			if (profile.m_bHasRxSensitivity)
			{
				float nfImprovement = Math.Max(0.0, oldNfDb - profile.m_fRxNoiseFigureDb);
				profile.m_fRxSensitivityDbm -= nfImprovement;
			}
		}
		return RICON_RadioQueryBuilder.IsValidProfile(profile);
	}

	static int RadioSlotIndex(BaseRadioComponent radio, int ordinal)
	{
		if (!radio || ordinal < 0) return -1;
		for (int index = 0; index < radio.TransceiversCount(); index++)
		{
			if (!RadioTransceiver.Cast(radio.GetTransceiver(index))) continue;
			if (ordinal == 0) return index;
			ordinal--;
		}
		return -1;
	}

	//! Scenario assumptions for the hardware only. The channel owns frequency and bandwidth.
	static bool ApplyHardware(RICON_EGameRadioEquipment equipment, RICON_RadioRfProfile profile, RICON_GameRadioHardwareSettings hardware = null)
	{
		if (!profile) return false;
		switch (equipment)
		{
			case RICON_EGameRadioEquipment.POCKET:
				profile.m_sProfileId = "demo_pocket_v1";
				profile.m_fTxPowerDbm = 30; profile.m_fTxGainDbi = -3; profile.m_fRxGainDbi = -3;
				profile.m_fRxNoiseFigureDb = 8; profile.m_fRxSensitivityDbm = -105;
				break;
			case RICON_EGameRadioEquipment.MANPACK:
				profile.m_sProfileId = "demo_manpack_v1";
				profile.m_fTxPowerDbm = 37; profile.m_fTxGainDbi = 0; profile.m_fRxGainDbi = 0;
				profile.m_fRxNoiseFigureDb = 6; profile.m_fRxSensitivityDbm = -112;
				break;
			case RICON_EGameRadioEquipment.VEHICLE:
				profile.m_sProfileId = "demo_vehicle_v1";
				profile.m_fTxPowerDbm = 43; profile.m_fTxGainDbi = 2; profile.m_fRxGainDbi = 2;
				profile.m_fRxNoiseFigureDb = 5; profile.m_fRxSensitivityDbm = -115;
				break;
			default: return false;
		}
		if (hardware)
		{
			profile.m_fTxPowerDbm = hardware.m_fTxPowerDbm;
			profile.m_fTxGainDbi = hardware.m_fTxGainDbi;
			profile.m_fRxGainDbi = hardware.m_fRxGainDbi;
			profile.m_fRxNoiseFigureDb = hardware.m_fRxNoiseFigureDb;
			profile.m_fRxSensitivityDbm = hardware.m_fRxSensitivityDbm;
		}
		profile.m_sProvenance = RICON_RadioRfProfile.PROVENANCE_ASSUMED;
		profile.m_bHasRxSensitivity = true;
		profile.m_bHasRequiredSinr = false;
		profile.m_fRequiredSinrDb = 0;
		return RICON_RadioQueryBuilder.IsValidProfile(profile);
	}
}
