enum RICON_EMeshOffer
{
	ACCEPTED,
	INVALID,
	EXPIRED,
	DUPLICATE,
	FULL
}

//! Доменный допуск проверяется при принятии и до каждого шага доставки.
class RICON_MeshPacketGuard
{
	bool Permits(int source, int sourceGeneration, int destination, int destinationGeneration, int nowMs) { return false; }
}

class RICON_MeshDelivery
{
	int m_iSource, m_iDestination, m_iSequence;
	int m_iSourceGeneration, m_iDestinationGeneration;
	int m_iOfferedAtMs, m_iDeliveredAtMs;
	string m_sNetwork, m_sDestinationNetwork;
	ref array<int> m_aPayload = {};
	ref array<int> m_aHops = {};
	ref array<string> m_aEdgeKeys = {};
}

class RICON_MeshPendingPacket
{
	ref RICON_MeshDelivery m_Result = new RICON_MeshDelivery();
	int m_iDeadlineMs, m_iHolderGeneration;
	int m_iTxEndMs, m_iArrivalMs;
	bool m_bRouteSearched;
	int m_iRouteStep;
	ref RICON_MeshRoute m_Route;
	ref RICON_MeshEdge m_Edge;
	ref RICON_MeshPacketGuard m_Guard;

	void Restart()
	{
		m_Result.m_aHops.Clear();
		m_Result.m_aEdgeKeys.Clear();
		m_Result.m_aHops.Insert(m_Result.m_iSource);
		m_iHolderGeneration = m_Result.m_iSourceGeneration;
		m_bRouteSearched = false;
		m_Route = null;
		m_iArrivalMs = 0;
		m_Edge = null;
	}
}

//! Очередь хранит принятый payload до доставки или истечения TTL. Время и топологию подаёт один владелец.
class RICON_MeshDeliveryQueue
{
	static const int CONTRACT_VERSION = 1;
	static const int MAX_TTL_MS = 60000;
	protected ref RICON_MeshRouter m_Router = new RICON_MeshRouter();

	RICON_PortLinkResult ReadPacketRadio(int from, int to) { return m_Router.ReadPacketRadio(from, to); }
	protected ref array<ref RICON_MeshPendingPacket> m_aPending = {};
	protected ref map<string, int> m_mSeenUntil = new map<string, int>();
	protected ref map<string, int> m_mLinkReady = new map<string, int>();
	protected ref map<int, int> m_mRadioReady = new map<int, int>();
	protected ref map<string, ref RICON_MeshRoute> m_mRoutes = new map<string, ref RICON_MeshRoute>();
	protected int m_iPacketLimit, m_iByteLimit, m_iHistoryLimit;
	protected int m_iNowMs, m_iPendingBytes, m_iExpired, m_iRevoked, m_iRestarts;
	protected int m_iNextHistoryExpiryMs = int.MAX;

	void RICON_MeshDeliveryQueue(int packetLimit = 256, int byteLimit = 262144, int historyLimit = 2048)
	{
		m_iPacketLimit = packetLimit;
		m_iByteLimit = byteLimit;
		m_iHistoryLimit = historyLimit;
	}

	int PendingCount() { return m_aPending.Count(); }
	int PendingBytes() { return m_iPendingBytes; }
	int ExpiredCount() { return m_iExpired; }
	int RevokedCount() { return m_iRevoked; }
	int RestartCount() { return m_iRestarts; }
	int NowMs() { return m_iNowMs; }

	bool PathCurrent(RICON_MeshDelivery delivery)
	{
		return delivery && m_Router.CanEndPathAt(LastEdgeKey(delivery)) && PrefixCurrent(delivery);
	}

	protected string LastEdgeKey(RICON_MeshDelivery delivery)
	{
		if (delivery.m_aEdgeKeys.IsEmpty()) return "";
		return delivery.m_aEdgeKeys[delivery.m_aEdgeKeys.Count() - 1];
	}

	protected bool PrefixCurrent(RICON_MeshDelivery delivery)
	{
		string previous;
		foreach (string key : delivery.m_aEdgeKeys)
		{
			if (!m_Router.PathStepCurrent(previous, key)) return false;
			previous = key;
		}
		for (int i = 1; i < delivery.m_aHops.Count(); i++)
		{
			int node = delivery.m_aHops[i];
			if (node != delivery.m_iDestination && !m_Router.CanForward(node)) return false;
		}
		return true;
	}

	// Новое наблюдение действует с указанного времени. Уже начатые переходы сверяются с новым графом до выдачи.
	bool RebuildTopology(array<ref RICON_MeshNode> nodes, array<ref RICON_MeshBackboneLink> backbones,
		RICON_LinkEvaluator evaluator, string bandId, string modelId, int observedMs = -1)
	{
		if (observedMs < -1 || (observedMs >= 0 && observedMs < m_iNowMs)) return false;
		if (observedMs >= 0) m_iNowMs = observedMs;
		bool valid = m_Router.RebuildTopology(nodes, backbones, evaluator, bandId, modelId);
		m_mLinkReady.Clear();
		m_mRadioReady.Clear();
		m_mRoutes.Clear();
		for (int i = 0; i < m_aPending.Count(); )
		{
			RICON_MeshPendingPacket packet = m_aPending[i];
			RICON_MeshDelivery result = packet.m_Result;
			if (EndpointChanged(result.m_iSource, result.m_iSourceGeneration, result.m_sNetwork)
				|| EndpointChanged(result.m_iDestination, result.m_iDestinationGeneration, result.m_sDestinationNetwork))
			{
				m_iRevoked++;
				Remove(i);
				continue;
			}
			i++;
			packet.m_Route = null;
			if (!PrefixCurrent(result))
			{
				Restart(packet);
				continue;
			}
			if (result.m_sNetwork != result.m_sDestinationNetwork && !m_Router.HasGateway(result.m_iSource, result.m_iDestination))
			{
				packet.Restart();
				continue;
			}
			if (packet.m_iArrivalMs == 0)
			{
				packet.m_bRouteSearched = false;
				packet.m_Edge = null;
				continue;
			}
			RICON_MeshEdge edge = packet.m_Edge;
			if (!m_Router.PathStepCurrent(LastEdgeKey(result), edge.m_sDeliveryKey)
				|| (edge.m_iToId != result.m_iDestination && !m_Router.CanForward(edge.m_iToId)))
			{
				Restart(packet);
				continue;
			}
			if (packet.m_iTxEndMs > m_iNowMs) Reserve(edge, packet.m_iTxEndMs);
		}
		return valid;
	}

	RICON_EMeshOffer Offer(int source, int sourceGeneration, int destination, int destinationGeneration,
		int sequence, int expiresAtMs, array<int> payload, RICON_MeshPacketGuard guard = null)
	{
		if (expiresAtMs <= m_iNowMs) return RICON_EMeshOffer.EXPIRED;
		if (expiresAtMs - m_iNowMs > MAX_TTL_MS || source == destination || sequence < 0 || !payload || payload.IsEmpty())
			return RICON_EMeshOffer.INVALID;
		string network = m_Router.NodeNetwork(source);
		string destinationNetwork = m_Router.NodeNetwork(destination);
		if (sourceGeneration <= 0 || destinationGeneration <= 0 || sourceGeneration != m_Router.NodeGeneration(source)
			|| destinationGeneration != m_Router.NodeGeneration(destination)
			|| (network != destinationNetwork && !m_Router.HasGateway(source, destination)))
			return RICON_EMeshOffer.INVALID;
		if (guard && !guard.Permits(source, sourceGeneration, destination, destinationGeneration, m_iNowMs)) return RICON_EMeshOffer.INVALID;
		string key = string.Format("%1:%2:%3:%4:%5", source, sourceGeneration, destination, destinationGeneration, sequence);
		if (m_mSeenUntil.Contains(key)) return RICON_EMeshOffer.DUPLICATE;
		if (m_aPending.Count() >= m_iPacketLimit || payload.Count() > m_iByteLimit - m_iPendingBytes
			|| m_mSeenUntil.Count() >= m_iHistoryLimit) return RICON_EMeshOffer.FULL;
		foreach (int value : payload)
		{
			if (value < 0 || value > 255) return RICON_EMeshOffer.INVALID;
		}

		RICON_MeshPendingPacket packet = new RICON_MeshPendingPacket();
		RICON_MeshDelivery result = packet.m_Result;
		result.m_iSource = source;
		result.m_iDestination = destination;
		result.m_iSourceGeneration = sourceGeneration;
		result.m_iDestinationGeneration = destinationGeneration;
		result.m_iSequence = sequence;
		result.m_iOfferedAtMs = m_iNowMs;
		result.m_sNetwork = network;
		result.m_sDestinationNetwork = destinationNetwork;
		result.m_aPayload.InsertAll(payload);
		packet.m_iDeadlineMs = expiresAtMs;
		packet.m_Guard = guard;
		packet.Restart();
		m_aPending.Insert(packet);
		m_iPendingBytes += payload.Count();
		// У повтора тот же абсолютный дедлайн. Храним ключ и после доставки до конца этого окна.
		m_mSeenUntil.Set(key, expiresAtMs);
		if (expiresAtMs < m_iNextHistoryExpiryMs) m_iNextHistoryExpiryMs = expiresAtMs;
		return RICON_EMeshOffer.ACCEPTED;
	}

	bool Advance(int nowMs, notnull array<ref RICON_MeshDelivery> delivered)
	{
		if (nowMs < m_iNowMs) return false;
		while (true)
		{
			int nextMs = nowMs;
			for (int i = 0; i < m_aPending.Count(); )
			{
				RICON_MeshPendingPacket packet = m_aPending[i];
				if (packet.m_iDeadlineMs <= m_iNowMs)
				{
					m_iExpired++;
					Remove(i);
					continue;
				}
				RICON_MeshDelivery result = packet.m_Result;
				if (packet.m_Guard && !packet.m_Guard.Permits(result.m_iSource, result.m_iSourceGeneration,
					result.m_iDestination, result.m_iDestinationGeneration, m_iNowMs))
				{
					m_iRevoked++;
					Remove(i);
					continue;
				}
				if (Process(packet, nextMs))
				{
					delivered.Insert(packet.m_Result);
					Remove(i);
					continue;
				}
				if (packet.m_iDeadlineMs < nextMs) nextMs = packet.m_iDeadlineMs;
				i++;
			}
			if (m_iNowMs == nowMs) break;
			m_iNowMs = nextMs;
		}
		if (m_iNowMs >= m_iNextHistoryExpiryMs) SweepHistory();
		return true;
	}

	protected bool Process(RICON_MeshPendingPacket packet, inout int nextMs)
	{
		RICON_MeshDelivery result = packet.m_Result;
		if (packet.m_iArrivalMs > m_iNowMs)
		{
			if (packet.m_iArrivalMs < nextMs) nextMs = packet.m_iArrivalMs;
			return false;
		}
		if (packet.m_iArrivalMs > 0)
		{
			int id = packet.m_Edge.m_iToId;
			result.m_aHops.Insert(id);
			result.m_aEdgeKeys.Insert(packet.m_Edge.m_sDeliveryKey);
			if (id == result.m_iDestination)
			{
				result.m_iDeliveredAtMs = m_iNowMs;
				return true;
			}
			packet.m_iHolderGeneration = m_Router.NodeGeneration(id);
			packet.m_iArrivalMs = 0;
			packet.m_Edge = null;
			packet.m_iRouteStep++;
			packet.m_bRouteSearched = packet.m_Route && packet.m_iRouteStep < packet.m_Route.m_aEdges.Count();
			if (packet.m_bRouteSearched) packet.m_Edge = packet.m_Route.m_aEdges[packet.m_iRouteStep];
		}

		if (!packet.m_bRouteSearched) ResolveNextEdge(packet);
		RICON_MeshEdge edge = packet.m_Edge;
		if (!edge) return false;
		int ready = ReadyAt(edge);
		if (ready > m_iNowMs)
		{
			if (ready < nextMs) nextMs = ready;
			return false;
		}
		float txMs = edge.TransmissionMs(result.m_aPayload.Count());
		float latencyMs = Math.Ceil(edge.m_fLatencyMs);
		if (txMs + latencyMs >= packet.m_iDeadlineMs - m_iNowMs) return false;
		packet.m_iTxEndMs = m_iNowMs + (int)txMs;
		packet.m_iArrivalMs = packet.m_iTxEndMs + (int)latencyMs;
		Reserve(edge, packet.m_iTxEndMs);
		if (packet.m_iArrivalMs < nextMs) nextMs = packet.m_iArrivalMs;
		return false;
	}

	protected void ResolveNextEdge(RICON_MeshPendingPacket packet)
	{
		RICON_MeshDelivery result = packet.m_Result;
		int holder = result.m_aHops[result.m_aHops.Count() - 1];
		int remainingHops = m_Router.m_iMaxHops - (result.m_aHops.Count() - 1);
		RICON_MeshRoute route;
		if (remainingHops > 0 && m_Router.NodeGeneration(holder) == packet.m_iHolderGeneration)
			route = CachedRoute(holder, result.m_iDestination, remainingHops, result.m_aPayload.Count(), result.m_iSource, LastEdgeKey(result));
		if ((!route || !route.m_bFound) && holder != result.m_iSource)
		{
			Restart(packet);
			route = CachedRoute(result.m_iSource, result.m_iDestination, m_Router.m_iMaxHops, result.m_aPayload.Count(), result.m_iSource);
		}
		packet.m_Edge = null;
		packet.m_iRouteStep = 0;
		packet.m_Route = route;
		if (route && !route.m_aEdges.IsEmpty()) packet.m_Edge = route.m_aEdges[0];
		packet.m_bRouteSearched = true;
	}

	protected RICON_MeshRoute CachedRoute(int source, int destination, int hops, int bytes, int origin, string previousKey = "")
	{
		string key = string.Format("%1:%2:%3:%4:%5", source, destination, hops, bytes, origin) + "/" + previousKey;
		RICON_MeshRoute route = m_mRoutes.Get(key);
		if (route) return route;
		route = m_Router.FindRoute(source, destination, hops, bytes, origin, previousKey);
		if (m_mRoutes.Count() < m_iHistoryLimit) m_mRoutes.Set(key, route);
		return route;
	}

	protected bool EndpointChanged(int id, int generation, string network)
	{
		int current = m_Router.NodeGeneration(id);
		return current > 0 && (current != generation || m_Router.NodeNetwork(id) != network);
	}

	protected void Restart(RICON_MeshPendingPacket packet)
	{
		packet.Restart();
		m_iRestarts++;
	}

	protected int ReadyAt(RICON_MeshEdge edge)
	{
		if (SharesRadio(edge))
		{
			int from = m_mRadioReady.Get(edge.m_iFromId);
			int to = m_mRadioReady.Get(edge.m_iToId);
			if (from > to) return from;
			return to;
		}
		return m_mLinkReady.Get(edge.m_sDeliveryKey);
	}

	protected void Reserve(RICON_MeshEdge edge, int untilMs)
	{
		if (SharesRadio(edge))
		{
			if (untilMs > m_mRadioReady.Get(edge.m_iFromId)) m_mRadioReady.Set(edge.m_iFromId, untilMs);
			if (untilMs > m_mRadioReady.Get(edge.m_iToId)) m_mRadioReady.Set(edge.m_iToId, untilMs);
		}
		else if (untilMs > m_mLinkReady.Get(edge.m_sDeliveryKey))
			m_mLinkReady.Set(edge.m_sDeliveryKey, untilMs);
	}

	protected bool SharesRadio(RICON_MeshEdge edge)
	{
		return edge.m_eKind == RICON_EMeshBackboneKind.RADIO_MESH || edge.m_eKind == RICON_EMeshBackboneKind.PACKET_RADIO || edge.m_eKind == RICON_EMeshBackboneKind.WIFI_BRIDGE
			|| edge.m_eKind == RICON_EMeshBackboneKind.BLUETOOTH_LINK;
	}

	protected void Remove(int index)
	{
		m_iPendingBytes -= m_aPending[index].m_Result.m_aPayload.Count();
		m_aPending.RemoveOrdered(index);
	}

	protected void SweepHistory()
	{
		array<string> expired = {};
		m_iNextHistoryExpiryMs = int.MAX;
		foreach (string key, int deadline : m_mSeenUntil)
		{
			if (deadline <= m_iNowMs) expired.Insert(key);
			else if (deadline < m_iNextHistoryExpiryMs) m_iNextHistoryExpiryMs = deadline;
		}
		foreach (string keyToRemove : expired) m_mSeenUntil.Remove(keyToRemove);
	}
}
