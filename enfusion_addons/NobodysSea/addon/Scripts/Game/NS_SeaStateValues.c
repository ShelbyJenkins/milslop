//! Material-owned values shared by templates and runtime snapshots.
class NS_SeaStateValues
{
	float m_fWindSpeed, m_fWindAngleDegrees, m_fAmplitude, m_fChoppiness, m_fFoamThreshold, m_fScatteringVisibility;
	float m_fCurrentX, m_fCurrentZ;
	ref array<float> m_aSimulation = {}, m_aSurface = {};
	ref array<int> m_aIntegers = {};
	ref array<bool> m_aBooleans = {};
	ref array<float> m_aVectors = {};
	ref array<string> m_aFixedValues = {};
	ref Color m_ScatteringColor = new Color();

	// SimulationValues() holds the core floats, then the m_aSimulation extras.
	static const int CORE_SIMULATION = 5;
	// Indices into SimulationValues() and SurfaceValues().
	static const int WIND_ANGLE = 1;
	static const int SCATTERING_VISIBILITY = 37;
	// Ordered bound pairs (higher, lower): OceanDampeningDepthStart/End; ShoreWaveDampeningDepthStart/End,
	// ShoreFoam1AmplitudeFull/Start and ShoreFoam2AmplitudeFull/Start.
	static ref array<int> SIMULATION_BOUNDS = {13, 14};
	static ref array<int> SURFACE_BOUNDS = {12, 13, 24, 23, 33, 32};

	static ref array<string> SIMULATION = {
		"OceanWindSpeed", "OceanWindAngle", "OceanAmplitude", "OceanChoppyParam", "OceanFoamTreshold", "OceanHeightCorrection", "OceanFoamDisolve", "OceanPatchSize", "OceanGravity", "OceanPerpWaves",
		"OceanPerpWavesPower", "OceanSmallWaveLength", "GaussParam", "OceanDampeningDepthStart", "OceanDampeningDepthEnd", "OceanDampeningDepthExponent", "OceanFoamPower", "OceanFoamImmediatePower", "OceanTimeMul", "OceanHeightOffs",
		"OceanWave2Scale"};
	static ref array<string> SURFACE = {
		"FoamPower", "FoamMaskSharpness", "ShoreWaveOnShoreHeight", "ShoreSmallWavesOnShoreHeight", "ShoreFoam1Power", "ShoreFoam2Power", "ShoreCustomFoamPower", "ShoreWaveLength", "ShoreWaveAmplitude", "ShoreWaveSharpness",
		"ShoreWaveWindInfluence", "ShoreWaveSpeedCoef", "ShoreWaveDampeningDepthStart", "ShoreWaveDampeningDepthEnd", "ShoreWaveDampeningDepthCoef", "ScatteringSharpness", "CrestWaveLuminance", "ShorePeaksMultiplier", "ShorePeaksExponent", "ShorePeaksSimpleScale",
		"ShorePeaksSimpleSpeed", "ShoreFoam1FadeOutSize", "ShoreFoamNoise1Offset", "ShoreFoam1AmplitudeStart", "ShoreFoam1AmplitudeFull", "NormalPowerMax", "NormalPowerMin", "WaterVisibility", "HalfLightDistance", "RefractOffset",
		"ShoreWavePhaseNoiseStrength", "ShoreWaveNormalStrength", "ShoreFoam2AmplitudeStart", "ShoreFoam2AmplitudeFull", "ShoreSmallWavesAmplitude", "ShoreSmallWavesNormalStrength", "ShoreWaveMaxDistance", "ScatteringVisibility", "ShoreFoam2FadeOutSize", "ShoreFoamFadeInStart",
		"ShoreFoamFadeInSize", "ShoreFoamFadeInNoise", "ShoreFoamFadeInNoiseWorldSize", "ShoreFoamNoise1WorldSize", "ShoreFoamNoise2WorldSize", "ShoreFoamBubblesCoef", "ShoreFoamBubblesExponent", "ShoreFoamBubblesNoiseCoef", "ShoreWavePhaseNoiseScale", "ShoreWaveNormalBlendNear",
		"ShoreWaveDampeningDistanceStart", "ShoreWaveDampeningDistanceCoef", "ShoreSmallWavesWaveLength", "ShoreSmallWavesSpeedCoef", "ShoreSmallWavesPhaseNoiseCoef", "ShoreSmallWavesDampeningDistanceStart", "ShoreSmallWavesDampeningDistanceCoef", "FoamTerrainBlend", "FoamMapping", "FoamMove",
		"EmissiveLV", "TITemperature1", "TITemperatureCoef1", "TITemperature2", "TITemperatureCoef2", "TITemperature3", "TITemperatureCoef3", "TITemperature4", "TITemperatureCoef4", "NormalMapping",
		"SunPower", "SunInfluence", "SunNormalMulMin", "SunNormalMulMax", "NormalNoiseIntensity", "NormalNoiseScale", "NormalNoiseOffset", "RainPower", "BumpNormalMapping", "BumpNormal2Mapping",
		"BumpNormalPowerMin", "BumpNormalPowerMax", "BumpNormalMinDepth", "BumpNormalMinDepthValue", "BumpNormalMaxDepth", "BumpNormalMaxDepthValue", "BumpNormalWavesInterfence", "GeometryBlend", "RefractScale", "ChromAberation",
		"WindInflMin", "WindInflMax", "CausticUVScale", "Caustic", "WetFloor", "ReflectionColorInfluence", "Fresnel", "FresnelRange", "GreyModifier", "Opacity",
		"DetailedFoamMapping", "DetailedFoamShorePower", "ShoreWaveOnShoreNoiseAmount", "ShoreWaveOnShoreNoiseWorldSize", "ShoreWavePhaseNoiseSpeed", "ShoreWaveNormalBlendFar", "ShoreFoam1FadeOutStart", "ShoreFoam2FadeOutStart", "ShoreFoamExponent", "ShoreFoamNoiseFadeInStart",
		"ShoreFoamNoiseFadeInSize", "ShoreFoamNoise2Offset", "ShoreCustomFoamExponent", "ShoreSmallWavesMaxDistance", "ShoreSmallWavesSharpness", "ShoreSmallWavesWindInfluence"};
	// The first integer and boolean belong to the simulation material, the rest to the surface.
	static ref array<string> INTEGERS = {
		"GaussInstance", "ShoreWaveSkipCount", "ZBias", "Cull", "Sort", "SortBias", "TITemperatureChannel1", "TITemperatureOp1", "TITemperatureChannel2", "TITemperatureOp2",
		"TITemperatureChannel3", "TITemperatureOp3", "TITemperatureChannel4", "TITemperatureOp4", "TITemperatureCombineOp"};
	static ref array<string> BOOLEANS = {
		"UseOceanFoam", "ShorePeaksEnabled", "ShoreEnabled", "ShoreSmallWavesEnabled", "EmissiveAbsoluteLV", "ApplyAlbedoToEmissive", "ZEnable", "ZWrite", "CastShadow", "ReceiveShadow",
		"OccludeRain", "OccludeWetness", "AddWetness", "DisableFog", "DisableInteriorProbes", "DisablePriorityProbes", "NoDecals", "NormalNoise", "BumpNormalEnabled"};
	static ref array<float> SIM_MIN = {0, 0, 0, -1, 0, 0, 0.001, 8, 0.01, 0, 0, 0, 0.1, 0, 0, 0.01, 0, 0};
	static ref array<float> SIM_MAX = {float.MAX, 360, float.MAX, 1, 1, float.MAX, 1, 2048, 100, 1, 20, 1, 10, 100, 10, 10, 8, 8};
	static ref array<float> SURFACE_MIN = {0.01, 0, 0, 0, 0, 0, 0, 0.1, 0.1, 0, 0, 0, 0, -2, 0.01, 0, 0.001, 0.01, 0.01, 0.001, 0.001, 0, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
	static ref array<float> SURFACE_MAX = {2, 1, 2, 2, 10, 10, 10, 200, 10, 1, 1, 10, 10, 10, 20, 1, 5, 20, 4, 0.1, 1, 2, 1, 1, 1, 2, 2, float.MAX, float.MAX, float.MAX, float.MAX, float.MAX, 1, 1, float.MAX, float.MAX, float.MAX, 1, float.MAX, float.MAX, float.MAX, float.MAX, float.MAX, float.MAX, float.MAX, float.MAX, float.MAX, float.MAX, float.MAX, float.MAX, float.MAX, float.MAX, float.MAX, float.MAX, float.MAX, float.MAX, float.MAX, float.MAX, float.MAX, float.MAX};

	// RGBA colors and the four-component deep-water mapping rectangle.
	static ref array<string> VECTORS = {"Color", "DiffuseIBL", "SpecularIBL", "Diffuse", "Ambient", "Emissive", "CoastColor", "ReflectionColor", "FoamColor", "DeepMapCoord"};
	// These native properties cannot be blended or written by the material API.
	// Texture strings include all animation frames and their playback rate.
	static ref array<string> FIXED = {"OceanGridSize", "SurfaceProperties", "TIThermalProfile", "UnderWaterMaterial", "TIMap", "NormalMap", "CausticMap", "EnvironmentMap", "FoamMap", "DetailedFoamMap", "DeepMap", "ShoreNoiseTex", "ShorePeaksSimpleTexture", "TCModFuncs"};

	bool Read(ResourceName simulation, ResourceName surface)
	{
		Resource sim = Resource.Load(simulation);
		Resource surf = Resource.Load(surface);
		if (!sim || !sim.IsValid() || !surf || !surf.IsValid())
			return false;
		BaseContainer waves = sim.GetResource().ToBaseContainer();
		BaseContainer appearance = surf.GetResource().ToBaseContainer();
		if (!waves || waves.GetClassName() != "OceanSimulation" || !appearance || appearance.GetClassName() != "MatOcean")
			return false;
		if (!Covered(waves, true) || !Covered(appearance, false))
			return false;
		array<float> floats = {};
		foreach (string key : SIMULATION)
		{
			float value;
			if (!waves.Get(key, value))
				return false;
			floats.Insert(value);
		}
		m_fWindSpeed = floats[0];
		m_fWindAngleDegrees = floats[1];
		m_fAmplitude = floats[2];
		m_fChoppiness = floats[3];
		m_fFoamThreshold = floats[4];
		m_aSimulation.Clear();
		for (int i = CORE_SIMULATION; i < floats.Count(); i++)
			m_aSimulation.Insert(floats[i]);
		m_aSurface.Clear();
		foreach (string key : SURFACE)
		{
			float value;
			if (!appearance.Get(key, value))
				return false;
			m_aSurface.Insert(value);
		}
		m_fScatteringVisibility = m_aSurface[SCATTERING_VISIBILITY];
		m_aIntegers.Clear();
		m_aBooleans.Clear();
		foreach (int i, string key : INTEGERS)
		{
			BaseContainer data = appearance;
			if (i == 0)
				data = waves;
			int value;
			if (!data.Get(key, value))
				return false;
			m_aIntegers.Insert(value);
		}
		foreach (int i, string key : BOOLEANS)
		{
			BaseContainer data = appearance;
			if (i == 0)
				data = waves;
			bool value;
			if (!data.Get(key, value))
				return false;
			m_aBooleans.Insert(value);
		}
		if (!appearance.Get("OceanScatteringColor", m_ScatteringColor))
			return false;
		m_aVectors.Clear();
		foreach (string key : VECTORS)
		{
			if (key == "DeepMapCoord")
			{
				string text;
				array<string> parts = {};
				if (!appearance.Get(key, text))
					return false;
				text.Split(" ", parts, true);
				if (parts.Count() != 4)
					return false;
				foreach (string part : parts)
					m_aVectors.Insert(part.ToFloat());
			}
			else
			{
				Color colour = new Color();
				if (!appearance.Get(key, colour))
					return false;
				m_aVectors.Insert(colour.R()); m_aVectors.Insert(colour.G());
				m_aVectors.Insert(colour.B()); m_aVectors.Insert(colour.A());
			}
		}
		m_aFixedValues.Clear();
		foreach (int i, string key : FIXED)
		{
			BaseContainer data = appearance;
			if (i == 0)
				data = waves;
			string value;
			if (key == "TCModFuncs")
			{
				BaseContainerList modifiers = data.GetObjectArray(key);
				for (int n = 0; modifiers && n < modifiers.Count(); n++)
				{
					if (!ContainerSignature(modifiers.Get(n), value))
						return false;
				}
			}
			else if (!data.Get(key, value))
				return false;
			m_aFixedValues.Insert(value);
		}
		return Valid();
	}

	protected static bool Covered(BaseContainer data, bool simulation)
	{
		array<string> floats = SURFACE;
		if (simulation)
			floats = SIMULATION;
		for (int i = 0; i < data.GetNumVars(); i++)
		{
			string key = data.GetVarName(i);
			if (key.IsEmpty() || floats.Find(key) >= 0 || INTEGERS.Find(key) >= 0 || BOOLEANS.Find(key) >= 0
				|| VECTORS.Find(key) >= 0 || FIXED.Find(key) >= 0 || key == "OceanScatteringColor")
				continue;
			Print("NS_SEA unhandled material property " + data.GetClassName() + "." + key, LogLevel.ERROR);
			return false;
		}
		return true;
	}

	protected static bool ContainerSignature(BaseContainer data, inout string result)
	{
		result += data.GetClassName() + "{";
		for (int i = 0; i < data.GetNumVars(); i++)
		{
			string key = data.GetVarName(i);
			if (key.IsEmpty())
				continue;
			result += key + ":";
			DataVarType type = data.GetDataVarType(i);
			if (type == DataVarType.OBJECT)
			{
				BaseContainer child = data.GetObject(key);
				if (child && !ContainerSignature(child, result))
					return false;
			}
			else if (type == DataVarType.OBJECT_ARRAY)
			{
				BaseContainerList children = data.GetObjectArray(key);
				for (int n = 0; children && n < children.Count(); n++)
				{
					if (!ContainerSignature(children.Get(n), result))
						return false;
				}
			}
			else
			{
				string value;
				if (!data.Get(key, value))
					return false;
				result += value.Length().ToString() + ":" + value;
			}
			result += ";";
		}
		result += "}";
		return true;
	}

	string GetGridSize()
	{
		if (m_aFixedValues.IsEmpty()) return string.Empty;
		return m_aFixedValues[0];
	}

	bool Compatible(NS_SeaStateValues other, out string reason, bool rebuildGrid = false)
	{
		reason = "Material compatibility data is missing.";
		int extras = SIMULATION.Count() - CORE_SIMULATION;
		if (!other || m_aFixedValues.Count() != FIXED.Count() || other.m_aFixedValues.Count() != FIXED.Count()
			|| m_aSimulation.Count() != extras || other.m_aSimulation.Count() != extras)
			return false;
		foreach (int i, string key : FIXED)
		{
			if (rebuildGrid && key == "OceanGridSize")
				continue;
			if (m_aFixedValues[i] == other.m_aFixedValues[i])
				continue;
			reason = key + " differs between the ocean and target materials. The transition was not started.";
			return false;
		}
		reason = string.Empty;
		return true;
	}

	void CopyFrom(NS_SeaStateValues other)
	{
		m_fWindSpeed = other.m_fWindSpeed;
		m_fWindAngleDegrees = other.m_fWindAngleDegrees;
		m_fAmplitude = other.m_fAmplitude;
		m_fChoppiness = other.m_fChoppiness;
		m_fFoamThreshold = other.m_fFoamThreshold;
		m_fScatteringVisibility = other.m_fScatteringVisibility;
		m_fCurrentX = other.m_fCurrentX;
		m_fCurrentZ = other.m_fCurrentZ;
		m_aSimulation.Copy(other.m_aSimulation);
		m_aSurface.Copy(other.m_aSurface);
		m_aIntegers.Copy(other.m_aIntegers);
		m_aBooleans.Copy(other.m_aBooleans);
		m_aVectors.Copy(other.m_aVectors);
		m_aFixedValues.Copy(other.m_aFixedValues);
		m_ScatteringColor = other.m_ScatteringColor.Copy();
	}

	void Blend(NS_SeaStateValues from, NS_SeaStateValues to, float phase)
	{
		if (phase <= 0)
		{
			CopyFrom(from);
			return;
		}
		if (phase >= 1)
		{
			CopyFrom(to);
			return;
		}
		m_fWindSpeed = BlendValue(from.m_fWindSpeed, to.m_fWindSpeed, phase);
		m_fWindAngleDegrees = WrapDegrees(from.m_fWindAngleDegrees + BlendValue(0, ShortestAngleDelta(from.m_fWindAngleDegrees, to.m_fWindAngleDegrees), phase));
		if (from.m_fWindAngleDegrees == to.m_fWindAngleDegrees)
			m_fWindAngleDegrees = from.m_fWindAngleDegrees;
		m_fAmplitude = BlendValue(from.m_fAmplitude, to.m_fAmplitude, phase);
		m_fChoppiness = BlendValue(from.m_fChoppiness, to.m_fChoppiness, phase);
		m_fFoamThreshold = BlendValue(from.m_fFoamThreshold, to.m_fFoamThreshold, phase);
		m_fScatteringVisibility = BlendValue(from.m_fScatteringVisibility, to.m_fScatteringVisibility, phase);
		m_fCurrentX = Math.Lerp(from.m_fCurrentX, to.m_fCurrentX, phase);
		m_fCurrentZ = Math.Lerp(from.m_fCurrentZ, to.m_fCurrentZ, phase);
		BlendArray(from.m_aSimulation, to.m_aSimulation, phase, m_aSimulation);
		BlendArray(from.m_aSurface, to.m_aSurface, phase, m_aSurface);
		BlendArray(from.m_aVectors, to.m_aVectors, phase, m_aVectors);
		RepairGaps(m_aSimulation, SIMULATION_BOUNDS, CORE_SIMULATION, SIM_MAX);
		RepairGaps(m_aSurface, SURFACE_BOUNDS, 0, SURFACE_MAX);
		NS_SeaStateValues discrete = from;
		if (phase >= 0.5)
			discrete = to;
		m_aFixedValues.Copy(discrete.m_aFixedValues);
		m_aIntegers.Copy(discrete.m_aIntegers);
		m_aBooleans.Copy(discrete.m_aBooleans);
		m_ScatteringColor = new Color(
			BlendValue(from.m_ScatteringColor.R(), to.m_ScatteringColor.R(), phase),
			BlendValue(from.m_ScatteringColor.G(), to.m_ScatteringColor.G(), phase),
			BlendValue(from.m_ScatteringColor.B(), to.m_ScatteringColor.B(), phase),
			BlendValue(from.m_ScatteringColor.A(), to.m_ScatteringColor.A(), phase));
	}

	protected static float BlendValue(float from, float to, float phase)
	{
		return Math.Clamp(Math.Lerp(from, to, phase), Math.Min(from, to), Math.Max(from, to));
	}

	protected static void BlendArray(array<float> from, array<float> to, float phase, array<float> result)
	{
		result.Resize(from.Count());
		foreach (int i, float value : from)
			result[i] = BlendValue(value, to[i], phase);
	}

	//! Restores each blended pair's order; offset maps bound indices onto values.
	protected static void RepairGaps(array<float> values, array<int> bounds, int offset, array<float> maxima)
	{
		for (int pair = 0; pair < bounds.Count(); pair += 2)
		{
			int high = bounds[pair] - offset;
			int low = bounds[pair + 1] - offset;
			if (values[high] > values[low])
				continue;
			values[high] = Math.Min(maxima[bounds[pair]], values[low] + 0.000001);
			if (values[high] <= values[low])
				values[low] = values[high] - 0.000001;
		}
	}

	void SimulationValues(out array<float> result)
	{
		result = {m_fWindSpeed, m_fWindAngleDegrees, m_fAmplitude, m_fChoppiness, m_fFoamThreshold};
		foreach (float value : m_aSimulation)
			result.Insert(value);
	}

	void SurfaceValues(out array<float> result)
	{
		result = {};
		result.Copy(m_aSurface);
		result[SCATTERING_VISIBILITY] = m_fScatteringVisibility;
		if (result[SCATTERING_VISIBILITY] > 0 && result[SCATTERING_VISIBILITY] < 0.001)
			result[SCATTERING_VISIBILITY] = 0;
	}

	void CoreValues(out array<float> result)
	{
		result = {m_fWindSpeed, m_fWindAngleDegrees, m_fAmplitude, m_fChoppiness, m_fFoamThreshold, m_fScatteringVisibility, m_fCurrentX, m_fCurrentZ};
		result.Insert(m_ScatteringColor.R());
		result.Insert(m_ScatteringColor.G());
		result.Insert(m_ScatteringColor.B());
		result.Insert(m_ScatteringColor.A());
		foreach (float value : m_aVectors)
			result.Insert(value);
	}

	bool NetworkValues(array<float> core, array<float> simulation, array<float> surface, array<int> integers, array<bool> booleans, string gridSize)
	{
		if (core.Count() != 12 + VECTORS.Count() * 4 || simulation.Count() != SIMULATION.Count() - CORE_SIMULATION || surface.Count() != SURFACE.Count()
			|| integers.Count() != INTEGERS.Count() || booleans.Count() != BOOLEANS.Count() || m_aFixedValues.Count() != FIXED.Count())
			return false;
		// An empty OceanGridSize selects the material's default grid.
		m_aFixedValues[0] = gridSize;
		m_fWindSpeed = core[0];
		m_fWindAngleDegrees = core[1];
		m_fAmplitude = core[2];
		m_fChoppiness = core[3];
		m_fFoamThreshold = core[4];
		m_fScatteringVisibility = core[5];
		m_fCurrentX = core[6];
		m_fCurrentZ = core[7];
		m_ScatteringColor = new Color(core[8], core[9], core[10], core[11]);
		m_aVectors.Clear();
		for (int i = 12; i < core.Count(); i++)
			m_aVectors.Insert(core[i]);
		m_aSimulation.Copy(simulation);
		m_aSurface.Copy(surface);
		m_aIntegers.Copy(integers);
		m_aBooleans.Copy(booleans);
		return Valid();
	}

	bool Valid()
	{
		if (m_aSimulation.Count() != SIMULATION.Count() - CORE_SIMULATION || m_aSurface.Count() != SURFACE.Count() || m_aIntegers.Count() != INTEGERS.Count()
			|| m_aBooleans.Count() != BOOLEANS.Count() || m_aVectors.Count() != VECTORS.Count() * 4 || !m_ScatteringColor)
			return false;
		array<float> sim, surf;
		foreach (float value : m_aVectors)
		{
			if (!(value >= -float.MAX && value <= float.MAX))
				return false;
		}
		SimulationValues(sim);
		SurfaceValues(surf);
		foreach (int i, float value : sim)
		{
			if (!(value >= -float.MAX && value <= float.MAX) || (i < SIM_MIN.Count() && !(value >= SIM_MIN[i] && value <= SIM_MAX[i])))
				return false;
		}
		foreach (int i, float value : surf)
		{
			if (!(value >= -float.MAX && value <= float.MAX) || (i < SURFACE_MIN.Count() && !(value >= SURFACE_MIN[i] && value <= SURFACE_MAX[i])))
				return false;
		}
		if (!(m_fCurrentX >= -float.MAX && m_fCurrentX <= float.MAX && m_fCurrentZ >= -float.MAX && m_fCurrentZ <= float.MAX))
			return false;
		if (m_aIntegers[0] < 0 || m_aIntegers[0] > 32767 || m_aIntegers[1] < 0 || m_aIntegers[1] > 16)
			return false;
		if (!(m_ScatteringColor.R() >= 0 && m_ScatteringColor.R() <= float.MAX && m_ScatteringColor.G() >= 0 && m_ScatteringColor.G() <= float.MAX))
			return false;
		if (!(m_ScatteringColor.B() >= 0 && m_ScatteringColor.B() <= float.MAX && m_ScatteringColor.A() >= 0 && m_ScatteringColor.A() <= 1))
			return false;
		return Ordered(sim, SIMULATION_BOUNDS) && Ordered(surf, SURFACE_BOUNDS);
	}

	protected static bool Ordered(array<float> values, array<int> bounds)
	{
		for (int pair = 0; pair < bounds.Count(); pair += 2)
		{
			if (!(values[bounds[pair]] > values[bounds[pair + 1]]))
				return false;
		}
		return true;
	}

	bool Matches(NS_SeaStateValues other)
	{
		return SameLook(other) && m_fCurrentX == other.m_fCurrentX && m_fCurrentZ == other.m_fCurrentZ;
	}

	//! True when both give the ocean materials the same values; the current is not a material value.
	bool SameLook(NS_SeaStateValues other)
	{
		if (!other || m_fWindSpeed != other.m_fWindSpeed || ShortestAngleDelta(m_fWindAngleDegrees, other.m_fWindAngleDegrees) != 0)
			return false;
		if (GetGridSize() != other.GetGridSize())
			return false;
		if (m_fAmplitude != other.m_fAmplitude || m_fChoppiness != other.m_fChoppiness || m_fFoamThreshold != other.m_fFoamThreshold)
			return false;
		if (m_fScatteringVisibility != other.m_fScatteringVisibility)
			return false;
		if (!ArrayMatches(m_aSimulation, other.m_aSimulation) || !ArrayMatches(m_aSurface, other.m_aSurface) || !ArrayMatches(m_aVectors, other.m_aVectors))
			return false;
		if (m_ScatteringColor.R() != other.m_ScatteringColor.R() || m_ScatteringColor.G() != other.m_ScatteringColor.G()
			|| m_ScatteringColor.B() != other.m_ScatteringColor.B() || m_ScatteringColor.A() != other.m_ScatteringColor.A())
			return false;
		foreach (int i, int value : m_aIntegers)
		{
			if (value != other.m_aIntegers[i])
				return false;
		}
		foreach (int i, bool value : m_aBooleans)
		{
			if (value != other.m_aBooleans[i])
				return false;
		}
		return true;
	}

	protected static bool ArrayMatches(array<float> a, array<float> b)
	{
		if (a.Count() != b.Count())
			return false;
		foreach (int i, float value : a)
		{
			if (value != b[i])
				return false;
		}
		return true;
	}

	static float WrapDegrees(float angle)
	{
		return angle - 360 * Math.Floor(angle / 360);
	}

	static float ShortestAngleDelta(float from, float to)
	{
		float delta = WrapDegrees(to) - WrapDegrees(from);
		if (delta > 180)
			delta -= 360;
		else if (delta < -180)
			delta += 360;
		return delta;
	}
}

//! Writes sea values to the native ocean materials, skipping values they already hold.
class NS_SeaMaterialWriter
{
	protected ref array<float> m_aSimulationLast = {}, m_aSurfaceLast = {}, m_aVectorLast = {};
	protected ref array<int> m_aIntegerLast = {};
	protected ref array<bool> m_aBooleanLast = {};
	protected ref array<int> m_aOrder = {};
	protected ref Color m_LastColor;
	protected bool m_bColorWritten, m_bHasWritten;

	//! The materials start with these values. The scattering colour is always written once.
	void Seed(NS_SeaStateValues authored)
	{
		authored.SimulationValues(m_aSimulationLast);
		authored.SurfaceValues(m_aSurfaceLast);
		m_aIntegerLast.Copy(authored.m_aIntegers);
		m_aBooleanLast.Copy(authored.m_aBooleans);
		m_aVectorLast.Copy(authored.m_aVectors);
	}

	//! A grid change selects another simulation material; the surface keeps its written values.
	void SeedSimulation(NS_SeaStateValues authored)
	{
		authored.SimulationValues(m_aSimulationLast);
		m_aIntegerLast[0] = authored.m_aIntegers[0];
		m_aBooleanLast[0] = authored.m_aBooleans[0];
	}

	bool HasWritten() { return m_bHasWritten; }
	float GetWindAngle() { return m_aSimulationLast[NS_SeaStateValues.WIND_ANGLE]; }

	//! The Height Correction last written to the simulation material, or -1 before Seed.
	float GetHeightCorrection()
	{
		if (m_aSimulationLast.Count() <= NS_SeaStateValues.CORE_SIMULATION)
			return -1;
		return m_aSimulationLast[NS_SeaStateValues.CORE_SIMULATION];
	}

	bool WriteSimulation(Material material, NS_SeaStateValues values)
	{
		array<float> floats;
		values.SimulationValues(floats);
		bool complete = WriteFloats(material, NS_SeaStateValues.SIMULATION, NS_SeaStateValues.SIMULATION_BOUNDS, floats, m_aSimulationLast);
		return WriteDiscrete(material, values, true) && complete;
	}

	//! Everything on the surface material except the scattering colour.
	bool WriteSurface(Material material, NS_SeaStateValues values)
	{
		array<float> floats;
		values.SurfaceValues(floats);
		bool complete = WriteFloats(material, NS_SeaStateValues.SURFACE, NS_SeaStateValues.SURFACE_BOUNDS, floats, m_aSurfaceLast);
		complete = WriteDiscrete(material, values, false) && complete;
		return WriteVectors(material, values.m_aVectors) && complete;
	}

	bool WriteColor(Material material, Color colour)
	{
		if (m_bColorWritten && colour.R() == m_LastColor.R() && colour.G() == m_LastColor.G() && colour.B() == m_LastColor.B() && colour.A() == m_LastColor.A())
			return true;
		if (!SetColor(material, colour))
			return false;
		m_bColorWritten = true;
		m_LastColor = colour.Copy();
		m_bHasWritten = true;
		return true;
	}

	//! A colour this writer never wrote keeps the material's own value.
	void RestoreColor(Material material, Color colour)
	{
		if (m_bColorWritten)
			SetColor(material, colour);
	}

	// Move the prerequisite bound first, and reject a write if it would cross the
	// last acknowledged opposite bound.
	protected bool WriteFloats(Material material, array<string> names, array<int> bounds, array<float> values, array<float> last)
	{
		m_aOrder.Clear();
		for (int i = 0; i < values.Count(); i++)
			m_aOrder.Insert(i);
		for (int pair = 0; pair < bounds.Count(); pair += 2)
		{
			int first = Math.Min(bounds[pair], bounds[pair + 1]);
			int second = Math.Max(bounds[pair], bounds[pair + 1]);
			if (WriteSafe(bounds, first, values[first], last))
				continue;
			m_aOrder[first] = second;
			m_aOrder[second] = first;
		}
		bool complete = true;
		foreach (int index : m_aOrder)
		{
			if (last[index] == values[index])
				continue;
			if (!WriteSafe(bounds, index, values[index], last))
				complete = false;
			else if (material.GetParamIndex(names[index]) < 0 || !material.SetParam(names[index], values[index]))
				complete = Failed(names[index]);
			else
			{
				last[index] = values[index];
				m_bHasWritten = true;
			}
		}
		return complete;
	}

	protected static bool WriteSafe(array<int> bounds, int index, float value, array<float> last)
	{
		for (int pair = 0; pair < bounds.Count(); pair += 2)
		{
			if (index == bounds[pair])
				return value > last[bounds[pair + 1]];
			if (index == bounds[pair + 1])
				return value < last[bounds[pair]];
		}
		return true;
	}

	protected bool WriteDiscrete(Material material, NS_SeaStateValues values, bool simulation)
	{
		bool complete = true;
		foreach (int i, string key : NS_SeaStateValues.INTEGERS)
		{
			int value = values.m_aIntegers[i];
			if ((i == 0) != simulation || value == m_aIntegerLast[i])
				continue;
			if (material.GetParamIndex(key) < 0 || !material.SetParam(key, value))
				complete = Failed(key);
			else
			{
				m_aIntegerLast[i] = value;
				m_bHasWritten = true;
			}
		}
		foreach (int i, string key : NS_SeaStateValues.BOOLEANS)
		{
			bool value = values.m_aBooleans[i];
			if ((i == 0) != simulation || value == m_aBooleanLast[i])
				continue;
			if (material.GetParamIndex(key) < 0 || !material.SetParam(key, value))
				complete = Failed(key);
			else
			{
				m_aBooleanLast[i] = value;
				m_bHasWritten = true;
			}
		}
		return complete;
	}

	protected bool WriteVectors(Material material, array<float> vectors)
	{
		bool complete = true;
		foreach (int i, string key : NS_SeaStateValues.VECTORS)
		{
			int start = i * 4;
			bool changed;
			float value[4];
			for (int n = 0; n < 4; n++)
			{
				value[n] = vectors[start + n];
				if (value[n] != m_aVectorLast[start + n])
					changed = true;
			}
			if (!changed)
				continue;
			if (material.GetParamIndex(key) < 0 || !material.SetParam(key, value))
			{
				Print("NS_SEA could not write " + key, LogLevel.ERROR);
				complete = false;
				continue;
			}
			for (int n = 0; n < 4; n++)
				m_aVectorLast[start + n] = value[n];
		}
		return complete;
	}

	// Material.SetParam needs a fixed four-float array to preserve alpha and W.
	protected static bool SetColor(Material material, Color colour)
	{
		float rgba[4] = {colour.R(), colour.G(), colour.B(), colour.A()};
		return material.GetParamIndex("OceanScatteringColor") >= 0 && material.SetParam("OceanScatteringColor", rgba);
	}

	protected static bool Failed(string key)
	{
		Print("NS_SEA could not write " + key + "; leaving sea as authored", LogLevel.WARNING);
		return false;
	}
}
