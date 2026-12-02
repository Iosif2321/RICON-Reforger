class RICON_GameMeshSink
{
	void Receive(RICON_MeshDelivery delivery) {}
}

class RICON_GameMeshEndpoint
{
	RICON_MeshNodeComponent m_Node;
	SCR_PlayerController m_Controller;
	IEntity m_Controlled;
	RplIdentity m_Owner;
	ref RICON_GameMeshSink m_Sink;
	int m_iNode, m_iGeneration, m_iPlayer;
	bool m_bSend, m_bReceive;
}

class RICON_GameMeshPhysicalState
{
	RICON_MeshNodeComponent m_Component;
	int m_iObservationRevision;
	ref RICON_MeshNode m_Node;
}

class RICON_GameMeshMedium
{
	bool m_bNativeRadio;
	RICON_RadioRackComponent m_Rack;
	RICON_RadioRackComponent m_PeerTerminal;
	int m_iPeerSlotRevision;
	RICON_MeshNodeComponent m_InputPort, m_OutputPort;
	string m_sSlot, m_sIngressKey, m_sEgressKey;
	int m_iSlotRevision;
	ref RICON_TransportGateway m_Policy;
	ref RICON_MeshBackboneLink m_Link;
	int m_iGenerationA, m_iGenerationB, m_iUntilMs;
}

class RICON_GameMeshGuard : RICON_MeshPacketGuard
{
	RICON_GameMeshManager m_Manager;
	ref RICON_GameMeshEndpoint m_Source, m_Destination;

	override bool Permits(int source, int sourceGeneration, int destination, int destinationGeneration, int nowMs)
	{
		return m_Manager && m_Source && m_Destination && m_Source.m_iNode == source && m_Source.m_iGeneration == sourceGeneration
			&& m_Destination.m_iNode == destination && m_Destination.m_iGeneration == destinationGeneration
			&& m_Source.m_bSend && m_Destination.m_bReceive && m_Manager.EndpointCurrent(m_Source) && m_Manager.EndpointCurrent(m_Destination);
	}
}

//! Владелец очереди на одну сессию мира. Радио берёт геометрию из мира, прочие среды публикуют проверенные рёбра.
class RICON_GameMeshManager
{
	static const int MAX_PAYLOAD_BYTES = 240;
	protected static const int PUMP_MS = 50;
	protected static const int SAMPLE_MS = 200;
	protected static const int RF_REFRESH_MS = 1000;
	protected RICON_CommsManagerComponent m_Owner;
	protected BaseWorld m_World;
	protected int m_iEpoch, m_iAnchorMs, m_iGeneration, m_iLastSampleMs = -1, m_iLastRfMs = -1;
	protected bool m_bDirty = true, m_bPumping, m_bClosed;
	protected ref RICON_MeshDeliveryQueue m_Queue = new RICON_MeshDeliveryQueue();
	protected ref map<int, ref RICON_GameMeshPhysicalState> m_Nodes = new map<int, ref RICON_GameMeshPhysicalState>();
	protected ref map<int, ref RICON_GameMeshEndpoint> m_Endpoints = new map<int, ref RICON_GameMeshEndpoint>();
	protected ref map<string, ref RICON_GameMeshMedium> m_Media = new map<string, ref RICON_GameMeshMedium>();
	protected ref map<IEntity, ref map<string, ref RICON_GameWiredPort>> m_WiredHosts = new map<IEntity, ref map<string, ref RICON_GameWiredPort>>();
	protected ref map<int, ref RICON_GameWiredPort> m_WiredPorts = new map<int, ref RICON_GameWiredPort>();
	protected ref map<string, ref RICON_GameWiredLink> m_WiredLinks = new map<string, ref RICON_GameWiredLink>();
	protected int m_iWiredSerial;

	static void NotifyNodeChanged(IEntity owner)
	{
		if (!owner || !RICON_CommsManagerComponent.IsAuthority()) return;
		RICON_CommsManagerComponent manager = RICON_CommsManagerComponent.GetInstance();
		if (!manager || !manager.GetOwner() || manager.GetOwner().GetWorld() != owner.GetWorld()) return;
		RICON_GameMeshManager mesh = manager.RICON_GetMeshBackend();
		if (mesh) mesh.m_bDirty = true;
	}

	bool Start(RICON_CommsManagerComponent owner)
	{
		if (m_Owner || !owner || !GetGame() || !owner.GetOwner() || !RICON_CommsManagerComponent.IsAuthority()) return false;
		BaseWorld world = owner.GetOwner().GetWorld();
		int epoch = owner.GetSessionEpoch();
		int nowMs = System.GetTickCount();
		if (!world || world.IsEditMode() || world != GetGame().GetWorld() || epoch <= 0 || nowMs < 0) return false;
		m_Owner = owner; m_World = world; m_iEpoch = epoch; m_iAnchorMs = nowMs;
		GetGame().GetCallqueue().CallLater(Tick, PUMP_MS, true);
		return true;
	}

	void Close()
	{
		m_bClosed = true;
		if (GetGame()) GetGame().GetCallqueue().Remove(Tick);
		m_Endpoints.Clear(); m_Nodes.Clear(); m_Media.Clear();
		m_WiredLinks.Clear(); m_WiredPorts.Clear(); m_WiredHosts.Clear();
		m_Queue = null;
	}

	protected bool Current()
	{
		return !m_bClosed && m_Owner && m_World && m_Queue && RICON_CommsManagerComponent.IsAuthority()
			&& GetGame() && GetGame().GetWorld() == m_World && m_Owner.GetSessionEpoch() == m_iEpoch;
	}

	int NodeGeneration(int id)
	{
		RICON_GameMeshPhysicalState state = m_Nodes.Get(id);
		if (state) return state.m_Node.m_iGeneration;
		return 0;
	}

	int PendingCount()
	{
		if (m_Queue) return m_Queue.PendingCount();
		return 0;
	}

	int RevokedCount()
	{
		if (m_Queue) return m_Queue.RevokedCount();
		return 0;
	}

	int ExpiredCount()
	{
		if (m_Queue) return m_Queue.ExpiredCount();
		return 0;
	}

	protected bool SamePhysical(RICON_MeshNode a, RICON_MeshNode b)
	{
		return a.m_sMeshNetId == b.m_sMeshNetId && a.IsOperational() == b.IsOperational() && a.m_bCanForward == b.m_bCanForward
			&& a.m_bHasPacketRadio == b.m_bHasPacketRadio && a.m_fFrequencyMHz == b.m_fFrequencyMHz && a.m_fBandwidthHz == b.m_fBandwidthHz
			&& a.m_fMaxRadioReachM == b.m_fMaxRadioReachM && a.m_fRxSensDbm == b.m_fRxSensDbm
			&& a.PacketRxNoiseFigureDb() == b.PacketRxNoiseFigureDb() && a.PacketRxGainDbi() == b.PacketRxGainDbi()
			&& a.PacketTxGainDbi() == b.PacketTxGainDbi();
	}

	protected void Observe()
	{
		array<RICON_MeshNodeComponent> components = {};
		RICON_MeshNodeComponent.CollectLiveNodes(m_World, components);
		map<int, ref RICON_GameMeshPhysicalState> observed = new map<int, ref RICON_GameMeshPhysicalState>();
		set<int> ids = new set<int>();
		foreach (RICON_MeshNodeComponent component : components)
		{
			RICON_MeshNode node = component.ToPureNode();
			if (!node || node.m_iNodeId <= 0) continue;
			int id = node.m_iNodeId;
			if (ids.Contains(id)) { observed.Remove(id); m_bDirty = true; continue; }
			ids.Insert(id);
			RICON_GameMeshPhysicalState prior = m_Nodes.Get(id);
			int revision = component.ReadMeshObservationRevision();
			if (!prior || prior.m_Component != component || prior.m_iObservationRevision != revision || !SamePhysical(prior.m_Node, node))
			{
				if (m_iGeneration == int.MAX) continue;
				m_iGeneration++;
				node.m_iGeneration = m_iGeneration;
				m_bDirty = true;
			}
			else
			{
				node.m_iGeneration = prior.m_Node.m_iGeneration;
				if (vector.Distance(prior.m_Node.m_vPos, node.m_vPos) < 0.5 && prior.m_Node.m_fTxPowerDbm == node.m_fTxPowerDbm)
				{
					observed.Set(id, prior);
					continue;
				}
				m_bDirty = true;
			}
			RICON_GameMeshPhysicalState state = new RICON_GameMeshPhysicalState();
			state.m_Component = component; state.m_Node = node; state.m_iObservationRevision = revision;
			observed.Set(id, state);
		}
		if (observed.Count() != m_Nodes.Count()) m_bDirty = true;
		m_Nodes = observed;
		for (int index = m_Endpoints.Count() - 1; index >= 0; index--)
		{
			int nodeId = m_Endpoints.GetKey(index);
			RICON_GameMeshEndpoint endpoint = m_Endpoints.GetElement(index);
			if (!EndpointCurrent(endpoint)) m_Endpoints.Remove(nodeId);
		}
	}

	void Tick()
	{
		if (m_bPumping || !Current()) return;
		int raw = System.GetTickCount();
		if (raw < m_iAnchorMs || raw - m_iAnchorMs < m_Queue.NowMs()) { Close(); return; }
		int nowMs = raw - m_iAnchorMs;
		m_bPumping = true;
		if (m_bDirty || m_iLastSampleMs < 0 || nowMs - m_iLastSampleMs >= SAMPLE_MS)
		{
			Observe();
			m_iLastSampleMs = nowMs;
		}
		PollWiredLinks(nowMs);
		for (int index = m_Media.Count() - 1; index >= 0; index--)
		{
			RICON_GameMeshMedium medium = m_Media.GetElement(index);
			if (!MediumCurrent(medium, nowMs))
			{
				m_Media.Remove(m_Media.GetKey(index));
				m_bDirty = true;
			}
		}
		array<ref RICON_MeshDelivery> deliveries = {};
		// Сначала применяем уже наблюдаемый отзыв, затем продвигаем доставку на этом тике.
		if (m_bDirty || m_iLastRfMs < 0 || nowMs - m_iLastRfMs >= RF_REFRESH_MS) Rebuild(nowMs);
		m_Queue.Advance(nowMs, deliveries);
		foreach (RICON_MeshDelivery delivery : deliveries)
			Dispatch(delivery);
		m_bPumping = false;
	}

	protected void Rebuild(int nowMs)
	{
		array<ref RICON_MeshNode> nodes = {};
		foreach (int id, RICON_GameMeshPhysicalState state : m_Nodes) nodes.Insert(state.m_Node);
		array<ref RICON_MeshBackboneLink> links = {};
		foreach (string key, RICON_GameMeshMedium medium : m_Media)
			if (!medium.m_bNativeRadio) links.Insert(medium.m_Link);
		string modelId, bandId;
		RICON_CompositePropagationModel composite;
		RICON_LinkEvaluator evaluator;
		if (!nodes.IsEmpty()) evaluator = RICON_GameplayWorldBridge.ResolveWorldEvaluator(m_World, modelId, composite, bandId);
		if (evaluator) ObserveNoise(nodes, evaluator, bandId, modelId, nowMs);
		m_Queue.RebuildTopology(nodes, links, evaluator, bandId, modelId, nowMs);
		array<string> lostRadio = {};
		foreach (string radioKey, RICON_GameMeshMedium rf : m_Media)
		{
			if (!rf.m_bNativeRadio) continue;
			RICON_PortLinkResult live = m_Queue.ReadPacketRadio(rf.m_Link.m_iNodeA, rf.m_Link.m_iNodeB);
			if (!live.m_Link || live.m_Link.m_sPortKey != radioKey) lostRadio.Insert(radioKey);
		}
		foreach (string lostKey : lostRadio) WithdrawMedium(lostKey);
		m_bDirty = false;
		m_iLastRfMs = nowMs;
	}

	protected void ObserveNoise(array<ref RICON_MeshNode> nodes, RICON_LinkEvaluator evaluator, string bandId, string modelId, int nowMs)
	{
		array<ref RICON_RfNoiseEmitter> emitters = {};
		RICON_JammerComponent.CollectLiveEmissions(m_World, nowMs, emitters);
		RICON_RadioQueryContext context = new RICON_RadioQueryContext();
		context.m_sBandId = bandId; context.m_sModelId = modelId; context.m_sNoiseEnvironmentId = "none";
		context.m_sIntelligibilityModelId = RICON_LinearTestIntelligibility.MODEL_ID;
		RICON_RxEnvironmentLimits limits = new RICON_RxEnvironmentLimits();
		limits.m_iMaxEmitters = 4096; limits.m_iMaxBandsPerEmitter = 16;
		foreach (RICON_MeshNode node : nodes)
		{
			node.m_fLocalJamDbm = -999;
			node.m_bRadioObservationValid = true;
			if (emitters.IsEmpty() || !node.m_bHasPacketRadio || !node.IsOperational()) continue;
			RICON_RxEnvironmentInput input = new RICON_RxEnvironmentInput();
			input.m_iSessionEpoch = m_iEpoch; input.m_iRevision = 1; input.m_iObservedAtMs = nowMs; input.m_iTtlMs = RF_REFRESH_MS;
			input.m_iRxGeneration = node.m_iGeneration; input.m_Context = context; input.m_Limits = limits; input.m_aEmitters = emitters;
			input.m_Receiver = new RICON_RadioObservation();
			input.m_Receiver.m_iDeviceId = node.m_iNodeId; input.m_Receiver.m_iTransceiverIndex = 0;
			input.m_Receiver.m_bPowered = true; input.m_Receiver.m_vAntennaPos = node.m_vPos;
			input.m_Profile = new RICON_RadioRfProfile();
			input.m_Profile.m_sProfileId = "mesh-runtime"; input.m_Profile.m_sProvenance = RICON_RadioRfProfile.PROVENANCE_ASSUMED;
			input.m_Profile.m_iDeviceId = node.m_iNodeId; input.m_Profile.m_iTransceiverIndex = 0;
			input.m_Profile.m_fFrequencyMHz = node.m_fFrequencyMHz; input.m_Profile.m_fRxBandwidthHz = node.m_fBandwidthHz;
			input.m_Profile.m_fRxGainDbi = node.PacketRxGainDbi(); input.m_Profile.m_fRxNoiseFigureDb = node.PacketRxNoiseFigureDb();
			input.m_Profile.m_bHasRxSensitivity = true; input.m_Profile.m_fRxSensitivityDbm = node.m_fRxSensDbm;
			RICON_RxEnvironment environment = RICON_RxEnvironmentService.Evaluate(input, evaluator);
			node.m_bRadioObservationValid = environment && environment.m_bValid;
			if (node.m_bRadioObservationValid && environment.m_bHasInterference) node.m_fLocalJamDbm = environment.m_fInterferenceDbm;
		}
	}

	bool EndpointCurrent(RICON_GameMeshEndpoint endpoint)
	{
		if (!Current() || !endpoint || !endpoint.m_Node || m_Endpoints.Get(endpoint.m_iNode) != endpoint
			|| !endpoint.m_Node.IsPowered()) return false;
		RICON_GameMeshPhysicalState state = m_Nodes.Get(endpoint.m_iNode);
		if (!state || state.m_Component != endpoint.m_Node || state.m_Node.m_iGeneration != endpoint.m_iGeneration
			|| state.m_iObservationRevision != endpoint.m_Node.ReadMeshObservationRevision()) return false;
		IEntity owner = endpoint.m_Node.GetOwner();
		if (!owner || owner.IsDeleted() || owner.GetWorld() != m_World) return false;
		if (endpoint.m_iPlayer == 0) return true;
		return PlayerCurrent(endpoint);
	}

	protected bool PlayerCurrent(RICON_GameMeshEndpoint endpoint)
	{
		if (!endpoint.m_Controller || !endpoint.m_Controlled || endpoint.m_Controlled.IsDeleted()
			|| endpoint.m_Controller.GetControlledEntity() != endpoint.m_Controlled || !endpoint.m_Owner.IsValid()
			|| endpoint.m_Controller.GetRplIdentity() != endpoint.m_Owner || !m_Owner.HasRegisteredPlayerController(endpoint.m_iPlayer)) return false;
		PlayerManager players = GetGame().GetPlayerManager();
		if (!players || players.GetPlayerController(endpoint.m_iPlayer) != endpoint.m_Controller) return false;
		RplId item = Replication.FindItemId(endpoint.m_Controller);
		return item.IsValid() && Replication.FindOwner(item) == endpoint.m_Owner;
	}

	//! Доверенный сценарный код предоставляет разрешение и конкретный серверный терминал или контроллер.
	RICON_GameMeshEndpoint Bind(RICON_MeshNodeComponent node, bool send, bool receive, RICON_GameMeshSink sink = null,
		SCR_PlayerController controller = null, bool replaceExisting = true)
	{
		if (!Current() || m_bPumping || !node || (!send && !receive) || (controller && sink)) return null;
		if (receive && !sink && !controller) return null;
		Tick();
		if (!Current()) return null;
		int id = node.ReadNodeId();
		if (!replaceExisting && EndpointCurrent(m_Endpoints.Get(id))) return null;
		RICON_GameMeshPhysicalState state = m_Nodes.Get(id);
		if (!state || state.m_Component != node || !node.IsPowered()) return null;
		RICON_GameMeshEndpoint endpoint = new RICON_GameMeshEndpoint();
		endpoint.m_Node = node; endpoint.m_iNode = id; endpoint.m_iGeneration = state.m_Node.m_iGeneration;
		endpoint.m_bSend = send; endpoint.m_bReceive = receive; endpoint.m_Sink = sink;
		if (controller)
		{
			endpoint.m_Controller = controller; endpoint.m_iPlayer = controller.GetPlayerId();
			endpoint.m_Controlled = controller.GetControlledEntity(); endpoint.m_Owner = controller.GetRplIdentity();
			if (endpoint.m_iPlayer <= 0 || !PlayerCurrent(endpoint)) return null;
		}
		m_Endpoints.Set(id, endpoint);
		return endpoint;
	}

	void Unbind(RICON_GameMeshEndpoint endpoint)
	{
		if (endpoint && m_Endpoints.Get(endpoint.m_iNode) == endpoint) m_Endpoints.Remove(endpoint.m_iNode);
	}

	void ForgetPlayer(int playerId)
	{
		if (!Current() || playerId <= 0) return;
		for (int index = m_Endpoints.Count() - 1; index >= 0; index--)
		{
			RICON_GameMeshEndpoint endpoint = m_Endpoints.GetElement(index);
			if (endpoint.m_iPlayer == playerId) m_Endpoints.Remove(m_Endpoints.GetKey(index));
		}
	}

	RICON_EMeshOffer Offer(RICON_GameMeshEndpoint source, int destination, int sequence, int ttlMs, array<int> payload)
	{
		if (!Current() || m_bPumping || !source || ttlMs <= 0 || ttlMs > RICON_MeshDeliveryQueue.MAX_TTL_MS
			|| !payload || payload.IsEmpty() || payload.Count() > MAX_PAYLOAD_BYTES) return RICON_EMeshOffer.INVALID;
		Tick();
		if (!Current() || !EndpointCurrent(source) || !source.m_bSend) return RICON_EMeshOffer.INVALID;
		RICON_GameMeshEndpoint receiver = m_Endpoints.Get(destination);
		if (!EndpointCurrent(receiver) || !receiver.m_bReceive) return RICON_EMeshOffer.INVALID;
		int nowMs = m_Queue.NowMs();
		if (nowMs > int.MAX - ttlMs) return RICON_EMeshOffer.INVALID;
		RICON_GameMeshGuard guard = new RICON_GameMeshGuard();
		guard.m_Manager = this; guard.m_Source = source; guard.m_Destination = receiver;
		return m_Queue.Offer(source.m_iNode, source.m_iGeneration, destination, receiver.m_iGeneration,
			sequence, nowMs + ttlMs, payload, guard);
	}

	protected void Dispatch(RICON_MeshDelivery delivery)
	{
		if (!Current() || !m_Queue.PathCurrent(delivery)) return;
		RICON_GameMeshEndpoint receiver = m_Endpoints.Get(delivery.m_iDestination);
		if (!EndpointCurrent(receiver) || !receiver.m_bReceive || receiver.m_iGeneration != delivery.m_iDestinationGeneration) return;
		if (receiver.m_Controller) receiver.m_Controller.RICON_SendMeshDatagram(m_iEpoch, delivery);
		else if (receiver.m_Sink) receiver.m_Sink.Receive(delivery);
	}

	//! Сведения о кабеле, мосте и других средах исходят из существующих оценщиков W11–W14.
	RICON_PortLinkResult ObservePacketRadio(RICON_MeshNodeComponent a, RICON_MeshNodeComponent b, int validMs)
	{
		if (!Current() || m_bPumping || !a || !b) return RICON_PortLinkResult.Status("INVALID_PORT");
		Tick();
		RICON_PortLinkResult observation = m_Queue.ReadPacketRadio(a.ReadNodeId(), b.ReadNodeId());
		if (!observation.m_Link) return observation;
		RICON_GameMeshMedium medium = new RICON_GameMeshMedium();
		medium.m_bNativeRadio = true;
		if (!StoreMedium(observation, a, b, validMs, medium)) return RICON_PortLinkResult.Status("INVALID_PORT");
		return observation;
	}

	bool PublishMedium(RICON_PortLinkResult observation, RICON_MeshNodeComponent a, RICON_MeshNodeComponent b, int validMs)
	{
		if (observation && observation.m_Link && (observation.m_Link.m_sPortKey.StartsWith("rf.native.")
			|| observation.m_Link.m_sPortKey.StartsWith("terminal."))) return false;
		if (!Current() || m_bPumping) return false;
		Tick();
		if (!observation || !observation.m_Link || observation.m_Link.m_sPortKey.StartsWith("wired.")
			|| !observation.m_Link.m_sRequiredIngressPortKey.IsEmpty()
			|| !observation.m_Link.m_sRequiredEgressPortKey.IsEmpty()) return false;
		return StoreMedium(observation, a, b, validMs, new RICON_GameMeshMedium());
	}

	protected bool StoreMedium(RICON_PortLinkResult observation, RICON_MeshNodeComponent a, RICON_MeshNodeComponent b,
		int validMs, RICON_GameMeshMedium medium, int observedMs = -1)
	{
		if (!Current() || (m_bPumping && observedMs < 0) || !observation || observation.m_sReason != "OK" || !observation.m_Link || !a || !b
			|| validMs <= 0 || validMs > RICON_MeshDeliveryQueue.MAX_TTL_MS) return false;
		RICON_MeshBackboneLink input = observation.m_Link;
		if (!input.IsUsable() || !input.m_bDirected || input.m_sPortKey.IsEmpty() || input.m_eKind == RICON_EMeshBackboneKind.RADIO_MESH
			|| input.m_iNodeA != a.ReadNodeId() || input.m_iNodeB != b.ReadNodeId()) return false;
		RICON_GameMeshPhysicalState stateA = m_Nodes.Get(input.m_iNodeA), stateB = m_Nodes.Get(input.m_iNodeB);
		int nowMs = m_Queue.NowMs();
		if (observedMs >= 0) nowMs = observedMs;
		if (!stateA || !stateB || stateA.m_Component != a || stateB.m_Component != b || !stateA.m_Node.IsOperational()
			|| !stateB.m_Node.IsOperational() || nowMs > int.MAX - validMs) return false;
		RICON_MeshBackboneLink link = CopyMediumLink(input);
		link.m_sRequiredIngressPortKey = medium.m_sIngressKey;
		link.m_sRequiredEgressPortKey = medium.m_sEgressKey;
		medium.m_Link = link; medium.m_iGenerationA = stateA.m_Node.m_iGeneration; medium.m_iGenerationB = stateB.m_Node.m_iGeneration;
		medium.m_iUntilMs = nowMs + validMs;
		RICON_GameMeshMedium old = m_Media.Get(link.m_sPortKey);
		if (old && (old.m_Link.m_eKind != link.m_eKind || old.m_Link.m_iNodeA != link.m_iNodeA || old.m_Link.m_iNodeB != link.m_iNodeB
			|| old.m_iGenerationA != medium.m_iGenerationA || old.m_iGenerationB != medium.m_iGenerationB))
			WithdrawMedium(link.m_sPortKey);
		m_Media.Set(link.m_sPortKey, medium);
		m_bDirty = true;
		return true;
	}

	protected RICON_MeshBackboneLink CopyMediumLink(RICON_MeshBackboneLink input)
	{
		RICON_MeshBackboneLink link = new RICON_MeshBackboneLink();
		link.m_iNodeA = input.m_iNodeA; link.m_iNodeB = input.m_iNodeB; link.m_eKind = input.m_eKind;
		link.m_bDirected = input.m_bDirected; link.m_sPortKey = input.m_sPortKey;
		link.m_fLatencyMs = input.m_fLatencyMs; link.m_fCapacityBps = input.m_fCapacityBps;
		link.m_iOrigin = input.m_iOrigin; link.m_iOriginGeneration = input.m_iOriginGeneration;
		link.m_iRecipient = input.m_iRecipient; link.m_iRecipientGeneration = input.m_iRecipientGeneration;
		link.m_sRequiredIngressPortKey = input.m_sRequiredIngressPortKey; link.m_sRequiredEgressPortKey = input.m_sRequiredEgressPortKey;
		return link;
	}

	bool WithdrawMedium(string portKey)
	{
		if (!Current() || !m_Media.Contains(portKey)) return false;
		m_Media.Remove(portKey);
		// Повторное подключение того же порта требует нового допуска самого шлюза.
		for (int i = m_Media.Count() - 1; i >= 0; i--)
		{
			RICON_GameMeshMedium medium = m_Media.GetElement(i);
			if (medium.m_sIngressKey == portKey || medium.m_sEgressKey == portKey) m_Media.RemoveElement(i);
		}
		m_bDirty = true;
		return true;
	}

	protected bool LegCurrent(RICON_GameMeshMedium leg, int nowMs)
	{
		return leg && nowMs < leg.m_iUntilMs && NodeGeneration(leg.m_Link.m_iNodeA) == leg.m_iGenerationA
			&& NodeGeneration(leg.m_Link.m_iNodeB) == leg.m_iGenerationB;
	}

	protected bool MediumCurrent(RICON_GameMeshMedium medium, int nowMs)
	{
		if (!LegCurrent(medium, nowMs)) return false;
		if (medium.m_sSlot.IsEmpty()) return true;
		if (medium.m_PeerTerminal)
			return medium.m_Rack && medium.m_Rack.SatelliteTerminalModule(medium.m_sSlot, medium.m_iSlotRevision)
				&& medium.m_PeerTerminal.SatelliteTerminalModule(medium.m_sSlot, medium.m_iPeerSlotRevision);
		if (!medium.m_Rack || !medium.m_Rack.GatewayCurrent(medium.m_sSlot, medium.m_iSlotRevision)
			|| !medium.m_Rack.OwnsPortLocation(medium.m_InputPort) || !medium.m_Rack.OwnsPortLocation(medium.m_OutputPort)) return false;
		RICON_TransportGateway policy = medium.m_Policy;
		if (!policy || !policy.Permitted() || policy.m_iOrigin != medium.m_Link.m_iOrigin || policy.m_iRecipient != medium.m_Link.m_iRecipient
			|| policy.m_iOriginGeneration != NodeGeneration(policy.m_iOrigin) || policy.m_iRecipientGeneration != NodeGeneration(policy.m_iRecipient)
			|| medium.m_Link.m_iOriginGeneration != policy.m_iOriginGeneration || medium.m_Link.m_iRecipientGeneration != policy.m_iRecipientGeneration) return false;
		return LegCurrent(m_Media.Get(medium.m_sIngressKey), nowMs) && LegCurrent(m_Media.Get(medium.m_sEgressKey), nowMs);
	}

	protected bool KnownLeg(RICON_PortLinkResult result)
	{
		if (!result || !result.m_Link) return false;
		RICON_MeshBackboneLink link = result.m_Link;
		RICON_GameMeshMedium medium = m_Media.Get(link.m_sPortKey);
		return LegCurrent(medium, m_Queue.NowMs()) && medium.m_sSlot.IsEmpty() && medium.m_Link.m_iNodeA == link.m_iNodeA
			&& medium.m_Link.m_iNodeB == link.m_iNodeB && medium.m_Link.m_eKind == link.m_eKind;
	}

	//! Доверенный сценарий подаёт результат SatelliteLink.Step для одного направления.
	//! Отрицательное наблюдение закрывает прежний путь той же пары.
	bool UpdateSatelliteTerminals(RICON_MeshNodeComponent tx, RICON_MeshNodeComponent rx, string slotId,
		int txRevision, int rxRevision, RICON_PortLinkResult observation, int validMs)
	{
		if (!Current() || m_bPumping || !tx || !rx || tx == rx || !tx.GetOwner() || !rx.GetOwner() || !observation
			|| tx.GetOwner().GetWorld() != m_World || rx.GetOwner().GetWorld() != m_World) return false;
		RICON_RadioRackComponent a = RICON_RadioRackComponent.Cast(tx.GetOwner().FindComponent(RICON_RadioRackComponent));
		RICON_RadioRackComponent b = RICON_RadioRackComponent.Cast(rx.GetOwner().FindComponent(RICON_RadioRackComponent));
		if (!a || !b || slotId.IsEmpty() || a.Revision(slotId) != txRevision || b.Revision(slotId) != rxRevision) return false;
		string key = string.Format("terminal.%1.%2/%3.%4/%5", tx.ReadNodeId(), txRevision, rx.ReadNodeId(), rxRevision, slotId);
		if (observation.m_sReason != "OK" || !observation.m_Link)
		{
			WithdrawMedium(key);
			Tick();
			return false;
		}
		Tick();
		RICON_PortableModuleDefinition source = a.SatelliteTerminalModule(slotId, txRevision);
		RICON_PortableModuleDefinition destination = b.SatelliteTerminalModule(slotId, rxRevision);
		RICON_MeshBackboneLink input = observation.m_Link;
		if (!source || !destination || !source.Matches(destination) || !tx.IsPowered() || !rx.IsPowered()
			|| !input.IsUsable() || !input.m_bDirected || input.m_eKind != RICON_EMeshBackboneKind.SATCOM_LINK
			|| input.m_iNodeA != tx.ReadNodeId() || input.m_iNodeB != rx.ReadNodeId()
			|| tx.ReadMeshNetId() != rx.ReadMeshNetId()) return false;
		RICON_GameMeshMedium medium = new RICON_GameMeshMedium();
		medium.m_sSlot = slotId;
		medium.m_Rack = a;
		medium.m_PeerTerminal = b;
		medium.m_iSlotRevision = txRevision;
		medium.m_iPeerSlotRevision = rxRevision;
		RICON_PortLinkResult result = RICON_PortLinkResult.Status("OK");
		result.m_Link = CopyMediumLink(input);
		result.m_Link.m_sPortKey = key;
		result.m_Link.m_iOrigin = tx.ReadNodeId();
		result.m_Link.m_iRecipient = rx.ReadNodeId();
		result.m_Link.m_iOriginGeneration = NodeGeneration(tx.ReadNodeId());
		result.m_Link.m_iRecipientGeneration = NodeGeneration(rx.ReadNodeId());
		result.m_Link.m_fCapacityBps = Math.Min(input.m_fCapacityBps, source.m_fCapacityBps);
		result.m_Link.m_fLatencyMs = input.m_fLatencyMs + source.m_fDelayMs;
		return StoreMedium(result, tx, rx, validMs, medium);
	}

	bool PublishRackBridge(RICON_RadioRackComponent rack, string slotId, int revision, RICON_MeshNodeComponent input, RICON_MeshNodeComponent output,
		RICON_PortLinkResult ingress, RICON_PortLinkResult egress, RICON_PortLinkResult bridge, RICON_TransportGateway policy, int validMs)
	{
		if (!Current() || m_bPumping || !rack || !rack.GetOwner() || rack.GetOwner().GetWorld() != m_World || !policy
			|| !policy.Permitted() || !bridge || !bridge.m_Link || !rack.GatewayCurrent(slotId, revision)) return false;
		Tick();
		if (!Current() || !KnownLeg(ingress) || !KnownLeg(egress) || !rack.GatewayCurrent(slotId, revision)
			|| NodeGeneration(policy.m_iOrigin) != policy.m_iOriginGeneration || NodeGeneration(policy.m_iRecipient) != policy.m_iRecipientGeneration) return false;
		RICON_GameMeshMedium medium = new RICON_GameMeshMedium();
		medium.m_Rack = rack; medium.m_sSlot = slotId; medium.m_iSlotRevision = revision; medium.m_Policy = policy;
		medium.m_InputPort = input; medium.m_OutputPort = output;
		medium.m_sIngressKey = ingress.m_Link.m_sPortKey; medium.m_sEgressKey = egress.m_Link.m_sPortKey;
		return StoreMedium(bridge, input, output, validMs, medium);
	}

	protected RICON_GameWiredPort FindWiredPort(IEntity host, string name)
	{
		if (!host) return null;
		map<string, ref RICON_GameWiredPort> ports = m_WiredHosts.Get(host);
		if (!ports) return null;
		return ports.Get(name);
	}

	bool AddWiredPort(IEntity host, string name, RICON_MeshNodeComponent location, RICON_TransportPort spec)
	{
		if (!Current() || m_bPumping || !spec || name.IsEmpty() || m_iWiredSerial == int.MAX
			|| !RICON_GameWiredPort.Owns(host, location, m_World) || FindWiredPort(host, name)) return false;
		int nodeId = location.ReadNodeId();
		if (m_WiredPorts.Contains(nodeId)) return false;
		RICON_TransportPort profile = spec.CopyWired(nodeId, m_iWiredSerial + 1);
		if (!profile) return false;
		m_iWiredSerial++;
		RICON_GameWiredPort port = new RICON_GameWiredPort();
		port.m_Host = host; port.m_Node = location; port.m_sName = name; port.m_Profile = profile;
		map<string, ref RICON_GameWiredPort> ports = m_WiredHosts.Get(host);
		if (!ports)
		{
			ports = new map<string, ref RICON_GameWiredPort>();
			m_WiredHosts.Insert(host, ports);
		}
		ports.Insert(name, port);
		m_WiredPorts.Insert(nodeId, port);
		m_bDirty = true;
		return true;
	}

	bool SetWiredPortPower(IEntity host, string name, bool powered)
	{
		if (!Current() || m_bPumping) return false;
		RICON_GameWiredPort port = FindWiredPort(host, name);
		if (!PortAttached(port) || port.m_Profile.m_iRevision == int.MAX) return false;
		if (port.m_Profile.m_bPowered == powered) return true;
		port.m_Profile.m_bPowered = powered;
		port.m_Profile.m_iRevision++;
		m_bDirty = true;
		return true;
	}

	bool RemoveWiredPort(IEntity host, string name)
	{
		if (!Current() || m_bPumping) return false;
		RICON_GameWiredPort port = FindWiredPort(host, name);
		if (!port) return false;
		DropWiredPort(port);
		return true;
	}

	protected void DropWiredPort(RICON_GameWiredPort port)
	{
		m_WiredPorts.Remove(port.m_Profile.m_iNode);
		if (port.m_Host)
		{
			map<string, ref RICON_GameWiredPort> ports = m_WiredHosts.Get(port.m_Host);
			if (ports)
			{
				ports.Remove(port.m_sName);
				if (ports.Count() == 0) m_WiredHosts.Remove(port.m_Host);
			}
		}
		m_bDirty = true;
	}

	protected bool PortAttached(RICON_GameWiredPort port)
	{
		return port && m_WiredPorts.Get(port.m_Profile.m_iNode) == port
			&& RICON_GameWiredPort.Owns(port.m_Host, port.m_Node, m_World) && port.m_Node.ReadNodeId() == port.m_Profile.m_iNode;
	}

	protected bool WiredPortReady(RICON_GameWiredPort port)
	{
		if (!PortAttached(port) || !port.m_Profile.m_bPowered || !port.m_Node.IsPowered()) return false;
		RICON_GameMeshPhysicalState state = m_Nodes.Get(port.m_Profile.m_iNode);
		if (!state || state.m_Component != port.m_Node || !state.m_Node.IsOperational()) return false;
		RICON_MeshNodeComponent hostNode = RICON_MeshNodeComponent.Cast(port.m_Host.FindComponent(RICON_MeshNodeComponent));
		return !hostNode || hostNode.IsPowered();
	}

	protected int WiredHostRevision(RICON_GameWiredPort port)
	{
		RICON_MeshNodeComponent hostNode = RICON_MeshNodeComponent.Cast(port.m_Host.FindComponent(RICON_MeshNodeComponent));
		if (hostNode) return hostNode.ReadMeshObservationRevision();
		return 0;
	}

	protected RICON_GameWiredLink NewWiredLink(string id, RICON_EGameWiredLinkKind kind, RICON_GameWiredPort from, RICON_GameWiredPort to)
	{
		if (id.IsEmpty() || m_WiredLinks.Contains(id) || m_iWiredSerial == int.MAX || !PortAttached(from) || !PortAttached(to) || from == to) return null;
		RICON_GameWiredLink link = new RICON_GameWiredLink();
		link.m_sId = id; link.m_eKind = kind; link.m_From = from; link.m_To = to;
		return link;
	}

	protected void RegisterWiredLink(RICON_GameWiredLink link)
	{
		m_iWiredSerial++;
		link.m_iRevision = m_iWiredSerial;
		if (link.m_eKind == RICON_EGameWiredLinkKind.CABLE)
		{
			link.m_From.m_iCableAttachment = link.m_iRevision;
			link.m_To.m_iCableAttachment = link.m_iRevision;
		}
		m_WiredLinks.Insert(link.m_sId, link);
		m_bDirty = true;
	}

	bool ConnectWiredCable(string id, IEntity from, string fromPort, IEntity to, string toPort, RICON_CablePath path,
		bool bidirectional = false, IEntity cableEntity = null)
	{
		if (!Current() || m_bPumping || !path || (cableEntity && (cableEntity.IsDeleted() || cableEntity.GetWorld() != m_World))) return false;
		RICON_GameWiredLink link = NewWiredLink(id, RICON_EGameWiredLinkKind.CABLE, FindWiredPort(from, fromPort), FindWiredPort(to, toPort));
		if (!link || link.m_From.m_Node.ReadMeshNetId() != link.m_To.m_Node.ReadMeshNetId()) return false;
		foreach (string registeredId, RICON_GameWiredLink connected : m_WiredLinks)
		{
			if (connected.m_eKind != RICON_EGameWiredLinkKind.CABLE || !PortAttached(connected.m_From) || !PortAttached(connected.m_To)) continue;
			if (connected.m_From == link.m_From || connected.m_From == link.m_To || connected.m_To == link.m_From || connected.m_To == link.m_To
				|| (cableEntity && connected.m_CableEntity == cableEntity)) return false;
		}
		link.m_Path = path.CopyLine();
		if (!link.m_Path || !EvaluateWiredCable(link, link.m_From, link.m_To).m_Link
			|| (bidirectional && !EvaluateWiredCable(link, link.m_To, link.m_From).m_Link)) return false;
		link.m_bBidirectional = bidirectional;
		link.m_CableEntity = cableEntity;
		link.m_bUsesCableEntity = cableEntity != null;
		RegisterWiredLink(link);
		return true;
	}

	bool ConnectWiredSwitch(string id, IEntity host, string ingress, string egress, float delayMs, bool bidirectional = false)
	{
		if (!Current() || m_bPumping) return false;
		RICON_GameWiredLink link = NewWiredLink(id, RICON_EGameWiredLinkKind.SWITCH, FindWiredPort(host, ingress), FindWiredPort(host, egress));
		if (!link || link.m_From.m_Node.ReadMeshNetId() != link.m_To.m_Node.ReadMeshNetId()
			|| !RICON_PortLinkResult.SwitchPorts(link.m_From.m_Profile, link.m_To.m_Profile, delayMs).m_Link
			|| (bidirectional && !RICON_PortLinkResult.SwitchPorts(link.m_To.m_Profile, link.m_From.m_Profile, delayMs).m_Link)) return false;
		link.m_bBidirectional = bidirectional;
		link.m_fDelayMs = delayMs;
		RegisterWiredLink(link);
		return true;
	}

	bool ConnectWiredRouter(string id, IEntity host, string ingress, string egress, string ingressCable, string egressCable,
		RICON_TransportGateway policy)
	{
		if (!Current() || m_bPumping || !policy || !policy.Permitted() || ingressCable == egressCable) return false;
		Tick();
		if (!Current() || NodeGeneration(policy.m_iOrigin) != policy.m_iOriginGeneration
			|| NodeGeneration(policy.m_iRecipient) != policy.m_iRecipientGeneration) return false;
		RICON_GameWiredLink link = NewWiredLink(id, RICON_EGameWiredLinkKind.ROUTER, FindWiredPort(host, ingress), FindWiredPort(host, egress));
		if (!link || RICON_PortLinkResult.CheckPorts(link.m_To.m_Profile, link.m_From.m_Profile).m_sReason != "OK") return false;
		RICON_GameWiredLink inputCable = m_WiredLinks.Get(ingressCable), outputCable = m_WiredLinks.Get(egressCable);
		if (!CableSupportsDirection(inputCable, link.m_From, true) || !CableSupportsDirection(outputCable, link.m_To, false)
			|| !policy.Bridge(link.m_From.m_Profile.m_iNode, link.m_To.m_Profile.m_iNode, id,
				Math.Min(link.m_From.m_Profile.m_fRateBps, link.m_To.m_Profile.m_fRateBps), policy.m_fDelayMs).m_Link) return false;
		link.m_IngressCable = inputCable; link.m_EgressCable = outputCable;
		link.m_iOrigin = policy.m_iOrigin; link.m_iOriginGeneration = policy.m_iOriginGeneration;
		link.m_iRecipient = policy.m_iRecipient; link.m_iRecipientGeneration = policy.m_iRecipientGeneration;
		link.m_Policy = policy;
		RegisterWiredLink(link);
		return true;
	}

	bool SetWiredLinkEnabled(string id, bool enabled)
	{
		if (!Current() || m_bPumping) return false;
		RICON_GameWiredLink link = m_WiredLinks.Get(id);
		if (!link || m_iWiredSerial == int.MAX) return false;
		if (link.m_bEnabled == enabled) return true;
		m_iWiredSerial++;
		link.m_iRevision = m_iWiredSerial;
		link.m_bEnabled = enabled;
		m_bDirty = true;
		return true;
	}

	bool SetWiredCableSegmentIntact(string id, int segmentIndex, bool intact)
	{
		if (!Current() || m_bPumping) return false;
		RICON_GameWiredLink link = m_WiredLinks.Get(id);
		if (!link || link.m_eKind != RICON_EGameWiredLinkKind.CABLE || segmentIndex < 0 || segmentIndex >= link.m_Path.m_aSegments.Count()) return false;
		RICON_CableSegment segment = link.m_Path.m_aSegments[segmentIndex];
		if (segment.m_iStateRevision == int.MAX || m_iWiredSerial == int.MAX) return false;
		if (segment.m_bIntact == intact) return true;
		segment.m_bIntact = intact;
		segment.m_iStateRevision++;
		m_iWiredSerial++;
		link.m_iRevision = m_iWiredSerial;
		m_bDirty = true;
		return true;
	}

	bool DisconnectWiredLink(string id)
	{
		if (!Current() || m_bPumping) return false;
		RICON_GameWiredLink link = m_WiredLinks.Get(id);
		if (!link) return false;
		DropWiredLink(link);
		return true;
	}

	protected void DropWiredLink(RICON_GameWiredLink link)
	{
		if (link.m_eKind == RICON_EGameWiredLinkKind.CABLE)
		{
			link.m_From.m_iCableAttachment = -link.m_iRevision;
			link.m_To.m_iCableAttachment = -link.m_iRevision;
		}
		WithdrawMedium(link.m_sForwardKey);
		WithdrawMedium(link.m_sReverseKey);
		m_WiredLinks.Remove(link.m_sId);
		m_bDirty = true;
	}

	RICON_PortLinkResult ReadWiredLink(string id, bool reverse = false)
	{
		if (!Current() || m_bPumping) return RICON_PortLinkResult.Status("LINK_UNAVAILABLE");
		Tick();
		if (!Current()) return RICON_PortLinkResult.Status("LINK_UNAVAILABLE");
		RICON_GameWiredLink link = m_WiredLinks.Get(id);
		if (!link) return RICON_PortLinkResult.Status("LINK_UNAVAILABLE");
		string key = link.m_sForwardKey;
		if (reverse) key = link.m_sReverseKey;
		RICON_GameMeshMedium medium = m_Media.Get(key);
		if (!LegCurrent(medium, m_Queue.NowMs())) return RICON_PortLinkResult.Status("LINK_UNAVAILABLE");
		RICON_PortLinkResult result = RICON_PortLinkResult.Status("OK");
		result.m_Link = CopyMediumLink(medium.m_Link);
		return result;
	}

	protected bool CableSupportsDirection(RICON_GameWiredLink cable, RICON_GameWiredPort port, bool inbound)
	{
		if (!cable || cable.m_eKind != RICON_EGameWiredLinkKind.CABLE) return false;
		if (inbound) return cable.m_To == port || (cable.m_bBidirectional && cable.m_From == port);
		return cable.m_From == port || (cable.m_bBidirectional && cable.m_To == port);
	}

	protected string WiredCableKey(RICON_GameWiredLink cable, RICON_GameWiredPort port, bool inbound)
	{
		if (!CableSupportsDirection(cable, port, inbound)) return "";
		if ((inbound && cable.m_To == port) || (!inbound && cable.m_From == port)) return cable.m_sForwardKey;
		return cable.m_sReverseKey;
	}

	protected RICON_PortLinkResult EvaluateWiredCable(RICON_GameWiredLink cable, RICON_GameWiredPort from, RICON_GameWiredPort to)
	{
		RICON_PortLinkResult result = cable.m_Path.Evaluate(from.m_Profile, to.m_Profile);
		float span = vector.Distance(from.m_Node.GetOwner().GetOrigin(), to.m_Node.GetOwner().GetOrigin());
		if (result.m_Link && (!RICON_Num.IsFinite(span) || span > result.m_fLengthM)) return RICON_PortLinkResult.Status("CABLE_TOO_SHORT");
		return result;
	}

	protected void PollWiredLinks(int nowMs)
	{
		for (int hostIndex = m_WiredHosts.Count() - 1; hostIndex >= 0; hostIndex--)
		{
			IEntity host = m_WiredHosts.GetKey(hostIndex);
			if (!host || host.IsDeleted()) m_WiredHosts.RemoveElement(hostIndex);
		}
		for (int portIndex = m_WiredPorts.Count() - 1; portIndex >= 0; portIndex--)
		{
			RICON_GameWiredPort port = m_WiredPorts.GetElement(portIndex);
			if (!PortAttached(port)) DropWiredPort(port);
		}
		for (int linkIndex = m_WiredLinks.Count() - 1; linkIndex >= 0; linkIndex--)
		{
			RICON_GameWiredLink link = m_WiredLinks.GetElement(linkIndex);
			if (!PortAttached(link.m_From) || !PortAttached(link.m_To)
				|| (link.m_bUsesCableEntity && (!link.m_CableEntity || link.m_CableEntity.IsDeleted() || link.m_CableEntity.GetWorld() != m_World)))
				DropWiredLink(link);
		}
		foreach (string localId, RICON_GameWiredLink local : m_WiredLinks)
		{
			if (local.m_eKind == RICON_EGameWiredLinkKind.ROUTER) continue;
			RefreshWiredDirection(local, local.m_From, local.m_To, nowMs, false);
			if (local.m_bBidirectional) RefreshWiredDirection(local, local.m_To, local.m_From, nowMs, true);
		}
		for (int routerIndex = m_WiredLinks.Count() - 1; routerIndex >= 0; routerIndex--)
		{
			RICON_GameWiredLink router = m_WiredLinks.GetElement(routerIndex);
			if (router.m_eKind != RICON_EGameWiredLinkKind.ROUTER) continue;
			if (m_WiredLinks.Get(router.m_IngressCable.m_sId) != router.m_IngressCable
				|| m_WiredLinks.Get(router.m_EgressCable.m_sId) != router.m_EgressCable) DropWiredLink(router);
			else RefreshWiredDirection(router, router.m_From, router.m_To, nowMs, false);
		}
	}

	protected void RefreshWiredDirection(RICON_GameWiredLink link, RICON_GameWiredPort from, RICON_GameWiredPort to, int nowMs, bool reverse)
	{
		string previous = link.m_sForwardKey;
		if (reverse) previous = link.m_sReverseKey;
		string actual = PublishLiveWiredDirection(link, from, to, nowMs, previous);
		if (actual != previous && !previous.IsEmpty()) WithdrawMedium(previous);
		if (reverse) link.m_sReverseKey = actual;
		else link.m_sForwardKey = actual;
	}

	protected string PublishLiveWiredDirection(RICON_GameWiredLink link, RICON_GameWiredPort from, RICON_GameWiredPort to, int nowMs, string previous)
	{
		if (!link.m_bEnabled || !WiredPortReady(from) || !WiredPortReady(to)) return "";
		RICON_PortLinkResult observation;
		RICON_GameMeshMedium medium = new RICON_GameMeshMedium();
		if (link.m_eKind == RICON_EGameWiredLinkKind.ROUTER)
		{
			if (!link.MatchesFlow() || NodeGeneration(link.m_iOrigin) != link.m_iOriginGeneration
				|| NodeGeneration(link.m_iRecipient) != link.m_iRecipientGeneration) return "";
			medium.m_sIngressKey = WiredCableKey(link.m_IngressCable, from, true);
			medium.m_sEgressKey = WiredCableKey(link.m_EgressCable, to, false);
			if (!LegCurrent(m_Media.Get(medium.m_sIngressKey), nowMs) || !LegCurrent(m_Media.Get(medium.m_sEgressKey), nowMs)) return "";
			observation = link.m_Policy.Bridge(from.m_Profile.m_iNode, to.m_Profile.m_iNode, from.m_Profile.Key() + ">" + to.m_Profile.Key(),
				Math.Min(from.m_Profile.m_fRateBps, to.m_Profile.m_fRateBps), link.m_Policy.m_fDelayMs);
		}
		else
		{
			if (from.m_Node.ReadMeshNetId() != to.m_Node.ReadMeshNetId()) return "";
			if (link.m_eKind == RICON_EGameWiredLinkKind.CABLE) observation = EvaluateWiredCable(link, from, to);
			else observation = RICON_PortLinkResult.SwitchPorts(from.m_Profile, to.m_Profile, link.m_fDelayMs);
		}
		if (!observation.m_Link || nowMs > int.MAX - RICON_MeshDeliveryQueue.MAX_TTL_MS) return "";
		// Питание корпуса может смениться дважды между опросами, пока отдельные дочерние узлы не менялись.
		observation.m_Link.m_sPortKey = string.Format("wired.%1.%2.%3/%4", link.m_iRevision,
			WiredHostRevision(from), WiredHostRevision(to), observation.m_Link.m_sPortKey);
		string key = observation.m_Link.m_sPortKey;
		RICON_GameMeshMedium old = m_Media.Get(previous);
		if (key == previous && LegCurrent(old, nowMs) && old.m_sIngressKey == medium.m_sIngressKey && old.m_sEgressKey == medium.m_sEgressKey
			&& old.m_Link.m_fLatencyMs == observation.m_Link.m_fLatencyMs && old.m_Link.m_fCapacityBps == observation.m_Link.m_fCapacityBps)
		{
			old.m_iUntilMs = nowMs + RICON_MeshDeliveryQueue.MAX_TTL_MS;
			return key;
		}
		if (key == previous && old) WithdrawMedium(key);
		if (StoreMedium(observation, from.m_Node, to.m_Node, RICON_MeshDeliveryQueue.MAX_TTL_MS, medium, nowMs)) return key;
		return "";
	}

	void WithdrawRackSlot(RICON_RadioRackComponent rack, string slotId)
	{
		if (!Current()) return;
		for (int i = m_Media.Count() - 1; i >= 0; i--)
		{
			RICON_GameMeshMedium medium = m_Media.GetElement(i);
			if (medium.m_Rack == rack && medium.m_sSlot == slotId) { m_Media.RemoveElement(i); m_bDirty = true; }
		}
	}
}

modded class RICON_CommsManagerComponent
{
	protected ref RICON_GameMeshManager m_RICON_MeshBackend;

	RICON_GameMeshManager RICON_GetMeshBackend()
	{
		if (!IsAuthority()) return null;
		if (!m_RICON_MeshBackend)
		{
			RICON_GameMeshManager mesh = new RICON_GameMeshManager();
			if (!mesh.Start(this)) return null;
			m_RICON_MeshBackend = mesh;
		}
		return m_RICON_MeshBackend;
	}

	override void OnPlayerDisconnected(int playerId, KickCauseCode cause, int timeout)
	{
		if (m_RICON_MeshBackend) m_RICON_MeshBackend.ForgetPlayer(playerId);
		super.OnPlayerDisconnected(playerId, cause, timeout);
	}

	override void OnWorldPostProcess(World world)
	{
		RICON_CloseMeshBackend();
		super.OnWorldPostProcess(world);
	}

	override void OnGameEnd()
	{
		RICON_CloseMeshBackend();
		super.OnGameEnd();
	}

	override void OnDelete(IEntity owner)
	{
		RICON_CloseMeshBackend();
		super.OnDelete(owner);
	}

	protected void RICON_CloseMeshBackend()
	{
		if (m_RICON_MeshBackend) m_RICON_MeshBackend.Close();
		m_RICON_MeshBackend = null;
	}
}

modded class SCR_PlayerController
{
	protected ref ScriptInvoker m_RICON_MeshDelivery = new ScriptInvoker();

	ScriptInvoker RICON_OnMeshDatagram() { return m_RICON_MeshDelivery; }

	void RICON_SendMeshDatagram(int epoch, RICON_MeshDelivery delivery)
	{
		if (!RICON_CommsManagerComponent.IsAuthority() || !delivery || !delivery.m_aPayload
			|| delivery.m_aPayload.IsEmpty() || delivery.m_aPayload.Count() > RICON_GameMeshManager.MAX_PAYLOAD_BYTES) return;
		Rpc(RpcDo_RICON_MeshDatagram, epoch, delivery.m_iSource, delivery.m_iDestination, delivery.m_iSequence, delivery.m_aPayload);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_RICON_MeshDatagram(int epoch, int source, int destination, int sequence, array<int> payload)
	{
		if (!GetGame() || GetGame().GetPlayerController() != this || epoch <= 0 || source <= 0 || destination <= 0 || sequence < 0
			|| !payload || payload.IsEmpty() || payload.Count() > RICON_GameMeshManager.MAX_PAYLOAD_BYTES) return;
		m_RICON_MeshDelivery.Invoke(epoch, source, destination, sequence, payload);
	}
}
