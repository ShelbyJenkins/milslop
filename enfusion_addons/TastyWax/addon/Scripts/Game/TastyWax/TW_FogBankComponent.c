[ComponentEditorProps(category: "GameScripted/TastyWax/Smoke", description: "Distributes ground mist inside a closed polygon. Edit the outline with the Vector Tool.")]
class TW_FogBankComponentClass : ScriptComponentClass {}

class TW_FogBankComponent : ScriptComponent
{
	protected static const ResourceName EFFECT = "{C640000000000301}Particles/Smoke/Fog/TW_FogBank.ptc";
	protected static const int MAX_EMITTERS = 1024;

	[Attribute("20", UIWidgets.EditBox, "Distance between mist sources in metres. Larger spacing makes wider patches and thinner fog.", "1 200 1", category: "Fog")]
	protected float m_fEmitterSpacing;

	protected ref array<vector> m_aPositions = {};
	protected ref array<ParticleEffectEntity> m_aEffects = {};

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!SCR_Global.IsEditMode(owner) && !System.IsConsoleApp())
			GetGame().GetCallqueue().CallLater(Initialize);
	}

	protected void Initialize()
	{
		IEntity owner = GetOwner();
		if (!BuildLayout(owner))
		{
			PrintFormat("TW_FOG_BANK entity=%1 requires a closed polygon with area, positive spacing and at most %2 grid cells", owner, MAX_EMITTERS, level: LogLevel.ERROR);
			return;
		}
		foreach (vector position : m_aPositions)
		{
			ParticleEffectEntitySpawnParams params = new ParticleEffectEntitySpawnParams();
			params.TargetWorld = owner.GetWorld();
			params.Parent = owner;
			params.TransformMode = ETransformMode.WORLD;
			params.Transform[3] = position;
			params.UseFrameEvent = true;
			params.DeleteWhenStopped = false;
			params.Type = TW_FogPatchEntity;
			TW_FogPatchEntity effect = TW_FogPatchEntity.Cast(ParticleEffectEntity.SpawnParticleEffect(EFFECT, params));
			if (effect)
			{
				effect.SetSpacing(m_fEmitterSpacing);
				m_aEffects.Insert(effect);
			}
		}
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(Initialize);
		foreach (ParticleEffectEntity effect : m_aEffects)
		{
			if (effect && !effect.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(effect);
		}
		m_aEffects.Clear();
		super.OnDelete(owner);
	}

	protected bool BuildLayout(IEntity owner)
	{
		m_aPositions.Clear();
		PolylineShapeEntity shape = PolylineShapeEntity.Cast(owner);
		if (!shape || !shape.IsClosed() || m_fEmitterSpacing < 1)
			return false;
		array<vector> points = {};
		shape.GetPointsPositions(points);
		if (points.Count() < 3)
			return false;
		vector transform[4];
		owner.GetWorldTransform(transform);
		float scale = transform[0].Length();
		if (scale <= 0)
			return false;
		float spacing = m_fEmitterSpacing / scale;
		// Keep cell counts independent of replicated rotation rounding.
		vector minimum = points[0];
		vector maximum = minimum;
		for (int i = 0; i < points.Count(); i++)
		{
			minimum[0] = Math.Min(minimum[0], points[i][0]);
			minimum[2] = Math.Min(minimum[2], points[i][2]);
			maximum[0] = Math.Max(maximum[0], points[i][0]);
			maximum[2] = Math.Max(maximum[2], points[i][2]);
		}
		float area;
		for (int j = 0; j < points.Count(); j++)
		{
			vector a = points[j] - minimum;
			vector b = points[(j + 1) % points.Count()] - minimum;
			area += a[0] * b[2] - b[0] * a[2];
		}
		if (Math.AbsFloat(area) * scale * scale < 0.01)
			return false;
		int columns = Math.Max(1, Math.Ceil((maximum[0] - minimum[0]) / spacing - 0.0001));
		int rows = Math.Max(1, Math.Ceil((maximum[2] - minimum[2]) / spacing - 0.0001));
		if (columns > MAX_EMITTERS / rows)
			return false;
		float stepX = (maximum[0] - minimum[0]) / columns;
		float stepZ = (maximum[2] - minimum[2]) / rows;
		for (int x = 0; x < columns; x++)
		{
			for (int z = 0; z < rows; z++)
			{
				vector candidate = Vector(minimum[0] + (x + 0.5) * stepX, 0, minimum[2] + (z + 0.5) * stepZ);
				if (Math2D.IsPointInPolygonXZ(points, candidate))
					m_aPositions.Insert(candidate);
			}
		}
		// Boundary samples cover thin arms and polygons too small to contain a grid centre.
		for (int edge = 0; edge < points.Count() && m_aPositions.Count() < MAX_EMITTERS; edge++)
		{
			vector start = points[edge];
			vector end = points[(edge + 1) % points.Count()];
			start[1] = 0;
			end[1] = 0;
			int steps = Math.Max(1, Math.Ceil(vector.Distance(start, end) / spacing));
			for (int step = 0; step < steps && m_aPositions.Count() < MAX_EMITTERS; step++)
			{
				vector sample = vector.Lerp(start, end, step / (float)steps);
				bool covered = false;
				foreach (vector existing : m_aPositions)
				{
					existing[1] = 0;
					if (vector.DistanceSq(existing, sample) < spacing * spacing * 0.5625)
					{
						covered = true;
						break;
					}
				}
				if (!covered)
					m_aPositions.Insert(sample);
			}
		}
		for (int index = 0; index < m_aPositions.Count(); index++)
		{
			vector position = m_aPositions[index].Multiply4(transform);
			position[1] = SCR_TerrainHelper.GetTerrainY(position, owner.GetWorld(), true);
			m_aPositions[index] = position;
		}
		return !m_aPositions.IsEmpty();
	}

#ifdef WORKBENCH
	protected float m_fPreviewRefresh;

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
			return;
		m_fPreviewRefresh -= timeSlice;
		if (m_fPreviewRefresh <= 0)
		{
			BuildLayout(owner);
			m_fPreviewRefresh = 0.25;
		}
		foreach (vector position : m_aPositions)
			Shape.CreateCross(Color.WHITE, ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE, position + "0 0.3 0", 0.6);
	}
#endif
}

[EntityEditorProps(visible: false)]
class TW_FogPatchEntityClass : ParticleEffectEntityClass {}

class TW_FogPatchEntity : ParticleEffectEntity
{
	protected float m_fHalfExtent;

	void SetSpacing(float spacing)
	{
		m_fHalfExtent = spacing * 0.5;
		ApplyShape();
	}

	override void OnStateChanged(EParticleEffectState oldState, EParticleEffectState newState)
	{
		super.OnStateChanged(oldState, newState);
		// Play resets particle parameters.
		if (newState == EParticleEffectState.PLAYING && m_fHalfExtent > 0)
			ApplyShape();
	}

	protected void ApplyShape()
	{
		Particles particles = GetParticles();
		if (!particles)
			return;
		vector size;
		particles.GetParam(0, EmitterParam.SHAPE_SIZE, size);
		size[0] = m_fHalfExtent;
		size[2] = m_fHalfExtent;
		particles.SetParam(0, EmitterParam.SHAPE_SIZE, size);
	}
}
