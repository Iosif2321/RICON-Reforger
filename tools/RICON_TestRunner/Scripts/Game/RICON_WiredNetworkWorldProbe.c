//! TOOL_ONLY. Кабельные соединения проходят через серверный API, позиции берутся из мира.
class RICON_WiredNetworkWorldFixture : RICON_TransportFixtures
{
	static RICON_TransportPort Endpoint(RICON_MeshNodeComponent node, int ordinal, bool optical = false)
	{
		RICON_TransportPort port;
		if (optical) port = Port(node.ReadNodeId(), Optical(), "LC");
		else port = Port(node.ReadNodeId(), Copper(), "RJ45");
		port.m_iPort = ordinal;
		return port;
	}

	static RICON_CablePath Line(bool optical, RICON_MeshNodeComponent a, RICON_MeshNodeComponent b)
	{
		float meters = vector.Distance(a.GetOwner().GetOrigin(), b.GetOwner().GetOrigin()) + 1;
		if (optical) return Cable("LC", meters);
		return Cable("RJ45", meters);
	}
}

class RICON_WiredNetworkWorldProbe : RICON_MeshBackendWorldProbe
{
	protected static const ResourceName MAST = "{5978412DAD443AF9}PrefabsEditable/RICON/E_RICON_Relay_Mast.et";
	protected static const ResourceName PORTABLE_RADIO = "{5A7F6D9C291C4E03}Prefabs/Radios/RICON_PortablePacketRadio.et";
	protected static const ResourceName MODULE = "{B8B7CA10EB894B40}Prefabs/RICON_Portable/RICON_TestRackModule.et";
	protected static const ResourceName WIRED_NODE = "{5DE11A79A03DC901}Prefabs/Radios/RICON_WiredNode.et";
	protected static const int TEST_TTL_MS = 450;
	protected static const int RF_WITNESS_MS = 15000;
	protected static const int FIRST_RADIO_KHZ = 38000;
	protected static const int OTHER_RADIO_KHZ = 44000;
	protected static const string WEST = "w11-radio";
	protected static const string LAN = "w11-lan";
	protected static const string REMOTE = "w11-remote";

	protected IEntity m_Mast, m_Switch, m_Router;
	protected RICON_MeshNodeComponent m_RfIn, m_GatewayOut, m_SwitchIn, m_SwitchB, m_SwitchC, m_SwitchRouter, m_RouterIn, m_RouterOut;
	protected RICON_RadioRackComponent m_Rack;
	protected ref RICON_PortLinkResult m_Ingress;
	protected ref RICON_TransportGateway m_PolicyB, m_PolicyD;
	protected ref RICON_GameMeshEndpoint m_LocalSource;
	protected IEntity m_BranchCableEntity;
	protected string m_sCableKeyBeforeDeletion, m_sReconnectedCableKey;
	protected BaseRadioComponent m_SourceRadio;
	protected BaseTransceiver m_SourceTransceiver;
	protected int m_iSourceGenerationBeforeRetune;
	protected string m_sIngressKeyBeforeRetune;

	override void Run()
	{
		RICON_CommsManagerComponent comms = RICON_CommsManagerComponent.GetInstance();
		m_World = GetGame().GetWorld();
		if (!Check(comms && comms.GetOwner() && m_World && !m_World.IsEditMode() && Replication.IsServer()
			&& !Replication.IsClient() && RplSession.Mode() == RplMode.None, "authority_standalone_world")) { Finish(); return; }
		m_Manager = comms.RICON_GetMeshBackend();
		m_vAnchor = comms.GetOwner().GetOrigin() + "0 120 0";
		if (!Check(m_Manager && SetupHosts(), "real_mast_and_managed_wired_ports_spawn")) { Finish(); return; }
		if (!Check(InstallGateway(), "stationary_ethernet_gateway_module_installed")) { Finish(); return; }
		if (!Check(RegisterPhysicalPorts(), "typed_ports_registered_with_real_host_children")) { Finish(); return; }
		if (!Check(ConnectPhysicalNetwork(), "copper_switch_branches_and_fiber_connected")) { Finish(); return; }
		BeginDatagrams();
	}

	protected RICON_MeshNodeComponent SpawnPortNode(vector offset, string network, bool forwarding, IEntity host = null)
	{
		ResourceName prefab = WIRED_NODE;
		float frequencyMHz = 2450, reachM = 0.25;
		if (network == WEST) { prefab = BEACON; frequencyMHz = 1350; reachM = 40; }
		IEntity owner = Spawn(prefab, m_vAnchor + offset);
		if (!owner) return null;
		RICON_MeshNodeComponent node = RICON_MeshNodeComponent.Cast(owner.FindComponent(RICON_MeshNodeComponent));
		if (!node || !node.SetServerMeshTuning(network, frequencyMHz, reachM) || !node.SetServerMeshForwarding(forwarding)) return null;
		if (host)
		{
			host.AddChild(owner, -1, EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM);
			if (owner.GetParent() != host) return null;
		}
		return node;
	}

	protected bool SetupHosts()
	{
		m_Mast = Spawn(MAST, m_vAnchor + "10 0 2");
		if (!m_Mast) return false;
		m_A = SpawnRadioA();
		m_RfIn = SpawnPortNode("10 0 0", WEST, true, m_Mast);
		m_GatewayOut = SpawnPortNode("11 0 0", LAN, true, m_Mast);
		m_SwitchIn = SpawnPortNode("23 0 0", LAN, true);
		m_RouterIn = SpawnPortNode("43 0 4", LAN, true);
		if (!m_A || !m_RfIn || !m_GatewayOut || !m_SwitchIn || !m_RouterIn
			|| !m_RfIn.SetServerMeshTuning(WEST, m_SourceTransceiver.GetFrequency() * 0.001, 40)) return false;
		m_Switch = m_SwitchIn.GetOwner(); m_Router = m_RouterIn.GetOwner();
		m_SwitchB = SpawnPortNode("23 0 1", LAN, true, m_Switch);
		m_SwitchC = SpawnPortNode("23 0 2", LAN, true, m_Switch);
		m_SwitchRouter = SpawnPortNode("23 0 3", LAN, true, m_Switch);
		m_RouterOut = SpawnPortNode("43 0 5", REMOTE, true, m_Router);
		m_B = SpawnPortNode("35 0 0", LAN, false);
		m_C = SpawnPortNode("34 0 9", LAN, false);
		m_D = SpawnPortNode("56 0 4", REMOTE, false);
		return m_SwitchB && m_SwitchC && m_SwitchRouter && m_RouterOut && m_B && m_C && m_D;
	}

	protected RICON_MeshNodeComponent SpawnRadioA()
	{
		IEntity source = Spawn(PORTABLE_RADIO, m_vAnchor);
		if (!source) return null;
		m_SourceRadio = RICON_GameRadioEquipment.ReadNativeRadio(source);
		int index = RICON_GameRadioEquipment.RadioSlotIndex(m_SourceRadio, 0);
		RICON_MeshNodeComponent mesh = RICON_MeshNodeComponent.Cast(source.FindComponent(RICON_MeshNodeComponent));
		if (!mesh || index < 0 || RICON_GameRadioEquipment.ReadType(m_SourceRadio) != RICON_EGameRadioEquipment.POCKET) return null;
		m_SourceTransceiver = m_SourceRadio.GetTransceiver(index);
		m_SourceRadio.SetPower(false);
		m_SourceTransceiver.SetFrequency(FIRST_RADIO_KHZ);
		m_SourceRadio.SetPower(true);
		if (!Check(m_SourceRadio.IsPowered() && m_SourceTransceiver.GetFrequency() == FIRST_RADIO_KHZ && mesh.IsPowered(),
			"portable_a_uses_native_power_and_actual_frequency")) return null;
		if (!mesh.SetServerMeshTuning(WEST, m_SourceTransceiver.GetFrequency() * 0.001, 40) || !mesh.SetServerMeshForwarding(false)) return null;
		return mesh;
	}

	protected bool InstallGateway()
	{
		string modulesText = "{\"schema\":1,\"moduleCatalog\":[{\"id\":\"ethernetGw\",\"kind\":\"gateway\",\"socket\":\"g\",\"inputMedium\":\"radio\",\"outputMedium\":\"ethernet\",\"capacityBps\":40000,\"delayMs\":2}]}";
		string racksText = "{\"schema\":1,\"radios\":[],\"racks\":[{\"id\":\"w11-fixture\",\"catalog\":\"station\",\"slots\":[{\"id\":\"forward\",\"kind\":\"gateway\",\"socket\":\"g\",\"allowed\":[\"ethernetGw\"]}]}]}";
		JsonLoadContext modules = new JsonLoadContext(), racks = new JsonLoadContext();
		ref map<string, ref RICON_PortableModuleDefinition> catalog;
		ref map<string, ref RICON_RadioRackConfig> configs;
		if (!modules.LoadFromString(modulesText) || !RICON_PortableModuleDefinition.ParseCatalog(modules, catalog, "station")
			|| !racks.LoadFromString(racksText) || !RICON_RadioRackConfig.ParseRacks(racks, null, configs, catalog)) return false;
		m_Rack = RICON_RadioRackComponent.Cast(m_Mast.FindComponent(RICON_RadioRackComponent));
		IEntity itemEntity = Spawn(MODULE, m_Mast.GetOrigin() + "0 2 0");
		if (!m_Rack || !itemEntity || !m_Rack.Configure(configs.Get("id:w11-fixture"))) return false;
		RICON_RadioModuleItemComponent item = RICON_RadioModuleItemComponent.Cast(itemEntity.FindComponent(RICON_RadioModuleItemComponent));
		RICON_RadioModuleItemComponent previous;
		return item && item.Configure(catalog.Get("ethernetGw")) && m_Rack.SetModule("forward", m_Rack.Revision("forward"), item, previous) && !previous;
	}

	protected bool AddPort(IEntity host, string name, RICON_MeshNodeComponent location, int ordinal, bool optical = false)
	{
		return m_Manager.AddWiredPort(host, name, location, RICON_WiredNetworkWorldFixture.Endpoint(location, ordinal, optical));
	}

	protected bool RegisterPhysicalPorts()
	{
		return AddPort(m_Mast, "out", m_GatewayOut, 1) && AddPort(m_Switch, "in", m_SwitchIn, 1)
			&& AddPort(m_Switch, "out-b", m_SwitchB, 2) && AddPort(m_Switch, "out-c", m_SwitchC, 3)
			&& AddPort(m_Switch, "out-router", m_SwitchRouter, 4) && AddPort(m_Router, "in", m_RouterIn, 1)
			&& AddPort(m_Router, "out", m_RouterOut, 2, true) && AddPort(m_B.GetOwner(), "in", m_B, 1)
			&& AddPort(m_C.GetOwner(), "in", m_C, 1) && AddPort(m_D.GetOwner(), "in", m_D, 1, true);
	}

	protected bool ConnectPhysicalNetwork()
	{
		RICON_CablePath wrong = RICON_WiredNetworkWorldFixture.Line(true, m_SwitchB, m_B);
		Check(!m_Manager.ConnectWiredCable("wrong-medium", m_Switch, "out-b", m_B.GetOwner(), "in", wrong),
			"fiber_cannot_be_connected_to_rj45_ports");
		RICON_CablePath feed = RICON_WiredNetworkWorldFixture.Line(false, m_GatewayOut, m_SwitchIn);
		RICON_CablePath branchC = RICON_WiredNetworkWorldFixture.Line(false, m_SwitchC, m_C);
		RICON_CablePath routerIn = RICON_WiredNetworkWorldFixture.Line(false, m_SwitchRouter, m_RouterIn);
		RICON_CablePath routerOut = RICON_WiredNetworkWorldFixture.Line(true, m_RouterOut, m_D);
		return m_Manager.ConnectWiredCable("feed", m_Mast, "out", m_Switch, "in", feed)
			&& ConnectBranchB()
			&& m_Manager.ConnectWiredCable("branch-c", m_Switch, "out-c", m_C.GetOwner(), "in", branchC)
			&& m_Manager.ConnectWiredCable("router-in", m_Switch, "out-router", m_Router, "in", routerIn)
			&& m_Manager.ConnectWiredCable("router-out", m_Router, "out", m_D.GetOwner(), "in", routerOut)
			&& m_Manager.ConnectWiredSwitch("switch-b", m_Switch, "in", "out-b", 1)
			&& m_Manager.ConnectWiredSwitch("switch-c", m_Switch, "in", "out-c", 1)
			&& m_Manager.ConnectWiredSwitch("switch-router", m_Switch, "in", "out-router", 1);
	}

	protected bool ConnectBranchB()
	{
		m_BranchCableEntity = Spawn(MODULE, m_SwitchB.GetOwner().GetOrigin() + "0 1 0");
		RICON_CablePath path = RICON_WiredNetworkWorldFixture.Line(false, m_SwitchB, m_B);
		return m_BranchCableEntity && m_Manager.ConnectWiredCable("branch-b", m_Switch, "out-b", m_B.GetOwner(), "in", path, false, m_BranchCableEntity);
	}

	protected RICON_TransportGateway Policy(RICON_MeshNodeComponent from, RICON_MeshNodeComponent target)
	{
		RICON_TransportGateway policy = new RICON_TransportGateway();
		policy.m_iOrigin = from.ReadNodeId(); policy.m_iOriginGeneration = m_Manager.NodeGeneration(policy.m_iOrigin);
		policy.m_iRecipient = target.ReadNodeId(); policy.m_iRecipientGeneration = m_Manager.NodeGeneration(policy.m_iRecipient);
		policy.m_bIngressAllowed = true; policy.m_bEgressAllowed = true;
		policy.m_fRateBps = 40000; policy.m_fDelayMs = 2;
		return policy;
	}

	protected bool PublishRackRoutes()
	{
		RICON_PortLinkResult feed = m_Manager.ReadWiredLink("feed");
		int revision = m_Rack.Revision("forward");
		return feed && feed.m_Link && feed.m_Link.m_eKind == RICON_EMeshBackboneKind.ETHERNET_CABLE
			&& m_Rack.PublishGateway("forward", revision, m_Manager, m_RfIn, m_GatewayOut, m_Ingress, feed, m_PolicyB, RF_WITNESS_MS)
			&& m_Rack.PublishGateway("forward", revision, m_Manager, m_RfIn, m_GatewayOut, m_Ingress, feed, m_PolicyD, RF_WITNESS_MS);
	}

	protected void BeginDatagrams()
	{
		m_AccessA = m_Manager.Bind(m_A, true, false);
		m_LocalSource = m_Manager.Bind(m_SwitchIn, true, false);
		RICON_GameMeshEndpoint b = m_Manager.Bind(m_B, false, true, m_BSink);
		RICON_GameMeshEndpoint c = m_Manager.Bind(m_C, false, true, m_CSink);
		RICON_GameMeshEndpoint d = m_Manager.Bind(m_D, false, true, m_DSink);
		if (!Check(m_AccessA && m_LocalSource && b && c && d, "authorized_and_control_endpoints_observed")) { Finish(); return; }
		m_Ingress = m_Manager.ObservePacketRadio(m_A, m_RfIn, RF_WITNESS_MS);
		if (!Check(m_Ingress && m_Ingress.m_Link && m_Ingress.m_Link.m_eKind == RICON_EMeshBackboneKind.PACKET_RADIO
			&& m_Ingress.m_Link.m_iNodeA == m_A.ReadNodeId() && m_Ingress.m_Link.m_iNodeB == m_RfIn.ReadNodeId(),
			"radio_ingress_is_evaluated_and_published_from_live_world")) { Finish(); return; }
		m_PolicyB = Policy(m_A, m_B); m_PolicyD = Policy(m_A, m_D);
		if (!Check(m_Manager.ConnectWiredRouter("scoped-router", m_Router, "in", "out", "router-in", "router-out", m_PolicyD)
			&& PublishRackRoutes(), "scoped_router_and_radio_gateway_publish_through_actual_wired_witnesses")) { Finish(); return; }
		Check(Offer(m_AccessA, m_B, 110) && Offer(m_AccessA, m_D, 111), "allowed_destinations_enqueue_through_switch");
		Check(!Offer(m_AccessA, m_C, 112), "gateway_rejects_unauthorized_c_with_existing_branch");
		GetGame().GetCallqueue().CallLater(VerifyThenPowerOffBranch, 350, false);
	}

	protected bool Offer(RICON_GameMeshEndpoint source, RICON_MeshNodeComponent destination, int sequence)
	{
		return m_Manager.Offer(source, destination.ReadNodeId(), sequence, TEST_TTL_MS, m_aData) == RICON_EMeshOffer.ACCEPTED;
	}

	protected bool ReceivedRoute(RICON_MeshWorldSink sink, int sequence, int count, RICON_MeshNodeComponent last, RICON_MeshNodeComponent via)
	{
		if (!sink.Has(sequence, m_aData) || sink.m_Received.Count() != count || sink.m_iBytes != count * m_aData.Count()) return false;
		RICON_MeshDelivery delivery = sink.m_Received[count - 1];
		return delivery.m_iSequence == sequence && delivery.m_iSource == m_A.ReadNodeId() && delivery.m_iDestination == last.ReadNodeId()
			&& !delivery.m_aEdgeKeys.IsEmpty() && "rf.native." + delivery.m_aEdgeKeys[0] == m_Ingress.m_Link.m_sPortKey
			&& delivery.m_aHops.Contains(m_GatewayOut.ReadNodeId()) && delivery.m_aHops.Contains(m_SwitchIn.ReadNodeId())
			&& delivery.m_aHops.Contains(via.ReadNodeId());
	}

	protected void VerifyThenPowerOffBranch()
	{
		Check(ReceivedRoute(m_BSink, 110, 1, m_B, m_SwitchB), "b_receives_exact_payload_via_physical_switch_branch");
		Check(ReceivedRoute(m_DSink, 111, 1, m_D, m_RouterOut) && m_DSink.m_Received[0].m_aHops.Contains(m_RouterIn.ReadNodeId()),
			"d_receives_exact_payload_through_scoped_router_and_fiber");
		Check(m_CSink.m_Received.IsEmpty() && m_CSink.m_iBytes == 0, "unpermitted_c_sees_zero_packets_and_bytes");
		Check(m_Manager.SetWiredPortPower(m_Switch, "out-b", false), "one_physical_output_port_powered_off");
		Offer(m_AccessA, m_B, 113);
		Check(Offer(m_AccessA, m_D, 114) && Offer(m_LocalSource, m_C, 115), "router_and_local_c_remain_available_during_b_failure");
		GetGame().GetCallqueue().CallLater(RestoreBranch, 520, false);
	}

	protected void RestoreBranch()
	{
		Check(m_BSink.m_Received.Count() == 1 && !m_BSink.Has(113, m_aData), "powered_off_b_branch_drops_delivery");
		Check(ReceivedRoute(m_DSink, 114, 2, m_D, m_RouterOut), "d_branch_survives_b_failure");
		Check(m_CSink.Has(115, m_aData) && m_CSink.m_Received.Count() == 1
			&& m_CSink.m_Received[0].m_iSource == m_SwitchIn.ReadNodeId(), "c_positive_local_control_proves_live_wired_branch");
		Check(m_Manager.SetWiredPortPower(m_Switch, "out-b", true) && Offer(m_AccessA, m_B, 116), "same_physical_port_recovers_branch");
		GetGame().GetCallqueue().CallLater(VerifyRecovery, 350, false);
	}

	protected void VerifyRecovery()
	{
		Check(ReceivedRoute(m_BSink, 116, 2, m_B, m_SwitchB) && !m_BSink.Has(113, m_aData), "recovered_b_receives_only_new_datagram");
		Check(m_CSink.m_Received.Count() == 1 && m_DSink.m_Received.Count() == 2, "recovery_does_not_duplicate_on_other_branches");
		Check(m_Rack.SetRackPower(false) && !Offer(m_AccessA, m_B, 117) && !Offer(m_AccessA, m_D, 118),
			"common_gateway_power_loss_revokes_both_rf_routes");
		Check(Offer(m_LocalSource, m_C, 119), "local_lan_remains_available_without_gateway");
		GetGame().GetCallqueue().CallLater(RestoreCommonGateway, 350, false);
	}

	protected void RestoreCommonGateway()
	{
		Check(m_CSink.Has(119, m_aData) && m_CSink.m_Received.Count() == 2 && m_BSink.m_Received.Count() == 2 && m_DSink.m_Received.Count() == 2,
			"gateway_outage_has_no_remote_deliveries_and_lan_positive_control");
		Check(m_Rack.SetRackPower(true) && !Offer(m_AccessA, m_B, 120) && !Offer(m_AccessA, m_D, 121),
			"power_restore_does_not_revive_stale_gateway_admissions");
		if (!Check(PublishRackRoutes() && Offer(m_AccessA, m_B, 122) && Offer(m_AccessA, m_D, 123),
			"new_gateway_admissions_restore_both_remote_services")) { Finish(); return; }
		GetGame().GetCallqueue().CallLater(VerifyCommonGatewayRecovery, 350, false);
	}

	protected void VerifyCommonGatewayRecovery()
	{
		Check(ReceivedRoute(m_BSink, 122, 3, m_B, m_SwitchB) && ReceivedRoute(m_DSink, 123, 3, m_D, m_RouterOut)
			&& m_CSink.m_Received.Count() == 2, "common_gateway_recovers_exact_bytes_without_replay");
		RICON_PortLinkResult before = m_Manager.ReadWiredLink("branch-b");
		if (!Check(m_BranchCableEntity && before && before.m_Link, "branch_b_has_live_cable_entity_and_directed_witness")) { Finish(); return; }
		m_sCableKeyBeforeDeletion = before.m_Link.m_sPortKey;
		SCR_EntityHelper.DeleteEntityAndChildren(m_BranchCableEntity);
		RICON_PortLinkResult after = m_Manager.ReadWiredLink("branch-b");
		Check(after && !after.m_Link, "deleting_cable_entity_revokes_physical_link");
		Offer(m_AccessA, m_B, 124);
		Check(Offer(m_AccessA, m_D, 125) && Offer(m_LocalSource, m_C, 126), "independent_routes_enqueue_after_cable_entity_deletion");
		GetGame().GetCallqueue().CallLater(RestoreDeletedCable, 520, false);
	}

	protected void RestoreDeletedCable()
	{
		Check(m_BSink.m_Received.Count() == 3 && !m_BSink.Has(124, m_aData) && ReceivedRoute(m_DSink, 125, 4, m_D, m_RouterOut)
			&& m_CSink.Has(126, m_aData) && m_CSink.m_Received.Count() == 3, "deleted_cable_blocks_b_but_keeps_local_c_and_routed_d");
		if (!Check(ConnectBranchB(), "new_cable_entity_can_reuse_deleted_link_name")) { Finish(); return; }
		RICON_PortLinkResult restored = m_Manager.ReadWiredLink("branch-b");
		Check(restored && restored.m_Link && restored.m_Link.m_sPortKey != m_sCableKeyBeforeDeletion
			&& Offer(m_AccessA, m_B, 127) && Offer(m_AccessA, m_D, 128), "replacement_cable_publishes_new_identity_and_accepts_fresh_packets");
		GetGame().GetCallqueue().CallLater(ReconnectCableWithoutTick, 350, false);
	}

	protected void ReconnectCableWithoutTick()
	{
		Check(ReceivedRoute(m_BSink, 127, 4, m_B, m_SwitchB) && ReceivedRoute(m_DSink, 128, 5, m_D, m_RouterOut),
			"replacement_cable_delivers_fresh_b_without_disrupting_d");
		RICON_PortLinkResult before = m_Manager.ReadWiredLink("branch-b");
		IEntity former = m_BranchCableEntity;
		if (!Check(before && before.m_Link && m_Manager.DisconnectWiredLink("branch-b") && ConnectBranchB(),
			"same_name_disconnect_and_reconnect_before_manager_tick")) { Finish(); return; }
		RICON_PortLinkResult after = m_Manager.ReadWiredLink("branch-b");
		if (!Check(after && after.m_Link && m_BranchCableEntity != former && after.m_Link.m_sPortKey != before.m_Link.m_sPortKey,
			"fast_reconnect_uses_distinct_cable_entity_and_key")) { Finish(); return; }
		m_sReconnectedCableKey = after.m_Link.m_sPortKey;
		Check(Offer(m_AccessA, m_B, 129) && Offer(m_AccessA, m_D, 130), "fast_reconnect_accepts_fresh_packets_on_both_branches");
		GetGame().GetCallqueue().CallLater(RevokeTransit, 350, false);
	}

	protected void RevokeTransit()
	{
		bool freshCable = ReceivedRoute(m_BSink, 129, 5, m_B, m_SwitchB);
		if (freshCable)
		{
			array<string> edges = m_BSink.m_Received[4].m_aEdgeKeys;
			freshCable = !edges.IsEmpty() && edges[edges.Count() - 1].Contains("/" + m_sReconnectedCableKey + "/");
		}
		Check(freshCable && ReceivedRoute(m_DSink, 130, 6, m_D, m_RouterOut),
			"fresh_delivery_uses_new_cable_after_fast_reconnect");
		Check(m_SwitchB.SetServerMeshForwarding(false), "revoke_explicit_transit_role_for_branch_b");
		RICON_PortLinkResult physical = m_Manager.ReadWiredLink("branch-b");
		Check(physical && physical.m_Link, "transit_role_revocation_preserves_physical_cable");
		Offer(m_AccessA, m_B, 131);
		Check(Offer(m_AccessA, m_D, 132), "branch_d_enqueue_independent_of_b_transit_role");
		GetGame().GetCallqueue().CallLater(RestoreTransit, 520, false);
	}

	protected void RestoreTransit()
	{
		Check(m_BSink.m_Received.Count() == 5 && !m_BSink.Has(131, m_aData) && ReceivedRoute(m_DSink, 132, 7, m_D, m_RouterOut),
			"role_revocation_blocks_only_transit_b_and_d_still_delivers");
		Check(m_SwitchB.SetServerMeshForwarding(true) && Offer(m_AccessA, m_B, 134) && Offer(m_AccessA, m_D, 135),
			"role_recovery_accepts_fresh_packets_for_b_and_d");
		GetGame().GetCallqueue().CallLater(VerifyTransitRecovery, 350, false);
	}

	protected void VerifyTransitRecovery()
	{
		Check(ReceivedRoute(m_BSink, 134, 6, m_B, m_SwitchB) && ReceivedRoute(m_DSink, 135, 8, m_D, m_RouterOut)
			&& !m_BSink.Has(131, m_aData) && m_CSink.m_Received.Count() == 3, "transit_recovery_delivers_exactly_once_without_replay");
		m_iSourceGenerationBeforeRetune = m_Manager.NodeGeneration(m_A.ReadNodeId());
		m_sIngressKeyBeforeRetune = m_Ingress.m_Link.m_sPortKey;
		m_SourceTransceiver.SetFrequency(OTHER_RADIO_KHZ);
		if (!Check(m_SourceTransceiver.GetFrequency() == OTHER_RADIO_KHZ, "portable_a_native_frequency_changed")) { Finish(); return; }
		GetGame().GetCallqueue().CallLater(VerifyRfRetune, 550, false);
	}

	protected void VerifyRfRetune()
	{
		RICON_MeshNode observed = m_A.ToPureNode();
		PrintFormat("[RICON_WIRED_NETWORK_WORLD] nativeKHz=%1 meshMHz=%2 nativeProfile=%3 revision=%4 before=%5 after=%6",
			m_SourceTransceiver.GetFrequency(), observed.m_fFrequencyMHz, observed.m_NativePacketRadio != null,
			m_A.ReadMeshObservationRevision(), m_iSourceGenerationBeforeRetune, m_Manager.NodeGeneration(m_A.ReadNodeId()));
		RICON_PortLinkResult mismatched = m_Manager.ObservePacketRadio(m_A, m_RfIn, RF_WITNESS_MS);
		Check(mismatched && !mismatched.m_Link && m_Manager.NodeGeneration(m_A.ReadNodeId()) != m_iSourceGenerationBeforeRetune,
			"native_retune_revokes_live_ingress_and_old_generation");
		m_AccessA = m_Manager.Bind(m_A, true, false);
		Check(m_AccessA && !Offer(m_AccessA, m_B, 136) && !Offer(m_AccessA, m_D, 137),
			"even_current_endpoint_cannot_use_revoked_radio_gateway_routes");
		Check(Offer(m_LocalSource, m_C, 138), "lan_datagram_enqueued_while_portable_rf_ingress_is_unavailable");
		GetGame().GetCallqueue().CallLater(RestoreRadioFrequency, 520, false);
	}

	protected void RestoreRadioFrequency()
	{
		Check(m_CSink.Has(138, m_aData) && m_CSink.m_Received.Count() == 4 && m_BSink.m_Received.Count() == 6 && m_DSink.m_Received.Count() == 8,
			"lan_delivers_during_native_radio_break_and_remote_receivers_get_no_bytes");
		m_SourceTransceiver.SetFrequency(FIRST_RADIO_KHZ);
		if (!Check(m_SourceTransceiver.GetFrequency() == FIRST_RADIO_KHZ, "portable_a_restores_original_native_frequency")) { Finish(); return; }
		GetGame().GetCallqueue().CallLater(AdmitFreshRadioFlow, 550, false);
	}

	protected void AdmitFreshRadioFlow()
	{
		m_Ingress = m_Manager.ObservePacketRadio(m_A, m_RfIn, RF_WITNESS_MS);
		m_AccessA = m_Manager.Bind(m_A, true, false);
		if (!Check(m_Ingress && m_Ingress.m_Link && m_AccessA && m_Ingress.m_Link.m_sPortKey != m_sIngressKeyBeforeRetune
			&& !Offer(m_AccessA, m_B, 139) && !Offer(m_AccessA, m_D, 140),
			"matching_frequency_alone_does_not_restore_previous_gateway_admissions")) { Finish(); return; }
		m_PolicyB = Policy(m_A, m_B); m_PolicyD = Policy(m_A, m_D);
		m_Manager.DisconnectWiredLink("scoped-router");
		if (!Check(m_Manager.ConnectWiredRouter("scoped-router", m_Router, "in", "out", "router-in", "router-out", m_PolicyD)
			&& PublishRackRoutes() && Offer(m_AccessA, m_B, 141) && Offer(m_AccessA, m_D, 142),
			"new_gateway_and_router_admissions_bind_the_restored_radio_generation")) { Finish(); return; }
		GetGame().GetCallqueue().CallLater(VerifyFreshRadioFlow, 350, false);
	}

	protected void VerifyFreshRadioFlow()
	{
		Check(ReceivedRoute(m_BSink, 141, 7, m_B, m_SwitchB) && ReceivedRoute(m_DSink, 142, 9, m_D, m_RouterOut)
			&& !m_BSink.Has(136, m_aData) && !m_DSink.Has(137, m_aData) && m_CSink.m_Received.Count() == 4,
			"restored_radio_routes_deliver_new_exact_payloads_only");
		Finish();
	}

	override protected bool Check(bool ok, string label)
	{
		m_iChecks++;
		if (!ok) m_iFailures++;
		PrintFormat("[RICON_WIRED_NETWORK_WORLD] check=%1 ok=%2 label=%3", m_iChecks, ok, label);
		return ok;
	}

	override protected void Finish()
	{
		foreach (IEntity spawned : m_aSpawned)
			if (spawned && !spawned.IsDeleted()) SCR_EntityHelper.DeleteEntityAndChildren(spawned);
		m_aSpawned.Clear();
		PrintFormat("[RICON_WIRED_NETWORK_WORLD] checks=%1 failures=%2", m_iChecks, m_iFailures);
		if (m_iFailures == 0) Print("[RICON_WIRED_NETWORK_WORLD] done: PASS");
		else Print("[RICON_WIRED_NETWORK_WORLD] done: FAIL");
	}
}

modded class ArmaReforgerScripted
{
	protected ref RICON_WiredNetworkWorldProbe m_RICON_WiredNetworkWorldProbe;

	override bool OnGameStart()
	{
		bool started = super.OnGameStart();
		string flag;
		if (started && !m_RICON_WiredNetworkWorldProbe && System.IsCLIParam("noBackend") && System.IsCLIParam("noSound")
			&& System.GetCLIParam("riconWiredNetworkWorld", flag) && flag == "1")
		{
			m_RICON_WiredNetworkWorldProbe = new RICON_WiredNetworkWorldProbe();
			GetCallqueue().CallLater(m_RICON_WiredNetworkWorldProbe.Run, 1500, false);
		}
		return started;
	}
}
