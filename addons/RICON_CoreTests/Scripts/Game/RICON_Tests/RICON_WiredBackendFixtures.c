class RICON_WiredBackendFixtures : RICON_TransportFixtures
{
	protected static void TypedPortsAndSwitch()
	{
		RICON_WiredDeviceTypeProfile copper = Copper();
		RICON_OpticalDeviceTypeProfile optical = Optical();
		RICON_TransportPort copperDefinition = Port(90, copper, "RJ45");
		RICON_TransportPort opticalDefinition = Port(91, optical, "LC", 50000);
		copperDefinition.m_bTransmit = false;
		opticalDefinition.m_bReceive = false;
		RICON_TransportPort ingress = copperDefinition.CopyWired(2, 15);
		RICON_TransportPort egress = opticalDefinition.CopyWired(3, 16);
		Expect(ingress && egress && ingress.Key() == "2.15.1" && egress.Key() == "3.16.1", "w11_typed_snapshot_has_server_assigned_port_ids");
		if (!ingress || !egress) return;
		copper.m_fMaxReachM = 0;
		optical.m_fMinWavelengthNm = 1400;
		opticalDefinition.m_fWavelengthNm = 1550;
		Expect(ingress.m_Profile.m_fMaxReachM == 100 && egress.m_fWavelengthNm == 1310
			&& RICON_OpticalDeviceTypeProfile.Cast(egress.m_Profile).m_fMinWavelengthNm == 1300, "w11_registered_port_keeps_frozen_media_profile");
		Expect(!Port(1, Copper(), "LC").CopyWired(4, 17) && !opticalDefinition.CopyWired(5, 18)
			&& !Port(6, Rf(RICON_EInformationMedium.RADIO, 100), "RF").CopyWired(6, 19), "w11_wired_port_rejects_wrong_connector_wavelength_and_rf");
		RICON_PortLinkResult sw = RICON_PortLinkResult.SwitchPorts(ingress, egress, 1.25);
		Expect(sw.m_Link && sw.m_Link.m_iNodeA == 2 && sw.m_Link.m_iNodeB == 3 && sw.m_Link.m_bDirected
			&& sw.m_Link.m_fCapacityBps == 50000 && sw.m_Link.m_fLatencyMs == 1.25 && sw.m_Link.m_iOrigin == 0,
			"w11_switch_turns_receive_into_transmit_at_port_bottleneck");
		Expect(RICON_PortLinkResult.SwitchPorts(egress, ingress, 1.25).m_sReason == "WRONG_DIRECTION", "w11_switch_has_no_unconfigured_reverse_edge");
		egress.m_bPowered = false;
		Expect(RICON_PortLinkResult.SwitchPorts(ingress, egress, 1.25).m_sReason == "POWER_OFF", "w11_switch_output_power_is_required");

		RICON_GameWiredLink route = new RICON_GameWiredLink();
		route.m_iOrigin = 1; route.m_iOriginGeneration = 2; route.m_iRecipient = 4; route.m_iRecipientGeneration = 3;
		RICON_TransportGateway permit = new RICON_TransportGateway();
		permit.m_iOrigin = 1; permit.m_iOriginGeneration = 2; permit.m_iRecipient = 4; permit.m_iRecipientGeneration = 3;
		permit.m_bIngressAllowed = true; permit.m_bEgressAllowed = true;
		route.m_Policy = permit;
		Expect(route.MatchesFlow(), "w11_router_permit_matches_exact_endpoints");
		permit.m_iRecipientGeneration++;
		Expect(!route.MatchesFlow(), "w11_router_does_not_accept_a_replacement_endpoint");
		permit.m_iRecipientGeneration--;
		permit.m_bEgressAllowed = false;
		Expect(!route.MatchesFlow(), "w11_router_checks_permission_after_install");
	}

	protected static void SwitchFanoutAndImmediateReconnect()
	{
		const int branchCount = 16;
		RICON_WiredDeviceTypeProfile profile = Copper();
		RICON_TransportPort source = Port(1, profile, "RJ45"), ingress = Port(2, profile, "RJ45");
		source.m_bReceive = false; ingress.m_bTransmit = false;
		RICON_CablePath cable = Cable("RJ45", 8);
		RICON_PortLinkResult feed = cable.Evaluate(source, ingress);
		Expect(feed.m_Link && feed.m_fLengthM == 8, "w11_switch_input_uses_measured_cable_length");
		if (!feed.m_Link) return;
		array<ref RICON_MeshNode> nodes = {MakeNode(1, "0 0 0"), MakeNode(2, "1 0 0")};
		array<ref RICON_MeshBackboneLink> links = {feed.m_Link};
		RICON_TransportPort firstOutput, firstDestination;
		for (int i = 0; i < branchCount; i++)
		{
			int outputId = 3 + i * 2;
			RICON_TransportPort outputPort = Port(outputId, profile, "RJ45"), destination = Port(outputId + 1, profile, "RJ45");
			outputPort.m_bReceive = false; destination.m_bTransmit = false;
			RICON_PortLinkResult sw = RICON_PortLinkResult.SwitchPorts(ingress, outputPort, 1);
			RICON_PortLinkResult branch = cable.Evaluate(outputPort, destination);
			if (!sw.m_Link || !branch.m_Link) { Expect(false, "w11_switch_fanout_every_branch_can_be_built"); return; }
			nodes.Insert(MakeNode(outputId, Vector(i, 2, 1)));
			nodes.Insert(MakeNode(outputId + 1, Vector(i, 2, 2)));
			links.Insert(sw.m_Link); links.Insert(branch.m_Link);
			if (i == 0) { firstOutput = outputPort; firstDestination = destination; }
		}
		UseBackbones(nodes);
		RICON_LinkEvaluator evaluator = FreeSpaceEvaluator();
		RICON_MeshDeliveryQueue queue = new RICON_MeshDeliveryQueue();
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		array<int> payload = Payload(20);
		array<ref RICON_MeshDelivery> delivered = {};
		int accepted;
		for (int target = 0; target < branchCount; target++)
			if (queue.Offer(1, 1, 4 + target * 2, 1, target + 1, 100, payload) == RICON_EMeshOffer.ACCEPTED) accepted++;
		Expect(accepted == branchCount, "w11_switch_accepts_sixteen_independent_egress_branches");
		queue.Advance(7, delivered);
		string previousKey = links[2].m_sPortKey;
		RICON_CablePath replacement = cable.CopyLine();
		replacement.m_iRevision++;
		RICON_PortLinkResult replug = replacement.Evaluate(firstOutput, firstDestination);
		Expect(replug.m_Link && replug.m_Link.m_sPortKey != previousKey, "w11_same_tick_reconnect_has_new_physical_key");
		if (!replug.m_Link) return;
		links.Set(2, replug.m_Link);
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID, 7);
		queue.Advance(9, delivered);
		Expect(delivered.IsEmpty() && queue.RestartCount() == 1, "w11_reconnect_revokes_retired_first_branch_in_flight");
		queue.Advance(100, delivered);
		set<int> seen = new set<int>();
		bool allExact = delivered.Count() == branchCount && queue.ExpiredCount() == 0;
		foreach (RICON_MeshDelivery packet : delivered)
		{
			if (seen.Contains(packet.m_iDestination) || packet.m_iDestination != 2 + packet.m_iSequence * 2
				|| packet.m_aPayload.Count() != payload.Count() || !queue.PathCurrent(packet)) allExact = false;
			else
			{
				foreach (int offset, int datum : payload)
					if (packet.m_aPayload[offset] != datum) allExact = false;
			}
			seen.Insert(packet.m_iDestination);
		}
		Expect(allExact && seen.Count() == branchCount, "w11_replug_preserves_unique_exact_deliveries_across_all_branches");
	}

	static void RunWiredBackend()
	{
		TypedPortsAndSwitch();
		SwitchFanoutAndImmediateReconnect();
	}
}
