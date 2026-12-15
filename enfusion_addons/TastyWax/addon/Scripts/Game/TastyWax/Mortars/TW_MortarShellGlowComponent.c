[ComponentEditorProps(category: "GameScripted/TastyWax/Mortars", description: "Optional translucent glow attached to an incoming HE shell.")]
class TW_MortarShellGlowComponentClass : ScriptComponentClass {}

class TW_MortarShellGlowComponent : ScriptComponent
{
	[Attribute("{C67F000000000001}Configs/Mortars/TW_MortarGlowStaticColorSmokes.conf", UIWidgets.ResourceNamePicker, "Generated shell glow palette. Use the same color catalog as the impact palette.", "conf")]
	protected ResourceName m_rManifest;
	[RplProp(onRplName: "UpdateGlow")]
	protected bool m_bEnabled;
	[RplProp()]
	protected int m_iPaletteIndex = -1;
	protected ParticleEffectEntity m_Glow;
	protected static ref map<ResourceName, ref TW_StaticColorSmokeManifest> s_Manifests = new map<ResourceName, ref TW_StaticColorSmokeManifest>();

	protected TW_StaticColorSmokeManifest GetManifest()
	{
		TW_StaticColorSmokeManifest manifest;
		if (s_Manifests.Find(m_rManifest, manifest))
			return manifest;
		string reason;
		manifest = TW_StaticColorSmokeManifest.Load(m_rManifest, reason);
		if (manifest)
			s_Manifests.Set(m_rManifest, manifest);
		return manifest;
	}

	void Configure(int color, bool useNativeEffects)
	{
		if (!useNativeEffects)
		{
			TW_StaticColorSmokeManifest manifest = GetManifest();
			if (!manifest)
				return;
			TW_StaticSmokeSelection selection = TW_StaticSmokePalette.SelectClosest(
				(color >> 16) & 255, (color >> 8) & 255, color & 255, manifest.GetPaletteDefinition());
			if (!selection || !selection.IsValid())
				return;
			m_iPaletteIndex = selection.GetResourceIndex();
		}
		m_bEnabled = true;
		Replication.BumpMe();
		UpdateGlow();
	}

	void StopGlow()
	{
		if (!m_bEnabled)
			return;
		m_bEnabled = false;
		Replication.BumpMe();
		UpdateGlow();
	}

	protected void UpdateGlow()
	{
		if (!m_bEnabled)
		{
			if (m_Glow)
				delete m_Glow;
			return;
		}
		if (m_Glow || System.IsConsoleApp())
			return;
		// The master uses the native flame's orange; colored impacts use the shared catalog.
		ResourceName effect = "{C67F000000000003}Particles/Mortars/TW_MortarShellGlow.ptc";
		TW_StaticColorSmokeManifest manifest;
		if (m_iPaletteIndex >= 0)
		{
			manifest = GetManifest();
			if (!manifest)
				return;
			effect = manifest.GetOutputResource(m_iPaletteIndex);
		}
		ParticleEffectEntitySpawnParams params = new ParticleEffectEntitySpawnParams();
		params.TargetWorld = GetOwner().GetWorld();
		params.Parent = GetOwner();
		params.UseParentAsVelocitySource = false;
		params.UseFrameEvent = true;
		if (manifest)
			m_Glow = manifest.SpawnOutput(m_iPaletteIndex, params);
		else
			m_Glow = ParticleEffectEntity.SpawnParticleEffect(effect, params);
		if (!m_Glow)
			Print("TW_MORTAR_GLOW reason=spawn_failed effect=" + effect, LogLevel.ERROR);
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!SCR_Global.IsEditMode())
			SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner) { UpdateGlow(); }

	override void OnDelete(IEntity owner)
	{
		if (m_Glow)
			delete m_Glow;
		super.OnDelete(owner);
	}
}
