//! Автотесты самоорганизующегося Mesh / MANET (Ф-12), самовосстановления/кластеров/АКБ (Ф-13) и гибридных магистралей (Ф-14).

class RICON_MeshMountainSource : RICON_HeightSource
{
	float m_fPeakX;
	float m_fHalfX;
	float m_fHalfZ;
	float m_fPeakHeightM;

	void RICON_MeshMountainSource(float peakX = 500.0, float halfX = 200.0, float halfZ = 150.0, float peakHeightM = 130.0)
	{
		m_fPeakX = peakX;
		m_fHalfX = halfX;
		m_fHalfZ = halfZ;
		m_fPeakHeightM = peakHeightM;
	}

	override bool TryGetHeight(float x, float z, out float heightM)
	{
		float dx = Math.AbsFloat(x - m_fPeakX);
		float dz = Math.AbsFloat(z);
		if (dx < m_fHalfX && dz < m_fHalfZ && m_fHalfX > 0.0 && m_fHalfZ > 0.0)
		{
			float fx = 1.0 - dx / m_fHalfX;
			float fz = 1.0 - dz / m_fHalfZ;
			heightM = m_fPeakHeightM * fx * fz;
		}
		else
		{
			heightM = 0.0;
		}
		return true;
	}
}

class RICON_MeshNetworkFixtures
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
			if (m_sFirstFailure.IsEmpty()) m_sFirstFailure = label;
			PrintFormat("[RICON_MESH_TEST] FAIL: %1", label);
		}
	}

	protected static RICON_MeshNode MakeNode(int id, vector pos, string netId = "alpha", float txDbm = 33.0)
	{
		RICON_MeshNode n = new RICON_MeshNode(id, netId, RICON_EMeshNodeKind.HANDHELD_RADIO, pos);
		n.m_bCanForward = true;
		n.m_fTxPowerDbm = txDbm;
		n.m_fRxSensDbm = -95.0;
		return n;
	}

	protected static void Case1_F12_MultiHopAroundMountain()
	{
		// Широкий хребет в центре (x=300..700, |z|<280, высота 180 м) перекрывает прямой путь 1->4 и хорды 1->3 / 2->4
		RICON_MeshMountainSource mtn = new RICON_MeshMountainSource(500.0, 200.0, 280.0, 180.0);
		RICON_WorldProfileProvider prov = new RICON_WorldProfileProvider(mtn);
		RICON_CompositePropagationModel model = new RICON_CompositePropagationModel(
			RICON_CompositePropagationModel.CreateDefaultTerrainConfig(), prov, null);
		model.SetForcedTimeMs(1000);
		RICON_WirelessLinkEvaluator eval = new RICON_WirelessLinkEvaluator(
			"mesh_uhf", model, new RICON_NoiseModel(), new RICON_LinearTestIntelligibility(-15, 15, 0.8, 0.5));

		// Проверяем, что без промежуточных узлов связи между 1 и 4 через гору нет
		array<ref RICON_MeshNode> directOnly = {
			MakeNode(1, Vector(0, 2, 0), "alpha", 25.0),
			MakeNode(4, Vector(1000, 2, 0), "alpha", 25.0)
		};
		ref RICON_MeshRouter router = new RICON_MeshRouter();
		router.RebuildTopology(directOnly, null, eval, "mesh_uhf", RICON_CompositePropagationModel.MODEL_ID);
		RICON_MeshRoute blocked = router.FindRoute(1, 4);
		Expect(!blocked.m_bFound, "f12_direct_blocked_by_mountain");

		// Выкладываем цепочку узлов/маяков в обход хребта (z = +340 м): маршрут 1 -> 2 -> 3 -> 4 (3 прыжка)
		array<ref RICON_MeshNode> aroundNodes = {
			MakeNode(1, Vector(0, 2, 0), "alpha", 25.0),
			MakeNode(2, Vector(300, 2, 340), "alpha", 25.0),
			MakeNode(3, Vector(700, 2, 340), "alpha", 25.0),
			MakeNode(4, Vector(1000, 2, 0), "alpha", 25.0),
			MakeNode(99, Vector(50, 2, 50), "other_net", 25.0)
		};
		aroundNodes[1].m_eKind = RICON_EMeshNodeKind.DROPPABLE_BEACON;
		aroundNodes[2].m_eKind = RICON_EMeshNodeKind.VEHICLE_NODE;

		router.RebuildTopology(aroundNodes, null, eval, "mesh_uhf", RICON_CompositePropagationModel.MODEL_ID);
		RICON_MeshRoute r = router.FindRoute(1, 4);
		PrintFormat("[RICON_MESH_PROBE] Case1 found=%1 hops=%2 lat=%3 tp=%4", r.m_bFound, r.m_iHopCount, r.m_fTotalLatencyMs, r.m_fEffectiveThroughputBps);
		Expect(r.m_bFound && r.m_iHopCount == 3 && r.m_aHops.Count() == 4, "f12_multihop_bypasses_mountain");
		Expect(r.m_aHops.Count() == 4 && r.m_aHops[0] == 1 && r.m_aHops[1] == 2 && r.m_aHops[2] == 3 && r.m_aHops[3] == 4, "f12_exact_hop_chain");
		// Чужой MeshNetID изолирован
		Expect(!router.FindRoute(1, 99).m_bFound, "f12_isolates_foreign_net_id");
	}

	protected static void Case2_F13_LatencyThroughputSelfHealClustersAndBattery()
	{
		// Хребет (500,400) закрывает прямой линк 1<->4 и все диагонали 1<->3, 2<->4, 1<->6, 5<->4;
		// северная (2->3, z=+350) и южная (5->6, z=-390) дуги полностью огибают основание горы [180..820] x [-320..320]
		RICON_MeshMountainSource mtn = new RICON_MeshMountainSource(500.0, 400.0, 320.0, 320.0);
		RICON_WorldProfileProvider prov = new RICON_WorldProfileProvider(mtn);
		RICON_CompositePropagationModel model = new RICON_CompositePropagationModel(
			RICON_CompositePropagationModel.CreateDefaultTerrainConfig(), prov, null);
		model.SetForcedTimeMs(2000);
		RICON_WirelessLinkEvaluator eval = new RICON_WirelessLinkEvaluator(
			"mesh_uhf", model, new RICON_NoiseModel(), new RICON_LinearTestIntelligibility(-15, 15, 0.8, 0.5));

		// Северная ветка ближе и мощнее (24 дБм) -> выбирается первой; южная (18 дБм) -> резерв
		array<ref RICON_MeshNode> nodes = {
			MakeNode(1, Vector(0, 2, 0), "alpha", 24.0),
			MakeNode(2, Vector(150, 2, 350), "alpha", 24.0),
			MakeNode(3, Vector(850, 2, 350), "alpha", 24.0),
			MakeNode(4, Vector(1000, 2, 0), "alpha", 24.0),
			MakeNode(5, Vector(150, 2, -390), "alpha", 18.0),
			MakeNode(6, Vector(850, 2, -390), "alpha", 18.0)
		};

		ref RICON_MeshRouter router = new RICON_MeshRouter();
		router.RebuildTopology(nodes, null, eval, "mesh_uhf", RICON_CompositePropagationModel.MODEL_ID);
		RICON_MeshRoute oneHop = router.FindRoute(2, 3);
		RICON_MeshRoute threeHop = router.FindRoute(1, 4);
		PrintFormat("[RICON_MESH_PROBE] Case2 1hopLat=%1 tp1=%2 | 3hop=%3 hops=%4 lat3=%5 tp3=%6",
			oneHop.m_fTotalLatencyMs, oneHop.m_fEffectiveThroughputBps,
			threeHop.m_bFound, threeHop.m_iHopCount, threeHop.m_fTotalLatencyMs, threeHop.m_fEffectiveThroughputBps);

		Expect(oneHop.m_bFound && oneHop.m_fTotalLatencyMs >= 30.0 && oneHop.m_fTotalLatencyMs <= 60.0, "f13_1hop_latency_30_60ms");
		Expect(threeHop.m_bFound && threeHop.m_iHopCount == 3 && threeHop.m_fTotalLatencyMs > oneHop.m_fTotalLatencyMs * 2.0, "f13_multihop_latency_accumulates");
		Expect(threeHop.m_fEffectiveThroughputBps < oneHop.m_fEffectiveThroughputBps, "f13_throughput_degrades_with_hops");
		Expect(threeHop.m_iReconvergeTimeMs >= 500 && threeHop.m_iReconvergeTimeMs <= 1500, "f13_reconverge_budget");

		// Гибель узла 2 -> автоматическое перестроение маршрута через резервный южный обход (5->6)
		nodes[1].m_bAlive = false;
		router.RebuildTopology(nodes, null, eval, "mesh_uhf", RICON_CompositePropagationModel.MODEL_ID);
		RICON_MeshRoute healed = router.FindRoute(1, 4);
		Expect(healed.m_bFound && healed.m_aHops.Find(5) >= 0 && healed.m_aHops.Find(2) < 0, "f13_self_heals_via_backup");

		// Помеха на приёмнике 5 блокирует путь 1 -> 4. Исходящие рёбра узла могут оставаться доступны.
		nodes[4].m_fLocalJamDbm = -40.0;
		router.RebuildTopology(nodes, null, eval, "mesh_uhf", RICON_CompositePropagationModel.MODEL_ID);
		Expect(!router.FindRoute(1, 4).m_bFound && !router.AreInSameCluster(1, 4), "f13_forward_and_mutual_paths_lost_under_jam");

		nodes[4].m_fLocalJamDbm = -999.0;
		router.RebuildTopology(nodes, null, eval, "mesh_uhf", RICON_CompositePropagationModel.MODEL_ID);
		Expect(router.CountClusters("alpha") == 1 && router.AreInSameCluster(1, 4), "f13_cluster_merge_on_recovery");

		// Ускоренный разряд АКБ транзитного узла по сравнению с конечными
		nodes[1].m_bAlive = true;
		router.RebuildTopology(nodes, null, eval, "mesh_uhf", RICON_CompositePropagationModel.MODEL_ID);
		RICON_MeshRoute activeRoute = router.FindRoute(1, 4);
		Expect(activeRoute.m_bFound && activeRoute.m_aHops.Count() >= 3, "f13_transit_route_exists");
		if (!activeRoute.m_bFound || activeRoute.m_aHops.Count() < 3) return;
		array<ref RICON_MeshRoute> activeList = {activeRoute};
		RICON_MeshRouter.StepBattery(nodes, activeList, 100.0);
		int transitId = activeRoute.m_aHops[1];
		float transitBat = 100.0;
		foreach (RICON_MeshNode nd : nodes)
		{
			if (nd.m_iNodeId == transitId) transitBat = nd.m_fBatteryPct;
		}
		Expect(transitBat < nodes[0].m_fBatteryPct && nodes[0].m_fBatteryPct < 100.0, "f13_transit_node_drains_faster");
	}

	protected static void Case3_F14_HybridBackbone()
	{
		RICON_MeshMountainSource flat = new RICON_MeshMountainSource(500.0, 200.0, 150.0, 0.0);
		RICON_WorldProfileProvider prov = new RICON_WorldProfileProvider(flat);
		RICON_CompositePropagationModel model = new RICON_CompositePropagationModel(
			RICON_CompositePropagationModel.CreateDefaultTerrainConfig(), prov, null);
		model.SetForcedTimeMs(3000);
		RICON_WirelessLinkEvaluator eval = new RICON_WirelessLinkEvaluator(
			"mesh_uhf", model, new RICON_NoiseModel(), new RICON_LinearTestIntelligibility(-15, 15, 0.8, 0.5));

		// Два удалённых кластера на 25 км: [10-11] и [20-21]
		array<ref RICON_MeshNode> nodes = {
			MakeNode(10, Vector(0, 2, 0)),
			MakeNode(11, Vector(80, 2, 0)),
			MakeNode(20, Vector(25000, 2, 0)),
			MakeNode(21, Vector(25080, 2, 0))
		};
		ref RICON_MeshRouter router = new RICON_MeshRouter();
		router.RebuildTopology(nodes, null, eval, "mesh_uhf", RICON_CompositePropagationModel.MODEL_ID);
		Expect(router.CountClusters("alpha") == 2 && !router.FindRoute(10, 21).m_bFound, "f14_distant_clusters_isolated");

		// Оптоволоконная магистраль 11 <-> 20 нечувствительна к РЭБ (+50 дБм) и склеивает сеть за миллисекунды
		RICON_MeshBackboneLink fiber = RICON_MeshBackboneLink.Create(11, 20, RICON_EMeshBackboneKind.FIBER_OPTIC);
		fiber.m_fJamDbm = 50.0;
		array<ref RICON_MeshBackboneLink> bbs = {fiber};
		router.RebuildTopology(nodes, bbs, eval, "mesh_uhf", RICON_CompositePropagationModel.MODEL_ID);
		RICON_MeshRoute hybrid = router.FindRoute(10, 21);
		Expect(router.CountClusters("alpha") == 1 && hybrid.m_bFound && hybrid.m_bUsesBackbone, "f14_fiber_merges_clusters_despite_ew");

		// В отличие от ВОЛС/кабеля/лазера, беспроводной Wi-Fi мост рвётся под сильной РЭБ (-50 дБм)
		RICON_MeshBackboneLink wifiBridge = RICON_MeshBackboneLink.Create(11, 20, RICON_EMeshBackboneKind.WIFI_BRIDGE);
		wifiBridge.m_fJamDbm = -50.0;
		array<ref RICON_MeshBackboneLink> wifiOnly = {wifiBridge};
		router.RebuildTopology(nodes, wifiOnly, eval, "mesh_uhf", RICON_CompositePropagationModel.MODEL_ID);
		Expect(!router.FindRoute(10, 21).m_bFound && router.CountClusters("alpha") == 2, "f14_wifi_bridge_breaks_under_ew");
	}

	protected static RICON_WirelessLinkEvaluator FreeSpaceEvaluator()
	{
		return new RICON_WirelessLinkEvaluator("mesh_uhf", new RICON_FreeSpaceModel(),
			new RICON_NoiseModel(), new RICON_LinearTestIntelligibility(-15, 15, 0.8, 0.5));
	}

	protected static void Case4_DirectedRadio()
	{
		RICON_MeshNode a = MakeNode(1, "0 2 0", "alpha", 30);
		RICON_MeshNode b = MakeNode(2, "100 2 0", "alpha", -60);
		array<ref RICON_MeshNode> nodes = {a, b};
		RICON_MeshRouter router = new RICON_MeshRouter();
		RICON_WirelessLinkEvaluator eval = FreeSpaceEvaluator();
		router.RebuildTopology(nodes, null, eval, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		Expect(router.FindRoute(1, 2).m_bFound && !router.FindRoute(2, 1).m_bFound, "directed_tx_power");
		Expect(router.CountClusters("alpha") == 1 && !router.AreInSameCluster(1, 2), "physical_cluster_without_mutual_delivery");

		nodes.Clear();
		nodes.Insert(b);
		nodes.Insert(a);
		router.RebuildTopology(nodes, null, eval, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		Expect(router.FindRoute(1, 2).m_bFound && !router.FindRoute(2, 1).m_bFound
			&& router.CountClusters("alpha") == 1, "directed_route_independent_of_node_order");
		b.m_fTxPowerDbm = 30;
		b.m_fLocalJamDbm = -5;
		router.RebuildTopology(nodes, null, eval, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		Expect(!router.FindRoute(1, 2).m_bFound && router.FindRoute(2, 1).m_bFound, "jam_applies_only_at_destination");
		b.m_fLocalJamDbm = -999;
		router.RebuildTopology(nodes, null, eval, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		Expect(router.AreInSameCluster(1, 2), "mutual_routes_recover");
		RICON_PortLinkResult heard = router.ReadPacketRadio(1, 2);
		RICON_PortLinkResult reverse = router.ReadPacketRadio(2, 1);
		Expect(heard.m_Link && reverse.m_Link, "world_rf_observations_present_both_directions");
		if (heard.m_Link && reverse.m_Link)
		{
			Expect(heard.m_Link.m_eKind == RICON_EMeshBackboneKind.PACKET_RADIO, "world_rf_input_type");
			Expect(heard.m_Link.m_fCapacityBps > 0, "world_rf_input_capacity");
			Expect(heard.m_Link.m_sPortKey != reverse.m_Link.m_sPortKey, "world_radio_input_names_exact_directed_rf_observation");
		}
		b.m_bHasPacketRadio = false;
		router.RebuildTopology(nodes, null, eval, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		Expect(!router.FindRoute(1, 2).m_bFound && !router.FindRoute(2, 1).m_bFound, "wired_only_node_has_no_implicit_air_link");
		Expect(!router.ReadPacketRadio(1, 2).m_Link, "absent_rf_input_cannot_supply_gateway_witness");
		b.m_bHasPacketRadio = true;
		b.m_fFrequencyMHz = 1351.0;
		router.RebuildTopology(nodes, null, eval, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		Expect(!router.FindRoute(1, 2).m_bFound && !router.FindRoute(2, 1).m_bFound, "overlap_without_full_band_does_not_create_route");
	}

	protected static void Case5_HopBoundWithCheaperPrefix()
	{
		array<ref RICON_MeshNode> nodes = {
			MakeNode(1, "0 2 0"), MakeNode(2, "25 2 0"), MakeNode(3, "50 2 0"), MakeNode(4, "75 2 0")
		};
		foreach (int i, RICON_MeshNode node : nodes)
			node.m_fFrequencyMHz = 1350 + 10 * i;
		RICON_MeshBackboneLink slow = RICON_MeshBackboneLink.Create(1, 2, RICON_EMeshBackboneKind.FIBER_OPTIC);
		slow.m_fLatencyMs = 10;
		array<ref RICON_MeshBackboneLink> edges = {
			slow,
			RICON_MeshBackboneLink.Create(1, 3, RICON_EMeshBackboneKind.FIBER_OPTIC),
			RICON_MeshBackboneLink.Create(3, 2, RICON_EMeshBackboneKind.FIBER_OPTIC),
			RICON_MeshBackboneLink.Create(2, 4, RICON_EMeshBackboneKind.FIBER_OPTIC)
		};
		RICON_MeshRouter router = new RICON_MeshRouter();
		router.RebuildTopology(nodes, edges, FreeSpaceEvaluator(), "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		RICON_MeshRoute limited = router.FindRoute(1, 4, 2);
		Expect(limited.m_bFound && limited.m_aHops.Count() == 3 && limited.m_aHops[1] == 2
			&& limited.m_iHopCount == 2 && limited.m_fTotalLatencyMs == 11, "hop_limit_reports_consistent_path_and_delay");
		RICON_MeshRoute faster = router.FindRoute(1, 4, 3);
		Expect(faster.m_bFound && faster.m_aHops.Count() == 4 && faster.m_aHops[1] == 3 && faster.m_aHops[2] == 2
			&& faster.m_fTotalLatencyMs == 3, "three_hops_allow_cheaper_prefix");
		Expect(!router.FindRoute(1, 4, 1).m_bFound, "no_route_with_one_hop");
	}

	protected static RICON_MeshBackboneLink TestLink(int from, int to, float capacity = 80000, float latency = 2)
	{
		RICON_MeshBackboneLink link = RICON_MeshBackboneLink.Create(from, to, RICON_EMeshBackboneKind.FIBER_OPTIC);
		link.m_fCapacityBps = capacity;
		link.m_fLatencyMs = latency;
		return link;
	}

	protected static void UseBackbones(array<ref RICON_MeshNode> nodes)
	{
		foreach (int index, RICON_MeshNode node : nodes)
			node.m_fFrequencyMHz = 1350 + 10 * index;
	}

	protected static array<int> Payload(int bytes)
	{
		array<int> data = {};
		for (int i = 0; i < bytes; i++) data.Insert(i % 256);
		return data;
	}

	protected static void Case6_ConcurrentDeliveryAndBackpressure()
	{
		array<ref RICON_MeshNode> nodes = {
			MakeNode(1, "0 2 0"), MakeNode(2, "25 2 0"), MakeNode(3, "50 2 0"),
			MakeNode(4, "0 2 50"), MakeNode(5, "0 2 25", "foreign")
		};
		UseBackbones(nodes);
		array<ref RICON_MeshBackboneLink> links = {TestLink(1, 2), TestLink(4, 2), TestLink(2, 3), TestLink(2, 5)};
		RICON_MeshDeliveryQueue queue = new RICON_MeshDeliveryQueue(240, 30000, 300);
		queue.RebuildTopology(nodes, links, FreeSpaceEvaluator(), "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		array<int> payload = Payload(100);
		array<int> sources = {1, 4};
		int accepted, rejected;
		for (int seq = 0; seq < 130; seq++)
		{
			foreach (int source : sources)
			{
				RICON_EMeshOffer status = queue.Offer(source, 1, 3, 1, seq, 3000, payload);
				if (status == RICON_EMeshOffer.ACCEPTED) accepted++;
				if (status == RICON_EMeshOffer.FULL) rejected++;
			}
		}
		Expect(accepted == 240 && rejected == 20 && queue.PendingBytes() == 24000, "queue_count_cap_and_backpressure");
		Expect(queue.Offer(1, 1, 3, 1, 0, 3000, payload) == RICON_EMeshOffer.DUPLICATE, "queue_duplicate_beats_full");
		Expect(queue.Offer(1, 1, 5, 1, 0, 3000, payload) == RICON_EMeshOffer.INVALID, "queue_foreign_destination_rejected");
		payload[0] = 255;
		array<ref RICON_MeshDelivery> delivered = {};
		queue.Advance(1000, delivered);
		Expect(delivered.Count() == 98 && queue.PendingCount() == 142, "queue_shared_bottleneck_capacity_at_one_second");
		queue.Advance(2500, delivered);
		Expect(delivered.Count() == 240 && queue.PendingCount() == 0 && queue.PendingBytes() == 0 && queue.ExpiredCount() == 0,
			"queue_load_drains_without_loss");
		bool same = delivered.Count() == 240;
		foreach (int index, RICON_MeshDelivery item : delivered)
		{
			int expectedSource = 1;
			if (index % 2 == 1) expectedSource = 4;
			if (item.m_iSequence != index / 2 || item.m_iSource != expectedSource || item.m_iDestination != 3
				|| item.m_iDeliveredAtMs != 24 + index * 10 || item.m_aHops.Count() != 3
				|| item.m_aHops[1] != 2 || item.m_aPayload.Count() != 100) same = false;
			foreach (int byteIndex, int value : item.m_aPayload)
				if (value != byteIndex) same = false;
		}
		Expect(same, "queue_exact_bytes_distinct_sources_fifo_and_timing");
		Expect(queue.Offer(1, 1, 3, 1, 0, 3000, payload) == RICON_EMeshOffer.DUPLICATE, "queue_delivered_retry_rejected");
		Expect(queue.Offer(1, 1, 3, 1, 120, 3000, payload) == RICON_EMeshOffer.ACCEPTED, "queue_full_attempt_can_retry");
		queue.Advance(2524, delivered);
		Expect(delivered.Count() == 241 && delivered[240].m_aPayload[0] == 255, "queue_retried_payload_delivered_once");
		PrintFormat("[RICON_MESH_PROBE] load accepted=%1 full=%2 delivered=%3 pendingBytes=%4", accepted, rejected, delivered.Count(), queue.PendingBytes());
	}

	protected static void Case7_FailoverOutageAndRecovery()
	{
		RICON_MeshNode primary = MakeNode(2, "25 2 0");
		RICON_MeshNode reserve = MakeNode(4, "25 2 25");
		RICON_MeshNode destination = MakeNode(3, "50 2 0");
		array<ref RICON_MeshNode> nodes = {MakeNode(1, "0 2 0"), primary, destination, reserve};
		UseBackbones(nodes);
		array<ref RICON_MeshBackboneLink> links = {TestLink(1, 2, 64000), TestLink(2, 3, 64000),
			TestLink(1, 4, 64000, 4), TestLink(4, 3, 64000, 4)};
		RICON_LinkEvaluator evaluator = FreeSpaceEvaluator();
		RICON_MeshDeliveryQueue queue = new RICON_MeshDeliveryQueue();
		array<int> payload = Payload(64);
		array<ref RICON_MeshDelivery> delivered = {};
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		Expect(queue.Offer(1, 1, 3, 1, 1, 120, payload) == RICON_EMeshOffer.ACCEPTED, "queue_failover_start");
		Expect(queue.Offer(1, 1, 3, 1, 2, 15, payload) == RICON_EMeshOffer.ACCEPTED, "queue_accepts_short_ttl");
		queue.Advance(9, delivered);
		nodes.RemoveOrdered(1);
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		queue.Advance(32, delivered);
		Expect(delivered.IsEmpty() && queue.ExpiredCount() == 1 && queue.PendingCount() == 1 && queue.RestartCount() == 1,
			"queue_failed_in_flight_hop_cannot_deliver_and_ttl_survives_reroute");
		queue.Advance(33, delivered);
		Expect(delivered.Count() == 1 && delivered[0].m_iSequence == 1 && delivered[0].m_aHops.Count() == 3
			&& delivered[0].m_aHops[1] == 4, "queue_backup_delivers_exactly_once_at_33ms");
		Expect(queue.Offer(1, 1, 3, 1, 1, 120, payload) == RICON_EMeshOffer.DUPLICATE, "queue_backup_does_not_reset_dedup");
		queue.Advance(40, delivered);
		reserve.m_bPowered = false;
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		Expect(queue.Offer(1, 1, 3, 1, 3, 100, payload) == RICON_EMeshOffer.ACCEPTED
			&& queue.Offer(1, 1, 3, 1, 4, 65, payload) == RICON_EMeshOffer.ACCEPTED, "queue_holds_during_partition");
		queue.Advance(70, delivered);
		Expect(delivered.Count() == 1 && queue.ExpiredCount() == 2 && queue.PendingCount() == 1, "queue_partition_ttl_and_no_ghost_delivery");
		primary.m_iGeneration = 2;
		nodes.Insert(primary);
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		queue.Advance(90, delivered);
		Expect(delivered.Count() == 2 && delivered[1].m_iSequence == 3 && delivered[1].m_aHops.Count() == 3
			&& delivered[1].m_aHops[1] == 2, "queue_recovery_drains_unexpired_packet_at_90ms");
		Expect(queue.PendingBytes() == 0 && queue.Offer(1, 1, 3, 1, 4, 65, payload) == RICON_EMeshOffer.EXPIRED, "queue_original_expired_retry_cannot_revive");
		Expect(queue.Offer(1, 1, 3, 1, 5, 150, payload) == RICON_EMeshOffer.ACCEPTED, "queue_before_destination_replacement");
		queue.Advance(101, delivered);
		destination.m_iGeneration = 2;
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		Expect(queue.RevokedCount() == 1 && queue.PendingCount() == 0, "queue_destination_generation_revokes_old_packet");
		Expect(queue.Offer(1, 1, 3, 1, 5, 150, payload) == RICON_EMeshOffer.INVALID, "queue_old_generation_retry_is_rejected");
		Expect(queue.Offer(1, 1, 3, 2, 5, 150, payload) == RICON_EMeshOffer.ACCEPTED, "queue_sequence_is_scoped_to_endpoint_generation");
		queue.Advance(150, delivered);
		Expect(delivered.Count() == 3 && delivered[2].m_iDestinationGeneration == 2 && delivered[2].m_iDeliveredAtMs == 121,
			"queue_only_new_generation_received");
		PrintFormat("[RICON_MESH_PROBE] recovery deliveries=%1 expired=%2 revoked=%3 restarts=%4",
			delivered.Count(), queue.ExpiredCount(), queue.RevokedCount(), queue.RestartCount());
	}

	protected static void Case8_ByteHistoryAndUnchangedRebuild()
	{
		array<ref RICON_MeshNode> nodes = {MakeNode(1, "0 2 0"), MakeNode(2, "25 2 0")};
		UseBackbones(nodes);
		array<ref RICON_MeshBackboneLink> links = {TestLink(1, 2, 48000)};
		RICON_LinkEvaluator evaluator = FreeSpaceEvaluator();
		RICON_MeshDeliveryQueue queue = new RICON_MeshDeliveryQueue(4, 100, 2);
		array<ref RICON_MeshDelivery> delivered = {};
		array<int> large = Payload(60);
		array<int> small = Payload(40);
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		array<int> invalid = {256};
		Expect(queue.Offer(1, 1, 2, 1, 1, 100, invalid) == RICON_EMeshOffer.INVALID, "queue_invalid_octet");
		Expect(queue.Offer(1, 1, 2, 1, 1, 100, large) == RICON_EMeshOffer.ACCEPTED, "queue_first_byte_reservation");
		Expect(queue.Offer(1, 1, 2, 1, 2, 100, large) == RICON_EMeshOffer.FULL, "queue_byte_limit_independent_of_count");
		queue.Advance(5, delivered);
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		Expect(queue.Offer(1, 1, 2, 1, 2, 100, small) == RICON_EMeshOffer.ACCEPTED && queue.PendingBytes() == 100, "queue_byte_limit_exact_boundary");
		queue.Advance(19, delivered);
		Expect(delivered.Count() == 2 && delivered[0].m_iDeliveredAtMs == 12 && delivered[1].m_iDeliveredAtMs == 19
			&& queue.RestartCount() == 0, "queue_unchanged_rebuild_preserves_inflight_reservation");
		Expect(queue.Offer(1, 1, 2, 1, 3, 100, small) == RICON_EMeshOffer.FULL && queue.PendingCount() == 0, "queue_history_has_independent_bound");
		Expect(!queue.Advance(18, delivered), "queue_clock_cannot_rewind");
		queue.Advance(100, delivered);
		Expect(queue.Offer(1, 1, 2, 1, 3, 109, small) == RICON_EMeshOffer.ACCEPTED, "queue_history_releases_at_expiry");
		queue.Advance(109, delivered);
		Expect(delivered.Count() == 2 && queue.ExpiredCount() == 1, "queue_delivery_at_exact_deadline_expires");
		Expect(delivered.Count() == 2 && queue.PathCurrent(delivered[0]), "queue_dispatch_can_validate_current_hop_versions");
		links.Clear();
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		Expect(delivered.Count() == 2 && !queue.PathCurrent(delivered[0]), "queue_dispatch_detects_removed_completed_path");
	}

	protected static void Case9_RadioHalfDuplexAndPacketCost()
	{
		array<ref RICON_MeshNode> nodes = {MakeNode(1, "0 2 0"), MakeNode(2, "25 2 0")};
		RICON_LinkEvaluator evaluator = FreeSpaceEvaluator();
		RICON_MeshDeliveryQueue queue = new RICON_MeshDeliveryQueue();
		array<ref RICON_MeshDelivery> delivered = {};
		array<int> payload = Payload(16);
		queue.RebuildTopology(nodes, null, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		RICON_EMeshOffer forward = queue.Offer(1, 1, 2, 1, 0, 100, payload);
		RICON_EMeshOffer reverse = queue.Offer(2, 1, 1, 1, 0, 100, payload);
		queue.Advance(100, delivered);
		Expect(forward == RICON_EMeshOffer.ACCEPTED && reverse == RICON_EMeshOffer.ACCEPTED
			&& delivered.Count() == 2 && delivered[0].m_iDeliveredAtMs == 31 && delivered[1].m_iDeliveredAtMs == 32,
			"queue_radio_shares_both_endpoint_slots");

		UseBackbones(nodes);
		array<ref RICON_MeshBackboneLink> links = {TestLink(1, 2, 800, 1), TestLink(1, 2, 80000, 10)};
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		RICON_EMeshOffer status = queue.Offer(1, 1, 2, 1, 1, 1000, payload);
		queue.Advance(112, delivered);
		Expect(status == RICON_EMeshOffer.ACCEPTED && delivered.Count() == 3 && delivered[2].m_iDeliveredAtMs == 112,
			"queue_route_cost_includes_packet_serialization");
	}

	protected static void Case10_ParallelLongRoutesAndClock()
	{
		array<ref RICON_MeshNode> nodes = {};
		array<ref RICON_MeshBackboneLink> links = {};
		for (int flow = 0; flow < 16; flow++)
		{
			int first = 1 + flow * 9;
			for (int hop = 0; hop <= 8; hop++)
			{
				nodes.Insert(MakeNode(first + hop, Vector(hop * 25, 2, flow * 25)));
				if (hop < 8) links.Insert(TestLink(first + hop, first + hop + 1, 64000));
			}
		}
		UseBackbones(nodes);
		RICON_MeshDeliveryQueue queue = new RICON_MeshDeliveryQueue();
		array<ref RICON_MeshDelivery> delivered = {};
		int start = 19000001;
		queue.Advance(start, delivered);
		queue.RebuildTopology(nodes, links, FreeSpaceEvaluator(), "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		array<int> payload = Payload(32);
		int admitted;
		for (int seq = 0; seq < 12; seq++)
		{
			for (int channel = 0; channel < 16; channel++)
			{
				int firstId = 1 + channel * 9;
				if (queue.Offer(firstId, 1, firstId + 8, 1, seq, start + 100, payload) == RICON_EMeshOffer.ACCEPTED) admitted++;
			}
		}
		for (int delta = 3; delta <= 99; delta += 3) queue.Advance(start + delta, delivered);
		Expect(admitted == 192 && delivered.Count() == 192 && queue.ExpiredCount() == 0 && queue.PendingBytes() == 0,
			"queue_16_independent_eight_hop_routes");
		bool exact = delivered.Count() == 192;
		foreach (int index, RICON_MeshDelivery item : delivered)
		{
			int expectedSequence = index / 16;
			if (item.m_iSequence != expectedSequence || item.m_iSource != 1 + (index % 16) * 9
				|| item.m_iDestination != item.m_iSource + 8 || item.m_aHops.Count() != 9
				|| item.m_iDeliveredAtMs != start + 48 + expectedSequence * 4) exact = false;
		}
		Expect(exact, "queue_parallel_paths_and_exact_time_after_5h");
		PrintFormat("[RICON_MESH_PROBE] parallel nodes=%1 deliveries=%2 longClock=%3", nodes.Count(), delivered.Count(), start);
	}

	protected static void Case11_FailureUnderLoadKeepsIndependentFlow()
	{
		RICON_MeshNode primary = MakeNode(2, "25 2 0");
		array<ref RICON_MeshNode> nodes = {MakeNode(1, "0 2 0"), primary, MakeNode(3, "50 2 0"),
			MakeNode(4, "25 2 25"), MakeNode(5, "0 2 50", "second"), MakeNode(6, "25 2 50", "second")};
		UseBackbones(nodes);
		array<ref RICON_MeshBackboneLink> links = {TestLink(1, 2), TestLink(2, 3),
			TestLink(1, 4, 80000, 5), TestLink(4, 3, 80000, 5), TestLink(5, 6)};
		RICON_LinkEvaluator evaluator = FreeSpaceEvaluator();
		RICON_MeshDeliveryQueue queue = new RICON_MeshDeliveryQueue();
		array<ref RICON_MeshDelivery> delivered = {};
		array<int> payload = Payload(100);
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		int admitted;
		for (int seq = 0; seq < 60; seq++)
		{
			if (queue.Offer(1, 1, 3, 1, seq, 1000, payload) == RICON_EMeshOffer.ACCEPTED) admitted++;
			if (queue.Offer(5, 1, 6, 1, seq, 1000, payload) == RICON_EMeshOffer.ACCEPTED) admitted++;
		}
		queue.Advance(25, delivered);
		nodes.RemoveOrdered(1);
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		Expect(admitted == 120 && queue.PendingCount() == 117 && queue.RestartCount() == 2, "queue_failure_invalidates_two_active_hops_under_load");
		queue.Advance(55, delivered);
		primary.m_iGeneration = 2;
		nodes.Insert(primary);
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		queue.Advance(1000, delivered);

		set<int> primarySeen = new set<int>();
		set<int> independentSeen = new set<int>();
		bool exact = delivered.Count() == 120 && queue.PendingBytes() == 0 && queue.ExpiredCount() == 0;
		bool viaReserve, viaRestored;
		foreach (RICON_MeshDelivery item : delivered)
		{
			if (item.m_iSource == 5)
			{
				if (item.m_iDestination != 6 || item.m_iDeliveredAtMs != 12 + item.m_iSequence * 10) exact = false;
				independentSeen.Insert(item.m_iSequence);
			}
			else
			{
				if (item.m_iSource != 1 || item.m_iDestination != 3 || item.m_aHops.Count() != 3) exact = false;
				primarySeen.Insert(item.m_iSequence);
				if (item.m_iSequence == 1 && item.m_iDeliveredAtMs == 55 && item.m_aHops.Find(4) >= 0) viaReserve = true;
				if (item.m_iDeliveredAtMs > 55 && item.m_aHops.Find(2) >= 0) viaRestored = true;
			}
		}
		Expect(exact && primarySeen.Count() == 60 && independentSeen.Count() == 60, "queue_failure_preserves_exact_once_and_independent_timing");
		Expect(viaReserve && viaRestored, "queue_backlog_uses_reserve_then_restored_path");
		PrintFormat("[RICON_MESH_PROBE] loadedFailure pendingAtFault=117 deliveries=%1 independent=%2 restarts=%3",
			delivered.Count(), independentSeen.Count(), queue.RestartCount());
	}

	protected static void Case12_ForwardingRolesAndObservedRevocation()
	{
		RICON_MeshNode a = MakeNode(1, "0 0 0"), first = MakeNode(2, "1 0 0"), second = MakeNode(3, "2 0 0");
		RICON_MeshNode b = MakeNode(4, "3 0 0"), ordinary = new RICON_MeshNode(5, "alpha"), reserve = MakeNode(6, "4 0 0");
		array<ref RICON_MeshNode> nodes = {a, first, second, b, ordinary, reserve};
		UseBackbones(nodes);
		array<ref RICON_MeshBackboneLink> links = {TestLink(1, 2), TestLink(2, 3), TestLink(3, 4), TestLink(2, 5), TestLink(5, 4),
			TestLink(2, 6, 80000, 9), TestLink(6, 4, 80000, 9)};
		RICON_LinkEvaluator evaluator = FreeSpaceEvaluator();
		RICON_MeshRouter router = new RICON_MeshRouter();
		router.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		RICON_MeshRoute main = router.FindRoute(1, 4);
		Expect(main.m_bFound && main.m_aHops.Count() == 4 && main.m_aHops[2] == 3 && !router.CanForward(5), "relay_endpoint_cannot_be_shortcut");
		Expect(router.FindRoute(5, 4).m_bFound && !router.FindRoute(5, 4, 8, 10, 1).m_bFound, "relay_suffix_cannot_start_at_unauthorized_holder");
		RICON_MeshDeliveryQueue queue = new RICON_MeshDeliveryQueue();
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		array<int> bytes = Payload(100);
		array<ref RICON_MeshDelivery> delivered = {};
		queue.Offer(1, 1, 4, 1, 1, 120, bytes);
		queue.Advance(12, delivered);
		second.m_bCanForward = false;
		Expect(queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID, 36)
			&& !queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID, 35), "relay_topology_observation_precedes_delivery_at_same_tick");
		queue.Advance(100, delivered);
		Expect(delivered.Count() == 1 && delivered[0].m_iSequence == 1 && delivered[0].m_aHops.Count() == 4
			&& delivered[0].m_aHops[2] == 6 && queue.RestartCount() == 1 && queue.PathCurrent(delivered[0]), "relay_active_packet_reroutes_after_role_release");
		Expect(queue.Offer(1, 1, 4, 1, 1, 120, bytes) == RICON_EMeshOffer.DUPLICATE, "relay_reroute_preserves_replay_history");
		reserve.m_bCanForward = false;
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID, 100);
		Expect(delivered.Count() == 1 && !queue.PathCurrent(delivered[0]), "relay_dispatch_rechecks_transit_policy");
		queue.Offer(1, 1, 4, 1, 2, 141, bytes);
		queue.Advance(145, delivered);
		Expect(queue.ExpiredCount() == 1 && delivered.Count() == 1, "relay_both_routes_lost_uses_original_deadline");
	}

	protected static RICON_MeshBackboneLink RackFixtureLeg(int from, int to, string portKey, float latency, float capacity = 80000)
	{
		RICON_MeshBackboneLink link = TestLink(from, to, capacity, latency);
		link.m_bDirected = true;
		link.m_sPortKey = portKey;
		return link;
	}

	protected static void Case15_RackGatewayRequiresExactHops()
	{
		array<ref RICON_MeshNode> nodes = {MakeNode(1, "0 0 0"), MakeNode(2, "1 0 0"), MakeNode(3, "2 0 0", "bravo"),
			MakeNode(4, "3 0 0", "bravo"), MakeNode(5, "4 0 0", "bravo")};
		UseBackbones(nodes);
		RICON_MeshBackboneLink ingress = RackFixtureLeg(1, 2, "rack-required-ingress", 6);
		ingress.m_eKind = RICON_EMeshBackboneKind.PACKET_RADIO;
		RICON_MeshBackboneLink egress = RackFixtureLeg(3, 4, "rack-required-egress", 7);
		RICON_MeshBackboneLink cheapIngress = RackFixtureLeg(1, 2, "rack-cheap-ingress", 1, 800000);
		RICON_MeshBackboneLink cheapEgress = RackFixtureLeg(3, 4, "rack-cheap-egress", 1, 800000);
		RICON_MeshBackboneLink gateway = RackFixtureLeg(2, 3, "rack-gateway", 3);
		gateway.m_eKind = RICON_EMeshBackboneKind.MEDIA_GATEWAY;
		gateway.m_iOrigin = 1;
		gateway.m_iOriginGeneration = 1;
		gateway.m_iRecipient = 4;
		gateway.m_iRecipientGeneration = 1;
		gateway.m_sRequiredIngressPortKey = ingress.m_sPortKey;
		gateway.m_sRequiredEgressPortKey = egress.m_sPortKey;
		array<ref RICON_MeshBackboneLink> links = {gateway, cheapIngress, cheapEgress, ingress, egress, RackFixtureLeg(4, 5, "rack-neighbor", 1)};
		RICON_LinkEvaluator evaluator = FreeSpaceEvaluator();
		RICON_MeshRouter router = new RICON_MeshRouter();
		router.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		RICON_MeshRoute path = router.FindRoute(1, 4, 3, 100);
		bool correct = path.m_bFound && path.m_aEdges.Count() == 3 && path.m_aHops.Count() == 4
			&& path.m_aEdges[0].m_sPortKey == ingress.m_sPortKey && path.m_aEdges[1].m_sPortKey == gateway.m_sPortKey
			&& path.m_aEdges[2].m_sPortKey == egress.m_sPortKey && path.m_fTotalLatencyMs == 46;
		Expect(correct, "rack_gateway_charges_all_three_required_legs_despite_cheaper_edges");
		Expect(!router.FindRoute(1, 4, 2, 100).m_bFound && !router.FindRoute(1, 5, 8, 100).m_bFound,
			"rack_gateway_retains_hop_limit_and_recipient_scope");
		RICON_MeshRoute cheapPath = router.FindRoute(1, 2, 2, 100);
		Expect(cheapPath.m_bFound && cheapPath.m_aEdges.Count() == 1 && cheapPath.m_aEdges[0].m_sPortKey == cheapIngress.m_sPortKey,
			"rack_gateway_leaves_ordinary_destination_free_to_choose_cheaper_edge");
		if (correct && cheapPath.m_bFound && cheapPath.m_aEdges.Count() == 1)
		{
			Expect(router.FindRoute(2, 4, 2, 100, 1, path.m_aEdges[0].m_sDeliveryKey).m_bFound
				&& !router.FindRoute(2, 4, 2, 100, 1, cheapPath.m_aEdges[0].m_sDeliveryKey).m_bFound,
				"rack_gateway_suffix_requires_actual_processed_ingress");
			RICON_MeshRoute forced = router.FindRoute(3, 4, 1, 100, 1, path.m_aEdges[1].m_sDeliveryKey);
			Expect(forced.m_bFound && forced.m_aEdges.Count() == 1 && forced.m_aEdges[0].m_sPortKey == egress.m_sPortKey,
				"rack_gateway_suffix_forces_actual_egress");
		}

		RICON_MeshDeliveryQueue queue = new RICON_MeshDeliveryQueue();
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		array<int> bytes = Payload(100);
		array<ref RICON_MeshDelivery> delivered = {};
		Expect(queue.Offer(1, 1, 4, 1, 1, 100, bytes) == RICON_EMeshOffer.ACCEPTED
			&& queue.Offer(1, 1, 5, 1, 1, 100, bytes) == RICON_EMeshOffer.INVALID, "rack_gateway_queue_admits_only_scoped_recipient");
		queue.Advance(14, delivered);
		links.RemoveOrdered(1);
		links.Insert(cheapIngress);
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID, 14);
		queue.Advance(18, delivered);
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID, 18);
		queue.Advance(30, delivered);
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID, 30);
		queue.Advance(45, delivered);
		Expect(delivered.IsEmpty() && queue.PendingCount() == 1, "rack_gateway_resumed_path_cannot_take_a_shortcut_before_deadline");
		queue.Advance(46, delivered);
		bool exact = correct && delivered.Count() == 1 && delivered[0].m_iDestination == 4 && delivered[0].m_iDeliveredAtMs == 46
			&& delivered[0].m_aEdgeKeys.Count() == 3 && delivered[0].m_aPayload.Count() == bytes.Count() && queue.RestartCount() == 0;
		if (exact)
		{
			foreach (int index, int datum : bytes)
				if (delivered[0].m_aPayload[index] != datum) exact = false;
			foreach (int hop, RICON_MeshEdge edge : path.m_aEdges)
				if (delivered[0].m_aEdgeKeys[hop] != edge.m_sDeliveryKey) exact = false;
		}
		Expect(exact, "rack_gateway_payload_keeps_exact_edges_across_rebuilds");
		Expect(queue.Offer(1, 1, 4, 1, 1, 100, bytes) == RICON_EMeshOffer.DUPLICATE, "rack_gateway_rebuild_preserves_deduplication");

		queue.Offer(1, 1, 4, 1, 2, 100, bytes);
		queue.Advance(80, delivered);
		egress.m_bActive = false;
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID, 80);
		Expect(delivered.Count() == 1 && !queue.PathCurrent(delivered[0]), "rack_gateway_withdrawn_witness_invalidates_old_output");
		queue.Advance(100, delivered);
		Expect(delivered.Count() == 1 && queue.PendingCount() == 0 && queue.ExpiredCount() == 1,
			"rack_gateway_egress_teardown_does_not_deliver_via_parallel_observation");

		gateway.m_sRequiredIngressPortKey = "";
		gateway.m_sRequiredEgressPortKey = "";
		router.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		RICON_MeshRoute legacy = router.FindRoute(1, 4, 3, 100);
		Expect(legacy.m_bFound && legacy.m_aEdges.Count() == 3 && legacy.m_aEdges[0].m_sPortKey == cheapIngress.m_sPortKey
			&& legacy.m_aEdges[2].m_sPortKey == cheapEgress.m_sPortKey, "rack_gateway_legacy_route_keeps_unrestricted_parallel_edges");
	}

	protected static void CaseNetworkAdmission()
	{
		array<ref RICON_MeshNode> nodes = {MakeNode(1, "0 0 0", "west"), MakeNode(2, "1 0 0", "lan"), MakeNode(3, "2 0 0", "east")};
		RICON_MeshBackboneLink first = RackFixtureLeg(1, 2, "west-lan", 1);
		RICON_MeshBackboneLink last = RackFixtureLeg(2, 3, "lan-east", 1);
		array<ref RICON_MeshBackboneLink> links = {last, first};
		foreach (RICON_MeshBackboneLink leg : links)
		{
			leg.m_eKind = RICON_EMeshBackboneKind.MEDIA_GATEWAY;
			leg.m_iOrigin = 1; leg.m_iRecipient = 3;
			leg.m_iOriginGeneration = 1; leg.m_iRecipientGeneration = 1;
		}
		RICON_MeshRouter router = new RICON_MeshRouter();
		router.RebuildTopology(nodes, links, null, "", "");
		Expect(router.HasGateway(1, 3) && router.FindRoute(1, 3).m_bFound, "wired_route_without_rf_evaluator");
		links.RemoveItem(first);
		router.RebuildTopology(nodes, links, null, "", "");
		Expect(!router.HasGateway(1, 3), "downstream_permission_alone_cannot_admit_upstream_sender");
	}

	static bool RunAll()
	{
		m_iChecks = 0;
		m_iFailures = 0;
		m_sFirstFailure = "";

		Case1_F12_MultiHopAroundMountain();
		Case2_F13_LatencyThroughputSelfHealClustersAndBattery();
		Case3_F14_HybridBackbone();
		Case4_DirectedRadio();
		Case5_HopBoundWithCheaperPrefix();
		Case6_ConcurrentDeliveryAndBackpressure();
		Case7_FailoverOutageAndRecovery();
		Case8_ByteHistoryAndUnchangedRebuild();
		Case9_RadioHalfDuplexAndPacketCost();
		Case10_ParallelLongRoutesAndClock();
		Case11_FailureUnderLoadKeepsIndependentFlow();
		Case12_ForwardingRolesAndObservedRevocation();
		Case13_PortableRadioModules();
		Case14_PortableRadioConfiguration();
		Case15_RackGatewayRequiresExactHops();
		CaseNetworkAdmission();
		RICON_TransportFixtures.RunTransports();
		RICON_WiredBackendFixtures.RunWiredBackend();
		RICON_FinalCoreFixtures.RunFinalCore();

		return m_iFailures == 0;
	}

	protected static bool SwapFixtureBattery(RICON_PortableRadioModules radio, int revision, RICON_PortableBattery battery,
		out RICON_PortableBattery previous)
	{
		previous = null;
		return radio.ReserveBatterySwap(revision, battery) && radio.FinishBatterySwap(true, previous);
	}

	protected static void Case13_PortableRadioModules()
	{
		RICON_PortableRadioModules pocket = new RICON_PortableRadioModules();
		RICON_PortableRadioModules manpack = new RICON_PortableRadioModules();
		Expect(pocket.Configure("pocket-antenna", "battery-socket", 1, 4, 18, 0)
			&& manpack.Configure("manpack-antenna", "battery-socket", 1, 4, 24, 0), "portable_two_independent_radio_profiles");
		RICON_PortableAntennaProfile antenna = new RICON_PortableAntennaProfile();
		antenna.m_sSocket = "manpack-antenna"; antenna.m_fLowMHz = 37; antenna.m_fHighMHz = 39; antenna.m_fGainDb = 3;
		Expect(!pocket.SetAntenna(1, antenna) && pocket.Revision() == 1 && manpack.SetAntenna(1, antenna), "portable_antenna_socket_compatibility");
		antenna.m_fGainDb = 100;
		RICON_RadioRfProfile tuned = new RICON_RadioRfProfile();
		tuned.m_fFrequencyMHz = 38; tuned.m_fRxBandwidthHz = 25000; tuned.m_fTxPowerDbm = 37;
		manpack.ApplyAntenna(tuned);
		Expect(tuned.m_fTxGainDbi == 3 && tuned.m_fRxGainDbi == 3 && tuned.m_fTxPowerDbm == 37, "portable_antenna_changes_gains_only_from_frozen_snapshot");
		RICON_RadioRfProfile edge = new RICON_RadioRfProfile();
		edge.m_fFrequencyMHz = 39; edge.m_fRxBandwidthHz = 25000;
		manpack.ApplyAntenna(edge);
		Expect(edge.m_fTxGainDbi == -24 && edge.m_fRxGainDbi == -24, "portable_antenna_requires_the_full_occupied_band");
		Expect(!manpack.SetAntenna(1, null) && manpack.SetAntenna(2, null), "portable_antenna_stale_removal_rejected");
		tuned.m_fTxGainDbi = 0; tuned.m_fRxGainDbi = 0;
		manpack.ApplyAntenna(tuned);
		Expect(tuned.m_fTxGainDbi == -24 && tuned.m_fRxGainDbi == -24, "portable_removed_antenna_has_detached_loss");
		RICON_PortableBattery stock = new RICON_PortableBattery("battery-socket", 10, 6);
		RICON_PortableBattery large = new RICON_PortableBattery("battery-socket", 22, 15);
		RICON_PortableBattery wrong = new RICON_PortableBattery("different-socket", 50, 50);
		RICON_PortableBattery previous;
		Expect(!SwapFixtureBattery(pocket, 1, wrong, previous) && SwapFixtureBattery(pocket, 1, stock, previous) && !previous
			&& !SwapFixtureBattery(manpack, 3, stock, previous), "portable_battery_wrong_socket_and_double_mount_rejected");
		pocket.ObservePower(0, true);
		pocket.ObservePower(900000, true);
		Expect(stock.ChargeWh() == 5 && !pocket.ObservePower(899999, true), "portable_power_uses_monotonic_elapsed_time");
		Expect(pocket.ReserveBatterySwap(2, large) && !manpack.ReserveBatterySwap(3, large)
			&& !pocket.FinishBatterySwap(false, previous) && pocket.Revision() == 2 && pocket.HasEnergy() && !previous,
			"portable_refused_power_off_releases_reservation_without_swapping");
		Expect(!SwapFixtureBattery(pocket, 1, large, previous) && SwapFixtureBattery(pocket, 2, large, previous) && previous == stock
			&& stock.ChargeWh() == 5, "portable_swap_preserves_previous_pack_charge");
		pocket.ObservePower(1800000, false);
		Expect(large.ChargeWh() == 15 && SwapFixtureBattery(manpack, 3, stock, previous) && stock.ChargeWh() == 5, "portable_switch_off_no_drain_and_reuse_retains_charge");
		manpack.ObservePower(1800000, true);
		manpack.ObservePower(7200000, true);
		Expect(!manpack.HasEnergy() && stock.ChargeWh() == 1 && pocket.HasEnergy(), "portable_battery_cutoff_keeps_reserve_and_neighbor_power");
		manpack.Close();
		Expect(SwapFixtureBattery(pocket, 3, stock, previous) && previous == large && !pocket.HasEnergy(), "portable_close_releases_exact_pack_without_recharge");
	}

	static string PortableModuleCatalogFixture()
	{
		return "{\"schema\":1,\"moduleCatalog\":[{\"id\":\"a\",\"kind\":\"antenna\",\"socket\":\"whip\",\"minMHz\":37,\"maxMHz\":39,\"gainDb\":4},"
			+ "{\"id\":\"b\",\"kind\":\"battery\",\"socket\":\"pack\",\"capacityWh\":12}]}";
	}

	static string PortableHardwareFixture(string allowed = "\"a\",\"b\"", string antennaSocket = "whip")
	{
		return "{\"schema\":1,\"radios\":["
			+ "{\"id\":\"Portable\",\"txPowerDbm\":34,\"txGainDbi\":0,\"rxGainDbi\":0,\"rxNoiseFigureDb\":5,\"rxSensitivityDbm\":-100,"
			+ "\"modules\":{\"antennaSocket\":\"" + antennaSocket + "\",\"batterySocket\":\"pack\",\"reserveWh\":1,\"receiveW\":3,\"unmatchedLossDb\":20,\"allowed\":[" + allowed + "]}},"
			+ "{\"id\":\"Legacy\",\"txPowerDbm\":30,\"txGainDbi\":0,\"rxGainDbi\":0,\"rxNoiseFigureDb\":4,\"rxSensitivityDbm\":-98}]}";
	}

	protected static void Case14_PortableRadioConfiguration()
	{
		JsonLoadContext json = new JsonLoadContext();
		JsonLoadContext moduleJson = new JsonLoadContext();
		ref map<string, ref RICON_PortableModuleDefinition> catalog;
		Expect(moduleJson.LoadFromString(PortableModuleCatalogFixture()) && RICON_PortableModuleDefinition.ParseCatalog(moduleJson, catalog)
			&& catalog.Count() == 2, "portable_independent_module_catalog_loads");
		ref map<string, ref RICON_GameRadioHardwareSettings> profiles;
		bool parsed = json.LoadFromString(PortableHardwareFixture()) && RICON_GameRadioEquipment.ParseHardwareProfiles(json, catalog, profiles);
		Expect(parsed && profiles.Count() == 2, "portable_config_extended_schema_1_loads");
		if (parsed && profiles.Count() == 2)
		{
			RICON_PortableModuleOptions options = profiles.Get("id:Portable").m_PortableModules;
			Expect(options && options.Find("a") && options.Find("b") && !profiles.Get("id:Legacy").m_PortableModules,
				"portable_config_compatibility_belongs_to_radio_entry");
			if (options)
			{
				RICON_PortableBattery first = options.CreateBattery("b", 3), second = options.CreateBattery("b", 7);
				Expect(first && second && first != second && first.ChargeWh() == 3 && second.ChargeWh() == 7 && first.CapacityWh() == 12
					&& !options.CreateBattery("a", 3) && !options.CreateBattery("b", 13), "portable_config_creates_individual_validated_packs");
			}
		}
		array<string> invalidLists = {"\"unknown\"", "\"a\",\"a\"", ""};
		foreach (string invalidList : invalidLists)
		{
			JsonLoadContext wrong = new JsonLoadContext();
			Expect(wrong.LoadFromString(PortableHardwareFixture(invalidList)) && !RICON_GameRadioEquipment.ParseHardwareProfiles(wrong, catalog, profiles)
				&& !profiles, "portable_invalid_module_list_rejects_full_config");
		}
		JsonLoadContext wrongSocket = new JsonLoadContext();
		Expect(wrongSocket.LoadFromString(PortableHardwareFixture("\"a\"", "wrong"))
			&& !RICON_GameRadioEquipment.ParseHardwareProfiles(wrongSocket, catalog, profiles) && !profiles, "portable_wrong_socket_rejects_full_config");
		JsonLoadContext missing = new JsonLoadContext();
		Expect(missing.LoadFromString(PortableHardwareFixture()) && !RICON_GameRadioEquipment.ParseHardwareProfiles(missing, null, profiles)
			&& !profiles, "portable_references_require_the_external_catalog");
		JsonLoadContext legacy = new JsonLoadContext();
		string legacyInput = "{\"schema\":1,\"radios\":[{\"id\":\"old\",\"txPowerDbm\":30,\"txGainDbi\":0,\"rxGainDbi\":0,\"rxNoiseFigureDb\":4,\"rxSensitivityDbm\":-98}]}";
		Expect(legacy.LoadFromString(legacyInput) && RICON_GameRadioEquipment.ParseHardwareProfiles(legacy, null, profiles)
			&& profiles.Count() == 1, "portable_legacy_radio_config_loads_without_a_catalog");
	}
}
