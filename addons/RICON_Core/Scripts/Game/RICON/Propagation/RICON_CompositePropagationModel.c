//! Композитная модель распространения (Ф-01 + Ф-02): FSPL (P.525) + дифракция на рельефе (P.526-16)
//! + многошаговая трассировка преград (застройка, бункеры, лес, вода, техника) с пространственно-временным кэшем.

//! Диагностика перекрытия прямой видимости, 1-й зоны Френеля и радиотени рельефом на трассе A -> B.
class RICON_TerrainShadowInfo
{
	bool m_bEvaluated;
	bool m_bHasLineOfSight = true;
	bool m_bInRadioShadow;
	bool m_bDeepShadowBlocked;
	float m_fMaxObstructionM;
	float m_fFresnelClearanceRatio = 10.0;
	float m_fShadowAngleDeg;
	float m_fApexDistFraction;
	float m_fTerrainDiffractionDb;

	RICON_TerrainShadowInfo CloneShadow()
	{
		RICON_TerrainShadowInfo copy = new RICON_TerrainShadowInfo();
		copy.m_bEvaluated = m_bEvaluated;
		copy.m_bHasLineOfSight = m_bHasLineOfSight;
		copy.m_bInRadioShadow = m_bInRadioShadow;
		copy.m_bDeepShadowBlocked = m_bDeepShadowBlocked;
		copy.m_fMaxObstructionM = m_fMaxObstructionM;
		copy.m_fFresnelClearanceRatio = m_fFresnelClearanceRatio;
		copy.m_fShadowAngleDeg = m_fShadowAngleDeg;
		copy.m_fApexDistFraction = m_fApexDistFraction;
		copy.m_fTerrainDiffractionDb = m_fTerrainDiffractionDb;
		return copy;
	}
}

//! Сводный результат проверки доступности/покрытия связи (сигнал или РЭБ) с учётом радиотени за горой.
class RICON_CoverageCheckResult
{
	bool m_bValid;
	bool m_bReachable;
	bool m_bBlockedByTerrain;
	bool m_bDiffractionOnly;
	float m_fRxPowerDbm;
	float m_fSensitivityDbm;
	float m_fMarginDb;
	float m_fTerrainLossDb;
	float m_fObstacleLossDb;
	ref RICON_TerrainShadowInfo m_Shadow;
}

class RICON_PropagationPathCacheEntry
{
	string m_sKey;
	int m_iCreatedAtMs;
	float m_fTerrainLossDb;
	float m_fObstacleLossDb;
	int m_iHitCount;
	bool m_bHasTerrain;
	bool m_bHasObstacles;
	ref RICON_TerrainShadowInfo m_ShadowInfo;
}

//! Пространственно-временной кэш расчётов рельефа и трасс преград по сетке координат и частоте.
class RICON_PropagationPathCache
{
	float m_fGridCellM = 4.0;
	float m_fFreqBucketMHz = 1.0;
	int m_iTtlMs = 1500;
	int m_iMaxEntries = 512;

	int m_iHits;
	int m_iMisses;

	protected ref map<string, ref RICON_PropagationPathCacheEntry> m_mEntries = new map<string, ref RICON_PropagationPathCacheEntry>();
	protected ref array<string> m_aOrder = {};

	void RICON_PropagationPathCache(float gridCellM = 4.0, float freqBucketMHz = 1.0, int ttlMs = 1500, int maxEntries = 512)
	{
		if (RICON_Num.IsFinite(gridCellM) && gridCellM > 0.1) m_fGridCellM = gridCellM;
		if (RICON_Num.IsFinite(freqBucketMHz) && freqBucketMHz > 0.01) m_fFreqBucketMHz = freqBucketMHz;
		if (ttlMs > 0) m_iTtlMs = ttlMs;
		if (maxEntries > 0) m_iMaxEntries = maxEntries;
	}

	string BuildKey(vector txPos, vector rxPos, float frequencyMHz)
	{
		int txX = Math.Round(txPos[0] / m_fGridCellM);
		int txY = Math.Round(txPos[1] / m_fGridCellM);
		int txZ = Math.Round(txPos[2] / m_fGridCellM);
		int rxX = Math.Round(rxPos[0] / m_fGridCellM);
		int rxY = Math.Round(rxPos[1] / m_fGridCellM);
		int rxZ = Math.Round(rxPos[2] / m_fGridCellM);
		int fBucket = Math.Round(frequencyMHz / m_fFreqBucketMHz);

		string a = string.Format("%1,%2,%3", txX, txY, txZ);
		string b = string.Format("%1,%2,%3", rxX, rxY, rxZ);
		if (a.Compare(b, true) > 0)
		{
			string tmp = a;
			a = b;
			b = tmp;
		}
		return a + "|" + b + "@" + fBucket.ToString();
	}

	bool TryGet(string key, int nowMs, out RICON_PropagationPathCacheEntry outEntry)
	{
		outEntry = null;
		RICON_PropagationPathCacheEntry entry = m_mEntries.Get(key);
		if (!entry || nowMs < entry.m_iCreatedAtMs || (nowMs - entry.m_iCreatedAtMs) >= m_iTtlMs)
		{
			m_iMisses++;
			return false;
		}
		m_iHits++;
		outEntry = entry;
		return true;
	}

	void Put(RICON_PropagationPathCacheEntry entry)
	{
		if (!entry || entry.m_sKey.IsEmpty()) return;
		if (!m_mEntries.Contains(entry.m_sKey))
		{
			if (m_aOrder.Count() >= m_iMaxEntries && !m_aOrder.IsEmpty())
			{
				string oldest = m_aOrder[0];
				m_aOrder.Remove(0);
				m_mEntries.Remove(oldest);
			}
			m_aOrder.Insert(entry.m_sKey);
		}
		m_mEntries.Set(entry.m_sKey, entry);
	}

	int Count() { return m_mEntries.Count(); }

	void Clear()
	{
		m_mEntries.Clear();
		m_aOrder.Clear();
		m_iHits = 0;
		m_iMisses = 0;
	}
}

//! Композитная модель распространения: соединяет P.525 + P.526 рельеф + Ф-02 трассировку препятствий.
class RICON_CompositePropagationModel : RICON_PropagationModel
{
	static const string MODEL_ID = "composite_world_f01_f02";
	static const string FSPL_LAYER_ID = "fspl";
	static const string TERRAIN_LAYER_ID = "terrain_diffraction";
	static const string OBSTACLE_LAYER_ID = "obstacles_f02";

	protected ref RICON_TerrainDiffractionConfig m_TerrainConfig;
	protected ref RICON_TerrainProfileProvider m_TerrainProvider;
	protected ref RICON_ObstacleRayTraceSource m_ObstacleSource;
	protected ref RICON_ObstacleRayTraceConfig m_RayConfig;
	protected ref RICON_PropagationPathCache m_Cache;
	protected ref RICON_ObstacleRayTraceResult m_LastRayResult;
	protected ref RICON_TerrainShadowInfo m_LastShadowInfo;
	protected int m_iForcedNowMs = -1;

	void RICON_CompositePropagationModel(
		RICON_TerrainDiffractionConfig terrainConfig,
		RICON_TerrainProfileProvider terrainProvider,
		RICON_ObstacleRayTraceSource obstacleSource,
		RICON_ObstacleRayTraceConfig rayConfig = null,
		RICON_PropagationPathCache cache = null)
	{
		if (terrainConfig) m_TerrainConfig = terrainConfig.CloneConfig();
		m_TerrainProvider = terrainProvider;
		m_ObstacleSource = obstacleSource;
		m_RayConfig = rayConfig;
		if (cache) m_Cache = cache;
		else m_Cache = new RICON_PropagationPathCache();
	}

	static RICON_TerrainDiffractionConfig CreateDefaultTerrainConfig()
	{
		RICON_TerrainDiffractionConfig cfg = new RICON_TerrainDiffractionConfig();
		cfg.m_fEarthRadiusKm = 6371.0;
		cfg.m_fKFactor = 4.0 / 3.0;
		cfg.m_fPermittivity = 15.0;
		cfg.m_fConductivitySm = 0.005;
		cfg.m_ePolarization = RICON_ETerrainPolarization.VERTICAL;
		cfg.m_fMaxProfileStepKm = 0.05;
		cfg.m_iMaxProfilePoints = 128;
		return cfg;
	}

	void SetForcedTimeMs(int nowMs) { m_iForcedNowMs = nowMs; }
	RICON_PropagationPathCache GetCache() { return m_Cache; }
	RICON_ObstacleRayTraceResult GetLastRayResult() { return m_LastRayResult; }
	RICON_TerrainShadowInfo GetLastShadowInfo() { return m_LastShadowInfo; }

	//! Анализ прямой видимости, 1-й зоны Френеля и радиотени вдоль профиля высот A -> B.
	static RICON_TerrainShadowInfo AnalyzeProfile(RICON_TerrainProfile profile, float txAglM, float rxAglM,
		float frequencyMHz, float effectiveEarthRadiusKm)
	{
		RICON_TerrainShadowInfo info = new RICON_TerrainShadowInfo();
		if (!profile || profile.Count() < 3 || !RICON_Num.IsFinite(frequencyMHz) || frequencyMHz <= 0.0
			|| !RICON_Num.IsFinite(effectiveEarthRadiusKm) || effectiveEarthRadiusKm <= 10.0)
			return info;

		int count = profile.Count();
		float totalDistKm = profile.m_aDistanceKm[count - 1];
		float totalDistM = totalDistKm * 1000.0;
		if (!RICON_Num.IsFinite(totalDistM) || totalDistM < 2.0)
			return info;

		info.m_bEvaluated = true;
		float txAbs = profile.m_aHeightM[0] + Math.Max(0.1, txAglM);
		float rxAbs = profile.m_aHeightM[count - 1] + Math.Max(0.1, rxAglM);
		float wavelengthM = 299.792458 / frequencyMHz;
		float aeMeters = effectiveEarthRadiusKm * 1000.0;

		float maxObstruction = -1e9;
		float minFresnel = 1e9;
		float maxAngle = 0.0;
		float apexFrac = 0.5;

		for (int i = 1; i < count - 1; i++)
		{
			float d1M = profile.m_aDistanceKm[i] * 1000.0;
			float d2M = totalDistM - d1M;
			if (d1M <= 0.5 || d2M <= 0.5) continue;

			float frac = d1M / totalDistM;
			float losH = txAbs + (rxAbs - txAbs) * frac;
			float bulgeM = (d1M * d2M) / (2.0 * aeMeters);
			float clearanceM = losH - (profile.m_aHeightM[i] + bulgeM);
			float obstructionM = -clearanceM;

			float r1 = Math.Sqrt(wavelengthM * d1M * d2M / totalDistM);
			float fresnelRatio = 10.0;
			if (r1 > 0.001) fresnelRatio = clearanceM / r1;

			if (fresnelRatio < minFresnel) minFresnel = fresnelRatio;
			if (obstructionM > maxObstruction)
			{
				maxObstruction = obstructionM;
				apexFrac = frac;
			}
			if (obstructionM > 0.0)
			{
				float ang = (Math.Atan2(obstructionM, d1M) + Math.Atan2(obstructionM, d2M)) * Math.RAD2DEG;
				if (ang > maxAngle) maxAngle = ang;
			}
		}

		if (maxObstruction > 0.0)
		{
			info.m_bHasLineOfSight = false;
			info.m_bInRadioShadow = true;
			info.m_fMaxObstructionM = maxObstruction;
			info.m_fShadowAngleDeg = maxAngle;
			info.m_fApexDistFraction = apexFrac;
		}
		else
		{
			info.m_bHasLineOfSight = true;
			info.m_bInRadioShadow = false;
			info.m_fMaxObstructionM = Math.Max(0.0, maxObstruction);
			info.m_fShadowAngleDeg = 0.0;
		}
		if (minFresnel < 1e8) info.m_fFresnelClearanceRatio = minFresnel;
		return info;
	}

	//! Оценка реальной доступности связи (покрытие/радиотень) по бюджету и профилю рельефа.
	static RICON_CoverageCheckResult CheckCoverage(RICON_LinkEvaluator evaluator, RICON_LinkQuery query,
		RICON_CompositePropagationModel compositeModel = null)
	{
		RICON_CoverageCheckResult res = new RICON_CoverageCheckResult();
		if (!evaluator || !query) return res;
		RICON_LinkBudget budget = evaluator.Evaluate(query);
		if (!budget || !budget.m_bValid) return res;

		res.m_bValid = true;
		res.m_fRxPowerDbm = budget.m_fRxPowerDbm;
		res.m_fSensitivityDbm = budget.m_fSensitivityDbm;
		res.m_fMarginDb = budget.m_fRxPowerDbm - budget.m_fSensitivityDbm;
		res.m_bReachable = budget.m_fRxPowerDbm >= budget.m_fSensitivityDbm;

		RICON_LossLayer terr = budget.FindLayer(TERRAIN_LAYER_ID);
		if (terr) res.m_fTerrainLossDb = terr.m_fLossDb;
		RICON_LossLayer obst = budget.FindLayer(OBSTACLE_LAYER_ID);
		if (obst) res.m_fObstacleLossDb = obst.m_fLossDb;

		if (compositeModel && compositeModel.GetLastShadowInfo())
		{
			res.m_Shadow = compositeModel.GetLastShadowInfo().CloneShadow();
			if (res.m_Shadow.m_bInRadioShadow)
			{
				res.m_bDiffractionOnly = res.m_bReachable;
				if (!res.m_bReachable && res.m_fTerrainLossDb > 6.0 && (res.m_fMarginDb + res.m_fTerrainLossDb) >= 0.0)
					res.m_bBlockedByTerrain = true;
			}
		}
		return res;
	}

	override string GetModelId()
	{
		return MODEL_ID;
	}

	override bool IsConfigValid()
	{
		bool hasTerrain = m_TerrainConfig && m_TerrainConfig.IsValid() && m_TerrainProvider != null;
		return hasTerrain || m_ObstacleSource != null;
	}

	override bool IsApplicable(float frequencyMHz)
	{
		return RICON_Num.IsFinite(frequencyMHz) && frequencyMHz >= 1.5 && frequencyMHz <= 30000.0;
	}

	protected int ReadNowMs()
	{
		if (m_iForcedNowMs >= 0) return m_iForcedNowMs;
		int tick = System.GetTickCount();
		if (tick < 0) return 0;
		return tick;
	}

	override RICON_EReason AppendLosses(RICON_LinkQuery query, float distanceM, notnull array<ref RICON_LossLayer> layers)
	{
		if (!query || !IsConfigValid()) return RICON_EReason.CATALOG_VIOLATION;
		if (!IsApplicable(query.m_fFrequencyMHz)) return RICON_EReason.OUT_OF_MODEL_DOMAIN;

		float fsplDb = RICON_FreeSpaceModel.LossDb(distanceM, query.m_fFrequencyMHz);
		if (!RICON_Num.IsFinite(fsplDb)) return RICON_EReason.NUMERIC_FAILURE;

		int nowMs = ReadNowMs();
		string cacheKey;
		RICON_PropagationPathCacheEntry cached;
		bool useCache = m_Cache != null;
		if (useCache)
			cacheKey = m_Cache.BuildKey(query.m_vTxPos, query.m_vRxPos, query.m_fFrequencyMHz);

		float terrainLossDb = 0.0;
		float obstacleLossDb = 0.0;

		if (useCache && m_Cache.TryGet(cacheKey, nowMs, cached) && cached)
		{
			terrainLossDb = cached.m_fTerrainLossDb;
			obstacleLossDb = cached.m_fObstacleLossDb;
			if (cached.m_ShadowInfo) m_LastShadowInfo = cached.m_ShadowInfo.CloneShadow();
			else m_LastShadowInfo = null;
		}
		else
		{
			bool hasTerrain = false;
			bool hasObstacles = false;
			int hitCount = 0;
			m_LastShadowInfo = null;

			// 1. Рельеф, радиотень и дифракция (адаптивный шаг для трасс > 3.15 км + защита от AGL <= 0 и КВ < 30 МГц)
			float dx = query.m_vRxPos[0] - query.m_vTxPos[0];
			float dz = query.m_vRxPos[2] - query.m_vTxPos[2];
			float horizontalDistM = Math.Sqrt(dx * dx + dz * dz);
			if (m_TerrainConfig && m_TerrainProvider && horizontalDistM >= 2.0)
			{
				RICON_TerrainDiffractionConfig evalCfg = m_TerrainConfig.CloneConfig();
				float distKm = horizontalDistM / 1000.0;
				float maxSpanKm = (evalCfg.m_iMaxProfilePoints - 1) * evalCfg.m_fMaxProfileStepKm;
				if (distKm > maxSpanKm && evalCfg.m_iMaxProfilePoints > 1)
				{
					evalCfg.m_fMaxProfileStepKm = Math.Clamp((distKm / (evalCfg.m_iMaxProfilePoints - 1)) * 1.02, evalCfg.m_fMaxProfileStepKm, 10.0);
				}

				RICON_TerrainProfile profile;
				float txAgl, rxAgl;
				if (m_TerrainProvider.GetProfile(query, evalCfg, profile, txAgl, rxAgl) == RICON_EReason.OK && profile)
				{
					float safeTxAgl = Math.Max(0.1, txAgl);
					float safeRxAgl = Math.Max(0.1, rxAgl);
					RICON_TerrainShadowInfo shadow = AnalyzeProfile(profile, safeTxAgl, safeRxAgl,
						query.m_fFrequencyMHz, evalCfg.m_fEarthRadiusKm * evalCfg.m_fKFactor);

					if (query.m_fFrequencyMHz >= 30.0)
					{
						RICON_L2Result l2 = RICON_TerrainDiffractionCalculator.Evaluate(profile, safeTxAgl, safeRxAgl,
							query.m_fFrequencyMHz, evalCfg);
						if (l2 && l2.m_eCode == RICON_EL2ResultCode.OK && RICON_Num.IsFinite(l2.m_fLossDb))
						{
							terrainLossDb = Math.Max(0.0, l2.m_fLossDb);
							hasTerrain = true;
						}
					}
					else if (shadow.m_bEvaluated)
					{
						// ponytail: ножевая дифракция P.526 eq.(31) для КВ <30 МГц вместо полного Bullington
						float nu = 1.41421356 * (-shadow.m_fFresnelClearanceRatio);
						if (nu > -0.78)
						{
							float term = Math.Sqrt((nu - 0.1) * (nu - 0.1) + 1.0) + nu - 0.1;
							if (term > 0.0001) terrainLossDb = Math.Max(0.0, 6.9 + 20.0 * Math.Log10(term));
						}
						hasTerrain = true;
					}

					if (shadow.m_bEvaluated)
					{
						shadow.m_fTerrainDiffractionDb = terrainLossDb;
						shadow.m_bDeepShadowBlocked = shadow.m_bInRadioShadow
							&& (terrainLossDb >= 45.0 || (query.m_fFrequencyMHz >= 300.0 && shadow.m_fFresnelClearanceRatio <= -2.5));
						m_LastShadowInfo = shadow;
					}
				}
			}

			// 2. Многошаговая трассировка преград Ф-02 (застройка, бункеры, лес, вода, техника).
			// Если рельеф уже посчитан через P.526, снимаем TraceFlags.WORLD, чтобы гора не считалась дважды!
			if (m_ObstacleSource && distanceM >= 0.1)
			{
				RICON_ObstacleRayTraceConfig activeCfg = m_RayConfig;
				if (!activeCfg)
					activeCfg = RICON_ObstacleRayTraceConfig.CreateDefault(query.m_fFrequencyMHz, "composite");
				else
					activeCfg.m_fFrequencyMHz = query.m_fFrequencyMHz;

				int savedFlags = activeCfg.m_iTraceFlags;
				if (hasTerrain)
					activeCfg.m_iTraceFlags = savedFlags & ~TraceFlags.WORLD;

				RICON_ObstacleRayTraceResult rayRes = RICON_WorldObstacleRayTracer.TraceAndEvaluate(
					query.m_vTxPos, query.m_vRxPos, m_ObstacleSource, activeCfg);
				activeCfg.m_iTraceFlags = savedFlags;

				m_LastRayResult = rayRes;
				if (rayRes && rayRes.m_sCode == "OK" && RICON_Num.IsFinite(rayRes.m_fTotalObstacleLossDb))
				{
					float netObstDb = rayRes.m_fTotalObstacleLossDb;
					if (hasTerrain && RICON_Num.IsFinite(rayRes.m_fTerrainRidgeLossDb))
						netObstDb = Math.Max(0.0, netObstDb - rayRes.m_fTerrainRidgeLossDb);
					obstacleLossDb = Math.Max(0.0, netObstDb);
					hasObstacles = true;
					hitCount = rayRes.m_aHits.Count();
				}
			}

			if (useCache)
			{
				RICON_PropagationPathCacheEntry entry = new RICON_PropagationPathCacheEntry();
				entry.m_sKey = cacheKey;
				entry.m_iCreatedAtMs = nowMs;
				entry.m_fTerrainLossDb = terrainLossDb;
				entry.m_fObstacleLossDb = obstacleLossDb;
				entry.m_iHitCount = hitCount;
				entry.m_bHasTerrain = hasTerrain;
				entry.m_bHasObstacles = hasObstacles;
				if (m_LastShadowInfo) entry.m_ShadowInfo = m_LastShadowInfo.CloneShadow();
				m_Cache.Put(entry);
			}
		}

		layers.Insert(new RICON_LossLayer(FSPL_LAYER_ID, fsplDb, MODEL_ID));
		layers.Insert(new RICON_LossLayer(TERRAIN_LAYER_ID, terrainLossDb, MODEL_ID));
		layers.Insert(new RICON_LossLayer(OBSTACLE_LAYER_ID, obstacleLossDb, MODEL_ID));
		return RICON_EReason.OK;
	}
}
