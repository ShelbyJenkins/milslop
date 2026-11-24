//! Cosmetic ocean entry response selected by the contacted ocean's game material.
class PM_AnchorWaterEntryEffect
{
	static ResourceName ResolveParticle(BaseWorld world, vector surfacePosition)
	{
		if (!world || !world.IsOcean())
			return ResourceName.Empty;

		float baseHeight = world.GetOceanBaseHeight();
		TraceParam trace = new TraceParam();
		trace.Flags = TraceFlags.OCEAN;
		trace.Start = Vector(surfacePosition[0], Math.Max(surfacePosition[1], baseHeight) + 1, surfacePosition[2]);
		trace.End = Vector(surfacePosition[0], Math.Min(surfacePosition[1], baseHeight) - 1, surfacePosition[2]);
		if (world.TraceMove(trace, null) >= 1 || !trace.SurfaceProps)
			return ResourceName.Empty;

		BaseContainer material = trace.SurfaceProps;
		BaseContainer collision;
		while (material)
		{
			collision = material.GetObject("CollisionInfo");
			if (collision || material.IsVariableSetDirectly("CollisionInfo"))
				break;
			material = material.GetAncestor();
		}
		if (!collision)
			return ResourceName.Empty;

		ResourceName particle;
		if (!collision.Get("ParticleEffect", particle))
			return ResourceName.Empty;
		return particle;
	}

	static ParticleEffectEntity Play(BaseWorld world, vector surfacePosition)
	{
		if (System.IsConsoleApp())
			return null;
		ResourceName particle = ResolveParticle(world, surfacePosition);
		if (particle.IsEmpty())
			return null;

		ParticleEffectEntitySpawnParams params = new ParticleEffectEntitySpawnParams();
		params.TargetWorld = world;
		params.TransformMode = ETransformMode.WORLD;
		params.Transform[3] = surfacePosition;
		params.UseFrameEvent = true;
		params.UseParentAsVelocitySource = false;
		return ParticleEffectEntity.SpawnParticleEffect(particle, params);
	}
}
