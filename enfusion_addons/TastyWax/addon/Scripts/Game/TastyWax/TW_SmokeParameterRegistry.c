// Single source of truth for how every particle-emitter parameter crosses the
// TastyWax generation/runtime boundary.
//
// One capability table drives all four consumers so they can never disagree:
// - runtime profile capture (TW_SmokeProfileSnapshot reads the master PTC);
// - runtime mutation validation (TW_ChromaticSmokeEmitterComponent setters);
// - generated-resource projection (the Workbench plugin strips replayable
//   fields, so generated PTCs carry only their compile-time shell);
// - rebuild invalidation (a generated file only changes when a compile-time
//   field, the palette, or the layout changes, so runtime-only master edits
//   rebuild nothing).
//
// Storage classification rule: RUNTIME_REPLAYED requires proof, not an enum
// name. A parameter is only promoted once the serialized EmitterDef keyword,
// the EmitterParam member, and the value type are all known to correspond:
// GetParamOrig() must return the authored value with the correct type and
// SetParam() must reproduce the authored behavior on a generated effect.
// Anything unproven stays COMPILE_TIME: it keeps working through the
// serialized copy, at the cost of file size only.
//
// Serialized EmitterDef properties that never appear in this registry are
// compile-time by definition: generation copies them verbatim because the
// runtime Particles API cannot restore them. The complete EmitterParam
// surface (35 members) was surveyed empirically on 2026-08-27; ShapeType,
// MaxNum, Material, the Alpha/Size/RotationSpeed lifecycle curves,
// LodMin/LodMax, AnimFPS, AngularFadeOutStart/End, the WindInfluence float,
// and ParentVelRelToAir have no runtime member and cannot be replayed.

enum TW_ESmokeParamStorage
{
	// Verified GetParamOrig/SetParam round trip. Captured from the master at
	// runtime and replayed onto every generated effect, therefore stripped
	// from the generated PTC files.
	RUNTIME_REPLAYED,
	// No runtime API, or an unverified serialized-name/EmitterParam mapping.
	// Serialized into every generated PTC.
	COMPILE_TIME,
	// TastyWax writes its own value during generation: the palette color
	// curve and the zero bootstrap birth rate.
	TASTYWAX_OWNED
}

class TW_SmokeParameterCapability
{
	protected string m_sContainerProperty;
	protected bool m_bHasRuntimeParam;
	protected EmitterParam m_eRuntimeParam;
	protected TW_ESmokeOverrideType m_eValueType;
	protected TW_ESmokeParamStorage m_eStorage;

	void TW_SmokeParameterCapability(
		string containerProperty,
		bool hasRuntimeParam,
		EmitterParam runtimeParam,
		TW_ESmokeOverrideType valueType,
		TW_ESmokeParamStorage storage)
	{
		m_sContainerProperty = containerProperty;
		m_bHasRuntimeParam = hasRuntimeParam;
		m_eRuntimeParam = runtimeParam;
		m_eValueType = valueType;
		m_eStorage = storage;
	}

	string GetContainerProperty() { return m_sContainerProperty; }
	bool HasRuntimeParam() { return m_bHasRuntimeParam; }
	EmitterParam GetRuntimeParam() { return m_eRuntimeParam; }
	TW_ESmokeOverrideType GetValueType() { return m_eValueType; }
	TW_ESmokeParamStorage GetStorage() { return m_eStorage; }
}

class TW_SmokeParameterRegistry
{
	protected static ref array<ref TW_SmokeParameterCapability> s_aCapabilities;

	static array<ref TW_SmokeParameterCapability> GetAll()
	{
		EnsureBuilt();
		return s_aCapabilities;
	}

	// Parameters the runtime profile snapshot captures from the master PTC.
	// Every runtime-capable parameter is captured, including the ones still
	// serialized into generated files: replaying an identical value is
	// harmless, and captured values are the only source once a property is
	// promoted to RUNTIME_REPLAYED.
	static int GetCaptureParameters(
		notnull array<ref TW_SmokeParameterCapability> outParameters)
	{
		EnsureBuilt();
		int initialCount = outParameters.Count();
		foreach (TW_SmokeParameterCapability capability : s_aCapabilities)
		{
			if (!capability.HasRuntimeParam())
				continue;
			// The birth rate is TastyWax-owned: the snapshot records it
			// separately and the component drives it explicitly.
			if (capability.GetStorage() == TW_ESmokeParamStorage.TASTYWAX_OWNED)
				continue;
			outParameters.Insert(capability);
		}
		return outParameters.Count() - initialCount;
	}

	// Replaces the former blanket "everything except CURRENT_TIME and
	// ACTIVE_PARTICLES is writable" assumption: only parameters this registry
	// knows to be runtime-capable accept caller overrides.
	static bool IsRuntimeWritable(EmitterParam param)
	{
		EnsureBuilt();
		foreach (TW_SmokeParameterCapability capability : s_aCapabilities)
		{
			if (capability.HasRuntimeParam()
				&& capability.GetRuntimeParam() == param)
				return true;
		}
		return false;
	}

	// Serialized EmitterDef property names generation removes from every
	// generated PTC because the runtime replay restores them from the master.
	static int GetGeneratedStrippedProperties(notnull array<string> outNames)
	{
		EnsureBuilt();
		int initialCount = outNames.Count();
		foreach (TW_SmokeParameterCapability capability : s_aCapabilities)
		{
			if (capability.GetStorage() != TW_ESmokeParamStorage.RUNTIME_REPLAYED)
				continue;
			string containerProperty = capability.GetContainerProperty();
			if (!containerProperty.IsEmpty())
				outNames.Insert(containerProperty);
		}
		return outNames.Count() - initialCount;
	}

	protected static void EnsureBuilt()
	{
		if (s_aCapabilities)
			return;
		s_aCapabilities = {};

		// --- Runtime replayable: serialized keyword, EmitterParam member and
		// value type all correspond, verified empirically on 2026-08-27 by
		// authoring distinctive master values and reading every EmitterParam
		// member back through GetParamOrig. Stripped from generated PTCs.
		//
		// Capture and replay both use engine units: SIZE is halved and
		// CONEANGLE and AVELOCITY use radians.
		AddReplayedVector("ConeAngle", EmitterParam.CONEANGLE);
		AddReplayedVector("Offset", EmitterParam.EMITOFFSET);
		AddReplayedFloat("Velocity", EmitterParam.VELOCITY);
		AddReplayedFloat("VelocityRND", EmitterParam.VELOCITY_RND);
		AddReplayedFloat("SizeMultiplier", EmitterParam.SIZE);
		AddReplayedFloat("SizeRND", EmitterParam.SIZE_RND);
		AddReplayedFloat("RotMultiplier", EmitterParam.AVELOCITY);
		AddReplayedFloat("Lifetime", EmitterParam.LIFETIME);
		AddReplayedFloat("LifetimeRND", EmitterParam.LIFETIME_RND);
		AddReplayedFloat("AirResistance", EmitterParam.AIR_RESISTANCE);
		AddReplayedFloat("AirResistanceRND", EmitterParam.AIR_RESISTANCE_RND);
		AddReplayedFloat("GravityMultiply", EmitterParam.GRAVITY_SCALE);
		AddReplayedFloat("GravityMultiplyRND", EmitterParam.GRAVITY_SCALE_RND);
		AddReplayedFloat("BirthRateRND", EmitterParam.BIRTH_RATE_RND);
		AddReplayedFloat("EmittingTime", EmitterParam.EMITTING_TIME);
		// Local-space rendering must be established when the resource loads.
		// SetParam changes simulation state without rebuilding that render state.
		AddCompileTimeBoolean(EmitterParam.LOCAL_TRANSFORM);
		AddReplayedBoolean("Repeat", EmitterParam.REPEAT);
		AddReplayedBoolean("RandomAngle", EmitterParam.RANDOM_ANGLE);
		AddReplayedBoolean("RandomRotDir", EmitterParam.RANDOM_ROT);
		AddReplayedBoolean("AnimOnce", EmitterParam.ANIM_ONCE);
		AddReplayedBoolean("LifetimeByAnim", EmitterParam.LIFETIME_BY_ANIM);
		AddReplayedBoolean("RandomFrame", EmitterParam.RAND_FRAME);

		// --- Runtime-capable but kept compile-time. Findings from the same
		// survey:
		// WIND is a boolean (wind on/off): the float read fails and the bool
		//   read returns true for any authored WindInfluence > 0. The 0..1
		//   "WindInfluence" float has NO EmitterParam member and must stay
		//   serialized.
		// VELOCITY_AFFECT is NOT "ParentVelRelToAir" (authored 1, read 0);
		//   its serialized keyword is unknown.
		// STRETCH defaults to 1 and is probably "StretchMultiplier", but no
		//   master authors it, so the mapping is unproven.
		// SPRING, SCALE_X/Y, CENTER_X/Y, MAX_LV: serialized keywords unknown;
		//   no master authors them.
		AddCompileTimeFloat(EmitterParam.VELOCITY_AFFECT);
		AddCompileTimeFloat(EmitterParam.STRETCH);
		AddCompileTimeFloat(EmitterParam.SPRING);
		AddCompileTimeFloat(EmitterParam.SCALE_X);
		AddCompileTimeFloat(EmitterParam.SCALE_Y);
		AddCompileTimeFloat(EmitterParam.CENTER_X);
		AddCompileTimeFloat(EmitterParam.CENTER_Y);
		AddCompileTimeFloat(EmitterParam.MAX_LV);
		AddCompileTimeBoolean(EmitterParam.WIND);
		// A Box baked without dimensions emits at its origin even after SetParam
		// stores the correct half-extents. Keep the dimensions in each swatch.
		s_aCapabilities.Insert(new TW_SmokeParameterCapability(
			"ShapeSize",
			true,
			EmitterParam.SHAPE_SIZE,
			TW_ESmokeOverrideType.VECTOR,
			TW_ESmokeParamStorage.COMPILE_TIME
		));

		// --- TastyWax-owned.
		// BirthRate: generated files carry a zero bootstrap so a freshly
		// spawned effect cannot emit engine-default particles before the
		// master profile is replayed; the runtime drives the real rate.
		s_aCapabilities.Insert(new TW_SmokeParameterCapability(
			"BirthRate",
			true,
			EmitterParam.BIRTH_RATE,
			TW_ESmokeOverrideType.FLOAT,
			TW_ESmokeParamStorage.TASTYWAX_OWNED
		));
		// Color lifecycle curve: no runtime API; generation writes the fixed
		// palette color into every generated PTC.
		s_aCapabilities.Insert(new TW_SmokeParameterCapability(
			"Color",
			false,
			EmitterParam.BIRTH_RATE,
			TW_ESmokeOverrideType.FLOAT,
			TW_ESmokeParamStorage.TASTYWAX_OWNED
		));
	}

	protected static void AddReplayedFloat(string containerProperty, EmitterParam param)
	{
		s_aCapabilities.Insert(new TW_SmokeParameterCapability(
			containerProperty,
			true,
			param,
			TW_ESmokeOverrideType.FLOAT,
			TW_ESmokeParamStorage.RUNTIME_REPLAYED
		));
	}

	protected static void AddReplayedVector(string containerProperty, EmitterParam param)
	{
		s_aCapabilities.Insert(new TW_SmokeParameterCapability(
			containerProperty,
			true,
			param,
			TW_ESmokeOverrideType.VECTOR,
			TW_ESmokeParamStorage.RUNTIME_REPLAYED
		));
	}

	protected static void AddReplayedBoolean(string containerProperty, EmitterParam param)
	{
		s_aCapabilities.Insert(new TW_SmokeParameterCapability(
			containerProperty,
			true,
			param,
			TW_ESmokeOverrideType.BOOLEAN,
			TW_ESmokeParamStorage.RUNTIME_REPLAYED
		));
	}

	protected static void AddCompileTimeFloat(EmitterParam param)
	{
		s_aCapabilities.Insert(new TW_SmokeParameterCapability(
			"",
			true,
			param,
			TW_ESmokeOverrideType.FLOAT,
			TW_ESmokeParamStorage.COMPILE_TIME
		));
	}

	protected static void AddCompileTimeBoolean(EmitterParam param)
	{
		s_aCapabilities.Insert(new TW_SmokeParameterCapability(
			"",
			true,
			param,
			TW_ESmokeOverrideType.BOOLEAN,
			TW_ESmokeParamStorage.COMPILE_TIME
		));
	}
}
