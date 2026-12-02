//! Полная сетка радиодиапазонов (КВ 1.5–30 МГц, УКВ 30–300 МГц, ДМВ 300–1000 МГц, СВЧ/КВЧ 1–30 ГГц),
//! модель ионосферы (Skywave / NVIS / Skip Zone / день-ночь) и влияние погоды (WeatherManager / ITU-R P.838) — Ф-03.

enum RICON_ERadioBandClass
{
	HF = 1,
	VHF = 2,
	UHF = 3,
	SHF_EHF = 4
}

class RICON_RadioBandClassifier
{
	static RICON_ERadioBandClass Classify(float frequencyMHz)
	{
		if (frequencyMHz < 30.0) return RICON_ERadioBandClass.HF;
		if (frequencyMHz < 300.0) return RICON_ERadioBandClass.VHF;
		if (frequencyMHz < 1000.0) return RICON_ERadioBandClass.UHF;
		return RICON_ERadioBandClass.SHF_EHF;
	}

	static string BandIdFor(float frequencyMHz)
	{
		RICON_ERadioBandClass c = Classify(frequencyMHz);
		switch (c)
		{
			case RICON_ERadioBandClass.HF: return "band_hf";
			case RICON_ERadioBandClass.VHF: return "band_vhf";
			case RICON_ERadioBandClass.UHF: return "band_uhf";
		}
		return "band_shf_ehf";
	}
}

//! Снимок локальных погодных условий из мира Enfusion или тестовой конфигурации.
class RICON_WeatherSnapshot
{
	float m_fRainIntensity;   //!< 0..1 (интенсивность дождя в движке)
	float m_fRainRateMmPerH;  //!< мм/ч (эквивалентная интенсивность осадков)
	float m_fSnowIntensity;   //!< 0..1 (снегопад)
	float m_fFogDensity;      //!< 0..1 (плотность тумана)
	float m_fWetness;         //!< 0..1 (влажность поверхностей)
	float m_fOvercast;        //!< 0..1 (облачность)
	bool m_bIsNight;          //!< ночные условия ионосферы
	bool m_bHasThunderstorm;  //!< грозовые разряды (всплески атмосферного шума КВ)

	static RICON_WeatherSnapshot ReadFromWorld(BaseWorld world, vector location)
	{
		RICON_WeatherSnapshot snap = new RICON_WeatherSnapshot();
		if (!world || !RICON_Num.IsFiniteVector(location)) return snap;
		ChimeraWorld cw = ChimeraWorld.CastFrom(world);
		if (!cw) return snap;
		TimeAndWeatherManagerEntity twm = cw.GetTimeAndWeatherManager();
		if (!twm) return snap;

		snap.m_bIsNight = twm.IsSunSet();
		LocalWeatherSituation lws = new LocalWeatherSituation();
		if (twm.TryGetCompleteLocalWeather(lws, 0.0, location))
		{
			snap.m_fRainIntensity = Math.Clamp(lws.GetRainIntensity(), 0.0, 1.0);
			snap.m_fRainRateMmPerH = snap.m_fRainIntensity * 50.0;
			snap.m_fFogDensity = Math.Clamp(lws.GetFog(), 0.0, 1.0);
			snap.m_fWetness = Math.Clamp(lws.GetWetness(), 0.0, 1.0);
			snap.m_fOvercast = Math.Clamp(lws.GetOvercast(), 0.0, 1.0);
			snap.m_bHasThunderstorm = snap.m_fRainIntensity >= 0.7 && snap.m_fOvercast >= 0.8;
		}
		return snap;
	}
}

//! Расчёт затухания в дожде (ITU-R P.838), снеге и тумане на СВЧ/КВЧ (1–30 ГГц), а также грозового шума в КВ.
class RICON_WeatherAttenuation
{
	protected static void RainParams(float freqGHz, out float k, out float alpha)
	{
		array<float> f = {1.0, 2.4, 5.8, 10.0, 15.0, 20.0, 30.0};
		array<float> ks = {0.000035, 0.00025, 0.0022, 0.0101, 0.0367, 0.0751, 0.187};
		array<float> alphas = {0.91, 1.05, 1.15, 1.24, 1.13, 1.08, 1.00};

		float clamped = Math.Clamp(freqGHz, 1.0, 30.0);
		int idx = 0;
		while (idx < 5 && clamped > f[idx + 1]) idx++;
		float t = (Math.Log(clamped) - Math.Log(f[idx])) / (Math.Log(f[idx + 1]) - Math.Log(f[idx]));
		t = Math.Clamp(t, 0.0, 1.0);
		k = Math.Pow(Math.E, Math.Log(ks[idx]) + t * (Math.Log(ks[idx + 1]) - Math.Log(ks[idx])));
		alpha = alphas[idx] + t * (alphas[idx + 1] - alphas[idx]);
	}

	static float ComputePathLossDb(float frequencyMHz, float distanceM, RICON_WeatherSnapshot weather)
	{
		if (!weather || !RICON_Num.IsFinite(frequencyMHz) || !RICON_Num.IsFinite(distanceM) || distanceM <= 0)
			return 0.0;
		if (frequencyMHz < 1000.0)
			return 0.0;

		float distKm = distanceM / 1000.0;
		float freqGHz = frequencyMHz / 1000.0;
		float totalDbPerKm = 0.0;

		float rainRate = Math.Max(0.0, weather.m_fRainRateMmPerH);
		if (rainRate <= 0.0 && weather.m_fRainIntensity > 0.0)
			rainRate = Math.Clamp(weather.m_fRainIntensity, 0.0, 1.0) * 50.0;

		if (rainRate > 0.0)
		{
			float k, alpha;
			RainParams(freqGHz, k, alpha);
			totalDbPerKm += k * Math.Pow(rainRate, alpha);
		}

		// Мокрый снегопад на СВЧ/КВЧ даёт заметное ослабление выше 5 ГГц
		if (weather.m_fSnowIntensity > 0.0 && freqGHz >= 2.0)
			totalDbPerKm += Math.Clamp(weather.m_fSnowIntensity, 0.0, 1.0) * 0.025 * Math.Pow(freqGHz / 5.0, 1.4);

		// Густой туман/облачность (упрощённо по ITU-R P.840)
		if (weather.m_fFogDensity > 0.0 && freqGHz >= 5.0)
			totalDbPerKm += Math.Clamp(weather.m_fFogDensity, 0.0, 1.0) * 0.015 * (freqGHz / 10.0) * (freqGHz / 10.0);

		float loss = totalDbPerKm * distKm;
		if (!RICON_Num.IsFinite(loss) || loss < 0.0) return 0.0;
		return loss;
	}

	static float ThunderstormHfNoiseDeltaDb(float frequencyMHz, RICON_WeatherSnapshot weather)
	{
		if (!weather || !weather.m_bHasThunderstorm || frequencyMHz < 1.5 || frequencyMHz > 30.0)
			return 0.0;
		// Грозовые разряды сильнее поднимают шумовой фон в нижней части КВ (2–10 МГц)
		float ratio = 30.0 / Math.Clamp(frequencyMHz, 1.5, 30.0);
		return Math.Clamp(6.0 + 4.0 * Math.Log10(ratio) * 4.0, 6.0, 20.0);
	}
}

//! Модель КВ (1.5–30 МГц): земная волна за горизонт + ионосферное отражение (NVIS, Skywave, Skip Zone, день/ночь).
class RICON_HfIonosphereModel : RICON_PropagationModel
{
	static const string MODEL_ID = "hf_ground_and_skywave";
	static const string GROUND_LAYER_ID = "hf_ground_wave";
	static const string SKY_LAYER_ID = "hf_skywave_nvis";

	protected bool m_bIsNight;
	protected float m_fIonosphereHeightKm = 250.0;
	protected float m_fDayCriticalFreqMHz = 8.5;
	protected float m_fNightCriticalFreqMHz = 4.2;

	void RICON_HfIonosphereModel(bool isNight = false, float ionoHeightKm = 250.0)
	{
		m_bIsNight = isNight;
		if (RICON_Num.IsFinite(ionoHeightKm) && ionoHeightKm >= 90.0 && ionoHeightKm <= 450.0)
			m_fIonosphereHeightKm = ionoHeightKm;
	}

	void SetNightMode(bool isNight) { m_bIsNight = isNight; }
	bool IsNightMode() { return m_bIsNight; }

	override string GetModelId() { return MODEL_ID; }

	override bool IsConfigValid()
	{
		return RICON_Num.IsFinite(m_fIonosphereHeightKm) && m_fIonosphereHeightKm >= 90.0;
	}

	override bool IsApplicable(float frequencyMHz)
	{
		return RICON_Num.IsFinite(frequencyMHz) && frequencyMHz >= 1.5 && frequencyMHz <= 30.0;
	}

	float ComputeCriticalFrequencyMHz()
	{
		if (m_bIsNight) return m_fNightCriticalFreqMHz;
		return m_fDayCriticalFreqMHz;
	}

	float ComputeSkipDistanceKm(float frequencyMHz)
	{
		float foF2 = ComputeCriticalFrequencyMHz();
		if (frequencyMHz <= foF2) return 0.0; // NVIS: мёртвая зона отсутствует
		float ratio = frequencyMHz / foF2;
		return 2.0 * m_fIonosphereHeightKm * Math.Sqrt(ratio * ratio - 1.0);
	}

	float EvaluateGroundWaveLossDb(float distanceM, float frequencyMHz)
	{
		float fspl = RICON_FreeSpaceModel.LossDb(distanceM, frequencyMHz);
		float distKm = Math.Max(0.001, distanceM / 1000.0);
		// Поверхностная земная волна затухает тем быстрее, чем выше частота (суша средней проводимости)
		float alphaDbPerKm = 0.08 * Math.Pow(frequencyMHz, 0.85);
		float diffractionKm = 0.0;
		if (distKm > 15.0)
			diffractionKm = (distKm - 15.0) * 0.45 * Math.Pow(frequencyMHz / 10.0, 0.4);
		return fspl + alphaDbPerKm * distKm + diffractionKm;
	}

	float EvaluateSkywaveLossDb(float distanceM, float frequencyMHz, out bool inSkipZone)
	{
		inSkipZone = false;
		float distKm = Math.Max(0.0, distanceM / 1000.0);
		float skipKm = ComputeSkipDistanceKm(frequencyMHz);
		if (skipKm > 0.0 && distKm < skipKm)
		{
			inSkipZone = true;
			return 240.0; // Мёртвая зона: ионосферная волна проходит сквозь слой F2
		}

		// Длина наклонной трассы до ионосферы и обратно (один скачок)
		float halfKm = distKm * 0.5;
		float slantPathM = 2000.0 * Math.Sqrt(halfKm * halfKm + m_fIonosphereHeightKm * m_fIonosphereHeightKm);
		float slantFspl = RICON_FreeSpaceModel.LossDb(slantPathM, frequencyMHz);

		// Поглощение в слое D днём на нижнем КВ; ночью слой D распадается
		float dLayerAbsorptionDb = 1.5;
		if (!m_bIsNight)
			dLayerAbsorptionDb = 14.0 * Math.Pow(3.0 / Math.Max(1.5, frequencyMHz), 1.4);

		// Фокусировка / отражение от F2 (~3–6 дБ)
		return slantFspl + dLayerAbsorptionDb + 4.0;
	}

	override RICON_EReason AppendLosses(RICON_LinkQuery query, float distanceM, notnull array<ref RICON_LossLayer> layers)
	{
		if (!query || !IsConfigValid()) return RICON_EReason.CATALOG_VIOLATION;
		if (!IsApplicable(query.m_fFrequencyMHz)) return RICON_EReason.OUT_OF_MODEL_DOMAIN;

		float groundDb = EvaluateGroundWaveLossDb(distanceM, query.m_fFrequencyMHz);
		bool inSkip;
		float skyDb = EvaluateSkywaveLossDb(distanceM, query.m_fFrequencyMHz, inSkip);
		if (!RICON_Num.IsFinite(groundDb) || !RICON_Num.IsFinite(skyDb))
			return RICON_EReason.NUMERIC_FAILURE;

		// Эффективные суммарные потери двух независимых ветвей (земная + пространственная)
		float minLoss = Math.Min(groundDb, skyDb);
		float pGround = Math.Pow(10.0, -(groundDb - minLoss) / 10.0);
		float pSky = Math.Pow(10.0, -(skyDb - minLoss) / 10.0);
		float effectiveLoss = minLoss - 10.0 * Math.Log10(Math.Max(0.0001, pGround + pSky));

		// Разносим вклад по двум диагностическим слоям, сумма которых равна effectiveLoss
		float skyShare = effectiveLoss - groundDb;
		layers.Insert(new RICON_LossLayer(GROUND_LAYER_ID, groundDb, MODEL_ID));
		layers.Insert(new RICON_LossLayer(SKY_LAYER_ID, skyShare, MODEL_ID));
		return RICON_EReason.OK;
	}
}

//! Универсальная мультидиапазонная модель Ф-03: 1.5 МГц .. 30 ГГц (КВ, УКВ, ДМВ, СВЧ/КВЧ + Погода).
class RICON_MultiBandPropagationModel : RICON_PropagationModel
{
	static const string MODEL_ID = "ricon_multiband_1p5_30000mhz";
	static const string WEATHER_LAYER_ID = "weather_attenuation";

	protected ref RICON_HfIonosphereModel m_HfModel;
	protected ref RICON_CompositePropagationModel m_CompositeModel;
	protected ref RICON_WeatherSnapshot m_Weather;

	void RICON_MultiBandPropagationModel(
		RICON_HfIonosphereModel hfModel,
		RICON_CompositePropagationModel compositeModel,
		RICON_WeatherSnapshot weather = null)
	{
		m_HfModel = hfModel;
		m_CompositeModel = compositeModel;
		if (weather) m_Weather = weather;
		else m_Weather = new RICON_WeatherSnapshot();
	}

	void SetWeather(RICON_WeatherSnapshot weather)
	{
		if (weather)
		{
			m_Weather = weather;
			if (m_HfModel) m_HfModel.SetNightMode(weather.m_bIsNight);
		}
	}

	override string GetModelId() { return MODEL_ID; }

	override bool IsConfigValid()
	{
		return m_HfModel && m_HfModel.IsConfigValid() && m_CompositeModel && m_CompositeModel.IsConfigValid();
	}

	override bool IsApplicable(float frequencyMHz)
	{
		return RICON_Num.IsFinite(frequencyMHz) && frequencyMHz >= 1.5 && frequencyMHz <= 30000.0;
	}

	override RICON_EReason AppendLosses(RICON_LinkQuery query, float distanceM, notnull array<ref RICON_LossLayer> layers)
	{
		if (!query || !IsConfigValid()) return RICON_EReason.CATALOG_VIOLATION;
		if (!IsApplicable(query.m_fFrequencyMHz)) return RICON_EReason.OUT_OF_MODEL_DOMAIN;

		if (query.m_fFrequencyMHz < 30.0)
		{
			m_HfModel.SetNightMode(m_Weather.m_bIsNight);
			array<ref RICON_LossLayer> hfLayers = {};
			RICON_EReason hfReason = m_HfModel.AppendLosses(query, distanceM, hfLayers);
			if (hfReason != RICON_EReason.OK) return hfReason;
			foreach (RICON_LossLayer hl : hfLayers)
			{
				layers.Insert(new RICON_LossLayer(hl.m_sLayerId, hl.m_fLossDb, MODEL_ID));
			}
			return RICON_EReason.OK;
		}

		array<ref RICON_LossLayer> compLayers = {};
		RICON_EReason compReason = m_CompositeModel.AppendLosses(query, distanceM, compLayers);
		if (compReason != RICON_EReason.OK) return compReason;
		foreach (RICON_LossLayer cl : compLayers)
		{
			layers.Insert(new RICON_LossLayer(cl.m_sLayerId, cl.m_fLossDb, MODEL_ID));
		}

		float weatherDb = RICON_WeatherAttenuation.ComputePathLossDb(query.m_fFrequencyMHz, distanceM, m_Weather);
		layers.Insert(new RICON_LossLayer(WEATHER_LAYER_ID, weatherDb, MODEL_ID));
		return RICON_EReason.OK;
	}
}

class RICON_BandRegistryHelper
{
	static bool RegisterAllStandardBands(RICON_CommsManagerComponent manager, RICON_MultiBandPropagationModel multiBand,
		RICON_IntelligibilityModel intelligibility, RICON_NoiseModel noise = null)
	{
		if (!manager || !multiBand || !intelligibility) return false;
		RICON_NoiseModel activeNoise = noise;
		if (!activeNoise) activeNoise = new RICON_NoiseModel();

		if (!manager.RegisterPropagation(multiBand)) return false;
		if (!manager.RegisterNoise(activeNoise, "RICON_STAGE1", 1)) return false;
		if (!manager.RegisterIntelligibility(intelligibility)) return false;

		string propId = multiBand.GetModelId();
		string noiseId = activeNoise.GetEnvironmentId();
		string intelId = intelligibility.GetModelId();

		if (!manager.RegisterBand(new RICON_BandConfig("band_hf", propId, noiseId, intelId, 1))) return false;
		if (!manager.RegisterBand(new RICON_BandConfig("band_vhf", propId, noiseId, intelId, 1))) return false;
		if (!manager.RegisterBand(new RICON_BandConfig("band_uhf", propId, noiseId, intelId, 1))) return false;
		if (!manager.RegisterBand(new RICON_BandConfig("band_shf_ehf", propId, noiseId, intelId, 1))) return false;
		return true;
	}
}
