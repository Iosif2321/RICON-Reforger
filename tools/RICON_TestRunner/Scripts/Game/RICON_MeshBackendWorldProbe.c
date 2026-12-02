//! TOOL_ONLY. Живые серверные компоненты, локальные конечные получатели, без GUI и звука.
class RICON_MeshWorldSink : RICON_GameMeshSink
{
	ref array<ref RICON_MeshDelivery> m_Received = {};
	int m_iBytes;

	override void Receive(RICON_MeshDelivery delivery)
	{
		m_Received.Insert(delivery);
		m_iBytes += delivery.m_aPayload.Count();
	}

	bool Has(int seq, array<int> data)
	{
		foreach (RICON_MeshDelivery packet : m_Received)
		{
			if (packet.m_iSequence != seq || packet.m_aPayload.Count() != data.Count()) continue;
			bool equal = true;
			foreach (int index, int value : data)
				if (value != packet.m_aPayload[index]) equal = false;
			if (equal) return true;
		}
		return false;
	}
}

class RICON_MeshBackendWorldProbe
{
	protected static const ResourceName BEACON = "{9C4E7A11B3020001}PrefabsEditable/RICON/E_RICON_MeshBeacon.et";
	protected static const ResourceName JAMMER = "{EE56E0F7D22A4E10}Prefabs/Radios/RICON_Jammer.et";
	protected BaseWorld m_World;
	protected RICON_GameMeshManager m_Manager;
	protected RICON_MeshNodeComponent m_A, m_B, m_C, m_D, m_M;
	protected ref RICON_GameMeshEndpoint m_AccessA, m_AccessC;
	protected ref RICON_GameMeshEndpoint m_HybridB;
	protected ref RICON_MeshWorldSink m_BSink = new RICON_MeshWorldSink();
	protected ref RICON_MeshWorldSink m_CSink = new RICON_MeshWorldSink();
	protected ref RICON_MeshWorldSink m_DSink = new RICON_MeshWorldSink();
	protected ref array<IEntity> m_aSpawned = {};
	protected ref array<int> m_aData = {17, 0, 197, 255, 10};
	protected vector m_vAnchor, m_vMiddle;
	protected IEntity m_Jammer;
	protected int m_iChecks, m_iFailures, m_iRelayId, m_iRelayGeneration, m_iDeleteMs, m_iMotionMs;

	protected bool Check(bool ok, string label)
	{
		m_iChecks++;
		if (!ok) m_iFailures++;
		PrintFormat("[RICON_MESH_WORLD] check=%1 ok=%2 label=%3", m_iChecks, ok, label);
		return ok;
	}

	protected IEntity Spawn(ResourceName resource, vector position)
	{
		Resource prefab = Resource.Load(resource);
		if (!prefab || !prefab.IsValid()) return null;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		params.Transform[3] = position;
		IEntity entity = GetGame().SpawnEntityPrefab(prefab, m_World, params);
		if (entity)
		{
			m_aSpawned.Insert(entity);
			Physics body = entity.GetPhysics();
			if (body && body.IsDynamic()) body.ChangeSimulationState(SimulationState.COLLISION);
		}
		return entity;
	}

	protected RICON_MeshNodeComponent SpawnMeshBeacon(vector offset, bool forwarding = false)
	{
		IEntity entity = Spawn(BEACON, m_vAnchor + offset);
		if (!entity) return null;
		RICON_MeshNodeComponent node = RICON_MeshNodeComponent.Cast(entity.FindComponent(RICON_MeshNodeComponent));
		if (!node || !node.SetServerMeshTuning("w10_native_probe", 1350, 40) || !node.SetServerMeshForwarding(forwarding)) return null;
		return node;
	}

	void Run()
	{
		RICON_CommsManagerComponent comms = RICON_CommsManagerComponent.GetInstance();
		if (!Check(comms && comms.GetOwner() && RICON_CommsManagerComponent.IsAuthority(), "native_authority_manager")) { Finish(); return; }
		m_World = comms.GetOwner().GetWorld();
		m_Manager = comms.RICON_GetMeshBackend();
		if (!Check(m_World && !m_World.IsEditMode() && m_Manager, "server_queue_in_live_world")) { Finish(); return; }
		PrintFormat("[RICON_MESH_WORLD] server=%1 rpl=%2 epoch=%3", Replication.IsServer(), RplSession.Mode(), comms.GetSessionEpoch());
		m_vAnchor = comms.GetOwner().GetOrigin() + "0 120 0";
		m_A = SpawnMeshBeacon("0 0 0"); m_M = SpawnMeshBeacon("30 0 0", true); m_B = SpawnMeshBeacon("60 0 0"); m_C = SpawnMeshBeacon("62 0 14");
		if (!Check(m_A && m_M && m_B && m_C, "real_beacons_spawned")) { Finish(); return; }
		m_vMiddle = m_M.GetOwner().GetOrigin();
		m_iRelayId = m_M.ReadNodeId();
		GetGame().GetCallqueue().CallLater(FirstTx, 350, false);
	}

	protected void FirstTx()
	{
		m_AccessA = m_Manager.Bind(m_A, true, false);
		RICON_GameMeshEndpoint receiverB = m_Manager.Bind(m_B, false, true, m_BSink);
		m_AccessC = m_Manager.Bind(m_C, true, false, m_CSink);
		m_iRelayGeneration = m_Manager.NodeGeneration(m_iRelayId);
		if (!Check(m_AccessA && receiverB && m_AccessC && m_iRelayGeneration > 0, "bound_endpoint_roles_and_unbound_transit")) { Finish(); return; }
		Check(m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 10, 1500, m_aData) == RICON_EMeshOffer.ACCEPTED, "offer_a_to_b");
		Check(m_Manager.Offer(m_AccessA, m_C.ReadNodeId(), 10, 1500, m_aData) == RICON_EMeshOffer.INVALID, "same_rf_c_excluded_before_enqueue");
		GetGame().GetCallqueue().CallLater(JoinD, 400, false);
	}

	protected void JoinD()
	{
		bool throughRelay = m_BSink.Has(10, m_aData) && m_BSink.m_Received[0].m_aHops.Count() == 3
			&& m_BSink.m_Received[0].m_aHops[1] == m_iRelayId;
		Check(throughRelay, "exact_bytes_delivered_over_two_rf_hops");
		Check(m_CSink.m_Received.Count() == 0 && m_CSink.m_iBytes == 0, "c_zero_packets_and_bytes");
		m_D = SpawnMeshBeacon("64 0 10");
		if (!Check(m_D && m_Manager.Bind(m_D, false, true, m_DSink), "late_node_enters_real_world_and_binds")) { Finish(); return; }
		Check(m_DSink.m_Received.IsEmpty(), "late_d_has_no_previous_delivery");
		Check(m_Manager.Offer(m_AccessA, m_D.ReadNodeId(), 11, 1500, m_aData) == RICON_EMeshOffer.ACCEPTED, "new_packet_for_joined_d");
		GetGame().GetCallqueue().CallLater(MoveRelay, 420, false);
	}

	protected void MoveRelay()
	{
		Check(m_DSink.Has(11, m_aData) && m_DSink.m_Received.Count() == 1 && !m_DSink.Has(10, m_aData), "late_d_receives_only_new_bytes");
		Check(m_BSink.m_Received.Count() == 1 && m_CSink.m_Received.IsEmpty(), "fresh_d_payload_is_addressed");
		PrintFormat("[RICON_MESH_WORLD] addressPhase bPackets=%1 bBytes=%2 cPackets=%3 cBytes=%4 dPackets=%5 dBytes=%6",
			m_BSink.m_Received.Count(), m_BSink.m_iBytes, m_CSink.m_Received.Count(), m_CSink.m_iBytes, m_DSink.m_Received.Count(), m_DSink.m_iBytes);
		m_M.GetOwner().SetOrigin(m_vMiddle + "0 0 180");
		m_iMotionMs = System.GetTickCount();
		GetGame().GetCallqueue().CallLater(TxWithMovedRelay, 330, false);
	}

	protected void TxWithMovedRelay()
	{
		Check(vector.Distance(m_M.GetOwner().GetOrigin(), m_vMiddle) > 100 && m_Manager.NodeGeneration(m_iRelayId) == m_iRelayGeneration,
			"movement_keeps_physical_identity");
		Check(m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 12, 1200, m_aData) == RICON_EMeshOffer.ACCEPTED, "offer_waits_during_partition");
		GetGame().GetCallqueue().CallLater(ReturnRelay, 300, false);
	}

	protected void ReturnRelay()
	{
		Check(!m_BSink.Has(12, m_aData) && m_Manager.PendingCount() == 1, "movement_breaks_actual_path");
		PrintFormat("[RICON_MESH_WORLD] motion_checked_ms=%1", System.GetTickCount() - m_iMotionMs);
		m_M.GetOwner().SetOrigin(m_vMiddle);
		GetGame().GetCallqueue().CallLater(JamFrequencies, 410, false);
	}

	protected bool StartJammer(float frequency, int id)
	{
		m_Jammer = Spawn(JAMMER, m_vAnchor + "60 0 3");
		if (!m_Jammer) return false;
		RICON_JammerComponent component = RICON_JammerComponent.Cast(m_Jammer.FindComponent(RICON_JammerComponent));
		if (!component) return false;
		RICON_RfNoiseEmitter emitter = new RICON_RfNoiseEmitter();
		emitter.m_iEmissionId = id; emitter.m_bActive = true; emitter.m_fTotalPowerDbm = 65;
		RICON_RfNoiseBand band = new RICON_RfNoiseBand();
		band.m_fFrequencyMHz = frequency; band.m_fBandwidthHz = 5000000;
		emitter.m_aBands.Insert(band);
		return component.Configure(emitter);
	}

	protected void JamFrequencies()
	{
		Check(m_BSink.Has(12, m_aData) && m_Manager.PendingCount() == 0, "moving_relay_back_restores_pending_delivery");
		Check(StartJammer(1365, 801), "actual_adjacent_band_jammer_spawned");
		GetGame().GetCallqueue().CallLater(TxAdjacent, 1200, false);
	}

	protected void TxAdjacent()
	{
		Check(m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 13, 600, m_aData) == RICON_EMeshOffer.ACCEPTED, "send_during_adjacent_jammer");
		GetGame().GetCallqueue().CallLater(RetuneJammer, 500, false);
	}

	protected void RetuneJammer()
	{
		Check(m_BSink.Has(13, m_aData), "adjacent_band_does_not_block_mesh");
		if (m_Jammer) SCR_EntityHelper.DeleteEntityAndChildren(m_Jammer);
		Check(StartJammer(1350, 802), "actual_matching_band_jammer_spawned");
		GetGame().GetCallqueue().CallLater(TxJammed, 1200, false);
	}

	protected void TxJammed()
	{
		Check(m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 14, 350, m_aData) == RICON_EMeshOffer.ACCEPTED, "matching_jam_datagram_queued");
		GetGame().GetCallqueue().CallLater(InstallFiber, 530, false);
	}

	protected RICON_TransportPort OpticalPort(RICON_MeshNodeComponent node, RICON_OpticalDeviceTypeProfile profile)
	{
		RICON_TransportPort port = new RICON_TransportPort();
		port.m_iNode = node.ReadNodeId(); port.m_iPort = 1; port.m_iRevision = 1; port.m_Profile = profile;
		port.m_sConnector = "LC"; port.m_fRateBps = 80000; port.m_fWavelengthNm = 1310;
		port.m_fOpticalTxDbm = -2; port.m_fOpticalRxDbm = -20;
		return port;
	}

	protected void InstallFiber()
	{
		Check(!m_BSink.Has(14, m_aData) && m_Manager.PendingCount() == 0, "same_band_jam_expires_without_delivery");
		m_iDeleteMs = System.GetTickCount();
		SCR_EntityHelper.DeleteEntityAndChildren(m_M.GetOwner());
		m_M = null;
		GetGame().GetCallqueue().CallLater(PublishFiber, 120, false);
	}

	protected void PublishFiber()
	{
		Check(m_Manager.NodeGeneration(m_iRelayId) == 0, "native_delete_drops_old_node_generation");
		PrintFormat("[RICON_MESH_WORLD] deletion_checked_ms=%1", System.GetTickCount() - m_iDeleteMs);
		Check(PublishFiberBetween(m_A, m_B, 1500), "typed_fiber_observation_enters_same_queue");
		Check(m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 15, 600, m_aData) == RICON_EMeshOffer.ACCEPTED, "offer_on_available_fiber");
		GetGame().GetCallqueue().CallLater(VerifyFiber, 450, false);
	}

	protected bool PublishFiberBetween(RICON_MeshNodeComponent start, RICON_MeshNodeComponent finish, int validMs)
	{
		RICON_OpticalDeviceTypeProfile profile = new RICON_OpticalDeviceTypeProfile();
		profile.m_eMedium = RICON_EInformationMedium.OPTICAL; profile.m_sTypeId = "test-lc";
		profile.m_fMinWavelengthNm = 1300; profile.m_fMaxWavelengthNm = 1330; profile.m_fMaxReachM = 200; profile.m_fMaxRateBps = 80000;
		profile.m_fMaxTxPowerDbm = 0; profile.m_fMinSensitivityDbm = -30; profile.m_fMaxSensitivityDbm = -10;
		RICON_CablePath line = new RICON_CablePath();
		line.m_sConnector = "LC"; line.m_iRevision = 1;
		RICON_CableSegment segment = new RICON_CableSegment();
		segment.m_fLengthM = vector.Distance(start.GetOwner().GetOrigin(), finish.GetOwner().GetOrigin());
		segment.m_fLossDbPerKm = 3;
		line.m_aSegments.Insert(segment);
		RICON_PortLinkResult observed = line.Evaluate(OpticalPort(start, profile), OpticalPort(finish, profile));
		return observed.m_Link && m_Manager.PublishMedium(observed, start, finish, validMs);
	}

	protected void VerifyFiber()
	{
		Check(m_BSink.Has(15, m_aData) && m_BSink.m_Received.Count() == 4 && m_BSink.m_Received[3].m_aHops.Count() == 2,
			"fiber_delivers_exact_bytes_despite_matching_radio_jammer");
		Check(m_CSink.m_Received.IsEmpty() && m_CSink.m_iBytes == 0 && m_DSink.m_Received.Count() == 1, "neighbor_sinks_remain_isolated");
		if (m_Jammer) SCR_EntityHelper.DeleteEntityAndChildren(m_Jammer);
		m_Jammer = null;
		m_M = SpawnMeshBeacon("30 0 0", true);
		if (!Check(m_M && m_Manager.Bind(m_C, false, true, m_CSink), "positive_control_c_can_bind_after_exclusion")) { Finish(); return; }
		GetGame().GetCallqueue().CallLater(TxCControl, 1200, false);
	}

	protected void TxCControl()
	{
		Check(!m_Manager.EndpointCurrent(m_AccessC) && m_Manager.Offer(m_AccessA, m_C.ReadNodeId(), 16, 600, m_aData) == RICON_EMeshOffer.ACCEPTED,
			"old_c_binding_replaced_and_new_c_deliberately_admitted");
		GetGame().GetCallqueue().CallLater(VerifyCControl, 450, false);
	}

	protected void VerifyCControl()
	{
		Check(m_CSink.Has(16, m_aData) && m_CSink.m_Received.Count() == 1 && m_CSink.m_iBytes == m_aData.Count(), "c_positive_control_observes_exact_payload");
		m_B.SetServerMeshTuning("w10_native_probe", 1365, 40);
		m_HybridB = m_Manager.Bind(m_B, false, true, m_BSink);
		if (!Check(m_HybridB && PublishFiberBetween(m_M, m_B, 2000), "new_tuning_and_fiber_are_separate_edges")) { Finish(); return; }
		Check(m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 17, 600, m_aData) == RICON_EMeshOffer.ACCEPTED, "offer_on_mixed_rf_fiber_path");
		GetGame().GetCallqueue().CallLater(VerifyMixed, 420, false);
	}

	protected void VerifyMixed()
	{
		bool mixed = m_BSink.Has(17, m_aData) && m_BSink.m_Received.Count() == 5 && m_BSink.m_Received[4].m_aHops.Count() == 3;
		if (mixed)
		{
			RICON_MeshDelivery delivery = m_BSink.m_Received[4];
			mixed = delivery.m_aHops[1] == m_M.ReadNodeId() && delivery.m_aEdgeKeys.Count() == 2
				&& !delivery.m_aEdgeKeys[0].Contains("/line.") && delivery.m_aEdgeKeys[1].Contains("/line.");
		}
		Check(mixed, "same_payload_crosses_rf_then_fiber_inside_one_route");
		Check(m_B.TogglePower() && m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 18, 600, m_aData) == RICON_EMeshOffer.INVALID
			&& !m_Manager.EndpointCurrent(m_HybridB), "native_power_event_closes_previous_endpoint");
		bool started = m_B.TogglePower();
		m_HybridB = m_Manager.Bind(m_B, false, true, m_BSink);
		Check(started && m_HybridB && PublishFiberBetween(m_M, m_B, 2000),
			"restored_power_requires_fresh_endpoint_and_medium_observation");
		Check(m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 19, 600, m_aData) == RICON_EMeshOffer.ACCEPTED, "fresh_offer_after_power_restore");
		GetGame().GetCallqueue().CallLater(VerifyPowerRestore, 420, false);
	}

	protected void VerifyPowerRestore()
	{
		Check(!m_BSink.Has(18, m_aData) && m_BSink.Has(19, m_aData), "only_fresh_payload_after_power_cycle");
		int previous = m_Manager.NodeGeneration(m_B.ReadNodeId());
		Check(m_B.TogglePower() && m_B.TogglePower() && !m_Manager.EndpointCurrent(m_HybridB)
			&& m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 20, 600, m_aData) == RICON_EMeshOffer.INVALID
			&& m_Manager.NodeGeneration(m_B.ReadNodeId()) > previous && !m_BSink.Has(20, m_aData), "unobserved_between_polls_power_aba_still_revokes_endpoint");
		Finish();
	}

	protected void Finish()
	{
		foreach (IEntity spawned : m_aSpawned)
			if (spawned && !spawned.IsDeleted()) SCR_EntityHelper.DeleteEntityAndChildren(spawned);
		m_aSpawned.Clear();
		PrintFormat("[RICON_MESH_WORLD] checks=%1 failures=%2", m_iChecks, m_iFailures);
		if (m_iFailures == 0) Print("[RICON_MESH_WORLD] done: PASS");
		else Print("[RICON_MESH_WORLD] done: FAIL");
	}
}

class RICON_MeshRelayWorldProbe : RICON_MeshBackendWorldProbe
{
	protected RICON_MeshNodeComponent m_Second, m_Ordinary, m_FiberEnd, m_Reserve;
	protected int m_iExpiredBefore;

	override void Run()
	{
		RICON_CommsManagerComponent comms = RICON_CommsManagerComponent.GetInstance();
		if (!Check(comms && comms.GetOwner() && RICON_CommsManagerComponent.IsAuthority(), "relay_world_authority")) { Finish(); return; }
		m_World = comms.GetOwner().GetWorld();
		m_Manager = comms.RICON_GetMeshBackend();
		m_vAnchor = comms.GetOwner().GetOrigin() + "0 120 0";
		m_A = SpawnMeshBeacon("0 0 0");
		m_M = SpawnMeshBeacon("30 0 0", true);
		m_Second = SpawnMeshBeacon("60 0 0");
		m_B = SpawnMeshBeacon("90 0 0");
		m_Ordinary = SpawnMeshBeacon("60 0 10");
		m_FiberEnd = SpawnMeshBeacon("90 0 65", true);
		m_Reserve = SpawnMeshBeacon("90 0 34", true);
		if (!Check(m_Manager && m_A && m_M && m_Second && m_B && m_Ordinary && m_FiberEnd && m_Reserve,
			"relay_world_real_nodes_and_endpoints")) { Finish(); return; }
		m_AccessA = m_Manager.Bind(m_A, true, false);
		if (!Check(m_AccessA && m_Manager.Bind(m_B, false, true, m_BSink), "relay_world_bind_authorized_endpoints")) { Finish(); return; }
		m_iExpiredBefore = m_Manager.ExpiredCount();
		Check(m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 30, 220, m_aData) == RICON_EMeshOffer.ACCEPTED, "relay_world_waits_for_authorized_transit");
		GetGame().GetCallqueue().CallLater(EnableMain, 350, false);
	}

	protected void EnableMain()
	{
		Check(m_BSink.m_Received.IsEmpty() && m_Manager.ExpiredCount() == m_iExpiredBefore + 1,
			"relay_world_nearby_ordinary_nodes_do_not_forward");
		Check(m_Second.SetServerMeshForwarding(true) && PublishFiberBetween(m_M, m_FiberEnd, 4000), "relay_world_role_and_standby_fiber_published");
		Check(m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 31, 1000, m_aData) == RICON_EMeshOffer.ACCEPTED, "relay_world_primary_packet_enqueued");
		GetGame().GetCallqueue().CallLater(VerifyMain, 380, false);
	}

	protected void VerifyMain()
	{
		bool exact = m_BSink.Has(31, m_aData) && m_BSink.m_Received.Count() == 1;
		if (exact)
		{
			RICON_MeshDelivery delivery = m_BSink.m_Received[0];
			exact = delivery.m_aHops.Count() == 4 && delivery.m_aHops[1] == m_M.ReadNodeId() && delivery.m_aHops[2] == m_Second.ReadNodeId();
		}
		Check(exact, "relay_world_primary_uses_two_radio_relays");
		Check(m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 32, 950, m_aData) == RICON_EMeshOffer.ACCEPTED, "relay_world_packet_enqueued_before_role_revoke");
		m_Manager.Tick();
		int before = m_Manager.NodeGeneration(m_Second.ReadNodeId());
		bool revoked = m_Second.SetServerMeshForwarding(false);
		m_Manager.Tick();
		Check(revoked && m_Manager.NodeGeneration(m_Second.ReadNodeId()) > before && m_Manager.PendingCount() == 1,
			"relay_world_revoke_updates_generation_with_packet_pending");
		GetGame().GetCallqueue().CallLater(VerifyReserve, 500, false);
	}

	protected bool ArrivedViaReserve(int sequence, int expectedCount, int ttlMs)
	{
		if (!m_BSink.Has(sequence, m_aData) || m_BSink.m_Received.Count() != expectedCount) return false;
		RICON_MeshDelivery delivery = m_BSink.m_Received[expectedCount - 1];
		return delivery.m_iSequence == sequence && delivery.m_aHops.Count() == 5 && delivery.m_aHops[1] == m_M.ReadNodeId()
			&& delivery.m_aHops[2] == m_FiberEnd.ReadNodeId() && delivery.m_aHops[3] == m_Reserve.ReadNodeId()
			&& delivery.m_aEdgeKeys.Count() == 4 && delivery.m_aEdgeKeys[1].Contains("/line.")
			&& delivery.m_iDeliveredAtMs - delivery.m_iOfferedAtMs < ttlMs;
	}

	protected void VerifyReserve()
	{
		Check(ArrivedViaReserve(32, 2, 950), "relay_world_failover_via_rf_fiber_rf_delivers_exactly_once");
		Check(m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 32, 950, m_aData) == RICON_EMeshOffer.DUPLICATE,
			"relay_world_failover_replay_is_rejected");
		m_iExpiredBefore = m_Manager.ExpiredCount();
		Check(m_Reserve.TogglePower() && m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 33, 220, m_aData) == RICON_EMeshOffer.ACCEPTED,
			"relay_world_reserve_power_off");
		GetGame().GetCallqueue().CallLater(VerifyExpiry, 350, false);
	}

	protected void VerifyExpiry()
	{
		Check(m_Manager.ExpiredCount() == m_iExpiredBefore + 1 && m_Manager.PendingCount() == 0
			&& m_BSink.m_Received.Count() == 2 && !m_BSink.Has(33, m_aData), "relay_world_both_paths_lost_packet_expires");
		bool restored = m_Second.SetServerMeshForwarding(true);
		Check(restored && m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 34, 900, m_aData) == RICON_EMeshOffer.ACCEPTED,
			"relay_world_primary_readmitted");
		GetGame().GetCallqueue().CallLater(VerifyRecovery, 420, false);
	}

	protected void VerifyRecovery()
	{
		Check(m_BSink.Has(34, m_aData) && m_BSink.m_Received.Count() == 3 && !m_BSink.Has(33, m_aData), "relay_world_only_fresh_packet_after_recovery");
		Check(m_Reserve.TogglePower() && PublishFiberBetween(m_M, m_FiberEnd, 4000), "relay_world_reserve_back_before_primary_power_loss");
		Check(m_Manager.Offer(m_AccessA, m_B.ReadNodeId(), 35, 900, m_aData) == RICON_EMeshOffer.ACCEPTED,
			"relay_world_packet_enqueued_before_primary_power_loss");
		m_Manager.Tick();
		Check(m_Second.TogglePower() && !m_Second.IsPowered() && m_Manager.PendingCount() == 1,
			"relay_world_main_relay_power_off_with_packet_pending");
		GetGame().GetCallqueue().CallLater(VerifyPowerFailover, 500, false);
	}

	protected void VerifyPowerFailover()
	{
		Check(ArrivedViaReserve(35, 4, 900), "relay_world_primary_power_loss_reroutes_exactly_once");
		Finish();
	}
}

modded class ArmaReforgerScripted
{
	protected ref RICON_MeshBackendWorldProbe m_RICON_MeshWorldProbe;

	override bool OnGameStart()
	{
		bool started = super.OnGameStart();
		string flag;
		if (started && !m_RICON_MeshWorldProbe && System.IsCLIParam("noBackend") && System.IsCLIParam("noSound"))
		{
			if (System.GetCLIParam("riconMeshRelayWorld", flag) && flag == "1") m_RICON_MeshWorldProbe = new RICON_MeshRelayWorldProbe();
			else if (System.GetCLIParam("riconMeshBackendWorld", flag) && flag == "1") m_RICON_MeshWorldProbe = new RICON_MeshBackendWorldProbe();
			if (m_RICON_MeshWorldProbe) GetCallqueue().CallLater(m_RICON_MeshWorldProbe.Run, 1500, false);
		}
		return started;
	}
}
