class RICON_FinalCoreFixtures : RICON_TransportFixtures
{
	protected static void MessageAccess()
	{
		Expect(RICON_MessageInput.Parse(" /LANG\tRU ").m_sArgument == "ru"
			&& RICON_MessageInput.Parse("/lang ru").m_eIntent == RICON_EMessageCommand.LANGUAGE, "w15_language_classifier_normalizes");
		Expect(RICON_MessageInput.Parse("/cw SOS").m_eIntent == RICON_EMessageCommand.CW
			&& RICON_MessageInput.Parse("/rtty TEST 123").m_eIntent == RICON_EMessageCommand.RTTY, "w15_telegraph_recognizes_both_codecs");
		Expect(RICON_MessageInput.Parse("/cw Я").m_eIntent == RICON_EMessageCommand.INVALID_COMMAND
			&& RICON_MessageInput.Parse("/cw").m_eIntent == RICON_EMessageCommand.INVALID_COMMAND
			&& RICON_MessageInput.Parse("/ratty TEST").m_eIntent == RICON_EMessageCommand.UNKNOWN_COMMAND, "w15_unsupported_commands_never_become_chat");
		Expect(RICON_MessageInput.Parse("/cw SYSTEM", true).m_eIntent == RICON_EMessageCommand.SYSTEM
			&& RICON_MessageInput.Parse(" RICON ").m_sArgument == " RICON ", "w15_system_and_normal_text_preserved");
		string longText;
		for (int i = 0; i < 241; i++) longText += "x";
		Expect(RICON_MessageInput.Parse(longText).m_eIntent == RICON_EMessageCommand.INVALID_COMMAND, "w15_input_bounded");

		array<ref RICON_MeshNode> nodes = {MakeNode(1, "0 2 0"), MakeNode(2, "25 2 0"), MakeNode(3, "50 2 0"),
			MakeNode(4, "75 2 0"), MakeNode(5, "100 2 0")};
		UseBackbones(nodes);
		array<ref RICON_MeshBackboneLink> links = {TestLink(1, 2), TestLink(1, 3), TestLink(1, 4), TestLink(1, 5)};
		RICON_MeshDeliveryQueue queue = new RICON_MeshDeliveryQueue();
		queue.RebuildTopology(nodes, links, FreeSpaceEvaluator(), "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		RICON_LanguageProfile bilingual = new RICON_LanguageProfile("en,ru", "en,ru", "en");
		RICON_LanguageProfile english = new RICON_LanguageProfile("en", "en", "en");
		RICON_LanguageProfile russian = new RICON_LanguageProfile("ru", "ru", "ru");
		RICON_MessagePolicy policy = new RICON_MessagePolicy(RICON_EMessageAccess.KEYED, "k1");
		Expect(policy.Publish(1, 1, 1, 0, bilingual, true, true, true, "k1") && policy.Publish(2, 1, 1, 0, english, false, true, false, "k1")
			&& policy.Publish(3, 1, 1, 0, russian, false, true, false, "k1") && policy.Publish(5, 1, 1, 0, english, false, true, false, "wrong"), "w15_current_roles_bound");
		string plain = "TOKEN 123";
		Expect(policy.OfferText(queue, 1, 1, 2, 1, 1, 0, 120, "/lang ru") == RICON_EMeshOffer.INVALID
			&& queue.PendingBytes() == 0, "w15_command_cannot_enter_chat_delivery");
		Expect(policy.OfferText(queue, 1, 1, 5, 1, 1, 0, 120, plain) == RICON_EMeshOffer.INVALID && queue.PendingBytes() == 0,
			"w15_wrong_key_zero_bytes_before_enqueue");
		Expect(policy.OfferText(queue, 1, 1, 3, 1, 1, 0, 120, plain, false) == RICON_EMeshOffer.INVALID,
			"w15_policy_can_disable_placeholder");
		Expect(policy.OfferText(queue, 1, 1, 2, 1, 1, 0, 120, plain) == RICON_EMeshOffer.ACCEPTED
			&& policy.OfferText(queue, 1, 1, 3, 1, 1, 0, 120, plain) == RICON_EMeshOffer.ACCEPTED,
			"w15_allow_original_or_independent_placeholder");
		array<ref RICON_MeshDelivery> delivered = {};
		queue.Advance(4, delivered);
		Expect(delivered.Count() == 2 && delivered[0].m_iDestination == 2 && delivered[0].m_aPayload.Count() == 9 && delivered[0].m_aPayload[0] == 84
			&& delivered[1].m_iDestination == 3 && delivered[1].m_aPayload.Count() == 16 && delivered[1].m_aPayload[0] == 91,
			"w15_recipient_views_differ_without_leaking_digits");
		Expect(policy.Publish(4, 1, 1, 4, english, false, true, false, "k1")
			&& policy.OfferText(queue, 1, 1, 4, 1, 1, 0, 120, plain) == RICON_EMeshOffer.INVALID, "w15_late_recipient_no_historical_text");
		Expect(!policy.ChangeLanguage(2, 1, 1, 4, "ru") && !policy.ChangeLanguage(1, 1, 1, 4, "xx")
			&& policy.ChangeLanguage(1, 1, 1, 4, "ru") && !policy.ChangeLanguage(1, 1, 1, 4, "en"), "w15_language_change_role_and_revision_fenced");
		Expect(policy.OfferText(queue, 1, 1, 3, 1, 2, 0, 120, plain) == RICON_EMeshOffer.INVALID
			&& policy.OfferText(queue, 1, 1, 3, 1, 2, 4, 120, plain) == RICON_EMeshOffer.ACCEPTED, "w15_language_change_cannot_relabel_old_text");
		queue.Advance(7, delivered);
		Expect(delivered.Count() == 3 && delivered[2].m_iDestination == 3 && delivered[2].m_aPayload[0] == 84, "w15_after_switch_ru_recipient_gets_original");
		Expect(policy.OfferText(queue, 1, 1, 3, 1, 3, 7, 120, plain) == RICON_EMeshOffer.ACCEPTED, "w15_queue_old_key_before_rotation");
		queue.Advance(8, delivered);
		Expect(policy.RotateKey(1, 1, 2, 1, 8, "k2"), "w15_authoritative_key_rotation");
		queue.Advance(20, delivered);
		Expect(delivered.Count() == 3 && queue.RevokedCount() == 1 && queue.PendingBytes() == 0, "w15_rotation_discards_inflight_before_output");
		Expect(policy.Publish(1, 1, 4, 20, bilingual, true, true, true, "k2") && policy.Publish(2, 1, 2, 20, english, false, true, true, "k2"), "w15_new_key_explicitly_admitted");
		Expect(policy.OfferText(queue, 1, 1, 2, 1, 4, 20, 120, plain) == RICON_EMeshOffer.ACCEPTED && policy.Zeroize(2, 1, 2, 20),
			"w15_zeroize_current_operator");
		queue.Advance(24, delivered);
		Expect(delivered.Count() == 3 && queue.RevokedCount() == 2 && !policy.Publish(2, 1, 2, 24, english, false, true, true, "k2")
			&& policy.OfferText(queue, 1, 1, 2, 1, 5, 24, 120, plain) == RICON_EMeshOffer.INVALID, "w15_zeroized_and_stale_roles_cannot_publish_text");
		Expect(policy.Publish(2, 2, 1, 24, english, false, false, false, "k2")
			&& policy.OfferText(queue, 1, 1, 2, 1, 6, 24, 120, plain) == RICON_EMeshOffer.INVALID, "w15_respawn_old_generation_and_access_revoked");
		RICON_MessagePolicy open = new RICON_MessagePolicy();
		open.Publish(1, 1, 1, 24, russian, true, true, true, "");
		open.Publish(3, 1, 1, 24, russian, false, true, false, "");
		Expect(open.OfferText(queue, 1, 1, 3, 1, 11, 24, 120, "Я") == RICON_EMeshOffer.ACCEPTED, "w15_utf8_chat_payload_admitted");
		queue.Advance(30, delivered);
		Expect(delivered.Count() == 4 && delivered[3].m_aPayload.Count() == 2 && delivered[3].m_aPayload[0] == 208
			&& delivered[3].m_aPayload[1] == 175, "w15_utf8_payload_preserved_byte_exact");
	}

	protected static RICON_RxVoiceFrame Frame(int source, int receiver, int sequence, int nowMs, float sinr,
		RICON_EVoiceChannelKind channel = RICON_EVoiceChannelKind.RADIO_SHORT_RANGE)
	{
		RICON_RxVoiceFrame frame = new RICON_RxVoiceFrame();
		frame.m_iEpoch = 1; frame.m_iSource = source; frame.m_iSourceGeneration = 1;
		frame.m_iReceiver = receiver; frame.m_iReceiverGeneration = 1;
		frame.m_iSequence = sequence; frame.m_iNowMs = nowMs; frame.m_eChannel = channel; frame.m_bAuthorized = true;
		frame.m_Rf = new RICON_LinkBudget();
		frame.m_Rf.m_bValid = true; frame.m_Rf.m_eState = RICON_ELinkState.DEGRADED;
		frame.m_Rf.m_fRxPowerDbm = -72; frame.m_Rf.m_fSensitivityDbm = -90; frame.m_Rf.m_fSinrDb = sinr;
		return frame;
	}

	protected static void Voice()
	{
		RICON_EVoiceChannelKind radio = RICON_EVoiceChannelKind.RADIO_SHORT_RANGE;
		RICON_RxVoicePresentation analog = new RICON_RxVoicePresentation(1, 1, 1, 2, 1, radio, RICON_EModulationType.FM);
		RICON_RxVoicePresentation sibling = new RICON_RxVoicePresentation(1, 1, 1, 3, 1, radio, RICON_EModulationType.FM);
		RICON_RxVoicePresentation digital = new RICON_RxVoicePresentation(1, 4, 1, 2, 1, radio, RICON_EModulationType.DIGITAL_VOICE);
		RICON_VoicePlaybackEvidence evidence = new RICON_VoicePlaybackEvidence();
		evidence.m_iEpoch = 1; evidence.m_iSource = 1; evidence.m_iSourceGeneration = 1;
		evidence.m_iReceiver = 2; evidence.m_iReceiverGeneration = 1; evidence.m_iUntilMs = 500;
		evidence.m_eChannel = radio; evidence.m_eGrade = RICON_EVoiceEvidence.SYNTHETIC_PCM;
		evidence.m_bSiblingControlPassed = true; evidence.m_bDirectControlPassed = true;
		RICON_RxVoiceEffect clean = analog.Step(Frame(1, 2, 1, 10, 24), evidence);
		Expect(clean.m_bCalculated && !clean.m_bCanApply && clean.m_fSpeech > 0.99, "w16_synthetic_proof_does_not_authorize_native_effect");
		evidence.m_eGrade = RICON_EVoiceEvidence.EXACT_NATIVE_PCM;
		RICON_RxVoiceEffect weak = analog.Step(Frame(1, 2, 2, 40, 4), evidence);
		Expect(weak.m_bCanApply && weak.m_fSpeech < clean.m_fSpeech && weak.m_fSpeech > 0.6 && weak.m_fNoise > clean.m_fNoise,
			"w16_analog_degrades_gradually_and_reports_noise");
		RICON_RxVoiceEffect stillClear = sibling.Step(Frame(1, 3, 1, 40, 24), evidence);
		Expect(stillClear.m_bCalculated && stillClear.m_fSpeech > 0.99 && !stillClear.m_bCanApply, "w16_sibling_rx_uses_own_history_and_proof");
		RICON_RxVoiceEffect cliff = digital.Step(Frame(4, 2, 1, 40, -8));
		RICON_RxVoiceEffect locked = digital.Step(Frame(4, 2, 2, 41, 24));
		Expect(cliff.m_bCalculated && !cliff.m_bDigitalSync && cliff.m_fSpeech == 0 && locked.m_bDigitalSync
			&& locked.m_fSpeech > 0.99 && locked.m_fBer < cliff.m_fBer, "w16_digital_cliff_and_sync_recovery");
		Expect(!digital.Step(Frame(4, 2, 2, 42, 20)).m_bCalculated, "w16_duplicate_frame_rejected");
		array<ref RICON_RxVoiceEffect> mix = {weak, locked};
		float scale = RICON_RxVoiceMix.Headroom(mix, 1, 2, 1);
		Expect(scale > 0 && scale < 1 && scale * (weak.m_fSpeech + locked.m_fSpeech + weak.m_fNoise) <= 1.00001,
			"w16_two_speaker_mix_keeps_headroom");
		mix.Insert(stillClear);
		Expect(RICON_RxVoiceMix.Headroom(mix, 1, 2, 1) == 0, "w16_mixing_distinct_rx_invalid");
		RICON_RxVoiceFrame foreign = Frame(1, 2, 3, 160, 24);
		foreign.m_bLanguageUnderstood = false; foreign.m_fEnvelope = 0.4;
		RICON_RxVoiceEffect replacement = analog.Step(foreign, evidence);
		Expect(replacement.m_fSpeech == 0 && replacement.m_fLanguageReplacement > 0.35 && replacement.m_fLanguageReplacement <= 0.4,
			"w16_language_replacement_tracks_authorized_envelope");
		foreign.m_iSequence = 4; foreign.m_iNowMs = 161; foreign.m_bPaused = true;
		Expect(analog.Step(foreign, evidence).m_fLanguageReplacement == 0, "w16_pause_suppresses_replacement");
		foreign.m_iSequence = 5; foreign.m_iNowMs = 162; foreign.m_bAuthorized = false;
		Expect(!analog.Step(foreign, evidence).m_bCalculated, "w16_unauthorized_voice_has_no_effect");
		RICON_EVoiceChannelKind direct = RICON_EVoiceChannelKind.DIRECT_3D;
		RICON_RxVoicePresentation nativeDirect = new RICON_RxVoicePresentation(1, 1, 1, 2, 1, direct, RICON_EModulationType.FM);
		evidence.m_eChannel = direct;
		Expect(!nativeDirect.Step(Frame(1, 2, 1, 162, 24, direct), evidence).m_bCanApply, "w16_direct_keeps_native_path");
		evidence.m_eChannel = radio; evidence.m_bDirectControlPassed = false;
		Expect(!analog.Step(Frame(1, 2, 6, 163, 24), evidence).m_bCanApply, "w16_requires_native_and_sibling_control");
		RICON_RxVoiceFrame lost = Frame(1, 2, 7, 164, 24);
		lost.m_Rf.m_eState = RICON_ELinkState.LOST;
		RICON_RxVoiceEffect silent = analog.Step(lost);
		Expect(silent.m_eState == RICON_ELinkState.LOST && silent.m_fSpeech == 0 && silent.m_fNoise == 0, "w16_rf_lost_does_not_keep_old_audio_parameters");

		RICON_ParrotDatagram relay = new RICON_ParrotDatagram(9);
		Expect(!relay.Begin(9, 1, 1, 7, false, "loop", 0, 600) && !relay.Begin(1, 1, 1, 7, true, "loop", 0, 600), "w16_parrot_rejects_itself_and_other_relays");
		Expect(relay.Begin(1, 1, 1, 7, false, "SOS", 0, 600) && !relay.Begin(2, 1, 1, 7, false, "other", 1, 600)
			&& relay.Finish(7, 50), "w16_parrot_owns_one_payload_through_record_and_wait");
		Expect(relay.Take(7, 299) == "" && relay.Take(7, 300) == "SOS" && relay.Take(7, 301) == ""
			&& !relay.Begin(1, 1, 1, 7, false, "SOS", 301, 900), "w16_parrot_replay_once_after_delay");
		Expect(relay.Begin(1, 1, 2, 8, false, "CANCEL", 302, 900) && relay.Finish(8, 330), "w16_parrot_cancel_fixture");
		relay.Cancel(8, 340);
		Expect(relay.Take(8, 580) == "" && !relay.Begin(1, 1, 2, 8, false, "CANCEL", 580, 1000), "w16_parrot_cancel_drops_buffer_and_old_origin");
		Expect(relay.Begin(1, 1, 3, 8, false, "LATE", 600, 800) && !relay.Finish(8, 610) && relay.Take(8, 800) == "",
			"w16_parrot_cannot_extend_original_deadline");
		Expect(relay.Begin(1, 2, 1, 9, false, "NEW", 801, 1400), "w16_parrot_accepts_new_origin_generation");
		relay.Cancel(9, 802);
		Expect(!relay.Begin(1, 1, 99, 9, false, "OLD", 803, 1400), "w16_parrot_blocks_older_generation_even_with_new_sequence");
	}

	protected static RICON_EquipmentPowerProfile Power()
	{
		RICON_EquipmentPowerProfile profile = new RICON_EquipmentPowerProfile();
		profile.m_fBatteryCapacityWh = 3; profile.m_fReserveWh = 0.25; profile.m_fIdleW = 10;
		profile.m_fRxW = 50; profile.m_fTxW = 1000; profile.m_fRelayW = 800; profile.m_fPortW = 80;
		return profile;
	}

	protected static RICON_MaintenanceCommand Command(RICON_EquipmentMaintenance device, RICON_MaintenanceStock stock,
		RICON_EMaintenanceAction action, int part, int nowMs, int actor = 10)
	{
		RICON_MaintenanceCommand result = new RICON_MaintenanceCommand();
		result.m_iActor = actor; result.m_iDevice = device.Device(); result.m_iExpectedRevision = device.Revision();
		result.m_iExpectedStockRevision = stock.Revision(); result.m_iPart = part; result.m_iNowMs = nowMs;
		result.m_iWorkMs = 500; result.m_eAction = action;
		result.m_bAllowed = true; result.m_bInReach = true; result.m_bToolReady = true;
		return result;
	}

	protected static void Maintenance()
	{
		RICON_EquipmentMaintenance radio = new RICON_EquipmentMaintenance();
		Expect(radio.Configure(1, 0, Power(), 1.5, RICON_EEquipmentRole.RELAY), "w17_power_profile_initializes");
		Expect(!radio.SetRole(radio.Revision(), RICON_EEquipmentRole.JAMMER, true, 0)
			&& !radio.SetRole(radio.Revision(), RICON_EEquipmentRole.RELAY, false, 0)
			&& radio.SetRole(radio.Revision(), RICON_EEquipmentRole.RELAY, true, 0), "w17_role_only_if_classification_and_authority_match");
		Expect(radio.SetMode(radio.Revision(), RICON_EEquipmentMode.TRANSMIT, 0) && radio.Advance(3600)
			&& radio.Powered() && Math.AbsFloat(radio.BatteryWh() - 0.5) < 0.001, "w17_transmit_integrates_watt_hours");
		int generation = radio.Generation();
		Expect(radio.Advance(5400) && radio.Advance(5400) && !radio.Advance(5300) && !radio.Powered()
			&& radio.Generation() == generation + 1 && radio.ActiveRole() == RICON_EEquipmentRole.NONE, "w17_threshold_revokes_role_once");
		Expect(!radio.SetSupply(radio.Revision(), RICON_EEquipmentSupply.POE, 0, 2000, 5400)
			&& radio.SetSupply(radio.Revision(), RICON_EEquipmentSupply.VEHICLE, 70, 1100, 5400)
			&& radio.Powered() && radio.SupplyId() == 70, "w17_named_external_supply_restores_power");
		Expect(radio.Advance(9000) && radio.BatteryWh() == 0 && radio.SetSupply(radio.Revision(), RICON_EEquipmentSupply.BATTERY, 0, 0, 9000)
			&& !radio.Powered(), "w17_disconnect_no_phantom_power_or_battery_charge");
		RICON_MaintenanceStock stock = new RICON_MaintenanceStock(3, 1, 0.4, 1.0, 2.0, 3.0);
		RICON_MaintenanceCommand first = Command(radio, stock, RICON_EMaintenanceAction.REPLACE_BATTERY, 0, 9000);
		RICON_MaintenanceCommand concurrent = Command(radio, stock, RICON_EMaintenanceAction.REPLACE_BATTERY, 0, 9000, 11);
		Expect(radio.Apply(first, stock) == "OK" && radio.Apply(concurrent, stock) == "STALE" && radio.Powered()
			&& stock.Batteries() == 0 && radio.BatteryWh() == 3 && Math.AbsFloat(stock.MassKg() - 1.2) < 0.001, "w17_concurrent_battery_swap_spends_once");

		Expect(radio.AddPart(1, RICON_EEquipmentPart.WIRE_A, 0.1, 0, 0, 1) && radio.AddPart(2, RICON_EEquipmentPart.WIRE_B, 0.1, 0, 0, 1)
			&& radio.AddPart(3, RICON_EEquipmentPart.FIBER, 0.2, 15, 0, 2) && radio.AddPart(4, RICON_EEquipmentPart.OPTICAL_HEAD, 0.1, 0, 2, 1)
			&& radio.AddPart(5, RICON_EEquipmentPart.ANTENNA, 0.1, 20, 0, 1), "w17_individual_physical_parts");
		RICON_WiredLineState wire = new RICON_WiredLineState();
		wire.m_fLengthKm = 1;
		radio.ObservePart(radio.Revision(), 1, 0, 0, false, 9000);
		Expect(radio.ApplyWirePair(1, 2, wire) && !wire.m_bWireAIntact && wire.m_bWireBIntact
			&& !RICON_WiredTelegraphEvaluator.Evaluate(wire, RICON_EWiredLineMode.TWO_WIRE_TELEGRAPH).m_bOperational, "w17_only_damaged_conductor_disconnected");
		wire.m_bGroundRodA = true; wire.m_bGroundRodB = true;
		Expect(RICON_WiredTelegraphEvaluator.Evaluate(wire, RICON_EWiredLineMode.SINGLE_WIRE_GROUND_RETURN).m_bOperational,
			"w17_remaining_conductor_preserves_ground_return");
		radio.ObservePart(radio.Revision(), 3, 0, 0, true, 9000);
		radio.ObservePart(radio.Revision(), 4, 1, 7, true, 9000);
		radio.ObservePart(radio.Revision(), 5, 0.5, 0, true, 9000);
		RICON_CableSegment fiber = new RICON_CableSegment();
		float loss;
		Expect(radio.ApplyCablePart(3, fiber) && !fiber.m_bIntact && !radio.PartUsable(4)
			&& radio.AntennaLoss(5, loss) && loss == 10, "w17_fiber_cut_collision_alignment_and_antenna_loss_separate");
		RICON_MaintenanceCommand denied = Command(radio, stock, RICON_EMaintenanceAction.REPAIR, 3, 9000);
		denied.m_bToolReady = false;
		Expect(radio.Apply(denied, stock) == "NOT_READY" && stock.RepairUnits() == 3 && !radio.PartUsable(3), "w17_unfinished_work_spends_nothing");
		RICON_MaintenanceCommand repair = Command(radio, stock, RICON_EMaintenanceAction.REPAIR, 3, 9000);
		Expect(radio.Apply(repair, stock) == "OK" && radio.Apply(repair, stock) == "STALE" && stock.RepairUnits() == 1
			&& radio.ApplyCablePart(3, fiber) && fiber.m_bIntact && !radio.PartUsable(1), "w17_repair_atomic_and_limited_to_the_selected_part");
		RICON_MaintenanceCommand align = Command(radio, stock, RICON_EMaintenanceAction.ALIGN, 4, 9000);
		Expect(radio.Apply(align, stock) == "OK" && radio.PartUsable(4) && stock.RepairUnits() == 1, "w17_realign_recovers_optical_capture");
		RICON_ReflectometerReading measurement = RICON_ReflectometerReading.Estimate(true, 2, 2, 0.002, 200000, 5, 250);
		Expect(measurement.m_bKnown && Math.AbsFloat(measurement.m_fFromM - 195) < 0.001 && Math.AbsFloat(measurement.m_fToM - 205) < 0.001
			&& !RICON_ReflectometerReading.Estimate(true, 1, 2, 0.002, 200000, 5, 250).m_bKnown
			&& !RICON_ReflectometerReading.Estimate(false, 2, 2, 0.002, 200000, 5, 250).m_bKnown, "w17_diagnostic_range_rejects_stale_and_unauthorized");
		Expect(radio.Remove(radio.Revision(), true, 9000) && !radio.SetRole(radio.Revision(), RICON_EEquipmentRole.RELAY, true, 9000)
			&& radio.Advance(9001) && !radio.Powered() && !radio.PartUsable(3), "w17_removed_device_cannot_reanimate");

		RICON_EquipmentMaintenance fiberStation = new RICON_EquipmentMaintenance();
		fiberStation.Configure(1, 0, Power(), 2);
		fiberStation.AddPart(1, RICON_EEquipmentPart.FIBER, 0.1, 15, 0, 1);
		RICON_MeshNode a = MakeNode(1, "0 2 0"), b = MakeNode(2, "25 2 0"), c = MakeNode(3, "50 2 0");
		array<ref RICON_MeshNode> nodes = {a, b, c};
		UseBackbones(nodes);
		fiberStation.ProjectNode(a);
		int deviceGeneration = a.m_iGeneration;
		RICON_OpticalDeviceTypeProfile optics = Optical();
		RICON_TransportPort tx = Port(1, optics, "LC"), rx = Port(2, optics, "LC");
		RICON_CablePath line = Cable("LC", 1000);
		fiberStation.ApplyCablePart(1, line.m_aSegments[0]);
		RICON_PortLinkResult primary = line.Evaluate(tx, rx);
		Expect(primary.m_Link != null, "w17_physical_fiber_projects_to_transport");
		if (!primary.m_Link) return;
		RICON_MeshDeliveryQueue queue = new RICON_MeshDeliveryQueue();
		RICON_LinkEvaluator eval = FreeSpaceEvaluator();
		RICON_MeshBackboneLink independent = TestLink(1, 3);
		array<ref RICON_MeshBackboneLink> links = {independent, primary.m_Link};
		queue.RebuildTopology(nodes, links, eval, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		array<int> payload = Payload(100);
		array<ref RICON_MeshDelivery> delivered = {};
		queue.Offer(1, a.m_iGeneration, 2, 1, 1, 15, payload);
		queue.Offer(1, a.m_iGeneration, 3, 1, 1, 45, payload);
		queue.Advance(5, delivered);
		fiberStation.ObservePart(fiberStation.Revision(), 1, 0, 0, false, 5);
		fiberStation.ProjectNode(a);
		fiberStation.ApplyCablePart(1, line.m_aSegments[0]);
		Expect(a.m_iGeneration == deviceGeneration && line.Evaluate(tx, rx).m_sReason == "LINE_CUT", "w17_cut_revises_only_segment_and_drops_its_edge");
		links.RemoveOrdered(1);
		queue.RebuildTopology(nodes, links, eval, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		queue.Advance(20, delivered);
		Expect(delivered.Count() == 1 && delivered[0].m_iDestination == 3 && delivered[0].m_iDeliveredAtMs == 12
			&& queue.ExpiredCount() == 1 && queue.RestartCount() == 1 && queue.PendingCount() == 0,
			"w17_cut_restarts_affected_hop_and_keeps_independent_port_timing");
		RICON_MaintenanceCommand restore = Command(fiberStation, stock, RICON_EMaintenanceAction.REPAIR, 1, 20);
		Expect(fiberStation.Apply(restore, stock) == "OK" && fiberStation.ApplyCablePart(1, line.m_aSegments[0]), "w17_repair_revises_fiber_segment");
		RICON_PortLinkResult restored = line.Evaluate(tx, rx);
		Expect(restored.m_Link && restored.m_Link.m_sPortKey != primary.m_Link.m_sPortKey, "w17_repaired_edge_has_fresh_identity");
		if (!restored.m_Link) return;
		links.Insert(restored.m_Link);
		queue.RebuildTopology(nodes, links, eval, "mesh_uhf", RICON_FreeSpaceModel.MODEL_ID);
		queue.Offer(1, a.m_iGeneration, 2, 1, 2, 50, payload);
		queue.Advance(49, delivered);
		Expect(delivered.Count() == 2 && delivered[1].m_iSequence == 2 && delivered[1].m_iDestination == 2,
			"w17_restored_topology_delivers_only_fresh_packet");
	}

	protected static void Compatibility()
	{
		array<ref RICON_CoreContractRow> rows = {
			new RICON_CoreContractRow(RICON_ECoreFamily.MESH_TRANSPORT, 1), new RICON_CoreContractRow(RICON_ECoreFamily.MESSAGE_POLICY, 1),
			new RICON_CoreContractRow(RICON_ECoreFamily.VOICE_PRESENTATION, 1), new RICON_CoreContractRow(RICON_ECoreFamily.EQUIPMENT, 1)
		};
		Expect(RICON_CoreCompatibility.CheckManifest(rows) == "OK", "w18_qualified_contract_manifest");
		rows[1].m_iVersion = 2;
		Expect(RICON_CoreCompatibility.CheckManifest(rows) == "UNSUPPORTED_VERSION", "w18_future_version_rejected");
		rows.RemoveOrdered(1);
		Expect(RICON_CoreCompatibility.CheckManifest(rows) == "MISSING_FAMILY", "w18_missing_required_family");
		rows.Insert(new RICON_CoreContractRow(RICON_ECoreFamily.EQUIPMENT, 1));
		Expect(RICON_CoreCompatibility.CheckManifest(rows) == "DUPLICATE_FAMILY", "w18_duplicate_family_rejected");

		RICON_EquipmentMaintenance radio = new RICON_EquipmentMaintenance();
		radio.Configure(5, 0, Power(), 3, RICON_EEquipmentRole.RELAY);
		radio.SetRole(radio.Revision(), RICON_EEquipmentRole.RELAY, true, 0);
		RICON_EquipmentSnapshotView view = new RICON_EquipmentSnapshotView(20, 5);
		RICON_EquipmentSnapshot initial = RICON_EquipmentSnapshot.Capture(20, radio);
		Expect(view.Apply(initial) == "OK" && view.Apply(initial) == "DUPLICATE", "w18_accept_current_and_idempotent_snapshot");
		initial.m_fBatteryWh = 999;
		Expect(view.Read().m_fBatteryWh == 3 && view.Apply(initial) == "CONFLICT", "w18_snapshot_is_copied_and_conflicting_replay_keeps_previous_state");
		radio.Advance(360000);
		RICON_EquipmentSnapshot newTime = RICON_EquipmentSnapshot.Capture(20, radio);
		Expect(view.Apply(newTime) == "OK" && Math.AbsFloat(view.Read().m_fBatteryWh - 2) < 0.001, "w18_battery_time_updates_without_topology_revision");
		RICON_EquipmentSnapshot badVersion = newTime.Copy();
		badVersion.m_iVersion = 0; badVersion.m_iRevision++;
		Expect(view.Apply(badVersion) == "UNSUPPORTED_VERSION" && view.Read().m_iRevision == newTime.m_iRevision,
			"w18_unsupported_snapshot_never_partially_applies");
		Expect(view.Apply(RICON_EquipmentSnapshot.Capture(21, radio)) == "SCOPE_MISMATCH", "w18_other_session_rejected");
		RICON_EquipmentSnapshot inconsistent = newTime.Copy();
		inconsistent.m_iRevision++; inconsistent.m_bPowered = false; inconsistent.m_eActiveRole = RICON_EEquipmentRole.NONE;
		Expect(view.Apply(inconsistent) == "CONFLICT" && view.Read().m_bPowered, "w18_new_revision_cannot_change_power_without_generation");
		radio.Remove(radio.Revision(), true, 360001);
		Expect(view.Apply(RICON_EquipmentSnapshot.Capture(20, radio)) == "OK" && view.Read().m_bRemoved && view.Apply(newTime) == "STALE",
			"w18_late_old_state_cannot_revive_removed_device");
	}

	static void RunFinalCore()
	{
		int start = m_iChecks;
		MessageAccess();
		PrintFormat("[RICON_MESH_PROBE] W15 checks=%1", m_iChecks - start);
		start = m_iChecks;
		Voice();
		PrintFormat("[RICON_MESH_PROBE] W16 checks=%1", m_iChecks - start);
		start = m_iChecks;
		Maintenance();
		PrintFormat("[RICON_MESH_PROBE] W17 checks=%1", m_iChecks - start);
		start = m_iChecks;
		Compatibility();
		PrintFormat("[RICON_MESH_PROBE] W18 checks=%1", m_iChecks - start);
		Expect(RICON_DeviceTypeProfileFixtures.RunAll(), "w18_established_device_profiles");
		Expect(RICON_LanguageBarrierFixtures.RunAll(), "w18_established_language_contract");
		Expect(RICON_ModulationIntelligibilityFixtures.RunAll(), "w18_established_rf_degradation_contract");
		Expect(RICON_RadioTelegraphFixtures.RunAll(), "w18_established_telegraph_contract");
		PrintFormat("[RICON_MESH_PROBE] previous profile=%1 language=%2 modulation=%3 telegraph=%4",
			RICON_DeviceTypeProfileFixtures.m_iChecks, RICON_LanguageBarrierFixtures.m_iChecks,
			RICON_ModulationIntelligibilityFixtures.m_iChecks, RICON_RadioTelegraphFixtures.m_iChecks);
	}
}
