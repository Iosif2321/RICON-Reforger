//! Автотесты плавной деградации, аналоговой/цифровой разборчивости и пропускной способности (Ф-10, Ф-32).
class RICON_ModulationIntelligibilityFixtures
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
			if (m_sFirstFailure.IsEmpty())
			{
				m_sFirstFailure = label;
			}
			PrintFormat("[RICON_INTEL_TEST] FAIL: %1", label);
		}
	}

	protected static void Case1_AnalogSmoothMonotonicity()
	{
		ref RICON_AnalogIntelligibilityModel fm = new RICON_AnalogIntelligibilityModel(RICON_EModulationType.FM);
		ref RICON_AnalogIntelligibilityModel ssb = new RICON_AnalogIntelligibilityModel(RICON_EModulationType.SSB);
		Expect(fm.IsConfigValid() && fm.GetModelId() == "ricon.intel.analog_fm", "analog_fm_valid");
		Expect(ssb.IsConfigValid() && ssb.GetModelId() == "ricon.intel.analog_ssb", "analog_ssb_valid");

		float prev = fm.Intelligibility(-20.0);
		bool mono = true;
		for (int db = -18; db <= 25; db += 2)
		{
			float cur = fm.Intelligibility(db);
			if (!RICON_Num.IsFinite(cur) || cur < prev || cur < 0.0 || cur > 1.0)
			{
				mono = false;
			}
			prev = cur;
		}
		Expect(mono, "analog_fm_monotone");

		// Плавная переходная зона: при 2 дБ ЧМ частично разборчива и шумит, при 16 дБ — чистая
		float weakQ = fm.Intelligibility(2.0);
		float cleanQ = fm.Intelligibility(16.0);
		Expect(weakQ > 0.15 && weakQ < 0.45 && fm.NoiseMixLevel(2.0) > 0.5, "analog_smooth_noise_zone");
		Expect(cleanQ > 0.95 && fm.StateFor(cleanQ) == RICON_ELinkState.CLEAN, "analog_clean_state");

		// SSB сохраняет разборчивость при более низком SINR по сравнению с FM
		Expect(ssb.Intelligibility(2.0) > fm.Intelligibility(2.0), "ssb_beats_fm_at_low_sinr");
	}

	protected static void Case2_DigitalCliffEffectAndBer()
	{
		ref RICON_DigitalIntelligibilityModel dmr = new RICON_DigitalIntelligibilityModel("ricon.intel.dmr_test", 8.5, 3.5, 3.5);
		ref RICON_AnalogIntelligibilityModel fm = new RICON_AnalogIntelligibilityModel(RICON_EModulationType.FM);
		Expect(dmr.IsConfigValid() && dmr.GetModelId() == "ricon.intel.dmr_test", "digital_valid");

		// Монотонность BER и разборчивости
		Expect(dmr.EstimateBer(-5.0) > dmr.EstimateBer(5.0) && dmr.EstimateBer(5.0) > dmr.EstimateBer(15.0), "digital_ber_decreases");

		// Эффект обрыва: при 11 дБ чисто (>0.99), при 6 дБ полный обрыв (<0.001)
		float aboveCliff = dmr.Intelligibility(11.0);
		float onEdge = dmr.Intelligibility(8.5);
		float belowCliff = dmr.Intelligibility(6.0);
		Expect(aboveCliff > 0.99 && dmr.StateFor(aboveCliff) == RICON_ELinkState.CLEAN, "digital_clean_above_cliff");
		Expect(belowCliff < 0.001 && dmr.EffectiveLinkState(-90.0, -110.0, 6.0) == RICON_ELinkState.LOST, "digital_cliff_drop_below");
		Expect(dmr.StateFor(belowCliff) == RICON_ELinkState.WEAK, "digital_state_for_req_le_75_never_lost");
		Expect(!dmr.IsFrameSyncLocked(6.0) && dmr.IsFrameSyncLocked(11.0), "digital_frame_sync");

		// Бульканье вокодера максимально именно на кромке обрыва
		Expect(dmr.VocoderDropoutRate(8.5) > 0.9 && dmr.VocoderDropoutRate(13.0) < 0.05 && dmr.VocoderDropoutRate(4.0) < 0.05, "digital_vocoder_dropout_peak");

		// При 5.5 дБ аналоговый ЧМ ещё слышен (~0.5), а цифра уже сорвалась
		Expect(fm.Intelligibility(5.5) > 0.45 && dmr.Intelligibility(5.5) < 0.01, "analog_survives_where_digital_drops");
	}

	protected static void Case3_ThroughputShannonAndValidation()
	{
		RICON_ThroughputResult fast = RICON_LinkThroughputModel.Evaluate(20000000.0, 22.0, 0.65, 3.5, 1200, 1.0);
		RICON_ThroughputResult slow = RICON_LinkThroughputModel.Evaluate(20000000.0, 4.0, 0.65, 3.5, 1200, 1.0);
		RICON_ThroughputResult col = RICON_LinkThroughputModel.Evaluate(20000000.0, 22.0, 0.65, 3.5, 1200, 0.3);

		Expect(fast.m_bValid && fast.m_fShannonCapacityBps > 100000000.0 && fast.m_fEffectiveGoodputBps > 50000000.0, "throughput_high_sinr");
		Expect(slow.m_bValid && slow.m_fEffectiveGoodputBps < fast.m_fEffectiveGoodputBps && slow.m_fPacketLossRatio > fast.m_fPacketLossRatio, "throughput_drops_with_sinr");
		Expect(col.m_bValid && Math.AbsFloat(col.m_fEffectiveGoodputBps - fast.m_fEffectiveGoodputBps * 0.3) < 100.0, "throughput_collision_scale");

		// Невалидные входы
		Expect(!RICON_LinkThroughputModel.Evaluate(0.0, 10.0).m_bValid, "throughput_reject_zero_bw");
		Expect(!RICON_LinkThroughputModel.Evaluate(1000.0, 10.0, 1.5).m_bValid, "throughput_reject_bad_eff");
		ref RICON_DigitalIntelligibilityModel badDig = new RICON_DigitalIntelligibilityModel("", 8.5, 0.5, 3.5);
		Expect(!badDig.IsConfigValid() && badDig.Intelligibility(10.0) == 0.0, "digital_reject_invalid_cfg");
	}

	protected static void Case4_WirelessEvaluatorCompatibilityAndJammingSinr()
	{
		// Прямое подключение RICON_AnalogIntelligibilityModel и RICON_DigitalIntelligibilityModel в RICON_WirelessLinkEvaluator
		ref RICON_AnalogIntelligibilityModel fmModel = new RICON_AnalogIntelligibilityModel(RICON_EModulationType.FM);
		ref RICON_DigitalIntelligibilityModel dmrModel = new RICON_DigitalIntelligibilityModel();
		RICON_WirelessLinkEvaluator fmEval = new RICON_WirelessLinkEvaluator("vhf_test", new RICON_FreeSpaceModel(), new RICON_NoiseModel(), fmModel);
		RICON_WirelessLinkEvaluator dmrEval = new RICON_WirelessLinkEvaluator("vhf_test", new RICON_FreeSpaceModel(), new RICON_NoiseModel(), dmrModel);

		RICON_LinkQuery q = new RICON_LinkQuery();
		q.m_vTxPos = Vector(0, 2, 0);
		q.m_vRxPos = Vector(400, 2, 0);
		q.m_fFrequencyMHz = 150.0;
		q.m_fBandwidthHz = 25000.0;
		q.m_fTxPowerDbm = 37.0;
		q.m_fTxGainDbi = 0.0;
		q.m_fRxGainDbi = 0.0;
		q.m_fRxNoiseFigureDb = 6.0;
		q.m_bHasRxSensitivity = true;
		q.m_fRxSensitivityDbm = -115.0;
		q.m_sBandId = "vhf_test";
		q.m_sModelId = RICON_FreeSpaceModel.MODEL_ID;
		q.m_sNoiseEnvironmentId = "none";
		q.m_bHasInterference = true;
		q.m_fInterferenceDbm = -37.0;

		q.m_sIntelligibilityModelId = fmModel.GetModelId();
		RICON_LinkBudget bFm = fmEval.Evaluate(q);
		q.m_sIntelligibilityModelId = dmrModel.GetModelId();
		RICON_LinkBudget bDmr = dmrEval.Evaluate(q);
		Expect(bFm.m_bValid && bFm.m_eReason == RICON_EReason.OK, "fm_eval_contract_ok");
		Expect(bDmr.m_bValid && bDmr.m_eReason == RICON_EReason.OK, "dmr_eval_contract_ok");

		// Плавная деградация аналога vs обрыв цифры + burn-through под РЭБ (Ф-10)
		RICON_JammingDegradationResult anaWeak = RICON_JammingSinrEvaluator.EvaluateUnderJamming(
			-70.0, -110.0, -73.0, -115.0, RICON_EModulationType.FM, 25000.0);
		RICON_JammingDegradationResult anaBurn = RICON_JammingSinrEvaluator.EvaluateUnderJamming(
			-55.0, -110.0, -73.0, -115.0, RICON_EModulationType.FM, 25000.0);
		RICON_JammingDegradationResult anaCrushed = RICON_JammingSinrEvaluator.EvaluateUnderJamming(
			-90.0, -110.0, -60.0, -115.0, RICON_EModulationType.FM, 25000.0);

		Expect(anaWeak.m_bValid && !anaWeak.m_bLinkBroken && anaWeak.m_fJammerHowlMix > 0.5 && anaWeak.m_fIntelligibility > 0.15, "ana_partial_jam_howl");
		Expect(anaBurn.m_bBurnThrough && !anaBurn.m_bLinkBroken && anaBurn.m_fIntelligibility > 0.95, "ana_burn_through");
		Expect(anaCrushed.m_bLinkBroken && anaCrushed.m_eEffectiveState == RICON_ELinkState.LOST, "ana_crushed_by_jammer");

		RICON_JammingDegradationResult wifiDegraded = RICON_JammingSinrEvaluator.EvaluateUnderJamming(
			-70.0, -95.0, -76.0, -98.0, RICON_EModulationType.DIGITAL_DATA_WIFI, 20000000.0);
		RICON_JammingDegradationResult wifiBurn = RICON_JammingSinrEvaluator.EvaluateUnderJamming(
			-55.0, -95.0, -76.0, -98.0, RICON_EModulationType.DIGITAL_DATA_WIFI, 20000000.0);
		Expect(wifiDegraded.m_bLinkBroken && wifiBurn.m_bBurnThrough && wifiBurn.m_fEffectiveGoodputBps > 50000000.0, "wifi_cliff_vs_burnthrough");
	}

	static bool RunAll()
	{
		m_iChecks = 0;
		m_iFailures = 0;
		m_sFirstFailure = "";

		Case1_AnalogSmoothMonotonicity();
		Case2_DigitalCliffEffectAndBer();
		Case3_ThroughputShannonAndValidation();
		Case4_WirelessEvaluatorCompatibilityAndJammingSinr();

		return m_iFailures == 0;
	}
}
