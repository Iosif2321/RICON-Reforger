//! Детализированный сбор физических наблюдений с мира, многошаговая трассировка преград
//! (застройка, стены, бункеры, лес, вода, техника, рельеф) и логирование луча (Ф-02).
//! Работает поверх замороженных ядер P2 (PathObservation/WaterLayer), P3.1 (ObjectRfProfile),
//! P3.2a/b (MaterialSlab/MaterialProfile) и P4 (VegetationLayer), не изменяя их контракты.

enum RICON_EObstacleSubkind
{
	UNKNOWN = 0,
	TERRAIN_RIDGE = 1,
	WATER_BODY = 2,
	WALL_EXTERIOR = 3,
	WALL_INTERIOR = 4,
	BUNKER_SHELL = 5,
	WINDOW_OPENING = 6,
	TREE_CROWN = 7,
	BUSH_FOLIAGE = 8,
	VEHICLE_HULL = 9,
	METAL_FENCE = 10
}

enum RICON_EThicknessMethod
{
	NONE = 0,
	BACK_TRACE_SLAB = 1,
	BALLISTIC_INFO = 2,
	CHORD_SPAN = 3,
	CATEGORY_FALLBACK = 4,
	COMPONENT_OVERRIDE = 5
}

//! Необязательный компонент-маркер на префабе или сущности мира для точной привязки RF-профиля.
class RICON_EntityRfProfileComponentClass : ScriptComponentClass {}

class RICON_EntityRfProfileComponent : ScriptComponent
{
	[Attribute("", UIWidgets.EditBox, "Явный ID RF-профиля материала (напр. ricon.rf.concrete_bunker)")]
	protected string m_sRfProfileId;

	[Attribute("0", UIWidgets.EditBox, "Переопределение толщины преграды по нормали (м, 0 = авто)")]
	protected float m_fOverrideThicknessM;

	[Attribute("0", UIWidgets.CheckBox, "Классифицировать объект как бункер / ДОТ / капонир")]
	protected bool m_bIsBunker;

	[Attribute("0", UIWidgets.CheckBox, "У преграды есть проёмы (окна/двери/решётки)")]
	protected bool m_bHasOpenings;

	string ReadRfProfileId() { return m_sRfProfileId; }
	float ReadOverrideThicknessM() { return m_fOverrideThicknessM; }
	bool IsBunker() { return m_bIsBunker; }
	bool HasOpenings() { return m_bHasOpenings; }
}

//! Сырой результат одного контакта луча (от движка Enfusion или тестового источника).
class RICON_ObstacleSurfaceSample
{
	bool m_bHasContact;
	float m_fFraction = 1.0;
	vector m_vHitPos;
	vector m_vNormal;
	string m_sEntityKey;
	string m_sClassName;
	string m_sPrefabName;
	string m_sTraceMaterial;
	int m_iColliderIndex = -1;
	int m_iNodeIndex = -1;

	bool m_bHasBallisticInfo;
	float m_fBallisticDensity;
	float m_fBallisticThicknessM;
	float m_fBallisticThicknessMaxM;
	bool m_bIsWaterSurface;

	bool m_bIsTerrainWorldHit;
	bool m_bIsOceanFlagHit;
	bool m_bIsTreeClass;
	bool m_bIsVehicleClass;
	bool m_bIsBuildingClass;

	string m_sExplicitRfProfileId;
	float m_fExplicitThicknessM;
	bool m_bExplicitBunker;
	bool m_bExplicitOpenings;
}

//! Абстрактный источник геометрии и материалов мира для трассировки луча TX -> RX.
class RICON_ObstacleRayTraceSource
{
	bool TraceSegment(vector startPos, vector endPos, int flags, int layerMask, out RICON_ObstacleSurfaceSample outSample)
	{
		outSample = null;
		return false;
	}

	bool TraceBackwardExit(vector probeStartPos, vector entryPos, string expectedEntityKey, int expectedColliderIndex,
		int flags, int layerMask, out vector outExitPos, out vector outExitNormal)
	{
		outExitPos = "0 0 0";
		outExitNormal = "0 0 0";
		return false;
	}

	bool TryGetSurfaceHeight(float x, float z, out float outHeightM)
	{
		outHeightM = 0;
		return false;
	}

	bool TryGetWaterDepth(vector pos, out bool outInWater, out float outDepthM)
	{
		outInWater = false;
		outDepthM = 0;
		return false;
	}
}

//! Нативный адаптер к BaseWorld (TraceMove, SurfaceProps/BallisticInfo, GetSurfaceY, TryGetWaterSurface).
class RICON_BaseWorldObstacleRayTraceSource : RICON_ObstacleRayTraceSource
{
	protected BaseWorld m_World;
	protected ref array<IEntity> m_aExcludedEntities = {};
	protected bool m_bIgnoreCharacters;
	protected bool m_bAllowTerrainHit = true;

	void RICON_BaseWorldObstacleRayTraceSource(BaseWorld world, array<IEntity> excludedEntities = null, bool ignoreCharacters = true)
	{
		m_World = world;
		m_bIgnoreCharacters = ignoreCharacters;
		if (excludedEntities)
		{
			foreach (IEntity entity : excludedEntities)
			{
				if (entity) m_aExcludedEntities.Insert(entity);
			}
		}
	}

	static string SanitizeKey(string raw, string fallback)
	{
		if (raw.IsEmpty()) return fallback;
		string clean;
		int limit = Math.Min(raw.Length(), 64);
		for (int i = 0; i < raw.Length() && clean.Length() < 64; i++)
		{
			int c = raw.ToAscii(i);
			bool ok = (c >= 65 && c <= 90) || (c >= 97 && c <= 122) || (c >= 48 && c <= 57)
				|| c == 95 || c == 46 || c == 58 || c == 45;
			if (ok) clean += raw.Substring(i, 1);
			else clean += "_";
		}
		if (clean.IsEmpty()) return fallback;
		if (clean.Length() > limit) clean = clean.Substring(0, limit);
		return clean;
	}

	protected static string BuildEntityKey(IEntity ent, int colliderIndex)
	{
		if (!ent) return "world.terrain";
		string rawName = ent.GetName();
		if (rawName.IsEmpty()) rawName = ent.ClassName();
		string key = rawName + ":" + colliderIndex.ToString();
		return SanitizeKey(key, "ent_unknown");
	}

	protected static RICON_EntityRfProfileComponent FindProfileComponent(IEntity ent)
	{
		IEntity current = ent;
		int depth = 0;
		while (current && depth < 6)
		{
			RICON_EntityRfProfileComponent comp = RICON_EntityRfProfileComponent.Cast(current.FindComponent(RICON_EntityRfProfileComponent));
			if (comp) return comp;
			current = current.GetParent();
			depth++;
		}
		return null;
	}

	protected static bool IsTerrainEntity(IEntity ent)
	{
		if (!ent) return false;
		if (GenericTerrainEntity.Cast(ent)) return true;
		string cls = ent.ClassName();
		cls.ToLower();
		return cls.Contains("terrain");
	}

	protected bool FilterEntity(notnull IEntity ent, vector start = "0 0 0", vector dir = "0 0 0")
	{
		if (!m_bAllowTerrainHit && IsTerrainEntity(ent)) return false;
		if (!m_bIgnoreCharacters) return true;
		if (ChimeraCharacter.Cast(ent)) return false;
		IEntity parent = ent.GetParent();
		int depth = 0;
		while (parent && depth < 4)
		{
			if (ChimeraCharacter.Cast(parent)) return false;
			parent = parent.GetParent();
			depth++;
		}
		return true;
	}

	override bool TraceSegment(vector startPos, vector endPos, int flags, int layerMask, out RICON_ObstacleSurfaceSample outSample)
	{
		outSample = new RICON_ObstacleSurfaceSample();
		if (!m_World || !RICON_Num.IsFiniteVector(startPos) || !RICON_Num.IsFiniteVector(endPos) || startPos == endPos)
			return false;

		TraceParam trace = new TraceParam();
		trace.Start = startPos;
		trace.End = endPos;
		trace.Flags = flags;
		trace.LayerMask = layerMask;
		if (!m_aExcludedEntities.IsEmpty())
			trace.ExcludeArray = m_aExcludedEntities;

		m_bAllowTerrainHit = (flags & TraceFlags.WORLD) != 0;
		float fraction = m_World.TraceMove(trace, FilterEntity);
		if (!RICON_Num.IsFinite(fraction)) return false;
		fraction = Math.Clamp(fraction, 0.0, 1.0);

		outSample.m_fFraction = fraction;
		outSample.m_bHasContact = fraction < 1.0 || trace.TraceEnt != null;
		if (!outSample.m_bHasContact) return true;

		outSample.m_vHitPos = startPos + (endPos - startPos) * fraction;
		outSample.m_vNormal = trace.TraceNorm;
		outSample.m_iColliderIndex = trace.ColliderIndex;
		outSample.m_iNodeIndex = trace.NodeIndex;
		outSample.m_sTraceMaterial = trace.TraceMaterial;

		GameMaterial mat = trace.SurfaceProps;
		if (mat)
		{
			BallisticInfo bal = mat.GetBallisticInfo();
			if (bal)
			{
				outSample.m_bHasBallisticInfo = true;
				outSample.m_fBallisticDensity = bal.GetDensity();
				outSample.m_fBallisticThicknessM = bal.GetThickness();
				outSample.m_fBallisticThicknessMaxM = bal.GetThicknessMax();
				outSample.m_bIsWaterSurface = bal.IsWaterSurface();
			}
		}

		if (trace.TraceEnt)
		{
			IEntity ent = trace.TraceEnt;
			outSample.m_sClassName = ent.ClassName();
			if (IsTerrainEntity(ent))
			{
				outSample.m_bIsTerrainWorldHit = true;
				outSample.m_sEntityKey = "world.terrain";
			}
			else
			{
				outSample.m_sEntityKey = BuildEntityKey(ent, trace.ColliderIndex);
				EntityPrefabData prefabData = ent.GetPrefabData();
				if (prefabData) outSample.m_sPrefabName = prefabData.GetPrefabName();
				outSample.m_bIsTreeClass = Tree.Cast(ent) != null;
				outSample.m_bIsVehicleClass = Vehicle.Cast(ent) != null;
				outSample.m_bIsBuildingClass = SCR_DestructibleBuildingEntity.Cast(ent) != null;

				RICON_EntityRfProfileComponent rfComp = FindProfileComponent(ent);
				if (rfComp)
				{
					outSample.m_sExplicitRfProfileId = rfComp.ReadRfProfileId();
					outSample.m_fExplicitThicknessM = rfComp.ReadOverrideThicknessM();
					outSample.m_bExplicitBunker = rfComp.IsBunker();
					outSample.m_bExplicitOpenings = rfComp.HasOpenings();
				}
			}
		}
		else
		{
			if (outSample.m_bIsWaterSurface)
			{
				outSample.m_bIsOceanFlagHit = true;
				outSample.m_sEntityKey = "world.water";
			}
			else
			{
				outSample.m_bIsTerrainWorldHit = true;
				outSample.m_sEntityKey = "world.terrain";
			}
		}
		return true;
	}

	override bool TraceBackwardExit(vector probeStartPos, vector entryPos, string expectedEntityKey, int expectedColliderIndex,
		int flags, int layerMask, out vector outExitPos, out vector outExitNormal)
	{
		outExitPos = "0 0 0";
		outExitNormal = "0 0 0";
		if (!m_World || !RICON_Num.IsFiniteVector(probeStartPos) || !RICON_Num.IsFiniteVector(entryPos) || probeStartPos == entryPos)
			return false;

		TraceParam trace = new TraceParam();
		trace.Start = probeStartPos;
		trace.End = entryPos;
		trace.Flags = flags;
		trace.LayerMask = layerMask;
		if (!m_aExcludedEntities.IsEmpty())
			trace.ExcludeArray = m_aExcludedEntities;

		m_bAllowTerrainHit = (flags & TraceFlags.WORLD) != 0;
		float fraction = m_World.TraceMove(trace, FilterEntity);
		if (!RICON_Num.IsFinite(fraction) || fraction >= 1.0 || !trace.TraceEnt)
			return false;

		string hitKey = BuildEntityKey(trace.TraceEnt, trace.ColliderIndex);
		if (hitKey != expectedEntityKey)
		{
			// Если составной объект вернул другой colliderIndex той же сущности — проверяем базовое имя до ':'.
			int idxA = hitKey.IndexOf(":");
			int idxB = expectedEntityKey.IndexOf(":");
			if (idxA <= 0 || idxB <= 0 || hitKey.Substring(0, idxA) != expectedEntityKey.Substring(0, idxB))
				return false;
		}
		outExitPos = probeStartPos + (entryPos - probeStartPos) * fraction;
		outExitNormal = trace.TraceNorm;
		return true;
	}

	override bool TryGetSurfaceHeight(float x, float z, out float outHeightM)
	{
		outHeightM = 0;
		if (!m_World || !RICON_Num.IsFinite(x) || !RICON_Num.IsFinite(z)) return false;
		float h = m_World.GetSurfaceY(x, z);
		if (!RICON_Num.IsFinite(h)) return false;
		outHeightM = h;
		return true;
	}

	override bool TryGetWaterDepth(vector pos, out bool outInWater, out float outDepthM)
	{
		outInWater = false;
		outDepthM = 0;
		if (!m_World || !RICON_Num.IsFiniteVector(pos)) return false;
		vector waterPoint;
		EWaterSurfaceType waterType;
		vector transformWS[4];
		vector obbExtents;
		if (ChimeraWorldUtils.TryGetWaterSurface(m_World, pos, waterPoint, waterType, transformWS, obbExtents))
		{
			if (pos[1] <= waterPoint[1])
			{
				outInWater = true;
				outDepthM = Math.Max(0.0, waterPoint[1] - pos[1]);
			}
		}
		return true;
	}
}

//! Конфигурация трассировщика и широкополосных каталогов RF-материалов.
class RICON_ObstacleRayTraceConfig
{
	float m_fFrequencyMHz = 38.0;
	int m_iEnvironmentRevision = 1;
	RICON_ESlabPolarization m_eSlabPolarization = RICON_ESlabPolarization.TE;
	string m_sVegetationPolarization = "V";
	int m_iMaxRaySteps = 32;
	float m_fMinStepAdvanceM = 0.05;
	float m_fMaxWallProbeThicknessM = 2.5;
	float m_fMaxBunkerProbeThicknessM = 6.0;
	float m_fMaxTreeCrownProbeM = 12.0;
	float m_fForestMergeGapM = 5.0;
	float m_fTerrainProbeStepM = 2.0;
	float m_fWaterProbeStepM = 2.0;
	int m_iTraceFlags = TraceFlags.ENTS | TraceFlags.WORLD | TraceFlags.OCEAN;
	int m_iTraceLayerMask = -1;
	bool m_bLogToConsole = false;
	string m_sRunId = "ray_trace";

	ref RICON_WaterProfile m_WaterProfile;
	ref array<ref RICON_VegetationProfile> m_aVegetationCatalog = {};
	ref map<string, ref RICON_MaterialFitProfile> m_mMaterialCatalog = new map<string, ref RICON_MaterialFitProfile>();

	static RICON_MaterialFitProfile MakeFit(float a, float b, float c, float d, float minMHz, float maxMHz,
		RICON_EMaterialProvenance prov = RICON_EMaterialProvenance.ASSUMED_CONFIG)
	{
		RICON_MaterialFitProfile fit = new RICON_MaterialFitProfile();
		fit.m_fA = a;
		fit.m_fB = b;
		fit.m_fC = c;
		fit.m_fD = d;
		fit.m_fMinMHz = minMHz;
		fit.m_fMaxMHz = maxMHz;
		fit.m_bMaxInclusive = true;
		fit.m_eProvenance = prov;
		return fit;
	}

	static RICON_VegetationProfile MakeDefaultTemperateForest()
	{
		RICON_VegetationProfile p = new RICON_VegetationProfile();
		p.m_sMaterialId = "ricon.rf.vegetation_temperate";
		p.m_bNegligible = false;
		p.m_sClimate = "TEMPERATE";
		p.m_sLeafState = "IN_LEAF";
		p.m_sDensity = "DENSE";
		p.m_sMoisture = "DRY";
		p.m_sGammaProvenance = "ASSUMED_CONFIG";

		RICON_VegetationTable table = new RICON_VegetationTable();
		table.m_sPolarization = "ANY";
		array<float> freqs = {20.0, 50.0, 105.9, 466.475, 949.0, 2400.0, 5800.0, 30000.0};
		array<float> gammas = {0.015, 0.025, 0.04, 0.12, 0.17, 0.36, 0.65, 1.8};
		for (int i = 0; i < freqs.Count(); i++)
		{
			RICON_VegetationPoint pt = new RICON_VegetationPoint();
			pt.m_fFrequencyMHz = freqs[i];
			pt.m_fGamma = gammas[i];
			table.m_aPoints.Insert(pt);
		}
		p.m_aTables.Insert(table);

		p.m_Am = new RICON_VegetationAm();
		p.m_Am.m_fA1 = 1.37;
		p.m_Am.m_fAlpha = 0.42;
		p.m_Am.m_fMinMHz = 20.0;
		p.m_Am.m_fMaxMHz = 30000.0;
		p.m_Am.m_sProvenance = "ASSUMED_CONFIG";
		return p;
	}

	static RICON_ObstacleRayTraceConfig CreateDefault(float frequencyMHz = 38.0, string runId = "ray_trace")
	{
		RICON_ObstacleRayTraceConfig cfg = new RICON_ObstacleRayTraceConfig();
		cfg.m_fFrequencyMHz = frequencyMHz;
		cfg.m_sRunId = runId;

		cfg.m_WaterProfile = new RICON_WaterProfile();
		cfg.m_WaterProfile.m_fTempC = 15.0;
		cfg.m_WaterProfile.m_fSalinityPpt = 0.5;

		cfg.m_aVegetationCatalog.Insert(MakeDefaultTemperateForest());

		// Широкополосные профили на базе ITU-R P.2040-4 Table 3 (1 МГц .. 100 ГГц).
		// Ниже нижней границы P.2040 (1 ГГц) для бетона/кирпича/металла помечены как ASSUMED_CONFIG.
		cfg.m_mMaterialCatalog.Set("ricon.rf.air", MakeFit(1.0, 0.0, 0.0, 0.0, 1.0, 100000.0, RICON_EMaterialProvenance.SOURCE_DOMAIN));
		cfg.m_mMaterialCatalog.Set("ricon.rf.concrete", MakeFit(5.24, 0.0, 0.0462, 0.7822, 1.0, 100000.0));
		cfg.m_mMaterialCatalog.Set("ricon.rf.concrete_bunker", MakeFit(6.50, 0.0, 0.0850, 0.7500, 1.0, 100000.0));
		cfg.m_mMaterialCatalog.Set("ricon.rf.brick", MakeFit(3.91, 0.0, 0.0238, 0.16, 1.0, 40000.0));
		cfg.m_mMaterialCatalog.Set("ricon.rf.plasterboard", MakeFit(2.73, 0.0, 0.0085, 0.9395, 1.0, 100000.0));
		cfg.m_mMaterialCatalog.Set("ricon.rf.wood", MakeFit(1.99, 0.0, 0.0047, 1.0718, 1.0, 100000.0, RICON_EMaterialProvenance.SOURCE_DOMAIN));
		cfg.m_mMaterialCatalog.Set("ricon.rf.glass", MakeFit(6.31, 0.0, 0.0036, 1.3394, 1.0, 100000.0));
		cfg.m_mMaterialCatalog.Set("ricon.rf.metal_plate", MakeFit(1.0, 0.0, 10000000.0, 0.0, 1.0, 100000.0));
		cfg.m_mMaterialCatalog.Set("ricon.rf.metal_grid", MakeFit(1.50, 0.0, 0.50, 0.25, 1.0, 100000.0));
		cfg.m_mMaterialCatalog.Set("ricon.rf.soil_dry", MakeFit(3.0, 0.0, 0.00015, 2.52, 1.0, 100000.0));
		cfg.m_mMaterialCatalog.Set("ricon.rf.soil_medium", MakeFit(15.0, -0.1, 0.035, 1.63, 1.0, 100000.0));
		cfg.m_mMaterialCatalog.Set("ricon.rf.soil_wet", MakeFit(30.0, -0.4, 0.15, 1.3, 1.0, 100000.0));
		return cfg;
	}
}

//! Подробная запись об одном преграждающем объекте/сегменте вдоль трассы луча.
class RICON_ObstacleRayHitRecord
{
	int m_iStepIndex;
	RICON_EPathFamily m_eFamily;
	RICON_EObstacleSubkind m_eSubkind;
	RICON_EPathKnowledge m_eKnowledge;
	float m_fEntryDistanceM;
	float m_fExitDistanceM;
	float m_fChordLengthM;
	float m_fNormalThicknessM;
	float m_fCosIncidence;
	RICON_EThicknessMethod m_eThicknessMethod;
	vector m_vEntryPoint;
	vector m_vExitPoint;
	vector m_vEntryNormal;
	string m_sEntityKey;
	string m_sClassName;
	string m_sPrefabName;
	string m_sTraceMaterial;
	float m_fBallisticDensity;
	float m_fBallisticThicknessM;
	bool m_bIsBunker;
	bool m_bHasOpenings;
	string m_sRfMaterialId;
	float m_fEpsilonReal;
	float m_fConductivitySm;
	float m_fLossDb;
	string m_sLossStatus;
}

//! Полный отчёт трассировки луча и расчёта потерь Ф-02.
class RICON_ObstacleRayTraceResult
{
	string m_sCode = "INVALID_INPUT";
	string m_sRunId;
	vector m_vTxPos;
	vector m_vRxPos;
	float m_fTotalDistanceM;
	float m_fFrequencyMHz;
	int m_iStepsUsed;
	bool m_bReachedRx;

	int m_iStructureCount;
	int m_iBunkerCount;
	int m_iVegetationCount;
	int m_iWaterCount;
	int m_iVehicleCount;
	int m_iTerrainRidgeCount;

	float m_fStructureLossDb;
	float m_fBunkerLossDb;
	float m_fVehicleLossDb;
	float m_fTerrainRidgeLossDb;
	float m_fVegetationLossDb;
	float m_fWaterLossDb;
	float m_fTotalObstacleLossDb;

	ref array<ref RICON_ObstacleRayHitRecord> m_aHits = {};
	ref RICON_PathObservation m_PathObservation;
	ref array<string> m_aTraceLog = {};
}

class RICON_WorldObstacleRayTracer
{
	protected static bool ContainsCI(string haystack, string needle)
	{
		if (haystack.IsEmpty() || needle.IsEmpty()) return false;
		string h = haystack;
		string n = needle;
		h.ToLower();
		n.ToLower();
		return h.Contains(n);
	}

	protected static bool AnyMatchCI(string a, string b, string c, string k1, string k2 = "", string k3 = "", string k4 = "")
	{
		if (ContainsCI(a, k1) || ContainsCI(b, k1) || ContainsCI(c, k1)) return true;
		if (!k2.IsEmpty() && (ContainsCI(a, k2) || ContainsCI(b, k2) || ContainsCI(c, k2))) return true;
		if (!k3.IsEmpty() && (ContainsCI(a, k3) || ContainsCI(b, k3) || ContainsCI(c, k3))) return true;
		if (!k4.IsEmpty() && (ContainsCI(a, k4) || ContainsCI(b, k4) || ContainsCI(c, k4))) return true;
		return false;
	}

	//! Нормативная длина пути (совпадает с RICON_PathObservationModel.Length в binary32).
	static bool ComputeRayLength(vector txPos, vector rxPos, out float lengthM)
	{
		lengthM = 0;
		if (!RICON_Num.IsFiniteVector(txPos) || !RICON_Num.IsFiniteVector(rxPos)) return false;
		float dx = rxPos[0] - txPos[0];
		float dy = rxPos[1] - txPos[1];
		float dz = rxPos[2] - txPos[2];
		if (!RICON_Num.IsFinite(dx) || !RICON_Num.IsFinite(dy) || !RICON_Num.IsFinite(dz)) return false;
		float scale = Math.Max(Math.AbsFloat(dx), Math.Max(Math.AbsFloat(dy), Math.AbsFloat(dz)));
		if (scale <= 0) return false;
		float sx = dx / scale;
		float sy = dy / scale;
		float sz = dz / scale;
		float q = (sx * sx + sy * sy) + sz * sz;
		lengthM = scale * Math.Sqrt(q);
		return RICON_Num.IsFinite(lengthM) && lengthM > 0;
	}

	protected static string ResolveProfileViaP31(RICON_ObstacleSurfaceSample sample, RICON_ObstacleRayTraceConfig cfg,
		out RICON_EPathKnowledge outKnowledge)
	{
		outKnowledge = RICON_EPathKnowledge.UNKNOWN;
		if (!sample || !cfg || !cfg.m_mMaterialCatalog) return "";
		if (!sample.m_sExplicitRfProfileId.IsEmpty() && cfg.m_mMaterialCatalog.Contains(sample.m_sExplicitRfProfileId))
		{
			RICON_ObjectProfileInput p31 = new RICON_ObjectProfileInput();
			p31.m_Object = new RICON_ObjectProfileQuery();
			p31.m_Object.m_sComponentProfileId = sample.m_sExplicitRfProfileId;
			p31.m_aProfiles = {};
			for (int i = 0; i < cfg.m_mMaterialCatalog.Count(); i++)
				p31.m_aProfiles.Insert(cfg.m_mMaterialCatalog.GetKey(i));
			p31.m_aPrefabParents = {};
			p31.m_aClassParents = {};
			p31.m_aPrefabRules = {};
			p31.m_aClassRules = {};
			RICON_ObjectProfileResult res = RICON_ObjectRfProfileResolver.Resolve(p31);
			if (res && res.m_eCode == RICON_EObjectProfileCode.RESOLVED)
			{
				outKnowledge = res.m_eKnowledge;
				return res.m_sMaterialId;
			}
		}
		return "";
	}

	protected static void ClassifySample(RICON_ObstacleSurfaceSample sample, RICON_ObstacleRayTraceConfig cfg,
		RICON_ObstacleRayHitRecord rec)
	{
		string prefab = sample.m_sPrefabName;
		string cls = sample.m_sClassName;
		string mat = sample.m_sTraceMaterial;

		rec.m_bIsBunker = sample.m_bExplicitBunker || AnyMatchCI(prefab, cls, mat, "bunker", "pillbox", "dot_", "fortif");
		rec.m_bHasOpenings = sample.m_bExplicitOpenings;

		// 1. Вода (OCEAN flag или BallisticInfo.IsWaterSurface)
		if (sample.m_bIsOceanFlagHit || sample.m_bIsWaterSurface || AnyMatchCI(prefab, cls, mat, "water", "ocean", "river"))
		{
			rec.m_eFamily = RICON_EPathFamily.WATER;
			rec.m_eSubkind = RICON_EObstacleSubkind.WATER_BODY;
			rec.m_sRfMaterialId = "ricon.rf.water_surface";
			rec.m_eKnowledge = RICON_EPathKnowledge.RULE;
			return;
		}

		// 2. Рельеф мира (земля/скалы без сущности или нативный GenericTerrainEntity)
		if (sample.m_bIsTerrainWorldHit || AnyMatchCI(cls, "", "", "genericterrain", "terrainentity")
			|| AnyMatchCI(mat, "", "", "terrains/common/surfaces/", "terrains/"))
		{
			rec.m_eFamily = RICON_EPathFamily.TERRAIN;
			rec.m_eSubkind = RICON_EObstacleSubkind.TERRAIN_RIDGE;
			if (AnyMatchCI(mat, "", "", "sand", "dry", "rock", "stone"))
				rec.m_sRfMaterialId = "ricon.rf.soil_dry";
			else if (AnyMatchCI(mat, "", "", "mud", "marsh", "wet", "swamp"))
				rec.m_sRfMaterialId = "ricon.rf.soil_wet";
			else
				rec.m_sRfMaterialId = "ricon.rf.soil_medium";
			rec.m_eKnowledge = RICON_EPathKnowledge.RULE;
			return;
		}

		// 3. Растительность (деревья, кусты, лес)
		if (sample.m_bIsTreeClass || AnyMatchCI(prefab, cls, mat, "tree", "forest", "pine", "spruce")
			|| AnyMatchCI(prefab, cls, mat, "birch", "bush", "foliage", "shrub"))
		{
			rec.m_eFamily = RICON_EPathFamily.VEGETATION;
			if (AnyMatchCI(prefab, cls, mat, "bush", "shrub", "hedge"))
				rec.m_eSubkind = RICON_EObstacleSubkind.BUSH_FOLIAGE;
			else
				rec.m_eSubkind = RICON_EObstacleSubkind.TREE_CROWN;
			rec.m_sRfMaterialId = "ricon.rf.vegetation_temperate";
			rec.m_eKnowledge = RICON_EPathKnowledge.RULE;
			return;
		}

		// 4. Техника (бронетехника, грузовики)
		if (sample.m_bIsVehicleClass || AnyMatchCI(prefab, cls, mat, "vehicle", "btr", "bmp", "ural")
			|| AnyMatchCI(prefab, cls, mat, "uaz", "humvee", "hmmwv", "tank"))
		{
			rec.m_eFamily = RICON_EPathFamily.VEHICLE;
			rec.m_eSubkind = RICON_EObstacleSubkind.VEHICLE_HULL;
			rec.m_sRfMaterialId = "ricon.rf.metal_plate";
			rec.m_eKnowledge = RICON_EPathKnowledge.RULE;
			return;
		}

		// 5. Явное назначение RF-профиля через P3.1
		RICON_EPathKnowledge p31Knowledge;
		string explicitId = ResolveProfileViaP31(sample, cfg, p31Knowledge);
		if (!explicitId.IsEmpty())
		{
			rec.m_eFamily = RICON_EPathFamily.STRUCTURE;
			rec.m_eKnowledge = p31Knowledge;
			rec.m_sRfMaterialId = explicitId;
			if (rec.m_bIsBunker || explicitId == "ricon.rf.concrete_bunker")
			{
				rec.m_bIsBunker = true;
				rec.m_eSubkind = RICON_EObstacleSubkind.BUNKER_SHELL;
			}
			else if (explicitId == "ricon.rf.glass")
			{
				rec.m_eSubkind = RICON_EObstacleSubkind.WINDOW_OPENING;
				rec.m_bHasOpenings = true;
			}
			else if (explicitId == "ricon.rf.metal_grid")
				rec.m_eSubkind = RICON_EObstacleSubkind.METAL_FENCE;
			else
				rec.m_eSubkind = RICON_EObstacleSubkind.WALL_EXTERIOR;
			return;
		}

		// 6. Застройка, бункеры, заборы, стёкла, перегородки
		rec.m_eFamily = RICON_EPathFamily.STRUCTURE;
		rec.m_eKnowledge = RICON_EPathKnowledge.RULE;

		if (rec.m_bIsBunker)
		{
			rec.m_eSubkind = RICON_EObstacleSubkind.BUNKER_SHELL;
			if (AnyMatchCI(prefab, cls, mat, "earth", "sandbag", "soil", "trench"))
				rec.m_sRfMaterialId = "ricon.rf.soil_wet";
			else
				rec.m_sRfMaterialId = "ricon.rf.concrete_bunker";
			return;
		}

		if (AnyMatchCI(prefab, cls, mat, "glass", "window", "pane"))
		{
			rec.m_eSubkind = RICON_EObstacleSubkind.WINDOW_OPENING;
			rec.m_sRfMaterialId = "ricon.rf.glass";
			rec.m_bHasOpenings = true;
			return;
		}

		if (AnyMatchCI(prefab, cls, mat, "fence", "mesh", "grid", "wire")
			|| (sample.m_bHasBallisticInfo && sample.m_fBallisticDensity > 0 && sample.m_fBallisticDensity <= 0.05))
		{
			rec.m_eSubkind = RICON_EObstacleSubkind.METAL_FENCE;
			rec.m_sRfMaterialId = "ricon.rf.metal_grid";
			rec.m_bHasOpenings = true;
			return;
		}

		if (AnyMatchCI(prefab, cls, mat, "plaster", "drywall", "gypsum", "partition"))
		{
			rec.m_eSubkind = RICON_EObstacleSubkind.WALL_INTERIOR;
			rec.m_sRfMaterialId = "ricon.rf.plasterboard";
			return;
		}

		if (AnyMatchCI(prefab, cls, mat, "brick", "masonry"))
		{
			rec.m_eSubkind = RICON_EObstacleSubkind.WALL_EXTERIOR;
			rec.m_sRfMaterialId = "ricon.rf.brick";
			return;
		}

		if (AnyMatchCI(prefab, cls, mat, "wood", "plank", "timber", "log"))
		{
			rec.m_eSubkind = RICON_EObstacleSubkind.WALL_EXTERIOR;
			rec.m_sRfMaterialId = "ricon.rf.wood";
			return;
		}

		if (AnyMatchCI(prefab, cls, mat, "metal", "steel", "iron", "container")
			|| (sample.m_bHasBallisticInfo && sample.m_fBallisticDensity >= 4.0))
		{
			rec.m_eSubkind = RICON_EObstacleSubkind.WALL_EXTERIOR;
			rec.m_sRfMaterialId = "ricon.rf.metal_plate";
			return;
		}

		if (AnyMatchCI(prefab, cls, mat, "sandbag", "earth", "dirt", "soil"))
		{
			rec.m_eSubkind = RICON_EObstacleSubkind.WALL_EXTERIOR;
			rec.m_sRfMaterialId = "ricon.rf.soil_medium";
			return;
		}

		// Подсказка по плотности BallisticInfo
		if (sample.m_bHasBallisticInfo && sample.m_fBallisticDensity > 0)
		{
			rec.m_eKnowledge = RICON_EPathKnowledge.RULE;
			if (sample.m_fBallisticDensity < 1.1)
			{
				rec.m_eSubkind = RICON_EObstacleSubkind.WALL_EXTERIOR;
				rec.m_sRfMaterialId = "ricon.rf.wood";
				return;
			}
			if (sample.m_fBallisticDensity < 1.95)
			{
				rec.m_eSubkind = RICON_EObstacleSubkind.WALL_EXTERIOR;
				rec.m_sRfMaterialId = "ricon.rf.brick";
				return;
			}
			rec.m_eSubkind = RICON_EObstacleSubkind.WALL_EXTERIOR;
			rec.m_sRfMaterialId = "ricon.rf.concrete";
			return;
		}

		// Консервативный fallback для неопознанной постройки
		rec.m_eSubkind = RICON_EObstacleSubkind.WALL_EXTERIOR;
		rec.m_sRfMaterialId = "ricon.rf.concrete";
	}

	protected static float FallbackNormalThicknessM(RICON_ObstacleRayHitRecord rec)
	{
		if (rec.m_eSubkind == RICON_EObstacleSubkind.BUNKER_SHELL) return 0.60;
		if (rec.m_eSubkind == RICON_EObstacleSubkind.WINDOW_OPENING) return 0.008;
		if (rec.m_eSubkind == RICON_EObstacleSubkind.METAL_FENCE) return 0.003;
		if (rec.m_eSubkind == RICON_EObstacleSubkind.WALL_INTERIOR) return 0.12;
		if (rec.m_eSubkind == RICON_EObstacleSubkind.VEHICLE_HULL) return 0.015;
		if (rec.m_eSubkind == RICON_EObstacleSubkind.TREE_CROWN) return 4.0;
		if (rec.m_eSubkind == RICON_EObstacleSubkind.BUSH_FOLIAGE) return 1.5;
		if (rec.m_sRfMaterialId == "ricon.rf.wood") return 0.10;
		if (rec.m_sRfMaterialId == "ricon.rf.brick") return 0.25;
		return 0.25;
	}

	protected static float ComputeCosIncidence(vector rayDir, vector normal)
	{
		float len = normal.Length();
		if (!RICON_Num.IsFinite(len) || len <= 0.0001) return 1.0;
		vector n = normal / len;
		float dot = Math.AbsFloat(vector.Dot(rayDir, n));
		return Math.Clamp(dot, 0.05, 1.0);
	}

	protected static void ResolveExitAndThickness(vector txPos, vector rayDir, float totalLengthM, float entryDistM,
		RICON_ObstacleSurfaceSample sample, RICON_ObstacleRayTraceSource source, RICON_ObstacleRayTraceConfig cfg,
		RICON_ObstacleRayHitRecord rec)
	{
		rec.m_fEntryDistanceM = entryDistM;
		rec.m_vEntryPoint = txPos + rayDir * entryDistM;
		rec.m_vEntryNormal = sample.m_vNormal;
		rec.m_fCosIncidence = ComputeCosIncidence(rayDir, sample.m_vNormal);

		if (sample.m_fExplicitThicknessM > 0)
		{
			float chordExp = sample.m_fExplicitThicknessM / rec.m_fCosIncidence;
			rec.m_fNormalThicknessM = sample.m_fExplicitThicknessM;
			rec.m_fChordLengthM = Math.Min(chordExp, Math.Max(0.001, totalLengthM - entryDistM));
			rec.m_fExitDistanceM = Math.Min(totalLengthM, entryDistM + rec.m_fChordLengthM);
			rec.m_vExitPoint = txPos + rayDir * rec.m_fExitDistanceM;
			rec.m_eThicknessMethod = RICON_EThicknessMethod.COMPONENT_OVERRIDE;
			return;
		}

		// Рельеф: пошаговый выход луча из-под поверхности земли
		if (rec.m_eFamily == RICON_EPathFamily.TERRAIN)
		{
			float stepM = Math.Max(0.25, cfg.m_fTerrainProbeStepM);
			float d = entryDistM + stepM;
			float exitD = Math.Min(totalLengthM, entryDistM + stepM);
			while (d <= totalLengthM)
			{
				vector p = txPos + rayDir * d;
				float surfY;
				if (!source.TryGetSurfaceHeight(p[0], p[2], surfY) || p[1] >= surfY)
				{
					exitD = d;
					break;
				}
				exitD = d;
				d += stepM;
			}
			rec.m_fExitDistanceM = Math.Min(totalLengthM, Math.Max(entryDistM + 0.05, exitD));
			rec.m_fChordLengthM = rec.m_fExitDistanceM - entryDistM;
			rec.m_fNormalThicknessM = Math.Max(0.05, rec.m_fChordLengthM * rec.m_fCosIncidence);
			rec.m_vExitPoint = txPos + rayDir * rec.m_fExitDistanceM;
			rec.m_eThicknessMethod = RICON_EThicknessMethod.CHORD_SPAN;
			return;
		}

		// Вода: пошаговое измерение отрезка в воде
		if (rec.m_eFamily == RICON_EPathFamily.WATER)
		{
			float wStep = Math.Max(0.5, cfg.m_fWaterProbeStepM);
			float wd = entryDistM + wStep;
			float wExit = Math.Min(totalLengthM, entryDistM + wStep);
			while (wd <= totalLengthM)
			{
				vector wp = txPos + rayDir * wd;
				bool inWater;
				float depthM;
				if (!source.TryGetWaterDepth(wp, inWater, depthM) || !inWater)
				{
					wExit = wd;
					break;
				}
				wExit = wd;
				wd += wStep;
			}
			rec.m_fExitDistanceM = Math.Min(totalLengthM, Math.Max(entryDistM + 0.1, wExit));
			rec.m_fChordLengthM = rec.m_fExitDistanceM - entryDistM;
			rec.m_fNormalThicknessM = rec.m_fChordLengthM;
			rec.m_vExitPoint = txPos + rayDir * rec.m_fExitDistanceM;
			rec.m_eThicknessMethod = RICON_EThicknessMethod.CHORD_SPAN;
			return;
		}

		// Зондирование встречным лучом для определения истинной толщины стены/бункера/кроны/корпуса
		float maxProbeM = cfg.m_fMaxWallProbeThicknessM;
		if (rec.m_bIsBunker) maxProbeM = cfg.m_fMaxBunkerProbeThicknessM;
		else if (rec.m_eFamily == RICON_EPathFamily.VEGETATION) maxProbeM = cfg.m_fMaxTreeCrownProbeM;

		float probeDistM = Math.Min(totalLengthM, entryDistM + maxProbeM);
		if (probeDistM > entryDistM + 0.002)
		{
			vector probeStart = txPos + rayDir * probeDistM;
			vector exitPos, exitNorm;
			if (source.TraceBackwardExit(probeStart, rec.m_vEntryPoint, sample.m_sEntityKey, sample.m_iColliderIndex,
				cfg.m_iTraceFlags, cfg.m_iTraceLayerMask, exitPos, exitNorm))
			{
				float sOut = vector.Dot(exitPos - txPos, rayDir);
				if (RICON_Num.IsFinite(sOut) && sOut > entryDistM + 0.001 && sOut <= probeDistM + 0.01)
				{
					rec.m_fExitDistanceM = Math.Min(totalLengthM, sOut);
					rec.m_fChordLengthM = rec.m_fExitDistanceM - entryDistM;
					rec.m_fNormalThicknessM = Math.Max(0.001, rec.m_fChordLengthM * rec.m_fCosIncidence);
					rec.m_vExitPoint = exitPos;
					rec.m_eThicknessMethod = RICON_EThicknessMethod.BACK_TRACE_SLAB;
					return;
				}
			}
		}

		// Резерв через BallisticInfo.GetThickness() (до разумного физического предела)
		if (sample.m_bHasBallisticInfo && sample.m_fBallisticThicknessM > 0.0005 && sample.m_fBallisticThicknessM <= 2.0)
		{
			rec.m_fNormalThicknessM = sample.m_fBallisticThicknessM;
			float balChord = rec.m_fNormalThicknessM / rec.m_fCosIncidence;
			rec.m_fChordLengthM = Math.Min(balChord, Math.Max(0.001, totalLengthM - entryDistM));
			rec.m_fExitDistanceM = Math.Min(totalLengthM, entryDistM + rec.m_fChordLengthM);
			rec.m_vExitPoint = txPos + rayDir * rec.m_fExitDistanceM;
			rec.m_eThicknessMethod = RICON_EThicknessMethod.BALLISTIC_INFO;
			return;
		}

		// Категорийный fallback
		rec.m_fNormalThicknessM = FallbackNormalThicknessM(rec);
		float fbChord = rec.m_fNormalThicknessM / rec.m_fCosIncidence;
		rec.m_fChordLengthM = Math.Min(fbChord, Math.Max(0.001, totalLengthM - entryDistM));
		rec.m_fExitDistanceM = Math.Min(totalLengthM, entryDistM + rec.m_fChordLengthM);
		rec.m_vExitPoint = txPos + rayDir * rec.m_fExitDistanceM;
		rec.m_eThicknessMethod = RICON_EThicknessMethod.CATEGORY_FALLBACK;
	}

	protected static RICON_MaterialSlabResult EvaluateSlabLossWithThickness(RICON_MaterialProfile matProfile,
		float freqMHz, float thicknessM, float cosIncidence, RICON_ESlabPolarization pol, out bool extrapolated)
	{
		extrapolated = false;
		RICON_MaterialSlabInput sIn = new RICON_MaterialSlabInput();
		sIn.m_fFrequencyMHz = freqMHz;
		sIn.m_fThicknessM = thicknessM;
		sIn.m_fCosIncidence = cosIncidence;
		sIn.m_ePolarization = pol;
		sIn.m_Material = matProfile;
		RICON_MaterialSlabResult res = RICON_MaterialSlabKernel.Evaluate(sIn);
		if (res.m_eCode == RICON_EMaterialSlabCode.OK) return res;

		// Для толстых барьеров на СВЧ (fMHz * dM > 500) линейно экстраполируем из режима скин-затухания.
		if (res.m_eCode == RICON_EMaterialSlabCode.NUMERIC_DOMAIN_LIMIT && freqMHz * thicknessM > RICON_MaterialSlabKernel.MAX_FREQUENCY_THICKNESS)
		{
			float d2 = 490.0 / freqMHz;
			float d1 = 440.0 / freqMHz;
			if (d1 > 0 && d2 > d1)
			{
				sIn.m_fThicknessM = d1;
				RICON_MaterialSlabResult r1 = RICON_MaterialSlabKernel.Evaluate(sIn);
				sIn.m_fThicknessM = d2;
				RICON_MaterialSlabResult r2 = RICON_MaterialSlabKernel.Evaluate(sIn);
				if (r1.m_eCode == RICON_EMaterialSlabCode.OK && r2.m_eCode == RICON_EMaterialSlabCode.OK)
				{
					float slope = Math.Max(0.0, (r2.m_fLossDb - r1.m_fLossDb) / (d2 - d1));
					RICON_MaterialSlabResult extra = new RICON_MaterialSlabResult();
					extra.m_eCode = RICON_EMaterialSlabCode.OK;
					extra.m_fLossDb = Math.Max(r2.m_fLossDb, r2.m_fLossDb + slope * (thicknessM - d2));
					extra.m_eProvenance = r2.m_eProvenance;
					extrapolated = true;
					return extra;
				}
			}
		}
		return res;
	}

	protected static void EvaluateSlabHit(RICON_ObstacleRayHitRecord rec, RICON_ObstacleRayTraceConfig cfg)
	{
		RICON_MaterialFitProfile fit = cfg.m_mMaterialCatalog.Get(rec.m_sRfMaterialId);
		if (!fit)
		{
			rec.m_sLossStatus = "MISSING_MATERIAL_FIT";
			return;
		}
		RICON_MaterialProfileInput pIn = new RICON_MaterialProfileInput();
		pIn.m_fFrequencyMHz = cfg.m_fFrequencyMHz;
		pIn.m_Profile = fit;
		RICON_MaterialProfileResult pRes = RICON_MaterialProfileKernel.Evaluate(pIn);
		if (!pRes || pRes.m_eCode != RICON_EMaterialProfileCode.OK || !pRes.m_Material)
		{
			rec.m_sLossStatus = "PROFILE_" + typename.EnumToString(RICON_EMaterialProfileCode, pRes.m_eCode);
			return;
		}
		rec.m_fEpsilonReal = pRes.m_Material.m_fEpsilonReal;
		rec.m_fConductivitySm = pRes.m_Material.m_fConductivitySm;

		bool extrapolated;
		RICON_MaterialSlabResult sRes = EvaluateSlabLossWithThickness(pRes.m_Material, cfg.m_fFrequencyMHz,
			rec.m_fNormalThicknessM, rec.m_fCosIncidence, cfg.m_eSlabPolarization, extrapolated);
		if (!sRes || sRes.m_eCode != RICON_EMaterialSlabCode.OK)
		{
			rec.m_sLossStatus = "SLAB_" + typename.EnumToString(RICON_EMaterialSlabCode, sRes.m_eCode);
			return;
		}

		float wallLossDb = sRes.m_fLossDb;
		if (rec.m_bHasOpenings && rec.m_eSubkind != RICON_EObstacleSubkind.WINDOW_OPENING
			&& rec.m_eSubkind != RICON_EObstacleSubkind.METAL_FENCE)
		{
			// Проёмы/окна (~25% площади по мощности через стекло) ограничивают максимальное экранирование стены.
			RICON_MaterialFitProfile glassFit = cfg.m_mMaterialCatalog.Get("ricon.rf.glass");
			float openingLossDb = 2.0;
			if (glassFit)
			{
				RICON_MaterialProfileInput gIn = new RICON_MaterialProfileInput();
				gIn.m_fFrequencyMHz = cfg.m_fFrequencyMHz;
				gIn.m_Profile = glassFit;
				RICON_MaterialProfileResult gRes = RICON_MaterialProfileKernel.Evaluate(gIn);
				if (gRes && gRes.m_eCode == RICON_EMaterialProfileCode.OK && gRes.m_Material)
				{
					bool gExt;
					RICON_MaterialSlabResult gSlab = EvaluateSlabLossWithThickness(gRes.m_Material, cfg.m_fFrequencyMHz,
						0.008, rec.m_fCosIncidence, cfg.m_eSlabPolarization, gExt);
					if (gSlab && gSlab.m_eCode == RICON_EMaterialSlabCode.OK)
						openingLossDb = gSlab.m_fLossDb;
				}
			}
			float tWall = Math.Pow(10.0, -wallLossDb / 10.0);
			float tOpen = Math.Pow(10.0, -openingLossDb / 10.0);
			float tEff = Math.Clamp(0.75 * tWall + 0.25 * tOpen, 0.000001, 1.0);
			rec.m_fLossDb = Math.Max(0.0, -10.0 * Math.Log10(tEff));
			rec.m_sLossStatus = "OK_WITH_OPENINGS";
			return;
		}

		rec.m_fLossDb = wallLossDb;
		if (extrapolated) rec.m_sLossStatus = "OK_EXTRAPOLATED_THICK_SLAB";
		else rec.m_sLossStatus = "OK";
	}

	protected static void InsertSortedSegment(array<ref RICON_PathSegment> segments, RICON_PathSegment seg)
	{
		int insertAt = segments.Count();
		for (int i = 0; i < segments.Count(); i++)
		{
			RICON_PathSegment cur = segments[i];
			bool comesBefore = seg.m_fStartM < cur.m_fStartM;
			if (seg.m_fStartM == cur.m_fStartM)
			{
				if (seg.m_eFamily < cur.m_eFamily) comesBefore = true;
				else if (seg.m_eFamily == cur.m_eFamily && seg.m_sEntityKey.Compare(cur.m_sEntityKey, true) < 0)
					comesBefore = true;
			}
			if (comesBefore)
			{
				insertAt = i;
				break;
			}
		}
		segments.InsertAt(seg, insertAt);
	}

	protected static void BuildPathObservation(RICON_ObstacleRayTraceResult res, RICON_ObstacleRayTraceSource source,
		RICON_ObstacleRayTraceConfig cfg)
	{
		RICON_PathObservation obs = new RICON_PathObservation();
		obs.m_fFrequencyMHz = cfg.m_fFrequencyMHz;
		obs.m_iEnvironmentRevision = cfg.m_iEnvironmentRevision;

		obs.m_Tx = new RICON_PathEndpoint();
		obs.m_Tx.m_vPosition = res.m_vTxPos;
		bool txInWater;
		float txDepthM;
		if (source.TryGetWaterDepth(res.m_vTxPos, txInWater, txDepthM) && txInWater)
		{
			obs.m_Tx.m_eMedium = RICON_EPathMedium.WATER;
			obs.m_Tx.m_fDepthM = txDepthM;
		}
		else
		{
			obs.m_Tx.m_eMedium = RICON_EPathMedium.AIR;
			obs.m_Tx.m_fDepthM = 0;
		}

		obs.m_Rx = new RICON_PathEndpoint();
		obs.m_Rx.m_vPosition = res.m_vRxPos;
		bool rxInWater;
		float rxDepthM;
		if (source.TryGetWaterDepth(res.m_vRxPos, rxInWater, rxDepthM) && rxInWater)
		{
			obs.m_Rx.m_eMedium = RICON_EPathMedium.WATER;
			obs.m_Rx.m_fDepthM = rxDepthM;
		}
		else
		{
			obs.m_Rx.m_eMedium = RICON_EPathMedium.AIR;
			obs.m_Rx.m_fDepthM = 0;
		}

		for (int f = 0; f < 5; f++) obs.m_aCoverage.Insert(RICON_EPathCoverage.COMPLETE);

		// Склейка близких лесных сегментов в непрерывные лесные массивы
		array<ref RICON_ObstacleRayHitRecord> vegMerged = {};
		foreach (RICON_ObstacleRayHitRecord hit : res.m_aHits)
		{
			if (hit.m_eFamily != RICON_EPathFamily.VEGETATION) continue;
			int cnt = vegMerged.Count();
			if (cnt > 0 && hit.m_fEntryDistanceM - vegMerged[cnt - 1].m_fExitDistanceM <= cfg.m_fForestMergeGapM)
			{
				vegMerged[cnt - 1].m_fExitDistanceM = Math.Max(vegMerged[cnt - 1].m_fExitDistanceM, hit.m_fExitDistanceM);
				vegMerged[cnt - 1].m_fChordLengthM = vegMerged[cnt - 1].m_fExitDistanceM - vegMerged[cnt - 1].m_fEntryDistanceM;
				continue;
			}
			RICON_ObstacleRayHitRecord copy = new RICON_ObstacleRayHitRecord();
			copy.m_iStepIndex = hit.m_iStepIndex;
			copy.m_eFamily = hit.m_eFamily;
			copy.m_eKnowledge = hit.m_eKnowledge;
			copy.m_fEntryDistanceM = hit.m_fEntryDistanceM;
			copy.m_fExitDistanceM = hit.m_fExitDistanceM;
			copy.m_fChordLengthM = hit.m_fChordLengthM;
			copy.m_sRfMaterialId = hit.m_sRfMaterialId;
			copy.m_sEntityKey = "veg_patch_" + cnt.ToString();
			vegMerged.Insert(copy);
		}

		foreach (RICON_ObstacleRayHitRecord vSeg : vegMerged)
		{
			if (vSeg.m_fExitDistanceM <= vSeg.m_fEntryDistanceM) continue;
			RICON_PathSegment segV = new RICON_PathSegment();
			segV.m_eFamily = RICON_EPathFamily.VEGETATION;
			segV.m_fStartM = Math.Clamp(vSeg.m_fEntryDistanceM, 0.0, res.m_fTotalDistanceM);
			segV.m_fEndM = Math.Clamp(vSeg.m_fExitDistanceM, 0.0, res.m_fTotalDistanceM);
			if (segV.m_fEndM <= segV.m_fStartM) continue;
			segV.m_sEntityKey = RICON_BaseWorldObstacleRayTraceSource.SanitizeKey(vSeg.m_sEntityKey, "veg");
			segV.m_eKnowledge = vSeg.m_eKnowledge;
			segV.m_sMaterialId = vSeg.m_sRfMaterialId;
			segV.m_bOpenings = false;
			InsertSortedSegment(obs.m_aSegments, segV);
		}

		foreach (RICON_ObstacleRayHitRecord h : res.m_aHits)
		{
			// PO06: TERRAIN не включается в m_aSegments; VEGETATION уже добавлен объединёнными массивами
			if (h.m_eFamily == RICON_EPathFamily.TERRAIN || h.m_eFamily == RICON_EPathFamily.VEGETATION) continue;
			float s0 = Math.Clamp(h.m_fEntryDistanceM, 0.0, res.m_fTotalDistanceM);
			float s1 = Math.Clamp(h.m_fExitDistanceM, 0.0, res.m_fTotalDistanceM);
			if (s1 <= s0) continue;

			RICON_PathSegment seg = new RICON_PathSegment();
			seg.m_eFamily = h.m_eFamily;
			seg.m_fStartM = s0;
			seg.m_fEndM = s1;
			// Суффикс шага гарантирует отсутствие коллизии одинакового entityKey у разных стен одного дома
			string stepKey = h.m_sEntityKey + ".s" + h.m_iStepIndex.ToString();
			seg.m_sEntityKey = RICON_BaseWorldObstacleRayTraceSource.SanitizeKey(stepKey, "obs_" + h.m_iStepIndex.ToString());
			seg.m_eKnowledge = h.m_eKnowledge;
			seg.m_sMaterialId = h.m_sRfMaterialId;
			seg.m_bOpenings = h.m_bHasOpenings;
			InsertSortedSegment(obs.m_aSegments, seg);
		}

		// Согласование концов для WATER (PO04)
		bool hasWaterAtZero = false;
		bool hasWaterAtEnd = false;
		foreach (RICON_PathSegment ws : obs.m_aSegments)
		{
			if (ws.m_eFamily != RICON_EPathFamily.WATER) continue;
			if (ws.m_fStartM == 0) hasWaterAtZero = true;
			if (ws.m_fEndM == res.m_fTotalDistanceM) hasWaterAtEnd = true;
		}
		if (obs.m_Tx.m_eMedium == RICON_EPathMedium.WATER && !hasWaterAtZero)
			obs.m_Tx.m_eMedium = RICON_EPathMedium.AIR;
		if (obs.m_Rx.m_eMedium == RICON_EPathMedium.WATER && !hasWaterAtEnd)
			obs.m_Rx.m_eMedium = RICON_EPathMedium.AIR;
		if (hasWaterAtZero && obs.m_Tx.m_eMedium != RICON_EPathMedium.WATER)
			obs.m_Tx.m_eMedium = RICON_EPathMedium.WATER;
		if (hasWaterAtEnd && obs.m_Rx.m_eMedium != RICON_EPathMedium.WATER)
			obs.m_Rx.m_eMedium = RICON_EPathMedium.WATER;

		res.m_PathObservation = obs;
	}

	protected static void EvaluateVegetationAndWater(RICON_ObstacleRayTraceResult res, RICON_ObstacleRayTraceConfig cfg)
	{
		if (!res.m_PathObservation) return;

		// Лесной слой (P4)
		if (res.m_iVegetationCount > 0 && cfg.m_aVegetationCatalog && !cfg.m_aVegetationCatalog.IsEmpty())
		{
			RICON_VegetationInput vIn = new RICON_VegetationInput();
			vIn.m_Observation = res.m_PathObservation;
			vIn.m_aCatalog = cfg.m_aVegetationCatalog;
			vIn.m_sPolarization = cfg.m_sVegetationPolarization;
			vIn.m_bHasTxHeight = true;
			vIn.m_fTxHeightM = 1.6;
			vIn.m_bHasRxHeight = true;
			vIn.m_fRxHeightM = 1.6;

			RICON_VegetationResult vRes = RICON_VegetationLayer.Evaluate(vIn);
			if (vRes && vRes.m_eCode == RICON_EVegetationCode.OK)
			{
				res.m_fVegetationLossDb = vRes.m_fLossDb;
				foreach (RICON_ObstacleRayHitRecord hit : res.m_aHits)
				{
					if (hit.m_eFamily == RICON_EPathFamily.VEGETATION)
					{
						hit.m_sLossStatus = "VEG_OK";
						// Пропорциональное распределение потерь для построчного лога
						float totalVegChord = 0;
						foreach (RICON_ObstacleRayHitRecord vh : res.m_aHits)
						{
							if (vh.m_eFamily == RICON_EPathFamily.VEGETATION) totalVegChord += vh.m_fChordLengthM;
						}
						if (totalVegChord > 0)
							hit.m_fLossDb = res.m_fVegetationLossDb * (hit.m_fChordLengthM / totalVegChord);
					}
				}
			}
			else if (vRes)
			{
				string codeStr = typename.EnumToString(RICON_EVegetationCode, vRes.m_eCode);
				foreach (RICON_ObstacleRayHitRecord hFail : res.m_aHits)
				{
					if (hFail.m_eFamily == RICON_EPathFamily.VEGETATION)
						hFail.m_sLossStatus = "VEG_" + codeStr;
				}
			}
		}

		// Водный слой (P2 / ITU-R P.527-6)
		if (res.m_iWaterCount > 0 && cfg.m_WaterProfile)
		{
			RICON_WaterLayerResult wRes = RICON_WaterLayer.Evaluate(res.m_PathObservation, cfg.m_WaterProfile);
			if (wRes && wRes.m_eCode == RICON_EWaterCode.OK)
			{
				res.m_fWaterLossDb = wRes.m_fLossDb;
				foreach (RICON_ObstacleRayHitRecord wHit : res.m_aHits)
				{
					if (wHit.m_eFamily == RICON_EPathFamily.WATER)
					{
						wHit.m_sLossStatus = "WATER_OK";
						if (wRes.m_fWaterLengthM > 0)
							wHit.m_fLossDb = wRes.m_fLossDb * (wHit.m_fChordLengthM / wRes.m_fWaterLengthM);
					}
				}
			}
			else if (wRes)
			{
				string wCodeStr = typename.EnumToString(RICON_EWaterCode, wRes.m_eCode);
				foreach (RICON_ObstacleRayHitRecord wFail : res.m_aHits)
				{
					if (wFail.m_eFamily == RICON_EPathFamily.WATER)
						wFail.m_sLossStatus = "WATER_" + wCodeStr;
				}
			}
		}
	}

	static void FormatRayTraceLog(RICON_ObstacleRayTraceResult res)
	{
		res.m_aTraceLog.Clear();
		string header = string.Format("[RICON_RAY_TRACE] SUMMARY run=%1 code=%2 distM=%3 freqMHz=%4 steps=%5 reachedRx=%6",
			res.m_sRunId, res.m_sCode, res.m_fTotalDistanceM.ToString(-1, 2), res.m_fFrequencyMHz.ToString(-1, 2),
			res.m_iStepsUsed, res.m_bReachedRx);
		header += string.Format(" hits=%1 struct=%2 bunker=%3 veg=%4 water=%5 vehicle=%6 ridge=%7",
			res.m_aHits.Count(), res.m_iStructureCount, res.m_iBunkerCount, res.m_iVegetationCount,
			res.m_iWaterCount, res.m_iVehicleCount, res.m_iTerrainRidgeCount);
		header += " totalObstacleLossDb=" + res.m_fTotalObstacleLossDb.ToString(-1, 3);
		res.m_aTraceLog.Insert(header);

		foreach (RICON_ObstacleRayHitRecord h : res.m_aHits)
		{
			string line = string.Format("[RICON_RAY_TRACE] HIT #%1 family=%2 sub=%3 key=%4",
				h.m_iStepIndex, typename.EnumToString(RICON_EPathFamily, h.m_eFamily),
				typename.EnumToString(RICON_EObstacleSubkind, h.m_eSubkind), h.m_sEntityKey);
			line += string.Format(" span=%1..%2m chord=%3m normThick=%4m cos=%5 thickMethod=%6",
				h.m_fEntryDistanceM.ToString(-1, 2), h.m_fExitDistanceM.ToString(-1, 2),
				h.m_fChordLengthM.ToString(-1, 3), h.m_fNormalThicknessM.ToString(-1, 3),
				h.m_fCosIncidence.ToString(-1, 3), typename.EnumToString(RICON_EThicknessMethod, h.m_eThicknessMethod));
			line += string.Format(" rfMat=%1 eps=%2 sigma=%3 dens=%4 bunker=%5 open=%6",
				h.m_sRfMaterialId, h.m_fEpsilonReal.ToString(-1, 2), h.m_fConductivitySm.ToString(-1, 4),
				h.m_fBallisticDensity.ToString(-1, 2), h.m_bIsBunker, h.m_bHasOpenings);
			line += string.Format(" lossDb=%1 status=%2 cls=%3 matHint=%4",
				h.m_fLossDb.ToString(-1, 3), h.m_sLossStatus, h.m_sClassName, h.m_sTraceMaterial);
			res.m_aTraceLog.Insert(line);
		}
	}

	static RICON_ObstacleRayTraceResult TraceAndEvaluate(vector txPos, vector rxPos, RICON_ObstacleRayTraceSource source,
		RICON_ObstacleRayTraceConfig config)
	{
		RICON_ObstacleRayTraceResult res = new RICON_ObstacleRayTraceResult();
		if (config)
		{
			res.m_sRunId = config.m_sRunId;
			res.m_fFrequencyMHz = config.m_fFrequencyMHz;
		}
		res.m_vTxPos = txPos;
		res.m_vRxPos = rxPos;

		float totalLengthM;
		if (!source || !config || !RICON_Num.IsFinite(config.m_fFrequencyMHz) || config.m_fFrequencyMHz <= 0
			|| config.m_iMaxRaySteps < 1 || config.m_fMinStepAdvanceM <= 0 || !ComputeRayLength(txPos, rxPos, totalLengthM))
		{
			res.m_sCode = "INVALID_INPUT";
			FormatRayTraceLog(res);
			return res;
		}
		res.m_fTotalDistanceM = totalLengthM;

		vector rayDir = (rxPos - txPos) / totalLengthM;
		float cursorDistM = 0.0;

		for (int step = 0; step < config.m_iMaxRaySteps; step++)
		{
			if (cursorDistM >= totalLengthM - 0.001)
			{
				res.m_bReachedRx = true;
				break;
			}
			res.m_iStepsUsed++;
			vector segStart = txPos + rayDir * cursorDistM;
			RICON_ObstacleSurfaceSample sample;
			if (!source.TraceSegment(segStart, rxPos, config.m_iTraceFlags, config.m_iTraceLayerMask, sample) || !sample)
			{
				res.m_sCode = "TRACE_FAILED";
				FormatRayTraceLog(res);
				return res;
			}
			if (!sample.m_bHasContact || sample.m_fFraction >= 1.0)
			{
				res.m_bReachedRx = true;
				break;
			}

			float remainingM = totalLengthM - cursorDistM;
			float entryDistM = Math.Clamp(cursorDistM + remainingM * sample.m_fFraction, cursorDistM, totalLengthM);
			if (entryDistM >= totalLengthM - 0.001)
			{
				res.m_bReachedRx = true;
				break;
			}

			RICON_ObstacleRayHitRecord rec = new RICON_ObstacleRayHitRecord();
			rec.m_iStepIndex = step;
			rec.m_sEntityKey = RICON_BaseWorldObstacleRayTraceSource.SanitizeKey(sample.m_sEntityKey, "obs_" + step.ToString());
			rec.m_sClassName = sample.m_sClassName;
			rec.m_sPrefabName = sample.m_sPrefabName;
			rec.m_sTraceMaterial = sample.m_sTraceMaterial;
			rec.m_fBallisticDensity = sample.m_fBallisticDensity;
			rec.m_fBallisticThicknessM = sample.m_fBallisticThicknessM;

			ClassifySample(sample, config, rec);
			ResolveExitAndThickness(txPos, rayDir, totalLengthM, entryDistM, sample, source, config, rec);

			if (rec.m_eFamily == RICON_EPathFamily.STRUCTURE)
			{
				res.m_iStructureCount++;
				if (rec.m_bIsBunker) res.m_iBunkerCount++;
				EvaluateSlabHit(rec, config);
				res.m_fStructureLossDb += rec.m_fLossDb;
				if (rec.m_bIsBunker) res.m_fBunkerLossDb += rec.m_fLossDb;
			}
			else if (rec.m_eFamily == RICON_EPathFamily.VEHICLE)
			{
				res.m_iVehicleCount++;
				EvaluateSlabHit(rec, config);
				res.m_fVehicleLossDb += rec.m_fLossDb;
			}
			else if (rec.m_eFamily == RICON_EPathFamily.TERRAIN)
			{
				res.m_iTerrainRidgeCount++;
				EvaluateSlabHit(rec, config);
				res.m_fTerrainRidgeLossDb += rec.m_fLossDb;
			}
			else if (rec.m_eFamily == RICON_EPathFamily.VEGETATION)
			{
				res.m_iVegetationCount++;
				rec.m_sLossStatus = "PENDING_VEG";
			}
			else if (rec.m_eFamily == RICON_EPathFamily.WATER)
			{
				res.m_iWaterCount++;
				rec.m_sLossStatus = "PENDING_WATER";
			}

			res.m_aHits.Insert(rec);

			float nextCursor = Math.Max(rec.m_fExitDistanceM + 0.005, entryDistM + config.m_fMinStepAdvanceM);
			if (nextCursor <= cursorDistM) nextCursor = cursorDistM + config.m_fMinStepAdvanceM;
			cursorDistM = nextCursor;
			if (cursorDistM >= totalLengthM - 0.001)
			{
				res.m_bReachedRx = true;
				break;
			}
		}

		BuildPathObservation(res, source, config);
		float validatedLen;
		array<ref RICON_WaterInterval> validatedWater;
		if (!RICON_PathObservationModel.Validate(res.m_PathObservation, validatedLen, validatedWater))
		{
			res.m_sCode = "INVALID_OBSERVATION";
			FormatRayTraceLog(res);
			return res;
		}

		EvaluateVegetationAndWater(res, config);

		res.m_fTotalObstacleLossDb = res.m_fStructureLossDb + res.m_fVehicleLossDb
			+ res.m_fTerrainRidgeLossDb + res.m_fVegetationLossDb + res.m_fWaterLossDb;
		res.m_sCode = "OK";

		FormatRayTraceLog(res);
		if (config.m_bLogToConsole || RICON_RadioDev.Enabled())
		{
			foreach (string logLine : res.m_aTraceLog)
				Print(logLine);
		}
		return res;
	}
}
