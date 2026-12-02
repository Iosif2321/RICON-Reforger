//! TOOL_ONLY живая игровая проверка всех обновлений Этапа 1, Ф-07..Ф-11 и Ф-12..Ф-16
//! в мирах RICON_MixedRadioDemo.ent и Arland.ent. Активируется только с -riconLiveUpdatesWorld=1 и -noBackend.

class RICON_LiveUpdatesRunner
{
	protected static const ResourceName JAMMER_PREFAB = "{EE56E0F7D22A4E10}Prefabs/Radios/RICON_Jammer.et";
	protected static const ResourceName RELAY_PREFAB = "{92D16E79D3AF4B10}Prefabs/Radios/RICON_RelayANPRC68.et";

	protected int m_iChecks;
	protected int m_iFailures;
	protected string m_sFirstFailure;
	protected ref array<IEntity> m_aSpawned = {};

	protected IEntity m_FoundBuilding;
	protected IEntity m_FoundTree;
	protected ref array<IEntity> m_aArlandBuildings = {};
	protected ref array<IEntity> m_aArlandTrees = {};

	protected bool Expect(bool cond, string label)
	{
		m_iChecks++;
		if (!cond)
		{
			m_iFailures++;
			if (m_sFirstFailure.IsEmpty())
				m_sFirstFailure = label;
			PrintFormat("[RICON_LIVE_UPDATES_WORLD] FAIL check=%1 label=%2", m_iChecks, label);
		}
		return cond;
	}

	protected RICON_LinkQuery MakeQuery(vector txPos, vector rxPos, float freqMHz, float txDbm, string bandId, string modelId)
	{
		RICON_LinkQuery q = new RICON_LinkQuery();
		q.m_vTxPos = txPos;
		q.m_vRxPos = rxPos;
		q.m_fFrequencyMHz = freqMHz;
		q.m_fBandwidthHz = 25000.0;
		q.m_fTxPowerDbm = txDbm;
		q.m_fTxGainDbi = 0.0;
		q.m_fRxGainDbi = 0.0;
		q.m_fRxNoiseFigureDb = 6.0;
		q.m_bHasRxSensitivity = true;
		q.m_fRxSensitivityDbm = -105.0;
		q.m_sBandId = bandId;
		q.m_sModelId = modelId;
		q.m_sNoiseEnvironmentId = "none";
		q.m_sIntelligibilityModelId = RICON_LinearTestIntelligibility.MODEL_ID;
		return q;
	}

	protected IEntity SpawnPrefab(BaseWorld world, ResourceName prefabPath, vector pos)
	{
		Resource res = Resource.Load(prefabPath);
		if (!res || !res.IsValid())
			return null;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		params.Transform[3] = pos;
		IEntity ent = GetGame().SpawnEntityPrefab(res, world, params);
		if (ent)
			m_aSpawned.Insert(ent);
		return ent;
	}

	protected RICON_ObstacleRayTraceResult TraceAcrossEntity(BaseWorld world, IEntity ent, float freqMHz, string runId)
	{
		RICON_ObstacleRayTraceResult emptyRes = new RICON_ObstacleRayTraceResult();
		if (!world || !ent)
			return emptyRes;

		vector bMin, bMax;
		ent.GetWorldBounds(bMin, bMax);
		vector center = (bMin + bMax) * 0.5;
		float spanX = Math.Clamp((bMax[0] - bMin[0]) * 0.5 + 4.0, 6.0, 28.0);
		float spanZ = Math.Clamp((bMax[2] - bMin[2]) * 0.5 + 4.0, 6.0, 28.0);

		RICON_BaseWorldObstacleRayTraceSource raySrc = new RICON_BaseWorldObstacleRayTraceSource(world);
		RICON_ObstacleRayTraceConfig cfg = RICON_ObstacleRayTraceConfig.CreateDefault(freqMHz, runId);
		cfg.m_iTraceFlags = TraceFlags.ENTS | TraceFlags.WORLD | TraceFlags.OCEAN;

		array<float> yOffsets = {0.0, 0.8, -0.6, 1.6, -1.2};
		RICON_ObstacleRayTraceResult bestRes;
		foreach (float dy : yOffsets)
		{
			vector pA = Vector(center[0] - spanX, center[1] + dy, center[2]);
			vector pB = Vector(center[0] + spanX, center[1] + dy, center[2]);
			RICON_ObstacleRayTraceResult resX = RICON_WorldObstacleRayTracer.TraceAndEvaluate(pA, pB, raySrc, cfg);
			if (resX && resX.m_sCode == "OK" && resX.m_bReachedRx && resX.m_aHits.Count() >= 1 && resX.m_fTotalObstacleLossDb > 0.0)
			{
				bestRes = resX;
				break;
			}

			vector pZ1 = Vector(center[0], center[1] + dy, center[2] - spanZ);
			vector pZ2 = Vector(center[0], center[1] + dy, center[2] + spanZ);
			RICON_ObstacleRayTraceResult resZ = RICON_WorldObstacleRayTracer.TraceAndEvaluate(pZ1, pZ2, raySrc, cfg);
			if (resZ && resZ.m_sCode == "OK" && resZ.m_bReachedRx && resZ.m_aHits.Count() >= 1 && resZ.m_fTotalObstacleLossDb > 0.0)
			{
				bestRes = resZ;
				break;
			}
		}

		if (bestRes)
		{
			foreach (string logLine : bestRes.m_aTraceLog)
				Print(logLine);
			return bestRes;
		}
		return emptyRes;
	}

	protected void RunDemoBranch(BaseWorld world)
	{
		ChimeraWorld cw = ChimeraWorld.CastFrom(world);
		Expect(cw && cw.GetRadioManager(), "demo_radio_manager");

		BaseGameMode gm = GetGame().GetGameMode();
		RICON_GameRadioManagerComponent mgr;
		if (gm)
			mgr = RICON_GameRadioManagerComponent.Cast(gm.FindComponent(RICON_GameRadioManagerComponent));
		Expect(mgr && mgr.UsesCompositeWorldPropagation(), "demo_game_manager_composite");

		IEntity pocket = world.FindEntityByName("RICON_Pocket_1");
		IEntity manpack = world.FindEntityByName("RICON_Manpack_1");
		IEntity veh = world.FindEntityByName("RICON_Vehicle_1");
		Expect(pocket && manpack && veh, "demo_world_entities_present");
		if (!veh)
			return;

		BaseRadioComponent rPocket = RICON_GameRadioEquipment.ReadNativeRadio(pocket);
		BaseRadioComponent rManpack = RICON_GameRadioEquipment.ReadNativeRadio(manpack);
		BaseRadioComponent rVeh = RICON_GameRadioEquipment.ReadNativeRadio(veh);
		Expect(rPocket && RICON_GameRadioEquipment.ReadType(rPocket) == RICON_EGameRadioEquipment.POCKET, "demo_pocket_type");
		Expect(rManpack && RICON_GameRadioEquipment.ReadType(rManpack) == RICON_EGameRadioEquipment.MANPACK, "demo_manpack_type");
		Expect(rVeh && RICON_GameRadioEquipment.ReadType(rVeh) == RICON_EGameRadioEquipment.VEHICLE, "demo_vehicle_type");

		vector vehOrigin = veh.GetOrigin();
		IEntity jamEnt = SpawnPrefab(world, JAMMER_PREFAB, vehOrigin + Vector(8, 0.5, 0));
		IEntity relEnt = SpawnPrefab(world, RELAY_PREFAB, vehOrigin + Vector(16, 0.5, 0));
		RICON_JammerComponent jamComp;
		RICON_RelayStationComponent relComp;
		BaseRadioComponent relRadio = RICON_GameRadioEquipment.ReadNativeRadio(relEnt);
		if (jamEnt)
			jamComp = RICON_JammerComponent.Cast(jamEnt.FindComponent(RICON_JammerComponent));
		if (relEnt)
			relComp = RICON_RelayStationComponent.Cast(relEnt.FindComponent(RICON_RelayStationComponent));

		Expect(jamComp && relComp && relRadio && relComp.MatchesRadio(relRadio), "demo_spawned_jammer_and_relay");
		if (jamComp)
		{
			RICON_RfNoiseEmitter jamCfg = new RICON_RfNoiseEmitter();
			jamCfg.m_iEmissionId = 501;
			jamCfg.m_bActive = true;
			jamCfg.m_fTotalPowerDbm = 33.0;
			RICON_RfNoiseBand jBand = new RICON_RfNoiseBand();
			jBand.m_fFrequencyMHz = 450.0;
			jBand.m_fBandwidthHz = 25000.0;
			jamCfg.m_aBands.Insert(jBand);
			Expect(jamComp.Configure(jamCfg) && jamComp.ReadEmission() != null, "demo_jammer_configured");
			Expect(jamComp.RevokeRole() && !jamComp.ReadEmission(), "demo_jammer_revoked");
		}

		// Ф-01 + Ф-02: реальная трассировка техники и кэш композитной модели в BaseWorld
		RICON_ObstacleRayTraceResult vehTrace = TraceAcrossEntity(world, veh, 450.0, "live_demo_veh");
		Expect(vehTrace.m_sCode == "OK" && vehTrace.m_bReachedRx && vehTrace.m_iVehicleCount >= 1 && vehTrace.m_fTotalObstacleLossDb > 0.0, "demo_ray_trace_vehicle");

		RICON_PropagationPathCache cache = new RICON_PropagationPathCache();
		RICON_BaseWorldObstacleRayTraceSource raySrc = new RICON_BaseWorldObstacleRayTraceSource(world);
		RICON_CompositePropagationModel comp = new RICON_CompositePropagationModel(
			RICON_CompositePropagationModel.CreateDefaultTerrainConfig(),
			new RICON_WorldProfileProvider(new RICON_BaseWorldHeightSource(world)), raySrc, null, cache);
		RICON_WirelessLinkEvaluator eval = new RICON_WirelessLinkEvaluator(
			"band_uhf", comp, new RICON_NoiseModel(), new RICON_LinearTestIntelligibility(-15, 15, 0.8, 0.5));

		vector tA = vehOrigin + Vector(-15, 1.5, 0);
		vector tB = vehOrigin + Vector(15, 1.5, 0);
		RICON_LinkQuery cq = MakeQuery(tA, tB, 450.0, 37.0, "band_uhf", RICON_CompositePropagationModel.MODEL_ID);
		RICON_LinkBudget b1 = eval.Evaluate(cq);
		RICON_LinkBudget b2 = eval.Evaluate(cq);
		Expect(b1 && b1.m_bValid && b2 && b2.m_bValid && Math.AbsFloat(b1.m_fTotalLossDb - b2.m_fTotalLossDb) < 0.05, "demo_composite_eval_valid");
		Expect(cache.m_iMisses == 1 && cache.m_iHits >= 1, "demo_composite_cache_hit");

		// Ф-03: погода мира + полная сетка КВ/УКВ/ДМВ/СВЧ (выносим точку теста из-под металлического корпуса RICON_Vehicle_1 на открытое поле)
		float openY = world.GetSurfaceY(vehOrigin[0], vehOrigin[2] - 75.0);
		vector clearOrigin = Vector(vehOrigin[0], openY + 1.5, vehOrigin[2] - 75.0);
		RICON_WeatherSnapshot w = RICON_WeatherSnapshot.ReadFromWorld(world, clearOrigin);
		Expect(w != null && RICON_Num.IsFinite(w.m_fRainIntensity) && RICON_Num.IsFinite(w.m_fFogDensity), "demo_weather_snapshot");
		CheckMultiBandAndPhysics(world, comp, w, clearOrigin);
		CheckMeshTelegraphLanguage(world, eval, clearOrigin);
		CheckGameplayIntegration(world, veh);
	}

	protected void CheckMultiBandAndPhysics(BaseWorld world, RICON_CompositePropagationModel comp, RICON_WeatherSnapshot w, vector origin)
	{
		ref RICON_MultiBandPropagationModel mb = new RICON_MultiBandPropagationModel(new RICON_HfIonosphereModel(w.m_bIsNight), comp, w);
		Expect(mb.IsConfigValid(), "demo_multiband_valid");

		vector pA = origin + Vector(0, 10, 0);
		vector pB = origin + Vector(250, 10, 0);
		array<float> freqs = {5.0, 50.0, 450.0, 15000.0};
		float loss50 = 0.0;
		float loss15000 = 0.0;
		bool allBandsOk = true;
		foreach (float freq : freqs)
		{
			RICON_LinkQuery q = MakeQuery(pA, pB, freq, 37.0, "band_uhf", RICON_MultiBandPropagationModel.MODEL_ID);
			array<ref RICON_LossLayer> layers = {};
			if (mb.AppendLosses(q, 250.0, layers) != RICON_EReason.OK || layers.IsEmpty())
			{
				allBandsOk = false;
				continue;
			}
			float sum = 0.0;
			foreach (RICON_LossLayer layer : layers)
				sum += layer.m_fLossDb;
			if (!RICON_Num.IsFinite(sum)) allBandsOk = false;
			if (freq == 50.0) loss50 = sum;
			if (freq == 15000.0) loss15000 = sum;
		}
		Expect(allBandsOk && loss15000 > loss50, "demo_multiband_5_to_15000mhz");

		// Ф-04 + Ф-05: ко-канальный захват FM, поляризация, поза, КСВ
		array<ref RICON_CompetingTransmitter> txs = {
			new RICON_CompetingTransmitter(1, 145.5, 25000.0, -70.0, RICON_EModulationType.FM),
			new RICON_CompetingTransmitter(2, 145.5, 25000.0, -82.0, RICON_EModulationType.FM)
		};
		RICON_CoChannelResult cc = RICON_CoChannelInterferenceEvaluator.Evaluate(145.5, 25000.0, -115.0, 55.0, RICON_EModulationType.FM, txs);
		Expect(cc && cc.m_bValid && cc.m_bCaptured && cc.m_iWinnerSenderId == 1, "demo_f04_fm_capture");

		float polCross = RICON_AntennaMismatchAndPosture.PolarizationLossDb(RICON_EAntennaPolarization.VERTICAL, RICON_EAntennaPolarization.HORIZONTAL);
		float stStand = RICON_AntennaMismatchAndPosture.StancePenaltyDb(ECharacterStance.STAND);
		float stProne = RICON_AntennaMismatchAndPosture.StancePenaltyDb(ECharacterStance.PRONE);
		RICON_VswrResult vswr = RICON_AntennaMismatchAndPosture.ComputeVswr(160.0, 145.0, 4.0);
		Expect(polCross >= 19.0 && stProne > stStand && vswr && vswr.m_bValid && vswr.m_fVswr > 3.0 && vswr.m_bOverheatWarning, "demo_f05_pol_posture_vswr");

		// Ф-07 + Ф-08 + Ф-10 + Ф-11 + Ф-32
		RICON_JammingDegradationResult cleanDeg = RICON_JammingSinrEvaluator.EvaluateUnderJamming(-75.0, -110.0, -999.0, -105.0, RICON_EModulationType.FM, 25000.0);
		RICON_JammingDegradationResult jamDeg = RICON_JammingSinrEvaluator.EvaluateUnderJamming(-75.0, -110.0, -55.0, -105.0, RICON_EModulationType.FM, 25000.0);
		Expect(cleanDeg && !cleanDeg.m_bLinkBroken && cleanDeg.m_fIntelligibility > 0.7, "demo_f10_clean_fm");
		Expect(jamDeg && jamDeg.m_bLinkBroken && jamDeg.m_fIntelligibility < 0.2, "demo_f10_jammed_fm");

		ref RICON_DigitalIntelligibilityModel dig = new RICON_DigitalIntelligibilityModel();
		Expect(dig.Intelligibility(4.0) < 0.05 && dig.Intelligibility(12.0) > 0.95, "demo_f32_digital_cliff");

		array<ref RICON_RadioEmitterDescriptor> emitters = {
			new RICON_RadioEmitterDescriptor(10, RICON_EEmissionStandard.RADIO_HF_VHF_UHF, origin + Vector(60, 1.5, 0), 450.0, 25000.0, 37.0, 0.0, true),
			new RICON_RadioEmitterDescriptor(11, RICON_EEmissionStandard.WIRED_OR_OPTICAL, origin + Vector(20, 1.5, 0), 450.0, 25000.0, 37.0, 0.0, true)
		};
		RICON_WirelessLinkEvaluator scanEval = new RICON_WirelessLinkEvaluator("band_uhf", comp, new RICON_NoiseModel(), new RICON_LinearTestIntelligibility(-15, 15, 0.8, 0.5));
		array<ref RICON_SpectrumDetection> dets = RICON_SpectrumAnalyzerAndDf.Scan(origin, 0.0, 30.0, 1000.0, -120.0, scanEval, "band_uhf", RICON_CompositePropagationModel.MODEL_ID, emitters, comp, 77);
		Expect(dets && dets.Count() == 1 && dets[0].m_iEmitterId == 10, "demo_f11_df_wired_stealth");
	}

	protected void CheckMeshTelegraphLanguage(BaseWorld world, RICON_LinkEvaluator eval, vector origin)
	{
		// Ф-12..Ф-14: живые узлы Mesh в BaseWorld + оптический бэкбон под РЭБ
		float x0 = origin[0];
		float z0 = origin[2];
		RICON_MeshNode n1 = new RICON_MeshNode(1, "live_net", RICON_EMeshNodeKind.HANDHELD_RADIO, Vector(x0, world.GetSurfaceY(x0, z0) + 1.5, z0));
		RICON_MeshNode n2 = new RICON_MeshNode(2, "live_net", RICON_EMeshNodeKind.DROPPABLE_BEACON, Vector(x0 + 40.0, world.GetSurfaceY(x0 + 40.0, z0) + 1.5, z0));
		RICON_MeshNode n3 = new RICON_MeshNode(3, "live_net", RICON_EMeshNodeKind.HANDHELD_RADIO, Vector(x0 + 80.0, world.GetSurfaceY(x0 + 80.0, z0) + 1.5, z0));
		RICON_MeshNode n4 = new RICON_MeshNode(4, "live_net", RICON_EMeshNodeKind.VEHICLE_NODE, Vector(x0 + 25000.0, 10.0, z0));
		n2.m_bCanForward = true;
		n3.m_bCanForward = true;
		n1.m_fTxPowerDbm = 25.0; n2.m_fTxPowerDbm = 25.0; n3.m_fTxPowerDbm = 25.0; n4.m_fTxPowerDbm = 25.0;

		RICON_MeshBackboneLink fiber = RICON_MeshBackboneLink.Create(3, 4, RICON_EMeshBackboneKind.FIBER_OPTIC);
		fiber.m_fJamDbm = -30.0;

		array<ref RICON_MeshNode> nodes = {n1, n2, n3, n4};
		array<ref RICON_MeshBackboneLink> bbs = {fiber};
		ref RICON_MeshRouter router = new RICON_MeshRouter();
		router.RebuildTopology(nodes, bbs, eval, "band_uhf", RICON_CompositePropagationModel.MODEL_ID);
		RICON_MeshRoute hybridRoute = router.FindRoute(1, 4);
		Expect(hybridRoute && hybridRoute.m_bFound && hybridRoute.m_bUsesBackbone && router.CountClusters("live_net") == 1, "demo_f14_hybrid_fiber_ew_immune");

		array<ref RICON_MeshRoute> activeRoutes = {hybridRoute};
		RICON_MeshRouter.StepBattery(nodes, activeRoutes, 50.0);
		Expect(n1.m_fBatteryPct < 100.0, "demo_f13_battery_drains");

		// Ф-15: проводной телеграф и аварийный «провод — земля»
		RICON_WiredLineState line = new RICON_WiredLineState();
		line.m_fLengthKm = 30.0;
		line.m_fExternalJamDbm = -15.0;
		RICON_WiredTelegraphResult twoWire = RICON_WiredTelegraphEvaluator.Evaluate(line, RICON_EWiredLineMode.TWO_WIRE_TELEGRAPH);
		line.m_bWireBIntact = false;
		RICON_WiredTelegraphResult noGround = RICON_WiredTelegraphEvaluator.Evaluate(line, RICON_EWiredLineMode.SINGLE_WIRE_GROUND_RETURN);
		line.m_bGroundRodA = true;
		line.m_bGroundRodB = true;
		RICON_WiredTelegraphResult groundOk = RICON_WiredTelegraphEvaluator.Evaluate(line, RICON_EWiredLineMode.SINGLE_WIRE_GROUND_RETURN);
		Expect(twoWire.m_bOperational && !noGround.m_bOperational && groundOk.m_bOperational && groundOk.m_bSingleWireFallback && groundOk.m_bImmuneToEw, "demo_f15_wired_and_ground_return");

		// Ф-16: CW Морзе + RTTY Бодо
		ref RICON_RttyTapePrinter rtty = new RICON_RttyTapePrinter();
		Expect(rtty.Start("SOS 73", 50.0, 0.0, 123, 1000) && rtty.PollPrintedText(5000) == "SOS 73", "demo_f16_rtty_roundtrip");
		string morse = RICON_MorseCodec.Encode("SOS");
		Expect(RICON_MorseCodec.Decode(morse) == "SOS", "demo_f16_cw_roundtrip");

		// Ф-35 + Ф-36: языковой барьер и белиберда
		RICON_LanguageProfile spk = new RICON_LanguageProfile("ru", "ru", "ru");
		RICON_LanguageProfile lstKnown = new RICON_LanguageProfile("ru,en", "ru,en", "en");
		RICON_LanguageProfile lstAlien = new RICON_LanguageProfile("en", "en", "en");
		RICON_VoiceLanguageDecision decKnown = RICON_VoiceLanguageBarrierService.Evaluate(spk, lstKnown, RICON_EVoiceChannelKind.RADIO_SHORT_RANGE, 0.8, false);
		RICON_VoiceLanguageDecision decAlien = RICON_VoiceLanguageBarrierService.Evaluate(spk, lstAlien, RICON_EVoiceChannelKind.RADIO_SHORT_RANGE, 0.8, false);
		Expect(decKnown.m_bValid && decKnown.m_bIsComprehensible && !decKnown.m_bMuteNativeVon, "demo_f35_lang_understood");
		Expect(decAlien.m_bValid && !decAlien.m_bIsComprehensible && decAlien.m_bMuteNativeVon && decAlien.m_bPlayGibberishAcp, "demo_f36_gibberish_triggered");
		Expect(RICON_TextObfuscator.Obfuscate("Privet", "ru") != "Privet", "demo_f36_text_obfuscator");
	}

	protected ScriptedUserAction FindActionByType(IEntity ent, typename actType)
	{
		if (!ent || ent.IsDeleted()) return null;
		ActionsManagerComponent amc = ActionsManagerComponent.Cast(ent.FindComponent(ActionsManagerComponent));
		if (!amc) return null;
		array<BaseUserAction> acts = {};
		amc.GetActionsList(acts);
		foreach (BaseUserAction act : acts)
		{
			if (act && act.IsInherited(actType))
				return ScriptedUserAction.Cast(act);
		}
		return null;
	}

	protected void CheckGameplayIntegration(BaseWorld world, IEntity veh)
	{
		IEntity mb1 = world.FindEntityByName("RICON_MeshBeacon_1");
		IEntity mb2 = world.FindEntityByName("RICON_MeshBeacon_2");
		IEntity tele = world.FindEntityByName("RICON_Telegraph_1");
		IEntity dfPost = world.FindEntityByName("RICON_DfPost_1");
		IEntity jamZone = world.FindEntityByName("RICON_JammerZone_1");
		IEntity relMast = world.FindEntityByName("RICON_RelayMast_1");
		Expect(mb1 && mb2 && tele && dfPost && jamZone && relMast, "demo_integ_6_world_entities_present");
		if (!mb1 || !mb2 || !tele || !dfPost || !jamZone || !relMast) return;

		IEntity nearUser = SpawnPrefab(world, "{40B8B559FB29ADCA}Prefabs/Radios/RICON_DemoPocket.et", veh.GetOrigin() + Vector(2.0, 0.0, 0.0));
		Expect(nearUser != null, "demo_integ_test_user_spawned");
		if (!nearUser) return;

		// 1. РЭБ (RICON_JammerZone_1): включение и смена режима [F]
		RICON_JammerComponent jamComp = RICON_JammerComponent.Cast(jamZone.FindComponent(RICON_JammerComponent));
		ScriptedUserAction jamToggle = FindActionByType(jamZone, RICON_JammerToggleAction);
		ScriptedUserAction jamCycle = FindActionByType(jamZone, RICON_JammerCycleModeAction);
		Expect(jamComp && jamToggle && jamCycle && jamToggle.CanBeShown(nearUser) && jamToggle.CanBePerformed(nearUser), "demo_integ_jammer_actions_ready");
		if (jamComp && jamToggle && jamCycle)
		{
			bool wasOn = jamComp.IsLiveEnabled();
			jamToggle.PerformAction(jamZone, nearUser);
			Expect(jamComp.IsLiveEnabled() != wasOn, "demo_integ_jammer_toggled");
			RICON_EJammerMode mode0 = jamComp.GetLiveMode();
			jamCycle.PerformAction(jamZone, nearUser);
			Expect(jamComp.GetLiveMode() != mode0, "demo_integ_jammer_mode_cycled");
			if (!jamComp.IsLiveEnabled())
				jamToggle.PerformAction(jamZone, nearUser);
			Expect(jamComp.IsLiveEnabled(), "demo_integ_jammer_left_active");
		}

		// 2. Ретранслятор (RICON_RelayMast_1): переключение и смена режима [F]
		RICON_RelayStationComponent relComp = RICON_RelayStationComponent.Cast(relMast.FindComponent(RICON_RelayStationComponent));
		ScriptedUserAction relToggle = FindActionByType(relMast, RICON_RelayToggleAction);
		ScriptedUserAction relCycle = FindActionByType(relMast, RICON_RelayCycleModeAction);
		Expect(relComp && relToggle && relCycle && relToggle.CanBeShown(nearUser) && relToggle.CanBePerformed(nearUser), "demo_integ_relay_actions_ready");
		if (relComp && relToggle && relCycle)
		{
			bool relWasOn = relComp.IsGmEnabled();
			relToggle.PerformAction(relMast, nearUser);
			Expect(relComp.IsGmEnabled() != relWasOn, "demo_integ_relay_toggled");
			if (!relComp.IsGmEnabled())
				relToggle.PerformAction(relMast, nearUser);
			RICON_ERelayMode rMode0 = relComp.ReadRelayMode();
			relCycle.PerformAction(relMast, nearUser);
			Expect(relComp.ReadRelayMode() != rMode0 && relComp.IsGmEnabled(), "demo_integ_relay_mode_cycled");
		}

		// 3. Mesh-маяки (RICON_MeshBeacon_1/2): пересборка топологии и питание [F]
		RICON_MeshNodeComponent mb1Comp = RICON_MeshNodeComponent.Cast(mb1.FindComponent(RICON_MeshNodeComponent));
		ScriptedUserAction meshStatus = FindActionByType(mb1, RICON_MeshStatusAction);
		ScriptedUserAction meshToggle = FindActionByType(mb1, RICON_MeshTogglePowerAction);
		Expect(mb1Comp && meshStatus && meshToggle && meshStatus.CanBeShown(nearUser) && meshStatus.CanBePerformed(nearUser), "demo_integ_mesh_actions_ready");
		if (mb1Comp && meshStatus && meshToggle)
		{
			meshStatus.PerformAction(mb1, nearUser);
			Expect(mb1Comp.ReadLastClusterCount() == 1 && mb1Comp.ReadLastReachablePeers() >= 1 && mb1Comp.ReadBatteryPct() < 100.0,
				"demo_integ_mesh_rebuild_and_battery");
			meshToggle.PerformAction(mb1, nearUser);
			Expect(!mb1Comp.IsPowered(), "demo_integ_mesh_toggled_off");
			meshToggle.PerformAction(mb1, nearUser);
			Expect(mb1Comp.IsPowered(), "demo_integ_mesh_toggled_on");
		}

		// 4. Проводной телеграф / RTTY (RICON_Telegraph_1): заземление и передача [F]
		RICON_TelegraphTerminalComponent teleComp = RICON_TelegraphTerminalComponent.Cast(tele.FindComponent(RICON_TelegraphTerminalComponent));
		ScriptedUserAction teleRod = FindActionByType(tele, RICON_TelegraphToggleGroundRodAction);
		ScriptedUserAction teleTx = FindActionByType(tele, RICON_TelegraphTransmitAction);
		Expect(teleComp && teleRod && teleTx && teleRod.CanBeShown(nearUser) && teleTx.CanBePerformed(nearUser), "demo_integ_telegraph_actions_ready");
		if (teleComp && teleRod && teleTx)
		{
			Expect(!teleComp.HasGroundRod(), "demo_integ_telegraph_rod_initially_off");
			teleRod.PerformAction(tele, nearUser);
			Expect(teleComp.HasGroundRod(), "demo_integ_telegraph_rod_installed");
			teleTx.PerformAction(tele, nearUser);
		}

		// 5. Пост РЭР / пеленгатор (RICON_DfPost_1): живое сканирование эфира [F]
		RICON_SpectrumDfComponent dfComp = RICON_SpectrumDfComponent.Cast(dfPost.FindComponent(RICON_SpectrumDfComponent));
		ScriptedUserAction dfScan = FindActionByType(dfPost, RICON_SpectrumScanAction);
		Expect(dfComp && dfScan && dfScan.CanBeShown(nearUser) && dfScan.CanBePerformed(nearUser), "demo_integ_df_action_ready");
		if (dfComp && dfScan)
		{
			dfScan.PerformAction(dfPost, nearUser);
			Expect(dfComp.ReadLastScanCount() >= 1 && !dfComp.ReadLastScanSummary().IsEmpty(), "demo_integ_df_scan_detected_emitters");
		}

		// 6. Техника (RICON_Vehicle_1): ВЧ-бустер 50 Вт + внешний бронетелефон СПУ [F]
		RICON_GameRadioEquipmentComponent eq = RICON_GameRadioEquipmentComponent.Cast(veh.FindComponent(RICON_GameRadioEquipmentComponent));
		RICON_RfAmplifierConfig amp;
		if (eq) amp = eq.ReadAmplifierConfig();
		Expect(eq && eq.HasExternalArmorPhone() && amp && amp.m_bHasPowerBooster && Math.AbsFloat(amp.m_fBoosterOutputWatts - 50.0) < 0.1,
			"demo_integ_vehicle_equipment_authored");
		if (amp)
		{
			RICON_RadioRfProfile vProf = new RICON_RadioRfProfile();
			RICON_GameRadioEquipment.ApplyHardware(RICON_EGameRadioEquipment.VEHICLE, vProf);
			vProf.m_iDeviceId = 1;
			vProf.m_iTransceiverIndex = 0;
			vProf.m_iExpectedTuningValue = 38000;
			vProf.m_fFrequencyMHz = 38.0;
			vProf.m_fRxBandwidthHz = 25000.0;
			Expect(RICON_GameRadioEquipment.ApplyAmplifier(vProf, amp) && vProf.m_fTxPowerDbm >= 46.9, "demo_integ_vehicle_booster_applied");
		}

		ScriptedUserAction armorAct = FindActionByType(veh, RICON_ArmorPhoneAction);
		Expect(nearUser && armorAct && armorAct.CanBeShown(nearUser) && armorAct.CanBePerformed(nearUser), "demo_integ_armor_phone_action_ready");
		if (nearUser && armorAct)
		{
			Expect(RICON_GameRadioEquipment.CheckVehicleIntercom(nearUser, veh, 4.5, false) == RICON_EVehicleIntercomAccess.EXTERNAL_ARMOR_PHONE,
				"demo_integ_armor_phone_access");
			armorAct.PerformAction(veh, nearUser);
		}

		// 7. Языковой барьер: разрешение профиля сущности и фракционных дефолтов
		RICON_LanguageProfile entProf = RICON_CharacterLanguageComponent.ResolveForEntity(veh);
		RICON_LanguageProfile ussrProf = RICON_CharacterLanguageComponent.DefaultProfileForFactionKey("USSR");
		RICON_LanguageProfile usProf = RICON_CharacterLanguageComponent.DefaultProfileForFactionKey("US");
		Expect(entProf && !entProf.GetActiveLanguage().IsEmpty()
			&& ussrProf && ussrProf.GetActiveLanguage() == "ru"
			&& usProf && usProf.GetActiveLanguage() == "en",
			"demo_integ_language_profiles");
	}

	protected bool OnArlandEntity(IEntity e)
	{
		if (!e || e.IsDeleted())
			return true;
		if (Tree.Cast(e))
		{
			if (m_aArlandTrees.Count() < 5)
				m_aArlandTrees.Insert(e);
			if (!m_FoundTree)
				m_FoundTree = e;
		}
		else if (m_aArlandBuildings.Count() < 5)
		{
			bool isBldg = SCR_DestructibleBuildingEntity.Cast(e) != null;
			if (!isBldg)
			{
				EntityPrefabData pd = e.GetPrefabData();
				if (pd && e.GetPhysics())
				{
					string pn = pd.GetPrefabName();
					pn.ToLower();
					if (pn.Contains("structures/") || pn.Contains("buildings/"))
						isBldg = true;
				}
			}
			if (isBldg)
			{
				m_aArlandBuildings.Insert(e);
				if (!m_FoundBuilding)
					m_FoundBuilding = e;
			}
		}
		return (m_aArlandTrees.Count() < 5 || m_aArlandBuildings.Count() < 5);
	}

	protected void RunArlandBranch(BaseWorld world)
	{
		// 1. Поиск до 6 удалённых вершин на острове Arland (высота > 60 м, разнос >= 450 м)
		array<vector> allHighPts = {};
		float maxHy = -1000.0;
		for (float sx = 600.0; sx <= 3400.0; sx += 150.0)
		{
			for (float sz = 600.0; sz <= 3400.0; sz += 150.0)
			{
				float hy = world.GetSurfaceY(sx, sz);
				if (hy > maxHy) maxHy = hy;
				if (hy > 60.0) allHighPts.Insert(Vector(sx, hy, sz));
			}
		}
		Expect(maxHy > 60.0 && !allHighPts.IsEmpty(), "arland_peak_found");

		array<vector> topPeaks = {};
		for (int pick = 0; pick < 6 && !allHighPts.IsEmpty(); pick++)
		{
			int bestIdx = -1;
			float bestY = -1000.0;
			for (int k = 0; k < allHighPts.Count(); k++)
			{
				vector pt = allHighPts[k];
				bool farEnough = true;
				foreach (vector chosen : topPeaks)
				{
					float ddx = pt[0] - chosen[0];
					float ddz = pt[2] - chosen[2];
					if (ddx * ddx + ddz * ddz < 450.0 * 450.0)
					{
						farEnough = false;
						break;
					}
				}
				if (farEnough && pt[1] > bestY)
				{
					bestY = pt[1];
					bestIdx = k;
				}
			}
			if (bestIdx < 0) break;
			topPeaks.Insert(allHighPts[bestIdx]);
		}
		if (!topPeaks.IsEmpty())
			PrintFormat("[RICON_LIVE_UPDATES_WORLD] Arland topPeaks=%1 mainPeak=(%2, %3, %4)",
				topPeaks.Count(), topPeaks[0][0], topPeaks[0][1], topPeaks[0][2]);

		RICON_BaseWorldObstacleRayTraceSource raySrc = new RICON_BaseWorldObstacleRayTraceSource(world);
		RICON_CompositePropagationModel comp = new RICON_CompositePropagationModel(
			RICON_CompositePropagationModel.CreateDefaultTerrainConfig(),
			new RICON_WorldProfileProvider(new RICON_BaseWorldHeightSource(world)), raySrc);
		RICON_WirelessLinkEvaluator eval = new RICON_WirelessLinkEvaluator(
			"band_uhf", comp, new RICON_NoiseModel(), new RICON_LinearTestIntelligibility(-15, 15, 0.8, 0.5));

		// 2. Поиск пары точек A и B по разные стороны горы Arland с чистой прямой видимостью на обоих плечах до вершины
		vector bestA, bestB, bestPeak;
		if (!topPeaks.IsEmpty()) bestPeak = topPeaks[0] + Vector(0, 2.5, 0);
		RICON_CoverageCheckResult bestCovAB, bestCovAP, bestCovPB;
		bool foundMountainPair = false;
		array<float> dirX = {1.0, 0.707, 0.0, -0.707};
		array<float> dirZ = {0.0, 0.707, 1.0, 0.707};
		array<float> dists = {550.0, 750.0, 950.0};
		array<float> peakOffsets = {2.5, 6.0};

		foreach (vector peakBase : topPeaks)
		{
			if (foundMountainPair) break;
			foreach (float pOff : peakOffsets)
			{
				if (foundMountainPair) break;
				vector candPeak = Vector(peakBase[0], peakBase[1] + pOff, peakBase[2]);
				for (int dIdx = 0; dIdx < dirX.Count() && !foundMountainPair; dIdx++)
				{
					foreach (float dM : dists)
					{
						float ax = peakBase[0] - dirX[dIdx] * dM;
						float az = peakBase[2] - dirZ[dIdx] * dM;
						float bx = peakBase[0] + dirX[dIdx] * dM;
						float bz = peakBase[2] + dirZ[dIdx] * dM;
						float ay = world.GetSurfaceY(ax, az);
						float by = world.GetSurfaceY(bx, bz);
						if (ay < 2.0 || by < 2.0) continue;
						if (ay > peakBase[1] - 18.0 || by > peakBase[1] - 18.0) continue;

						vector candA = Vector(ax, ay + 2.0, az);
						vector candB = Vector(bx, by + 2.0, bz);
						RICON_CoverageCheckResult cAB = RICON_CompositePropagationModel.CheckCoverage(
							eval, MakeQuery(candA, candB, 450.0, 20.0, "band_uhf", RICON_CompositePropagationModel.MODEL_ID), comp);
						RICON_CoverageCheckResult cAP = RICON_CompositePropagationModel.CheckCoverage(
							eval, MakeQuery(candA, candPeak, 450.0, 20.0, "band_uhf", RICON_CompositePropagationModel.MODEL_ID), comp);
						RICON_CoverageCheckResult cPB = RICON_CompositePropagationModel.CheckCoverage(
							eval, MakeQuery(candPeak, candB, 450.0, 20.0, "band_uhf", RICON_CompositePropagationModel.MODEL_ID), comp);

						if (cAB && cAB.m_bValid && cAB.m_Shadow && cAB.m_Shadow.m_bInRadioShadow && cAB.m_fTerrainLossDb >= 10.0
							&& cAP && cAP.m_bValid && cAP.m_fRxPowerDbm > -110.0
							&& cPB && cPB.m_bValid && cPB.m_fRxPowerDbm > -110.0
							&& cAP.m_fRxPowerDbm > cAB.m_fRxPowerDbm + 10.0 && cPB.m_fRxPowerDbm > cAB.m_fRxPowerDbm + 10.0)
						{
							bestA = candA;
							bestB = candB;
							bestPeak = candPeak;
							bestCovAB = cAB;
							bestCovAP = cAP;
							bestCovPB = cPB;
							foundMountainPair = true;
							break;
						}
					}
				}
			}
		}

		Expect(foundMountainPair, "arland_terrain_shadow_pair_found");
		if (foundMountainPair)
		{
			PrintFormat("[RICON_LIVE_UPDATES_WORLD] Arland shadow peak=%1 A->B rx=%2 terrainLoss=%3 | A->Peak rx=%4 | Peak->B rx=%5",
				bestPeak.ToString(), bestCovAB.m_fRxPowerDbm, bestCovAB.m_fTerrainLossDb, bestCovAP.m_fRxPowerDbm, bestCovPB.m_fRxPowerDbm);

			// Радиосигнал и РЭБ за реальной горой Arland существенно ослаблены по сравнению с вершиной
			Expect(bestCovAB.m_Shadow.m_bInRadioShadow && bestCovAB.m_fRxPowerDbm < bestCovAP.m_fRxPowerDbm - 10.0, "arland_ew_and_signal_shadowed");

			// 3. Mesh-обход реальной горы Arland через узел 2 на вершине
			float minLegRx = Math.Min(bestCovAP.m_fRxPowerDbm, bestCovPB.m_fRxPowerDbm);
			float midSens = Math.Max((bestCovAB.m_fRxPowerDbm + minLegRx) * 0.5, -115.0);
			Expect(bestCovAB.m_fRxPowerDbm < midSens && minLegRx > midSens + 2.0, "arland_mesh_threshold_margin");

			RICON_MeshNode m1 = new RICON_MeshNode(1, "arland", RICON_EMeshNodeKind.HANDHELD_RADIO, bestA);
			RICON_MeshNode m2 = new RICON_MeshNode(2, "arland", RICON_EMeshNodeKind.DROPPABLE_BEACON, bestPeak);
			RICON_MeshNode m3 = new RICON_MeshNode(3, "arland", RICON_EMeshNodeKind.HANDHELD_RADIO, bestB);
			m2.m_bCanForward = true;
			m1.m_fFrequencyMHz = 450.0; m2.m_fFrequencyMHz = 450.0; m3.m_fFrequencyMHz = 450.0;
			m1.m_fBandwidthHz = 25000.0; m2.m_fBandwidthHz = 25000.0; m3.m_fBandwidthHz = 25000.0;
			m1.m_fTxPowerDbm = 20.0; m2.m_fTxPowerDbm = 20.0; m3.m_fTxPowerDbm = 20.0;
			m1.m_fGainDbi = 0.0; m2.m_fGainDbi = 0.0; m3.m_fGainDbi = 0.0;
			m1.m_fRxSensDbm = midSens; m2.m_fRxSensDbm = midSens; m3.m_fRxSensDbm = midSens;

			array<ref RICON_MeshNode> mNodes = {m1, m2, m3};
			ref RICON_MeshRouter router = new RICON_MeshRouter();
			router.RebuildTopology(mNodes, null, eval, "band_uhf", RICON_CompositePropagationModel.MODEL_ID);
			RICON_MeshRoute detour = router.FindRoute(1, 3);
			Expect(detour && detour.m_bFound && detour.m_iHopCount == 2 && detour.m_aHops.Find(2) >= 0, "arland_mesh_2hop_around_mountain");
		}

		// 4. Поиск реальных зданий и деревьев на Arland и трассировка сквозь них (Ф-02)
		m_FoundBuilding = null;
		m_FoundTree = null;
		m_aArlandBuildings.Clear();
		m_aArlandTrees.Clear();
		array<vector> searchSpots = {
			Vector(1250, world.GetSurfaceY(1250, 2600), 2600),
			Vector(2400, world.GetSurfaceY(2400, 2200), 2200),
			Vector(1650, world.GetSurfaceY(1650, 1750), 1750),
			Vector(2000, world.GetSurfaceY(2000, 2000), 2000)
		};
		foreach (vector spot : searchSpots)
		{
			if (m_aArlandBuildings.Count() >= 5 && m_aArlandTrees.Count() >= 5) break;
			world.QueryEntitiesBySphere(spot, 700.0, OnArlandEntity);
		}
		Expect(m_aArlandBuildings.Count() >= 1, "arland_real_building_found");
		Expect(m_aArlandTrees.Count() >= 1, "arland_real_tree_found");

		RICON_ObstacleRayTraceResult bRes = new RICON_ObstacleRayTraceResult();
		foreach (IEntity bEnt : m_aArlandBuildings)
		{
			bRes = TraceAcrossEntity(world, bEnt, 450.0, "live_arland_bldg");
			if (bRes.m_sCode == "OK" && bRes.m_bReachedRx && bRes.m_aHits.Count() >= 1 && bRes.m_fTotalObstacleLossDb > 0.0)
				break;
		}
		if (m_aArlandBuildings.Count() >= 1)
			Expect(bRes.m_sCode == "OK" && bRes.m_bReachedRx && bRes.m_aHits.Count() >= 1 && bRes.m_fTotalObstacleLossDb > 0.0, "arland_ray_trace_building");

		RICON_ObstacleRayTraceResult tRes = new RICON_ObstacleRayTraceResult();
		foreach (IEntity tEnt : m_aArlandTrees)
		{
			tRes = TraceAcrossEntity(world, tEnt, 450.0, "live_arland_tree");
			if (tRes.m_sCode == "OK" && tRes.m_bReachedRx && tRes.m_aHits.Count() >= 1 && tRes.m_fTotalObstacleLossDb > 0.0)
				break;
		}
		if (m_aArlandTrees.Count() >= 1)
			Expect(tRes.m_sCode == "OK" && tRes.m_bReachedRx && tRes.m_aHits.Count() >= 1 && tRes.m_fTotalObstacleLossDb > 0.0, "arland_ray_trace_tree");

		// 5. Реальная погода Arland (Ф-03)
		RICON_WeatherSnapshot arWeather = RICON_WeatherSnapshot.ReadFromWorld(world, bestPeak);
		Expect(arWeather != null && RICON_Num.IsFinite(arWeather.m_fOvercast) && RICON_Num.IsFinite(arWeather.m_fRainIntensity), "arland_weather_valid");
	}

	protected void Finish(string worldTag)
	{
		foreach (IEntity ent : m_aSpawned)
		{
			if (ent && !ent.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(ent);
		}
		m_aSpawned.Clear();

		PrintFormat("[RICON_LIVE_UPDATES_WORLD] world=%1 checks=%2 failures=%3 firstFailure=%4",
			worldTag, m_iChecks, m_iFailures, m_sFirstFailure);
		if (m_iFailures == 0 && m_iChecks > 0)
			Print("[RICON_LIVE_UPDATES_WORLD] done: PASS");
		else
			Print("[RICON_LIVE_UPDATES_WORLD] done: FAIL");
		GetGame().RequestClose();
	}

	void RunProbe()
	{
		BaseWorld world = GetGame().GetWorld();
		string wf = GetGame().GetWorldFile();
		wf.ToLower();
		string tag = "unknown";
		if (!world || world != GetGame().GetWorld() || world.IsEditMode())
		{
			Expect(false, "invalid_world_context");
			Finish(tag);
			return;
		}

		if (wf.Contains("ricon_mixedradiodemo"))
		{
			tag = "RICON_MixedRadioDemo";
			RunDemoBranch(world);
		}
		else if (wf.Contains("arland"))
		{
			tag = "Arland";
			RunArlandBranch(world);
		}
		else
		{
			Expect(false, "unexpected_world_" + wf);
		}
		Finish(tag);
	}
}

modded class ArmaReforgerScripted
{
	protected bool m_bRICON_LiveUpdatesArmed;
	protected bool m_bRICON_LiveUpdatesScheduled;
	protected ref RICON_LiveUpdatesRunner m_RICON_LiveRunner;

	override bool OnGameStart()
	{
		bool started = super.OnGameStart();
		string flag;
		if (!started || m_bRICON_LiveUpdatesArmed)
			return started;
		if (!System.GetCLIParam("riconLiveUpdatesWorld", flag) || flag != "1" || !System.IsCLIParam("noBackend"))
			return started;

		m_bRICON_LiveUpdatesArmed = true;
		Print("[RICON_LIVE_UPDATES_WORLD] armed=1");
		return started;
	}

	override void OnUpdate(BaseWorld world, float timeslice)
	{
		super.OnUpdate(world, timeslice);
		if (!m_bRICON_LiveUpdatesArmed || m_bRICON_LiveUpdatesScheduled || !world || world.IsEditMode())
			return;

		m_bRICON_LiveUpdatesScheduled = true;
		m_RICON_LiveRunner = new RICON_LiveUpdatesRunner();
		GetCallqueue().CallLater(m_RICON_LiveRunner.RunProbe, 1200, false);
	}
}
