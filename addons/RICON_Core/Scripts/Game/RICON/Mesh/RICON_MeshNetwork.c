//! Самоорганизующаяся тактическая сеть Mesh / MANET (Ф-12), самовосстановление/кластеры/АКБ (Ф-13)
//! и гибридная склейка радиосети с кабелем, ВОЛС, лазером, Wi-Fi мостами и SatCom (Ф-14).

enum RICON_EMeshNodeKind
{
	HANDHELD_RADIO = 0,
	VEHICLE_NODE = 1,
	DROPPABLE_BEACON = 2
}

enum RICON_EMeshBackboneKind
{
	RADIO_MESH = 0,
	ETHERNET_CABLE = 1,
	FIBER_OPTIC = 2,
	LASER_BRIDGE = 3,
	WIFI_BRIDGE = 4,
	SATCOM_LINK = 5,
	MEDIA_GATEWAY,
	BLUETOOTH_LINK,
	CELLULAR_LINK,
	PACKET_RADIO
}

//! Абонент / ретранслирующий узел Mesh-сети (носимая рация, техника, сбрасываемый маяк).
class RICON_MeshNode
{
	int m_iNodeId;
	int m_iGeneration = 1;
	string m_sMeshNetId;
	RICON_EMeshNodeKind m_eKind;
	vector m_vPos;

	float m_fFrequencyMHz = 1350.0;
	float m_fBandwidthHz = 5000000.0;
	float m_fTxPowerDbm = 33.0;
	float m_fGainDbi = 2.0;
	float m_fRxSensDbm = -95.0;

	bool m_bAlive = true;
	bool m_bPowered = true;
	bool m_bCanForward;
	float m_fBatteryPct = 100.0;
	float m_fBaseDrainPctPerSec = 0.01;
	float m_fTransitDrainPctPerSec = 0.03;
	int m_iTransitLoad;
	float m_fLocalJamDbm = -999.0;
	float m_fMaxRadioReachM;
	bool m_bRadioObservationValid = true;
	bool m_bHasPacketRadio = true;
	ref RICON_RadioRfProfile m_NativePacketRadio;

	float PacketTxGainDbi()
	{
		if (m_NativePacketRadio) return m_NativePacketRadio.m_fTxGainDbi;
		return m_fGainDbi;
	}

	float PacketRxGainDbi()
	{
		if (m_NativePacketRadio) return m_NativePacketRadio.m_fRxGainDbi;
		return m_fGainDbi;
	}

	float PacketRxNoiseFigureDb()
	{
		if (m_NativePacketRadio) return m_NativePacketRadio.m_fRxNoiseFigureDb;
		return 6.0;
	}

	void RICON_MeshNode(int nodeId = 0, string netId = "mesh_alpha",
		RICON_EMeshNodeKind kind = RICON_EMeshNodeKind.HANDHELD_RADIO, vector pos = "0 0 0")
	{
		m_iNodeId = nodeId;
		m_sMeshNetId = netId;
		m_eKind = kind;
		m_vPos = pos;
	}

	bool IsOperational()
	{
		return m_iNodeId > 0 && m_bAlive && m_bPowered && RICON_Num.IsFinite(m_fBatteryPct)
			&& m_fBatteryPct > 0.0 && !m_sMeshNetId.IsEmpty() && RICON_Num.IsFiniteVector(m_vPos);
	}
}

//! Магистральное ребро гибридного Mesh: витая пара, ВОЛС, лазер, Wi-Fi мост или спутник (Ф-14).
class RICON_MeshBackboneLink
{
	int m_iNodeA;
	int m_iNodeB;
	RICON_EMeshBackboneKind m_eKind;
	bool m_bActive = true;
	bool m_bDirected;
	string m_sPortKey;
	string m_sRequiredIngressPortKey, m_sRequiredEgressPortKey;
	int m_iOrigin, m_iOriginGeneration, m_iRecipient, m_iRecipientGeneration;
	float m_fLatencyMs;
	float m_fCapacityBps;
	float m_fJamDbm = -999.0;
	float m_fJamBreakDbm = -75.0;

	static RICON_MeshBackboneLink Create(int nodeA, int nodeB, RICON_EMeshBackboneKind kind)
	{
		RICON_MeshBackboneLink link = new RICON_MeshBackboneLink();
		link.m_iNodeA = nodeA;
		link.m_iNodeB = nodeB;
		link.m_eKind = kind;
		if (kind == RICON_EMeshBackboneKind.ETHERNET_CABLE)
		{
			link.m_fLatencyMs = 2.0;
			link.m_fCapacityBps = 100000000.0;
		}
		else if (kind == RICON_EMeshBackboneKind.FIBER_OPTIC)
		{
			link.m_fLatencyMs = 1.0;
			link.m_fCapacityBps = 1000000000.0;
		}
		else if (kind == RICON_EMeshBackboneKind.LASER_BRIDGE)
		{
			link.m_fLatencyMs = 1.5;
			link.m_fCapacityBps = 500000000.0;
		}
		else if (kind == RICON_EMeshBackboneKind.WIFI_BRIDGE)
		{
			link.m_fLatencyMs = 6.0;
			link.m_fCapacityBps = 150000000.0;
			link.m_fJamBreakDbm = -75.0;
		}
		else if (kind == RICON_EMeshBackboneKind.SATCOM_LINK)
		{
			link.m_fLatencyMs = 55.0;
			link.m_fCapacityBps = 50000000.0;
			link.m_fJamBreakDbm = -65.0;
		}
		return link;
	}

	bool IsImmuneToEw()
	{
		return m_eKind == RICON_EMeshBackboneKind.ETHERNET_CABLE
			|| m_eKind == RICON_EMeshBackboneKind.FIBER_OPTIC
			|| m_eKind == RICON_EMeshBackboneKind.LASER_BRIDGE;
	}

	bool IsUsable()
	{
		if (!m_bActive || m_iNodeA <= 0 || m_iNodeB <= 0 || m_iNodeA == m_iNodeB) return false;
		if (!RICON_Num.IsFinite(m_fLatencyMs) || m_fLatencyMs <= 0 || !RICON_Num.IsFinite(m_fCapacityBps) || m_fCapacityBps <= 0) return false;
		if (IsImmuneToEw()) return true;
		if (!RICON_Num.IsFinite(m_fJamDbm)) return false;
		return m_fJamDbm < m_fJamBreakDbm;
	}
}

class RICON_MeshEdge
{
	int m_iFromId;
	int m_iToId;
	int m_iFromIdx;
	int m_iToIdx;
	RICON_EMeshBackboneKind m_eKind;
	float m_fLatencyMs;
	float m_fCapacityBps;
	float m_fSinrDb;
	string m_sDeliveryKey;
	string m_sPortKey;
	int m_iOrigin, m_iRecipient;
	int m_iRequiredIngressEdge = -1, m_iRequiredEgressEdge = -1, m_iRouteState = -1;

	float TransmissionMs(int payloadBytes)
	{
		return Math.Max(1.0, Math.Ceil(payloadBytes * 8000.0 / m_fCapacityBps));
	}
}

class RICON_MeshRoute
{
	bool m_bFound;
	int m_iSrcId;
	int m_iDstId;
	ref array<int> m_aHops = {};
	ref array<ref RICON_MeshEdge> m_aEdges = {};
	int m_iHopCount;
	float m_fTotalLatencyMs;
	float m_fEffectiveThroughputBps;
	bool m_bUsesBackbone;
	int m_iReconvergeTimeMs;
}

//! Маршрутизатор multi-hop графа Mesh с учётом радиофизики, самовосстановления, кластеров и разряда АКБ (Ф-12..Ф-14).
class RICON_MeshRouter
{
	int m_iMaxHops = 8;
	float m_fMinRadioSinrDb = 3.0;

	protected ref array<ref RICON_MeshNode> m_aNodes = {};
	protected ref array<ref RICON_MeshEdge> m_aEdges = {};
	protected ref map<int, int> m_mIndexById = new map<int, int>();
	protected ref map<int, int> m_mGenerationById = new map<int, int>();
	protected ref map<int, string> m_mNetworkById = new map<int, string>();
	protected ref map<string, RICON_MeshEdge> m_mDeliveryEdges = new map<string, RICON_MeshEdge>();
	protected ref map<string, int> m_mPublishedLegIndices = new map<string, int>();
	protected ref array<int> m_aRackGateways = {};
	protected ref array<ref RICON_MeshEdge> m_aNetworkGateways = {};
	protected int m_iRouteStateCount;

	int NodeGeneration(int id) { return m_mGenerationById.Get(id); }
	string NodeNetwork(int id) { return m_mNetworkById.Get(id); }
	bool HasDeliveryEdge(string key) { return m_mDeliveryEdges.Contains(key); }

	RICON_PortLinkResult ReadPacketRadio(int from, int to)
	{
		string key = string.Format("%1:%2:%3:%4:%5", from, NodeGeneration(from), to, NodeGeneration(to), RICON_EMeshBackboneKind.RADIO_MESH);
		RICON_MeshEdge edge = m_mDeliveryEdges.Get(key);
		if (!edge) return RICON_PortLinkResult.Status("RADIO_UNAVAILABLE");
		RICON_PortLinkResult result = RICON_PortLinkResult.Status("OK");
		result.m_Link = RICON_MeshBackboneLink.Create(from, to, RICON_EMeshBackboneKind.PACKET_RADIO);
		result.m_Link.m_sPortKey = "rf.native." + key;
		result.m_Link.m_bDirected = true;
		result.m_Link.m_fLatencyMs = edge.m_fLatencyMs;
		result.m_Link.m_fCapacityBps = edge.m_fCapacityBps;
		return result;
	}

	bool PathStepCurrent(string previousKey, string key)
	{
		RICON_MeshEdge edge = m_mDeliveryEdges.Get(key);
		if (!edge) return false;
		if (previousKey.IsEmpty()) return edge.m_iRequiredIngressEdge < 0;
		RICON_MeshEdge previous = m_mDeliveryEdges.Get(previousKey);
		return previous && previous.m_iToIdx == edge.m_iFromIdx
			&& (edge.m_iRequiredIngressEdge < 0 || m_aEdges[edge.m_iRequiredIngressEdge] == previous)
			&& (previous.m_iRequiredEgressEdge < 0 || m_aEdges[previous.m_iRequiredEgressEdge] == edge);
	}

	bool CanEndPathAt(string key)
	{
		RICON_MeshEdge edge = m_mDeliveryEdges.Get(key);
		return edge && edge.m_iRequiredEgressEdge < 0;
	}

	bool CanForward(int id)
	{
		int index;
		return m_mIndexById.Find(id, index) && m_aNodes[index].m_bCanForward;
	}

	bool HasGateway(int origin, int recipient)
	{
		string source = NodeNetwork(origin), target = NodeNetwork(recipient);
		if (source.IsEmpty() || target.IsEmpty()) return false;
		// A permit on the last router alone cannot admit traffic from an isolated upstream network.
		array<string> reached = {source};
		for (int i = 0; i < reached.Count(); i++)
		{
			foreach (RICON_MeshEdge edge : m_aNetworkGateways)
			{
				if (edge.m_iOrigin != origin || edge.m_iRecipient != recipient || NodeNetwork(edge.m_iFromId) != reached[i]) continue;
				string nextNetwork = NodeNetwork(edge.m_iToId);
				if (nextNetwork == target) return true;
				if (!reached.Contains(nextNetwork)) reached.Insert(nextNetwork);
			}
		}
		return false;
	}

	protected void AddEdge(int from, int to, RICON_EMeshBackboneKind kind, float latencyMs, float capBps, float sinrDb,
		RICON_MeshBackboneLink link = null, int ingressIndex = -1, int egressIndex = -1)
	{
		RICON_MeshEdge edge = new RICON_MeshEdge();
		edge.m_iFromId = m_aNodes[from].m_iNodeId; edge.m_iToId = m_aNodes[to].m_iNodeId;
		edge.m_iFromIdx = from; edge.m_iToIdx = to;
		edge.m_eKind = kind; edge.m_fLatencyMs = latencyMs; edge.m_fCapacityBps = capBps; edge.m_fSinrDb = sinrDb;
		edge.m_sDeliveryKey = string.Format("%1:%2:%3:%4:%5", edge.m_iFromId, NodeGeneration(edge.m_iFromId),
			edge.m_iToId, NodeGeneration(edge.m_iToId), kind);
		if (link)
		{
			edge.m_sPortKey = link.m_sPortKey;
			edge.m_iOrigin = link.m_iOrigin;
			edge.m_iRecipient = link.m_iRecipient;
			edge.m_sDeliveryKey += string.Format("/%1/%2:%3/%4:%5", link.m_sPortKey, edge.m_iOrigin, link.m_iOriginGeneration,
				edge.m_iRecipient, link.m_iRecipientGeneration);
		}
		if (ingressIndex >= 0)
		{
			RICON_MeshEdge ingress = m_aEdges[ingressIndex];
			if (ingress.m_iRouteState < 0)
			{
				ingress.m_iRouteState = m_iRouteStateCount;
				m_iRouteStateCount++;
			}
			edge.m_iRouteState = m_iRouteStateCount;
			m_iRouteStateCount++;
			edge.m_iRequiredIngressEdge = ingressIndex;
			edge.m_iRequiredEgressEdge = egressIndex;
			edge.m_sDeliveryKey += string.Format("/%1:%2%3", ingress.m_sDeliveryKey.Length(), ingress.m_sDeliveryKey, m_aEdges[egressIndex].m_sDeliveryKey);
			m_aRackGateways.Insert(m_aEdges.Count());
		}
		else if (link && link.m_bDirected && kind != RICON_EMeshBackboneKind.MEDIA_GATEWAY && !link.m_sPortKey.IsEmpty())
		{
			int portIndex = m_aEdges.Count();
			if (m_mPublishedLegIndices.Contains(link.m_sPortKey)) portIndex = -1;
			m_mPublishedLegIndices.Set(link.m_sPortKey, portIndex);
		}
		if (!link && kind == RICON_EMeshBackboneKind.RADIO_MESH)
			m_mPublishedLegIndices.Set("rf.native." + edge.m_sDeliveryKey, m_aEdges.Count());
		m_mDeliveryEdges.Set(edge.m_sDeliveryKey, edge);
		if (edge.m_iOrigin > 0 && kind == RICON_EMeshBackboneKind.MEDIA_GATEWAY) m_aNetworkGateways.Insert(edge);
		m_aEdges.Insert(edge);
	}

	protected bool HasRequiredLegs(RICON_MeshBackboneLink link)
	{
		return !link.m_sRequiredIngressPortKey.IsEmpty() || !link.m_sRequiredEgressPortKey.IsEmpty();
	}

	protected void AddBackbone(RICON_MeshBackboneLink link, bool bound)
	{
		int a, b;
		if (!m_mIndexById.Find(link.m_iNodeA, a) || !m_mIndexById.Find(link.m_iNodeB, b)) return;
		bool scoped = link.m_iOrigin > 0 && link.m_iRecipient > 0 && link.m_bDirected
			&& link.m_iOriginGeneration > 0 && link.m_iRecipientGeneration > 0
			&& NodeGeneration(link.m_iOrigin) == link.m_iOriginGeneration && NodeGeneration(link.m_iRecipient) == link.m_iRecipientGeneration;
		if ((link.m_iOrigin != 0 || link.m_iRecipient != 0) && !scoped) return;
		if (m_aNodes[a].m_sMeshNetId != m_aNodes[b].m_sMeshNetId
			&& (link.m_eKind != RICON_EMeshBackboneKind.MEDIA_GATEWAY || !scoped)) return;
		int ingressIndex = -1, egressIndex = -1;
		if (bound && (!scoped || link.m_eKind != RICON_EMeshBackboneKind.MEDIA_GATEWAY
			|| !m_mPublishedLegIndices.Find(link.m_sRequiredIngressPortKey, ingressIndex) || ingressIndex < 0
			|| !m_mPublishedLegIndices.Find(link.m_sRequiredEgressPortKey, egressIndex) || egressIndex < 0
			|| m_aEdges[ingressIndex].m_iToIdx != a || m_aEdges[egressIndex].m_iFromIdx != b)) return;
		float latency = Math.Max(0.5, link.m_fLatencyMs);
		AddEdge(a, b, link.m_eKind, latency, link.m_fCapacityBps, 40.0, link, ingressIndex, egressIndex);
		if (!link.m_bDirected) AddEdge(b, a, link.m_eKind, latency, link.m_fCapacityBps, 40.0, link);
	}

	protected void EvaluateRadioEdge(int from, int to, RICON_LinkEvaluator evaluator, RICON_LinkQuery query)
	{
		RICON_MeshNode tx = m_aNodes[from], rx = m_aNodes[to];
		if (!tx.m_bRadioObservationValid || !rx.m_bRadioObservationValid || !RICON_Num.IsFinite(tx.m_fMaxRadioReachM)
			|| !RICON_Num.IsFinite(rx.m_fMaxRadioReachM) || tx.m_fMaxRadioReachM < 0 || rx.m_fMaxRadioReachM < 0) return;
		float distance = vector.Distance(tx.m_vPos, rx.m_vPos);
		if ((tx.m_fMaxRadioReachM > 0 && distance > tx.m_fMaxRadioReachM)
			|| (rx.m_fMaxRadioReachM > 0 && distance > rx.m_fMaxRadioReachM)) return;
		if (!RICON_Num.IsFinite(tx.m_fFrequencyMHz) || tx.m_fFrequencyMHz <= 0
			|| !RICON_Num.IsFinite(rx.m_fFrequencyMHz) || rx.m_fFrequencyMHz <= 0
			|| !RICON_Num.IsFinite(tx.m_fBandwidthHz) || tx.m_fBandwidthHz <= 0
			|| !RICON_Num.IsFinite(rx.m_fBandwidthHz) || rx.m_fBandwidthHz <= 0
			|| !RICON_Num.IsFinite(rx.m_fLocalJamDbm)) return;
		float offsetHz = Math.AbsFloat(tx.m_fFrequencyMHz - rx.m_fFrequencyMHz) * 1000000.0;
		if (tx.m_fBandwidthHz + 2.0 * offsetHz > rx.m_fBandwidthHz) return;

		query.m_vTxPos = tx.m_vPos; query.m_vRxPos = rx.m_vPos;
		query.m_fFrequencyMHz = tx.m_fFrequencyMHz; query.m_fBandwidthHz = rx.m_fBandwidthHz;
		query.m_fTxPowerDbm = tx.m_fTxPowerDbm; query.m_fTxGainDbi = tx.PacketTxGainDbi();
		query.m_fRxGainDbi = rx.PacketRxGainDbi(); query.m_fRxSensitivityDbm = rx.m_fRxSensDbm;
		query.m_fRxNoiseFigureDb = rx.PacketRxNoiseFigureDb();
		query.m_bHasInterference = rx.m_fLocalJamDbm > -300.0;
		query.m_fInterferenceDbm = 0.0;
		if (query.m_bHasInterference) query.m_fInterferenceDbm = rx.m_fLocalJamDbm;
		RICON_LinkBudget budget = evaluator.Evaluate(query);
		if (!budget || !budget.m_bValid || budget.m_fRxPowerDbm < budget.m_fSensitivityDbm
			|| budget.m_fSinrDb < m_fMinRadioSinrDb) return;

		float latency = Math.Clamp(60.0 - 1.5 * Math.Max(0.0, budget.m_fSinrDb - m_fMinRadioSinrDb), 30.0, 60.0);
		RICON_ThroughputResult throughput = RICON_LinkThroughputModel.Evaluate(tx.m_fBandwidthHz, budget.m_fSinrDb, 0.55);
		if (!throughput || !throughput.m_bValid || throughput.m_fEffectiveGoodputBps <= 0) return;
		AddEdge(from, to, RICON_EMeshBackboneKind.RADIO_MESH, latency, throughput.m_fEffectiveGoodputBps, budget.m_fSinrDb);
	}

	bool RebuildTopology(array<ref RICON_MeshNode> nodes, array<ref RICON_MeshBackboneLink> backbones,
		RICON_LinkEvaluator evaluator, string bandId, string modelId)
	{
		m_aNodes.Clear();
		m_aEdges.Clear();
		m_mIndexById.Clear();
		m_mGenerationById.Clear();
		m_mNetworkById.Clear();
		m_mDeliveryEdges.Clear();
		m_mPublishedLegIndices.Clear();
		m_aRackGateways.Clear();
		m_aNetworkGateways.Clear();
		m_iRouteStateCount = 0;
		if (!nodes) return false;

		foreach (RICON_MeshNode n : nodes)
		{
			if (!n || n.m_iNodeId <= 0 || n.m_iGeneration <= 0 || n.m_sMeshNetId.IsEmpty() || m_mGenerationById.Contains(n.m_iNodeId)) continue;
			m_mGenerationById.Set(n.m_iNodeId, n.m_iGeneration);
			m_mNetworkById.Set(n.m_iNodeId, n.m_sMeshNetId);
			if (!n.IsOperational()) continue;
			m_mIndexById.Set(n.m_iNodeId, m_aNodes.Count());
			m_aNodes.Insert(n);
		}

		// 1. Динамические беспроводные рёбра между узлами одной сети MeshNetID через физический evaluator
		RICON_LinkQuery q = new RICON_LinkQuery();
		q.m_fRxNoiseFigureDb = 6.0;
		q.m_bHasRxSensitivity = true;
		q.m_sBandId = bandId;
		q.m_sModelId = modelId;
		q.m_sNoiseEnvironmentId = "none";
		q.m_sIntelligibilityModelId = RICON_LinearTestIntelligibility.MODEL_ID;

		int nCount = m_aNodes.Count();
		m_iRouteStateCount = nCount;
		for (int i = 0; evaluator && i < nCount; i++)
		{
			RICON_MeshNode a = m_aNodes[i];
			if (!a.m_bHasPacketRadio) continue;
			for (int j = i + 1; j < nCount; j++)
			{
				RICON_MeshNode b = m_aNodes[j];
				if (!b.m_bHasPacketRadio || a.m_sMeshNetId != b.m_sMeshNetId) continue;

				EvaluateRadioEdge(i, j, evaluator, q);
				EvaluateRadioEdge(j, i, evaluator, q);
			}
		}

		// 2. Гибридные магистрали (кабель, ВОЛС, лазер, Wi-Fi мост, спутник — Ф-14)
		if (backbones)
		{
			foreach (RICON_MeshBackboneLink bb : backbones)
				if (bb && bb.IsUsable() && !HasRequiredLegs(bb)) AddBackbone(bb, false);
			foreach (RICON_MeshBackboneLink bridge : backbones)
				if (bridge && bridge.IsUsable() && HasRequiredLegs(bridge)) AddBackbone(bridge, true);
		}
		return true;
	}

	protected void RelaxRouteEdge(int edgeIndex, int from, int nextOffset, int payloadBytes, int originId, int dstId,
		array<float> dist, array<int> prevEdge, array<int> prevState)
	{
		if (dist[from] > 1e11) return;
		RICON_MeshEdge edge = m_aEdges[edgeIndex];
		if (edge.m_iFromId != originId && !m_aNodes[edge.m_iFromIdx].m_bCanForward) return;
		if (edge.m_iOrigin > 0 && (edge.m_iOrigin != originId || edge.m_iRecipient != dstId)) return;
		if (edge.m_iRequiredEgressEdge >= 0 && edge.m_iToId == dstId) return;
		float candidate = dist[from] + edge.m_fLatencyMs;
		if (payloadBytes > 0) candidate = dist[from] + Math.Ceil(edge.m_fLatencyMs) + edge.TransmissionMs(payloadBytes);

		if (edge.m_iRouteState >= 0)
		{
			int tagged = nextOffset + edge.m_iRouteState;
			if (candidate < dist[tagged])
			{
				dist[tagged] = candidate;
				prevEdge[tagged] = edgeIndex;
				prevState[tagged] = from;
			}
		}
		// После шлюза право на продолжение даёт только его выходное ребро.
		if (edge.m_iRequiredEgressEdge >= 0) return;
		int to = nextOffset + edge.m_iToIdx;
		if (candidate < dist[to])
		{
			dist[to] = candidate;
			prevEdge[to] = edgeIndex;
			prevState[to] = from;
		}
	}

	RICON_MeshRoute FindRoute(int srcId, int dstId, int maxHops = 8, int payloadBytes = 0, int originId = 0, string previousKey = "")
	{
		RICON_MeshRoute route = new RICON_MeshRoute();
		route.m_iSrcId = srcId;
		route.m_iDstId = dstId;

		int srcIdx, dstIdx;
		if (!m_mIndexById.Find(srcId, srcIdx) || !m_mIndexById.Find(dstId, dstIdx))
			return route;
		if (originId == 0) originId = srcId;
		if (m_aNodes[srcIdx].m_sMeshNetId != m_aNodes[dstIdx].m_sMeshNetId && !HasGateway(originId, dstId)) return route;
		RICON_MeshEdge arriving;
		if (!previousKey.IsEmpty())
		{
			arriving = m_mDeliveryEdges.Get(previousKey);
			if (!arriving || arriving.m_iToIdx != srcIdx) return route;
		}
		if (srcId == dstId)
		{
			if (arriving && arriving.m_iRequiredEgressEdge >= 0) return route;
			route.m_bFound = true;
			route.m_aHops.Insert(srcId);
			return route;
		}

		int hopsLimit = Math.Clamp(maxHops, 1, Math.Clamp(m_iMaxHops, 1, 8));
		int n = m_aNodes.Count();
		int states = m_iRouteStateCount;
		array<float> dist = {};
		array<int> prevEdge = {};
		array<int> prevState = {};
		for (int k = 0; k < states * (hopsLimit + 1); k++)
		{
			dist.Insert(1e12);
			prevEdge.Insert(-1);
			prevState.Insert(-1);
		}
		if (!arriving || arriving.m_iRequiredEgressEdge < 0) dist[srcIdx] = 0.0;
		if (arriving && arriving.m_iRouteState >= 0) dist[arriving.m_iRouteState] = 0.0;

		// Для каждого числа переходов храним обычные состояния узлов и точные входы шлюзов.
		int best = -1, bestHops;
		for (int hops = 1; hops <= hopsLimit; hops++)
		{
			int previousOffset = (hops - 1) * states;
			int nextOffset = hops * states;
			for (int ei = 0; ei < m_aEdges.Count(); ei++)
			{
				RICON_MeshEdge edge = m_aEdges[ei];
				int fromState = edge.m_iFromIdx;
				if (edge.m_iRequiredIngressEdge >= 0) fromState = m_aEdges[edge.m_iRequiredIngressEdge].m_iRouteState;
				RelaxRouteEdge(ei, previousOffset + fromState, nextOffset, payloadBytes, originId, dstId, dist, prevEdge, prevState);
			}
			foreach (int gatewayIndex : m_aRackGateways)
			{
				RICON_MeshEdge gateway = m_aEdges[gatewayIndex];
				RelaxRouteEdge(gateway.m_iRequiredEgressEdge, previousOffset + gateway.m_iRouteState, nextOffset,
					payloadBytes, originId, dstId, dist, prevEdge, prevState);
			}
			int target = nextOffset + dstIdx;
			if (prevEdge[target] >= 0 && (best == -1 || dist[target] < dist[best]))
			{
				best = target;
				bestHops = hops;
			}
		}
		if (best == -1) return route;

		array<int> revHops = {};
		array<int> revEdges = {};
		int currentState = best;
		for (int depth = bestHops; depth > 0; depth--)
		{
			int previous = prevEdge[currentState];
			if (previous < 0 || prevState[currentState] < 0) return route;
			revHops.Insert(m_aEdges[previous].m_iToId);
			revEdges.Insert(previous);
			currentState = prevState[currentState];
		}
		if (currentState != srcIdx && (!arriving || currentState != arriving.m_iRouteState)) return route;
		revHops.Insert(srcId);

		float minCap = 1e12;
		int radioHops = 0;
		bool usesBackbone = false;
		for (int r = revHops.Count() - 1; r >= 0; r--)
			route.m_aHops.Insert(revHops[r]);
		for (int re = revEdges.Count() - 1; re >= 0; re--)
		{
			RICON_MeshEdge stepEdge = m_aEdges[revEdges[re]];
			if (payloadBytes > 0) route.m_aEdges.Insert(stepEdge);
			if (stepEdge.m_fCapacityBps < minCap) minCap = stepEdge.m_fCapacityBps;
			if (stepEdge.m_eKind == RICON_EMeshBackboneKind.RADIO_MESH) radioHops++;
			else usesBackbone = true;
		}

		route.m_bFound = true;
		route.m_iHopCount = route.m_aHops.Count() - 1;
		route.m_fTotalLatencyMs = dist[best];
		route.m_bUsesBackbone = usesBackbone;
		// Полудуплексная просадка полосы в многопрыжковой радиоцепочке (Ф-13)
		float radioShareDiv = 1.0 + 0.5 * Math.Max(0, radioHops - 1);
		route.m_fEffectiveThroughputBps = minCap / radioShareDiv;
		route.m_iReconvergeTimeMs = Math.Clamp(500 + n * 40, 500, 1500);
		return route;
	}

	int CountClusters(string meshNetId)
	{
		int n = m_aNodes.Count();
		if (n == 0) return 0;
		array<bool> visited = {};
		for (int i = 0; i < n; i++) visited.Insert(false);

		int clusters = 0;
		for (int start = 0; start < n; start++)
		{
			if (visited[start] || m_aNodes[start].m_sMeshNetId != meshNetId) continue;
			clusters++;
			visited[start] = true;
			array<int> q = {start};
			int head = 0;
			while (head < q.Count())
			{
				int u = q[head];
				head++;
				foreach (RICON_MeshEdge edge : m_aEdges)
				{
					// Count physical clusters by weak connectivity. Payload reachability is directed.
					int peer = -1;
					if (edge.m_iFromIdx == u) peer = edge.m_iToIdx;
					else if (edge.m_iToIdx == u) peer = edge.m_iFromIdx;
					if (peer < 0 || visited[peer] || m_aNodes[peer].m_sMeshNetId != meshNetId || edge.m_iOrigin > 0) continue;
					visited[peer] = true;
					q.Insert(peer);
				}
			}
		}
		return clusters;
	}

	bool AreInSameCluster(int nodeA, int nodeB)
	{
		RICON_MeshRoute r = FindRoute(nodeA, nodeB, m_iMaxHops);
		if (!r || !r.m_bFound) return false;
		r = FindRoute(nodeB, nodeA, m_iMaxHops);
		return r && r.m_bFound;
	}

	//! Обновление нагрузки транзита и ускоренный разряд АКБ промежуточных узлов (Ф-13).
	static void StepBattery(array<ref RICON_MeshNode> nodes, array<ref RICON_MeshRoute> activeRoutes, float dtSec)
	{
		if (!nodes || !RICON_Num.IsFinite(dtSec) || dtSec <= 0.0) return;
		map<int, int> transitCounts = new map<int, int>();
		if (activeRoutes)
		{
			foreach (RICON_MeshRoute r : activeRoutes)
			{
				if (!r || !r.m_bFound || r.m_aHops.Count() < 3) continue;
				for (int i = 1; i < r.m_aHops.Count() - 1; i++)
				{
					int midId = r.m_aHops[i];
					int cur = 0;
					transitCounts.Find(midId, cur);
					transitCounts.Set(midId, cur + 1);
				}
			}
		}

		foreach (RICON_MeshNode node : nodes)
		{
			if (!node || !node.IsOperational()) continue;
			int load = 0;
			transitCounts.Find(node.m_iNodeId, load);
			node.m_iTransitLoad = load;
			float drain = (node.m_fBaseDrainPctPerSec + node.m_fTransitDrainPctPerSec * load) * dtSec;
			node.m_fBatteryPct = Math.Clamp(node.m_fBatteryPct - Math.Max(0.0, drain), 0.0, 100.0);
		}
	}
}
