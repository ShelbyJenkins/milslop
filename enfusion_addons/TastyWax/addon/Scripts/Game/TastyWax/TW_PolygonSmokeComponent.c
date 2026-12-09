[ComponentEditorProps(visible: false)]
class TW_PolygonSmokeBaseComponentClass : ScriptComponentClass {}

class TW_PolygonSmokeBaseComponent : ScriptComponent
{
	protected static const ResourceName PALETTE_MANIFEST = "{A0801741DC4A7003}Configs/Smoke/TW_AmbientSmokeStaticColorSmokes.conf";
	protected static const int MAX_SOURCES = 128;
	protected static const int SOURCES_PER_BATCH = 4;
	protected static const float M18_MAIN_SIZE = 11;
	protected static const float M18_SIZE_RND = 5;
	protected static ref TW_StaticColorSmokeManifest s_Palette;
	protected static bool s_bTriedPalette;

	[Attribute("8", UIWidgets.EditBox, "Target spacing in metres. Fits 3 to 128 sources evenly around the outline.", "1 1000 1", category: "Smoke")]
	protected float m_fDistance;

	[Attribute("1", UIWidgets.Slider, "HSV saturation, fitted to the smoke palette. Zero uses the grayscale palette.", "0 1 0.01", category: "Smoke")]
	protected float m_fSaturation;

	[Attribute("1", UIWidgets.Slider, "HSV brightness, fitted to the smoke palette.", "0 1 0.01", category: "Smoke")]
	protected float m_fValue;

	[Attribute("11", UIWidgets.EditBox, "PTC SizeMultiplier for Main. Far scales proportionally.", "0 inf 0.1", category: "Particles")]
	protected float m_fSizeMultiplier;

	[Attribute("5", UIWidgets.EditBox, "PTC SizeRND for both layers.", "0 inf 0.1", category: "Particles")]
	protected float m_fSizeRnd;

	[Attribute("0", UIWidgets.EditBox, "PTC GravityMultiply. Negative values make smoke rise.", category: "Particles")]
	protected float m_fGravityMultiply;

	[Attribute("0", UIWidgets.EditBox, "PTC GravityMultiplyRND. Random variation in gravity per particle.", category: "Particles")]
	protected float m_fGravityMultiplyRnd;

	[Attribute("1", UIWidgets.EditBox, "PTC Velocity in metres per second.", category: "Particles")]
	protected float m_fVelocity;

	[Attribute("0.3", UIWidgets.EditBox, "PTC VelocityRND in metres per second.", category: "Particles")]
	protected float m_fVelocityRnd;

	[Attribute("0", UIWidgets.EditBox, "Seconds after the scenario or owning match starts to begin emission. Zero starts immediately.", "0 inf 0.1", category: "Playback")]
	protected float m_fStartTime;

	[Attribute("0", UIWidgets.EditBox, "Seconds after the scenario or owning match starts to cease emission. Zero emits continuously.", "0 inf 0.1", category: "Playback")]
	protected float m_fStopTime;

	protected ref array<vector> m_aPositions = {};
	protected ref TW_StaticSmokeHueRing m_Ring;
	protected ref array<ParticleEffectEntity> m_aEffects = {};
	protected float m_fPlaybackStart;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (GetGame() && !SCR_Global.IsEditMode(owner))
			GetGame().GetCallqueue().CallLater(Initialize);
	}

	protected void Initialize()
	{
		StartPlayback(0);
	}

	protected void StartPlayback(float startedAt)
	{
		if (!PrepareLayout() || System.IsConsoleApp())
			return;
		m_fPlaybackStart = startedAt;
		BeginPlayback();
	}

	protected bool PrepareLayout()
	{
		IEntity owner = GetOwner();
		string error = BuildLayout(owner);
		if (error.IsEmpty())
			return true;
		PrintFormat("TW_PolygonSmoke %1 at %2: %3", owner.GetName(), owner.GetOrigin(), error, level: LogLevel.ERROR);
		return false;
	}

	protected float GetElapsedSeconds()
	{
		ChimeraWorld world = GetOwner().GetWorld();
		WorldTimestamp worldStart;
		return world.GetServerTimestamp().DiffSeconds(worldStart) - m_fPlaybackStart;
	}

	protected int GetDelayMs(float remainingSeconds)
	{
		return Math.Max(1, Math.Ceil(Math.Min(remainingSeconds, 3600) * 1000));
	}

	protected void BeginPlayback()
	{
		float elapsed = GetElapsedSeconds();
		if (m_fStopTime > 0 && elapsed >= m_fStopTime)
			return;
		if (elapsed < m_fStartTime)
		{
			GetGame().GetCallqueue().CallLater(BeginPlayback, GetDelayMs(m_fStartTime - elapsed), false);
			return;
		}

		if (m_fStopTime > 0)
			GetGame().GetCallqueue().CallLater(StopSources, GetDelayMs(m_fStopTime - elapsed), false);
		StartSources(0);
	}

	protected void StartSources(int start)
	{
		if (m_fStopTime > 0 && GetElapsedSeconds() >= m_fStopTime)
			return;

		ParticleEffectEntitySpawnParams params = new ParticleEffectEntitySpawnParams();
		params.TargetWorld = GetOwner().GetWorld();
		params.TransformMode = ETransformMode.WORLD;
		int end = Math.Min(start + SOURCES_PER_BATCH, m_aPositions.Count());
		for (int index = start; index < end; index++)
		{
			params.Transform[3] = m_aPositions[index];
			ResourceName swatch = s_Palette.GetOutputResource(m_Ring.GetResourceIndex(index));
			ParticleEffectEntity effect = ParticleEffectEntity.SpawnParticleEffect(swatch, params);
			if (!effect)
				continue;
			Particles particles = effect.GetParticles();
			if (!particles)
			{
				SCR_EntityHelper.DeleteEntityAndChildren(effect);
				continue;
			}
			ApplyParticleSettings(particles);
			m_aEffects.Insert(effect);
		}
		if (end < m_aPositions.Count())
			GetGame().GetCallqueue().CallLater(StartSources, 1, false, end);
		else if (m_aEffects.Count() != end)
			PrintFormat("TW_PolygonSmoke %1 started %2 of %3 sources", GetOwner().GetName(), m_aEffects.Count(), end, level: LogLevel.WARNING);
	}

	protected void ApplyParticleSettings(notnull Particles particles)
	{
		particles.MultParam(-1, EmitterParam.SIZE, m_fSizeMultiplier / M18_MAIN_SIZE);
		particles.MultParam(-1, EmitterParam.SIZE_RND, m_fSizeRnd / M18_SIZE_RND);
		particles.SetParam(-1, EmitterParam.GRAVITY_SCALE, m_fGravityMultiply);
		particles.SetParam(-1, EmitterParam.GRAVITY_SCALE_RND, m_fGravityMultiplyRnd);
		particles.SetParam(-1, EmitterParam.VELOCITY, m_fVelocity);
		particles.SetParam(-1, EmitterParam.VELOCITY_RND, m_fVelocityRnd);
		// The source position already includes Offset so visibility and LOD follow the emission.
		particles.SetParam(-1, EmitterParam.EMITOFFSET, vector.Zero);
	}

	protected void StopSources()
	{
		float remaining = m_fStopTime - GetElapsedSeconds();
		if (remaining > 0)
		{
			GetGame().GetCallqueue().CallLater(StopSources, GetDelayMs(remaining), false);
			return;
		}
		GetGame().GetCallqueue().Remove(StartSources);
		foreach (ParticleEffectEntity effect : m_aEffects)
		{
			if (effect && !effect.IsDeleted())
			{
				effect.SetUseFrameEvent(true);
				effect.StopEmission();
			}
		}
	}

	protected void StopPlayback()
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(BeginPlayback);
			GetGame().GetCallqueue().Remove(StartSources);
			GetGame().GetCallqueue().Remove(StopSources);
		}
		foreach (ParticleEffectEntity effect : m_aEffects)
		{
			if (effect && !effect.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(effect);
		}
		m_aEffects.Clear();
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(Initialize);
		StopPlayback();
		super.OnDelete(owner);
	}

	protected string ApplyPlacementOffsets(notnull array<vector> outline, out vector sourceOffset);

	protected string BuildLayout(IEntity owner)
	{
		m_aPositions.Clear();
		m_Ring = null;
		PolylineShapeEntity shape = PolylineShapeEntity.Cast(owner);
		if (!shape || !shape.IsClosed() || shape.GetPointCount() < 3)
			return "Draw a closed polygon with at least three points.";
		if (!(m_fDistance >= 1 && m_fDistance < float.MAX))
			return "Distance must be finite and at least one metre.";
		if (!(m_fStartTime >= 0 && m_fStartTime < float.MAX)
			|| !(m_fStopTime == 0 || (m_fStopTime > m_fStartTime && m_fStopTime < float.MAX)))
			return "Start Time must be zero or later. Stop Time must be zero or later than Start Time.";
		if (!(m_fSizeMultiplier >= 0 && m_fSizeMultiplier < float.MAX && m_fSizeRnd >= 0 && m_fSizeRnd < float.MAX))
			return "Size Multiplier and Size RND must be nonnegative and finite.";
		if (!(Math.AbsFloat(m_fGravityMultiply) < float.MAX && Math.AbsFloat(m_fGravityMultiplyRnd) < float.MAX
			&& Math.AbsFloat(m_fVelocity) < float.MAX && Math.AbsFloat(m_fVelocityRnd) < float.MAX))
			return "Gravity and velocity must be finite.";

		array<vector> points = {};
		shape.GetPointsPositions(points);
		vector transform[4];
		owner.GetWorldTransform(transform);
		vector pivot = points[0];
		vector origin = pivot.Multiply4(transform);
		for (int i = 0; i < points.Count(); i++)
		{
			vector point = (points[i] - pivot).Multiply3(transform);
			point[1] = 0;
			points[i] = point;
		}

		vector sourceOffset;
		string error = ApplyPlacementOffsets(points, sourceOffset);
		if (!error.IsEmpty())
			return error;

		array<float> lengths = {};
		float perimeter;
		float twiceArea;
		foreach (int index, vector start : points)
		{
			vector end = points[(index + 1) % points.Count()];
			float length = vector.Distance(start, end);
			lengths.Insert(length);
			perimeter += length;
			twiceArea += start[0] * end[2] - end[0] * start[2];
		}
		if (!(Math.AbsFloat(twiceArea) >= 0.02) || !(perimeter < float.MAX))
			return "The polygon needs an enclosed area.";

		// Keep whole source counts stable under transform rounding.
		int count = Math.Ceil(Math.Clamp(perimeter / m_fDistance - 0.0001, 3.0, MAX_SOURCES));
		if (!s_bTriedPalette)
		{
			s_bTriedPalette = true;
			string reason;
			s_Palette = TW_StaticColorSmokeManifest.Load(PALETTE_MANIFEST, reason);
		}
		if (!s_Palette || s_Palette.GetPaletteDefinition().IsEmpty())
			return "The Tasty Wax smoke manifest needs a valid palette.";
		m_Ring = TW_StaticSmokePalette.SelectHueRing(m_fSaturation, m_fValue, count, s_Palette.GetPaletteDefinition());
		if (!m_Ring || !m_Ring.IsValid())
			return "The Tasty Wax smoke palette is unavailable.";

		BaseWorld world = owner.GetWorld();
		float spacing = perimeter / count;
		int index;
		float edgeStart;
		foreach (int edge, float length : lengths)
		{
			float edgeEnd = edgeStart + length;
			while (index < count && index * spacing < edgeEnd)
			{
				float fraction = (index * spacing - edgeStart) / length;
				vector position = origin + vector.Lerp(points[edge], points[(edge + 1) % points.Count()], fraction);
				position[1] = SCR_TerrainHelper.GetTerrainY(position, world, true);
				m_aPositions.Insert(position + sourceOffset);
				index++;
			}
			edgeStart = edgeEnd;
		}
		return "";
	}

#ifdef WORKBENCH
	protected float m_fPreviewRefresh;
	protected string m_sPreviewError;

	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_VISIBLE;
	}

	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		if (!SCR_Global.IsEditMode())
			return;
		WorldEditorAPI api = GetOwner()._WB_GetEditorAPI();
		if (!api || !api.IsEntitySelectedAsMain(api.EntityToSource(owner)))
		{
			m_fPreviewRefresh = 0;
			return;
		}
		m_fPreviewRefresh -= timeSlice;
		if (m_fPreviewRefresh <= 0)
		{
			m_sPreviewError = BuildLayout(owner);
			m_fPreviewRefresh = 0.25;
		}
		if (!m_sPreviewError.IsEmpty())
		{
			vector position = owner.GetOrigin();
			DebugTextWorldSpace.Create(owner.GetWorld(), m_sPreviewError, DebugTextFlags.ONCE | DebugTextFlags.CENTER | DebugTextFlags.FACE_CAMERA,
				position[0], position[1] + 2, position[2], 14, 0xFFFF5050, 0xD0000000);
			return;
		}
		foreach (int index, vector position : m_aPositions)
		{
			int red, green, blue;
			m_Ring.GetRGB255(index, red, green, blue);
			Shape.CreateCross(ARGB(255, red, green, blue), ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE, position + "0 0.3 0", 0.8);
		}
	}
#endif
}

[ComponentEditorProps(category: "GameScripted/TastyWax/Smoke", description: "Lays a rainbow of ambient smoke around a closed polygon. Edit the outline with the Vector Tool.")]
class TW_PolygonSmokeComponentClass : TW_PolygonSmokeBaseComponentClass {}

class TW_PolygonSmokeComponent : TW_PolygonSmokeBaseComponent
{
	[Attribute("0 0 0.1", UIWidgets.Coords, "PTC Offset from each source in metres along the world axes. Y is up.", category: "Particles")]
	protected vector m_vOffset;

	override protected string ApplyPlacementOffsets(notnull array<vector> outline, out vector sourceOffset)
	{
		if (!(m_vOffset.LengthSq() < float.MAX))
			return "Offset must be finite.";
		sourceOffset = m_vOffset;
		return "";
	}
}
