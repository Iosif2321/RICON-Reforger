//! TEST_ONLY: author-defined envelopes and instance settings, without game entities.
class RICON_DeviceTypeProfileFixtures
{
	static int m_iChecks, m_iFailures;

	protected static void Expect(RICON_EDeviceConfigurationCode observed, RICON_EDeviceConfigurationCode expected, string label)
	{
		m_iChecks++;
		if (observed == expected) return;
		m_iFailures++;
		PrintFormat("[RICON_DEVICE_TYPE_TEST] FAIL %1 observed=%2 expected=%3", label, observed, expected);
	}

	protected static RICON_RfDeviceTypeProfile MakeRfType(RICON_EInformationMedium medium, string typeId, float minMHz, float maxMHz)
	{
		RICON_RfDeviceTypeProfile typeProfile = new RICON_RfDeviceTypeProfile();
		typeProfile.m_eMedium = medium;
		typeProfile.m_sTypeId = typeId;
		typeProfile.m_fMaxReachM = 2000;
		typeProfile.m_fMaxRateBps = 12000;
		typeProfile.m_fMinMHz = minMHz; typeProfile.m_fMaxMHz = maxMHz;
		typeProfile.m_fOptimalMinMHz = minMHz + 1; typeProfile.m_fOptimalMaxMHz = maxMHz - 1;
		typeProfile.m_fMaxTxBandwidthHz = 500000; typeProfile.m_fMaxRxBandwidthHz = 500000;
		typeProfile.m_fMaxTxPowerDbm = 37; typeProfile.m_fMaxRxNoiseFigureDb = 12;
		typeProfile.m_fMinSensitivityDbm = -125; typeProfile.m_fMaxSensitivityDbm = -80;
		typeProfile.m_fMinRequiredSinrDb = -10; typeProfile.m_fMaxRequiredSinrDb = 30;
		typeProfile.m_fMaxAdjacentRejectionDb = 60;
		return typeProfile;
	}

	protected static RICON_RadioRfProfile MakeRadio(float frequencyMHz)
	{
		RICON_RadioRfProfile rf = new RICON_RadioRfProfile();
		rf.m_sProfileId = "fixture";
		rf.m_iDeviceId = 1; rf.m_iTransceiverIndex = 0;
		rf.m_sProvenance = RICON_RadioRfProfile.PROVENANCE_TEST_ONLY;
		rf.m_fFrequencyMHz = frequencyMHz; rf.m_fRxBandwidthHz = 12500;
		rf.m_fTxPowerDbm = 30; rf.m_fRxNoiseFigureDb = 6;
		rf.m_bHasRxSensitivity = true; rf.m_fRxSensitivityDbm = -105;
		return rf;
	}

	protected static void Radio()
	{
		RICON_RfDeviceTypeProfile typeProfile = MakeRfType(RICON_EInformationMedium.RADIO, "radio:test", 30, 88);
		RICON_RadioRfProfile rf = MakeRadio(45);
		Expect(typeProfile.Check(RICON_EInformationMedium.RADIO, "radio:test", rf, 500000, 2000, 12000, 60),
			RICON_EDeviceConfigurationCode.OPTIMAL_BAND, "radio_optimal_and_exact_caps");
		rf.m_iDeviceId = 2;
		rf.m_iTransceiverIndex = 1;
		Expect(typeProfile.Check(RICON_EInformationMedium.RADIO, "radio:test", rf, 12500, 500, 0, 20),
			RICON_EDeviceConfigurationCode.OPTIMAL_BAND, "same_family_and_type_distinct_instance_and_slot");
		Expect(typeProfile.Check(RICON_EInformationMedium.WIFI, "radio:test", rf, 12500, 500, 0, 20),
			RICON_EDeviceConfigurationCode.TYPE_MISMATCH, "wrong_family_even_with_exact_id");
		Expect(typeProfile.Check(RICON_EInformationMedium.RADIO, "radio:other", rf, 12500, 500, 0, 20),
			RICON_EDeviceConfigurationCode.TYPE_MISMATCH, "unknown_type_for_same_family");
		Expect(typeProfile.Check(RICON_EInformationMedium.RADIO, "radio:test", null, 12500, 500, 0, 20),
			RICON_EDeviceConfigurationCode.INVALID_SETTINGS, "missing_endpoint_profile");
		rf.m_fFrequencyMHz = 87.75;
		Expect(typeProfile.Check(RICON_EInformationMedium.RADIO, "radio:test", rf, 500000, 500, 0, 20),
			RICON_EDeviceConfigurationCode.ALLOWED, "occupied_upper_edge_exact_but_not_optimal");
		rf.m_fFrequencyMHz = 87.875;
		Expect(typeProfile.Check(RICON_EInformationMedium.RADIO, "radio:test", rf, 500000, 500, 0, 20),
			RICON_EDeviceConfigurationCode.OUTSIDE_LIMITS, "center_valid_but_tx_crosses_upper_edge");
		rf.m_fFrequencyMHz = 30.125;
		rf.m_fRxBandwidthHz = 500000;
		Expect(typeProfile.Check(RICON_EInformationMedium.RADIO, "radio:test", rf, 12500, 500, 0, 20),
			RICON_EDeviceConfigurationCode.OUTSIDE_LIMITS, "center_valid_but_rx_crosses_lower_edge");
		rf = MakeRadio(45);
		Expect(typeProfile.Check(RICON_EInformationMedium.RADIO, "radio:test", rf, 500001, 500, 0, 20),
			RICON_EDeviceConfigurationCode.OUTSIDE_LIMITS, "tx_width_above_type");
		Expect(typeProfile.Check(RICON_EInformationMedium.RADIO, "radio:test", rf, 12500, 2001, 0, 20),
			RICON_EDeviceConfigurationCode.OUTSIDE_LIMITS, "reach_above_type");
		Expect(typeProfile.Check(RICON_EInformationMedium.RADIO, "radio:test", rf, 12500, 500, 12001, 20),
			RICON_EDeviceConfigurationCode.OUTSIDE_LIMITS, "rate_above_type");
		Expect(typeProfile.Check(RICON_EInformationMedium.RADIO, "radio:test", rf, 12500, 500, 0, 61),
			RICON_EDeviceConfigurationCode.OUTSIDE_LIMITS, "adjacent_rejection_above_type");
		Expect(typeProfile.Check(RICON_EInformationMedium.RADIO, "radio:test", rf, 0, 500, 0, 20),
			RICON_EDeviceConfigurationCode.INVALID_SETTINGS, "zero_tx_width");
		rf.m_fTxPowerDbm = 38;
		Expect(typeProfile.Check(RICON_EInformationMedium.RADIO, "radio:test", rf, 12500, 500, 0, 20),
			RICON_EDeviceConfigurationCode.OUTSIDE_LIMITS, "power_above_type");
		rf.m_fTxPowerDbm = 30;
		rf.m_fRxSensitivityDbm = -126;
		Expect(typeProfile.Check(RICON_EInformationMedium.RADIO, "radio:test", rf, 12500, 500, 0, 20),
			RICON_EDeviceConfigurationCode.OUTSIDE_LIMITS, "sensitivity_outside_type");
		rf.m_bHasRxSensitivity = false;
		rf.m_bHasRequiredSinr = true;
		rf.m_fRequiredSinrDb = -11;
		Expect(typeProfile.Check(RICON_EInformationMedium.RADIO, "radio:test", rf, 12500, 500, 0, 20),
			RICON_EDeviceConfigurationCode.OUTSIDE_LIMITS, "unsupported_sinr_threshold");
		rf.m_fRequiredSinrDb = -10;
		Expect(typeProfile.Check(RICON_EInformationMedium.RADIO, "radio:test", rf, 12500, 500, 0, 20),
			RICON_EDeviceConfigurationCode.OPTIMAL_BAND, "alternate_sinr_threshold");
		rf.m_fRxNoiseFigureDb = 13;
		Expect(typeProfile.Check(RICON_EInformationMedium.RADIO, "radio:test", rf, 12500, 500, 0, 20),
			RICON_EDeviceConfigurationCode.OUTSIDE_LIMITS, "noise_figure_above_type");
		rf.m_bHasRxSensitivity = true;
		Expect(typeProfile.Check(RICON_EInformationMedium.RADIO, "radio:test", rf, 12500, 500, 0, 20),
			RICON_EDeviceConfigurationCode.INVALID_SETTINGS, "two_competing_sensitivity_modes");
		typeProfile.m_fOptimalMaxMHz = 89;
		Expect(typeProfile.Check(RICON_EInformationMedium.RADIO, "radio:test", MakeRadio(45), 12500, 500, 0, 20),
			RICON_EDeviceConfigurationCode.INVALID_TYPE, "author_optimal_band_must_be_nested");
	}

	protected static void OtherMedia()
	{
		RICON_RfDeviceTypeProfile wifi = MakeRfType(RICON_EInformationMedium.WIFI, "wifi:test", 2400, 2484);
		RICON_RfDeviceTypeProfile ble = MakeRfType(RICON_EInformationMedium.BLUETOOTH, "ble:test", 2402, 2480);
		RICON_RadioRfProfile rf = MakeRadio(2440);
		Expect(wifi.Check(RICON_EInformationMedium.WIFI, "wifi:test", rf, 12500, 25, 1000, 5),
			RICON_EDeviceConfigurationCode.OPTIMAL_BAND, "wifi_envelope");
		Expect(ble.Check(RICON_EInformationMedium.BLUETOOTH, "ble:test", rf, 12500, 12, 1000, 5),
			RICON_EDeviceConfigurationCode.OPTIMAL_BAND, "ble_envelope");
		rf.m_fFrequencyMHz = 2482;
		Expect(wifi.Check(RICON_EInformationMedium.WIFI, "wifi:test", rf, 12500, 25, 1000, 5),
			RICON_EDeviceConfigurationCode.OPTIMAL_BAND, "same_frequency_allowed_by_wifi_type");
		Expect(ble.Check(RICON_EInformationMedium.BLUETOOTH, "ble:test", rf, 12500, 12, 1000, 5),
			RICON_EDeviceConfigurationCode.OUTSIDE_LIMITS, "different_band_under_ble_type");
		Expect(ble.Check(RICON_EInformationMedium.WIFI, "ble:test", MakeRadio(2440), 12500, 12, 1000, 5),
			RICON_EDeviceConfigurationCode.TYPE_MISMATCH, "overlapping_rf_bands_do_not_merge_families");

		RICON_WiredDeviceTypeProfile wire = new RICON_WiredDeviceTypeProfile();
		wire.m_eMedium = RICON_EInformationMedium.WIRED; wire.m_sTypeId = "wire:test";
		wire.m_sLineProfileId = "pair"; wire.m_fMaxReachM = 100; wire.m_fMaxRateBps = 1000000;
		Expect(wire.Check(RICON_EInformationMedium.WIRED, "wire:test", "pair", 100, 1000000),
			RICON_EDeviceConfigurationCode.ALLOWED, "wired_exact_length_and_rate");
		Expect(wire.Check(RICON_EInformationMedium.WIRED, "wire:test", "other", 100, 1000000),
			RICON_EDeviceConfigurationCode.TYPE_MISMATCH, "wired_line_profile_mismatch");
		Expect(wire.Check(RICON_EInformationMedium.OPTICAL, "wire:test", "pair", 100, 1000000),
			RICON_EDeviceConfigurationCode.TYPE_MISMATCH, "wire_rejects_optical_family");
		Expect(wire.Check(RICON_EInformationMedium.WIRED, "wire:test", "pair", 101, 1000000),
			RICON_EDeviceConfigurationCode.OUTSIDE_LIMITS, "wired_length_above_type");

		RICON_OpticalDeviceTypeProfile optic = new RICON_OpticalDeviceTypeProfile();
		optic.m_eMedium = RICON_EInformationMedium.OPTICAL; optic.m_sTypeId = "optic:test";
		optic.m_fMaxReachM = 500; optic.m_fMaxRateBps = 1000000;
		optic.m_fMinWavelengthNm = 1300; optic.m_fMaxWavelengthNm = 1320;
		optic.m_fMaxTxPowerDbm = 0; optic.m_fMinSensitivityDbm = -35; optic.m_fMaxSensitivityDbm = -10;
		Expect(optic.Check(RICON_EInformationMedium.OPTICAL, "optic:test", 500, 1000000, 1320, 0, -35),
			RICON_EDeviceConfigurationCode.ALLOWED, "optic_exact_wavelength_power_and_sensitivity");
		Expect(optic.Check(RICON_EInformationMedium.OPTICAL, "optic:test", 500, 1000000, 1321, 0, -35),
			RICON_EDeviceConfigurationCode.OUTSIDE_LIMITS, "optic_wavelength_above_type");
		Expect(optic.Check(RICON_EInformationMedium.OPTICAL, "optic:test", 500, 1000000, 1310, 1, -35),
			RICON_EDeviceConfigurationCode.OUTSIDE_LIMITS, "optic_power_above_type");
		Expect(optic.Check(RICON_EInformationMedium.OPTICAL, "optic:test", 500, 1000000, 1310, 0, -36),
			RICON_EDeviceConfigurationCode.OUTSIDE_LIMITS, "optic_sensitivity_outside_type");
	}

	static bool RunAll()
	{
		m_iChecks = 0; m_iFailures = 0;
		Radio();
		OtherMedia();
		return m_iFailures == 0;
	}
}
