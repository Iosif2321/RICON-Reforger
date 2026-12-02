//! Игровая интеграция Mesh/MANET (Ф-12..Ф-14), РЭР/пеленгации (Ф-11), РЭБ (Ф-09),
//! ретрансляторов (Ф-08), проводного телеграфа (Ф-15..Ф-16) и бронетелефона СПУ (Ф-07) через SCR_ScriptedUserAction.

//! Общий помощник оповещения оператора и безопасного получения живого оценщика мира.
class RICON_GameplayWorldBridge
{
	protected static ref RICON_PropagationPathCache s_FallbackCache;
	protected static BaseWorld s_FallbackWorld;
	protected static ref RICON_CompositePropagationModel s_FallbackComposite;
	protected static ref RICON_MultiBandPropagationModel s_FallbackMultiBand;
	protected static ref RICON_WirelessLinkEvaluator s_FallbackEval;

	static vector ResolveAntennaTipPos(IEntity ent, float minHeightM = 1.5)
	{
		if (!ent || ent.IsDeleted()) return Vector(0, 0, 0);
		vector origin = ent.GetOrigin();
		vector bMin, bMax;
		ent.GetWorldBounds(bMin, bMax);
		float tipY = origin[1] + minHeightM;
		if (RICON_Num.IsFiniteVector(bMax) && bMax[1] + 0.35 > tipY) tipY = bMax[1] + 0.35;
		return Vector(origin[0], tipY, origin[2]);
	}

	static RICON_LinkEvaluator ResolveWorldEvaluator(BaseWorld world, out string outModelId, out RICON_CompositePropagationModel outComposite, out string outBandId)
	{
		outComposite = null;
		outBandId = "band_uhf";
		RICON_GameRadioManagerComponent mgr = RICON_GameRadioManagerComponent.FindGmManager();
		if (!mgr) mgr = RICON_GameRadioManagerComponent.Cast(RICON_CommsManagerComponent.GetInstance());
		if (mgr)
		{
			RICON_LinkEvaluator mgrEval = mgr.GetLiveWorldEvaluator(outModelId);
			if (mgrEval)
			{
				outBandId = mgr.GetLiveWorldBandId();
				outComposite = mgr.GetLiveCompositeModel();
				return mgrEval;
			}
		}

		if (!world)
		{
			outModelId = RICON_FreeSpaceModel.MODEL_ID;
			return null;
		}

		if (!s_FallbackEval || !s_FallbackComposite || !s_FallbackMultiBand || s_FallbackWorld != world)
		{
			if (!s_FallbackCache) s_FallbackCache = new RICON_PropagationPathCache();
			RICON_WorldProfileProvider terrProv = new RICON_WorldProfileProvider(new RICON_BaseWorldHeightSource(world));
			RICON_BaseWorldObstacleRayTraceSource raySrc = new RICON_BaseWorldObstacleRayTraceSource(world);
			s_FallbackComposite = new RICON_CompositePropagationModel(
				RICON_CompositePropagationModel.CreateDefaultTerrainConfig(), terrProv, raySrc, null, s_FallbackCache);
			RICON_WeatherSnapshot w = RICON_WeatherSnapshot.ReadFromWorld(world, Vector(0, 0, 0));
			s_FallbackMultiBand = new RICON_MultiBandPropagationModel(new RICON_HfIonosphereModel(w.m_bIsNight), s_FallbackComposite, w);
			s_FallbackEval = new RICON_WirelessLinkEvaluator(
				"band_uhf", s_FallbackMultiBand, new RICON_NoiseModel(), new RICON_LinearTestIntelligibility(-15, 15, 0.8, 0.5));
			s_FallbackWorld = world;
		}
		outBandId = "band_uhf";
		outComposite = s_FallbackComposite;
		outModelId = RICON_MultiBandPropagationModel.MODEL_ID;
		return s_FallbackEval;
	}

	static RICON_LinkEvaluator ResolveWorldEvaluator(BaseWorld world, out string outModelId, out RICON_CompositePropagationModel outComposite)
	{
		string ignoredBandId;
		return ResolveWorldEvaluator(world, outModelId, outComposite, ignoredBandId);
	}

	static void NotifyOperator(IEntity user, string title, string message)
	{
		PrintFormat("[RICON_ACTION] %1 | %2", title, message);
		if (!SCR_HintManagerComponent.GetInstance()) return;
		IEntity localEnt = SCR_PlayerController.GetLocalControlledEntity();
		if (!user || !localEnt || localEnt == user || RplSession.Mode() == RplMode.None)
			SCR_HintManagerComponent.ShowCustomHint(message, title, 4.0);
	}
}

class RICON_MeshNodeComponentClass : ScriptComponentClass {}

//! Живой компонент узла тактической Mesh-сети (маяк / ретранслятор / техника / носимая рация) (Ф-12..Ф-14).
class RICON_MeshNodeComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.EditBox, "Уникальный ID узла Mesh (0 = автовыдача)")]
	protected int m_iNodeId;
	[Attribute("mesh_alpha", UIWidgets.EditBox, "Идентификатор сети MeshNetID")]
	protected string m_sMeshNetId;
	[Attribute("2", UIWidgets.ComboBox, "Тип узла (0=Handheld, 1=Vehicle, 2=DroppableBeacon)", enums: ParamEnumArray.FromEnum(RICON_EMeshNodeKind))]
	protected RICON_EMeshNodeKind m_eNodeKind;
	[Attribute("1350", UIWidgets.EditBox, "Рабочая частота Mesh, МГц")]
	protected float m_fFrequencyMHz;
	[Attribute("28", UIWidgets.EditBox, "Мощность передатчика Mesh, дБм")]
	protected float m_fTxPowerDbm;
	[Attribute("0", UIWidgets.EditBox, "ID пира для гибридной магистрали (0 = нет)")]
	protected int m_iBackbonePeerId;
	[Attribute("2", UIWidgets.ComboBox, "Тип магистрали при m_iBackbonePeerId > 0", enums: ParamEnumArray.FromEnum(RICON_EMeshBackboneKind))]
	protected RICON_EMeshBackboneKind m_eBackboneKind;
	[Attribute("1", UIWidgets.CheckBox, "Включён при появлении в мире")]
	protected bool m_bStartPowered;
	[Attribute("0", UIWidgets.CheckBox, "Разрешить транзит пакетных данных через этот узел Mesh")]
	protected bool m_bMeshForwarding;
	[Attribute("1", UIWidgets.CheckBox, "У узла есть собственный пакетный радиотракт")]
	protected bool m_bHasPacketRadio;
	[Attribute("0", UIWidgets.CheckBox, "Питание Mesh от штатной радиостанции носителя")]
	protected bool m_bFollowNativePower;
	[Attribute("-1", UIWidgets.EditBox, "Номер штатного радиотракта для пакетов Mesh, -1 = отдельный сценарный тракт")]
	protected int m_iNativePacketRadioOrdinal;
	[Attribute("25000", UIWidgets.EditBox, "Сценарная полоса штатного радиотракта Mesh, Гц")]
	protected float m_fNativePacketRadioWidthHz = 25000;
	protected BaseRadioComponent m_MeshPowerSource;

	[RplProp()]
	protected bool m_bPowered;
	[RplProp()]
	protected float m_fBatteryPct = 100.0;
	[RplProp()]
	protected int m_iLastClusterCount = 1;
	[RplProp()]
	protected int m_iLastReachablePeers;

	protected bool m_bDeleted;
	protected float m_fMeshReachM;
	protected int m_iMeshObservationRevision = 1;

	protected static ref array<RICON_MeshNodeComponent> s_aLiveNodes = {};
	protected static int s_iAutoNodeSeq = 900;
	protected static ref RICON_MeshRouter s_SharedRouter = new RICON_MeshRouter();

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (m_iNodeId <= 0)
		{
			s_iAutoNodeSeq++;
			m_iNodeId = s_iAutoNodeSeq;
		}
		if (m_sMeshNetId.IsEmpty()) m_sMeshNetId = "mesh_alpha";
		if (m_fFrequencyMHz <= 0.0) m_fFrequencyMHz = 1350.0;
		if (!RICON_Num.IsFinite(m_fTxPowerDbm)) m_fTxPowerDbm = 28.0;
		if (m_bStartPowered && RICON_CommsManagerComponent.IsAuthority())
			m_bPowered = true;
		if (s_aLiveNodes.Find(this) < 0)
			s_aLiveNodes.Insert(this);
		if (m_bFollowNativePower || m_iNativePacketRadioOrdinal != -1)
		{
			m_MeshPowerSource = RICON_GameRadioEquipment.ReadNativeRadio(owner);
			if (m_MeshPowerSource)
			{
				if (m_MeshPowerSource.m_OnPowerChanged) m_MeshPowerSource.m_OnPowerChanged.Insert(OnMeshSourcePower);
				if (m_iNativePacketRadioOrdinal != -1 && m_MeshPowerSource.m_OnTansceiverFrequencyChangedInvoker)
					m_MeshPowerSource.m_OnTansceiverFrequencyChangedInvoker.Insert(OnMeshSourceFrequency);
			}
		}
		RICON_GameMeshManager.NotifyNodeChanged(owner);
	}

	override void OnDelete(IEntity owner)
	{
		m_bDeleted = true;
		if (m_MeshPowerSource)
		{
			if (m_MeshPowerSource.m_OnPowerChanged) m_MeshPowerSource.m_OnPowerChanged.Remove(OnMeshSourcePower);
			if (m_iNativePacketRadioOrdinal != -1 && m_MeshPowerSource.m_OnTansceiverFrequencyChangedInvoker)
				m_MeshPowerSource.m_OnTansceiverFrequencyChangedInvoker.Remove(OnMeshSourceFrequency);
		}
		s_aLiveNodes.RemoveItem(this);
		RICON_GameMeshManager.NotifyNodeChanged(owner);
		super.OnDelete(owner);
	}

	int ReadNodeId() { return m_iNodeId; }
	string ReadMeshNetId() { return m_sMeshNetId; }
	float ReadFrequencyMHz() { return m_fFrequencyMHz; }
	float ReadTxPowerDbm() { return m_fTxPowerDbm; }
	bool IsPowered() { return m_bPowered && !m_bDeleted && m_fBatteryPct > 0.0 && (!m_bFollowNativePower || (m_MeshPowerSource && m_MeshPowerSource.IsPowered())); }

	protected void OnMeshSourcePower(bool powered)
	{
		if (m_bDeleted || !Replication.IsServer()) return;
		if (m_bFollowNativePower && m_iMeshObservationRevision < int.MAX) MeshConfigurationChanged();
		else RICON_GameMeshManager.NotifyNodeChanged(GetOwner());
	}

	protected void OnMeshSourceFrequency(BaseTransceiver changed, int previousKHz, int currentKHz)
	{
		if (m_bDeleted || !Replication.IsServer()) return;
		int index = RICON_GameRadioEquipment.RadioSlotIndex(m_MeshPowerSource, m_iNativePacketRadioOrdinal);
		if (index >= 0 && m_MeshPowerSource.GetTransceiver(index) == changed) RICON_GameMeshManager.NotifyNodeChanged(GetOwner());
	}
	float ReadBatteryPct() { return m_fBatteryPct; }
	int ReadLastClusterCount() { return m_iLastClusterCount; }
	int ReadLastReachablePeers() { return m_iLastReachablePeers; }
	int ReadMeshObservationRevision() { return m_iMeshObservationRevision; }

	bool SetServerMeshForwarding(bool enabled)
	{
		if (!RICON_CommsManagerComponent.IsAuthority() || m_bDeleted || m_iMeshObservationRevision == int.MAX) return false;
		if (m_bMeshForwarding == enabled) return true;
		m_bMeshForwarding = enabled;
		MeshConfigurationChanged();
		return true;
	}

	bool SetServerMeshTuning(string network, float frequencyMHz, float configuredReachM)
	{
		if (!RICON_CommsManagerComponent.IsAuthority() || m_bDeleted || m_iMeshObservationRevision == int.MAX || network.IsEmpty()
			|| !RICON_Num.IsFinite(frequencyMHz) || frequencyMHz <= 0 || !RICON_Num.IsFinite(configuredReachM) || configuredReachM < 0)
			return false;
		if (network == m_sMeshNetId && frequencyMHz == m_fFrequencyMHz && configuredReachM == m_fMeshReachM) return true;
		m_sMeshNetId = network;
		m_fFrequencyMHz = frequencyMHz;
		m_fMeshReachM = configuredReachM;
		MeshConfigurationChanged();
		return true;
	}

	bool TogglePower()
	{
		if (!RICON_CommsManagerComponent.IsAuthority() || m_bDeleted || m_iMeshObservationRevision == int.MAX) return false;
		m_bPowered = !m_bPowered;
		Replication.BumpMe();
		MeshConfigurationChanged();
		return true;
	}

	void ApplyBatteryStep(float pct)
	{
		bool poweredBefore = IsPowered();
		if (m_iMeshObservationRevision == int.MAX) return;
		m_fBatteryPct = pct;
		Replication.BumpMe();
		if (poweredBefore != IsPowered()) MeshConfigurationChanged();
	}

	protected void MeshConfigurationChanged()
	{
		m_iMeshObservationRevision++;
		RICON_GameMeshManager.NotifyNodeChanged(GetOwner());
	}

	RICON_MeshNode ToPureNode()
	{
		IEntity owner = GetOwner();
		if (!owner || owner.IsDeleted()) return null;
		RICON_MeshNode node = new RICON_MeshNode(m_iNodeId, m_sMeshNetId, m_eNodeKind, RICON_GameplayWorldBridge.ResolveAntennaTipPos(owner, 1.0));
		node.m_fFrequencyMHz = m_fFrequencyMHz;
		node.m_bHasPacketRadio = m_bHasPacketRadio;
		node.m_fBandwidthHz = 5000000.0;
		node.m_fTxPowerDbm = m_fTxPowerDbm;
		node.m_fRxSensDbm = -95.0;
		node.m_bPowered = IsPowered();
		node.m_bCanForward = m_bMeshForwarding;
		node.m_fBatteryPct = m_fBatteryPct;
		node.m_fMaxRadioReachM = m_fMeshReachM;
		if (m_bHasPacketRadio && m_iNativePacketRadioOrdinal != -1) ObserveNativePacketRadio(owner, node);
		return node;
	}

	protected void ObserveNativePacketRadio(IEntity owner, RICON_MeshNode node)
	{
		// Нативный слот питает только радиоплечо. Проводная часть следует питанию самого узла.
		node.m_bHasPacketRadio = false;
		node.m_fFrequencyMHz = 0;
		BaseRadioComponent radio = RICON_GameRadioEquipment.ReadNativeRadio(owner);
		int index = RICON_GameRadioEquipment.RadioSlotIndex(radio, m_iNativePacketRadioOrdinal);
		if (index < 0) return;
		BaseTransceiver transceiver = radio.GetTransceiver(index);
		int frequencyKHz = transceiver.GetFrequency();
		if (frequencyKHz <= 0) return;
		node.m_fFrequencyMHz = frequencyKHz * 0.001;
		node.m_fBandwidthHz = m_fNativePacketRadioWidthHz;
		if (!radio.IsPowered() || !RICON_Num.IsFinite(m_fNativePacketRadioWidthHz) || m_fNativePacketRadioWidthHz <= 0) return;
		RICON_RadioRfProfile profile = new RICON_RadioRfProfile();
		profile.m_iDeviceId = node.m_iNodeId; profile.m_iTransceiverIndex = index;
		profile.m_iExpectedTuningValue = frequencyKHz; profile.m_fFrequencyMHz = node.m_fFrequencyMHz;
		profile.m_fRxBandwidthHz = m_fNativePacketRadioWidthHz;
		RICON_GameRadioManagerComponent manager = RICON_GameRadioManagerComponent.Cast(RICON_CommsManagerComponent.GetInstance());
		RICON_GameRadioHardwareSettings hardware;
		if (manager) hardware = manager.ReadObservedPacketHardware(radio);
		if (!RICON_GameRadioEquipment.ApplyHardware(RICON_GameRadioEquipment.ReadType(radio), profile, hardware)
			|| !RICON_GameRadioEquipment.ApplyMountedRadioProfile(radio, index, profile, true)
			|| !RICON_RadioQueryBuilder.IsValidProfile(profile)) return;
		node.m_fTxPowerDbm = profile.m_fTxPowerDbm;
		node.m_fRxSensDbm = profile.m_fRxSensitivityDbm;
		node.m_NativePacketRadio = profile;
		node.m_bHasPacketRadio = true;
	}

	static void CollectLiveNodes(BaseWorld world, notnull array<RICON_MeshNodeComponent> outComps)
	{
		outComps.Clear();
		if (!world) return;
		for (int i = s_aLiveNodes.Count() - 1; i >= 0; i--)
		{
			RICON_MeshNodeComponent comp = s_aLiveNodes[i];
			if (!comp || comp.m_bDeleted || !comp.GetOwner() || comp.GetOwner().IsDeleted())
			{
				s_aLiveNodes.Remove(i);
				continue;
			}
			if (comp.GetOwner().GetWorld() == world)
				outComps.Insert(comp);
		}
	}

	static bool RebuildWorldMesh(BaseWorld world, out int outClusters, out int outEdges)
	{
		outClusters = 0;
		outEdges = 0;
		if (!world) return false;

		array<RICON_MeshNodeComponent> comps = {};
		CollectLiveNodes(world, comps);
		if (comps.IsEmpty()) return false;

		array<ref RICON_MeshNode> nodes = {};
		array<ref RICON_MeshBackboneLink> bbs = {};
		map<int, RICON_MeshNodeComponent> compById = new map<int, RICON_MeshNodeComponent>();

		foreach (RICON_MeshNodeComponent comp : comps)
		{
			RICON_MeshNode node = comp.ToPureNode();
			if (!node) continue;
			nodes.Insert(node);
			compById.Set(comp.m_iNodeId, comp);
			if (comp.m_iBackbonePeerId > 0 && comp.m_iBackbonePeerId != comp.m_iNodeId)
				bbs.Insert(RICON_MeshBackboneLink.Create(comp.m_iNodeId, comp.m_iBackbonePeerId, comp.m_eBackboneKind));
		}

		string modelId, bandId;
		RICON_CompositePropagationModel dummyComp;
		RICON_LinkEvaluator eval = RICON_GameplayWorldBridge.ResolveWorldEvaluator(world, modelId, dummyComp, bandId);
		if (!eval || !s_SharedRouter.RebuildTopology(nodes, bbs, eval, bandId, modelId))
			return false;

		array<ref RICON_MeshRoute> activeRoutes = {};
		foreach (RICON_MeshNodeComponent cA : comps)
		{
			int peers = 0;
			foreach (RICON_MeshNodeComponent cB : comps)
			{
				if (cA == cB || cA.m_sMeshNetId != cB.m_sMeshNetId) continue;
				RICON_MeshRoute r = s_SharedRouter.FindRoute(cA.m_iNodeId, cB.m_iNodeId);
				if (r && r.m_bFound)
				{
					peers++;
					activeRoutes.Insert(r);
					if (r.m_iHopCount == 1) outEdges++;
				}
			}
			cA.m_iLastReachablePeers = peers;
			cA.m_iLastClusterCount = s_SharedRouter.CountClusters(cA.m_sMeshNetId);
		}
		if (!comps.IsEmpty())
			outClusters = comps[0].m_iLastClusterCount;

		if (RICON_CommsManagerComponent.IsAuthority())
		{
			RICON_MeshRouter.StepBattery(nodes, activeRoutes, 1.0);
			foreach (RICON_MeshNode updated : nodes)
			{
				RICON_MeshNodeComponent target = compById.Get(updated.m_iNodeId);
				if (target)
					target.ApplyBatteryStep(updated.m_fBatteryPct);
			}
		}
		return true;
	}

	string GetStatusSummary()
	{
		return string.Format("Узел №%1 [%2] | вкл=%3 | АКБ=%4%% | пиров=%5 | кластеров=%6",
			m_iNodeId, m_sMeshNetId, m_bPowered, m_fBatteryPct.ToString(-1, 1), m_iLastReachablePeers, m_iLastClusterCount);
	}
}

class RICON_SpectrumDfComponentClass : ScriptComponentClass {}

//! Полевой комплекс радиоразведки, спектроанализа и пеленгации (Ф-11).
class RICON_SpectrumDfComponent : ScriptComponent
{
	[Attribute("1.5", UIWidgets.EditBox, "Нижняя граница сканера, МГц")]
	protected float m_fMinFreqMHz;
	[Attribute("6000", UIWidgets.EditBox, "Верхняя граница сканера, МГц")]
	protected float m_fMaxFreqMHz;
	[Attribute("-115", UIWidgets.EditBox, "Порог чувствительности пеленгатора, дБм")]
	protected float m_fDetectionFloorDbm;
	[Attribute("3", UIWidgets.EditBox, "Усиление направленной антенны РЭР, дБи")]
	protected float m_fRxGainDbi;

	protected int m_iLastScanCount;
	protected string m_sLastScanSummary;

	int ReadLastScanCount() { return m_iLastScanCount; }
	string ReadLastScanSummary() { return m_sLastScanSummary; }

	array<ref RICON_SpectrumDetection> PerformLiveScan(BaseWorld world)
	{
		array<ref RICON_SpectrumDetection> empty = {};
		IEntity owner = GetOwner();
		if (!world || !owner || owner.IsDeleted()) return empty;

		array<ref RICON_RadioEmitterDescriptor> emitters = {};
		int nextId = 1;
		int nowMs = System.GetTickCount();

		// 1. Активные станции РЭБ
		array<ref RICON_RfNoiseEmitter> jamEmissions = {};
		RICON_JammerComponent.CollectLiveEmissions(world, nowMs, jamEmissions);
		foreach (RICON_RfNoiseEmitter je : jamEmissions)
		{
			if (!je || !je.m_bActive || !je.m_aBands || je.m_aBands.IsEmpty()) continue;
			emitters.Insert(new RICON_RadioEmitterDescriptor(nextId, RICON_EEmissionStandard.EW_JAMMER,
				je.m_vAntennaPos, je.m_aBands[0].m_fFrequencyMHz, je.m_aBands[0].m_fBandwidthHz,
				je.m_fTotalPowerDbm, je.m_fTxGainDbi, true));
			nextId++;
		}

		// 2. Ретрансляторы
		array<RICON_RelayStationComponent> relays = {};
		RICON_RelayStationComponent.CollectLiveRelays(world, relays);
		foreach (RICON_RelayStationComponent rel : relays)
		{
			if (!rel || !rel.GetOwner()) continue;
			emitters.Insert(new RICON_RadioEmitterDescriptor(nextId, RICON_EEmissionStandard.RADIO_HF_VHF_UHF,
				RICON_GameplayWorldBridge.ResolveAntennaTipPos(rel.GetOwner(), 2.0), rel.ReadOutputMHz(), 25000.0, 35.0, 2.0, true));
			nextId++;
		}

		// 3. Активные узлы Mesh
		array<RICON_MeshNodeComponent> meshNodes = {};
		RICON_MeshNodeComponent.CollectLiveNodes(world, meshNodes);
		foreach (RICON_MeshNodeComponent mn : meshNodes)
		{
			if (!mn) continue;
			RICON_MeshNode observation = mn.ToPureNode();
			if (!observation || !observation.IsOperational() || !observation.m_bHasPacketRadio) continue;
			emitters.Insert(new RICON_RadioEmitterDescriptor(nextId, RICON_EEmissionStandard.MESH_MANET,
				observation.m_vPos, observation.m_fFrequencyMHz, observation.m_fBandwidthHz, observation.m_fTxPowerDbm, observation.PacketTxGainDbi(), true));
			nextId++;
		}

		// 4. Включённые носимые радиостанции игроков
		if (GetGame() && GetGame().GetPlayerManager())
		{
			array<int> pids = {};
			GetGame().GetPlayerManager().GetPlayers(pids);
			foreach (int pid : pids)
			{
				IEntity pEnt = GetGame().GetPlayerManager().GetPlayerControlledEntity(pid);
				if (!pEnt || pEnt.IsDeleted()) continue;
				BaseRadioComponent radio = RICON_GameRadioEquipment.ReadNativeRadio(pEnt);
				if (!radio || !radio.IsPowered() || radio.TransceiversCount() <= 0) continue;
				BaseTransceiver tr = radio.GetTransceiver(0);
				if (!tr || tr.GetFrequency() <= 0) continue;
				emitters.Insert(new RICON_RadioEmitterDescriptor(nextId, RICON_EEmissionStandard.RADIO_HF_VHF_UHF,
					pEnt.GetOrigin() + Vector(0, 1.5, 0), tr.GetFrequency() * 0.001, 25000.0, 33.0, 0.0, true));
				nextId++;
			}
		}

		string modelId, bandId;
		RICON_CompositePropagationModel compModel;
		RICON_LinkEvaluator eval = RICON_GameplayWorldBridge.ResolveWorldEvaluator(world, modelId, compModel, bandId);
		if (!eval) return empty;

		vector sensorPos = RICON_GameplayWorldBridge.ResolveAntennaTipPos(owner, 1.8);
		array<ref RICON_SpectrumDetection> dets = RICON_SpectrumAnalyzerAndDf.Scan(
			sensorPos, m_fRxGainDbi, m_fMinFreqMHz, m_fMaxFreqMHz, m_fDetectionFloorDbm,
			eval, bandId, modelId, emitters, compModel, Math.Max(1, nowMs));

		m_iLastScanCount = dets.Count();
		if (dets.IsEmpty())
		{
			m_sLastScanSummary = "Эфир чист (излучения ниже порога обнаружения)";
		}
		else
		{
			string line = string.Format("Обнаружено источников: %1", dets.Count());
			int limit = Math.Min(dets.Count(), 3);
			for (int k = 0; k < limit; k++)
			{
				RICON_SpectrumDetection d = dets[k];
				line += string.Format(" | №%1 %2 МГц %3 dBm азимут=%4°",
					d.m_iEmitterId, d.m_fFrequencyMHz.ToString(-1, 1), d.m_fRxPowerDbm.ToString(-1, 1), Math.Round(d.m_fMeasuredAzimuthDeg));
			}
			m_sLastScanSummary = line;
		}
		return dets;
	}
}

// ============================================================================
// Игровые действия [F] (SCR_ScriptedUserAction)
// ============================================================================

class RICON_JammerToggleAction : SCR_ScriptedUserAction
{
	protected RICON_JammerComponent m_Jammer;

	override void Init(IEntity pOwnerEntity, GenericComponent pManagerComponent)
	{
		super.Init(pOwnerEntity, pManagerComponent);
		if (pOwnerEntity) m_Jammer = RICON_JammerComponent.Cast(pOwnerEntity.FindComponent(RICON_JammerComponent));
	}

	override bool CanBeShownScript(IEntity user) { return m_Jammer != null; }
	override bool CanBePerformedScript(IEntity user) { return m_Jammer != null; }
	override bool HasLocalEffectOnlyScript() { return false; }

	override bool GetActionNameScript(out string outName)
	{
		if (m_Jammer && m_Jammer.IsLiveEnabled()) outName = "РЭБ: Выключить станцию помех";
		else outName = "РЭБ: Включить станцию помех";
		return true;
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (!m_Jammer) return;
		if (RICON_CommsManagerComponent.IsAuthority()) m_Jammer.ToggleLiveEnabled();
		string state = "ВЫКЛ";
		if (m_Jammer.IsLiveEnabled()) state = "ВКЛ";
		RICON_GameplayWorldBridge.NotifyOperator(pUserEntity, "RICON: Станция РЭБ",
			string.Format("Статус: %1 | Частота: %2 МГц | Мощность: %3 дБм",
				state, m_Jammer.GetDefaultFreqMHz(), m_Jammer.GetDefaultPowerDbm()));
	}
}

class RICON_JammerCycleModeAction : SCR_ScriptedUserAction
{
	protected RICON_JammerComponent m_Jammer;

	override void Init(IEntity pOwnerEntity, GenericComponent pManagerComponent)
	{
		super.Init(pOwnerEntity, pManagerComponent);
		if (pOwnerEntity) m_Jammer = RICON_JammerComponent.Cast(pOwnerEntity.FindComponent(RICON_JammerComponent));
	}

	override bool CanBeShownScript(IEntity user) { return m_Jammer != null; }
	override bool CanBePerformedScript(IEntity user) { return m_Jammer != null; }
	override bool HasLocalEffectOnlyScript() { return false; }

	override bool GetActionNameScript(out string outName)
	{
		string modeName = "SPOT";
		if (m_Jammer) modeName = typename.EnumToString(RICON_EJammerMode, m_Jammer.GetLiveMode());
		outName = "РЭБ: Сменить режим [" + modeName + "]";
		return true;
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (!m_Jammer) return;
		RICON_EJammerMode m = m_Jammer.GetLiveMode();
		if (RICON_CommsManagerComponent.IsAuthority()) m = m_Jammer.CycleLiveMode();
		RICON_GameplayWorldBridge.NotifyOperator(pUserEntity, "RICON: Режим РЭБ",
			"Активный режим помех: " + typename.EnumToString(RICON_EJammerMode, m));
	}
}

class RICON_RelayToggleAction : SCR_ScriptedUserAction
{
	protected RICON_RelayStationComponent m_Relay;

	override void Init(IEntity pOwnerEntity, GenericComponent pManagerComponent)
	{
		super.Init(pOwnerEntity, pManagerComponent);
		if (pOwnerEntity) m_Relay = RICON_RelayStationComponent.Cast(pOwnerEntity.FindComponent(RICON_RelayStationComponent));
	}

	override bool CanBeShownScript(IEntity user) { return m_Relay != null; }
	override bool CanBePerformedScript(IEntity user) { return m_Relay != null; }
	override bool HasLocalEffectOnlyScript() { return false; }

	override bool GetActionNameScript(out string outName)
	{
		if (m_Relay && m_Relay.IsGmEnabled()) outName = "Ретранслятор: Выключить";
		else outName = "Ретранслятор: Включить";
		return true;
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (!m_Relay) return;
		if (RICON_CommsManagerComponent.IsAuthority()) m_Relay.ToggleGmEnabled();
		string state = "ВЫКЛ";
		if (m_Relay.IsGmEnabled()) state = "ВКЛ";
		RICON_GameplayWorldBridge.NotifyOperator(pUserEntity, "RICON: Ретранслятор",
			string.Format("Статус: %1 | Вход: %2 МГц | Выход: %3 МГц",
				state, m_Relay.ReadInputMHz(), m_Relay.ReadOutputMHz()));
	}
}

class RICON_RelayCycleModeAction : SCR_ScriptedUserAction
{
	protected RICON_RelayStationComponent m_Relay;

	override void Init(IEntity pOwnerEntity, GenericComponent pManagerComponent)
	{
		super.Init(pOwnerEntity, pManagerComponent);
		if (pOwnerEntity) m_Relay = RICON_RelayStationComponent.Cast(pOwnerEntity.FindComponent(RICON_RelayStationComponent));
	}

	override bool CanBeShownScript(IEntity user) { return m_Relay != null; }
	override bool CanBePerformedScript(IEntity user) { return m_Relay != null; }
	override bool HasLocalEffectOnlyScript() { return false; }

	override bool GetActionNameScript(out string outName)
	{
		string modeName = "DUPLEX";
		if (m_Relay) modeName = typename.EnumToString(RICON_ERelayMode, m_Relay.ReadRelayMode());
		outName = "Ретранслятор: Режим [" + modeName + "]";
		return true;
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (!m_Relay) return;
		RICON_ERelayMode m = m_Relay.ReadRelayMode();
		if (RICON_CommsManagerComponent.IsAuthority()) m = m_Relay.CycleRelayMode();
		RICON_GameplayWorldBridge.NotifyOperator(pUserEntity, "RICON: Режим ретранслятора",
			"Выбран режим: " + typename.EnumToString(RICON_ERelayMode, m));
	}
}

class RICON_MeshTogglePowerAction : SCR_ScriptedUserAction
{
	protected RICON_MeshNodeComponent m_Mesh;

	override void Init(IEntity pOwnerEntity, GenericComponent pManagerComponent)
	{
		super.Init(pOwnerEntity, pManagerComponent);
		if (pOwnerEntity) m_Mesh = RICON_MeshNodeComponent.Cast(pOwnerEntity.FindComponent(RICON_MeshNodeComponent));
	}

	override bool CanBeShownScript(IEntity user) { return m_Mesh != null; }
	override bool CanBePerformedScript(IEntity user) { return m_Mesh != null; }
	override bool HasLocalEffectOnlyScript() { return false; }

	override bool GetActionNameScript(out string outName)
	{
		if (m_Mesh && m_Mesh.IsPowered()) outName = "Mesh-маяк: Выключить питание";
		else outName = "Mesh-маяк: Включить питание";
		return true;
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (!m_Mesh) return;
		if (RICON_CommsManagerComponent.IsAuthority())
		{
			m_Mesh.TogglePower();
			int cl, ed;
			if (pOwnerEntity && pOwnerEntity.GetWorld())
				RICON_MeshNodeComponent.RebuildWorldMesh(pOwnerEntity.GetWorld(), cl, ed);
		}
		RICON_GameplayWorldBridge.NotifyOperator(pUserEntity, "RICON: Mesh-узел", m_Mesh.GetStatusSummary());
	}
}

class RICON_MeshStatusAction : SCR_ScriptedUserAction
{
	protected RICON_MeshNodeComponent m_Mesh;

	override void Init(IEntity pOwnerEntity, GenericComponent pManagerComponent)
	{
		super.Init(pOwnerEntity, pManagerComponent);
		if (pOwnerEntity) m_Mesh = RICON_MeshNodeComponent.Cast(pOwnerEntity.FindComponent(RICON_MeshNodeComponent));
	}

	override bool CanBeShownScript(IEntity user) { return m_Mesh != null; }
	override bool CanBePerformedScript(IEntity user) { return m_Mesh != null; }
	override bool HasLocalEffectOnlyScript() { return false; }

	override bool GetActionNameScript(out string outName)
	{
		outName = "Mesh: Диагностика сети и АКБ";
		return true;
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (!m_Mesh || !pOwnerEntity || !pOwnerEntity.GetWorld()) return;
		int cl, ed;
		RICON_MeshNodeComponent.RebuildWorldMesh(pOwnerEntity.GetWorld(), cl, ed);
		RICON_GameplayWorldBridge.NotifyOperator(pUserEntity, "RICON: Диагностика Mesh", m_Mesh.GetStatusSummary());
	}
}

class RICON_TelegraphToggleGroundRodAction : SCR_ScriptedUserAction
{
	protected RICON_TelegraphTerminalComponent m_Telegraph;

	override void Init(IEntity pOwnerEntity, GenericComponent pManagerComponent)
	{
		super.Init(pOwnerEntity, pManagerComponent);
		if (pOwnerEntity) m_Telegraph = RICON_TelegraphTerminalComponent.Cast(pOwnerEntity.FindComponent(RICON_TelegraphTerminalComponent));
	}

	override bool CanBeShownScript(IEntity user) { return m_Telegraph != null; }
	override bool CanBePerformedScript(IEntity user) { return m_Telegraph != null; }
	override bool HasLocalEffectOnlyScript() { return false; }

	override bool GetActionNameScript(out string outName)
	{
		if (m_Telegraph && m_Telegraph.HasGroundRod()) outName = "Телеграф: Извлечь штырь заземления";
		else outName = "Телеграф: Вбить штырь заземления";
		return true;
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (!m_Telegraph) return;
		m_Telegraph.SetGroundRodInstalled(!m_Telegraph.HasGroundRod());
		string rod = "СНЯТ";
		if (m_Telegraph.HasGroundRod()) rod = "УСТАНОВЛЕН (аварийный режим провод-земля готов)";
		RICON_GameplayWorldBridge.NotifyOperator(pUserEntity, "RICON: Заземление телеграфа", rod);
	}
}

class RICON_TelegraphTransmitAction : SCR_ScriptedUserAction
{
	protected RICON_TelegraphTerminalComponent m_Telegraph;

	override void Init(IEntity pOwnerEntity, GenericComponent pManagerComponent)
	{
		super.Init(pOwnerEntity, pManagerComponent);
		if (pOwnerEntity) m_Telegraph = RICON_TelegraphTerminalComponent.Cast(pOwnerEntity.FindComponent(RICON_TelegraphTerminalComponent));
	}

	override bool CanBeShownScript(IEntity user) { return m_Telegraph != null; }
	override bool CanBePerformedScript(IEntity user) { return m_Telegraph != null; }
	override bool HasLocalEffectOnlyScript() { return true; }

	override bool GetActionNameScript(out string outName)
	{
		outName = "Телеграф: Проверка линии и передача CW/RTTY";
		return true;
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (!m_Telegraph) return;
		RICON_WiredLineState line = new RICON_WiredLineState();
		line.m_fLengthKm = 25.0;
		line.m_bWireBIntact = m_Telegraph.HasGroundRod();
		line.m_bGroundRodA = m_Telegraph.HasGroundRod();
		line.m_bGroundRodB = m_Telegraph.HasGroundRod();

		RICON_EWiredLineMode mode = RICON_EWiredLineMode.TWO_WIRE_TELEGRAPH;
		if (m_Telegraph.HasGroundRod()) mode = RICON_EWiredLineMode.SINGLE_WIRE_GROUND_RETURN;
		RICON_WiredTelegraphResult res = RICON_WiredTelegraphEvaluator.Evaluate(line, mode);
		string morse = RICON_MorseCodec.Encode("CQ RICON");
		RICON_GameplayWorldBridge.NotifyOperator(pUserEntity, "RICON: Телеграф / RTTY",
			string.Format("Линия 25 км: %1 (%2 мА) | CW: %3 | WPM=%4 Бод=%5",
				res.m_sReason, res.m_fReceivedCurrentMa.ToString(-1, 1), morse, m_Telegraph.ReadCwWpm(), m_Telegraph.ReadRttyBaudRate()));
	}
}

class RICON_SpectrumScanAction : SCR_ScriptedUserAction
{
	protected RICON_SpectrumDfComponent m_Scanner;

	override void Init(IEntity pOwnerEntity, GenericComponent pManagerComponent)
	{
		super.Init(pOwnerEntity, pManagerComponent);
		if (pOwnerEntity) m_Scanner = RICON_SpectrumDfComponent.Cast(pOwnerEntity.FindComponent(RICON_SpectrumDfComponent));
	}

	override bool CanBeShownScript(IEntity user) { return m_Scanner != null; }
	override bool CanBePerformedScript(IEntity user) { return m_Scanner != null; }
	override bool HasLocalEffectOnlyScript() { return true; }

	override bool GetActionNameScript(out string outName)
	{
		outName = "РЭР: Сканировать эфир и пеленговать";
		return true;
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (!m_Scanner || !pOwnerEntity || !pOwnerEntity.GetWorld()) return;
		m_Scanner.PerformLiveScan(pOwnerEntity.GetWorld());
		RICON_GameplayWorldBridge.NotifyOperator(pUserEntity, "RICON: Спектроанализатор и пеленгатор", m_Scanner.ReadLastScanSummary());
	}
}

class RICON_ArmorPhoneAction : SCR_ScriptedUserAction
{
	protected RICON_GameRadioEquipmentComponent m_Equip;

	override void Init(IEntity pOwnerEntity, GenericComponent pManagerComponent)
	{
		super.Init(pOwnerEntity, pManagerComponent);
		if (pOwnerEntity) m_Equip = RICON_GameRadioEquipmentComponent.Cast(pOwnerEntity.FindComponent(RICON_GameRadioEquipmentComponent));
	}

	override bool CanBeShownScript(IEntity user) { return m_Equip != null && m_Equip.HasExternalArmorPhone(); }
	override bool CanBePerformedScript(IEntity user) { return m_Equip != null && m_Equip.HasExternalArmorPhone(); }
	override bool HasLocalEffectOnlyScript() { return true; }

	override bool GetActionNameScript(out string outName)
	{
		outName = "СПУ: Вызвать экипаж по внешнему бронетелефону";
		return true;
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (!m_Equip || !pOwnerEntity || !pUserEntity) return;
		RICON_EVehicleIntercomAccess acc = RICON_GameRadioEquipment.CheckVehicleIntercom(pUserEntity, pOwnerEntity, 4.5, false);
		RICON_GameplayWorldBridge.NotifyOperator(pUserEntity, "RICON: Бронетелефон СПУ",
			"Статус подключения к экипажу (защищено от РЭБ): " + typename.EnumToString(RICON_EVehicleIntercomAccess, acc));
	}
}
