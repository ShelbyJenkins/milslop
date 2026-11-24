// Preserve native surface selection; only replace blast materials that cannot receive lights.
class TW_MortarBlastContactComponentClass : SCR_ParticleContactComponentClass {}
class TW_MortarBlastContactComponent : SCR_ParticleContactComponent
{
	override void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		ClearEventMask(owner, EntityEvent.CONTACT);
		GameMaterial material = contact.Material2;
		if (!material)
			return;
		ParticleEffectInfo info = material.GetParticleEffectInfo();
		if (!info)
			return;
		ResourceName effect = LitVariant(info.GetBlastResource(5));
		if (effect.IsEmpty())
			return;
		ParticleEffectEntitySpawnParams params = new ParticleEffectEntitySpawnParams();
		params.TargetWorld = owner.GetWorld();
		params.TransformMode = ETransformMode.WORLD;
		params.UseFrameEvent = true;
		params.Transform[3] = contact.Position;
		ParticleEffectEntity.SpawnParticleEffect(effect, params);
	}

	static ResourceName LitVariant(ResourceName effect)
	{
		if (effect.Contains("Particles/Weapon/Blast_Mortar_Default.ptc"))
			return "{C67A300000000001}Particles/Mortars/TW_Blast_Mortar_Default.ptc";
		if (effect.Contains("Particles/Weapon/Blast_Mortar_Dirt.ptc"))
			return "{C67A300000000002}Particles/Mortars/TW_Blast_Mortar_Dirt.ptc";
		if (effect.Contains("Particles/Weapon/Blast_Mortar_Sand.ptc"))
			return "{C67A300000000003}Particles/Mortars/TW_Blast_Mortar_Sand.ptc";
		if (effect.Contains("Particles/Weapon/Blast_Mortar_Snow.ptc"))
			return "{C67A300000000004}Particles/Mortars/TW_Blast_Mortar_Snow.ptc";
		if (effect.Contains("Particles/Weapon/Blast_Mortar_Solid.ptc"))
			return "{C67A300000000005}Particles/Mortars/TW_Blast_Mortar_Solid.ptc";
		return effect;
	}
}
