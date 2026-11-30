[ComponentEditorProps(category: "GameScripted/Localized Low Gravity/Testing", description: "Optional collision experiment: spawns a heavy crate and gives that crate an initial velocity. NEVER applies an impulse to the target or commands a rope break.")]
class LLG_ImpactLauncherComponentClass : ScriptComponentClass {}

class LLG_ImpactLauncherComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Opt-in stress shot. Native collision damage can destroy the target; leave off for normal rope tuning.")]
	protected bool m_bEnabled;
	[Attribute("8", UIWidgets.EditBox)]
	protected float m_fDelay;
	[Attribute("LLG_FloatingBoat", UIWidgets.EditBox, "Target used only to locate launch position. Empty uses launcher's origin.")]
	protected string m_sTargetName;
	[Attribute("-12 2 0", UIWidgets.EditBox, "Launch displacement from target OR launcher, in world axes.")]
	protected vector m_vLaunchOffset;
	[Attribute("6 0 0", UIWidgets.EditBox, "Initial velocity of the 3000 kg projectile, m/s. Even a slow shot can cause native damage.")]
	protected vector m_vVelocity;
	protected float m_Time;
	protected bool m_Fired;
	override void OnPostInit(IEntity owner)
	{
		SetEventMask(owner, EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_bEnabled || m_Fired || SCR_Global.IsEditMode() || !LLG_PhysicsAuthority.CanSimulate(owner))
			return;
		m_Time += timeSlice;
		if (m_Time < m_fDelay)
			return;
		vector origin = owner.GetOrigin();
		if (!m_sTargetName.IsEmpty())
		{
			IEntity target = owner.GetWorld().FindEntityByName(m_sTargetName);
			if (!target)
				return;
			origin = target.GetOrigin();
		}
		Resource resource = Resource.Load("{BE0749368A52CD1F}Prefabs/Testing/LLG_ImpactCrate.et");
		if (!resource || !resource.IsValid())
			return;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		params.Transform[3] = origin + m_vLaunchOffset;
		IEntity projectile = GetGame().SpawnEntityPrefab(resource, owner.GetWorld(), params);
		m_Fired = true;
		if (!projectile || !projectile.GetPhysics())
			return;
		projectile.SetName(owner.GetName() + "_Projectile");
		Physics physics = projectile.GetPhysics();
		physics.EnableCCD(0.1, 0.15);
		physics.SetActive(ActiveState.ACTIVE);
		physics.SetVelocity(m_vVelocity);
		Print(string.Format("[LLG-IMPACT] LAUNCHED %1 origin=%2 velocity=%3 mass=%4 kg. No target impulse or rope-cut command.", projectile.GetName(), projectile.GetOrigin(), m_vVelocity, physics.GetMass()), LogLevel.NORMAL);
	}
}
