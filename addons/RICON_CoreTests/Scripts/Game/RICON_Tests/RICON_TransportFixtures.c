class RICON_TransportFixtures : RICON_MeshNetworkFixtures
{
	protected static RICON_TransportPort Port(int node, RICON_DeviceTypeProfile profile, string connector, float rate = 80000)
	{
		RICON_TransportPort port = new RICON_TransportPort();
		port.m_iNode = node;
		port.m_iPort = 1;
		port.m_iRevision = 1;
		port.m_Profile = profile;
		port.m_sConnector = connector;
		port.m_fRateBps = rate;
		port.m_fWavelengthNm = 1310;
		port.m_fOpticalTxDbm = -2;
		port.m_fOpticalRxDbm = -20;
		return port;
	}

	protected static RICON_WiredDeviceTypeProfile Copper()
	{
		RICON_WiredDeviceTypeProfile profile = new RICON_WiredDeviceTypeProfile();
		profile.m_eMedium = RICON_EInformationMedium.WIRED;
		profile.m_sTypeId = "scenario-copper";
		profile.m_sLineProfileId = "RJ45";
		profile.m_fMaxReachM = 100;
		profile.m_fMaxRateBps = 100000;
		return profile;
	}

	protected static RICON_OpticalDeviceTypeProfile Optical()
	{
		RICON_OpticalDeviceTypeProfile profile = new RICON_OpticalDeviceTypeProfile();
		profile.m_eMedium = RICON_EInformationMedium.OPTICAL;
		profile.m_sTypeId = "scenario-optical";
		profile.m_fMaxReachM = 10000;
		profile.m_fMaxRateBps = 100000;
		profile.m_fMinWavelengthNm = 1300;
		profile.m_fMaxWavelengthNm = 1320;
		profile.m_fMaxTxPowerDbm = 3;
		profile.m_fMinSensitivityDbm = -25;
		profile.m_fMaxSensitivityDbm = -10;
		return profile;
	}

	protected static RICON_RfDeviceTypeProfile Rf(RICON_EInformationMedium family, float reach)
	{
		RICON_RfDeviceTypeProfile profile = new RICON_RfDeviceTypeProfile();
		profile.m_eMedium = family;
		profile.m_sTypeId = "scenario-rf";
		profile.m_fMaxReachM = reach;
		profile.m_fMaxRateBps = 1000000;
		profile.m_fMinMHz = 2400;
		profile.m_fMaxMHz = 2500;
		profile.m_fOptimalMinMHz = 2430;
		profile.m_fOptimalMaxMHz = 2470;
		profile.m_fMaxTxPowerDbm = 35;
		profile.m_fMaxRxNoiseFigureDb = 10;
		profile.m_fMaxTxBandwidthHz = 20000000;
		profile.m_fMaxRxBandwidthHz = 20000000;
		profile.m_fMinSensitivityDbm = -120;
		profile.m_fMaxSensitivityDbm = -30;
		return profile;
	}

	protected static RICON_CablePath Cable(string connector, float length)
	{
		RICON_CablePath line = new RICON_CablePath();
		line.m_sConnector = connector;
		line.m_iRevision = 1;
		line.m_fLossLimitDb = 20;
		RICON_CableSegment segment = new RICON_CableSegment();
		segment.m_fLengthM = length;
		segment.m_fLossDbPerKm = 2;
		segment.m_fJointLossDb = 1;
		line.m_aSegments.Insert(segment);
		return line;
	}

	protected static void WiredGateway()
	{
		RICON_WiredDeviceTypeProfile copper = Copper();
		RICON_OpticalDeviceTypeProfile optical = Optical();
		RICON_TransportPort a = Port(1, copper, "RJ45"), ingress = Port(2, copper, "RJ45");
		RICON_TransportPort egress = Port(3, optical, "LC"), b = Port(4, optical, "LC");
		RICON_CablePath wire = Cable("RJ45", 80), fiber = Cable("LC", 1000);
		Expect(!wire.Evaluate(a, egress).m_Link, "w11_reject_cross_connector");
		wire.m_aSegments[0].m_fLengthM = 110;
		Expect(wire.Evaluate(a, ingress).m_sReason == "LINE_PROFILE", "w11_overlength_copper");
		wire.m_aSegments[0].m_fLengthM = 80;
		fiber.m_aSegments[0].m_fDamageLossDb = 16;
		Expect(fiber.Evaluate(egress, b).m_sReason == "LOSS_BUDGET", "w11_fiber_damage_uses_link_budget");
		fiber.m_aSegments[0].m_fDamageLossDb = 0;
		fiber.m_aSegments[0].m_bIntact = false;
		Expect(fiber.Evaluate(egress, b).m_sReason == "LINE_CUT", "w11_fiber_cut");
		fiber.m_aSegments[0].m_bIntact = true;
		RICON_PortLinkResult left = wire.Evaluate(a, ingress), right = fiber.Evaluate(egress, b);
		Expect(left.m_Link && right.m_Link && right.m_fMarginDb == 15, "w11_copper_and_fiber_fixed_budget");

		RICON_TransportGateway gateway = new RICON_TransportGateway();
		gateway.m_fRateBps = 80000;
		gateway.m_fDelayMs = 1;
		gateway.m_iOrigin = 1;
		gateway.m_iRecipient = 4;
		gateway.m_iOriginGeneration = 1;
		gateway.m_iRecipientGeneration = 1;
		gateway.m_bIngressAllowed = true;
		Expect(gateway.Evaluate(ingress, egress).m_sReason == "ACCESS_DENIED", "w11_both_gateway_directions_require_policy");
		gateway.m_bEgressAllowed = true;
		RICON_PortLinkResult bridge = gateway.Evaluate(ingress, egress);
		Expect(bridge.m_Link && bridge.m_Link.m_bDirected, "w11_scoped_gateway_edge");
		if (!left.m_Link || !right.m_Link || !bridge.m_Link) return;
		array<ref RICON_MeshNode> nodes = {MakeNode(1, "0 2 0", "west"), MakeNode(2, "25 2 0", "west"),
			MakeNode(3, "50 2 0", "east"), MakeNode(4, "75 2 0", "east"), MakeNode(5, "90 2 0", "east")};
		UseBackbones(nodes);
		RICON_LinkEvaluator evaluator = FreeSpaceEvaluator();
		array<ref RICON_MeshBackboneLink> edges = {left.m_Link, right.m_Link, bridge.m_Link, TestLink(3, 5)};
		RICON_MeshDeliveryQueue queue = new RICON_MeshDeliveryQueue();
		queue.RebuildTopology(nodes, edges, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		array<int> data = {12, 210, 42};
		Expect(queue.Offer(1, 1, 5, 1, 1, 200, data) == RICON_EMeshOffer.INVALID
			&& queue.Offer(4, 1, 1, 1, 1, 200, data) == RICON_EMeshOffer.INVALID, "w11_forbidden_destination_and_reverse_rejected");
		Expect(queue.Offer(1, 1, 4, 1, 1, 200, data) == RICON_EMeshOffer.ACCEPTED, "w11_authorized_datagram");
		array<ref RICON_MeshDelivery> deliveries = {};
		queue.Advance(5, deliveries);
		gateway.m_bPowered = false;
		Expect(gateway.Evaluate(ingress, egress).m_sReason == "POWER_OFF", "w11_gateway_requires_power");
		edges.RemoveOrdered(2);
		queue.RebuildTopology(nodes, edges, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		queue.Offer(3, 1, 5, 1, 1, 200, data);
		queue.Advance(30, deliveries);
		Expect(deliveries.Count() == 1 && deliveries[0].m_iDestination == 5 && queue.PendingCount() == 1,
			"w11_revoke_in_flight_preserves_local_traffic");
		gateway.m_bPowered = true;
		bridge = gateway.Evaluate(ingress, egress);
		edges.Insert(bridge.m_Link);
		queue.RebuildTopology(nodes, edges, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		queue.Advance(35, deliveries);
		Expect(deliveries.Count() == 1, "w11_restored_gateway_restarts_at_original_source");
		queue.Advance(200, deliveries);
		Expect(deliveries.Count() == 2 && deliveries[1].m_iDestination == 4 && deliveries[1].m_aHops.Count() == 4
			&& deliveries[1].m_aPayload[1] == 210, "w11_restored_gateway_delivers_exact_payload_once");
	}

	protected static RICON_RfTransportEnd RfEnd(int id, RICON_RfDeviceTypeProfile profile, vector pos)
	{
		RICON_RfTransportEnd endpoint = new RICON_RfTransportEnd();
		endpoint.m_Port = Port(id, profile, "scenario-channel");
		endpoint.m_Observation = new RICON_RadioObservation();
		endpoint.m_Observation.m_iDeviceId = id;
		endpoint.m_Observation.m_iTransceiverIndex = 0;
		endpoint.m_Observation.m_bPowered = true;
		endpoint.m_Observation.m_vAntennaPos = pos;
		endpoint.m_Rf = new RICON_RadioRfProfile();
		endpoint.m_Rf.m_iDeviceId = id;
		endpoint.m_Rf.m_iTransceiverIndex = 0;
		endpoint.m_Rf.m_sProfileId = "scenario-rf-endpoint";
		endpoint.m_Rf.m_sProvenance = RICON_RadioRfProfile.PROVENANCE_TEST_ONLY;
		endpoint.m_Rf.m_fFrequencyMHz = 2450;
		endpoint.m_Rf.m_fTxPowerDbm = 30;
		endpoint.m_Rf.m_fRxBandwidthHz = 1000000;
		endpoint.m_fTxBandwidthHz = 1000000;
		endpoint.m_Rf.m_bHasRxSensitivity = true;
		endpoint.m_Rf.m_fRxSensitivityDbm = -95;
		return endpoint;
	}

	protected static void ShortRange()
	{
		RICON_RadioQueryContext context = new RICON_RadioQueryContext();
		context.m_sBandId = "mesh_uhf";
		context.m_sModelId = RICON_FreeSpaceModel.MODEL_ID;
		context.m_sNoiseEnvironmentId = "none";
		context.m_sIntelligibilityModelId = RICON_LinearTestIntelligibility.MODEL_ID;
		RICON_LinkEvaluator evaluator = FreeSpaceEvaluator();
		RICON_RfDeviceTypeProfile wifi = Rf(RICON_EInformationMedium.WIFI, 200);
		RICON_RfTransportEnd tx = RfEnd(1, wifi, "0 2 0"), rx = RfEnd(2, wifi, "40 2 0");
		tx.m_fConeDeg = 15;
		rx.m_fConeDeg = 15;
		tx.m_vBoresight = "1 0 0";
		rx.m_vBoresight = "-1 0 0";
		Expect(RICON_ShortRangeLink.EvaluateRf(tx, rx, context, evaluator, 2).m_Link != null, "w12_wifi_directional_pair");
		rx.m_vBoresight = "1 0 0";
		Expect(RICON_ShortRangeLink.EvaluateRf(tx, rx, context, evaluator, 2).m_sReason == "POINTING", "w12_both_antennas_required");
		rx.m_vBoresight = "-1 0 0";
		rx.m_Rf.m_fFrequencyMHz = 2460;
		Expect(!RICON_ShortRangeLink.EvaluateRf(tx, rx, context, evaluator, 2).m_Link, "w12_wrong_channel_no_edge");
		rx.m_Rf.m_fFrequencyMHz = 2450;
		rx.m_Rf.m_fRxBandwidthHz = 500000;
		Expect(RICON_ShortRangeLink.EvaluateRf(tx, rx, context, evaluator, 2).m_sReason == "INCOMPATIBLE_BANDWIDTH", "w12_receiver_must_cover_occupied_band");
		rx.m_Rf.m_fRxBandwidthHz = 1000000;
		rx.m_Port.m_sConnector = "foreign-ssid";
		Expect(RICON_ShortRangeLink.EvaluateRf(tx, rx, context, evaluator, 2).m_sReason == "NETWORK_PROFILE", "w12_wrong_ssid_no_edge");
		rx.m_Port.m_sConnector = "scenario-channel";
		context.m_bHasInterference = true;
		context.m_fInterferenceDbm = -5;
		Expect(!RICON_ShortRangeLink.EvaluateRf(tx, rx, context, evaluator, 2).m_Link, "w12_rf_interference_uses_receiver_budget");
		context.m_bHasInterference = false;

		RICON_RfDeviceTypeProfile ble = Rf(RICON_EInformationMedium.BLUETOOTH, 20);
		RICON_RfTransportEnd accessory = RfEnd(3, ble, "0 2 0"), host = RfEnd(4, ble, "5 2 0");
		RICON_PortLinkResult bleLink = RICON_ShortRangeLink.EvaluateRf(accessory, host, context, evaluator, 2);
		RICON_BlePairing pairing = new RICON_BlePairing();
		Expect(!pairing.Pair(accessory.m_Port, host.m_Port, false, 0, 50), "w12_unowned_pair_denied");
		Expect(pairing.Pair(accessory.m_Port, host.m_Port, true, 0, 50) && pairing.BeginHold(bleLink, 1, 27), "w12_ble_hold_authorized");
		host.m_Observation.m_vAntennaPos = "21 2 0";
		RICON_PortLinkResult lost = RICON_ShortRangeLink.EvaluateRf(accessory, host, context, evaluator, 2);
		Expect(lost.m_sReason == "RF_PROFILE_OR_REACH" && pairing.Update(lost, 2) == 27 && pairing.Update(lost, 3) == 0,
			"w12_ble_loss_releases_hold_once");
		host.m_Observation.m_vAntennaPos = "5 2 0";
		host.m_Port.m_iRevision = 2;
		Expect(!pairing.BeginHold(RICON_ShortRangeLink.EvaluateRf(accessory, host, context, evaluator, 2), 4, 28), "w12_replaced_host_rejects_old_pair");
		RICON_WiredDeviceTypeProfile copper = Copper();
		RICON_CablePath fallback = Cable("RJ45", 5);
		Expect(fallback.Evaluate(Port(3, copper, "RJ45"), Port(4, copper, "RJ45")).m_Link != null, "w12_wired_fallback_independent_of_ble");

		RICON_OpticalDeviceTypeProfile optical = Optical();
		RICON_TransportPort laserTx = Port(5, optical, "FSO"), laserRx = Port(6, optical, "FSO");
		RICON_PortLinkResult fso = RICON_ShortRangeLink.EvaluateOptical(laserTx, laserRx, "100 0 0", "1 0 0", "-1 0 0", 3, true, 2, 1, 0.001, 0.1, 1);
		Expect(fso.m_Link && fso.m_Link.IsImmuneToEw(), "w12_fso_link_optical_not_rf");
		Expect(RICON_ShortRangeLink.EvaluateOptical(laserTx, laserRx, "100 0 0", "1 0 0", "-1 0 0", 3, false, 2, 1, 0.001, 0.1, 1).m_sReason == "OBSTRUCTED",
			"w12_fso_obstruction_no_edge");
		Expect(RICON_ShortRangeLink.EvaluateOptical(laserTx, laserRx, "100 0 0", "1 0 0", "-1 0 0", 3, true, 2, 300, 0.001, 0.1, 1).m_sReason == "LOSS_BUDGET",
			"w12_fso_extinction_no_edge");
		optical.m_fMinWavelengthNm = 800;
		optical.m_fMaxWavelengthNm = 900;
		optical.m_fMaxReachM = 20;
		RICON_TransportPort irTx = Port(5, optical, "IR"), irRx = Port(6, optical, "IR");
		irTx.m_fWavelengthNm = 850;
		Expect(RICON_ShortRangeLink.EvaluateOptical(irTx, irRx, "10 0 0", "1 0 0", "-1 0 0", 30, true, 2, 0, 0.02, 0.1, 1).m_Link != null
			&& !RICON_ShortRangeLink.EvaluateOptical(irTx, irRx, "21 0 0", "1 0 0", "-1 0 0", 30, true, 2, 0, 0.02, 0.1, 1).m_Link,
			"w12_ir_uses_own_wavelength_and_reach");
	}

	protected static RICON_SatelliteTrack Track(int id, RICON_ESatelliteMode mode, float altitude)
	{
		RICON_SatelliteTrack track = new RICON_SatelliteTrack();
		track.m_iId = id;
		track.m_iRevision = 1;
		track.m_eMode = mode;
		track.m_fAltitudeM = altitude;
		track.m_iPeriodMs = 100000;
		track.m_iAcquireMs = 50;
		track.m_fUplinkBps = 16000;
		track.m_fDownlinkBps = 32000;
		track.m_fUplinkMarginDb = 20;
		track.m_fDownlinkMarginDb = 20;
		return track;
	}

	protected static void Satellites()
	{
		RICON_RfDeviceTypeProfile radio = Rf(RICON_EInformationMedium.RADIO, 40000000);
		RICON_SatelliteTerminal tx = new RICON_SatelliteTerminal(), rx = new RICON_SatelliteTerminal();
		tx.m_Port = Port(1, radio, "sat");
		rx.m_Port = Port(2, radio, "sat");
		rx.m_vPosition = "50 0 0";
		RICON_SatelliteObservation narrow = new RICON_SatelliteObservation(), leo = new RICON_SatelliteObservation(), geo = new RICON_SatelliteObservation();
		narrow.m_Track = Track(1, RICON_ESatelliteMode.NARROWBAND, 1000000);
		leo.m_Track = Track(2, RICON_ESatelliteMode.LEO, 600000);
		geo.m_Track = Track(3, RICON_ESatelliteMode.GEO, 35786000);
		array<ref RICON_SatelliteObservation> paths = {leo, geo, narrow};
		RICON_SatelliteLink service = new RICON_SatelliteLink();
		Expect(service.Step(tx, rx, paths, 0).m_sReason == "ACQUIRING", "w13_leo_requires_acquisition");
		RICON_PortLinkResult first = service.Step(tx, rx, paths, 50);
		Expect(first.m_Link && first.m_Link.m_fLatencyMs < 5 && first.m_Link.m_fCapacityBps == 16000, "w13_leo_delay_and_asymmetric_rate");
		vector zenith, hidden, repeated;
		Expect(leo.m_Track.PositionAt(0, zenith) && leo.m_Track.PositionAt(50000, hidden)
			&& leo.m_Track.PositionAt(100000, repeated) && hidden[1] < 0 && vector.Distance(zenith, repeated) < 0.1, "w13_reproducible_visibility_window");
		leo.m_bUplinkVisible = false;
		Expect(service.Step(tx, rx, paths, 51).m_sReason == "ACQUIRING", "w13_handover_reacquires_after_uplink_loss");
		RICON_PortLinkResult fallback = service.Step(tx, rx, paths, 101);
		Expect(fallback.m_Link && fallback.m_Link.m_fLatencyMs > 6 && fallback.m_Link.m_fLatencyMs < 8, "w13_narrowband_fallback");
		narrow.m_bDownlinkInterferenceVisible = true;
		narrow.m_fDownlinkJammerToNoiseDb = 40;
		Expect(service.Step(tx, rx, paths, 102).m_sReason == "ACQUIRING", "w13_jammer_visibility_updates_only_affected_link");
		RICON_PortLinkResult distant = service.Step(tx, rx, paths, 152);
		Expect(distant.m_Link && distant.m_Link.m_fLatencyMs > 230, "w13_geo_delay_commensurate_with_two_slant_paths");
		rx.m_fSkewErrorDeg = 30;
		Expect(service.Step(tx, rx, paths, 153).m_sReason == "SATELLITE_BUDGET", "w13_geo_skew_blocks_reception");
		rx.m_fSkewErrorDeg = 0;
		narrow.m_bDownlinkInterferenceVisible = false;
		paths.Clear();
		paths.Insert(narrow);
		narrow.m_Track.m_bBackhaul = false;
		service.Step(tx, rx, paths, 154);
		Expect(service.Step(tx, rx, paths, 204).m_sReason == "NO_BACKHAUL"
			&& RICON_SatelliteLink.NavigationStatus(4, true, true) == "FIX", "w13_navigation_independent_of_data_backhaul");
		tx.m_bMoving = true;
		Expect(service.Step(tx, rx, paths, 205).m_sReason == "MOVEMENT", "w13_stationary_terminal_loses_service_when_moving");
		tx.m_bMobility = true;
		narrow.m_Track.m_bBackhaul = true;
		narrow.m_fUplinkWeatherDb = 30;
		Expect(service.Step(tx, rx, paths, 206).m_sReason == "SATELLITE_BUDGET", "w13_weather_consumes_uplink_budget");
		narrow.m_fUplinkWeatherDb = 0;
		tx.m_iSupportedModes = 1 << RICON_ESatelliteMode.GEO;
		Expect(service.Step(tx, rx, paths, 207).m_sReason == "NO_SKY_PATH", "w13_terminal_rejects_incompatible_orbital_profile");
	}

	protected static RICON_CellSector Sector(int node, RICON_RfDeviceTypeProfile radio, int slots)
	{
		RICON_CellSector sector = new RICON_CellSector();
		sector.m_Port = Port(node, radio, "cell");
		sector.m_sProvider = "game-sim";
		sector.m_iGenerationMask = 4;
		sector.m_iSlots = slots;
		sector.m_fRateBps = 80000;
		sector.m_fDelayMs = 5;
		sector.m_fMinQualityDb = -110;
		sector.m_bBackhaul = true;
		return sector;
	}

	protected static RICON_CellSubscriber Subscriber(int id, RICON_RfDeviceTypeProfile radio)
	{
		RICON_CellSubscriber ue = new RICON_CellSubscriber();
		ue.m_Port = Port(id, radio, "cell");
		ue.m_iGeneration = 1;
		ue.m_iGenerationMask = 4;
		ue.m_bAdmitted = true;
		ue.m_sProvider = "game-sim";
		return ue;
	}

	protected static void Cells()
	{
		RICON_RfDeviceTypeProfile radio = Rf(RICON_EInformationMedium.RADIO, 5000);
		RICON_CellSubscriber a = Subscriber(1, radio), b = Subscriber(2, radio), excluded = Subscriber(6, radio);
		RICON_CellSector west = Sector(3, radio, 1), east = Sector(4, radio, 2);
		RICON_CellMeasurement left = new RICON_CellMeasurement(), right = new RICON_CellMeasurement();
		left.m_Sector = west;
		right.m_Sector = east;
		left.m_fQualityDb = -80;
		right.m_fQualityDb = -90;
		array<ref RICON_CellMeasurement> measurements = {left, right};
		array<ref RICON_CellMeasurement> leftOnly = {left};
		array<ref RICON_CellMeasurement> rightOnly = {right};
		RICON_CellularService service = new RICON_CellularService(200, 40, 3);
		Expect(service.Step(a, measurements, 0, 0) == "REGISTERED" && service.ServingNode(1, 1, 0) == 3, "w14_register_strongest_compatible_sector");
		Expect(service.Step(b, leftOnly, 0, 0) == "SECTOR_FULL" && !service.Link(2, 1, 0, false).m_Link, "w14_sector_slot_limit");
		Expect(service.Step(b, rightOnly, 1, 1) == "REGISTERED", "w14_second_subscriber_registers");
		excluded.m_bAdmitted = false;
		Expect(service.Step(excluded, measurements, 1, 1) == "ACCESS_DENIED", "w14_scenario_sim_denies_excluded_subscriber");
		right.m_fQualityDb = -76;
		service.Step(a, measurements, 10, 10);
		right.m_fQualityDb = -77;
		service.Step(a, measurements, 30, 30);
		right.m_fQualityDb = -70;
		service.Step(a, measurements, 40, 40);
		service.Step(a, measurements, 79, 79);
		Expect(service.ServingNode(1, 1, 79) == 3, "w14_hysteresis_and_continuous_dwell");
		array<ref RICON_MeshNode> nodes = {MakeNode(1, "0 2 0"), MakeNode(2, "25 2 0"), MakeNode(3, "50 2 0"),
			MakeNode(4, "75 2 0"), MakeNode(5, "100 2 0"), MakeNode(6, "125 2 0")};
		UseBackbones(nodes);
		RICON_LinkEvaluator evaluator = FreeSpaceEvaluator();
		array<ref RICON_MeshBackboneLink> beforeHandover = {service.Link(1, 1, 79, true).m_Link,
			service.Link(2, 1, 79, false).m_Link, TestLink(3, 4)};
		RICON_MeshDeliveryQueue queue = new RICON_MeshDeliveryQueue();
		array<int> datagram = {19, 99, 42};
		array<ref RICON_MeshDelivery> delivered = {};
		queue.Advance(79, delivered);
		queue.RebuildTopology(nodes, beforeHandover, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		queue.Offer(1, 1, 2, 1, 1, 200, datagram);
		queue.Advance(80, delivered);

		east.m_bBackhaul = false;
		Expect(service.Step(a, measurements, 80, 80) == "LOCAL_ONLY" && service.ServingNode(1, 1, 80) == 4,
			"w14_handover_completes_with_local_only_service");
		RICON_PortLinkResult up = service.Link(1, 1, 80, true), down = service.Link(2, 1, 80, false);
		Expect(up.m_Link && down.m_Link && up.m_Link.m_fCapacityBps == 40000 && up.m_Link.m_iNodeB == 4
			&& !service.HasBackhaul(1, 1, 80), "w14_local_link_and_capacity_share_without_backhaul");
		Expect(service.CanExchange(1, 1, 2, 1, 80) && !service.CanExchange(1, 1, 6, 1, 80), "w14_route_fallback_cannot_grant_application_access");
		if (!up.m_Link || !down.m_Link) return;
		array<ref RICON_MeshBackboneLink> links = {up.m_Link, down.m_Link};
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		Expect(queue.RestartCount() == 1 && queue.Offer(1, 1, 2, 1, 1, 200, datagram) == RICON_EMeshOffer.DUPLICATE,
			"w14_handover_retires_old_inflight_edge_without_duplicate");
		queue.Offer(1, 1, 5, 1, 2, 200, datagram);
		queue.Offer(1, 1, 6, 1, 3, 105, datagram);
		queue.Advance(110, delivered);
		Expect(delivered.Count() == 1 && delivered[0].m_iDestination == 2 && delivered[0].m_aHops.Find(3) < 0
			&& delivered[0].m_aHops.Find(4) >= 0, "w14_local_payload_delivered_while_backhaul_down");
		RICON_SatelliteTerminal satTx = new RICON_SatelliteTerminal(), satRx = new RICON_SatelliteTerminal();
		RICON_RfDeviceTypeProfile satRadio = Rf(RICON_EInformationMedium.RADIO, 40000000);
		satTx.m_Port = Port(4, satRadio, "sat-backhaul");
		satRx.m_Port = Port(5, satRadio, "sat-backhaul");
		RICON_SatelliteObservation satellite = new RICON_SatelliteObservation();
		satellite.m_Track = Track(10, RICON_ESatelliteMode.NARROWBAND, 1000000);
		satellite.m_Track.m_iAcquireMs = 0;
		array<ref RICON_SatelliteObservation> visible = {satellite};
		RICON_SatelliteLink virtualBackhaul = new RICON_SatelliteLink();
		RICON_PortLinkResult restored = virtualBackhaul.Step(satTx, satRx, visible, 110);
		Expect(restored.m_Link && restored.m_Link.m_eKind == RICON_EMeshBackboneKind.SATCOM_LINK, "w14_alternate_satellite_backhaul_produces_mesh_edge");
		if (!restored.m_Link) return;
		links.Insert(restored.m_Link);
		queue.RebuildTopology(nodes, links, evaluator, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		queue.Advance(200, delivered);
		Expect(delivered.Count() == 2 && delivered[1].m_iDestination == 5 && delivered[1].m_aPayload[1] == 99
			&& queue.ExpiredCount() == 1, "w14_backhaul_restores_remote_payload_but_not_excluded_c");
		Expect(service.Step(a, measurements, 79, 200) == "STALE_MEASUREMENT" && service.ServingNode(1, 1, 200) == 4, "w14_old_snapshot_cannot_change_serving_sector");
		service.Revoke(1, 1);
		Expect(service.Step(a, measurements, 201, 201) == "ACCESS_DENIED" && !service.Link(1, 1, 201, true).m_Link, "w14_revoked_sim_cannot_reappear");
		a.m_iGeneration = 2;
		service.Step(a, measurements, 202, 202);
		Expect(service.ServingNode(1, 2, 202) == 4 && !service.Link(1, 1, 202, true).m_Link, "w14_new_generation_excludes_old_registration");
		RICON_CellSubscriber late = Subscriber(7, radio);
		Expect(!service.CanExchange(1, 2, 7, 1, 202) && service.Step(late, leftOnly, 203, 203) == "REGISTERED"
			&& service.CanExchange(1, 2, 7, 1, 203) && delivered.Count() == 2, "w14_late_subscriber_admitted_without_replay");
		Expect(service.ServingNode(1, 2, 402) == 0, "w14_registration_expires_and_releases_slot");
	}

	static void RunTransports()
	{
		WiredGateway();
		ShortRange();
		Satellites();
		Cells();
	}
}
