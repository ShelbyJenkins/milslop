// Internal one-shot impact cloud. Only its initial color and start timestamp
// replicate; there are no start/stop or recolor controls after deployment.
[ComponentEditorProps(category: "GameScripted/TastyWax", description: "Finite replicated smoke cloud created by a TastyWax mortar impact.")]
class TW_MortarSmokeCloudComponentClass : ScriptComponentClass {}

class TW_MortarSmokeCloudComponent : ScriptComponent
{
	protected static const ResourceName PREFAB = "{C643000000000014}Prefabs/Smoke/Parts/TW_MortarSmokeCloud.et";
	[RplProp()]
	protected int m_iColor = 0xFFFFFF;
	[RplProp()]
	protected WorldTimestamp m_StartedAt;
	[RplProp(onRplName: "QueuePlayback")]
	protected bool m_bConfigured;
	protected TW_ChromaticSmokeEmitterComponent m_Emitter;
	protected bool m_bStarted;

	static IEntity Spawn(vector position, int color)
	{
		if (!GetGame() || !GetGame().GetWorld() || Replication.IsClient())
			return null;
		Resource resource = Resource.Load(PREFAB);
		if (!resource || !resource.IsValid())
			return null;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		params.Transform[3] = position;
		IEntity source = GetGame().SpawnEntityPrefab(resource, GetGame().GetWorld(), params);
		if (!source)
			return null;
		TW_MortarSmokeCloudComponent cloud = TW_MortarSmokeCloudComponent.Cast(source.FindComponent(TW_MortarSmokeCloudComponent));
		if (!cloud)
		{
			RplComponent.DeleteRplEntity(source, false);
			return null;
		}
		cloud.Configure(color);
		return source;
	}

	protected void Configure(int color)
	{
		m_iColor = color;
		ChimeraWorld world = GetOwner().GetWorld();
		m_StartedAt = world.GetServerTimestamp();
		m_bConfigured = true;
		Replication.BumpMe();
		QueuePlayback();
	}

	protected void QueuePlayback()
	{
		if (!GetGame() || m_bStarted)
			return;
		GetGame().GetCallqueue().Remove(BeginPlayback);
		GetGame().GetCallqueue().CallLater(BeginPlayback, 0, false);
	}

	protected void BeginPlayback()
	{
		if (!m_bConfigured || m_bStarted || !m_Emitter)
			return;
		if (!m_Emitter.IsInitialized())
		{
			GetGame().GetCallqueue().CallLater(BeginPlayback, 100, false);
			return;
		}
		m_bStarted = true;
		ChimeraWorld world = GetOwner().GetWorld();
		float age = Math.Max(0, world.GetServerTimestamp().DiffSeconds(m_StartedAt));
		// Derive the finite budget from the same native profiles used to play
		// the cloud. Late subscribers never receive a fresh full-length burn.
		array<ResourceName> members = {};
		m_Emitter.GetCompositionMembers(members);
		float maxAge;
		foreach (ResourceName member : members)
		{
			TW_SmokeProfileSnapshot profile = TW_SmokeProfileCache.GetOrCreate(member, GetOwner().GetWorld());
			if (profile && profile.GetEmitterCount() > 0)
				maxAge = Math.Max(maxAge, profile.GetFloat(0, EmitterParam.EMITTING_TIME)
					+ profile.GetFloat(0, EmitterParam.LIFETIME) + profile.GetFloat(0, EmitterParam.LIFETIME_RND));
		}
		if (age >= maxAge)
			return;
		m_Emitter.SetColorRGB((m_iColor >> 16) & 255, (m_iColor >> 8) & 255, m_iColor & 255);
		if (!m_Emitter.StartEmission())
			return;
		if (age > 0)
		{
			array<ParticleEffectEntity> effects = {};
			m_Emitter.GetActiveEffects(effects);
			foreach (ParticleEffectEntity effect : effects)
				if (effect.GetParticles())
					effect.GetParticles().SimulateMultiStep(age, 30);
		}
	}

	protected void CheckFinished()
	{
		if (!m_bStarted || !m_Emitter || m_Emitter.IsEmissionRequested() || m_Emitter.GetMaterializedEffectCount() > 0)
			return;
		RplComponent.DeleteRplEntity(GetOwner(), false);
	}

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Emitter = TW_ChromaticSmokeEmitterComponent.Cast(owner.FindComponent(TW_ChromaticSmokeEmitterComponent));
		QueuePlayback();
		RplComponent replication = RplComponent.Cast(owner.FindComponent(RplComponent));
		if (!Replication.IsClient() && (!replication || !replication.IsProxy()))
			GetGame().GetCallqueue().CallLater(CheckFinished, 500, true);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(BeginPlayback);
			GetGame().GetCallqueue().Remove(CheckFinished);
		}
		m_Emitter = null;
		super.OnDelete(owner);
	}
}
